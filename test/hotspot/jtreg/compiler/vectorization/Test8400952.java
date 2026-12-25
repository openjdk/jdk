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
 * @bug 8400952
 * @summary VectorMaskGen's length must be in [0, num_elem].
 * @modules jdk.incubator.vector
 * @requires os.arch == "aarch64" & vm.cpu.features ~= ".*sve.*"
 * @requires vm.compiler2.enabled
 * @run main/othervm -Xbatch -XX:-TieredCompilation
 *      compiler.vectorization.Test8400952
 */
package compiler.vectorization;

import jdk.incubator.vector.*;

public class Test8400952 {
    static final VectorSpecies<Byte> S = ByteVector.SPECIES_128;

    static long test(int i) {
        i &= 63;
        return S.indexInRange(i + 6, i + 4).toLong();
    }

    public static void main(String[] args) {
        for (int i = 0; i < 100_000; i++) {
            long p = S.indexInRange(i, i + 3).toLong(); 
            long q = test(i);
            if (p != 7 || q != 0) {
                throw new RuntimeException("WRONG: " + p + " and " + q + ", expected 7 and 0");
            }
        }
    }
}
