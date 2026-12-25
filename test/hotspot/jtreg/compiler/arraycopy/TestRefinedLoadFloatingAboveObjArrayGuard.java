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
package compiler.arraycopy;

import java.util.Arrays;

/*
 * @test
 * @bug 8400322
 * @summary Intrinsic implementation of Arrays::copyOf must cast the klass pointer to Object[]
 *          before loading the refined klass pointer from it.
 * @run main ${test.main.class}
 * @run main/othervm -Xbatch -XX:CompileOnly=${test.main.class}::test
 *                   -XX:+UnlockDiagnosticVMOptions -XX:+StressGCM
 *                   ${test.main.class}
 */
public class TestRefinedLoadFloatingAboveObjArrayGuard {
    static Object[] src = new Object[2];

    @SuppressWarnings({"unchecked", "rawtypes"})
    static Object test(Class c) {
        return Arrays.copyOf(src, 2, c);
    }

    public static void main(String[] args) {
        // Object[] is not a String[]: the intrinsic's subtype check fails (uncommon trap, reason
        // class_check), so the recompiled intrinsic expands a checkcast_arraycopy
        for (int i = 0; i < 20_000; i++) {
            test(String[].class);
        }
        // int[].class must take the intrinsic's non-reference-array bailout (then the interpreter
        // throws)
        try {
            test(int[].class);
            throw new AssertionError("Should have thrown");
        } catch (RuntimeException e) {}
    }
}
