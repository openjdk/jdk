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

package org.openjdk.bench.vm.compiler;

import org.openjdk.jmh.annotations.*;

import java.util.Random;
import java.util.concurrent.TimeUnit;

@BenchmarkMode(Mode.AverageTime)
@OutputTimeUnit(TimeUnit.NANOSECONDS)
@Warmup(iterations = 5, time = 1)
@Measurement(iterations = 5, time = 1)
@Fork(value = 3)
@State(Scope.Thread)
public class UnsignedMultiplyLong {
    private static final int SIZE = 1024;

    private int[] intsA = new int[SIZE];
    private int[] intsB = new int[SIZE];
    private int seedIntA;
    private int seedIntB;
    private long seedLongA;
    private long seedLongB;

    @Setup
    public void setup() {
        Random random = new Random(42);
        for (int i = 0; i < SIZE; i++) {
            intsA[i] = random.nextInt();
            intsB[i] = random.nextInt();
        }
        seedIntA = random.nextInt() | 0x80000001;
        seedIntB = random.nextInt() | 0x80000001;
        seedLongA = random.nextLong() | 0x80000001L;
        seedLongB = random.nextLong() | 0x80000001L;
    }

    // Register-to-register dependent chain: exercises umaddl directly
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long umaddlRegDependent() {
        long acc = seedLongA;
        int x = seedIntA;
        int y = seedIntB;
        for (int i = 0; i < SIZE; i++) {
            y ^= y << 13;
            acc = Integer.toUnsignedLong(x) * Integer.toUnsignedLong(y) + acc;
            x = (int) acc ^ y;
        }
        return acc;
    }

    // Long low-32-bit masked dependent chain: exercises umaddl via iRegUL32
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long umaddlLongMaskDependent() {
        long acc = seedLongA;
        long x = seedLongB;
        for (int i = 0; i < SIZE; i++) {
            x ^= x << 13;
            acc = (acc & 0xffffffffL) * (x & 0xffffffffL) + (acc >>> 32);
        }
        return acc;
    }

    // Multiply-subtract chain: exercises umsubl
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long umsublRegDependent() {
        long acc = seedLongA;
        int x = seedIntA;
        int y = seedIntB;
        for (int i = 0; i < SIZE; i++) {
            y ^= y << 13;
            acc = acc - Integer.toUnsignedLong(x) * Integer.toUnsignedLong(y);
            x = (int) acc ^ y;
        }
        return acc;
    }

    // Negated unsigned widening multiply: exercises umnegl
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long umneglRegIndependent() {
        long acc = 0L;
        int x = seedIntA;
        int y = seedIntB;
        for (int i = 0; i < SIZE; i++) {
            x ^= x << 13;
            y ^= y << 13;
            acc ^= -(Integer.toUnsignedLong(x) * Integer.toUnsignedLong(y));
        }
        return acc;
    }

    // Squaring a single unsigned 32-bit limb: exercises umull via cloning
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long umullSquareDependent() {
        long acc = seedLongA;
        long x = seedLongB;
        for (int i = 0; i < SIZE; i++) {
            x ^= x << 13;
            long u = acc & 0xffffffffL;
            acc = (u * u) ^ x;
        }
        return acc;
    }

    // Array dot product: compares loadUI2L+madd against loadI+umaddl
    @Benchmark
    @OperationsPerInvocation(SIZE)
    public long dotProduct() {
        long sum = 0L;
        for (int i = 0; i < SIZE; i++) {
            sum += Integer.toUnsignedLong(intsA[i]) * Integer.toUnsignedLong(intsB[i]);
        }
        return sum;
    }
}
