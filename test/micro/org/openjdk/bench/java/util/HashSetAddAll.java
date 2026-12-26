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

import java.math.BigInteger;
import java.util.HashSet;
import java.util.Random;
import java.util.concurrent.TimeUnit;

import org.openjdk.jmh.annotations.Benchmark;
import org.openjdk.jmh.annotations.BenchmarkMode;
import org.openjdk.jmh.annotations.Fork;
import org.openjdk.jmh.annotations.Level;
import org.openjdk.jmh.annotations.Measurement;
import org.openjdk.jmh.annotations.Mode;
import org.openjdk.jmh.annotations.OutputTimeUnit;
import org.openjdk.jmh.annotations.Param;
import org.openjdk.jmh.annotations.Scope;
import org.openjdk.jmh.annotations.Setup;
import org.openjdk.jmh.annotations.State;
import org.openjdk.jmh.annotations.Warmup;

/** Benchmarks HashSet.addAll and the copy constructor that calls it. */
@BenchmarkMode(Mode.AverageTime)
@OutputTimeUnit(TimeUnit.NANOSECONDS)
@Warmup(iterations = 3, time = 1)
@Measurement(iterations = 5, time = 1)
@Fork(3)
@State(Scope.Thread)
public class HashSetAddAll {
    @Param({"0", "1", "10", "1000", "100000"})
    int size;

    @Param({"INTEGER", "STRING", "BIG_INTEGER"})
    KeyType keyType;

    public enum KeyType {
        INTEGER, STRING, BIG_INTEGER
    }

    private HashSet<Object> source;
    private HashSet<Object> existing;

    @Setup(Level.Trial)
    public void setup() {
        source = HashSet.newHashSet(size);
        existing = HashSet.newHashSet(size);

        // Use equal keys in the two collections, without reusing the source objects.
        Random rng = new Random(0);
        for (int i = 0; i < size; i++) {
            switch (keyType) {
                case INTEGER -> {
                    int value = i + 1000;
                    source.add(Integer.valueOf(value));
                    existing.add(Integer.valueOf(value));
                }
                case STRING -> {
                    String key = "key-" + i + "-" + rng.nextInt();
                    source.add(key);
                    existing.add(new String(key.toCharArray()));
                }
                case BIG_INTEGER -> {
                    BigInteger key = new BigInteger(1024, rng).setBit(1023);
                    source.add(key);
                    existing.add(new BigInteger(key.toByteArray()));
                }
            }
        }
        if (source.size() != size || existing.size() != size) {
            throw new AssertionError("Unexpected number of distinct keys");
        }
    }

    @Benchmark
    public HashSet<Object> copy() {
        return new HashSet<>(source);
    }

    @Benchmark
    public HashSet<Object> addAllEmpty() {
        HashSet<Object> dst = new HashSet<>();
        dst.addAll(source);
        return dst;
    }

    @Benchmark
    public boolean addAllExisting() {
        // All keys are already present, so the set can be reused across invocations.
        return existing.addAll(source);
    }
}
