/*
 * Copyright (c) 2000, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @key stress
 *
 * @summary Provoke stack overflow with synchronized recursion on separate objects in multiple threads.
 * VM testbase keywords: [stress, stack, nonconcurrent]
 * VM testbase readme:
 * DESCRIPTION
 *     This test provokes multiple stack overflows in the multiple
 *     threads -- by invoking synchronized virtual recursive method
 *     for the given fixed depth of recursion (though, for a large
 *     depth). Note however, that different threads are not actual
 *     synchronized, because different instances having the recursive
 *     method are used.
 *     This test measures a number of recursive invocations until
 *     stack overflow, and then tries to provoke similar stack overflows
 *     10 times in each of 10 threads. Each provocation consists of
 *     invoking that recursive method for the given fixed depth
 *     of invocations which is 100 times that depth measured before.
 *     The test is deemed passed, if VM have not crashed, and
 *     if exception other than due to stack overflow was not
 *     thrown.
 * COMMENTS
 *     This test crashes HS versions 2.0, 1.3, and 1.4 on Solaris.
 *     However, it passes against all these HS versions on Win32.
 *     See the bug:
 *     4366625 (P4/S4) multiple stack overflow causes HS crash
 *
 * @requires vm.opt.DeoptimizeALot != true
 * @library /test/lib
 * @run main/othervm/timeout=900 StackOverflowSynchronizedThreads
 */

import jdk.test.lib.thread.TestThreadFactory;

public class StackOverflowSynchronizedThreads extends StackOverflowSynchronizedWorker {
    final static int THREADS = 10;
    final static int CYCLES = 10;

    public static void main(String[] args) {
        StackOverflowSynchronizedWorker test = new StackOverflowSynchronizedThreads();
        //
        // Measure maximal recursion depth until stack overflow:
        //
        int maxDepth = 0;
        for (int depth = 10; ; depth += 10) {
            try {
                test.recurse(depth);
                maxDepth = depth;
            } catch (StackOverflowError | OutOfMemoryError err) {
                break;
            }
        }
        System.out.println("Max. depth: " + maxDepth);

        //
        // Execute multiple threads repeatedly provoking stack overflows:
        //
        StackOverflowSynchronizedWorker workers[] = new StackOverflowSynchronizedWorker[THREADS];
        Thread threads[] = new Thread[THREADS];
        for (int i = 0; i < threads.length; i++) {
            workers[i] = new StackOverflowSynchronizedThreads();
            workers[i].depthToTry = 100 * maxDepth;
            workers[i].cycles = CYCLES;
            threads[i] = TestThreadFactory.newThread(workers[i]);
            threads[i].start();
        }
        for (int i = 0; i < threads.length; i++) {
            if (threads[i].isAlive()) {
                try {
                    threads[i].join();
                } catch (InterruptedException exception) {
                    throw new RuntimeException(exception);
                }
            }
        }
        //
        // Check if unexpected exceptions were thrown:
        //
        for (int i = 0; i < threads.length; i++) {
            if (workers[i].thrown != null) {
                workers[i].thrown.printStackTrace();
                throw new RuntimeException("Exception in the thread " + threads[i], workers[i].thrown);
            }
        }
    }

    synchronized void recurse(int depth) {
        if (depth > 0) {
            recurse(depth - 1);
        }
    }
}

abstract class StackOverflowSynchronizedWorker implements Runnable {
    //
    // Pure virtual method:
    //
    abstract void recurse(int depth);

    Throwable thrown = null;
    int depthToTry;
    int cycles;

    public void run() {
        //
        // Provoke multiple stack overflows:
        //
        for (int i = 0; i < cycles; i++) {
            try {
                recurse(depthToTry);
                throw new Exception(
                        "TEST_RFE: no stack overflow thrown" +
                                ", need to try deeper recursion?");

            } catch (StackOverflowError | OutOfMemoryError err) {
                // It's OK
            } catch (Throwable throwable) {
                // It isn't OK!
                thrown = throwable;
                break;
            }
        }
    }
}
