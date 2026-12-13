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
 * @bug 8398333
 * @summary C2 must not exceed the live node limit when expanding arraycopy
 *          into loads/stores
 * @requires vm.compiler2.enabled
 *
 * testSmall() stays below the node budget and must still be expanded into
 * loads/stores, while testLarge() exceeds it and must fall back to the
 * macro node. The two ArrayCopyLoadStoreMaxElem values cover the reported
 * failure (12000) and the original bug report (100000).
 *
 * @run main/othervm -Xcomp -XX:-TieredCompilation
 *                   -XX:CompileOnly=*TestArrayCopyLoadStoreMaxElem::*
 *                   -XX:ArrayCopyLoadStoreMaxElem=12000
 *                   compiler.arraycopy.TestArrayCopyLoadStoreMaxElem
 * @run main/othervm -Xcomp -XX:-TieredCompilation
 *                   -XX:CompileOnly=*TestArrayCopyLoadStoreMaxElem::*
 *                   -XX:ArrayCopyLoadStoreMaxElem=100000
 *                   compiler.arraycopy.TestArrayCopyLoadStoreMaxElem
 */

package compiler.arraycopy;

public class TestArrayCopyLoadStoreMaxElem {
    private static final int SMALL_LENGTH = 6000;
    private static final int LARGE_LENGTH = 12000;

    private static int[] src = new int[100000];
    private static int[] dst = new int[100000];
    private static int position = 0;

    public static void main(String[] args) {
        // Load the arraycopy intrinsic before the methods under test are compiled.
        System.arraycopy(src, 0, src, 0, 0);

        for (int i = 0; i < LARGE_LENGTH; i++) {
            src[i] = i + 1;
            dst[position + i] = -1;
        }

        testSmall();
        verify(SMALL_LENGTH);

        testLarge();
        verify(LARGE_LENGTH);
    }

    private static void verify(int length) {
        for (int i = 0; i < length; i++) {
            int expected = i + 1;
            int actual = dst[position + i];
            if (actual != expected) {
                throw new RuntimeException("Wrong value at index " + i +
                                           ": expected " + expected +
                                           ", got " + actual);
            }
        }
    }

    // The constant length makes ArrayCopyNode::Ideal() expand the copy into
    // individual loads/stores. This one stays within the live node budget.
    private static void testSmall() {
        System.arraycopy(src, 0, dst, position, SMALL_LENGTH);
    }

    // This used to exhaust C2's live node budget and hit
    // assert(C->live_nodes() <= C->max_node_limit()).
    private static void testLarge() {
        System.arraycopy(src, 0, dst, position, LARGE_LENGTH);
    }
}
