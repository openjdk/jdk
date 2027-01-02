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
import jdk.incubator.vector.*;

/*
 * @test
 * @bug 8400821
 * @summary Test integral reduction rules for Vector API on AArch64
 * @requires os.arch == "aarch64"
 * @library /test/lib /
 * @modules jdk.incubator.vector
 * @run driver ${test.main.class}
 */

public class TestIntegralReductionAArch64 {
    private static final int LENGTH = 256;
    private static final byte[] BYTES = new byte[LENGTH];
    private static final short[] SHORTS = new short[LENGTH];
    private static final int[] INTS = new int[LENGTH];
    private static final long[] LONGS = new long[LENGTH];

    // ==================== Add ====================

    @Test
    @IR(counts = {"reduce_addI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_addI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static byte testAddB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.ADD);
    }

    @Test
    @IR(counts = {"reduce_addI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_addI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static short testAddS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.ADD);
    }

    @Test
    @IR(counts = {"reduce_addI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_addI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static int testAddI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.ADD);
    }

    @Test
    @IR(counts = {"reduce_addL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "= 16"})
    @IR(counts = {"reduce_addL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static long testAddL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.ADD);
    }

    // ==================== Multiply ====================

    @Test
    @IR(counts = {"reduce_mulI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">= 16"})
    public static byte testMulB() {
        return ByteVector.fromArray(ByteVector.SPECIES_128, BYTES, 0)
                         .reduceLanes(VectorOperators.MUL);
    }

    @Test
    @IR(counts = {"reduce_mulI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">= 16"})
    public static short testMulS() {
        return ShortVector.fromArray(ShortVector.SPECIES_128, SHORTS, 0)
                          .reduceLanes(VectorOperators.MUL);
    }

    @Test
    @IR(counts = {"reduce_mulI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">= 16"})
    public static int testMulI() {
        return IntVector.fromArray(IntVector.SPECIES_128, INTS, 0)
                        .reduceLanes(VectorOperators.MUL);
    }

    @Test
    @IR(counts = {"reduce_mulL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">= 16"})
    public static long testMulL() {
        return LongVector.fromArray(LongVector.SPECIES_128, LONGS, 0)
                         .reduceLanes(VectorOperators.MUL);
    }

    // ==================== And ====================

    @Test
    @IR(counts = {"reduce_andI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_andI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static byte testAndB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.AND);
    }

    @Test
    @IR(counts = {"reduce_andI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_andI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static short testAndS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.AND);
    }

    @Test
    @IR(counts = {"reduce_andI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_andI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static int testAndI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.AND);
    }

    @Test
    @IR(counts = {"reduce_andL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_andL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testAndL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.AND);
    }

    // ==================== Or ====================

    @Test
    @IR(counts = {"reduce_orI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_orI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static byte testOrB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.OR);
    }

    @Test
    @IR(counts = {"reduce_orI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_orI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static short testOrS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.OR);
    }

    @Test
    @IR(counts = {"reduce_orI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_orI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static int testOrI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.OR);
    }

    @Test
    @IR(counts = {"reduce_orL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_orL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testOrL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.OR);
    }

    // ==================== Xor ====================

    @Test
    @IR(counts = {"reduce_xorI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_xorI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static byte testXorB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.XOR);
    }

    @Test
    @IR(counts = {"reduce_xorI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_xorI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static short testXorS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.XOR);
    }

    @Test
    @IR(counts = {"reduce_xorI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"})
    @IR(counts = {"reduce_xorI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static int testXorI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.XOR);
    }

    @Test
    @IR(counts = {"reduce_xorL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_xorL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testXorL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.XOR);
    }

    // ==================== Min ====================

    @Test
    @IR(counts = {"reduce_minI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_minI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static byte testMinB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.MIN);
    }

    @Test
    @IR(counts = {"reduce_minI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_minI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static short testMinS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.MIN);
    }

    @Test
    @IR(counts = {"reduce_minI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_minI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static int testMinI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.MIN);
    }

    @Test
    @IR(counts = {"reduce_minL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_minL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testMinL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.MIN);
    }

    // ==================== Max ====================

    @Test
    @IR(counts = {"reduce_maxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_maxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static byte testMaxB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.MAX);
    }

    @Test
    @IR(counts = {"reduce_maxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_maxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static short testMaxS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.MAX);
    }

    @Test
    @IR(counts = {"reduce_maxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_maxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static int testMaxI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.MAX);
    }

    @Test
    @IR(counts = {"reduce_maxL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_maxL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testMaxL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.MAX);
    }

    // ==================== Unsigned Min ====================

    @Test
    @IR(counts = {"reduce_uminI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_uminI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static byte testUMinB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.UMIN);
    }

    @Test
    @IR(counts = {"reduce_uminI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_uminI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static short testUMinS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.UMIN);
    }

    @Test
    @IR(counts = {"reduce_uminI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_uminI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static int testUMinI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.UMIN);
    }

    @Test
    @IR(counts = {"reduce_uminL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_uminL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testUMinL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.UMIN);
    }

    // ==================== Unsigned Max ====================

    @Test
    @IR(counts = {"reduce_umaxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_umaxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static byte testUMaxB() {
        return ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                         .reduceLanes(VectorOperators.UMAX);
    }

    @Test
    @IR(counts = {"reduce_umaxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_umaxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static short testUMaxS() {
        return ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                          .reduceLanes(VectorOperators.UMAX);
    }

    @Test
    @IR(counts = {"reduce_umaxI_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<= 16"})
    @IR(counts = {"reduce_umaxI_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "> 16"})
    public static int testUMaxI() {
        return IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                        .reduceLanes(VectorOperators.UMAX);
    }

    @Test
    @IR(counts = {"reduce_umaxL_identity_neon", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeatureAnd = {"asimd", "true", "sve", "false"},
        applyIf = {"MaxVectorSize", ">= 16"})
    @IR(counts = {"reduce_umaxL_identity_sve", "= 1"}, phase = CompilePhase.FINAL_CODE,
        applyIfCPUFeature = {"sve", "true"})
    public static long testUMaxL() {
        return LongVector.fromArray(LongVector.SPECIES_MAX, LONGS, 0)
                         .reduceLanes(VectorOperators.UMAX);
    }

    public static void main(String[] args) {
        new TestFramework()
            .setDefaultWarmup(10000)
            .addFlags("--add-modules=jdk.incubator.vector")
            .start();
    }
}
