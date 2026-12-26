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
package compiler.intrinsics;

import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import jdk.test.lib.Asserts;

/*
 * @test
 * @bug 8400352
 * @summary For UTF-16 strings, String::hashCode operates on a byte[] as if it is a char[], but
 *          memory analysis must still be aware that the accessed memory is a byte[].
 * @library /test/lib
 * @run main ${test.main.class}
 * @run main/othervm -XX:-CompactStrings -XX:+UseSerialGC -Xbatch
 *                   -XX:CompileOnly=${test.main.class}::test
 *                   -XX:CompileCommand=inline,java.lang.String*::*
 *                   -XX:+UnlockDiagnosticVMOptions -XX:+StressGCM ${test.main.class}
 */
public class TestStringHashCodeAdrType {
    static byte[] bytes = new byte[86];
    static int[] results = new int[13];

    static void test() {
        for (int i = 0; i < 13; i++) {
            String s = new String(bytes, i % 3, 4, StandardCharsets.US_ASCII);
            results[i] = s.hashCode();
        }
    }

    public static void main(String[] args) {
        Arrays.fill(bytes, (byte) 1);
        int expected = ((31 + 1) * 31 + 1) * 31 + 1;
        for (int i = 0; i < 2000; i++) {
            test();
            for (int r : results) {
                Asserts.assertEQ(expected, r);
            }
        }
    }
}
