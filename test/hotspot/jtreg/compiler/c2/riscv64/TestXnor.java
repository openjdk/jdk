/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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

/**
 * @test
 * @bug 8388924
 * @key randomness
 * @summary Test that C2 selects the Zbb xnor instruction for ~(a ^ b)
 * @library /test/lib /
 * @requires os.arch == "riscv64" & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*zbb.*"
 * @run driver compiler.c2.riscv64.TestXnor
 */

package compiler.c2.riscv64;

import compiler.lib.ir_framework.CompilePhase;
import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.Run;
import compiler.lib.ir_framework.RunInfo;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import jdk.test.lib.Asserts;

public class TestXnor {
    public static void main(String[] args) {
        TestFramework.runWithFlags("-XX:-TieredCompilation",
                                   "-XX:+UnlockDiagnosticVMOptions", "-XX:+UseZbb");
    }

    @Test
    @IR(counts = {"xnorI_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static int xnorInt(int a, int b) {
        return ~(a ^ b);
    }

    @Test
    @IR(counts = {"xnorI_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static int xnorIntCommuted(int a, int b) {
        return a ^ ~b;
    }

    @Test
    @IR(counts = {"xnorI_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static int xnorIntCommuted2(int a, int b) {
        return ~a ^ b;
    }

    @Run(test = {"xnorInt", "xnorIntCommuted", "xnorIntCommuted2"})
    static void runInt() {
        int a = RunInfo.getRandom().nextInt();
        int b = RunInfo.getRandom().nextInt();
        int expected = ~(a ^ b);
        Asserts.assertEQ(xnorInt(a, b), expected);
        Asserts.assertEQ(xnorIntCommuted(a, b), expected);
        Asserts.assertEQ(xnorIntCommuted2(a, b), expected);
    }

    @Test
    @IR(counts = {"xnorL_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static long xnorLong(long a, long b) {
        return ~(a ^ b);
    }

    @Test
    @IR(counts = {"xnorL_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static long xnorLongCommuted(long a, long b) {
        return a ^ ~b;
    }

    @Test
    @IR(counts = {"xnorL_reg_reg_b", "1"}, phase = CompilePhase.FINAL_CODE)
    static long xnorLongCommuted2(long a, long b) {
        return ~a ^ b;
    }

    @Run(test = {"xnorLong", "xnorLongCommuted", "xnorLongCommuted2"})
    static void runLong() {
        long a = RunInfo.getRandom().nextLong();
        long b = RunInfo.getRandom().nextLong();
        long expected = ~(a ^ b);
        Asserts.assertEQ(xnorLong(a, b), expected);
        Asserts.assertEQ(xnorLongCommuted(a, b), expected);
        Asserts.assertEQ(xnorLongCommuted2(a, b), expected);
    }
}
