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
 * @bug 8400320
 * @summary Test that C2 does not replace a boxing call's I/O projection
 *          with itself during boxing elimination.
 * @run main/othervm -Xcomp -XX:-TieredCompilation
 *                   -XX:CompileCommand=compileonly,${test.main.class}::test
 *                   -XX:CompileCommand=delayinline,${test.main.class}::sink
 *                   ${test.main.class}
 */

package compiler.eliminateAutobox;

public class TestBoxingEliminationInDeadLoop {
    static void sink(Object o) {}

    static void test() {
        int j = 0;
        do {
            for (int i = 0; i < 1; i++) {
                int r = 42 / 0;
            }
        } while (j < 0);

        // Unreachable.
        while (true) {
            sink(Integer.valueOf(42));
        }
    }

    public static void main(String[] args) {
        sink(Integer.valueOf(42));
        try {
            test();
        } catch (ArithmeticException expected) {
        }
        System.out.println("done");
    }
}
