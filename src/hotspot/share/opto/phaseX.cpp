/*
 * Copyright (c) 1997, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "gc/shared/barrierSet.hpp"
#include "gc/shared/c2/barrierSetC2.hpp"
#include "memory/allocation.inline.hpp"
#include "memory/resourceArea.hpp"
#include "opto/addnode.hpp"
#include "opto/block.hpp"
#include "opto/callnode.hpp"
#include "opto/castnode.hpp"
#include "opto/cfgnode.hpp"
#include "opto/convertnode.hpp"
#include "opto/divnode.hpp"
#include "opto/idealGraphPrinter.hpp"
#include "opto/loopnode.hpp"
#include "opto/machnode.hpp"
#include "opto/node.hpp"
#include "opto/opcodes.hpp"
#include "opto/phaseX.hpp"
#include "opto/regalloc.hpp"
#include "opto/rootnode.hpp"
#include "opto/vectornode.hpp"
#include "utilities/macros.hpp"
#include "utilities/powerOfTwo.hpp"

//=============================================================================
#define NODE_HASH_MINIMUM_SIZE    255

//------------------------------NodeHash---------------------------------------
NodeHash::NodeHash(Arena *arena, uint est_max_size) :
  _a(arena),
  _max( round_up(est_max_size < NODE_HASH_MINIMUM_SIZE ? NODE_HASH_MINIMUM_SIZE : est_max_size) ),
  _inserts(0), _insert_limit( insert_limit() ),
  _table( NEW_ARENA_ARRAY( _a , Node* , _max ) )
#ifndef PRODUCT
  , _grows(0),_look_probes(0), _lookup_hits(0), _lookup_misses(0),
  _insert_probes(0), _delete_probes(0), _delete_hits(0), _delete_misses(0),
   _total_inserts(0), _total_insert_probes(0)
#endif
{
  // _sentinel must be in the current node space
  _sentinel = new ProjNode(nullptr, TypeFunc::Control);
  memset(_table,0,sizeof(Node*)*_max);
}

//------------------------------hash_find--------------------------------------
// Find in hash table
Node *NodeHash::hash_find( const Node *n ) {
  // ((Node*)n)->set_hash( n->hash() );
  uint hash = n->hash();
  if (hash == Node::NO_HASH) {
    NOT_PRODUCT( _lookup_misses++ );
    return nullptr;
  }
  uint key = hash & (_max-1);
  uint stride = key | 0x01;
  NOT_PRODUCT( _look_probes++ );
  Node *k = _table[key];        // Get hashed value
  if( !k ) {                    // ?Miss?
    NOT_PRODUCT( _lookup_misses++ );
    return nullptr;             // Miss!
  }

  int op = n->Opcode();
  uint req = n->req();
  while( 1 ) {                  // While probing hash table
    if( k->req() == req &&      // Same count of inputs
        k->Opcode() == op ) {   // Same Opcode
      for( uint i=0; i<req; i++ )
        if( n->in(i)!=k->in(i)) // Different inputs?
          goto collision;       // "goto" is a speed hack...
      if( n->cmp(*k) ) {        // Check for any special bits
        NOT_PRODUCT( _lookup_hits++ );
        return k;               // Hit!
      }
    }
  collision:
    NOT_PRODUCT( _look_probes++ );
    key = (key + stride/*7*/) & (_max-1); // Stride through table with relative prime
    k = _table[key];            // Get hashed value
    if( !k ) {                  // ?Miss?
      NOT_PRODUCT( _lookup_misses++ );
      return nullptr;           // Miss!
    }
  }
  ShouldNotReachHere();
  return nullptr;
}

//------------------------------hash_find_insert-------------------------------
// Find in hash table, insert if not already present
// Used to preserve unique entries in hash table
Node *NodeHash::hash_find_insert( Node *n ) {
  // n->set_hash( );
  uint hash = n->hash();
  if (hash == Node::NO_HASH) {
    NOT_PRODUCT( _lookup_misses++ );
    return nullptr;
  }
  uint key = hash & (_max-1);
  uint stride = key | 0x01;     // stride must be relatively prime to table siz
  uint first_sentinel = 0;      // replace a sentinel if seen.
  NOT_PRODUCT( _look_probes++ );
  Node *k = _table[key];        // Get hashed value
  if( !k ) {                    // ?Miss?
    NOT_PRODUCT( _lookup_misses++ );
    _table[key] = n;            // Insert into table!
    DEBUG_ONLY(n->enter_hash_lock()); // Lock down the node while in the table.
    check_grow();               // Grow table if insert hit limit
    return nullptr;             // Miss!
  }
  else if( k == _sentinel ) {
    first_sentinel = key;      // Can insert here
  }

  int op = n->Opcode();
  uint req = n->req();
  while( 1 ) {                  // While probing hash table
    if( k->req() == req &&      // Same count of inputs
        k->Opcode() == op ) {   // Same Opcode
      for( uint i=0; i<req; i++ )
        if( n->in(i)!=k->in(i)) // Different inputs?
          goto collision;       // "goto" is a speed hack...
      if( n->cmp(*k) ) {        // Check for any special bits
        NOT_PRODUCT( _lookup_hits++ );
        return k;               // Hit!
      }
    }
  collision:
    NOT_PRODUCT( _look_probes++ );
    key = (key + stride) & (_max-1); // Stride through table w/ relative prime
    k = _table[key];            // Get hashed value
    if( !k ) {                  // ?Miss?
      NOT_PRODUCT( _lookup_misses++ );
      key = (first_sentinel == 0) ? key : first_sentinel; // ?saw sentinel?
      _table[key] = n;          // Insert into table!
      DEBUG_ONLY(n->enter_hash_lock()); // Lock down the node while in the table.
      check_grow();             // Grow table if insert hit limit
      return nullptr;           // Miss!
    }
    else if( first_sentinel == 0 && k == _sentinel ) {
      first_sentinel = key;    // Can insert here
    }

  }
  ShouldNotReachHere();
  return nullptr;
}

//------------------------------hash_insert------------------------------------
// Insert into hash table
void NodeHash::hash_insert( Node *n ) {
  // // "conflict" comments -- print nodes that conflict
  // bool conflict = false;
  // n->set_hash();
  uint hash = n->hash();
  if (hash == Node::NO_HASH) {
    return;
  }
  check_grow();
  uint key = hash & (_max-1);
  uint stride = key | 0x01;

  while( 1 ) {                  // While probing hash table
    NOT_PRODUCT( _insert_probes++ );
    Node *k = _table[key];      // Get hashed value
    if( !k || (k == _sentinel) ) break;       // Found a slot
    assert( k != n, "already inserted" );
    // if( PrintCompilation && PrintOptoStatistics && Verbose ) { tty->print("  conflict: "); k->dump(); conflict = true; }
    key = (key + stride) & (_max-1); // Stride through table w/ relative prime
  }
  _table[key] = n;              // Insert into table!
  DEBUG_ONLY(n->enter_hash_lock()); // Lock down the node while in the table.
  // if( conflict ) { n->dump(); }
}

//------------------------------hash_delete------------------------------------
// Replace in hash table with sentinel
bool NodeHash::hash_delete( const Node *n ) {
  Node *k;
  uint hash = n->hash();
  if (hash == Node::NO_HASH) {
    NOT_PRODUCT( _delete_misses++ );
    return false;
  }
  uint key = hash & (_max-1);
  uint stride = key | 0x01;
  DEBUG_ONLY( uint counter = 0; );
  for( ; /* (k != nullptr) && (k != _sentinel) */; ) {
    DEBUG_ONLY( counter++ );
    NOT_PRODUCT( _delete_probes++ );
    k = _table[key];            // Get hashed value
    if( !k ) {                  // Miss?
      NOT_PRODUCT( _delete_misses++ );
      return false;             // Miss! Not in chain
    }
    else if( n == k ) {
      NOT_PRODUCT( _delete_hits++ );
      _table[key] = _sentinel;  // Hit! Label as deleted entry
      DEBUG_ONLY(((Node*)n)->exit_hash_lock()); // Unlock the node upon removal from table.
      return true;
    }
    else {
      // collision: move through table with prime offset
      key = (key + stride/*7*/) & (_max-1);
      assert( counter <= _insert_limit, "Cycle in hash-table");
    }
  }
  ShouldNotReachHere();
  return false;
}

//------------------------------round_up---------------------------------------
// Round up to nearest power of 2
uint NodeHash::round_up(uint x) {
  x += (x >> 2);                  // Add 25% slop
  return MAX2(16U, round_up_power_of_2(x));
}

//------------------------------grow-------------------------------------------
// Grow _table to next power of 2 and insert old entries
void  NodeHash::grow() {
  // Record old state
  uint   old_max   = _max;
  Node **old_table = _table;
  // Construct new table with twice the space
#ifndef PRODUCT
  _grows++;
  _total_inserts       += _inserts;
  _total_insert_probes += _insert_probes;
  _insert_probes   = 0;
#endif
  _inserts         = 0;
  _max     = _max << 1;
  _table   = NEW_ARENA_ARRAY( _a , Node* , _max ); // (Node**)_a->Amalloc( _max * sizeof(Node*) );
  memset(_table,0,sizeof(Node*)*_max);
  _insert_limit = insert_limit();
  // Insert old entries into the new table
  for( uint i = 0; i < old_max; i++ ) {
    Node *m = *old_table++;
    if( !m || m == _sentinel ) continue;
    DEBUG_ONLY(m->exit_hash_lock()); // Unlock the node upon removal from old table.
    hash_insert(m);
  }
}

//------------------------------clear------------------------------------------
// Clear all entries in _table to null but keep storage
void  NodeHash::clear() {
#ifdef ASSERT
  // Unlock all nodes upon removal from table.
  for (uint i = 0; i < _max; i++) {
    Node* n = _table[i];
    if (!n || n == _sentinel)  continue;
    n->exit_hash_lock();
  }
#endif

  memset( _table, 0, _max * sizeof(Node*) );
}

//-----------------------remove_useless_nodes----------------------------------
// Remove useless nodes from value table,
// implementation does not depend on hash function
void NodeHash::remove_useless_nodes(const VectorSet& useful) {

  // Dead nodes in the hash table inherited from GVN should not replace
  // existing nodes, remove dead nodes.
  uint max = size();
  Node *sentinel_node = sentinel();
  for( uint i = 0; i < max; ++i ) {
    Node *n = at(i);
    if(n != nullptr && n != sentinel_node && !useful.test(n->_idx)) {
      DEBUG_ONLY(n->exit_hash_lock()); // Unlock the node when removed
      _table[i] = sentinel_node;       // Replace with placeholder
    }
  }
}


void NodeHash::check_no_speculative_types() {
#ifdef ASSERT
  uint max = size();
  Unique_Node_List<Node> live_nodes;
  Compile::current()->identify_useful_nodes(live_nodes);
  Node *sentinel_node = sentinel();
  for (uint i = 0; i < max; ++i) {
    Node *n = at(i);
    if (n != nullptr &&
        n != sentinel_node &&
        n->is_Type() &&
        live_nodes.member(n)) {
      TypeNode* tn = n->as_Type();
      const Type* t = tn->type();
      const Type* t_no_spec = t->remove_speculative();
      assert(t == t_no_spec, "dead node in hash table or missed node during speculative cleanup");
    }
  }
#endif
}

#ifndef PRODUCT
//------------------------------dump-------------------------------------------
// Dump statistics for the hash table
void NodeHash::dump() {
  _total_inserts       += _inserts;
  _total_insert_probes += _insert_probes;
  if (PrintCompilation && PrintOptoStatistics && Verbose && (_inserts > 0)) {
    if (WizardMode) {
      for (uint i=0; i<_max; i++) {
        if (_table[i])
          tty->print("%d/%d/%d ",i,_table[i]->hash()&(_max-1),_table[i]->_idx);
      }
    }
    tty->print("\nGVN Hash stats:  %d grows to %d max_size\n", _grows, _max);
    tty->print("  %d/%d (%8.1f%% full)\n", _inserts, _max, (double)_inserts/_max*100.0);
    tty->print("  %dp/(%dh+%dm) (%8.2f probes/lookup)\n", _look_probes, _lookup_hits, _lookup_misses, (double)_look_probes/(_lookup_hits+_lookup_misses));
    tty->print("  %dp/%di (%8.2f probes/insert)\n", _total_insert_probes, _total_inserts, (double)_total_insert_probes/_total_inserts);
    // sentinels increase lookup cost, but not insert cost
    assert((_lookup_misses+_lookup_hits)*4+100 >= _look_probes, "bad hash function");
    assert( _inserts+(_inserts>>3) < _max, "table too full" );
    assert( _inserts*3+100 >= _insert_probes, "bad hash function" );
  }
}

Node *NodeHash::find_index(uint idx) { // For debugging
  // Find an entry by its index value
  for( uint i = 0; i < _max; i++ ) {
    Node *m = _table[i];
    if( !m || m == _sentinel ) continue;
    if( m->_idx == (uint)idx ) return m;
  }
  return nullptr;
}
#endif

#ifdef ASSERT
NodeHash::~NodeHash() {
  // Unlock all nodes upon destruction of table.
  if (_table != (Node**)badAddress)  clear();
}
#endif

// Add users of 'n' that match 'predicate' to worklist
template <class Predicate>
static void add_users_to_worklist_if(Unique_Node_List<Node>& worklist, const Node* n, Predicate predicate) {
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    Node* u = n->fast_out(i);
    if (predicate(u)) {
      worklist.push(u);
    }
  }
}

//=============================================================================
//------------------------------PhaseRemoveUseless-----------------------------
// 1) Use a breadthfirst walk to collect useful nodes reachable from root.
PhaseRemoveUseless::PhaseRemoveUseless(PhaseGVN* gvn, Unique_Node_List<Node>& worklist, PhaseNumber phase_num) : Phase(phase_num) {
  C->print_method(PHASE_BEFORE_REMOVEUSELESS, 3);
  // Implementation requires an edge from root to each SafePointNode
  // at a backward branch. Inserted in add_safepoint().

  // Identify nodes that are reachable from below, useful.
  C->identify_useful_nodes(_useful);
  // Update dead node list
  C->update_dead_node_list(_useful);

  // Remove all useless nodes from PhaseValues' recorded types
  // Must be done before disconnecting nodes to preserve hash-table-invariant
  gvn->remove_useless_nodes(_useful.member_set());

  // Disconnect 'useless' nodes that are adjacent to useful nodes
  C->disconnect_useless_nodes(_useful, worklist);
}

//=============================================================================
//------------------------------PhaseRenumberLive------------------------------
// First, remove useless nodes (equivalent to identifying live nodes).
// Then, renumber live nodes.
//
// The set of live nodes is returned by PhaseRemoveUseless in the _useful structure.
// If the number of live nodes is 'x' (where 'x' == _useful.size()), then the
// PhaseRenumberLive updates the node ID of each node (the _idx field) with a unique
// value in the range [0, x).
//
// At the end of the PhaseRenumberLive phase, the compiler's count of unique nodes is
// updated to 'x' and the list of dead nodes is reset (as there are no dead nodes).
//
// The PhaseRenumberLive phase updates two data structures with the new node IDs.
// (1) The "worklist" is "C->igvn_worklist()", which is to collect which nodes need to
//     be processed by IGVN after removal of the useless nodes.
// (2) Type information "gvn->types()" (same as "C->types()") maps every node ID to
//     the node's type. The mapping is updated to use the new node IDs as well. We
//     create a new map, and swap it with the old one.
//
// Other data structures used by the compiler are not updated. The hash table for value
// numbering ("C->node_hash()", referenced by PhaseValue::_table) is not updated because
// computing the hash values is not based on node IDs.
PhaseRenumberLive::PhaseRenumberLive(PhaseGVN* gvn,
                                     Unique_Node_List<Node>& worklist) :
  PhaseRemoveUseless(gvn, worklist, Remove_Useless_And_Renumber_Live),
  _new_type_array(C->comp_arena()),
  _old2new_map(C->unique(), C->unique(), -1),
  _is_pass_finished(false),
  _live_node_count(C->live_nodes())
{
  assert(RenumberLiveNodes, "RenumberLiveNodes must be set to true for node renumbering to take place");
  assert(C->live_nodes() == _useful.size(), "the number of live nodes must match the number of useful nodes");
  assert(_delayed.size() == 0, "should be empty");
  assert(&worklist == C->igvn_worklist(), "reference still same as the one from Compile");
  assert(&gvn->types() == C->types(), "reference still same as that from Compile");

  GrowableArray<Node_Notes*>* old_node_note_array = C->node_note_array();
  if (old_node_note_array != nullptr) {
    int new_size = (_useful.size() >> 8) + 1; // The node note array uses blocks, see C->_log2_node_notes_block_size
    new_size = MAX2(8, new_size);
    C->set_node_note_array(new (C->comp_arena()) GrowableArray<Node_Notes*> (C->comp_arena(), new_size, 0, nullptr));
    C->grow_node_notes(C->node_note_array(), new_size);
  }

  assert(worklist.is_subset_of(_useful), "only useful nodes should still be in the worklist");

  // While we don't need to rehash, some optimizations are sensitive to the
  // relative ordering of node IDs, for example AddNode::commute wants to keep
  // in1 < in2. Therefore, we keep the relative ordering stable.
  uint next_idx = 0;
  for (int old_idx = 0; old_idx <  _old2new_map.length(); old_idx++) {
    if (_useful.member_set().test(old_idx)) {
      _old2new_map.at_put(old_idx, next_idx++);
    }
  }
  assert(next_idx == _useful.size(), "must map all useful nodes");

  // Iterate over the set of live nodes.
  for (uint current_idx = 0; current_idx < _useful.size(); current_idx++) {
    Node* n = _useful.at(current_idx);

    uint old_idx = n->_idx;
    int new_idx = _old2new_map.at(old_idx);
    assert(new_idx >= 0, "every useful node must have new idx");

    const Type* type = gvn->type_or_null(n);
    _new_type_array.map(new_idx, type);

    if (old_node_note_array != nullptr) {
      Node_Notes* nn = C->locate_node_notes(old_node_note_array, old_idx);
      C->set_node_notes_at(new_idx, nn);
    }

    n->set_idx(new_idx); // Update node ID.

    if (update_embedded_ids(n) < 0) {
      _delayed.push(n); // has embedded IDs; handle later
    }
  }

  // VectorSet in Unique_Node_Set must be recomputed, since IDs have changed.
  worklist.recompute_idx_set();

  assert(_live_node_count == _useful.size(), "all live nodes must be processed");

  _is_pass_finished = true; // pass finished; safe to process delayed updates

  while (_delayed.size() > 0) {
    Node* n = _delayed.pop();
    int no_of_updates = update_embedded_ids(n);
    assert(no_of_updates > 0, "should be updated");
  }

  // Replace the compiler's type information with the updated type information.
  gvn->types().swap(_new_type_array);

  // Update the unique node count of the compilation to the number of currently live nodes.
  C->set_unique(_live_node_count);

  // Set the dead node count to 0 and reset dead node list.
  C->reset_dead_node_list();
}

int PhaseRenumberLive::new_index(int old_idx) {
  assert(_is_pass_finished, "not finished");
  if (_old2new_map.at(old_idx) == -1) { // absent
    // Allocate a placeholder to preserve uniqueness
    _old2new_map.at_put(old_idx, _live_node_count);
    _live_node_count++;
  }
  return _old2new_map.at(old_idx);
}

int PhaseRenumberLive::update_embedded_ids(Node* n) {
  int no_of_updates = 0;
  if (n->is_Phi()) {
    PhiNode* phi = n->as_Phi();
    if (phi->_inst_id != -1) {
      if (!_is_pass_finished) {
        return -1; // delay
      }
      int new_idx = new_index(phi->_inst_id);
      assert(new_idx != -1, "");
      phi->_inst_id = new_idx;
      no_of_updates++;
    }
    if (phi->_inst_mem_id != -1) {
      if (!_is_pass_finished) {
        return -1; // delay
      }
      int new_idx = new_index(phi->_inst_mem_id);
      assert(new_idx != -1, "");
      phi->_inst_mem_id = new_idx;
      no_of_updates++;
    }
  }

  const Type* type = _new_type_array.fast_lookup(n->_idx);
  if (type != nullptr && type->is_oopptr() && type->as_oopptr()->is_known_instance()) {
    if (!_is_pass_finished) {
        return -1; // delay
    }
    int old_idx = type->as_oopptr()->instance_id();
    int new_idx = new_index(old_idx);
    const Type* new_type = type->as_oopptr()->with_instance_id(new_idx);
    _new_type_array.map(n->_idx, new_type);
    no_of_updates++;
  }

  return no_of_updates;
}

void PhaseValues::init_con_caches() {
  memset(_icons,0,sizeof(_icons));
  memset(_lcons,0,sizeof(_lcons));
  memset(_zcons,0,sizeof(_zcons));
}

PhaseIterGVN* PhaseValues::is_IterGVN() {
  return (_phase == PhaseValuesType::iter_gvn || _phase == PhaseValuesType::ccp) ? static_cast<PhaseIterGVN*>(this) : nullptr;
}

//--------------------------------find_int_type--------------------------------
const TypeInt* PhaseValues::find_int_type(Node* n) {
  if (n == nullptr)  return nullptr;
  // Call type_or_null(n) to determine node's type since we might be in
  // parse phase and call n->Value() may return wrong type.
  // (For example, a phi node at the beginning of loop parsing is not ready.)
  const Type* t = type_or_null(n);
  if (t == nullptr)  return nullptr;
  return t->isa_int();
}


//-------------------------------find_long_type--------------------------------
const TypeLong* PhaseValues::find_long_type(Node* n) {
  if (n == nullptr)  return nullptr;
  // (See comment above on type_or_null.)
  const Type* t = type_or_null(n);
  if (t == nullptr)  return nullptr;
  return t->isa_long();
}

//------------------------------~PhaseValues-----------------------------------
#ifndef PRODUCT
PhaseValues::~PhaseValues() {
  // Statistics for NodeHash
  _table.dump();
  // Statistics for value progress and efficiency
  if( PrintCompilation && Verbose && WizardMode ) {
    tty->print("\n%sValues: %d nodes ---> " UINT64_FORMAT "/%d (%d)",
      is_IterGVN() ? "Iter" : "    ", C->unique(), made_progress(), made_transforms(), made_new_values());
    if( made_transforms() != 0 ) {
      tty->print_cr("  ratio %f", made_progress()/(float)made_transforms() );
    } else {
      tty->cr();
    }
  }
}
#endif

//------------------------------makecon----------------------------------------
ConNode* PhaseValues::makecon(const Type* t) {
  assert(t->singleton(), "must be a constant");
  assert(!t->empty() || t == Type::TOP, "must not be vacuous range");
  switch (t->base()) {  // fast paths
  case Type::Half:
  case Type::Top:  return (ConNode*) C->top();
  case Type::Int:  return intcon(t->as_int()->get_con());
  case Type::Long: return longcon(t->as_long()->get_con());
  default:         break;
  }
  if (t->is_zero_type())
    return zerocon(t->basic_type());
  return uncached_makecon(t);
}

//--------------------------uncached_makecon-----------------------------------
// Make an idealized constant - one of ConINode, ConPNode, etc.
ConNode* PhaseValues::uncached_makecon(const Type *t) {
  assert(t->singleton(), "must be a constant");
  ConNode* x = ConNode::make(t);
  ConNode* k = (ConNode*)hash_find_insert(x); // Value numbering
  if (k == nullptr) {
    set_type(x, t);             // Missed, provide type mapping
    GrowableArray<Node_Notes*>* nna = C->node_note_array();
    if (nna != nullptr) {
      Node_Notes* loc = C->locate_node_notes(nna, x->_idx, true);
      loc->clear(); // do not put debug info on constants
    }
  } else {
    x->destruct(this);          // Hit, destroy duplicate constant
    x = k;                      // use existing constant
  }
  return x;
}

//------------------------------intcon-----------------------------------------
// Fast integer constant.  Same as "transform(new ConINode(TypeInt::make(i)))"
ConINode* PhaseValues::intcon(jint i) {
  // Small integer?  Check cache! Check that cached node is not dead
  if (i >= _icon_min && i <= _icon_max) {
    ConINode* icon = _icons[i-_icon_min];
    if (icon != nullptr && icon->in(TypeFunc::Control) != nullptr)
      return icon;
  }
  ConINode* icon = (ConINode*) uncached_makecon(TypeInt::make(i));
  assert(icon->is_Con(), "");
  if (i >= _icon_min && i <= _icon_max)
    _icons[i-_icon_min] = icon;   // Cache small integers
  return icon;
}

//------------------------------longcon----------------------------------------
// Fast long constant.
ConLNode* PhaseValues::longcon(jlong l) {
  // Small integer?  Check cache! Check that cached node is not dead
  if (l >= _lcon_min && l <= _lcon_max) {
    ConLNode* lcon = _lcons[l-_lcon_min];
    if (lcon != nullptr && lcon->in(TypeFunc::Control) != nullptr)
      return lcon;
  }
  ConLNode* lcon = (ConLNode*) uncached_makecon(TypeLong::make(l));
  assert(lcon->is_Con(), "");
  if (l >= _lcon_min && l <= _lcon_max)
    _lcons[l-_lcon_min] = lcon;      // Cache small integers
  return lcon;
}
ConNode* PhaseValues::integercon(jlong l, BasicType bt) {
  if (bt == T_INT) {
    return intcon(checked_cast<jint>(l));
  }
  assert(bt == T_LONG, "not an integer");
  return longcon(l);
}


//------------------------------zerocon-----------------------------------------
// Fast zero or null constant. Same as "transform(ConNode::make(Type::get_zero_type(bt)))"
ConNode* PhaseValues::zerocon(BasicType bt) {
  assert((uint)bt <= _zcon_max, "domain check");
  ConNode* zcon = _zcons[bt];
  if (zcon != nullptr && zcon->in(TypeFunc::Control) != nullptr)
    return zcon;
  zcon = (ConNode*) uncached_makecon(Type::get_zero_type(bt));
  _zcons[bt] = zcon;
  return zcon;
}


Node* PhaseGVN::apply_identity(Node* n) {
  DEBUG_ONLY(uint old_unique = is_verify_IGVN_method_return() ? C->unique() : 0;)
  Node* const i = n->Identity(this);
  assert(!is_verify_IGVN_method_return() || i->_idx < old_unique,
         "Identity() must return an existing node");
  return i;
}

//------------------------------transform--------------------------------------
// Return a node which computes the same function as this node, but
// in a faster or cheaper fashion.
Node* PhaseGVN::transform(Node* n) {
  NOT_PRODUCT( set_transforms(); )

  // Apply the Ideal call in a loop until it no longer applies
  Node* k = n;
  Node* i = k->Ideal(this, /*can_reshape=*/false);
  NOT_PRODUCT(uint loop_count = 1;)
  while (i != nullptr) {
    assert(i->_idx >= k->_idx, "Idealize should return new nodes, use Identity to return old nodes" );
    k = i;
#ifdef ASSERT
    if (loop_count >= K + C->live_nodes()) {
      dump_infinite_loop_info(i, "PhaseGVN::transform");
    }
#endif
    i = k->Ideal(this, /*can_reshape=*/false);
    NOT_PRODUCT(loop_count++;)
  }
  NOT_PRODUCT(if (loop_count != 0) { set_progress(); })

  // If brand new node, make space in type array.
  ensure_type_or_null(k);

  // Since I just called 'Value' to compute the set of run-time values
  // for this Node, and 'Value' is non-local (and therefore expensive) I'll
  // cache Value.  Later requests for the local phase->type of this Node can
  // use the cached Value instead of suffering with 'bottom_type'.
  const Type* t = k->Value(this); // Get runtime Value set
  assert(t != nullptr, "value sanity");
  if (type_or_null(k) != t) {
#ifndef PRODUCT
    // Do not count initial visit to node as a transformation
    if (type_or_null(k) == nullptr) {
      inc_new_values();
      set_progress();
    }
#endif
    set_type_and_raise_bottom_type(k, t);
  }

  if (t->singleton() && !k->is_Con()) {
    set_progress();
    return makecon(t);          // Turn into a constant
  }

  // Now check for Identities
  i = apply_identity(k);        // Look for a nearby replacement
  if (i != k) {                 // Found? Return replacement!
    set_progress();
    return i;
  }

  // Global Value Numbering
  i = hash_find_insert(k);      // Insert if new
  if (i && (i != k)) {
    // Return the pre-existing node
    set_progress();
    return i;
  }

  // Return Idealized original
  return k;
}

bool PhaseGVN::is_dominator_helper(Node *d, Node *n, bool linear_only) {
  if (d->is_top() || (d->is_Proj() && d->in(0)->is_top())) {
    return false;
  }
  if (n->is_top() || (n->is_Proj() && n->in(0)->is_top())) {
    return false;
  }
  assert(d->is_CFG() && n->is_CFG(), "must have CFG nodes");
  int i = 0;
  while (d != n) {
    n = IfNode::up_one_dom(n, linear_only);
    i++;
    if (n == nullptr || i >= 100) {
      return false;
    }
  }
  return true;
}

#ifdef ASSERT
//------------------------------dead_loop_check--------------------------------
// Check for a simple dead loop when a data node references itself directly
// or through an other data node excluding cons and phis.
void PhaseGVN::dead_loop_check(Node* n) {
  // Phi may reference itself in a loop.
  if (n == nullptr || n->is_dead_loop_safe() || n->is_CFG()) {
    return;
  }

  // Do 2 levels check and only data inputs.
  for (uint i = 1; i < n->req(); i++) {
    Node* in = n->in(i);
    if (in == n) {
      n->dump_bfs(100, nullptr, "");
      fatal("Dead loop detected, node references itself: %s (%d)",
            n->Name(), n->_idx);
    }

    if (in == nullptr || in->is_dead_loop_safe()) {
      continue;
    }
    for (uint j = 1; j < in->req(); j++) {
      if (in->in(j) == n) {
        n->dump_bfs(100, nullptr, "");
        fatal("Dead loop detected, node input references current node: %s (%d) -> %s (%d)",
              in->Name(), in->_idx, n->Name(), n->_idx);
      }
      if (in->in(j) == in) {
        n->dump_bfs(100, nullptr, "");
        fatal("Dead loop detected, node input references itself: %s (%d)",
              in->Name(), in->_idx);
      }
    }
  }
}


/**
 * Dumps information that can help to debug the problem. A debug
 * build fails with an assert.
 */
void PhaseGVN::dump_infinite_loop_info(Node* n, const char* where) {
  n->dump(4);
  assert(false, "infinite loop in %s", where);
}
#endif

//=============================================================================
//------------------------------PhaseIterGVN-----------------------------------
// Initialize with previous PhaseIterGVN info; used by PhaseCCP
PhaseIterGVN::PhaseIterGVN(PhaseIterGVN* igvn) : _delay_transform(igvn->_delay_transform),
                                                 _worklist(*C->igvn_worklist())
{
  _phase = PhaseValuesType::iter_gvn;
  assert(&_worklist == &igvn->_worklist, "sanity");
}

//------------------------------PhaseIterGVN-----------------------------------
// Initialize from scratch
PhaseIterGVN::PhaseIterGVN() : _delay_transform(false),
                               _worklist(*C->igvn_worklist())
{
  _phase = PhaseValuesType::iter_gvn;
  uint max;

  // Dead nodes in the hash table inherited from GVN were not treated as
  // roots during def-use info creation; hence they represent an invisible
  // use.  Clear them out.
  max = _table.size();
  for( uint i = 0; i < max; ++i ) {
    Node *n = _table.at(i);
    if(n != nullptr && n != _table.sentinel() && n->outcnt() == 0) {
      if( n->is_top() ) continue;
      // If remove_useless_nodes() has run, we expect no such nodes left.
      assert(false, "remove_useless_nodes missed this node");
      hash_delete(n);
    }
  }

  // Any Phis or Regions on the worklist probably had uses that could not
  // make more progress because the uses were made while the Phis and Regions
  // were in half-built states.  Put all uses of Phis and Regions on worklist.
  max = _worklist.size();
  for( uint j = 0; j < max; j++ ) {
    Node *n = _worklist.at(j);
    uint uop = n->Opcode();
    if( uop == Op_Phi || uop == Op_Region ||
        n->is_Type() ||
        n->is_Mem() )
      add_users_to_worklist(n);
  }
}

void PhaseIterGVN::shuffle_worklist() {
  if (_worklist.size() < 2) return;
  for (uint i = _worklist.size() - 1; i >= 1; i--) {
    uint j = C->stress().random() % (i + 1);
    swap(_worklist.adr()[i], _worklist.adr()[j]);
  }
}

#ifndef PRODUCT
void PhaseIterGVN::verify_step(Node* n) {
  if (is_verify_def_use()) {
    ResourceMark rm;
    VectorSet visited;
    Node_List<Node> worklist;

    _verify_window[_verify_counter % _verify_window_size] = n;
    ++_verify_counter;
    if (C->unique() < 1000 || 0 == _verify_counter % (C->unique() < 10000 ? 10 : 100)) {
      ++_verify_full_passes;
      worklist.push(C->root());
      Node::verify(-1, visited, worklist);
      return;
    }
    for (int i = 0; i < _verify_window_size; i++) {
      Node* n = _verify_window[i];
      if (n == nullptr) {
        continue;
      }
      if (n->in(0) == NodeSentinel) { // xform_idom
        _verify_window[i] = n->in(1);
        --i;
        continue;
      }
      // Typical fanout is 1-2, so this call visits about 6 nodes.
      if (!visited.test_set(n->_idx)) {
        worklist.push(n);
      }
    }
    Node::verify(4, visited, worklist);
  }
}

void PhaseIterGVN::trace_PhaseIterGVN(Node* n, Node* nn, const Type* oldtype, bool progress) {
  const Type* newtype = type_or_null(n);
  if (progress) {
    C->print_method(PHASE_AFTER_ITER_GVN_STEP, 5, n);
  }
  if (TraceIterativeGVN) {
    uint wlsize = _worklist.size();
    if (nn != n) {
      // print old node
      tty->print("< ");
      if (oldtype != newtype && oldtype != nullptr) {
        oldtype->dump();
      }
      do { tty->print("\t"); } while (tty->position() < 16);
      tty->print("<");
      n->dump();
    }
    if (oldtype != newtype || nn != n) {
      // print new node and/or new type
      if (oldtype == nullptr) {
        tty->print("* ");
      } else if (nn != n) {
        tty->print("> ");
      } else {
        tty->print("= ");
      }
      if (newtype == nullptr) {
        tty->print("null");
      } else {
        newtype->dump();
      }
      do { tty->print("\t"); } while (tty->position() < 16);
      nn->dump();
    }
    if (Verbose && wlsize < _worklist.size()) {
      tty->print("  Push {");
      while (wlsize != _worklist.size()) {
        Node* pushed = _worklist.at(wlsize++);
        tty->print(" %d", pushed->_idx);
      }
      tty->print_cr(" }");
    }
    if (nn != n) {
      // ignore n, it might be subsumed
      verify_step((Node*) nullptr);
    }
  }
}

void PhaseIterGVN::init_verifyPhaseIterGVN() {
  _verify_counter = 0;
  _verify_full_passes = 0;
  for (int i = 0; i < _verify_window_size; i++) {
    _verify_window[i] = nullptr;
  }
#ifdef ASSERT
  // Verify that all modified nodes are on _worklist
  Unique_Node_List<Node>* modified_list = C->modified_nodes();
  while (modified_list != nullptr && modified_list->size()) {
    Node* n = modified_list->pop();
    if (!n->is_Con() && !_worklist.member(n)) {
      n->dump();
      fatal("modified node is not on IGVN._worklist");
    }
  }
#endif
}

void PhaseIterGVN::verify_PhaseIterGVN(bool deep_revisit_converged) {
#ifdef ASSERT
  // Verify nodes with changed inputs.
  Unique_Node_List<Node>* modified_list = C->modified_nodes();
  while (modified_list != nullptr && modified_list->size()) {
    Node* n = modified_list->pop();
    if (!n->is_Con()) { // skip Con nodes
      n->dump();
      fatal("modified node was not processed by IGVN.transform_old()");
    }
  }
#endif

  C->verify_graph_edges();
  if (is_verify_def_use() && PrintOpto) {
    if (_verify_counter == _verify_full_passes) {
      tty->print_cr("VerifyIterativeGVN: %d transforms and verify passes",
                    (int) _verify_full_passes);
    } else {
      tty->print_cr("VerifyIterativeGVN: %d transforms, %d full verify passes",
                  (int) _verify_counter, (int) _verify_full_passes);
    }
  }

#ifdef ASSERT
  if (modified_list != nullptr) {
    while (modified_list->size() > 0) {
      Node* n = modified_list->pop();
      n->dump();
      assert(false, "VerifyIterativeGVN: new modified node was added");
    }
  }

  verify_optimize(deep_revisit_converged);
#endif
}
#endif /* PRODUCT */

#ifdef ASSERT
/**
 * Dumps information that can help to debug the problem. A debug
 * build fails with an assert.
 */
void PhaseIterGVN::dump_infinite_loop_info(Node* n, const char* where) {
  n->dump(4);
  _worklist.dump();
  assert(false, "infinite loop in %s", where);
}

/**
 * Prints out information about IGVN if the 'verbose' option is used.
 */
void PhaseIterGVN::trace_PhaseIterGVN_verbose(Node* n, int num_processed) {
  if (TraceIterativeGVN && Verbose) {
    tty->print("  Pop ");
    n->dump();
    if ((num_processed % 100) == 0) {
      _worklist.print_set();
    }
  }
}
#endif /* ASSERT */

// Whether a node can be killed during IGVN. While transform may kill a node based on its inputs,
// this can also decide to kill a node based on its outputs.
bool PhaseIterGVN::can_kill(Node* n) const {
  if (n->is_top()) {
    return false;
  }
  if (n->outcnt() == 0) {
    return true;
  }
  if (n->is_Phi() && n->as_Phi()->is_dead_memory_phi()) {
    return true;
  }
  return false;
}

bool PhaseIterGVN::needs_deep_revisit(const Node* n) const {
  // LoadNode::Value() -> can_see_stored_value() walks up through many memory
  // nodes. LoadNode::Ideal() -> find_previous_store() also walks up to 50
  // nodes through stores and arraycopy nodes.
  if (n->is_Load()) {
    return true;
  }
  // CmpPNode::sub() -> detect_ptr_independence() -> all_controls_dominate()
  // walks CFG dominator relationships extensively. This only triggers when
  // both inputs are oop pointers (subnode.cpp:984).
  if (n->Opcode() == Op_CmpP) {
    const Type* t1 = type_or_null(n->in(1));
    const Type* t2 = type_or_null(n->in(2));
    return t1 != nullptr && t1->is_oopptr() &&
           t2 != nullptr && t2->is_oopptr();
  }
  // IfNode::Ideal() -> search_identical() walks up the CFG dominator tree.
  // RangeCheckNode::Ideal() scans up to ~999 nodes up the chain.
  // CountedLoopEndNode/LongCountedLoopEndNode::Ideal() via simple_subsuming
  // looks for dominating test that subsumes the current test.
  switch (n->Opcode()) {
  case Op_If:
  case Op_RangeCheck:
  case Op_CountedLoopEnd:
  case Op_LongCountedLoopEnd:
    return true;
  default:
    break;
  }
  // ValueType::Ideal -> is_loaded searches through many hops, via nested
  // ValueType, object references, casts, DecodeN, to eventually find if
  // the field loads are all at desired offsets and from the same object.
  if (n->is_ValueType()) {
    return true;
  }
  return false;
}

bool PhaseIterGVN::drain_worklist() {
  uint loop_count = 1;
  const int max_live_nodes_increase_per_iteration = NodeLimitFudgeFactor * 5;
  while (_worklist.size() != 0) {
    if (C->check_node_count(max_live_nodes_increase_per_iteration, "Out of nodes")) {
      C->print_method(PHASE_AFTER_ITER_GVN, 3);
      return true;
    }
    Node* n  = _worklist.pop();
    if (loop_count >= K * C->live_nodes()) {
      DEBUG_ONLY(dump_infinite_loop_info(n, "PhaseIterGVN::drain_worklist");)
      C->record_method_not_compilable("infinite loop in PhaseIterGVN::drain_worklist");
      C->print_method(PHASE_AFTER_ITER_GVN, 3);
      return true;
    }
    DEBUG_ONLY(trace_PhaseIterGVN_verbose(n, _num_processed++);)
    if (can_kill(n)) {
      remove_globally_dead_node(n, NodeOrigin::Graph);
    } else if (!n->is_top()) {
      NOT_PRODUCT(const Type* oldtype = type_or_null(n));
      // Do the transformation
      DEBUG_ONLY(int live_nodes_before = C->live_nodes();)
      NOT_PRODUCT(uint progress_before = made_progress();)
      Node* nn = transform_old(n);
      NOT_PRODUCT(bool progress = (made_progress() - progress_before) > 0;)
      DEBUG_ONLY(int live_nodes_after = C->live_nodes();)
      // Ensure we did not increase the live node count with more than
      // max_live_nodes_increase_per_iteration during the call to transform_old.
      DEBUG_ONLY(int increase = live_nodes_after - live_nodes_before;)
      assert(increase < max_live_nodes_increase_per_iteration,
             "excessive live node increase in single iteration of IGVN: %d "
             "(should be at most %d)",
             increase, max_live_nodes_increase_per_iteration);
      NOT_PRODUCT(trace_PhaseIterGVN(n, nn, oldtype, progress);)
    }
    loop_count++;
  }
  return false;
}

void PhaseIterGVN::push_deep_revisit_candidates() {
  ResourceMark rm;
  Unique_Node_List<Node> all_nodes;
  all_nodes.push(C->root());
  for (uint j = 0; j < all_nodes.size(); j++) {
    Node* n = all_nodes.at(j);
    if (needs_deep_revisit(n)) {
      _worklist.push(n);
    }
    for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
      all_nodes.push(n->fast_out(i));
    }
  }
}

bool PhaseIterGVN::deep_revisit() {
  // Re-process nodes that inspect the graph deeply. After the main worklist drains, walk
  // the graph to find all live deep-inspection nodes and push them to the worklist
  // for re-evaluation. If any produce changes, drain the worklist again.
  // Repeat until stable. This mirrors PhaseCCP::analyze()'s revisit loop.
  const uint max_deep_revisit_rounds = 10; // typically converges in <2 rounds
  uint round = 0;
  for (; round < max_deep_revisit_rounds; round++) {
    push_deep_revisit_candidates();
    if (_worklist.size() == 0) {
      break; // No deep-inspection nodes to revisit, done.
    }

#ifndef PRODUCT
    uint candidates = _worklist.size();
    uint n_if = 0; uint n_rc = 0; uint n_load = 0; uint n_cmpp = 0; uint n_cle = 0; uint n_lcle = 0;
    if (TraceIterativeGVN) {
      for (uint i = 0; i < _worklist.size(); i++) {
        Node* n = _worklist.at(i);
        switch (n->Opcode()) {
        case Op_If:                 n_if++;   break;
        case Op_RangeCheck:         n_rc++;   break;
        case Op_CountedLoopEnd:     n_cle++;  break;
        case Op_LongCountedLoopEnd: n_lcle++; break;
        case Op_CmpP:               n_cmpp++; break;
        default: if (n->is_Load())  n_load++; break;
        }
      }
    }
#endif

    // Convergence: if the drain does not make progress (no Ideal, Value, Identity or GVN changes),
    // we are at a fixed point. We use made_progress() rather than live_nodes because live_nodes
    // misses non-structural changes like a LoadNode dropping its control input.
    uint progress_before = made_progress();
    if (drain_worklist()) {
      return false;
    }
    uint progress = made_progress() - progress_before;

#ifndef PRODUCT
    if (TraceIterativeGVN) {
      tty->print("deep_revisit round %u: %u candidates (If=%u RC=%u Load=%u CmpP=%u CLE=%u LCLE=%u), progress=%u (%s)",
                 round, candidates, n_if, n_rc, n_load, n_cmpp, n_cle, n_lcle, progress, progress != 0 ? "changed" : "converged");
      if (C->method() != nullptr) {
        tty->print(", ");
        C->method()->print_short_name(tty);
      }
      tty->cr();
    }
#endif

    if (progress == 0) {
      break;
    }
  }
  return round < max_deep_revisit_rounds;
}

void PhaseIterGVN::optimize(bool deep) {
  // A correctly handled failure returns at the failing() call that raised it, so
  // the compilation must never get here failed, with the graph already flushed.
  assert(!C->failing_internal(), "should not run IGVN on a failed compilation");
  bool deep_revisit_converged = false;
  DEBUG_ONLY(_num_processed = 0;)
  NOT_PRODUCT(init_verifyPhaseIterGVN();)
  NOT_PRODUCT(C->reset_igv_phase_iter(PHASE_AFTER_ITER_GVN_STEP);)
  C->print_method(PHASE_BEFORE_ITER_GVN, 3);
  if (StressIGVN) {
    shuffle_worklist();
  }

  // Pull from worklist and transform the node.
  if (drain_worklist()) {
    return;
  }

  if (deep && UseDeepIGVNRevisit) {
    deep_revisit_converged = deep_revisit();
    if (C->failing()) {
      return;
    }
  }

  NOT_PRODUCT(verify_PhaseIterGVN(deep_revisit_converged);)
  C->print_method(PHASE_AFTER_ITER_GVN, 3);
}

static bool klass_bottom_type_invalidated(const Node* n, const Type* new_type) {
  // Concurrent class loading can invalidate a klass bottom type.
  const Type* bt = n->bottom_type();
  return (bt->is_klassptr() ||
          bt->is_narrowklass()) &&
         !new_type->higher_equal_speculative(bt);
}

#ifdef ASSERT
void PhaseIterGVN::verify_optimize(bool deep_revisit_converged) {
  assert(_worklist.size() == 0, "igvn worklist must be empty before verify");

  if (is_verify_Value() ||
      is_verify_Ideal() ||
      is_verify_Identity() ||
      is_verify_invariants()) {
    ResourceMark rm;
    Unique_Node_List<Node> worklist;
    // BFS all nodes, starting at root
    worklist.push(C->root());
    for (uint j = 0; j < worklist.size(); ++j) {
      Node* n = worklist.at(j);
      // If we get an assert here, check why the reported node was not processed again in IGVN.
      // We should either make sure that this node is properly added back to the IGVN worklist
      // in PhaseIterGVN::add_users_to_worklist to update it again or add an exception
      // in the verification methods below if that is not possible for some reason (like Load nodes).
      if (is_verify_Value()) {
        const Type* tnew = n->Value(this);
        if (klass_bottom_type_invalidated(n, tnew)) {
          C->record_failure("concurrent class loading");
          return;
        }
        verify_Value_for(n, tnew, deep_revisit_converged /* strict */);
      }
      if (is_verify_Ideal()) {
        verify_Ideal_for(n, false /* can_reshape */, deep_revisit_converged);
        verify_Ideal_for(n, true  /* can_reshape */, deep_revisit_converged);
      }
      if (is_verify_Identity()) {
        verify_Identity_for(n);
      }
      if (is_verify_invariants()) {
        verify_node_invariants_for(n);
      }

      // traverse all inputs and outputs
      for (uint i = 0; i < n->req(); i++) {
        if (n->in(i) != nullptr) {
          worklist.push(n->in(i));
        }
      }
      for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
        worklist.push(n->fast_out(i));
      }
    }
  }

  verify_empty_worklist(nullptr);
}

void PhaseIterGVN::verify_empty_worklist(Node* node) {
  // Verify that the igvn worklist is empty. If no optimization happened, then
  // nothing needs to be on the worklist.
  if (_worklist.size() == 0) { return; }

  stringStream ss; // Print as a block without tty lock.
  for (uint j = 0; j < _worklist.size(); j++) {
    Node* n = _worklist.at(j);
    ss.print("igvn.worklist[%d] ", j);
    n->dump("\n", false, &ss);
  }
  if (_worklist.size() != 0 && node != nullptr) {
    ss.print_cr("Previously optimized:");
    node->dump("\n", false, &ss);
  }
  tty->print_cr("%s", ss.as_string());
  assert(false, "igvn worklist must still be empty after verify");
}

// Check that type(n) == n->Value(), asserts if we have a failure.
// We have a list of exceptions, see detailed comments in code.
// (1) Integer "widen" changes, but the range is the same.
// (2) LoadNode performs deep traversals. Load is not notified for changes far away.
// (3) CmpPNode performs deep traversals if it compares oopptr. CmpP is not notified for changes far away.
void PhaseIterGVN::verify_Value_for(const Node* n, const Type* tnew, bool strict) {
  // If we assert inside type(n), because the type is still a null, then maybe
  // the node never went through gvn.transform, which would be a bug.
  const Type* told = type(n);
  if (told == tnew) {
    return;
  }
  // Exception (1)
  // Integer "widen" changes, but range is the same.
  if (told->is_integer(tnew->basic_type())) { // both either int or long
    const TypeInteger* t0 = told->as_integer(tnew->basic_type());
    const TypeInteger* t1 = tnew->as_integer(tnew->basic_type());
    if (t0->lo_as_long() == t1->lo_as_long() &&
        t0->hi_as_long() == t1->hi_as_long()) {
      return; // ignore integer widen
    }
  }
  // Exception (2)
  // LoadNode performs deep traversals. Load is not notified for changes far away.
  if (!strict && n->is_Load() && !told->singleton()) {
    // MemNode::can_see_stored_value looks up through many memory nodes,
    // which means we would need to notify modifications from far up in
    // the inputs all the way down to the LoadNode. We don't do that.
    return;
  }
  // Exception (3)
  // CmpPNode performs deep traversals if it compares oopptr. CmpP is not notified for changes far away.
  if (!strict && n->Opcode() == Op_CmpP && type(n->in(1))->is_oopptr() && type(n->in(2))->is_oopptr()) {
    // SubNode::Value
    // CmpPNode::sub
    // MemNode::detect_ptr_independence
    // MemNode::all_controls_dominate
    // We find all controls of a pointer load, and see if they dominate the control of
    // an allocation. If they all dominate, we know the allocation is after (independent)
    // of the pointer load, and we can say the pointers are different. For this we call
    // n->dominates(sub, nlist) to check if controls n of the pointer load dominate the
    // control sub of the allocation. The problems is that sometimes dominates answers
    // false conservatively, and later it can determine that it is indeed true. Loops with
    // Region heads can lead to giving up, whereas LoopNodes can be skipped easier, and
    // so the traversal becomes more powerful. This is difficult to remedy, we would have
    // to notify the CmpP of CFG updates. Luckily, we recompute CmpP::Value during CCP
    // after loop-opts, so that should take care of many of these cases.
    return;
  }

  stringStream ss; // Print as a block without tty lock.
  ss.cr();
  ss.print_cr("Missed Value optimization:");
  n->dump_bfs(3, nullptr, "", &ss);
  ss.print_cr("Current type:");
  told->dump_on(&ss);
  ss.cr();
  ss.print_cr("Optimized type:");
  tnew->dump_on(&ss);
  ss.cr();
  tty->print_cr("%s", ss.as_string());

  switch (_phase) {
    case PhaseValuesType::iter_gvn:
      assert(false, "Missed Value optimization opportunity in PhaseIterGVN for %s",n->Name());
      break;
    case PhaseValuesType::ccp:
      assert(false, "PhaseCCP not at fixpoint: analysis result may be unsound for %s", n->Name());
      break;
    default:
      assert(false, "Unexpected phase");
      break;
  }
}

// Check that all Ideal optimizations that could be done were done.
// Asserts if it found missed optimization opportunities or encountered unexpected changes, and
//         returns normally otherwise (no missed optimization, or skipped verification).
void PhaseIterGVN::verify_Ideal_for(Node* n, bool can_reshape, bool deep_revisit_converged) {
  if (!deep_revisit_converged && needs_deep_revisit(n)) {
    return;
  }

  // First, we check a list of exceptions, where we skip verification,
  // because there are known cases where Ideal can optimize after IGVN.
  // Some may be expected and cannot be fixed, and others should be fixed.
  switch (n->Opcode()) {
    // BoolNode::Ideal canonicalizes integer comparisons, but only if "!is_counted_loop_exit_test".
    // We only optimize if:
    //   Cmp -> Bool -> If
    // And not if:
    //   Cmp -> Bool -> CountedLoopEnd
    // In loop unswitching, we turn a CountedLoopEnd into an If.
    // We would now have to notify the input of the modified node,
    // which we don't do so far.
    // One simple hack would be to just push the Bool node on
    // the worklist in that optimization, in an ad-hoc fashon.
    // But more principled would probably be to do this as part
    // of replace_input_of, which calls set_req_X, which already
    // has some notification logic, for example using
    // Node::has_special_unique_user. There are also other places
    // the graph could be updated and lose the CountedLoopEnd node,
    // and in those places we also use Node::has_special_unique_user,
    // and other related code.
    // I would suggest we refactor and extend that notification
    // code in a future RFE.
    //
    // Found with:
    //   -XX:VerifyIterativeGVN=1110
    //   compiler/loopopts/TestBaseCountedEndLoopUnswitchCandidate.java
    case Op_Bool:
      return;

    // I have encountered some issues with AddHF.
    // It could be due to issues arising from JDK-8388873, we should
    // check again after that is fixed.
    //
    // Found on aarch64 with:
    //   -XX:-TieredCompilation -XX:VerifyIterativeGVN=1110
    //   compiler/c2/irTests/TestFloat16ScalarOperations.java
    case Op_AddHF:
      return;

    // In XorI/LNode::Ideal, we optimize Xor(x, -1), but
    // only if is_used_in_only_arithmetic: so we would
    // need notification if the Xor only has arithmetic
    // nodes. I think this also calls for a generalization
    // of Node::has_special_unique_user.
    case Op_XorI:
    case Op_XorL:
      return;

    // RegionNode::Ideal does "Skip around the useless IF diamond".
    //   245  IfTrue  === 244
    //   258  If  === 245 257
    //   259  IfTrue  === 258  [[ 263 ]]
    //   260  IfFalse  === 258  [[ 263 ]]
    //   263  Region  === 263 260 259  [[ 263 268 ]]
    // to
    //   245  IfTrue  === 244
    //   263  Region  === 263 245 _  [[ 263 268 ]]
    //
    // "Useless" means that there is no code in either branch of the If.
    // I found a case where this was not done yet during IGVN.
    // Why does the Region not get added to IGVN worklist when the If diamond becomes useless?
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    case Op_Region:
      return;

    // SubTypeCheckNode::Ideal calls SubTypeCheckNode::verify_helper, which does
    //   Node* cmp = phase->transform(new CmpPNode(subklass, in(SuperKlass)));
    //   record_for_cleanup(cmp, phase);
    // This verification code in the Ideal code creates new nodes, and checks
    // if they fold in unexpected ways. This means some nodes are created and
    // added to the worklist, even if the SubTypeCheck is not optimized. This
    // goes agains the assumption of the verification here, which assumes that
    // if the node is not optimized, then no new nodes should be created, and
    // also no nodes should be added to the worklist.
    // I see two options:
    //  1) forbid what verify_helper does, because for each Ideal call it
    //     uses memory and that is suboptimal. But it is not clear how that
    //     verification can be done otherwise.
    //  2) Special case the verification here. Probably the new nodes that
    //     were just created are dead, i.e. they are not connected down to
    //     root. We could verify that, and remove those nodes from the graph
    //     by setting all their inputs to nullptr. And of course we would
    //     have to remove those nodes from the worklist.
    // Maybe there are other options too, I did not dig much deeper yet.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xbatch --version
    case Op_SubTypeCheck:
      return;

    // LoopLimitNode::Ideal when stride is constant power-of-2, we can do a lowering
    // to other nodes: Conv, Add, Sub, Mul, And ...
    //
    //  107  ConI  === 0  [[ ... ]]  #int:2
    //   84  LoadRange  === _ 7 83
    //   50  ConI  === 0  [[ ... ]]  #int:0
    //  549  LoopLimit  === _ 50 84 107
    //
    // I stepped backward, to see how the node was generated, and I found that it was
    // created in PhaseIdealLoop::exact_limit and not changed since. It is added to the
    // IGVN worklist. I quickly checked when it goes into LoopLimitNode::Ideal after
    // that, and it seems we want to skip lowering it until after loop-opts, but never
    // add call record_for_post_loop_opts_igvn. This would be an easy fix, but there
    // could be other issues too.
    //
    // Fond with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    case Op_LoopLimit:
      return;

    // PhiNode::Ideal calls split_flow_path, which tries to do this:
    // "This optimization tries to find two or more inputs of phi with the same constant
    // value. It then splits them into a separate Phi, and according Region."
    //
    // Example:
    //   130  DecodeN  === _ 129
    //    50  ConP  === 0  [[ 18 91 99 18 ]]  #null
    //    18  Phi  === 14 50 130 50  [[ 133 ]]  #java/lang/Object *  Oop:java/lang/Object *
    //
    //  turns into:
    //
    //    50  ConP  === 0  [[ 99 91 18 ]]  #null
    //   130  DecodeN  === _ 129  [[ 18 ]]
    //    18  Phi  === 14 130 50  [[ 133 ]]  #java/lang/Object *  Oop:java/lang/Object *
    //
    // We would have to investigate why this optimization does not happen during IGVN.
    // There could also be other issues - I did not investigate further yet.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    case Op_Phi:
      return;

    // MemBarNode::Ideal does "Eliminate volatile MemBars for scalar replaced objects".
    // For examle "The allocated object does not escape".
    //
    // It seems the difference to earlier calls to MemBarNode::Ideal, is that there
    // alloc->as_Allocate()->does_not_escape_thread() returned false, but in verification
    // it returned true. Why does the MemBarStoreStore not get added to the IGVN
    // worklist when this change happens?
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    case Op_MemBarStoreStore:
      return;

    // ConvI2LNode::Ideal converts
    //   648  AddI  === _ 583 645  [[ 661 ]]
    //   661  ConvI2L  === _ 648  [[ 664 ]]  #long:0..maxint-1:www
    // into
    //   772  ConvI2L  === _ 645  [[ 773 ]]  #long:-120..maxint-61:www
    //   771  ConvI2L  === _ 583  [[ 773 ]]  #long:60..120:www
    //   773  AddL  === _ 771 772  [[ ]]
    //
    // We have to investigate why this does not happen during IGVN in this case.
    // There could also be other issues - I did not investigate further yet.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    case Op_ConvI2L:
      return;

    // ArrayCopyNode::Ideal
    //    calls ArrayCopyNode::prepare_array_copy
    //    calls Compile::conv_I2X_index        -> is called with sizetype = intcon(0), I think that
    //                                            is not expected, and we create a range int:0..-1
    //    calls Compile::constrained_convI2L   -> creates ConvI2L(intcon(1), int:0..-1)
    //                                            note: the type is already empty!
    //    calls PhaseIterGVN::transform
    //    calls PhaseIterGVN::transform_old
    //    calls PhaseIterGVN::subsume_node     -> subsume ConvI2L with TOP
    //    calls Unique_Node_List::push         -> pushes TOP to worklist
    //
    // Once we get back to ArrayCopyNode::prepare_array_copy, we get back TOP, and
    // return false. This means we eventually return nullptr from ArrayCopyNode::Ideal.
    //
    // Question: is it ok to push anything to the worklist during ::Ideal, if we will
    //           return nullptr, indicating nothing happened?
    //           Is it smart to do transform in Compile::constrained_convI2L, and then
    //           check for TOP in calls ArrayCopyNode::prepare_array_copy?
    //           Should we just allow TOP to land on the worklist, as an exception?
    //
    // Found with:
    //   compiler/arraycopy/TestArrayCopyAsLoadsStores.java
    //   -XX:VerifyIterativeGVN=1110
    case Op_ArrayCopy:
      return;

    // CastLLNode::Ideal
    //    calls ConstraintCastNode::optimize_integer_cast -> pushes CastLL through SubL
    //
    // Could be a notification issue, where updates inputs of CastLL do not notify
    // down through SubL to CastLL.
    //
    // Found With:
    //   compiler/c2/TestMergeStoresMemorySegment.java#byte-array
    //   -XX:VerifyIterativeGVN=1110
    case Op_CastLL:
      return;

    // Similar case happens to CastII
    //
    // Found With:
    //   compiler/c2/TestScalarReplacementMaxLiveNodes.java
    //   -XX:VerifyIterativeGVN=1110
    case Op_CastII:
      return;

    // AddPNode::Ideal seems to do set_req without removing lock first.
    // Found with various vector tests tier1-tier3.
    case Op_AddP:
      return;

    // StrIndexOfNode::Ideal
    // Found in tier1-3.
    case Op_StrIndexOf:
    case Op_StrIndexOfChar:
      return;

    // StrEqualsNode::Identity
    //
    // Found (linux x64 only?) with:
    //   serviceability/sa/ClhsdbThreadContext.java
    //   -XX:+UnlockExperimentalVMOptions -XX:LockingMode=1 -XX:+IgnoreUnrecognizedVMOptions -XX:VerifyIterativeGVN=1110
    //   Note: The -XX:LockingMode option is not available anymore.
    case Op_StrEquals:
      return;

    // AryEqNode::Ideal
    // Not investigated. Reshapes itself and adds lots of nodes to the worklist.
    //
    // Found with:
    //   vmTestbase/vm/mlvm/meth/stress/compiler/i2c_c2i/Test.java
    //   -XX:+UnlockDiagnosticVMOptions -XX:-TieredCompilation -XX:+StressUnstableIfTraps -XX:+IgnoreUnrecognizedVMOptions -XX:VerifyIterativeGVN=1110
    case Op_AryEq:
      return;

    // MergeMemNode::Ideal
    // Found in tier1-3. Did not investigate further yet.
    case Op_MergeMem:
      return;

    // CMoveINode::Ideal
    // Found in tier1-3. Did not investigate further yet.
    case Op_CMoveI:
      return;

    // CmpPNode::Ideal calls isa_const_java_mirror
    // and generates new constant nodes, even if no progress is made.
    // We can probably rewrite this so that only types are generated.
    // It seems that object types are not hashed, we could investigate
    // if that is an option as well.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=1110 -Xcomp --version
    case Op_CmpP:
      return;
  }

  if (n->is_Store()) {
    // StoreNode::Ideal can do this:
    //  // Capture an unaliased, unconditional, simple store into an initializer.
    //  // Or, if it is independent of the allocation, hoist it above the allocation.
    // That replaces the Store with a MergeMem.
    //
    // We have to investigate why this does not happen during IGVN in this case.
    // There could also be other issues - I did not investigate further yet.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=0100 -Xcomp --version
    return;
  }

  if (n->is_Vector()) {
    // VectorNode::Ideal swaps edges, but only for ops
    // that are deemed commutable. But swap_edges
    // requires the hash to be invariant when the edges
    // are swapped, which is not implemented for these
    // vector nodes. This seems not to create any trouble
    // usually, but we can also get graphs where in the
    // end the nodes are not all commuted, so there is
    // definitively an issue here.
    //
    // Probably we have two options: kill the hash, or
    // properly make the hash commutation friendly.
    //
    // Found with:
    //   compiler/vectorapi/TestMaskedMacroLogicVector.java
    //   -XX:+IgnoreUnrecognizedVMOptions -XX:VerifyIterativeGVN=1110 -XX:+UseParallelGC -XX:+UseNUMA
    return;
  }

  if (n->is_Region()) {
    // LoopNode::Ideal calls RegionNode::Ideal.
    // CountedLoopNode::Ideal calls RegionNode::Ideal too.
    // But I got an issue because RegionNode::optimize_trichotomy
    // then modifies another node, and pushes nodes to the worklist
    // Not sure if this is ok, modifying another node like that.
    // Maybe it is, then we need to look into what to do with
    // the nodes that are now on the worklist, maybe just clear
    // them out again. But maybe modifying other nodes like that
    // is also bad design. In the end, we return nullptr for
    // the current CountedLoop. But the extra nodes on the worklist
    // trip the asserts later on.
    //
    // Found with:
    //   compiler/eliminateAutobox/TestShortBoxing.java
    //   -ea -esa -XX:CompileThreshold=100 -XX:+UnlockExperimentalVMOptions -server -XX:-TieredCompilation -XX:+IgnoreUnrecognizedVMOptions -XX:VerifyIterativeGVN=1110
    return;
  }

  if (n->is_CallJava()) {
    // CallStaticJavaNode::Ideal
    // Led to a crash:
    //   assert((is_CallStaticJava() && cg->is_mh_late_inline()) || (is_CallDynamicJava() && cg->is_virtual_late_inline())) failed: mismatch
    //
    // Did not investigate yet, could be a bug.
    // Or maybe it does not expect to be called during verification.
    //
    // Found with:
    //   test/jdk/jdk/incubator/vector/VectorRuns.java
    //   -XX:VerifyIterativeGVN=1110

    return;
  }

  // Ideal should not make progress if it returns nullptr.
  // We use made_progress() rather than unique() or live_nodes() because some
  // Ideal implementations speculatively create nodes and kill them before
  // returning nullptr (e.g. split_if clones a Cmp to check is_canonical).
  // unique() is a high-water mark that is not decremented by remove_dead_node,
  // so it would cause false-positives. live_nodes() accounts for dead nodes but can
  // decrease when Ideal removes existing nodes as side effects.
  // made_progress() precisely tracks meaningful transforms, and speculative
  // work killed via NodeOrigin::Speculative does not increment it.
  uint old_progress = made_progress();
  // The hash of a node should not change, this would indicate different inputs
  uint old_hash = n->hash();
  // Remove 'n' from hash table in case it gets modified. We want to avoid
  // hitting the "Need to remove from hash before changing edges" assert if
  // a change occurs. Instead, we would like to proceed with the optimization,
  // return and finally hit the assert in PhaseIterGVN::verify_optimize to get
  // a more meaningful message
  _table.hash_delete(n);
  Node* i = n->Ideal(this, can_reshape);
  // If there was no new Idealization, we are probably happy.
  if (i == nullptr) {
    uint progress = made_progress() - old_progress;
    if (progress != 0) {
      stringStream ss; // Print as a block without tty lock.
      ss.cr();
      ss.print_cr("Ideal optimization did not make progress but had side effects.");
      ss.print_cr("  %u transforms made progress", progress);
      n->dump_bfs(1, nullptr, "", &ss);
      tty->print_cr("%s", ss.as_string());
      assert(false, "Unexpected side effects from applying Ideal optimization on %s", n->Name());
    }

    if (old_hash != n->hash()) {
      stringStream ss; // Print as a block without tty lock.
      ss.cr();
      ss.print_cr("Ideal optimization did not make progress but node hash changed.");
      ss.print_cr("  old_hash = %d, hash = %d", old_hash, n->hash());
      n->dump_bfs(1, nullptr, "", &ss);
      tty->print_cr("%s", ss.as_string());
      assert(false, "Unexpected hash change from applying Ideal optimization on %s", n->Name());
    }

    // Some nodes try to push itself back to the worklist if can_reshape is
    // false
    if (!can_reshape && _worklist.size() > 0 && _worklist.pop() != n) {
      stringStream ss;
      ss.cr();
      ss.print_cr("Previously optimized:");
      n->dump_bfs(1, nullptr, "", &ss);
      tty->print_cr("%s", ss.as_string());
      assert(false, "should only push itself on worklist");
    }
    verify_empty_worklist(n);

    // Everything is good.
    hash_find_insert(n);
    return;
  }

  // We just saw a new Idealization which was not done during IGVN.
  stringStream ss; // Print as a block without tty lock.
  ss.cr();
  ss.print_cr("Missed Ideal optimization (can_reshape=%s):", can_reshape ? "true": "false");
  if (i == n) {
    ss.print_cr("The node was reshaped by Ideal.");
  } else {
    ss.print_cr("The node was replaced by Ideal.");
    ss.print_cr("Old node:");
    n->dump_bfs(1, nullptr, "", &ss);
  }
  ss.print_cr("The result after Ideal:");
  i->dump_bfs(1, nullptr, "", &ss);
  tty->print_cr("%s", ss.as_string());

  assert(false, "Missed Ideal optimization opportunity in PhaseIterGVN for %s", n->Name());
}

// Check that all Identity optimizations that could be done were done.
// Asserts if it found missed optimization opportunities, and
//         returns normally otherwise (no missed optimization, or skipped verification).
void PhaseIterGVN::verify_Identity_for(Node* n) {
  // First, we check a list of exceptions, where we skip verification,
  // because there are known cases where Ideal can optimize after IGVN.
  // Some may be expected and cannot be fixed, and others should be fixed.
  switch (n->Opcode()) {
    // SafePointNode::Identity can remove SafePoints, but wants to wait until
    // after loopopts:
    //   // Transforming long counted loops requires a safepoint node. Do not
    //   // eliminate a safepoint until loop opts are over.
    //   if (in(0)->is_Proj() && !phase->C->major_progress()) {
    //
    // I think the check for major_progress does delay it until after loopopts
    // but it does not ensure that the node is on the IGVN worklist after
    // loopopts. I think we should try to instead check for
    // phase->C->post_loop_opts_phase() and call record_for_post_loop_opts_igvn.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=1000 -Xcomp --version
    case Op_SafePoint:
      return;

    // MergeMemNode::Identity replaces the MergeMem with its base_memory if it
    // does not record any other memory splits.
    //
    // I did not deeply investigate, but it looks like MergeMemNode::Identity
    // never got called during IGVN for this node, investigate why.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=1000 -Xcomp --version
    case Op_MergeMem:
      return;

    // ConstraintCastNode::Identity finds casts that are the same, except that
    // the control is "higher up", i.e. dominates. The call goes via
    // ConstraintCastNode::dominating_cast to PhaseGVN::is_dominator_helper,
    // which traverses up to 100 idom steps. If anything gets optimized somewhere
    // away from the cast, but within 100 idom steps, the cast may not be
    // put on the IGVN worklist any more.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=1000 -Xcomp --version
    case Op_CastPP:
    case Op_CastII:
    case Op_CastLL:
      return;

    // Same issue for CheckCastPP, uses ConstraintCastNode::Identity and
    // checks dominator, which may be changed, but too far up for notification
    // to work.
    //
    // Found with:
    //   compiler/c2/irTests/TestSkeletonPredicates.java
    //   -XX:VerifyIterativeGVN=1110
    case Op_CheckCastPP:
      return;

    // PhiNode::Identity checks for patterns like:
    //   r = (x != con) ? x : con;
    // that can be constant folded to "x".
    //
    // Call goes through PhiNode::is_cmove_id and CMoveNode::is_cmove_id.
    // I suspect there was some earlier change to one of the inputs, but
    // not all relevant outputs were put on the IGVN worklist.
    //
    // Found with:
    //   test/hotspot/jtreg/gc/stress/gcbasher/TestGCBasherWithG1.java
    //   -XX:VerifyIterativeGVN=1110
    case Op_Phi:
      return;
  }

  if (n->is_Load()) {
    // LoadNode::Identity tries to look for an earlier store value via
    // can_see_stored_value. I found an example where this led to
    // an Allocation, where we could assume the value was still zero.
    // So the LoadN can be replaced with a zerocon.
    //
    // Investigate why this was not already done during IGVN.
    // A similar issue happens with Ideal.
    //
    // Found with:
    //   java -XX:VerifyIterativeGVN=1000 -Xcomp --version
    return;
  }

  if (n->is_Store()) {
    // StoreNode::Identity
    // Not investigated, but found missing optimization for StoreI.
    // Looks like a StoreI is replaced with an InitializeNode.
    //
    // Found with:
    //   applications/ctw/modules/java_base_2.java
    //   -ea -esa -XX:CompileThreshold=100 -XX:+UnlockExperimentalVMOptions -server -XX:-TieredCompilation -Djava.awt.headless=true -XX:+IgnoreUnrecognizedVMOptions -XX:VerifyIterativeGVN=1110
    return;
  }

  Node* i = apply_identity(n);
  // If we cannot find any other Identity, we are happy.
  if (i == n) {
    verify_empty_worklist(n);
    return;
  }

  // The verification just found a new Identity that was not found during IGVN.
  stringStream ss; // Print as a block without tty lock.
  ss.cr();
  ss.print_cr("Missed Identity optimization:");
  ss.print_cr("Old node:");
  n->dump_bfs(1, nullptr, "", &ss);
  ss.print_cr("New node:");
  i->dump_bfs(1, nullptr, "", &ss);
  tty->print_cr("%s", ss.as_string());

  assert(false, "Missed Identity optimization opportunity in PhaseIterGVN for %s", n->Name());
}

// Some other verifications that are not specific to a particular transformation.
void PhaseIterGVN::verify_node_invariants_for(const Node* n) {
  if (n->is_AddP()) {
    if (!n->as_AddP()->address_input_has_same_base()) {
      stringStream ss; // Print as a block without tty lock.
      ss.cr();
      ss.print_cr("Base pointers must match for AddP chain:");
      n->dump_bfs(2, nullptr, "", &ss);
      tty->print_cr("%s", ss.as_string());

      assert(false, "Broken node invariant for %s", n->Name());
    }
  }
}
#endif

/**
 * Register a new node with the optimizer.  Update the types array, the def-use
 * info.  Put on worklist.
 */
Node* PhaseIterGVN::register_new_node_with_optimizer(Node* n, Node* orig) {
  set_type_bottom(n);
  _worklist.push(n);
  if (orig != nullptr)  C->copy_node_notes_to(n, orig);
  return n;
}

Node* PhaseIterGVN::find_node_or_register_new_node_with_optimizer(Node* n) {
  Node* existing = hash_find_insert(n);
  if (existing != nullptr) {
    n->destruct(this);
    return existing;
  }
  return register_new_node_with_optimizer(n);
}

//------------------------------transform--------------------------------------
// Non-recursive: idealize Node 'n' with respect to its inputs and its value
Node *PhaseIterGVN::transform( Node *n ) {
  // If brand new node, make space in type array, and give it a type.
  ensure_type_or_null(n);
  if (type_or_null(n) == nullptr) {
    set_type_bottom(n);
  }

  if (_delay_transform) {
    // Add the node to the worklist but don't optimize for now
    _worklist.push(n);
    return n;
  }

  return transform_old(n);
}

DeadPathNode* PhaseIterGVN::dead_path() {
  DeadPathNode* dead_path_node = C->dead_path();
  if (!dead_path_node->is_active()) {
    dead_path_node->activate(this);
  }
  assert(C->root()->find_edge(dead_path_node) > 0, "should be reachable from root");
  return dead_path_node;
}


// If dead_node is a data node, all CFG nodes reachable from dead_node are dead cfg paths. This method follows uses from
// dead_node until it encounters a cfg node or a phi and eagerly kills these dead cfg paths. This is needed because, in
// some corner cases, a data node dies but some data paths that use it (and are unreachable at runtime) are not proven
// dead by igvn, possibly leading to incorrect IR graphs.
// Also see comment at DeadPathNode declaration.
void PhaseIterGVN::make_dependent_paths_dead_if_top(Node* dead_node, const Type* t) {
  if (t != Type::TOP) {
    return;
  }
  if (!KillPathsReachableByDeadDataNode) {
    return;
  }
  // dead_node is going dead, follow uses
  ResourceMark rm;
  Unique_Node_List<Node> wq;
  wq.push(dead_node);
  for (uint i = 0; i < wq.size(); i++) {
    Node* n = wq.at(i);
    if ((n != dead_node && n->is_Phi()) || n->is_CFG()) {
      continue;
    }
    for (DUIterator_Fast kmax, k = n->fast_outs(kmax); k < kmax; k++) {
      Node* u = n->fast_out(k);
      wq.push(u);
    }
  }
  for (uint i = 0; i < wq.size(); i++) {
    Node* n = wq.at(i);
    if (n->is_Phi()) {
      Node* region = n->in(0);
      // Find out through which of the Phi's input, we reached that Phi and mark the corresponding CFG path dead
      for (uint j = 1; j < n->req(); j++) {
        Node* in = n->in(j);
        // We don't follow uses beyond Phis so if 'in' is a Phi (unless it's dead_node), we couldn't reach this Phi through it
        if (in == dead_node || (in != nullptr && !in->is_Phi() && wq.member(in))) {
          if (!region->is_top() && region->in(j) != nullptr && !region->in(j)->is_top()) {
            // We reached this CFG path through data nodes, record it in dead path to later insert a Halt node, if it
            // doesn't die in the meantime
            dead_path()->add_req(region->in(j));
            _worklist.push(dead_path());
            replace_input_of(region, j, C->top());
          }
          replace_input_of(n, j, C->top());
          if (in->outcnt() == 0) {
            remove_dead_node(in, NodeOrigin::Graph);
          }
        }
      }
      continue;
    }
    if (n == dead_node) {
      continue;
    }
    // We don't want to follow CFG nodes but is_CFG() can return false for a cfg projection if its input is top. So
    // there's no foolproof way of telling if dead_node is a cfg or not and as a consequence we can reach a Region.
    if (n->is_Region()) {
      // Find out through which of the Region's input, we reached that Region and mark it dead
      for (uint j = 1; j < n->req(); j++) {
        Node* in = n->in(j);
        // We don't follow uses beyond Regions so if 'in' is a Region, we couldn't reach this Region through it
        if (in != nullptr && !in->is_Region() && wq.member(in)) {
          replace_input_of(n, j, C->top());
          in->remove_dead_region(this, true);
        }
      }
      continue;
    }
    // If we reached this CFG node through a data input...
    if (n->is_CFG()) {
      Node* control_input = n->in(0);
      if (control_input != nullptr && !control_input->is_top()) {
        // If the dead node is the safepoint of an outer strip mined loop, it causes the outer strip mined loop's
        // backedge to be removed while the inner loop remains marked as strip mined. The safepoint captures the state
        // at the end of a single java loop from which the inner and outer loops were created. If the safepoint is dead,
        // the tail of the java loop is unreachable and so are the tails of both the inner and outer loops: it's safe to
        // remove the backedge of the inner loop as well.
        // Do this before the control input of the safepoint is made top so it's feasible to find the inner loop and
        // verify that the safepoint indeed belongs to the outer strip mined loop for that inner loop.
        if (n->is_SafePoint()) {
          if (n->in(0) != nullptr && n->in(0)->in(0) != nullptr && n->in(0)->in(0)->is_CountedLoopEnd()) {
            CountedLoopEndNode* cle = n->in(0)->in(0)->as_CountedLoopEnd();
            CountedLoopNode* cl = cle->loopnode();
            if (cl != nullptr && cl->is_strip_mined()) {
              SafePointNode* sfpt = cl->outer_safepoint();
              if (sfpt == n) {
                replace_input_of(cle, 1, intcon(0));
              }
            }
          }
        }
        // record it in dead path to later insert a Halt node, if it doesn't die in the meantime
        dead_path()->add_req(control_input);
        _worklist.push(dead_path());
        replace_input_of(n, 0, C->top());
      }
      n->remove_dead_region(this, true);
      continue;
    }
    if (n->outcnt() == 0) {
      remove_dead_node(n, NodeOrigin::Graph);
    }
  }
  // make sure all visited nodes are indeed dead
  for (uint i = 0; i < wq.size(); i++) {
    Node* n = wq.at(i);
    if (n->outcnt() == 0 || n->is_Phi() || n->is_CFG()) {
      continue;
    }
#ifdef ASSERT
    for (DUIterator_Fast jmax, j = n->fast_outs(jmax); j < jmax; j++) {
      Node* u = n->fast_out(j);
      assert(wq.member(u) || u->Opcode() == Op_DeadPath, "");
    }
#endif
    replace_in_uses(n, C->top());
    remove_dead_node(n, NodeOrigin::Graph);
  }
}

Node *PhaseIterGVN::transform_old(Node* n) {
  NOT_PRODUCT(set_transforms());
  // Remove 'n' from hash table in case it gets modified
  _table.hash_delete(n);
#ifdef ASSERT
  if (is_verify_def_use()) {
    assert(!_table.find_index(n->_idx), "found duplicate entry in table");
  }
#endif

  // Allow Bool -> Cmp idealisation in late inlining intrinsics that return a bool
  if (n->is_Cmp()) {
    add_users_to_worklist(n);
  }

  // Apply the Ideal call in a loop until it no longer applies
  Node* k = n;
  DEBUG_ONLY(dead_loop_check(k);)
  DEBUG_ONLY(bool is_new = (k->outcnt() == 0);)
  C->remove_modified_node(k);
  DEBUG_ONLY(uint hash_before = is_verify_IGVN_method_return() ? k->hash() : 0;)
  Node* i = k->Ideal(this, /*can_reshape=*/true);
  assert(i != k || is_new || i->outcnt() > 0, "don't return dead nodes");
  assert(!is_verify_IGVN_method_return() || k->outcnt() == 0 ||
         i != nullptr || hash_before == k->hash(), "hash changed after Ideal returned nullptr for %s", k->Name());
  NOT_PRODUCT(verify_step(k);)
  DEBUG_ONLY(uint loop_count = 1;)
  if (i != nullptr) {
    set_progress();
  }
  while (i != nullptr) {
#ifdef ASSERT
    if (loop_count >= K + C->live_nodes()) {
      dump_infinite_loop_info(i, "PhaseIterGVN::transform_old");
    }
#endif
    assert((i->_idx >= k->_idx) || i->is_top(), "Idealize should return new nodes, use Identity to return old nodes");
    // Made a change; put users of original Node on worklist
    add_users_to_worklist(k);
    // Replacing root of transform tree?
    if (k != i) {
      // Make users of old Node now use new.
      subsume_node(k, i);
      k = i;
    }
    DEBUG_ONLY(dead_loop_check(k);)
    // Try idealizing again
    DEBUG_ONLY(is_new = (k->outcnt() == 0);)
    C->remove_modified_node(k);
    DEBUG_ONLY(uint hash_before = is_verify_IGVN_method_return() ? k->hash() : 0;)
    i = k->Ideal(this, /*can_reshape=*/true);
    assert(i != k || is_new || (i->outcnt() > 0), "don't return dead nodes");
    assert(!is_verify_IGVN_method_return() || k->outcnt() == 0 ||
           i != nullptr || hash_before == k->hash(), "hash changed after Ideal returned nullptr for %s", k->Name());
    NOT_PRODUCT(verify_step(k);)
    DEBUG_ONLY(loop_count++;)
  }

  // If brand new node, make space in type array.
  ensure_type_or_null(k);

  // See what kind of values 'k' takes on at runtime
  const Type* t = k->Value(this);
  assert(t != nullptr, "value sanity");

  // Since I just called 'Value' to compute the set of run-time values
  // for this Node, and 'Value' is non-local (and therefore expensive) I'll
  // cache Value.  Later requests for the local phase->type of this Node can
  // use the cached Value instead of suffering with 'bottom_type'.
  if (type_or_null(k) != t) {
    NOT_PRODUCT(inc_new_values();)
    set_progress();
    set_type_and_raise_bottom_type(k, t);
    // Move users of node to worklist
    add_users_to_worklist(k);
  }
  // If 'k' computes a constant, replace it with a constant
  if (t->singleton() && !k->is_Con()) {
    make_dependent_paths_dead_if_top(k, t);
    set_progress();
    Node* con = makecon(t);     // Make a constant
    add_users_to_worklist(k);
    subsume_node(k, con);       // Everybody using k now uses con
    return con;
  }

  // Now check for Identities
  i = apply_identity(k);      // Look for a nearby replacement
  if (i != k) {                // Found? Return replacement!
    set_progress();
    add_users_to_worklist(k);
    subsume_node(k, i);       // Everybody using k now uses i
    return i;
  }

  // Global Value Numbering
  i = hash_find_insert(k);      // Check for pre-existing node
  if (i && (i != k)) {
    // Return the pre-existing node if it isn't dead
    set_progress();
    add_users_to_worklist(k);
    subsume_node(k, i);       // Everybody using k now uses i
    return i;
  }

  // Return Idealized original
  return k;
}

//---------------------------------saturate------------------------------------
const Type* PhaseIterGVN::saturate(const Type* new_type, const Type* old_type,
                                   const Type* limit_type) const {
  return new_type->narrow(old_type);
}

//------------------------------remove_globally_dead_node----------------------
// Kill a globally dead Node.  All uses are also globally dead and are
// aggressively trimmed.
void PhaseIterGVN::remove_globally_dead_node(Node* dead, NodeOrigin origin) {
  enum DeleteProgress {
    PROCESS_INPUTS,
    PROCESS_OUTPUTS
  };
  ResourceMark rm;
  Node_Stack<Node> stack(32);
  stack.push(dead, PROCESS_INPUTS);

  while (stack.is_nonempty()) {
    dead = stack.node();
    if (dead->Opcode() == Op_SafePoint) {
      dead->as_SafePoint()->disconnect_from_root(this);
    }
    uint progress_state = stack.index();
    assert(dead != C->root(), "killing root, eh?");
    assert(!dead->is_top(), "add check for top when pushing");
    if (progress_state == PROCESS_INPUTS) {
      // After following inputs, continue to outputs
      stack.set_index(PROCESS_OUTPUTS);
      if (!dead->is_Con()) { // Don't kill cons but uses
        if (origin != NodeOrigin::Speculative) {
          set_progress();
        }
        bool recurse = false;
        // Remove from hash table
        _table.hash_delete(dead);
        // Smash all inputs to 'dead', isolating him completely
        for (uint i = 0; i < dead->req(); i++) {
          Node* in = dead->in(i);
          if (in == nullptr) {
            continue;
          }
          int nrep = dead->replace_edge(in, nullptr, this); // Kill edges
          assert((nrep > 0), "sanity");
          if (in == C->top()) {
            continue;
          }
          if (in->outcnt() == 0) {
            // Made input go dead?
            stack.push(in, PROCESS_INPUTS); // Recursively remove
            recurse = true;
          } else if (in->outcnt() == 1 && in->has_special_unique_user()) {
            add_users_to_worklist(in);
          } else if (in->outcnt() <= 2 && dead->is_Phi()) {
            if (in->Opcode() == Op_Region) {
              _worklist.push(in);
            } else if (in->is_Store()) {
              DUIterator_Fast imax, i = in->fast_outs(imax);
              _worklist.push(in->fast_out(i));
              i++;
              if (in->outcnt() == 2) {
                _worklist.push(in->fast_out(i));
                i++;
              }
              assert(!(i < imax), "sanity");
            }
          } else if (in->should_process_when_disconnect_output(dead)) {
            _worklist.push(in);
          }
          if (ReduceFieldZeroing && dead->is_Load() && i == MemNode::Memory &&
              in->is_Proj() && Node::is<InitializeNode>(in->in(0))) {
            // A Load that directly follows an InitializeNode is
            // going away. The Stores that follow are candidates
            // again to be captured by the InitializeNode.
            add_users_to_worklist_if(_worklist, in, [](Node* n) { return n->is_Store(); });
          }
        } // for (uint i = 0; i < dead->req(); i++)
        if (recurse) {
          continue;
        }
      } // if (!dead->is_Con())
    } // if (progress_state == PROCESS_INPUTS)

    // Aggressively kill globally dead uses
    // (Rather than pushing all the outs at once, we push one at a time,
    // plus the parent to resume later, because of the indefinite number
    // of edge deletions per loop trip.)
    if (dead->outcnt() > 0) {
      // Recursively remove output edges
      stack.push(dead->raw_out(0), PROCESS_INPUTS);
    } else {
      // Finished disconnecting all input and output edges.
      stack.pop();
      // Remove dead node from iterative worklist
      _worklist.remove(dead);
      C->remove_useless_node(dead);
    }
  } // while (stack.is_nonempty())
}

//------------------------------subsume_node-----------------------------------
// Remove users from node 'old' and add them to node 'nn'.
void PhaseIterGVN::subsume_node( Node *old, Node *nn ) {
  if (old->Opcode() == Op_SafePoint) {
    old->as_SafePoint()->disconnect_from_root(this);
  }
  assert( old != hash_find(old), "should already been removed" );
  assert( old != C->top(), "cannot subsume top node");
  // Copy debug or profile information to the new version:
  C->copy_node_notes_to(nn, old);
  // Move users of node 'old' to node 'nn'
  for (DUIterator_Last imin, i = old->last_outs(imin); i >= imin; ) {
    Node* use = old->last_out(i);  // for each use...
    // use might need re-hashing (but it won't if it's a new node)
    rehash_node_delayed(use);
    // Update use-def info as well
    // We remove all occurrences of old within use->in,
    // so as to avoid rehashing any node more than once.
    // The hash table probe swamps any outer loop overhead.
    uint num_edges = 0;
    for (uint jmax = use->len(), j = 0; j < jmax; j++) {
      if (use->in(j) == old) {
        use->set_req(j, nn);
        ++num_edges;
      }
    }
    i -= num_edges;    // we deleted 1 or more copies of this edge
  }

  // Search for instance field data PhiNodes in the same region pointing to the old
  // memory PhiNode and update their instance memory ids to point to the new node.
  if (old->is_Phi() && old->as_Phi()->type()->has_memory() && old->in(0) != nullptr) {
    Node* region = old->in(0);
    for (DUIterator_Fast imax, i = region->fast_outs(imax); i < imax; i++) {
      PhiNode* phi = region->fast_out(i)->isa_Phi();
      if (phi != nullptr && phi->inst_mem_id() == (int)old->_idx) {
        phi->set_inst_mem_id((int)nn->_idx);
      }
    }
  }

  // Smash all inputs to 'old', isolating him completely
  Node *temp = new Node(1);
  temp->init_req(0,nn);     // Add a use to nn to prevent him from dying
  remove_dead_node(old, NodeOrigin::Graph);
  temp->del_req(0);         // Yank bogus edge
  if (nn != nullptr && nn->outcnt() == 0) {
    _worklist.push(nn);
  }
#ifndef PRODUCT
  if (is_verify_def_use()) {
    for ( int i = 0; i < _verify_window_size; i++ ) {
      if ( _verify_window[i] == old )
        _verify_window[i] = nn;
    }
  }
#endif
  temp->destruct(this);     // reuse the _idx of this little guy
}

// Replaces n with m in all uses, including self-loops.
void PhaseIterGVN::replace_in_uses(Node* n, Node* m) {
  assert(n != nullptr, "sanity");
  add_users_to_worklist(n);
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    Node* u = n->fast_out(i);
    rehash_node_delayed(u);
    int nb = u->replace_edge(n, m);
    --i, imax -= nb;
  }
  assert(n->outcnt() == 0, "all uses must be deleted");
}

//------------------------------add_users_to_worklist--------------------------
void PhaseIterGVN::add_users_to_worklist0(Node* n, Unique_Node_List<Node>& worklist) {
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    worklist.push(n->fast_out(i));  // Push on worklist
  }
}

// Return counted loop Phi if as a counted loop exit condition, cmp
// compares the induction variable with n
static PhiNode* countedloop_phi_from_cmp(CmpNode* cmp, Node* n) {
  for (DUIterator_Fast imax, i = cmp->fast_outs(imax); i < imax; i++) {
    Node* bol = cmp->fast_out(i);
    for (DUIterator_Fast i2max, i2 = bol->fast_outs(i2max); i2 < i2max; i2++) {
      Node* iff = bol->fast_out(i2);
      if (iff->is_BaseCountedLoopEnd()) {
        BaseCountedLoopEndNode* cle = iff->as_BaseCountedLoopEnd();
        if (cle->limit() == n) {
          PhiNode* phi = cle->phi();
          if (phi != nullptr) {
            return phi;
          }
        }
      }
    }
  }
  return nullptr;
}

void PhaseIterGVN::add_users_to_worklist(Node* n) const {
  add_users_to_worklist(n, _worklist);
}

void PhaseIterGVN::add_users_to_worklist(Node* n, Unique_Node_List<Node>& worklist) {
  add_users_to_worklist0(n, worklist);

  // Move users of node to worklist
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    Node* use = n->fast_out(i); // Get use
    add_users_of_use_to_worklist(n, use, worklist);
  }
}

void PhaseIterGVN::add_users_of_use_to_worklist(Node* n, Node* use, Unique_Node_List<Node>& worklist) {
  if(use->is_Multi() ||      // Multi-definer?  Push projs on worklist
      use->is_Store() )       // Enable store/load same address
    add_users_to_worklist0(use, worklist);

  // If we changed the receiver type to a call, we need to revisit
  // the Catch following the call.  It's looking for a non-null
  // receiver to know when to enable the regular fall-through path
  // in addition to the NullPtrException path.
  if (use->is_CallDynamicJava() && n == use->in(TypeFunc::Parms)) {
    Node* p = use->as_CallDynamicJava()->proj_out_or_null(TypeFunc::Control);
    if (p != nullptr) {
      add_users_to_worklist0(p, worklist);
    }
  }

  // AndLNode::Ideal folds GraphKit::mark_word_test patterns. Give it a chance to run.
  if (n->is_Load() && use->is_Phi()) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* u = use->fast_out(i);
      if (u->Opcode() == Op_AndL) {
        worklist.push(u);
      }
    }
  }

  const int use_op = use->Opcode();
  if (use->is_Cmp()) {       // Enable CMP/BOOL optimization
    add_users_to_worklist0(use, worklist); // Put Bool on worklist
    for (DUIterator_Fast jmax, j = use->fast_outs(jmax); j < jmax; j++) {
      Node* bol = use->fast_out(j);
      if (!bol->is_Bool()) {
        continue;
      }
      for (DUIterator_Fast kmax, k = bol->fast_outs(kmax); k < kmax; k++) {
        Node* bol_use = bol->fast_out(k);
        if (bol_use->is_CMove()) {
          // CMoveNode::Identity folds "(x == y) ? y : x" by comparing the inputs
          // of the Cmp with those of the CMove.
          worklist.push(bol_use);
        } else if (bol_use->is_If() && bol_use->outcnt() == 2) {
          // Look for the 'is_x2logic' pattern: "x ? : 0 : 1" and put the
          // phi merging either 0 or 1 onto the worklist
          Node* ifproj0 = bol_use->raw_out(0);
          Node* ifproj1 = bol_use->raw_out(1);
          if (ifproj0->is_IfProj() && ifproj1->is_IfProj() &&
              ifproj0->outcnt() > 0 && ifproj1->outcnt() > 0) {
            Node* region0 = ifproj0->raw_out(0);
            Node* region1 = ifproj1->raw_out(0);
            if (region0 == region1 && region0->is_Region()) {
              add_users_to_worklist0(region0, worklist);
            }
          }
        }
      }
    }
    if (use_op == Op_CmpI || use_op == Op_CmpL) {
      Node* phi = countedloop_phi_from_cmp(use->as_Cmp(), n);
      if (phi != nullptr) {
        // Input to the cmp of a loop exit check has changed, thus
        // the loop limit may have changed, which can then change the
        // range values of the trip-count Phi.
        worklist.push(phi);
      }
    }
    if (use_op == Op_CmpI) {
      Node* cmp = use;
      Node* in1 = cmp->in(1);
      Node* in2 = cmp->in(2);
      // Notify CmpI / If pattern from CastIINode::Value (left pattern).
      // Must also notify if in1 is modified and possibly turns into X (right pattern).
      //
      // in1  in2                   in1  in2
      //  |    |                     |    |
      //  +--- | --+                 |    |
      //  |    |   |                 |    |
      // CmpINode  |                CmpINode
      //    |      |                   |
      // BoolNode  |                BoolNode
      //    |      |        OR         |
      //  IfNode   |                 IfNode
      //    |      |                   |
      //  IfProj   |                 IfProj   X
      //    |      |                   |      |
      //   CastIINode                 CastIINode
      //
      if (in1 != in2) { // if they are equal, the CmpI can fold them away
        if (in1 == n) {
          // in1 modified -> could turn into X -> do traversal based on right pattern.
          for (DUIterator_Fast i2max, i2 = cmp->fast_outs(i2max); i2 < i2max; i2++) {
            Node* bol = cmp->fast_out(i2); // For each Bool
            if (bol->is_Bool()) {
              for (DUIterator_Fast i3max, i3 = bol->fast_outs(i3max); i3 < i3max; i3++) {
                Node* iff = bol->fast_out(i3); // For each If
                if (iff->is_If()) {
                  for (DUIterator_Fast i4max, i4 = iff->fast_outs(i4max); i4 < i4max; i4++) {
                    Node* if_proj = iff->fast_out(i4); // For each IfProj
                    assert(if_proj->is_IfProj(), "If only has IfTrue and IfFalse as outputs");
                    for (DUIterator_Fast i5max, i5 = if_proj->fast_outs(i5max); i5 < i5max; i5++) {
                      Node* castii = if_proj->fast_out(i5); // For each CastII
                      if (castii->is_CastII() &&
                          castii->as_CastII()->carry_dependency()) {
                        worklist.push(castii);
                      }
                    }
                  }
                }
              }
            }
          }
        } else {
          // Only in2 modified -> can assume X == in2 (left pattern).
          assert(n == in2, "only in2 modified");
          // Find all CastII with input in1.
          for (DUIterator_Fast jmax, j = in1->fast_outs(jmax); j < jmax; j++) {
            Node* castii = in1->fast_out(j);
            if (castii->is_CastII() && castii->as_CastII()->carry_dependency()) {
              // Find If.
              if (castii->in(0) != nullptr && Node::is<IfNode>(castii->in(0)->in(0))) {
                Node* ifnode = castii->in(0)->in(0);
                // Check that if connects to the cmp
                if (Node::is<BoolNode>(ifnode->in(1)) && ifnode->in(1)->in(1) == cmp) {
                  worklist.push(castii);
                }
              }
            }
          }
        }
      }
    }
  }

  // Value type nodes can have other value types as users. If an input gets
  // updated, make sure that value type users get a chance for optimization.
  if (use->is_ValueType() || use->is_DecodeN()) {
    auto push_the_uses_to_worklist = [&](Node* n){
      if (n->is_ValueType()) {
        worklist.push(n);
      }
    };
    auto is_boundary = [](Node* n){ return !n->is_ValueType(); };
    use->visit_uses(push_the_uses_to_worklist, is_boundary, true);
  }
  // If changed Cast input, notify down for nodes that do "uncast".
  // Patterns:
  // ConstraintCast+ -> Sub
  // ConstraintCast+ -> Phi
  // ConstraintCast+ -> Xor
  // ConstraintCast+ -> VectorUnbox
  if (use->is_ConstraintCast()) {
    auto push_the_uses_to_worklist = [&](Node* n){
      if (n->is_Phi() || n->is_Sub() || n->Opcode() == Op_XorI ||
          n->Opcode() == Op_XorL || n->Opcode() == Op_VectorUnbox) {
        worklist.push(n);
      }
    };
    auto is_boundary = [](Node* n){ return !n->is_ConstraintCast(); };
    use->visit_uses(push_the_uses_to_worklist, is_boundary);
  }
  // If changed LShift inputs, check RShift/URShift users for
  // "(X << C) >> C" sign-ext and "(X << C) >>> C" zero-ext optimizations.
  if (use_op == Op_LShiftI || use_op == Op_LShiftL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_RShiftI || u->Opcode() == Op_RShiftL ||
             u->Opcode() == Op_URShiftI || u->Opcode() == Op_URShiftL;
    });
  }
  // If changed LShift inputs, check And users for shift and mask (And) operation
  if (use_op == Op_LShiftI || use_op == Op_LShiftL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_AndI || u->Opcode() == Op_AndL;
    });
  }
  // OrI/LNode::Ideal and AddNode::IdealIL convert shift/or and shift/add
  // patterns into rotates, which needs to trigger when x and y common.
  // e.g. (x << 14) | (y >>> 18), (x >>> 16) + (y << 16)
  if (use_op == Op_LShiftI || use_op == Op_URShiftI) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_OrI || u->Opcode() == Op_AddI;
    });
  } else if (use_op == Op_LShiftL || use_op == Op_URShiftL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_OrL || u->Opcode() == Op_AddL;
    });
  }
  // rotate_shift also matches a variable shift count of the form
  // ({0|32|64} - s), so a changed SubI input can enable a rotate two hops up.
  // pattern: n -> use=SubI -> shift (count input) -> or
  if (use_op == Op_SubI) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* shift = use->fast_out(i);
      const int shift_op = shift->Opcode();
      if ((shift_op == Op_LShiftI || shift_op == Op_URShiftI ||
           shift_op == Op_LShiftL || shift_op == Op_URShiftL) && shift->in(2) == use) {
        add_users_to_worklist_if(worklist, shift, [](Node* u) {
          return u->Opcode() == Op_OrI || u->Opcode() == Op_OrL;
        });
      }
    }
  }
  // If changed LShift inputs, check CompressBits and ExpandBits users for
  // compress(x, 1 << n), compress(x, -1 << n),
  // expand(x, 1 << n), expand(x, -1 << n) optimizations.
  if (use_op == Op_LShiftI || use_op == Op_LShiftL) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return (u->Opcode() == Op_CompressBits || u->Opcode() == Op_ExpandBits) &&
             u->in(2) == use;
    });
  }
  // AddNode::Ideal_collapse_variable_times_con optimizes 3-hop pattern:
  // e.g. ((x << c1) + (x << c2)) + x -> c * x
  // pattern: n -> use=shift -> add1 -> add2
  if (use_op == Op_LShiftI || use_op == Op_LShiftL) {
    const int add_op = (use_op == Op_LShiftI) ? Op_AddI : Op_AddL;
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* add1 = use->fast_out(i);
      if (add1->Opcode() == add_op) {
        add_users_to_worklist_if(worklist, add1, [&](Node* add2) {
          return add2->Opcode() == add_op;
        });
      }
    }
  }
  // If changed ExpandBits inputs, check CompressBits users for
  // compress(expand(x, m), m) optimization.
  if (use_op == Op_ExpandBits) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == Op_CompressBits && u->in(1) == use;
    });
  }
  // If changed CompressBits inputs, check ExpandBits users for
  // expand(compress(x, m), m) optimization.
  if (use_op == Op_CompressBits) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == Op_ExpandBits && u->in(1) == use;
    });
  }
  // If changed AddI/SubI inputs, check CmpU for range check optimization.
  if (use_op == Op_AddI || use_op == Op_SubI) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_CmpU;
    });
  }
  // LShiftNode::IdealIL:
  // (x + c1) << c2  ->  (x << c2) + c3
  // (c1 - x) << c2  ->  c3 - (x << c2)
  if (use_op == Op_AddI || use_op == Op_AddL ||
      use_op == Op_SubI || use_op == Op_SubL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_LShiftI || u->Opcode() == Op_LShiftL;
    });
  }
  // AddNode::Ideal reassociates constants to the outside, e.g.:
  //   (x + C) + y  ->  (x + y) + C
  //   (x | C) | y  ->  (x | y) | C
  if (use->is_Add()) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == use_op;
    });
  }
  // If changed AddI/AddL inputs, check for add users:
  // e.g. x - (y + n)      ->  x - (y + C)     ->  (x - y) + (-C)
  //      before mutation      after mutation      optimized by
  //                                               AddNode::Ideal
  if (use_op == Op_AddI || use_op == Op_AddL) {
    int sub_op = (use_op == Op_AddI) ? Op_SubI : Op_SubL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == sub_op;
    });
  }
  // If changed AddI/AddL inputs, check URShift users for
  // "((X << z) + Y) >>> z" optimization in URShift{I,L}Node::Ideal.
  if (use_op == Op_AddI || use_op == Op_AddL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_URShiftI || u->Opcode() == Op_URShiftL;
    });
  }
  // If changed AddI inputs, check for Phi users for
  // "(P < Q) ? X+Y : X" optimization in is_cond_add.
  if (use_op == Op_AddI) {
    add_users_to_worklist_if(worklist, use, [](const Node* u) -> bool {
      return u->Opcode() == Op_Phi;
    });
  }
  // If changed LShiftI/LShiftL inputs, check AddI/AddL users for their
  // URShiftI/URShiftL users for "((x << z) + y) >>> z" optimization opportunity
  // (see URShiftINode::Ideal). Handles the case where the LShift input changes.
  if (use_op == Op_LShiftI || use_op == Op_LShiftL) {
    for (DUIterator_Fast i2max, i2 = use->fast_outs(i2max); i2 < i2max; i2++) {
      Node* add = use->fast_out(i2);
      if (add->Opcode() == Op_AddI || add->Opcode() == Op_AddL) {
        add_users_to_worklist_if(worklist, add, [](Node* u) {
          return u->Opcode() == Op_URShiftI || u->Opcode() == Op_URShiftL;
        });
      }
    }
  }
  // If changed SubI inputs, check AndI users for AndI(SubI(0, x), 1) -> AndI(x, 1) opportunity.
  if (use_op == Op_SubI) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_AndI;
    });
  }
  // If changed AndI/AndL inputs, check RShift/URShift users for "(x & mask) >> shift" optimization opportunity
  // LShiftNode::IdealIL optimizes patterns like: LShift(And(RShift(x, c), Y), c)
  // Additionally, check for nested And reassociation:
  // e.g. (x & c1) & c2 -> x & (c1 & c2)
  if (use_op == Op_AndI || use_op == Op_AndL) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == Op_RShiftI || u->Opcode() == Op_RShiftL ||
             u->Opcode() == Op_URShiftI || u->Opcode() == Op_URShiftL ||
             u->Opcode() == Op_LShiftI || u->Opcode() == Op_LShiftL ||
             u->Opcode() == use_op;
    });
  }

  // MulNode::AndIL_sum_and_mask can optimize:
  // AndX(AddX(x, y), mask) -> AndX(x, mask)
  if (use_op == Op_AddI || use_op == Op_AddL) {
    const int and_op = (use_op == Op_AddI) ? Op_AndI : Op_AndL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == and_op;
    });
  }

  // Changes to the inputs of ConstraintCasts or ConvI2L may enable
  // the optimization in MulNode::AndIL_sum_and_mask because
  // AndIL_min_trailing_zeros looks through ConstraintCasts and ConvI2L
  if (use->is_ConstraintCast() || use_op == Op_ConvI2L) {
    auto is_boundary = [](Node* n){ return !n->is_ConstraintCast() && n->Opcode() != Op_ConvI2L; };
    auto push_and_to_worklist = [&worklist](Node* n){
       if (n->Opcode() == Op_AddI || n->Opcode() == Op_AddL) {
        const int and_op = (n->Opcode() == Op_AddI) ? Op_AndI : Op_AndL;
        add_users_to_worklist_if(worklist, n, [&](Node* u) {
          return u->Opcode() == and_op;
        });
      }
    };
    use->visit_uses(push_and_to_worklist, is_boundary);
  }

  // If changed AndL inputs, check ConvL2I users for
  // "ConvL2I(AndL(x, 0xFFFFFFFF))" => "ConvL2I(x)" optimization in ConvL2INode::Ideal.
  if (use_op == Op_AndL) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_ConvL2I;
    });
  }
  // Check for redundant conversion patterns:
  // ConvD2L->ConvL2D->ConvD2L
  // ConvF2I->ConvI2F->ConvF2I
  // ConvF2L->ConvL2F->ConvF2L
  // ConvI2F->ConvF2I->ConvI2F
  // Note: there may be other 3-nodes conversion chains that would require to be added here, but these
  // are the only ones that are known to trigger missed optimizations otherwise
  //
  // ConvI2LNode::Identity optimizes the following 2-hop optimization, once x is proven to be in int range:
  //   ConvI2L(ConvL2I(x)) -> x
  if (use_op == Op_ConvL2D ||
      use_op == Op_ConvI2F ||
      use_op == Op_ConvL2F ||
      use_op == Op_ConvF2I ||
      use_op == Op_ConvL2I) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return (use_op == Op_ConvL2D && u->Opcode() == Op_ConvD2L) ||
             (use_op == Op_ConvI2F && u->Opcode() == Op_ConvF2I) ||
             (use_op == Op_ConvL2F && u->Opcode() == Op_ConvF2L) ||
             (use_op == Op_ConvF2I && u->Opcode() == Op_ConvI2F) ||
             (use_op == Op_ConvL2I && u->Opcode() == Op_ConvI2L);
    });
  }
  // ConvD2F::Ideal matches ConvD2F(SqrtD(ConvF2D(x))) => SqrtF(x).
  // Notify ConvD2F users of SqrtD when any input of the SqrtD changes.
  if (use_op == Op_SqrtD) {
    add_users_to_worklist_if(worklist, use, [](Node* u) { return u->Opcode() == Op_ConvD2F; });
  }
  // ConvF2HF::Ideal matches ConvF2HF(binopF(ConvHF2F(...))) => FP16BinOp(...).
  // Notify ConvF2HF users of float binary ops when any input changes.
  if (Float16NodeFactory::is_float32_binary_oper(use_op)) {
    add_users_to_worklist_if(worklist, use, [](Node* u) { return u->Opcode() == Op_ConvF2HF; });
  }
  // If changed AddP inputs:
  // - check Stores for loop invariant, and
  // - if the changed input is the offset, check constant-offset AddP users for
  //   address expression flattening.
  if (use_op == Op_AddP) {
    bool offset_changed = n == use->in(AddPNode::Offset);
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->is_Mem() ||
             (offset_changed && u->is_AddP() && u->in(AddPNode::Offset)->is_Con());
    });
  }
  // Check for "abs(0-x)" into "abs(x)" conversion
  // Check for "(0 - x) * (0 - y)" into "x * y" conversion
  if (use->is_Sub()) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_AbsD || u->Opcode() == Op_AbsF ||
             u->Opcode() == Op_AbsL || u->Opcode() == Op_AbsI ||
             u->Opcode() == Op_MulI || u->Opcode() == Op_MulL ||
             u->Opcode() == Op_MulF || u->Opcode() == Op_MulD ||
             u->Opcode() == Op_MulHF;
    });
  }
  // Check for Max/Min(A, Max/Min(B, C)) where A == B or A == C
  // MinMaxNode::IdealI also optimizes these cases (if no overflow):
  //   MinI(AddI(x, -1), x) -> AddI(x, -1)
  if (use->is_MinMax() || use->Opcode() == Op_AddI) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->is_MinMax();
    });
  }

  // fold_subI_no_underflow_pattern parses nested no-overflow
  // addition and subtraction with constants. Thus, we need
  // notification for:
  //        u4           u3      u2           u1
  // n -> AddL -> MaxL/MinL -> AddL -> MaxL/MinL   (4-hop - dropped)
  //         n -> MaxL/MinL -> AddL -> MaxL/MinL   (3-hop)
  //                      n -> AddL -> MaxL/MinL   (2-hop)
  //
  // However, the 4-hop notification could be a bit expensive,
  // and so far no reproducer has been found. There probably
  // cannot be any: one would have to update either side of
  // the u4 AddL, without updating the type of AddL itself
  // (that would cause a 3-hop notification). But for the
  // optimization to be unlocked, the types of the inputs
  // to the AddL would have to change, which would trigger
  // a type update for AddL.
  //
  // 2-hop notification for fold_subI_no_underflow_pattern
  if (use->Opcode() == Op_AddL) {
    add_users_to_worklist_if(worklist, use, [](Node* u1) {
      return u1->Opcode() == Op_MaxL || u1->Opcode() == Op_MinL;
    });
  }
  // 3-hop notification for fold_subI_no_underflow_pattern
  if (use->Opcode() == Op_MaxL || use->Opcode() == Op_MinL) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* u2 = use->fast_out(i);
      if (u2->Opcode() == Op_AddL) {
        add_users_to_worklist_if(worklist, u2, [](Node* u1) {
          return u1->Opcode() == Op_MaxL || u1->Opcode() == Op_MinL;
        });
      }
    }
  }
  // Check for MinI/MaxI(MinI/MaxI(AddI(x, conx), other), AddI(y, cony))
  //   -> MinI/MaxI(AddI(x, MinI/MaxI(conx, cony)), other), where all
  // operations are either MinI or MaxI. This requires a 3-hop
  // notification like above.
  if (use_op == Op_AddI) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      if (Node* u2 = use->fast_out(i); Node::is<MinMaxNode>(u2)) {
        add_users_to_worklist_if(worklist, u2, [](Node* u1) {
          return u1->is_MinMax();
        });
      }
    }
  }

  // Check for A | (B | C) and (B | C) | A where A == B or A == C.
  if (use_op == Op_OrI || use_op == Op_OrL) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) { return u->Opcode() == use->Opcode(); });
  }
  // MulNode::Ideal idealizes (x | c1) & c2 -> (x & c2) | (c1 & c2)
  if (use_op == Op_OrI || use_op == Op_OrL) {
    const int and_op = use_op == Op_OrI ? Op_AndI : Op_AndL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) { return u->Opcode() == and_op; });
  }
  auto enqueue_init_mem_projs = [&](ProjNode* proj) {
    add_users_to_worklist0(proj, worklist);
  };
  // If changed initialization activity, check dependent Stores
  if (use_op == Op_Allocate || use_op == Op_AllocateArray) {
    InitializeNode* init = use->as_Allocate()->initialization();
    if (init != nullptr) {
      init->for_each_proj(enqueue_init_mem_projs, TypeFunc::Memory);
    }
  }
  // If the ValidLengthTest input changes then the fallthrough path out of the AllocateArray may have become dead.
  // CatchNode::Value() is responsible for killing that path. The CatchNode has to be explicitly enqueued for igvn
  // to guarantee the change is not missed.
  if (use_op == Op_AllocateArray && n == use->in(AllocateNode::ValidLengthTest)) {
    Node* p = use->as_AllocateArray()->proj_out_or_null(TypeFunc::Control);
    if (p != nullptr) {
      add_users_to_worklist0(p, worklist);
    }
  }

  if (use_op == Op_Initialize) {
    InitializeNode* init = use->as_Initialize();
    init->for_each_proj(enqueue_init_mem_projs, TypeFunc::Memory);
  }
  // Loading the java mirror from a Klass requires two loads and the type
  // of the mirror load depends on the type of 'n'. See LoadNode::Value().
  //   LoadBarrier?(LoadP(LoadP(AddP(foo:Klass, #java_mirror))))
  // Needed because of PhaseMacroExpand::expand_mh_intrinsic_return
  if (use_op == Op_CastP2X) {
    for (DUIterator_Fast i2max, i2 = use->fast_outs(i2max); i2 < i2max; i2++) {
      Node* u = use->fast_out(i2);
      if (u->Opcode() == Op_AndX) {
        worklist.push(u);
      }
      // Search for CmpL(OrL(CastP2X(..), CastP2X(..)), 0L)
      if (u->Opcode() == Op_OrL) {
        for (DUIterator_Fast i3max, i3 = u->fast_outs(i3max); i3 < i3max; i3++) {
          Node* cmp = u->fast_out(i3);
          if (cmp->Opcode() == Op_CmpL) {
            worklist.push(cmp);
          }
        }
      }
    }
  }
  if (use_op == Op_LoadP && use->bottom_type()->is_rawptr()) {
    for (DUIterator_Fast i2max, i2 = use->fast_outs(i2max); i2 < i2max; i2++) {
      Node* u = use->fast_out(i2);
      const Type* ut = u->bottom_type();
      if (u->Opcode() == Op_LoadP && ut->is_instptr()) {
        worklist.push(u);
      }
    }
  }
  // Give CallStaticJavaNode::remove_useless_allocation a chance to run
  if (use->is_Region()) {
    Node* c = use;
    do {
      c = c->unique_ctrl_out_or_null();
    } while (Node::is<RegionNode>(c));
    if (auto call = Node::isa<CallStaticJavaNode>(c); call != nullptr && call->uncommon_trap_request() != 0) {
      worklist.push(c);
    }
  }
  if (use->Opcode() == Op_OpaqueZeroTripGuard) {
    assert(use->outcnt() <= 1, "OpaqueZeroTripGuard can't be shared");
    if (use->outcnt() == 1) {
      Node* cmp = use->unique_out();
      worklist.push(cmp);
    }
  }
  // VectorMaskToLongNode::Ideal_MaskAll looks through VectorStoreMask
  // to fold constant masks.
  if (use_op == Op_VectorStoreMask) {
    add_users_to_worklist_if(worklist, use, [](Node* u) { return u->Opcode() == Op_VectorMaskToLong; });
  }

  // Walk through a VectorMaskCast chain so a change of the inner mask still
  // notifies:
  // (VectorMaskCast+ x) => x
  // (VectorStoreMask (VectorMaskCast* (VectorLoadMask x))) => (x)
  if (use_op == Op_VectorMaskCast) {
    auto push_the_uses_to_worklist = [&](Node* n) {
      if (n->Opcode() == Op_VectorStoreMask || n->Opcode() == Op_VectorMaskCast) {
        worklist.push(n);
      }
    };
    auto is_boundary = [](Node* n) { return n->Opcode() != Op_VectorMaskCast; };
    use->visit_uses(push_the_uses_to_worklist, is_boundary, true);
  }

  // Nested-operation optimizations in AndVNode::Identity and OrVNode::Identity,
  // e.g. (a & b) & a => a & b.
  if (use_op == Op_AndV || use_op == Op_OrV ||
      use_op == Op_AndVMask || use_op == Op_OrVMask) {
    add_users_to_worklist_if(worklist, use, [use_op](Node* u) {
      return u->Opcode() == use_op;
    });
  }

  // All-zeros / all-ones optimizations in AndVNode::Identity and
  // OrVNode::Identity, e.g. src & all-ones => src.
  if (use_op == Op_Replicate || use_op == Op_MaskAll) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->Opcode() == Op_AndV || u->Opcode() == Op_OrV ||
             u->Opcode() == Op_AndVMask || u->Opcode() == Op_OrVMask;
    });
  }

  // f(f(x)) => x for f = Reverse / ReverseBytes
  if (use_op == Op_ReverseV || use_op == Op_ReverseBytesV ||
      use_op == Op_ReverseBytesS || use_op == Op_ReverseBytesUS) {
    add_users_to_worklist_if(worklist, use, [use_op](Node* u) {
      return u->Opcode() == use_op;
    });
  }

  // Vector shift by zero, see ShiftVNode::Identity
  if (use_op == Op_LShiftCntV || use_op == Op_RShiftCntV) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->is_ShiftV();
    });
  }

  // VectorNode::reassociate_vector_operation matches a two-hop pattern:
  // VectorOp (Replicate INP1) (VectorOp (Replicate INP2) INP3)
  //   => VectorOp (VectorOp (Replicate INP1) (Replicate INP2)) INP3
  // The outer VectorOp only becomes idealizable once an input of the inner
  // VectorOp is a Replicate, and the change of that input notifies the inner
  // VectorOp alone.
  if (VectorNode::is_associative_and_commutative_vector_operation(use_op) &&
      !use->as_Vector()->is_predicated_vector()) {
    add_users_to_worklist_if(worklist, use, [use_op](Node* u) {
      if (u->Opcode() != use_op || u->as_Vector()->is_predicated_vector()) {
        return false;
      }
      // Reached from remove_globally_dead_node() -> replace_edge() ->
      // set_req_X() after clearing one input leaves the shared input with a
      // single user and has_special_unique_user() is true. 'u' is still being
      // disconnected, so a required input may already be null.
      return Node::is_exact<Op_Replicate>(u->in(1)) || Node::is_exact<Op_Replicate>(u->in(2));
    });
  }

  // From CastX2PNode::Ideal
  // CastX2P(AddX(x, y))
  // CastX2P(SubX(x, y))
  if (use->Opcode() == Op_AddX || use->Opcode() == Op_SubX) {
    add_users_to_worklist_if(worklist, use, [](Node* u) { return u->Opcode() == Op_CastX2P; });
  }

  /* AndNode has a special handling when one of the operands is a LShiftNode:
   * (LHS << s) & RHS
   * if RHS fits in less than s bits, the value of this expression is 0.
   * The difficulty is that there might be a conversion node (ConvI2L) between
   * the LShiftINode and the AndLNode, like so:
   * AndLNode(ConvI2L(LShiftI(LHS, s)), RHS)
   * This case is handled by And[IL]Node::Value(PhaseGVN*)
   * (see `AndIL_min_trailing_zeros`).
   *
   * But, when the shift is updated during IGVN, pushing the user (ConvI2L)
   * is not enough: there might be no update happening there. We need to
   * directly push the And[IL]Node on the worklist, jumping over ConvI2L.
   *
   * Moreover we can have ConstraintCasts in between. It may look like
   * ConstraintCast+ -> ConvI2L -> ConstraintCast+ -> And
   * and And[IL]Node::Value(PhaseGVN*) still handles that by looking through casts.
   * So we must deal with that as well.
   */
  if (use->is_ConstraintCast() || use_op == Op_ConvI2L) {
    auto is_boundary = [](Node* n){ return !n->is_ConstraintCast() && n->Opcode() != Op_ConvI2L; };
    auto push_and_to_worklist = [&worklist](Node* n){
      if (n->Opcode() == Op_AndL || n->Opcode() == Op_AndI) {
        worklist.push(n);
      }
    };
    use->visit_uses(push_and_to_worklist, is_boundary);
  }

  // If changed Sub inputs, check Add for identity.
  // e.g., (x - y) + y -> x; x + (y - x) -> y.
  // SubI/LNode::Ideal also optimize this:
  // (x - y) - x -> -y
  if (use_op == Op_SubI || use_op == Op_SubL) {
    const int add_op = (use_op == Op_SubI) ? Op_AddI : Op_AddL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == add_op || u->Opcode() == use_op;
    });
  }

  // If changed Mul inputs, check Add/Sub for common-factor reassociation.
  // e.g., (a * b) + (a * c) -> a * (b + c).
  // Additionally, check for nested Mul reassociation.
  // e.g. (x * c1) * c2 -> x * (c1 * c2)
  if (use_op == Op_MulI || use_op == Op_MulL) {
    const int add_op = (use_op == Op_MulI) ? Op_AddI : Op_AddL;
    const int sub_op = (use_op == Op_MulI) ? Op_SubI : Op_SubL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == add_op || u->Opcode() == sub_op || u->Opcode() == use_op;
    });
  }

  // MulNode::Ideal distributes constant multiplication:
  // e.g., (x + c1) * c2 -> x * c2 + (c1 * c2)
  if (use_op == Op_AddI || use_op == Op_AddL) {
    const int mul_op = (use_op == Op_AddI) ? Op_MulI : Op_MulL;
    add_users_to_worklist_if(worklist, use, [&](Node* u) { return u->Opcode() == mul_op; });
  }

  // We may have a loop-phi that is about to close the AddI recurrence,
  // and we would have to ensure AddNode::commute is called for the AddI.
  // e.g. use = Phi(x, n)      ->  use = Phi(x, u)     ->  use = Phi(x, u)
  //      u   = AddI(y, use)       u   = AddI(y, use)  ->  u   = AddI(use, y)
  //      current state,           After mutation,         After commute,
  //      before mutation          before commute          canonical loop incr
  //
  // Alternatively, we may have a region-phi, that is about to turn
  // into a loop-phi, and where the AddI recurrence is already closed,
  // and the AddI has its inputs sorted by idx. In this case, we also
  // need AddNode::commute to canonicalize the AddI, so that the phi
  // input is on the left now.
  // e.g. use = Phi(region, u) ->  use = Phi(loop, u)  ->  use = Phi(loop, u)
  //      u   = AddI(y, use)       u   = AddI(y, use)  ->  u   = AddI(use, y)
  //      current state,           loop-phi,               After commute,
  //      region-phi               before commute          canonical loop incr
  if (use->is_Phi() &&
      use->req() == 3 &&
      (n == use->in(0) ||                          // possibly: region-phi -> loop-phi
       n == use->in(LoopNode::LoopBackControl))) { // possibly: closing AddI recurrence
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->is_Add();
    });
  }

  // AndLNode::Ideal optimizes GraphKit::mark_word_test patterns
  // Pattern: AndL(LoadL(x=mark word), y)
  // Pattern: AndL(Phi(LoadL(x=mark word), z), y)
  if (use->is_Load()) {
    for (DUIterator_Fast i2max, i2 = use->fast_outs(i2max); i2 < i2max; i2++) {
      Node* u = use->fast_out(i2);
      if (u->Opcode() == Op_AndL) {
        // n -> Load -> AndL
        worklist.push(u);
      } else if (u->is_Phi()) {
        // n -> Load -> Phi -> AndL
        add_users_to_worklist_if(worklist, u, [](Node* u2) {
          return u2->Opcode() == Op_AndL;
        });
      }
    }
  }

  // PhiNode::Ideal can optimize:
  // Pattern: Phi(condition, x + y, x) -> x + Phi(condition, y, 0)
  if (use_op == Op_AddI) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->is_Phi();
    });
  }

  // AndVNode::Ideal and OrVNode::Ideal have 2-hop operations for
  // repeated and/or with the same value:
  // Pattern: AndV(AndV(a, b), a) -> AndV(a, b)
  if (use_op == Op_AndV || use_op == Op_OrV) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return u->Opcode() == use_op;
    });
  }
  // (Phi (ValueType ValueType)) is transformed into (ValueType (Phi ) (Phi )...)
  // and is applied if there are EncodeP/DecodeN or casts between a Phi and InlineType nodes
  if (use->is_Phi() || use->is_EncodeP() || use->is_DecodeN() || use->is_ConstraintCast()) {
    auto is_boundary = [](Node* n){ return !n->is_EncodeP() && !n->is_DecodeN() && !n->is_ConstraintCast(); };
    auto push_phi_to_worklist = [&worklist](Node* n){
      if (n->is_Phi()) {
        worklist.push(n);
      }
    };
    use->visit_uses(push_phi_to_worklist, is_boundary);
  }
  // DecodeN of a Phi of EncodePs is transformed into a Phi of the EncodePs' inputs
  if (use->is_Phi()) {
    add_users_to_worklist_if(worklist, use, [](Node* u) {
      return u->is_DecodeN();
    });
  }
}

/**
 * Remove the speculative part of all types that we know of
 */
void PhaseIterGVN::remove_speculative_types()  {
  assert(UseTypeSpeculation, "speculation is off");
  for (uint i = 0; i < _types.Size(); i++)  {
    const Type* t = _types.fast_lookup(i);
    if (t != nullptr) {
      _types.map(i, t->remove_speculative());
    }
  }
  _table.check_no_speculative_types();
}

//=============================================================================
#ifndef PRODUCT
uint PhaseCCP::_total_invokes   = 0;
uint PhaseCCP::_total_constants = 0;
#endif
//------------------------------PhaseCCP---------------------------------------
// Conditional Constant Propagation, ala Wegman & Zadeck
PhaseCCP::PhaseCCP( PhaseIterGVN *igvn ) : PhaseIterGVN(igvn) {
  NOT_PRODUCT( clear_constants(); )
  assert( _worklist.size() == 0, "" );
  _phase = PhaseValuesType::ccp;
  analyze();
}

#ifndef PRODUCT
//------------------------------~PhaseCCP--------------------------------------
PhaseCCP::~PhaseCCP() {
  inc_invokes();
  _total_constants += count_constants();
}
#endif


#ifdef ASSERT
void PhaseCCP::verify_type(Node* n, const Type* tnew, const Type* told) {
  if (tnew->meet(told) != tnew->remove_speculative()) {
    n->dump(3);
    tty->print("told = "); told->dump(); tty->cr();
    tty->print("tnew = "); tnew->dump(); tty->cr();
    fatal("Not monotonic");
  }
  assert(!told->is_int() || !tnew->is_int() || told->as_int()->_widen <= tnew->as_int()->_widen, "widen increases");
  assert(!told->is_long() || !tnew->is_long() || told->as_long()->_widen <= tnew->as_long()->_widen, "widen increases");
}
#endif //ASSERT

// In this analysis, all types are initially set to TOP. We iteratively call Value() on all nodes of the graph until
// we reach a fixed-point (i.e. no types change anymore). We start with a list that only contains the root node. Each time
// a new type is set, we push all uses of that node back to the worklist (in some cases, we also push grandchildren
// or nodes even further down back to the worklist because their type could change as a result of the current type
// change).
void PhaseCCP::analyze() {
  // Initialize all types to TOP, optimistic analysis
  for (uint i = 0; i < C->unique(); i++)  {
    _types.map(i, Type::TOP);
  }

  // CCP worklist is placed on a local arena, so that we can allow ResourceMarks on "Compile::current()->resource_arena()".
  // We also do not want to put the worklist on "Compile::current()->comp_arena()", as that one only gets de-allocated after
  // Compile is over. The local arena gets de-allocated at the end of its scope.
  ResourceArea local_arena(mtCompiler);
  Unique_Node_List<Node> worklist(&local_arena);
  Unique_Node_List<Node> worklist_revisit(&local_arena);
  DEBUG_ONLY(Unique_Node_List<Node> worklist_verify(&local_arena);)

  // Push root onto worklist
  worklist.push(C->root());

  assert(_root_and_safepoints.size() == 0, "must be empty (unused)");
  _root_and_safepoints.push(C->root());

  // This is the meat of CCP: pull from worklist; compute new value; push changes out.

  // Do the first round. Since all initial types are TOP, this will visit all alive nodes.
  while (worklist.size() != 0) {
    Node* n = fetch_next_node(worklist);
    DEBUG_ONLY(worklist_verify.push(n);)
    if (needs_revisit(n)) {
      worklist_revisit.push(n);
    }
    if (n->is_SafePoint()) {
      // Make sure safepoints are processed by PhaseCCP::transform even if they are
      // not reachable from the bottom. Otherwise, infinite loops would be removed.
      _root_and_safepoints.push(n);
    }
    if (!analyze_step(worklist, n)) {
      return;
    }
  }

  // More rounds to catch updates far in the graph.
  // Revisit nodes that might be able to refine their types at the end of the round.
  // If so, process these nodes. If there is remaining work, start another round.
  do {
    while (worklist.size() != 0) {
      Node* n = fetch_next_node(worklist);
      if (!analyze_step(worklist, n)) {
        return;
      }
    }
    for (uint t = 0; t < worklist_revisit.size(); t++) {
      Node* n = worklist_revisit.at(t);
      if (!analyze_step(worklist, n)) {
        return;
      }
    }
  } while (worklist.size() != 0);

  DEBUG_ONLY(verify_analyze(worklist_verify);)
}

bool PhaseCCP::analyze_step(Unique_Node_List<Node>& worklist, Node* n) {
  const Type* new_type = n->Value(this);
  if (klass_bottom_type_invalidated(n, new_type)) {
    C->record_failure("concurrent class loading");
    return false;
  }
  if (new_type != type(n)) {
    DEBUG_ONLY(verify_type(n, new_type, type(n));)
    dump_type_and_node(n, new_type);
    set_type(n, new_type);
    push_child_nodes_to_worklist(worklist, n);
  }
  if (KillPathsReachableByDeadDataNode && n->is_Type() && new_type == Type::TOP) {
    // Keep track of Type nodes to kill CFG paths that use Type
    // nodes that become dead.
    _maybe_top_type_or_div_mod_nodes.push(n);
  }
  if (KillPathsReachableByDeadDataNode && new_type == Type::TOP && n->is_DivModInteger() &&
      type(n->in(2)) == n->as_DivModInteger()->zero()) {
    _maybe_top_type_or_div_mod_nodes.push(n);
  }
  return true;
}

// Some nodes can refine their types due to type change somewhere deep
// in the graph. We will need to revisit them before claiming convergence.
// Add nodes here if particular *Node::Value is doing deep graph traversals
// not handled by PhaseCCP::push_more_uses().
bool PhaseCCP::needs_revisit(Node* n) const {
  // LoadNode performs deep traversals. Load is not notified for changes far away.
  if (n->is_Load()) {
    return true;
  }
  // CmpPNode performs deep traversals if it compares oopptr. CmpP is not notified for changes far away.
  if (n->Opcode() == Op_CmpP && type(n->in(1))->is_oopptr() && type(n->in(2))->is_oopptr()) {
    return true;
  }
  return false;
}

#ifdef ASSERT
// For every node n on verify list, check if type(n) == n->Value()
// Note for CCP the non-convergence can lead to unsound analysis and mis-compilation.
// Therefore, we are verifying Value convergence strictly.
void PhaseCCP::verify_analyze(Unique_Node_List<Node>& worklist_verify) {
  while (worklist_verify.size()) {
    Node* n = worklist_verify.pop();

    // An assert in verify_Value_for means that PhaseCCP is not at fixpoint
    // and that the analysis result may be unsound.
    // If this happens, check why the reported nodes were not processed again in CCP.
    // We should either make sure that these nodes are properly added back to the CCP worklist
    // in PhaseCCP::push_child_nodes_to_worklist() to update their type in the same round,
    // or that they are added in PhaseCCP::needs_revisit() so that analysis revisits
    // them at the end of the round.
    const Type* tnew = n->Value(this);
    if (klass_bottom_type_invalidated(n, tnew)) {
      C->record_failure("concurrent class loading");
      return;
    }
    verify_Value_for(n, tnew, true);
  }
}
#endif

// Fetch next node from worklist to be examined in this iteration.
Node* PhaseCCP::fetch_next_node(Unique_Node_List<Node>& worklist) {
  if (StressCCP) {
    return worklist.remove(C->stress().random() % worklist.size());
  } else {
    return worklist.pop();
  }
}

#ifndef PRODUCT
void PhaseCCP::dump_type_and_node(const Node* n, const Type* t) {
  if (TracePhaseCCP) {
    t->dump();
    do {
      tty->print("\t");
    } while (tty->position() < 16);
    n->dump();
  }
}
#endif

bool PhaseCCP::not_bottom_type(Node* n) const {
  return n->bottom_type() != type(n);
}

// We need to propagate the type change of 'n' to all its uses. Depending on the kind of node, additional nodes
// (grandchildren or even further down) need to be revisited as their types could also be improved as a result
// of the new type of 'n'. Push these nodes to the worklist.
void PhaseCCP::push_child_nodes_to_worklist(Unique_Node_List<Node>& worklist, Node* n) const {
  for (DUIterator_Fast imax, i = n->fast_outs(imax); i < imax; i++) {
    Node* use = n->fast_out(i);
    push_if_not_bottom_type(worklist, use);
    push_more_uses(worklist, n, use);
  }
}

void PhaseCCP::push_if_not_bottom_type(Unique_Node_List<Node>& worklist, Node* n) const {
  if (not_bottom_type(n)) {
    worklist.push(n);
  }
}

// For some nodes, we need to propagate the type change to grandchildren or even further down.
// Add them back to the worklist.
void PhaseCCP::push_more_uses(Unique_Node_List<Node>& worklist, Node* parent, const Node* use) const {
  push_phis(worklist, use);
  push_catch(worklist, use);
  push_cmpu(worklist, use);
  push_counted_loop_phi(worklist, parent, use);
  push_cast(worklist, use);
  push_loadp(worklist, use);
  push_and(worklist, parent, use);
  push_cast_ii(worklist, parent, use);
  push_opaque_zero_trip_guard(worklist, use);
  push_bool_with_cmpu_and_mask(worklist, use);
}


// We must recheck Phis too if use is a Region.
void PhaseCCP::push_phis(Unique_Node_List<Node>& worklist, const Node* use) const {
  if (use->is_Region()) {
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      return not_bottom_type(u);
    });
  }
}

// If we changed the receiver type to a call, we need to revisit the Catch node following the call. It's looking for a
// non-null receiver to know when to enable the regular fall-through path in addition to the NullPtrException path.
// Same is true if the type of a ValidLengthTest input to an AllocateArrayNode changes.
void PhaseCCP::push_catch(Unique_Node_List<Node>& worklist, const Node* use) {
  if (use->is_Call()) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* proj = use->fast_out(i);
      if (proj->is_Proj() && proj->as_Proj()->_con == TypeFunc::Control) {
        Node* catch_node = proj->find_out_with(Op_Catch);
        if (catch_node != nullptr) {
          worklist.push(catch_node);
        }
      }
    }
  }
}

// CmpU nodes can get their type information from two nodes up in the graph (instead of from the nodes immediately
// above). Make sure they are added to the worklist if nodes they depend on are updated since they could be missed
// and get wrong types otherwise.
void PhaseCCP::push_cmpu(Unique_Node_List<Node>& worklist, const Node* use) const {
  uint use_op = use->Opcode();
  if (use_op == Op_AddI || use_op == Op_SubI) {
    // Got a CmpU or CmpU3 which might need the new type information from node n.
    add_users_to_worklist_if(worklist, use, [&](Node* u) {
      uint op = u->Opcode();
      return (op == Op_CmpU || op == Op_CmpU3) && not_bottom_type(u);
    });
  }
}

// Look for the following shape, which can be optimized by BoolNode::Value_cmpu_and_mask() (i.e. corresponds to case
// (1b): "(m & x) <u (m + 1))".
// If any of the inputs on the level (%%) change, we need to revisit Bool because we could have prematurely found that
// the Bool is constant (i.e. case (1b) can be applied) which could become invalid with new type information during CCP.
//
//  m    x  m    1  (%%)
//   \  /    \  /
//   AndI    AddI
//      \    /
//       CmpU
//        |
//       Bool
//
void PhaseCCP::push_bool_with_cmpu_and_mask(Unique_Node_List<Node>& worklist, const Node* use) const {
  uint use_op = use->Opcode();
  if (use_op != Op_AndI && (use_op != Op_AddI || use->in(2)->find_int_con(0) != 1)) {
    // Not "m & x" or "m + 1"
    return;
  }
  for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
    Node* cmpu = use->fast_out(i);
    if (cmpu->Opcode() == Op_CmpU) {
      push_bool_matching_case1b(worklist, cmpu);
    }
  }
}

// Push any Bool below 'cmpu' that matches case (1b) of BoolNode::Value_cmpu_and_mask().
void PhaseCCP::push_bool_matching_case1b(Unique_Node_List<Node>& worklist, const Node* cmpu) const {
  assert(cmpu->Opcode() == Op_CmpU, "must be");
  for (DUIterator_Fast imax, i = cmpu->fast_outs(imax); i < imax; i++) {
    Node* bol = cmpu->fast_out(i);
    if (!bol->is_Bool() || bol->as_Bool()->_test._test != BoolTest::lt) {
      // Not a Bool with "<u"
      continue;
    }
    Node* andI = cmpu->in(1);
    Node* addI = cmpu->in(2);
    if (andI->Opcode() != Op_AndI || addI->Opcode() != Op_AddI || addI->in(2)->find_int_con(0) != 1) {
      // Not "m & x" and "m + 1"
      continue;
    }

    Node* m = addI->in(1);
    if (m == andI->in(1) || m == andI->in(2)) {
      // Is "m" shared? Matched (1b) and thus we revisit Bool.
      push_if_not_bottom_type(worklist, bol);
    }
  }
}

// If n is used in a counted loop exit condition, then the type of the counted loop's Phi depends on the type of 'n'.
// Seem PhiNode::Value().
void PhaseCCP::push_counted_loop_phi(Unique_Node_List<Node>& worklist, Node* parent, const Node* use) {
  uint use_op = use->Opcode();
  if (use_op == Op_CmpI || use_op == Op_CmpL) {
    PhiNode* phi = countedloop_phi_from_cmp(use->as_Cmp(), parent);
    if (phi != nullptr) {
      worklist.push(phi);
    }
  }
}

// Needed because of PhaseMacroExpand::expand_mh_intrinsic_return
void PhaseCCP::push_cast(Unique_Node_List<Node>& worklist, const Node* use) {
  uint use_op = use->Opcode();
  if (use_op == Op_CastP2X) {
    for (DUIterator_Fast i2max, i2 = use->fast_outs(i2max); i2 < i2max; i2++) {
      Node* u = use->fast_out(i2);
      if (u->Opcode() == Op_AndX) {
        worklist.push(u);
      }
    }
  }
}

// Loading the java mirror from a Klass requires two loads and the type of the mirror load depends on the type of 'n'.
// See LoadNode::Value().
void PhaseCCP::push_loadp(Unique_Node_List<Node>& worklist, const Node* use) const {
  if (use->Opcode() == Op_LoadP && use->bottom_type()->is_rawptr()) {
    for (DUIterator_Fast imax, i = use->fast_outs(imax); i < imax; i++) {
      Node* loadp = use->fast_out(i);
      const Type* ut = loadp->bottom_type();
      if (loadp->Opcode() == Op_LoadP && ut->is_instptr() && ut != type(loadp)) {
        worklist.push(loadp);
      }
    }
  }
}

// AndI/L::Value() optimizes patterns similar to (v << 2) & 3, or CON & 3 to zero if they are bitwise disjoint.
// Add the AndI/L nodes back to the worklist to re-apply Value() in case the value is now a constant or shift
// value changed.
void PhaseCCP::push_and(Unique_Node_List<Node>& worklist, const Node* parent, const Node* use) const {
  const TypeInteger* parent_type = type(parent)->isa_integer(type(parent)->basic_type());
  uint use_op = use->Opcode();
  if (
    // Pattern: parent (now constant) -> (ConstraintCast | ConvI2L)* -> And
    (parent_type != nullptr && parent_type->is_con()) ||
    // Pattern: parent -> LShift (use) -> (ConstraintCast | ConvI2L)* -> And
    ((use_op == Op_LShiftI || use_op == Op_LShiftL) && use->in(2) == parent)) {

    auto push_and_uses_to_worklist = [&](Node* n) {
      uint opc = n->Opcode();
      if (opc == Op_AndI || opc == Op_AndL) {
        push_if_not_bottom_type(worklist, n);
      }
    };
    auto is_boundary = [](Node* n) {
      return !(n->is_ConstraintCast() || n->Opcode() == Op_ConvI2L);
    };
    use->visit_uses(push_and_uses_to_worklist, is_boundary);
  }
}

// CastII::Value() optimizes CmpI/If patterns if the right input of the CmpI has a constant type. If the CastII input is
// the same node as the left input into the CmpI node, the type of the CastII node can be improved accordingly. Add the
// CastII node back to the worklist to re-apply Value() to either not miss this optimization or to undo it because it
// cannot be applied anymore. We could have optimized the type of the CastII before but now the type of the right input
// of the CmpI (i.e. 'parent') is no longer constant. The type of the CastII must be widened in this case.
void PhaseCCP::push_cast_ii(Unique_Node_List<Node>& worklist, const Node* parent, const Node* use) const {
  if (use->Opcode() == Op_CmpI && use->in(2) == parent) {
    Node* other_cmp_input = use->in(1);
    add_users_to_worklist_if(worklist, other_cmp_input, [&](Node* u) {
      return u->is_CastII() && not_bottom_type(u);
    });
  }
}

void PhaseCCP::push_opaque_zero_trip_guard(Unique_Node_List<Node>& worklist, const Node* use) const {
  if (use->Opcode() == Op_OpaqueZeroTripGuard) {
    push_if_not_bottom_type(worklist, use->unique_out());
  }
}

//------------------------------do_transform-----------------------------------
// Top level driver for the recursive transformer
void PhaseCCP::do_transform() {
  // Correct leaves of new-space Nodes; they point to old-space.
  C->set_root( transform(C->root())->as_Root() );
  assert( C->top(),  "missing TOP node" );
  assert( C->root(), "missing root" );
}

//------------------------------transform--------------------------------------
// Given a Node in old-space, clone him into new-space.
// Convert any of his old-space children into new-space children.
Node *PhaseCCP::transform( Node *n ) {
  assert(n->is_Root(), "traversal must start at root");
  assert(_root_and_safepoints.member(n), "root (n) must be in list");

  ResourceMark rm;
  // Map: old node idx -> node after CCP (or nullptr if not yet transformed or useless).
  Node_List<Node> node_map;
  // Pre-allocate to avoid frequent realloc
  GrowableArray <Node *> transform_stack(C->live_nodes() >> 1);
  // track all visited nodes, so that we can remove the complement
  Unique_Node_List<Node> useful;

  if (KillPathsReachableByDeadDataNode) {
    for (uint i = 0; i < _maybe_top_type_or_div_mod_nodes.size(); ++i) {
      Node* data_node = _maybe_top_type_or_div_mod_nodes.at(i);
      make_dependent_paths_dead_if_top(data_node, type(data_node));
    }
  } else {
    assert(_maybe_top_type_or_div_mod_nodes.size() == 0, "we don't need type nodes");
  }

  // Initialize the traversal.
  // This CCP pass may prove that no exit test for a loop ever succeeds (i.e. the loop is infinite). In that case,
  // the logic below doesn't follow any path from Root to the loop body: there's at least one such path but it's proven
  // never taken (its type is TOP). As a consequence the node on the exit path that's input to Root (let's call it n) is
  // replaced by the top node and the inputs of that node n are not enqueued for further processing. If CCP only works
  // through the graph from Root, this causes the loop body to never be processed here even when it's not dead (that
  // is reachable from Root following its uses). To prevent that issue, transform() starts walking the graph from Root
  // and all safepoints.
  for (uint i = 0; i < _root_and_safepoints.size(); ++i) {
    Node* nn = _root_and_safepoints.at(i);
    Node* new_node = node_map[nn->_idx];
    assert(new_node == nullptr, "");
    new_node = transform_once(nn);  // Check for constant
    node_map.map(nn->_idx, new_node); // Flag as having been cloned
    transform_stack.push(new_node); // Process children of cloned node
    useful.push(new_node);
  }

  while (transform_stack.is_nonempty()) {
    Node* clone = transform_stack.pop();
    uint cnt = clone->req();
    for( uint i = 0; i < cnt; i++ ) {          // For all inputs do
      Node *input = clone->in(i);
      if( input != nullptr ) {                 // Ignore nulls
        Node *new_input = node_map[input->_idx]; // Check for cloned input node
        if( new_input == nullptr ) {
          new_input = transform_once(input);   // Check for constant
          node_map.map( input->_idx, new_input );// Flag as having been cloned
          transform_stack.push(new_input);     // Process children of cloned node
          useful.push(new_input);
        }
        assert( new_input == clone->in(i), "insanity check");
      }
    }
  }

  // The above transformation might lead to subgraphs becoming unreachable from the
  // bottom while still being reachable from the top. As a result, nodes in that
  // subgraph are not transformed and their bottom types are not updated, leading to
  // an inconsistency between bottom_type() and type(). In rare cases, LoadNodes in
  // such a subgraph, might be re-enqueued for IGVN indefinitely by MemNode::Ideal_common
  // because their address type is inconsistent. Therefore, we aggressively remove
  // all useless nodes here even before PhaseIdealLoop::build_loop_late gets a chance
  // to remove them anyway.
  if (C->cached_top_node()) {
    useful.push(C->cached_top_node());
  }
  C->update_dead_node_list(useful);
  remove_useless_nodes(useful.member_set());
  _worklist.remove_useless_nodes(useful.member_set());
  C->disconnect_useless_nodes(useful, _worklist, &_root_and_safepoints);

  Node* new_root = node_map[n->_idx];
  assert(new_root->is_Root(), "transformed root node must be a root node");
  return new_root;
}

//------------------------------transform_once---------------------------------
// For PhaseCCP, transformation is IDENTITY unless Node computed a constant.
Node *PhaseCCP::transform_once( Node *n ) {
  const Type *t = type(n);
  // Constant?  Use constant Node instead
  if( t->singleton() ) {
    Node *nn = n;               // Default is to return the original constant
    if( t == Type::TOP ) {
      // cache my top node on the Compile instance
      if( C->cached_top_node() == nullptr || C->cached_top_node()->in(0) == nullptr ) {
        C->set_cached_top_node(ConNode::make(Type::TOP));
        set_type(C->top(), Type::TOP);
      }
      nn = C->top();
    }
    if( !n->is_Con() ) {
      if( t != Type::TOP ) {
        nn = makecon(t);        // ConNode::make(t);
        NOT_PRODUCT( inc_constants(); )
      } else if( n->is_Region() ) { // Unreachable region
        // Note: nn == C->top()
        n->set_req(0, nullptr);     // Cut selfreference
        bool progress = true;
        uint max = n->outcnt();
        DUIterator i;
        while (progress) {
          progress = false;
          // Eagerly remove dead phis to avoid phis copies creation.
          for (i = n->outs(); n->has_out(i); i++) {
            Node* m = n->out(i);
            if (m->is_Phi()) {
              assert(type(m) == Type::TOP, "Unreachable region should not have live phis.");
              replace_node(m, nn);
              if (max != n->outcnt()) {
                progress = true;
                i = n->refresh_out_pos(i);
                max = n->outcnt();
              }
            }
          }
        }
      }
      replace_node(n,nn);       // Update DefUse edges for new constant
    }
    return nn;
  }

  // If x is a TypeNode, capture any more-precise type permanently into Node
  if (t != n->bottom_type()) {
    hash_delete(n);             // changing bottom type may force a rehash
    n->raise_bottom_type(t);
    _worklist.push(n);          // n re-enters the hash table via the worklist
    add_users_to_worklist(n);   // if ideal or identity optimizations depend on the input type, users need to be notified
  }

  // TEMPORARY fix to ensure that 2nd GVN pass eliminates null checks
  switch( n->Opcode() ) {
  case Op_CallStaticJava:  // Give post-parse call devirtualization a chance
  case Op_CallDynamicJava:
  case Op_If:
  case Op_CountedLoopEnd:
  case Op_Region:
  case Op_Loop:
  case Op_CountedLoop:
  case Op_Conv2B:
  case Op_Opaque1:
    _worklist.push(n);
    break;
  case Op_FastLock:
    assert(false, "should not be materialized yet");
  default:
    break;
  }

  return  n;
}

//---------------------------------saturate------------------------------------
const Type* PhaseCCP::saturate(const Type* new_type, const Type* old_type,
                               const Type* limit_type) const {
  const Type* wide_type = new_type->widen(old_type, limit_type);
  if (wide_type != new_type) {          // did we widen?
    // If so, we may have widened beyond the limit type.  Clip it back down.
    new_type = wide_type->filter(limit_type);
  }
  return new_type;
}

//------------------------------print_statistics-------------------------------
#ifndef PRODUCT
void PhaseCCP::print_statistics() {
  tty->print_cr("CCP: %d  constants found: %d", _total_invokes, _total_constants);
}
#endif


//=============================================================================
#ifndef PRODUCT
uint PhasePeephole::_total_peepholes = 0;
#endif
//------------------------------PhasePeephole----------------------------------
// Conditional Constant Propagation, ala Wegman & Zadeck
PhasePeephole::PhasePeephole( PhaseRegAlloc *regalloc, PhaseCFG &cfg )
  : PhaseTransform(Peephole), _regalloc(regalloc), _cfg(cfg) {
  NOT_PRODUCT( clear_peepholes(); )
}

#ifndef PRODUCT
//------------------------------~PhasePeephole---------------------------------
PhasePeephole::~PhasePeephole() {
  _total_peepholes += count_peepholes();
}
#endif

//------------------------------transform--------------------------------------
Node *PhasePeephole::transform( Node *n ) {
  ShouldNotCallThis();
  return nullptr;
}

//------------------------------do_transform-----------------------------------
void PhasePeephole::do_transform() {
  bool method_name_not_printed = true;

  // Examine each basic block
  for (uint block_number = 1; block_number < _cfg.number_of_blocks(); ++block_number) {
    Block* block = _cfg.get_block(block_number);
    bool block_not_printed = true;

    for (bool progress = true; progress;) {
      progress = false;
      // block->end_idx() not valid after PhaseRegAlloc
      uint end_index = block->number_of_nodes();
      for( uint instruction_index = end_index - 1; instruction_index > 0; --instruction_index ) {
        Node     *n = block->get_node(instruction_index);
        if( n->is_Mach() ) {
          MachNode *m = n->as_Mach();
          // check for peephole opportunities
          int result = m->peephole(block, instruction_index, &_cfg, _regalloc);
          if( result != -1 ) {
#ifndef PRODUCT
            if( PrintOptoPeephole ) {
              // Print method, first time only
              if( C->method() && method_name_not_printed ) {
                C->method()->print_short_name(); tty->cr();
                method_name_not_printed = false;
              }
              // Print this block
              if( Verbose && block_not_printed) {
                tty->print_cr("in block");
                block->dump();
                block_not_printed = false;
              }
              // Print the peephole number
              tty->print_cr("peephole number: %d", result);
            }
            inc_peepholes();
#endif
            // Set progress, start again
            progress = true;
            break;
          }
        }
      }
    }
  }
}

//------------------------------print_statistics-------------------------------
#ifndef PRODUCT
void PhasePeephole::print_statistics() {
  tty->print_cr("Peephole: peephole rules applied: %d",  _total_peepholes);
}
#endif


//=============================================================================
//------------------------------set_req_X--------------------------------------
void Node::set_req_X( uint i, Node *n, PhaseIterGVN *igvn ) {
  assert( is_not_dead(n), "can not use dead node");
#ifdef ASSERT
  if (igvn->hash_find(this) == this) {
    tty->print_cr("Need to remove from hash before changing edges");
    this->dump(1);
    tty->print_cr("Set at i = %d", i);
    n->dump();
    assert(false, "Need to remove from hash before changing edges");
  }
#endif
  Node *old = in(i);
  set_req(i, n);

  // old goes dead?
  if (old != nullptr) {
    if (old->should_process_when_disconnect_output(this)) {
      igvn->_worklist.push(old);
    }

    switch (old->outcnt()) {
    case 0:
      // Put into the worklist to kill later. We do not kill it now because the
      // recursive kill will delete the current node (this) if dead-loop exists
      if (!old->is_top())
        igvn->_worklist.push( old );
      break;
    case 1:
      if (old->is_Store() || old->has_special_unique_user())
        igvn->add_users_to_worklist(old);
      break;
    case 2:
      if( old->is_Store() )
        igvn->add_users_to_worklist( old );
      if( old->Opcode() == Op_Region )
        igvn->_worklist.push(old);
      break;
    case 3:
      if( old->Opcode() == Op_Region ) {
        igvn->_worklist.push(old);
        igvn->add_users_to_worklist( old );
      }
      break;
    default:
      break;
    }
  }
}

void Node::set_req_X(uint i, Node *n, PhaseGVN *gvn) {
  PhaseIterGVN* igvn = gvn->is_IterGVN();
  if (igvn == nullptr) {
    set_req(i, n);
    return;
  }
  set_req_X(i, n, igvn);
}

//-------------------------------replace_by-----------------------------------
// Using def-use info, replace one node for another.  Follow the def-use info
// to all users of the OLD node.  Then make all uses point to the NEW node.
void Node::replace_by(Node *new_node) {
  assert(!is_top(), "top node has no DU info");
  for (DUIterator_Last imin, i = last_outs(imin); i >= imin; ) {
    Node* use = last_out(i);
    uint uses_found = 0;
    for (uint j = 0; j < use->len(); j++) {
      if (use->in(j) == this) {
        if (j < use->req())
              use->set_req(j, new_node);
        else  use->set_prec(j, new_node);
        uses_found++;
      }
    }
    i -= uses_found;    // we deleted 1 or more copies of this edge
  }
}

//=============================================================================
//-----------------------------------------------------------------------------
void Type_Array::grow( uint i ) {
  assert(_a == Compile::current()->comp_arena(), "Should be allocated in comp_arena");
  if( !_max ) {
    _max = 1;
    _types = (const Type**)_a->Amalloc( _max * sizeof(Type*) );
    _types[0] = nullptr;
  }
  uint old = _max;
  _max = next_power_of_2(i);
  _types = (const Type**)_a->Arealloc( _types, old*sizeof(Type*),_max*sizeof(Type*));
  memset( &_types[old], 0, (_max-old)*sizeof(Type*) );
}

//------------------------------dump-------------------------------------------
#ifndef PRODUCT
void Type_Array::dump() const {
  uint max = Size();
  for( uint i = 0; i < max; i++ ) {
    if( _types[i] != nullptr ) {
      tty->print("  %d\t== ", i); _types[i]->dump(); tty->cr();
    }
  }
}
#endif
