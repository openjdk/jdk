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
package compiler.loopopts;

import jdk.internal.misc.Unsafe;

/*
 * @test
 * @bug 8399802
 * @summary Test that the compiler does not crash when trying to sink a node that has an oop-to-raw
 *          CheckCast use.
 * @library /test/lib /
 * @modules java.base/jdk.internal.misc
 * @run main ${test.main.class}
 * @run main/othervm -Xbatch -XX:CompileOnly=${test.main.class}*::*
 *                   ${test.main.class}
 */
public class TestSinkNodeWithOopToRawCheckCastUse {
    static final Unsafe U = Unsafe.getUnsafe();
    static int limit = 1;
    static long offset = Unsafe.ARRAY_BYTE_BASE_OFFSET;

    static interface I {
        public Object doIt(byte[] bytes);
    }

    static class A implements I {
        public Object doIt(byte[] bytes) {
            return "42";
        }
    }

    static class B implements I {
        public Object doIt(byte[] bytes) {
            U.putByteVolatile(bytes, offset, (byte)0);
            return bytes;
        }
    }

    static I[] impls = { new A(), new B() };

    static Object read(I[] impls, int index, byte[] bytes) {
        return impls[index].doIt(bytes);
    }

    static void test(I[] impls, byte[][] arrays) {
        for (int i = 0; i < limit; i++) {
            String tmp = (String)read(impls, 0, arrays[i]);
        }
    }

    public static void main(String[] args) {
        byte[][] arrays = new byte[1][1];
        for (int i = 0; i < 20_000; i++) {
            read(impls, 1, arrays[0]);
            test(impls, arrays);
        }
    }
}
