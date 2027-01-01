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
 * @bug 8400637
 * @summary Vector's getFirst/getLast/removeFirst/removeLast methods are not synchronized properly
 * @author Daisuke Yamazaki
 */

import java.util.List;
import java.util.NoSuchElementException;
import java.util.Vector;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Function;

public class SyncGetRemoveFirstLast {
    public static void main(String[] args) throws InterruptedException {
        testExceptions(Vector::getFirst);
        testExceptions(Vector::getLast);
        testExceptions(Vector::removeFirst);
        testExceptions(Vector::removeLast);

        testLast(Vector::getLast);
        testLast(Vector::removeLast);
    }

    static void testLast(Function<? super Vector<Integer>, Integer> operation)
            throws InterruptedException {
        var v = new Vector<Integer>();

        var writer = Thread.ofPlatform().start(() -> {
            while (!Thread.currentThread().isInterrupted()) {
                synchronized (v) {
                    if (v.size() == 1) {
                        v.addFirst(2);
                    }
                }
            }
        });

        try {
            for (int i = 0; i < 1_000_000; i++) {
                synchronized (v) {
                    v.clear();
                    v.add(1);
                }

                // Prepending an element must not change the last element.
                int actual = operation.apply(v);
                if (actual != 1) {
                    throw new AssertionError("Expected 1, got " + actual);
                }
            }
        } finally {
            writer.interrupt();
            writer.join();
        }
    }


    static void testExceptions(Function<? super Vector<Integer>, Integer> operation)
            throws InterruptedException {
        var v = new Vector<Integer>();
        var elements = List.of(1, 2, 3);
        var stop = new AtomicBoolean();

        var writer = Thread.ofPlatform().start(() -> {
            while (!stop.get()) {
                v.clear();
                v.addAll(elements);
            }
        });

        try {
            for (int i = 0; i < 1_000_000; i++) {
                try {
                    operation.apply(v);
                } catch (NoSuchElementException expected) {
                    // The vector may be empty.
                }
            }
        } finally {
            stop.set(true);
            writer.join();
        }
    }
}
