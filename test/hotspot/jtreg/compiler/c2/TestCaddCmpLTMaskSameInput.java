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

/**
 * @test
 * @bug 8398753
 * @summary C2: Wrong result with conditional-add
 * @run main/othervm -Xbatch -XX:-TieredCompilation
 *                           -XX:CompileCommand=compileonly,${test.main.class}::test
 *                           ${test.main.class}
 */

package compiler.c2;

public class TestCaddCmpLTMaskSameInput {
    static int field;

    static int test(int q) {
        int p = field;
        int result = p - q;
        if (p < q) {
            result += p;
        }
        return result;
    }

    public static void main(String[] args) {
        for (int i = 0; i < 100_000; i++) {
            field = 1;
            if (test(2) != 0) {
                throw new RuntimeException("Wrong result");
            }
            field = 3;
            if (test(2) != 1) {
                throw new RuntimeException("Wrong result");
            }
        }
    }
}
