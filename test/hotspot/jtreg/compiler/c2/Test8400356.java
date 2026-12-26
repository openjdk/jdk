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
 * @bug 8400356
 * @summary C2 must not crash when initializing an array with a bottom element type
 * @run main/othervm -XX:-TieredCompilation -Xbatch Test8400356
 * @run main/othervm Test8400356
 */
import java.lang.reflect.Array;

public class Test8400356 {
    static int[] a0 = new int[24];
    static abstract class A { final int v; A(int v) { this.v = v; } }
    static class C0 extends A { C0(int v) { super(v); } }
    static final class U { }
    static final class H { }

    static int cls(Class<?> c) {
        if (c == Object[].class) return 5;
        if (c.isArray()) return 40 + cls(c.getComponentType());
        return 99;
    }

    static Object mk(int k) {
        return Math.floorMod(k, 16) == 10 ? new C0[1] : null;
    }

    static long test() {
        H[] hs = {new H()};
        long acc = 0;
        for (int i = 0; i < a0.length; i++) {
            int k = a0[i];
            Object m6 = mk(k + 4);
            acc += m6 == null ? 3 : cls(m6.getClass());
            Class<?> kc;
            switch (k & 7) {
                case 1:  kc = Object[].class; break;
                case 2:  kc = U.class; break;
                default: kc = int.class;
            }
            acc = acc * 31 + cls(kc);
            acc += Array.getLength(Array.newInstance(kc, 1));
        }
        return acc;
    }

    public static void main(String[] args) {
        for (int i = 0; i < a0.length; i++) a0[i] = i;
        long s = 0;
        for (int r = 0; r < 20_000; r++) {
            s += test();
        }
        long expected = 4557464850227614400L;
        if (s != expected) {
            throw new RuntimeException("Wrong result: " + s + ", expected " + expected);
        }
    }
}
