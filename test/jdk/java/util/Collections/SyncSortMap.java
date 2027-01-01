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
 * @bug     8400819
 * @summary Test that SortedMap's new SequencedMap methods are properly
 *          synchronized on a synchronized sorted map.
 * @run     main ${test.main.class}
 */

import java.util.Collections;
import java.util.Map;
import java.util.SortedMap;
import java.util.TreeMap;
import java.util.stream.IntStream;

public class SyncSortMap {
    public static void main(String[] args) throws InterruptedException {
        TestTreeMap<Integer, Integer> map = new TestTreeMap<>();
        SortedMap<Integer, Integer> sorted = Collections.synchronizedSortedMap(map);
        map.mutex = sorted;
        IntStream.range(0, 2).forEach(i -> map.put(i, i));

        sorted.pollFirstEntry();
        map.checkCalled("pollFirstEntry");

        sorted.firstEntry();
        map.checkCalled("firstEntry");

        sorted.lastEntry();
        map.checkCalled("lastEntry");

        sorted.pollLastEntry();
        map.checkCalled("pollLastEntry");
    }

    static class TestTreeMap<K,V> extends TreeMap<K,V> {
        private SortedMap<K,V> mutex;
        private String lastCalled;

        void checkCalled(String name) {
            if (!name.equals(lastCalled)) {
                throw new AssertionError(name + "() not called");
            }
            lastCalled = null;
        }

        void called(String name) {
            if (lastCalled != null) {
                throw new AssertionError("Already called " + lastCalled + "() before calling " + name + "()");
            }
            lastCalled = name;
        }

        @Override
        public Map.Entry<K, V> pollFirstEntry() {
            if (!Thread.holdsLock(mutex)) {
                throw new AssertionError("pollFirstEntry() not synchronized");
            }
            called("pollFirstEntry");
            return super.pollFirstEntry();
        }

        @Override
        public Map.Entry<K, V> firstEntry() {
            if (!Thread.holdsLock(mutex)) {
                throw new AssertionError("firstEntry() not synchronized");
            }
            called("firstEntry");
            return super.firstEntry();
        }

        @Override
        public Map.Entry<K, V> lastEntry() {
            if (!Thread.holdsLock(mutex)) {
                throw new AssertionError("lastEntry() not synchronized");
            }
            called("lastEntry");
            return super.lastEntry();
        }

        @Override
        public Map.Entry<K, V> pollLastEntry() {
            if (!Thread.holdsLock(mutex)) {
                throw new AssertionError("pollLastEntry() not synchronized");
            }
            called("pollLastEntry");
            return super.pollLastEntry();
        }
    }
}
