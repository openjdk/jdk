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
 * @bug 8401116
 * @summary C2: update_addp_chain_base() must propagate AddP base updates through Phi nodes
 * @requires vm.debug == true & os.arch == "x86" & vm.cpu.features ~= ".*avx512.*"
 * @run main/othervm -Xbatch -XX:StressLongCountedLoop=1 -XX:+StressDuplicateBackedge compiler.loopopts.Test8401116
 */
import java.util.Arrays;

public class Test8401116 {
    static boolean[] a0 = new boolean[73];
    static boolean[] a1 = new boolean[73];
    static int[] a2 = new int[20];
    static int s0;

    static long mix(long h, boolean[] a) {
        for (boolean x : a) h = h * 31 + (x ? 1 : 2);
        return h;
    }
    static long mix(long h, int[] a) {
        for (int x : a) h = h * 31 + x;
        return h;
    }
    static { for (int i = 0; i < 73; i++) a0[i] = (i & 1) == 0; }

    static int STICKY, DEOPTS, CNT0;
    static final long[] SEEN = new long[8];
    static final boolean[] HAVE = new boolean[8];
    static void check(int id, long h) {
        if (!HAVE[id]) { HAVE[id] = true; SEEN[id] = h; }
    }

    static void test0() {
        System.arraycopy(a0, 0, a1, 0, 73);
        for (int k = 0; k < 20; k++) {
            int pk = (k % 73);
            a1[pk] ^= true;
            int v = Arrays.mismatch(a0, a1);
            int w = Arrays.compare(a0, a1);
            a1[pk] ^= true;
            if (++CNT0 >= 30000 && (CNT0 & (CNT0 - 1)) == 0) DEOPTS++;
            a2[k] = v * 31 + w;
        }
        long hh = 0;
        hh = mix(hh, a0);
        hh = mix(hh, a1);
        hh = mix(hh, a2);
        check(0, hh);
        s0 |= STICKY;
    }
    static void test1() { check(1, 0); check(2, 0); check(3, 0); }

    public static void main(String[] args) {
        for (int r = 0; r < 2000; r++) { test0(); test1(); }
        if (a2[5] != 154) {
            throw new RuntimeException("Wrong result: " + a2[5] + ", expected 154");
        }
    }
}
