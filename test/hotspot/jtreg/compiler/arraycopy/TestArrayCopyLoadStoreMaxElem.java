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
 * @summary limit ArrayCopyLoadStoreMaxElem to avoid live node limit
 * @requires vm.compiler2.enabled
 * @run main/othervm -Xcomp -XX:-TieredCompilation
 *      -XX:CompileOnly=*TestArrayCopyLoadStoreMaxElem1::*
 *      -XX:ArrayCopyLoadStoreMaxElem=100
 *      compiler.arraycopy.TestArrayCopyLoadStoreMaxElem1
 */
package compiler.arraycopy;

import java.nio.charset.StandardCharsets;

public class TestArrayCopyLoadStoreMaxElem1 {
    private static final int N = 100;
    private static final int[] src = new int[N];
    private static final int[] dst = new int[N];

    public static void main(String[] args) throws Exception {
        System.arraycopy(src, 0, src, 0, 0);   // load intrinsic

        // Part 1: legal maximum value still works
        for (int i = 0; i < N; i++) src[i] = i + 1;
        System.arraycopy(src, 0, dst, 0, N);
        for (int i = 0; i < N; i++)
            if (dst[i] != i + 1)
                throw new RuntimeException("bad element " + i + ": " + dst[i]);

        // Part 2: huge value must be rejected at startup
        checkHugeFlagRejected();
    }

    private static void checkHugeFlagRejected() throws Exception {
        String java = System.getProperty("java.home") + "/bin/java";
        ProcessBuilder pb = new ProcessBuilder(
            java, "-XX:ArrayCopyLoadStoreMaxElem=12000", "-version");
        pb.redirectErrorStream(true);
        Process p = pb.start();
        String out = new String(p.getInputStream().readAllBytes(),
                                StandardCharsets.UTF_8);
        int exit = p.waitFor();
        if (exit == 0 || !out.contains("outside the allowed range"))
            throw new RuntimeException("huge value was not rejected:\n" + out);
    }
}

