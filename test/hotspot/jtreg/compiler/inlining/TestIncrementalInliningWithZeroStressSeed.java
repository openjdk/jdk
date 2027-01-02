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

package compiler.inlining;

import jdk.test.lib.Asserts;

/*
 * @test
 * @bug 8401091
 * @summary Verify that incremental inlining terminates with a zero stress seed
 * @library /test/lib
 * @run main/othervm/timeout=5 -Xbatch -XX:-TieredCompilation
 *                             -XX:+UnlockDiagnosticVMOptions
 *                             -XX:+StressIncrementalInlining
 *                             -XX:StressSeed=0
 *                             -XX:CompileCommand=compileonly,${test.main.class}::test
 *                             ${test.main.class}
 */

public class TestIncrementalInliningWithZeroStressSeed {
    static int f(int x) {
        return x + 1;
    }

    static int test(int x) {
        return f(x) * 3;
    }

    public static void main(String[] args) {
        long sum = 0;
        for (int i = 0; i < 30_000; i++) {
            sum += test(i);
        }

        Asserts.assertEquals(sum, 1_350_045_000L);
    }
}
