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
 * @bug 8400615
 * @summary C2 must not emit profileBoolean traps after too many recompilations
 * @requires vm.compiler2.enabled
 *
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:PerMethodRecompilationCutoff=2
 *                   -XX:CompileCommand=compileonly,${test.main.class}::test
 *                   ${test.main.class}
 */

package compiler.uncommontrap;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;

public class TestProfileBooleanRecompileCutoff {
    static final boolean[] TF = {true, false};

    static boolean isNonNegative(int x) { return TF[x >>> 31]; } // no branch
    static int inc(int x) { return x + 1; }
    static int dec(int x) { return x - 1; }

    // The guardWithTest lambda form calls MethodHandleImpl.profileBoolean, a C2 intrinsic.
    static final MethodHandle GWT;
    static {
        try {
            MethodHandles.Lookup l = MethodHandles.lookup();
            Class<?> c = TestProfileBooleanRecompileCutoff.class;
            MethodType intToInt = MethodType.methodType(int.class, int.class);
            GWT = MethodHandles.guardWithTest(
                    l.findStatic(c, "isNonNegative", MethodType.methodType(boolean.class, int.class)),
                    l.findStatic(c, "inc", intToInt),
                    l.findStatic(c, "dec", intToInt));
        } catch (ReflectiveOperationException e) {
            throw new Error(e);
        }
    }

    static int test(int p, int x) throws Throwable {
        int r = (int) GWT.invokeExact(x); // only "true" is seen during warmup
        try {
            r += Math.addExact(p, 1);     // p == MAX_VALUE: Reason_intrinsic trap
        } catch (ArithmeticException e) {
            r += 3;
        }
        if (p == 1) r += 5;               // unstable_if trap: 1st decompile
        if (p == 2) r += 7;               // unstable_if trap: 2nd decompile
        return r;
    }

    static void warmup() throws Throwable {
        for (int i = 0; i < 20_000; i++) {
            check(0, i, i + 2);
        }
    }

    static void check(int p, int x, int expected) throws Throwable {
        int r = test(p, x);
        if (r != expected) {
            throw new RuntimeException("test(" + p + ", " + x + ") = " + r + ", expected " + expected);
        }
    }

    public static void main(String[] args) throws Throwable {
        warmup();
        check(Integer.MAX_VALUE, 1, 5);
        warmup();
        check(1, 1, 9);
        warmup();
        check(2, 1, 12);
        warmup();        // recompilation after the cutoff
        check(0, -5, -5); // "false" is seen for the first time
    }
}
