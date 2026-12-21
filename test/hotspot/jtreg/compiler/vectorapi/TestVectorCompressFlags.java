/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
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
 * @bug 8399660
 * @key stress randomness
 * @summary AArch64 SVE byte and short vector compression should kill the flags register
 * @modules jdk.incubator.vector
 *
 * @run main/othervm -XX:+IgnoreUnrecognizedVMOptions -XX:+UnlockDiagnosticVMOptions
 *                   -Xbatch -XX:+StressLCM -XX:+StressGCM -XX:StressSeed=11
 *                   ${test.main.class}
 * @run main/othervm -XX:+IgnoreUnrecognizedVMOptions -XX:+UnlockDiagnosticVMOptions
 *                   -Xbatch -XX:+StressLCM -XX:+StressGCM
 *                   ${test.main.class}
 * @run main ${test.main.class}
 */

package compiler.vectorapi;

import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorMask;

public class TestVectorCompressFlags {
    static int testByte(float a, float b, VectorMask<Byte> mask) {
        byte value = (byte) (a < b ? 1 : 2);
        int result = ByteVector.broadcast(ByteVector.SPECIES_PREFERRED, value).compress(mask).lane(0);
        return a < b ? result : ~result;
    }

    static int testShort(float a, float b, VectorMask<Short> mask) {
        short value = (short) (a < b ? 1 : 2);
        int result = ShortVector.broadcast(ShortVector.SPECIES_PREFERRED, value).compress(mask).lane(0);
        return a < b ? result : ~result;
    }

    public static void main(String[] args) {
        var byteMask = ByteVector.SPECIES_PREFERRED.indexInRange(0, 1);
        var shortMask = ShortVector.SPECIES_PREFERRED.indexInRange(0, 1);

        for (int i = 0; i < 10_000; i++) {
            int a = i % 3 - 1;
            int expected = a < 0 ? 1 : ~2;

            int actualByte = testByte(a, 0, byteMask);
            if (actualByte != expected) {
                throw new AssertionError("testByte: " + actualByte + " != " + expected);
            }

            int actualShort = testShort(a, 0, shortMask);
            if (actualShort != expected) {
                throw new AssertionError("testShort: " + actualShort + " != " + expected);
            }
        }
    }
}
