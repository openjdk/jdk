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
 * @bug 8400955
 * @summary Stop at the outer strip-mined loop exit: this load must stay outside it.
 * @modules jdk.incubator.vector
 * @requires vm.compiler2.enabled
 * @run main/othervm -Xbatch --add-modules jdk.incubator.vector
 *      compiler.loopopts.Test8400955
 */
package compiler.loopopts;

import jdk.incubator.vector.*;

public class Test8400955 {
    static final VectorSpecies<Integer> I128 = IntVector.SPECIES_128;
    static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
    static float[] a2 = new float[128];
    static int[] a3 = new int[128], a4 = new int[128], a7 = new int[128];
    static long[] a6 = new long[128];
    static long sink;

    static void test() {
        LongVector v0 = null; VectorMask<Integer> v1 = null; IntVector v2 = null;
        for (int i = 63; i < 96; i += 4) {
            v0 = LongVector.fromArray(L256, a6, i);
            v1 = FloatVector.fromArray(FloatVector.SPECIES_128, a2, i).viewAsIntegralLanes()
                     .lanewise(VectorOperators.ROR, 11, IntVector.fromArray(I128, a7, i)
                         .compare(VectorOperators.LT, IntVector.fromArray(I128, a3, i)).or(I128.indexInRange(i - 76, 23)))
                     .compare(VectorOperators.GT, IntVector.fromArray(I128, a4, i));
            v2 = IntVector.fromArray(I128, a3, i);
        }
        for (int k = 0; k < a7.length; k++) { a7[k] = a4[k] + a3[k]; }
        sink += v0.lane(0) + v1.trueCount() + v2.lane(0);
    }

    public static void main(String[] args) {
        for (int k = 0; k < 128; k++) { a2[k] = k * 0.5f; a3[k] = k * 7; a4[k] = k * 3; a6[k] = k; }
        for (int r = 0; r < 20000; r++) { test(); }
        if (sink != 15280000L) {
            throw new RuntimeException("WRONG: " + sink + ", expected 15280000");
        }
    }
}
