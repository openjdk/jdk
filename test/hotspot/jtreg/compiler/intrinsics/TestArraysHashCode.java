/*
 * Copyright (c) 2023, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @test id=normal
 * @bug 8301093 8401282
 * @summary Verify failure to intrinsify does not pollute control flow and that intrinsic doesn't eliminate
 *          preceding stores
 * @library /test/lib /
 * @modules java.base/jdk.internal.util:+open
 *
 * @run main/othervm -Xbatch -XX:-TieredCompilation compiler.intrinsics.TestArraysHashCode
 */

/*
 * @test id=osr
 * @bug 8391146
 * @summary Verify array type check in OSR compilation
 * @library /test/lib /
 * @modules java.base/jdk.internal.util:+open
 *
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileThreshold=50 compiler.intrinsics.TestArraysHashCode
 */

package compiler.intrinsics;

import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.nio.ByteOrder;
import jdk.internal.util.ArraysSupport;
import jdk.test.lib.Asserts;

public class TestArraysHashCode {

    private static final Method vectorizedHashCode;
    private static final int T_BOOLEAN;

    static {
        try {
            var arraysSupport = Class.forName("jdk.internal.util.ArraysSupport");
            vectorizedHashCode = arraysSupport.getDeclaredMethod("vectorizedHashCode",
                    Object.class, int.class, int.class, int.class, int.class);
            vectorizedHashCode.setAccessible(true);
            Field f = arraysSupport.getDeclaredField("T_BOOLEAN");
            f.setAccessible(true);
            T_BOOLEAN = f.getInt(null);
        } catch (Throwable e) {
            throw new RuntimeException(e);
        }
    }

    static int type;
    static byte[] bytes;

    public static void main(String[] args)
            throws InvocationTargetException, IllegalAccessException {
        // read
        bytes = new byte[256];
        type = T_BOOLEAN;
        testIntrinsicWithConstantType();
        testIntrinsicWithNonConstantType();
        testIntrinsicWriteDependency();
    }

    private static void testIntrinsicWithConstantType()
            throws InvocationTargetException, IllegalAccessException {
        for (int i = 0; i < 20_000; i++) {
            testIntrinsic(bytes, T_BOOLEAN);
        }
    }

    // ok, but shouldn't be intrinsified due the non-constant type
    private static void testIntrinsicWithNonConstantType()
            throws InvocationTargetException, IllegalAccessException {
        type = T_BOOLEAN;
        for (int i = 0; i < 20_000; i++) {
            testIntrinsic(bytes, type);
        }
    }

    private static int testIntrinsic(byte[] bytes, int type)
            throws InvocationTargetException, IllegalAccessException {
        return (int) vectorizedHashCode.invoke(null, bytes, 0, 256, 1, type);
    }

    private static void testIntrinsicWriteDependency() {
        byte[] b = new byte[4];
        for (int i = 0; i < 20_000; i++) {
            Asserts.assertEQ((i & 255), last(b, i));
        }
    }

    static final int lo = ByteOrder.nativeOrder() == ByteOrder.LITTLE_ENDIAN ? 0 : 1;

    static int last(byte[] b, int n) {
        b[2 + lo] = (byte)n;
        int h = ArraysSupport.hashCodeOfUTF16(b, 0, 2, 0);
        b[2 + lo] = 0;
        return h;
    }

}
