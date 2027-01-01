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

package compiler.vectorapi.reshape;

import java.util.Random;

import compiler.lib.ir_framework.Check;
import compiler.lib.ir_framework.CheckAt;
import compiler.lib.ir_framework.CompilePhase;
import compiler.lib.ir_framework.DontCompile;
import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorShape;
import jdk.incubator.vector.VectorSpecies;
import jdk.test.lib.Asserts;

import static jdk.incubator.vector.VectorOperators.B2I;

/*
 * @test
 * @bug 8398821
 * @key randomness
 * @modules jdk.incubator.vector
 * @modules java.base/jdk.internal.misc
 * @summary Test SVE vector cast widening loads.
 * @requires vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*sve.*"
 * @library /test/lib /
 * @run driver compiler.vectorapi.reshape.TestVectorCastLoadWideningSVE
 */
public class TestVectorCastLoadWideningSVE {
    private static final Random r = new Random(1024);

    private static final int MAX_BITS = VectorShape.S_Max_BIT.vectorBitSize();
    // The smallest source shape is 64 bits, so 4x widening needs at least 256 bits.
    private static final VectorShape QUARTER_SHAPE = VectorShape.forBitSize(Math.max(64, MAX_BITS / 4));
    private static final VectorShape QUADRUPLE_SHAPE = VectorShape.forBitSize(QUARTER_SHAPE.vectorBitSize() * 4);

    private static final VectorSpecies<Byte> BYTE_QUARTER = VectorSpecies.of(byte.class, QUARTER_SHAPE);
    private static final VectorSpecies<Short> SHORT_QUARTER = VectorSpecies.of(short.class, QUARTER_SHAPE);
    private static final VectorSpecies<Integer> INT_QUADRUPLE = VectorSpecies.of(int.class, QUADRUPLE_SHAPE);
    private static final VectorSpecies<Long> LONG_QUADRUPLE = VectorSpecies.of(long.class, QUADRUPLE_SHAPE);

    private static final int LENGTH = ByteVector.SPECIES_MAX.length();
    private static final byte[] BYTES = new byte[LENGTH];
    private static final short[] SHORTS = new short[LENGTH];
    private static final int[] INTS = new int[LENGTH];
    private static final short[] SHORT_RESULTS = new short[LENGTH];
    private static final int[] INT_RESULTS = new int[LENGTH];
    private static final long[] LONG_RESULTS = new long[LENGTH];

    static {
        r.nextBytes(BYTES);
        for (int i = 0; i < SHORTS.length; i++) {
            SHORTS[i] = (short) r.nextInt();
            INTS[i] = r.nextInt();
        }
    }

    public static void main(String[] args) {
        TestFramework.runWithFlags("--add-modules=jdk.incubator.vector");
    }

    @DontCompile
    private static void checkShortResultsFromBytes(int length, boolean unsigned) {
        for (int i = 0; i < length; i++) {
            int expected = unsigned ? Byte.toUnsignedInt(BYTES[i]) : BYTES[i];
            Asserts.assertEquals(expected, (int) SHORT_RESULTS[i], "SHORT_RESULTS[" + i + "]");
        }
    }

    @DontCompile
    private static void checkIntResultsFromBytes(int length, boolean unsigned) {
        for (int i = 0; i < length; i++) {
            int expected = unsigned ? Byte.toUnsignedInt(BYTES[i]) : BYTES[i];
            Asserts.assertEquals(expected, INT_RESULTS[i], "INT_RESULTS[" + i + "]");
        }
    }

    @DontCompile
    private static void checkIntResultsFromShorts(int length, boolean unsigned) {
        for (int i = 0; i < length; i++) {
            int expected = unsigned ? Short.toUnsignedInt(SHORTS[i]) : SHORTS[i];
            Asserts.assertEquals(expected, INT_RESULTS[i], "INT_RESULTS[" + i + "]");
        }
    }

    @DontCompile
    private static void checkLongResultsFromShorts(int length, boolean unsigned) {
        for (int i = 0; i < length; i++) {
            long expected = unsigned ? Short.toUnsignedInt(SHORTS[i]) : SHORTS[i];
            Asserts.assertEquals(expected, LONG_RESULTS[i], "LONG_RESULTS[" + i + "]");
        }
    }

    @DontCompile
    private static void checkLongResultsFromInts(int length, boolean unsigned) {
        for (int i = 0; i < length; i++) {
            long expected = unsigned ? Integer.toUnsignedLong(INTS[i]) : INTS[i];
            Asserts.assertEquals(expected, LONG_RESULTS[i], "LONG_RESULTS[" + i + "]");
        }
    }

    @Test
    @IR(counts = {"vcvtBtoS_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testBResizeS() {
        ShortVector sv = (ShortVector) ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                .convert(VectorOperators.B2S, 0);
        sv.intoArray(SHORT_RESULTS, 0);
    }

    @Check(test = "testBResizeS", when = CheckAt.COMPILED)
    public static void checkBResizeS() {
        checkShortResultsFromBytes(ShortVector.SPECIES_MAX.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtBtoS_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testUBResizeS() {
        ShortVector sv = (ShortVector) ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                .convert(VectorOperators.ZERO_EXTEND_B2S, 0);
        sv.intoArray(SHORT_RESULTS, 0);
    }

    @Check(test = "testUBResizeS", when = CheckAt.COMPILED)
    public static void checkUBResizeS() {
        checkShortResultsFromBytes(ShortVector.SPECIES_MAX.length(), true);
    }

    @Test
    @IR(counts = {"vcvtBtoI_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testBResizeI() {
        IntVector iv = (IntVector) ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                .convert(B2I, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testBResizeI", when = CheckAt.COMPILED)
    public static void checkBResizeI() {
        checkIntResultsFromBytes(IntVector.SPECIES_MAX.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtBtoI_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testUBResizeI() {
        IntVector iv = (IntVector) ByteVector.fromArray(ByteVector.SPECIES_MAX, BYTES, 0)
                .convert(VectorOperators.ZERO_EXTEND_B2I, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testUBResizeI", when = CheckAt.COMPILED)
    public static void checkUBResizeI() {
        checkIntResultsFromBytes(IntVector.SPECIES_MAX.length(), true);
    }

    @Test
    @IR(counts = {"vcvtStoI_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testSResizeI() {
        IntVector iv = (IntVector) ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                .convert(VectorOperators.S2I, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testSResizeI", when = CheckAt.COMPILED)
    public static void checkSResizeI() {
        checkIntResultsFromShorts(IntVector.SPECIES_MAX.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtStoI_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testUSResizeI() {
        IntVector iv = (IntVector) ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                .convert(VectorOperators.ZERO_EXTEND_S2I, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testUSResizeI", when = CheckAt.COMPILED)
    public static void checkUSResizeI() {
        checkIntResultsFromShorts(IntVector.SPECIES_MAX.length(), true);
    }

    @Test
    @IR(counts = {"vcvtStoL_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testSResizeL() {
        LongVector lv = (LongVector) ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                .convert(VectorOperators.S2L, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testSResizeL", when = CheckAt.COMPILED)
    public static void checkSResizeL() {
        checkLongResultsFromShorts(LongVector.SPECIES_MAX.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtStoL_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testUSResizeL() {
        LongVector lv = (LongVector) ShortVector.fromArray(ShortVector.SPECIES_MAX, SHORTS, 0)
                .convert(VectorOperators.ZERO_EXTEND_S2L, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testUSResizeL", when = CheckAt.COMPILED)
    public static void checkUSResizeL() {
        checkLongResultsFromShorts(LongVector.SPECIES_MAX.length(), true);
    }

    @Test
    @IR(counts = {"vcvtItoL_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testIResizeL() {
        LongVector lv = (LongVector) IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                .convert(VectorOperators.I2L, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testIResizeL", when = CheckAt.COMPILED)
    public static void checkIResizeL() {
        checkLongResultsFromInts(LongVector.SPECIES_MAX.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtItoL_resize_load", "> 0"}, phase = CompilePhase.FINAL_CODE)
    public static void testUIResizeL() {
        LongVector lv = (LongVector) IntVector.fromArray(IntVector.SPECIES_MAX, INTS, 0)
                .convert(VectorOperators.ZERO_EXTEND_I2L, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testUIResizeL", when = CheckAt.COMPILED)
    public static void checkUIResizeL() {
        checkLongResultsFromInts(LongVector.SPECIES_MAX.length(), true);
    }

    @Test
    @IR(counts = {"vcvtBtoI_load", "> 0"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">=32"})
    @IR(failOn = {"vcvtBtoI_load"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<32"})
    public static void testBToI() {
        IntVector iv = (IntVector) ByteVector.fromArray(BYTE_QUARTER, BYTES, 0)
                .convertShape(B2I, INT_QUADRUPLE, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testBToI", when = CheckAt.COMPILED)
    public static void checkBToI() {
        checkIntResultsFromBytes(INT_QUADRUPLE.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtBtoI_load", "> 0"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">=32"})
    @IR(failOn = {"vzeroExtBtoI_load"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<32"})
    public static void testUBToI() {
        IntVector iv = (IntVector) ByteVector.fromArray(BYTE_QUARTER, BYTES, 0)
                .convertShape(VectorOperators.ZERO_EXTEND_B2I, INT_QUADRUPLE, 0);
        iv.intoArray(INT_RESULTS, 0);
    }

    @Check(test = "testUBToI", when = CheckAt.COMPILED)
    public static void checkUBToI() {
        checkIntResultsFromBytes(INT_QUADRUPLE.length(), true);
    }

    @Test
    @IR(counts = {"vcvtStoL_load", "> 0"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">=32"})
    @IR(failOn = {"vcvtStoL_load"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<32"})
    public static void testSToL() {
        LongVector lv = (LongVector) ShortVector.fromArray(SHORT_QUARTER, SHORTS, 0)
                .convertShape(VectorOperators.S2L, LONG_QUADRUPLE, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testSToL", when = CheckAt.COMPILED)
    public static void checkSToL() {
        checkLongResultsFromShorts(LONG_QUADRUPLE.length(), false);
    }

    @Test
    @IR(counts = {"vzeroExtStoL_load", "> 0"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", ">=32"})
    @IR(failOn = {"vzeroExtStoL_load"}, phase = CompilePhase.FINAL_CODE,
        applyIf = {"MaxVectorSize", "<32"})
    public static void testUSToL() {
        LongVector lv = (LongVector) ShortVector.fromArray(SHORT_QUARTER, SHORTS, 0)
                .convertShape(VectorOperators.ZERO_EXTEND_S2L, LONG_QUADRUPLE, 0);
        lv.intoArray(LONG_RESULTS, 0);
    }

    @Check(test = "testUSToL", when = CheckAt.COMPILED)
    public static void checkUSToL() {
        checkLongResultsFromShorts(LONG_QUADRUPLE.length(), true);
    }

}
