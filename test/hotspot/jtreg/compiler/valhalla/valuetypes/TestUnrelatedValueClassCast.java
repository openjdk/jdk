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
 * @bug 8399761
 * @summary checkcast to an unrelated value class must not replace the source
 *          object with a null object of the target class in the JIT map
 * @library /test/lib
 * @enablePreview
 * @run main/othervm -Xbatch -XX:-TieredCompilation
 *      compiler.valhalla.valuetypes.TestUnrelatedValueClassCast
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:-UseCompressedOops
 *      compiler.valhalla.valuetypes.TestUnrelatedValueClassCast
 */

package compiler.valhalla.valuetypes;

/**
 * Reproducer for JDK-8399761.
 *
 * A checkcast to an unrelated value class can only succeed when the source is
 * null.  GraphKit::gen_checkcast used to scalarize the cast result and then
 * replace the *source* object in the JIT map with a null value object of the
 * target class.  That corrupts the source local: the later `instanceof V1`
 * no longer sees the original V1 object, and merging the success path with
 * the ClassCastException path mixes two different value classes (wrong result
 * or a C2 crash when the classes have different layouts).
 */
public class TestUnrelatedValueClassCast {

    static value class V1 {
        int a;
        V1(int a) {
            this.a = a;
            super();
        }
    }

    static value class V2 {
        int b;
        V2(int b) {
            this.b = b;
            super();
        }
    }

    // Variant with a different layout to expose the crash when the two value
    // classes get merged at the loop backedge.
    static value class V3 {
        int b;
        long pad;
        V3(int b) {
            this.b = b;
            this.pad = b;
            super();
        }
    }

    private static final int ITERATIONS = 20_000;
    private static final int REPS = 40;

    private static long castToV2(Object o) {
        long h = 0;
        for (int i = 0; i < ITERATIONS; i++) {
            try {
                V2 z = (V2) o;              // unrelated value class -> CCE unless null
                h += (z == null) ? 1 : 1000;
            } catch (ClassCastException e) {
                h += 2;
            }
        }
        // If the map was corrupted, `o` is no longer recognized as a V1.
        return h + (o instanceof V1 v ? v.a : 7);
    }

    private static long castToV3(Object o) {
        long h = 0;
        for (int i = 0; i < ITERATIONS; i++) {
            try {
                V3 z = (V3) o;              // unrelated value class -> CCE unless null
                h += (z == null) ? 1 : 1000;
            } catch (ClassCastException e) {
                h += 2;
            }
        }
        return h + (o instanceof V1 v ? v.a : 7);
    }

    public static void main(String[] args) {
        for (int r = 0; r < REPS; r++) {
            // Make the profile see o == null at the checkcast in some rounds
            // and o == V1 in others, so both paths are compiled together.
            boolean nul = (r % 4) == 0;
            Object o = nul ? null : new V1(42);

            long expected = nul ? (long) ITERATIONS + 7
                                : 2L * ITERATIONS + 42;

            long h1 = castToV2(o);
            if (h1 != expected) {
                throw new RuntimeException("V2 rep " + r + ": got " + h1
                        + ", expected " + expected);
            }

            long h3 = castToV3(o);
            if (h3 != expected) {
                throw new RuntimeException("V3 rep " + r + ": got " + h3
                        + ", expected " + expected);
            }
        }
        System.out.println("OK");
    }
}
