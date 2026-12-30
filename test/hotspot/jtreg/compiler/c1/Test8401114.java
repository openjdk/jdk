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
 * @bug 8401114
 * @summary C1: missing NPE before array allocation in an inlined method
 * @run main/othervm -Xint Test8401114
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=1 Test8401114
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=2 Test8401114
 * @run main/othervm -Xbatch -XX:TieredStopAtLevel=3 Test8401114
 * @run main/othervm -Xbatch -XX:-TieredCompilation Test8401114
 */
public final class Test8401114 {
    int value = 7;

    int work() {
        int[] a = new int[-1];
        return this.value + a.length;
    }

    static String run(Test8401114 w) {
        try {
            w.work();
            return "No exception";
        } catch (NullPointerException | NegativeArraySizeException e) {
            return e.getClass().getSimpleName();
        }
    }

    public static void main(String[] args) {
        for (int i = 0; i < 20_000; i++) {
            String r = run(null);
            if (!r.equals("NullPointerException")) {
                throw new RuntimeException("Wrong exception: " + r);
            }
        }
        String r = run(null);
        if (!r.equals("NullPointerException")) {
            throw new RuntimeException("Wrong exception: " + r);
        }
    }
}
