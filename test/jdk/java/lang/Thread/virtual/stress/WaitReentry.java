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
 * @bug 8400613
 * @summary Stress test the Object.wait monitor reentry path after interrupt to ensure the thread state
 *    is RUNNABLE when it continues execution
 * @requires vm.continuations
 * @run main/othervm WaitReentry 256 20 0
 */

/*
 * @test
 * @summary Stress test the Object.wait monitor reentry path after timeout to ensure the thread state
 *    is RUNNABLE when it continues execution
 * @requires vm.continuations
 * @run main/othervm WaitReentry 256 20 1
 */

/*
 * @test
 * @summary Stress test the Object.wait monitor reentry path after notification to ensure the thread state
 *    is RUNNABLE when it continues execution
 * @requires vm.continuations
 * @run main/othervm WaitReentry 256 20 2
 */

import java.time.Instant;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicReference;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;

public class WaitReentry {
    private enum Wakeup { INTERRUPT, TIMEOUT, NOTIFICATION }

    public static void main(String[] args) throws Exception {
        int threadCount = args.length > 0 ? Integer.parseInt(args[0]) : 256;
        int iterations = args.length > 1 ? Integer.parseInt(args[1]) : 100;
        int mode = args.length > 2 ? Integer.parseInt(args[2]) : 0;
        Wakeup wakeup = switch (mode) {
            case 0 -> Wakeup.INTERRUPT;
            case 1 -> Wakeup.TIMEOUT;
            case 2 -> Wakeup.NOTIFICATION;
            default -> throw new IllegalArgumentException("Unknown wakeup mode: " + mode);
        };

        for (int i = 0; i < iterations; i++) {
            test(threadCount, wakeup);
        }
    }

    public static void test(int threadCount, Wakeup wakeup) throws Exception {
        var lock = new Object();
        var threads = new ArrayList<Thread>();
        var threadStates = new ConcurrentHashMap<Thread.State, Integer>();
        var interruptedStatus = new ConcurrentHashMap<Boolean, Integer>();
        var ex = new AtomicReference<Throwable>();

        var started = new CountDownLatch(threadCount);
        var builder = Thread.ofVirtual().uncaughtExceptionHandler((_, e) -> ex.compareAndSet(null, e));
        for (int i = 0; i < threadCount; i++) {
            Thread vthread = builder.start(() -> {
                synchronized (lock) {
                    started.countDown();
                    try {
                        switch (wakeup) {
                            case INTERRUPT -> {
                                for (;;) {
                                    lock.wait();
                                }
                            }
                            case TIMEOUT -> lock.wait(50);
                            case NOTIFICATION -> lock.wait();
                        }
                    } catch (InterruptedException e) {
                        if (wakeup != Wakeup.INTERRUPT) {
                            throw new RuntimeException("Unexpected interrupt", e);
                        }
                    }
                    Thread t = Thread.currentThread();
                    threadStates.merge(t.getState(), 1, Integer::sum);
                    interruptedStatus.merge(t.isInterrupted(), 1, Integer::sum);
                }
            });
            threads.add(vthread);
        }

        started.await();
        if (wakeup == Wakeup.INTERRUPT) {
            for (Thread vthread : threads) {
                while (vthread.getState() != Thread.State.WAITING) {
                    Thread.sleep(10);
                }
            }
            threads.forEach(Thread::interrupt);
        } else if (wakeup == Wakeup.NOTIFICATION) {
            synchronized (lock) {
                lock.notifyAll();
            }
        }

        for (Thread vthread : threads) {
            vthread.join();
        }

        if (ex.get() != null) {
            throw new RuntimeException("Virtual thread failed", ex.get());
        }

        // all threads should have continued with a thread state of RUNNABLE
        System.out.println(Instant.now() + " " + wakeup + " " + threadStates);
        int totalCount = threadStates.values()
                .stream()
                .mapToInt(Integer::intValue)
                .sum();
        if (totalCount != threadCount) {
            throw new RuntimeException(totalCount + " states recorded, expected " + threadCount);
        }
        int runnableCount = threadStates.getOrDefault(Thread.State.RUNNABLE, 0);
        if (runnableCount != threadCount) {
            throw new RuntimeException((totalCount - runnableCount) + " unexpected states");
        }

        // all threads should have continued with their interrupted status clear
        int interruptedSetCount = interruptedStatus.getOrDefault(Boolean.TRUE, 0);
        if (interruptedSetCount > 0) {
            throw new RuntimeException(interruptedSetCount + " threads had interrupted status set");
        }
    }
}
