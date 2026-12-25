/*
 * Copyright (c) 2026, Alibaba Group Holdingltd. All rights reserved.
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

package org.openjdk.bench.java.util;

import org.openjdk.jmh.annotations.Benchmark;
import org.openjdk.jmh.annotations.BenchmarkMode;
import org.openjdk.jmh.annotations.Fork;
import org.openjdk.jmh.annotations.Level;
import org.openjdk.jmh.annotations.Measurement;
import org.openjdk.jmh.annotations.Mode;
import org.openjdk.jmh.annotations.OperationsPerInvocation;
import org.openjdk.jmh.annotations.OutputTimeUnit;
import org.openjdk.jmh.annotations.Param;
import org.openjdk.jmh.annotations.Scope;
import org.openjdk.jmh.annotations.Setup;
import org.openjdk.jmh.annotations.State;
import org.openjdk.jmh.annotations.Warmup;

import java.util.HashMap;
import java.util.SplittableRandom;
import java.util.concurrent.TimeUnit;
import java.util.function.Function;

/**
 * Microbenchmark for {@link HashMap#computeIfAbsent}.
 */
@BenchmarkMode(Mode.Throughput)
@OutputTimeUnit(TimeUnit.SECONDS)
@Warmup(iterations = 5, time = 1, timeUnit = TimeUnit.SECONDS)
@Measurement(iterations = 10, time = 1, timeUnit = TimeUnit.SECONDS)
@Fork(5)
public class HashMapComputeIfAbsent {

    static final int SIZE = 4096;

    static final Function<Key, Integer> MAPPING = k -> -1;

    static final class Key {
        final int id;

        Key(int id) {
            this.id = id;
        }

        @Override
        public int hashCode() {
            return id * 0x9E3779B9;
        }

        @Override
        public boolean equals(Object o) {
            return o instanceof Key k && k.id == id;
        }
    }

    @State(Scope.Thread)
    public static class HitState {
        HashMap<Key, Integer> map;
        Key[] queries;

        @Setup(Level.Trial)
        public void setup() {
            map = new HashMap<>(SIZE * 2);
            queries = new Key[SIZE];
            for (int i = 0; i < SIZE; i++) {
                map.put(new Key(i), i);
                queries[i] = new Key(i);
            }
            shuffle(queries);
        }
    }

    @State(Scope.Thread)
    public static class MixState {
        @Param({"0", "20", "40", "60", "80"})
        int hitPct;

        HashMap<Key, Integer> map;
        Key[] queries;

        @Setup(Level.Trial)
        public void setup() {
            int unique = Math.max(1, SIZE * (100 - hitPct) / 100);
            map = new HashMap<>(SIZE * 2);
            queries = new Key[SIZE];
            for (int i = 0; i < SIZE; i++) {
                queries[i] = new Key(i % unique);
            }
            shuffle(queries);
        }

        @Setup(Level.Invocation)
        public void clear() {
            map.clear();
        }
    }

    private static void shuffle(Key[] a) {
        SplittableRandom rnd = new SplittableRandom(42);
        for (int i = a.length - 1; i > 0; i--) {
            int j = rnd.nextInt(i + 1);
            Key tmp = a[i];
            a[i] = a[j];
            a[j] = tmp;
        }
    }

    @Benchmark
    @OperationsPerInvocation(SIZE)
    public int hit(HitState s) {
        HashMap<Key, Integer> map = s.map;
        Key[] queries = s.queries;
        int sum = 0;
        for (int i = 0; i < SIZE; i++) {
            sum += map.computeIfAbsent(queries[i], MAPPING);
        }
        return sum;
    }

    @Benchmark
    @OperationsPerInvocation(SIZE)
    public int mix(MixState s) {
        HashMap<Key, Integer> map = s.map;
        Key[] queries = s.queries;
        int sum = 0;
        for (int i = 0; i < SIZE; i++) {
            sum += map.computeIfAbsent(queries[i], MAPPING);
        }
        return sum;
    }
}
