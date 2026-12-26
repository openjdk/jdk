/*
 * Copyright 2026 Arm Limited and/or its affiliates.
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
 * @bug 8396964
 * @summary Test scalar popcount.
 * @requires vm.compiler2.enabled
 * @library /test/lib /
 * @run driver compiler.vectorization.TestScalarPopCount
 */

package compiler.vectorization;

import compiler.lib.ir_framework.*;
import jdk.test.lib.Asserts;

public class TestScalarPopCount {

    private static final int SIZE = 543;

    static int[] iinp = new int[SIZE];
    static long[] linp = new long[SIZE];
    static int[] iout = new int[SIZE];
    static int[] lout = new int[SIZE];
    static int[] lout2 = new int[SIZE];

    static {
        int[] ints = {0, -1, -2, Integer.MAX_VALUE, 0x5555_5555, 0xaaaa_aaaa, Integer.MIN_VALUE, 0xffff};
        long[] longs = {0, -1, -2, Long.MAX_VALUE, 0x5555_5555_5555_5555L, 0xaaaa_aaaa_aaaa_aaaaL,
                        Long.MIN_VALUE, 1L << 32};
        for (int i = 0; i < SIZE; i++) {
            iinp[i] = ints[i % ints.length];
            linp[i] = longs[i % longs.length];
        }
    }

    public static void main(String[] args) {
        TestFramework framework = new TestFramework();
        framework.addFlags("-XX:-TieredCompilation");
        framework.addScenarios(new Scenario(0, "-XX:+UseSuperWord"),
                               new Scenario(1, "-XX:-UseSuperWord"));
        framework.start();
    }

    @DontCompile
    private static int expectedIntBitCount(int value) {
        return Integer.bitCount(value);
    }

    @DontCompile
    private static int expectedLongBitCount(long value) {
        return Long.bitCount(value);
    }

    @Test
    @IR(counts = {IRNode.AARCH64_POPCOUNT_I_MEM_SVE, "> 0"},
        applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.AARCH64_POPCOUNT_I_MEM_NEON, "> 0"},
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public void intBitCountLoad() {
        for (int i = 0; i < SIZE; i++) {
            iout[i] = Integer.bitCount(iinp[i]);
        }
    }

    @Check(test = "intBitCountLoad")
    public void checkIntBitCountLoad() {
        for (int i = 0; i < SIZE; i++) {
            Asserts.assertEquals(iout[i], expectedIntBitCount(iinp[i]));
        }
    }

    @Test
    @IR(counts = {IRNode.AARCH64_POPCOUNT_I_SVE, "> 0"},
        applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.AARCH64_POPCOUNT_I_NEON, "> 0"},
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public void intBitCount() {
        for (int i = 0; i < SIZE; i++) {
            iout[i] = Integer.bitCount(iinp[i] + 1);
        }
    }

    @Check(test = "intBitCount")
    public void checkIntBitCount() {
        for (int i = 0; i < SIZE; i++) {
            Asserts.assertEquals(iout[i], expectedIntBitCount(iinp[i] + 1));
        }
    }

    @Test
    @IR(counts = {IRNode.AARCH64_POPCOUNT_L_MEM_SVE, "> 0"},
        applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.AARCH64_POPCOUNT_L_MEM_NEON, "> 0"},
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public void longBitCountLoad() {
        for (int i = 0; i < SIZE; i++) {
            int value = Long.bitCount(linp[i]);
            lout[i] = value;
            lout2[i] = value;
        }
    }

    @Check(test = "longBitCountLoad")
    public void checkLongBitCountLoad() {
        for (int i = 0; i < SIZE; i++) {
            int expected = expectedLongBitCount(linp[i]);
            Asserts.assertEquals(lout[i], expected);
            Asserts.assertEquals(lout2[i], expected);
        }
    }

    @Test
    @IR(counts = {IRNode.AARCH64_POPCOUNT_L_SVE, "> 0"},
        applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.AARCH64_POPCOUNT_L_NEON, "> 0"},
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public void longBitCount() {
        for (int i = 0; i < SIZE; i++) {
            lout[i] = Long.bitCount(linp[i] + 1);
        }
    }

    @Check(test = "longBitCount")
    public void checkLongBitCount() {
        for (int i = 0; i < SIZE; i++) {
            Asserts.assertEquals(lout[i], expectedLongBitCount(linp[i] + 1));
        }
    }
}
