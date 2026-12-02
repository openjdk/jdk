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
 * @bug 8397474
 * @summary C2 corrupts Arrays.copyOf results with compact object headers
 * @run main/othervm -Xbatch -XX:+UseCompactObjectHeaders
 *                   -XX:CompileCommand=compileonly,compiler.arraycopy.TestCopyOfGrowZeroShrink::test*
 *                   ${test.main.class}
 * @run main/othervm -Xbatch -XX:-UseCompactObjectHeaders
 *                   -XX:CompileCommand=compileonly,compiler.arraycopy.TestCopyOfGrowZeroShrink::test*
 *                   ${test.main.class}
 */

package compiler.arraycopy;

import java.util.Arrays;

public class TestCopyOfGrowZeroShrink {
    static byte[] SRC = new byte[32];
    static int END = 33;
    static byte sink;

    static {
        for (int i = 0; i < SRC.length; i++) SRC[i] = (byte) (i + 1);
    }

    static long test() {
        byte[] b = Arrays.copyOf(SRC, 33);
        for (int i = 32; i < END; i++) b[i] = 0;
        byte[] c = Arrays.copyOf(b, 32);
        long first8 = 0;
        for (int i = 0; i < c.length; i++) if (i < 8) first8 |= (c[i] & 0xffL) << (8 * i);
        return first8;
    }

    static byte[] testOffset4() {
        byte[] b = Arrays.copyOf(SRC, 33);
        for (int i = 32; i < END; i++) b[i] = 0;
        byte[] c = new byte[32];
        System.arraycopy(b, 4, c, 4, 28);
        sink = c[4];
        return c;
    }

    static String bytes(long x) {
        StringBuilder sb = new StringBuilder("[");
        for (int i = 0; i < 8; i++) sb.append(i == 0 ? "" : ", ").append((byte) (x >>> (8 * i)));
        return sb.append(", ...]").toString();
    }

    public static void main(String[] args) {
        long expected = test();
        byte[] expectedArr = testOffset4();
        for (int iter = 1; iter < 100_000; iter++) {
            long got = test();
            if (got != expected) {
                throw new RuntimeException("test: FAIL at iteration " + iter + ": expected "
                        + bytes(expected) + " got " + bytes(got));
            }
            byte[] gotArr = testOffset4();
            int idx = Arrays.mismatch(expectedArr, gotArr);
            if (idx >= 0) {
                throw new RuntimeException("testOffset4: FAIL at iteration " + iter
                        + ", first mismatch at index " + idx + ": expected "
                        + Arrays.toString(expectedArr) + " got " + Arrays.toString(gotArr));
            }
        }
    }
}
