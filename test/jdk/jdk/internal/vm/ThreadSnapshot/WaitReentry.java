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
 * @bug 8399622
 * @summary Test that a ThreadSnapshot is consistent when the target thread is doing
 *    Object.wait() reentry after notification
 * @modules java.base/jdk.internal.vm
 * @run main/othervm ${test.main.class}
 * @run main/othervm ${test.main.class} virtual
 */

import java.util.concurrent.Phaser;
import java.util.concurrent.Semaphore;
import java.util.concurrent.atomic.AtomicReference;
import java.util.stream.IntStream;
import jdk.internal.vm.ThreadSnapshot;

public class WaitReentry {
    private static final int ROUNDS = 20_000;

    private static final Object lock = new Object();

    // Release a permit to let the waiter start the next round
    private static final Semaphore readyToStart = new Semaphore(0);

    // Release a permit just before calling wait() to signal the notifier
    private static final Semaphore readyToWait = new Semaphore(0);

    // After notifying the waiter, hold the monitor until the sampler is ready
    private static final Phaser samplingBarrier = new Phaser(2);

    // The most recent round completed by the waiter
    private static volatile int completedRound;

    // The last round in which the notifier called notifyAll(), guarded by lock.
    private static int notifyRound;

    public static void main(String[] args) throws Exception {
        boolean virtual = (args.length > 0) && args[0].equals("virtual");

        // Start waiter thread
        var waiterException = new AtomicReference<Throwable>();
        Thread waiter = (virtual ? Thread.ofVirtual() : Thread.ofPlatform().daemon())
                .uncaughtExceptionHandler((_, e) -> {
                    waiterException.set(e);
                    samplingBarrier.forceTermination();
                })
                .start(() -> waiterLoop());

        // Start notifier thread
        var notifierException = new AtomicReference<Throwable>();
        Thread notifier = Thread.ofPlatform().daemon()
                .uncaughtExceptionHandler((_, e) -> {
                    notifierException.set(e);
                    samplingBarrier.forceTermination();
                })
                .start(() -> notifierLoop());

        for (int round = 1; round <= ROUNDS; round++) {
            readyToStart.release();
            if (samplingBarrier.arriveAndAwaitAdvance() < 0) {
                // The waiter or notifier has terminated
                break;
            }

            while (completedRound < round) {
                ThreadSnapshot snapshot = ThreadSnapshot.of(waiter);
                if (snapshot == null) {
                    // Waiter has terminated, okay if this is the final round
                    if (round != ROUNDS || completedRound != ROUNDS) {
                        throw new RuntimeException("Waiter terminated", waiterException.get());
                    }
                    break;
                }

                // Need Object.wait0() to be top frame
                StackTraceElement[] stack = snapshot.stackTrace();
                if (stack.length == 0 || !stack[0].getClassName().equals("java.lang.Object")
                        || !stack[0].getMethodName().equals("wait0")) {
                    continue;
                }

                // Check snapshot is consistent
                Thread.State state = snapshot.threadState();
                boolean ownsLock = IntStream.range(0, stack.length)
                        .anyMatch(depth -> snapshot.ownedMonitorsAt(depth)
                                .anyMatch(monitor -> monitor == lock));
                if (state == Thread.State.BLOCKED && ownsLock) {
                    throw new RuntimeException("BLOCKED but owns lock");
                }
                if (state == Thread.State.BLOCKED && snapshot.blockedOn() != lock) {
                    throw new RuntimeException("BLOCKED but blockedOn = " + snapshot.blockedOn());
                }
                if (ownsLock && state != Thread.State.RUNNABLE) {
                    throw new RuntimeException("Owns lock but state = " + state);
                }
            }
        }

        if (completedRound == ROUNDS) {
            waiter.join();
            notifier.join();
        }

        if (waiterException.get() instanceof Throwable ex) {
            throw new RuntimeException("Waiter failed", ex);
        }
        if (notifierException.get() instanceof Throwable ex) {
            throw new RuntimeException("Notifier failed", ex);
        }
    }

    /**
     * Waits for notification at each round.
     */
    private static void waiterLoop() {
        for (int round = 1; round <= ROUNDS; round++) {
            readyToStart.acquireUninterruptibly();
            synchronized (lock) {
                readyToWait.release();
                try {
                    while (notifyRound < round) {
                        lock.wait();
                    }
                } catch (InterruptedException ex) {
                    throw new RuntimeException("Waiter was interrupted", ex);
                }
            }
            completedRound = round;
        }
    }

    /**
     * Notifies waiter at each round.
     */
    private static void notifierLoop() {
        for (int round = 1; round <= ROUNDS; round++) {
            readyToWait.acquireUninterruptibly();
            synchronized (lock) {
                notifyRound = round;
                lock.notifyAll();

                // Wait for the main thread/sampler before releasing
                samplingBarrier.arriveAndAwaitAdvance();

                // Short delay to give main thread/sampler a better chance to catch the wait
                long deadline = System.nanoTime() + (round % 16) * 500L;
                while (System.nanoTime() < deadline) {
                    Thread.onSpinWait();
                }
            }
        }
    }
}
