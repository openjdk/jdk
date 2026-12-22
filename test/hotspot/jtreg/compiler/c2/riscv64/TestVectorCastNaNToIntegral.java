/*
 * Copyright (c) 2026, Alibaba Group Holding Limited. All Rights Reserved.
 * Copyright (c) 2018, Red Hat, Inc. All rights reserved.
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
 * @bug 8398024
 * @summary Test that RVV vector casts preserve zero in NaN lanes
 * @requires os.arch == "riscv64" & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*rvv.*"
 * @modules jdk.incubator.vector
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

package compiler.c2.riscv64;

import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.IRNode;
import compiler.lib.ir_framework.Run;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import jdk.incubator.vector.DoubleVector;
import jdk.incubator.vector.FloatVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.test.lib.Asserts;

public class TestVectorCastNaNToIntegral {
    private static final float[] FLOATS = {Float.NaN, -13.5f, 42.75f, Float.NaN};
    private static final double[] DOUBLES = {Double.NaN, -13.5};

    public static void main(String[] args) {
        TestFramework.runWithFlags("--add-modules=jdk.incubator.vector");
    }

    @Test
    @IR(counts = {IRNode.VECTOR_CAST_F2I, IRNode.VECTOR_SIZE_4, "> 0"})
    public static IntVector floatToInt() {
        return (IntVector) FloatVector.fromArray(FloatVector.SPECIES_128, FLOATS, 0)
                                     .convertShape(VectorOperators.F2I, IntVector.SPECIES_128, 0);
    }

    @Test
    @IR(counts = {IRNode.VECTOR_CAST_F2L, IRNode.VECTOR_SIZE_2, "> 0"})
    public static LongVector floatToLong() {
        return (LongVector) FloatVector.fromArray(FloatVector.SPECIES_64, FLOATS, 0)
                                       .convertShape(VectorOperators.F2L, LongVector.SPECIES_128, 0);
    }

    @Test
    @IR(counts = {IRNode.VECTOR_CAST_D2I, IRNode.VECTOR_SIZE_2, "> 0"})
    public static IntVector doubleToInt() {
        return (IntVector) DoubleVector.fromArray(DoubleVector.SPECIES_128, DOUBLES, 0)
                                      .convertShape(VectorOperators.D2I, IntVector.SPECIES_64, 0);
    }

    @Test
    @IR(counts = {IRNode.VECTOR_CAST_D2L, IRNode.VECTOR_SIZE_2, "> 0"})
    public static LongVector doubleToLong() {
        return (LongVector) DoubleVector.fromArray(DoubleVector.SPECIES_128, DOUBLES, 0)
                                        .convertShape(VectorOperators.D2L, LongVector.SPECIES_128, 0);
    }

    @Run(test = {"floatToInt", "floatToLong", "doubleToInt", "doubleToLong"})
    public static void run() {
        IntVector ints = floatToInt();
        LongVector longs = floatToLong();
        IntVector narrowed = doubleToInt();
        LongVector converted = doubleToLong();
        for (int lane = 0; lane < ints.length(); lane++) {
            Asserts.assertEQ(ints.lane(lane), (int) FLOATS[lane], "F2I lane " + lane);
        }
        for (int lane = 0; lane < longs.length(); lane++) {
            Asserts.assertEQ(longs.lane(lane), (long) FLOATS[lane], "F2L lane " + lane);
            Asserts.assertEQ(narrowed.lane(lane), (int) DOUBLES[lane], "D2I lane " + lane);
            Asserts.assertEQ(converted.lane(lane), (long) DOUBLES[lane], "D2L lane " + lane);
        }
    }
}
