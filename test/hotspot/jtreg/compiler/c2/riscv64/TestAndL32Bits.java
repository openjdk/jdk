/*
 * Copyright (c) 2026, Alibaba Group Holding Limited. All Rights Reserved.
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

/*
 * @test id=zba
 * @summary Test that a 64-bit AND with a low 32-bit mask zero-extends without loading the mask
 * @library /test/lib /
 * @requires os.arch == "riscv64" & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*zba.*"
 * @run driver compiler.c2.riscv64.TestAndL32Bits -XX:+UseZba
 */

/*
 * @test id=no-zba
 * @summary Test that a 64-bit AND with a low 32-bit mask zero-extends without loading the mask
 * @library /test/lib /
 * @requires os.arch == "riscv64" & vm.compiler2.enabled
 * @run driver compiler.c2.riscv64.TestAndL32Bits -XX:-UseZba
 */

package compiler.c2.riscv64;

import compiler.lib.ir_framework.CompilePhase;
import compiler.lib.ir_framework.DontCompile;
import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.Run;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import jdk.test.lib.Asserts;

public class TestAndL32Bits {
    private static final String ANDL_32B = "\\bandL_32bits\\b";
    private static final String ANDL_32B_ZBA = "\\bandL_32bits_b\\b";

    private static final long[] VALUES = {
        0L, 1L, -1L, Long.MIN_VALUE, Long.MAX_VALUE,
        0x1234_5678_9abc_def0L, 0xffff_ffffL
    };

    public static void main(String[] args) {
        TestFramework.runWithFlags(args);
    }

    @Test
    @IR(counts = {ANDL_32B, "1"}, failOn = {"loadConL"},
        applyIf = {"UseZba", "false"}, phase = CompilePhase.FINAL_CODE)
    @IR(counts = {ANDL_32B_ZBA, "1"}, failOn = {"loadConL"},
        applyIf = {"UseZba", "true"}, phase = CompilePhase.FINAL_CODE)
    static long maskLow32(long value) {
        return value & 0xffff_ffffL;
    }

    @Run(test = "maskLow32")
    static void runTests() {
        for (long value : VALUES) {
            verify(value);
        }
    }

    @DontCompile
    static void verify(long value) {
        Asserts.assertEQ(maskLow32(value), value & 0xffff_ffffL);
    }
}