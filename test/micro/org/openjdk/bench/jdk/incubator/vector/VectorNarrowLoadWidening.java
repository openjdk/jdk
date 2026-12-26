/*
 * Copyright 2026 Arm Limited and/or its affiliates.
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

package org.openjdk.bench.jdk.incubator.vector;

import java.util.Random;
import java.util.concurrent.TimeUnit;

import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorShape;
import org.openjdk.jmh.annotations.*;

import static jdk.incubator.vector.VectorOperators.B2I;
import static jdk.incubator.vector.VectorOperators.B2S;
import static jdk.incubator.vector.VectorOperators.I2L;
import static jdk.incubator.vector.VectorOperators.S2I;
import static jdk.incubator.vector.VectorOperators.S2L;
import static jdk.incubator.vector.VectorOperators.ZERO_EXTEND_B2I;
import static jdk.incubator.vector.VectorOperators.ZERO_EXTEND_B2S;
import static jdk.incubator.vector.VectorOperators.ZERO_EXTEND_I2L;
import static jdk.incubator.vector.VectorOperators.ZERO_EXTEND_S2I;
import static jdk.incubator.vector.VectorOperators.ZERO_EXTEND_S2L;

@BenchmarkMode(Mode.Throughput)
@OutputTimeUnit(TimeUnit.MILLISECONDS)
@State(Scope.Benchmark)
@Warmup(iterations = 3, time = 1)
@Measurement(iterations = 5, time = 1)
@Fork(value = 1, jvmArgs = {"--add-modules=jdk.incubator.vector"})
public class VectorNarrowLoadWidening {
    @Param({"2048"})
    private int SIZE;

    // The maximum vector size supported by the current platform.
    // Supported sizes are 128, 256 or 512 bits.
    private static final int MAX_BITS = VectorShape.S_Max_BIT.vectorBitSize();
    // The smallest source shape is 64 bits, so 4x widening needs at least 256 bits.
    private static final VectorShape QUARTER_SHAPE = VectorShape.forBitSize(Math.max(64, MAX_BITS / 4));
    private static final VectorShape QUADRUPLE_SHAPE = VectorShape.forBitSize(QUARTER_SHAPE.vectorBitSize() * 4);
    private static final VectorShape HALF_SHAPE = VectorShape.forBitSize(MAX_BITS / 2);

    private byte[] bin;
    private short[] sin;
    private int[] iin;
    private short[] sout;
    private int[] iout;
    private long[] lout;

    @Setup
    public void setup() {
        bin = new byte[SIZE];
        sin = new short[SIZE];
        iin = new int[SIZE];
        sout = new short[SIZE];
        iout = new int[SIZE];
        lout = new long[SIZE];

        Random random = new Random(1024);
        for (int i = 0; i < SIZE; i++) {
            bin[i] = (byte) random.nextInt();
            sin[i] = (short) random.nextInt();
            iin[i] = random.nextInt();
        }
    }

    @Benchmark
    public void unsignedByteToShort() {
        var B_HALF = ByteVector.SPECIES_MAX.withShape(HALF_SHAPE);
        var S_MAX = ShortVector.SPECIES_MAX;
        for (int i = 0; i < S_MAX.loopBound(SIZE); i += S_MAX.length()) {
            ShortVector sv = (ShortVector) ByteVector.fromArray(B_HALF, bin, i)
                    .convertShape(ZERO_EXTEND_B2S, S_MAX, 0);
            sv.intoArray(sout, i);
        }
    }

    @Benchmark
    public void unsignedByteToInt() {
        var B_QUARTER = ByteVector.SPECIES_MAX.withShape(QUARTER_SHAPE);
        var I_QUADRUPLE = IntVector.SPECIES_MAX.withShape(QUADRUPLE_SHAPE);
        for (int i = 0; i < I_QUADRUPLE.loopBound(SIZE); i += I_QUADRUPLE.length()) {
            IntVector iv = (IntVector) ByteVector.fromArray(B_QUARTER, bin, i)
                    .convertShape(ZERO_EXTEND_B2I, I_QUADRUPLE, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void unsignedShortToInt() {
        var S_HALF = ShortVector.SPECIES_MAX.withShape(HALF_SHAPE);
        var I_MAX = IntVector.SPECIES_MAX;
        for (int i = 0; i < I_MAX.loopBound(SIZE); i += I_MAX.length()) {
            IntVector iv = (IntVector) ShortVector.fromArray(S_HALF, sin, i)
                    .convertShape(ZERO_EXTEND_S2I, I_MAX, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void unsignedShortToLong() {
        var S_QUARTER = ShortVector.SPECIES_MAX.withShape(QUARTER_SHAPE);
        var L_QUADRUPLE = LongVector.SPECIES_MAX.withShape(QUADRUPLE_SHAPE);
        for (int i = 0; i < L_QUADRUPLE.loopBound(SIZE); i += L_QUADRUPLE.length()) {
            LongVector lv = (LongVector) ShortVector.fromArray(S_QUARTER, sin, i)
                    .convertShape(ZERO_EXTEND_S2L, L_QUADRUPLE, 0);
            lv.intoArray(lout, i);
        }
    }

    @Benchmark
    public void unsignedIntToLong() {
        var I_HALF = IntVector.SPECIES_MAX.withShape(HALF_SHAPE);
        var L_MAX = LongVector.SPECIES_MAX;
        for (int i = 0; i < L_MAX.loopBound(SIZE); i += L_MAX.length()) {
            LongVector lv = (LongVector) IntVector.fromArray(I_HALF, iin, i)
                    .convertShape(ZERO_EXTEND_I2L, L_MAX, 0);
            lv.intoArray(lout, i);
        }
    }

    @Benchmark
    public void signedByteResizeShort() {
        var B_MAX = ByteVector.SPECIES_MAX;
        for (int i = 0; i < B_MAX.loopBound(SIZE); i += B_MAX.length()) {
            ShortVector sv = (ShortVector) ByteVector.fromArray(B_MAX, bin, i)
                    .convert(B2S, 0);
            sv.intoArray(sout, i);
        }
    }

    @Benchmark
    public void unsignedByteResizeShort() {
        var B_MAX = ByteVector.SPECIES_MAX;
        for (int i = 0; i < B_MAX.loopBound(SIZE); i += B_MAX.length()) {
            ShortVector sv = (ShortVector) ByteVector.fromArray(B_MAX, bin, i)
                    .convert(ZERO_EXTEND_B2S, 0);
            sv.intoArray(sout, i);
        }
    }

    @Benchmark
    public void signedByteResizeInt() {
        var B_MAX = ByteVector.SPECIES_MAX;
        for (int i = 0; i < B_MAX.loopBound(SIZE); i += B_MAX.length()) {
            IntVector iv = (IntVector) ByteVector.fromArray(B_MAX, bin, i)
                    .convert(B2I, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void unsignedByteResizeInt() {
        var B_MAX = ByteVector.SPECIES_MAX;
        for (int i = 0; i < B_MAX.loopBound(SIZE); i += B_MAX.length()) {
            IntVector iv = (IntVector) ByteVector.fromArray(B_MAX, bin, i)
                    .convert(ZERO_EXTEND_B2I, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void signedShortResizeInt() {
        var S_MAX = ShortVector.SPECIES_MAX;
        for (int i = 0; i < S_MAX.loopBound(SIZE); i += S_MAX.length()) {
            IntVector iv = (IntVector) ShortVector.fromArray(S_MAX, sin, i)
                    .convert(S2I, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void unsignedShortResizeInt() {
        var S_MAX = ShortVector.SPECIES_MAX;
        for (int i = 0; i < S_MAX.loopBound(SIZE); i += S_MAX.length()) {
            IntVector iv = (IntVector) ShortVector.fromArray(S_MAX, sin, i)
                    .convert(ZERO_EXTEND_S2I, 0);
            iv.intoArray(iout, i);
        }
    }

    @Benchmark
    public void signedShortResizeLong() {
        var S_MAX = ShortVector.SPECIES_MAX;
        for (int i = 0; i < S_MAX.loopBound(SIZE); i += S_MAX.length()) {
            LongVector lv = (LongVector) ShortVector.fromArray(S_MAX, sin, i)
                    .convert(S2L, 0);
            lv.intoArray(lout, i);
        }
    }

    @Benchmark
    public void unsignedShortResizeLong() {
        var S_MAX = ShortVector.SPECIES_MAX;
        for (int i = 0; i < S_MAX.loopBound(SIZE); i += S_MAX.length()) {
            LongVector lv = (LongVector) ShortVector.fromArray(S_MAX, sin, i)
                    .convert(ZERO_EXTEND_S2L, 0);
            lv.intoArray(lout, i);
        }
    }

    @Benchmark
    public void signedIntResizeLong() {
        var I_MAX = IntVector.SPECIES_MAX;
        for (int i = 0; i < I_MAX.loopBound(SIZE); i += I_MAX.length()) {
            LongVector lv = (LongVector) IntVector.fromArray(I_MAX, iin, i)
                    .convert(I2L, 0);
            lv.intoArray(lout, i);
        }
    }

    @Benchmark
    public void unsignedIntResizeLong() {
        var I_MAX = IntVector.SPECIES_MAX;
        for (int i = 0; i < I_MAX.loopBound(SIZE); i += I_MAX.length()) {
            LongVector lv = (LongVector) IntVector.fromArray(I_MAX, iin, i)
                    .convert(ZERO_EXTEND_I2L, 0);
            lv.intoArray(lout, i);
        }
    }
}
