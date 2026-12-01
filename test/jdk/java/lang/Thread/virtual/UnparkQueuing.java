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
 * @bug 8398545
 * @summary Test virtual thread unparking a lot of virtual threads pushes their tasks
 *    to the carrier thread's queue and external queues
 * @requires vm.continuations
 * @requires test.thread.factory != "Virtual"
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm -Djdk.virtualThreadScheduler.parallelism=1
 *     -Djdk.virtualThreadScheduler.maxPoolSize=1 ${test.main.class}
 */

import java.lang.management.ManagementFactory;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ForkJoinWorkerThread;
import java.util.concurrent.locks.LockSupport;
import jdk.management.VirtualThreadSchedulerMXBean;

import jdk.test.lib.thread.VThreadRunner;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.BeforeAll;
import static org.junit.jupiter.api.Assertions.*;

class UnparkQueuing {

    @BeforeAll
    static void checkParallelism() {
        int parallelism = ManagementFactory
                .getPlatformMXBean(VirtualThreadSchedulerMXBean.class)
                .getParallelism();
        assertEquals(1, parallelism);
    }

    @Test
    void testUnpark() throws Exception {

        // Start lots of virtual threads that park
        List<Thread> threads = new ArrayList<>();
        for (int i = 0; i < 100; i++) {
            var ready = new CountDownLatch(1);
            var thread = Thread.ofVirtual().start(() -> {
                ready.countDown();
                LockSupport.park();
            });
            ready.await();
            await(thread, Thread.State.WAITING);
            threads.add(thread);
        }

        // Capture queue counts before and after unparking all virtual threads
        int[] beforeUnpark = new int[2];
        int[] afterUnpark = new int[2];
        try {
            VThreadRunner.run(() -> {
                ForkJoinWorkerThread carrier = findCarrier();

                // queue counts before unparking all
                beforeUnpark[0] = carrier.getQueuedTaskCount();
                beforeUnpark[1] = carrier.getPool().getQueuedSubmissionCount();

                threads.forEach(LockSupport::unpark);

                // queue counts after unparking all
                afterUnpark[0] = carrier.getQueuedTaskCount();
                afterUnpark[1] = carrier.getPool().getQueuedSubmissionCount();
            });
        } finally {
            for (Thread t : threads) {
                LockSupport.unpark(t);
                t.join();
            }
        }

        // tasks should be pushed to local queue and external queues
        int pushedToThreadQueue = afterUnpark[0] - beforeUnpark[0];
        int pushedToExternalQueues = afterUnpark[1] - beforeUnpark[1];
        assertTrue(pushedToThreadQueue > 0, "No tasks pushed to task queue");
        assertTrue(pushedToExternalQueues > 0, "No tasks pushed to external queues");
        assertTrue((pushedToThreadQueue + pushedToExternalQueues) >= threads.size(),
                "Expected " + threads.size() + " tasks queued");
    }

    /**
     * Returns the ForkJoinWorkerThread carrying the current virtual thread.
     */
    private static ForkJoinWorkerThread findCarrier() {
        assertTrue(Thread.currentThread().isVirtual());
        return Thread.getAllStackTraces()
                .keySet()
                .stream()
                .filter(t -> t instanceof ForkJoinWorkerThread wt
                        && wt.getThreadGroup().getName().equals("CarrierThreads"))
                .map(ForkJoinWorkerThread.class::cast)
                .findAny()
                .orElseThrow();
    }

    /**
     * Waits for a thread to reach a given state.
     */
    private static void await(Thread thread, Thread.State expectedState) throws Exception {
        Thread.State state = thread.getState();
        while (state != expectedState) {
            assertTrue(state != Thread.State.TERMINATED, "Thread has terminated");
            Thread.sleep(10);
            state = thread.getState();
        }
    }

}
