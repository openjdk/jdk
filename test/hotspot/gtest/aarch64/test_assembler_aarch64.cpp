/*
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2020, Red Hat Inc. All rights reserved.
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
 */


#if defined(AARCH64) && !defined(ZERO)

#include "asm/assembler.hpp"
#include "asm/assembler.inline.hpp"
#include "asm/macroAssembler.hpp"
#include "compiler/disassembler.hpp"
#include "memory/resourceArea.hpp"
#include "runtime/threadWXSetters.inline.hpp"
#include "utilities/powerOfTwo.hpp"
#include "nativeInst_aarch64.hpp"
#include "unittest.hpp"

// remove comment for debug log
//#define LOG_PLEASE
#include "testutils.hpp"

#define __ _masm.

static void asm_check(const unsigned int *insns, const unsigned int *insns1, size_t len) {
  bool ok = true;
  for (unsigned int i = 0; i < len; i++) {
    if (insns[i] != insns1[i]) {
      ResourceMark rm;
      stringStream ss;
      ss.print_cr("Ours:");
      Disassembler::decode((address)&insns1[i], (address)&insns1[i+1], &ss);
      ss.print_cr("Theirs:");
      Disassembler::decode((address)&insns[i], (address)&insns[i+1], &ss);

      EXPECT_EQ(insns[i], insns1[i]) << ss.as_string();
    }
  }
}

TEST_VM(AssemblerAArch64, validate) {
  // Smoke test for assembler
  BufferBlob* b = BufferBlob::create("aarch64Test", 500000);
  CodeBuffer code(b);
  Assembler _masm(&code);
  address entry = __ pc();

  // python3 aarch64-asmtest.py | expand > asmtest.out.h
#include "asmtest.out.h"

  asm_check((unsigned int *)entry, insns, sizeof insns / sizeof insns[0]);

  {
    address PC = __ pc();
    __ ld1(v0, __ T16B, Address(r16));      // No offset
    __ ld1(v0, __ T8H, __ post(r16, 16));   // Post-index
    __ ld2(v0, v1, __ T8H, __ post(r24, 16 * 2));   // Post-index
    __ ld1(v0, __ T16B, __ post(r16, r17)); // Register post-index
    static const unsigned int vector_insns[] = {
       0x4c407200, // ld1   {v0.16b}, [x16]
       0x4cdf7600, // ld1   {v0.8h}, [x16], #16
       0x4cdf8700, // ld2   {v0.8h, v1.8h}, [x24], #32
       0x4cd17200, // ld1   {v0.16b}, [x16], x17
      };
    asm_check((unsigned int *)PC, vector_insns,
              sizeof vector_insns / sizeof vector_insns[0]);
  }

  BufferBlob::free(b);
}

constexpr uint32_t test_encode_dmb_ld = 0xd50339bf;
constexpr uint32_t test_encode_dmb_st = 0xd5033abf;
constexpr uint32_t test_encode_dmb    = 0xd5033bbf;
constexpr uint32_t test_encode_nop    = 0xd503201f;

static void asm_dump(address start, address end) {
  ResourceMark rm;
  stringStream ss;
  ss.print_cr("Insns:");
  Disassembler::decode(start, end, &ss);
  printf("%s\n", ss.as_string());
}

void test_merge_dmb() {
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  {
    // merge with same type
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ nop();
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ nop();
    // merge with high rank
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::AnyAny);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ nop();
    // merge with different type
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  // AlwaysMergeDMB
  static const unsigned int insns1[] = {
    test_encode_dmb_st,
    test_encode_nop,
    test_encode_dmb_ld,
    test_encode_nop,
    test_encode_dmb,
    test_encode_nop,
    test_encode_dmb,
  };
  // !AlwaysMergeDMB
  static const unsigned int insns2[] = {
    test_encode_dmb_st,
    test_encode_nop,
    test_encode_dmb_ld,
    test_encode_nop,
    test_encode_dmb,
    test_encode_nop,
    test_encode_dmb_ld,
    test_encode_dmb_st,
  };
  if (AlwaysMergeDMB) {
    EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns1));
    asm_check((const unsigned int *)code.insts()->start(), insns1, sizeof insns1 / sizeof insns1[0]);
  } else {
    EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns2));
    asm_check((const unsigned int *)code.insts()->start(), insns2, sizeof insns2 / sizeof insns2[0]);
  }

  BufferBlob::free(b);
}

void test_merge_dmb_does_not_cross_section_start() {
  unsigned int insns[12] = {};

  // Add a StoreStore membar just before the start of the CodeBuffer's
  // instruction section to see that it doesn't affect any merging decisions
  // inside the code buffer.
  insns[0] = test_encode_dmb_st;

  unsigned int* insns_actual = (insns + 1);

  CodeBuffer code((address)insns_actual, sizeof(insns) - sizeof(insns[0]));
  MacroAssembler _masm(&code);
  {
    __ membar(Assembler::Membar_mask_bits::LoadStore);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
  }

  asm_dump(code.insts()->start(), code.insts()->end());

  // The last StoreStore in the CodeBuffer should not have been removed.
  static const unsigned int insns_expected[] = {
    test_encode_dmb_ld,
    test_encode_dmb_st,
  };

  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof(insns_expected)));
  asm_check((const unsigned int *)code.insts()->start(), insns_expected, sizeof(insns_expected) / sizeof(insns_expected[0]));
}

TEST_VM(AssemblerAArch64, merge_dmb_1) {
  FlagSetting fs(AlwaysMergeDMB, true);
  test_merge_dmb();
}

TEST_VM(AssemblerAArch64, merge_dmb_2) {
  FlagSetting fs(AlwaysMergeDMB, false);
  test_merge_dmb();
}

TEST_VM(AssemblerAArch64, merge_dmb_does_not_cross_section_start) {
  FlagSetting fs(AlwaysMergeDMB, false);
  test_merge_dmb_does_not_cross_section_start();
}

TEST_VM(AssemblerAArch64, merge_dmb_block_by_label) {
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  {
    Label l;
    // merge can not cross the label
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    __ bind(l);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns[] = {
    0xd5033abf, // dmb.ishst
    0xd5033abf, // dmb.ishst
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns));
  asm_check((const unsigned int *)code.insts()->start(), insns, sizeof insns / sizeof insns[0]);

  BufferBlob::free(b);
}

TEST_VM(AssemblerAArch64, merge_dmb_after_expand) {
  ResourceMark rm;
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  code.set_blob(b);
  MacroAssembler _masm(&code);

  {
    __ membar(Assembler::Membar_mask_bits::StoreStore);
    code.insts()->maybe_expand_to_ensure_remaining(50000);
    __ membar(Assembler::Membar_mask_bits::StoreStore);
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns[] = {
    0xd5033abf, // dmb.ishst
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns));
  asm_check((const unsigned int *)code.insts()->start(), insns, sizeof insns / sizeof insns[0]);
}

void expect_dmbld(void* addr) {
  if (*((uint32_t *) addr) != test_encode_dmb_ld) {
    tty->print_cr("Expected dmb.ld");
    FAIL();
  }
}

void expect_dmbst(void* addr) {
  if (*((uint32_t *) addr) != test_encode_dmb_st) {
    tty->print_cr("Expected dmb.st");
    FAIL();
  }
}

void expect_dmb(void* addr) {
  if (*((uint32_t *) addr) != test_encode_dmb) {
    tty->print_cr("Expected dmb");
    FAIL();
  }
}

void expect_any_dmb(void* addr) {
  uint32_t encode = *((uint32_t *) addr);
  if (encode != test_encode_dmb && encode != test_encode_dmb_ld && encode != test_encode_dmb_st) {
    tty->print_cr("Expected a dmb.* instruction");
    FAIL();
  }
}

void expect_different_dmb_kind(void* addr) {
  uint32_t pos1 = *((uint32_t *) addr);
  uint32_t pos2 = *(((uint32_t *) addr) + 1);
  if (pos1 == pos2) {
    tty->print_cr("Expected different dmb kind");
    FAIL();
  }
}

void expect_dmb_at_least_one(void* addr) {
  uint32_t pos1 = *((uint32_t *) addr);
  uint32_t pos2 = *(((uint32_t *) addr) + 1);
  if (pos1 != test_encode_dmb && pos2 != test_encode_dmb) {
    tty->print_cr("Expected at least one dmb");
    FAIL();
  }
}

void expect_dmb_none(void* addr) {
  uint32_t pos1 = *((uint32_t *) addr);
  uint32_t pos2 = *(((uint32_t *) addr) + 1);
  if (pos1 == test_encode_dmb || pos2 == test_encode_dmb) {
    tty->print_cr("Expected no dmb");
    FAIL();
  }
}

void test_merge_dmb_all_kinds() {
  BufferBlob* b = BufferBlob::create("aarch64Test", 20000);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  constexpr int count = 5;
  struct {
    const char* label;
    Assembler::Membar_mask_bits flavor;
    // Two groups of two bits describing the ordering, can be OR-ed to figure out composite semantics.
    // First group describes ops before the barrier. Second group describes ops after the barrier.
    // "01" means "load", "10" means "store", "100" means "any".
    int mask;
  } kind[count] = {
          {"storestore", Assembler::StoreStore, 0b010010},
          {"loadstore",  Assembler::LoadStore,  0b001010},
          {"loadload",   Assembler::LoadLoad,   0b001001},
          {"storeload",  Assembler::StoreLoad,  0b100100}, // quirk: StoreLoad is as powerful as AnyAny
          {"anyany",     Assembler::AnyAny,     0b100100},
  };

  for (int b1 = 0; b1 < count; b1++) {
    for (int b2 = 0; b2 < count; b2++) {
      for (int b3 = 0; b3 < count; b3++) {
        for (int b4 = 0; b4 < count; b4++) {
          // tty->print_cr("%s + %s + %s + %s", kind[b1].label, kind[b2].label, kind[b3].label, kind[b4].label);

          address start = __ pc();
          __ membar(kind[b1].flavor);
          __ membar(kind[b2].flavor);
          __ membar(kind[b3].flavor);
          __ membar(kind[b4].flavor);
          address end = __ pc();
          __ nop();

          size_t size = pointer_delta(end, start, 1);
          if (AlwaysMergeDMB) {
            // Expect only a single barrier.
            EXPECT_EQ(size, (size_t) NativeMembar::instruction_size);
          } else {
            EXPECT_LE(size, (size_t) NativeMembar::instruction_size * 2);
          }

          // Composite ordering for this group of barriers.
          int composite_mask = kind[b1].mask | kind[b2].mask | kind[b3].mask | kind[b4].mask;

          if (size == NativeMembar::instruction_size) {
            // If there is a single barrier, we can easily test its type.
            switch (composite_mask) {
              case 0b001001:
              case 0b001010:
              case 0b001011:
              case 0b001101:
              case 0b001110:
              case 0b001111:
                // Any combination of Load(Load|Store|Any) gets dmb.ld
                expect_dmbld(start);
                break;
              case 0b010010:
                // Only StoreStore gets dmb.st
                expect_dmbst(start);
                break;
              default:
                // Everything else gets folded into full dmb
                expect_dmb(start);
                break;
            }
          } else if (size == 2 * NativeMembar::instruction_size) {
            // There are two barriers. Make a few sanity checks.
            // They must be different kind
            expect_any_dmb(start);
            expect_any_dmb(start + NativeMembar::instruction_size);
            expect_different_dmb_kind(start);
            if ((composite_mask & 0b100100) != 0) {
              // There was "any" barrier in the group, a full dmb is expected
              expect_dmb_at_least_one(start);
            } else {
              // Otherwise expect no full dmb
              expect_dmb_none(start);
            }
          } else {
            // Merging code does not produce this result.
            FAIL();
          }
        }
      }
    }
  }

  BufferBlob::free(b);
}

TEST_VM(AssemblerAArch64, merge_dmb_all_kinds_1) {
  FlagSetting fs(AlwaysMergeDMB, true);
  test_merge_dmb_all_kinds();
}

TEST_VM(AssemblerAArch64, merge_dmb_all_kinds_2) {
  FlagSetting fs(AlwaysMergeDMB, false);
  test_merge_dmb_all_kinds();
}

TEST_VM(AssemblerAArch64, merge_ldst) {
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  {
    Label l;
    // merge ld/st into ldp/stp
    __ ldr(r0, Address(sp, 8));
    __ ldr(r1, Address(sp, 0));
    __ nop();
    __ str(r0, Address(sp, 0));
    __ str(r1, Address(sp, 8));
    __ nop();
    __ ldrw(r0, Address(sp, 0));
    __ ldrw(r1, Address(sp, 4));
    __ nop();
    __ strw(r0, Address(sp, 4));
    __ strw(r1, Address(sp, 0));
    __ nop();
    // can not merge
    __ ldrw(r0, Address(sp, 4));
    __ ldr(r1, Address(sp, 8));
    __ nop();
    __ ldrw(r0, Address(sp, 0));
    __ ldrw(r1, Address(sp, 8));
    __ nop();
    __ str(r0, Address(sp, 0));
    __ bind(l);                     // block by label
    __ str(r1, Address(sp, 8));
    __ nop();
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns1[] = {
    0xa94003e1, // ldp x1, x0, [sp]
    0xd503201f, // nop
    0xa90007e0, // stp x0, x1, [sp]
    0xd503201f, // nop
    0x294007e0, // ldp w0, w1, [sp]
    0xd503201f, // nop
    0x290003e1, // stp w1, w0, [sp]
    0xd503201f, // nop
    0xb94007e0, // ldr w0, [sp, 4]
    0xf94007e1, // ldr x1, [sp, 8]
    0xd503201f, // nop
    0xb94003e0, // ldr w0, [sp]
    0xb9400be1, // ldr w1, [sp, 8]
    0xd503201f, // nop
    0xf90003e0, // str x0, [sp]
    0xf90007e1, // str x1, [sp, 8]
    0xd503201f, // nop
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns1));
  asm_check((const unsigned int *)code.insts()->start(), insns1, sizeof insns1 / sizeof insns1[0]);

  BufferBlob::free(b);
}

TEST_VM(AssemblerAArch64, merge_ldst_after_expand) {
  ResourceMark rm;
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  code.set_blob(b);
  MacroAssembler _masm(&code);

  {
    __ ldr(r0, Address(sp, 8));
    code.insts()->maybe_expand_to_ensure_remaining(10000);
    __ ldr(r1, Address(sp, 0));
    __ nop();
    __ str(r0, Address(sp, 0));
    code.insts()->maybe_expand_to_ensure_remaining(100000);
    __ str(r1, Address(sp, 8));
    __ nop();
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns[] = {
    0xa94003e1, // ldp x1, x0, [sp]
    0xd503201f, // nop
    0xa90007e0, // stp x0, x1, [sp]
    0xd503201f, // nop
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns));
  asm_check((const unsigned int *)code.insts()->start(), insns, sizeof insns / sizeof insns[0]);
}

TEST_VM(AssemblerAArch64, native_instruction_load_predicates) {
  static uint32_t insns[] = {
    0x58000000, // ldr x0, #0
    0x18000000, // ldr w0, #0
    0x1C000000, // ldr s0, #0 (VR bit set to 1, enabling SIMD/FP register)
  };

  NativeInstruction* ni_ldr = nativeInstruction_at(&insns[0]);
  EXPECT_TRUE(ni_ldr->is_load_literal());
  EXPECT_TRUE(ni_ldr->is_ldr_gpr_literal());
  EXPECT_FALSE(ni_ldr->is_ldrw_gpr_literal());

  NativeInstruction* ni_ldrw = nativeInstruction_at(&insns[1]);
  EXPECT_TRUE(ni_ldrw->is_load_literal());
  EXPECT_FALSE(ni_ldrw->is_ldr_gpr_literal());
  EXPECT_TRUE(ni_ldrw->is_ldrw_gpr_literal());

  NativeInstruction* ni_ldrs = nativeInstruction_at(&insns[2]);
  EXPECT_TRUE(ni_ldrs->is_load_literal());
  EXPECT_FALSE(ni_ldrs->is_ldr_gpr_literal());
  EXPECT_FALSE(ni_ldrs->is_ldrw_gpr_literal());
}

struct GtestFriendToMacroAssembler {

  typedef MacroAssembler::KlassDecodeMode Mode;

  typedef address (*decode_function)(narrowKlass encoded);
  typedef narrowKlass (*encode_function)(address decoded);

  using CKP = CompressedKlassPointers;
  using MA = MacroAssembler;

  static void build_and_run_encode_decode_klass(address base, int shift,
                                                Mode expected_mode) {

    if ((shift + CKP::narrow_klass_pointer_bits()) > 32) {
      return; // unsupported
    }

    LOG_HERE("base " PTR_FORMAT " shift %d => mode %d: ",
             p2u(base), shift, (int)expected_mode);

    // Test if the given base+shift value (with an assumed maximum Klass* range)
    // yields the expected decode mode
    const Mode real_mode = MA::klass_decode_mode(base, shift, CKP::max_klass_range_size());

    ASSERT_EQ(real_mode, expected_mode) << " different mode?";

    // Now generate encode and decode functions for this base and shift ...
    BufferBlob* bb = BufferBlob::create("test_decode_klass", 512);
    CodeBuffer code(bb);
    address entry_encode = nullptr;
    address entry_decode = nullptr;

    {
      MA masm(&code);

      entry_encode = masm.pc();
      masm.emit_encode_klass_not_null(c_rarg0,    // x0: dst+return
                                      c_rarg0,    // x0: src
                                      rscratch1,  // x8: tmp
                                      base, shift,
                                      real_mode);
      masm.ret(lr);

      entry_decode = masm.pc();
      masm.emit_decode_klass_not_null(c_rarg0,    // x0: dst+return
                                      c_rarg0,    // x0: src
                                      rscratch1,  // x8: tmp
                                      base, shift,
                                      real_mode);
      masm.ret(lr);

      masm.invalidate_icache();
    }

    {
      MACOS_AARCH64_ONLY(ThreadWXEnable wx(WXExec, Thread::current()));

      // ... and call it with some values spread over the full width of the narrowKlass range.
      const narrowKlass highest = right_n_bits<narrowKlass>(CKP::narrow_klass_pointer_bits());

      const struct { narrowKlass encoded; address decoded; } testvalues [] = {
          { 0, base },
          // The highest value we can express with the current narrowKlass width
          { highest, (address)(p2u(base) + ((uint64_t)highest << shift)) },
          // midpoint
          { highest / 2, (address)(p2u(base) + (((uint64_t)highest / 2) << shift)) }
      };
      constexpr int num_testvalues = sizeof(testvalues) / sizeof(testvalues[0]);

      for (int i = 0; i < num_testvalues; i++) {
        const narrowKlass encoded = testvalues[i].encoded;
        const address decoded = testvalues[i].decoded;

        const narrowKlass encoded_real = ((encode_function)entry_encode)(decoded);
        LOG_HERE("   encode: " PTR_FORMAT " => " UINT32_FORMAT_X, p2u(decoded), encoded_real);
        EXPECT_EQ(encoded_real, encoded) << " bad encode?";

        const address decoded_real = ((decode_function)entry_decode)(encoded);
        LOG_HERE("   decode: " UINT32_FORMAT_X " => " PTR_FORMAT, encoded, p2u(decoded_real));
        EXPECT_EQ(decoded_real, decoded) << " bad decode?";
      }
    }
    BufferBlob::free(bb);
  }

  static void test_decode_encode_klass() {

    for (int shift = 0; shift < CKP::max_shift(); shift++) {

      // test zero-based
      build_and_run_encode_decode_klass((address)nullptr, shift, MA::KlassDecodeZero);

      // test XOR-based encoding
      // Base must be a valid immediate that does not intersect the highest left-shifted nKlass
      const int lowest_xor_base_bit = 32;
      const int highest_xor_base_bit = 51; // highest user address space bit on all our platforms

      // Highest base bit set
      build_and_run_encode_decode_klass((address)nth_bit(highest_xor_base_bit), shift, MA::KlassDecodeXor);
      // lowest base bit set
      build_and_run_encode_decode_klass((address)nth_bit(lowest_xor_base_bit), shift, MA::KlassDecodeXor);
      // all base bits set
      build_and_run_encode_decode_klass((address)(right_n_bits(highest_xor_base_bit - lowest_xor_base_bit) << lowest_xor_base_bit),
          shift, MA::KlassDecodeXor);

      // test Fallback mode.
      // We take fallback mode if base has low bits that intersect with nKlass, and/or if it is not a
      // valid logical immediate

      // Not a logical immediate
      build_and_run_encode_decode_klass((address)0x0000'A000'0000'0000ULL,
                                        shift, MA::KlassDecodeFallback);
      build_and_run_encode_decode_klass((address)0x0000'0005'0000'0000ULL,
                                        shift, MA::KlassDecodeFallback);

      // Base spills into lower bits
      build_and_run_encode_decode_klass((address)(0x2'0000'0000ULL + os::vm_page_size()),
                                        shift, MA::KlassDecodeFallback);
      build_and_run_encode_decode_klass((address)(0x2'0000'0000ULL - os::vm_page_size()),
                                        shift, MA::KlassDecodeFallback);

      // a base that has ones in all four quadrants to trigger the full movz+3*movk path
      // when loading the immediate
      build_and_run_encode_decode_klass((address)right_n_bits(52),
                                        shift, MA::KlassDecodeFallback);

      // spread over multiple 16-bit quadrants and not encodable as immediate,
      // no other mode would work
      build_and_run_encode_decode_klass((address)0x00AA'AAA0'0000'0000ULL,
                                        shift, MA::KlassDecodeFallback);
    }
  }
};

// Run this with and without UseCompactObjectHeaders
TEST_VM(AssemblerAArch64, decode_encode_klass_not_null) {
  GtestFriendToMacroAssembler::test_decode_encode_klass();
}
TEST_VM(AssemblerAArch64, merge_simd_ldst) {
  FlagSetting fs(AvoidUnalignedAccesses, false);
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  {
    Label l;
    __ ldrq(v0, Address(sp, 16));
    __ ldrq(v1, Address(sp, 0));
    __ nop();
    __ strq(v0, Address(sp, 0));
    __ strq(v1, Address(sp, 16));
    __ nop();
    __ ldrd(v0, Address(sp, 0));
    __ ldrd(v1, Address(sp, 8));
    __ nop();
    __ strd(v0, Address(sp, 8));
    __ strd(v1, Address(sp, 0));
    __ nop();
    __ ldrs(v0, Address(sp, 4));
    __ ldrs(v1, Address(sp, 8));
    __ nop();
    __ strs(v1, Address(sp, 8));
    __ strs(v0, Address(sp, 4));
    __ nop();
    __ ldr(v1, __ Q, Address(sp, 16));
    __ ldr(v0, __ Q, Address(sp, 32));
    __ nop();
    __ str(v0, __ Q, Address(sp, 0));
    __ str(v1, __ Q, Address(sp, 16));
    __ nop();
    __ ldr(v0, __ D, Address(sp, 0));
    __ ldr(v1, __ D, Address(sp, 8));
    __ nop();
    __ str(v0, __ D, Address(sp, 8));
    __ str(v1, __ D, Address(sp, 0));
    __ nop();
    __ ldr(v0, __ S, Address(sp, 4));
    __ ldr(v1, __ S, Address(sp, 8));
    __ nop();
    __ str(v1, __ S, Address(sp, 8));
    __ str(v0, __ S, Address(sp, 4));
    __ nop();
    // can not merge
    __ strd(v0, Address(sp, 0));
    __ bind(l);                     // block by label
    __ strd(v1, Address(sp, 8));
    __ nop();
    __ ldrd(v0, Address(sp, 4));
    __ ldrq(v1, Address(sp, 8));
    __ nop();
    __ ldrd(v0, Address(sp, 0));
    __ ldrd(v0, Address(sp, 8));
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns[] = {
    0xad4003e1,        // ldp     q1, q0, [sp]
    0xd503201f,        // nop
    0xad0007e0,        // stp     q0, q1, [sp]
    0xd503201f,        // nop
    0x6d4007e0,        // ldp     d0, d1, [sp]
    0xd503201f,        // nop
    0x6d0003e1,        // stp     d1, d0, [sp]
    0xd503201f,        // nop
    0x2d4087e0,        // ldp     s0, s1, [sp, #4]
    0xd503201f,        // nop
    0x2d0087e0,        // stp     s0, s1, [sp, #4]
    0xd503201f,        // nop
    0xad4083e1,        // ldp     q1, q0, [sp, #16]
    0xd503201f,        // nop
    0xad0007e0,        // stp     q0, q1, [sp]
    0xd503201f,        // nop
    0x6d4007e0,        // ldp     d0, d1, [sp]
    0xd503201f,        // nop
    0x6d0003e1,        // stp     d1, d0, [sp]
    0xd503201f,        // nop
    0x2d4087e0,        // ldp     s0, s1, [sp, #4]
    0xd503201f,        // nop
    0x2d0087e0,        // stp     s0, s1, [sp, #4]
    0xd503201f,        // nop
    0xfd0003e0,        // str     d0, [sp]
    0xfd0007e1,        // str     d1, [sp, #8]
    0xd503201f,        // nop
    0xfc4043e0,        // ldur    d0, [sp, #4]
    0x3cc083e1,        // ldur    q1, [sp, #8]
    0xd503201f,        // nop
    0xfd4003e0,        // ldr     d0, [sp]
    0xfd4007e0,        // ldr     d0, [sp, #8]
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns));
  asm_check((const unsigned int *)code.insts()->start(), insns, sizeof insns / sizeof insns[0]);
  BufferBlob::free(b);
}

TEST_VM(AssemblerAArch64, literal_register_load) {
  ResourceMark rm;
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  {
    __ ldrs(v2, InternalAddress(__ pc() + 8));
    __ ldrq(v0, InternalAddress(__ pc() + 4));
    __ ldrd(v1, InternalAddress(__ pc()));
    __ nop();
    __ ldr(v2, __ S, InternalAddress(__ pc() + 8));
    __ ldr(v0, __ Q, InternalAddress(__ pc() + 4));
    __ ldr(v1, __ D, InternalAddress(__ pc()));
    __ nop();
    __ ldrs(v2, r0);
    __ ldrq(v0, r1);
    __ ldrd(v1, r2);
    __ nop();
    __ ldr(v2, __ S, r0);
    __ ldr(v0, __ Q, r1);
    __ ldr(v1, __ D, r2);
    __ nop();
  }
  asm_dump(code.insts()->start(), code.insts()->end());
  static const unsigned int insns[] = {
    0x1c000042,  // ldr     s2, <label>
    0x9c000020,  // ldr     q0, <label>
    0x5c000001,  // ldr     d1, <label>
    0xd503201f,  // nop
    0x1c000042,  // ldr     s2, <label>
    0x9c000020,  // ldr     q0, <label>
    0x5c000001,  // ldr     d1, <label>
    0xd503201f,  // nop
    0xbd400002,  // ldr     s2, [x0]
    0x3dc00020,  // ldr     q0, [x1]
    0xfd400041,  // ldr     d1, [x2]
    0xd503201f,  // nop
    0xbd400002,  // ldr     s2, [x0]
    0x3dc00020,  // ldr     q0, [x1]
    0xfd400041,  // ldr     d1, [x2]
    0xd503201f,  // nop
  };
  EXPECT_EQ(code.insts()->size(), (CodeSection::csize_t)(sizeof insns));
  asm_check((const unsigned int *)code.insts()->start(), insns, sizeof insns / sizeof insns[0]);
  BufferBlob::free(b);
}

TEST_VM(AssemblerAArch64, rt_call_far_call_tmp) {
  BufferBlob* b = BufferBlob::create("aarch64Test", 400);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);

  address dest = b->content_begin();
  if (MacroAssembler::target_needs_far_branch(dest)) {
    __ rt_call(dest, r10);
    asm_dump(code.insts()->start(), code.insts()->end());
    const unsigned int insn = *(const unsigned int *)code.insts()->start();
    EXPECT_EQ(insn & 0x9f000000, 0x90000000u) << "expected adrp";
    EXPECT_EQ(insn & 0x1f, (unsigned int)r10->encoding()) << "far call must use the given tmp register";
  }
  BufferBlob::free(b);
}

#endif  // AARCH64
