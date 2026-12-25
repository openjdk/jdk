/*
 * Copyright (c) 2026, Institute of Software, Chinese Academy of Sciences.
 * All rights reserved.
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
 * @bug 8400864
 * @summary Verify C2 stack-to-stack scalable vector spill copy does not corrupt
 *          data when source and destination stack slots partially overlap.
 *          RVV vector spill slots are 16-byte aligned, so partial overlap is
 *          only possible when VLEN >= 256 bits.
 * @requires vm.compiler2.enabled
 * @requires os.arch == "riscv64" & vm.cpu.features ~= ".*rvv.*"
 * @modules jdk.incubator.vector
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileThreshold=1000
 *      -XX:-UseOnStackReplacement -XX:-ResizeTLAB -XX:TLABSize=32k
 *      -XX:CompileCommand=dontinline,compiler.vectorapi.TestVectorSpillStackCopyOverlap::kernel*
 *      compiler.vectorapi.TestVectorSpillStackCopyOverlap
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileThreshold=1000
 *      -XX:-UseOnStackReplacement -XX:-ResizeTLAB -XX:TLABSize=32k
 *      -XX:+UnlockDiagnosticVMOptions -XX:+StressLCM -XX:+StressGCM -XX:StressSeed=2
 *      -XX:CompileCommand=dontinline,compiler.vectorapi.TestVectorSpillStackCopyOverlap::kernel*
 *      compiler.vectorapi.TestVectorSpillStackCopyOverlap
 */

package compiler.vectorapi;

import java.util.Arrays;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

public class TestVectorSpillStackCopyOverlap {
    static final VectorSpecies<Long> L = LongVector.SPECIES_PREFERRED;

    // Keep enough accumulators live across the gather to force vector spills.
    // Vary the pressure because the stack layout depends on register allocation.
    static long kernelL30(long[] data, int[] map) {
        LongVector a0  = LongVector.broadcast(L, data[0]);
        LongVector a1  = LongVector.broadcast(L, data[1]);
        LongVector a2  = LongVector.broadcast(L, data[2]);
        LongVector a3  = LongVector.broadcast(L, data[3]);
        LongVector a4  = LongVector.broadcast(L, data[4]);
        LongVector a5  = LongVector.broadcast(L, data[5]);
        LongVector a6  = LongVector.broadcast(L, data[6]);
        LongVector a7  = LongVector.broadcast(L, data[7]);
        LongVector a8  = LongVector.broadcast(L, data[8]);
        LongVector a9  = LongVector.broadcast(L, data[9]);
        LongVector a10 = LongVector.broadcast(L, data[10]);
        LongVector a11 = LongVector.broadcast(L, data[11]);
        LongVector a12 = LongVector.broadcast(L, data[12]);
        LongVector a13 = LongVector.broadcast(L, data[13]);
        LongVector a14 = LongVector.broadcast(L, data[14]);
        LongVector a15 = LongVector.broadcast(L, data[15]);
        LongVector a16 = LongVector.broadcast(L, data[16]);
        LongVector a17 = LongVector.broadcast(L, data[17]);
        LongVector a18 = LongVector.broadcast(L, data[18]);
        LongVector a19 = LongVector.broadcast(L, data[19]);
        LongVector a20 = LongVector.broadcast(L, data[20]);
        LongVector a21 = LongVector.broadcast(L, data[21]);
        LongVector a22 = LongVector.broadcast(L, data[22]);
        LongVector a23 = LongVector.broadcast(L, data[23]);
        LongVector a24 = LongVector.broadcast(L, data[24]);
        LongVector a25 = LongVector.broadcast(L, data[25]);
        LongVector a26 = LongVector.broadcast(L, data[26]);
        LongVector a27 = LongVector.broadcast(L, data[27]);
        LongVector a28 = LongVector.broadcast(L, data[28]);
        LongVector a29 = LongVector.broadcast(L, data[29]);
        for (int i = 0; i < map.length; i += L.length()) {
            LongVector x = LongVector.fromArray(L, data, 0, map, i);
            a0  = a0.add(x);  a1  = a1.add(x);  a2  = a2.add(x);  a3  = a3.add(x);
            a4  = a4.add(x);  a5  = a5.add(x);  a6  = a6.add(x);  a7  = a7.add(x);
            a8  = a8.add(x);  a9  = a9.add(x);  a10 = a10.add(x); a11 = a11.add(x);
            a12 = a12.add(x); a13 = a13.add(x); a14 = a14.add(x); a15 = a15.add(x);
            a16 = a16.add(x); a17 = a17.add(x); a18 = a18.add(x); a19 = a19.add(x);
            a20 = a20.add(x); a21 = a21.add(x); a22 = a22.add(x); a23 = a23.add(x);
            a24 = a24.add(x); a25 = a25.add(x); a26 = a26.add(x); a27 = a27.add(x);
            a28 = a28.add(x); a29 = a29.add(x);
        }
        LongVector sum = a0.add(a1).add(a2).add(a3).add(a4).add(a5)
                .add(a6).add(a7).add(a8).add(a9).add(a10).add(a11)
                .add(a12).add(a13).add(a14).add(a15).add(a16).add(a17)
                .add(a18).add(a19).add(a20).add(a21).add(a22).add(a23)
                .add(a24).add(a25).add(a26).add(a27).add(a28).add(a29);
        return sum.reduceLanes(VectorOperators.ADD);
    }

    static long kernelL31(long[] data, int[] map) {
        LongVector a0  = LongVector.broadcast(L, data[0]);
        LongVector a1  = LongVector.broadcast(L, data[1]);
        LongVector a2  = LongVector.broadcast(L, data[2]);
        LongVector a3  = LongVector.broadcast(L, data[3]);
        LongVector a4  = LongVector.broadcast(L, data[4]);
        LongVector a5  = LongVector.broadcast(L, data[5]);
        LongVector a6  = LongVector.broadcast(L, data[6]);
        LongVector a7  = LongVector.broadcast(L, data[7]);
        LongVector a8  = LongVector.broadcast(L, data[8]);
        LongVector a9  = LongVector.broadcast(L, data[9]);
        LongVector a10 = LongVector.broadcast(L, data[10]);
        LongVector a11 = LongVector.broadcast(L, data[11]);
        LongVector a12 = LongVector.broadcast(L, data[12]);
        LongVector a13 = LongVector.broadcast(L, data[13]);
        LongVector a14 = LongVector.broadcast(L, data[14]);
        LongVector a15 = LongVector.broadcast(L, data[15]);
        LongVector a16 = LongVector.broadcast(L, data[16]);
        LongVector a17 = LongVector.broadcast(L, data[17]);
        LongVector a18 = LongVector.broadcast(L, data[18]);
        LongVector a19 = LongVector.broadcast(L, data[19]);
        LongVector a20 = LongVector.broadcast(L, data[20]);
        LongVector a21 = LongVector.broadcast(L, data[21]);
        LongVector a22 = LongVector.broadcast(L, data[22]);
        LongVector a23 = LongVector.broadcast(L, data[23]);
        LongVector a24 = LongVector.broadcast(L, data[24]);
        LongVector a25 = LongVector.broadcast(L, data[25]);
        LongVector a26 = LongVector.broadcast(L, data[26]);
        LongVector a27 = LongVector.broadcast(L, data[27]);
        LongVector a28 = LongVector.broadcast(L, data[28]);
        LongVector a29 = LongVector.broadcast(L, data[29]);
        LongVector a30 = LongVector.broadcast(L, data[30]);
        for (int i = 0; i < map.length; i += L.length()) {
            LongVector x = LongVector.fromArray(L, data, 0, map, i);
            a0  = a0.add(x);  a1  = a1.add(x);  a2  = a2.add(x);  a3  = a3.add(x);
            a4  = a4.add(x);  a5  = a5.add(x);  a6  = a6.add(x);  a7  = a7.add(x);
            a8  = a8.add(x);  a9  = a9.add(x);  a10 = a10.add(x); a11 = a11.add(x);
            a12 = a12.add(x); a13 = a13.add(x); a14 = a14.add(x); a15 = a15.add(x);
            a16 = a16.add(x); a17 = a17.add(x); a18 = a18.add(x); a19 = a19.add(x);
            a20 = a20.add(x); a21 = a21.add(x); a22 = a22.add(x); a23 = a23.add(x);
            a24 = a24.add(x); a25 = a25.add(x); a26 = a26.add(x); a27 = a27.add(x);
            a28 = a28.add(x); a29 = a29.add(x); a30 = a30.add(x);
        }
        LongVector sum = a0.add(a1).add(a2).add(a3).add(a4).add(a5)
                .add(a6).add(a7).add(a8).add(a9).add(a10).add(a11)
                .add(a12).add(a13).add(a14).add(a15).add(a16).add(a17)
                .add(a18).add(a19).add(a20).add(a21).add(a22).add(a23)
                .add(a24).add(a25).add(a26).add(a27).add(a28).add(a29)
                .add(a30);
        return sum.reduceLanes(VectorOperators.ADD);
    }

    static long kernelL34(long[] data, int[] map) {
        LongVector a0  = LongVector.broadcast(L, data[0]);
        LongVector a1  = LongVector.broadcast(L, data[1]);
        LongVector a2  = LongVector.broadcast(L, data[2]);
        LongVector a3  = LongVector.broadcast(L, data[3]);
        LongVector a4  = LongVector.broadcast(L, data[4]);
        LongVector a5  = LongVector.broadcast(L, data[5]);
        LongVector a6  = LongVector.broadcast(L, data[6]);
        LongVector a7  = LongVector.broadcast(L, data[7]);
        LongVector a8  = LongVector.broadcast(L, data[8]);
        LongVector a9  = LongVector.broadcast(L, data[9]);
        LongVector a10 = LongVector.broadcast(L, data[10]);
        LongVector a11 = LongVector.broadcast(L, data[11]);
        LongVector a12 = LongVector.broadcast(L, data[12]);
        LongVector a13 = LongVector.broadcast(L, data[13]);
        LongVector a14 = LongVector.broadcast(L, data[14]);
        LongVector a15 = LongVector.broadcast(L, data[15]);
        LongVector a16 = LongVector.broadcast(L, data[16]);
        LongVector a17 = LongVector.broadcast(L, data[17]);
        LongVector a18 = LongVector.broadcast(L, data[18]);
        LongVector a19 = LongVector.broadcast(L, data[19]);
        LongVector a20 = LongVector.broadcast(L, data[20]);
        LongVector a21 = LongVector.broadcast(L, data[21]);
        LongVector a22 = LongVector.broadcast(L, data[22]);
        LongVector a23 = LongVector.broadcast(L, data[23]);
        LongVector a24 = LongVector.broadcast(L, data[24]);
        LongVector a25 = LongVector.broadcast(L, data[25]);
        LongVector a26 = LongVector.broadcast(L, data[26]);
        LongVector a27 = LongVector.broadcast(L, data[27]);
        LongVector a28 = LongVector.broadcast(L, data[28]);
        LongVector a29 = LongVector.broadcast(L, data[29]);
        LongVector a30 = LongVector.broadcast(L, data[30]);
        LongVector a31 = LongVector.broadcast(L, data[31]);
        LongVector a32 = LongVector.broadcast(L, data[32]);
        LongVector a33 = LongVector.broadcast(L, data[33]);
        for (int i = 0; i < map.length; i += L.length()) {
            LongVector x = LongVector.fromArray(L, data, 0, map, i);
            a0  = a0.add(x);  a1  = a1.add(x);  a2  = a2.add(x);  a3  = a3.add(x);
            a4  = a4.add(x);  a5  = a5.add(x);  a6  = a6.add(x);  a7  = a7.add(x);
            a8  = a8.add(x);  a9  = a9.add(x);  a10 = a10.add(x); a11 = a11.add(x);
            a12 = a12.add(x); a13 = a13.add(x); a14 = a14.add(x); a15 = a15.add(x);
            a16 = a16.add(x); a17 = a17.add(x); a18 = a18.add(x); a19 = a19.add(x);
            a20 = a20.add(x); a21 = a21.add(x); a22 = a22.add(x); a23 = a23.add(x);
            a24 = a24.add(x); a25 = a25.add(x); a26 = a26.add(x); a27 = a27.add(x);
            a28 = a28.add(x); a29 = a29.add(x); a30 = a30.add(x); a31 = a31.add(x);
            a32 = a32.add(x); a33 = a33.add(x);
        }
        LongVector sum = a0.add(a1).add(a2).add(a3).add(a4).add(a5)
                .add(a6).add(a7).add(a8).add(a9).add(a10).add(a11)
                .add(a12).add(a13).add(a14).add(a15).add(a16).add(a17)
                .add(a18).add(a19).add(a20).add(a21).add(a22).add(a23)
                .add(a24).add(a25).add(a26).add(a27).add(a28).add(a29)
                .add(a30).add(a31).add(a32).add(a33);
        return sum.reduceLanes(VectorOperators.ADD);
    }

    static long reference(int count, long[] data, int[] map) {
        long sum = 0;
        for (int index : map) {
            sum += data[index];
        }
        long expected = 0;
        for (int j = 0; j < count; j++) {
            expected += sum + data[j] * L.length();
        }
        return expected;
    }

    // Warm up the int gather as well to influence the profile of the shared
    // gather implementation before the long kernels are compiled.
    static int train(int[] data, int[] index) {
        var species = IntVector.SPECIES_PREFERRED;
        IntVector a = IntVector.zero(species);
        for (int i = 0; i < index.length; i += species.length()) {
            a = a.add(IntVector.fromArray(species, data, 0, index, i));
        }
        return a.reduceLanes(VectorOperators.ADD);
    }

    static void runKernel(int count, long[] data, int[] index, int[] small) {
        long refSmall = reference(count, data, small);
        long refFull = reference(count, data, index);
        // The warmup map contains the consecutive indices 0 .. small.length - 1.
        int expectedTrain = small.length * (small.length - 1) / 2;
        final int warm = 1200;
        for (int r = 0; r < warm + 60; r++) {
            if (r < warm && train(index, small) != expectedTrain) {
                throw new AssertionError("train mismatch");
            }
            int[] map = r < warm ? small : index;
            long expected = r < warm ? refSmall : refFull;
            long actual = switch (count) {
                case 30 -> kernelL30(data, map);
                case 31 -> kernelL31(data, map);
                case 34 -> kernelL34(data, map);
                default -> throw new IllegalArgumentException();
            };
            if (actual != expected) {
                throw new AssertionError("kernelL" + count + " mismatch at r=" + r
                        + " expected=" + expected + " actual=" + actual);
            }
        }
    }

    public static void main(String[] args) {
        long[] data = new long[4096];
        int[] index = new int[4096];
        for (int i = 0; i < index.length; i++) {
            data[i] = i;
            index[i] = i;
        }
        int[] small = Arrays.copyOf(index, Math.max(32, IntVector.SPECIES_PREFERRED.length()));
        runKernel(30, data, index, small);
        runKernel(31, data, index, small);
        runKernel(34, data, index, small);
    }
}
