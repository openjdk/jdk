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

package compiler.c2.igvn;

import compiler.lib.generators.*;
import compiler.lib.ir_framework.*;
import java.util.Objects;
import jdk.test.lib.Asserts;

/*
 * @test
 * @bug 8401080
 * @key randomness
 * @summary Check that the IGVN pass revisits masked sums when a cast input changes.
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

public class TestMissingAndAfterCastIdealization {
    private static final Generator<Integer> INTS = Generators.G.ints();
    private static final Generator<Long> LONGS = Generators.G.longs();

    private static final RestrictableGenerator<Integer> INT_SHIFTS = Generators.G.ints()
                                                                               .restricted(1, Integer.SIZE - 8);
    private static final RestrictableGenerator<Integer> LONG_SHIFTS = Generators.G.ints()
                                                                                .restricted(1, Long.SIZE - 8);

    private static final int SHIFT_I = INT_SHIFTS.next();
    private static final int SHIFT_L = LONG_SHIFTS.next();

    private static final int MASK_I = Generators.G.ints().restricted(1, (1 << SHIFT_I) - 1).next();
    private static final long MASK_L = Generators.G.longs().restricted(1L, (1L << SHIFT_L) - 1).next();

    public static void main(String[] args) {
        TestFramework.runWithFlags("-XX:+IgnoreUnrecognizedVMOptions",
                                   "-XX:VerifyIterativeGVN=1110");
    }

    @Test
    @IR(phase = CompilePhase.AFTER_PARSING,
        counts = {IRNode.CAST_LL, "> 0",
                  IRNode.ADD_L, "1",
                  IRNode.AND_L, "1"})
    @IR(phase = CompilePhase.BEFORE_MATCHING,
        failOn = IRNode.ADD_L,
        counts = {IRNode.AND_L, "1"})
    public static long testLong(long base, long i, long n, boolean b) {
        long o = i << SHIFT_L;
        if (b) {
            Objects.checkIndex(o, n);
        }
        Objects.checkIndex(o, n);
        return (base + o) & MASK_L;
    }

    @Test
    @IR(phase = CompilePhase.AFTER_PARSING,
        counts = {IRNode.CAST_II, "> 0",
                  IRNode.ADD_I, "1",
                  IRNode.AND_I, "1"})
    @IR(phase = CompilePhase.BEFORE_MATCHING,
        failOn = IRNode.ADD_I,
        counts = {IRNode.AND_I, "1"})
    public static int testInt(int base, int i, int n, boolean b) {
        int o = i << SHIFT_I;
        if (b) {
            Objects.checkIndex(o, n);
        }
        Objects.checkIndex(o, n);
        return (base + o) & MASK_I;
    }

    @Test
    @IR(phase = CompilePhase.AFTER_PARSING,
        counts = {IRNode.CAST_II, "> 0",
                  IRNode.CONV_I2L, "1",
                  IRNode.ADD_L, "1",
                  IRNode.AND_L, "1"})
    @IR(phase = CompilePhase.BEFORE_MATCHING,
        failOn = IRNode.ADD_L,
        counts = {IRNode.AND_L, "1"})
    public static long testIntToLong(long base, int i, int n, boolean b) {
        int o = i << SHIFT_I;
        if (b) {
            Objects.checkIndex(o, n);
        }
        Objects.checkIndex(o, n);
        return (base + (long) o) & MASK_I;
    }

    @Run(test = {"testLong", "testInt", "testIntToLong"})
    public static void run() {
        for (int i = 0; i < 100; i++) {
            boolean b = (i & 1) == 0;
            int baseI = INTS.next();
            long baseL = LONGS.next();
            Asserts.assertEQ(testLong(baseL, i, Long.MAX_VALUE, b), baseL & MASK_L);
            Asserts.assertEQ(testInt(baseI, i, Integer.MAX_VALUE, b), baseI & MASK_I);
            Asserts.assertEQ(testIntToLong(baseL, i, Integer.MAX_VALUE, b), baseL & MASK_I);
        }
    }
}
