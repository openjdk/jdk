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
 * @bug 8401115
 * @summary C1 range check elimination must not treat a relative lower bound as x >= 0 for irem
 * @run main/othervm -Xint Test8401115
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=1 Test8401115
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=2 Test8401115
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=3 Test8401115
 * @run main/othervm -Xbatch -XX:-TieredCompilation Test8401115
 */
public class Test8401115 {
    static int f(int i, int j) {
        int[] a = new int[10];
        if (i >= j) {
            return a[i % 4];
        }
        return -1;
    }

    static int g(int i, int j) {
        int[] a = new int[10];
        if (i >= j) {
            return a[i % -4];
        }
        return -1;
    }

    static void expectAIOOBE(int i, int j, boolean neg) {
        try {
            int r = neg ? g(i, j) : f(i, j);
            throw new RuntimeException("Expected AIOOBE for (" + i + "," + j + "), got " + r);
        } catch (ArrayIndexOutOfBoundsException expected) {
        }
    }

    static void check(int i, int j, int expected) {
        int r = f(i, j);
        if (r != expected) {
            throw new RuntimeException("Wrong result for (" + i + "," + j + "): " + r);
        }
    }

    public static void main(String[] args) {
        for (int k = 0; k < 20_000; k++) {
            check(0, 0, 0);
        }
        expectAIOOBE(-1, -5, false);
        expectAIOOBE(-5, -6, false);
        expectAIOOBE(-1, -1, false);
        expectAIOOBE(-1, -5, true);
        check(-4, -5, 0);
        check(-8, -9, 0);
        check(7, 0, 0);
    }
}

