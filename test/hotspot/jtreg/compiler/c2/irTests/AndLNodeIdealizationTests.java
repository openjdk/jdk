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
package compiler.c2.irTests;

import jdk.test.lib.Asserts;
import compiler.lib.ir_framework.*;

/*
 * @test
 * @bug 8322589 8335444
 * @key randomness
 * @summary Test that Ideal transformations of AndLNode* are being performed as expected.
 * @library /test/lib /
 * @run driver compiler.c2.irTests.AndLNodeIdealizationTests
 */
public class AndLNodeIdealizationTests {

    public static void main(String[] args) {
        TestFramework.run();
    }

    @Run(test = { "test1", "test2", "test3", "test4", "test5", "test6", "test7", "test8", "test9" })
    public void runMethod() {
        long a = RunInfo.getRandom().nextLong();
        long b = RunInfo.getRandom().nextLong();

        long min = Long.MIN_VALUE;
        long max = Long.MAX_VALUE;

        assertResult(0, 0);
        assertResult(10, 20);
        assertResult(10, -20);
        assertResult(-10, 20);
        assertResult(-10, -20);
        assertResult(a, b);
        assertResult(b, a);
        assertResult(min, min);
        assertResult(max, max);
    }

    @Run(test = { "test10", "test11" })
    public void runMethodConvI2L() {
        int a = RunInfo.getRandom().nextInt();

        assertResultConvI2L(0);
        assertResultConvI2L(10);
        assertResultConvI2L(-10);
        assertResultConvI2L(Integer.MIN_VALUE);
        assertResultConvI2L(Integer.MAX_VALUE);
        assertResultConvI2L(a);
    }

    @DontCompile
    public void assertResult(long a, long b) {
        Asserts.assertEQ((~a) & (~b), test1(a, b));
        Asserts.assertEQ((a & 15) >= 0, test2(a, b));
        Asserts.assertEQ((a & 15) > 15, test3(a, b));
        Asserts.assertEQ((a & (b >>> 1)) >= 0, test4(a, b));
        Asserts.assertEQ((a & (b >>> 62)) > 3, test5(a, b));
        Asserts.assertEQ(((byte)a & -8L) >= -128, test6(a, b));
        Asserts.assertEQ(((byte)a & -8L) <= 127, test7(a, b));
        Asserts.assertEQ(((a & 255) & (char)b) > 255, test8(a, b));
        Asserts.assertEQ((((a & 1) - 3) & ((b & 2) - 10)) > -8, test9(a, b));
    }

    @DontCompile
    public void assertResultConvI2L(int a) {
        Asserts.assertEQ(a & -8L, test10(a));
        Asserts.assertEQ(a & 0xFFFFFFFFL, test11(a));
    }

    @Run(test = { "test12", "test13", "test14", "test15" })
    public void runMethodConvL2I() {
        long a = RunInfo.getRandom().nextLong();

        assertResultConvL2I(0);
        assertResultConvL2I(1);
        assertResultConvL2I(-1);
        assertResultConvL2I(Integer.MIN_VALUE);
        assertResultConvL2I(0x0000_0000_7FFF_FFFFL);
        assertResultConvL2I(0x0000_0000_FFFF_FFFFL);
        assertResultConvL2I(0x7FFF_FFFF_0000_0001L);
        assertResultConvL2I(0x8000_0000_8000_0000L);
        assertResultConvL2I(a);
    }

    @DontCompile
    public void assertResultConvL2I(long a) {
        Asserts.assertEQ((long)(int)a & 0xFFFFL, test12(a));
        Asserts.assertEQ((long)(int)a & 0x8000_0001L, test13(a));
        Asserts.assertEQ((long)(int)a & 0xFFFFFFFFL, test14(a));
        Asserts.assertEQ((long)(int)a & 0x1_0000_FFFFL, test15(a));
    }

    @Test
    @IR(failOn = { IRNode.AND })
    @IR(counts = { IRNode.OR, "1",
                   IRNode.XOR, "1" })
    // Checks (~a) & (~b) => ~(a | b)
    public long test1(long a, long b) {
        return (~a) & (~b);
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks a & 15 => [0, 15]
    public boolean test2(long a, long b) {
        return (a & 15) >= 0;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks a & 15 => [0, 15]
    public boolean test3(long a, long b) {
        return (a & 15) > 15;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks a & [0, long_max] => [0, long_max]
    public boolean test4(long a, long b) {
        return (a & (b >>> 1)) >= 0;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks a & [0, 3] => [0, 3]
    public boolean test5(long a, long b) {
        return (a & (b >>> 62)) > 3;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks [-128, 127] & -8 => [-128, 127]
    public boolean test6(long a, long b) {
        return ((byte)a & -8L) >= -128;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks [-128, 127] & -8 => [-128, 127]
    public boolean test7(long a, long b) {
        return ((byte)a & -8L) <= 127;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks that [0, 255] & [0, 65535] => [0, 255]
    public boolean test8(long a, long b) {
        return ((a & 255) & (char)b) > 255;
    }

    @Test
    @IR(failOn = { IRNode.AND })
    // Checks that [-3, -2] & [-10, -8] => [-16, -8]
    public boolean test9(long a, long b) {
        return (((a & 1) - 3) & ((b & 2) - 10)) > -8;
    }

    @Test
    @IR(failOn = { IRNode.AND_L })
    @IR(counts = { IRNode.AND_I, "1",
                   IRNode.CONV_I2L, "1" })
    // Checks ConvI2L(a) & -8 => ConvI2L(a & -8), the mask being a sign
    // extension of its 32-bit value
    public long test10(int a) {
        return a & -8L;
    }

    @Test
    @IR(counts = { IRNode.AND_L, "1" })
    @IR(failOn = { IRNode.AND_I })
    // Checks that ConvI2L(a) & 0xFFFFFFFF is not commuted: 0xFFFFFFFF is not a
    // sign extension of a 32-bit value, so the result must stay zero extended
    public long test11(int a) {
        return a & 0xFFFFFFFFL;
    }

    @Test
    @IR(counts = { IRNode.AND_I, "1",
                   IRNode.CONV_I2L, "1",
                   IRNode.CONV_L2I, "1" })
    @IR(failOn = { IRNode.AND_L })
    // The mask fits in a signed int, so prefer commuting the AND with ConvI2L
    // over removing the conversions.
    public long test12(long a) {
        return (long)(int)a & 0xFFFFL;
    }

    @Test
    @IR(counts = { IRNode.AND_L, "1" })
    @IR(failOn = { IRNode.CONV_I2L, IRNode.CONV_L2I })
    // Checks ConvI2L(ConvL2I(a)) & 0x80000001 => a & 0x80000001: bit 31 is
    // kept but bits 32..63 are cleared, so the sign extension is invisible
    public long test13(long a) {
        return (long)(int)a & 0x8000_0001L;
    }

    @Test
    @IR(counts = { IRNode.AND_L, "1" })
    @IR(failOn = { IRNode.CONV_I2L, IRNode.CONV_L2I })
    // The full low-word mask also allows both conversions to be dropped.
    public long test14(long a) {
        return (long)(int)a & 0xFFFFFFFFL;
    }

    @Test
    @IR(counts = { IRNode.AND_L, "1",
                   IRNode.CONV_I2L, "1",
                   IRNode.CONV_L2I, "1" })
    // Checks that ConvI2L(ConvL2I(a)) & 0x10000FFFF is not simplified: the
    // mask keeps bit 32
    public long test15(long a) {
        return (long)(int)a & 0x1_0000_FFFFL;
    }
}
