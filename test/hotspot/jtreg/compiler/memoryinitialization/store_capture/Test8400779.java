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
 * @bug 8400779
 * @summary C2 store capturing must not capture a store when a load whose
 *          control was moved above the allocation reads the initialized memory.
 * @requires vm.compiler2.enabled
 * @run main/othervm -Xbatch
 *      compiler.memoryinitialization.store_capture.TestStoreCaptureWithMovedLoadControl
 * @run main/othervm -Xbatch -XX:-TieredCompilation
 *      compiler.memoryinitialization.store_capture.TestStoreCaptureWithMovedLoadControl
 */
package compiler.memoryinitialization.store_capture;

public class Test8400779 {
    
    static Object sink;

    static int noLoop(int x, int v, boolean c) {
        int r = 0;
        if (c) {
            int[] a = new int[4];
            if (c) {
                r = a[v & 3];   // must read 0
            }
            a[1] = x;
            sink = a;
        }
        return r;
    }

    static int loop(int n, int x, int[] idx) {
        int r = 0;
        for (int j = 0; j < n; j++) {
            int[] a = new int[4];
            r = r * 31 + a[idx[j] & 3];   // must read 0
            a[1] = x + j;
            sink = a;
        }
        return r;
    }

    public static void main(String[] args) {
        int[] idx = new int[8];
        for (int i = 0; i < idx.length; i++) {
            idx[i] = i * 3 + 1;
        }
        for (int it = 0; it < 100_000; it++) {
            int r1 = noLoop(1000 + (it & 7), 1, true);
            int r2 = loop(5 + (it & 3), 1000 + (it & 7), idx);
            if (r1 != 0 || r2 != 0) {
                throw new RuntimeException("WRONG result at iteration " + it
                        + ": noLoop=" + r1 + ", loop=" + r2 + ", expected 0 and 0");
            }
        }
    }
}
