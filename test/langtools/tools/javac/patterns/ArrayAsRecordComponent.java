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
 * @bug 8399839
 * @summary Ensure prefix unification in switches correctly handles array types.
 * @compile ArrayAsRecordComponent.java
 * @run main ArrayAsRecordComponent
 */

import java.util.Objects;

public class ArrayAsRecordComponent {
    record Pair(Object first, Object second) {}

    static int test1(Object o) {
        return switch (o) {
            case Pair(String[] a, Integer b) -> 1;
            case Pair(Integer[] a, String b) -> a[0].intValue();
            default -> -1;
        };
    }

    static String test2(Object o) {
        return switch (o) {
            case Pair(String[] a, Integer b) -> "1";
            case Pair(Integer[] a, String b) -> "2";
            default -> "-1";
        };
    }

    public static void main(String[] args) {
        assertEquals( 1,   test1(new Pair(new String[0], 0)));
        assertEquals( 2,   test1(new Pair(new Integer[]{2}, "")));
        assertEquals( -1,  test1(new Pair(new String[0], "")));
        assertEquals( -1,  test1(new Pair(new Integer[]{2}, 0)));
        assertEquals("1",  test2(new Pair(new String[0], 0)));
        assertEquals("2",  test2(new Pair(new Integer[0], "")));
        assertEquals("-1", test2(new Pair(new String[0], "")));
        assertEquals("-1", test2(new Pair(new Integer[]{2}, 0)));
    }

    private static void assertEquals(Object expected, Object actual) {
        if (!Objects.equals(expected, actual)) {
            throw new AssertionError("Expected: " + expected +
                                     ", but got: " + actual);
        }
    }
}
