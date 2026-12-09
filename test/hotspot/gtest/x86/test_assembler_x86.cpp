/*
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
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

#if defined(X86) && !defined(ZERO)

#include "utilities/vmassert_uninstall.hpp"
#include <cstring>
#include "utilities/vmassert_reinstall.hpp"

#include "asm/assembler.hpp"
#include "asm/assembler.inline.hpp"
#include "asm/macroAssembler.hpp"
#include "code/codeCache.hpp"
#include "memory/resourceArea.hpp"

#include "unittest.hpp"

#define __ _masm.

static void print_bytes(stringStream& ss, const char* label, const uint8_t* bytes, size_t len) {
  ss.print("%s", label);
  for (size_t i = 0; i < len; i++) {
    ss.print("%02x ", bytes[i]);
  }
  ss.cr();
}

// Compares the code emitted by OpenJDK against the code produced by the GNU assembler,
// one instruction at a time.
//
//   emitted      - bytes emitted by OpenJDK's assembler
//   emitted_size - number of bytes emitted
//   expected     - bytes produced by the GNU assembler, for ALL instructions
//   inst_lens    - length in bytes of each instruction
//   inst_strs    - source text of each instruction, for error messages
//   inst_enabled - false if the instruction was not emitted because the CPU
//                  lacks a required feature (for example APX)
//   num_insts    - number of instructions
//
// Expected:  [ instruction 0 ][ instruction 1 ][ instruction 2 ]
//              always present    always present    always present
//
// Emitted:   [ instruction 0 ][ instruction 2 ]
//              if enabled        if enabled

static void asm_check(const uint8_t* emitted, size_t emitted_size, const uint8_t* expected,
                      const unsigned int* inst_lens, const char* inst_strs[], const bool* inst_enabled,
                      size_t num_insts) {
  ResourceMark rm;
  // The offsets act as sliding pointers into their streams:
  // expected_offset moves past every instruction, while emitted_offset moves only when enabled.
  size_t emitted_offset = 0;
  size_t expected_offset = 0;

  for (size_t i = 0; i < num_insts; i++) {
    const size_t len = inst_lens[i];
    // Skip this instruction if it is not enabled on the current CPU.
    if (inst_enabled[i]) {
      // Check that the remaining emitted bytes contain this entire instruction.
      if (len > emitted_size - emitted_offset) {
        ADD_FAILURE() << inst_strs[i] << "\nemitted code ended before this instruction";
        return;
      }

      const uint8_t* emitted_inst = emitted + emitted_offset;
      const uint8_t* expected_inst = expected + expected_offset;
      emitted_offset += len;

      if (std::memcmp(emitted_inst, expected_inst, len) != 0) {
        stringStream ss;
        ss.print_cr("%s", inst_strs[i]);
        print_bytes(ss, "OpenJDK:       ", emitted_inst, len);
        print_bytes(ss, "GNU Assembler: ", expected_inst, len);
        ADD_FAILURE() << ss.as_string();
      }

      // The instruction decoder used must agree with the GNU assembler on the
      // length of EVEX-encoded instructions.
      if (emitted_inst[0] == 0x62) {
        address inst = const_cast<address>(emitted_inst);
        EXPECT_EQ(inst + len, Assembler::locate_next_instruction(inst))
          << inst_strs[i] << ": locate_next_instruction found the wrong instruction end";
      }
    }

    expected_offset += len;
  }

  EXPECT_EQ(emitted_offset, emitted_size) << "OpenJDK emitted more code than expected";
}

// The instructions in asmtest.out.h are emitted only if the CPU supports the features they require.
// This test must not change global CPU feature state, since compiler threads read it concurrently.
TEST_VM(AssemblerX86, validate) {
  BufferBlob* b = BufferBlob::create("x64Test", 5000000);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);
  address entry = __ pc();

  // To build asmtest.out.h, ensure you have binutils version 2.34 or higher, then run:
  // python3 x86-asmtest.py | expand > asmtest.out.h to generate tests with random inputs
  // python3 x86-asmtest.py --full | expand > asmtest.out.h to generate tests with all possible inputs
#include "asmtest.out.h"

  const size_t num_insts = sizeof(insns_lens) / sizeof(insns_lens[0]);
  static_assert(sizeof(insns_enabled) / sizeof(insns_enabled[0]) == num_insts, "insns_enabled and insns_lens differ in length");
  const size_t emitted_size = __ pc() - entry;
  asm_check((const uint8_t*)entry, emitted_size, (const uint8_t*)insns, insns_lens, insns_strs, insns_enabled, num_insts);
  BufferBlob::free(b);
}

// Checks an EVEX instruction emitted at [start, end): the decoder must find its end,
// and for a RIP-relative operand the emitted displacement must resolve to target.
static void check_evex_locate(address start, address end, address target, const char* insn) {
  ASSERT_EQ(0x62, start[0]) << insn << ": expected an EVEX encoding";
  EXPECT_EQ(end, Assembler::locate_next_instruction(start)) << insn << ": wrong instruction end";
  if (target != nullptr) {
    address disp = Assembler::locate_operand(start, Assembler::disp32_operand);
    EXPECT_EQ(target, end + *(int32_t*)disp) << insn << ": wrong RIP-relative displacement";
  }
}

// Assembler::locate_operand decodes EVEX instructions with memory operands in all opcode
// maps, including APX map 4, with and without immediates.
TEST_VM(AssemblerX86, locate_evex) {
  if (UseAVX <= 2) {
    return; // EVEX encodings are not emitted
  }
  ResourceMark rm;
  BufferBlob* b = BufferBlob::create("x64LocateTest", 64 * K);
  CodeBuffer code(b);
  MacroAssembler _masm(&code);
  address target = __ pc();

  const bool has_evex = VM_Version::supports_evex();
  const bool avx512bw = VM_Version::supports_avx512bw();
  const bool avx512dq = VM_Version::supports_avx512dq();
  const bool avx512vl = VM_Version::supports_avx512vl();
  const bool avx10_2 = VM_Version::supports_avx10_2();
  const bool apx = UseAPX;
  const bool bmi2 = VM_Version::supports_bmi2();
  const bool popcnt = VM_Version::supports_popcnt();
  const bool tzcnt = UseCountTrailingZerosInstruction;
  // The vector length does not affect the instruction length, so one length
  // is enough. 512-bit is used because, unlike 128/256-bit with xmm16+, it does not
  // require AVX512VL.
  const int vlen = Assembler::AVX_512bit;

  // Names for the bool arguments of the Assembler
  enum Masking : bool { ZeroMasking = false, MergeMasking = true };  // merge
  enum Signedness : bool { Unsigned = false, Signed = true };         // is_signed
  enum Flags : bool { SetFlags = false, NoFlags = true };             // no_flags (APX)

  // Each instruction is emitted with every addressing mode. The modes encode the
  // memory operand with different lengths, and the decoder must skip all of them
  // to find the immediate (if any) and the end of the instruction.
  enum AddressingMode {
    Disp32,       // [base + index*scale + disp32]
    Disp8,        // [base + disp8], EVEX compressed displacement
    RipRelative,  // [rip + disp32], as emitted for an AddressLiteral
    ExtendedGPRs, // [base + index*scale + disp32] with r16-r31, APX only
    NumAddressingModes
  };

  // Returns the memory operand for mode. A RIP-relative operand is relative to the
  // current pc, so it must be created right before the instruction is emitted.
  auto memory_operand = [&](AddressingMode mode) {
    switch (mode) {
      case Disp32:       return Address(r10, rcx, Address::times_4, 0x12345);
      case Disp8:        return Address(r10, -0x40);
      case RipRelative:  return __ as_Address(InternalAddress(target));
      case ExtendedGPRs: return Address(r17, r20, Address::times_8, 0x12345);
      default:           ShouldNotReachHere(); return Address();
    }
  };

  // Emits an instruction with every addressing mode and checks how it is decoded.
  // emit_insn emits the instruction with the memory operand it is given.
  // Nothing is emitted if the CPU does not support the instruction.
  auto check_evex = [&](bool supported, const char* insn, auto emit_insn) {
    if (!supported) {
      return;
    }
    for (int m = 0; m < NumAddressingModes; m++) {
      const AddressingMode mode = static_cast<AddressingMode>(m);
      if (mode == ExtendedGPRs && !UseAPX) {
        continue; // r16-r31 require APX
      }
      Address adr = memory_operand(mode);
      address start = __ pc();
      emit_insn(adr);
      address end = __ pc();
      check_evex_locate(start, end, (mode == RipRelative) ? target : nullptr, insn);
    }
  };

  // Map 0F: imm8 depends on the opcode
  check_evex(avx512bw, "pinsrw", [&](Address adr) { __ pinsrw(xmm19, adr, 3); });
  check_evex(avx512vl, "pshufd", [&](Address adr) { __ pshufd(xmm28, adr, 0x1b); });

  // Map 0F38: no imm8
  check_evex(has_evex, "evpabsq", [&](Address adr) { __ evpabsq(xmm21, k3, adr, ZeroMasking, vlen); });
  check_evex(has_evex, "vpmaxud", [&](Address adr) { __ vpmaxud(xmm30, xmm17, adr, vlen); });
  check_evex(has_evex, "evpmaxud", [&](Address adr) { __ evpmaxud(xmm24, k5, xmm19, adr, MergeMasking, vlen); });
  check_evex(has_evex, "evpmaxuq", [&](Address adr) { __ evpmaxuq(xmm16, k2, xmm27, adr, MergeMasking, vlen); });

  // Map 0F3A: always imm8
  check_evex(avx512bw, "pinsrb", [&](Address adr) { __ pinsrb(xmm22, adr, 3); });
  check_evex(avx512dq, "pinsrd", [&](Address adr) { __ pinsrd(xmm29, adr, 3); });
  check_evex(avx512dq, "pinsrq", [&](Address adr) { __ pinsrq(xmm18, adr, 1); });
  check_evex(avx512bw, "pextrb", [&](Address adr) { __ pextrb(adr, xmm25, 3); });
  check_evex(avx512bw, "pextrw", [&](Address adr) { __ pextrw(adr, xmm20, 3); });
  check_evex(avx512dq, "pextrd", [&](Address adr) { __ pextrd(adr, xmm31, 3); });
  check_evex(avx512dq, "pextrq", [&](Address adr) { __ pextrq(adr, xmm23, 1); });
  check_evex(avx512vl, "vinsertf128", [&](Address adr) { __ vinsertf128(xmm26, xmm16, adr, 1); });
  check_evex(avx512vl, "vinserti128", [&](Address adr) { __ vinserti128(xmm17, xmm30, adr, 1); });
  check_evex(has_evex, "vinsertf32x4", [&](Address adr) { __ vinsertf32x4(xmm20, xmm29, adr, 3); });
  check_evex(has_evex, "vinserti32x4", [&](Address adr) { __ vinserti32x4(xmm27, xmm18, adr, 3); });
  check_evex(has_evex, "vinsertf64x4", [&](Address adr) { __ vinsertf64x4(xmm31, xmm22, adr, 1); });
  check_evex(avx512vl, "vextractf128", [&](Address adr) { __ vextractf128(adr, xmm19, 1); });
  check_evex(avx512vl, "vextracti128", [&](Address adr) { __ vextracti128(adr, xmm24, 1); });
  check_evex(has_evex, "vextractf32x4", [&](Address adr) { __ vextractf32x4(adr, xmm16, 3); });
  check_evex(has_evex, "vextracti32x4", [&](Address adr) { __ vextracti32x4(adr, xmm28, 3); });
  check_evex(has_evex, "vextractf64x4", [&](Address adr) { __ vextractf64x4(adr, xmm21, 1); });
  check_evex(has_evex, "vextracti64x4", [&](Address adr) { __ vextracti64x4(adr, xmm26, 1); });
  check_evex(has_evex, "vcvtps2ph", [&](Address adr) { __ vcvtps2ph(adr, xmm23, 3, vlen); });
  check_evex(has_evex, "evcvtps2ph", [&](Address adr) { __ evcvtps2ph(adr, k6, xmm18, 3, vlen); });
  check_evex(has_evex, "vpternlogd", [&](Address adr) { __ vpternlogd(xmm25, 0xA8, xmm31, adr, vlen); });
  check_evex(has_evex, "vpternlogq", [&](Address adr) { __ vpternlogq(xmm17, 0xA8, xmm22, adr, vlen); });
  check_evex(has_evex, "evpternlogd", [&](Address adr) { __ evpternlogd(xmm29, 0xA8, k4, xmm20, adr, MergeMasking, vlen); });
  check_evex(has_evex, "evpternlogq", [&](Address adr) { __ evpternlogq(xmm16, 0xA8, k7, xmm26, adr, MergeMasking, vlen); });
  check_evex(has_evex, "evpcmpd", [&](Address adr) { _masm.Assembler::evpcmpd(k5, k3, xmm30, adr, Assembler::lt, Signed, vlen); }); // hidden by MacroAssembler
  check_evex(avx512bw, "evpcmpuw", [&](Address adr) { __ evpcmpuw(k6, xmm19, adr, Assembler::lt, vlen); });
  check_evex(has_evex, "vrndscalepd", [&](Address adr) { __ vrndscalepd(xmm27, adr, 3, vlen); });
  check_evex(avx10_2, "evminmaxps", [&](Address adr) { __ evminmaxps(xmm18, k2, xmm24, adr, MergeMasking, 1, vlen); });
  check_evex(avx10_2, "evminmaxpd", [&](Address adr) { __ evminmaxpd(xmm31, k6, xmm21, adr, MergeMasking, 1, vlen); });
  check_evex(avx10_2, "evminmaxph", [&](Address adr) { __ evminmaxph(xmm22, k1, xmm28, adr, MergeMasking, 1, vlen); });

  // VEX instructions promoted to EVEX by extended GPRs
  check_evex(apx && bmi2, "rorxl", [&](Address adr) { __ rorxl(r23, adr, 3); });
  check_evex(apx && bmi2, "rorxq", [&](Address adr) { __ rorxq(r29, adr, 3); });
  check_evex(apx && bmi2, "shlxl", [&](Address adr) { __ shlxl(r18, adr, r21); });

  // Map 4: imm8
  check_evex(apx, "esall", [&](Address adr) { __ esall(r25, adr, 3, SetFlags); });
  check_evex(apx, "esarq", [&](Address adr) { __ esarq(r19, adr, 3, NoFlags); });
  check_evex(apx, "eshrl", [&](Address adr) { __ eshrl(r30, adr, 3, SetFlags); });
  check_evex(apx, "eorb", [&](Address adr) { __ eorb(r22, adr, 3, SetFlags); });
  check_evex(apx, "eaddl", [&](Address adr) { __ eaddl(r17, adr, 5, SetFlags); });
  check_evex(apx, "esubq", [&](Address adr) { __ esubq(r28, adr, -5, NoFlags); });
  check_evex(apx, "eandl", [&](Address adr) { __ eandl(r20, adr, 0x7f, SetFlags); });
  check_evex(apx, "exorq", [&](Address adr) { __ exorq(r31, adr, 1, NoFlags); });
  check_evex(apx, "eimull", [&](Address adr) { __ eimull(r24, adr, 5, SetFlags); });
  // Map 4: imm32
  check_evex(apx, "eaddq", [&](Address adr) { __ eaddq(r21, adr, 0x12345, SetFlags); });
  check_evex(apx, "esubl", [&](Address adr) { __ esubl(r26, adr, 0x12345, NoFlags); });
  check_evex(apx, "eorq", [&](Address adr) { __ eorq(r18, adr, 0x12345, SetFlags); });
  check_evex(apx, "exorl", [&](Address adr) { __ exorl(r29, adr, 0x12345, NoFlags); });
  check_evex(apx, "eimulq", [&](Address adr) { __ eimulq(r16, adr, 0x12345, SetFlags); });
  // Map 4: no immediate
  check_evex(apx, "eaddl", [&](Address adr) { __ eaddl(r27, r23, adr, SetFlags); });
  check_evex(apx, "eaddq", [&](Address adr) { __ eaddq(r20, adr, r30, NoFlags); });   // memory source first (0x01)
  check_evex(apx, "eorb", [&](Address adr) { __ eorb(r17, adr, r22, SetFlags); });    // byte form
  check_evex(apx, "exorw", [&](Address adr) { __ exorw(r26, r18, adr, NoFlags); });   // 16-bit (pp = 66)
  check_evex(apx, "esall", [&](Address adr) { __ esall(r23, adr, SetFlags); });       // shift by CL (0xD3) vs imm8 (0xC1)
  check_evex(apx, "eimulq", [&](Address adr) { __ eimulq(r29, adr, NoFlags); });      // 0xAF vs 0x69/0x6B
  check_evex(apx, "eincl", [&](Address adr) { __ eincl(r21, adr, SetFlags); });       // Group 5 (0xFF)
  check_evex(apx && popcnt, "epopcntl", [&](Address adr) { __ epopcntl(r24, adr, NoFlags); });  // 0x88
  check_evex(apx && tzcnt, "etzcntq", [&](Address adr) { __ etzcntq(r16, adr, SetFlags); });   // 0xF4, next to 0xF6/0xF7
  check_evex(apx, "ecmovl", [&](Address adr) { __ ecmovl(Assembler::notEqual, r31, r19, adr); }); // 0x40-0x4F
  // Map 4: Group 3 (0xF7) forms other than /0 and /1 have no immediate
  check_evex(apx, "emull", [&](Address adr) { __ emull(adr, SetFlags); });
  check_evex(apx, "emulq", [&](Address adr) { __ emulq(adr, NoFlags); });
  check_evex(apx, "enegl", [&](Address adr) { __ enegl(r19, adr, SetFlags); });
  check_evex(apx, "enegq", [&](Address adr) { __ enegq(r25, adr, NoFlags); });

  BufferBlob::free(b);
}

#endif // X86
