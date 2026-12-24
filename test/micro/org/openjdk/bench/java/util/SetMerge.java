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
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.TimeUnit;
import java.util.stream.Collectors;

import org.openjdk.jmh.annotations.Benchmark;
import org.openjdk.jmh.annotations.BenchmarkMode;
import org.openjdk.jmh.annotations.Fork;
import org.openjdk.jmh.annotations.Measurement;
import org.openjdk.jmh.annotations.Mode;
import org.openjdk.jmh.annotations.OutputTimeUnit;
import org.openjdk.jmh.annotations.Param;
import org.openjdk.jmh.annotations.Scope;
import org.openjdk.jmh.annotations.Setup;
import org.openjdk.jmh.annotations.State;
import org.openjdk.jmh.annotations.Warmup;

/** Bulk copies, merges, and the use of HashSet.addAll in parallel reduction. */
@BenchmarkMode(Mode.AverageTime)
@OutputTimeUnit(TimeUnit.NANOSECONDS)
@Warmup(iterations = 3, time = 1)
@Measurement(iterations = 5, time = 1)
@Fork(3)
public class SetMerge {
    @State(Scope.Thread)
    public static class Inputs {
        @Param({"8", "256", "4096"})
        public int size;

        @Param({"INTEGER", "STRING", "BIG_INTEGER"})
        public String keys;

        HashSet<Object> source;
        LinkedHashSet<Object> linkedSource;
        List<Object> disjoint;
        List<Object> overlap;

        private Object key(int n) {
            return switch (keys) {
                case "INTEGER" -> Integer.valueOf(n + 256);
                case "STRING" -> "word-" + n;
                case "BIG_INTEGER" -> BigInteger.ONE.shiftLeft(1023).add(BigInteger.valueOf(n));
                default -> throw new IllegalArgumentException(keys);
            };
        }

        @Setup
        public void setup() {
            source = new HashSet<>();
            linkedSource = new LinkedHashSet<>();
            disjoint = new ArrayList<>(size);
            overlap = new ArrayList<>(size);
            for (int i = 0; i < size; i++) {
                Object element = key(i);
                source.add(element);
                linkedSource.add(element);
                disjoint.add(key(size + i));
                overlap.add(key(i));
            }
            // Cache String hashes on both sides before measurement.
            disjoint.forEach(Object::hashCode);
            overlap.forEach(Object::hashCode);
        }
    }

    @Benchmark
    public Set<Object> copy(Inputs in) {
        return new HashSet<>(in.source);
    }

    @Benchmark
    public Set<Object> copyLinkedSource(Inputs in) {
        return new HashSet<>(in.linkedSource);
    }

    @Benchmark
    public Set<Object> addAllEmpty(Inputs in) {
        var target = new HashSet<>();
        target.addAll(in.source);
        return target;
    }

    @Benchmark
    public Set<Object> addAllDisjoint(Inputs in) {
        var target = HashSet.newHashSet(2 * in.size);
        target.addAll(in.disjoint);
        target.addAll(in.source);
        return target;
    }

    @Benchmark
    public Set<Object> addAllFullOverlap(Inputs in) {
        var target = HashSet.newHashSet(in.size);
        target.addAll(in.overlap);
        target.addAll(in.source);
        return target;
    }

    @Benchmark
    public Set<Object> sequential(Inputs in) {
        return in.disjoint.stream().collect(Collectors.toSet());
    }

    @Benchmark
    public Set<Object> parallel(Inputs in) {
        return in.disjoint.parallelStream().collect(Collectors.toSet());
    }
}
