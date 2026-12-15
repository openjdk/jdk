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

/*
 * @test
 * @bug 8400032
 * @key randomness
 * @summary Test AArch64 unsigned widening multiply match rules (umull, umaddl, umsubl, umnegl)
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

package compiler.c2.aarch64;

import compiler.lib.ir_framework.CompilePhase;
import compiler.lib.ir_framework.DontCompile;
import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.Run;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import java.util.Random;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;

public class TestUnsignedMultiplyLong {
    private static final String UMULL = "\\bumulI\\b";
    private static final String UMADDL = "\\bumaddL(_0)?\\b";
    private static final String UMSUBL = "\\bumsubL\\b";
    private static final String UMNEGL = "\\bumnegL(_[01])?\\b";
    private static final String CONV_UI2L = "\\bconvUI2L_reg_reg\\b";
    private static final String CONV_I2L = "\\bconvI2L_reg_reg\\b";
    private static final String CONV_L2I = "\\bconvL2I_reg\\b";
    private static final String AND_L_IMM = "\\bandL_reg_imm\\b";
    private static final String LOAD_I2L = "\\bloadI2L\\b";
    private static final String LOAD_I_VOLATILE = "\\bloadI_volatile\\b";
    private static final String MUL_L = "\\bmulL\\b";
    private static final String MADD_L = "\\bmaddL(_0)?\\b";
    private static final String MSUB_L = "\\bmsubL\\b";
    private static final String MNEG_L = "\\bmnegL(_0)?\\b";

    private static final int[] INT_EDGE_VALUES = {
        0, 1, -1, 2, -2,
        Integer.MAX_VALUE, Integer.MIN_VALUE,
        Integer.MIN_VALUE + 1, 0x12345678, 0x89abcdef
    };

    private static final long[] LONG_EDGE_VALUES = {
        0L, 1L, -1L,
        Long.MAX_VALUE, Long.MIN_VALUE,
        0x0000_0000_ffff_ffffL, 0xffff_ffff_0000_0000L,
        0xffff_ffff_8000_0000L, 0x1234_5678_9abc_def0L,
        0xffff_fffe_0000_0000L
    };

    private static final Random RANDOM = Utils.getRandomInstance();
    private static final int[] ARR_A = new int[64];
    private static final int[] ARR_B = new int[64];
    private static volatile long volatileSink;
    private static volatile int volatileInt;

    static {
        for (int i = 0; i < ARR_A.length; i++) {
            ARR_A[i] = i < INT_EDGE_VALUES.length ? INT_EDGE_VALUES[i] : RANDOM.nextInt();
            ARR_B[i] = i < INT_EDGE_VALUES.length ? INT_EDGE_VALUES[INT_EDGE_VALUES.length - 1 - i] : RANDOM.nextInt();
        }
    }

    public static void main(String[] args) {
        TestFramework.run();
    }

    // --- int x int ---

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {CONV_UI2L, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullIntInt(int a, int b) {
        return Integer.toUnsignedLong(a) * Integer.toUnsignedLong(b);
    }

    @Test
    @IR(counts = {UMADDL, "1"},
        failOn = {CONV_UI2L, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umaddlIntInt(int a, int b, long c) {
        return c + Integer.toUnsignedLong(a) * Integer.toUnsignedLong(b);
    }

    @Test
    @IR(counts = {UMADDL, "1"},
        failOn = {CONV_UI2L, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umaddlIntIntCommuted(int a, int b, long c) {
        return Integer.toUnsignedLong(a) * Integer.toUnsignedLong(b) + c;
    }

    @Test
    @IR(counts = {UMSUBL, "1"},
        failOn = {CONV_UI2L, MSUB_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umsublIntInt(int a, int b, long c) {
        return c - Integer.toUnsignedLong(a) * Integer.toUnsignedLong(b);
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {CONV_UI2L, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglIntIntNegProduct(int a, int b) {
        return -(Integer.toUnsignedLong(a) * Integer.toUnsignedLong(b));
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {CONV_UI2L, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglIntIntNegLeft(int a, int b) {
        return (-Integer.toUnsignedLong(a)) * Integer.toUnsignedLong(b);
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {CONV_UI2L, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglIntIntNegRight(int a, int b) {
        return Integer.toUnsignedLong(a) * (-Integer.toUnsignedLong(b));
    }

    // --- long masked x long masked ---

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {AND_L_IMM, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullLongLong(long a, long b) {
        return (a & 0xffffffffL) * (b & 0xffffffffL);
    }

    @Test
    @IR(counts = {UMADDL, "1"},
        failOn = {AND_L_IMM, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umaddlLongLong(long a, long b, long c) {
        return c + (a & 0xffffffffL) * (b & 0xffffffffL);
    }

    @Test
    @IR(counts = {UMSUBL, "1"},
        failOn = {AND_L_IMM, MSUB_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umsublLongLong(long a, long b, long c) {
        return c - (a & 0xffffffffL) * (b & 0xffffffffL);
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {AND_L_IMM, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglLongLong(long a, long b) {
        return -((a & 0xffffffffL) * (b & 0xffffffffL));
    }

    // --- mixed int x masked long and ConvL2I ---

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {CONV_UI2L, AND_L_IMM, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullIntLong(int a, long b) {
        return Integer.toUnsignedLong(a) * (b & 0xffffffffL);
    }

    @Test
    @IR(counts = {UMADDL, "1"},
        failOn = {CONV_UI2L, AND_L_IMM, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umaddlLongInt(long a, int b, long c) {
        return c + (a & 0xffffffffL) * Integer.toUnsignedLong(b);
    }

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {CONV_UI2L, CONV_I2L, CONV_L2I, AND_L_IMM, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullLongCastInt(long a, long b) {
        return Integer.toUnsignedLong((int) a) * Integer.toUnsignedLong((int) b);
    }

    // --- squaring (shared operand cloned for umull) ---

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {CONV_UI2L, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullSquareInt(int a) {
        long u = Integer.toUnsignedLong(a);
        return u * u;
    }

    @Test
    @IR(counts = {UMULL, "1"},
        failOn = {AND_L_IMM, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullSquareLong(long a) {
        long u = a & 0xffffffffL;
        return u * u;
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {CONV_UI2L, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglSquareNegLeft(int a) {
        long u = Integer.toUnsignedLong(a);
        return (-u) * u;
    }

    @Test
    @IR(counts = {UMNEGL, "1"},
        failOn = {CONV_UI2L, MSUB_L, MNEG_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umneglSquareNegProduct(int a) {
        long u = Integer.toUnsignedLong(a);
        return -(u * u);
    }

    @Test
    @IR(counts = {UMULL, "1", LOAD_I_VOLATILE, "1"},
        failOn = {CONV_UI2L, MUL_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long umullSquareVolatile() {
        long u = Integer.toUnsignedLong(volatileInt);
        return u * u;
    }

    // --- shared outside MulL must not duplicate conversion ---

    @Test
    @IR(counts = {CONV_UI2L, "1"},
        failOn = {UMADDL},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long sharedOutsideMul(int a) {
        long u = Integer.toUnsignedLong(a);
        return u * u + u;
    }

    // Peer operands v and w are shared with the volatile store, so u must not
    // be cloned into two conversions for plain MulL.
    @Test
    @IR(counts = {CONV_UI2L, "3", MUL_L, "2"},
        failOn = {UMULL},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long sharedPeerOperands(int a, int b, int c) {
        long u = Integer.toUnsignedLong(a);
        long v = Integer.toUnsignedLong(b);
        long w = Integer.toUnsignedLong(c);
        volatileSink = v ^ w;
        return (u * v) ^ (u * w);
    }

    // --- array loads and BigInteger-style mulAdd loop ---

    @Test
    @IR(counts = {UMADDL, ">= 1"},
        failOn = {CONV_UI2L, LOAD_I2L, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long mulAddLoopRegLimb(int[] a, int mult) {
        long carry = 0L;
        for (int i = 0; i < a.length; i++) {
            long prod = Integer.toUnsignedLong(a[i]) * Integer.toUnsignedLong(mult) + carry;
            carry = prod >>> 32;
        }
        return carry;
    }

    @Test
    @IR(counts = {UMADDL, ">= 1"},
        failOn = {CONV_UI2L, LOAD_I2L, MADD_L},
        phase = CompilePhase.FINAL_CODE,
        applyIfPlatform = {"aarch64", "true"})
    static long dotProductLoop(int[] a, int[] b) {
        long sum = 0L;
        int len = Math.min(a.length, b.length);
        for (int i = 0; i < len; i++) {
            sum += Integer.toUnsignedLong(a[i]) * Integer.toUnsignedLong(b[i]);
        }
        return sum;
    }

    @Run(test = {
        "umullIntInt", "umaddlIntInt", "umaddlIntIntCommuted",
        "umsublIntInt", "umneglIntIntNegProduct", "umneglIntIntNegLeft", "umneglIntIntNegRight",
        "umullLongLong", "umaddlLongLong", "umsublLongLong", "umneglLongLong",
        "umullIntLong", "umaddlLongInt", "umullLongCastInt",
        "umullSquareInt", "umullSquareLong", "umneglSquareNegLeft", "umneglSquareNegProduct",
        "umullSquareVolatile", "sharedOutsideMul", "sharedPeerOperands",
        "mulAddLoopRegLimb", "dotProductLoop"
    })
    static void runTests() {
        for (int a : INT_EDGE_VALUES) {
            for (int b : INT_EDGE_VALUES) {
                for (long c : LONG_EDGE_VALUES) {
                    verifyIntInt(a, b, c);
                }
                verifySharedPeer(a, b, a ^ b);
            }
            verifySquareInt(a);
        }

        for (long a : LONG_EDGE_VALUES) {
            for (long b : LONG_EDGE_VALUES) {
                for (long c : LONG_EDGE_VALUES) {
                    verifyLongLong(a, b, c);
                }
            }
            verifySquareLong(a);
        }

        for (int a : INT_EDGE_VALUES) {
            for (long b : LONG_EDGE_VALUES) {
                verifyMixed(a, b, b ^ 0x5555_5555_5555_5555L);
            }
        }

        for (int i = 0; i < 64; i++) {
            int ai = RANDOM.nextInt();
            int bi = RANDOM.nextInt();
            long al = RANDOM.nextLong();
            long bl = RANDOM.nextLong();
            long c = RANDOM.nextLong();
            verifyIntInt(ai, bi, c);
            verifyLongLong(al, bl, c);
            verifyMixed(ai, bl, c);
            verifySquareInt(ai);
            verifySquareLong(al);
        }

        for (int m : INT_EDGE_VALUES) {
            Asserts.assertEQ(mulAddLoopRegLimb(ARR_A, m), refMulAddLoopRegLimb(ARR_A, m));
        }
        Asserts.assertEQ(dotProductLoop(ARR_A, ARR_B), refDotProductLoop(ARR_A, ARR_B));
    }

    @DontCompile
    static void verifyIntInt(int a, int b, long c) {
        long ua = Integer.toUnsignedLong(a);
        long ub = Integer.toUnsignedLong(b);
        Asserts.assertEQ(umullIntInt(a, b), ua * ub);
        Asserts.assertEQ(umaddlIntInt(a, b, c), c + ua * ub);
        Asserts.assertEQ(umaddlIntIntCommuted(a, b, c), ua * ub + c);
        Asserts.assertEQ(umsublIntInt(a, b, c), c - ua * ub);
        Asserts.assertEQ(umneglIntIntNegProduct(a, b), -(ua * ub));
        Asserts.assertEQ(umneglIntIntNegLeft(a, b), (-ua) * ub);
        Asserts.assertEQ(umneglIntIntNegRight(a, b), ua * (-ub));
    }

    @DontCompile
    static void verifyLongLong(long a, long b, long c) {
        long ua = a & 0xffffffffL;
        long ub = b & 0xffffffffL;
        Asserts.assertEQ(umullLongLong(a, b), ua * ub);
        Asserts.assertEQ(umaddlLongLong(a, b, c), c + ua * ub);
        Asserts.assertEQ(umsublLongLong(a, b, c), c - ua * ub);
        Asserts.assertEQ(umneglLongLong(a, b), -(ua * ub));
        Asserts.assertEQ(umullLongCastInt(a, b), Integer.toUnsignedLong((int) a) * Integer.toUnsignedLong((int) b));
    }

    @DontCompile
    static void verifyMixed(int a, long b, long c) {
        long ua = Integer.toUnsignedLong(a);
        long ub = b & 0xffffffffL;
        Asserts.assertEQ(umullIntLong(a, b), ua * ub);
        Asserts.assertEQ(umaddlLongInt(b, a, c), c + ub * ua);
    }

    @DontCompile
    static void verifySquareInt(int a) {
        long u = Integer.toUnsignedLong(a);
        Asserts.assertEQ(umullSquareInt(a), u * u);
        Asserts.assertEQ(umneglSquareNegLeft(a), (-u) * u);
        Asserts.assertEQ(umneglSquareNegProduct(a), -(u * u));
        volatileInt = a;
        Asserts.assertEQ(umullSquareVolatile(), u * u);
        Asserts.assertEQ(sharedOutsideMul(a), u * u + u);
    }

    @DontCompile
    static void verifySharedPeer(int a, int b, int c) {
        long u = Integer.toUnsignedLong(a);
        long v = Integer.toUnsignedLong(b);
        long w = Integer.toUnsignedLong(c);
        Asserts.assertEQ(sharedPeerOperands(a, b, c), (u * v) ^ (u * w));
        Asserts.assertEQ(volatileSink, v ^ w);
    }

    @DontCompile
    static void verifySquareLong(long a) {
        long u = a & 0xffffffffL;
        Asserts.assertEQ(umullSquareLong(a), u * u);
    }

    @DontCompile
    static long refMulAddLoopRegLimb(int[] a, int mult) {
        long carry = 0L;
        long m = Integer.toUnsignedLong(mult);
        for (int i = 0; i < a.length; i++) {
            long prod = Integer.toUnsignedLong(a[i]) * m + carry;
            carry = prod >>> 32;
        }
        return carry;
    }

    @DontCompile
    static long refDotProductLoop(int[] a, int[] b) {
        long sum = 0L;
        int len = Math.min(a.length, b.length);
        for (int i = 0; i < len; i++) {
            sum += Integer.toUnsignedLong(a[i]) * Integer.toUnsignedLong(b[i]);
        }
        return sum;
    }
}
