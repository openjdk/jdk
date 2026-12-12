/*
 * Copyright (c) 2009, 2026, Oracle and/or its affiliates. All rights reserved.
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

// -- This file was mechanically generated: Do not edit! -- //

/*
 * @test
 * @bug 6880672 6896573 6899694 6976036 7013585 7018258 8003981 8226297 8266431 8393047
 * @library /test/lib
 * @compile/module=java.base java/util/SortingHelper.java
 * @build Sorting
 * @run main/othervm -XX:+UnlockDiagnosticVMOptions -XX:DisableIntrinsic=_arraySort,_arrayPartition Sorting -shortrun
 * @run main/othervm -XX:-TieredCompilation -XX:CompileCommand=CompileThresholdScaling,java.util.DualPivotQuicksort::sort,0.0001 Sorting -shortrun
 * @summary Exercise Arrays.sort, Arrays.parallelSort
 *
 * @author Vladimir Yaroslavskiy
 * @author Jon Bentley
 * @author Josh Bloch
 */

import java.io.PrintStream;
import java.util.Arrays;
import java.util.Random;
import java.util.SortingHelper;

import jdk.test.lib.valueclass.AsValueClass;

public class Sorting {

    private static final PrintStream out = System.out;
    private static final PrintStream err = System.err;

    // Lengths of arrays for short run
    private static final int[] SHORT_LENGTHS =
        { 0, 1, 2, 3, 14, 55, 100, 500, 1_000, 17_000 };

    // Lengths of arrays for long run (default)
    private static final int[] LONG_LENGTHS =
        { 0, 1, 2, 3, 14, 55, 100, 500, 1_000, 17_000, 70_000 };

    public static void main(String[] args) {
        boolean shortRun = args.length > 0 && args[0].equals("-shortrun");
        int[] lengths = shortRun ? SHORT_LENGTHS : LONG_LENGTHS;
        long start = System.currentTimeMillis();

        for (int length : lengths) {
            new IntegerHolder().test(length);
            new LongHolder().test(length);
            new ByteHolder().test(length);
            new CharacterHolder().test(length);
            new ShortHolder().test(length);
            new FloatHolder().test(length);
            new DoubleHolder().test(length);
            new ObjectHolder().test(length);
        }
        long end = System.currentTimeMillis();
        out.format("PASSED in %d sec.\n", (end - start) / 1_000);
    }

    private static class IntegerHolder {
        // Constant to fill the left part of array
        private static final int A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final int B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private int[] gold;
        private int[] test;
        private int m;

        private void test(int length) {
            gold = new int[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.MERGING_SORT).testStructured();
                set(SortingHelper.MIXED_INSERTION_SORT).testBase();
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.HEAP_SORT).testBase();
                set(SortingHelper.GUARD_SORT).testBase();
                set(SortingHelper.RADIX_SORT).testCore();
                set(SortingHelper.RADIX_SORT).testMemory();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.PARALLEL_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private IntegerHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Integer", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static int convert(int i) {
            return i & 0xFFFF_F100;
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testMemory() {
            if (sortingHelper.trySort(test, m, Integer.MAX_VALUE)) {
                fail(sortingHelper + " must return false on huge array");
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(int[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(int[] a, int[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(int[] a) {
            long checkSum = 0;

            for (int e : a) {
                checkSum ^= e;
            }
            return checkSum;
        }

        private long getPlusSum(int[] a) {
            long checkSum = 0;

            for (int e : a) {
                checkSum += e;
            }
            return checkSum;
        }

        private void compare(int[] a, int[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(int[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(int[] a, int i, int j) {
            int t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(int[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(int[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(int[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(int[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(int[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(int[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(int[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(int[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static class LongHolder {
        // Constant to fill the left part of array
        private static final long A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final long B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private long[] gold;
        private long[] test;
        private int m;

        private void test(int length) {
            gold = new long[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.MERGING_SORT).testStructured();
                set(SortingHelper.MIXED_INSERTION_SORT).testBase();
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.HEAP_SORT).testBase();
                set(SortingHelper.GUARD_SORT).testBase();
                set(SortingHelper.RADIX_SORT).testCore();
                set(SortingHelper.RADIX_SORT).testMemory();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.PARALLEL_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private LongHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Long", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static long convert(int i) {
            return i & 0xFFFF_F100;
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testMemory() {
            if (sortingHelper.trySort(test, m, Integer.MAX_VALUE)) {
                fail(sortingHelper + " must return false on huge array");
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(long[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(long[] a, long[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(long[] a) {
            long checkSum = 0;

            for (long e : a) {
                checkSum ^= e;
            }
            return checkSum;
        }

        private long getPlusSum(long[] a) {
            long checkSum = 0;

            for (long e : a) {
                checkSum += e;
            }
            return checkSum;
        }

        private void compare(long[] a, long[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(long[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(long[] a, int i, int j) {
            long t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(long[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(long[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(long[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(long[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(long[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(long[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(long[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(long[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static class ByteHolder {
        // Constant to fill the left part of array
        private static final byte A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final byte B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private byte[] gold;
        private byte[] test;
        private int m;

        private void test(int length) {
            gold = new byte[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.COUNTING_SORT).testCore();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private ByteHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Byte", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static byte convert(int i) {
            return (byte) i;
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(byte[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(byte[] a, byte[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(byte[] a) {
            long checkSum = 0;

            for (byte e : a) {
                checkSum ^= e;
            }
            return checkSum;
        }

        private long getPlusSum(byte[] a) {
            long checkSum = 0;

            for (byte e : a) {
                checkSum += e;
            }
            return checkSum;
        }

        private void compare(byte[] a, byte[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(byte[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(byte[] a, int i, int j) {
            byte t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(byte[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(byte[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(byte[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(byte[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(byte[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(byte[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(byte[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(byte[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static class CharacterHolder {
        // Constant to fill the left part of array
        private static final char A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final char B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private char[] gold;
        private char[] test;
        private int m;

        private void test(int length) {
            gold = new char[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.COUNTING_SORT).testCore();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private CharacterHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Character", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static char convert(int i) {
            return (char) i;
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(char[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(char[] a, char[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(char[] a) {
            long checkSum = 0;

            for (char e : a) {
                checkSum ^= e;
            }
            return checkSum;
        }

        private long getPlusSum(char[] a) {
            long checkSum = 0;

            for (char e : a) {
                checkSum += e;
            }
            return checkSum;
        }

        private void compare(char[] a, char[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(char[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(char[] a, int i, int j) {
            char t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(char[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(char[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(char[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(char[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(char[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(char[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(char[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(char[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static class ShortHolder {
        // Constant to fill the left part of array
        private static final short A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final short B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private short[] gold;
        private short[] test;
        private int m;

        private void test(int length) {
            gold = new short[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.COUNTING_SORT).testCore();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private ShortHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Short", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static short convert(int i) {
            return (short) i;
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(short[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(short[] a, short[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(short[] a) {
            long checkSum = 0;

            for (short e : a) {
                checkSum ^= e;
            }
            return checkSum;
        }

        private long getPlusSum(short[] a) {
            long checkSum = 0;

            for (short e : a) {
                checkSum += e;
            }
            return checkSum;
        }

        private void compare(short[] a, short[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(short[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(short[] a, int i, int j) {
            short t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(short[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(short[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(short[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(short[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(short[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(short[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(short[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(short[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static class FloatHolder {
        // Constant to fill the left part of array
        private static final float A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final float B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private float[] gold;
        private float[] test;
        private int m;

        private void test(int length) {
            gold = new float[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.MERGING_SORT).testStructured();
                set(SortingHelper.MIXED_INSERTION_SORT).testBase();
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.HEAP_SORT).testBase();
                set(SortingHelper.GUARD_SORT).testBase();
                set(SortingHelper.RADIX_SORT).testCore();
                set(SortingHelper.RADIX_SORT).testMemory();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.PARALLEL_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private FloatHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Float", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static float convert(int i) {
            return Float.intBitsToFloat(i & 0xF0FF_F100);
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();
            testNegativeZeroAndNaN();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testMemory() {
            if (sortingHelper.trySort(test, m, Integer.MAX_VALUE)) {
                fail(sortingHelper + " must return false on huge array");
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void testNegativeZeroAndNaN() {
            if (gold.length < 4) {
                return;
            }
            for (Builder builder : FloatingPointBuilder.values()) {
                setup("-0.0 and NaN", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                check(test);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(float[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void check(float[] a) {
            final int NEGATIVE_ZERO = Float.floatToIntBits(-0.0f);

            int k1 = a.length / (m + 1) * m     / 5;
            int k2 = a.length / (m + 1) * m * 2 / 5;
            int k3 = a.length / (m + 1) * m * 3 / 5;
            int k4 = a.length / (m + 1) * m * 4 / 5;

            for (int i = 0; i < k1; ++i) {
                float v = i - m - a.length;

                if (a[i] != v) {
                    fail("There must be " + v + " instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k1; i < k2; ++i) {
                if (Float.floatToIntBits(a[i]) != NEGATIVE_ZERO) {
                    fail("There must be -0.0 instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k2; i < k3; ++i) {
                if (a[i] != 0.0f || Float.floatToIntBits(a[i]) == NEGATIVE_ZERO) {
                    fail("There must be 0.0 instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k3; i < k4; ++i) {
                float v = m + i;

                if (a[i] != v) {
                    fail("There must be " + v + " instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k4; i < a.length; ++i) {
                if (!Float.isNaN(a[i])) {
                    fail("There must be NaN instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void compareCheckSum(float[] a, float[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(float[] a) {
            long checkSum = 0;

            for (float e : a) {
                checkSum ^= (long) e;
            }
            return checkSum;
        }

        private long getPlusSum(float[] a) {
            long checkSum = 0;

            for (float e : a) {
                checkSum += (long) e;
            }
            return checkSum;
        }

        private void compare(float[] a, float[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(float[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(float[] a, int i, int j) {
            float t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(float[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(float[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(float[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(float[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(float[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(float[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(float[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(float[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }

        private enum FloatingPointBuilder implements Builder {

            NEGATIVE_ZERO_AND_NAN {
                @Override
                public void build(float[] a, int m) {
                    int k1 = a.length / (m + 1) * m     / 5;
                    int k2 = a.length / (m + 1) * m * 2 / 5;
                    int k3 = a.length / (m + 1) * m * 3 / 5;
                    int k4 = a.length / (m + 1) * m * 4 / 5;

                    for (int i = 0; i < k1; ++i) {
                        a[i] = i - m - a.length;
                    }
                    for (int i = k1; i < k2; ++i) {
                        a[i] = -0.0f;
                    }
                    for (int i = k2; i < k3; ++i) {
                        a[i] = 0.0f;
                    }
                    for (int i = k3; i < k4; ++i) {
                        a[i] = m + i;
                    }
                    for (int i = k4; i < a.length; ++i) {
                        a[i] = Float.NaN;
                    }
                }
            }
        }
    }

    private static class DoubleHolder {
        // Constant to fill the left part of array
        private static final double A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final double B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private double[] gold;
        private double[] test;
        private int m;

        private void test(int length) {
            gold = new double[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.MERGING_SORT).testStructured();
                set(SortingHelper.MIXED_INSERTION_SORT).testBase();
                set(SortingHelper.INSERTION_SORT).testBase();
                set(SortingHelper.HEAP_SORT).testBase();
                set(SortingHelper.GUARD_SORT).testBase();
                set(SortingHelper.RADIX_SORT).testCore();
                set(SortingHelper.RADIX_SORT).testMemory();
                set(SortingHelper.DUAL_PIVOT_QUICKSORT).testCore();
                set(SortingHelper.PARALLEL_QUICKSORT).testCore();
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private DoubleHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Double", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static double convert(int i) {
            return Double.longBitsToDouble(i & 0xF0C0_0000_07FF_F100L);
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testBase() {
            if (gold.length > 900) {
                return;
            }
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();
            testNegativeZeroAndNaN();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
                testWithInsertionSort(s);
            }
        }

        private void testMemory() {
            if (sortingHelper.trySort(test, m, Integer.MAX_VALUE)) {
                fail(sortingHelper + " must return false on huge array");
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithInsertionSort(int s) {
            if (gold.length > 900) {
                return;
            }
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with insertion sort", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                sortByInsertionSort(gold, s, gold.length - s);
                compare(test, gold);
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void testNegativeZeroAndNaN() {
            if (gold.length < 4) {
                return;
            }
            for (Builder builder : FloatingPointBuilder.values()) {
                setup("-0.0 and NaN", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                check(test);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(double[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i] > a[i + 1]) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void check(double[] a) {
            final long NEGATIVE_ZERO = Double.doubleToLongBits(-0.0d);

            int k1 = a.length / (m + 1) * m     / 5;
            int k2 = a.length / (m + 1) * m * 2 / 5;
            int k3 = a.length / (m + 1) * m * 3 / 5;
            int k4 = a.length / (m + 1) * m * 4 / 5;

            for (int i = 0; i < k1; ++i) {
                double v = i - m - a.length;

                if (a[i] != v) {
                    fail("There must be " + v + " instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k1; i < k2; ++i) {
                if (Double.doubleToLongBits(a[i]) != NEGATIVE_ZERO) {
                    fail("There must be -0.0 instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k2; i < k3; ++i) {
                if (a[i] != 0.0d || Double.doubleToLongBits(a[i]) == NEGATIVE_ZERO) {
                    fail("There must be 0.0 instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k3; i < k4; ++i) {
                double v = m + i;

                if (a[i] != v) {
                    fail("There must be " + v + " instead of " + a[i] + " at position " + i);
                }
            }
            for (int i = k4; i < a.length; ++i) {
                if (!Double.isNaN(a[i])) {
                    fail("There must be NaN instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void compareCheckSum(double[] a, double[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(double[] a) {
            long checkSum = 0;

            for (double e : a) {
                checkSum ^= (long) e;
            }
            return checkSum;
        }

        private long getPlusSum(double[] a) {
            long checkSum = 0;

            for (double e : a) {
                checkSum += (long) e;
            }
            return checkSum;
        }

        private void compare(double[] a, double[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i] != b[i]) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private void sortByInsertionSort(double[] a, int low, int high) {
            SortingHelper.INSERTION_SORT.sort(a, low, high);
        }

        private static void swap(double[] a, int i, int j) {
            double t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(double[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(double[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(double[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(double[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(double[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(double[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(double[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(double[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }

        private enum FloatingPointBuilder implements Builder {

            NEGATIVE_ZERO_AND_NAN {
                @Override
                public void build(double[] a, int m) {
                    int k1 = a.length / (m + 1) * m     / 5;
                    int k2 = a.length / (m + 1) * m * 2 / 5;
                    int k3 = a.length / (m + 1) * m * 3 / 5;
                    int k4 = a.length / (m + 1) * m * 4 / 5;

                    for (int i = 0; i < k1; ++i) {
                        a[i] = i - m - a.length;
                    }
                    for (int i = k1; i < k2; ++i) {
                        a[i] = -0.0d;
                    }
                    for (int i = k2; i < k3; ++i) {
                        a[i] = 0.0d;
                    }
                    for (int i = k3; i < k4; ++i) {
                        a[i] = m + i;
                    }
                    for (int i = k4; i < a.length; ++i) {
                        a[i] = Double.NaN;
                    }
                }
            }
        }
    }

    private static class ObjectHolder {
        // Constant to fill the left part of array
        private static final Pair A380 = convert(0xA380);

        // Constant to fill the right part of array
        private static final Pair B747 = convert(0xB747);

        // Generator of random values
        private static final Random random = new Random(0xC0FFEE);

        private SortingHelper sortingHelper;
        private Pair[] gold;
        private Pair[] test;
        private int m;

        @AsValueClass
        record Pair(int key, int index) implements Comparable<Pair> {

            private static int count = 0;

            Pair(int key) {
                this(key, ++count);
            }

            @Override
            public int compareTo(Pair pair) {
                return Integer.compare(key, pair.key);
            }
        }

        private void test(int length) {
            gold = new Pair[length];

            for (m = 1; m <= length + 1; m <<= 1) {
                set(SortingHelper.ARRAYS_SORT).testAll();
                set(SortingHelper.ARRAYS_PARALLEL_SORT).testAll();
            }
            out.println();
        }

        private ObjectHolder set(SortingHelper sortingHelper) {
            this.sortingHelper = sortingHelper;
            return this;
        }

        private void setup(String name, Builder builder, int s) {
            print(name, "Object", gold.length, sortingHelper, m, s, builder);
            builder.build(gold, m);

            for (int i = 0; i < s; ++i) {
                gold[i] = A380;
            }
            for (int i = gold.length - s; i < gold.length; ++i) {
                gold[i] = B747;
            }
            test = gold.clone();
        }

        private static Pair convert(int i) {
            return new Pair(i);
        }

        private void testStructured() {
            if (gold.length < 512) {
                return;
            }
            for (Builder builder : StructuredBuilder.values()) {
                setup("structured", builder, 0);
                sortingHelper.sort(test, 0, test.length);
                checkStability(test, 0);
                checkSorted(test, 0);
                compareCheckSum(test, gold);
            }
        }

        private void testCore() {
            testStructured();
            testWithScramble();

            for (int s = 0; s < 3 && s <= gold.length/2; ++s) {
                testWithCheckSum(s);
            }
        }

        private void testAll() {
            testCore();
            testRange();
        }

        private void testRange() {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("range", builder, 0);

                try {
                    sortingHelper.sort(test, m + 1, m);
                    fail(sortingHelper + " must throw IllegalArgumentException: " +
                            "fromIndex = " + (m + 1) + ", toIndex = " + m);
                } catch (IllegalArgumentException iae) {
                    try {
                        sortingHelper.sort(test, -m, test.length);
                        fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                "fromIndex = " + (-m));
                    } catch (ArrayIndexOutOfBoundsException aoe) {
                        try {
                            sortingHelper.sort(test, 0, test.length + m);
                            fail(sortingHelper + " must throw ArrayIndexOutOfBoundsException: " +
                                    "toIndex = " + (test.length + m));
                        } catch (ArrayIndexOutOfBoundsException _) {}
                    }
                }
            }
        }

        private void testWithCheckSum(int s) {
            for (Builder builder : UnsortedBuilder.values()) {
                setup("with check sum", builder, s);
                sortingHelper.sort(test, s, test.length - s);
                checkStability(test, s);
                checkSorted(test, s);
                compareCheckSum(test, gold);
            }
        }

        private void testWithScramble() {
            for (Builder builder : SortedBuilder.values()) {
                setup("with scramble", builder, 0);
                scramble();
                sortingHelper.sort(test, 0, test.length);
                compare(test, gold);
            }
        }

        private void scramble() {
            for (int i = 0; i < test.length * 7; ++i) {
                swap(test, random.nextInt(test.length), random.nextInt(test.length));
            }
        }

        private void checkSorted(Pair[] a, int s) {
            for (int i = 0; i < s; ++i) {
                if (a[i] != A380) {
                    fail("Sort changes left element at position " + i + ": actual " + a[i] + ", expected A380");
                }
            }
            for (int i = s; i < a.length - s - 1; ++i) {
                if (a[i].compareTo(a[i + 1]) > 0) {
                    fail("Array is not sorted at " + i + "-th position: " + a[i] + " and " + a[i + 1]);
                }
            }
            for (int i = a.length - s; i < a.length; ++i) {
                if (a[i] != B747) {
                    fail("Sort changes right element at position " + i + ": actual " + a[i] + ", expected B747");
                }
            }
        }

        private void compareCheckSum(Pair[] a, Pair[] b) {
            if (getXorSum(a) != getXorSum(b)) {
                fail("Original and sorted arrays are not identical [^]");
            }
            if (getPlusSum(a) != getPlusSum(b)) {
                fail("Original and sorted arrays are not identical [+]");
            }
        }

        private long getXorSum(Pair[] a) {
            long checkSum = 0;

            for (Pair e : a) {
                checkSum ^= e.key + e.index;
            }
            return checkSum;
        }

        private long getPlusSum(Pair[] a) {
            long checkSum = 0;

            for (Pair e : a) {
                checkSum += e.key + e.index;
            }
            return checkSum;
        }

        private void checkStability(Pair[] a, int s) {
            for (int i = s + 1; i < a.length - s - 1; ++i) {
                if (a[i - 1].key == a[i].key && a[i - 1].index > a[i].index) {
                    fail("Sorting is not stable at position " + i + ": " + a[i - 1] + " and " + a[i]);
                }
            }
        }

        private void compare(Pair[] a, Pair[] b) {
            for (int i = 0; i < a.length; ++i) {
                if (a[i].compareTo(b[i]) != 0) {
                    fail("There must be " + b[i] + " instead of " + a[i] + " at position " + i);
                }
            }
        }

        private static void swap(Pair[] a, int i, int j) {
            Pair t = a[i]; a[i] = a[j]; a[j] = t;
        }

        private interface Builder {
            void build(Pair[] a, int m);
        }

        private enum SortedBuilder implements Builder {

            ANGLE {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i + m, 127));
                    }
                }
            },

            STEP {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < m - 1; ++i) {
                        a[i] = convert(0);
                    }
                    for (int i = m - 1; i < a.length; ++i) {
                        a[i] = convert(1);
                    }
                }
            }
        }

        private enum UnsortedBuilder implements Builder {

            RANDOM {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt());
                    }
                }
            },

            PERMUTATION {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                    for (int i = a.length; i > 1; --i) {
                        swap(a, i - 1, random.nextInt(i));
                    }
                }
            },

            MASK {
                @Override
                public void build(Pair[] a, int m) {
                    int mask = (m << 15) - 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt() & mask);
                    }
                }
            },

            REPEATED {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % m);
                    }
                }
            },

            PERIOD {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m));
                    }
                }
            },

            LATCH {
                @Override
                public void build(Pair[] a, int m) {
                    int max = a.length / m + 1;

                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i % max);
                    }
                }
            },

            SAWTOOTH {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0, plus = 0, minus = a.length; i < a.length; ) {
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(++plus);
                        }
                        for (int k = 0; ++k <= m && i < a.length; ++i) {
                            a[i] = convert(--minus);
                        }
                    }
                }
            },

            SHUFFLE {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0, j = 0, k = 1; i < a.length; ++i) {
                        a[i] = convert(random.nextInt(m) > 0 ? (j += 2) : (k += 2));
                    }
                }
            },

            STAGGER {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert((i * m) % a.length);
                    }
                }
            }
        }

        private enum StructuredBuilder implements Builder {

            ASCENDING {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(m + i);
                    }
                }
            },

            DESCENDING {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(a.length - m - i);
                    }
                }
            },

            EQUAL {
                @Override
                public void build(Pair[] a, int m) {
                    Arrays.fill(a, convert(m));
                }
            },

            SHIFTED {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i << 10);
                    }
                }
            },

            ORGAN_PIPES {
                @Override
                public void build(Pair[] a, int m) {
                    int middle = a.length / m;

                    for (int i = 0; i < middle; ++i) {
                        a[i] = convert(i);
                    }
                    for (int i = middle; i < a.length; ++i) {
                        a[i] = convert(a.length - i);
                    }
                }
            },

            PLATEAU {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(Math.min(i, m));
                    }
                }
            },

            POINT {
                @Override
                public void build(Pair[] a, int m) {
                    Arrays.fill(a, convert(0));
                    a[a.length / 2] = convert(m);
                }
            },

            LINE {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, Math.max(0, a.length - m), a.length);
                }
            },

            PEARL {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, 0, Math.min(m, a.length));
                }
            },

            TRAPEZIUM {
                @Override
                public void build(Pair[] a, int m) {
                    for (int i = 0; i < a.length; ++i) {
                        a[i] = convert(i);
                    }
                    reverse(a, m, a.length - m);
                }
            };

            private static void reverse(Pair[] a, int lo, int hi) {
                for (--hi; lo < hi; swap(a, lo++, hi--));
            }
        }
    }

    private static void print(String name, String type, int length, SortingHelper sortingHelper, int m, int s, Object builder) {
        out.format("[ %s | Length = %d | %s ] 'Test %s', m/s = %d/%d%s\n", type, length, sortingHelper, name, m, s, (builder == null ? "" : ", " + builder));
    }

    private static void fail(String message) {
        err.format("*** TEST FAILED ***\n\n%s\n\n", message);
        throw new RuntimeException("Test failed");
    }
}
