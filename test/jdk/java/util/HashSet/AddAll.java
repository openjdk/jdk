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

/*
 * @test
 * @bug 8401011
 * @summary Check bulk insertion between HashSets and dispatch to subclass overrides
 * @run junit AddAll
 */

import java.util.ArrayList;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.stream.Collectors;
import java.util.stream.IntStream;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.*;

class AddAll {
    private static class RecordingSource extends HashSet<Integer> {
        boolean iterated;

        @Override
        public Iterator<Integer> iterator() {
            iterated = true;
            return super.iterator();
        }
    }

    private static class RecordingTarget extends HashSet<Integer> {
        final List<Integer> attempts = new ArrayList<>();

        @Override
        public boolean add(Integer key) {
            attempts.add(key);
            return super.add(key);
        }
    }

    @Test
    void sourceIterator() {
        var source = new RecordingSource();
        source.add(1);
        source.add(2);
        var target = new HashSet<Integer>();
        assertTrue(target.addAll(source));
        assertTrue(source.iterated);
        assertEquals(Set.of(1, 2), target);
        source.iterated = false;
        assertEquals(Set.of(1, 2), new HashSet<>(source));
        assertTrue(source.iterated);
    }

    @Test
    void destinationAdd() {
        var source = new HashSet<>(List.of(1, 2));
        var target = new RecordingTarget();
        assertTrue(target.addAll(source));
        assertFalse(target.addAll(source));
        assertEquals(List.of(1, 1, 2, 2), target.attempts.stream().sorted().toList());
    }

    @Test
    void encounterOrder() {
        var source = new LinkedHashSet<>(List.of(50, 7, 1, 3));
        var target = new LinkedHashSet<>(List.of(7, 4));
        assertTrue(target.addAll(source));
        assertEquals(List.of(7, 4, 50, 1, 3), new ArrayList<>(target));
    }

    private record Key(int id) implements Comparable<Key> {
        @Override
        public int hashCode() {
            return 1;
        }

        @Override
        public int compareTo(Key other) {
            return Integer.compare(id, other.id);
        }
    }

    @Test
    void collisionsAndDuplicates() {
        var source = new HashSet<Key>();
        for (int i = 0; i < 1024; i++) {
            source.add(new Key(i));
        }
        source.add(null);

        var target = new HashSet<Key>(4, 0.5f);
        Key original = new Key(0);
        target.add(original);
        assertTrue(target.addAll(source));
        assertEquals(source, target);
        assertFalse(target.addAll(source));
        assertSame(original, target.stream().filter(original::equals).findFirst().orElseThrow());

        assertTrue(target.remove(null));
        assertTrue(source.contains(null));
        assertTrue(source.remove(new Key(1)));
        assertTrue(target.contains(new Key(1)));
    }

    @Test
    void differentCapacities() {
        var source = new HashSet<Integer>(512);
        var target = new HashSet<Number>(2, 0.5f);
        assertFalse(target.addAll(source));
        for (int i = 0; i < 100; i++) {
            source.add(i * 65539);
        }
        target.add(0);
        assertTrue(target.addAll(source));
        assertEquals(source, target);
        assertFalse(target.addAll(source));
        assertThrows(NullPointerException.class, () -> target.addAll(null));
    }

    @Test
    void parallelCollectors() {
        var elements = IntStream.range(0, 4096).map(i -> i % 97).boxed().toList();
        var expected = new HashSet<>(elements);
        assertEquals(expected, elements.parallelStream().collect(Collectors.toSet()));
        assertEquals(expected, elements.parallelStream().collect(Collectors.toUnmodifiableSet()));
    }
}
