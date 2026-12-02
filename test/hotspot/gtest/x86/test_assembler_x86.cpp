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

#endif // X86
