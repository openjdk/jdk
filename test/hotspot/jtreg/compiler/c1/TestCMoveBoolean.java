/*
 * Copyright (c) 2026, Institute of Software, Chinese Academy of Sciences.
 * All rights reserved.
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
 * @bug 8398528
 * @summary Test C1 conditional moves producing boolean values
 * @requires os.arch == "riscv64" & vm.compiler1.enabled
 * @run main/othervm -XX:TieredStopAtLevel=1 -Xbatch
 *                   -XX:CompileCommand=compileonly,compiler.c1.TestCMoveBoolean::test*
 *                   compiler.c1.TestCMoveBoolean
 */

package compiler.c1;

public class TestCMoveBoolean {
    interface TestMethod {
        long apply(int a, int b);
    }

    enum Condition {
        EQUAL, NOT_EQUAL, LESS, LESS_EQUAL, GREATER_EQUAL, GREATER
    }

    static final int[] VALUES = {
        Integer.MIN_VALUE, -9, -1, 0, 1, 7, 8, Integer.MAX_VALUE
    };

    static long testEqual(int a, int b) {
        return (a == 0 ? 1 : 0)
             | ((a == b ? 0 : 1) << 1)
             | ((a == 7 ? 0L : 1L) << 2)
             | ((a == b ? 1L : 0L) << 3);
    }

    static long testNotEqual(int a, int b) {
        return (a != 0 ? 1 : 0)
             | ((a != b ? 0 : 1) << 1)
             | ((a != 7 ? 0L : 1L) << 2)
             | ((a != b ? 1L : 0L) << 3);
    }

    static long testLess(int a, int b) {
        return (a < 0 ? 1 : 0)
             | ((a < b ? 0 : 1) << 1)
             | ((a < 7 ? 0L : 1L) << 2)
             | ((a < b ? 1L : 0L) << 3);
    }

    static long testLessEqual(int a, int b) {
        return (a <= 0 ? 1 : 0)
             | ((a <= b ? 0 : 1) << 1)
             | ((a <= 7 ? 0L : 1L) << 2)
             | ((a <= b ? 1L : 0L) << 3);
    }

    static long testGreaterEqual(int a, int b) {
        return (a >= 0 ? 1 : 0)
             | ((a >= b ? 0 : 1) << 1)
             | ((a >= 7 ? 0L : 1L) << 2)
             | ((a >= b ? 1L : 0L) << 3);
    }

    static long testGreater(int a, int b) {
        return (a > 0 ? 1 : 0)
             | ((a > b ? 0 : 1) << 1)
             | ((a > 7 ? 0L : 1L) << 2)
             | ((a > b ? 1L : 0L) << 3);
    }

    static boolean evaluate(Condition condition, int a, int b) {
        return switch (condition) {
            case EQUAL -> a == b;
            case NOT_EQUAL -> a != b;
            case LESS -> a < b;
            case LESS_EQUAL -> a <= b;
            case GREATER_EQUAL -> a >= b;
            case GREATER -> a > b;
        };
    }

    static long expected(Condition condition, int a, int b) {
        return (evaluate(condition, a, 0) ? 1L : 0L)
             | ((!evaluate(condition, a, b) ? 1L : 0L) << 1)
             | ((!evaluate(condition, a, 7) ? 1L : 0L) << 2)
             | ((evaluate(condition, a, b) ? 1L : 0L) << 3);
    }

    public static void main(String[] args) {
        TestMethod[] methods = {
            TestCMoveBoolean::testEqual,
            TestCMoveBoolean::testNotEqual,
            TestCMoveBoolean::testLess,
            TestCMoveBoolean::testLessEqual,
            TestCMoveBoolean::testGreaterEqual,
            TestCMoveBoolean::testGreater
        };
        Condition[] conditions = Condition.values();
        long sink = 0;

        for (TestMethod method : methods) {
            for (int i = 0; i < 10_000; i++) {
                sink ^= method.apply(VALUES[i & 7], VALUES[(i >>> 3) & 7]);
            }
        }

        for (int i = 0; i < methods.length; i++) {
            for (int a : VALUES) {
                for (int b : VALUES) {
                    long actual = methods[i].apply(a, b);
                    long expected = expected(conditions[i], a, b);
                    if (actual != expected) {
                        throw new AssertionError(conditions[i] + ": a=" + a + ", b=" + b
                                + ", expected=" + expected + ", actual=" + actual);
                    }
                }
            }
        }

        if (sink == Long.MIN_VALUE) {
            throw new AssertionError("Unexpected result");
        }
    }
}
