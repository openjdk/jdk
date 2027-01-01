/*
 * Copyright (c) 1998, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */

#include "ci/ciMethodData.hpp"
#include "compiler/compileLog.hpp"
#include "gc/shared/barrierSet.hpp"
#include "gc/shared/c2/barrierSetC2.hpp"
#include "libadt/vectset.hpp"
#include "memory/allocation.inline.hpp"
#include "memory/resourceArea.hpp"
#include "opto/addnode.hpp"
#include "opto/arraycopynode.hpp"
#include "opto/c2_globals.hpp"
#include "opto/callnode.hpp"
#include "opto/castnode.hpp"
#include "opto/connode.hpp"
#include "opto/convertnode.hpp"
#include "opto/divnode.hpp"
#include "opto/idealGraphPrinter.hpp"
#include "opto/loopnode.hpp"
#include "opto/movenode.hpp"
#include "opto/mulnode.hpp"
#include "opto/opaquenode.hpp"
#include "opto/opcodes.hpp"
#include "opto/predicates.hpp"
#include "opto/reachability.hpp"
#include "opto/rootnode.hpp"
#include "opto/runtime.hpp"
#include "opto/vectorization.hpp"
#include "runtime/sharedRuntime.hpp"
#include "utilities/checkedCast.hpp"
#include "utilities/powerOfTwo.hpp"

//=============================================================================
//--------------------------is_cloop_ind_var-----------------------------------
// Determine if a node is a counted loop induction variable.
// NOTE: The method is declared in "node.hpp".
bool Node::is_cloop_ind_var() const {
  return (is_Phi() &&
          as_Phi()->region()->is_CountedLoop() &&
          as_Phi()->region()->as_CountedLoop()->phi() == this);
}

//=============================================================================
//------------------------------dump_spec--------------------------------------
// Dump special per-node info
#ifndef PRODUCT
void LoopNode::dump_spec(outputStream *st) const {
  RegionNode::dump_spec(st);
  if (is_inner_loop()) st->print( "inner " );
  if (is_partial_peel_loop()) st->print( "partial_peel " );
  if (partial_peel_has_failed()) st->print( "partial_peel_failed " );
}
#endif

//------------------------------is_valid_counted_loop-------------------------
bool LoopNode::is_valid_counted_loop(BasicType bt) const {
  if (is_BaseCountedLoop() && as_BaseCountedLoop()->bt() == bt) {
    BaseCountedLoopNode*    l  = as_BaseCountedLoop();
    BaseCountedLoopEndNode* le = l->loopexit_or_null();
    if (le != nullptr &&
        le->true_proj_or_null() == l->in(LoopNode::LoopBackControl)) {
      Node* phi  = l->phi();
      IfFalseNode* exit = le->false_proj_or_null();
      if (exit != nullptr && is<PhiNode>(phi) &&
          phi->in(LoopNode::LoopBackControl) == l->incr() &&
          le->loopnode() == l && le->stride_is_con()) {
        return true;
      }
    }
  }
  return false;
}

//------------------------------get_early_ctrl---------------------------------
// Compute earliest legal control
Node *PhaseIdealLoop::get_early_ctrl( Node *n ) {
  assert( !n->is_Phi() && !n->is_CFG(), "this code only handles data nodes" );
  uint i;
  Node *early;
  // During verification we also get early control for expensive nodes here,
  // as get_early_ctrl_for_expensive is skipped because it modifies the graph.
  if (n->in(0) != nullptr && (!n->is_expensive() || _verify_me != nullptr || _verify_only)) {
    early = n->in(0);
    if (!early->is_CFG()) // Might be a non-CFG multi-def
      early = get_ctrl(early);        // So treat input as a straight data input
    i = 1;
  } else {
    early = get_ctrl(n->in(1));
    i = 2;
  }
  uint e_d = dom_depth(early);
  assert( early, "" );
  for (; i < n->req(); i++) {
    Node *cin = get_ctrl(n->in(i));
    assert( cin, "" );
    // Keep deepest dominator depth
    uint c_d = dom_depth(cin);
    if (c_d > e_d) {           // Deeper guy?
      early = cin;              // Keep deepest found so far
      e_d = c_d;
    } else if (c_d == e_d &&    // Same depth?
               early != cin) { // If not equal, must use slower algorithm
      // If same depth but not equal, one _must_ dominate the other
      // and we want the deeper (i.e., dominated) guy.
      Node *n1 = early;
      Node *n2 = cin;
      while (1) {
        n1 = idom(n1);          // Walk up until break cycle
        n2 = idom(n2);
        if (n1 == cin ||        // Walked early up to cin
            dom_depth(n2) < c_d)
          break;                // early is deeper; keep him
        if (n2 == early ||      // Walked cin up to early
            dom_depth(n1) < c_d) {
          early = cin;          // cin is deeper; keep him
          break;
        }
      }
      e_d = dom_depth(early);   // Reset depth register cache
    }
  }

  // Return earliest legal location
  assert(early == find_non_split_ctrl(early), "unexpected early control");

  if (n->is_expensive() && !_verify_only && !_verify_me) {
    assert(n->in(0), "should have control input");
    early = get_early_ctrl_for_expensive(n, early);
  }

  return early;
}

//------------------------------get_early_ctrl_for_expensive---------------------------------
// Move node up the dominator tree as high as legal while still beneficial
Node *PhaseIdealLoop::get_early_ctrl_for_expensive(Node *n, Node* earliest) {
  assert(n->in(0) && n->is_expensive(), "expensive node with control input here");
  assert(OptimizeExpensiveOps, "optimization off?");

  Node* ctl = n->in(0);
  assert(ctl->is_CFG(), "expensive input 0 must be cfg");
  uint min_dom_depth = dom_depth(earliest);
#ifdef ASSERT
  if (!is_dominator(ctl, earliest) && !is_dominator(earliest, ctl)) {
    dump_bad_graph("Bad graph detected in get_early_ctrl_for_expensive", n, earliest, ctl);
    assert(false, "Bad graph detected in get_early_ctrl_for_expensive");
  }
#endif
  if (dom_depth(ctl) < min_dom_depth) {
    return earliest;
  }

  while (true) {
    Node* next = ctl;
    // Moving the node out of a loop on the projection of an If
    // confuses Loop Predication. So, once we hit a loop in an If branch
    // that doesn't branch to an UNC, we stop. The code that process
    // expensive nodes will notice the loop and skip over it to try to
    // move the node further up.
    if (ctl->is_CountedLoop() && ctl->in(1) != nullptr && Node::is<IfNode>(ctl->in(1)->in(0))) {
      if (!ctl->in(1)->as_Proj()->is_uncommon_trap_if_pattern()) {
        break;
      }
      next = idom(ctl->in(1)->in(0));
    } else if (ctl->is_Proj()) {
      // We only move it up along a projection if the projection is
      // the single control projection for its parent: same code path,
      // if it's a If with UNC or fallthrough of a call.
      Node* parent_ctl = ctl->in(0);
      if (parent_ctl == nullptr) {
        break;
      } else if (parent_ctl->is_CountedLoopEnd() && parent_ctl->as_CountedLoopEnd()->loopnode() != nullptr) {
        next = parent_ctl->as_CountedLoopEnd()->loopnode()->init_control();
      } else if (parent_ctl->is_If()) {
        if (!ctl->as_Proj()->is_uncommon_trap_if_pattern()) {
          break;
        }
        assert(idom(ctl) == parent_ctl, "strange");
        next = idom(parent_ctl);
      } else if (ctl->is_CatchProj()) {
        if (ctl->as_Proj()->_con != CatchProjNode::fall_through_index) {
          break;
        }
        assert(parent_ctl->in(0)->in(0)->is_Call(), "strange graph");
        next = parent_ctl->in(0)->in(0)->in(0);
      } else {
        // Check if parent control has a single projection (this
        // control is the only possible successor of the parent
        // control). If so, we can try to move the node above the
        // parent control.
        int nb_ctl_proj = 0;
        for (DUIterator_Fast imax, i = parent_ctl->fast_outs(imax); i < imax; i++) {
          Node *p = parent_ctl->fast_out(i);
          if (p->is_Proj() && p->is_CFG()) {
            nb_ctl_proj++;
            if (nb_ctl_proj > 1) {
              break;
            }
          }
        }

        if (nb_ctl_proj > 1) {
          break;
        }
        assert(parent_ctl->is_Start() || parent_ctl->is_MemBar() || parent_ctl->is_SafePoint(), "unexpected node");
        assert(idom(ctl) == parent_ctl, "strange");
        next = idom(parent_ctl);
      }
    } else {
      next = idom(ctl);
    }
    if (next->is_Root() || next->is_Start() || dom_depth(next) < min_dom_depth) {
      break;
    }
    ctl = next;
  }

  if (ctl != n->in(0)) {
    _igvn.replace_input_of(n, 0, ctl);
    _igvn.hash_insert(n);
  }

  return ctl;
}


//------------------------------set_early_ctrl---------------------------------
// Set earliest legal control
void PhaseIdealLoop::set_early_ctrl(Node* n, bool update_body) {
  Node *early = get_early_ctrl(n);

  // Record earliest legal location
  set_ctrl(n, early);
  IdealLoopTree *loop = get_loop(early);
  if (update_body && loop->_child == nullptr) {
    loop->_body.push(n);
  }
}

//------------------------------set_subtree_ctrl-------------------------------
// set missing _ctrl entries on new nodes
void PhaseIdealLoop::set_subtree_ctrl(Node* n, bool update_body) {
  // Already set?  Get out.
  if (_loop_or_ctrl[n->_idx]) return;
  // Recursively set _loop_or_ctrl array to indicate where the Node goes
  uint i;
  for (i = 0; i < n->req(); ++i) {
    Node *m = n->in(i);
    if (m && m != C->root()) {
      set_subtree_ctrl(m, update_body);
    }
  }

  // Fixup self
  set_early_ctrl(n, update_body);
}

IdealLoopTree* PhaseIdealLoop::insert_outer_loop(IdealLoopTree* loop, LoopNode* outer_l, Node* outer_ift) {
  IdealLoopTree* outer_ilt = new IdealLoopTree(this, outer_l, outer_ift);
  IdealLoopTree* parent = loop->_parent;
  IdealLoopTree* sibling = parent->_child;
  if (sibling == loop) {
    parent->_child = outer_ilt;
  } else {
    while (sibling->_next != loop) {
      sibling = sibling->_next;
    }
    sibling->_next = outer_ilt;
  }
  outer_ilt->_next = loop->_next;
  outer_ilt->_parent = parent;
  outer_ilt->_child = loop;
  outer_ilt->_nest = loop->_nest;
  loop->_parent = outer_ilt;
  loop->_next = nullptr;
  loop->_nest++;
  assert(loop->_nest <= SHRT_MAX, "sanity");
  return outer_ilt;
}

// Create a skeleton strip mined outer loop: an OuterStripMinedLoop head before the inner strip mined CountedLoop, a
// SafePoint on exit of the inner CountedLoopEnd and an OuterStripMinedLoopEnd test that can't constant fold until loop
// optimizations are over. The inner strip mined loop is left as it is. Only once loop optimizations are over, do we
// adjust the inner loop exit condition to limit its number of iterations, set the outer loop exit condition and add
// Phis to the outer loop head. Some loop optimizations that operate on the inner strip mined loop need to be aware of
// the outer strip mined loop: loop unswitching needs to clone the outer loop as well as the inner, unrolling needs to
// only clone the inner loop etc. No optimizations need to change the outer strip mined loop as it is only a skeleton.
//
// Schematically:
//
// OuterStripMinedLoop -------|
//       |                    |
// CountedLoop ----------- |  |
//     \- Phi (iv) -|      |  |
//       /  \       |      |  |
//     CmpI  AddI --|      |  |
//       \                 |  |
//        Bool             |  |
//         \               |  |
// CountedLoopEnd          |  |
//       /  \              |  |
// IfFalse   IfTrue--------|  |
//      |                     |
// SafePoint                  |
//      |                     |
// OuterStripMinedLoopEnd     |
//       /   \                |
// IfFalse   IfTrue-----------|
//      |
//
//
// As loop optimizations transform the inner loop, the outer strip mined loop stays mostly unchanged. The only exception
// is nodes referenced from the SafePoint and sunk from the inner loop: they end up in the outer strip mined loop.
//
// Not adding Phis to the outer loop head from the beginning, and only adding them after loop optimizations does not
// conform to C2's IR rules: any variable or memory slice that is mutated in a loop should have a Phi. The main
// motivation for such a design that doesn't conform to C2's IR rules is to allow existing loop optimizations to be
// mostly unaffected by the outer strip mined loop: the only extra step needed in most cases is to step over the
// OuterStripMinedLoop. The main drawback is that once loop optimizations are over, an extra step is needed to finish
// constructing the outer loop. This is handled by OuterStripMinedLoopNode::adjust_strip_mined_loop().
//
// Adding Phis to the outer loop is largely straightforward: there needs to be one Phi in the outer loop for every Phi
// in the inner loop. Things may be more complicated for sunk Store nodes: there may not be any inner loop Phi left
// after sinking for a particular memory slice but the outer loop needs a Phi. See
// OuterStripMinedLoopNode::handle_sunk_stores_when_finishing_construction()
IdealLoopTree* PhaseIdealLoop::create_outer_strip_mined_loop(Node* init_control,
                                                             IdealLoopTree* loop, float cl_prob, float le_fcnt,
                                                             Node*& entry_control, Node*& iffalse) {
  Node* outer_test = intcon(0);
  Node *orig = iffalse;
  iffalse = iffalse->clone();
  _igvn.register_new_node_with_optimizer(iffalse);
  set_idom(iffalse, idom(orig), dom_depth(orig));

  IfNode *outer_le = new OuterStripMinedLoopEndNode(iffalse, outer_test, cl_prob, le_fcnt);
  Node *outer_ift = new IfTrueNode (outer_le);
  Node* outer_iff = orig;
  _igvn.replace_input_of(outer_iff, 0, outer_le);

  LoopNode *outer_l = new OuterStripMinedLoopNode(C, init_control, outer_ift);
  entry_control = outer_l;

  IdealLoopTree* outer_ilt = insert_outer_loop(loop, outer_l, outer_ift);

  set_loop(iffalse, outer_ilt);
  // When this code runs, loop bodies have not yet been populated.
  const bool body_populated = false;
  register_control(outer_le, outer_ilt, iffalse, body_populated);
  register_control(outer_ift, outer_ilt, outer_le, body_populated);
  set_idom(outer_iff, outer_le, dom_depth(outer_le));
  _igvn.register_new_node_with_optimizer(outer_l);
  set_loop(outer_l, outer_ilt);
  set_idom(outer_l, init_control, dom_depth(init_control)+1);

  return outer_ilt;
}


void CountedLoopConverter::insert_loop_limit_check_predicate(const ParsePredicateSuccessProj* loop_limit_check_parse_proj,
                                                             Node* bol) const {
  assert(loop_limit_check_parse_proj->in(0)->is_ParsePredicate(), "must be parse predicate");
  Node* new_predicate_proj = _phase->create_new_if_for_predicate(loop_limit_check_parse_proj, nullptr,
                                                                 Deoptimization::Reason_loop_limit_check,
                                                                 Op_If);

  PhaseIterGVN& igvn = _phase->igvn();
  Node* iff = new_predicate_proj->in(0);
  igvn.register_new_node_with_optimizer(bol->in(1));
  bol = igvn.register_new_node_with_optimizer(bol);
  _phase->set_subtree_ctrl(bol, false);
  igvn.replace_input_of(iff, 1, bol);

#ifndef PRODUCT
  // report that the loop predication has been actually performed
  // for this loop
  if (TraceLoopLimitCheck) {
    tty->print_cr("Counted Loop Limit Check generated:");
    DEBUG_ONLY( bol->dump(2); )
  }
#endif
}

void CountedLoopConverter::insert_stride_overflow_limit_check() const {
  const jlong stride_con = _structure.stride_con();

  jlong adjusted_stride_con = (stride_con > 0
                             ? max_signed_integer(_iv_bt)
                             : min_signed_integer(_iv_bt)) - _structure.final_limit_correction();
  Node* cmp_limit = CmpNode::make(_structure.limit(),
                                  _phase->igvn().integercon(adjusted_stride_con, _iv_bt), _iv_bt);
  Node* bol = new BoolNode(cmp_limit, stride_con > 0 ? BoolTest::le : BoolTest::ge);

  insert_loop_limit_check_predicate(_head->in(LoopNode::EntryControl)->as_IfTrue(), bol);
}

void CountedLoopConverter::insert_init_trip_limit_check() const {
  const jlong stride_con = _structure.stride_con();

  Node* cmp_limit = CmpNode::make(_structure.phi()->in(LoopNode::EntryControl), _structure.limit(), _iv_bt);
  Node* bol = new BoolNode(cmp_limit, stride_con > 0 ? BoolTest::lt : BoolTest::gt);

  insert_loop_limit_check_predicate(_head->in(LoopNode::EntryControl)->as_IfTrue(), bol);
}

Node* PhaseIdealLoop::loop_exit_control(const IdealLoopTree* loop) const {
  Node* head = loop->_head;

  // Counted loop head must be a good RegionNode with only 3 not null
  // control input edges: Self, Entry, LoopBack.
  if (head->in(LoopNode::Self) == nullptr || head->req() != 3 || loop->_irreducible) {
    return nullptr;
  }
  Node* init_control = head->in(LoopNode::EntryControl);
  Node* back_control = head->in(LoopNode::LoopBackControl);
  if (init_control == nullptr || back_control == nullptr) {   // Partially dead
    return nullptr;
  }
  // Must also check for TOP when looking for a dead loop
  if (init_control->is_top() || back_control->is_top()) {
    return nullptr;
  }

  // Allow funny placement of Safepoint
  if (back_control->Opcode() == Op_SafePoint) {
    back_control = back_control->in(TypeFunc::Control);
  }

  // Controlling test for loop
  Node *iftrue = back_control;
  uint iftrue_op = iftrue->Opcode();
  if (iftrue_op != Op_IfTrue &&
      iftrue_op != Op_IfFalse) {
    // I have a weird back-control.  Probably the loop-exit test is in
    // the middle of the loop and I am looking at some trailing control-flow
    // merge point.  To fix this I would have to partially peel the loop.
    return nullptr; // Obscure back-control
  }

  // Get boolean guarding loop-back test
  Node *iff = iftrue->in(0);
  if (get_loop(iff) != loop || !iff->in(1)->is_Bool()) {
    return nullptr;
  }
  return iftrue;
}

PhiNode* PhaseIdealLoop::loop_iv_phi(const Node* xphi, const Node* phi_incr, const Node* head) {
  if (!xphi->is_Phi()) {
    return nullptr; // Too much math on the trip counter
  }
  if (phi_incr != nullptr && phi_incr != xphi) {
    return nullptr;
  }
  PhiNode *phi = xphi->as_Phi();

  // Phi must be of loop header; backedge must wrap to increment
  if (phi->region() != head) {
    return nullptr;
  }
  return phi;
}

CountedLoopConverter::StrideOverflowState CountedLoopConverter::check_stride_overflow(jlong final_correction,
                                                                                      const TypeInteger* limit_t,
                                                                                      BasicType bt) {
  if (final_correction > 0) {
    if (limit_t->lo_as_long() > (max_signed_integer(bt) - final_correction)) {
      return Overflow;
    }
    if (limit_t->hi_as_long() > (max_signed_integer(bt) - final_correction)) {
      return RequireLimitCheck;
    }
  } else {
    if (limit_t->hi_as_long() < (min_signed_integer(bt) - final_correction)) {
      return Overflow;
    }
    if (limit_t->lo_as_long() < (min_signed_integer(bt) - final_correction)) {
      return RequireLimitCheck;
    }
  }
  return NoOverflow;
}

Node* PhaseIdealLoop::loop_nest_replace_iv(Node* iv_to_replace, Node* inner_iv, Node* outer_phi, Node* inner_head,
                                           BasicType bt) {
  Node* iv_as_long;
  if (bt == T_LONG) {
    iv_as_long = new ConvI2LNode(inner_iv, TypeLong::INT);
    register_new_node(iv_as_long, inner_head);
  } else {
    iv_as_long = inner_iv;
  }
  Node* iv_replacement = AddNode::make(outer_phi, iv_as_long, bt);
  register_new_node(iv_replacement, inner_head);
  for (DUIterator_Last imin, i = iv_to_replace->last_outs(imin); i >= imin;) {
    Node* u = iv_to_replace->last_out(i);
#ifdef ASSERT
    if (!is_dominator(inner_head, ctrl_or_self(u))) {
      assert(u->is_Phi(), "should be a Phi");
      for (uint j = 1; j < u->req(); j++) {
        if (u->in(j) == iv_to_replace) {
          assert(is_dominator(inner_head, u->in(0)->in(j)), "iv use above loop?");
        }
      }
    }
#endif
    _igvn.rehash_node_delayed(u);
    int nb = u->replace_edge(iv_to_replace, iv_replacement, &_igvn);
    i -= nb;
  }
  return iv_replacement;
}

// Add a Parse Predicate with an uncommon trap on the failing/false path. Normal control will continue on the true path.
void PhaseIdealLoop::add_parse_predicate(Deoptimization::DeoptReason reason, Node* inner_head, IdealLoopTree* loop,
                                         SafePointNode* sfpt) {
  if (!C->too_many_traps(sfpt->jvms()->method(), sfpt->jvms()->bci(), reason)) {
    ParsePredicateNode* parse_predicate = new ParsePredicateNode(inner_head->in(LoopNode::EntryControl), reason, &_igvn);
    register_control(parse_predicate, loop, inner_head->in(LoopNode::EntryControl));
    Node* if_false = new IfFalseNode(parse_predicate);
    register_control(if_false, _ltree_root, parse_predicate);
    Node* if_true = new IfTrueNode(parse_predicate);
    register_control(if_true, loop, parse_predicate);

    int trap_request = Deoptimization::make_trap_request(reason, Deoptimization::Action_maybe_recompile);
    address call_addr = OptoRuntime::uncommon_trap_blob()->entry_point();
    const TypePtr* no_memory_effects = nullptr;
    CallNode* unc = new CallStaticJavaNode(OptoRuntime::uncommon_trap_Type(), call_addr, "uncommon_trap",
                                           no_memory_effects, TypePtr::BOTTOM);

    Node* mem = nullptr;
    Node* i_o = nullptr;
    if (sfpt->is_Call()) {
      mem = sfpt->proj_out(TypeFunc::Memory);
      i_o = sfpt->proj_out(TypeFunc::I_O);
    } else {
      mem = sfpt->memory();
      i_o = sfpt->i_o();
    }

    Node *frame = new ParmNode(C->start(), TypeFunc::FramePtr);
    register_new_node(frame, C->start());
    Node *ret = new ParmNode(C->start(), TypeFunc::ReturnAdr);
    register_new_node(ret, C->start());

    unc->init_req(TypeFunc::Control, if_false);
    unc->init_req(TypeFunc::I_O, i_o);
    unc->init_req(TypeFunc::Memory, mem); // may gc ptrs
    unc->init_req(TypeFunc::FramePtr, frame);
    unc->init_req(TypeFunc::ReturnAdr, ret);
    unc->init_req(TypeFunc::Parms+0, _igvn.intcon(trap_request));
    unc->set_cnt(PROB_UNLIKELY_MAG(4));
    unc->copy_call_debug_info(&_igvn, sfpt);

    for (uint i = TypeFunc::Parms; i < unc->req(); i++) {
      set_subtree_ctrl(unc->in(i), false);
    }
    register_control(unc, _ltree_root, if_false);

    Node* ctrl = new ProjNode(unc, TypeFunc::Control);
    register_control(ctrl, _ltree_root, unc);
    Node* halt = new HaltNode(ctrl, frame, "uncommon trap returned which should never happen" PRODUCT_ONLY(COMMA /*reachable*/false));
    register_control(halt, _ltree_root, ctrl);
    _igvn.add_input_to(C->root(), halt);

    _igvn.replace_input_of(inner_head, LoopNode::EntryControl, if_true);
    set_idom(inner_head, if_true, dom_depth(inner_head));
  }
}

// Find a safepoint node that dominates the back edge. We need a
// SafePointNode so we can use its jvm state to create empty
// predicates.
static bool no_side_effect_since_safepoint(Compile* C, const Node* head, const Node* mem, MergeMemNode* mm, const PhaseIdealLoop* phase) {
  SafePointNode* safepoint = nullptr;
  for (DUIterator_Fast imax, i = head->fast_outs(imax); i < imax; i++) {
    Node* u = head->fast_out(i);
    if (u->is_memory_phi()) {
      Node* m = u->in(LoopNode::LoopBackControl);
      if (u->out_adr_type() == TypePtr::BOTTOM) {
        if (m->is_MergeMem() && mem->is_MergeMem()) {
          if (m != mem DEBUG_ONLY(|| true)) {
            // MergeMemStream can modify m, for example to adjust the length to mem.
            // This is unfortunate, and probably unnecessary. But as it is, we need
            // to add m to the igvn worklist, else we may have a modified node that
            // is not on the igvn worklist.
            phase->igvn()._worklist.push(m);
            for (MergeMemStream mms(m->as_MergeMem(), mem->as_MergeMem()); mms.next_non_empty2(); ) {
              if (!mms.is_empty()) {
                if (mms.memory() != mms.memory2()) {
                  return false;
                }
#ifdef ASSERT
                if (mms.alias_idx() != Compile::AliasIdxBot) {
                  mm->set_memory_at(mms.alias_idx(), mem->as_MergeMem()->base_memory());
                }
#endif
              }
            }
          }
        } else if (mem->is_MergeMem()) {
          if (m != mem->as_MergeMem()->base_memory()) {
            return false;
          }
        } else {
          return false;
        }
      } else {
        if (mem->is_MergeMem()) {
          if (m != mem->as_MergeMem()->memory_at(C->get_alias_index(u->out_adr_type()))) {
            return false;
          }
#ifdef ASSERT
          mm->set_memory_at(C->get_alias_index(u->out_adr_type()), mem->as_MergeMem()->base_memory());
#endif
        } else {
          if (m != mem) {
            return false;
          }
        }
      }
    }
  }
  return true;
}

SafePointNode* PhaseIdealLoop::find_safepoint(Node* back_control, const Node* head, const IdealLoopTree* loop) {
  IfNode* exit_test = back_control->in(0)->as_If();
  SafePointNode* safepoint = nullptr;
  if (exit_test->in(0)->is_SafePoint() && exit_test->in(0)->outcnt() == 1) {
    safepoint = exit_test->in(0)->as_SafePoint();
  } else {
    Node* c = back_control;
    while (c != head && c->Opcode() != Op_SafePoint) {
      c = idom(c);
    }

    if (c->Opcode() == Op_SafePoint) {
      safepoint = c->as_SafePoint();
    }

    if (safepoint == nullptr) {
      return nullptr;
    }

    Node* mem = safepoint->in(TypeFunc::Memory);

    // We can only use that safepoint if there's no side effect between the backedge and the safepoint.

    // mm is the memory state at the safepoint (when it's a MergeMem)
    // no_side_effect_since_safepoint() goes over the memory state at the backedge. It resets the mm input for each
    // component of the memory state it encounters so it points to the base memory. Once no_side_effect_since_safepoint()
    // is done, if no side effect after the safepoint was found, mm should transform to the base memory: the states at
    // the backedge and safepoint are the same so all components of the memory state at the safepoint should have been
    // reset.
    MergeMemNode* mm = nullptr;
#ifdef ASSERT
    if (mem->is_MergeMem()) {
      mm = mem->clone()->as_MergeMem();
      _igvn._worklist.push(mm);
      for (MergeMemStream mms(mem->as_MergeMem()); mms.next_non_empty(); ) {
        // Loop invariant memory state won't be reset by no_side_effect_since_safepoint(). Do it here.
        // Escape Analysis can add state to mm that it doesn't add to the backedge memory Phis, breaking verification
        // code that relies on mm. Clear that extra state here.
        if (mms.alias_idx() != Compile::AliasIdxBot &&
            (loop != get_loop(ctrl_or_self(mms.memory())) ||
             (mms.adr_type()->is_oopptr() && mms.adr_type()->is_known_instance()))) {
          mm->set_memory_at(mms.alias_idx(), mem->as_MergeMem()->base_memory());
        }
      }
    }
#endif
    if (!no_side_effect_since_safepoint(C, head, mem, mm, this)) {
      safepoint = nullptr;
    } else {
      assert(mm == nullptr|| _igvn.transform(mm) == mem->as_MergeMem()->base_memory(), "all memory state should have been processed");
    }
#ifdef ASSERT
    if (mm != nullptr) {
      _igvn.remove_dead_node(mm, PhaseIterGVN::NodeOrigin::Speculative);
    }
#endif
  }
  return safepoint;
}

void PhaseIdealLoop::add_parse_predicates(IdealLoopTree* outer_ilt, LoopNode* inner_head, SafePointNode* cloned_sfpt) {
  if (!UseParsePredicates) {
    return;
  }

  if (ShortRunningLongLoop) {
    add_parse_predicate(Deoptimization::Reason_short_running_long_loop, inner_head, outer_ilt, cloned_sfpt);
  }

  if (UseLoopPredicate) {
    add_parse_predicate(Deoptimization::Reason_predicate, inner_head, outer_ilt, cloned_sfpt);
    if (UseProfiledLoopPredicate) {
      add_parse_predicate(Deoptimization::Reason_profile_predicate, inner_head, outer_ilt, cloned_sfpt);
    }
  }

  if (UseAutoVectorizationPredicate) {
    add_parse_predicate(Deoptimization::Reason_auto_vectorization_check, inner_head, outer_ilt, cloned_sfpt);
  }

  if (UseLoopLimitCheckPredicate) {
    add_parse_predicate(Deoptimization::Reason_loop_limit_check, inner_head, outer_ilt, cloned_sfpt);
  }
}

// If the loop has the shape of a counted loop but with a long
// induction variable, transform the loop in a loop nest: an inner
// loop that iterates for at most max int iterations with an integer
// induction variable and an outer loop that iterates over the full
// range of long values from the initial loop in (at most) max int
// steps. That is:
//
// x: for (long phi = init; phi < limit; phi += stride) {
//   // phi := Phi(L, init, incr)
//   // incr := AddL(phi, longcon(stride))
//   long incr = phi + stride;
//   ... use phi and incr ...
// }
//
// OR:
//
// x: for (long phi = init; (phi += stride) < limit; ) {
//   // phi := Phi(L, AddL(init, stride), incr)
//   // incr := AddL(phi, longcon(stride))
//   long incr = phi + stride;
//   ... use phi and (phi + stride) ...
// }
//
// ==transform=>
//
// const ulong inner_iters_limit = INT_MAX - stride - 1;  //near 0x7FFFFFF0
// assert(stride <= inner_iters_limit);  // else abort transform
// assert((extralong)limit + stride <= LONG_MAX);  // else deopt
// outer_head: for (long outer_phi = init;;) {
//   // outer_phi := Phi(outer_head, init, AddL(outer_phi, I2L(inner_phi)))
//   ulong inner_iters_max = (ulong) MAX(0, ((extralong)limit + stride - outer_phi));
//   long inner_iters_actual = MIN(inner_iters_limit, inner_iters_max);
//   assert(inner_iters_actual == (int)inner_iters_actual);
//   int inner_phi, inner_incr;
//   x: for (inner_phi = 0;; inner_phi = inner_incr) {
//     // inner_phi := Phi(x, intcon(0), inner_incr)
//     // inner_incr := AddI(inner_phi, intcon(stride))
//     inner_incr = inner_phi + stride;
//     if (inner_incr < inner_iters_actual) {
//       ... use phi=>(outer_phi+inner_phi) ...
//       continue;
//     }
//     else break;
//   }
//   if ((outer_phi+inner_phi) < limit)  //OR (outer_phi+inner_incr) < limit
//     continue;
//   else break;
// }
//
// The same logic is used to transform an int counted loop that contains long range checks into a loop nest of 2 int
// loops with long range checks transformed to int range checks in the inner loop.
bool PhaseIdealLoop::create_loop_nest(IdealLoopTree* loop, Node_List<Node>& old_new) {
  Node* x = loop->_head;
  // Only for inner loops
  if (loop->_child != nullptr || !x->is_BaseCountedLoop() || x->as_Loop()->is_loop_nest_outer_loop()) {
    return false;
  }

  if (x->is_CountedLoop() && !x->as_CountedLoop()->is_main_loop() && !x->as_CountedLoop()->is_normal_loop()) {
    return false;
  }

  BaseCountedLoopNode* head = x->as_BaseCountedLoop();
  BasicType bt = x->as_BaseCountedLoop()->bt();

  check_counted_loop_shape(loop, x, bt);

#ifndef PRODUCT
  if (bt == T_LONG) {
    AtomicAccess::inc(&_long_loop_candidates);
  }
#endif

  jlong stride_con_long = head->stride_con();
  assert(stride_con_long != 0, "missed some peephole opt");
  // We can't iterate for more than max int at a time.
  if (stride_con_long != (jint)stride_con_long || stride_con_long == min_jint) {
    assert(bt == T_LONG, "only for long loops");
    return false;
  }
  jint stride_con = checked_cast<jint>(stride_con_long);
  // The number of iterations for the integer count loop: guarantee no
  // overflow: max_jint - stride_con max. -1 so there's no need for a
  // loop limit check if the exit test is <= or >=.
  int iters_limit = max_jint - ABS(stride_con) - 1;
#ifdef ASSERT
  if (bt == T_LONG && StressLongCountedLoop > 0) {
    iters_limit = iters_limit / StressLongCountedLoop;
  }
#endif
  // At least 2 iterations so counted loop construction doesn't fail
  if (iters_limit/ABS(stride_con) < 2) {
    return false;
  }

  assert(iters_limit > 0, "can't be negative");

  PhiNode* phi = head->phi()->as_Phi();

  Node* back_control = head->in(LoopNode::LoopBackControl);

  // data nodes on back branch not supported
  if (back_control->outcnt() > 1) {
    return false;
  }

  Node* limit = head->limit();
  // We'll need to use the loop limit before the inner loop is entered
  if (!is_dominator(get_ctrl(limit), x)) {
    return false;
  }

  IfNode* exit_test = head->loopexit();

  assert(back_control->Opcode() == Op_IfTrue, "wrong projection for back edge");

  Node_List<IfProjNode> range_checks;
  iters_limit = extract_long_range_checks(loop, stride_con, iters_limit, phi, range_checks);

  if (bt == T_INT) {
    // The only purpose of creating a loop nest is to handle long range checks. If there are none, do not proceed further.
    if (range_checks.size() == 0) {
      return false;
    }
  }

  // Take what we know about the number of iterations of the long counted loop into account when computing the limit of
  // the inner loop.
  Node* init = head->init_trip();
  const TypeInteger* lo = _igvn.type(init)->as_integer(bt);
  const TypeInteger* hi = _igvn.type(limit)->as_integer(bt);
  if (stride_con < 0) {
    swap(lo, hi);
  }
  if (hi->hi_as_long() <= lo->lo_as_long()) {
    // not a loop after all
    return false;
  }

  if (range_checks.size() > 0) {
    // This transformation requires peeling one iteration. Also, if it has range checks and they are eliminated by Loop
    // Predication, then 2 Hoisted Check Predicates are added for one range check. Finally, transforming a long range
    // check requires extra logic to be executed before the loop is entered and for the outer loop. As a result, the
    // transformations can't pay off for a small number of iterations: roughly, if the loop runs for 3 iterations, it's
    // going to execute as many range checks once transformed with range checks eliminated (1 peeled iteration with
    // range checks + 2 predicates per range checks) as it would have not transformed. It also has to pay for the extra
    // logic on loop entry and for the outer loop.
    loop->compute_trip_count(this, bt);
    if (head->is_CountedLoop() && head->as_CountedLoop()->has_exact_trip_count()) {
      if (head->as_CountedLoop()->trip_count() <= 3) {
        return false;
      }
    } else {
      loop->compute_profile_trip_cnt(this);
      if (!head->is_profile_trip_failed() && head->profile_trip_cnt() <= 3) {
        return false;
      }
    }
  }

  if (try_make_short_running_loop(loop, stride_con, range_checks, iters_limit)) {
    C->set_major_progress();
    return true;
  }

  julong orig_iters = (julong)hi->hi_as_long() - lo->lo_as_long();
  iters_limit = checked_cast<int>(MIN2((julong)iters_limit, orig_iters));

  // We need a safepoint to insert Parse Predicates for the inner loop.
  SafePointNode* safepoint;
  if (bt == T_INT && head->as_CountedLoop()->is_strip_mined()) {
    // Loop is strip mined: use the safepoint of the outer strip mined loop
    OuterStripMinedLoopNode* outer_loop = head->as_CountedLoop()->outer_loop();
    assert(outer_loop != nullptr, "no outer loop");
    safepoint = LoopPeeling == 0 ? nullptr : outer_loop->outer_safepoint();
    outer_loop->transform_to_counted_loop(&_igvn, this);
    exit_test = head->loopexit();
  } else {
    safepoint = LoopPeeling == 0 ? nullptr : find_safepoint(back_control, x, loop);
  }

  IfFalseNode* exit_branch = exit_test->false_proj();
  Node* entry_control = head->in(LoopNode::EntryControl);

  // Clone the control flow of the loop to build an outer loop
  Node* outer_back_branch = back_control->clone();
  Node* outer_exit_test = new IfNode(exit_test->in(0), exit_test->in(1), exit_test->_prob, exit_test->_fcnt);
  Node* inner_exit_branch = exit_branch->clone();

  LoopNode* outer_head = new LoopNode(entry_control, outer_back_branch);
  IdealLoopTree* outer_ilt = insert_outer_loop(loop, outer_head, outer_back_branch);

  const bool body_populated = true;
  register_control(outer_head, outer_ilt, entry_control, body_populated);

  _igvn.register_new_node_with_optimizer(inner_exit_branch);
  set_loop(inner_exit_branch, outer_ilt);
  set_idom(inner_exit_branch, exit_test, dom_depth(exit_branch));

  outer_exit_test->set_req(0, inner_exit_branch);
  register_control(outer_exit_test, outer_ilt, inner_exit_branch, body_populated);

  _igvn.replace_input_of(exit_branch, 0, outer_exit_test);
  set_idom(exit_branch, outer_exit_test, dom_depth(exit_branch));

  outer_back_branch->set_req(0, outer_exit_test);
  register_control(outer_back_branch, outer_ilt, outer_exit_test, body_populated);

  _igvn.replace_input_of(x, LoopNode::EntryControl, outer_head);
  set_idom(x, outer_head, dom_depth(x));

  // add an iv phi to the outer loop and use it to compute the inner
  // loop iteration limit
  Node* outer_phi = phi->clone();
  outer_phi->set_req(0, outer_head);
  register_new_node(outer_phi, outer_head);

  Node* inner_iters_max = nullptr;
  if (stride_con > 0) {
    inner_iters_max = MinMaxNode::max_diff_with_zero(limit, outer_phi, TypeInteger::bottom(bt), _igvn);
  } else {
    inner_iters_max = MinMaxNode::max_diff_with_zero(outer_phi, limit, TypeInteger::bottom(bt), _igvn);
  }

  Node* inner_iters_limit = _igvn.integercon(iters_limit, bt);
  // inner_iters_max may not fit in a signed integer (iterating from
  // Long.MIN_VALUE to Long.MAX_VALUE for instance). Use an unsigned
  // min.
  const TypeInteger* inner_iters_actual_range = TypeInteger::make(0, iters_limit, Type::WidenMin, bt);
  Node* inner_iters_actual = MinMaxNode::unsigned_min(inner_iters_max, inner_iters_limit, inner_iters_actual_range, _igvn);

  Node* inner_iters_actual_int;
  if (bt == T_LONG) {
    inner_iters_actual_int = new ConvL2INode(inner_iters_actual);
    _igvn.register_new_node_with_optimizer(inner_iters_actual_int);
    // When the inner loop is transformed to a counted loop, a loop limit check is not expected to be needed because
    // the loop limit is less or equal to max_jint - stride - 1 (if stride is positive but a similar argument exists for
    // a negative stride). We add a CastII here to guarantee that, when the counted loop is created in a subsequent loop
    // opts pass, an accurate range of values for the limits is found.
    const TypeInt* inner_iters_actual_int_range = TypeInt::make(0, iters_limit, Type::WidenMin);
    inner_iters_actual_int = new CastIINode(outer_head, inner_iters_actual_int, inner_iters_actual_int_range, ConstraintCastNode::DependencyType::NonFloatingNonNarrowing);
    _igvn.register_new_node_with_optimizer(inner_iters_actual_int);
  } else {
    inner_iters_actual_int = inner_iters_actual;
  }

  Node* int_zero = intcon(0);
  if (stride_con < 0) {
    inner_iters_actual_int = new SubINode(int_zero, inner_iters_actual_int);
    _igvn.register_new_node_with_optimizer(inner_iters_actual_int);
  }

  // Clone the iv data nodes as an integer iv
  Node* int_stride = intcon(stride_con);
  Node* inner_phi = new PhiNode(x->in(0), TypeInt::INT);
  Node* inner_incr = new AddINode(inner_phi, int_stride);
  Node* inner_cmp = nullptr;
  inner_cmp = new CmpINode(inner_incr, inner_iters_actual_int);
  Node* inner_bol = new BoolNode(inner_cmp, exit_test->in(1)->as_Bool()->_test._test);
  inner_phi->set_req(LoopNode::EntryControl, int_zero);
  inner_phi->set_req(LoopNode::LoopBackControl, inner_incr);
  register_new_node(inner_phi, x);
  register_new_node(inner_incr, x);
  register_new_node(inner_cmp, x);
  register_new_node(inner_bol, x);

  _igvn.replace_input_of(exit_test, 1, inner_bol);

  // Clone inner loop phis to outer loop
  for (uint i = 0; i < head->outcnt(); i++) {
    Node* u = head->raw_out(i);
    if (u->is_Phi() && u != inner_phi && u != phi) {
      assert(u->in(0) == head, "inconsistent");
      Node* clone = u->clone();
      clone->set_req(0, outer_head);
      register_new_node(clone, outer_head);
      _igvn.replace_input_of(u, LoopNode::EntryControl, clone);
    }
  }

  // Replace inner loop long iv phi as inner loop int iv phi + outer
  // loop iv phi
  Node* iv_add = loop_nest_replace_iv(phi, inner_phi, outer_phi, head, bt);

  set_subtree_ctrl(inner_iters_actual_int, body_populated);

  LoopNode* inner_head = create_inner_head(loop, head, exit_test);

  // Summary of steps from initial loop to loop nest:
  //
  // == old IR nodes =>
  //
  // entry_control: {...}
  // x:
  // for (long phi = init;;) {
  //   // phi := Phi(x, init, incr)
  //   // incr := AddL(phi, longcon(stride))
  //   exit_test:
  //   if (phi < limit)
  //     back_control: fallthrough;
  //   else
  //     exit_branch: break;
  //   long incr = phi + stride;
  //   ... use phi and incr ...
  //   phi = incr;
  // }
  //
  // == new IR nodes (just before final peel) =>
  //
  // entry_control: {...}
  // long adjusted_limit = limit + stride;  //because phi_incr != nullptr
  // assert(!limit_check_required || (extralong)limit + stride == adjusted_limit);  // else deopt
  // ulong inner_iters_limit = max_jint - ABS(stride) - 1;  //near 0x7FFFFFF0
  // outer_head:
  // for (long outer_phi = init;;) {
  //   // outer_phi := phi->clone(), in(0):=outer_head, => Phi(outer_head, init, incr)
  //   // REPLACE phi  => AddL(outer_phi, I2L(inner_phi))
  //   // REPLACE incr => AddL(outer_phi, I2L(inner_incr))
  //   // SO THAT outer_phi := Phi(outer_head, init, AddL(outer_phi, I2L(inner_incr)))
  //   ulong inner_iters_max = (ulong) MAX(0, ((extralong)adjusted_limit - outer_phi) * SGN(stride));
  //   int inner_iters_actual_int = (int) MIN(inner_iters_limit, inner_iters_max) * SGN(stride);
  //   inner_head: x: //in(1) := outer_head
  //   int inner_phi;
  //   for (inner_phi = 0;;) {
  //     // inner_phi := Phi(x, intcon(0), inner_phi + stride)
  //     int inner_incr = inner_phi + stride;
  //     bool inner_bol = (inner_incr < inner_iters_actual_int);
  //     exit_test: //exit_test->in(1) := inner_bol;
  //     if (inner_bol) // WAS (phi < limit)
  //       back_control: fallthrough;
  //     else
  //       inner_exit_branch: break;  //exit_branch->clone()
  //     ... use phi=>(outer_phi+inner_phi) ...
  //     inner_phi = inner_phi + stride;  // inner_incr
  //   }
  //   outer_exit_test:  //exit_test->clone(), in(0):=inner_exit_branch
  //   if ((outer_phi+inner_phi) < limit)  // WAS (phi < limit)
  //     outer_back_branch: fallthrough;  //back_control->clone(), in(0):=outer_exit_test
  //   else
  //     exit_branch: break;  //in(0) := outer_exit_test
  // }

  if (bt == T_INT) {
    outer_phi = new ConvI2LNode(outer_phi);
    register_new_node(outer_phi, outer_head);
  }

  transform_long_range_checks(stride_con, range_checks, outer_phi, inner_iters_actual_int,
                              inner_phi, iv_add, inner_head);
  // Peel one iteration of the loop and use the safepoint at the end
  // of the peeled iteration to insert Parse Predicates. If no well
  // positioned safepoint peel to guarantee a safepoint in the outer
  // loop.  When loop peeling is disabled, skip the peeling step altogether.
  if (LoopPeeling != 0 && (safepoint != nullptr || !loop->_has_call)) {
    old_new.clear();
    do_peeling(loop, old_new);
  } else {
    C->set_major_progress();
  }

  if (safepoint != nullptr) {
    SafePointNode* cloned_sfpt = old_new[safepoint->_idx]->as_SafePoint();

    add_parse_predicates(outer_ilt, inner_head, cloned_sfpt);
  }

#ifndef PRODUCT
  if (bt == T_LONG) {
    AtomicAccess::inc(&_long_loop_nests);
  }
#endif

  inner_head->mark_loop_nest_inner_loop();
  outer_head->mark_loop_nest_outer_loop();

  return true;
}

// Make a copy of Parse/Template Assertion predicates below existing predicates at the loop passed as argument
class CloneShortLoopPredicateVisitor : public PredicateVisitor {
  ClonePredicateToTargetLoop _clone_predicate_to_loop;
  PhaseIdealLoop* const _phase;
  Node* const _new_init;

public:
  CloneShortLoopPredicateVisitor(LoopNode* target_loop_head,
                                 Node* new_init,
                                 const NodeInSingleLoopBody &node_in_loop_body,
                                 PhaseIdealLoop* phase)
    : _clone_predicate_to_loop(target_loop_head, node_in_loop_body, phase),
      _phase(phase),
      _new_init(new_init) {
  }
  NONCOPYABLE(CloneShortLoopPredicateVisitor);

  using PredicateVisitor::visit;

  void visit(const ParsePredicate& parse_predicate) override {
    _clone_predicate_to_loop.clone_parse_predicate(parse_predicate, true);
    parse_predicate.kill(_phase->igvn());
  }

  void visit(const TemplateAssertionPredicate& template_assertion_predicate) override {
    _clone_predicate_to_loop.clone_template_assertion_predicate_and_replace_init(template_assertion_predicate, _new_init);
    template_assertion_predicate.kill(_phase->igvn());
  }
};

// For an int counted loop, try_make_short_running_loop() transforms the loop from:
//     for (int = start; i < stop; i+= stride) { ... }
// to
//     for (int = 0; i < stop - start; i+= stride) { ... }
// Template Assertion Predicates added so far were with an init value of start. They need to be updated with the new
// init value of 0 (otherwise when a template assertion predicate is turned into an initialized assertion predicate, it
// performs an incorrect check):
//                                zero
//        init                     |
//         |           ===>   OpaqueLoopInit   init
//  OpaqueLoopInit                         \   /
//                                          AddI
//
Node* PhaseIdealLoop::new_assertion_predicate_opaque_init(Node* entry_control, Node* init, Node* int_zero) {
  OpaqueLoopInitNode* new_opaque_init = new OpaqueLoopInitNode(C, int_zero);
  register_new_node(new_opaque_init, entry_control);
  Node* new_init = new AddINode(new_opaque_init, init);
  register_new_node(new_init, entry_control);
  return new_init;
}

// If the loop is either statically known to run for a small enough number of iterations or if profile data indicates
// that, we don't want an outer loop because the overhead of having an outer loop whose backedge is never taken, has a
// measurable cost. Furthermore, creating the loop nest usually causes one iteration of the loop to be peeled so
// predicates can be set up. If the loop is short running, then it's an extra iteration that's run with range checks
// (compared to an int counted loop with int range checks).
//
// In the short running case, turn the loop into a regular loop again and transform the long range checks:
// - LongCountedLoop: Create LoopNode but keep the loop limit type with a CastLL node to avoid that we later try to
//                    create a Loop Limit Check when turning the LoopNode into a CountedLoopNode.
// - CountedLoop: Can be reused.
bool PhaseIdealLoop::try_make_short_running_loop(IdealLoopTree* loop, jint stride_con, const Node_List<IfProjNode>& range_checks,
                                                 const uint iters_limit) {
  if (!ShortRunningLongLoop) {
    return false;
  }
  BaseCountedLoopNode* head = loop->_head->as_BaseCountedLoop();
  BasicType bt = head->bt();
  Node* entry_control = head->skip_strip_mined()->in(LoopNode::EntryControl);

  loop->compute_trip_count(this, bt);
  // Loop must run for no more than iter_limits as it guarantees no overflow of scale * iv in long range checks (see
  // comment above PhaseIdealLoop::transform_long_range_checks()).
  // iters_limit / ABS(stride_con) is the largest trip count for which we know it's correct to not create a loop nest:
  // it's always beneficial to have a single loop rather than a loop nest, so we try to apply this transformation as
  // often as possible.
  bool known_short_running_loop = head->trip_count() <= iters_limit / ABS(stride_con);
  bool profile_short_running_loop = false;
  if (!known_short_running_loop) {
    loop->compute_profile_trip_cnt(this);
    if (StressShortRunningLongLoop) {
      profile_short_running_loop = true;
    } else {
      profile_short_running_loop = !head->is_profile_trip_failed() && head->profile_trip_cnt() <= iters_limit / ABS(stride_con);
    }
  }

  if (!known_short_running_loop && !profile_short_running_loop) {
    return false;
  }

  Node* limit = head->limit();
  Node* init = head->init_trip();

  Node* new_limit;
  if (stride_con > 0) {
    new_limit = SubNode::make(limit, init, bt);
  } else {
    new_limit = SubNode::make(init, limit, bt);
  }
  register_new_node(new_limit, entry_control);

  Node* int_zero = intcon(0);
  PhiNode* phi = head->phi()->as_Phi();
  if (profile_short_running_loop) {
    // Add a Short Running Long Loop Predicate. It's the first predicate in the predicate chain before entering a loop
    // because a cast that's control dependent on the Short Running Long Loop Predicate is added to narrow the limit and
    // future predicates may be dependent on the new limit (so have to be between the loop and Short Running Long Loop
    // Predicate). The current limit could, itself, be dependent on an existing predicate. Clone parse and template
    // assertion predicates below existing predicates to get proper ordering of predicates when walking from the loop
    // up: future predicates, Short Running Long Loop Predicate, existing predicates.
    //
    //        Existing Hoisted
    //        Check Predicates
    //               |
    //     New Short Running Long
    //         Loop Predicate
    //               |
    //   Cloned Parse Predicates and
    //  Template Assertion Predicates
    //  (future predicates added here)
    //               |
    //             Loop
    const Predicates predicates_before_cloning(entry_control);
    const PredicateBlock* short_running_long_loop_predicate_block = predicates_before_cloning.short_running_long_loop_predicate_block();
    if (!short_running_long_loop_predicate_block->has_parse_predicate()) { // already trapped
      return false;
    }
    Node* new_init = new_assertion_predicate_opaque_init(entry_control, init, int_zero);

    PredicateIterator predicate_iterator(entry_control);
    NodeInSingleLoopBody node_in_short_loop_body(this, loop);
    CloneShortLoopPredicateVisitor clone_short_loop_predicates_visitor(head, new_init, node_in_short_loop_body, this);
    predicate_iterator.for_each(clone_short_loop_predicates_visitor);

    entry_control = head->skip_strip_mined()->in(LoopNode::EntryControl);

    const Predicates predicates_after_cloning(entry_control);

    ParsePredicateSuccessProj* short_running_loop_predicate_proj = predicates_after_cloning.
        short_running_long_loop_predicate_block()->
        parse_predicate_success_proj();
    assert(short_running_loop_predicate_proj->in(0)->is_ParsePredicate(), "must be parse predicate");

    const jlong iters_limit_long = iters_limit;
    Node* cmp_limit = CmpNode::make(new_limit, _igvn.integercon(iters_limit_long, bt), bt);
    Node* bol = new BoolNode(cmp_limit, BoolTest::le);
    Node* new_predicate_proj = create_new_if_for_predicate(short_running_loop_predicate_proj,
                                                           nullptr,
                                                           Deoptimization::Reason_short_running_long_loop,
                                                           Op_If);
    Node* iff = new_predicate_proj->in(0);
    _igvn.replace_input_of(iff, 1, bol);
    register_new_node(cmp_limit, iff->in(0));
    register_new_node(bol, iff->in(0));
    new_limit = ConstraintCastNode::make_cast_for_basic_type(new_predicate_proj, new_limit,
                                                             TypeInteger::make(1, iters_limit_long, Type::WidenMin, bt),
                                                             ConstraintCastNode::DependencyType::NonFloatingNonNarrowing, bt);
    register_new_node(new_limit, new_predicate_proj);

#ifndef PRODUCT
    if (TraceLoopLimitCheck) {
      tty->print_cr("Short Long Loop Check Predicate generated:");
      DEBUG_ONLY(bol->dump(2);)
    }
#endif
    entry_control = head->skip_strip_mined()->in(LoopNode::EntryControl);
  } else if (bt == T_LONG) {
    // We're turning a long counted loop into a regular loop that will be converted into an int counted loop. That loop
    // won't need loop limit check predicates (iters_limit guarantees that). Add a cast to make sure that, whatever
    // transformation happens by the time the counted loop is created (in a subsequent pass of loop opts), C2 knows
    // enough about the loop's limit that it doesn't try to add loop limit check predicates.
    const Predicates predicates(entry_control);
    const TypeLong* new_limit_t = new_limit->Value(&_igvn)->as_long();
    new_limit = ConstraintCastNode::make_cast_for_basic_type(predicates.entry(), new_limit,
                                                             TypeLong::make(0, new_limit_t->_hi, new_limit_t->_widen),
                                                             ConstraintCastNode::DependencyType::NonFloatingNonNarrowing, bt);
    register_new_node(new_limit, predicates.entry());
  } else {
    assert(bt == T_INT && known_short_running_loop, "only CountedLoop statically known to be short running");
    // If an OpaqueLoopInitNode is shared by several template assertion predicates, the code that updates them (below)
    // will encounter it several times. Updating it more than once introduces a dead loop:
    // 1- current OpaqueLoopInitNode is replaced by (AddI (OpaqueLoopInitNode ..)) with a new OpaqueLoopInitNode
    // 2- The new OpaqueLoopInitNode in (AddI (OpaqueLoopInitNode ..)) is encountered again and replaced by the same
    //    (AddI (OpaqueLoopInitNode ..)) resulting in a dead loop
    // new_nodes is set so the new OpaqueLoopInitNode is ignored by UpdateInitForTemplateAssertionPredicates so step 2
    // doesn't happen
    uint last_node_index = C->unique();
    PredicateIterator predicate_iterator(entry_control);
    Node* new_init = new_assertion_predicate_opaque_init(entry_control, init, int_zero);
    UpdateInitForTemplateAssertionPredicates update_init_for_template_assertion_predicates(new_init, this, last_node_index);
    predicate_iterator.for_each(update_init_for_template_assertion_predicates);
  }
  IfNode* exit_test = head->loopexit();

  if (bt == T_LONG) {
    // The loop is short running so new_limit fits into an int: either we determined that statically or added a guard
    new_limit = new ConvL2INode(new_limit);
    register_new_node(new_limit, entry_control);
  }

  if (stride_con < 0) {
    new_limit = new SubINode(int_zero, new_limit);
    register_new_node(new_limit, entry_control);
  }

  // Clone the iv data nodes as an integer iv
  Node* int_stride = intcon(stride_con);
  Node* inner_phi = new PhiNode(head, TypeInt::INT);
  Node* inner_incr = new AddINode(inner_phi, int_stride);
  Node* inner_cmp = new CmpINode(inner_incr, new_limit);
  Node* inner_bol = new BoolNode(inner_cmp, exit_test->in(1)->as_Bool()->_test._test);
  inner_phi->set_req(LoopNode::EntryControl, int_zero);
  inner_phi->set_req(LoopNode::LoopBackControl, inner_incr);
  register_new_node(inner_phi, head);
  register_new_node(inner_incr, head);
  register_new_node(inner_cmp, head);
  register_new_node(inner_bol, head);

  _igvn.replace_input_of(exit_test, 1, inner_bol);

  // Replace inner loop long iv phi as inner loop int iv phi + outer
  // loop iv phi
  Node* iv_add = loop_nest_replace_iv(phi, inner_phi, init, head, bt);

  LoopNode* inner_head = head;
  if (bt == T_LONG) {
    // Turn the loop back to a counted loop
    inner_head = create_inner_head(loop, head, exit_test);
  } else {
    // Use existing counted loop
    revert_to_normal_loop(head);
  }

  if (bt == T_INT) {
    init = new ConvI2LNode(init);
    register_new_node(init, entry_control);
  }

  transform_long_range_checks(stride_con, range_checks, init, new_limit,
                              inner_phi, iv_add, inner_head);

  inner_head->mark_loop_nest_inner_loop();

  return true;
}

// This method extracts long range checks and computes the reduced iteration count (reduced_iters_limit) such that all
// extracted long range checks can be transformed. In particular, we check that
// - reduced_iters_limit * ABS(scale) <= original_iters_limit < max_jint
// - we have the proper form "scale*iv + offset <u R" of a range check
// The returned reduced iteration count is used as the limit of the inner iv in PhaseIdealLoop::create_loop_nest().
int PhaseIdealLoop::extract_long_range_checks(const IdealLoopTree* loop, jint stride_con, int iters_limit, PhiNode* phi,
                                              Node_List<IfProjNode>& range_checks) {
  const jlong min_iters = 2;
  jlong reduced_iters_limit = iters_limit;
  const jlong original_iters_limit = iters_limit;
  for (uint i = 0; i < loop->_body.size(); i++) {
    Node* c = loop->_body.at(i);
    if (c->is_IfProj() && c->in(0)->is_RangeCheck()) {
      IfProjNode* if_proj = c->as_IfProj();
      CallStaticJavaNode* call = if_proj->is_uncommon_trap_if_pattern();
      if (call != nullptr) {
        Node* range = nullptr;
        Node* offset = nullptr;
        jlong scale = 0;
        if (loop->is_range_check_if(if_proj, this, T_LONG, phi, range, offset, scale) &&
            loop->is_invariant(range) && loop->is_invariant(offset) &&
            scale != min_jlong &&
            original_iters_limit / ABS(scale) >= min_iters * ABS(stride_con)) {
          assert(scale == (jint)scale, "scale should be an int");
          // Ensure: reduced_iters_limit * ABS(scale) <= original_iters_limit < max_jint
          reduced_iters_limit = MIN2(reduced_iters_limit, original_iters_limit/ABS(scale));
          range_checks.push(if_proj);
        }
      }
    }
  }

  return checked_cast<int>(reduced_iters_limit);
}

// We started from a long loop:
//
//     for (long i = outer_init; i < outer_limit; i += stride) {
//         ...
//         // One or more range checks of the form
//         //     RangeCheck(i*K + L, R)
//         // where
//         //     i = iv
//         //     K = scale,  loop-invariant
//         //     L = offset, loop-invariant
//         //     R = range,  loop-invariant and non-negative
//         RangeCheck(i*scale1 + offset1, range1) = i*scale1 + offset1 <64u range1
//         RangeCheck(i*scale2 + offset2, range2) = i*scale2 + offset2 <64u range2
//         ...
//     }
//
// which we transformed into a loop nest:
//
//     for (long i = outer_init; i < outer_limit; i += outer_stride) {
//         for (int j = 0; j < limit; j += stride) {
//             ...
//             // One or more range checks of the form
//             //     RangeCheck((i+j)*K + L, R)
//             // where
//             //     i = outer_iv, inner-loop-invariant
//             //     j = inner_iv
//             //     K = scale,  loop-invariant
//             //     L = offset, loop-invariant
//             //     R = range,  loop-invariant and non-negative
//             // and when combining the inner-loop-invariant offsets i and L together, we get:
//             //     RangeCheck(j*K + Q, R)
//             // where
//             //     Q = i*K + L, loop-invariant, scaled outer_iv + offset
//             RangeCheck((i+j)*scale1 + offset1, range1) = (i+j)*scale1 + offset1 <64u range1
//                                                        =    j *scale1 + Q1      <64u range1
//             RangeCheck((i+j)*scale2 + offset2, range2) = (i+j)*scale2 + offset2 <64u range2
//                                                        =    j *scale2 + Q2      <64u range2
//             ...
//         }
//     }
//
// Where the outer loop iv takes the values
//     i = [outer_init, outer_limit) = [outer_init, outer_last], where outer_last = outer_limit - X, for some X
// and the inner loop iv takes the values
//     j = [0,          limit) =       [0,          last],       where last       = limit       - Y, for some Y.
//
// We could also have an initial int loop that contains long range checks involving the int iv. These long range checks
// can also be transformed by converting the int loop into a loop nest.
//
// We notice that even though we have an int-counted inner loop, we still have long range checks (64-bit) for which
// we cannot apply range check elimination because that only works for int range checks (32-bit).
// The goal of PhaseIdealLoop::transform_long_range_checks() is therefore to transform these long range checks to
// equivalent int range checks that can be eliminated by C2's regular int-based range check elimination:
//
//     Transform a long range check in the inner int loop
//         (i * K) + L  <u64 R
//     to an equivalent int range check of the form
//         (j * K) + L2 <u32 R2
//     Or more formally:
//         (i * K) + L  <u64 R
//         CmpUL(AddL(MulL(i, K), L),  R)
//     is true iff
//         (j * K) + L2 <u32 R2
//         CmpU(AddI(MulI(j, K), L2), R2)
//     for every j in the inner loop where the new L2 and R2 are inner-loop-invariant.
//
//
// Various details of this transformation would break badly if R could be negative, so this transformation only operates
// after obtaining hard evidence that R < 0 is impossible. For example, if R comes from a LoadRange node, we know R
// cannot be negative.  For explicit checks (of both int and long) a proof is constructed in
// inline_preconditions_checkIndex, which triggers an uncommon trap if R < 0, then wraps R in a ConstraintCastNode with
// a non-negative type. Later on, when IdealLoopTree::is_range_check_if looks for an optimizable range check, it checks
// that the type of that R node is non-negative. Any "wild" R node that could be negative is not treated as an
// optimizable range check, but R values from a.length and inside checkIndex are good to go.
//
//
// The remaining comment first establishes some pre-conditions under which the above transformation is correct and then
// shows a formal proof of the correctness of the transformation.
//
// The conditions must already have been checked upon entering this method. We will refer to code where this happened.
//
// Before we start, we first need to introduce some notation rules (also used later for the transformation proof).
//
//
// Notation
// ========
// In this section, the +/- symbol is only used for the addition/subtraction in the set of infinite-width integers.
// The addition/subtraction in the set of 32/64-bit integers are AddI/SubI and AddL/SubL, respectively.
//
// On the other hand, comparison operators are used to denote the comparison operator in the set of infinite-width
// integers, or the signed comparison in the set of fixed-width integers. Unsigned comparisons in the set of fixed-width
// integers are prefixed with u.
//
// Denote SI/L(x), UI/L(x) being operators converting a fixed-width integral value to its infinite-width mathematical
// signed value and unsigned value, respectively.
// For example:
// - SI(x) = UI(x) = 1, for x = int32_t(1)
// - SI(x) = -1,        for x = int32_t(-1)
// - UL(x) = 2^64 - 1,  for x = int64_t(-1)
//
// Denote TruncL(x) being a conversion from an infinite-width integer x to an int64_t
// For example:
// - TruncL(max_jlong)     = max_jlong
// - TruncL(max_jlong + 1) = min_jlong
//
// Denote Cmp being the comparison operator in the set of infinite-width integers.
// - Cmp(x, y)
//
// Now that we established some notation, we continue defining the conditions that are required for valid long range
// check transformations.
//
//
// Conditions
// ==========
//
// Condition (KI)
// --------------
// In PhaseIdealLoop::extract_long_range_check(), we check the condition
//     original_iters_limit / ABS(scale) >= min_iters * ABS(stride_con)    (KI-1)
// where
//     K = scale
//     min_iters = 2
//     0 < original_iters_limit < max_jint
//     ABS(stride_con) > 0
// From (KI-1)
//     min_iters * ABS(stride_con) = 2 * ABS(stride_con) <= original_iters_limit / ABS(K)
// then
//    2 * ABS(stride_con) * ABS(K) <= original_iters_limit
// and
//    0 <= ABS(K) <= original_iters_limit < max_jint
//
// It follows that K is indeed an int32_t (KI).
//
// Condition (R0)
// --------------
// In PhaseIdealLoop::extract_long_range_check(), we check IdealLoopTree::is_range_check_if() which guarantees that
//    R >= 0
// because R is either a LoadRange or an integer that is non-negative (R0).
//
// Conditions (P-lo), (P-hi), (Q-lo), (Q-hi), and (Q-lo-hi)
// --------------------------------------------------------
// j is to be the induction variable of an int counted loop (i.e. the inner iv).
// From PhaseIdealLoop::extract_long_range_check() and K = scale, we reduce the iterations so that:
//     reduced_iters_limit * ABS(K) <= original_iters_limit < max_jint    (Q1)
//
// By the fundamentals of an int counted loop, we have:
//     j_min, j_max being int32_t values
// such that
//     SI(j_min) <= SI(j) <= SI(j_max)    (Q2)
//
// Furthermore, due to how we construct the int counted loop, we also have
//     0 <= SI(j_max) - SI(j_min) <= reduced_iters_limit    (Q3)
//
// This means that:
//
// For K > 0, we multiply K to (Q2)
//     SI(j_min) * K <= SI(j) * K <= SI(j_max) * K
// and to (Q3)
//     0 <= SI(j_max) * K - SI(j_min) * K     <= reduced_iters_limit * K
//                                            <  max_jint    (apply (Q1))
// and we get
//     0 <  SI(j_max) * K - SI(j_min) * K + 1 <= max_jint    (Q4)
//
// For K < 0, we multiply K to (Q2)
//     SI(j_min) * K >= SI(j) * K >= SI(j_max) * K
// and to (Q3)
//     0 <= SI(j_min) * K - SI(j_max) * K     <= reduced_iters_limit * -K
//                                            <  max_jint    (apply (Q1))
// and we get
//     0 <  SI(j_min) * K - SI(j_max) * K + 1 <= max_jint    (Q5)
//
// Since the multiplication of int32_t values must be an int64_t value, we can choose:
//     (P-lo): P_lo such that SL(P_lo) is the smallest value of "SI(j) * K"
//     (P-hi): P_hi such that SL(P_hi) is the largest  value of "SI(j) * K" plus 1.
//
// This means that:
//
// For K > 0, we have:
//     SL(P_lo) = SI(j_min) * K
//     SL(P_hi) = SI(j_max) * K + 1
// which implies
//     SL(P_lo) = SI(j_min) * K <= SI(j) * K <= SI(j_max) * K + 1 = SL(P_hi)
// Starting from (Q4)
//     0 < SI(j_max) * K - SI(j_min) * K + 1 <= max_jint
// we get
//     0 < SL(P_hi)      - SL(P_lo)          <= max_jint    (Q6)
//
// For K < 0, we have:
//     SL(P_lo) = SI(j_max) * K
//     SL(P_hi) = SI(j_min) * K + 1
// which implies
//     SL(P_lo) = SI(j_max) * K <= SI(j) * K <= SI(j_min) * K + 1 = SL(P_hi)
// Starting from (Q5)
//     0 < SI(j_min) * K - SI(j_max) * K + 1 <= max_jint
// we get
//     0 < SL(P_hi)      - SL(P_lo)          <= max_jint    (Q7)
//
// As a result, from (Q6) and (Q7), we see that
//     0 < SL(P_hi) - SL(P_lo) <= max_jint    (Q8)
//
// From (P-lo)
//    SL(P_lo) <= SI(j) * K
// and (P-hi)
//    SL(P_hi) >= SI(j) * K + 1
// and (Q8) follows
//     0 <= SI(j) * K - SL(P_lo)
//       <  SL(P_hi)  - SL(P_lo)
//       <= max_jint    (Q9)
//
// Since SI(j) and K are int32_t values, their multiplication
//     SI(j) * K
// cannot overflow the int64_t range and therefore
//     SI(j) * K = SL(MulL(ConvI2L(j), K))    (Q10)
//
// Starting from (Q9)
//     0 <= SI(j) * K               - SL(P_lo) < SL(P_hi) - SL(P_lo) <= max_jint
// it follows with (Q10)
//     0 <= SL(MulL(ConvI2L(j), K)) - SL(P_lo) < SL(P_hi) - SL(P_lo) <= max_jint    (Q11)
//
// From (Q9)
//     0 <= SL(P_hi) - SL(P_lo) <= max_jint
// it follows that SubL(P_hi, P_lo) does not overflow the signed long domain:
//     SL(SubL(P_hi, P_lo)) = SL(P_hi) - SL(P_lo)    (Q12)
// and from (Q11)
//     SubL(MulL(ConvI2L(j), K), P_lo)
// does not overflow the signed long domain:
//     SL(SubL(MulL(ConvI2L(j), K), P_lo) = SL(MulL(ConvI2L(j), K)) - SL(P_lo)    (Q13)
//
// From (Q11)
//     0 <= SL(MulL(ConvI2L(j), K)) - SL(P_lo)  < SL(P_hi) - SL(P_lo) <= max_jint
// we apply (Q13)
//     0 <= SL(SubL(MulL(ConvI2L(j), K), P_lo)) < SL(P_hi) - SL(P_lo) <= max_jint
// and apply (Q12)
//     0 <= SubL(MulL(ConvI2L(j), K), P_lo)     < SubL(P_hi, P_lo)    <= max_jint    (Q14)
//
// Note that we can do a simple reassociation of SubL if x, y, and z are int64_t:
//     SubL(x, y) = SubL(AddL(x, z), AddL(y, z))    (Q15)
// We apply (Q15) to both sides of (Q14)
//     0 <= SubL(     MulL(ConvI2L(j), K),          P_lo))    < SubL(     P_hi,          P_lo)     <= max_jint
// and get
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), AddL(P_lo, Q)) < SubL(AddL(P_hi, Q), AddL(P_lo, Q)) <= max_jint    (Q16)
//
// We can insert
//     Q_lo = AddL(P_lo, Q)    (Q-lo)
// and
//     Q_hi = AddL(P_hi, Q)    (Q-hi)
// in (Q16) and get (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo        ) < SubL(Q_hi,          Q_lo)           <= max_jint
//
// Condition (LHS)
// ---------------
// We ensure with
//     PhaseIdealLoop::extract_long_range_check() -> PhaseIdealLoop::is_range_check_if()
// that we indeed have the form
//     AddL(MulL(ConvI2L(j), K), Q)    (done with PhaseIdealLoop::is_scaled_iv_plus_offset())
// for the long range check with R (R0):
//     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
//
//
// We have our conditions
//     (KI):      K is an int32_t constant
//     (P-lo):    P_lo: The smallest value of "j * K" (i.e. the smallest value of the inner scaled iv),        an int64_t value
//     (P-hi):    P_hi: The largest  value of "j * K" (i.e. the largest  value of the inner scaled iv) plus 1, an int64_t value
//     (Q-lo):    Q_lo = AddL(P_lo, Q), an int64_t value
//     (Q-hi):    Q_hi = AddL(P_hi, Q), an int64_t value
//     (R0):      R is an int64_t value such that R >= 0
//     (Q-lo-hi): 0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
//     (LHS):     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
// and define the additional variables
//     (JI):      j is the inner iv, an int32_t value (actually further clamped by the possible values of the inner iv)
//     (QL):      Q is an int64_t value
//     (L-clamp): L_clamp = MaxL(Q_lo, 0)
//     (H-clamp): H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
//     (R-clamp): R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
// and our target int range check as
//     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp, L_clamp)))
//
//
// Now that we established our conditions and definitions, we prove that
//     (LHS < 0) == (RHS < 0)
// which means that we can safely replace the long range check (LHS) with the int range check (RHS).
//
//
// Proof
// =====
// Before starting with the proof, we start with some definitions and lemmas relevant for the proof.
//
// Definitions
// ===========
// Given x, y being int64_t values, we have:
// (CmpL-SL):  CmpL(x, y)  = Cmp(SL(x), SL(y))
// (CmpUL-UL): CmpUL(x, y) = Cmp(UL(x), UL(y))
//
// Given x, y being int64_t values with x < 0 and y >= 0:
// (CmpUL-gt): CmpUL(x, y) > 0
//
// Given x being an int32_t value:
// (CmpU-gte-zero): CmpU(x, 0) >= 0
//
// When the following AddL/SubL do not overflow, then:
// (AddL-SL-no-overflow): SL(AddL(x, y)) = SL(x) + SL(y)
// (SubL-UL-no-overflow): UL(SubL(x, y)) = UL(x) - UL(y)
//
// When x, y < 0, then
// (SubL-no-overflow): SubL(x, y) does not overflow the long signed domain
//
// No-Overflow-Lemmas
// ==================
// SubL-pos-no-overflow
// --------------------
// When x, y >= 0, both being int64_t values, then
//     SubL(x, y)
// does not overflow the long signed domain.
//
// Proof:
// max_jlong >= SL(x) - 0
//           >  SL(x) - 1
//           >  ...
//           >  SL(x) - max_jlong
//           > min_jlong
//
// We refer to this lemma with (SubL-pos-no-overflow).
//
// AddL-no-overflow
// ----------------
// When x <= 0 and y >= 0, both being int64_t values, then
//     AddL(x, y)
// does not overflow the long signed domain.
//
// Proof:
// min_jlong <= SL(x) + 0
//           <  SL(x) + 1
//           <  ...
//           <  SL(x) + max_jlong
//           <= max_jlong
//
// We refer to this lemma with (AddL-no-overflow).
//
// Lemma 1
// =======
// For x being an int64_t value such that min_jint <= x <= max_jint
//     x = ConvI2L(ConvL2I(x))
//
// Proof:
// If 0 <= x <= max_jint, the upper 33 bits of x are 0s.
// ConvL2I(x) truncates 32 bits, leaving a value with the highest bit being 0.
// ConvI2L(ConvL2I(x)) signed extends this value, filling the 32 upper bits of the result with 0.
// As a result, x and ConvI2L(ConvL2I(x)) have the same 32 lower bits, and their 32 upper bits are all 0,
// which means x == ConvI2L(ConvL2I(x)).
//
// Otherwise, min_jint <= x < 0, the upper 33 bits of x are 1s.
// ConvL2I(x) truncates 32 bits, leaving a value with the highest bit being 1.
// ConvI2L(ConvL2I(x)) signed extends this value, filling the 32 upper bits of the result with 1.
// As a result, x and ConvI2L(ConvL2I(x)) have the same 32 lower bits, and their 32 upper bits are all 1, which means x == ConvI2L(ConvL2I(x))
//
// Lemma 2
// =======
// Fox x being an int32_t value
//     x = ConvL2I(ConvI2L(x))
//
// Proof:
// ConvL2I(ConvI2L(x)) extends x with 32 bits, then truncates those without touching the 32 lower bits. As a result, x == ConvL2I(ConvI2L(x))
//
// Lemma 3
// =======
// For x, y being int32_t values
// CmpU(x, y) = CmpUL(ConvI2L(x), ConvI2L(y))
//
// Proof:
// This is because
//     UL(ConvI2L(0)) < UL(ConvI2L(1)) < UL(ConvI2L(2)) < ... < UL(ConvI2L(max_jint))
//                    < UL(ConvI2L(min_jint)) < ... < UL(ConvI2L(-1))
// is the same ordering as
//     UI(0) < UI(1) < UI(2) < ... < UI(max_jint) < UI(min_jint) < ... < UI(-1)
//
// Lemma 4
// =======
// For x, y being int64_t values
// ConvL2I(AddL/SubL/MulL(x, y)) == AddI/SubI/MulI(ConvL2I(x), ConvL2I(y))
//
// Proof:
// UI(ConvL2I(AddL(x, y))) == UL(AddL(x, y)) mod 2^32                        (because UI(ConvL2I(v)) == UL(v) mod 2^32)
//                         == ((UL(x) + UL(y)) mod 2^64) mod 2^32            (because UL(AddL(u, v)) == (UL(u) + UL(v)) mod 2^64)
//                         == (UL(x) + UL(y)) mod 2^32                       (because (v mod 2^64) mod 2^32 == v mod 2^32)
//                         == ((UL(x) mod 2^32) + (UL(y) mod 2^32)) mod 2^32 (because (u + v) mod 2^32 == ((u mod 2^32) + (v mod 2^32)) mod 2^32)
//                         == (UI(ConvL2I(x)) + UI(ConvL2I(y))) mod 2^32     (because UI(ConvL2I(v)) == UL(v) mod 2^32)
//                         == UI(AddI(ConvL2I(x), ConvL2I(y)))               (because UI(AddI(u, v)) == (UI(u) + UI(v)) mod 2^32)
//
// Which means ConvL2I(AddL(x, y)) == AddI(ConvL2I(x), ConvL2I(y)) (because UI(u) == UI(v) necessarily implies u == v)
//
// Lemma 5
// =======
// For x, y, z being int64_t values such that AddL(x, z) and AddL(y, z) do not under-/overflow the signed long domain.
//     CmpL(x, y) == CmpL(AddL(x, z), AddL(y, z))
//
// Proof:
// This means that:
//     CmpL(AddL(x, z), AddL(y, z)) = Cmp(SL(AddL(x, z)), SL(AddL(y, z)) (apply (CmpL-SL))
//                                  = Cmp(SL(x) + SL(z), SL(y) + SL(z))  (apply (AddL-SL-no-overflow)))
//                                  = Cmp(S(x), S(y))                    (because Cmp(u + t, v + t) == Cmp(u, v))
//                                  = CmpL(x, z)                         (apply (CmpL-SL))
//
// Lemma 6
// =======
// For x, y, z being int64_t values such that SubL(x, z) and SubL(y, z) do not under-/overflow the unsigned long domain
//     CmpUL(x, y) == CmpUL(SubL(x, z), SubL(y, z))
//
// Proof:
// This means that:
//     CmpUL(SubL(x, z), SubL(y, z)) = Cmp(UL(SubL(x, z)), UL(SubL(y, z))) (apply (CmpL-SL))
//                                   = Cmp(U(x) - U(z), U(y) - U(z))       (apply (SubL-UL-no-overflow))
//                                   = Cmp(U(x), U(y))                     (because Cmp(u - t, v - t) == Cmp(u, v))
//                                   = CmpUL(x, y)                         (apply (CmpL-SL))
//
// Lemma 7
// =======
// For x, y, z being int64_t values such that x < y, y >= 0, z >= 0
//     CmpUL(x, z) = CmpUL(x, MinL(y, z))
//
// Proof:
// If y > z (trivial):
//     CmpUL(x, z) = CmpUL(x, MinL(y, z))
//                 = CmpUL(x, z)
//
// If y <= z:
//     CmpUL(x, z) = CmpUL(x, MinL(y, z))
//                 = CmpUL(x, y)
//
// We now show that for all x, the above equation is true.
//
// Case x >= 0:
// From all case assumptions, we have:
//     0 <=  x <  y <=  z
// We can directly convert to unsigned
//     0 <=u x <u y <=u z
// Therefore
//     x <u z
// and
//     x <u y
// and therefore the comparisons have the same results:
//     CmpUL(x, z) = CmpUL(x, y)
//
// Case x < 0:
// From all case assumptions, we have:
//     x < 0 <= y <= z
// We can convert to unsigned
//     0 <=u y <=u z <u x
// Therefore
//     y <u x
// and
//     z <u x
// and therefore the comparisons have the same results:
//     CmpUL(x, z) = CmpUL(x, y)
//
//
// Now that we have established some definitions and lemmas, we can prove that
//     (LHS < 0) == (RHS < 0)
// for given Q_lo and Q_hi int64_t values
//
//
// Proof: (LHS < 0) == (RHS < 0)
// =============================
// From (Q-lo-hi)
//     0 < SubL(Q_hi, Q_lo) <= max_jint
// we have 4 cases for Q_hi and Q_lo
// - 1. Q_lo, Q_hi <= 0
// - 2. Q_lo < 0 < Q_hi
// - 3. Q_lo, Q_hi >= 0
// - 4. Q_hi < 0 < Q_lo
// for which we all need to show that
//     (LHS < 0) == (RHS < 0)
//
// Case 1 and 3 can actually be improved:
//     Case 1: Q_lo, Q_hi <= 0  ->  Q_lo < Q_hi <= 0
//     Case 3: Q_lo, Q_hi >= 0  ->  0 <= Q_lo < Q_hi
//
// Proof by Contradiction:
// If Q_lo = Q_hi:
//     SubL(Q_hi, Q_lo) = SubL(Q_hi, Q_hi) = 0
// which violates (Q-lo-hi)
//     0 < SubL(Q_hi, Q_lo) <= max_jint
//
// If Q_lo > Q_hi:
//     Case 1: Q_hi < Q_lo <= 0
//     Case 3: 0 <= Q_hi < Q_lo
// then
//     min_jlong <= SubL(Q_hi, Q_lo) < 0
// in both cases which violates (Q-lo-hi)
//
//
// We use the improved cases 1 and 3 in the following when proving
//     (LHS < 0) == (RHS < 0)
// for all 4 cases for Q_hi and Q_lo:
//
//
// Case 1: Q_lo < Q_hi <= 0
// ========================
// We can simplify the given clamp values:
// L_clamp = MaxL(Q_lo, 0)
//         = 0
// H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
//         = Q_hi
// R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
//         = MaxL(MinL(R, Q_hi   ), 0)
//         = MaxL(Q_hi, 0) (because R >= 0, Q_hi < 0)
//         = 0             (because Q_hi < 0)
//
//
// From (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo)
// together with Q_lo < 0 (Case 1), we see that
//     AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),    Q_lo)
//          ---------------- >= 0 ------------------  --- < 0 ---
// and
//     AddL(SubL(Q_hi, Q_lo),    Q_lo)
//          ----- > 0 -----   --- < 0 ---
// both cannot not overflow the signed long domain (1-no-overflow) due to (AddL-no-overflow).
//
// The form (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// can also be written as
//     CmpL(     SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),             SubL(Q_hi, Q_lo))        < 0
// with (1-no-overflow), we can apply Lemma 5 and add Q_lo to both sides
//     CmpL(AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo), AddL(SubL(Q_hi, Q_lo), Q_lo)) < 0
// cancel out the Q_lo terms
//     CmpL(          AddL(MulL(ConvI2L(j), K), Q),                         Q_hi)               < 0
// and with (Case 1) see that
//     AddL(MulL(ConvI2L(j), K), Q) < Q_hi <= 0    (1a)
//
// From (1a), we know that
//     a = AddL(MulL(ConvI2L(j), K), Q) < 0
// and from (R0) that
//     b = R >= 0
// which satisfies (CmpUL-gt) and we can conclude that
//     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q),       R)     > 0
//                 ----------- = a -----------    --- = b ---
//
// Inserting the simplified L_clamp and R_clamp from above, we get for RHS
//     RHS == CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp, L_clamp)))
//         == CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, 0))),       ConvL2I(SubL(0, 0)))
//         == CmpU(AddI(MulI(j, K), ConvL2I(     Q   )),        0)
//         == CmpU(c                                   ,        0)
//         >= 0     (apply (CmpU-gte-zero))
//
//
// We showed that
//     LHS > 0
// and
//     RHS >= 0
// and therefore proved that
//     (LHS < 0) == (RHS < 0) == false
//
//
// Case 2: Q_lo < 0 < Q_hi
// =======================
// We can simplify the given clamp values:
// L_clamp = MaxL(Q_lo, 0)
//         = 0
// H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
//         = Q_hi
// R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
//         = MaxL(MinL(R, Q_hi   ), 0)
//         = MinL(R, Q_hi) (because R, Q_hi >= 0)
//
//
// Looking at (Case 2):
//     Q_hi > 0 > Q_lo
// we have a constrained positive difference
//     0 < SL(Q_hi) - SL(Q_lo)
//       <= max_jlong + (-min_jlong)
//       =  (2 * max_jlong) + 1
//       =  2^64 - 1
//
// If
//     0 < SL(Q_hi) - SL(Q_lo) <= max_jlong
// then we don't have an overflow of SubL(Q_hi, Q_lo).
//
// If
//     max_jlong < SL(Q_hi) - SL(Q_lo) <= 2^64 - 1
// then SubL(Q_hi, Q_lo) leads to exactly one overflow. The result is always negative:
//     SubL(Q_hi, Q_lo) = TruncL(SL(Q_hi) - SL(Q_lo)) = SL(Q_hi) - SL(Q_lo) - 2^64 < 0
// This case is impossible as it violates (Q-lo-hi)
//     0 < SubL(Q_hi, Q_lo)
// We conclude that SubL(Q_hi, Q_lo) does not overflow the signed long domain (2a-no-overflow).
//
//
// From (Q-lo-hi) and (2a-no-overflow), we get
//     max_jint >=    SubL(Q_hi, Q_lo)
//               = SL(SubL(Q_hi, Q_lo))
//               = SL(Q_hi) - SL(Q_lo)    (2a)
//
// Moreover, from (Case 2), we get
//        Q_hi  > 0
//     SL(Q_hi) > 0    (2b)
// and
//        Q_lo  < 0
//     SL(Q_lo) < 0    (2c)
//
// It follows for Q_lo
//     SL(Q_lo) =  SL(Q_hi) - (SL(Q_hi) - SL(Q_lo))
//              >  0        - (SL(Q_hi) - SL(Q_lo))    (apply (2b))
//              >= 0        - max_jint                 (apply (2a))
//              =            -max_jint
// and as a result
//     Q_lo > -max_jint    (2e)
//
// It follows for Q_hi
//     SL(Q_hi) = (SL(Q_hi) - SL(Q_lo)) + SL(Q_lo)
//              <= max_jint +             SL(Q_lo)     (apply (2a))
//               < max_jint                            (apply (2c))
// and as a result
//     Q_hi < max_jint     (2f)
//
// With (2e) (2f), and (Case 2), we see that Q_lo and Q_hi fit into the 32-bit integer range:
//     -max_jint < Q_lo < 0 < Q_hi < max_jint    (2g)
//
//
// From (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// together with Q_lo < 0 (Case 2), we see that neither adding Q_lo to the left side
//     AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),    Q_lo)
//          ---------------- >= 0 ------------------  --- < 0 ---
// nor to the right side
//     AddL(SubL(Q_hi, Q_lo),    Q_lo)
//          ----- > 0 -----   --- < 0 ---
// can overflow the signed long domain (2b-no-overflow).
//
//
// The form (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// can also be written as
//     CmpL(     SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),             SubL(Q_hi, Q_lo))        < 0
// with (2b-no-overflow), we can apply Lemma 5 to add Q_lo
//     CmpL(AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo), AddL(SubL(Q_hi, Q_lo), Q_lo)) < 0
// cancel out the Q_lo terms
//     CmpL(          AddL(MulL(ConvI2L(j), K), Q),                         Q_hi)               < 0
// and with (Case 2) and (2f) see that
//     AddL(MulL(ConvI2L(j), K), Q) < Q_hi < max_jint    (2h)
//
//
// From (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo)
// we see that neither adding Q_lo to the left side
//     AddL(0, Q_lo) = Q_lo
// nor to the right side (already shown with (2b-no-overflow))
//     AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo)
// can overflow the signed long domain (2c-no-overflow).
//
//
// The form (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// can also be written as
//     CmpL(     0,             SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo))        <= 0
// with (2c-no-overflow), we can apply Lemma 5 to add Q_lo
//     CmpL(AddL(0, Q_lo), AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo)) <= 0
// cancel out the Q_lo terms and simplify
//     CmpL(        Q_lo , AddL(          MulL(ConvI2L(j), K), Q))               <= 0
// and with (Case 2) and (2e) see that
//     AddL(MulL(ConvI2L(j), K), Q) >= Q_lo > -max_jint    (2i)
//
//
// Putting (2h) and (2i) together, we see that the AddL actually fits into the 32-bit integer range
//    -max_jint < Q_lo <= AddL(MulL(ConvI2L(j), K), Q) < Q_hi < max_jint    (2j)
//
// With (2j) and (R0), we also conclude
//     -max_jint < MinL(Q_hi, R) < max_jint    (2k)
//
// We notice with
//     (2h):     x = AddL(MulL(ConvI2L(j), K), Q) < Q_hi
//     (Case 2): y = Q_hi > 0
//     (R0):     z = R >= 0
// that Lemma 7 can be applied
//     LHS = CmpUL(                AddL(MulL(ConvI2L(j),  K),          Q),                                        R)
//                                 ------------------ x -----------------                                      -- z --
//         = CmpUL(                AddL(MulL(ConvI2L(j),  K),          Q),                        MinL(Q_hi,      R))
//                                 ------------------ x -----------------                             -- y --  -- z --
// apply Lemma 1 to add ConvI2L-ConvL2I to both sides of CmpUL because they both fit into an int32_t ((2j) and (2k))
//     LHS = CmpUL(ConvI2L(ConvL2I(AddL(MulL(ConvI2L(j),  K),          Q))),      ConvI2L(ConvL2I(MinL(Q_hi, R))))
// apply Lemma 3 to transform to CmpU because both sides of CmpUL are int32_t values
//         = CmpU (        ConvL2I(AddL(MulL(ConvI2L(j),  K),          Q)) ,              ConvL2I(MinL(Q_hi, R))
// apply Lemma 4 twice to move the ConvL2I inwards
//         = CmpU (   AddI(ConvL2I(     MulL(ConvI2L(j),  K)),         ConvL2I(Q)),       ConvL2I(MinL(Q_hi, R)))
//         = CmpU (   AddI(MulI(     ConvL2I(ConvI2L(j)), ConvL2I(K)), ConvL2I(Q)),       ConvL2I(MinL(Q_hi, R)))
// apply Lemma 2 to remove the ConvL2I-ConvI2L due to (JI) and simplify K due to (KI)
//         = CmpU (   AddI(MulI(     j,                   K),          ConvL2I(Q)),       ConvL2I(MinL(Q_hi, R)))
// we now add a minus 0 on Q and MinL()
//         = CmpU(    AddI(MulI(     j,                   K), ConvL2I(SubL(Q, 0))),       ConvL2I(SubL(MinL(Q_hi, R), 0)))
// and eventually insert the simplified L_clamp and R_clamp values
//         = CmpU(    AddI(MulI(     j,                   K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp,       L_clamp)))
// which is equivalent to the definition of RHS
//
//
// We proved that
//     LHS = RHS
// and thus
//     (LHS < 0) == (RHS < 0)
//
//
// Case 3: 0 <= Q_lo < Q_hi
// ========================
// We can simplify the given clamp values:
// L_clamp = MaxL(Q_lo, 0)
//         = Q_lo
// H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
//         = Q_hi
// R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
//         = MaxL(MinL(R, Q_hi), Q_lo)
//
// RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp,                   L_clamp)))
//     = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))),    ConvL2I(SubL(MaxL(MinL(R, Q_hi), Q_lo), Q_lo)))
//
// Let's first look at both SubL of (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
//
// We see with (SubL-pos-no-overflow) and (Case 3) that
//     SubL(Q_hi, Q_lo)
// does not overflow the signed long domain. Therefore, adding
//     Q_lo >= 0    (from Case 3)
// to the right side
//     AddL(SubL(Q_hi, Q_lo), Q_lo) = Q_hi
// does not overflow the signed long domain and therefore adding
//     Q_lo >= 0    (from Case 3)
// to the left side SubL
//     AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) Q_lo) < AddL(SubL(Q_hi, Q_lo), Q_lo)
// also does not overflow the signed long domain (3a-no-overflow).
//
//
// The form (Q-lo-hi)
//    0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// can also be written as
//     CmpL(     SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),             SubL(Q_hi, Q_lo))        < 0
// with (3a-no-overflow), we can apply Lemma 5 and add Q_lo to both sides without overflow
//     CmpL(AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo), AddL(SubL(Q_hi, Q_lo), Q_lo)) < 0
// cancel out the Q_lo terms
//     CmpL(          AddL(MulL(ConvI2L(j), K), Q),                         Q_hi)               < 0
// and see that
//     AddL(MulL(ConvI2L(j), K), Q) < Q_hi    (3a)
//
//
// From (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo)
// we see that neither adding Q_lo to the left side
//     AddL(0, Q_lo) = Q_lo
// nor to the right side (3a-no-overflow)
//     AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo)
// can overflow the signed long domain (3b-no-overflow).
//
//
// The form (Q-lo-hi)
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) < SubL(Q_hi, Q_lo) <= max_jint
// can also be written as
//     CmpL(     0,             SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo))        <= 0
// with (3b-no-overflow), we can apply Lemma 5 and add Q_lo to both sides without overflow
//     CmpL(AddL(0, Q_lo), AddL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), Q_lo)) <= 0
// cancel out the Q_lo terms and simplify
//     CmpL(        Q_lo , AddL(          MulL(ConvI2L(j), K), Q))               <= 0
// and seee that
//     AddL(MulL(ConvI2L(j), K), Q) >= Q_lo    (3b)
//
//
// Putting (3a) and (3b) together, we see that
//     0 <= Q_lo <= AddL(MulL(ConvI2L(j), K), Q) < Q_hi    (3c)
//
// Looking at the definition of LHS
//     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
// we have 3 cases for R with respect to Q_lo and Q_hi:
//     3-R1: 0 <= R <= Q_lo
//     3-R2: 0 <= Q_lo < R < Q_hi
//     3-R3: 0 <= Q_lo < Q_hi <= R
//
// We need to prove for all three cases that (LHS < 0) == (RHS < 0)
//
// 3-R1: 0 <= R <= Q_lo
// --------------------
// Combining (3-R1) and (3c), we have
//     0 <= R <= Q_lo <= AddL(MulL(ConvI2L(j), K), Q) < Q_hi
// and conclude
//     LHS =  CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
//         >= 0
//
// From the definition of RHS
//     RHS =  CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(MinL(R, Q_hi), Q_lo), Q_lo)))
// we know from (3-R1) that R < Q_hi:
//     RHS =  CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(     R       , Q_lo), Q_lo)))
// and R <= Q_lo:
//     RHS =  CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(                    Q_lo , Q_lo)))
//         =  CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), 0)
//         =  CmpU(c                                       , 0)
//         >= 0     (apply (CmpU-gte-zero))
//
//
// We showed that
//     LHS >= 0
// and
//     RHS >= 0
// and therefore proved that
//     (LHS < 0) == (RHS < 0) == false
//
//
// 3-R2: 0 <= Q_lo < R < Q_hi
// --------------------------
// From (Q-lo-hi)
//     0 <=                SubL(Q_hi, Q_lo) <= max_jint
// and (3-R2), we see that subtracting Q_lo from R
//     0 < SubL(R, Q_lo) < SubL(Q_hi, Q_lo) <= max_jint    (3d)
// does not overflow the unsigned long domain (3-R2a-no-overflow).
//
// Further, we know from (3c)
//     0 <= Q_lo <=                                     AddL(MulL(ConvI2L(j), K), Q)
// that subtracting Q_lo
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) <= AddL(MulL(ConvI2L(j), K), Q)
// does also not overflow the unsigned long domain (3-R2b-no-overflow).
//
// We can now apply several lemmas and transformations to show the equivalence of LHS and RHS
//     LHS = CmpUL(                     AddL(MulL(ConvI2L(j),  K), Q),                                            R)
// apply Lemma 6 to add SubL to both sides because both SubL do not overflow ((3-R2a-no-overflow) and (3-R2b-no-overflow))
//     LHS = CmpUL(                SubL(AddL(MulL(ConvI2L(j),  K), Q), Q_lo),                                SubL(R, Q_lo))
// apply Lemma 1 to add ConvI2L-ConvL2I because both sides of CmpUL are int32_t values ((Q-lo-hi) + (3d))
//     LHS = CmpUL(ConvI2L(ConvL2I(SubL(AddL(MulL(ConvI2L(j),  K), Q), Q_lo)), ConvI2L(              ConvL2I(SubL(R, Q_lo)))))
// apply Lemma 3 to transform to CmpU because both sides of CmpUL are int32_t values
//     LHS = CmpU (ConvL2I(        SubL(AddL(MulL(ConvI2L(j),  K), Q), Q_lo)),                       ConvL2I(SubL(R, Q_lo)))
// apply Lemma 4 twice to move the ConvL2I inwards
//     LHS = CmpU (AddI(ConvL2I(             MulL(ConvI2L(j),  K        )), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(R, Q_lo)))
//         = CmpU (AddI(MulI(ConvL2I(             ConvI2L(j)), ConvL2I(K)), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(R, Q_lo)))
// apply Lemma 2 to remove the ConvL2I-ConvI2L due to (JI) and simplify K due to (KI)
//     LHS = CmpU (AddI(MulI(                             j,   K),          ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(R, Q_lo)))
// and space it differently
//     LHS = CmpU (AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(          R              , Q_lo)))
// apply R > Q_lo (3-R2) to add an equivalent MaxL for R
//     LHS = CmpU (AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(     R       , Q_lo), Q_lo)))
// apply R < Q_hi (3-R2) to add an equivlanet MinL for R
//     LHS = CmpU (AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(MinL(R, Q_hi), Q_lo), Q_lo)))
// which is equivalent to the definition of RHS
//
//
// We proved that
//     LHS = RHS
// and thus
//     (LHS < 0) == (RHS < 0)
//
//
// 3-R3: 0 <= Q_lo < Q_hi <= R
// --------------------------
// From (3-R3) and (3c), we know that
//     0 <= AddL(MulL(ConvI2L(j), K), Q) < Q_hi <= R
//     0 <= AddL(MulL(ConvI2L(j), K), Q) <         R
// and therefore
//     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
//         < 0
//
//
// From the definition of
//     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(MinL(R, Q_hi), Q_lo), Q_lo)))
// we know from (3-R3) that R >= Q_hi:
//     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(MaxL(        Q_hi,  Q_lo), Q_lo)))
// and Q_lo < Q_hi:
//     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(             Q_hi,         Q_lo)))
// apply Lemma 2 to j due to (JI)
//     RHS = CmpU(AddI(MulI(ConvL2I(ConvI2L(j)), K),        ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(Q_hi, Q_lo)))
// apply Lemma 4 twice to move the ConvL2I outwards
//     RHS = CmpU(AddI(ConvL2I(MulL(ConvI2L(j), K)),        ConvL2I(SubL(Q, Q_lo))), ConvL2I(SubL(Q_hi, Q_lo)))
//           CmpU(ConvL2I(AddL(MulL(ConvI2L(j), K),             SubL(Q,     Q_lo))), ConvL2I(SubL(Q_hi, Q_lo)))
//                             ------- x --------                 -- y --  -- z --
// reassociated AddL/SubL
//     AddL(x, SubL(y, z)) = SubL(AddL(x, y), z)
// and space it differently as
//     RHS = CmpU (ConvL2I(        SubL(AddL(MulL(ConvI2L(j), K),  Q),   Q_lo)),  ConvL2I(        SubL(Q_hi, Q_lo)))
//                                           ------- x -------- -- y -- -- z --
// apply Lemma 3 to transform to CmpUL form because both sides are int32_t values due to (Q-lo-hi)
//     RHS = CmpUL(ConvI2L(ConvL2I(SubL(AddL(MulL(ConvI2L(j), K),  Q),   Q_lo))), ConvI2L(ConvL2I(SubL(Q_hi, Q_lo))))
// apply Lemma 1 to remove both ConvI2L-ConvL2I because the inner values are int32_t due to (Q-lo-hi)
//     RHS = CmpUL(                SubL(AddL(MulL(ConvI2L(j), K),  Q),   Q_lo),                   SubL(Q_hi, Q_lo))
// and see with (Q-lo-hi) that
//     RHS < 0
//
// We showed that
//     LHS < 0
// and
//     RHS < 0
// and therefore proved that
//     (LHS < 0) == (RHS < 0) == true
//
//
// Case 4: Q_hi < 0 < Q_lo
// =======================
// We can simplify the given clamp values:
// L_clamp = MaxL(Q_lo, 0)
//         = Q_lo
// H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
//         = max_jlong
// R_clamp = MaxL(MinL(R, H_clamp),   L_clamp)
//         = MaxL(MinL(R, max_jlong), Q_lo)
//         = MaxL(R, Q_lo)    (because R <= max_jlong (R0))
//
// And insert them into the definition of
//     RHS = CmpU(AddI(MulI(                j,   K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp,       L_clamp)))
//         = CmpU(AddI(MulI(                j,   K), ConvL2I(SubL(Q, Q_lo)),     ConvL2I(SubL(MaxL(R, Q_lo), Q_lo))))
// apply Lemma 2 to add ConvL2I-ConvI2L due to (JI)
//     RHS = CmpU(AddI(MulI(ConvL2I(ConvI2L(j)), K), ConvL2I(SubL(Q, Q_lo)),     ConvL2I(SubL(MaxL(R, Q_lo), Q_lo)))
// apply Lemma 4 twice to move the ConvL2I outwards:
//     RHS = CmpU(AddI(ConvL2I(MulL(ConvI2L(j), K)), ConvL2I(SubL(Q, Q_lo)),     ConvL2I(SubL(MaxL(R, Q_lo), Q_lo)))
//         = CmpU(ConvL2I(AddL(MulL(ConvI2L(j), K),      SubL(Q,     Q_lo))),    ConvL2I(SubL(MaxL(R, Q_lo), Q_lo)))
//                             ------- x --------          -- y --  -- z --
// reassociate AddL/SubL
//     AddL(x, SubL(y, z)) = SubL(AddL(x, y), z)
// and space it differently as
//     RHS = CmpU(ConvL2I(         SubL(AddL(MulL(ConvI2L(j), K),     Q),    Q_lo)),  C onvL2I(SubL(MaxL(R, Q_lo), Q_lo)))
//                                           ------- x --------    -- y --  -- z --
// apply Lemma 3 to transform to CmpUL form because both sides are int32_t values with ConvL2I
//     RHS = CmpUL(ConvI2L(ConvL2I(SubL(AddL(MulL(ConvI2L(j), K),     Q),    Q_lo))), ConvI2L(ConvL2I(SubL(MaxL(R, Q_lo), Q_lo))))
// apply Lemma 1 to remove the left ConvI2L-ConvL2I because the inner value is int32_t due to (Q-lo-hi)
//     RHS = CmpUL(                SubL(AddL(MulL(ConvI2L(j), K),     Q),    Q_lo),   ConvI2L(ConvL2I(SubL(MaxL(R, Q_lo), Q_lo))))
//
//
// To remove the right-side ConvI2L-ConvL2I, we first need to show that
//     SubL(MaxL(R, Q_lo), Q_lo)
// is an int32_t value
//
// SubL is an int32_t
// ------------------
// (Case 4)
//     Q_hi < 0 < Q_lo
// is equivalent to
//     0 <u Q_lo <=u max_jlong <u Q_hi    (4a)
//
// It follows that
//     UL(Q_hi) - UL(Q_lo) >u 0
// does not overflow the unsigned long domain and thus
//     UL(Q_hi) - UL(Q_lo) = UL(SubL(Q_hi, Q_lo))    (4b)
//
// It also follows that
//        Q_hi u> max_jlong
//     UL(Q_hi) > max_jlong    (4c)
//
// From (R0)
//     0 <= R    <= max_jlong
// and (Case 4)
//     0 <= Q_lo <= max_jlong
// we see that
//     0 <= MaxL(R, Q_lo) <= max_jlong    (4d)
//
// We notice that
//     0 < Q_lo <= MaxL(R, Q_lo)
// which means that
//     0 <= SubL(MaxL(R, Q_lo), Q_lo)
// does not overflow the unsigned long domain (4b-no-overflow)
//
//
// With (4b-no-overflow), we get
//     0 <= SubL(MaxL(R, Q_lo), Q_lo)
//       =  UL(SubL(MaxL(R, Q_lo), Q_lo))
//       =  UL(MaxL(R, Q_lo)) - UL(Q_lo)
//       <= max_jlong - UL(Q_lo)   (apply (4d))
//       <  UL(Q_hi)  - UL(Q_lo)   (apply (4c))
//       =  UL(SubL(Q_hi, Q_lo))   (apply (4b))
//       <= UL(max_jint)           (apply (Q-lo-hi))
//       =     max_jint
// and thus showed that
//       0 <= SubL(MaxL(R, Q_lo), Q_lo) < max_jint    (4e)
// indeed fits into an int32_t.
//
//
// Thus, we can apply Lemma 1 to remove the second ConvI2L-ConvL2I as well
//     RHS = CmpUL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), ConvI2L(ConvL2I(SubL(MaxL(R, Q_lo), Q_lo))))
//     RHS = CmpUL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo),                 SubL(MaxL(R, Q_lo), Q_lo))
//
// We now want to remove the SubL on both sides with Lemma 6. We already showed with (4e) that the right SubL does
// not overflow. Which leaves us by showing that the left SubL does not overflow.
//
//
// No Overflow of Left SubL
// ------------------------
// Consider the subtraction
//     UL(x - Q_lo)
// which only overflows if
//     x <u Q_lo
// Assume such an overflow. We know from (4a)
//     0 <u Q_lo <u= max_jlong
// and thus
//     0 <=u x <u Q_lo <=u max_jlong
// which is the same as
//     0 <=  x <  Q_lo <=  max_jlong
// because both are in the non-negative signed long range. Therefore,
//     SubL(x, Q_lo) < 0    (4f)
//
// From (Q-lo-hi), we know that
//     0 <= SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo)
// which is a contradiction to (4f) when setting
//     x = AddL(MulL(ConvI2L(j), K), Q).
//
// By contraposition, we conclude that SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) cannot overflow (4c-no-overflow).
//
//
// We showed that both SubL of the RHS expression
//     RHS = CmpUL(SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo), SubL(MaxL(R, Q_lo), Q_lo))
// do not overflow which allows us to remove the SubL with Lemma 6
//     RHS = CmpUL(     AddL(MulL(ConvI2L(j), K), Q),             MaxL(R, Q_lo))    (4g)
//
// We have two cases for R with respect to Q_lo:
//     4-R1: R >= Q_lo
//     4-R2: R < Q_lo
//
// We need to prove for both cases that (LHS < 0) == (RHS < 0)
//
// 4-R1: R >= Q_lo
// ---------------
// Starting from (4g)
//     RHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), MaxL(R, Q_lo))
//         = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
//         = LHS
//
// which implies (LHS < 0) == (RHS < 0)
//
// 4-R2: R < Q_lo
// ---------------
// Starting from (4g)
//     RHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), MaxL(R, Q_lo))
//         = CmpUL(AddL(MulL(ConvI2L(j), K), Q), Q_lo)
//
// From (4c-no-overflow), we know, that
//     SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo)
// does not overflow and with (Q-lo-hi)
//     0 <  SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) <  max_jint
// it follows that
//     0 <u SubL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) <u max_jint
// which means that
//     AddL(MulL(ConvI2L(j), K), Q) >=u Q_lo    (4h)
// must hold and therefore
//     RHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), Q_lo) >= 0
//
// From (4-R2) and (R0) we know
//     0 <= R < Q_lo
// which is the same as
//     R <u Q_lo
//
// Using (4h), we get
//     R <u Q_lo <=u AddL(MulL(ConvI2L(j), K), Q)    (4i)
//
// and finally with (4i)
//     LHS =  CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
//         > 0
//
// We showed that
//     LHS > 0
// and
//     RHS >= 0
// and therefore proved that
//     (LHS < 0) == (RHS < 0) == false
//
// We proved that the transformation is valid under the stated pre-conditions.
void PhaseIdealLoop::transform_long_range_checks(int stride_con, const Node_List<IfProjNode>& range_checks, Node* outer_phi,
                                                 Node* inner_iters_actual_int, Node* inner_phi,
                                                 Node* iv_add, LoopNode* inner_head) {
  Node* long_zero = longcon(0);
  Node* int_zero = intcon(0);
  Node* long_one = longcon(1);
  Node* int_stride = intcon(checked_cast<int>(stride_con));

  for (uint i = 0; i < range_checks.size(); i++) {
    IfProjNode* proj = range_checks.at(i);
    RangeCheckNode* rc = proj->in(0)->as_RangeCheck();
    jlong scale = 0;
    Node* offset = nullptr;
    Node* rc_bol = rc->in(1);
    Node* rc_cmp = rc_bol->in(1);
    if (rc_cmp->Opcode() == Op_CmpU) {
      // could be shared and have already been taken care of
      continue;
    }
    bool ok = is_scaled_iv_plus_offset(rc_cmp->in(1), iv_add, T_LONG, &scale, &offset);
    assert(ok, "inconsistent: was tested before");
    // Because is_scaled_iv_plus_offset is successful, we know that
    // rc_cmp->in(1) is semantically equivalent to either:
    //   AddL(MulL(iv_add,          scale), offset),     if iv_add is long; or
    //   AddL(MulL(ConvI2L(iv_add), scale), offset),     if iv_add is int.
    // See the equivalence proof in PhaseIdealLoop::is_scaled_iv_plus_offset and
    // functions called therein.
    Node* range = rc_cmp->in(2);
    Node* c = rc->in(0);
    Node* entry_control = inner_head->in(LoopNode::EntryControl);

    Node* R = range;
    Node* K = longcon(scale);
    Node* L = offset;
    Node* C = outer_phi;


    // We start from the long range check:
    //     (i * K) + L <u64 R
    // where
    //     i = outer_phi + inner_phi =
    //         C         + j
    // and get
    //     i       * K       + L <u64 R
    //     (C + j) * K       + L <u64 R
    //     (j * K) + (C * K) + L <u64 R
    //               ==== Q ====
    //     (j * K) + Q           <u64 R
    // which matches our definition of (LHS):
    //     LHS = CmpUL(AddL(MulL(ConvI2L(j), K), Q), R)
    // with
    //     Q = (C * K) + L
    //
    // We now define everything needed to get the proven equivalent int range check form (RHS):
    //     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp, L_clamp)))
    //
    // We need to compute:
    // - R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
    // - L_clamp = MaxL(Q_lo, 0)
    // - H_clamp = Q_hi < Q_lo ? max_jlong : Q_hi
    // - Q       = (C * K) + L
    // - Q_lo    = P_lo + Q
    // - Q_hi    = P_hi + Q
    // - P_lo    = The smallest value of "j * K"
    // - P_hi    = The largest  value of "j * K" plus 1

    // Let's start with computing Q_lo and Q_hi from P_lo and P_hi.
    //
    // We first compute the endpoints Q_first and Q_last of the range of values "j * K + Q" that satisfy the long range check.
    //
    // First iteration, j = 0:
    //     Q_first = (j * K) + Q
    //             = (0 * K)   Q
    //             = Q
    //             = (C * K) + L    (def. of Q)
    Node* Q_first = new MulLNode(C, K);
    register_new_node(Q_first, entry_control);
    Q_first = new AddLNode(Q_first, L);
    register_new_node(Q_first, entry_control);

    // Last iteration, j = last, where
    //     last = ((iter_count - 1) * stride + init)
    //          = ( iter_count      * stride + init)                      - stride
    //          = LoopLimitNode(init, limit,                  stride    ) - stride
    //          = LoopLimitNode(0,    inner_iters_actual_int, int_stride) - stride
    // which is used to get
    //     Q_last  = (j * K)    + Q
    //             = (last * K) + Q
    //             = (LoopLimitNode(0, inner_iters_actual_int, int_stride) - stride * K) + Q              (def. of last)
    //             = (LoopLimitNode(0, inner_iters_actual_int, int_stride) - stride * K) + (C * K) + L    (def. of Q)
    //             = (LoopLimitNode(0, inner_iters_actual_int, int_stride) - stride * K) + Q_first        (def. of Q_first)
    Node* last = new LoopLimitNode(this->C, int_zero, inner_iters_actual_int, int_stride);
    register_new_node(last, entry_control);
    last = new SubINode(last, int_stride);
    register_new_node(last, entry_control);
    last = new ConvI2LNode(last);
    register_new_node(last, entry_control);

    Node* Q_last = new MulLNode(last, K);
    register_new_node(Q_last, entry_control);
    Q_last = new AddLNode(Q_last, Q_first);
    register_new_node(Q_last, entry_control);

    // We define Q_lo and Q_hi now from Q_first, Q_last, P_lo, and P_hi:
    //
    // If Q_first < Q_last (which is the case if scale * stride_con > 0):
    //     Q_lo = P_lo  + Q    (def. Q_lo)
    //          = 0 * K + Q    (def. P_lo)
    //          =         Q
    //          = Q_first
    // and
    //     Q_hi = P_hi        + Q     (def. Q_hi)
    //          = last * K + 1 + Q    (def. P_hi)
    //          = last * K + Q + 1
    //          = Q_last      + 1
    // If Q_first > Q_last (which is the case if scale * stride_con < 0):
    //     Q_lo = P_lo    + Q     (def. Q_lo)
    //          = last * K + Q    (def. P_lo)
    //          = Q_last
    // and
    //     Q_hi = P_hi      + Q    (def. Q_hi)
    //          = 0 * K + 1 + Q    (def. P_hi)
    //          = 0 * K + Q + 1
    //          = Q_first   + 1
    Node* Q_lo = Q_first;
    Node* Q_hi = Q_last;
    if (scale * stride_con < 0) {
      swap(Q_lo, Q_hi);
    }

    // Q_lo is now correct. Add plus one to get the correct Q_hi value as defined above as well:
    Q_hi = new AddLNode(Q_hi, long_one);
    register_new_node(Q_hi, entry_control);

    // Let's next define all clamp values:
    //
    // First, we compute
    //    L_clamp = Q_lo < 0 ? 0 : Q_lo
    Node* Q_lo_cmp = new CmpLNode(Q_lo, long_zero);
    register_new_node(Q_lo_cmp, entry_control);
    Node* Q_lo_bool = new BoolNode(Q_lo_cmp, BoolTest::lt);
    register_new_node(Q_lo_bool, entry_control);
    Node* L_clamp = new CMoveLNode(Q_lo_bool, Q_lo, long_zero, TypeLong::LONG);
    register_new_node(L_clamp, entry_control);
    // (This could also be coded bitwise as L_clamp = Q_lo & ~(Q_lo>>63).)

    // Next, we compute
    //     H_clamp = Q_hi< Q_lo ? max_jlong : Q_hi
    Node* max_jlong_long = longcon(max_jlong);
    Node* Q_hi_cmp = new CmpLNode(Q_hi, Q_lo);
    register_new_node(Q_hi_cmp, entry_control);
    Node* Q_hi_bool = new BoolNode(Q_hi_cmp, BoolTest::lt);
    register_new_node(Q_hi_bool, entry_control);
    Node* H_clamp = new CMoveLNode(Q_hi_bool, Q_hi, max_jlong_long, TypeLong::LONG);
    register_new_node(H_clamp, entry_control);
    // (This could also be coded bitwise as H_clamp = ((Q_hi)<<1 | M)>>>1 where M = (Q_hi)>>63 & ~Q_lo>>63.)

    // Finally, we compute
    //     R_clamp = MaxL(MinL(R, H_clamp), L_clamp)
    Node* R_clamp = clamp(R, L_clamp, H_clamp);

    // Now we have everything together to transform the long range check:
    //     (i * K) + L           <u64 R
    // which we rewrote above to (LHS)
    //     (j * K) + Q           <u64 R
    // to an int range check
    //     (j * K) + L2          <u32 R2
    // where we define L2 and R2 in such a way that
    //     (j * K) + Q - L_clamp <u32 R_clamp - L_clamp
    //               ---- L2 ---      ------- R2 ------
    // which matches our definition of (RHS):
    //     RHS = CmpU(AddI(MulI(j, K), ConvL2I(SubL(Q, L_clamp))), ConvL2I(SubL(R_clamp, L_clamp)))

    // Let's start with
    //     R2 = R_clamp                         - L_clamp
    //        = MaxL(MinL(R, H_clamp), L_clamp) - L_clamp
    Node* R2 = new SubLNode(R_clamp, L_clamp);
    register_new_node(R2, entry_control);
    R2 = new ConvL2INode(R2, TypeInt::POS);
    register_new_node(R2, entry_control);

    // Then
    //     L2 = Q       - L_clamp
    //        = Q_first - L_clamp
    Node* L2 = new SubLNode(Q_first, L_clamp);
    register_new_node(L2, entry_control);
    L2 = new ConvL2INode(L2, TypeInt::INT);
    register_new_node(L2, entry_control);

    // And finally put the int range check together:
    //     (j * K) + L2 <u32 R2
    K = intcon(checked_cast<int>(scale));
    Node* scaled_iv = new MulINode(inner_phi, K);
    register_new_node(scaled_iv, c);
    Node* scaled_iv_plus_offset = new AddINode(scaled_iv, L2);
    register_new_node(scaled_iv_plus_offset, c);

    Node* new_rc_cmp = new CmpUNode(scaled_iv_plus_offset, R2);
    register_new_node(new_rc_cmp, c);

    _igvn.replace_input_of(rc_bol, 1, new_rc_cmp);
  }
}

Node* PhaseIdealLoop::clamp(Node* R, Node* L_clamp, Node* H_clamp) {
  Node* min = MinMaxNode::signed_min(R, H_clamp, TypeLong::LONG, _igvn);
  set_subtree_ctrl(min, true);
  Node* max = MinMaxNode::signed_max(L_clamp, min, TypeLong::LONG, _igvn);
  set_subtree_ctrl(max, true);
  return max;
}

LoopNode* PhaseIdealLoop::create_inner_head(IdealLoopTree* loop, BaseCountedLoopNode* head,
                                            IfNode* exit_test) {
  LoopNode* new_inner_head = new LoopNode(head->in(1), head->in(2));
  IfNode* new_inner_exit = new IfNode(exit_test->in(0), exit_test->in(1), exit_test->_prob, exit_test->_fcnt);
  _igvn.register_new_node_with_optimizer(new_inner_head);
  _igvn.register_new_node_with_optimizer(new_inner_exit);
  loop->_body.push(new_inner_head);
  loop->_body.push(new_inner_exit);
  loop->_body.yank(head);
  loop->_body.yank(exit_test);
  set_loop(new_inner_head, loop);
  set_loop(new_inner_exit, loop);
  set_idom(new_inner_head, idom(head), dom_depth(head));
  set_idom(new_inner_exit, idom(exit_test), dom_depth(exit_test));
  replace_node_and_forward_ctrl(head, new_inner_head);
  replace_node_and_forward_ctrl(exit_test, new_inner_exit);
  loop->_head = new_inner_head;
  return new_inner_head;
}

#ifdef ASSERT
void PhaseIdealLoop::check_counted_loop_shape(IdealLoopTree* loop, Node* head, BasicType bt) {
  Node* back_control = loop_exit_control(loop);
  assert(back_control != nullptr, "no back control");

  LoopExitTest exit_test(back_control, loop, this);
  exit_test.build();
  assert(exit_test.is_valid_with_bt(bt), "no exit test");

  LoopIVIncr iv_incr(head, loop);
  iv_incr.build(exit_test.incr());
  assert(iv_incr.is_valid_with_bt(bt), "no incr");

  LoopIVStride stride = LoopIVStride(bt);
  stride.build(iv_incr.incr());
  assert(stride.is_valid(), "no stride");

  PhiNode* phi = loop_iv_phi(stride.xphi(), iv_incr.phi_incr(), head);
  assert(phi != nullptr && phi->in(LoopNode::LoopBackControl) == iv_incr.incr(), "No phi");

  assert(stride.compute_non_zero_stride_con(exit_test.mask(), bt) != 0, "illegal condition");

  assert(exit_test.mask() != BoolTest::ne, "unexpected condition");
  assert(iv_incr.phi_incr() == nullptr, "bad loop shape");
  assert(exit_test.cmp()->in(1) == iv_incr.incr(), "bad exit test shape");

  // Safepoint on backedge not supported
  assert(head->in(LoopNode::LoopBackControl)->Opcode() != Op_SafePoint, "no safepoint on backedge");
}
#endif

void PhaseIdealLoop::LoopExitTest::build() {
  _is_valid = false;

  const Node* iftrue = _back_control;
  uint iftrue_op = iftrue->Opcode();
  Node* iff = iftrue->in(0);
  BoolNode* test = iff->in(1)->as_Bool();
  _mask = test->_test._test;
  _cl_prob = iff->as_If()->_prob;
  if (iftrue_op == Op_IfFalse) {
    _mask = BoolTest(_mask).negate();
    _cl_prob = 1.0f - _cl_prob;
  }
  // Get backedge compare
  _raw_cmp = test->in(1);
  if (!_raw_cmp->is_Cmp()) {
    return;
  }

  // Find the trip-counter increment & limit. Limit must be loop invariant.
  _raw_incr  = _raw_cmp->in(1);
  _raw_limit = _raw_cmp->in(2);

  // ---------
  // need 'loop()' test to tell if limit is loop invariant
  // ---------

  if (_loop->is_invariant(_raw_incr)) { // Swapped trip counter and limit?
    swap(_raw_incr, _raw_limit);   // Then reverse order into the CmpI
    _mask = BoolTest(_mask).commute(); // And commute the exit test
  }

  if (!_loop->is_invariant(_raw_limit)) { // Limit must be loop-invariant
     return;
  }
  if (_loop->is_invariant(_raw_incr)) { // Trip counter must be loop-variant
    return;
  }

  _is_valid = true;
}

// Canonicalize the loop condition if it is 'ne'.
void PhaseIdealLoop::LoopExitTest::canonicalize_mask(jlong stride_con) {
  if (_mask != BoolTest::ne) {
    return;
  }

  assert(stride_con == 1 || stride_con == -1, "simple increment only - checked in CountedLoopConverter");

  if (stride_con == 1) {
    // 'ne' can be replaced with 'lt' only when init < limit.
    // This is ensured by the inserted predicate in CountedLoopConverter
    _mask = BoolTest::lt;
  } else {
    // 'ne' can be replaced with 'gt' only when init > limit.
    // This is ensured by the inserted predicate in CountedLoopConverter.
    _mask = BoolTest::gt;
  }
}

// When comparing an int incrementor with long limit, check if the limit is within int range. If so, treat it as an int
// counted loop but deoptimize if the limit is out of int range.
// This is common pattern with "for (int i =...; i < long_limit; ...)" where int "i" is implicitly promoted to long,
// i.e., "(long) i < long_limit", and therefore making it not an int counted loop without this transformation.
//
// In summary, we transform
//
//  for (int i = 0; (long) i < long_limit; i++) {...}
//
// to
//
//  if ((int) long_limit == long_limit) {
//    for (int i = 0; i < (int) long_limit; i++) {...}
//  } else {
//    trap: loop_limit_check
//  }
//
// When StressLoopLimitSpeculativeNarrowing is set, we further narrow the limit to (byte) long_limit
// in the guard and the loop exit test to trigger more deopts.
Node* PhaseIdealLoop::LoopExitTest::speculatively_narrow_limit(PhaseIterGVN& igvn) {
  assert(_should_speculatively_narrow_limit, "must call can_speculatively_narrow_limit() first");

  assert(_raw_incr->Opcode() == Op_ConvI2L, "unexpected shape");
  Node* narrowed_incr = _raw_incr->in(1);

  // Optimistically transform "(long) i < long_limit" to "i < (int) long_limit". (Or "i < (byte) long_limit"
  // in case of StressLoopLimitSpeculativeNarrowing).
  Node* limit_ctrl = _phase->get_ctrl(_raw_limit);
  _narrowed_limit = igvn.register_new_node_with_optimizer(new ConvL2INode(_raw_limit), _raw_limit);
  _phase->set_ctrl(_narrowed_limit, limit_ctrl);
#ifdef ASSERT
  if (StressLoopLimitSpeculativeNarrowing) {
    Node* shift = _phase->intcon(24);
    Node* shl = igvn.register_new_node_with_optimizer(new LShiftINode(_narrowed_limit, shift));
    _phase->set_ctrl(shl, limit_ctrl);
    _narrowed_limit = igvn.register_new_node_with_optimizer(new RShiftINode(shl, shift));
    _phase->set_ctrl(_narrowed_limit, limit_ctrl);
  }
#endif

  _narrowed_cmp = _raw_cmp->in(1) == _raw_incr
                         ? new CmpINode(narrowed_incr, _narrowed_limit)
                         : new CmpINode(_narrowed_limit, narrowed_incr);
  igvn.register_new_node_with_optimizer(_narrowed_cmp, _raw_cmp);
  _phase->set_ctrl(_narrowed_cmp, _phase->get_ctrl(_raw_cmp));

  assert(_loop->is_invariant(_narrowed_limit), "limit must be a loop invariant");

  // Finally, we assumed the limit is within int (or byte in case of StressLoopLimitSpeculativeNarrowing)
  // range, so add guards and traps if it's not.
  Node* i2l_limit = igvn.register_new_node_with_optimizer(new ConvI2LNode(_narrowed_limit));
  Node* cmp_limit = new CmpLNode(i2l_limit, _raw_limit);
  return new BoolNode(cmp_limit, BoolTest::eq);
}

void PhaseIdealLoop::LoopIVIncr::build(Node* old_incr) {
  _is_valid = false;

  Node* incr = old_incr;
  // Trip-counter increment must be commutative & associative.
  if (incr->is_Phi()) {
    if (incr->as_Phi()->region() != _head || incr->req() != 3) {
      return; // Not simple trip counter expression
    }
    Node* phi_incr = incr;
    Node* back_control = phi_incr->in(LoopNode::LoopBackControl); // Assume incr is on backedge of Phi
    if (_loop->_phase->ctrl_is_member(_loop, back_control)) { // Trip counter must be loop-variant
      _incr = back_control;
      _phi_incr = phi_incr;
      _is_valid = true;
      return;
    }
  }
  _incr = incr;
  _phi_incr = nullptr;

  _is_valid = true;
}

void PhaseIdealLoop::LoopIVStride::build(const Node* incr) {
  _is_valid = false;

  assert(incr->Opcode() == Op_AddI || incr->Opcode() == Op_AddL, "caller resp.");
  // Get merge point
  _xphi = incr->in(1);
  _stride_node = incr->in(2);
  if (!_stride_node->is_Con()) { // Oops, swap these
    if (!_xphi->is_Con()) {      // Is the other guy a constant?
      return;                    // Nope, unknown stride, bail out
    }
    swap(_xphi, _stride_node); // 'incr' is commutative, so ok to swap
  }

  // Iteratively uncast the loop induction variable
  // until no more CastII/CastLL nodes are found.
  while (_xphi->Opcode() == Op_Cast(_iv_bt)) {
    _xphi = _xphi->in(1);
  }

  _is_valid = true;
}

jlong PhaseIdealLoop::LoopIVStride::compute_non_zero_stride_con(const BoolTest::mask mask, const BasicType iv_bt) const {
  jlong stride_con = stride_node()->get_integer_as_long(iv_bt);
  assert(stride_con != 0, "missed some peephole opt"); // stride constant can never be 0!

  // If the condition is inverted and we will be rolling
  // through MININT to MAXINT, then bail out.
  if (mask == BoolTest::eq || // Bail out, but this loop trips at most twice!
      // Odd stride
      (mask == BoolTest::ne && stride_con != 1 && stride_con != -1) ||
      // Count down loop rolls through MAXINT
      ((mask == BoolTest::le || mask == BoolTest::lt) && stride_con < 0) ||
      // Count up loop rolls through MININT
      ((mask == BoolTest::ge || mask == BoolTest::gt) && stride_con > 0)) {
    return 0; // Bail out with sentinel = 0
  }

  // Bail out if the stride is too big.
  if (stride_con == min_signed_integer(iv_bt) || (ABS(stride_con) > max_signed_integer(iv_bt) / 2)) {
    return 0; // Bail out with sentinel = 0
  }

  return stride_con;
}

void CountedLoopConverter::LoopStructure::build() {
  _is_valid = false;

  if (_back_control == nullptr) {
    return;
  }

  _exit_test.build();
  if (!_exit_test.is_valid_with_bt(_iv_bt) &&
      !(_iv_bt == T_INT && _exit_test.can_speculatively_narrow_limit(_phase->igvn()))) {
    return; // Avoid pointer & float
  }

  Node* incr = _exit_test.incr();
  if (incr->Opcode() == Op_Cast(_iv_bt)) {
    incr = incr->in(1);
  }

  _iv_incr.build(incr);
  if (!_iv_incr.is_valid()) {
    return;
  }

  _truncated_increment.build(_iv_incr.incr());
  if (!_truncated_increment.is_valid()) {
    return; // Funny increment opcode
  }
  assert(_truncated_increment.incr()->Opcode() == Op_Add(_iv_bt), "wrong increment code");

  _stride.build(_truncated_increment.incr());
  if (!_stride.is_valid()) {
    return;
  }

  _phi = PhaseIdealLoop::loop_iv_phi(_stride.xphi(), _iv_incr.phi_incr(), _head);
  if (_phi == nullptr ||
      (_truncated_increment.outer_trunc() == nullptr && _phi->in(LoopNode::LoopBackControl) != _truncated_increment.incr()) ||
      (_truncated_increment.outer_trunc() != nullptr && _phi->in(LoopNode::LoopBackControl) != _truncated_increment.outer_trunc())) {
    return;
  }

  Node* safepoint = _back_control->in(0)->in(0);
  if (_loop->_child != nullptr) {
    if (safepoint->Opcode() == Op_SafePoint) {
      _safepoint = safepoint->as_SafePoint();
    } else {
      _safepoint = nullptr;
    }
  } else {
    _safepoint = _phase->find_safepoint(_back_control, _head, _loop);
  }

  _is_valid = true;
}

// We need to canonicalize the loop exit check by using different values for adjusted_limit:
// (LE1) iv_post_i < limit: Already canonicalized. We can directly use limit as adjusted_limit.
//           -> adjusted_limit = limit.
// (LE2) iv_post_i <= limit:
//           iv_post_i < limit + 1
//           -> adjusted limit = limit + 1
// (LE3) iv_pre_i < limit:
//           iv_pre_i + stride < limit + stride
//           iv_post_i < limit + stride
//           -> adjusted_limit = limit + stride
// (LE4) iv_pre_i <= limit:
//           iv_pre_i < limit + 1
//           iv_pre_i + stride < limit + stride + 1
//           iv_post_i < limit + stride + 1
//           -> adjusted_limit = limit + stride + 1
//
// Note that:
//     (AL) limit <= adjusted_limit.
jlong CountedLoopConverter::LoopStructure::final_limit_correction() const {
  const jlong stride_con = _stride.compute_non_zero_stride_con(_exit_test.mask(), _iv_bt);

  // Accounting for (LE3) and (LE4) where we use pre-incremented phis in the loop exit check.
  const jlong limit_correction_for_pre_iv_exit_check = _iv_incr.phi_incr() != nullptr ? stride_con : 0;

  // Accounting for (LE2) and (LE4) where we use <= or >= in the loop exit check.
  const jlong limit_correction_for_le_ge_exit_check = _exit_test.should_include_limit()
                                                        ? (stride_con > 0 ? 1 : -1)
                                                        : 0;

  const jlong limit_correction = limit_correction_for_pre_iv_exit_check + limit_correction_for_le_ge_exit_check;
  const jlong canonicalized_correction = stride_con + (stride_con > 0 ? -1 : 1);

  return canonicalized_correction + limit_correction; // final_correction
}

#ifdef ASSERT
bool CountedLoopConverter::should_stress_long_counted_loop() {
  assert(_checked_for_counted_loop, "must check for counted loop before stressing");

  return StressLongCountedLoop > 0 &&
      _iv_bt == T_INT &&
      !_head->as_Loop()->is_loop_nest_inner_loop() &&
      _structure.truncated_increment().trunc_type() == TypeInt::INT && // Only stress an int loop (i.e., not char, byte or short)
      !_structure.exit_test().should_speculatively_narrow_limit(); // Already has a long exit test; stressing int -> long doesn't apply
}

// Convert an int counted loop to a long counted to stress handling of long counted loops. Returns true upon success.
bool CountedLoopConverter::stress_long_counted_loop() {
  assert(should_stress_long_counted_loop(), "stress condition not satisfied");

  PhaseIterGVN* igvn = &_phase->igvn();
  Unique_Node_List<Node> iv_nodes;
  Node_List<Node> old_new;
  iv_nodes.push(_structure.exit_test().cmp());
  bool failed = false;

  for (uint i = 0; i < iv_nodes.size() && !failed; i++) {
    Node* n = iv_nodes.at(i);
    switch(n->Opcode()) {
      case Op_Phi: {
        Node* clone = new PhiNode(n->in(0), TypeLong::LONG);
        old_new.map(n->_idx, clone);
        break;
      }
      case Op_CmpI: {
        Node* clone = new CmpLNode(nullptr, nullptr);
        old_new.map(n->_idx, clone);
        break;
      }
      case Op_AddI: {
        Node* clone = new AddLNode(nullptr, nullptr);
        old_new.map(n->_idx, clone);
        break;
      }
      case Op_CastII: {
        failed = true;
        break;
      }
      default:
        DEBUG_ONLY(n->dump());
        fatal("unexpected");
    }

    for (uint j = 1; j < n->req(); j++) {
      Node* in = n->in(j);
      if (in == nullptr) {
        continue;
      }
      if (_loop->is_member(_phase->get_loop(_phase->get_ctrl(in)))) {
        iv_nodes.push(in);
      }
    }
  }

  if (failed) {
    for (uint i = 0; i < iv_nodes.size(); i++) {
      Node* n = iv_nodes.at(i);
      Node* clone = old_new[n->_idx];
      if (clone != nullptr) {
        igvn->remove_dead_node(clone, PhaseIterGVN::NodeOrigin::Speculative);
      }
    }
    return false;
  }

  // Make sure we have loop limit checks in place to preserve overflows behaviour after casting to long.
  if (_should_insert_stride_overflow_limit_check) {
    insert_stride_overflow_limit_check();
  }

  if (_should_insert_init_trip_limit_check) {
    insert_init_trip_limit_check();
  }

  for (uint i = 0; i < iv_nodes.size(); i++) {
    Node* n = iv_nodes.at(i);
    Node* clone = old_new[n->_idx];
    for (uint j = 1; j < n->req(); j++) {
      Node* in = n->in(j);
      if (in == nullptr) {
        continue;
      }
      Node* in_clone = old_new[in->_idx];
      if (in_clone == nullptr) {
        assert(igvn->type(in)->is_int(), "");
        in_clone = new ConvI2LNode(in);
        igvn->register_new_node_with_optimizer(in_clone);
        _phase->set_subtree_ctrl(in_clone, false);
      }
      if (in_clone->in(0) == nullptr) {
        in_clone->set_req(0, _phase->C->top());
        clone->set_req(j, in_clone);
        in_clone->set_req(0, nullptr);
      } else {
        clone->set_req(j, in_clone);
      }
    }
    igvn->register_new_node_with_optimizer(clone);
  }
  _phase->set_ctrl(old_new[_structure.phi()->_idx], _structure.phi()->in(0));

  for (uint i = 0; i < iv_nodes.size(); i++) {
    Node* n = iv_nodes.at(i);
    Node* clone = old_new[n->_idx];
    _phase->set_subtree_ctrl(clone, false);
    Node* m = n->Opcode() == Op_CmpI ? clone : nullptr;
    for (DUIterator_Fast imax, j = n->fast_outs(imax); j < imax; j++) {
      Node* u = n->fast_out(j);
      if (iv_nodes.member(u)) {
        continue;
      }
      if (m == nullptr) {
        m = new ConvL2INode(clone);
        igvn->register_new_node_with_optimizer(m);
        _phase->set_subtree_ctrl(m, false);
      }
      igvn->rehash_node_delayed(u);
      int nb = u->replace_edge(n, m, igvn);
      --j, imax -= nb;
    }
  }
  return true;
}

bool CountedLoopConverter::should_stress_speculative_limit_narrowing() {
  assert(_checked_for_counted_loop, "must check for counted loop before stressing");

  if (!StressLoopLimitSpeculativeNarrowing ||
      _iv_bt != T_INT ||
      _head->as_Loop()->is_loop_nest_inner_loop() ||
      _structure.truncated_increment().trunc_type() != TypeInt::INT ||
      _structure.exit_test().should_speculatively_narrow_limit()) {
    return false;
  }

  ParsePredicateNode* parse_predicate = loop_limit_check_parse_predicate();
  if (parse_predicate == nullptr) {
    return false;
  }

  Node* parse_predicate_entry = parse_predicate->in(0);
  Node* raw_limit = _structure.exit_test().raw_limit();
  Node* init_trip = _structure.phi()->in(LoopNode::EntryControl);
  return _phase->is_dominator(_phase->get_ctrl(raw_limit), parse_predicate_entry) &&
         _phase->is_dominator(_phase->get_ctrl(init_trip), parse_predicate_entry);
}

// Artificially widen the exit test of an int counted loop from "i < int_limit" to
// "(long) i < (long) int_limit" so speculative limit narrowing is exercised on ordinary int loops
// in the same pass before IGVN can fold the conversions away.
void CountedLoopConverter::stress_speculative_limit_narrowing() {
  assert(should_stress_speculative_limit_narrowing(), "stress condition not satisfied");

  PhaseIterGVN* igvn = &_phase->igvn();
  Node* iff = _structure.back_control()->in(0);
  Node* old_bool = iff->in(1);
  Node* old_cmp = old_bool->in(1);
  assert(old_cmp->Opcode() == Op_CmpI, "expected int comparison");

  Node* in1 = old_cmp->in(1);
  Node* in2 = old_cmp->in(2);

  Node* long_in1 = new ConvI2LNode(in1);
  igvn->register_new_node_with_optimizer(long_in1);
  igvn->set_type(long_in1, long_in1->Value(igvn));
  _phase->set_ctrl(long_in1, _phase->get_ctrl(in1));

  Node* long_in2 = new ConvI2LNode(in2);
  igvn->register_new_node_with_optimizer(long_in2);
  igvn->set_type(long_in2, long_in2->Value(igvn));
  _phase->set_ctrl(long_in2, _phase->get_ctrl(in2));

  Node* cmp_l = new CmpLNode(long_in1, long_in2);
  igvn->register_new_node_with_optimizer(cmp_l);
  _phase->set_ctrl(cmp_l, _phase->get_ctrl(old_cmp));

  Node* new_bool = old_bool->clone();
  new_bool->set_req(1, cmp_l);
  igvn->register_new_node_with_optimizer(new_bool);
  _phase->set_ctrl(new_bool, _phase->get_ctrl(old_bool));

  igvn->replace_input_of(iff, 1, new_bool);
}
#endif

bool PhaseIdealLoop::try_convert_to_counted_loop(Node* head, IdealLoopTree*& loop, const BasicType iv_bt) {
  CountedLoopConverter converter(this, head, loop, iv_bt);
  if (converter.is_counted_loop()) {
#ifdef ASSERT
    if (converter.should_stress_speculative_limit_narrowing()) {
      converter.stress_speculative_limit_narrowing();
      CountedLoopConverter narrowed_converter(this, head, loop, iv_bt);
      bool ok = narrowed_converter.is_counted_loop();
      assert(narrowed_converter._checked_for_counted_loop,
             "widened int loop failed a structural check");
      assert(narrowed_converter._structure.exit_test().should_speculatively_narrow_limit(),
             "stress rewrite must also perform speculative narrowing");
      if (!ok) {
        assert(StressCountedLoop, "unexpected bailout without StressCountedLoop");
        return false;
      }
      loop = narrowed_converter.convert();
      return true;
    }

    // Stress by converting int counted loops to long counted loops
    if (converter.should_stress_long_counted_loop() && converter.stress_long_counted_loop()) {
      return false;
    }
#endif

    loop = converter.convert();
    return true;
  }

  return false;
}

bool CountedLoopConverter::is_counted_loop() {
  PhaseIterGVN* igvn = &_phase->igvn();

  _structure.build();
  if (!_structure.is_valid()) {
    return false;
  }

  // =================================================
  // ---- Is the loop trip counted? ----

  // Check trip counter will end up higher than the limit
  if (_structure.is_infinite_loop()) {
    return false;
  }

  // Stride must be constant
  const jlong stride_con = _structure.stride_con();
  if (stride_con == 0) {
    return false;
  }

  // Check iv type can be promoted to int for short/char/byte loops
  if (has_truncation_wrap(_structure.truncated_increment(), _structure.phi(), stride_con)) {
    return false;
  }

  // Check iv is not overflowing
  Node* init_trip = _structure.phi()->in(LoopNode::EntryControl);
  const TypeInteger* init_t = igvn->type(init_trip)->as_integer(_iv_bt);
  if (is_iv_overflowing(init_t, stride_con, _structure.iv_incr().phi_incr(), _structure.exit_test().mask())) {
    return false;
  }

  // =================================================
  // ---- SUCCESS!   Found A Trip-Counted Loop!  -----

  if (_head->Opcode() == Op_Region) {
    // head has not yet been transformed to Loop or LongCountedLoop.
    // This should only happen if we are inside an infinite loop.
    // It happens like this:
    //   build_loop_tree -> do not attach infinite loop and nested loops
    //   beautify_loops  -> does not transform the infinite and nested loops to LoopNode, because not attached yet
    //   build_loop_tree -> find and attach infinite and nested loops
    //   counted_loop    -> nested Regions are not yet transformed to LoopNodes, we land here
    assert(_head->as_Region()->is_in_infinite_subgraph(),
           "head can only be a Region and not Loop if inside infinite loop");
    // Come back later when Region is transformed to LoopNode
    return false;
  }

  assert(_head->Opcode() == Op_Loop || _head->Opcode() == Op_LongCountedLoop, "regular loops only");

  // ===================================================
  // We can only convert this loop to a counted loop if we can guarantee that the iv phi will never overflow at runtime.
  // This is an implicit assumption taken by some loop optimizations. We therefore must ensure this property at all cost.
  // At this point, we've already excluded some trivial cases where an overflow could have been proven statically.
  // But even though we cannot prove that an overflow will *not* happen, we still want to speculatively convert this loop
  // to a counted loop. This can be achieved by adding additional iv phi overflow checks before the loop. If they fail,
  // we trap and resume execution before the loop without having executed any iteration of the loop, yet.
  //
  // These additional iv phi overflow checks can be inserted as Loop Limit Check Predicates above the Loop Limit Check
  // Parse Predicate which captures a JVM state just before the entry of the loop. If there is no such Parse Predicate,
  // we cannot generate a Loop Limit Check Predicate and thus cannot speculatively convert the loop to a counted loop.
  //
  // In the following, we only focus on int loops with stride > 0 to keep things simple. The argumentation and proof
  // for stride < 0 is analogously. For long loops, we would replace max_int with max_long.
  //
  //
  // The loop to be converted does not always need to have the often used shape:
  //
  //                                                 i = init
  //     i = init                                loop:
  //     do {                                        ...
  //         // ...               equivalent         i+=stride
  //         i+=stride               <==>            if (i < limit)
  //     } while (i < limit);                          goto loop
  //                                             exit:
  //                                                 ...
  //
  // where the loop exit check uses the post-incremented iv phi and a '<'-operator.
  //
  // We could also have '<='-operator (or '>='-operator for negative strides) or use the pre-incremented iv phi value
  // in the loop exit check:
  //
  //         i = init
  //     loop:
  //         ...
  //         if (i <= limit)
  //             i+=stride
  //             goto loop
  //     exit:
  //         ...
  //
  // Let's define the following terms:
  // - iv_pre_i: The pre-incremented iv phi before the i-th iteration.
  // - iv_post_i: The post-incremented iv phi after the i-th iteration.
  //
  // The iv_pre_i and iv_post_i have the following relation:
  //      iv_pre_i + stride = iv_post_i
  //
  // When converting a loop to a counted loop, we want to have a canonicalized loop exit check of the form:
  //     iv_post_i < adjusted_limit
  //
  // If that is not the case, we need to canonicalize the loop exit check by using different values for adjusted_limit
  // (see LoopStructure::final_limit_correction()).
  //
  // Note that after canonicalization:
  //     (AL) limit <= adjusted_limit.
  //
  // The following loop invariant has to hold for counted loops with n iterations (i.e. loop exit check true after n-th
  // loop iteration) and a canonicalized loop exit check to guarantee that no iv_post_i over- or underflows:
  // (INV) For i = 1..n, min_int <= iv_post_i <= max_int
  //
  // To prove (INV), we require the following two conditions/assumptions:
  // (i): adjusted_limit - 1 + stride <= max_int
  // (ii): init < limit
  //
  // If we can prove (INV), we know that there can be no over- or underflow of any iv phi value. We prove (INV) by
  // induction by assuming (i) and (ii).
  //
  // Proof by Induction
  // ------------------
  // > Base case (i = 1): We show that (INV) holds after the first iteration:
  //     min_int <= iv_post_1 = init + stride <= max_int
  // Proof:
  //     First, we note that (ii) implies
  //         (iii) init <= limit - 1
  //     max_int >= adjusted_limit - 1 + stride   [using (i)]
  //             >= limit - 1 + stride            [using (AL)]
  //             >= init + stride                 [using (iii)]
  //             >= min_int                       [using stride > 0, no underflow]
  // Thus, no overflow happens after the first iteration and (INV) holds for i = 1.
  //
  // Note that to prove the base case we need (i) and (ii).
  //
  // > Induction Hypothesis (i = j, j > 1): Assume that (INV) holds after the j-th iteration:
  //     min_int <= iv_post_j <= max_int
  // > Step case (i = j + 1): We show that (INV) also holds after the j+1-th iteration:
  //     min_int <= iv_post_{j+1} = iv_post_j + stride <= max_int
  // Proof:
  // If iv_post_j >= adjusted_limit:
  //     We exit the loop after the j-th iteration, and we don't execute the j+1-th iteration anymore. Thus, there is
  //     also no iv_{j+1}. Since (INV) holds for iv_j, there is nothing left to prove.
  // If iv_post_j < adjusted_limit:
  //     First, we note that:
  //         (iv) iv_post_j <= adjusted_limit - 1
  //     max_int >= adjusted_limit - 1 + stride    [using (i)]
  //             >= iv_post_j + stride             [using (iv)]
  //             >= min_int                        [using stride > 0, no underflow]
  //
  // Note that to prove the step case we only need (i).
  //
  // Thus, by assuming (i) and (ii), we proved (INV).
  //
  //
  // It is therefore enough to add the following two Loop Limit Check Predicates to check assumptions (i) and (ii):
  //
  // (1) Loop Limit Check Predicate for (i):
  //     Using (i): adjusted_limit - 1 + stride <= max_int
  //
  //     This condition is now restated to use limit instead of adjusted_limit:
  //
  //     To prevent an overflow of adjusted_limit -1 + stride itself, we rewrite this check to
  //         max_int - stride + 1 >= adjusted_limit
  //     We can merge the two constants into
  //         canonicalized_correction = stride - 1
  //     which gives us
  //        max_int - canonicalized_correction >= adjusted_limit
  //
  //     To directly use limit instead of adjusted_limit in the predicate condition, we split adjusted_limit into:
  //         adjusted_limit = limit + limit_correction
  //     Since stride > 0 and limit_correction <= stride + 1, we can restate this with no over- or underflow into:
  //         max_int - canonicalized_correction - limit_correction >= limit
  //     Since canonicalized_correction and limit_correction are both constants, we can replace them with a new constant:
  //         (v) final_correction = canonicalized_correction + limit_correction
  //
  //     which gives us:
  //
  //     Final predicate condition:
  //         max_int - final_correction >= limit
  //
  //     However, we need to be careful that (v) does not over- or underflow.
  //     We know that:
  //         canonicalized_correction = stride - 1
  //     and
  //         limit_correction <= stride + 1
  //     and thus
  //         canonicalized_correction + limit_correction <= 2 * stride
  //     To prevent an over- or underflow of (v), we must ensure that
  //         2 * stride <= max_int
  //     which can safely be checked without over- or underflow with
  //         (vi) stride != min_int AND abs(stride) <= max_int / 2
  //
  //     We could try to further optimize the cases where (vi) does not hold but given that such large strides are
  //     very uncommon and the loop would only run for a very few iterations anyway, we simply bail out if (vi) fails.
  //
  // (2) Loop Limit Check Predicate for (ii):
  //     Using (ii): init < limit
  //
  //     This Loop Limit Check Predicate is not required if we can prove at compile time that either:
  //        (2.1) type(init) < type(limit)
  //             In this case, we know:
  //                 all possible values of init < all possible values of limit
  //             and we can skip the predicate.
  //
  //        (2.2) init < limit is already checked before (i.e. found as a dominating check)
  //            In this case, we do not need to re-check the condition and can skip the predicate.
  //            This is often found for while- and for-loops which have the following shape:
  //
  //                if (init < limit) { // Dominating test. Do not need the Loop Limit Check Predicate below.
  //                    i = init;
  //                    if (init >= limit) { trap(); } // Here we would insert the Loop Limit Check Predicate
  //                    do {
  //                        i += stride;
  //                    } while (i < limit);
  //                }
  //
  //        (2.3) init + stride <= max_int
  //            In this case, there is no overflow of the iv phi after the first loop iteration.
  //            In the proof of the base case above we showed that init + stride <= max_int by using assumption (ii):
  //                init < limit
  //            In the proof of the step case above, we did not need (ii) anymore. Therefore, if we already know at
  //            compile time that init + stride <= max_int then we have trivially proven the base case and that
  //            there is no overflow of the iv phi after the first iteration. In this case, we don't need to check (ii)
  //            again and can skip the predicate.

  const TypeInteger* limit_t = _structure.exit_test().limit_t(*igvn, _iv_bt);
  Node* raw_limit = _structure.exit_test().raw_limit();

  if (_structure.exit_test().should_speculatively_narrow_limit()) {
    if (!limit_check_parse_predicate_exists_and_dominates(raw_limit)) {
      return false;
    }
  }

  StrideOverflowState stride_overflow_state = check_stride_overflow(_structure.final_limit_correction(), limit_t, _iv_bt);

  if (stride_overflow_state == Overflow) {
    return false; // Bailout: integer overflow is certain.
  }

  // If stride_overflow_state == NO_OVERFLOW, limit's type always satisfies the condition, for
  // example, when it is an array length.

  _should_insert_stride_overflow_limit_check = false;
  if (stride_overflow_state == RequireLimitCheck) {
    // (1) Loop Limit Check Predicate is required because we could not statically prove that
    //     limit + final_correction = adjusted_limit - 1 + stride <= max_int
    assert(!_head->as_Loop()->is_loop_nest_inner_loop(), "loop was transformed");

    if (!limit_check_parse_predicate_exists_and_dominates(raw_limit)) {
      return false;
    }

    _should_insert_stride_overflow_limit_check = true;
  }

  // (2.3)
  const bool init_plus_stride_could_overflow =
      (stride_con > 0 && init_t->hi_as_long() > max_signed_integer(_iv_bt) - stride_con) ||
      (stride_con < 0 && init_t->lo_as_long() < min_signed_integer(_iv_bt) - stride_con);

  // (2.1)
  const bool init_gte_limit =
      (stride_con > 0 && init_t->hi_as_long() >= limit_t->lo_as_long()) ||
      (stride_con < 0 && init_t->lo_as_long() <= limit_t->hi_as_long());

  _should_insert_init_trip_limit_check = false;
  if (init_gte_limit && // (2.1)
      (_structure.exit_test().mask() == BoolTest::ne || init_plus_stride_could_overflow) && // (2.3)
        (_structure.exit_test().should_speculatively_narrow_limit() || // must insert limit check for new narrowed nodes
         !has_dominating_loop_limit_check(init_trip,
                                          raw_limit,
                                          stride_con,
                                          _iv_bt,
                                          _head->in(LoopNode::EntryControl))
  )) { // (2.2)
    // (2) Iteration Loop Limit Check Predicate is required because neither (2.1), (2.2), nor (2.3) holds.
    // We use the following condition:
    // - stride > 0: init < limit
    // - stride < 0: init > limit
    // This predicate is always required if we have a non-equal-operator in the loop exit check (where stride = 1 is
    // a requirement). We transform the loop exit check by using a less-than-operator. By doing so, we must always
    // check that init < limit. Otherwise, we could have a different number of iterations at runtime.

    ParsePredicateNode* parse_predicate = loop_limit_check_parse_predicate();
    if (parse_predicate == nullptr) {
      return false;
    }

    Node* parse_predicate_entry = parse_predicate->in(0);
    if (!_phase->is_dominator(_phase->get_ctrl(raw_limit), parse_predicate_entry) ||
        !_phase->is_dominator(_phase->get_ctrl(init_trip), parse_predicate_entry)) {
      return false;
    }

    _should_insert_init_trip_limit_check = true;
  }

  _structure.exit_test().canonicalize_mask(stride_con);

  if (is_safepoint_invalid(_structure.sfpt())) {
    return false;
  }

#ifdef ASSERT
  _checked_for_counted_loop = true;
#endif

#ifndef PRODUCT
  if (StressCountedLoop && (_phase->C->stress().random() % 2 == 0)) {
    return false;
  }
#endif

  return true;
}

bool CountedLoopConverter::is_iv_overflowing(const TypeInteger* init_t, jlong stride_con, Node* phi_increment,
                                             BoolTest::mask mask) const {
  if (stride_con > 0) {
    if (init_t->lo_as_long() > max_signed_integer(_iv_bt) - stride_con) {
      return true; // cyclic loop
    }
  } else {
    if (init_t->hi_as_long() < min_signed_integer(_iv_bt) - stride_con) {
      return true; // cyclic loop
    }
  }

  if (phi_increment != nullptr && mask != BoolTest::ne) {
    // check if there is a possibility of IV overflowing after the first increment
    if (stride_con > 0) {
      if (init_t->hi_as_long() > max_signed_integer(_iv_bt) - stride_con) {
        return true;
      }
    } else {
      if (init_t->lo_as_long() < min_signed_integer(_iv_bt) - stride_con) {
        return true;
      }
    }
  }

  return false;
}

bool CountedLoopConverter::LoopStructure::is_infinite_loop() const {
  if (_truncated_increment.outer_trunc() != nullptr) {
    // When there is a truncation, we must be sure that after the truncation
    // the trip counter will end up higher than the limit, otherwise we are looking
    // at an endless loop. Can happen with range checks.

    // Example:
    // int i = 0;
    // while (true) {
    //   sum + = array[i];
    //   i++;
    //   i = i && 0x7fff;
    // }
    //
    // If the array is shorter than 0x8000 this exits through an AIOOB
    //  - Counted loop transformation is ok
    // If the array is longer then this is an endless loop
    //  - No transformation can be done.

    PhaseIterGVN& igvn = _phase->igvn();
    const TypeInteger* incr_t = igvn.type(_iv_incr.incr())->as_integer(_iv_bt);
    const TypeInteger* limit_t = _exit_test.limit_t(igvn, _iv_bt);
    if (limit_t->hi_as_long() > incr_t->hi_as_long()) {
      // if the limit can have a higher value than the increment (before the phi)
      return true;
    }
  }

  return false;
}

bool CountedLoopConverter::has_truncation_wrap(const TruncatedIncrement& truncation, Node* phi, jlong stride_con) {
  // If iv trunc type is smaller than int (i.e., short/char/byte), check for possible wrap.
  if (!TypeInteger::bottom(_iv_bt)->higher_equal(truncation.trunc_type())) {
    assert(truncation.outer_trunc() != nullptr, "must have found some truncation");

    // Get a better type for the phi (filtered thru if's)
    const TypeInteger* phi_ft = filtered_type(phi);

    // Can iv take on a value that will wrap?
    //
    // Ensure iv's limit is not within "stride" of the wrap value.
    //
    // Example for "short" type
    //    Truncation ensures value is in the range -32768..32767 (iv_trunc_t)
    //    If the stride is +10, then the last value of the induction
    //    variable before the increment (phi_ft->_hi) must be
    //    <= 32767 - 10 and (phi_ft->_lo) must be >= -32768 to
    //    ensure no truncation occurs after the increment.

    if (stride_con > 0) {
      if (truncation.trunc_type()->hi_as_long() - phi_ft->hi_as_long() < stride_con ||
          truncation.trunc_type()->lo_as_long() > phi_ft->lo_as_long()) {
        return true;  // truncation may occur
      }
    } else if (stride_con < 0) {
      if (truncation.trunc_type()->lo_as_long() - phi_ft->lo_as_long() > stride_con ||
          truncation.trunc_type()->hi_as_long() < phi_ft->hi_as_long()) {
        return true;  // truncation may occur
      }
    }

    // No possibility of wrap so truncation can be discarded
    // Promote iv type to Int
  } else {
    assert(Type::equals(truncation.trunc_type(), TypeInt::INT) || Type::equals(truncation.trunc_type(), TypeLong::LONG),
           "unexpected truncation type");
    assert(truncation.outer_trunc() == nullptr && truncation.inner_trunc() == nullptr, "no truncation for int");
  }

  return false;
}

SafePointNode* CountedLoopConverter::find_safepoint(Node* iftrue) {
  Node* iff = iftrue->in(0);

  if (_loop->_child == nullptr) {
    return _phase->find_safepoint(iftrue, _head, _loop);
  }

  Node* sfpt = iff->in(0);
  if (sfpt->Opcode() == Op_SafePoint) {
    return sfpt->as_SafePoint();
  }
  return nullptr;
}

bool CountedLoopConverter::is_safepoint_invalid(SafePointNode* sfpt) const {
  if (_head->in(LoopNode::LoopBackControl)->Opcode() == Op_SafePoint) {
    if (((_iv_bt == T_INT && LoopStripMiningIter != 0) ||
        _iv_bt == T_LONG) &&
        sfpt == nullptr) {
      // Leaving the safepoint on the backedge and creating a
      // CountedLoop will confuse optimizations. We can't move the
      // safepoint around because its jvm state wouldn't match a new
      // location. Give up on that loop.
      return true;
    }
  }

  return false;
}

ParsePredicateNode* CountedLoopConverter::loop_limit_check_parse_predicate() const {
  Node* loop_entry = _head->in(LoopNode::EntryControl);
  const Predicates predicates(loop_entry);
  const PredicateBlock* loop_limit_check_predicate_block = predicates.loop_limit_check_predicate_block();

  if (!loop_limit_check_predicate_block->has_parse_predicate()) {
    // The Loop Limit Check Parse Predicate is not generated if this method trapped here before.
#ifdef ASSERT
    if (TraceLoopLimitCheck) {
      tty->print("Missing Loop Limit Check Parse Predicate:");
      _loop->dump_head();
      _head->dump(1);
    }
#endif
    return nullptr;
  }

  return loop_limit_check_predicate_block->parse_predicate();
}

bool CountedLoopConverter::limit_check_parse_predicate_exists_and_dominates(Node* raw_limit) const {
  ParsePredicateNode* parse_predicate = loop_limit_check_parse_predicate();
  if (parse_predicate == nullptr) {
    return false;
  }
  return _phase->is_dominator(_phase->get_ctrl(raw_limit), parse_predicate->in(0));
}

IdealLoopTree* CountedLoopConverter::convert() {
  assert(_checked_for_counted_loop, "must check for counted loop before conversion");

  PhaseIterGVN* igvn = &_phase->igvn();
  PhaseIdealLoop::LoopExitTest& exit_test = _structure.exit_test();

  _phase->C->print_method(PHASE_BEFORE_CLOOPS, 3, _head);

  if (exit_test.should_speculatively_narrow_limit()) {
    Node* guard_bool = exit_test.speculatively_narrow_limit(*igvn);
    insert_loop_limit_check_predicate(_head->in(LoopNode::EntryControl)->as_IfTrue(), guard_bool);
  }

  if (_should_insert_stride_overflow_limit_check) {
    insert_stride_overflow_limit_check();
  }

  if (_should_insert_init_trip_limit_check) {
    insert_init_trip_limit_check();
  }

  Node* back_control = _structure.back_control();
  if (_head->in(LoopNode::LoopBackControl)->Opcode() == Op_SafePoint) {
    Node* backedge_sfpt = _head->in(LoopNode::LoopBackControl);
    if (_phase->is_deleteable_safept(backedge_sfpt)) {
      _phase->replace_node_and_forward_ctrl(backedge_sfpt, back_control);
      if (_loop->_safepts != nullptr) {
        _loop->_safepts->yank(backedge_sfpt->as_SafePoint());
      }
      _loop->_tail = back_control;
    }
  }

  Node* adjusted_limit = _structure.limit();
  if (_structure.iv_incr().phi_incr() != nullptr) {
    // If compare points directly to the phi we need to adjust
    // the compare so that it points to the incr. Limit have
    // to be adjusted to keep trip count the same and we
    // should avoid int overflow.
    //
    //   i = init; do {} while(i++ < limit);
    // is converted to
    //   i = init; do {} while(++i < limit+1);
    //
    adjusted_limit = igvn->transform(AddNode::make(_structure.limit(), _structure.stride().stride_node(), _iv_bt));
  }

  BoolTest::mask mask = exit_test.mask();
  if (exit_test.should_include_limit()) {
    // The limit check guaranties that 'limit <= (max_jint - stride)' so
    // we can convert 'i <= limit' to 'i < limit+1' since stride != 0.
    Node* one = (_structure.stride_con() > 0) ? igvn->integercon(1, _iv_bt) : igvn->integercon(-1, _iv_bt);
    adjusted_limit = igvn->transform(AddNode::make(adjusted_limit, one, _iv_bt));
    if (mask == BoolTest::le) {
      mask = BoolTest::lt;
    } else if (mask == BoolTest::ge) {
      mask = BoolTest::gt;
    } else {
      ShouldNotReachHere();
    }
  }
  _phase->set_subtree_ctrl(adjusted_limit, false);

  // Build a canonical trip test.
  // Clone code, as old values may be in use.
  Node* incr = _structure.truncated_increment().incr()->clone();
  incr->set_req(1, _structure.phi());
  incr->set_req(2, _structure.stride().stride_node());
  incr = igvn->register_new_node_with_optimizer(incr);
  _phase->set_early_ctrl(incr, false);
  igvn->rehash_node_delayed(_structure.phi());
  _structure.phi()->set_req_X(LoopNode::LoopBackControl, incr, igvn);

  // If phi type is more restrictive than Int, raise to
  // Int to prevent (almost) infinite recursion in igvn
  // which can only handle integer types for constants or minint..maxint.
  Node* phi = _structure.phi();
  if (!TypeInteger::bottom(_iv_bt)->higher_equal(phi->bottom_type())) {
    Node* nphi =
        PhiNode::make(phi->in(0), phi->in(LoopNode::EntryControl), TypeInteger::bottom(_iv_bt));
    nphi->set_req(LoopNode::LoopBackControl, phi->in(LoopNode::LoopBackControl));
    nphi = igvn->register_new_node_with_optimizer(nphi);
    _phase->set_ctrl(nphi, _phase->get_ctrl(phi));
    igvn->replace_node(phi, nphi);
    phi = nphi->as_Phi();
  }

  Node* iftrue = back_control;
  const uint iftrue_op = iftrue->Opcode();
  Node* iff = iftrue->in(0);

  // Replace the old CmpNode with new adjusted_limit
  Node* new_cmp = exit_test.cmp()->clone();
  new_cmp->set_req(1, incr);
  new_cmp->set_req(2, adjusted_limit);
  new_cmp = igvn->register_new_node_with_optimizer(new_cmp);
  _phase->set_ctrl(new_cmp, iff->in(0));

  // Replace the old BoolNode with new CmpNode
  BoolNode* new_test = iff->in(1)->clone()->as_Bool();
  const_cast<BoolTest*>(&new_test->_test)->_test = mask; // Yes, it's a const, but it's a newly cloned node so we should be fine.
  new_test->set_req(1, new_cmp);
  igvn->register_new_node_with_optimizer(new_test);
  _phase->set_ctrl(new_test, iff->in(0));

  // Replace the old IfNode with a new LoopEndNode
  Node* loop_end = igvn->register_new_node_with_optimizer(BaseCountedLoopEndNode::make(iff->in(0),
                                                                                  new_test,
                                                                                  exit_test.cl_prob(),
                                                                                  iff->as_If()->_fcnt,
                                                                                  _iv_bt));
  IfNode* loop_end_exit = loop_end->as_If();
  const uint dd = _phase->dom_depth(iff);
  _phase->set_idom(loop_end_exit, loop_end_exit->in(0), dd); // Update dominance for loop exit
  _phase->set_loop(loop_end_exit, _loop);

  // Get the loop-exit control
  Node* iffalse = iff->as_If()->proj_out(!(iftrue_op == Op_IfTrue));

  // Need to swap loop-exit and loop-back control?
  if (iftrue_op == Op_IfFalse) {
    Node* ift2 = igvn->register_new_node_with_optimizer(new IfTrueNode(loop_end_exit));
    Node* iff2 = igvn->register_new_node_with_optimizer(new IfFalseNode(loop_end_exit));

    _loop->_tail = back_control = ift2;
    _phase->set_loop(ift2, _loop);
    _phase->set_loop(iff2, _phase->get_loop(iffalse));

    // Lazy update of 'get_ctrl' mechanism.
    _phase->replace_node_and_forward_ctrl(iffalse, iff2);
    _phase->replace_node_and_forward_ctrl(iftrue,  ift2);

    // Swap names
    iffalse = iff2;
    iftrue = ift2;
  } else {
    igvn->rehash_node_delayed(iffalse);
    igvn->rehash_node_delayed(iftrue);
    iffalse->set_req_X(0, loop_end_exit, igvn);
    iftrue->set_req_X(0, loop_end_exit, igvn);
  }

  _phase->set_idom(iftrue, loop_end_exit, dd + 1);
  _phase->set_idom(iffalse, loop_end_exit, dd + 1);
  assert(iff->outcnt() == 0, "should be dead now");
  _phase->replace_node_and_forward_ctrl(iff, loop_end_exit); // fix 'get_ctrl'

  Node* init_control = _head->in(LoopNode::EntryControl);
  Node* entry_control = init_control;
  bool strip_mine_loop = _iv_bt == T_INT &&
                         _loop->_child == nullptr &&
                         _structure.sfpt() != nullptr &&
                         !_loop->_has_call &&
                         _phase->is_deleteable_safept(_structure.sfpt());
  IdealLoopTree* outer_ilt = nullptr;
  if (strip_mine_loop) {
    outer_ilt = _phase->create_outer_strip_mined_loop(init_control,
                                                      _loop,
                                                      exit_test.cl_prob(),
                                                      loop_end_exit->_fcnt,
                                                      entry_control,
                                                      iffalse);
  }

  // Now setup a new CountedLoopNode to replace the existing LoopNode
  BaseCountedLoopNode* l = BaseCountedLoopNode::make(entry_control, back_control, _iv_bt);
  l->set_unswitch_count(_head->as_Loop()->unswitch_count()); // Preserve
  // The following assert is approximately true, and defines the intention
  // of can_be_counted_loop.  It fails, however, because phase->type
  // is not yet initialized for this loop and its parts.
  //assert(l->can_be_counted_loop(this), "sanity");
  igvn->register_new_node_with_optimizer(l);
  _phase->set_loop(l, _loop);
  _loop->_head = l;
  // Fix all data nodes placed at the old loop head.
  // Uses the lazy-update mechanism of 'get_ctrl'.
  _phase->replace_node_and_forward_ctrl(_head, l);
  _phase->set_idom(l, entry_control, _phase->dom_depth(entry_control) + 1);

  if (_iv_bt == T_INT && (LoopStripMiningIter == 0 || strip_mine_loop)) {
    // Check for immediately preceding SafePoint and remove
    if (_structure.sfpt() != nullptr && (strip_mine_loop || _phase->is_deleteable_safept(_structure.sfpt()))) {
      if (strip_mine_loop) {
        Node* outer_le = outer_ilt->_tail->in(0);
        Node* sfpt_clone = _structure.sfpt()->clone();
        sfpt_clone->set_req(0, iffalse);
        outer_le->set_req(0, sfpt_clone);

        Node* polladdr = sfpt_clone->in(TypeFunc::Parms);
        if (Node::is<LoadNode>(polladdr)) {
          // Polling load should be pinned outside inner loop.
          Node* new_polladdr = polladdr->clone();
          new_polladdr->set_req(0, iffalse);
          igvn->register_new_node_with_optimizer(new_polladdr, polladdr);
          _phase->set_ctrl(new_polladdr, iffalse);
          sfpt_clone->set_req(TypeFunc::Parms, new_polladdr);
        }
        // When this code runs, loop bodies have not yet been populated.
        const bool body_populated = false;
        _phase->register_control(sfpt_clone, outer_ilt, iffalse, body_populated);
        _phase->set_idom(outer_le, sfpt_clone, _phase->dom_depth(sfpt_clone));
      }
      _phase->replace_node_and_forward_ctrl(_structure.sfpt(), _structure.sfpt()->in(TypeFunc::Control));
      if (_loop->_safepts != nullptr) {
        _loop->_safepts->yank(_structure.sfpt());
      }
    }
  }

#ifdef ASSERT
  assert(l->is_valid_counted_loop(_iv_bt), "counted loop shape is messed up");
  assert(l == _loop->_head && l->phi() == phi && l->loopexit_or_null() == loop_end, "" );
#endif

#ifndef PRODUCT
  if (TraceLoopOpts) {
    tty->print("Counted      ");
    _loop->dump_head();
  }
#endif

  // Capture bounds of the loop in the induction variable Phi before
  // subsequent transformation (iteration splitting) obscures the
  // bounds
  l->phi()->as_Phi()->set_type(l->phi()->Value(igvn));

  _phase->C->print_method(PHASE_AFTER_CLOOPS, 3, l);

  IdealLoopTree* loop = _loop;
  if (strip_mine_loop) {
    l->mark_strip_mined();
    l->verify_strip_mined(1);
    outer_ilt->_head->as_Loop()->verify_strip_mined(1);
    loop = outer_ilt;
  }

#ifndef PRODUCT
  if (_head->as_Loop()->is_loop_nest_inner_loop() && _iv_bt == T_LONG) {
    AtomicAccess::inc(&_long_loop_counted_loops);
  }
#endif

  if (_iv_bt == T_LONG && _head->as_Loop()->is_loop_nest_outer_loop()) {
    l->mark_loop_nest_outer_loop();
  }

  return loop;
}

// Check if there is a dominating loop limit check of the form 'init < limit' starting at the loop entry.
// If there is one, then we do not need to create an additional Loop Limit Check Predicate.
bool CountedLoopConverter::has_dominating_loop_limit_check(Node* init_trip, Node* limit, const jlong stride_con,
                                                           const BasicType iv_bt, Node* loop_entry) const {
  PhaseIterGVN& _igvn = _phase->igvn();

  // Eagerly call transform() on the Cmp and Bool node to common them up if possible. This is required in order to
  // successfully find a dominated test with the If node below.
  Node* cmp_limit;
  Node* bol;
  if (stride_con > 0) {
    cmp_limit = _igvn.transform(CmpNode::make(init_trip, limit, iv_bt));
    bol = _igvn.transform(new BoolNode(cmp_limit, BoolTest::lt));
  } else {
    cmp_limit = _igvn.transform(CmpNode::make(init_trip, limit, iv_bt));
    bol = _igvn.transform(new BoolNode(cmp_limit, BoolTest::gt));
  }

  // Check if there is already a dominating init < limit check. If so, we do not need a Loop Limit Check Predicate.
  IfNode* iff = new IfNode(loop_entry, bol, PROB_MIN, COUNT_UNKNOWN);
  // Also add fake IfProj nodes in order to call transform() on the newly created IfNode.
  IfFalseNode* if_false = new IfFalseNode(iff);
  IfTrueNode* if_true = new IfTrueNode(iff);
  Node* dominated_iff = _igvn.transform(iff);
  // ConI node? Found dominating test (IfNode::dominated_by() returns a ConI node).
  const bool found_dominating_test = Node::is<ConINode>(dominated_iff);

  // Kill the If with its projections again in the next IGVN round by cutting it off from the graph.
  _igvn.replace_input_of(iff, 0, _phase->C->top());
  _igvn.replace_input_of(iff, 1, _phase->C->top());
  return found_dominating_test;
}

//----------------------exact_limit-------------------------------------------
Node* PhaseIdealLoop::exact_limit( IdealLoopTree *loop ) {
  assert(loop->_head->is_CountedLoop(), "");
  CountedLoopNode *cl = loop->_head->as_CountedLoop();
  assert(cl->is_valid_counted_loop(T_INT), "");

  if (cl->stride_con() == 1 ||
      cl->stride_con() == -1 ||
      cl->limit()->Opcode() == Op_LoopLimit) {
    // Old code has exact limit (it could be incorrect in case of int overflow).
    // Loop limit is exact with stride == 1. And loop may already have exact limit.
    return cl->limit();
  }
  Node *limit = nullptr;
#ifdef ASSERT
  BoolTest::mask bt = cl->loopexit()->test_trip();
  assert(bt == BoolTest::lt || bt == BoolTest::gt, "canonical test is expected");
#endif
  if (cl->has_exact_trip_count()) {
    // Simple case: loop has constant boundaries.
    // Use jlongs to avoid integer overflow.
    int stride_con = cl->stride_con();
    jlong  init_con = cl->init_trip()->get_int();
    jlong limit_con = cl->limit()->get_int();
    julong trip_cnt = cl->trip_count();
    jlong final_con = init_con + trip_cnt*stride_con;
    int final_int = (int)final_con;
    // The final value should be in integer range since the loop
    // is counted and the limit was checked for overflow.
    assert(final_con == (jlong)final_int, "final value should be integer");
    limit = _igvn.intcon(final_int);
  } else {
    // Create new LoopLimit node to get exact limit (final iv value).
    limit = new LoopLimitNode(C, cl->init_trip(), cl->limit(), cl->stride());
    register_new_node(limit, cl->in(LoopNode::EntryControl));
  }
  assert(limit != nullptr, "sanity");
  return limit;
}

//------------------------------Ideal------------------------------------------
// Return a node which is more "ideal" than the current node.
// Attempt to convert into a counted-loop.
Node *LoopNode::Ideal(PhaseGVN *phase, bool can_reshape) {
  if (!can_be_counted_loop(phase) && !is_OuterStripMinedLoop()) {
    phase->C->set_major_progress();
  }
  return RegionNode::Ideal(phase, can_reshape);
}

#ifdef ASSERT
void LoopNode::verify_strip_mined(int expect_skeleton) const {
  const OuterStripMinedLoopNode* outer = nullptr;
  const CountedLoopNode* inner = nullptr;
  if (is_strip_mined()) {
    if (!is_valid_counted_loop(T_INT)) {
      return; // Skip malformed counted loop
    }
    assert(is_CountedLoop(), "no Loop should be marked strip mined");
    inner = as_CountedLoop();
    outer = inner->in(LoopNode::EntryControl)->as_OuterStripMinedLoop();
  } else if (is_OuterStripMinedLoop()) {
    outer = this->as_OuterStripMinedLoop();
    inner = outer->unique_ctrl_out()->as_CountedLoop();
    assert(inner->is_valid_counted_loop(T_INT) && inner->is_strip_mined(), "OuterStripMinedLoop should have been removed");
    assert(!is_strip_mined(), "outer loop shouldn't be marked strip mined");
  }
  if (inner != nullptr || outer != nullptr) {
    assert(inner != nullptr && outer != nullptr, "missing loop in strip mined nest");
    Node* outer_tail = outer->in(LoopNode::LoopBackControl);
    Node* outer_le = outer_tail->in(0);
    assert(outer_le->Opcode() == Op_OuterStripMinedLoopEnd, "tail of outer loop should be an If");
    Node* sfpt = outer_le->in(0);
    assert(sfpt->Opcode() == Op_SafePoint, "where's the safepoint?");
    Node* inner_out = sfpt->in(0);
    CountedLoopEndNode* cle = inner_out->in(0)->as_CountedLoopEnd();
    assert(cle == inner->loopexit_or_null(), "mismatch");
    bool has_skeleton = outer_le->in(1)->bottom_type()->singleton() && outer_le->in(1)->bottom_type()->as_int()->get_con() == 0;
    if (has_skeleton) {
      assert(expect_skeleton == 1 || expect_skeleton == -1, "unexpected skeleton node");
      assert(outer->outcnt() == 2, "only control nodes");
    } else {
      assert(expect_skeleton == 0 || expect_skeleton == -1, "no skeleton node?");
      uint phis = 0;
      uint be_loads = 0;
      Node* be = inner->in(LoopNode::LoopBackControl);
      for (DUIterator_Fast imax, i = inner->fast_outs(imax); i < imax; i++) {
        Node* u = inner->fast_out(i);
        if (u->is_Phi()) {
          phis++;
          for (DUIterator_Fast jmax, j = be->fast_outs(jmax); j < jmax; j++) {
            Node* n = be->fast_out(j);
            if (n->is_Load()) {
              assert(n->in(0) == be || n->find_prec_edge(be) > 0, "should be on the backedge");
              do {
                n = n->raw_out(0);
              } while (!n->is_Phi());
              if (n == u) {
                be_loads++;
                break;
              }
            }
          }
        }
      }
      assert(be_loads <= phis, "wrong number phis that depends on a pinned load");
      for (DUIterator_Fast imax, i = outer->fast_outs(imax); i < imax; i++) {
        Node* u = outer->fast_out(i);
        assert(u == outer || u == inner || u->is_Phi(), "nothing between inner and outer loop");
      }
      uint stores = 0;
      for (DUIterator_Fast imax, i = inner_out->fast_outs(imax); i < imax; i++) {
        Node* u = inner_out->fast_out(i);
        if (u->is_Store()) {
          stores++;
        }
      }
      // Late optimization of loads on backedge can cause Phi of outer loop to be eliminated but Phi of inner loop is
      // not guaranteed to be optimized out.
      assert(outer->outcnt() >= phis + 2 - be_loads && outer->outcnt() <= phis + 2 + stores + 1, "only phis");
    }
    assert(sfpt->outcnt() == 1, "no data node");
    assert(outer_tail->outcnt() == 1 || !has_skeleton, "no data node");
  }
}
#endif

//=============================================================================
//------------------------------Ideal------------------------------------------
// Return a node which is more "ideal" than the current node.
// Attempt to convert into a counted-loop.
Node *CountedLoopNode::Ideal(PhaseGVN *phase, bool can_reshape) {
  return RegionNode::Ideal(phase, can_reshape);
}

//------------------------------dump_spec--------------------------------------
// Dump special per-node info
#ifndef PRODUCT
void CountedLoopNode::dump_spec(outputStream *st) const {
  LoopNode::dump_spec(st);
  if (stride_is_con()) {
    st->print("stride: %d ",stride_con());
  }
  if (is_pre_loop ()) st->print("pre of N%d" , _main_idx);
  if (is_main_loop()) st->print("main of N%d", _idx);
  if (is_post_loop()) st->print("post of N%d", _main_idx);
  if (is_strip_mined()) st->print(" strip mined");
  if (is_multiversion_fast_loop())         { st->print(" multiversion_fast"); }
  if (is_multiversion_slow_loop())         { st->print(" multiversion_slow"); }
  if (is_multiversion_delayed_slow_loop()) { st->print(" multiversion_delayed_slow"); }
}
#endif

//=============================================================================
jlong BaseCountedLoopEndNode::stride_con() const {
  return stride()->bottom_type()->as_integer(bt())->get_con_as_long(bt());
}


BaseCountedLoopEndNode* BaseCountedLoopEndNode::make(Node* control, Node* test, float prob, float cnt, BasicType bt) {
  if (bt == T_INT) {
    return new CountedLoopEndNode(control, test, prob, cnt);
  }
  assert(bt == T_LONG, "unsupported");
  return new LongCountedLoopEndNode(control, test, prob, cnt);
}

//=============================================================================
//------------------------------Value-----------------------------------------
const Type* LoopLimitNode::Value(PhaseGVN* phase) const {
  const Type* init_t   = phase->type(in(Init));
  const Type* limit_t  = phase->type(in(Limit));
  const Type* stride_t = phase->type(in(Stride));
  // Either input is TOP ==> the result is TOP
  if (init_t   == Type::TOP) return Type::TOP;
  if (limit_t  == Type::TOP) return Type::TOP;
  if (stride_t == Type::TOP) return Type::TOP;

  int stride_con = stride_t->as_int()->get_con();
  if (stride_con == 1)
    return bottom_type();  // Identity

  if (init_t->as_int()->is_con() && limit_t->as_int()->is_con()) {
    // Use jlongs to avoid integer overflow.
    jlong init_con   =  init_t->as_int()->get_con();
    jlong limit_con  = limit_t->as_int()->get_con();
    int  stride_m   = stride_con - (stride_con > 0 ? 1 : -1);
    jlong trip_count = (limit_con - init_con + stride_m)/stride_con;
    jlong final_con  = init_con + stride_con*trip_count;
    int final_int = (int)final_con;
    // The final value should be in integer range in almost all cases,
    // since the loop is counted and the limit was checked for overflow.
    // There some exceptions, for example:
    // - During CCP, there might be a temporary overflow from PhiNodes, see JDK-8309266.
    // - During PhaseIdealLoop::split_thru_phi, the LoopLimitNode floats possibly far above
    //   the loop and its predicates, and we might get constants on one side of the phi that
    //   would lead to overflows. Such a code path would never lead us to enter the loop
    //   because of the loop limit overflow check that happens after the LoopLimitNode
    //   computation with overflow, but before we enter the loop, see JDK-8335747.
    if (final_con == (jlong)final_int) {
      return TypeInt::make(final_int);
    } else {
      return bottom_type();
    }
  }

  return bottom_type(); // TypeInt::INT
}

//------------------------------Ideal------------------------------------------
// Return a node which is more "ideal" than the current node.
Node *LoopLimitNode::Ideal(PhaseGVN *phase, bool can_reshape) {
  if (phase->type(in(Init))   == Type::TOP ||
      phase->type(in(Limit))  == Type::TOP ||
      phase->type(in(Stride)) == Type::TOP)
    return nullptr;  // Dead

  int stride_con = phase->type(in(Stride))->as_int()->get_con();
  if (stride_con == 1)
    return nullptr;  // Identity

  // Delay following optimizations until all loop optimizations
  // done to keep Ideal graph simple.
  if (!can_reshape || !phase->C->post_loop_opts_phase()) {
    phase->C->record_for_post_loop_opts_igvn(this);
    return nullptr;
  }

  const TypeInt* init_t  = phase->type(in(Init) )->as_int();
  const TypeInt* limit_t = phase->type(in(Limit))->as_int();
  jlong stride_p;
  jlong lim, ini;
  julong max;
  if (stride_con > 0) {
    stride_p = stride_con;
    lim = limit_t->_hi;
    ini = init_t->_lo;
    max = (julong)max_jint;
  } else {
    stride_p = -(jlong)stride_con;
    lim = init_t->_hi;
    ini = limit_t->_lo;
    max = (julong)(juint)min_jint; // double cast to get 0x0000000080000000, not 0xffffffff80000000
  }
  julong range = lim - ini + stride_p;
  if (range <= max) {
    // Convert to integer expression if it is not overflow.
    Node* stride_m = phase->intcon(stride_con - (stride_con > 0 ? 1 : -1));
    Node *range = phase->transform(new SubINode(in(Limit), in(Init)));
    Node *bias  = phase->transform(new AddINode(range, stride_m));
    Node *trip  = phase->transform(new DivINode(nullptr, bias, in(Stride)));
    Node *span  = phase->transform(new MulINode(trip, in(Stride)));
    return new AddINode(span, in(Init)); // exact limit
  }

  if (is_power_of_2(stride_p) ||                // divisor is 2^n
      !Matcher::has_match_rule(Op_LoopLimit)) { // or no specialized Mach node?
    // Convert to long expression to avoid integer overflow
    // and let igvn optimizer convert this division.
    //
    Node*   init   = phase->transform( new ConvI2LNode(in(Init)));
    Node*  limit   = phase->transform( new ConvI2LNode(in(Limit)));
    Node* stride   = phase->longcon(stride_con);
    Node* stride_m = phase->longcon(stride_con - (stride_con > 0 ? 1 : -1));

    Node *range = phase->transform(new SubLNode(limit, init));
    Node *bias  = phase->transform(new AddLNode(range, stride_m));
    Node *span;
    if (stride_con > 0 && is_power_of_2(stride_p)) {
      // bias >= 0 if stride >0, so if stride is 2^n we can use &(-stride)
      // and avoid generating rounding for division. Zero trip guard should
      // guarantee that init < limit but sometimes the guard is missing and
      // we can get situation when init > limit. Note, for the empty loop
      // optimization zero trip guard is generated explicitly which leaves
      // only RCE predicate where exact limit is used and the predicate
      // will simply fail forcing recompilation.
      Node* neg_stride   = phase->longcon(-stride_con);
      span = phase->transform(new AndLNode(bias, neg_stride));
    } else {
      Node *trip  = phase->transform(new DivLNode(nullptr, bias, stride));
      span = phase->transform(new MulLNode(trip, stride));
    }
    // Convert back to int
    Node *span_int = phase->transform(new ConvL2INode(span));
    return new AddINode(span_int, in(Init)); // exact limit
  }

  return nullptr;    // No progress
}

//------------------------------Identity---------------------------------------
// If stride == 1 return limit node.
Node* LoopLimitNode::Identity(PhaseGVN* phase) {
  int stride_con = phase->type(in(Stride))->as_int()->get_con();
  if (stride_con == 1 || stride_con == -1)
    return in(Limit);
  return this;
}

// CHAR: (i+1)&0x7fff      Note: does NOT work for char cast (0xffff)
// BYTE: ((i+1)<<8)>>8     Note: does NOT work for byte cast (<< 24 >> 24)
// SHORT: ((i+1)<<16)>>16
//
// Note: in the future, we should fix both the BYTE and the CHAR case,
//       to allow proper optimization of byte/char cast truncation.
void CountedLoopConverter::TruncatedIncrement::build(Node* expr) {
  _is_valid = false;

  // Quick cutouts:
  if (expr == nullptr || expr->req() != 3) {
    return;
  }

  Node* t1 = nullptr;
  Node* t2 = nullptr;
  Node* n1 = expr;
  int   n1op = n1->Opcode();
  const TypeInteger* trunc_t = TypeInteger::bottom(_bt);

  if (_bt == T_INT) {
    if (n1op == Op_AndI &&
        n1->in(2)->is_Con()) {
      // Unsigned truncation.
      // Pattern: ((i+1) & mask)
      jint mask = n1->in(2)->bottom_type()->as_int()->get_con();
      switch (mask) {
        case 0x7fff: // Unsigned 15-bit truncation. For historical reasons.
          t1 = n1;
          n1 = t1->in(1);
          n1op = n1->Opcode();
          trunc_t = TypeInt::make_unsigned(0, mask, 0);
          break;
      }
    } else if (n1op == Op_RShiftI &&
               Node::is_exact<Op_LShiftI>(n1->in(1)) &&
               n1->in(2) == n1->in(1)->in(2) &&
               n1->in(2)->is_Con()) {
      jint shift = n1->in(2)->bottom_type()->as_int()->get_con();
      // %%% This check should match any shift in [1..31].
      if (shift == 16 || shift == 8) {
        t1 = n1;
        t2 = t1->in(1);
        n1 = t2->in(1);
        n1op = n1->Opcode();
        if (shift == 16) {
          trunc_t = TypeInt::SHORT;
        } else if (shift == 8) {
          trunc_t = TypeInt::BYTE;
        }
      }
    }
  }

  // If (maybe after stripping) it is an AddI, we won:
  if (n1op == Op_Add(_bt)) {
    _incr = n1;
    _outer_trunc = t1;
    _inner_trunc = t2;
    _trunc_type = trunc_t;

    _is_valid = true;
  }
}

IfNode* CountedLoopNode::find_multiversion_if_from_multiversion_fast_main_loop() {
  assert(is_main_loop() && is_multiversion_fast_loop(), "must be multiversion fast main loop");
  CountedLoopEndNode* pre_end = find_pre_loop_end();
  if (pre_end == nullptr) { return nullptr; }
  Node* pre_entry = pre_end->loopnode()->in(LoopNode::EntryControl);
  const Predicates predicates(pre_entry);
  IfTrueNode* before_predicates = predicates.entry()->isa_IfTrue();
  if (before_predicates != nullptr &&
      before_predicates->in(0)->in(1)->is_OpaqueMultiversioning()) {
    return before_predicates->in(0)->as_If();
  }
  return nullptr;
}

LoopNode* CountedLoopNode::skip_strip_mined(int expect_skeleton) {
  if (auto osmln = isa<OuterStripMinedLoopNode>(in(EntryControl)); osmln != nullptr && is_strip_mined()) {
    verify_strip_mined(expect_skeleton);
    return osmln;
  }
  return this;
}

OuterStripMinedLoopNode* CountedLoopNode::outer_loop() const {
  assert(is_strip_mined(), "not a strip mined loop");
  Node* c = in(EntryControl);
  return isa<OuterStripMinedLoopNode>(c);
}

IfTrueNode* OuterStripMinedLoopNode::outer_loop_tail() const {
  Node* c = in(LoopBackControl);
  if (c == nullptr || c->is_top()) {
    return nullptr;
  }
  return c->as_IfTrue();
}

IfTrueNode* CountedLoopNode::outer_loop_tail() const {
  LoopNode* l = outer_loop();
  if (l == nullptr) {
    return nullptr;
  }
  return l->outer_loop_tail();
}

OuterStripMinedLoopEndNode* OuterStripMinedLoopNode::outer_loop_end() const {
  IfTrueNode* proj = outer_loop_tail();
  if (proj == nullptr) {
    return nullptr;
  }
  Node* c = proj->in(0);
  if (c == nullptr || c->is_top() || c->outcnt() != 2) {
    return nullptr;
  }
  return c->as_OuterStripMinedLoopEnd();
}

OuterStripMinedLoopEndNode* CountedLoopNode::outer_loop_end() const {
  LoopNode* l = outer_loop();
  if (l == nullptr) {
    return nullptr;
  }
  return l->outer_loop_end();
}

IfFalseNode* OuterStripMinedLoopNode::outer_loop_exit() const {
  IfNode* le = outer_loop_end();
  if (le == nullptr) {
    return nullptr;
  }
  IfFalseNode* c = le->false_proj_or_null();
  if (c == nullptr) {
    return nullptr;
  }
  return c->as_IfFalse();
}

IfFalseNode* CountedLoopNode::outer_loop_exit() const {
  LoopNode* l = outer_loop();
  if (l == nullptr) {
    return nullptr;
  }
  return l->outer_loop_exit();
}

SafePointNode* OuterStripMinedLoopNode::outer_safepoint() const {
  IfNode* le = outer_loop_end();
  if (le == nullptr) {
    return nullptr;
  }
  Node* c = le->in(0);
  if (c == nullptr || c->is_top()) {
    return nullptr;
  }
  assert(c->Opcode() == Op_SafePoint, "broken outer loop");
  return c->as_SafePoint();
}

SafePointNode* CountedLoopNode::outer_safepoint() const {
  LoopNode* l = outer_loop();
  if (l == nullptr) {
    return nullptr;
  }
  return l->outer_safepoint();
}

Node* CountedLoopNode::skip_assertion_predicates_with_halt() {
  Node* ctrl = in(LoopNode::EntryControl);
  if (ctrl == nullptr) {
    // Dying loop.
    return nullptr;
  }
  if (is_main_loop()) {
    ctrl = skip_strip_mined()->in(LoopNode::EntryControl);
  }
  if (is_main_loop() || is_post_loop()) {
    AssertionPredicates assertion_predicates(ctrl);
    return assertion_predicates.entry();
  }
  return ctrl;
}


int CountedLoopNode::stride_con() const {
  CountedLoopEndNode* cle = loopexit_or_null();
  return cle != nullptr ? cle->stride_con() : 0;
}

BaseCountedLoopNode* BaseCountedLoopNode::make(Node* entry, Node* backedge, BasicType bt) {
  if (bt == T_INT) {
    return new CountedLoopNode(entry, backedge);
  }
  assert(bt == T_LONG, "unsupported");
  return new LongCountedLoopNode(entry, backedge);
}

void OuterStripMinedLoopNode::fix_sunk_stores_when_back_to_counted_loop(PhaseIterGVN* igvn,
                                                                        PhaseIdealLoop* iloop) const {
  CountedLoopNode* inner_cl = inner_counted_loop();
  IfFalseNode* cle_out = inner_loop_exit();

  if (cle_out->outcnt() > 1) {
    // Look for chains of stores that were sunk
    // out of the inner loop and are in the outer loop
    for (DUIterator_Fast imax, i = cle_out->fast_outs(imax); i < imax; i++) {
      Node* u = cle_out->fast_out(i);
      if (u->is_Store()) {
        int alias_idx = igvn->C->get_alias_index(u->out_adr_type());
        Node* first = u;
        for (;;) {
          Node* next = first->in(MemNode::Memory);
          if (!next->is_Store() || next->in(0) != cle_out) {
            break;
          }
          assert(igvn->C->get_alias_index(next->out_adr_type()) == alias_idx, "");
          first = next;
        }
        Node* last = u;
        for (;;) {
          Node* next = nullptr;
          for (DUIterator_Fast jmax, j = last->fast_outs(jmax); j < jmax; j++) {
            Node* uu = last->fast_out(j);
            if (uu->is_Store() && uu->in(0) == cle_out) {
              assert(next == nullptr, "only one in the outer loop");
              next = uu;
              assert(igvn->C->get_alias_index(next->out_adr_type()) == alias_idx, "");
            }
          }
          if (next == nullptr) {
            break;
          }
          last = next;
        }
        Node* phi = nullptr;
        for (DUIterator_Fast jmax, j = inner_cl->fast_outs(jmax); j < jmax; j++) {
          Node* uu = inner_cl->fast_out(j);
          if (uu->is_Phi()) {
            Node* be = uu->in(LoopNode::LoopBackControl);
            if (be->is_Store() && be->in(0) == inner_cl->in(LoopNode::LoopBackControl)) {
              assert(igvn->C->get_alias_index(uu->out_adr_type()) != alias_idx && igvn->C->get_alias_index(uu->out_adr_type()) != Compile::AliasIdxBot, "unexpected store");
            }
            if (be == last || be == first->in(MemNode::Memory)) {
              assert(igvn->C->get_alias_index(uu->out_adr_type()) == alias_idx || igvn->C->get_alias_index(uu->out_adr_type()) == Compile::AliasIdxBot, "unexpected alias");
              assert(phi == nullptr, "only one phi");
              phi = uu;
            }
          }
        }
#ifdef ASSERT
        for (DUIterator_Fast jmax, j = inner_cl->fast_outs(jmax); j < jmax; j++) {
          Node* uu = inner_cl->fast_out(j);
          if (uu->is_memory_phi()) {
            if (uu->out_adr_type() == igvn->C->get_adr_type(igvn->C->get_alias_index(u->out_adr_type()))) {
              assert(phi == uu, "what's that phi?");
            } else if (uu->out_adr_type() == TypePtr::BOTTOM) {
              Node* n = uu->in(LoopNode::LoopBackControl);
              uint limit = igvn->C->live_nodes();
              uint i = 0;
              while (n != uu) {
                i++;
                assert(i < limit, "infinite loop");
                if (n->is_Proj()) {
                  n = n->in(0);
                } else if (n->is_SafePoint() || n->is_MemBar()) {
                  n = n->in(TypeFunc::Memory);
                } else if (n->is_Phi()) {
                  n = n->in(1);
                } else if (n->is_MergeMem()) {
                  n = n->as_MergeMem()->memory_at(igvn->C->get_alias_index(u->out_adr_type()));
                } else if (n->is_Store() || n->is_LoadStore() || n->is_ClearArray()) {
                  n = n->in(MemNode::Memory);
                } else {
                  n->dump();
                  ShouldNotReachHere();
                }
              }
            }
          }
        }
#endif
        if (phi == nullptr) {
          // If an entire chains was sunk, the
          // inner loop has no phi for that memory
          // slice, create one for the outer loop
          phi = PhiNode::make(inner_cl, first->in(MemNode::Memory), Type::MEMORY,
                              igvn->C->get_adr_type(igvn->C->get_alias_index(u->out_adr_type())));
          phi->set_req(LoopNode::LoopBackControl, last);
          phi = register_new_node(phi, inner_cl, igvn, iloop);
          igvn->replace_input_of(first, MemNode::Memory, phi);
        } else {
          // Or fix the outer loop fix to include
          // that chain of stores.
          Node* be = phi->in(LoopNode::LoopBackControl);
          assert(!(be->is_Store() && be->in(0) == inner_cl->in(LoopNode::LoopBackControl)), "store on the backedge + sunk stores: unsupported");
          if (be == first->in(MemNode::Memory)) {
            if (be == phi->in(LoopNode::LoopBackControl)) {
              igvn->replace_input_of(phi, LoopNode::LoopBackControl, last);
            } else {
              igvn->replace_input_of(be, MemNode::Memory, last);
            }
          } else {
#ifdef ASSERT
            if (be == phi->in(LoopNode::LoopBackControl)) {
              assert(phi->in(LoopNode::LoopBackControl) == last, "");
            } else {
              assert(be->in(MemNode::Memory) == last, "");
            }
#endif
          }
        }
      }
    }
  }
}

// The outer strip mined loop is initially only partially constructed. In particular Phis are omitted.
// See comment above: PhaseIdealLoop::create_outer_strip_mined_loop()
// We're now in the process of finishing the construction of the outer loop. For each Phi in the inner loop, a Phi in
// the outer loop was just now created. However, Sunk Stores cause an extra challenge:
// 1) If all Stores in the inner loop were sunk for a particular memory slice, there's no Phi left for that memory slice
//    in the inner loop anymore, and hence we did not yet add a Phi for the outer loop. So an extra Phi must now be
//    added for each chain of sunk Stores for a particular memory slice.
// 2) If some Stores were sunk and some left in the inner loop, a Phi was already created in the outer loop but
//    its backedge input wasn't wired correctly to the last Store of the chain: the backedge input was set to the
//    backedge of the inner loop Phi instead, but it needs to be the last Store of the chain in the outer loop. We now
//    have to fix that too.
void OuterStripMinedLoopNode::handle_sunk_stores_when_finishing_construction(PhaseIterGVN* igvn) {
  IfFalseNode* cle_exit_proj = inner_loop_exit();

  // Find Sunk stores: Sunk stores are pinned on the loop exit projection of the inner loop. Indeed, because Sunk Stores
  // modify the memory state captured by the SafePoint in the outer strip mined loop, they must be above it. The
  // SafePoint's control input is the loop exit projection. It's also the only control out of the inner loop above the
  // SafePoint.
#ifdef ASSERT
  int stores_in_outer_loop_cnt = 0;
  for (DUIterator_Fast imax, i = cle_exit_proj->fast_outs(imax); i < imax; i++) {
    Node* u = cle_exit_proj->fast_out(i);
    if (u->is_Store()) {
      stores_in_outer_loop_cnt++;
    }
  }
#endif

  // Sunk stores are reachable from the memory state of the outer loop safepoint
  SafePointNode* safepoint = outer_safepoint();
  MergeMemNode* mm = safepoint->in(TypeFunc::Memory)->isa_MergeMem();
  if (mm == nullptr) {
    // There is no MergeMem, which should only happen if there was no memory node
    // sunk out of the loop.
    assert(stores_in_outer_loop_cnt == 0, "inconsistent");
    return;
  }
  DEBUG_ONLY(int stores_in_outer_loop_cnt2 = 0);
  for (MergeMemStream mms(mm); mms.next_non_empty();) {
    Node* mem = mms.memory();
    // Traverse up the chain of stores to find the first store pinned
    // at the loop exit projection.
    Node* last = mem;
    Node* first = nullptr;
    while (mem->is_Store() && mem->in(0) == cle_exit_proj) {
      DEBUG_ONLY(stores_in_outer_loop_cnt2++);
      first = mem;
      mem = mem->in(MemNode::Memory);
    }
    if (first != nullptr) {
      // Found a chain of Stores that were sunk
      // Do we already have a memory Phi for that slice on the outer loop? If that is the case, that Phi was created
      // by cloning an inner loop Phi. The inner loop Phi should have mem, the memory state of the first Store out of
      // the inner loop, as input on the backedge. So does the outer loop Phi given it's a clone.
      Node* phi = nullptr;
      for (DUIterator_Fast imax, i = mem->fast_outs(imax); i < imax; i++) {
        Node* u = mem->fast_out(i);
        if (u->is_Phi() && u->in(0) == this && u->in(LoopBackControl) == mem) {
          assert(phi == nullptr, "there should be only one");
          phi = u;
          PRODUCT_ONLY(break);
        }
      }
      if (phi == nullptr) {
        // No outer loop Phi? create one
        phi = PhiNode::make(this, last);
        phi->set_req(EntryControl, mem);
        phi = igvn->transform(phi);
        igvn->replace_input_of(first, MemNode::Memory, phi);
      } else {
        // Fix memory state along the backedge: it should be the last sunk Store of the chain
        igvn->replace_input_of(phi, LoopBackControl, last);
      }
    }
  }
  assert(stores_in_outer_loop_cnt == stores_in_outer_loop_cnt2, "inconsistent");
}

void OuterStripMinedLoopNode::adjust_strip_mined_loop(PhaseIterGVN* igvn) {
  verify_strip_mined(1);
  // Look for the outer & inner strip mined loop, reduce number of
  // iterations of the inner loop, set exit condition of outer loop,
  // construct required phi nodes for outer loop.
  CountedLoopNode* inner_cl = inner_counted_loop();
  assert(inner_cl->is_strip_mined(), "inner loop should be strip mined");
  if (LoopStripMiningIter == 0) {
    remove_outer_loop_and_safepoint(igvn);
    return;
  }
  if (LoopStripMiningIter == 1) {
    transform_to_counted_loop(igvn, nullptr);
    return;
  }
  Node* inner_iv_phi = inner_cl->phi();
  if (inner_iv_phi == nullptr) {
    IfNode* outer_le = outer_loop_end();
    Node* iff = igvn->transform(new IfNode(outer_le->in(0), outer_le->in(1), outer_le->_prob, outer_le->_fcnt));
    igvn->replace_node(outer_le, iff);
    inner_cl->clear_strip_mined();
    return;
  }
  CountedLoopEndNode* inner_cle = inner_counted_loop_end();

  int stride = inner_cl->stride_con();
  // For a min int stride, LoopStripMiningIter * stride overflows the int range for all values of LoopStripMiningIter
  // except 0 or 1. Those values are handled early on in this method and causes the method to return. So for a min int
  // stride, the method is guaranteed to return at the next check below.
  jlong scaled_iters_long = ((jlong)LoopStripMiningIter) * ABS((jlong)stride);
  int scaled_iters = (int)scaled_iters_long;
  if ((jlong)scaled_iters != scaled_iters_long) {
    // Remove outer loop and safepoint (too few iterations)
    remove_outer_loop_and_safepoint(igvn);
    return;
  }
  jlong short_scaled_iters = LoopStripMiningIterShortLoop * ABS(stride);
  const TypeInt* inner_iv_t = igvn->type(inner_iv_phi)->as_int();
  jlong iter_estimate = (jlong)inner_iv_t->_hi - (jlong)inner_iv_t->_lo;
  assert(iter_estimate > 0, "broken");
  if (iter_estimate <= short_scaled_iters) {
    // Remove outer loop and safepoint: loop executes less than LoopStripMiningIterShortLoop
    remove_outer_loop_and_safepoint(igvn);
    return;
  }
  if (iter_estimate <= scaled_iters_long) {
    // We would only go through one iteration of
    // the outer loop: drop the outer loop but
    // keep the safepoint so we don't run for
    // too long without a safepoint
    IfNode* outer_le = outer_loop_end();
    Node* iff = igvn->transform(new IfNode(outer_le->in(0), outer_le->in(1), outer_le->_prob, outer_le->_fcnt));
    igvn->replace_node(outer_le, iff);
    inner_cl->clear_strip_mined();
    return;
  }

  IfTrueNode* cle_tail = inner_cle->true_proj();
  ResourceMark rm;
  Node_List<Node> old_new;
  if (cle_tail->outcnt() > 1) {
    // Look for nodes on backedge of inner loop and clone them
    Unique_Node_List<Node> backedge_nodes;
    for (DUIterator_Fast imax, i = cle_tail->fast_outs(imax); i < imax; i++) {
      Node* u = cle_tail->fast_out(i);
      if (u != inner_cl) {
        assert(!u->is_CFG(), "control flow on the backedge?");
        backedge_nodes.push(u);
      }
    }
    uint last = igvn->C->unique();
    for (uint next = 0; next < backedge_nodes.size(); next++) {
      Node* n = backedge_nodes.at(next);
      old_new.map(n->_idx, n->clone());
      for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
        Node* u = n->fast_out(i);
        assert(!u->is_CFG(), "broken");
        if (u->_idx >= last) {
          continue;
        }
        if (!u->is_Phi()) {
          backedge_nodes.push(u);
        } else {
          assert(u->in(0) == inner_cl, "strange phi on the backedge");
        }
      }
    }
    // Put the clones on the outer loop backedge
    Node* le_tail = outer_loop_tail();
    for (uint next = 0; next < backedge_nodes.size(); next++) {
      Node *n = old_new[backedge_nodes.at(next)->_idx];
      for (uint i = 1; i < n->req(); i++) {
        if (n->in(i) != nullptr && old_new[n->in(i)->_idx] != nullptr) {
          n->set_req(i, old_new[n->in(i)->_idx]);
        }
      }
      if (n->in(0) != nullptr && n->in(0) == cle_tail) {
        n->set_req(0, le_tail);
      }
      igvn->register_new_node_with_optimizer(n);
    }
  }

  Node* iv_phi = nullptr;
  // Make a clone of each phi in the inner loop for the outer loop
  // When Stores were Sunk, after this step, a Phi may still be missing or its backedge incorrectly wired. See
  // handle_sunk_stores_when_finishing_construction()
  for (uint i = 0; i < inner_cl->outcnt(); i++) {
    Node* u = inner_cl->raw_out(i);
    if (u->is_Phi()) {
      assert(u->in(0) == inner_cl, "inconsistent");
      Node* phi = u->clone();
      phi->set_req(0, this);
      Node* be = old_new[phi->in(LoopNode::LoopBackControl)->_idx];
      if (be != nullptr) {
        phi->set_req(LoopNode::LoopBackControl, be);
      }
      phi = igvn->transform(phi);
      igvn->replace_input_of(u, LoopNode::EntryControl, phi);
      if (u == inner_iv_phi) {
        iv_phi = phi;
      }
    }
  }

  handle_sunk_stores_when_finishing_construction(igvn);

  if (iv_phi != nullptr) {
    // Now adjust the inner loop's exit condition
    Node* limit = inner_cl->limit();
    // If limit < init for stride > 0 (or limit > init for stride < 0),
    // the loop body is run only once. Given limit - init (init - limit resp.)
    // would be negative, the unsigned comparison below would cause
    // the loop body to be run for LoopStripMiningIter.
    Node* max = nullptr;
    if (stride > 0) {
      max = MinMaxNode::max_diff_with_zero(limit, iv_phi, TypeInt::INT, *igvn);
    } else {
      max = MinMaxNode::max_diff_with_zero(iv_phi, limit, TypeInt::INT, *igvn);
    }
    // sub is positive and can be larger than the max signed int
    // value. Use an unsigned min.
    Node* const_iters = igvn->intcon(scaled_iters);
    Node* min = MinMaxNode::unsigned_min(max, const_iters, TypeInt::make(0, scaled_iters, Type::WidenMin), *igvn);
    // min is the number of iterations for the next inner loop execution:
    // unsigned_min(max(limit - iv_phi, 0), scaled_iters) if stride > 0
    // unsigned_min(max(iv_phi - limit, 0), scaled_iters) if stride < 0

    Node* new_limit = nullptr;
    if (stride > 0) {
      new_limit = igvn->transform(new AddINode(min, iv_phi));
    } else {
      new_limit = igvn->transform(new SubINode(iv_phi, min));
    }
    Node* inner_cmp = inner_cle->cmp_node();
    Node* inner_bol = inner_cle->in(CountedLoopEndNode::TestValue);
    Node* outer_bol = inner_bol;
    // cmp node for inner loop may be shared
    inner_cmp = inner_cmp->clone();
    inner_cmp->set_req(2, new_limit);
    inner_bol = inner_bol->clone();
    inner_bol->set_req(1, igvn->transform(inner_cmp));
    igvn->replace_input_of(inner_cle, CountedLoopEndNode::TestValue, igvn->transform(inner_bol));
    // Set the outer loop's exit condition too
    igvn->replace_input_of(outer_loop_end(), 1, outer_bol);
  } else {
    assert(false, "should be able to adjust outer loop");
    IfNode* outer_le = outer_loop_end();
    Node* iff = igvn->transform(new IfNode(outer_le->in(0), outer_le->in(1), outer_le->_prob, outer_le->_fcnt));
    igvn->replace_node(outer_le, iff);
    inner_cl->clear_strip_mined();
  }
}

void OuterStripMinedLoopNode::transform_to_counted_loop(PhaseIterGVN* igvn, PhaseIdealLoop* iloop) {
  CountedLoopNode* inner_cl = unique_ctrl_out()->as_CountedLoop();
  CountedLoopEndNode* cle = inner_cl->loopexit();
  Node* inner_test = cle->in(1);
  IfNode* outer_le = outer_loop_end();
  Node* safepoint = outer_safepoint();

  fix_sunk_stores_when_back_to_counted_loop(igvn, iloop);

  // make counted loop exit test always fail
  ConINode* zero = igvn->intcon(0);
  if (iloop != nullptr) {
    iloop->set_root_as_ctrl(zero);
  }
  igvn->replace_input_of(cle, 1, zero);
  // replace outer loop end with CountedLoopEndNode with formers' CLE's exit test
  Node* new_end = new CountedLoopEndNode(outer_le->in(0), inner_test, cle->_prob, cle->_fcnt);
  register_control(new_end, inner_cl, outer_le->in(0), igvn, iloop);
  if (iloop == nullptr) {
    igvn->replace_node(outer_le, new_end);
  } else {
    iloop->replace_node_and_forward_ctrl(outer_le, new_end);
  }
  // the backedge of the inner loop must be rewired to the new loop end
  IfTrueNode* backedge = cle->true_proj();
  igvn->replace_input_of(backedge, 0, new_end);
  if (iloop != nullptr) {
    iloop->set_idom(backedge, new_end, iloop->dom_depth(new_end) + 1);
  }
  // make the outer loop go away
  igvn->replace_input_of(in(LoopBackControl), 0, igvn->C->top());
  igvn->replace_input_of(this, LoopBackControl, igvn->C->top());
  inner_cl->clear_strip_mined();
  if (iloop != nullptr) {
    Unique_Node_List<Node> wq;
    wq.push(safepoint);

    IdealLoopTree* outer_loop_ilt = iloop->get_loop(this);
    IdealLoopTree* loop = iloop->get_loop(inner_cl);

    for (uint i = 0; i < wq.size(); i++) {
      Node* n = wq.at(i);
      for (uint j = 0; j < n->req(); ++j) {
        Node* in = n->in(j);
        if (in == nullptr || in->is_CFG()) {
          continue;
        }
        if (iloop->get_loop(iloop->get_ctrl(in)) != outer_loop_ilt) {
          continue;
        }
        wq.push(in);
      }
      assert(!loop->_body.contains(n), "Shouldn't append node to body twice");
      loop->_body.push(n);
    }
    iloop->set_loop(safepoint, loop);
    loop->_body.push(safepoint);
    iloop->set_loop(safepoint->in(0), loop);
    loop->_body.push(safepoint->in(0));
    outer_loop_ilt->_tail = igvn->C->top();
  }
}

void OuterStripMinedLoopNode::remove_outer_loop_and_safepoint(PhaseIterGVN* igvn) const {
  CountedLoopNode* inner_cl = unique_ctrl_out()->as_CountedLoop();
  Node* outer_sfpt = outer_safepoint();
  Node* outer_out = outer_loop_exit();
  igvn->replace_node(outer_out, outer_sfpt->in(0));
  igvn->replace_input_of(outer_sfpt, 0, igvn->C->top());
  inner_cl->clear_strip_mined();
}

Node* OuterStripMinedLoopNode::register_new_node(Node* node, LoopNode* ctrl, PhaseIterGVN* igvn, PhaseIdealLoop* iloop) {
  if (iloop == nullptr) {
    return igvn->transform(node);
  }
  iloop->register_new_node(node, ctrl);
  return node;
}

Node* OuterStripMinedLoopNode::register_control(Node* node, Node* loop, Node* idom, PhaseIterGVN* igvn,
                                                PhaseIdealLoop* iloop) {
  if (iloop == nullptr) {
    return igvn->transform(node);
  }
  iloop->register_control(node, iloop->get_loop(loop), idom);
  return node;
}

const Type* OuterStripMinedLoopEndNode::Value(PhaseGVN* phase) const {
  if (!in(0)) return Type::TOP;
  if (phase->type(in(0)) == Type::TOP)
    return Type::TOP;

  // Until expansion, the loop end condition is not set so this should not constant fold.
  if (is_expanded(phase)) {
    return IfNode::Value(phase);
  }

  return TypeTuple::IFBOTH;
}

bool OuterStripMinedLoopEndNode::is_expanded(PhaseGVN *phase) const {
  // The outer strip mined loop head only has Phi uses after expansion
  if (phase->is_IterGVN()) {
    IfTrueNode* backedge = true_proj_or_null();
    if (backedge != nullptr) {
      Node* head = backedge->unique_ctrl_out_or_null();
      if (is<OuterStripMinedLoopNode>(head)) {
        if (head->find_out_with(Op_Phi) != nullptr) {
          return true;
        }
      }
    }
  }
  return false;
}

Node *OuterStripMinedLoopEndNode::Ideal(PhaseGVN *phase, bool can_reshape) {
  if (remove_dead_region(phase, can_reshape))  return this;

  return nullptr;
}

//------------------------------filtered_type--------------------------------
// Return a type based on condition control flow
// A successful return will be a type that is restricted due
// to a series of dominating if-tests, such as:
//    if (i < 10) {
//       if (i > 0) {
//          here: "i" type is [1..10)
//       }
//    }
// or a control flow merge
//    if (i < 10) {
//       do {
//          phi( , ) -- at top of loop type is [min_int..10)
//         i = ?
//       } while ( i < 10)
//
const TypeInt* CountedLoopConverter::filtered_type(Node* n, Node* n_ctrl) {
  assert(n != nullptr && n->bottom_type()->is_int(), "must be int");
  const TypeInt* filtered_t = nullptr;
  if (!n->is_Phi()) {
    assert(n_ctrl != nullptr || n_ctrl == _phase->C->top(), "valid control");
    filtered_t = filtered_type_from_dominators(n, n_ctrl);

  } else {
    Node* phi    = n->as_Phi();
    Node* region = phi->in(0);
    assert(n_ctrl == nullptr || n_ctrl == region, "ctrl parameter must be region");
    if (region && region != _phase->C->top()) {
      // Compute the union over the types of the paths/inputs.
      for (uint i = 1; i < phi->req(); i++) {
        Node* val   = phi->in(i);
        Node* use_c = region->in(i);
        const TypeInt* val_t = filtered_type_from_dominators(val, use_c);
        if (val_t != nullptr) {
          if (filtered_t == nullptr) {
            filtered_t = val_t;
          } else {
            filtered_t = filtered_t->meet(val_t)->as_int();
          }
        } else {
          // We found no constriant, so we have to assume that this path
          // is unconstrained, i.e. it could have the whole int range.
          filtered_t = TypeInt::INT;
        }
      }
    }
  }

  // The filtered type may be worse than what we already know
  // about n, so take the intersection.
  const TypeInt* n_t = _phase->igvn().type(n)->as_int();
  if (filtered_t != nullptr) {
    n_t = n_t->join(filtered_t)->as_int();
  }
  return n_t;
}


//------------------------------filtered_type_from_dominators--------------------------------
// Return a possibly more restrictive type for val based on condition control flow of dominators
// Note: we can also return "nullptr", which means "no constraint", and should be interpreted
//       as if we returned TypeInt::INT.
const TypeInt* CountedLoopConverter::filtered_type_from_dominators(Node* val, Node* use_ctrl) {
  if (val->is_Con()) {
     return val->bottom_type()->as_int();
  }
  uint if_limit = 10; // Max number of dominating if's visited
  const TypeInt* rtn_t = nullptr;

  if (use_ctrl && use_ctrl != _phase->C->top()) {
    Node* val_ctrl = _phase->get_ctrl(val);
    uint val_dom_depth = _phase->dom_depth(val_ctrl);
    Node* pred = use_ctrl;
    uint if_cnt = 0;
    while (if_cnt < if_limit) {
      if ((pred->Opcode() == Op_IfTrue || pred->Opcode() == Op_IfFalse)) {
        if_cnt++;
        const TypeInt* if_t = IfNode::filtered_int_type(&_phase->igvn(), val, pred);
        if (if_t != nullptr) {
          if (rtn_t == nullptr) {
            rtn_t = if_t;
          } else {
            const Type* join_t = rtn_t->join(if_t);
            if (!join_t->is_int()) {
              // We may have encountered multiple if conditions, that have no
              // overlap, and produce an empty/top type. Returning nullptr
              // is conservative, it means we do not constrain the type, which
              // will just prevent further optimizations.
              assert(join_t->empty(), "top");
              return nullptr;
            }
            rtn_t = join_t->as_int();
          }
        }
      }
      pred = _phase->idom(pred);
      if (pred == nullptr || pred == _phase->C->top() || pred == _phase->C->start()) {
        break;
      }
      // Stop if going beyond definition block of val
      if (_phase->dom_depth(pred) < val_dom_depth) {
        break;
      }
    }
  }
  return rtn_t;
}


//------------------------------dump_spec--------------------------------------
// Dump special per-node info
#ifndef PRODUCT
void CountedLoopEndNode::dump_spec(outputStream *st) const {
  if (is<BoolNode>(in(TestValue))) {
    BoolTest bt( test_trip()); // Added this for g++.

    st->print("[");
    bt.dump_on(st);
    st->print("]");
  }
  st->print(" ");
  IfNode::dump_spec(st);
}
#endif

IdealLoopTree::IdealLoopTree(PhaseIdealLoop* phase, Node* head, Node* tail): _parent(nullptr), _next(nullptr), _child(nullptr),
                                                                             _head(head), _tail(tail),
                                                                             _phase(phase),
                                                                             _local_loop_unroll_limit(0), _local_loop_unroll_factor(0),
                                                                             _body(phase->arena()),
                                                                             _nest(0), _irreducible(0), _has_call(0), _has_sfpt(0), _rce_candidate(0),
                                                                             _has_range_checks(0), _has_range_checks_computed(0),
                                                                             _safepts(nullptr),
                                                                             _required_safept(nullptr),
                                                                             _reachability_fences(nullptr),
                                                                             _allow_optimizations(true) {
  precond(_head != nullptr);
  precond(_tail != nullptr);
}

//=============================================================================
//------------------------------is_member--------------------------------------
// Is 'l' a member of 'this'?
bool IdealLoopTree::is_member(const IdealLoopTree *l) const {
  while( l->_nest > _nest ) l = l->_parent;
  return l == this;
}

//------------------------------set_nest---------------------------------------
// Set loop tree nesting depth.  Accumulate _has_call bits.
int IdealLoopTree::set_nest( uint depth ) {
  assert(depth <= SHRT_MAX, "sanity");
  _nest = depth;
  int bits = _has_call;
  if( _child ) bits |= _child->set_nest(depth+1);
  if( bits ) _has_call = 1;
  if( _next  ) bits |= _next ->set_nest(depth  );
  return bits;
}

//------------------------------split_fall_in----------------------------------
// Split out multiple fall-in edges from the loop header.  Move them to a
// private RegionNode before the loop.  This becomes the loop landing pad.
void IdealLoopTree::split_fall_in( PhaseIdealLoop *phase, int fall_in_cnt ) {
  PhaseIterGVN &igvn = phase->_igvn;
  uint i;

  // Make a new RegionNode to be the landing pad.
  RegionNode* landing_pad = new RegionNode(fall_in_cnt + 1);
  phase->set_loop(landing_pad,_parent);
  // If _head was irreducible loop entry, landing_pad may now be too
  landing_pad->set_loop_status(_head->as_Region()->loop_status());
  // Gather all the fall-in control paths into the landing pad
  uint icnt = fall_in_cnt;
  uint oreq = _head->req();
  for( i = oreq-1; i>0; i-- )
    if( !phase->is_member( this, _head->in(i) ) )
      landing_pad->set_req(icnt--,_head->in(i));

  // Peel off PhiNode edges as well
  for (DUIterator_Fast jmax, j = _head->fast_outs(jmax); j < jmax; j++) {
    Node *oj = _head->fast_out(j);
    if( oj->is_Phi() ) {
      PhiNode* old_phi = oj->as_Phi();
      assert( old_phi->region() == _head, "" );
      igvn.hash_delete(old_phi);   // Yank from hash before hacking edges
      Node *p = PhiNode::make_blank(landing_pad, old_phi);
      uint icnt = fall_in_cnt;
      for( i = oreq-1; i>0; i-- ) {
        if( !phase->is_member( this, _head->in(i) ) ) {
          p->init_req(icnt--, old_phi->in(i));
          // Go ahead and clean out old edges from old phi
          old_phi->del_req(i);
        }
      }
      // Search for CSE's here, because ZKM.jar does a lot of
      // loop hackery and we need to be a little incremental
      // with the CSE to avoid O(N^2) node blow-up.
      Node *p2 = igvn.hash_find_insert(p); // Look for a CSE
      if( p2 ) {                // Found CSE
        p->destruct(&igvn);     // Recover useless new node
        p = p2;                 // Use old node
      } else {
        igvn.register_new_node_with_optimizer(p, old_phi);
      }
      // Make old Phi refer to new Phi.
      old_phi->add_req(p);
      // Check for the special case of making the old phi useless and
      // disappear it.  In JavaGrande I have a case where this useless
      // Phi is the loop limit and prevents recognizing a CountedLoop
      // which in turn prevents removing an empty loop.
      Node* id_old_phi = igvn.apply_identity(old_phi);
      if( id_old_phi != old_phi ) { // Found a simple identity?
        // Note that I cannot call 'replace_node' here, because
        // that will yank the edge from old_phi to the Region and
        // I'm mid-iteration over the Region's uses.
        for (DUIterator_Last imin, i = old_phi->last_outs(imin); i >= imin; ) {
          Node* use = old_phi->last_out(i);
          igvn.rehash_node_delayed(use);
          uint uses_found = 0;
          for (uint j = 0; j < use->len(); j++) {
            if (use->in(j) == old_phi) {
              if (j < use->req()) use->set_req (j, id_old_phi);
              else                use->set_prec(j, id_old_phi);
              uses_found++;
            }
          }
          i -= uses_found;    // we deleted 1 or more copies of this edge
        }
      }
      igvn._worklist.push(old_phi);
    }
  }
  // Finally clean out the fall-in edges from the RegionNode
  for( i = oreq-1; i>0; i-- ) {
    if( !phase->is_member( this, _head->in(i) ) ) {
      _head->del_req(i);
    }
  }
  igvn.rehash_node_delayed(_head);
  // Transform landing pad
  igvn.register_new_node_with_optimizer(landing_pad, _head);
  // Insert landing pad into the header
  _head->add_req(landing_pad);
}

//------------------------------split_outer_loop-------------------------------
// Split out the outermost loop from this shared header.
void IdealLoopTree::split_outer_loop( PhaseIdealLoop *phase ) {
  PhaseIterGVN &igvn = phase->_igvn;

  // Find index of outermost loop; it should also be my tail.
  uint outer_idx = 1;
  while( _head->in(outer_idx) != _tail ) outer_idx++;

  // Make a LoopNode for the outermost loop.
  Node *ctl = _head->in(LoopNode::EntryControl);
  Node *outer = new LoopNode( ctl, _head->in(outer_idx) );
  outer = igvn.register_new_node_with_optimizer(outer, _head);
  phase->set_created_loop_node();

  // Outermost loop falls into '_head' loop
  _head->set_req(LoopNode::EntryControl, outer);
  _head->del_req(outer_idx);
  // Split all the Phis up between '_head' loop and 'outer' loop.
  for (DUIterator_Fast jmax, j = _head->fast_outs(jmax); j < jmax; j++) {
    Node *out = _head->fast_out(j);
    if( out->is_Phi() ) {
      PhiNode *old_phi = out->as_Phi();
      assert( old_phi->region() == _head, "" );
      Node *phi = PhiNode::make_blank(outer, old_phi);
      phi->init_req(LoopNode::EntryControl,    old_phi->in(LoopNode::EntryControl));
      phi->init_req(LoopNode::LoopBackControl, old_phi->in(outer_idx));
      phi = igvn.register_new_node_with_optimizer(phi, old_phi);
      // Make old Phi point to new Phi on the fall-in path
      igvn.replace_input_of(old_phi, LoopNode::EntryControl, phi);
      old_phi->del_req(outer_idx);
    }
  }

  // Use the new loop head instead of the old shared one
  _head = outer;
  phase->set_loop(_head, this);
}

//------------------------------fix_parent-------------------------------------
static void fix_parent( IdealLoopTree *loop, IdealLoopTree *parent ) {
  loop->_parent = parent;
  if( loop->_child ) fix_parent( loop->_child, loop   );
  if( loop->_next  ) fix_parent( loop->_next , parent );
}

//------------------------------estimate_path_freq-----------------------------
static float estimate_path_freq( Node *n ) {
  // Try to extract some path frequency info
  IfNode *iff;
  for( int i = 0; i < 50; i++ ) { // Skip through a bunch of uncommon tests
    uint nop = n->Opcode();
    if( nop == Op_SafePoint ) {   // Skip any safepoint
      n = n->in(0);
      continue;
    }
    if( nop == Op_CatchProj ) {   // Get count from a prior call
      // Assume call does not always throw exceptions: means the call-site
      // count is also the frequency of the fall-through path.
      assert( n->is_CatchProj(), "" );
      if( ((CatchProjNode*)n)->_con != CatchProjNode::fall_through_index )
        return 0.0f;            // Assume call exception path is rare
      Node *call = n->in(0)->in(0)->in(0);
      assert( call->is_Call(), "expect a call here" );
      const JVMState *jvms = ((CallNode*)call)->jvms();
      ciMethodData* methodData = jvms->method()->method_data();
      if (!methodData->is_mature())  return 0.0f; // No call-site data
      ciProfileData* data = methodData->bci_to_data(jvms->bci());
      if ((data == nullptr) || !data->is_CounterData()) {
        // no call profile available, try call's control input
        n = n->in(0);
        continue;
      }
      return data->as_CounterData()->count();
    }
    // See if there's a gating IF test
    Node *n_c = n->in(0);
    if( !n_c->is_If() ) break;       // No estimate available
    iff = n_c->as_If();
    if( iff->_fcnt != COUNT_UNKNOWN )   // Have a valid count?
      // Compute how much count comes on this path
      return ((nop == Op_IfTrue) ? iff->_prob : 1.0f - iff->_prob) * iff->_fcnt;
    // Have no count info.  Skip dull uncommon-trap like branches.
    if( (nop == Op_IfTrue  && iff->_prob < PROB_LIKELY_MAG(5)) ||
        (nop == Op_IfFalse && iff->_prob > PROB_UNLIKELY_MAG(5)) )
      break;
    // Skip through never-taken branch; look for a real loop exit.
    n = iff->in(0);
  }
  return 0.0f;                  // No estimate available
}

//------------------------------merge_many_backedges---------------------------
// Merge all the backedges from the shared header into a private Region.
// Feed that region as the one backedge to this loop.
void IdealLoopTree::merge_many_backedges( PhaseIdealLoop *phase ) {
  uint i;

  // Scan for the top 2 hottest backedges
  float hotcnt = 0.0f;
  float warmcnt = 0.0f;
  uint hot_idx = 0;
  // Loop starts at 2 because slot 1 is the fall-in path
  for( i = 2; i < _head->req(); i++ ) {
    float cnt = estimate_path_freq(_head->in(i));
    if( cnt > hotcnt ) {       // Grab hottest path
      warmcnt = hotcnt;
      hotcnt = cnt;
      hot_idx = i;
    } else if( cnt > warmcnt ) { // And 2nd hottest path
      warmcnt = cnt;
    }
  }

  // See if the hottest backedge is worthy of being an inner loop
  // by being much hotter than the next hottest backedge.
  if( hotcnt <= 0.0001 ||
      hotcnt < 2.0*warmcnt ) hot_idx = 0;// No hot backedge

  // Peel out the backedges into a private merge point; peel
  // them all except optionally hot_idx.
  PhaseIterGVN &igvn = phase->_igvn;

  Node *hot_tail = nullptr;
  // Make a Region for the merge point
  Node *r = new RegionNode(1);
  for( i = 2; i < _head->req(); i++ ) {
    if( i != hot_idx )
      r->add_req( _head->in(i) );
    else hot_tail = _head->in(i);
  }
  igvn.register_new_node_with_optimizer(r, _head);
  // Plug region into end of loop _head, followed by hot_tail
  while( _head->req() > 3 ) _head->del_req( _head->req()-1 );
  igvn.replace_input_of(_head, 2, r);
  if( hot_idx ) _head->add_req(hot_tail);

  // Split all the Phis up between '_head' loop and the Region 'r'
  for (DUIterator_Fast jmax, j = _head->fast_outs(jmax); j < jmax; j++) {
    Node *out = _head->fast_out(j);
    if( out->is_Phi() ) {
      PhiNode* n = out->as_Phi();
      igvn.hash_delete(n);      // Delete from hash before hacking edges
      Node* hot_phi = nullptr;
      Node* phi = new PhiNode(r, n->type(), n->out_adr_type());
      // Check all inputs for the ones to peel out
      uint j = 1;
      for( uint i = 2; i < n->req(); i++ ) {
        if( i != hot_idx )
          phi->set_req( j++, n->in(i) );
        else hot_phi = n->in(i);
      }
      // Register the phi but do not transform until whole place transforms
      igvn.register_new_node_with_optimizer(phi, n);
      // Add the merge phi to the old Phi
      while( n->req() > 3 ) n->del_req( n->req()-1 );
      igvn.replace_input_of(n, 2, phi);
      if( hot_idx ) n->add_req(hot_phi);
    }
  }


  // Insert a new IdealLoopTree inserted below me.  Turn it into a clone
  // of self loop tree.  Turn self into a loop headed by _head and with
  // tail being the new merge point.
  IdealLoopTree *ilt = new IdealLoopTree( phase, _head, _tail );
  phase->set_loop(_tail,ilt);   // Adjust tail
  _tail = r;                    // Self's tail is new merge point
  phase->set_loop(r,this);
  ilt->_child = _child;         // New guy has my children
  _child = ilt;                 // Self has new guy as only child
  ilt->_parent = this;          // new guy has self for parent
  ilt->_nest = _nest;           // Same nesting depth (for now)

  // Starting with 'ilt', look for child loop trees using the same shared
  // header.  Flatten these out; they will no longer be loops in the end.
  IdealLoopTree **pilt = &_child;
  while( ilt ) {
    if( ilt->_head == _head ) {
      uint i;
      for( i = 2; i < _head->req(); i++ )
        if( _head->in(i) == ilt->_tail )
          break;                // Still a loop
      if( i == _head->req() ) { // No longer a loop
        // Flatten ilt.  Hang ilt's "_next" list from the end of
        // ilt's '_child' list.  Move the ilt's _child up to replace ilt.
        IdealLoopTree **cp = &ilt->_child;
        while( *cp ) cp = &(*cp)->_next;   // Find end of child list
        *cp = ilt->_next;       // Hang next list at end of child list
        *pilt = ilt->_child;    // Move child up to replace ilt
        ilt->_head = nullptr;   // Flag as a loop UNIONED into parent
        ilt = ilt->_child;      // Repeat using new ilt
        continue;               // do not advance over ilt->_child
      }
      assert( ilt->_tail == hot_tail, "expected to only find the hot inner loop here" );
      phase->set_loop(_head,ilt);
    }
    pilt = &ilt->_child;        // Advance to next
    ilt = *pilt;
  }

  if( _child ) fix_parent( _child, this );
}

//------------------------------beautify_loops---------------------------------
// Split shared headers and insert loop landing pads.
// Insert a LoopNode to replace the RegionNode.
// Return TRUE if loop tree is structurally changed.
bool IdealLoopTree::beautify_loops( PhaseIdealLoop *phase ) {
  bool result = false;
  // Cache parts in locals for easy
  PhaseIterGVN &igvn = phase->_igvn;

  igvn.hash_delete(_head);      // Yank from hash before hacking edges

  // Check for multiple fall-in paths.  Peel off a landing pad if need be.
  int fall_in_cnt = 0;
  for( uint i = 1; i < _head->req(); i++ )
    if( !phase->is_member( this, _head->in(i) ) )
      fall_in_cnt++;
  assert( fall_in_cnt, "at least 1 fall-in path" );
  if( fall_in_cnt > 1 )         // Need a loop landing pad to merge fall-ins
    split_fall_in( phase, fall_in_cnt );

  // Swap inputs to the _head and all Phis to move the fall-in edge to
  // the left.
  fall_in_cnt = 1;
  while( phase->is_member( this, _head->in(fall_in_cnt) ) )
    fall_in_cnt++;
  if( fall_in_cnt > 1 ) {
    // Since I am just swapping inputs I do not need to update def-use info
    Node *tmp = _head->in(1);
    igvn.rehash_node_delayed(_head);
    _head->set_req( 1, _head->in(fall_in_cnt) );
    _head->set_req( fall_in_cnt, tmp );
    // Swap also all Phis
    for (DUIterator_Fast imax, i = _head->fast_outs(imax); i < imax; i++) {
      Node* phi = _head->fast_out(i);
      if( phi->is_Phi() ) {
        igvn.rehash_node_delayed(phi); // Yank from hash before hacking edges
        tmp = phi->in(1);
        phi->set_req( 1, phi->in(fall_in_cnt) );
        phi->set_req( fall_in_cnt, tmp );
      }
    }
  }
  assert( !phase->is_member( this, _head->in(1) ), "left edge is fall-in" );
  assert(  phase->is_member( this, _head->in(2) ), "right edge is loop" );

  // If I am a shared header (multiple backedges), peel off the many
  // backedges into a private merge point and use the merge point as
  // the one true backedge.
  if (_head->req() > 3) {
    // Merge the many backedges into a single backedge but leave
    // the hottest backedge as separate edge for the following peel.
    if (!_irreducible) {
      merge_many_backedges( phase );
    }

    // When recursively beautify my children, split_fall_in can change
    // loop tree structure when I am an irreducible loop. Then the head
    // of my children has a req() not bigger than 3. Here we need to set
    // result to true to catch that case in order to tell the caller to
    // rebuild loop tree. See issue JDK-8244407 for details.
    result = true;
  }

  // If I have one hot backedge, peel off myself loop.
  // I better be the outermost loop.
  if (_head->req() > 3 && !_irreducible) {
    split_outer_loop( phase );
    result = true;

  } else if (!_head->is_Loop() && !_irreducible) {
    // Make a new LoopNode to replace the old loop head
    Node *l = new LoopNode( _head->in(1), _head->in(2) );
    l = igvn.register_new_node_with_optimizer(l, _head);
    phase->set_created_loop_node();
    // Go ahead and replace _head
    phase->_igvn.replace_node( _head, l );
    _head = l;
    phase->set_loop(_head, this);
  }

  // Now recursively beautify nested loops
  if( _child ) result |= _child->beautify_loops( phase );
  if( _next  ) result |= _next ->beautify_loops( phase );
  return result;
}

//------------------------------allpaths_check_safepts----------------------------
// Allpaths backwards scan. Starting at the head, traversing all backedges, and the body. Terminating each path at first
// safepoint encountered.  Helper for check_safepts.
void IdealLoopTree::allpaths_check_safepts(VectorSet& visited, Node_List<Node>& stack) {
  assert(stack.size() == 0, "empty stack");
  stack.push(_head);
  visited.clear();
  visited.set(_head->_idx);
  while (stack.size() > 0) {
    Node* n = stack.pop();
    if (n->is_Call() && n->as_Call()->guaranteed_safepoint()) {
      // Terminate this path: guaranteed safepoint found.
    } else if (n->Opcode() == Op_SafePoint) {
      if (_phase->get_loop(n) != this) {
        if (_required_safept == nullptr) {
          _required_safept = new Node_List<const SafePointNode>();
        }
        // save the first we run into on that path: closest to the tail if the head has a single backedge
        _required_safept->push(n->as_SafePoint());
      }
      // Terminate this path
    } else {
      uint start = n->is_Region() ? 1 : 0;
      uint end   = n->is_Region() && (!n->is_Loop() || n == _head) ? n->req() : start + 1;
      for (uint i = start; i < end; i++) {
        Node* in = n->in(i);
        assert(in->is_CFG(), "must be");
        if (!visited.test_set(in->_idx) && is_member(_phase->get_loop(in))) {
          stack.push(in);
        }
      }
    }
  }
}

//------------------------------check_safepts----------------------------
// Given dominators, try to find loops with calls that must always be
// executed (call dominates loop tail).  These loops do not need non-call
// safepoints (ncsfpt).
//
// A complication is that a safepoint in a inner loop may be needed
// by an outer loop. In the following, the inner loop sees it has a
// call (block 3) on every path from the head (block 2) to the
// backedge (arc 3->2).  So it deletes the ncsfpt (non-call safepoint)
// in block 2, _but_ this leaves the outer loop without a safepoint.
//
//             entry  0
//                    |
//                    v
//   outer 1,2,4  +-> 1
//                |    \
//                |     v
//    inner 2,3   |     2 <---+  ncsfpt in 2
//                |    / \    |
//                |   v   v   |
//                |  4     3  |  call in 3
//                |_/ \     \_|
//                     |
//                     v
//               exit  5
//
// This method maintains a list (_required_safept) of ncsfpts that must
// be protected for each loop. It only marks ncsfpts for prevervation,
// and does not actually delete any of them.
//
// If some other method needs to delete a ncsfpt later, it will make sure
// the ncsfpt is not in the list of all outer loops of the current loop.
// See `PhaseIdealLoop::is_deleteable_safept`.
//
// The insights into the problem:
//  A) Counted loops are okay (i.e. do not need to preserve ncsfpts),
//     they will be handled in `IdealLoopTree::counted_loop`
//  B) Innermost loops are okay because there's no inner loops that can
//     delete their ncsfpts. Only outer loops need to mark safepoints for
//     protection, because only loops further in can accidentally delete
//     their ncsfpts
//  C) If an outer loop has a call that's guaranteed to execute (on the
//     idom-path), then that loop is okay. Because the call will always
//     perform a safepoint poll, regardless of what safepoints are deleted
//     from its inner loops
//  D) Similarly, if an outer loop has a ncsfpt on the idom-path that isn't
//     inside any nested loop, then that loop is okay
//  E) Otherwise, if an outer loop's ncsfpt on the idom-path is nested in
//     an inner loop, we need to prevent the inner loop from deleting it
//
// There are two analyses:
//  1) The first, and cheaper one, scans the loop body from
//     tail to head following the idom (immediate dominator)
//     chain, looking for the cases (C,D,E) above.
//     Since inner loops are scanned before outer loops, there is summary
//     information about inner loops.  Inner loops can be skipped over
//     when the tail of an inner loop is encountered.
//
//  2) The second, invoked if the first fails to find a call or ncsfpt on
//     the idom path (which is rare), scans all predecessor control paths
//     from the tail to the head, terminating a path when a call or sfpt
//     is encountered, to find the ncsfpt's that are closest to the tail.
//
void IdealLoopTree::check_safepts(VectorSet& visited, Node_List<Node>& stack) {
  // Bottom up traversal
  IdealLoopTree* ch = _child;
  if (_child) _child->check_safepts(visited, stack);
  if (_next)  _next ->check_safepts(visited, stack);

  if (!_head->is_CountedLoop() && !_has_sfpt && _parent != nullptr) {
    bool  has_call         = false;    // call on dom-path
    bool  has_local_ncsfpt = false;    // ncsfpt on dom-path at this loop depth
    Node* nonlocal_ncsfpt  = nullptr;  // ncsfpt on dom-path at a deeper depth
    if (!_irreducible) {
      // Scan the dom-path nodes from tail to head
      for (Node* n = tail(); n != _head; n = _phase->idom(n)) {
        if (n->is_Call() && n->as_Call()->guaranteed_safepoint()) {
          has_call = true;
          _has_sfpt = 1;          // Then no need for a safept!
          break;
        } else if (n->Opcode() == Op_SafePoint) {
          if (_phase->get_loop(n) == this) {
            // We found a local ncsfpt.
            // Continue searching for a call that is guaranteed to be a safepoint.
            has_local_ncsfpt = true;
          } else if (nonlocal_ncsfpt == nullptr) {
            nonlocal_ncsfpt = n; // save the one closest to the tail
          }
        } else {
          IdealLoopTree* nlpt = _phase->get_loop(n);
          if (this != nlpt) {
            // If at an inner loop tail, see if the inner loop has already
            // recorded seeing a call on the dom-path (and stop.)  If not,
            // jump to the head of the inner loop.
            assert(is_member(nlpt), "nested loop");
            Node* tail = nlpt->_tail;
            if (tail->in(0)->is_If()) tail = tail->in(0);
            if (n == tail) {
              // If inner loop has call on dom-path, so does outer loop
              if (nlpt->_has_sfpt) {
                has_call = true;
                _has_sfpt = 1;
                break;
              }
              // Skip to head of inner loop
              assert(_phase->is_dominator(_head, nlpt->_head), "inner head dominated by outer head");
              n = nlpt->_head;
              if (_head == n) {
                // this and nlpt (inner loop) have the same loop head. This should not happen because
                // during beautify_loops we call merge_many_backedges. However, infinite loops may not
                // have been attached to the loop-tree during build_loop_tree before beautify_loops,
                // but then attached in the build_loop_tree afterwards, and so still have unmerged
                // backedges. Check if we are indeed in an infinite subgraph, and terminate the scan,
                // since we have reached the loop head of this.
                assert(_head->as_Region()->is_in_infinite_subgraph(),
                       "only expect unmerged backedges in infinite loops");
                break;
              }
            }
          }
        }
      }
    }
    // Record safept's that this loop needs preserved when an
    // inner loop attempts to delete it's safepoints.
    if (_child != nullptr && !has_call && !has_local_ncsfpt) {
      if (nonlocal_ncsfpt != nullptr) {
        if (_required_safept == nullptr) {
          _required_safept = new Node_List<const SafePointNode>();
        }
        _required_safept->push(nonlocal_ncsfpt->as_SafePoint());
      } else {
        // Failed to find a suitable safept on the dom-path.  Now use
        // an all paths walk from tail to head, looking for safepoints to preserve.
        allpaths_check_safepts(visited, stack);
      }
    }
  }
}

//---------------------------is_deleteable_safept----------------------------
// Is safept not required by an outer loop?
bool PhaseIdealLoop::is_deleteable_safept(Node* sfpt) const {
  assert(sfpt->Opcode() == Op_SafePoint, "");
  IdealLoopTree* lp = get_loop(sfpt)->_parent;
  while (lp != nullptr) {
    Node_List<const SafePointNode>* sfpts = lp->_required_safept;
    if (sfpts != nullptr) {
      for (uint i = 0; i < sfpts->size(); i++) {
        if (sfpt == sfpts->at(i))
          return false;
      }
    }
    lp = lp->_parent;
  }
  return true;
}

//---------------------------replace_parallel_iv-------------------------------
// Replace parallel induction variable (parallel to trip counter)
// This optimization looks for patterns similar to:
//
//    int a = init2;
//    for (int iv = init; iv < limit; iv += stride_con) {
//      a += stride_con2;
//    }
//
// and transforms it to:
//
//    int iv2 = init2
//    int iv = init
//    loop:
//      if (iv >= limit) goto exit
//      iv += stride_con
//      iv2 = init2 + (iv - init) * (stride_con2 / stride_con)
//      goto loop
//    exit:
//    ...
//
// Such transformation introduces more optimization opportunities. In this
// particular example, the loop can be eliminated entirely given that
// `stride_con2 / stride_con` is exact  (i.e., no remainder). Checks are in
// place to only perform this optimization if such a division is exact. This
// example will be transformed into its semantic equivalence:
//
//     int iv2 = (iv * stride_con2 / stride_con) + (init2 - (init * stride_con2 / stride_con))
//
// which corresponds to the structure of transformed subgraph.
//
// However, if there is a mismatch between types of the loop and the parallel
// induction variable (e.g., a long-typed IV in an int-typed loop), type
// conversions are required:
//
//     long iv2 = ((long) iv * stride_con2 / stride_con) + (init2 - ((long) init * stride_con2 / stride_con))
//
void PhaseIdealLoop::replace_parallel_iv(IdealLoopTree *loop) {
  assert(loop->_head->is_CountedLoop(), "");
  CountedLoopNode *cl = loop->_head->as_CountedLoop();
  if (!cl->is_valid_counted_loop(T_INT)) {
    return;         // skip malformed counted loop
  }
  Node *incr = cl->incr();
  if (incr == nullptr) {
    return;         // Dead loop?
  }
  Node *init = cl->init_trip();
  Node *phi  = cl->phi();
  jlong stride_con = cl->stride_con();

  // Visit all children, looking for Phis
  for (DUIterator i = cl->outs(); cl->has_out(i); i++) {
    Node *out = cl->out(i);
    // Look for other phis (secondary IVs). Skip dead ones
    if (!out->is_Phi() || out == phi || !has_node(out)) {
      continue;
    }

    PhiNode* phi2 = out->as_Phi();
    Node* incr2 = phi2->in(LoopNode::LoopBackControl);
    // Look for induction variables of the form:  X += constant
    if (phi2->region() != loop->_head ||
        incr2->req() != 3 ||
        incr2->in(1)->uncast() != phi2 ||
        incr2 == incr ||
        (incr2->Opcode() != Op_AddI && incr2->Opcode() != Op_AddL) ||
        !incr2->in(2)->is_Con()) {
      continue;
    }

    if (incr2->in(1)->is_ConstraintCast() &&
        !(incr2->in(1)->in(0)->is_IfProj() && incr2->in(1)->in(0)->in(0)->is_RangeCheck())) {
      // Skip AddI->CastII->Phi case if CastII is not controlled by local RangeCheck
      continue;
    }
    // Check for parallel induction variable (parallel to trip counter)
    // via an affine function.  In particular, count-down loops with
    // count-up array indices are common. We only RCE references off
    // the trip-counter, so we need to convert all these to trip-counter
    // expressions.
    Node* init2 = phi2->in(LoopNode::EntryControl);

    // Determine the basic type of the stride constant (and the iv being incremented).
    BasicType stride_con2_bt = incr2->Opcode() == Op_AddI ? T_INT : T_LONG;
    jlong stride_con2 = incr2->in(2)->get_integer_as_long(stride_con2_bt);

    // The ratio of the two strides cannot be represented as an int
    // if stride_con2 is min_jint (or min_jlong, respectively) and
    // stride_con is -1.
    if (stride_con2 == min_signed_integer(stride_con2_bt) && stride_con == -1) {
      continue;
    }

    // The general case here gets a little tricky.  We want to find the
    // GCD of all possible parallel IV's and make a new IV using this
    // GCD for the loop.  Then all possible IVs are simple multiples of
    // the GCD.  In practice, this will cover very few extra loops.
    // Instead we require 'stride_con2' to be a multiple of 'stride_con',
    // where +/-1 is the common case, but other integer multiples are
    // also easy to handle.
    jlong ratio_con = stride_con2 / stride_con;

    if ((ratio_con * stride_con) != stride_con2) { // Check for exact (no remainder)
        continue;
    }

#ifndef PRODUCT
    if (TraceLoopOpts) {
      tty->print("Parallel IV: %d ", phi2->_idx);
      loop->dump_head();
    }
#endif

    // Convert to using the trip counter.  The parallel induction
    // variable differs from the trip counter by a loop-invariant
    // amount, the difference between their respective initial values.
    // It is scaled by the 'ratio_con'.
    Node* ratio = integercon(ratio_con, stride_con2_bt);

    Node* init_converted = insert_convert_node_if_needed(stride_con2_bt, init);
    Node* phi_converted = insert_convert_node_if_needed(stride_con2_bt, phi);

    Node* ratio_init = MulNode::make(init_converted, ratio, stride_con2_bt);
    _igvn.register_new_node_with_optimizer(ratio_init, init_converted);
    set_early_ctrl(ratio_init, false);

    Node* diff = SubNode::make(init2, ratio_init, stride_con2_bt);
    _igvn.register_new_node_with_optimizer(diff, init2);
    set_early_ctrl(diff, false);

    Node* ratio_idx = MulNode::make(phi_converted, ratio, stride_con2_bt);
    _igvn.register_new_node_with_optimizer(ratio_idx, phi_converted);
    set_ctrl(ratio_idx, cl);

    Node* add = AddNode::make(ratio_idx, diff, stride_con2_bt);
    _igvn.register_new_node_with_optimizer(add);
    set_ctrl(add, cl);

    _igvn.replace_node( phi2, add );
    // Sometimes an induction variable is unused
    if (add->outcnt() == 0) {
      _igvn.remove_dead_node(add, PhaseIterGVN::NodeOrigin::Graph);
    }
    --i; // deleted this phi; rescan starting with next position
  }
}

Node* PhaseIdealLoop::insert_convert_node_if_needed(BasicType target, Node* input) {
  BasicType source = _igvn.type(input)->basic_type();
  if (source == target) {
    return input;
  }

  Node* converted = ConvertNode::create_convert(source, target, input);
  _igvn.register_new_node_with_optimizer(converted, input);
  set_early_ctrl(converted, false);

  return converted;
}

void IdealLoopTree::remove_safepoints(PhaseIdealLoop* phase, bool keep_one) {
  Node* keep = nullptr;
  if (keep_one) {
    // Look for a safepoint on the idom-path.
    for (Node* i = tail(); i != _head; i = phase->idom(i)) {
      if (i->Opcode() == Op_SafePoint && phase->get_loop(i) == this) {
        keep = i;
        break; // Found one
      }
    }
  }

  // Don't remove any safepoints if it is requested to keep a single safepoint and
  // no safepoint was found on idom-path. It is not safe to remove any safepoint
  // in this case since there's no safepoint dominating all paths in the loop body.
  bool prune = !keep_one || keep != nullptr;

  // Delete other safepoints in this loop.
  Node_List<SafePointNode>* sfpts = _safepts;
  if (prune && sfpts != nullptr) {
    assert(keep == nullptr || keep->Opcode() == Op_SafePoint, "not safepoint");
    for (uint i = 0; i < sfpts->size(); i++) {
      Node* n = sfpts->at(i);
      assert(phase->get_loop(n) == this, "");
      if (n != keep && phase->is_deleteable_safept(n)) {
        phase->replace_node_and_forward_ctrl(n, n->in(TypeFunc::Control));
      }
    }
  }
}

//------------------------------counted_loop-----------------------------------
// Convert to counted loops where possible
void IdealLoopTree::counted_loop( PhaseIdealLoop *phase ) {

  // For grins, set the inner-loop flag here
  if (!_child) {
    if (_head->is_Loop()) _head->as_Loop()->set_inner_loop();
  }

  IdealLoopTree* loop = this;
  if (_head->is_CountedLoop() || phase->try_convert_to_counted_loop(_head, loop, T_INT)) {
    if (LoopStripMiningIter == 0 || _head->as_CountedLoop()->is_strip_mined()) {
      // Indicate we do not need a safepoint here
      _has_sfpt = 1;
    }

    // Remove safepoints
    bool keep_one_sfpt = !(_has_call || _has_sfpt);
    remove_safepoints(phase, keep_one_sfpt);

    // Look for induction variables
    phase->replace_parallel_iv(this);
  } else if (_head->is_LongCountedLoop() || phase->try_convert_to_counted_loop(_head, loop, T_LONG)) {
    remove_safepoints(phase, true);
  } else {
    // When StressCountedLoop is enabled, this loop may intentionally avoid a counted loop conversion.
    // This is expected behavior for the stress mode, which exercises alternative compilation paths.
    if (!StressCountedLoop) {
      assert(!_head->is_Loop() || !_head->as_Loop()->is_loop_nest_inner_loop(), "transformation to counted loop should not fail");
    }
    if (_parent != nullptr && !_irreducible) {
      // Not a counted loop. Keep one safepoint.
      bool keep_one_sfpt = true;
      remove_safepoints(phase, keep_one_sfpt);
    }
  }

  // Recursively
  assert(loop->_child != this || (loop->_head->as_Loop()->is_OuterStripMinedLoop() && _head->as_CountedLoop()->is_strip_mined()), "what kind of loop was added?");
  assert(loop->_child != this || (loop->_child->_child == nullptr && loop->_child->_next == nullptr), "would miss some loops");
  if (loop->_child && loop->_child != this) loop->_child->counted_loop(phase);
  if (loop->_next)  loop->_next ->counted_loop(phase);
}


// The Estimated Loop Clone Size:
//   CloneFactor * (~112% * BodySize + BC) + CC + FanOutTerm,
// where  BC and  CC are  totally ad-hoc/magic  "body" and "clone" constants,
// respectively, used to ensure that the node usage estimates made are on the
// safe side, for the most part. The FanOutTerm is an attempt to estimate the
// possible additional/excessive nodes generated due to data and control flow
// merging, for edges reaching outside the loop.
uint IdealLoopTree::est_loop_clone_sz(uint factor) const {

  precond(0 < factor && factor < 16);

  uint const bc = 13;
  uint const cc = 17;
  uint const sz = _body.size() + (_body.size() + 7) / 2;
  uint estimate = factor * (sz + bc) + cc;

  assert((estimate - cc) / factor == sz + bc, "overflow");

  return estimate + est_loop_flow_merge_sz();
}

// The Estimated Loop (full-) Unroll Size:
//   UnrollFactor * (~106% * BodySize) + CC + FanOutTerm,
// where CC is a (totally) ad-hoc/magic "clone" constant, used to ensure that
// node usage estimates made are on the safe side, for the most part. This is
// a "light" version of the loop clone size calculation (above), based on the
// assumption that most of the loop-construct overhead will be unraveled when
// (fully) unrolled. Defined for unroll factors larger or equal to one (>=1),
// including an overflow check and returning UINT_MAX in case of an overflow.
uint IdealLoopTree::est_loop_unroll_sz(uint factor) const {

  precond(factor > 0);

  // Take into account that after unroll conjoined heads and tails will fold.
  uint const b0 = _body.size() - EMPTY_LOOP_SIZE;
  uint const cc = 7;
  uint const sz = b0 + (b0 + 15) / 16;
  uint estimate = factor * sz + cc;

  if ((estimate - cc) / factor != sz) {
    return UINT_MAX;
  }

  return estimate + est_loop_flow_merge_sz();
}

// Estimate the growth effect (in nodes) of merging control and data flow when
// cloning a loop body, based on the amount of  control and data flow reaching
// outside of the (current) loop body.
uint IdealLoopTree::est_loop_flow_merge_sz() const {

  uint ctrl_edge_out_cnt = 0;
  uint data_edge_out_cnt = 0;

  for (uint i = 0; i < _body.size(); i++) {
    Node* node = _body.at(i);
    uint outcnt = node->outcnt();

    for (uint k = 0; k < outcnt; k++) {
      Node* out = node->raw_out(k);
      if (out == nullptr) continue;
      if (out->is_CFG()) {
        if (!is_member(_phase->get_loop(out))) {
          ctrl_edge_out_cnt++;
        }
      } else if (_phase->has_ctrl(out)) {
        Node* ctrl = _phase->get_ctrl(out);
        assert(ctrl != nullptr, "must be");
        assert(ctrl->is_CFG(), "must be");
        if (!is_member(_phase->get_loop(ctrl))) {
          data_edge_out_cnt++;
        }
      }
    }
  }
  // Use data and control count (x2.0) in estimate iff both are > 0. This is
  // a rather pessimistic estimate for the most part, in particular for some
  // complex loops, but still not enough to capture all loops.
  if (ctrl_edge_out_cnt > 0 && data_edge_out_cnt > 0) {
    return 2 * (ctrl_edge_out_cnt + data_edge_out_cnt);
  }
  return 0;
}

void IdealLoopTree::register_reachability_fence(ReachabilityFenceNode* rf) {
  if (_reachability_fences == nullptr) {
    _reachability_fences = new Node_List<ReachabilityFenceNode>();
  }
  if (!_reachability_fences->contains(rf)) {
    _reachability_fences->push(rf);
  }
}

#ifndef PRODUCT
//------------------------------dump_head--------------------------------------
// Dump 1 liner for loop header info
void IdealLoopTree::dump_head() {
  tty->sp(2 * _nest);
  tty->print("Loop: N%d/N%d ", _head->_idx, _tail->_idx);
  if (_irreducible) tty->print(" IRREDUCIBLE");
  Node* entry = _head->is_Loop() ? _head->as_Loop()->skip_strip_mined(-1)->in(LoopNode::EntryControl)
                                 : _head->in(LoopNode::EntryControl);
  const Predicates predicates(entry);
  if (predicates.loop_limit_check_predicate_block()->is_non_empty()) {
    tty->print(" limit_check");
  }
  if (predicates.short_running_long_loop_predicate_block()->is_non_empty()) {
    tty->print(" short_running");
  }
  if (UseLoopPredicate) {
    if (UseProfiledLoopPredicate && predicates.profiled_loop_predicate_block()->is_non_empty()) {
      tty->print(" profile_predicated");
    }
    if (predicates.loop_predicate_block()->is_non_empty()) {
      tty->print(" predicated");
    }
  }
  if (UseAutoVectorizationPredicate && predicates.auto_vectorization_check_block()->is_non_empty()) {
    tty->print(" auto_vectorization_check_predicate");
  }
  if (_head->is_CountedLoop()) {
    CountedLoopNode *cl = _head->as_CountedLoop();
    tty->print(" counted");

    Node* init_n = cl->init_trip();
    if (init_n  != nullptr &&  init_n->is_Con())
      tty->print(" [%d,", cl->init_trip()->get_int());
    else
      tty->print(" [int,");
    Node* limit_n = cl->limit();
    if (limit_n  != nullptr &&  limit_n->is_Con())
      tty->print("%d),", cl->limit()->get_int());
    else
      tty->print("int),");
    int stride_con  = cl->stride_con();
    if (stride_con > 0) tty->print("+");
    tty->print("%d", stride_con);

    tty->print(" (%0.f iters) ", cl->profile_trip_cnt());

    if (cl->is_pre_loop ()) tty->print(" pre" );
    if (cl->is_main_loop()) tty->print(" main");
    if (cl->is_post_loop()) tty->print(" post");
    if (cl->is_vectorized_loop()) tty->print(" vector");
    if (range_checks_present()) tty->print(" rc ");
    if (cl->is_multiversion_fast_loop())         { tty->print(" multiversion_fast"); }
    if (cl->is_multiversion_slow_loop())         { tty->print(" multiversion_slow"); }
    if (cl->is_multiversion_delayed_slow_loop()) { tty->print(" multiversion_delayed_slow"); }
  }
  if (_has_call) tty->print(" has_call");
  if (_has_sfpt) tty->print(" has_sfpt");
  if (_rce_candidate) tty->print(" rce");
  if (_reachability_fences != nullptr && _reachability_fences->size() > 0) {
    tty->print(" has_rf");
  }
  if (_safepts != nullptr && _safepts->size() > 0) {
    tty->print(" sfpts={"); _safepts->dump_simple(); tty->print(" }");
  }
  if (_required_safept != nullptr && _required_safept->size() > 0) {
    tty->print(" req={"); _required_safept->dump_simple(); tty->print(" }");
  }
  if (Verbose) {
    if (_reachability_fences != nullptr && _reachability_fences->size() > 0) {
      tty->print(" rfs={"); _reachability_fences->dump_simple(); tty->print(" }");
    }
    tty->print(" body={"); _body.dump_simple(); tty->print(" }");
  }
  if (_head->is_Loop() && _head->as_Loop()->is_strip_mined()) {
    tty->print(" strip_mined");
  }
  tty->cr();
}

//------------------------------dump-------------------------------------------
// Dump loops by loop tree
void IdealLoopTree::dump() {
  dump_head();
  if (_child) _child->dump();
  if (_next)  _next ->dump();
}

#endif

static void log_loop_tree_helper(IdealLoopTree* root, IdealLoopTree* loop, CompileLog* log) {
  if (loop == root) {
    if (loop->_child != nullptr) {
      log->begin_head("loop_tree");
      log->end_head();
      log_loop_tree_helper(root, loop->_child, log);
      log->tail("loop_tree");
      assert(loop->_next == nullptr, "what?");
    }
  } else if (loop != nullptr) {
    Node* head = loop->_head;
    log->begin_head("loop");
    log->print(" idx='%d' ", head->_idx);
    if (loop->_irreducible) log->print("irreducible='1' ");
    if (head->is_Loop()) {
      if (head->as_Loop()->is_inner_loop())        log->print("inner_loop='1' ");
      if (head->as_Loop()->is_partial_peel_loop()) log->print("partial_peel_loop='1' ");
    } else if (head->is_CountedLoop()) {
      CountedLoopNode* cl = head->as_CountedLoop();
      if (cl->is_pre_loop())  log->print("pre_loop='%d' ",  cl->main_idx());
      if (cl->is_main_loop()) log->print("main_loop='%d' ", cl->_idx);
      if (cl->is_post_loop()) log->print("post_loop='%d' ", cl->main_idx());
    }
    log->end_head();
    log_loop_tree_helper(root, loop->_child, log);
    log->tail("loop");
    log_loop_tree_helper(root, loop->_next, log);
  }
}

void PhaseIdealLoop::log_loop_tree() {
  if (C->log() != nullptr) {
    log_loop_tree_helper(_ltree_root, _ltree_root, C->log());
  }
}

// Eliminate all Parse and Template Assertion Predicates that are not associated with a loop anymore. The eliminated
// predicates will be removed during the next round of IGVN.
void PhaseIdealLoop::eliminate_useless_predicates() const {
  if (C->parse_predicate_count() == 0 && C->template_assertion_predicate_count() == 0) {
    return; // No predicates left.
  }

  EliminateUselessPredicates eliminate_useless_predicates(_igvn, _ltree_root);
  eliminate_useless_predicates.eliminate();
}

// If a post or main loop is removed due to an assert predicate, the opaque that guards the loop is not needed anymore
void PhaseIdealLoop::eliminate_useless_zero_trip_guard() {
  if (_zero_trip_guard_opaque_nodes.size() == 0) {
    return;
  }
  Unique_Node_List<const OpaqueZeroTripGuardNode> useful_zero_trip_guard_opaques_nodes;
  for (LoopTreeIterator iter(_ltree_root); !iter.done(); iter.next()) {
    IdealLoopTree* lpt = iter.current();
    if (lpt->_child == nullptr && lpt->is_counted()) {
      CountedLoopNode* head = lpt->_head->as_CountedLoop();
      OpaqueZeroTripGuardNode* opaque = head->is_canonical_loop_entry();
      if (opaque != nullptr) {
        useful_zero_trip_guard_opaques_nodes.push(opaque);
#ifdef ASSERT
        // See PhaseIdealLoop::do_unroll
        // This property is required in do_unroll, but it may not hold after cloning a loop.
        // In such a case, we bail out from unrolling, and rely on IGVN to clean up the graph.
        // We are here before loop cloning (before iteration_split), so if this property
        // does not hold, it must come from the previous round of loop optimizations, meaning
        // that IGVN failed to clean it: we will catch that here.
        // On the other hand, if this assert passes, a bailout in do_unroll means that
        // this property was broken in the current round of loop optimization (between here
        // and do_unroll), so we give a chance to IGVN to make the property true again.
        if (head->is_main_loop()) {
          assert(opaque->outcnt() == 1, "opaque node should not be shared");
          assert(opaque->in(1) == head->limit(), "After IGVN cleanup, input of opaque node must be the limit.");
        }
        if (head->is_post_loop()) {
          assert(opaque->outcnt() == 1, "opaque node should not be shared");
        }
#endif
      }
    }
  }
  for (uint i = 0; i < _zero_trip_guard_opaque_nodes.size(); ++i) {
    OpaqueZeroTripGuardNode* opaque = _zero_trip_guard_opaque_nodes.at(i);
    DEBUG_ONLY(CountedLoopNode* guarded_loop = opaque->guarded_loop());
    if (!useful_zero_trip_guard_opaques_nodes.member(opaque)) {
      IfNode* iff = opaque->if_node();
      IdealLoopTree* loop = get_loop(iff);
      while (loop != _ltree_root && loop != nullptr) {
        loop = loop->_parent;
      }
      if (loop == nullptr) {
        // unreachable from _ltree_root: zero trip guard is in a newly discovered infinite loop.
        // We can't tell if the opaque node is useful or not
        assert(guarded_loop == nullptr || guarded_loop->is_in_infinite_subgraph(), "");
      } else {
        assert(guarded_loop == nullptr, "");
        this->_igvn.replace_node(opaque, opaque->in(1));
      }
    } else {
      assert(guarded_loop != nullptr, "");
    }
  }
}

void PhaseIdealLoop::eliminate_useless_multiversion_if() {
  if (_multiversion_opaque_nodes.size() == 0) {
    return;
  }

  ResourceMark rm;
  Unique_Node_List<const OpaqueMultiversioningNode> useful_multiversioning_opaque_nodes;

  // The OpaqueMultiversioning is only used from the fast main loop in AutoVectorization, to add
  // speculative runtime-checks to the multiversion_if. Thus, a OpaqueMultiversioning is only
  // useful if it can be found from a fast main loop. If it can not be found from a fast main loop,
  // then we cannot ever use that multiversion_if to add more speculative runtime-checks, and hence
  // it is useless. If it is still in delayed mode, i.e. has not yet had any runtime-checks added,
  // then we can let it constant fold towards the fast loop.
  for (LoopTreeIterator iter(_ltree_root); !iter.done(); iter.next()) {
    IdealLoopTree* lpt = iter.current();
    if (lpt->_child == nullptr && lpt->is_counted()) {
      CountedLoopNode* head = lpt->_head->as_CountedLoop();
      if (head->is_main_loop() && head->is_multiversion_fast_loop()) {
        // There are fast_loop pre/main/post loops, but the finding traversal starts at the main
        // loop, and traverses via the fast pre loop to the multiversion_if.
        IfNode* multiversion_if = head->find_multiversion_if_from_multiversion_fast_main_loop();
        if (multiversion_if != nullptr) {
            useful_multiversioning_opaque_nodes.push(multiversion_if->in(1)->as_OpaqueMultiversioning());
        } else {
          // We could not find the multiversion_if, and would never find it again. Remove the
          // multiversion marking for consistency.
          head->set_no_multiversion();
        }
      }
    }
  }

  for (uint i = 0; i < _multiversion_opaque_nodes.size(); i++) {
    OpaqueMultiversioningNode* opaque = _multiversion_opaque_nodes.at(i);
    if (!useful_multiversioning_opaque_nodes.member(opaque)) {
      if (opaque->is_delayed_slow_loop()) {
        // We cannot hack the node directly, otherwise the slow_loop will complain that it cannot
        // find the multiversioning opaque node. Instead, we mark the opaque node as useless, and
        // it can be constant folded during IGVN.
        opaque->mark_useless(_igvn);
      }
    }
  }
}

//------------------------process_expensive_nodes-----------------------------
// Expensive nodes have their control input set to prevent the GVN
// from commoning them and as a result forcing the resulting node to
// be in a more frequent path. Use CFG information here, to change the
// control inputs so that some expensive nodes can be commoned while
// not executed more frequently.
bool PhaseIdealLoop::process_expensive_nodes() {
  assert(OptimizeExpensiveOps, "optimization off?");

  // Sort nodes to bring similar nodes together
  C->sort_expensive_nodes();

  bool progress = false;

  for (int i = 0; i < C->expensive_count(); ) {
    Node* n = C->expensive_node(i);
    int start = i;
    // Find nodes similar to n
    i++;
    for (; i < C->expensive_count() && Compile::cmp_expensive_nodes(n, C->expensive_node(i)) == 0; i++);
    int end = i;
    // And compare them two by two
    for (int j = start; j < end; j++) {
      Node* n1 = C->expensive_node(j);
      if (is_node_unreachable(n1)) {
        continue;
      }
      for (int k = j+1; k < end; k++) {
        Node* n2 = C->expensive_node(k);
        if (is_node_unreachable(n2)) {
          continue;
        }

        assert(n1 != n2, "should be pair of nodes");

        Node* c1 = n1->in(0);
        Node* c2 = n2->in(0);

        Node* parent_c1 = c1;
        Node* parent_c2 = c2;

        // The call to get_early_ctrl_for_expensive() moves the
        // expensive nodes up but stops at loops that are in a if
        // branch. See whether we can exit the loop and move above the
        // If.
        if (c1->is_Loop()) {
          parent_c1 = c1->in(1);
        }
        if (c2->is_Loop()) {
          parent_c2 = c2->in(1);
        }

        if (parent_c1 == parent_c2) {
          _igvn._worklist.push(n1);
          _igvn._worklist.push(n2);
          continue;
        }

        // Look for identical expensive node up the dominator chain.
        if (is_dominator(c1, c2)) {
          c2 = c1;
        } else if (is_dominator(c2, c1)) {
          c1 = c2;
        } else if (parent_c1->is_Proj() && parent_c1->in(0)->is_If() &&
                   parent_c2->is_Proj() && parent_c1->in(0) == parent_c2->in(0)) {
          // Both branches have the same expensive node so move it up
          // before the if.
          c1 = c2 = idom(parent_c1->in(0));
        }
        // Do the actual moves
        if (n1->in(0) != c1) {
          _igvn.replace_input_of(n1, 0, c1);
          progress = true;
        }
        if (n2->in(0) != c2) {
          _igvn.replace_input_of(n2, 0, c2);
          progress = true;
        }
      }
    }
  }

  return progress;
}

//=============================================================================
//----------------------------build_and_optimize-------------------------------
// Create a PhaseLoop.  Build the ideal Loop tree.  Map each Ideal Node to
// its corresponding LoopNode.  If 'optimize' is true, do some loop cleanups.
void PhaseIdealLoop::build_and_optimize() {
  bool do_split_ifs = (_mode == LoopOptsDefault);
  bool skip_loop_opts = (_mode == LoopOptsNone);
  bool do_max_unroll = (_mode == LoopOptsMaxUnroll);
  bool do_verify = (_mode == LoopOptsVerify);
  bool do_expand_reachability_fences = (_mode == PostLoopOptsExpandReachabilityFences);

  assert(!C->post_loop_opts_phase() || do_expand_reachability_fences || do_verify,
         "no loop opts allowed");

  bool old_progress = C->major_progress();
  uint orig_worklist_size = _igvn._worklist.size();

  // Reset major-progress flag for the driver's heuristics
  C->clear_major_progress();

#ifndef PRODUCT
  // Capture for later assert
  uint unique = C->unique();
  _loop_invokes++;
  _loop_work += unique;
#endif

  // True if the method has at least 1 irreducible loop
  _has_irreducible_loops = false;

  _created_loop_node = false;

  VectorSet visited;
  // Pre-grow the mapping from Nodes to IdealLoopTrees.
  _loop_or_ctrl.map(C->unique(), nullptr);
  memset(_loop_or_ctrl.adr(), 0, wordSize * C->unique());

  // Pre-build the top-level outermost loop tree entry
  _ltree_root = new IdealLoopTree( this, C->root(), C->root() );
  // Do not need a safepoint at the top level
  _ltree_root->_has_sfpt = 1;

  // Initialize Dominators.
  // Checked in clone_loop_predicate() during beautify_loops().
  _idom_size = 0;
  _idom      = nullptr;
  _dom_depth = nullptr;
  _dom_stk   = nullptr;

  // Empty pre-order array
  allocate_preorders();

  // Build a loop tree on the fly.  Build a mapping from CFG nodes to
  // IdealLoopTree entries.  Data nodes are NOT walked.
  build_loop_tree();
  // Check for bailout, and return
  if (C->failing()) {
    return;
  }

  // Verify that the has_loops() flag set at parse time is consistent with the just built loop tree. When the back edge
  // is an exception edge, parsing doesn't set has_loops().
  assert(_ltree_root->_child == nullptr || C->has_loops() || C->has_exception_backedge(), "parsing found no loops but there are some");
  // No loops after all
  if( !_ltree_root->_child && !_verify_only ) C->set_has_loops(false);

  // There should always be an outer loop containing the Root and Return nodes.
  // If not, we have a degenerate empty program.  Bail out in this case.
  if (!has_node(C->root())) {
    if (!_verify_only) {
      C->clear_major_progress();
      assert(false, "empty program detected during loop optimization");
      C->record_method_not_compilable("empty program detected during loop optimization");
    }
    return;
  }

  // Nothing to do, so get out
  bool stop_early = !C->has_loops() && !skip_loop_opts && !do_split_ifs && !do_max_unroll &&
                    !do_expand_reachability_fences && !_verify_me && !_verify_only;
  bool do_expensive_nodes = C->should_optimize_expensive_nodes(_igvn);
  bool do_optimize_reachability_fences = OptimizeReachabilityFences && (C->reachability_fences_count() > 0);
  if (stop_early && !do_expensive_nodes && !do_optimize_reachability_fences) {
    return;
  }

  // Set loop nesting depth
  _ltree_root->set_nest( 0 );

  // Split shared headers and insert loop landing pads.
  // Do not bother doing this on the Root loop of course.
  if( !_verify_me && !_verify_only && _ltree_root->_child ) {
    C->print_method(PHASE_BEFORE_BEAUTIFY_LOOPS, 3);
    if( _ltree_root->_child->beautify_loops( this ) ) {
      // Re-build loop tree!
      _ltree_root->_child = nullptr;
      _loop_or_ctrl.clear();
      reallocate_preorders();
      build_loop_tree();
      // Check for bailout, and return
      if (C->failing()) {
        return;
      }
      // Reset loop nesting depth
      _ltree_root->set_nest( 0 );

      C->print_method(PHASE_AFTER_BEAUTIFY_LOOPS, 3);
    }
  }

  // Build Dominators for elision of null checks & loop finding.
  // Since nodes do not have a slot for immediate dominator, make
  // a persistent side array for that info indexed on node->_idx.
  _idom_size = C->unique();
  _idom      = NEW_ARENA_ARRAY(&_arena, Node*, _idom_size);
  _dom_depth = NEW_ARENA_ARRAY(&_arena, uint,  _idom_size);
  _dom_stk   = nullptr; // Allocated on demand in recompute_dom_depth
  memset( _dom_depth, 0, _idom_size * sizeof(uint) );

  Dominators();

  if (!_verify_only) {
    // As a side effect, Dominators removed any unreachable CFG paths
    // into RegionNodes.  It doesn't do this test against Root, so
    // we do it here.
    for( uint i = 1; i < C->root()->req(); i++ ) {
      if (!_loop_or_ctrl[C->root()->in(i)->_idx]) { // Dead path into Root?
        _igvn.delete_input_of(C->root(), i);
        i--;                      // Rerun same iteration on compressed edges
      }
    }

    // Given dominators, try to find inner loops with calls that must
    // always be executed (call dominates loop tail).  These loops do
    // not need a separate safepoint.
    Node_List<Node> cisstack;
    _ltree_root->check_safepts(visited, cisstack);
  }

  // Walk the DATA nodes and place into loops.  Find earliest control
  // node.  For CFG nodes, the _loop_or_ctrl array starts out and remains
  // holding the associated IdealLoopTree pointer.  For DATA nodes, the
  // _loop_or_ctrl array holds the earliest legal controlling CFG node.

  // Allocate stack with enough space to avoid frequent realloc
  int stack_size = (C->live_nodes() >> 1) + 16; // (live_nodes>>1)+16 from Java2D stats
  Node_Stack<Node> nstack(stack_size);

  visited.clear();
  Node_List<Node> worklist;
  // Don't need C->root() on worklist since
  // it will be processed among C->top() inputs
  worklist.push(C->top());
  visited.set(C->top()->_idx); // Set C->top() as visited now
  build_loop_early( visited, worklist, nstack );

  // Given early legal placement, try finding counted loops.  This placement
  // is good enough to discover most loop invariants.
  if (!_verify_me && !_verify_only && !do_expand_reachability_fences) {
    _ltree_root->counted_loop( this );
  }

  // Find latest loop placement.  Find ideal loop placement.
  visited.clear();
  init_dom_lca_tags();
  // Need C->root() on worklist when processing outs
  worklist.push(C->root());
  NOT_PRODUCT( C->verify_graph_edges(); )
  worklist.push(C->top());
  build_loop_late( visited, worklist, nstack );
  if (C->failing()) { return; }

  if (_verify_only) {
    C->restore_major_progress(old_progress);
    assert(C->unique() == unique, "verification _mode made Nodes? ? ?");
    assert(_igvn._worklist.size() == orig_worklist_size, "shouldn't push anything");
    return;
  }

  // clear out the dead code after build_loop_late
  while (_deadlist.size()) {
    _igvn.remove_globally_dead_node(_deadlist.pop(), PhaseIterGVN::NodeOrigin::Graph);
  }

  eliminate_useless_zero_trip_guard();
  eliminate_useless_multiversion_if();

  if (stop_early) {
    assert(do_expensive_nodes || do_optimize_reachability_fences, "why are we here?");
    // Use the opportunity to optimize reachability fence nodes irrespective of
    // whether loop optimizations are performed or not.
    if (do_optimize_reachability_fences && optimize_reachability_fences()) {
      recompute_dom_depth();
      DEBUG_ONLY( if (VerifyLoopOptimizations) { verify(); } );
    }
    if (do_expensive_nodes && process_expensive_nodes()) {
      // If we made some progress when processing expensive nodes then
      // the IGVN may modify the graph in a way that will allow us to
      // make some more progress: we need to try processing expensive
      // nodes again.
      C->set_major_progress();
    }
    return;
  }

  // Some parser-inserted loop predicates could never be used by loop
  // predication or they were moved away from loop during some optimizations.
  // For example, peeling. Eliminate them before next loop optimizations.
  eliminate_useless_predicates();

#ifndef PRODUCT
  C->verify_graph_edges();
  if (_verify_me) {             // Nested verify pass?
    // Check to see if the verify _mode is broken
    assert(C->unique() == unique, "non-optimize _mode made Nodes? ? ?");
    return;
  }
  DEBUG_ONLY( if (VerifyLoopOptimizations) { verify(); } );
  if (TraceLoopOpts && C->has_loops()) {
    _ltree_root->dump();
  }
#endif

  if (do_optimize_reachability_fences && optimize_reachability_fences()) {
    recompute_dom_depth();
    DEBUG_ONLY( if (VerifyLoopOptimizations) { verify(); } );
  }

  if (do_expand_reachability_fences) {
    assert(C->post_loop_opts_phase(), "required");
    if (expand_reachability_fences()) {
      recompute_dom_depth();
      DEBUG_ONLY( if (VerifyLoopOptimizations) { verify(); } );
    }
    return;
  }

  assert(!C->post_loop_opts_phase(), "required");

  if (skip_loop_opts) {
    C->restore_major_progress(old_progress);
    return;
  }

  if (do_max_unroll) {
    for (LoopTreeIterator iter(_ltree_root); !iter.done(); iter.next()) {
      IdealLoopTree* lpt = iter.current();
      if (lpt->is_innermost() && lpt->_allow_optimizations && !lpt->_has_call && lpt->is_counted()) {
        lpt->compute_trip_count(this, T_INT);
        if (!lpt->do_one_iteration_loop(this) &&
            !lpt->do_remove_empty_loop(this)) {
          AutoNodeBudget node_budget(this);
          if (lpt->_head->as_CountedLoop()->is_normal_loop() &&
              lpt->policy_maximally_unroll(this)) {
            memset( worklist.adr(), 0, worklist.max()*sizeof(Node*) );
            do_maximally_unroll(lpt, worklist);
          }
        }
      }
    }

    C->restore_major_progress(old_progress);
    return;
  }

  if (ReassociateInvariants && !C->major_progress()) {
    // Reassociate invariants and prep for split_thru_phi
    for (LoopTreeIterator iter(_ltree_root); !iter.done(); iter.next()) {
      IdealLoopTree* lpt = iter.current();
      if (!lpt->is_loop()) {
        continue;
      }
      Node* head = lpt->_head;
      if (!lpt->is_innermost()) continue;

      // check for vectorized loops, any reassociation of invariants was already done
      if (head->is_CountedLoop() && head->as_CountedLoop()->is_unroll_only()) {
        continue;
      } else {
        AutoNodeBudget node_budget(this);
        lpt->reassociate_invariants(this);
      }
      // Because RCE opportunities can be masked by split_thru_phi,
      // look for RCE candidates and inhibit split_thru_phi
      // on just their loop-phi's for this pass of loop opts
      if (SplitIfBlocks && do_split_ifs &&
          head->is_BaseCountedLoop() &&
          head->as_BaseCountedLoop()->is_valid_counted_loop(head->as_BaseCountedLoop()->bt()) &&
          (lpt->policy_range_check(this, true, T_LONG) ||
           (head->is_CountedLoop() && lpt->policy_range_check(this, true, T_INT)))) {
        lpt->_rce_candidate = 1; // = true
      }
    }
  }

  // Check for aggressive application of split-if and other transforms
  // that require basic-block info (like cloning through Phi's)
  if (!C->major_progress() && SplitIfBlocks && do_split_ifs) {
    visited.clear();
    split_if_with_blocks(visited, nstack);
    if (C->failing()) {
      return;
    }
    DEBUG_ONLY( if (VerifyLoopOptimizations) { verify(); } );
  }

  if (!C->major_progress() && do_expensive_nodes && process_expensive_nodes()) {
    C->set_major_progress();
  }

  // Perform loop predication before iteration splitting
  if (UseLoopPredicate && C->has_loops() && !C->major_progress() && (C->parse_predicate_count() > 0)) {
    _ltree_root->_child->loop_predication(this);
  }

  if (OptimizeFill && UseLoopPredicate && C->has_loops() && !C->major_progress()) {
    if (do_intrinsify_fill()) {
      C->set_major_progress();
    }
  }

  // Perform iteration-splitting on inner loops.  Split iterations to avoid
  // range checks or one-shot null checks.

  // If split-if's didn't hack the graph too bad (no CFG changes)
  // then do loop opts.
  if (C->has_loops() && !C->major_progress()) {
    memset( worklist.adr(), 0, worklist.max()*sizeof(Node*) );
    _ltree_root->_child->iteration_split( this, worklist );
    // No verify after peeling!  GCM has hoisted code out of the loop.
    // After peeling, the hoisted code could sink inside the peeled area.
    // The peeling code does not try to recompute the best location for
    // all the code before the peeled area, so the verify pass will always
    // complain about it.
  }

  // Check for bailout, and return
  if (C->failing()) {
    return;
  }

  // Do verify graph edges in any case
  NOT_PRODUCT( C->verify_graph_edges(); );

  if (!do_split_ifs) {
    // We saw major progress in Split-If to get here.  We forced a
    // pass with unrolling and not split-if, however more split-if's
    // might make progress.  If the unrolling didn't make progress
    // then the major-progress flag got cleared and we won't try
    // another round of Split-If.  In particular the ever-common
    // instance-of/check-cast pattern requires at least 2 rounds of
    // Split-If to clear out.
    C->set_major_progress();
  }

  // Repeat loop optimizations if new loops were seen
  if (created_loop_node()) {
    C->set_major_progress();
  }

  // Auto-vectorize main-loop
  if (C->do_superword() && C->has_loops() && !C->major_progress()) {
    Compile::TracePhase tp(_t_autoVectorize);

    // Shared data structures for all AutoVectorizations, to reduce allocations
    // of large arrays.
    VSharedData vshared;
    for (LoopTreeIterator iter(_ltree_root); !iter.done(); iter.next()) {
      IdealLoopTree* lpt = iter.current();
      AutoVectorizeStatus status = auto_vectorize(lpt, vshared);

      if (status == AutoVectorizeStatus::TriedAndFailed) {
        // We tried vectorization, but failed. From now on only unroll the loop.
        CountedLoopNode* cl = lpt->_head->as_CountedLoop();
        if (cl->has_passed_slp()) {
          C->set_major_progress();
          cl->set_notpassed_slp();
          cl->mark_do_unroll_only();
        }
      }
    }
  }

  // Keep loop predicates and perform optimizations with them
  // until no more loop optimizations could be done.
  // After that switch predicates off and do more loop optimizations.
  if (!C->major_progress() && (C->parse_predicate_count() > 0)) {
    C->mark_parse_predicate_nodes_useless(_igvn);
    assert(C->parse_predicate_count() == 0, "should be zero now");
    if (TraceLoopOpts) {
      tty->print_cr("PredicatesOff");
    }
    C->set_major_progress();
  }
}

#ifndef PRODUCT
//------------------------------print_statistics-------------------------------
int PhaseIdealLoop::_loop_invokes=0;// Count of PhaseIdealLoop invokes
int PhaseIdealLoop::_loop_work=0; // Sum of PhaseIdealLoop x unique
volatile int PhaseIdealLoop::_long_loop_candidates=0; // Number of long loops seen
volatile int PhaseIdealLoop::_long_loop_nests=0; // Number of long loops successfully transformed to a nest
// Number of long loops successfully transformed to a counted loop
volatile int CountedLoopConverter::_long_loop_counted_loops = 0;
void PhaseIdealLoop::print_statistics() {
  tty->print_cr("PhaseIdealLoop=%d, sum _unique=%d, long loops=%d/%d/%d",
                _loop_invokes,
                _loop_work,
                CountedLoopConverter::_long_loop_counted_loops,
                _long_loop_nests,
                _long_loop_candidates);
}
#endif

#ifdef ASSERT
// Build a verify-only PhaseIdealLoop, and see that it agrees with "this".
void PhaseIdealLoop::verify() const {
  ResourceMark rm;
  bool old_progress = C->major_progress();
  bool success = true;

  PhaseIdealLoop phase_verify(_igvn, this);
  if (C->failing_internal()) {
    return;
  }

  // Verify ctrl and idom of every node.
  success &= verify_idom_and_nodes(C->root(), &phase_verify);

  // Verify loop-tree.
  success &= _ltree_root->verify_tree(phase_verify._ltree_root);

  assert(success, "VerifyLoopOptimizations failed");

  // Major progress was cleared by creating a verify version of PhaseIdealLoop.
  C->restore_major_progress(old_progress);
}

// Perform a BFS starting at n, through all inputs.
// Call verify_idom and verify_node on all nodes of BFS traversal.
bool PhaseIdealLoop::verify_idom_and_nodes(Node* root, const PhaseIdealLoop* phase_verify) const {
  Unique_Node_List<Node> worklist;
  worklist.push(root);
  bool success = true;
  for (uint i = 0; i < worklist.size(); i++) {
    Node* n = worklist.at(i);
    // process node
    success &= verify_idom(n, phase_verify);
    success &= verify_loop_ctrl(n, phase_verify);
    // visit inputs
    for (uint j = 0; j < n->req(); j++) {
      if (n->in(j) != nullptr) {
        worklist.push(n->in(j));
      }
    }
  }
  return success;
}

// Verify dominator structure (IDOM).
bool PhaseIdealLoop::verify_idom(Node* n, const PhaseIdealLoop* phase_verify) const {
  // Verify IDOM for all CFG nodes (except root).
  if (!n->is_CFG() || n->is_Root()) {
    return true; // pass
  }

  if (n->_idx >= _idom_size) {
    tty->print("CFG Node with no idom: ");
    n->dump();
    return false; // fail
  }

  Node* id = idom_no_update(n);
  Node* id_verify = phase_verify->idom_no_update(n);
  if (id != id_verify) {
    tty->print("Mismatching idom for node: ");
    n->dump();
    tty->print("  We have idom: ");
    id->dump();
    tty->print("  Verify has idom: ");
    id_verify->dump();
    tty->cr();
    return false; // fail
  }
  return true; // pass
}

// Verify "_loop_or_ctrl": control and loop membership.
//  (0) _loop_or_ctrl[i] == nullptr -> node not reachable.
//  (1) has_ctrl -> check lowest bit. 1 -> data node. 0 -> ctrl node.
//  (2) has_ctrl true: get_ctrl_no_update returns ctrl of data node.
//  (3) has_ctrl false: get_loop_idx returns IdealLoopTree for ctrl node.
bool PhaseIdealLoop::verify_loop_ctrl(Node* n, const PhaseIdealLoop* phase_verify) const {
  const uint i = n->_idx;
  // The loop-tree was built from def to use (top-down).
  // The verification happens from use to def (bottom-up).
  // We may thus find nodes during verification that are not in the loop-tree.
  if (_loop_or_ctrl[i] == nullptr || phase_verify->_loop_or_ctrl[i] == nullptr) {
    if (_loop_or_ctrl[i] != nullptr || phase_verify->_loop_or_ctrl[i] != nullptr) {
      tty->print_cr("Was reachable in only one. this %d, verify %d.",
                 _loop_or_ctrl[i] != nullptr, phase_verify->_loop_or_ctrl[i] != nullptr);
      n->dump();
      return false; // fail
    }
    // Not reachable for both.
    return true; // pass
  }

  if (n->is_CFG() == has_ctrl(n)) {
    tty->print_cr("Exactly one should be true: %d for is_CFG, %d for has_ctrl.", n->is_CFG(), has_ctrl(n));
    n->dump();
    return false; // fail
  }

  if (has_ctrl(n) != phase_verify->has_ctrl(n)) {
    tty->print_cr("Mismatch has_ctrl: %d for this, %d for verify.", has_ctrl(n), phase_verify->has_ctrl(n));
    n->dump();
    return false; // fail
  } else if (has_ctrl(n)) {
    assert(phase_verify->has_ctrl(n), "sanity");
    // n is a data node.
    // Verify that its ctrl is the same.

    // Broken part of VerifyLoopOptimizations (A)
    // Reason:
    //   BUG, wrong control set for example in
    //   PhaseIdealLoop::split_if_with_blocks
    //   at "set_ctrl(x, new_ctrl);"
    /*
    if( _loop_or_ctrl[i] != loop_verify->_loop_or_ctrl[i] &&
        get_ctrl_no_update(n) != loop_verify->get_ctrl_no_update(n) ) {
      tty->print("Mismatched control setting for: ");
      n->dump();
      if( fail++ > 10 ) return;
      Node *c = get_ctrl_no_update(n);
      tty->print("We have it as: ");
      if( c->in(0) ) c->dump();
        else tty->print_cr("N%d",c->_idx);
      tty->print("Verify thinks: ");
      if( loop_verify->has_ctrl(n) )
        loop_verify->get_ctrl_no_update(n)->dump();
      else
        loop_verify->get_loop_idx(n)->dump();
      tty->cr();
    }
    */
    return true; // pass
  } else {
    assert(!phase_verify->has_ctrl(n), "sanity");
    // n is a ctrl node.
    // Verify that not has_ctrl, and that get_loop_idx is the same.

    // Broken part of VerifyLoopOptimizations (B)
    // Reason:
    //   NeverBranch node for example is added to loop outside its scope.
    //   Once we run build_loop_tree again, it is added to the correct loop.
    /*
    if (!C->major_progress()) {
      // Loop selection can be messed up if we did a major progress
      // operation, like split-if.  Do not verify in that case.
      IdealLoopTree *us = get_loop_idx(n);
      IdealLoopTree *them = loop_verify->get_loop_idx(n);
      if( us->_head != them->_head ||  us->_tail != them->_tail ) {
        tty->print("Unequals loops for: ");
        n->dump();
        if( fail++ > 10 ) return;
        tty->print("We have it as: ");
        us->dump();
        tty->print("Verify thinks: ");
        them->dump();
        tty->cr();
      }
    }
    */
    return true; // pass
  }
}

static int compare_tree(IdealLoopTree* const& a, IdealLoopTree* const& b) {
  assert(a != nullptr && b != nullptr, "must be");
  return a->_head->_idx - b->_head->_idx;
}

GrowableArray<IdealLoopTree*> IdealLoopTree::collect_sorted_children() const {
  GrowableArray<IdealLoopTree*> children;
  IdealLoopTree* child = _child;
  while (child != nullptr) {
    assert(child->_parent == this, "all must be children of this");
    children.insert_sorted<compare_tree>(child);
    child = child->_next;
  }
  return children;
}

// Verify that tree structures match. Because the CFG can change, siblings
// within the loop tree can be reordered. We attempt to deal with that by
// reordering the verify's loop tree if possible.
bool IdealLoopTree::verify_tree(IdealLoopTree* loop_verify) const {
  assert(_head == loop_verify->_head, "mismatched loop head");
  assert(this->_parent != nullptr || this->_next == nullptr, "is_root_loop implies has_no_sibling");

  // Collect the children
  GrowableArray<IdealLoopTree*> children = collect_sorted_children();
  GrowableArray<IdealLoopTree*> children_verify = loop_verify->collect_sorted_children();

  bool success = true;

  // Compare the two children lists
  for (int i = 0, j = 0; i < children.length() || j < children_verify.length(); ) {
    IdealLoopTree* child        = nullptr;
    IdealLoopTree* child_verify = nullptr;
    // Read from both lists, if possible.
    if (i < children.length()) {
      child = children.at(i);
    }
    if (j < children_verify.length()) {
      child_verify = children_verify.at(j);
    }
    assert(child != nullptr || child_verify != nullptr, "must find at least one");
    if (child != nullptr && child_verify != nullptr && child->_head != child_verify->_head) {
      // We found two non-equal children. Select the smaller one.
      if (child->_head->_idx < child_verify->_head->_idx) {
        child_verify = nullptr;
      } else {
        child = nullptr;
      }
    }
    // Process the two children, or potentially log the failure if we only found one.
    if (child_verify == nullptr) {
      if (child->_irreducible && Compile::current()->major_progress()) {
        // Irreducible loops can pick a different header (one of its entries).
      } else {
        tty->print_cr("We have a loop that verify does not have");
        child->dump();
        success = false;
      }
      i++; // step for this
    } else if (child == nullptr) {
      if (child_verify->_irreducible && Compile::current()->major_progress()) {
        // Irreducible loops can pick a different header (one of its entries).
      } else if (child_verify->_head->as_Region()->is_in_infinite_subgraph()) {
        // Infinite loops do not get attached to the loop-tree on their first visit.
        // "this" runs before "loop_verify". It is thus possible that we find the
        // infinite loop only for "child_verify". Only finding it with "child" would
        // mean that we lost it, which is not ok.
      } else {
        tty->print_cr("Verify has a loop that we do not have");
        child_verify->dump();
        success = false;
      }
      j++; // step for verify
    } else {
      assert(child->_head == child_verify->_head, "We have both and they are equal");
      success &= child->verify_tree(child_verify); // Recursion
      i++; // step for this
      j++; // step for verify
    }
  }

  // Broken part of VerifyLoopOptimizations (D)
  // Reason:
  //   split_if has to update the _tail, if it is modified. But that is done by
  //   checking to what loop the iff belongs to. That info can be wrong, and then
  //   we do not update the _tail correctly.
  /*
  Node *tail = _tail;           // Inline a non-updating version of
  while( !tail->in(0) )         // the 'tail()' call.
    tail = tail->in(1);
  assert( tail == loop->_tail, "mismatched loop tail" );
  */

  if (_head->is_CountedLoop()) {
    CountedLoopNode *cl = _head->as_CountedLoop();

    Node* ctrl     = cl->init_control();
    Node* back     = cl->back_control();
    assert(ctrl != nullptr && ctrl->is_CFG(), "sane loop in-ctrl");
    assert(back != nullptr && back->is_CFG(), "sane loop backedge");
    cl->loopexit(); // assert implied
  }

  // Broken part of VerifyLoopOptimizations (E)
  // Reason:
  //   PhaseIdealLoop::split_thru_region creates new nodes for loop that are not added
  //   to the loop body. Or maybe they are not added to the correct loop.
  //   at "Node* x = n->clone();"
  /*
  // Innermost loops need to verify loop bodies,
  // but only if no 'major_progress'
  int fail = 0;
  if (!Compile::current()->major_progress() && _child == nullptr) {
    for( uint i = 0; i < _body.size(); i++ ) {
      Node *n = _body.at(i);
      if (n->outcnt() == 0)  continue; // Ignore dead
      uint j;
      for( j = 0; j < loop->_body.size(); j++ )
        if( loop->_body.at(j) == n )
          break;
      if( j == loop->_body.size() ) { // Not found in loop body
        // Last ditch effort to avoid assertion: Its possible that we
        // have some users (so outcnt not zero) but are still dead.
        // Try to find from root.
        if (Compile::current()->root()->find(n->_idx)) {
          fail++;
          tty->print("We have that verify does not: ");
          n->dump();
        }
      }
    }
    for( uint i2 = 0; i2 < loop->_body.size(); i2++ ) {
      Node *n = loop->_body.at(i2);
      if (n->outcnt() == 0)  continue; // Ignore dead
      uint j;
      for( j = 0; j < _body.size(); j++ )
        if( _body.at(j) == n )
          break;
      if( j == _body.size() ) { // Not found in loop body
        // Last ditch effort to avoid assertion: Its possible that we
        // have some users (so outcnt not zero) but are still dead.
        // Try to find from root.
        if (Compile::current()->root()->find(n->_idx)) {
          fail++;
          tty->print("Verify has that we do not: ");
          n->dump();
        }
      }
    }
    assert( !fail, "loop body mismatch" );
  }
  */
  return success;
}
#endif

//------------------------------set_idom---------------------------------------
void PhaseIdealLoop::set_idom(Node* d, Node* n, uint dom_depth) {
  _nesting.check(); // Check if a potential reallocation in the resource arena is safe
  uint idx = d->_idx;
  if (idx >= _idom_size) {
    uint newsize = next_power_of_2(idx);
    _idom      = REALLOC_ARENA_ARRAY(&_arena, _idom, _idom_size, newsize);
    _dom_depth = REALLOC_ARENA_ARRAY(&_arena, _dom_depth, _idom_size, newsize);
    memset( _dom_depth + _idom_size, 0, (newsize - _idom_size) * sizeof(uint) );
    _idom_size = newsize;
  }
  _idom[idx] = n;
  _dom_depth[idx] = dom_depth;
}

//------------------------------recompute_dom_depth---------------------------------------
// The dominator tree is constructed with only parent pointers.
// This recomputes the depth in the tree by first tagging all
// nodes as "no depth yet" marker.  The next pass then runs up
// the dom tree from each node marked "no depth yet", and computes
// the depth on the way back down.
void PhaseIdealLoop::recompute_dom_depth() {
  uint no_depth_marker = C->unique();
  uint i;
  // Initialize depth to "no depth yet" and realize all lazy updates
  for (i = 0; i < _idom_size; i++) {
    // Only indices with a _dom_depth has a Node* or null (otherwise uninitialized).
    if (_dom_depth[i] > 0 && _idom[i] != nullptr) {
      _dom_depth[i] = no_depth_marker;

      // heal _idom if it has a fwd mapping in _loop_or_ctrl
      if (_idom[i]->in(0) == nullptr) {
        idom(i);
      }
    }
  }
  if (_dom_stk == nullptr) {
    uint init_size = C->live_nodes() / 100; // Guess that 1/100 is a reasonable initial size.
    if (init_size < 10) init_size = 10;
    _dom_stk = new GrowableArray<uint>(init_size);
  }
  // Compute new depth for each node.
  for (i = 0; i < _idom_size; i++) {
    uint j = i;
    // Run up the dom tree to find a node with a depth
    while (_dom_depth[j] == no_depth_marker) {
      _dom_stk->push(j);
      j = _idom[j]->_idx;
    }
    // Compute the depth on the way back down this tree branch
    uint dd = _dom_depth[j] + 1;
    while (_dom_stk->length() > 0) {
      uint j = _dom_stk->pop();
      _dom_depth[j] = dd;
      dd++;
    }
  }
}

//------------------------------sort-------------------------------------------
// Insert 'loop' into the existing loop tree.  'innermost' is a leaf of the
// loop tree, not the root.
IdealLoopTree *PhaseIdealLoop::sort( IdealLoopTree *loop, IdealLoopTree *innermost ) {
  if( !innermost ) return loop; // New innermost loop

  int loop_preorder = get_preorder(loop->_head); // Cache pre-order number
  assert( loop_preorder, "not yet post-walked loop" );
  IdealLoopTree **pp = &innermost;      // Pointer to previous next-pointer
  IdealLoopTree *l = *pp;               // Do I go before or after 'l'?

  // Insert at start of list
  while( l ) {                  // Insertion sort based on pre-order
    if( l == loop ) return innermost; // Already on list!
    int l_preorder = get_preorder(l->_head); // Cache pre-order number
    assert( l_preorder, "not yet post-walked l" );
    // Check header pre-order number to figure proper nesting
    if( loop_preorder > l_preorder )
      break;                    // End of insertion
    // If headers tie (e.g., shared headers) check tail pre-order numbers.
    // Since I split shared headers, you'd think this could not happen.
    // BUT: I must first do the preorder numbering before I can discover I
    // have shared headers, so the split headers all get the same preorder
    // number as the RegionNode they split from.
    if( loop_preorder == l_preorder &&
        get_preorder(loop->_tail) < get_preorder(l->_tail) )
      break;                    // Also check for shared headers (same pre#)
    pp = &l->_parent;           // Chain up list
    l = *pp;
  }
  // Link into list
  // Point predecessor to me
  *pp = loop;
  // Point me to successor
  IdealLoopTree *p = loop->_parent;
  loop->_parent = l;            // Point me to successor
  if( p ) sort( p, innermost ); // Insert my parents into list as well
  return innermost;
}

//------------------------------build_loop_tree--------------------------------
// I use a modified Vick/Tarjan algorithm.  I need pre- and a post- visit
// bits.  The _loop_or_ctrl[] array is mapped by Node index and holds a null for
// not-yet-pre-walked, pre-order # for pre-but-not-post-walked and holds the
// tightest enclosing IdealLoopTree for post-walked.
//
// During my forward walk I do a short 1-layer lookahead to see if I can find
// a loop backedge with that doesn't have any work on the backedge.  This
// helps me construct nested loops with shared headers better.
//
// Once I've done the forward recursion, I do the post-work.  For each child
// I check to see if there is a backedge.  Backedges define a loop!  I
// insert an IdealLoopTree at the target of the backedge.
//
// During the post-work I also check to see if I have several children
// belonging to different loops.  If so, then this Node is a decision point
// where control flow can choose to change loop nests.  It is at this
// decision point where I can figure out how loops are nested.  At this
// time I can properly order the different loop nests from my children.
// Note that there may not be any backedges at the decision point!
//
// Since the decision point can be far removed from the backedges, I can't
// order my loops at the time I discover them.  Thus at the decision point
// I need to inspect loop header pre-order numbers to properly nest my
// loops.  This means I need to sort my childrens' loops by pre-order.
// The sort is of size number-of-control-children, which generally limits
// it to size 2 (i.e., I just choose between my 2 target loops).
void PhaseIdealLoop::build_loop_tree() {
  // Allocate stack of size C->live_nodes()/2 to avoid frequent realloc
  GrowableArray <Node *> bltstack(C->live_nodes() >> 1);
  Node *n = C->root();
  bltstack.push(n);
  int pre_order = 1;
  int stack_size;

  while ( ( stack_size = bltstack.length() ) != 0 ) {
    n = bltstack.top(); // Leave node on stack
    if ( !is_visited(n) ) {
      // ---- Pre-pass Work ----
      // Pre-walked but not post-walked nodes need a pre_order number.

      set_preorder_visited( n, pre_order ); // set as visited

      // ---- Scan over children ----
      // Scan first over control projections that lead to loop headers.
      // This helps us find inner-to-outer loops with shared headers better.

      // Scan children's children for loop headers.
      for ( int i = n->outcnt() - 1; i >= 0; --i ) {
        Node* m = n->raw_out(i);       // Child
        if( m->is_CFG() && !is_visited(m) ) { // Only for CFG children
          // Scan over children's children to find loop
          for (DUIterator_Fast jmax, j = m->fast_outs(jmax); j < jmax; j++) {
            Node* l = m->fast_out(j);
            if( is_visited(l) &&       // Been visited?
                !is_postvisited(l) &&  // But not post-visited
                get_preorder(l) < pre_order ) { // And smaller pre-order
              // Found!  Scan the DFS down this path before doing other paths
              bltstack.push(m);
              break;
            }
          }
        }
      }
      pre_order++;
    }
    else if ( !is_postvisited(n) ) {
      // Note: build_loop_tree_impl() adds out edges on rare occasions,
      // such as com.sun.rsasign.am::a.
      // For non-recursive version, first, process current children.
      // On next iteration, check if additional children were added.
      for ( int k = n->outcnt() - 1; k >= 0; --k ) {
        Node* u = n->raw_out(k);
        if ( u->is_CFG() && !is_visited(u) ) {
          bltstack.push(u);
        }
      }
      if ( bltstack.length() == stack_size ) {
        // There were no additional children, post visit node now
        (void)bltstack.pop(); // Remove node from stack
        pre_order = build_loop_tree_impl(n, pre_order);
        // Check for bailout
        if (C->failing()) {
          return;
        }
        // Check to grow _preorders[] array for the case when
        // build_loop_tree_impl() adds new nodes.
        check_grow_preorders();
      }
    }
    else {
      (void)bltstack.pop(); // Remove post-visited node from stack
    }
  }
  DEBUG_ONLY(verify_regions_in_irreducible_loops();)
}

//------------------------------build_loop_tree_impl---------------------------
int PhaseIdealLoop::build_loop_tree_impl(Node* n, int pre_order) {
  // ---- Post-pass Work ----
  // Pre-walked but not post-walked nodes need a pre_order number.

  // Tightest enclosing loop for this Node
  IdealLoopTree *innermost = nullptr;

  // For all children, see if any edge is a backedge.  If so, make a loop
  // for it.  Then find the tightest enclosing loop for the self Node.
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    Node* m = n->fast_out(i);   // Child
    if (n == m) continue;      // Ignore control self-cycles
    if (!m->is_CFG()) continue;// Ignore non-CFG edges

    IdealLoopTree *l;           // Child's loop
    if (!is_postvisited(m)) {  // Child visited but not post-visited?
      // Found a backedge
      assert(get_preorder(m) < pre_order, "should be backedge");
      // Check for the RootNode, which is already a LoopNode and is allowed
      // to have multiple "backedges".
      if (m == C->root()) {     // Found the root?
        l = _ltree_root;        // Root is the outermost LoopNode
      } else {                  // Else found a nested loop
        // Insert a LoopNode to mark this loop.
        l = new IdealLoopTree(this, m, n);
      } // End of Else found a nested loop
      if (!has_loop(m)) {        // If 'm' does not already have a loop set
        set_loop(m, l);         // Set loop header to loop now
      }
    } else {                    // Else not a nested loop
      if (!_loop_or_ctrl[m->_idx]) continue; // Dead code has no loop
      IdealLoopTree* m_loop = get_loop(m);
      l = m_loop;          // Get previously determined loop
      // If successor is header of a loop (nest), move up-loop till it
      // is a member of some outer enclosing loop.  Since there are no
      // shared headers (I've split them already) I only need to go up
      // at most 1 level.
      while (l && l->_head == m) { // Successor heads loop?
        l = l->_parent;         // Move up 1 for me
      }
      // If this loop is not properly parented, then this loop
      // has no exit path out, i.e. its an infinite loop.
      if (!l) {
        // Make loop "reachable" from root so the CFG is reachable.  Basically
        // insert a bogus loop exit that is never taken.  'm', the loop head,
        // points to 'n', one (of possibly many) fall-in paths.  There may be
        // many backedges as well.

        if (!_verify_only) {
          // Insert the NeverBranch between 'm' and it's control user.
          NeverBranchNode *iff = new NeverBranchNode( m );
          _igvn.register_new_node_with_optimizer(iff);
          set_loop(iff, m_loop);
          Node *if_t = new CProjNode( iff, 0 );
          _igvn.register_new_node_with_optimizer(if_t);
          set_loop(if_t, m_loop);

          Node* cfg = nullptr;       // Find the One True Control User of m
          for (DUIterator_Fast jmax, j = m->fast_outs(jmax); j < jmax; j++) {
            Node* x = m->fast_out(j);
            if (x->is_CFG() && x != m && x != iff)
              { cfg = x; break; }
          }
          assert(cfg != nullptr, "must find the control user of m");
          uint k = 0;             // Probably cfg->in(0)
          while( cfg->in(k) != m ) k++; // But check in case cfg is a Region
          _igvn.replace_input_of(cfg, k, if_t); // Now point to NeverBranch

          // Now create the never-taken loop exit
          Node *if_f = new CProjNode( iff, 1 );
          _igvn.register_new_node_with_optimizer(if_f);
          set_loop(if_f, _ltree_root);
          // Find frame ptr for Halt.  Relies on the optimizer
          // V-N'ing.  Easier and quicker than searching through
          // the program structure.
          Node *frame = new ParmNode( C->start(), TypeFunc::FramePtr );
          _igvn.register_new_node_with_optimizer(frame);
          // Halt & Catch Fire
          Node* halt = new HaltNode(if_f, frame, "never-taken loop exit reached");
          _igvn.register_new_node_with_optimizer(halt);
          set_loop(halt, _ltree_root);
          _igvn.add_input_to(C->root(), halt);
        }
        set_loop(C->root(), _ltree_root);
        // move to outer most loop with same header
        l = m_loop;
        while (true) {
          IdealLoopTree* next = l->_parent;
          if (next == nullptr || next->_head != m) {
            break;
          }
          l = next;
        }
        // properly insert infinite loop in loop tree
        sort(_ltree_root, l);
        // fix child link from parent
        IdealLoopTree* p = l->_parent;
        l->_next = p->_child;
        p->_child = l;
        // code below needs enclosing loop
        l = l->_parent;
      }
    }
    if (is_postvisited(l->_head)) {
      // We are currently visiting l, but its head has already been post-visited.
      // l is irreducible: we just found a second entry m.
      _has_irreducible_loops = true;
      RegionNode* secondary_entry = m->as_Region();

      if (!secondary_entry->can_be_irreducible_entry()) {
        assert(!VerifyNoNewIrreducibleLoops, "A new irreducible loop was created after parsing.");
        C->record_method_not_compilable("A new irreducible loop was created after parsing.");
        return pre_order;
      }

      // Walk up the loop-tree, mark all loops that are already post-visited as irreducible
      // Since m is a secondary entry to them all.
      while( is_postvisited(l->_head) ) {
        l->_irreducible = 1; // = true
        RegionNode* head = l->_head->as_Region();
        if (!head->can_be_irreducible_entry()) {
          assert(!VerifyNoNewIrreducibleLoops, "A new irreducible loop was created after parsing.");
          C->record_method_not_compilable("A new irreducible loop was created after parsing.");
          return pre_order;
        }
        l = l->_parent;
        // Check for bad CFG here to prevent crash, and bailout of compile
        if (l == nullptr) {
#ifndef PRODUCT
          if (TraceLoopOpts) {
            tty->print_cr("bailout: unhandled CFG: infinite irreducible loop");
            m->dump();
          }
#endif
          // This is a rare case that we do not want to handle in C2.
          C->record_method_not_compilable("unhandled CFG detected during loop optimization");
          return pre_order;
        }
      }
    }
    if (!_verify_only) {
      C->set_has_irreducible_loop(_has_irreducible_loops);
    }

    // This Node might be a decision point for loops.  It is only if
    // it's children belong to several different loops.  The sort call
    // does a trivial amount of work if there is only 1 child or all
    // children belong to the same loop.  If however, the children
    // belong to different loops, the sort call will properly set the
    // _parent pointers to show how the loops nest.
    //
    // In any case, it returns the tightest enclosing loop.
    innermost = sort( l, innermost );
  }

  // Def-use info will have some dead stuff; dead stuff will have no
  // loop decided on.

  // Am I a loop header?  If so fix up my parent's child and next ptrs.
  if( innermost && innermost->_head == n ) {
    assert( get_loop(n) == innermost, "" );
    IdealLoopTree *p = innermost->_parent;
    IdealLoopTree *l = innermost;
    while (p && l->_head == n) {
      l->_next = p->_child;     // Put self on parents 'next child'
      p->_child = l;            // Make self as first child of parent
      l = p;                    // Now walk up the parent chain
      p = l->_parent;
    }
  } else {
    // Note that it is possible for a LoopNode to reach here, if the
    // backedge has been made unreachable (hence the LoopNode no longer
    // denotes a Loop, and will eventually be removed).

    // Record tightest enclosing loop for self.  Mark as post-visited.
    set_loop(n, innermost);
    // Also record has_call flag early on
    if (innermost) {
      if( n->is_Call() && !n->is_CallLeaf() && !n->is_macro() ) {
        // Do not count uncommon calls
        if( !n->is_CallStaticJava() || !n->as_CallStaticJava()->_name ) {
          Node *iff = n->in(0)->in(0);
          // No any calls for vectorized loops.
          if (C->do_superword() ||
              !iff->is_If() ||
              (n->in(0)->Opcode() == Op_IfFalse && (1.0 - iff->as_If()->_prob) >= 0.01) ||
              iff->as_If()->_prob >= 0.01) {
            innermost->_has_call = 1;
          }
        }
      } else if (n->is_Allocate() && n->as_Allocate()->is_scalar_replaceable()) {
        // Disable loop optimizations if the loop has a scalar replaceable
        // allocation. This disabling may cause a potential performance lost
        // if the allocation is not eliminated for some reason.
        innermost->_allow_optimizations = false;
        innermost->_has_call = 1; // = true
      } else if (n->Opcode() == Op_SafePoint) {
        // Record all safepoints in this loop.
        if (innermost->_safepts == nullptr) innermost->_safepts = new Node_List<SafePointNode>();
        innermost->_safepts->push(n->as_SafePoint());
      } else if (n->is_ReachabilityFence()) {
        innermost->register_reachability_fence(n->as_ReachabilityFence());
      }
    }
  }

  // Flag as post-visited now
  set_postvisited(n);
  return pre_order;
}

#ifdef ASSERT
//--------------------------verify_regions_in_irreducible_loops----------------
// Iterate down from Root through CFG, verify for every region:
// if it is in an irreducible loop it must be marked as such
void PhaseIdealLoop::verify_regions_in_irreducible_loops() {
  ResourceMark rm;
  if (!_has_irreducible_loops) {
    // last build_loop_tree has not found any irreducible loops
    // hence no region has to be marked is_in_irreduible_loop
    return;
  }

  RootNode* root = C->root();
  Unique_Node_List<Node> worklist; // visit all nodes once
  worklist.push(root);
  bool failure = false;
  for (uint i = 0; i < worklist.size(); i++) {
    Node* n = worklist.at(i);
    if (n->is_Region()) {
      RegionNode* region = n->as_Region();
      if (is_in_irreducible_loop(region) &&
          region->loop_status() == RegionNode::LoopStatus::Reducible) {
        failure = true;
        tty->print("irreducible! ");
        region->dump();
      }
    }
    for (DUIterator_Fast jmax, j = n->fast_outs(jmax); j < jmax; j++) {
      Node* use = n->fast_out(j);
      if (use->is_CFG()) {
        worklist.push(use); // push if was not pushed before
      }
    }
  }
  assert(!failure, "region in irreducible loop was marked as reducible");
}

//---------------------------is_in_irreducible_loop-------------------------
// Analogous to ciTypeFlow::Block::is_in_irreducible_loop
bool PhaseIdealLoop::is_in_irreducible_loop(RegionNode* region) {
  if (!_has_irreducible_loops) {
    return false; // no irreducible loop in graph
  }
  IdealLoopTree* l = get_loop(region); // l: innermost loop that contains region
  do {
    if (l->_irreducible) {
      return true; // found it
    }
    if (l == _ltree_root) {
      return false; // reached root, terimnate
    }
    l = l->_parent;
  } while (l != nullptr);
  assert(region->is_in_infinite_subgraph(), "must be in infinite subgraph");
  // We have "l->_parent == nullptr", which happens only for infinite loops,
  // where no parent is attached to the loop. We did not find any irreducible
  // loop from this block out to lp. Thus lp only has one entry, and no exit
  // (it is infinite and reducible). We can always rewrite an infinite loop
  // that is nested inside other loops:
  // while(condition) { infinite_loop; }
  // with an equivalent program where the infinite loop is an outermost loop
  // that is not nested in any loop:
  // while(condition) { break; } infinite_loop;
  // Thus, we can understand lp as an outermost loop, and can terminate and
  // conclude: this block is in no irreducible loop.
  return false;
}
#endif

//------------------------------build_loop_early-------------------------------
// Put Data nodes into some loop nest, by setting the _loop_or_ctrl[]->loop mapping.
// First pass computes the earliest controlling node possible.  This is the
// controlling input with the deepest dominating depth.
void PhaseIdealLoop::build_loop_early(VectorSet& visited, Node_List<Node>& worklist, Node_Stack<Node>& nstack) {
  while (worklist.size() != 0) {
    // Use local variables nstack_top_n & nstack_top_i to cache values
    // on nstack's top.
    Node *nstack_top_n = worklist.pop();
    uint  nstack_top_i = 0;
//while_nstack_nonempty:
    while (true) {
      // Get parent node and next input's index from stack's top.
      Node  *n = nstack_top_n;
      uint   i = nstack_top_i;
      uint cnt = n->req(); // Count of inputs
      if (i == 0) {        // Pre-process the node.
        if( has_node(n) &&            // Have either loop or control already?
            !has_ctrl(n) ) {          // Have loop picked out already?
          // During "merge_many_backedges" we fold up several nested loops
          // into a single loop.  This makes the members of the original
          // loop bodies pointing to dead loops; they need to move up
          // to the new UNION'd larger loop.  I set the _head field of these
          // dead loops to null and the _parent field points to the owning
          // loop.  Shades of UNION-FIND algorithm.
          IdealLoopTree *ilt;
          while( !(ilt = get_loop(n))->_head ) {
            // Normally I would use a set_loop here.  But in this one special
            // case, it is legal (and expected) to change what loop a Node
            // belongs to.
            _loop_or_ctrl.map(n->_idx, (Node*)(ilt->_parent));
          }
          // Remove safepoints ONLY if I've already seen I don't need one.
          // (the old code here would yank a 2nd safepoint after seeing a
          // first one, even though the 1st did not dominate in the loop body
          // and thus could be avoided indefinitely)
          if( !_verify_only && !_verify_me && ilt->_has_sfpt && n->Opcode() == Op_SafePoint &&
              is_deleteable_safept(n)) {
            Node *in = n->in(TypeFunc::Control);
            replace_node_and_forward_ctrl(n, in); // Pull safepoint now
            if (ilt->_safepts != nullptr) {
              ilt->_safepts->yank(n->as_SafePoint());
            }
            // Carry on with the recursion "as if" we are walking
            // only the control input
            if( !visited.test_set( in->_idx ) ) {
              worklist.push(in);      // Visit this guy later, using worklist
            }
            // Get next node from nstack:
            // - skip n's inputs processing by setting i > cnt;
            // - we also will not call set_early_ctrl(n) since
            //   has_node(n) == true (see the condition above).
            i = cnt + 1;
          }
        }
      } // if (i == 0)

      // Visit all inputs
      bool done = true;       // Assume all n's inputs will be processed
      while (i < cnt) {
        Node *in = n->in(i);
        ++i;
        if (in == nullptr) continue;
        if (in->pinned() && !in->is_CFG())
          set_ctrl(in, in->in(0));
        int is_visited = visited.test_set( in->_idx );
        if (!has_node(in)) {  // No controlling input yet?
          assert( !in->is_CFG(), "CFG Node with no controlling input?" );
          assert( !is_visited, "visit only once" );
          nstack.push(n, i);  // Save parent node and next input's index.
          nstack_top_n = in;  // Process current input now.
          nstack_top_i = 0;
          done = false;       // Not all n's inputs processed.
          break; // continue while_nstack_nonempty;
        } else if (!is_visited) {
          // This guy has a location picked out for him, but has not yet
          // been visited.  Happens to all CFG nodes, for instance.
          // Visit him using the worklist instead of recursion, to break
          // cycles.  Since he has a location already we do not need to
          // find his location before proceeding with the current Node.
          worklist.push(in);  // Visit this guy later, using worklist
        }
      }
      if (done) {
        // All of n's inputs have been processed, complete post-processing.

        // Compute earliest point this Node can go.
        // CFG, Phi, pinned nodes already know their controlling input.
        if (!has_node(n)) {
          // Record earliest legal location
          set_early_ctrl(n, false);
        }
        if (nstack.is_empty()) {
          // Finished all nodes on stack.
          // Process next node on the worklist.
          break;
        }
        // Get saved parent node and next input's index.
        nstack_top_n = nstack.node();
        nstack_top_i = nstack.index();
        nstack.pop();
      }
    } // while (true)
  }
}

//------------------------------dom_lca_internal--------------------------------
// Pair-wise LCA
Node *PhaseIdealLoop::dom_lca_internal( Node *n1, Node *n2 ) const {
  if( !n1 ) return n2;          // Handle null original LCA
  assert( n1->is_CFG(), "" );
  assert( n2->is_CFG(), "" );
  // find LCA of all uses
  uint d1 = dom_depth(n1);
  uint d2 = dom_depth(n2);
  while (n1 != n2) {
    if (d1 > d2) {
      n1 =      idom(n1);
      d1 = dom_depth(n1);
    } else if (d1 < d2) {
      n2 =      idom(n2);
      d2 = dom_depth(n2);
    } else {
      // Here d1 == d2.  Due to edits of the dominator-tree, sections
      // of the tree might have the same depth.  These sections have
      // to be searched more carefully.

      // Scan up all the n1's with equal depth, looking for n2.
      Node *t1 = idom(n1);
      while (dom_depth(t1) == d1) {
        if (t1 == n2)  return n2;
        t1 = idom(t1);
      }
      // Scan up all the n2's with equal depth, looking for n1.
      Node *t2 = idom(n2);
      while (dom_depth(t2) == d2) {
        if (t2 == n1)  return n1;
        t2 = idom(t2);
      }
      // Move up to a new dominator-depth value as well as up the dom-tree.
      n1 = t1;
      n2 = t2;
      d1 = dom_depth(n1);
      d2 = dom_depth(n2);
    }
  }
  return n1;
}

//------------------------------compute_idom-----------------------------------
// Locally compute IDOM using dom_lca call.  Correct only if the incoming
// IDOMs are correct.
Node *PhaseIdealLoop::compute_idom( Node *region ) const {
  assert( region->is_Region(), "" );
  Node *LCA = nullptr;
  for( uint i = 1; i < region->req(); i++ ) {
    if( region->in(i) != C->top() )
      LCA = dom_lca( LCA, region->in(i) );
  }
  return LCA;
}

bool PhaseIdealLoop::verify_dominance(Node* n, Node* use, Node* LCA, Node* early) {
  bool had_error = false;
#ifdef ASSERT
  if (early != C->root()) {
    // Make sure that there's a dominance path from LCA to early
    Node* d = LCA;
    while (d != early) {
      if (d == C->root()) {
        dump_bad_graph("Bad graph detected in compute_lca_of_uses", n, early, LCA);
        tty->print_cr("*** Use %d isn't dominated by def %d ***", use->_idx, n->_idx);
        had_error = true;
        break;
      }
      d = idom(d);
    }
  }
#endif
  return had_error;
}


Node* PhaseIdealLoop::compute_lca_of_uses(Node* n, Node* early, bool verify) {
  // Compute LCA over list of uses
  bool had_error = false;
  Node *LCA = nullptr;
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax && LCA != early; i++) {
    Node* c = n->fast_out(i);
    if (_loop_or_ctrl[c->_idx] == nullptr)
      continue;                 // Skip the occasional dead node
    if( c->is_Phi() ) {         // For Phis, we must land above on the path
      for( uint j=1; j<c->req(); j++ ) {// For all inputs
        if( c->in(j) == n ) {   // Found matching input?
          Node *use = c->in(0)->in(j);
          if (_verify_only && use->is_top()) continue;
          LCA = dom_lca_for_get_late_ctrl( LCA, use, n );
          if (verify) had_error = verify_dominance(n, use, LCA, early) || had_error;
        }
      }
    } else {
      // For CFG data-users, use is in the block just prior
      Node *use = has_ctrl(c) ? get_ctrl(c) : c->in(0);
      LCA = dom_lca_for_get_late_ctrl( LCA, use, n );
      if (verify) had_error = verify_dominance(n, use, LCA, early) || had_error;
    }
  }
  assert(!had_error, "bad dominance");
  return LCA;
}

// Check the shape of the graph at the loop entry. In some cases,
// the shape of the graph does not match the shape outlined below.
// That is caused by the Opaque1 node "protecting" the shape of
// the graph being removed by, for example, the IGVN performed
// in PhaseIdealLoop::build_and_optimize().
//
// After the Opaque1 node has been removed, optimizations (e.g., split-if,
// loop unswitching, and IGVN, or a combination of them) can freely change
// the graph's shape. As a result, the graph shape outlined below cannot
// be guaranteed anymore.
OpaqueZeroTripGuardNode* CountedLoopNode::is_canonical_loop_entry() {
  if (!is_main_loop() && !is_post_loop()) {
    return nullptr;
  }
  Node* ctrl = skip_assertion_predicates_with_halt();

  if (!is<IfTrueNode>(ctrl) && !is<IfFalseNode>(ctrl)) {
    return nullptr;
  }
  Node* iffm = ctrl->in(0);
  if (!is_exact<Op_If>(iffm)) {
    return nullptr;
  }
  Node* bolzm = iffm->in(1);
  if (!is<BoolNode>(bolzm)) {
    return nullptr;
  }
  Node* cmpzm = bolzm->in(1);
  if (!is<CmpNode>(cmpzm)) {
    return nullptr;
  }

  uint input = is_main_loop() ? 2 : 1;
  if (input >= cmpzm->req() || cmpzm->in(input) == nullptr) {
    return nullptr;
  }
#ifdef ASSERT
  bool res = cmpzm->in(input)->Opcode() == Op_OpaqueZeroTripGuard;
  bool found_opaque = false;
  for (uint i = 1; i < cmpzm->req(); i++) {
    Node* opnd = cmpzm->in(i);
    if (is<Opaque1Node>(opnd)) {
      found_opaque = true;
      break;
    }
  }
  assert(found_opaque == res, "wrong pattern");
#endif
  return cmpzm->in(input)->isa_OpaqueZeroTripGuard();
}

// Find pre loop end from main loop. Returns nullptr if none.
CountedLoopEndNode* CountedLoopNode::find_pre_loop_end() {
  assert(is_main_loop(), "Can only find pre-loop from main-loop");
  // The loop cannot be optimized if the graph shape at the loop entry is
  // inappropriate.
  if (is_canonical_loop_entry() == nullptr) {
    return nullptr;
  }

  Node* p_f = skip_assertion_predicates_with_halt()->in(0)->in(0);
  if (!p_f->is_IfFalse() || !p_f->in(0)->is_CountedLoopEnd()) {
    return nullptr;
  }
  CountedLoopEndNode* pre_end = p_f->in(0)->as_CountedLoopEnd();
  CountedLoopNode* loop_node = pre_end->loopnode();
  if (loop_node == nullptr || !loop_node->is_pre_loop()) {
    return nullptr;
  }
  return pre_end;
}

Node* CountedLoopNode::uncasted_init_trip(bool uncast) {
  Node* init = init_trip();
  if (uncast && init->is_CastII()) {
    // skip over the cast added by PhaseIdealLoop::cast_incr_before_loop() when pre/post/main loops are created because
    // it can get in the way of type propagation. For instance, the index tested by an Assertion Predicate, if the cast
    // is not skipped over, could be (1):
    // (AddI (CastII (AddI pre_loop_iv -2) int) 1)
    // while without the cast, it is (2):
    // (AddI (AddI pre_loop_iv -2) 1)
    // which is be transformed to (3):
    // (AddI pre_loop_iv -1)
    // The compiler may be able to constant fold the Assertion Predicate condition for (3) but not (1)
    assert(init->as_CastII()->carry_dependency() && skip_assertion_predicates_with_halt() == init->in(0), "casted iv phi from pre loop expected");
    init = init->in(1);
  }
  return init;
}

//------------------------------get_late_ctrl----------------------------------
// Compute latest legal control.
Node *PhaseIdealLoop::get_late_ctrl( Node *n, Node *early ) {
  assert(early != nullptr, "early control should not be null");

  Node* LCA = compute_lca_of_uses(n, early);
#ifdef ASSERT
  if (LCA == C->root() && LCA != early) {
    // def doesn't dominate uses so print some useful debugging output
    compute_lca_of_uses(n, early, true);
  }
#endif

  if (n->is_Load() && LCA != early) {
    LCA = get_late_ctrl_with_anti_dep(n->as_Load(), early, LCA);
  }

  assert(LCA == find_non_split_ctrl(LCA), "unexpected late control");
  return LCA;
}

// if this is a load, check for anti-dependent stores
// We use a conservative algorithm to identify potential interfering
// instructions and for rescheduling the load.  The users of the memory
// input of this load are examined.  Any use which is not a load and is
// dominated by early is considered a potentially interfering store.
// This can produce false positives.
Node* PhaseIdealLoop::get_late_ctrl_with_anti_dep(LoadNode* n, Node* early, Node* LCA) {
  int load_alias_idx = C->get_alias_index(n->in_adr_type());
  if (C->alias_type(load_alias_idx)->is_rewritable()) {
    Unique_Node_List<const Node> worklist;

    Node* mem = n->in(MemNode::Memory);
    for (DUIterator_Fast imax, i = mem->fast_outs(imax); i < imax; i++) {
      Node* s = mem->fast_out(i);
      worklist.push(s);
    }
    for (uint i = 0; i < worklist.size() && LCA != early; i++) {
      const Node* s = worklist.at(i);
      if (s->is_Load() || s->Opcode() == Op_SafePoint ||
          (s->is_CallStaticJava() && s->as_CallStaticJava()->uncommon_trap_request() != 0) ||
          s->is_Phi()) {
        continue;
      } else if (s->is_MergeMem()) {
        for (DUIterator_Fast imax, i = s->fast_outs(imax); i < imax; i++) {
          Node* s1 = s->fast_out(i);
          worklist.push(s1);
        }
      } else {
        Node* sctrl = has_ctrl(s) ? get_ctrl(s) : s->in(0);
        assert(sctrl != nullptr || !s->is_reachable_from_root(), "must have control");
        if (sctrl != nullptr && !sctrl->is_top() && is_dominator(early, sctrl)) {
          const TypePtr* adr_type = s->out_adr_type();
          if (s->is_ArrayCopy()) {
            // Copy to known instance needs destination type to test for aliasing
            const TypePtr* dest_type = s->as_ArrayCopy()->_dest_type;
            if (dest_type != TypeOopPtr::BOTTOM) {
              adr_type = dest_type;
            }
          }
          if (C->can_alias(adr_type, load_alias_idx)) {
            LCA = dom_lca_for_get_late_ctrl(LCA, sctrl, n);
          } else if (s->is_CFG() && s->is_Multi()) {
            // Look for the memory use of s (that is the use of its memory projection)
            for (DUIterator_Fast imax, i = s->fast_outs(imax); i < imax; i++) {
              Node* s1 = s->fast_out(i);
              assert(s1->is_Proj(), "projection expected");
              if (_igvn.type(s1) == Type::MEMORY) {
                for (DUIterator_Fast jmax, j = s1->fast_outs(jmax); j < jmax; j++) {
                  Node* s2 = s1->fast_out(j);
                  worklist.push(s2);
                }
              }
            }
          }
        }
      }
    }
    // For Phis only consider Region's inputs that were reached by following the memory edges
    if (LCA != early) {
      for (uint i = 0; i < worklist.size(); i++) {
        const Node* s = worklist.at(i);
        if (s->is_Phi() && C->can_alias(s->out_adr_type(), load_alias_idx)) {
          Node* r = s->in(0);
          for (uint j = 1; j < s->req(); j++) {
            Node* in = s->in(j);
            Node* r_in = r->in(j);
            // We can't reach any node from a Phi because we don't enqueue Phi's uses above
            if (((worklist.member(in) && !in->is_Phi()) || in == mem) && is_dominator(early, r_in)) {
              LCA = dom_lca_for_get_late_ctrl(LCA, r_in, n);
            }
          }
        }
      }
    }
  }
  return LCA;
}

// Is CFG node 'dominator' dominating node 'n'?
bool PhaseIdealLoop::is_dominator(Node* dominator, Node* n) {
  if (dominator == n) {
    return true;
  }
  assert(dominator->is_CFG() && n->is_CFG(), "must have CFG nodes");
  uint dd = dom_depth(dominator);
  while (dom_depth(n) >= dd) {
    if (n == dominator) {
      return true;
    }
    n = idom(n);
  }
  return false;
}

// Is CFG node 'dominator' strictly dominating node 'n'?
bool PhaseIdealLoop::is_strict_dominator(Node* dominator, Node* n) {
  return dominator != n && is_dominator(dominator, n);
}

//------------------------------dom_lca_for_get_late_ctrl_internal-------------
// Pair-wise LCA with tags.
// Tag each index with the node 'tag' currently being processed
// before advancing up the dominator chain using idom().
// Later calls that find a match to 'tag' know that this path has already
// been considered in the current LCA (which is input 'n1' by convention).
// Since get_late_ctrl() is only called once for each node, the tag array
// does not need to be cleared between calls to get_late_ctrl().
// Algorithm trades a larger constant factor for better asymptotic behavior
//
Node *PhaseIdealLoop::dom_lca_for_get_late_ctrl_internal(Node *n1, Node *n2, Node *tag_node) {
  uint d1 = dom_depth(n1);
  uint d2 = dom_depth(n2);
  jlong tag = tag_node->_idx | (((jlong)_dom_lca_tags_round) << 32);

  do {
    if (d1 > d2) {
      // current lca is deeper than n2
      _dom_lca_tags.at_put_grow(n1->_idx, tag);
      n1 =      idom(n1);
      d1 = dom_depth(n1);
    } else if (d1 < d2) {
      // n2 is deeper than current lca
      jlong memo = _dom_lca_tags.at_grow(n2->_idx, 0);
      if (memo == tag) {
        return n1;    // Return the current LCA
      }
      _dom_lca_tags.at_put_grow(n2->_idx, tag);
      n2 =      idom(n2);
      d2 = dom_depth(n2);
    } else {
      // Here d1 == d2.  Due to edits of the dominator-tree, sections
      // of the tree might have the same depth.  These sections have
      // to be searched more carefully.

      // Scan up all the n1's with equal depth, looking for n2.
      _dom_lca_tags.at_put_grow(n1->_idx, tag);
      Node *t1 = idom(n1);
      while (dom_depth(t1) == d1) {
        if (t1 == n2)  return n2;
        _dom_lca_tags.at_put_grow(t1->_idx, tag);
        t1 = idom(t1);
      }
      // Scan up all the n2's with equal depth, looking for n1.
      _dom_lca_tags.at_put_grow(n2->_idx, tag);
      Node *t2 = idom(n2);
      while (dom_depth(t2) == d2) {
        if (t2 == n1)  return n1;
        _dom_lca_tags.at_put_grow(t2->_idx, tag);
        t2 = idom(t2);
      }
      // Move up to a new dominator-depth value as well as up the dom-tree.
      n1 = t1;
      n2 = t2;
      d1 = dom_depth(n1);
      d2 = dom_depth(n2);
    }
  } while (n1 != n2);
  return n1;
}

//------------------------------init_dom_lca_tags------------------------------
// Tag could be a node's integer index, 32bits instead of 64bits in some cases
// Intended use does not involve any growth for the array, so it could
// be of fixed size.
void PhaseIdealLoop::init_dom_lca_tags() {
  uint limit = C->unique() + 1;
  _dom_lca_tags.at_grow(limit, 0);
  _dom_lca_tags_round = 0;
#ifdef ASSERT
  for (uint i = 0; i < limit; ++i) {
    assert(_dom_lca_tags.at(i) == 0, "Must be distinct from each node pointer");
  }
#endif // ASSERT
}

//------------------------------build_loop_late--------------------------------
// Put Data nodes into some loop nest, by setting the _loop_or_ctrl[]->loop mapping.
// Second pass finds latest legal placement, and ideal loop placement.
void PhaseIdealLoop::build_loop_late(VectorSet& visited, Node_List<Node>& worklist, Node_Stack<Node>& nstack) {
  while (worklist.size() != 0) {
    Node *n = worklist.pop();
    // Only visit once
    if (visited.test_set(n->_idx)) continue;
    uint cnt = n->outcnt();
    uint   i = 0;
    while (true) {
      assert(_loop_or_ctrl[n->_idx], "no dead nodes");
      // Visit all children
      if (i < cnt) {
        Node* use = n->raw_out(i);
        ++i;
        // Check for dead uses.  Aggressively prune such junk.  It might be
        // dead in the global sense, but still have local uses so I cannot
        // easily call 'remove_dead_node'.
        if (_loop_or_ctrl[use->_idx] != nullptr || use->is_top()) { // Not dead?
          // Due to cycles, we might not hit the same fixed point in the verify
          // pass as we do in the regular pass.  Instead, visit such phis as
          // simple uses of the loop head.
          if( use->in(0) && (use->is_CFG() || use->is_Phi()) ) {
            if( !visited.test(use->_idx) )
              worklist.push(use);
          } else if( !visited.test_set(use->_idx) ) {
            nstack.push(n, i); // Save parent and next use's index.
            n   = use;         // Process all children of current use.
            cnt = use->outcnt();
            i   = 0;
          }
        } else {
          // Do not visit around the backedge of loops via data edges.
          // push dead code onto a worklist
          _deadlist.push(use);
        }
      } else {
        // All of n's children have been processed, complete post-processing.
        build_loop_late_post(n);
        if (C->failing()) { return; }
        if (nstack.is_empty()) {
          // Finished all nodes on stack.
          // Process next node on the worklist.
          break;
        }
        // Get saved parent node and next use's index. Visit the rest of uses.
        n   = nstack.node();
        cnt = n->outcnt();
        i   = nstack.index();
        nstack.pop();
      }
    }
  }
}

// Verify that no data node is scheduled in the outer loop of a strip
// mined loop.
void PhaseIdealLoop::verify_strip_mined_scheduling(Node *n, Node* least) {
#ifdef ASSERT
  if (get_loop(least)->_nest == 0) {
    return;
  }
  IdealLoopTree* loop = get_loop(least);
  Node* head = loop->_head;
  if (head->is_OuterStripMinedLoop() &&
      // Verification can't be applied to fully built strip mined loops
      head->as_Loop()->outer_loop_end()->in(1)->find_int_con(-1) == 0) {
    Node* sfpt = head->as_Loop()->outer_safepoint();
    ResourceMark rm;
    Unique_Node_List<const Node> wq;
    wq.push(sfpt);
    for (uint i = 0; i < wq.size(); i++) {
      const Node* m = wq.at(i);
      for (uint i = 1; i < m->req(); i++) {
        Node* nn = m->in(i);
        if (nn == n) {
          return;
        }
        if (nn != nullptr && has_ctrl(nn) && get_loop(get_ctrl(nn)) == loop) {
          wq.push(nn);
        }
      }
    }
    ShouldNotReachHere();
  }
#endif
}


//------------------------------build_loop_late_post---------------------------
// Put Data nodes into some loop nest, by setting the _loop_or_ctrl[]->loop mapping.
// Second pass finds latest legal placement, and ideal loop placement.
void PhaseIdealLoop::build_loop_late_post(Node *n) {
  build_loop_late_post_work(n, true);
}

// Class to visit all predicates in a predicate chain to find out which are dominated by a given node. Keeps track of
// the entry to the earliest predicate that is still dominated by the given dominator. This class is used when trying to
// legally skip all predicates when figuring out the latest placement such that a node does not interfere with Loop
// Predication or creating a Loop Limit Check Predicate later.
class DominatedPredicates : public UnifiedPredicateVisitor {
  Node* const _dominator;
  Node* _earliest_dominated_predicate_entry;
  bool _should_continue;
  PhaseIdealLoop* const _phase;

 public:
  DominatedPredicates(Node* dominator, Node* start_node, PhaseIdealLoop* phase)
      : _dominator(dominator),
        _earliest_dominated_predicate_entry(start_node),
        _should_continue(true),
        _phase(phase) {}
  NONCOPYABLE(DominatedPredicates);

  bool should_continue() const override {
    return _should_continue;
  }

  // Returns the entry to the earliest predicate that is still dominated by the given dominator (all could be dominated).
  Node* earliest_dominated_predicate_entry() const {
    return _earliest_dominated_predicate_entry;
  }

  void visit_predicate(const Predicate& predicate) override {
    Node* entry = predicate.entry();
    if (_phase->is_strict_dominator(entry, _dominator)) {
      _should_continue = false;
    } else {
      _earliest_dominated_predicate_entry = entry;
    }
  }
};

void PhaseIdealLoop::build_loop_late_post_work(Node *n, bool pinned) {

  if (n->req() == 2 && (n->Opcode() == Op_ConvI2L || n->Opcode() == Op_CastII) && !C->major_progress() && !_verify_only) {
    _igvn._worklist.push(n);  // Maybe we'll normalize it, if no more loops.
  }

#ifdef ASSERT
  if (_verify_only && !n->is_CFG()) {
    // Check def-use domination.
    // We would like to expose this check in product but it appears to be expensive.
    compute_lca_of_uses(n, get_ctrl(n), true /* verify */);
  }
#endif

  // CFG and pinned nodes already handled
  if( n->in(0) ) {
    if( n->in(0)->is_top() ) return; // Dead?

    // We'd like +VerifyLoopOptimizations to not believe that Mod's/Loads
    // _must_ be pinned (they have to observe their control edge of course).
    // Unlike Stores (which modify an unallocable resource, the memory
    // state), Mods/Loads can float around.  So free them up.
    switch( n->Opcode() ) {
    case Op_DivI:
    case Op_DivF:
    case Op_DivD:
    case Op_ModI:
    case Op_LoadB:              // Same with Loads; they can sink
    case Op_LoadUB:             // during loop optimizations.
    case Op_LoadUS:
    case Op_LoadD:
    case Op_LoadF:
    case Op_LoadI:
    case Op_LoadKlass:
    case Op_LoadNKlass:
    case Op_LoadL:
    case Op_LoadS:
    case Op_LoadP:
    case Op_LoadN:
    case Op_LoadRange:
    case Op_LoadD_unaligned:
    case Op_LoadL_unaligned:
    case Op_StrComp:            // Does a bunch of load-like effects
    case Op_StrEquals:
    case Op_StrIndexOf:
    case Op_StrIndexOfChar:
    case Op_AryEq:
    case Op_VectorizedHashCode:
    case Op_CountPositives:
      pinned = false;
    }
    if (n->is_CMove() || n->is_ConstraintCast()) {
      pinned = false;
    }
    if( pinned ) {
      IdealLoopTree *chosen_loop = get_loop(n->is_CFG() ? n : get_ctrl(n));
      if( !chosen_loop->_child )       // Inner loop?
        chosen_loop->_body.push(n); // Collect inner loops
      return;
    }
  } else {                      // No slot zero
    if( n->is_CFG() ) {         // CFG with no slot 0 is dead
      _loop_or_ctrl.map(n->_idx,nullptr); // No block setting, it's globally dead
      return;
    }
    assert(!n->is_CFG() || n->outcnt() == 0, "");
  }

  // Do I have a "safe range" I can select over?
  Node *early = get_ctrl(n);// Early location already computed

  // Compute latest point this Node can go
  Node *LCA = get_late_ctrl( n, early );
  // LCA is null due to uses being dead
  if( LCA == nullptr ) {
#ifdef ASSERT
    for (DUIterator i1 = n->outs(); n->has_out(i1); i1++) {
      assert(_loop_or_ctrl[n->out(i1)->_idx] == nullptr, "all uses must also be dead");
    }
#endif
    _loop_or_ctrl.map(n->_idx, nullptr); // This node is useless
    _deadlist.push(n);
    return;
  }
  assert(LCA != nullptr && !LCA->is_top(), "no dead nodes");

  Node *legal = LCA;            // Walk 'legal' up the IDOM chain
  Node *least = legal;          // Best legal position so far
  while( early != legal ) {     // While not at earliest legal
    if (legal->is_Start() && !early->is_Root()) {
#ifdef ASSERT
      // Bad graph. Print idom path and fail.
      dump_bad_graph("Bad graph detected in build_loop_late", n, early, LCA);
      assert(false, "Bad graph detected in build_loop_late");
#endif
      C->record_method_not_compilable("Bad graph detected in build_loop_late");
      return;
    }
    // Find least loop nesting depth
    legal = idom(legal);        // Bump up the IDOM tree
    // Check for lower nesting depth
    if( get_loop(legal)->_nest < get_loop(least)->_nest )
      least = legal;
  }
  assert(early == legal || legal != C->root(), "bad dominance of inputs");

  if (least != early) {
    // Move the node above predicates as far up as possible so a
    // following pass of Loop Predication doesn't hoist a predicate
    // that depends on it above that node.
    const PredicateIterator predicate_iterator(least);
    DominatedPredicates dominated_predicates(early, least, this);
    predicate_iterator.for_each(dominated_predicates);
    least = dominated_predicates.earliest_dominated_predicate_entry();
  }
  // Try not to place code on a loop entry projection
  // which can inhibit range check elimination.
  if (least != early) {
    Node* ctrl_out = least->unique_ctrl_out_or_null();
    if (Node::is<LoopNode>(ctrl_out) &&
        least == ctrl_out->in(LoopNode::EntryControl) &&
        (ctrl_out->is_CountedLoop() || ctrl_out->is_OuterStripMinedLoop())) {
      Node* least_dom = idom(least);
      if (get_loop(least_dom)->is_member(get_loop(least))) {
        least = least_dom;
      }
    }
  }
  // Don't extend live ranges of raw oops
  if (least != early && n->is_ConstraintCast() && n->in(1)->bottom_type()->is_rawptr() &&
      !n->bottom_type()->is_rawptr()) {
    least = early;
  }

#ifdef ASSERT
  // Broken part of VerifyLoopOptimizations (F)
  // Reason:
  //   _verify_me->get_ctrl_no_update(n) seems to return wrong result
  /*
  // If verifying, verify that 'verify_me' has a legal location
  // and choose it as our location.
  if( _verify_me ) {
    Node *v_ctrl = _verify_me->get_ctrl_no_update(n);
    Node *legal = LCA;
    while( early != legal ) {   // While not at earliest legal
      if( legal == v_ctrl ) break;  // Check for prior good location
      legal = idom(legal)      ;// Bump up the IDOM tree
    }
    // Check for prior good location
    if( legal == v_ctrl ) least = legal; // Keep prior if found
  }
  */
#endif

  // Assign discovered "here or above" point
  least = find_non_split_ctrl(least);
  verify_strip_mined_scheduling(n, least);
  set_ctrl(n, least);

  // Collect inner loop bodies
  IdealLoopTree *chosen_loop = get_loop(least);
  if( !chosen_loop->_child )   // Inner loop?
    chosen_loop->_body.push(n);// Collect inner loops

  if (!_verify_only && n->is_OpaqueZeroTripGuard()) {
    _zero_trip_guard_opaque_nodes.push(n->as_OpaqueZeroTripGuard());
  }

  if (!_verify_only && n->is_OpaqueMultiversioning()) {
    _multiversion_opaque_nodes.push(n->as_OpaqueMultiversioning());
  }
}

#ifdef ASSERT
void PhaseIdealLoop::dump_bad_graph(const char* msg, Node* n, Node* early, Node* LCA) {
  tty->print_cr("%s", msg);
  tty->print("n: "); n->dump();
  tty->print("early(n): "); early->dump();
  if (n->in(0) != nullptr  && !n->in(0)->is_top() &&
      n->in(0) != early && !n->in(0)->is_Root()) {
    tty->print("n->in(0): "); n->in(0)->dump();
  }
  for (uint i = 1; i < n->req(); i++) {
    Node* in1 = n->in(i);
    if (in1 != nullptr && in1 != n && !in1->is_top()) {
      tty->print("n->in(%d): ", i); in1->dump();
      Node* in1_early = get_ctrl(in1);
      tty->print("early(n->in(%d)): ", i); in1_early->dump();
      if (in1->in(0) != nullptr     && !in1->in(0)->is_top() &&
          in1->in(0) != in1_early && !in1->in(0)->is_Root()) {
        tty->print("n->in(%d)->in(0): ", i); in1->in(0)->dump();
      }
      for (uint j = 1; j < in1->req(); j++) {
        Node* in2 = in1->in(j);
        if (in2 != nullptr && in2 != n && in2 != in1 && !in2->is_top()) {
          tty->print("n->in(%d)->in(%d): ", i, j); in2->dump();
          Node* in2_early = get_ctrl(in2);
          tty->print("early(n->in(%d)->in(%d)): ", i, j); in2_early->dump();
          if (in2->in(0) != nullptr     && !in2->in(0)->is_top() &&
              in2->in(0) != in2_early && !in2->in(0)->is_Root()) {
            tty->print("n->in(%d)->in(%d)->in(0): ", i, j); in2->in(0)->dump();
          }
        }
      }
    }
  }
  tty->cr();
  tty->print("LCA(n): "); LCA->dump();
  for (uint i = 0; i < n->outcnt(); i++) {
    Node* u1 = n->raw_out(i);
    if (u1 == n)
      continue;
    tty->print("n->out(%d): ", i); u1->dump();
    if (u1->is_CFG()) {
      for (uint j = 0; j < u1->outcnt(); j++) {
        Node* u2 = u1->raw_out(j);
        if (u2 != u1 && u2 != n && u2->is_CFG()) {
          tty->print("n->out(%d)->out(%d): ", i, j); u2->dump();
        }
      }
    } else {
      Node* u1_later = get_ctrl(u1);
      tty->print("later(n->out(%d)): ", i); u1_later->dump();
      if (u1->in(0) != nullptr     && !u1->in(0)->is_top() &&
          u1->in(0) != u1_later && !u1->in(0)->is_Root()) {
        tty->print("n->out(%d)->in(0): ", i); u1->in(0)->dump();
      }
      for (uint j = 0; j < u1->outcnt(); j++) {
        Node* u2 = u1->raw_out(j);
        if (u2 == n || u2 == u1)
          continue;
        tty->print("n->out(%d)->out(%d): ", i, j); u2->dump();
        if (!u2->is_CFG()) {
          Node* u2_later = get_ctrl(u2);
          tty->print("later(n->out(%d)->out(%d)): ", i, j); u2_later->dump();
          if (u2->in(0) != nullptr     && !u2->in(0)->is_top() &&
              u2->in(0) != u2_later && !u2->in(0)->is_Root()) {
            tty->print("n->out(%d)->in(0): ", i); u2->in(0)->dump();
          }
        }
      }
    }
  }
  dump_idoms(early, LCA);
  tty->cr();
}

// Class to compute the real LCA given an early node and a wrong LCA in a bad graph.
class RealLCA {
  const PhaseIdealLoop* _phase;
  Node* _early;
  Node* _wrong_lca;
  uint _early_index;
  int _wrong_lca_index;

  // Given idom chains of early and wrong LCA: Walk through idoms starting at StartNode and find the first node which
  // is different: Return the previously visited node which must be the real LCA.
  // The node lists also contain _early and _wrong_lca, respectively.
  Node* find_real_lca(const Unique_Node_List<Node>& early_with_idoms, const Unique_Node_List<Node>& wrong_lca_with_idoms) {
    int early_index = early_with_idoms.size() - 1;
    int wrong_lca_index = wrong_lca_with_idoms.size() - 1;
    bool found_difference = false;
    do {
      if (early_with_idoms[early_index] != wrong_lca_with_idoms[wrong_lca_index]) {
        // First time early and wrong LCA idoms differ. Real LCA must be at the previous index.
        found_difference = true;
        break;
      }
      early_index--;
      wrong_lca_index--;
    } while (wrong_lca_index >= 0);

    assert(early_index >= 0, "must always find an LCA - cannot be early");
    _early_index = early_index;
    _wrong_lca_index = wrong_lca_index;
    Node* real_lca = early_with_idoms[_early_index + 1]; // Plus one to skip _early.
    assert(found_difference || real_lca == _wrong_lca, "wrong LCA dominates early and is therefore the real LCA");
    return real_lca;
  }

  void dump(Node* real_lca) {
    tty->cr();
    tty->print_cr("idoms of early \"%d %s\":", _early->_idx, _early->Name());
    _phase->dump_idom(_early, _early_index + 1);

    tty->cr();
    tty->print_cr("idoms of (wrong) LCA \"%d %s\":", _wrong_lca->_idx, _wrong_lca->Name());
    _phase->dump_idom(_wrong_lca, _wrong_lca_index + 1);

    tty->cr();
    tty->print("Real LCA of early \"%d %s\" (idom[%d]) and wrong LCA \"%d %s\"",
               _early->_idx, _early->Name(), _early_index, _wrong_lca->_idx, _wrong_lca->Name());
    if (_wrong_lca_index >= 0) {
      tty->print(" (idom[%d])", _wrong_lca_index);
    }
    tty->print_cr(":");
    real_lca->dump();
  }

 public:
  RealLCA(const PhaseIdealLoop* phase, Node* early, Node* wrong_lca)
      : _phase(phase), _early(early), _wrong_lca(wrong_lca), _early_index(0), _wrong_lca_index(0) {
    assert(!wrong_lca->is_Start(), "StartNode is always a common dominator");
  }

  void compute_and_dump() {
    ResourceMark rm;
    Unique_Node_List<Node> early_with_idoms;
    Unique_Node_List<Node>  wrong_lca_with_idoms;
    early_with_idoms.push(_early);
    wrong_lca_with_idoms.push(_wrong_lca);
    _phase->get_idoms(_early, 10000, early_with_idoms);
    _phase->get_idoms(_wrong_lca, 10000, wrong_lca_with_idoms);
    Node* real_lca = find_real_lca(early_with_idoms, wrong_lca_with_idoms);
    dump(real_lca);
  }
};

// Dump the idom chain of early, of the wrong LCA and dump the real LCA of early and wrong LCA.
void PhaseIdealLoop::dump_idoms(Node* early, Node* wrong_lca) {
  assert(!is_dominator(early, wrong_lca), "sanity check that early does not dominate wrong lca");
  assert(!has_ctrl(early) && !has_ctrl(wrong_lca), "sanity check, no data nodes");

  RealLCA real_lca(this, early, wrong_lca);
  real_lca.compute_and_dump();
}
#endif // ASSERT

#ifndef PRODUCT
//------------------------------dump-------------------------------------------
void PhaseIdealLoop::dump() const {
  ResourceMark rm;
  Node_Stack<Node> stack(C->live_nodes() >> 2);
  Node_List<Node> rpo_list;
  VectorSet visited;
  visited.set(C->top()->_idx);
  rpo(C->root(), stack, visited, rpo_list);
  // Dump root loop indexed by last element in PO order
  dump(_ltree_root, rpo_list.size(), rpo_list);
}

void PhaseIdealLoop::dump(IdealLoopTree* loop, uint idx, Node_List<Node>& rpo_list) const {
  loop->dump_head();

  // Now scan for CFG nodes in the same loop
  for (uint j = idx; j > 0; j--) {
    Node* n = rpo_list[j-1];
    if (!_loop_or_ctrl[n->_idx])      // Skip dead nodes
      continue;

    if (get_loop(n) != loop) { // Wrong loop nest
      if (get_loop(n)->_head == n &&    // Found nested loop?
          get_loop(n)->_parent == loop)
        dump(get_loop(n), rpo_list.size(), rpo_list);     // Print it nested-ly
      continue;
    }

    // Dump controlling node
    tty->sp(2 * loop->_nest);
    tty->print("C");
    if (n == C->root()) {
      n->dump();
    } else {
      Node* cached_idom   = idom_no_update(n);
      Node* computed_idom = n->in(0);
      if (n->is_Region()) {
        computed_idom = compute_idom(n);
        // computed_idom() will return n->in(0) when idom(n) is an IfNode (or
        // any MultiBranch ctrl node), so apply a similar transform to
        // the cached idom returned from idom_no_update.
        cached_idom = find_non_split_ctrl(cached_idom);
      }
      tty->print(" ID:%d", computed_idom->_idx);
      n->dump();
      if (cached_idom != computed_idom) {
        tty->print_cr("*** BROKEN IDOM!  Computed as: %d, cached as: %d",
                      computed_idom->_idx, cached_idom->_idx);
      }
    }
    // Dump nodes it controls
    for (uint k = 0; k < _loop_or_ctrl.max(); k++) {
      // (k < C->unique() && get_ctrl(find(k)) == n)
      if (k < C->unique() && _loop_or_ctrl[k] == (Node*)((intptr_t)n + 1)) {
        Node* m = C->root()->find(k);
        if (m && m->outcnt() > 0) {
          if (!(has_ctrl(m) && get_ctrl_no_update(m) == n)) {
            tty->print_cr("*** BROKEN CTRL ACCESSOR!  _loop_or_ctrl[k] is %p, ctrl is %p",
                          _loop_or_ctrl[k], has_ctrl(m) ? get_ctrl_no_update(m) : nullptr);
          }
          tty->sp(2 * loop->_nest + 1);
          m->dump();
        }
      }
    }
  }
}

void PhaseIdealLoop::dump_idom(Node* n, const uint count) const {
  if (has_ctrl(n)) {
    tty->print_cr("No idom for data nodes");
  } else {
    ResourceMark rm;
    Unique_Node_List<Node> idoms;
    get_idoms(n, count, idoms);
    dump_idoms_in_reverse(n, idoms);
  }
}

void PhaseIdealLoop::get_idoms(Node* n, const uint count, Unique_Node_List<Node>& idoms) const {
  Node* next = n;
  for (uint i = 0; !next->is_Start() && i < count; i++) {
    next = idom(next);
    assert(!idoms.member(next), "duplicated idom is not possible");
    idoms.push(next);
  }
}

void PhaseIdealLoop::dump_idoms_in_reverse(const Node* n, const Node_List<Node>& idom_list) const {
  Node* next;
  uint padding = 3;
  uint node_index_padding_width = (C->unique() == 0 ? 0 : static_cast<int>(log10(static_cast<double>(C->unique())))) + 1;
  for (int i = idom_list.size() - 1; i >= 0; i--) {
    if (i == 9 || i == 99) {
      padding++;
    }
    next = idom_list[i];
    tty->print_cr("idom[%d]:%*c%*d  %s", i, padding, ' ', node_index_padding_width, next->_idx, next->Name());
  }
  tty->print_cr("n:      %*c%*d  %s", padding, ' ', node_index_padding_width, n->_idx, n->Name());
}
#endif // NOT PRODUCT

// Collect a R-P-O for the whole CFG.
// Result list is in post-order (scan backwards for RPO)
void PhaseIdealLoop::rpo(Node* start, Node_Stack<Node>& stk, VectorSet& visited, Node_List<Node>& rpo_list) {
  stk.push(start, 0);
  visited.set(start->_idx);

  while (stk.is_nonempty()) {
    Node* m   = stk.node();
    uint  idx = stk.index();
    if (idx < m->outcnt()) {
      stk.set_index(idx + 1);
      Node* n = m->raw_out(idx);
      if (n->is_CFG() && !visited.test_set(n->_idx)) {
        stk.push(n, 0);
      }
    } else {
      rpo_list.push(m);
      stk.pop();
    }
  }
}

ConINode* PhaseIdealLoop::intcon(jint i) {
  ConINode* node = _igvn.intcon(i);
  set_root_as_ctrl(node);
  return node;
}

ConLNode* PhaseIdealLoop::longcon(jlong i) {
  ConLNode* node = _igvn.longcon(i);
  set_root_as_ctrl(node);
  return node;
}

ConNode* PhaseIdealLoop::makecon(const Type* t) {
  ConNode* node = _igvn.makecon(t);
  set_root_as_ctrl(node);
  return node;
}

ConNode* PhaseIdealLoop::integercon(jlong l, BasicType bt) {
  ConNode* node = _igvn.integercon(l, bt);
  set_root_as_ctrl(node);
  return node;
}

ConNode* PhaseIdealLoop::zerocon(BasicType bt) {
  ConNode* node = _igvn.zerocon(bt);
  set_root_as_ctrl(node);
  return node;
}


//=============================================================================
//------------------------------LoopTreeIterator-------------------------------

// Advance to next loop tree using a preorder, left-to-right traversal.
void LoopTreeIterator::next() {
  assert(!done(), "must not be done.");
  if (_curnt->_child != nullptr) {
    _curnt = _curnt->_child;
  } else if (_curnt->_next != nullptr) {
    _curnt = _curnt->_next;
  } else {
    while (_curnt != _root && _curnt->_next == nullptr) {
      _curnt = _curnt->_parent;
    }
    if (_curnt == _root) {
      _curnt = nullptr;
      assert(done(), "must be done.");
    } else {
      assert(_curnt->_next != nullptr, "must be more to do");
      _curnt = _curnt->_next;
    }
  }
}
