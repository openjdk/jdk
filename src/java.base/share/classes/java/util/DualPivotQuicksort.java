/*
 * Copyright (c) 2009, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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

package java.util;

import java.util.concurrent.CountedCompleter;
import jdk.internal.misc.Unsafe;
import jdk.internal.vm.annotation.ForceInline;
import jdk.internal.vm.annotation.IntrinsicCandidate;

/**
 * This class implements powerful and fully optimized versions, both
 * sequential and parallel, of the Dual-Pivot Quicksort algorithm by
 * Vladimir Yaroslavskiy, Jon Bentley and Josh Bloch. This algorithm
 * offers O(n log(n)) performance on all data sets, and is typically
 * faster than traditional (one-pivot) Quicksort implementations.<p>
 *
 * There are also additional algorithms, invoked from the Dual-Pivot
 * Quicksort such as merging sort, sorting network, heap sort, mixed
 * insertion sort, counting sort, Radix sort and parallel merge sort.
 *
 * @author Vladimir Yaroslavskiy
 * @author Jon Bentley
 * @author Josh Bloch
 * @author Doug Lea
 *
 * @version 2026.06.14
 *
 * @since 1.7 * 14 ^ 28
 */
final class DualPivotQuicksort {

    /**
     * <b>High-level description of sorting logic.</b><p>
     *
     * <b>Type: int/long/float/double</b><p>
     *
     * If the array size is small, invoke mixed insertion sort on
     * non-leftmost parts or insertion sort on the leftmost part.<p>
     *
     * Then try merging sort which is the best on almost sorted arrays.<p>
     *
     * Then check the recursion depth to avoid quadratic time
     * with heap sort.<p>
     *
     * Then apply Quicksort with two pivots on random data,
     * otherwise run one-pivot Quicksort.<p>
     *
     * <b>Type: float/double</b><p>
     *
     * Floating-point values require additional steps to process
     * negative zeros -0.0 and NaNs (Not-a-Number) and re-arrange
     * negative zeros at the end.<p>
     *
     * <b>Type: byte/char/short</b><p>
     *
     * Invoke insertion sort, if the array size is small,
     * otherwise switch to counting sort.<p>
     *
     * <b>Parallel sorting (int/long/float/double)</b><p>
     *
     * If the array size is small, sequential sort is run.
     * Otherwise invoke parallel merge sort (the recursion depth
     * depends on parallelism level), then run parallel Quicksort.
     */
    private DualPivotQuicksort() {}

    /* ------------------------- Insertion sort ------------------------- */

    /**
     * Max size of array to use insertion sort (the best on shuffle data).
     */
    private static final int MAX_INSERTION_SORT_SIZE = 37;

    /* -------------------------- Merging sort -------------------------- */

    /**
     * Min size of array to use merging sort (the best on stagger data).
     */
    private static final int MIN_MERGING_SORT_SIZE = 512;

    /**
     * Min size of run to continue scanning (the best on stagger data).
     */
    private static final int MIN_RUN_SIZE = 64;

    /**
     * Max capacity of the index array to track the runs.
     */
    private static final int MAX_RUN_CAPACITY = 10 << 10;

    /* -------------------------- Digital sort -------------------------- */

    /**
     * Defines if Radix sort is used or not.
     */
    private static final boolean USE_RADIX_SORT = false;

    /**
     * Min size of array to use Radix sort.
     */
    private static final int MIN_RADIX_SORT_SIZE = 640;

    /**
     * Min size of array to use counting sort (the best on random data).
     */
    private static final int MIN_COUNTING_SORT_SIZE = 9 << 10;

    /* ------------------------- Parallel sort -------------------------- */

    /**
     * Min size of array to perform parallel sorting (the best on random data).
     */
    private static final int MIN_PARALLEL_SORT_SIZE = 4 << 10;

    /* ------------------------- Infrastructure ------------------------- */

    /**
     * Max recursive depth before switching to heap sort.
     */
    private static final int MAX_RECURSION_DEPTH = 64 << 1;

    /**
     * Max size of int/float buffer (limited by max_heap / 16 or 2 GB max).
     */
    private static final int MAX_32_BUFFER_SIZE =
        Math.clamp(Runtime.getRuntime().maxMemory() >> 4, 0, Integer.MAX_VALUE) >> 2;

    /**
     * Max size of long/double buffer (limited by max_heap / 16 or 2 GB max).
     */
    private static final int MAX_64_BUFFER_SIZE =
        Math.clamp(Runtime.getRuntime().maxMemory() >> 4, 0, Integer.MAX_VALUE) >> 3;

    /**
     * Represents a function that accepts the array and sorts
     * the specified range of the array into ascending order.
     *
     * @param <T> the class of array
     */
    @FunctionalInterface
    private interface SortOperation<T> {
        /**
         * Sorts the specified range of the array.
         *
         * @param a the array to be sorted
         * @param low the index of the first element, inclusive, to be sorted
         * @param high the index of the last element, exclusive, to be sorted
         */
        void sort(T a, int low, int high);
    }

    /**
     * Sorts the specified range of the array into ascending numerical order.
     * The signature of this method is in sync with native implementation
     * based on AVX512 instructions from linux/native/libsimdsort package,
     * don't change the signature.
     *
     * @param <T> the class of array
     * @param arrayType the class of the elements of the array to be sorted
     * @param a the array to be sorted
     * @param offset the relative offset, in bytes, from the base
     *        address of the array to partition, otherwise if the
     *        array is {@code null}, an absolute address pointing
     *        to the first element to partition from
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @param so the method reference for the fallback implementation
     */
    @ForceInline
    @IntrinsicCandidate
    private static <T> void sort(Class<?> arrayType, T a, long offset,
            int low, int high, SortOperation<T> so) {
        so.sort(a, low, high);
    }

    /**
     * Represents a function that accepts the array and partitions
     * the specified range of the array using the given pivots.
     *
     * @param <T> the class of array
     */
    @FunctionalInterface
    private interface PartitionOperation<T> {
        /**
         * Partitions the specified range of the array using the given pivots.
         *
         * @param a the array for partitioning
         * @param low the index of the first element, inclusive, for partitioning
         * @param high the index of the last element, exclusive, for partitioning
         * @param pivotIndex1 the index of the first pivot
         * @param pivotIndex2 the index of the second pivot
         * @return indices of the parts after partitioning
         */
        int[] partition(T a, int low, int high, int pivotIndex1, int pivotIndex2);
    }

    /**
     * Partitions the specified range of the array using the given pivots.
     * The signature of this method is in sync with native implementation
     * based on AVX512 instructions from linux/native/libsimdsort package,
     * don't change the signature.
     *
     * @param <T> the class of array
     * @param arrayType the class of the array for partitioning
     * @param a the array for partitioning
     * @param offset the relative offset, in bytes, from the base
     *        address of the array to partition, otherwise if the
     *        array is {@code null}, an absolute address pointing
     *        to the first element to partition from
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the first pivot
     * @param pivotIndex2 the index of the second pivot
     * @param po the method reference for the fallback implementation
     * @return indices of the parts after partitioning
     */
    @ForceInline
    @IntrinsicCandidate
    private static <T> int[] partition(Class<?> arrayType, T a, long offset,
            int low, int high, int pivotIndex1, int pivotIndex2, PartitionOperation<T> po) {
        return po.partition(a, low, high, pivotIndex1, pivotIndex2);
    }

// #[int]

    /**
     * Sorts the specified range of the array using parallel merge
     * sort and/or Dual-Pivot Quicksort.<p>
     *
     * To balance the faster splitting and parallelism of merge sort
     * with the faster element partitioning of Quicksort, ranges are
     * subdivided in tiers such that, if there is enough parallelism,
     * the four-way parallel merge is started, still ensuring enough
     * parallelism to process the partitions.
     *
     * @param a the array to be sorted
     * @param parallelism the parallelism level
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(int[] a, int parallelism, int low, int high) {
        if (parallelism > 1 && high - low > MIN_PARALLEL_SORT_SIZE) {
            new IntSorter(a, parallelism, low, high).invoke();
        } else {
            sort(null, a, 0, low, high);
        }
    }

    /**
     * Sorts the specified range of the array using Dual-Pivot Quicksort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param bits the combination of recursion depth and bit flag, where
     *        the right bit "0" indicates that range is the leftmost part
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(IntSorter sorter, int[] a, int bits, int low, int high) {
        while (true) {
            int size = high - low;

            /*
             * Check trivial cases.
             */
            if (size < 2) {
                return;
            }

            /*
             * Run adaptive mixed insertion sort on small non-leftmost parts.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits && (bits & 1) > 0) {
                sort(int.class, a, Unsafe.ARRAY_INT_BASE_OFFSET,
                    low, high, DualPivotQuicksort::mixedInsertionSort);
                return;
            }

            /*
             * Invoke adaptive insertion sort on the small leftmost part.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits * 3) {
                sort(int.class, a, Unsafe.ARRAY_INT_BASE_OFFSET,
                    low, high, DualPivotQuicksort::insertionSort);
                return;
            }

            /*
             * Try merging sort on large part.
             */
            if (size > MIN_MERGING_SORT_SIZE * bits
                    && tryMergingSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Divide the given array into the golden ratio using
             * an inexpensive approximation to select five sample
             * elements and determine pivots.
             */
            int step = (size >> 2) + (size >> 3) + (size >> 7);

            /*
             * Five elements around (and including) the central element
             * will be used for pivot selection as described below. The
             * unequal choice of spacing these elements was empirically
             * determined to work well on a wide variety of many inputs.
             *
             * Choose the first and fifth of the elements as the pivots
             * for partitioning with two pivots. The third element will
             * be the pivot for partitioning with one pivot.
             */
            int e1 = low + step;
            int e5 = high - step;
            int e3 = (e1 + e5) >>> 1;
            int e2 = (e1 + e3) >>> 1;
            int e4 = (e3 + e5) >>> 1;

            /*
             * Check if part is large and contains random
             * data, taking into account parallel context.
             */
            boolean isLargeRandom = USE_RADIX_SORT &&
                size > MIN_RADIX_SORT_SIZE && (sorter == null || bits > 0) &&
                (a[e1] > a[e2] || a[e2] > a[e3] || a[e3] > a[e4] || a[e4] > a[e5]);

            /*
             * Sort these elements in-place by the combination
             * of 4-element sorting network and insertion sort.
             *
             *  1  ---------o---------------o-----------------
             *              |               |
             *  2  ---------|-------o-------o-------o---------
             *              |       |               |
             *  4  ---------o-------|-------o-------o---------
             *                      |       |
             *  5  -----------------o-------o-----------------
             */
            if (a[e1] > a[e4]) { int t = a[e1]; a[e1] = a[e4]; a[e4] = t; }
            if (a[e2] > a[e5]) { int t = a[e2]; a[e2] = a[e5]; a[e5] = t; }
            if (a[e1] > a[e2]) { int t = a[e1]; a[e1] = a[e2]; a[e2] = t; }
            if (a[e4] > a[e5]) { int t = a[e4]; a[e4] = a[e5]; a[e5] = t; }
            if (a[e2] > a[e4]) { int t = a[e2]; a[e2] = a[e4]; a[e4] = t; }

            /*
             * Insert the third element.
             */
            if (a[e3] < a[e2]) {
                int ae3 = a[e3]; a[e3] = a[e2];

                if (ae3 < a[e1]) {
                    a[e2] = a[e1]; a[e1] = ae3;
                } else {
                    a[e2] = ae3;
                }
            } else if (a[e3] > a[e4]) {
                int ae3 = a[e3]; a[e3] = a[e4];

                if (ae3 > a[e5]) {
                    a[e4] = a[e5]; a[e5] = ae3;
                } else {
                    a[e4] = ae3;
                }
            }

            /*
             * Try Radix sort on large fully random data.
             */
            if (isLargeRandom
                    && a[e1] < a[e2] && a[e2] < a[e4] && a[e4] < a[e5]
                    && tryRadixSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Switch to heap sort to avoid quadratic time.
             */
            if ((bits += 2) > MAX_RECURSION_DEPTH) {
                heapSort(a, low, high);
                return;
            }

            int[] indices; // Indices define the parts after partitioning

            /*
             * Partitioning with two pivots on array of fully random elements.
             */
            if (a[e1] < a[e2] && a[e2] < a[e3] && a[e3] < a[e4] && a[e4] < a[e5]) {

                indices = partition(int.class, a, Unsafe.ARRAY_INT_BASE_OFFSET,
                    low, high, e1, e5, DualPivotQuicksort::partitionWithTwoPivots);

                /*
                 * Sort non-left parts recursively (possibly in parallel),
                 * excluding known pivots.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[0] + 1, indices[1]);
                    sort(null, a, bits | 1, indices[1] + 1, high);
                } else {
                    sorter.fork(bits | 1, indices[0] + 1, indices[1]);
                    sorter.fork(bits | 1, indices[1] + 1, high);
                }

            } else { // Partitioning with one pivot

                indices = partition(int.class, a, Unsafe.ARRAY_INT_BASE_OFFSET,
                    low, high, e3, e3, DualPivotQuicksort::partitionWithOnePivot);

                /*
                 * Sort the right part (possibly in parallel), excluding
                 * known pivot. All elements from the central part are
                 * equal and therefore already sorted.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[1], high);
                } else {
                    sorter.fork(bits | 1, indices[1], high);
                }
            }
            high = indices[0]; // Iterate along the left part
        }
    }

    /**
     * Partitions the specified range of the array using two given pivots.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the first pivot
     * @param pivotIndex2 the index of the second pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithTwoPivots(
            int[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * Pointers to the left and right parts.
         */
        int lower = low;
        int upper = --high;

        /*
         * The pivots are inexpensive approximation of tertiles.
         * Note, that pivot1 < pivot2.
         */
        int pivot1 = a[pivotIndex1];
        int pivot2 = a[pivotIndex2];

        /*
         * The first and the last elements to be sorted are moved
         * to the locations formerly occupied by the pivots. When
         * partitioning is completed, the pivots are swapped back
         * into their final positions, and excluded from the next
         * subsequent sorting.
         */
        a[pivotIndex1] = a[lower];
        a[pivotIndex2] = a[upper];

        /*
         * Skip elements, which are less or greater than the pivots.
         */
        while (a[++lower] < pivot1);
        while (a[--upper] > pivot2);

        /*
         * Backward 3-interval partitioning
         *
         *     left part                        central part          right part
         * +---------------+-----------+--------------------------+---------------+
         * |  ai < pivot1  |     ?     |  pivot1 <= ai <= pivot2  |  ai > pivot2  |
         * +---------------+-----------+--------------------------+---------------+
         *                ^           ^                            ^
         *                |           |                            |
         *              lower         k                          upper
         *
         * Pointer k is the last index of ?-part
         * Pointer lower is the last index of the left part
         * Pointer upper is the first index of the right part
         */
        for (int unused = --lower, k = ++upper; --k > lower; ) {
            int ak = a[k];

            if (ak > pivot2) { // Move a[k] to the right part
                a[k] = a[--upper];
                a[upper] = ak;
            } else if (ak < pivot1) { // Move a[k] to the left part
                /*
                 * Set the first pivot as the sentinel.
                 */
                a[k] = pivot1;

                while (a[++lower] < pivot1);

                if (a[lower] > pivot2) {
                    a[k] = a[--upper];
                    a[upper] = a[lower];
                } else {
                    a[k] = a[lower];
                }
                a[lower] = ak;
            }
        }

        /*
         * Swap the pivots into their final positions.
         */
        a[low]  = a[lower]; a[lower] = pivot1;
        a[high] = a[upper]; a[upper] = pivot2;

        return new int[] { lower, upper };
    }

    /**
     * Partitions the specified range of the array using one given pivot.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the single pivot
     * @param pivotIndex2 the index of the single pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithOnePivot(
            int[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * The pivot is inexpensive approximation of the median.
         */
        int pivot = a[pivotIndex1];

        /*
         * Dutch National Flag partitioning
         *
         *     left part     central part                right part
         * +--------------+---------------+-----------+--------------+
         * |  ai < pivot  |  ai == pivot  |     ?     |  ai > pivot  |
         * +--------------+---------------+-----------+--------------+
         *                 ^               ^           ^
         *                 |               |           |
         *                low              k          high
         *
         * Pointer k is the first index of ?-part
         * Pointer low is the first index of the central part
         * Pointer high is the first index of the right part
         */
        for (int k = low; k < high; ++k) {
            int ak = a[k];

            if (ak != pivot) {
                a[k] = pivot;

                if (ak < pivot) { // Move a[k] to the left part
                    a[low++] = ak;
                } else { // ak > pivot - Move a[k] to the right part
                    while (a[--high] > pivot);

                    if (a[high] < pivot) {
                        a[low++] = a[high];
                    }
                    a[high] = ak;
                }
            }
        }

        return new int[] { low, high };
    }

    /**
     * Sorts the specified range of the array using mixed insertion sort.<p>
     *
     * Mixed insertion sort is combination of pin insertion sort
     * and pair insertion sort.<p>
     *
     * In the context of Dual-Pivot Quicksort, the pivot element
     * from the left part plays the role of sentinel, because it
     * is less than any elements from the given part. Therefore,
     * expensive check of the left range can be skipped on each
     * iteration unless it is the leftmost call.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void mixedInsertionSort(int[] a, int low, int high) {
        /*
         * Split the array for pin and pair insertion sorts.
         */
        int end = high - ((high - low) * 3 >> 3 << 1);

        /*
         * Start with pin insertion sort.
         */
        for (int i, p = high; ++low < end; ) {
            int ai = a[i = low], pin = a[--p];

            /*
             * Swap larger element with pin.
             */
            if (ai > pin) {
                ai = pin;
                a[p] = a[i];
            }

            /*
             * Insert element into sorted part.
             */
            while (ai < a[i - 1]) {
                a[i] = a[--i];
            }
            a[i] = ai;
        }

        /*
         * Finish with pair insertion sort.
         */
        for (int i; low < high; ++low) {
            int a1 = a[i = low], a2 = a[++low];

            /*
             * Insert two elements per iteration: at first, insert the
             * larger element and then insert the smaller element, but
             * from the position where the larger element was inserted.
             */
            if (a1 > a2) {

                while (a1 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a1;

                while (a2 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a2;

            } else if (a1 < a[i - 1]) {

                while (a2 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a2;

                while (a1 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a1;
            }
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(int[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            int ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Tries to sort the specified range of the array using merging sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryMergingSort(IntSorter sorter, int[] a, int low, int high) {
        /*
         * The element run[i] holds the start index
         * of i-th sequence in non-descending order.
         */
        int count = 1;
        int[] run = null;

        /*
         * Identify all possible runs.
         */
        for (int k = low + 1, last = low; k < high; ) {
            /*
             * Find the next run.
             */
            if (a[k - 1] < a[k]) {

                // Identify ascending sequence
                while (++k < high && a[k - 1] <= a[k]);

            } else if (a[k - 1] > a[k]) {

                // Identify descending sequence
                while (++k < high && a[k - 1] >= a[k]);

                // Reverse into ascending order
                for (int i = last - 1, j = k; ++i < --j && a[i] > a[j]; ) {
                    int ai = a[i]; a[i] = a[j]; a[j] = ai;
                }

                // Check the next sequence
                if (k < high && a[k - 1] < a[k]) {
                    continue;
                }

            } else { // Identify constant sequence

                for (int ak = a[k]; ++k < high && ak == a[k]; );

                // Check the next sequence
                if (k < high) {
                    continue;
                }
            }

            /*
             * Process the current run.
             */
            if (run == null) {

                if (k == high) {
                    /*
                     * Array is monotonous sequence
                     * and therefore already sorted.
                     */
                    return true;
                }
                run = new int[Math.min((high - low) >> 6, MAX_RUN_CAPACITY) | 8];
                run[0] = low;

            } else if (a[last - 1] > a[last]) { // Start the new run

                if (k - low < count * MIN_RUN_SIZE) {
                    /*
                     * Terminate the scanning,
                     * if the runs are too small.
                     */
                    return false;
                }

                if (++count == run.length) {
                    /*
                     * Array is not highly structured.
                     */
                    return false;
                }
            }

            /*
             * Save the current run.
             */
            run[count] = (last = k);

            /*
             * Check the single element at the end.
             */
            if (++k == high) {
                --k;
            }
        }

        /*
         * Merge all runs.
         */
        if (count > 1) {
            int[] b; int offset = low;

            if (sorter != null && (b = sorter.b) != null) {
                offset = sorter.offset;
            } else if ((b = tryAllocateInt(high - low)) == null) {
                return false;
            }
            mergeRuns(sorter, a, b, offset, true, run, 0, count);
        }
        return true;
    }

    /**
     * Merges the specified runs.
     *
     * @param sorter the parallel context
     * @param a the source array
     * @param b the buffer for merging
     * @param offset the start index in the source, inclusive
     * @param aim whether destination of merging is source array
     * @param run the start indexes of the runs, inclusive
     * @param lo the start index of the first run, inclusive
     * @param hi the start index of the last run, inclusive
     */
    private static void mergeRuns(IntSorter sorter, int[] a, int[] b, int offset,
            boolean aim, int[] run, int lo, int hi) {

        if (hi - lo == 1) {
            if (!aim) {
                System.arraycopy(a, run[lo], b, run[lo] - offset, run[hi] - run[lo]);
            }
            return;
        }

        /*
         * Split the array into two approximately equal parts.
         */
        int mi = lo, key = (run[lo] + run[hi]) >>> 1;
        while (run[++mi + 1] <= key);

        /*
         * Merge the runs of all parts.
         */
        mergeRuns(sorter, a, b, offset, !aim, run, lo, mi);
        mergeRuns(sorter, a, b, offset, !aim, run, mi, hi);

        int[] dst = aim ? a : b;
        int[] src = aim ? b : a;

        int k  = !aim ? run[lo] - offset : run[lo];
        int lo1 = aim ? run[lo] - offset : run[lo];
        int hi1 = aim ? run[mi] - offset : run[mi];
        int lo2 = aim ? run[mi] - offset : run[mi];
        int hi2 = aim ? run[hi] - offset : run[hi];

        /*
         * Merge the left and right parts.
         */
        if (hi2 - lo1 > MIN_PARALLEL_SORT_SIZE && sorter != null) {
            new IntMerger(null, dst, k, src, lo1, hi1, lo2, hi2).invoke();
        } else {
            mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
        }
    }

    /**
     * Merges the sorted parts in parallel.
     *
     * @param merger the parallel context
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(IntMerger merger, int[] dst, int k,
            int[] src, int lo1, int hi1, int lo2, int hi2) {

        while (hi2 - lo2 + hi1 - lo1 > MIN_PARALLEL_SORT_SIZE) {
            int mi1, mi2;

            /*
             * The first part must be larger.
             */
            if (hi1 - lo1 < hi2 - lo2) {

                /*
                 * Find the median of the larger part.
                 */
                mi2 = (lo2 + hi2) >>> 1;
                mi1 = hi1;
                int key = src[mi2];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo1; mi0 < mi1; ) {
                    int mid = (mi0 + mi1) >>> 1;

                    if (key >= src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi1 = mid;
                    }
                }

            } else {

                /*
                 * Find the median of the larger part.
                 */
                mi1 = (lo1 + hi1) >>> 1;
                mi2 = hi2;
                int key = src[mi1];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo2; mi0 < mi2; ) {
                    int mid = (mi0 + mi2) >>> 1;

                    if (key > src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi2 = mid;
                    }
                }
            }

            /*
             * Merge the second parts in parallel.
             */
            merger.fork(k + mi2 - lo2 + mi1 - lo1, mi1, hi1, mi2, hi2);

            /*
             * Iterate along the first parts.
             */
            hi1 = mi1;
            hi2 = mi2;
        }

        /*
         * Merge the small parts sequentially.
         */
        mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
    }

    /**
     * Merges the sorted parts sequentially.
     *
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(int[] dst, int k,
            int[] src, int lo1, int hi1, int lo2, int hi2) {

        if (lo1 < hi1 && lo2 < hi2 && src[hi1 - 1] > src[lo2]) {
            if (src[hi1 - 1] < src[hi2 - 1]) {
                do {
                    int next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1);
            } else if (src[hi1 - 1] > src[hi2 - 1]) {
                do {
                    int next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo2 < hi2);
            } else {
                do {
                    int next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1 && lo2 < hi2);
            }
        }

        /*
         * Copy the tail of the left and right parts.
         */
        System.arraycopy(src, lo1, dst, k, hi1 - lo1);
        System.arraycopy(src, lo2, dst, k + hi1 - lo1, hi2 - lo2);
    }

    /**
     * Tries to sort the specified range of the array
     * using LSD (The Least Significant Digit) Radix sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryRadixSort(IntSorter sorter, int[] a, int low, int high) {
        int[] b; int offset = low, size = high - low;

        /*
         * Allocate additional buffer.
         */
        if (sorter != null && (b = sorter.b) != null) {
            offset = sorter.offset;
        } else if ((b = tryAllocateInt(size)) == null) {
            return false;
        }
        int start = low - offset;
        int last = high - offset;

        /*
         * Count the number of all digits.
         */
        int[] count1 = new int[1 << 11];
        int[] count2 = new int[1 << 11];
        int[] count3 = new int[1 << 10];

        for (int i = low; i < high; ++i) {
            ++count1[digit(a[i],  0)];
            ++count2[digit(a[i], 11)];
            ++count3[digit(a[i])];
        }
        boolean back;

        /*
         * Process the 1-st digit.
         */
        if (back = scanDigit(count1, size, low)) {
            for (int i = high; i > low; ) {
                b[--count1[digit(a[--i], 0)] - offset] = a[i];
            }
        }

        /*
         * Process the 2-nd digit.
         */
        if (scanDigit(count2, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count2[digit(a[--i], 11)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count2[digit(b[--i], 11)]] = b[i];
                }
            }
        }

        /*
         * Process the 3-rd digit.
         */
        if (scanDigit(count3, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count3[digit(a[--i])] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count3[digit(b[--i])]] = b[i];
                }
            }
        }

        /*
         * Copy the buffer to original array,
         * if we process ood number of digits.
         */
        if (back) {
            System.arraycopy(b, start, a, low, size);
        }
        return true;
    }

    /**
     * Extracts the digit from the given value:
     * shifts the value to the right, then sets
     * the bitmask.
     *
     * @param x the given value to extract the digit from
     * @param shift the number of bits to the right shift
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(int x, int shift) {
        return (x >> shift) & 0x7FF;
    }

    private static final int SIGN_32_BIT = 1 << 31;

    /**
     * Extracts the most left digit from the given value,
     * flips the sign bit.
     *
     * @param x the given value to extract the digit from
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(int x) {
        return (x ^ SIGN_32_BIT) >>> 22;
    }

    /**
     * Sorts the specified range of the array using heap sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void heapSort(int[] a, int low, int high) {
        for (int k = (low + high) >>> 1; k > low; ) {
            pushDown(a, --k, a[k], low, high);
        }
        while (--high > low) {
            int max = a[low];
            pushDown(a, low, a[high], low, high);
            a[high] = max;
        }
    }

    /**
     * Pushes specified element down during heap sort.
     *
     * @param a the given array
     * @param p the start index
     * @param value the given element
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    private static void pushDown(int[] a, int p, int value, int low, int high) {
        for (int k ;; a[p] = a[p = k]) {
            k = (p << 1) - low + 2; // Index of the right child

            if (k > high || k < 0) {
                break;
            }
            if (k == high || a[k] < a[k - 1]) {
                --k;
            }
            if (a[k] <= value) {
                break;
            }
        }
        a[p] = value;
    }

    /**
     * Implementation of parallel sorting.
     */
    private static final class IntSorter extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final int[] a, b;
        private final int low, high, offset, depth;

        private IntSorter(int[] a, int parallelism, int low, int high) {
            this.a = a;
            this.low = low;
            this.high = high;
            this.offset = low;
            this.b = tryAllocateInt(high - low);
            this.depth = b == null ? 0 : ((parallelism >> 6) + 2) * (-2);
        }

        private IntSorter(IntSorter parent,
                int[] a, int[] b, int low, int high, int offset, int depth) {
            super(parent);
            this.a = a;
            this.b = b;
            this.low = low;
            this.high = high;
            this.offset = offset;
            this.depth = depth;
        }

        @Override
        public void compute() {
            if (depth < 0) {
                setPendingCount(2);
                int mid = (low + high) >>> 1;
                new IntSorter(this, b, a, low, mid, offset, depth + 1).fork();
                new IntSorter(this, b, a, mid, high, offset, depth + 1).compute();
            } else {
                sort(this, a, depth, low, high);
            }
            tryComplete();
        }

        @Override
        public void onCompletion(CountedCompleter<?> caller) {
            if (depth < 0) {
                int mid = (low + high) >>> 1;
                boolean src = (depth & 1) == 0;

                new IntMerger(null,
                    a,
                    src ? low : low - offset,
                    b,
                    src ? low - offset : low,
                    src ? mid - offset : mid,
                    src ? mid - offset : mid,
                    src ? high - offset : high
                ).invoke();
            }
        }

        private void fork(int depth, int low, int high) {
            if (high - low < MIN_PARALLEL_SORT_SIZE) {
                sort(null, a, depth, low, high);
            } else {
                addToPendingCount(1);
                new IntSorter(this, a, b, low, high, offset, depth).fork();
            }
        }
    }

    /**
     * Implementation of parallel merging.
     */
    private static final class IntMerger extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final int[] dst, src;
        private final int k, lo1, hi1, lo2, hi2;

        private IntMerger(IntMerger parent, int[] dst, int k,
                int[] src, int lo1, int hi1, int lo2, int hi2) {
            super(parent);
            this.dst = dst;
            this.k = k;
            this.src = src;
            this.lo1 = lo1;
            this.hi1 = hi1;
            this.lo2 = lo2;
            this.hi2 = hi2;
        }

        @Override
        public void compute() {
            mergeParts(this, dst, k, src, lo1, hi1, lo2, hi2);
            propagateCompletion();
        }

        private void fork(int k, int lo1, int hi1, int lo2, int hi2) {
            addToPendingCount(1);
            new IntMerger(this, dst, k, src, lo1, hi1, lo2, hi2).fork();
        }
    }

    /**
     * Tries to allocate additional int buffer.
     *
     * @param size the size of requested buffer
     * @return {@code null} if requested buffer is too big or
     *         there is no enough memory, otherwise created buffer
     */
    private static int[] tryAllocateInt(int size) {
        try {
            return size > MAX_32_BUFFER_SIZE ? null :
                (int[]) U.allocateUninitializedArray(int.class, size);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

// #[long]

    /**
     * Sorts the specified range of the array using parallel merge
     * sort and/or Dual-Pivot Quicksort.<p>
     *
     * To balance the faster splitting and parallelism of merge sort
     * with the faster element partitioning of Quicksort, ranges are
     * subdivided in tiers such that, if there is enough parallelism,
     * the four-way parallel merge is started, still ensuring enough
     * parallelism to process the partitions.
     *
     * @param a the array to be sorted
     * @param parallelism the parallelism level
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(long[] a, int parallelism, int low, int high) {
        if (parallelism > 1 && high - low > MIN_PARALLEL_SORT_SIZE) {
            new LongSorter(a, parallelism, low, high).invoke();
        } else {
            sort(null, a, 0, low, high);
        }
    }

    /**
     * Sorts the specified range of the array using Dual-Pivot Quicksort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param bits the combination of recursion depth and bit flag, where
     *        the right bit "0" indicates that range is the leftmost part
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(LongSorter sorter, long[] a, int bits, int low, int high) {
        while (true) {
            int size = high - low;

            /*
             * Check trivial cases.
             */
            if (size < 2) {
                return;
            }

            /*
             * Run adaptive mixed insertion sort on small non-leftmost parts.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits && (bits & 1) > 0) {
                sort(long.class, a, Unsafe.ARRAY_LONG_BASE_OFFSET,
                    low, high, DualPivotQuicksort::mixedInsertionSort);
                return;
            }

            /*
             * Invoke adaptive insertion sort on the small leftmost part.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits * 3) {
                sort(long.class, a, Unsafe.ARRAY_LONG_BASE_OFFSET,
                    low, high, DualPivotQuicksort::insertionSort);
                return;
            }

            /*
             * Try merging sort on large part.
             */
            if (size > MIN_MERGING_SORT_SIZE * bits
                    && tryMergingSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Divide the given array into the golden ratio using
             * an inexpensive approximation to select five sample
             * elements and determine pivots.
             */
            int step = (size >> 2) + (size >> 3) + (size >> 7);

            /*
             * Five elements around (and including) the central element
             * will be used for pivot selection as described below. The
             * unequal choice of spacing these elements was empirically
             * determined to work well on a wide variety of many inputs.
             *
             * Choose the first and fifth of the elements as the pivots
             * for partitioning with two pivots. The third element will
             * be the pivot for partitioning with one pivot.
             */
            int e1 = low + step;
            int e5 = high - step;
            int e3 = (e1 + e5) >>> 1;
            int e2 = (e1 + e3) >>> 1;
            int e4 = (e3 + e5) >>> 1;

            /*
             * Check if part is large and contains random
             * data, taking into account parallel context.
             */
            boolean isLargeRandom = USE_RADIX_SORT &&
                size > MIN_RADIX_SORT_SIZE && (sorter == null || bits > 0) &&
                (a[e1] > a[e2] || a[e2] > a[e3] || a[e3] > a[e4] || a[e4] > a[e5]);

            /*
             * Sort these elements in-place by the combination
             * of 4-element sorting network and insertion sort.
             *
             *  1  ---------o---------------o-----------------
             *              |               |
             *  2  ---------|-------o-------o-------o---------
             *              |       |               |
             *  4  ---------o-------|-------o-------o---------
             *                      |       |
             *  5  -----------------o-------o-----------------
             */
            if (a[e1] > a[e4]) { long t = a[e1]; a[e1] = a[e4]; a[e4] = t; }
            if (a[e2] > a[e5]) { long t = a[e2]; a[e2] = a[e5]; a[e5] = t; }
            if (a[e1] > a[e2]) { long t = a[e1]; a[e1] = a[e2]; a[e2] = t; }
            if (a[e4] > a[e5]) { long t = a[e4]; a[e4] = a[e5]; a[e5] = t; }
            if (a[e2] > a[e4]) { long t = a[e2]; a[e2] = a[e4]; a[e4] = t; }

            /*
             * Insert the third element.
             */
            if (a[e3] < a[e2]) {
                long ae3 = a[e3]; a[e3] = a[e2];

                if (ae3 < a[e1]) {
                    a[e2] = a[e1]; a[e1] = ae3;
                } else {
                    a[e2] = ae3;
                }
            } else if (a[e3] > a[e4]) {
                long ae3 = a[e3]; a[e3] = a[e4];

                if (ae3 > a[e5]) {
                    a[e4] = a[e5]; a[e5] = ae3;
                } else {
                    a[e4] = ae3;
                }
            }

            /*
             * Try Radix sort on large fully random data.
             */
            if (isLargeRandom
                    && a[e1] < a[e2] && a[e2] < a[e4] && a[e4] < a[e5]
                    && tryRadixSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Switch to heap sort to avoid quadratic time.
             */
            if ((bits += 2) > MAX_RECURSION_DEPTH) {
                heapSort(a, low, high);
                return;
            }

            int[] indices; // Indices define the parts after partitioning

            /*
             * Partitioning with two pivots on array of fully random elements.
             */
            if (a[e1] < a[e2] && a[e2] < a[e3] && a[e3] < a[e4] && a[e4] < a[e5]) {

                indices = partition(long.class, a, Unsafe.ARRAY_LONG_BASE_OFFSET,
                    low, high, e1, e5, DualPivotQuicksort::partitionWithTwoPivots);

                /*
                 * Sort non-left parts recursively (possibly in parallel),
                 * excluding known pivots.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[0] + 1, indices[1]);
                    sort(null, a, bits | 1, indices[1] + 1, high);
                } else {
                    sorter.fork(bits | 1, indices[0] + 1, indices[1]);
                    sorter.fork(bits | 1, indices[1] + 1, high);
                }

            } else { // Partitioning with one pivot

                indices = partition(long.class, a, Unsafe.ARRAY_LONG_BASE_OFFSET,
                    low, high, e3, e3, DualPivotQuicksort::partitionWithOnePivot);

                /*
                 * Sort the right part (possibly in parallel), excluding
                 * known pivot. All elements from the central part are
                 * equal and therefore already sorted.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[1], high);
                } else {
                    sorter.fork(bits | 1, indices[1], high);
                }
            }
            high = indices[0]; // Iterate along the left part
        }
    }

    /**
     * Partitions the specified range of the array using two given pivots.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the first pivot
     * @param pivotIndex2 the index of the second pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithTwoPivots(
            long[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * Pointers to the left and right parts.
         */
        int lower = low;
        int upper = --high;

        /*
         * The pivots are inexpensive approximation of tertiles.
         * Note, that pivot1 < pivot2.
         */
        long pivot1 = a[pivotIndex1];
        long pivot2 = a[pivotIndex2];

        /*
         * The first and the last elements to be sorted are moved
         * to the locations formerly occupied by the pivots. When
         * partitioning is completed, the pivots are swapped back
         * into their final positions, and excluded from the next
         * subsequent sorting.
         */
        a[pivotIndex1] = a[lower];
        a[pivotIndex2] = a[upper];

        /*
         * Skip elements, which are less or greater than the pivots.
         */
        while (a[++lower] < pivot1);
        while (a[--upper] > pivot2);

        /*
         * Backward 3-interval partitioning
         *
         *     left part                        central part          right part
         * +---------------+-----------+--------------------------+---------------+
         * |  ai < pivot1  |     ?     |  pivot1 <= ai <= pivot2  |  ai > pivot2  |
         * +---------------+-----------+--------------------------+---------------+
         *                ^           ^                            ^
         *                |           |                            |
         *              lower         k                          upper
         *
         * Pointer k is the last index of ?-part
         * Pointer lower is the last index of the left part
         * Pointer upper is the first index of the right part
         */
        for (int unused = --lower, k = ++upper; --k > lower; ) {
            long ak = a[k];

            if (ak > pivot2) { // Move a[k] to the right part
                a[k] = a[--upper];
                a[upper] = ak;
            } else if (ak < pivot1) { // Move a[k] to the left part
                /*
                 * Set the first pivot as the sentinel.
                 */
                a[k] = pivot1;

                while (a[++lower] < pivot1);

                if (a[lower] > pivot2) {
                    a[k] = a[--upper];
                    a[upper] = a[lower];
                } else {
                    a[k] = a[lower];
                }
                a[lower] = ak;
            }
        }

        /*
         * Swap the pivots into their final positions.
         */
        a[low]  = a[lower]; a[lower] = pivot1;
        a[high] = a[upper]; a[upper] = pivot2;

        return new int[] { lower, upper };
    }

    /**
     * Partitions the specified range of the array using one given pivot.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the single pivot
     * @param pivotIndex2 the index of the single pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithOnePivot(
            long[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * The pivot is inexpensive approximation of the median.
         */
        long pivot = a[pivotIndex1];

        /*
         * Dutch National Flag partitioning
         *
         *     left part     central part                right part
         * +--------------+---------------+-----------+--------------+
         * |  ai < pivot  |  ai == pivot  |     ?     |  ai > pivot  |
         * +--------------+---------------+-----------+--------------+
         *                 ^               ^           ^
         *                 |               |           |
         *                low              k          high
         *
         * Pointer k is the first index of ?-part
         * Pointer low is the first index of the central part
         * Pointer high is the first index of the right part
         */
        for (int k = low; k < high; ++k) {
            long ak = a[k];

            if (ak != pivot) {
                a[k] = pivot;

                if (ak < pivot) { // Move a[k] to the left part
                    a[low++] = ak;
                } else { // ak > pivot - Move a[k] to the right part
                    while (a[--high] > pivot);

                    if (a[high] < pivot) {
                        a[low++] = a[high];
                    }
                    a[high] = ak;
                }
            }
        }

        return new int[] { low, high };
    }

    /**
     * Sorts the specified range of the array using mixed insertion sort.<p>
     *
     * Mixed insertion sort is combination of pin insertion sort
     * and pair insertion sort.<p>
     *
     * In the context of Dual-Pivot Quicksort, the pivot element
     * from the left part plays the role of sentinel, because it
     * is less than any elements from the given part. Therefore,
     * expensive check of the left range can be skipped on each
     * iteration unless it is the leftmost call.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void mixedInsertionSort(long[] a, int low, int high) {
        /*
         * Split the array for pin and pair insertion sorts.
         */
        int end = high - ((high - low) * 3 >> 3 << 1);

        /*
         * Start with pin insertion sort.
         */
        for (int i, p = high; ++low < end; ) {
            long ai = a[i = low], pin = a[--p];

            /*
             * Swap larger element with pin.
             */
            if (ai > pin) {
                ai = pin;
                a[p] = a[i];
            }

            /*
             * Insert element into sorted part.
             */
            while (ai < a[i - 1]) {
                a[i] = a[--i];
            }
            a[i] = ai;
        }

        /*
         * Finish with pair insertion sort.
         */
        for (int i; low < high; ++low) {
            long a1 = a[i = low], a2 = a[++low];

            /*
             * Insert two elements per iteration: at first, insert the
             * larger element and then insert the smaller element, but
             * from the position where the larger element was inserted.
             */
            if (a1 > a2) {

                while (a1 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a1;

                while (a2 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a2;

            } else if (a1 < a[i - 1]) {

                while (a2 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a2;

                while (a1 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a1;
            }
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(long[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            long ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Tries to sort the specified range of the array using merging sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryMergingSort(LongSorter sorter, long[] a, int low, int high) {
        /*
         * The element run[i] holds the start index
         * of i-th sequence in non-descending order.
         */
        int count = 1;
        int[] run = null;

        /*
         * Identify all possible runs.
         */
        for (int k = low + 1, last = low; k < high; ) {
            /*
             * Find the next run.
             */
            if (a[k - 1] < a[k]) {

                // Identify ascending sequence
                while (++k < high && a[k - 1] <= a[k]);

            } else if (a[k - 1] > a[k]) {

                // Identify descending sequence
                while (++k < high && a[k - 1] >= a[k]);

                // Reverse into ascending order
                for (int i = last - 1, j = k; ++i < --j && a[i] > a[j]; ) {
                    long ai = a[i]; a[i] = a[j]; a[j] = ai;
                }

                // Check the next sequence
                if (k < high && a[k - 1] < a[k]) {
                    continue;
                }

            } else { // Identify constant sequence

                for (long ak = a[k]; ++k < high && ak == a[k]; );

                // Check the next sequence
                if (k < high) {
                    continue;
                }
            }

            /*
             * Process the current run.
             */
            if (run == null) {

                if (k == high) {
                    /*
                     * Array is monotonous sequence
                     * and therefore already sorted.
                     */
                    return true;
                }
                run = new int[Math.min((high - low) >> 6, MAX_RUN_CAPACITY) | 8];
                run[0] = low;

            } else if (a[last - 1] > a[last]) { // Start the new run

                if (k - low < count * MIN_RUN_SIZE) {
                    /*
                     * Terminate the scanning,
                     * if the runs are too small.
                     */
                    return false;
                }

                if (++count == run.length) {
                    /*
                     * Array is not highly structured.
                     */
                    return false;
                }
            }

            /*
             * Save the current run.
             */
            run[count] = (last = k);

            /*
             * Check the single element at the end.
             */
            if (++k == high) {
                --k;
            }
        }

        /*
         * Merge all runs.
         */
        if (count > 1) {
            long[] b; int offset = low;

            if (sorter != null && (b = sorter.b) != null) {
                offset = sorter.offset;
            } else if ((b = tryAllocateLong(high - low)) == null) {
                return false;
            }
            mergeRuns(sorter, a, b, offset, true, run, 0, count);
        }
        return true;
    }

    /**
     * Merges the specified runs.
     *
     * @param sorter the parallel context
     * @param a the source array
     * @param b the buffer for merging
     * @param offset the start index in the source, inclusive
     * @param aim whether destination of merging is source array
     * @param run the start indexes of the runs, inclusive
     * @param lo the start index of the first run, inclusive
     * @param hi the start index of the last run, inclusive
     */
    private static void mergeRuns(LongSorter sorter, long[] a, long[] b, int offset,
            boolean aim, int[] run, int lo, int hi) {

        if (hi - lo == 1) {
            if (!aim) {
                System.arraycopy(a, run[lo], b, run[lo] - offset, run[hi] - run[lo]);
            }
            return;
        }

        /*
         * Split the array into two approximately equal parts.
         */
        int mi = lo, key = (run[lo] + run[hi]) >>> 1;
        while (run[++mi + 1] <= key);

        /*
         * Merge the runs of all parts.
         */
        mergeRuns(sorter, a, b, offset, !aim, run, lo, mi);
        mergeRuns(sorter, a, b, offset, !aim, run, mi, hi);

        long[] dst = aim ? a : b;
        long[] src = aim ? b : a;

        int k  = !aim ? run[lo] - offset : run[lo];
        int lo1 = aim ? run[lo] - offset : run[lo];
        int hi1 = aim ? run[mi] - offset : run[mi];
        int lo2 = aim ? run[mi] - offset : run[mi];
        int hi2 = aim ? run[hi] - offset : run[hi];

        /*
         * Merge the left and right parts.
         */
        if (hi2 - lo1 > MIN_PARALLEL_SORT_SIZE && sorter != null) {
            new LongMerger(null, dst, k, src, lo1, hi1, lo2, hi2).invoke();
        } else {
            mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
        }
    }

    /**
     * Merges the sorted parts in parallel.
     *
     * @param merger the parallel context
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(LongMerger merger, long[] dst, int k,
            long[] src, int lo1, int hi1, int lo2, int hi2) {

        while (hi2 - lo2 + hi1 - lo1 > MIN_PARALLEL_SORT_SIZE) {
            int mi1, mi2;

            /*
             * The first part must be larger.
             */
            if (hi1 - lo1 < hi2 - lo2) {

                /*
                 * Find the median of the larger part.
                 */
                mi2 = (lo2 + hi2) >>> 1;
                mi1 = hi1;
                long key = src[mi2];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo1; mi0 < mi1; ) {
                    int mid = (mi0 + mi1) >>> 1;

                    if (key >= src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi1 = mid;
                    }
                }

            } else {

                /*
                 * Find the median of the larger part.
                 */
                mi1 = (lo1 + hi1) >>> 1;
                mi2 = hi2;
                long key = src[mi1];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo2; mi0 < mi2; ) {
                    int mid = (mi0 + mi2) >>> 1;

                    if (key > src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi2 = mid;
                    }
                }
            }

            /*
             * Merge the second parts in parallel.
             */
            merger.fork(k + mi2 - lo2 + mi1 - lo1, mi1, hi1, mi2, hi2);

            /*
             * Iterate along the first parts.
             */
            hi1 = mi1;
            hi2 = mi2;
        }

        /*
         * Merge the small parts sequentially.
         */
        mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
    }

    /**
     * Merges the sorted parts sequentially.
     *
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(long[] dst, int k,
            long[] src, int lo1, int hi1, int lo2, int hi2) {

        if (lo1 < hi1 && lo2 < hi2 && src[hi1 - 1] > src[lo2]) {
            if (src[hi1 - 1] < src[hi2 - 1]) {
                do {
                    long next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1);
            } else if (src[hi1 - 1] > src[hi2 - 1]) {
                do {
                    long next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo2 < hi2);
            } else {
                do {
                    long next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1 && lo2 < hi2);
            }
        }

        /*
         * Copy the tail of the left and right parts.
         */
        System.arraycopy(src, lo1, dst, k, hi1 - lo1);
        System.arraycopy(src, lo2, dst, k + hi1 - lo1, hi2 - lo2);
    }

    /**
     * Tries to sort the specified range of the array
     * using LSD (The Least Significant Digit) Radix sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryRadixSort(LongSorter sorter, long[] a, int low, int high) {
        long[] b; int offset = low, size = high - low;

        /*
         * Allocate additional buffer.
         */
        if (sorter != null && (b = sorter.b) != null) {
            offset = sorter.offset;
        } else if ((b = tryAllocateLong(size)) == null) {
            return false;
        }
        int start = low - offset;
        int last = high - offset;

        /*
         * Count the number of all digits.
         */
        int[] count1 = new int[1 <<  9];
        int[] count2 = new int[1 <<  9];
        int[] count3 = new int[1 <<  9];
        int[] count4 = new int[1 <<  9];
        int[] count5 = new int[1 <<  9];
        int[] count6 = new int[1 <<  9];
        int[] count7 = new int[1 << 10];

        for (int i = low; i < high; ++i) {
            ++count1[digit(a[i],  0)];
            ++count2[digit(a[i],  9)];
            ++count3[digit(a[i], 18)];
            ++count4[digit(a[i], 27)];
            ++count5[digit(a[i], 36)];
            ++count6[digit(a[i], 45)];
            ++count7[digit(a[i])];
        }
        boolean back;

        /*
         * Process the 1-st digit.
         */
        if (back = scanDigit(count1, size, low)) {
            for (int i = high; i > low; ) {
                b[--count1[digit(a[--i], 0)] - offset] = a[i];
            }
        }

        /*
         * Process the 2-nd digit.
         */
        if (scanDigit(count2, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count2[digit(a[--i], 9)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count2[digit(b[--i], 9)]] = b[i];
                }
            }
        }

        /*
         * Process the 3-rd digit.
         */
        if (scanDigit(count3, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count3[digit(a[--i], 18)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count3[digit(b[--i], 18)]] = b[i];
                }
            }
        }

        /*
         * Process the 4-th digit.
         */
        if (scanDigit(count4, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count4[digit(a[--i], 27)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count4[digit(b[--i], 27)]] = b[i];
                }
            }
        }

        /*
         * Process the 5-th digit.
         */
        if (scanDigit(count5, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count5[digit(a[--i], 36)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count5[digit(b[--i], 36)]] = b[i];
                }
            }
        }

        /*
         * Process the 6-th digit.
         */
        if (scanDigit(count6, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count6[digit(a[--i], 45)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count6[digit(b[--i], 45)]] = b[i];
                }
            }
        }

        /*
         * Process the 7-th digit.
         */
        if (scanDigit(count7, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count7[digit(a[--i])] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count7[digit(b[--i])]] = b[i];
                }
            }
        }

        /*
         * Copy the buffer to original array,
         * if we process ood number of digits.
         */
        if (back) {
            System.arraycopy(b, start, a, low, size);
        }
        return true;
    }

    /**
     * Extracts the digit from the given value:
     * shifts the value to the right, then sets
     * the bitmask.
     *
     * @param x the given value to extract the digit from
     * @param shift the number of bits to the right shift
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(long x, int shift) {
        return (int) ((x >> shift) & 0x1FF);
    }

    private static final long SIGN_64_BIT = 1L << 63;

    /**
     * Extracts the most left digit from the given value,
     * flips the sign bit.
     *
     * @param x the given value to extract the digit from
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(long x) {
        return (int) ((x ^ SIGN_64_BIT) >>> 54);
    }

    /**
     * Sorts the specified range of the array using heap sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void heapSort(long[] a, int low, int high) {
        for (int k = (low + high) >>> 1; k > low; ) {
            pushDown(a, --k, a[k], low, high);
        }
        while (--high > low) {
            long max = a[low];
            pushDown(a, low, a[high], low, high);
            a[high] = max;
        }
    }

    /**
     * Pushes specified element down during heap sort.
     *
     * @param a the given array
     * @param p the start index
     * @param value the given element
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    private static void pushDown(long[] a, int p, long value, int low, int high) {
        for (int k ;; a[p] = a[p = k]) {
            k = (p << 1) - low + 2; // Index of the right child

            if (k > high || k < 0) {
                break;
            }
            if (k == high || a[k] < a[k - 1]) {
                --k;
            }
            if (a[k] <= value) {
                break;
            }
        }
        a[p] = value;
    }

    /**
     * Implementation of parallel sorting.
     */
    private static final class LongSorter extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final long[] a, b;
        private final int low, high, offset, depth;

        private LongSorter(long[] a, int parallelism, int low, int high) {
            this.a = a;
            this.low = low;
            this.high = high;
            this.offset = low;
            this.b = tryAllocateLong(high - low);
            this.depth = b == null ? 0 : ((parallelism >> 6) + 2) * (-2);
        }

        private LongSorter(LongSorter parent,
                long[] a, long[] b, int low, int high, int offset, int depth) {
            super(parent);
            this.a = a;
            this.b = b;
            this.low = low;
            this.high = high;
            this.offset = offset;
            this.depth = depth;
        }

        @Override
        public void compute() {
            if (depth < 0) {
                setPendingCount(2);
                int mid = (low + high) >>> 1;
                new LongSorter(this, b, a, low, mid, offset, depth + 1).fork();
                new LongSorter(this, b, a, mid, high, offset, depth + 1).compute();
            } else {
                sort(this, a, depth, low, high);
            }
            tryComplete();
        }

        @Override
        public void onCompletion(CountedCompleter<?> caller) {
            if (depth < 0) {
                int mid = (low + high) >>> 1;
                boolean src = (depth & 1) == 0;

                new LongMerger(null,
                    a,
                    src ? low : low - offset,
                    b,
                    src ? low - offset : low,
                    src ? mid - offset : mid,
                    src ? mid - offset : mid,
                    src ? high - offset : high
                ).invoke();
            }
        }

        private void fork(int depth, int low, int high) {
            if (high - low < MIN_PARALLEL_SORT_SIZE) {
                sort(null, a, depth, low, high);
            } else {
                addToPendingCount(1);
                new LongSorter(this, a, b, low, high, offset, depth).fork();
            }
        }
    }

    /**
     * Implementation of parallel merging.
     */
    private static final class LongMerger extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final long[] dst, src;
        private final int k, lo1, hi1, lo2, hi2;

        private LongMerger(LongMerger parent, long[] dst, int k,
                long[] src, int lo1, int hi1, int lo2, int hi2) {
            super(parent);
            this.dst = dst;
            this.k = k;
            this.src = src;
            this.lo1 = lo1;
            this.hi1 = hi1;
            this.lo2 = lo2;
            this.hi2 = hi2;
        }

        @Override
        public void compute() {
            mergeParts(this, dst, k, src, lo1, hi1, lo2, hi2);
            propagateCompletion();
        }

        private void fork(int k, int lo1, int hi1, int lo2, int hi2) {
            addToPendingCount(1);
            new LongMerger(this, dst, k, src, lo1, hi1, lo2, hi2).fork();
        }
    }

    /**
     * Tries to allocate additional long buffer.
     *
     * @param size the size of requested buffer
     * @return {@code null} if requested buffer is too big or
     *         there is no enough memory, otherwise created buffer
     */
    private static long[] tryAllocateLong(int size) {
        try {
            return size > MAX_64_BUFFER_SIZE ? null :
                (long[]) U.allocateUninitializedArray(long.class, size);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

// #[byte]

    /**
     * Sorts the specified range of the array using insertion sort or counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(byte[] a, int low, int high) {
        if (high - low < MAX_INSERTION_SORT_SIZE) {
            insertionSort(a, low, high);
        } else {
            countingSort(a, low, high);
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(byte[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            byte ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Sorts the specified range of the array using counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void countingSort(byte[] a, int low, int high) {
        /*
         * Count the number of all values.
         */
        int[] count = new int[1 << 8];

        /*
         * Compute the histogram.
         */
        for (int i = high; i > low; ++count[a[--i] & 0xFF]);

        /*
         * Place values on their final positions.
         */
        for (byte value = Byte.MIN_VALUE; high > low; ) {
            while (count[--value & 0xFF] == 0);
            int num = count[value & 0xFF];

            do {
                a[--high] = value;
            } while (--num > 0);
        }
    }

// #[char]

    /**
     * Sorts the specified range of the array using insertion sort or counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(char[] a, int low, int high) {
        if (high - low < MAX_INSERTION_SORT_SIZE) {
            insertionSort(a, low, high);
        } else {
            countingSort(a, low, high);
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(char[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            char ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Sorts the specified range of the array using counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void countingSort(char[] a, int low, int high) {
        int size = high - low;

        if (size > MIN_COUNTING_SORT_SIZE) {
            /*
             * Count the number of all values.
             */
            int[] count = new int[1 << 16];

            /*
             * Compute the histogram.
             */
            for (int i = high; i > low; ++count[a[--i]]);

            /*
             * Place values on their final positions.
             */
            for (char value = Character.MIN_VALUE; low < high; ) {
                while (count[--value] == 0);
                int num = count[value];

                do {
                    a[--high] = value;
                } while (--num > 0);
            }

        } else {

            /*
             * Allocate additional buffer.
             */
            char[] b = new char[size];

            /*
             * Count the number of all digits.
             */
            int[] count1 = new int[1 << 8];
            int[] count2 = new int[1 << 8];

            for (int i = low; i < high; ++i) {
                ++count1[a[i] & 0xFF];
                ++count2[a[i] >>> 8 ];
            }
            boolean back;

            /*
             * Process the 1-st digit.
             */
            if (back = scanDigit(count1, size, low)) {
                for (int i = high; i > low; ) {
                    b[--count1[a[--i] & 0xFF] - low] = a[i];
                }
            }

            /*
             * Process the 2-nd digit.
             */
            if (scanDigit(count2, size, low)) {
                if (back = !back) {
                    for (int i = high; i > low; ) {
                        b[--count2[a[--i] >>> 8] - low] = a[i];
                    }
                } else {
                    for (int i = size; i > 0; ) {
                        a[--count2[b[--i] >>> 8]] = b[i];
                    }
                }
            }

            /*
             * Copy the buffer to original array,
             * if we process ood number of digits.
             */
            if (back) {
                System.arraycopy(b, 0, a, low, size);
            }
        }
    }

// #[short]

    /**
     * Sorts the specified range of the array using insertion sort or counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(short[] a, int low, int high) {
        if (high - low < MAX_INSERTION_SORT_SIZE) {
            insertionSort(a, low, high);
        } else {
            countingSort(a, low, high);
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(short[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            short ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Sorts the specified range of the array using counting sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void countingSort(short[] a, int low, int high) {
        int size = high - low;

        if (size > MIN_COUNTING_SORT_SIZE) {
            /*
             * Count the number of all values.
             */
            int[] count = new int[1 << 16];

            /*
             * Compute the histogram.
             */
            for (int i = high; i > low; ++count[a[--i] & 0xFFFF]);

            /*
             * Place values on their final positions.
             */
            for (short value = Short.MIN_VALUE; low < high; ) {
                while (count[--value & 0xFFFF] == 0);
                int num = count[value & 0xFFFF];

                do {
                    a[--high] = value;
                } while (--num > 0);
            }

        } else {

            /*
             * Allocate additional buffer.
             */
            short[] b = new short[size];

            /*
             * Count the number of all digits.
             */
            int[] count1 = new int[1 << 8];
            int[] count2 = new int[1 << 8];

            for (int i = low; i < high; ++i) {
                ++count1[a[i]      & 0xFF       ];
                ++count2[a[i] >> 8 & 0xFF ^ 0x80]; // Flip the sign bit
            }
            boolean back;

            /*
             * Process the 1-st digit.
             */
            if (back = scanDigit(count1, size, low)) {
                for (int i = high; i > low; ) {
                    b[--count1[a[--i] & 0xFF] - low] = a[i];
                }
            }

            /*
             * Process the 2-nd digit.
             */
            if (scanDigit(count2, size, low)) {
                if (back = !back) {
                    for (int i = high; i > low; ) {
                        b[--count2[a[--i] >> 8 & 0xFF ^ 0x80] - low] = a[i];
                    }
                } else {
                    for (int i = size; i > 0; ) {
                        a[--count2[b[--i] >> 8 & 0xFF ^ 0x80]] = b[i];
                    }
                }
            }

            /*
             * Copy the buffer to original array,
             * if we process ood number of digits.
             */
            if (back) {
                System.arraycopy(b, 0, a, low, size);
            }
        }
    }

// #[float]

    /**
     * The binary representation of float negative zero.
     */
    private static final int FLOAT_NEGATIVE_ZERO = Float.floatToRawIntBits(-0.0f);

    /**
     * Sorts the specified range of the array using parallel merge
     * sort and/or Dual-Pivot Quicksort.<p>
     *
     * To balance the faster splitting and parallelism of merge sort
     * with the faster element partitioning of Quicksort, ranges are
     * subdivided in tiers such that, if there is enough parallelism,
     * the four-way parallel merge is started, still ensuring enough
     * parallelism to process the partitions.
     *
     * @param a the array to be sorted
     * @param parallelism the parallelism level
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(float[] a, int parallelism, int low, int high) {
        /*
         * Phase 1. Count the number of negative zero -0.0,
         * turn them into positive zero, and move all NaNs
         * to the end of the array.
         */
        int negativeZeroCount = 0;

        for (int k = high; k > low; ) {
            float ak = a[--k];

            if (Float.floatToRawIntBits(ak) == FLOAT_NEGATIVE_ZERO) { // ak is -0.0
                negativeZeroCount++;
                a[k] = 0.0f;
            } else if (ak != ak) { // ak is Not-a-Number (NaN)
                a[k] = a[--high];
                a[high] = ak;
            }
        }

        /*
         * Phase 2. Sort everything except NaNs,
         * which are already in place.
         */
        if (parallelism > 1 && high - low > MIN_PARALLEL_SORT_SIZE) {
            new FloatSorter(a, parallelism, low, high).invoke();
        } else {
            sort(null, a, 0, low, high);
        }

        /*
         * Phase 3. Turn the required number of positive
         * zeros 0.0 back into negative zeros -0.0.
         */
        if (++negativeZeroCount == 1) {
            return;
        }

        /*
         * Find the position one less than
         * the index of the first zero.
         */
        while (low <= high) {
            int mid = (low + high) >>> 1;

            if (a[mid] < 0.0f) {
                low = mid + 1;
            } else {
                high = mid - 1;
            }
        }

        /*
         * Replace 0.0 by negative zeros -0.0.
         */
        while (--negativeZeroCount > 0) {
            a[++high] = -0.0f;
        }
    }

    /**
     * Sorts the specified range of the array using Dual-Pivot Quicksort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param bits the combination of recursion depth and bit flag, where
     *        the right bit "0" indicates that range is the leftmost part
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(FloatSorter sorter, float[] a, int bits, int low, int high) {
        while (true) {
            int size = high - low;

            /*
             * Check trivial cases.
             */
            if (size < 2) {
                return;
            }

            /*
             * Run adaptive mixed insertion sort on small non-leftmost parts.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits && (bits & 1) > 0) {
                sort(float.class, a, Unsafe.ARRAY_FLOAT_BASE_OFFSET,
                    low, high, DualPivotQuicksort::mixedInsertionSort);
                return;
            }

            /*
             * Invoke adaptive insertion sort on the small leftmost part.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits * 3) {
                sort(float.class, a, Unsafe.ARRAY_FLOAT_BASE_OFFSET,
                    low, high, DualPivotQuicksort::insertionSort);
                return;
            }

            /*
             * Try merging sort on large part.
             */
            if (size > MIN_MERGING_SORT_SIZE * bits
                    && tryMergingSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Divide the given array into the golden ratio using
             * an inexpensive approximation to select five sample
             * elements and determine pivots.
             */
            int step = (size >> 2) + (size >> 3) + (size >> 7);

            /*
             * Five elements around (and including) the central element
             * will be used for pivot selection as described below. The
             * unequal choice of spacing these elements was empirically
             * determined to work well on a wide variety of many inputs.
             *
             * Choose the first and fifth of the elements as the pivots
             * for partitioning with two pivots. The third element will
             * be the pivot for partitioning with one pivot.
             */
            int e1 = low + step;
            int e5 = high - step;
            int e3 = (e1 + e5) >>> 1;
            int e2 = (e1 + e3) >>> 1;
            int e4 = (e3 + e5) >>> 1;

            /*
             * Check if part is large and contains random
             * data, taking into account parallel context.
             */
            boolean isLargeRandom = USE_RADIX_SORT &&
                size > MIN_RADIX_SORT_SIZE && (sorter == null || bits > 0) &&
                (a[e1] > a[e2] || a[e2] > a[e3] || a[e3] > a[e4] || a[e4] > a[e5]);

            /*
             * Sort these elements in-place by the combination
             * of 4-element sorting network and insertion sort.
             *
             *  1  ---------o---------------o-----------------
             *              |               |
             *  2  ---------|-------o-------o-------o---------
             *              |       |               |
             *  4  ---------o-------|-------o-------o---------
             *                      |       |
             *  5  -----------------o-------o-----------------
             */
            if (a[e1] > a[e4]) { float t = a[e1]; a[e1] = a[e4]; a[e4] = t; }
            if (a[e2] > a[e5]) { float t = a[e2]; a[e2] = a[e5]; a[e5] = t; }
            if (a[e1] > a[e2]) { float t = a[e1]; a[e1] = a[e2]; a[e2] = t; }
            if (a[e4] > a[e5]) { float t = a[e4]; a[e4] = a[e5]; a[e5] = t; }
            if (a[e2] > a[e4]) { float t = a[e2]; a[e2] = a[e4]; a[e4] = t; }

            /*
             * Insert the third element.
             */
            if (a[e3] < a[e2]) {
                float ae3 = a[e3]; a[e3] = a[e2];

                if (ae3 < a[e1]) {
                    a[e2] = a[e1]; a[e1] = ae3;
                } else {
                    a[e2] = ae3;
                }
            } else if (a[e3] > a[e4]) {
                float ae3 = a[e3]; a[e3] = a[e4];

                if (ae3 > a[e5]) {
                    a[e4] = a[e5]; a[e5] = ae3;
                } else {
                    a[e4] = ae3;
                }
            }

            /*
             * Try Radix sort on large fully random data.
             */
            if (isLargeRandom
                    && a[e1] < a[e2] && a[e2] < a[e4] && a[e4] < a[e5]
                    && tryRadixSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Switch to heap sort to avoid quadratic time.
             */
            if ((bits += 2) > MAX_RECURSION_DEPTH) {
                heapSort(a, low, high);
                return;
            }

            int[] indices; // Indices define the parts after partitioning

            /*
             * Partitioning with two pivots on array of fully random elements.
             */
            if (a[e1] < a[e2] && a[e2] < a[e3] && a[e3] < a[e4] && a[e4] < a[e5]) {

                indices = partition(float.class, a, Unsafe.ARRAY_FLOAT_BASE_OFFSET,
                    low, high, e1, e5, DualPivotQuicksort::partitionWithTwoPivots);

                /*
                 * Sort non-left parts recursively (possibly in parallel),
                 * excluding known pivots.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[0] + 1, indices[1]);
                    sort(null, a, bits | 1, indices[1] + 1, high);
                } else {
                    sorter.fork(bits | 1, indices[0] + 1, indices[1]);
                    sorter.fork(bits | 1, indices[1] + 1, high);
                }

            } else { // Partitioning with one pivot

                indices = partition(float.class, a, Unsafe.ARRAY_FLOAT_BASE_OFFSET,
                    low, high, e3, e3, DualPivotQuicksort::partitionWithOnePivot);

                /*
                 * Sort the right part (possibly in parallel), excluding
                 * known pivot. All elements from the central part are
                 * equal and therefore already sorted.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[1], high);
                } else {
                    sorter.fork(bits | 1, indices[1], high);
                }
            }
            high = indices[0]; // Iterate along the left part
        }
    }

    /**
     * Partitions the specified range of the array using two given pivots.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the first pivot
     * @param pivotIndex2 the index of the second pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithTwoPivots(
            float[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * Pointers to the left and right parts.
         */
        int lower = low;
        int upper = --high;

        /*
         * The pivots are inexpensive approximation of tertiles.
         * Note, that pivot1 < pivot2.
         */
        float pivot1 = a[pivotIndex1];
        float pivot2 = a[pivotIndex2];

        /*
         * The first and the last elements to be sorted are moved
         * to the locations formerly occupied by the pivots. When
         * partitioning is completed, the pivots are swapped back
         * into their final positions, and excluded from the next
         * subsequent sorting.
         */
        a[pivotIndex1] = a[lower];
        a[pivotIndex2] = a[upper];

        /*
         * Skip elements, which are less or greater than the pivots.
         */
        while (a[++lower] < pivot1);
        while (a[--upper] > pivot2);

        /*
         * Backward 3-interval partitioning
         *
         *     left part                        central part          right part
         * +---------------+-----------+--------------------------+---------------+
         * |  ai < pivot1  |     ?     |  pivot1 <= ai <= pivot2  |  ai > pivot2  |
         * +---------------+-----------+--------------------------+---------------+
         *                ^           ^                            ^
         *                |           |                            |
         *              lower         k                          upper
         *
         * Pointer k is the last index of ?-part
         * Pointer lower is the last index of the left part
         * Pointer upper is the first index of the right part
         */
        for (int unused = --lower, k = ++upper; --k > lower; ) {
            float ak = a[k];

            if (ak > pivot2) { // Move a[k] to the right part
                a[k] = a[--upper];
                a[upper] = ak;
            } else if (ak < pivot1) { // Move a[k] to the left part
                /*
                 * Set the first pivot as the sentinel.
                 */
                a[k] = pivot1;

                while (a[++lower] < pivot1);

                if (a[lower] > pivot2) {
                    a[k] = a[--upper];
                    a[upper] = a[lower];
                } else {
                    a[k] = a[lower];
                }
                a[lower] = ak;
            }
        }

        /*
         * Swap the pivots into their final positions.
         */
        a[low]  = a[lower]; a[lower] = pivot1;
        a[high] = a[upper]; a[upper] = pivot2;

        return new int[] { lower, upper };
    }

    /**
     * Partitions the specified range of the array using one given pivot.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the single pivot
     * @param pivotIndex2 the index of the single pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithOnePivot(
            float[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * The pivot is inexpensive approximation of the median.
         */
        float pivot = a[pivotIndex1];

        /*
         * Dutch National Flag partitioning
         *
         *     left part     central part                right part
         * +--------------+---------------+-----------+--------------+
         * |  ai < pivot  |  ai == pivot  |     ?     |  ai > pivot  |
         * +--------------+---------------+-----------+--------------+
         *                 ^               ^           ^
         *                 |               |           |
         *                low              k          high
         *
         * Pointer k is the first index of ?-part
         * Pointer low is the first index of the central part
         * Pointer high is the first index of the right part
         */
        for (int k = low; k < high; ++k) {
            float ak = a[k];

            if (ak != pivot) {
                a[k] = pivot;

                if (ak < pivot) { // Move a[k] to the left part
                    a[low++] = ak;
                } else { // ak > pivot - Move a[k] to the right part
                    while (a[--high] > pivot);

                    if (a[high] < pivot) {
                        a[low++] = a[high];
                    }
                    a[high] = ak;
                }
            }
        }

        return new int[] { low, high };
    }

    /**
     * Sorts the specified range of the array using mixed insertion sort.<p>
     *
     * Mixed insertion sort is combination of pin insertion sort
     * and pair insertion sort.<p>
     *
     * In the context of Dual-Pivot Quicksort, the pivot element
     * from the left part plays the role of sentinel, because it
     * is less than any elements from the given part. Therefore,
     * expensive check of the left range can be skipped on each
     * iteration unless it is the leftmost call.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void mixedInsertionSort(float[] a, int low, int high) {
        /*
         * Split the array for pin and pair insertion sorts.
         */
        int end = high - ((high - low) * 3 >> 3 << 1);

        /*
         * Start with pin insertion sort.
         */
        for (int i, p = high; ++low < end; ) {
            float ai = a[i = low], pin = a[--p];

            /*
             * Swap larger element with pin.
             */
            if (ai > pin) {
                ai = pin;
                a[p] = a[i];
            }

            /*
             * Insert element into sorted part.
             */
            while (ai < a[i - 1]) {
                a[i] = a[--i];
            }
            a[i] = ai;
        }

        /*
         * Finish with pair insertion sort.
         */
        for (int i; low < high; ++low) {
            float a1 = a[i = low], a2 = a[++low];

            /*
             * Insert two elements per iteration: at first, insert the
             * larger element and then insert the smaller element, but
             * from the position where the larger element was inserted.
             */
            if (a1 > a2) {

                while (a1 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a1;

                while (a2 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a2;

            } else if (a1 < a[i - 1]) {

                while (a2 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a2;

                while (a1 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a1;
            }
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(float[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            float ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Tries to sort the specified range of the array using merging sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryMergingSort(FloatSorter sorter, float[] a, int low, int high) {
        /*
         * The element run[i] holds the start index
         * of i-th sequence in non-descending order.
         */
        int count = 1;
        int[] run = null;

        /*
         * Identify all possible runs.
         */
        for (int k = low + 1, last = low; k < high; ) {
            /*
             * Find the next run.
             */
            if (a[k - 1] < a[k]) {

                // Identify ascending sequence
                while (++k < high && a[k - 1] <= a[k]);

            } else if (a[k - 1] > a[k]) {

                // Identify descending sequence
                while (++k < high && a[k - 1] >= a[k]);

                // Reverse into ascending order
                for (int i = last - 1, j = k; ++i < --j && a[i] > a[j]; ) {
                    float ai = a[i]; a[i] = a[j]; a[j] = ai;
                }

                // Check the next sequence
                if (k < high && a[k - 1] < a[k]) {
                    continue;
                }

            } else { // Identify constant sequence

                for (float ak = a[k]; ++k < high && ak == a[k]; );

                // Check the next sequence
                if (k < high) {
                    continue;
                }
            }

            /*
             * Process the current run.
             */
            if (run == null) {

                if (k == high) {
                    /*
                     * Array is monotonous sequence
                     * and therefore already sorted.
                     */
                    return true;
                }
                run = new int[Math.min((high - low) >> 6, MAX_RUN_CAPACITY) | 8];
                run[0] = low;

            } else if (a[last - 1] > a[last]) { // Start the new run

                if (k - low < count * MIN_RUN_SIZE) {
                    /*
                     * Terminate the scanning,
                     * if the runs are too small.
                     */
                    return false;
                }

                if (++count == run.length) {
                    /*
                     * Array is not highly structured.
                     */
                    return false;
                }
            }

            /*
             * Save the current run.
             */
            run[count] = (last = k);

            /*
             * Check the single element at the end.
             */
            if (++k == high) {
                --k;
            }
        }

        /*
         * Merge all runs.
         */
        if (count > 1) {
            float[] b; int offset = low;

            if (sorter != null && (b = sorter.b) != null) {
                offset = sorter.offset;
            } else if ((b = tryAllocateFloat(high - low)) == null) {
                return false;
            }
            mergeRuns(sorter, a, b, offset, true, run, 0, count);
        }
        return true;
    }

    /**
     * Merges the specified runs.
     *
     * @param sorter the parallel context
     * @param a the source array
     * @param b the buffer for merging
     * @param offset the start index in the source, inclusive
     * @param aim whether destination of merging is source array
     * @param run the start indexes of the runs, inclusive
     * @param lo the start index of the first run, inclusive
     * @param hi the start index of the last run, inclusive
     */
    private static void mergeRuns(FloatSorter sorter, float[] a, float[] b, int offset,
            boolean aim, int[] run, int lo, int hi) {

        if (hi - lo == 1) {
            if (!aim) {
                System.arraycopy(a, run[lo], b, run[lo] - offset, run[hi] - run[lo]);
            }
            return;
        }

        /*
         * Split the array into two approximately equal parts.
         */
        int mi = lo, key = (run[lo] + run[hi]) >>> 1;
        while (run[++mi + 1] <= key);

        /*
         * Merge the runs of all parts.
         */
        mergeRuns(sorter, a, b, offset, !aim, run, lo, mi);
        mergeRuns(sorter, a, b, offset, !aim, run, mi, hi);

        float[] dst = aim ? a : b;
        float[] src = aim ? b : a;

        int k  = !aim ? run[lo] - offset : run[lo];
        int lo1 = aim ? run[lo] - offset : run[lo];
        int hi1 = aim ? run[mi] - offset : run[mi];
        int lo2 = aim ? run[mi] - offset : run[mi];
        int hi2 = aim ? run[hi] - offset : run[hi];

        /*
         * Merge the left and right parts.
         */
        if (hi2 - lo1 > MIN_PARALLEL_SORT_SIZE && sorter != null) {
            new FloatMerger(null, dst, k, src, lo1, hi1, lo2, hi2).invoke();
        } else {
            mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
        }
    }

    /**
     * Merges the sorted parts in parallel.
     *
     * @param merger the parallel context
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(FloatMerger merger, float[] dst, int k,
            float[] src, int lo1, int hi1, int lo2, int hi2) {

        while (hi2 - lo2 + hi1 - lo1 > MIN_PARALLEL_SORT_SIZE) {
            int mi1, mi2;

            /*
             * The first part must be larger.
             */
            if (hi1 - lo1 < hi2 - lo2) {

                /*
                 * Find the median of the larger part.
                 */
                mi2 = (lo2 + hi2) >>> 1;
                mi1 = hi1;
                float key = src[mi2];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo1; mi0 < mi1; ) {
                    int mid = (mi0 + mi1) >>> 1;

                    if (key >= src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi1 = mid;
                    }
                }

            } else {

                /*
                 * Find the median of the larger part.
                 */
                mi1 = (lo1 + hi1) >>> 1;
                mi2 = hi2;
                float key = src[mi1];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo2; mi0 < mi2; ) {
                    int mid = (mi0 + mi2) >>> 1;

                    if (key > src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi2 = mid;
                    }
                }
            }

            /*
             * Merge the second parts in parallel.
             */
            merger.fork(k + mi2 - lo2 + mi1 - lo1, mi1, hi1, mi2, hi2);

            /*
             * Iterate along the first parts.
             */
            hi1 = mi1;
            hi2 = mi2;
        }

        /*
         * Merge the small parts sequentially.
         */
        mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
    }

    /**
     * Merges the sorted parts sequentially.
     *
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(float[] dst, int k,
            float[] src, int lo1, int hi1, int lo2, int hi2) {

        if (lo1 < hi1 && lo2 < hi2 && src[hi1 - 1] > src[lo2]) {
            if (src[hi1 - 1] < src[hi2 - 1]) {
                do {
                    float next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1);
            } else if (src[hi1 - 1] > src[hi2 - 1]) {
                do {
                    float next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo2 < hi2);
            } else {
                do {
                    float next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1 && lo2 < hi2);
            }
        }

        /*
         * Copy the tail of the left and right parts.
         */
        System.arraycopy(src, lo1, dst, k, hi1 - lo1);
        System.arraycopy(src, lo2, dst, k + hi1 - lo1, hi2 - lo2);
    }

    /**
     * Tries to sort the specified range of the array
     * using LSD (The Least Significant Digit) Radix sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryRadixSort(FloatSorter sorter, float[] a, int low, int high) {
        float[] b; int offset = low, size = high - low;

        /*
         * Allocate additional buffer.
         */
        if (sorter != null && (b = sorter.b) != null) {
            offset = sorter.offset;
        } else if ((b = tryAllocateFloat(size)) == null) {
            return false;
        }
        int start = low - offset;
        int last = high - offset;

        /*
         * Count the number of all digits.
         */
        int[] count1 = new int[1 << 11];
        int[] count2 = new int[1 << 11];
        int[] count3 = new int[1 << 10];

        for (int i = low; i < high; ++i) {
            ++count1[digit(a[i],  0)];
            ++count2[digit(a[i], 11)];
            ++count3[digit(a[i])];
        }
        boolean back;

        /*
         * Process the 1-st digit.
         */
        if (back = scanDigit(count1, size, low)) {
            for (int i = high; i > low; ) {
                b[--count1[digit(a[--i], 0)] - offset] = a[i];
            }
        }

        /*
         * Process the 2-nd digit.
         */
        if (scanDigit(count2, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count2[digit(a[--i], 11)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count2[digit(b[--i], 11)]] = b[i];
                }
            }
        }

        /*
         * Process the 3-rd digit.
         */
        if (scanDigit(count3, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count3[digit(a[--i])] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count3[digit(b[--i])]] = b[i];
                }
            }
        }

        /*
         * Copy the buffer to original array,
         * if we process ood number of digits.
         */
        if (back) {
            System.arraycopy(b, start, a, low, size);
        }
        return true;
    }

    /**
     * This is a bitwise transformation to prepare 32-bit IEEE 754
     * floating-point numbers for Radix sort: shifts and flips all
     * bits if the value is negative, and then applies the mask.
     *
     * @param v the given value to extract the digit from
     * @param shift the number of bits to the right shift
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(float v, int shift) {
        int x = Float.floatToRawIntBits(v);
        return ((x >> 31) ^ (x >> shift)) & 0x7FF;
    }

    /**
     * This is a bitwise transformation to prepare 32-bit IEEE 754
     * floating-point numbers for Radix sort: shifts and flips all
     * bits if the value is negative, otherwise flips the sign bit
     * if the value is positive.
     *
     * @param v the given value to extract the digit from
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(float v) {
        int x = Float.floatToRawIntBits(v);
        return (x ^ ((x >> 9) | SIGN_32_BIT)) >>> 22;
    }

    /**
     * Sorts the specified range of the array using heap sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void heapSort(float[] a, int low, int high) {
        for (int k = (low + high) >>> 1; k > low; ) {
            pushDown(a, --k, a[k], low, high);
        }
        while (--high > low) {
            float max = a[low];
            pushDown(a, low, a[high], low, high);
            a[high] = max;
        }
    }

    /**
     * Pushes specified element down during heap sort.
     *
     * @param a the given array
     * @param p the start index
     * @param value the given element
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    private static void pushDown(float[] a, int p, float value, int low, int high) {
        for (int k ;; a[p] = a[p = k]) {
            k = (p << 1) - low + 2; // Index of the right child

            if (k > high || k < 0) {
                break;
            }
            if (k == high || a[k] < a[k - 1]) {
                --k;
            }
            if (a[k] <= value) {
                break;
            }
        }
        a[p] = value;
    }

    /**
     * Implementation of parallel sorting.
     */
    private static final class FloatSorter extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final float[] a, b;
        private final int low, high, offset, depth;

        private FloatSorter(float[] a, int parallelism, int low, int high) {
            this.a = a;
            this.low = low;
            this.high = high;
            this.offset = low;
            this.b = tryAllocateFloat(high - low);
            this.depth = b == null ? 0 : ((parallelism >> 6) + 2) * (-2);
        }

        private FloatSorter(FloatSorter parent,
                float[] a, float[] b, int low, int high, int offset, int depth) {
            super(parent);
            this.a = a;
            this.b = b;
            this.low = low;
            this.high = high;
            this.offset = offset;
            this.depth = depth;
        }

        @Override
        public void compute() {
            if (depth < 0) {
                setPendingCount(2);
                int mid = (low + high) >>> 1;
                new FloatSorter(this, b, a, low, mid, offset, depth + 1).fork();
                new FloatSorter(this, b, a, mid, high, offset, depth + 1).compute();
            } else {
                sort(this, a, depth, low, high);
            }
            tryComplete();
        }

        @Override
        public void onCompletion(CountedCompleter<?> caller) {
            if (depth < 0) {
                int mid = (low + high) >>> 1;
                boolean src = (depth & 1) == 0;

                new FloatMerger(null,
                    a,
                    src ? low : low - offset,
                    b,
                    src ? low - offset : low,
                    src ? mid - offset : mid,
                    src ? mid - offset : mid,
                    src ? high - offset : high
                ).invoke();
            }
        }

        private void fork(int depth, int low, int high) {
            if (high - low < MIN_PARALLEL_SORT_SIZE) {
                sort(null, a, depth, low, high);
            } else {
                addToPendingCount(1);
                new FloatSorter(this, a, b, low, high, offset, depth).fork();
            }
        }
    }

    /**
     * Implementation of parallel merging.
     */
    private static final class FloatMerger extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final float[] dst, src;
        private final int k, lo1, hi1, lo2, hi2;

        private FloatMerger(FloatMerger parent, float[] dst, int k,
                float[] src, int lo1, int hi1, int lo2, int hi2) {
            super(parent);
            this.dst = dst;
            this.k = k;
            this.src = src;
            this.lo1 = lo1;
            this.hi1 = hi1;
            this.lo2 = lo2;
            this.hi2 = hi2;
        }

        @Override
        public void compute() {
            mergeParts(this, dst, k, src, lo1, hi1, lo2, hi2);
            propagateCompletion();
        }

        private void fork(int k, int lo1, int hi1, int lo2, int hi2) {
            addToPendingCount(1);
            new FloatMerger(this, dst, k, src, lo1, hi1, lo2, hi2).fork();
        }
    }

    /**
     * Tries to allocate additional float buffer.
     *
     * @param size the size of requested buffer
     * @return {@code null} if requested buffer is too big or
     *         there is no enough memory, otherwise created buffer
     */
    private static float[] tryAllocateFloat(int size) {
        try {
            return size > MAX_32_BUFFER_SIZE ? null :
                (float[]) U.allocateUninitializedArray(float.class, size);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

// #[double]

    /**
     * The binary representation of double negative zero.
     */
    private static final long DOUBLE_NEGATIVE_ZERO = Double.doubleToRawLongBits(-0.0d);

    /**
     * Sorts the specified range of the array using parallel merge
     * sort and/or Dual-Pivot Quicksort.<p>
     *
     * To balance the faster splitting and parallelism of merge sort
     * with the faster element partitioning of Quicksort, ranges are
     * subdivided in tiers such that, if there is enough parallelism,
     * the four-way parallel merge is started, still ensuring enough
     * parallelism to process the partitions.
     *
     * @param a the array to be sorted
     * @param parallelism the parallelism level
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(double[] a, int parallelism, int low, int high) {
        /*
         * Phase 1. Count the number of negative zero -0.0,
         * turn them into positive zero, and move all NaNs
         * to the end of the array.
         */
        int negativeZeroCount = 0;

        for (int k = high; k > low; ) {
            double ak = a[--k];

            if (Double.doubleToRawLongBits(ak) == DOUBLE_NEGATIVE_ZERO) { // ak is -0.0
                negativeZeroCount++;
                a[k] = 0.0d;
            } else if (ak != ak) { // ak is Not-a-Number (NaN)
                a[k] = a[--high];
                a[high] = ak;
            }
        }

        /*
         * Phase 2. Sort everything except NaNs,
         * which are already in place.
         */
        if (parallelism > 1 && high - low > MIN_PARALLEL_SORT_SIZE) {
            new DoubleSorter(a, parallelism, low, high).invoke();
        } else {
            sort(null, a, 0, low, high);
        }

        /*
         * Phase 3. Turn the required number of positive
         * zeros 0.0 back into negative zeros -0.0.
         */
        if (++negativeZeroCount == 1) {
            return;
        }

        /*
         * Find the position one less than
         * the index of the first zero.
         */
        while (low <= high) {
            int mid = (low + high) >>> 1;

            if (a[mid] < 0.0d) {
                low = mid + 1;
            } else {
                high = mid - 1;
            }
        }

        /*
         * Replace 0.0 by negative zeros -0.0.
         */
        while (--negativeZeroCount > 0) {
            a[++high] = -0.0d;
        }
    }

    /**
     * Sorts the specified range of the array using Dual-Pivot Quicksort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param bits the combination of recursion depth and bit flag, where
     *        the right bit "0" indicates that range is the leftmost part
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void sort(DoubleSorter sorter, double[] a, int bits, int low, int high) {
        while (true) {
            int size = high - low;

            /*
             * Check trivial cases.
             */
            if (size < 2) {
                return;
            }

            /*
             * Run adaptive mixed insertion sort on small non-leftmost parts.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits && (bits & 1) > 0) {
                sort(double.class, a, Unsafe.ARRAY_DOUBLE_BASE_OFFSET,
                    low, high, DualPivotQuicksort::mixedInsertionSort);
                return;
            }

            /*
             * Invoke adaptive insertion sort on the small leftmost part.
             */
            if (size < MAX_INSERTION_SORT_SIZE + bits * 3) {
                sort(double.class, a, Unsafe.ARRAY_DOUBLE_BASE_OFFSET,
                    low, high, DualPivotQuicksort::insertionSort);
                return;
            }

            /*
             * Try merging sort on large part.
             */
            if (size > MIN_MERGING_SORT_SIZE * bits
                    && tryMergingSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Divide the given array into the golden ratio using
             * an inexpensive approximation to select five sample
             * elements and determine pivots.
             */
            int step = (size >> 2) + (size >> 3) + (size >> 7);

            /*
             * Five elements around (and including) the central element
             * will be used for pivot selection as described below. The
             * unequal choice of spacing these elements was empirically
             * determined to work well on a wide variety of many inputs.
             *
             * Choose the first and fifth of the elements as the pivots
             * for partitioning with two pivots. The third element will
             * be the pivot for partitioning with one pivot.
             */
            int e1 = low + step;
            int e5 = high - step;
            int e3 = (e1 + e5) >>> 1;
            int e2 = (e1 + e3) >>> 1;
            int e4 = (e3 + e5) >>> 1;

            /*
             * Check if part is large and contains random
             * data, taking into account parallel context.
             */
            boolean isLargeRandom = USE_RADIX_SORT &&
                size > MIN_RADIX_SORT_SIZE && (sorter == null || bits > 0) &&
                (a[e1] > a[e2] || a[e2] > a[e3] || a[e3] > a[e4] || a[e4] > a[e5]);

            /*
             * Sort these elements in-place by the combination
             * of 4-element sorting network and insertion sort.
             *
             *  1  ---------o---------------o-----------------
             *              |               |
             *  2  ---------|-------o-------o-------o---------
             *              |       |               |
             *  4  ---------o-------|-------o-------o---------
             *                      |       |
             *  5  -----------------o-------o-----------------
             */
            if (a[e1] > a[e4]) { double t = a[e1]; a[e1] = a[e4]; a[e4] = t; }
            if (a[e2] > a[e5]) { double t = a[e2]; a[e2] = a[e5]; a[e5] = t; }
            if (a[e1] > a[e2]) { double t = a[e1]; a[e1] = a[e2]; a[e2] = t; }
            if (a[e4] > a[e5]) { double t = a[e4]; a[e4] = a[e5]; a[e5] = t; }
            if (a[e2] > a[e4]) { double t = a[e2]; a[e2] = a[e4]; a[e4] = t; }

            /*
             * Insert the third element.
             */
            if (a[e3] < a[e2]) {
                double ae3 = a[e3]; a[e3] = a[e2];

                if (ae3 < a[e1]) {
                    a[e2] = a[e1]; a[e1] = ae3;
                } else {
                    a[e2] = ae3;
                }
            } else if (a[e3] > a[e4]) {
                double ae3 = a[e3]; a[e3] = a[e4];

                if (ae3 > a[e5]) {
                    a[e4] = a[e5]; a[e5] = ae3;
                } else {
                    a[e4] = ae3;
                }
            }

            /*
             * Try Radix sort on large fully random data.
             */
            if (isLargeRandom
                    && a[e1] < a[e2] && a[e2] < a[e4] && a[e4] < a[e5]
                    && tryRadixSort(sorter, a, low, high)) {
                return;
            }

            /*
             * Switch to heap sort to avoid quadratic time.
             */
            if ((bits += 2) > MAX_RECURSION_DEPTH) {
                heapSort(a, low, high);
                return;
            }

            int[] indices; // Indices define the parts after partitioning

            /*
             * Partitioning with two pivots on array of fully random elements.
             */
            if (a[e1] < a[e2] && a[e2] < a[e3] && a[e3] < a[e4] && a[e4] < a[e5]) {

                indices = partition(double.class, a, Unsafe.ARRAY_DOUBLE_BASE_OFFSET,
                    low, high, e1, e5, DualPivotQuicksort::partitionWithTwoPivots);

                /*
                 * Sort non-left parts recursively (possibly in parallel),
                 * excluding known pivots.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[0] + 1, indices[1]);
                    sort(null, a, bits | 1, indices[1] + 1, high);
                } else {
                    sorter.fork(bits | 1, indices[0] + 1, indices[1]);
                    sorter.fork(bits | 1, indices[1] + 1, high);
                }

            } else { // Partitioning with one pivot

                indices = partition(double.class, a, Unsafe.ARRAY_DOUBLE_BASE_OFFSET,
                    low, high, e3, e3, DualPivotQuicksort::partitionWithOnePivot);

                /*
                 * Sort the right part (possibly in parallel), excluding
                 * known pivot. All elements from the central part are
                 * equal and therefore already sorted.
                 */
                if (sorter == null) {
                    sort(null, a, bits | 1, indices[1], high);
                } else {
                    sorter.fork(bits | 1, indices[1], high);
                }
            }
            high = indices[0]; // Iterate along the left part
        }
    }

    /**
     * Partitions the specified range of the array using two given pivots.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the first pivot
     * @param pivotIndex2 the index of the second pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithTwoPivots(
            double[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * Pointers to the left and right parts.
         */
        int lower = low;
        int upper = --high;

        /*
         * The pivots are inexpensive approximation of tertiles.
         * Note, that pivot1 < pivot2.
         */
        double pivot1 = a[pivotIndex1];
        double pivot2 = a[pivotIndex2];

        /*
         * The first and the last elements to be sorted are moved
         * to the locations formerly occupied by the pivots. When
         * partitioning is completed, the pivots are swapped back
         * into their final positions, and excluded from the next
         * subsequent sorting.
         */
        a[pivotIndex1] = a[lower];
        a[pivotIndex2] = a[upper];

        /*
         * Skip elements, which are less or greater than the pivots.
         */
        while (a[++lower] < pivot1);
        while (a[--upper] > pivot2);

        /*
         * Backward 3-interval partitioning
         *
         *     left part                        central part          right part
         * +---------------+-----------+--------------------------+---------------+
         * |  ai < pivot1  |     ?     |  pivot1 <= ai <= pivot2  |  ai > pivot2  |
         * +---------------+-----------+--------------------------+---------------+
         *                ^           ^                            ^
         *                |           |                            |
         *              lower         k                          upper
         *
         * Pointer k is the last index of ?-part
         * Pointer lower is the last index of the left part
         * Pointer upper is the first index of the right part
         */
        for (int unused = --lower, k = ++upper; --k > lower; ) {
            double ak = a[k];

            if (ak > pivot2) { // Move a[k] to the right part
                a[k] = a[--upper];
                a[upper] = ak;
            } else if (ak < pivot1) { // Move a[k] to the left part
                /*
                 * Set the first pivot as the sentinel.
                 */
                a[k] = pivot1;

                while (a[++lower] < pivot1);

                if (a[lower] > pivot2) {
                    a[k] = a[--upper];
                    a[upper] = a[lower];
                } else {
                    a[k] = a[lower];
                }
                a[lower] = ak;
            }
        }

        /*
         * Swap the pivots into their final positions.
         */
        a[low]  = a[lower]; a[lower] = pivot1;
        a[high] = a[upper]; a[upper] = pivot2;

        return new int[] { lower, upper };
    }

    /**
     * Partitions the specified range of the array using one given pivot.
     *
     * @param a the array for partitioning
     * @param low the index of the first element, inclusive, for partitioning
     * @param high the index of the last element, exclusive, for partitioning
     * @param pivotIndex1 the index of the single pivot
     * @param pivotIndex2 the index of the single pivot
     * @return indices of the parts after partitioning
     */
    private static int[] partitionWithOnePivot(
            double[] a, int low, int high, int pivotIndex1, int pivotIndex2) {
        /*
         * The pivot is inexpensive approximation of the median.
         */
        double pivot = a[pivotIndex1];

        /*
         * Dutch National Flag partitioning
         *
         *     left part     central part                right part
         * +--------------+---------------+-----------+--------------+
         * |  ai < pivot  |  ai == pivot  |     ?     |  ai > pivot  |
         * +--------------+---------------+-----------+--------------+
         *                 ^               ^           ^
         *                 |               |           |
         *                low              k          high
         *
         * Pointer k is the first index of ?-part
         * Pointer low is the first index of the central part
         * Pointer high is the first index of the right part
         */
        for (int k = low; k < high; ++k) {
            double ak = a[k];

            if (ak != pivot) {
                a[k] = pivot;

                if (ak < pivot) { // Move a[k] to the left part
                    a[low++] = ak;
                } else { // ak > pivot - Move a[k] to the right part
                    while (a[--high] > pivot);

                    if (a[high] < pivot) {
                        a[low++] = a[high];
                    }
                    a[high] = ak;
                }
            }
        }

        return new int[] { low, high };
    }

    /**
     * Sorts the specified range of the array using mixed insertion sort.<p>
     *
     * Mixed insertion sort is combination of pin insertion sort
     * and pair insertion sort.<p>
     *
     * In the context of Dual-Pivot Quicksort, the pivot element
     * from the left part plays the role of sentinel, because it
     * is less than any elements from the given part. Therefore,
     * expensive check of the left range can be skipped on each
     * iteration unless it is the leftmost call.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void mixedInsertionSort(double[] a, int low, int high) {
        /*
         * Split the array for pin and pair insertion sorts.
         */
        int end = high - ((high - low) * 3 >> 3 << 1);

        /*
         * Start with pin insertion sort.
         */
        for (int i, p = high; ++low < end; ) {
            double ai = a[i = low], pin = a[--p];

            /*
             * Swap larger element with pin.
             */
            if (ai > pin) {
                ai = pin;
                a[p] = a[i];
            }

            /*
             * Insert element into sorted part.
             */
            while (ai < a[i - 1]) {
                a[i] = a[--i];
            }
            a[i] = ai;
        }

        /*
         * Finish with pair insertion sort.
         */
        for (int i; low < high; ++low) {
            double a1 = a[i = low], a2 = a[++low];

            /*
             * Insert two elements per iteration: at first, insert the
             * larger element and then insert the smaller element, but
             * from the position where the larger element was inserted.
             */
            if (a1 > a2) {

                while (a1 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a1;

                while (a2 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a2;

            } else if (a1 < a[i - 1]) {

                while (a2 < a[--i]) {
                    a[i + 2] = a[i];
                }
                a[++i + 1] = a2;

                while (a1 < a[--i]) {
                    a[i + 1] = a[i];
                }
                a[i + 1] = a1;
            }
        }
    }

    /**
     * Sorts the specified range of the array using insertion sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void insertionSort(double[] a, int low, int high) {
        for (int i, k = low; ++k < high; ) {
            double ai = a[i = k];

            if (ai < a[i - 1]) {
                do {
                    a[i] = a[--i];
                } while (i > low && ai < a[i - 1]);

                a[i] = ai;
            }
        }
    }

    /**
     * Tries to sort the specified range of the array using merging sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryMergingSort(DoubleSorter sorter, double[] a, int low, int high) {
        /*
         * The element run[i] holds the start index
         * of i-th sequence in non-descending order.
         */
        int count = 1;
        int[] run = null;

        /*
         * Identify all possible runs.
         */
        for (int k = low + 1, last = low; k < high; ) {
            /*
             * Find the next run.
             */
            if (a[k - 1] < a[k]) {

                // Identify ascending sequence
                while (++k < high && a[k - 1] <= a[k]);

            } else if (a[k - 1] > a[k]) {

                // Identify descending sequence
                while (++k < high && a[k - 1] >= a[k]);

                // Reverse into ascending order
                for (int i = last - 1, j = k; ++i < --j && a[i] > a[j]; ) {
                    double ai = a[i]; a[i] = a[j]; a[j] = ai;
                }

                // Check the next sequence
                if (k < high && a[k - 1] < a[k]) {
                    continue;
                }

            } else { // Identify constant sequence

                for (double ak = a[k]; ++k < high && ak == a[k]; );

                // Check the next sequence
                if (k < high) {
                    continue;
                }
            }

            /*
             * Process the current run.
             */
            if (run == null) {

                if (k == high) {
                    /*
                     * Array is monotonous sequence
                     * and therefore already sorted.
                     */
                    return true;
                }
                run = new int[Math.min((high - low) >> 6, MAX_RUN_CAPACITY) | 8];
                run[0] = low;

            } else if (a[last - 1] > a[last]) { // Start the new run

                if (k - low < count * MIN_RUN_SIZE) {
                    /*
                     * Terminate the scanning,
                     * if the runs are too small.
                     */
                    return false;
                }

                if (++count == run.length) {
                    /*
                     * Array is not highly structured.
                     */
                    return false;
                }
            }

            /*
             * Save the current run.
             */
            run[count] = (last = k);

            /*
             * Check the single element at the end.
             */
            if (++k == high) {
                --k;
            }
        }

        /*
         * Merge all runs.
         */
        if (count > 1) {
            double[] b; int offset = low;

            if (sorter != null && (b = sorter.b) != null) {
                offset = sorter.offset;
            } else if ((b = tryAllocateDouble(high - low)) == null) {
                return false;
            }
            mergeRuns(sorter, a, b, offset, true, run, 0, count);
        }
        return true;
    }

    /**
     * Merges the specified runs.
     *
     * @param sorter the parallel context
     * @param a the source array
     * @param b the buffer for merging
     * @param offset the start index in the source, inclusive
     * @param aim whether destination of merging is source array
     * @param run the start indexes of the runs, inclusive
     * @param lo the start index of the first run, inclusive
     * @param hi the start index of the last run, inclusive
     */
    private static void mergeRuns(DoubleSorter sorter, double[] a, double[] b, int offset,
            boolean aim, int[] run, int lo, int hi) {

        if (hi - lo == 1) {
            if (!aim) {
                System.arraycopy(a, run[lo], b, run[lo] - offset, run[hi] - run[lo]);
            }
            return;
        }

        /*
         * Split the array into two approximately equal parts.
         */
        int mi = lo, key = (run[lo] + run[hi]) >>> 1;
        while (run[++mi + 1] <= key);

        /*
         * Merge the runs of all parts.
         */
        mergeRuns(sorter, a, b, offset, !aim, run, lo, mi);
        mergeRuns(sorter, a, b, offset, !aim, run, mi, hi);

        double[] dst = aim ? a : b;
        double[] src = aim ? b : a;

        int k  = !aim ? run[lo] - offset : run[lo];
        int lo1 = aim ? run[lo] - offset : run[lo];
        int hi1 = aim ? run[mi] - offset : run[mi];
        int lo2 = aim ? run[mi] - offset : run[mi];
        int hi2 = aim ? run[hi] - offset : run[hi];

        /*
         * Merge the left and right parts.
         */
        if (hi2 - lo1 > MIN_PARALLEL_SORT_SIZE && sorter != null) {
            new DoubleMerger(null, dst, k, src, lo1, hi1, lo2, hi2).invoke();
        } else {
            mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
        }
    }

    /**
     * Merges the sorted parts in parallel.
     *
     * @param merger the parallel context
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(DoubleMerger merger, double[] dst, int k,
            double[] src, int lo1, int hi1, int lo2, int hi2) {

        while (hi2 - lo2 + hi1 - lo1 > MIN_PARALLEL_SORT_SIZE) {
            int mi1, mi2;

            /*
             * The first part must be larger.
             */
            if (hi1 - lo1 < hi2 - lo2) {

                /*
                 * Find the median of the larger part.
                 */
                mi2 = (lo2 + hi2) >>> 1;
                mi1 = hi1;
                double key = src[mi2];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo1; mi0 < mi1; ) {
                    int mid = (mi0 + mi1) >>> 1;

                    if (key >= src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi1 = mid;
                    }
                }

            } else {

                /*
                 * Find the median of the larger part.
                 */
                mi1 = (lo1 + hi1) >>> 1;
                mi2 = hi2;
                double key = src[mi1];

                /*
                 * Split the smaller part.
                 */
                for (int mi0 = lo2; mi0 < mi2; ) {
                    int mid = (mi0 + mi2) >>> 1;

                    if (key > src[mid]) {
                        mi0 = mid + 1;
                    } else {
                        mi2 = mid;
                    }
                }
            }

            /*
             * Merge the second parts in parallel.
             */
            merger.fork(k + mi2 - lo2 + mi1 - lo1, mi1, hi1, mi2, hi2);

            /*
             * Iterate along the first parts.
             */
            hi1 = mi1;
            hi2 = mi2;
        }

        /*
         * Merge the small parts sequentially.
         */
        mergeParts(dst, k, src, lo1, hi1, lo2, hi2);
    }

    /**
     * Merges the sorted parts sequentially.
     *
     * @param dst the destination where parts are merged
     * @param k the start index of the destination, inclusive
     * @param src the source array
     * @param lo1 the start index of the first part, inclusive
     * @param hi1 the end index of the first part, exclusive
     * @param lo2 the start index of the second part, inclusive
     * @param hi2 the end index of the second part, exclusive
     */
    private static void mergeParts(double[] dst, int k,
            double[] src, int lo1, int hi1, int lo2, int hi2) {

        if (lo1 < hi1 && lo2 < hi2 && src[hi1 - 1] > src[lo2]) {
            if (src[hi1 - 1] < src[hi2 - 1]) {
                do {
                    double next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1);
            } else if (src[hi1 - 1] > src[hi2 - 1]) {
                do {
                    double next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo2 < hi2);
            } else {
                do {
                    double next = src[lo1];

                    if (next <= src[lo2]) {
                        dst[k++] = src[lo1++];
                    }
                    if (next >= src[lo2]) {
                        dst[k++] = src[lo2++];
                    }
                } while (lo1 < hi1 && lo2 < hi2);
            }
        }

        /*
         * Copy the tail of the left and right parts.
         */
        System.arraycopy(src, lo1, dst, k, hi1 - lo1);
        System.arraycopy(src, lo2, dst, k + hi1 - lo1, hi2 - lo2);
    }

    /**
     * Tries to sort the specified range of the array
     * using LSD (The Least Significant Digit) Radix sort.
     *
     * @param sorter the parallel context
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     * @return {@code true} if the array is finally sorted, otherwise {@code false}
     */
    static boolean tryRadixSort(DoubleSorter sorter, double[] a, int low, int high) {
        double[] b; int offset = low, size = high - low;

        /*
         * Allocate additional buffer.
         */
        if (sorter != null && (b = sorter.b) != null) {
            offset = sorter.offset;
        } else if ((b = tryAllocateDouble(size)) == null) {
            return false;
        }
        int start = low - offset;
        int last = high - offset;

        /*
         * Count the number of all digits.
         */
        int[] count1 = new int[1 <<  9];
        int[] count2 = new int[1 <<  9];
        int[] count3 = new int[1 <<  9];
        int[] count4 = new int[1 <<  9];
        int[] count5 = new int[1 <<  9];
        int[] count6 = new int[1 <<  9];
        int[] count7 = new int[1 << 10];

        for (int i = low; i < high; ++i) {
            ++count1[digit(a[i],  0)];
            ++count2[digit(a[i],  9)];
            ++count3[digit(a[i], 18)];
            ++count4[digit(a[i], 27)];
            ++count5[digit(a[i], 36)];
            ++count6[digit(a[i], 45)];
            ++count7[digit(a[i])];
        }
        boolean back;

        /*
         * Process the 1-st digit.
         */
        if (back = scanDigit(count1, size, low)) {
            for (int i = high; i > low; ) {
                b[--count1[digit(a[--i], 0)] - offset] = a[i];
            }
        }

        /*
         * Process the 2-nd digit.
         */
        if (scanDigit(count2, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count2[digit(a[--i], 9)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count2[digit(b[--i], 9)]] = b[i];
                }
            }
        }

        /*
         * Process the 3-rd digit.
         */
        if (scanDigit(count3, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count3[digit(a[--i], 18)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count3[digit(b[--i], 18)]] = b[i];
                }
            }
        }

        /*
         * Process the 4-th digit.
         */
        if (scanDigit(count4, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count4[digit(a[--i], 27)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count4[digit(b[--i], 27)]] = b[i];
                }
            }
        }

        /*
         * Process the 5-th digit.
         */
        if (scanDigit(count5, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count5[digit(a[--i], 36)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count5[digit(b[--i], 36)]] = b[i];
                }
            }
        }

        /*
         * Process the 6-th digit.
         */
        if (scanDigit(count6, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count6[digit(a[--i], 45)] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count6[digit(b[--i], 45)]] = b[i];
                }
            }
        }

        /*
         * Process the 7-th digit.
         */
        if (scanDigit(count7, size, low)) {
            if (back = !back) {
                for (int i = high; i > low; ) {
                    b[--count7[digit(a[--i])] - offset] = a[i];
                }
            } else {
                for (int i = last; i > start; ) {
                    a[--count7[digit(b[--i])]] = b[i];
                }
            }
        }

        /*
         * Copy the buffer to original array,
         * if we process ood number of digits.
         */
        if (back) {
            System.arraycopy(b, start, a, low, size);
        }
        return true;
    }

    /**
     * This is a bitwise transformation to prepare 64-bit IEEE 754
     * floating-point numbers for Radix sort: shifts and flips all
     * bits if the value is negative, and then applies the mask.
     *
     * @param v the given value to extract the digit from
     * @param shift the number of bits to the right shift
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(double v, int shift) {
        long x = Double.doubleToRawLongBits(v);
        return (int) (((x >> 63) ^ (x >> shift)) & 0x1FF);
    }

    /**
     * This is a bitwise transformation to prepare 64-bit IEEE 754
     * floating-point numbers for Radix sort: shifts and flips all
     * bits if the value is negative, otherwise flips the sign bit
     * if the value is positive.
     *
     * @param v the given value to extract the digit from
     * @return the extracted digit
     */
    @ForceInline
    private static int digit(double v) {
        long x = Double.doubleToRawLongBits(v);
        return (int) ((x ^ ((x >> 9) | SIGN_64_BIT)) >>> 54);
    }

    /**
     * Sorts the specified range of the array using heap sort.
     *
     * @param a the array to be sorted
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    static void heapSort(double[] a, int low, int high) {
        for (int k = (low + high) >>> 1; k > low; ) {
            pushDown(a, --k, a[k], low, high);
        }
        while (--high > low) {
            double max = a[low];
            pushDown(a, low, a[high], low, high);
            a[high] = max;
        }
    }

    /**
     * Pushes specified element down during heap sort.
     *
     * @param a the given array
     * @param p the start index
     * @param value the given element
     * @param low the index of the first element, inclusive, to be sorted
     * @param high the index of the last element, exclusive, to be sorted
     */
    private static void pushDown(double[] a, int p, double value, int low, int high) {
        for (int k ;; a[p] = a[p = k]) {
            k = (p << 1) - low + 2; // Index of the right child

            if (k > high || k < 0) {
                break;
            }
            if (k == high || a[k] < a[k - 1]) {
                --k;
            }
            if (a[k] <= value) {
                break;
            }
        }
        a[p] = value;
    }

    /**
     * Implementation of parallel sorting.
     */
    private static final class DoubleSorter extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final double[] a, b;
        private final int low, high, offset, depth;

        private DoubleSorter(double[] a, int parallelism, int low, int high) {
            this.a = a;
            this.low = low;
            this.high = high;
            this.offset = low;
            this.b = tryAllocateDouble(high - low);
            this.depth = b == null ? 0 : ((parallelism >> 6) + 2) * (-2);
        }

        private DoubleSorter(DoubleSorter parent,
                double[] a, double[] b, int low, int high, int offset, int depth) {
            super(parent);
            this.a = a;
            this.b = b;
            this.low = low;
            this.high = high;
            this.offset = offset;
            this.depth = depth;
        }

        @Override
        public void compute() {
            if (depth < 0) {
                setPendingCount(2);
                int mid = (low + high) >>> 1;
                new DoubleSorter(this, b, a, low, mid, offset, depth + 1).fork();
                new DoubleSorter(this, b, a, mid, high, offset, depth + 1).compute();
            } else {
                sort(this, a, depth, low, high);
            }
            tryComplete();
        }

        @Override
        public void onCompletion(CountedCompleter<?> caller) {
            if (depth < 0) {
                int mid = (low + high) >>> 1;
                boolean src = (depth & 1) == 0;

                new DoubleMerger(null,
                    a,
                    src ? low : low - offset,
                    b,
                    src ? low - offset : low,
                    src ? mid - offset : mid,
                    src ? mid - offset : mid,
                    src ? high - offset : high
                ).invoke();
            }
        }

        private void fork(int depth, int low, int high) {
            if (high - low < MIN_PARALLEL_SORT_SIZE) {
                sort(null, a, depth, low, high);
            } else {
                addToPendingCount(1);
                new DoubleSorter(this, a, b, low, high, offset, depth).fork();
            }
        }
    }

    /**
     * Implementation of parallel merging.
     */
    private static final class DoubleMerger extends CountedCompleter<Void> {

        @java.io.Serial
        private static final long serialVersionUID = 123456789L;

        @SuppressWarnings("serial")
        private final double[] dst, src;
        private final int k, lo1, hi1, lo2, hi2;

        private DoubleMerger(DoubleMerger parent, double[] dst, int k,
                double[] src, int lo1, int hi1, int lo2, int hi2) {
            super(parent);
            this.dst = dst;
            this.k = k;
            this.src = src;
            this.lo1 = lo1;
            this.hi1 = hi1;
            this.lo2 = lo2;
            this.hi2 = hi2;
        }

        @Override
        public void compute() {
            mergeParts(this, dst, k, src, lo1, hi1, lo2, hi2);
            propagateCompletion();
        }

        private void fork(int k, int lo1, int hi1, int lo2, int hi2) {
            addToPendingCount(1);
            new DoubleMerger(this, dst, k, src, lo1, hi1, lo2, hi2).fork();
        }
    }

    /**
     * Tries to allocate additional double buffer.
     *
     * @param size the size of requested buffer
     * @return {@code null} if requested buffer is too big or
     *         there is no enough memory, otherwise created buffer
     */
    private static double[] tryAllocateDouble(int size) {
        try {
            return size > MAX_64_BUFFER_SIZE ? null :
                (double[]) U.allocateUninitializedArray(double.class, size);
        } catch (OutOfMemoryError e) {
            return null;
        }
    }

    /**
     * Checks the count array and then computes the histogram.
     *
     * @param count the count array
     * @param total the total number of elements
     * @param low the index of the first element, inclusive
     * @return {@code true} if the digit must be processed, otherwise {@code false}
     */
    private static boolean scanDigit(int[] count, int total, int low) {
        /*
         * Check if we can skip the given digit.
         */
        for (int c : count) {
            if (c == 0) {
                continue;
            }
            if (c == total) {
                return false;
            }
            break;
        }

        /*
         * Compute the histogram.
         */
        count[0] += low;

        for (int i = 0; ++i < count.length; ) {
            count[i] += count[i - 1];
        }
        return true;
    }

    private static final Unsafe U = Unsafe.getUnsafe();
}
