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
 * @test id=default
 * @bug 8399496
 * @key randomness
 * @summary Vector rotate degeneration reuses an IGVN-killed node
 * @library /test/lib
 * @run main/othervm -XX:-TieredCompilation -Xbatch ${test.main.class}
 */

/*
 * @test id=avx2
 * @bug 8399496
 * @key randomness
 * @requires os.arch == "amd64" | os.arch == "x86_64"
 * @requires vm.cpu.features ~= ".*avx2.*"
 * @library /test/lib
 * @run main/othervm -XX:-TieredCompilation -Xbatch -XX:UseAVX=2 ${test.main.class}
 */

package compiler.vectorization;

import java.util.Random;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;

public class TestDegenerateVectorRotateMaskedCount {
    private static final int LENGTH = 1024;
    private static final int ITERATIONS = 20_000;
    private static final Random RANDOM = Utils.getRandomInstance();

    private static final int[] ia = new int[LENGTH];
    private static final int[] ib = new int[LENGTH];
    private static final int[] ir = new int[LENGTH];

    static void rotateLeftInt() {
        for (int i = 0; i < LENGTH; i++) {
            ir[i] = Integer.rotateLeft(ia[i], ib[i] & 7);
        }
    }

    static void rotateRightInt() {
        for (int i = 0; i < LENGTH; i++) {
            ir[i] = Integer.rotateRight(ia[i], ib[i] & 7);
        }
    }

    public static void main(String[] args) {
        for (int i = 0; i < LENGTH; i++) {
            ia[i] = RANDOM.nextInt();
            ib[i] = RANDOM.nextInt();
        }

        for (int k = 0; k < ITERATIONS; k++) {
            rotateLeftInt();
        }
        for (int i = 0; i < LENGTH; i++) {
            Asserts.assertEquals(Integer.rotateLeft(ia[i], ib[i] & 7), ir[i]);
        }

        for (int k = 0; k < ITERATIONS; k++) {
            rotateRightInt();
        }
        for (int i = 0; i < LENGTH; i++) {
            Asserts.assertEquals(Integer.rotateRight(ia[i], ib[i] & 7), ir[i]);
        }
    }
}
