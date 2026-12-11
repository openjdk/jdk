/*
 * Copyright (c) 2026 IBM Corporation. All rights reserved.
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
 * @bug 8364043
 * @summary C2 does not optimize String.charAt loop well
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

package compiler.inlining;

import compiler.lib.ir_framework.*;
import jdk.test.lib.Asserts;

public class TestStringCharAtInlining {
    private static final String LATIN1 = "abcdefghij".repeat(100);
    private static final String UTF16 = "\u20ac";
    private static final int LATIN1_SUM = LATIN1.chars().sum();
    private static final int UTF16_SUM = UTF16.chars().sum();
    private static final StringBuilder BUILDER = new StringBuilder("a");

    public static void main(String[] args) {
        TestFramework.run();
    }

    @Test
    @IR(failOn = {IRNode.CALL_OF_METHOD, "java\\.lang\\.String(Latin1|UTF16)?::(charAt|checkIndex)"})
    @IR(counts = {IRNode.COUNTED_LOOP, ">0"})
    static int sum(String s) {
        int sum = 0;
        for (int i = 0; i < s.length(); i++) {
            sum += s.charAt(i);
        }
        return sum;
    }

    @Run(test = "sum")
    @Warmup(10000)
    static void run() {
        Asserts.assertEQ(LATIN1_SUM, sum(LATIN1));
        Asserts.assertEQ(UTF16_SUM, sum(UTF16));
    }

    @Test
    @IR(failOn = {IRNode.CALL_OF_METHOD, "java\\.lang\\.AbstractStringBuilder::isLatin1"})
    @IR(counts = {IRNode.COUNTED_LOOP, ">0"})
    static int sumBuilder(StringBuilder sb) {
        int sum = 0;
        for (int i = 0; i < sb.length(); i++) {
            sum += sb.charAt(i);
        }
        return sum;
    }

    @Run(test = "sumBuilder")
    @Warmup(1000)
    static void runBuilder() {
        Asserts.assertEQ((int) 'a', sumBuilder(BUILDER));
        for (int i = 0; i < 200; i++) {
            try {
                BUILDER.charAt(1);
                throw new RuntimeException();
            } catch (IndexOutOfBoundsException _) {}
        }
    }
}
