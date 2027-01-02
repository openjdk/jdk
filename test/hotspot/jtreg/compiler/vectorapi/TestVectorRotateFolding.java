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

package compiler.vectorapi;

import compiler.lib.ir_framework.*;

import java.util.Random;

import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;
import jdk.test.lib.Asserts;

/*
 * @test
 * @summary 8390512: Test vector rotate folding and masked rotate lowering.
 * @requires vm.compiler2.enabled
 * @modules jdk.incubator.vector
 * @library /test/lib /
 * @run driver compiler.vectorapi.TestVectorRotateFolding
 */
public class TestVectorRotateFolding {

    static final VectorSpecies<Byte> B_SPECIES = ByteVector.SPECIES_PREFERRED;
    static final VectorSpecies<Short> S_SPECIES = ShortVector.SPECIES_PREFERRED;
    static final VectorSpecies<Integer> I_SPECIES = IntVector.SPECIES_PREFERRED;
    static final VectorSpecies<Long> L_SPECIES = LongVector.SPECIES_PREFERRED;

    static final int SIZE = 256;

    static final byte[][] BYTE_COUNT_PAIRS = {
        {0, 1},
        {7, 8},
        {-1, 9},
        {Byte.MIN_VALUE, Byte.MAX_VALUE}
    };

    static final short[][] SHORT_COUNT_PAIRS = {
        {0, 1},
        {15, 16},
        {-1, 17},
        {Short.MIN_VALUE, Short.MAX_VALUE}
    };

    static final int[][] INT_COUNT_PAIRS = {
        {0, 1},
        {7, 31},
        {-1, 32},
        {Integer.MIN_VALUE, Integer.MAX_VALUE}
    };

    static final long[][] LONG_COUNT_PAIRS = {
        {0L, 1L},
        {63L, 64L},
        {-1L, 65L},
        {0x1_0000_0001L, -0x1_0000_0001L},
        {Long.MIN_VALUE, Long.MAX_VALUE}
    };

    static final long[] MASKS = {0L, 5L, -1L};

    static byte[] binp = new byte[SIZE];
    static byte[] bout = new byte[SIZE];
    static byte[] bcount1 = new byte[SIZE];
    static byte[] bcount2 = new byte[SIZE];
    static short[] sinp = new short[SIZE];
    static short[] sout = new short[SIZE];
    static short[] scount1 = new short[SIZE];
    static short[] scount2 = new short[SIZE];
    static int[] iinp = new int[SIZE];
    static int[] iout = new int[SIZE];
    static int[] ishared = new int[SIZE];
    static int[] icount1 = new int[SIZE];
    static int[] icount2 = new int[SIZE];
    static long[] linp = new long[SIZE];
    static long[] lout = new long[SIZE];
    static long[] lcount1 = new long[SIZE];
    static long[] lcount2 = new long[SIZE];

    static {
        Random r = new Random(42);
        for (int i = 0; i < SIZE; i++) {
            binp[i] = (byte) r.nextInt();
            sinp[i] = (short) r.nextInt();
            iinp[i] = r.nextInt();
            linp[i] = r.nextLong();
            bcount1[i] = (byte) r.nextInt();
            bcount2[i] = (byte) r.nextInt();
            scount1[i] = (short) r.nextInt();
            scount2[i] = (short) r.nextInt();
            icount1[i] = r.nextInt();
            icount2[i] = r.nextInt();
            lcount1[i] = r.nextLong();
            lcount2[i] = r.nextLong();
        }
    }

    public static void main(String[] args) {
        TestFramework.runWithFlags("--add-modules=jdk.incubator.vector");
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testByteVectorCounts(byte first, byte second) {
        ByteVector firstCount = ByteVector.broadcast(B_SPECIES, first);
        ByteVector secondCount = ByteVector.broadcast(B_SPECIES, second);
        ByteVector.fromArray(B_SPECIES, binp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROR, secondCount)
                  .intoArray(bout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testShortVectorCounts(short first, short second) {
        ShortVector firstCount = ShortVector.broadcast(S_SPECIES, first);
        ShortVector secondCount = ShortVector.broadcast(S_SPECIES, second);
        ShortVector.fromArray(S_SPECIES, sinp, 0)
                   .lanewise(VectorOperators.ROL, firstCount)
                   .lanewise(VectorOperators.ROR, secondCount)
                   .intoArray(sout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"}, failOn = {IRNode.ROTATE_RIGHT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntVectorCounts(int first, int second) {
        IntVector firstCount = IntVector.broadcast(I_SPECIES, first);
        IntVector secondCount = IntVector.broadcast(I_SPECIES, second);
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, firstCount)
                 .lanewise(VectorOperators.ROL, secondCount)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"}, failOn = {IRNode.ROTATE_RIGHT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testLongVectorCounts(long first, long second) {
        LongVector firstCount = LongVector.broadcast(L_SPECIES, first);
        LongVector secondCount = LongVector.broadcast(L_SPECIES, second);
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROL, secondCount)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .intoArray(lout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testByteDifferentLaneCounts() {
        ByteVector firstCount = ByteVector.fromArray(B_SPECIES, bcount1, 0);
        ByteVector secondCount = ByteVector.fromArray(B_SPECIES, bcount2, 0);
        ByteVector.fromArray(B_SPECIES, binp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROR, secondCount)
                  .intoArray(bout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testShortDifferentLaneCounts() {
        ShortVector firstCount = ShortVector.fromArray(S_SPECIES, scount1, 0);
        ShortVector secondCount = ShortVector.fromArray(S_SPECIES, scount2, 0);
        ShortVector.fromArray(S_SPECIES, sinp, 0)
                   .lanewise(VectorOperators.ROL, firstCount)
                   .lanewise(VectorOperators.ROR, secondCount)
                   .intoArray(sout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntDifferentLaneCounts() {
        IntVector firstCount = IntVector.fromArray(I_SPECIES, icount1, 0);
        IntVector secondCount = IntVector.fromArray(I_SPECIES, icount2, 0);
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, firstCount)
                 .lanewise(VectorOperators.ROR, secondCount)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"}, failOn = {IRNode.ROTATE_RIGHT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testLongDifferentLaneCounts() {
        LongVector firstCount = LongVector.fromArray(L_SPECIES, lcount1, 0);
        LongVector secondCount = LongVector.fromArray(L_SPECIES, lcount2, 0);
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROL, secondCount)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .intoArray(lout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntConstantLeft() {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, 7)
                 .lanewise(VectorOperators.ROL, 7)
                 .lanewise(VectorOperators.ROL, 7)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntConstantRight() {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROR, 5)
                 .lanewise(VectorOperators.ROR, 7)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testLongScalarConstants() {
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, 5L)
                  .lanewise(VectorOperators.ROL, 9L)
                  .intoArray(lout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testLargeScalarConstants() {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, 100)
                 .lanewise(VectorOperators.ROL, 100)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testNegativeScalarConstants() {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, -100)
                 .lanewise(VectorOperators.ROL, -100)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testMixedScalarConstants() {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, -100)
                 .lanewise(VectorOperators.ROR, 50)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntVariableLeft(int first, int second) {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, first)
                 .lanewise(VectorOperators.ROL, second)
                 .lanewise(VectorOperators.ROL, first)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntVariableRight(int first, int second) {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROR, first)
                 .lanewise(VectorOperators.ROR, second)
                 .intoArray(iout, 0);
    }

    // Uncommon traps keep an extra rotate node alive. We keep the test for correctness check only.
    @Test
    public static void testByteVectorScalarCount(byte first, int second) {
        ByteVector firstCount = ByteVector.broadcast(B_SPECIES, first);
        ByteVector.fromArray(B_SPECIES, binp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROL, second)
                  .intoArray(bout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testByteVectorConstant(byte first) {
        ByteVector firstCount = ByteVector.broadcast(B_SPECIES, first);
        ByteVector.fromArray(B_SPECIES, binp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROL, 4)
                  .intoArray(bout, 0);
    }

    // Uncommon traps keep an extra rotate node alive. We keep the test for correctness check only.
    @Test
    public static void testShortVectorScalarCount(short first, int second) {
        ShortVector firstCount = ShortVector.broadcast(S_SPECIES, first);
        ShortVector.fromArray(S_SPECIES, sinp, 0)
                   .lanewise(VectorOperators.ROL, firstCount)
                   .lanewise(VectorOperators.ROL, second)
                   .intoArray(sout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testShortVectorConstant(short first) {
        ShortVector firstCount = ShortVector.broadcast(S_SPECIES, first);
        ShortVector.fromArray(S_SPECIES, sinp, 0)
                   .lanewise(VectorOperators.ROL, firstCount)
                   .lanewise(VectorOperators.ROL, 4)
                   .intoArray(sout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntVectorIntScalar(int first, int second) {
        IntVector firstCount = IntVector.broadcast(I_SPECIES, first);
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, firstCount)
                 .lanewise(VectorOperators.ROL, second)
                 .intoArray(iout, 0);
    }

    // Uncommon traps keep an extra rotate node alive. We keep the test for correctness check only.
    @Test
    public static void testIntVectorLongScalar(int first, long second) {
        IntVector firstCount = IntVector.broadcast(I_SPECIES, first);
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, firstCount)
                 .lanewise(VectorOperators.ROL, second)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testLongVectorIntScalar(long first, int second) {
        LongVector firstCount = LongVector.broadcast(L_SPECIES, first);
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, firstCount)
                  .lanewise(VectorOperators.ROL, second)
                  .intoArray(lout, 0);
    }

    // Uncommon traps keep an extra rotate node alive. We keep the test for correctness check only.
    @Test
    public static void testLongScalarVector(long first, long second) {
        LongVector secondCount = LongVector.broadcast(L_SPECIES, second);
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, first)
                  .lanewise(VectorOperators.ROL, secondCount)
                  .intoArray(lout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1"}, failOn = {IRNode.ROTATE_RIGHT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntScalarRightLeft(int first, int second) {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROR, first)
                 .lanewise(VectorOperators.ROL, second)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_RIGHT_V, "1"}, failOn = {IRNode.ROTATE_LEFT_V},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntScalarMixedLeftRight(int first, int second) {
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, first)
                 .lanewise(VectorOperators.ROR, second)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(counts = {IRNode.ROTATE_LEFT_V, "1", IRNode.ROTATE_RIGHT_V, "1"},
        phase = CompilePhase.ITER_GVN2)
    public static void testIntSharedInput(int first, int second) {
        IntVector inner = IntVector.fromArray(I_SPECIES, iinp, 0)
                                   .lanewise(VectorOperators.ROL, first);
        inner.lanewise(VectorOperators.ROR, second).intoArray(iout, 0);
        inner.intoArray(ishared, 0);
    }

    @Test
    @IR(failOn = {IRNode.VECTOR_BLEND_B}, applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.VECTOR_BLEND_B, ">0"}, applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public static void testMaskedByteRotates(int first, int second, long maskBits) {
        VectorMask<Byte> mask = VectorMask.fromLong(B_SPECIES, maskBits);
        ByteVector.fromArray(B_SPECIES, binp, 0)
                  .lanewise(VectorOperators.ROL, first, mask)
                  .lanewise(VectorOperators.ROR, second, mask)
                  .intoArray(bout, 0);
    }

    @Test
    @IR(failOn = {IRNode.VECTOR_BLEND_S}, applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.VECTOR_BLEND_S, ">0"}, applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public static void testMaskedShortRotates(int first, int second, long maskBits) {
        VectorMask<Short> mask = VectorMask.fromLong(S_SPECIES, maskBits);
        ShortVector.fromArray(S_SPECIES, sinp, 0)
                   .lanewise(VectorOperators.ROL, first, mask)
                   .lanewise(VectorOperators.ROR, second, mask)
                   .intoArray(sout, 0);
    }

    @Test
    @IR(failOn = {IRNode.VECTOR_BLEND_I}, applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.VECTOR_BLEND_I, ">0"}, applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public static void testMaskedIntRotates(int first, int second, long maskBits) {
        VectorMask<Integer> mask = VectorMask.fromLong(I_SPECIES, maskBits);
        IntVector.fromArray(I_SPECIES, iinp, 0)
                 .lanewise(VectorOperators.ROL, first, mask)
                 .lanewise(VectorOperators.ROR, second, mask)
                 .intoArray(iout, 0);
    }

    @Test
    @IR(failOn = {IRNode.VECTOR_BLEND_L}, applyIfCPUFeature = {"sve", "true"})
    @IR(counts = {IRNode.VECTOR_BLEND_L, ">0"}, applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    public static void testMaskedLongRotates(long first, long second, long maskBits) {
        VectorMask<Long> mask = VectorMask.fromLong(L_SPECIES, maskBits);
        LongVector.fromArray(L_SPECIES, linp, 0)
                  .lanewise(VectorOperators.ROL, first, mask)
                  .lanewise(VectorOperators.ROR, second, mask)
                  .intoArray(lout, 0);
    }

    @Run(test = {"testByteVectorCounts", "testShortVectorCounts",
                 "testIntVectorCounts",  "testLongVectorCounts",
                 "testByteDifferentLaneCounts", "testShortDifferentLaneCounts",
                 "testIntDifferentLaneCounts", "testLongDifferentLaneCounts",
                 "testIntConstantLeft", "testIntConstantRight",
                 "testLongScalarConstants",
                 "testLargeScalarConstants",
                 "testNegativeScalarConstants",
                 "testMixedScalarConstants",
                 "testIntVariableLeft", "testIntVariableRight",
                 "testByteVectorScalarCount", "testShortVectorScalarCount",
                 "testByteVectorConstant", "testShortVectorConstant",
                 "testIntVectorIntScalar", "testIntVectorLongScalar",
                 "testLongVectorIntScalar", "testLongScalarVector",
                 "testIntScalarRightLeft", "testIntScalarMixedLeftRight", "testIntSharedInput",
                 "testMaskedByteRotates", "testMaskedIntRotates",
                 "testMaskedShortRotates", "testMaskedLongRotates"})
    public void verifyFoldedRotates() {
        for (byte[] counts : BYTE_COUNT_PAIRS) {
            byte first = counts[0];
            byte second = counts[1];
            testByteVectorCounts(first, second);
            verifyByteLanes(new long[] {first, second}, new boolean[] {true, false});
            testByteVectorScalarCount(first, second);
            verifyByteLanes(new long[] {first, second}, new boolean[] {true, true});
            testByteVectorConstant(first);
            verifyByteLanes(new long[] {first, 4}, new boolean[] {true, true});
            for (long maskBits : MASKS) {
                testMaskedByteRotates(first, second, maskBits);
                verifyMaskedByteLanes(first, second, maskBits);
            }
        }
        testByteDifferentLaneCounts();
        verifyByteDifferentLaneCounts();

        for (short[] counts : SHORT_COUNT_PAIRS) {
            short first = counts[0];
            short second = counts[1];
            testShortVectorCounts(first, second);
            verifyShortLanes(new long[] {first, second}, new boolean[] {true, false});
            testShortVectorScalarCount(first, second);
            verifyShortLanes(new long[] {first, second}, new boolean[] {true, true});
            testShortVectorConstant(first);
            verifyShortLanes(new long[] {first, 4}, new boolean[] {true, true});
            for (long maskBits : MASKS) {
                testMaskedShortRotates(first, second, maskBits);
                verifyMaskedShortLanes(first, second, maskBits);
            }
        }
        testShortDifferentLaneCounts();
        verifyShortDifferentLaneCounts();

        testIntConstantLeft();
        verifyIntLanes(new long[] {7, 7, 7}, new boolean[] {true, true, true});
        testIntConstantRight();
        verifyIntLanes(new long[] {5, 7}, new boolean[] {false, false});
        testLongScalarConstants();
        verifyLongLanes(new long[] {5, 9}, new boolean[] {true, true});
        testLargeScalarConstants();
        verifyIntLanes(new long[] {100, 100}, new boolean[] {true, true});
        testNegativeScalarConstants();
        verifyIntLanes(new long[] {-100, -100}, new boolean[] {true, true});
        testMixedScalarConstants();
        verifyIntLanes(new long[] {-100, 50}, new boolean[] {true, false});

        for (int[] counts : INT_COUNT_PAIRS) {
            int first = counts[0];
            int second = counts[1];
            testIntVariableLeft(first, second);
            verifyIntLanes(new long[] {first, second, first}, new boolean[] {true, true, true});
            testIntVariableRight(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {false, false});
            testIntVectorCounts(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {true, true});
            testIntVectorIntScalar(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {true, true});
            testIntVectorLongScalar(first, (long) second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {true, true});
            testIntScalarRightLeft(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {false, true});
            testIntScalarMixedLeftRight(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {true, false});
            testIntSharedInput(first, second);
            verifyIntLanes(new long[] {first, second}, new boolean[] {true, false});
            for (int lane = 0; lane < I_SPECIES.length(); lane++) {
                Asserts.assertEquals(ishared[lane], Integer.rotateLeft(iinp[lane], first));
            }
            for (long maskBits : MASKS) {
                testMaskedIntRotates(first, second, maskBits);
                verifyMaskedIntLanes(first, second, maskBits);
            }
        }
        testIntDifferentLaneCounts();
        verifyIntDifferentLaneCounts();

        for (long[] counts : LONG_COUNT_PAIRS) {
            long first = counts[0];
            long second = counts[1];
            testLongVectorCounts(first, second);
            verifyLongLanes(new long[] {first, second, first}, new boolean[] {true, true, true});
            testLongVectorIntScalar(first, (int) second);
            verifyLongLanes(new long[] {first, (int) second}, new boolean[] {true, true});
            testLongScalarVector(first, second);
            verifyLongLanes(new long[] {first, second}, new boolean[] {true, true});
            for (long maskBits : MASKS) {
                testMaskedLongRotates(first, second, maskBits);
                verifyMaskedLongLanes((int) first, (int) second, maskBits);
            }
        }
        testLongDifferentLaneCounts();
        verifyLongDifferentLaneCounts();
    }

    static void verifyByteLanes(long[] shifts, boolean[] isLeft) {
        for (int lane = 0; lane < B_SPECIES.length(); lane++) {
            byte expected = binp[lane];
            for (int i = 0; i < shifts.length; i++) {
                expected = isLeft[i] ? rotateLeft(expected, (int) shifts[i])
                                     : rotateRight(expected, (int) shifts[i]);
            }
            Asserts.assertEquals(bout[lane], expected);
        }
    }

    static void verifyShortLanes(long[] shifts, boolean[] isLeft) {
        for (int lane = 0; lane < S_SPECIES.length(); lane++) {
            short expected = sinp[lane];
            for (int i = 0; i < shifts.length; i++) {
                expected = isLeft[i] ? rotateLeft(expected, (int) shifts[i])
                                     : rotateRight(expected, (int) shifts[i]);
            }
            Asserts.assertEquals(sout[lane], expected);
        }
    }

    static void verifyIntLanes(long[] shifts, boolean[] isLeft) {
        for (int lane = 0; lane < I_SPECIES.length(); lane++) {
            int expected = iinp[lane];
            for (int i = 0; i < shifts.length; i++) {
                expected = isLeft[i] ? Integer.rotateLeft(expected, (int) shifts[i])
                                     : Integer.rotateRight(expected, (int) shifts[i]);
            }
            Asserts.assertEquals(iout[lane], expected);
        }
    }

    static void verifyMaskedByteLanes(int first, int second, long maskBits) {
        VectorMask<Byte> mask = VectorMask.fromLong(B_SPECIES, maskBits);
        for (int lane = 0; lane < B_SPECIES.length(); lane++) {
            byte expected = mask.laneIsSet(lane) ?
                            rotateRight(rotateLeft(binp[lane], first), second) :
                            binp[lane];
            Asserts.assertEquals(bout[lane], expected);
        }
    }

    static void verifyMaskedShortLanes(int first, int second, long maskBits) {
        VectorMask<Short> mask = VectorMask.fromLong(S_SPECIES, maskBits);
        for (int lane = 0; lane < S_SPECIES.length(); lane++) {
            short expected = mask.laneIsSet(lane) ?
                             rotateRight(rotateLeft(sinp[lane], first), second) :
                             sinp[lane];
            Asserts.assertEquals(sout[lane], expected);
        }
    }

    static void verifyMaskedIntLanes(int first, int second, long maskBits) {
        VectorMask<Integer> mask = VectorMask.fromLong(I_SPECIES, maskBits);
        for (int lane = 0; lane < I_SPECIES.length(); lane++) {
            int expected = mask.laneIsSet(lane) ?
                           Integer.rotateRight(Integer.rotateLeft(iinp[lane], first), second) :
                           iinp[lane];
            Asserts.assertEquals(iout[lane], expected);
        }
    }

    static void verifyLongLanes(long[] shifts, boolean[] isLeft) {
        for (int lane = 0; lane < L_SPECIES.length(); lane++) {
            long expected = linp[lane];
            for (int i = 0; i < shifts.length; i++) {
                expected = isLeft[i] ? Long.rotateLeft(expected, (int) shifts[i])
                                     : Long.rotateRight(expected, (int) shifts[i]);
            }
            Asserts.assertEquals(lout[lane], expected);
        }
    }

    static void verifyMaskedLongLanes(int first, int second, long maskBits) {
        VectorMask<Long> mask = VectorMask.fromLong(L_SPECIES, maskBits);
        for (int lane = 0; lane < L_SPECIES.length(); lane++) {
            long expected = mask.laneIsSet(lane) ?
                            Long.rotateRight(Long.rotateLeft(linp[lane], first), second) :
                            linp[lane];
            Asserts.assertEquals(lout[lane], expected);
        }
    }

    static void verifyByteDifferentLaneCounts() {
        for (int lane = 0; lane < B_SPECIES.length(); lane++) {
            byte expected = rotateRight(rotateLeft(binp[lane], bcount1[lane]), bcount2[lane]);
            Asserts.assertEquals(bout[lane], expected);
        }
    }

    static void verifyShortDifferentLaneCounts() {
        for (int lane = 0; lane < S_SPECIES.length(); lane++) {
            short expected = rotateRight(rotateLeft(sinp[lane], scount1[lane]), scount2[lane]);
            Asserts.assertEquals(sout[lane], expected);
        }
    }

    static void verifyIntDifferentLaneCounts() {
        for (int lane = 0; lane < I_SPECIES.length(); lane++) {
            int expected = Integer.rotateRight(Integer.rotateLeft(iinp[lane], icount1[lane]), icount2[lane]);
            Asserts.assertEquals(iout[lane], expected);
        }
    }

    static void verifyLongDifferentLaneCounts() {
        for (int lane = 0; lane < L_SPECIES.length(); lane++) {
            long expected = Long.rotateLeft(linp[lane], (int) lcount1[lane]);
            expected = Long.rotateLeft(expected, (int) lcount2[lane]);
            expected = Long.rotateLeft(expected, (int) lcount1[lane]);
            Asserts.assertEquals(lout[lane], expected);
        }
    }

    static byte rotateLeft(byte value, int shift) {
        int bits = value & 0xFF;
        int distance = shift & 7;
        return (byte) ((bits << distance) | (bits >>> (8 - distance)));
    }

    static byte rotateRight(byte value, int shift) {
        int bits = value & 0xFF;
        int distance = shift & 7;
        return (byte) ((bits >>> distance) | (bits << (8 - distance)));
    }

    static short rotateLeft(short value, int shift) {
        int bits = value & 0xFFFF;
        int distance = shift & 15;
        return (short) ((bits << distance) | (bits >>> (16 - distance)));
    }

    static short rotateRight(short value, int shift) {
        int bits = value & 0xFFFF;
        int distance = shift & 15;
        return (short) ((bits >>> distance) | (bits << (16 - distance)));
    }

}
