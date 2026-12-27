/*
 * Copyright (c) 2026, Nilesh Thakur. All rights reserved.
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
 * @bug 8401065
 * @summary ArrayList.SubList methods must throw ConcurrentModificationException
 *          if the backing list has been structurally modified
 * @run junit SubListComodification
 */

import java.util.ArrayList;
import java.util.ConcurrentModificationException;
import java.util.List;
import java.util.function.Consumer;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class SubListComodification {

    /**
     * Runs the action against a stale sublist (and a stale nested sublist)
     * and checks that it throws CME and leaves the root list unchanged.
     */
    private static void assertFailsOnStaleSubList(Consumer<List<String>> action) {
        // direct sublist of the root
        var root = new ArrayList<>(List.of("a", "b"));
        var subList = root.subList(0, root.size());
        root.remove("a");
        assertThrows(ConcurrentModificationException.class,
                     () -> action.accept(subList));
        assertEquals(List.of("b"), root);

        // sublist of a sublist
        var root2 = new ArrayList<>(List.of("a", "b"));
        var nested = root2.subList(0, root2.size()).subList(0, 2);
        root2.remove("a");
        assertThrows(ConcurrentModificationException.class,
                     () -> action.accept(nested));
        assertEquals(List.of("b"), root2);
    }

    @Test
    public void testReplaceAll() {
        assertFailsOnStaleSubList(l -> l.replaceAll(s -> s + s));
    }

    @Test
    public void testAddAllEmpty() {
        assertFailsOnStaleSubList(l -> l.addAll(List.of()));
    }

    @Test
    public void testAddAllAtIndexEmpty() {
        assertFailsOnStaleSubList(l -> l.addAll(0, List.of()));
    }

    @Test
    public void testEqualsSelf() {
        assertFailsOnStaleSubList(l -> l.equals(l));
    }

    @Test
    public void testSubList() {
        assertFailsOnStaleSubList(l -> l.subList(0, 1));
    }
}
