/*
 * Copyright (c) 2026, Alessandro Autiero. All rights reserved.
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

#ifndef SHARE_OPTO_NOTRAP_HPP
#define SHARE_OPTO_NOTRAP_HPP

#include "memory/allStatic.hpp"
#include "opto/optoreg.hpp"
#include "utilities/globalDefinitions.hpp"

class C2_MacroAssembler;
class Compile;
class Label;
class MachNode;
class PhaseIterGVN;
class RegMask;

// AvoidLosableStateAtTraps. Some Windows kernels zero the processor state that an exception's
// context leaves out when they resume from it: on x64 the upper halves of the vector registers,
// xmm16-31, the opmask registers and the APX registers; on AArch64 the SVE state beyond NEON.
// Compiled code therefore takes no hardware exception that the VM resumes while such state is live:
//
// - C2 loop polls and implicit null checks get a non-trapping form, after register allocation,
//   wherever such state is live at the point the trap resumes at (a branch poll to a stub that
//   saves the live registers, or an explicit null test).
// - C2 takes no implicit div0 and no min_int / -1 trap; C1 and the interpreter hold no such state.
// - Upcalls enter Java code with the standard MXCSR, so no FP exception is resumed in it. Native
//   code returns with the MXCSR control bits unchanged, as both x64 ABIs require.
// - A fault at an unsafe access is still resumed past the access with an InternalError pending.
//   In a compilation with unsafe accesses, nothing that steers a later access may be in losable
//   state at such a fault: no integer or pointer is spilled there or recomputed from there, no live
//   range uses a losable general purpose register, and no mask or vector that reaches a check is
//   in a losable register across a raw access.
//
// A platform that supports the mode returns an implementation from Matcher::no_trap().
class NoTrapPlatform {
 public:
  // The unit of losable state (0-63) that a value of class ideal_reg occupies in reg, or -1 if it
  // is never lost. A MachTemp passes 0 for ideal_reg.
  virtual int losable_unit(OptoReg::Name reg, uint ideal_reg) const = 0;
  // Units that are live everywhere in C regardless of allocation (an all-true predicate register).
  virtual uint64_t always_live_units(const Compile* C) const = 0;
  // Whether the always live units are dead before n: n does not read them and the code after it
  // sets them again before use (a call).
  virtual bool sets_always_live_units(const Node* n) const = 0;
  // Whether n, a node with code of its own, does not read the always live units.
  virtual bool ignores_always_live_units(const Node* n) const = 0;
  // Emits a null test of reg (a narrow oop if narrow) branching to is_null. Its size does not
  // depend on the label.
  virtual void emit_null_test(C2_MacroAssembler* masm, OptoReg::Name reg, bool narrow, Label& is_null) const = 0;
  virtual bool null_test_kills_flags() const = 0;
  // Registers that an integer, pointer or narrow oop must not be spilled to in a compilation with
  // unsafe accesses, or null.
  virtual const RegMask* gpr_spill_exclusion() const = 0;
  // Whether an input with this mask and class may be in a losable register; a compilation with
  // unsafe accesses does not rematerialize from such an input.
  virtual bool is_losable_input(const RegMask& mask, uint ideal_reg) const = 0;
  // Registers no live range of C may use (the losable general purpose registers in a compilation
  // with unsafe accesses), or null.
  virtual const RegMask* allocation_exclusion(const Compile* C) const = 0;
  // Registers that a raw access in a compilation with unsafe accesses kills, or null: those that
  // can hold the result of a check (a mask) and lose more of it than the checked vector does.
  virtual const RegMask* raw_access_kill() const = 0;
  // The units of raw_access_kill(), for the debug check.
  virtual uint64_t raw_access_killed_units() const = 0;
  // Whether only Op_RegVectMask values use the registers of raw_access_kill(). If so, the raw
  // accesses that need the kill are found by following the masks; otherwise every raw access in
  // a compilation with unsafe accesses gets it.
  virtual bool raw_access_kill_follows_masks() const = 0;
  // Whether a compilation with unsafe accesses tests masks as integers: an all/any lanes test reads
  // the mask from a general purpose register instead of setting the flags from the mask register.
  virtual bool tests_masks_as_integers() const = 0;
  // For value, a vector broadcast of a constant loaded from memory, returns a node that broadcasts
  // the constant from kept, a register no resumed fault loses, if the platform prefers that to
  // the load; or null. If kept is null the call creates it and the caller places it so it
  // dominates the result. Neither node is in a block.
  virtual MachNode* broadcast_from_register(Compile* C, const MachNode* value, MachNode*& kept) const {
    return nullptr;
  }
};

// Gives C2 trap sites their non-trapping form after register allocation.
class NoTrapSites : public AllStatic {
 public:
  // Turns the loop polls that losable state is live across into branch polls, and adds an explicit
  // null check in front of each implicit null check whose null successor losable state is live
  // into. Returns whether anything changed; such a compilation is not rescheduled after register
  // allocation. In a compilation with unsafe accesses, first re-checks the allocated code and, if
  // a mask or vector that reaches a check is in a losable register across a raw access, fails C
  // with C2Compiler::retry_kill_masks_at_every_raw_access() or C2Compiler::retry_avoid_vectors().
  static bool apply(Compile* C, const NoTrapPlatform* platform);

#ifndef PRODUCT
 private:
  // Trap sites seen, and those given a non-trapping form.
  static volatile int _null_checks;
  static volatile int _explicit_null_checks;
  static volatile int _loop_polls;
  static volatile int _branch_polls;

 public:
  static void print_statistics();
#endif

  // Whether the raw accesses of C that need NoTrapPlatform::raw_access_kill() are found by
  // following the masks, rather than every raw access getting the kill in the matcher.
  static bool kill_follows_masks(const Compile* C, const NoTrapPlatform* platform);

  // Before matching, in a compilation with unsafe accesses: replaces each VectorTest by a
  // VectorMaskToLong and a compare of the long. Unlike the flags, the long can be kept across
  // the raw accesses between a mask and its test. Where the tested mask is a bitwise combination
  // of masks, each mask is converted and the operation is done on the longs.
  static void test_masks_as_integers(Compile* C, PhaseIterGVN& igvn, const NoTrapPlatform* platform);

  // After scheduling and before register allocation, in a compilation with unsafe accesses: finds
  // the masks and vectors that can be in a losable register across a raw access and later reach a
  // check (a test or a mask to integer conversion), directly or through values computed from them.
  // Each such reader either reads a copy kept on the stack or is moved right behind the value when
  // its result is an integer. For a Phi, the raw loads of its block are moved above the merge.
  // A value that reaches no check may be lost. A mask that cannot be protected keeps the kill of the
  // mask registers; for a vector, C fails with C2Compiler::retry_avoid_vectors(). The allocator can
  // still stretch a value across an access, so apply() checks again.
  static void protect_checked_values(Compile* C, const NoTrapPlatform* platform);
};

#endif // SHARE_OPTO_NOTRAP_HPP
