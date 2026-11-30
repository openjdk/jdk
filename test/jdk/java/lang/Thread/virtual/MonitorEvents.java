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
 * @summary Test JFR jdk.JavaMonitorEnter and jdk.JavaMonitorWait events
 *          for contended monitor enter and Object.wait
 * @requires vm.continuations & vm.hasJFR
 * @modules jdk.jfr jdk.management
 * @library /test/lib
 * @run junit/othervm --enable-native-access=ALL-UNNAMED MonitorEvents
 */

import java.io.PrintStream;
import java.util.List;
import jdk.jfr.Recording;

import java.util.concurrent.atomic.AtomicBoolean;

import jdk.jfr.consumer.RecordedEvent;

import jdk.test.lib.jfr.Events;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import static org.junit.jupiter.api.Assertions.*;

class MonitorEvents {
    // log to System.err so inlined with JUnit output
    private static final PrintStream log = System.err;

    // block or wait for 2s to allow minimum event duration be tested
    private static final int DELAY = 2000;

    class FooLock {}

    private static void enterMonitor(FooLock lock, AtomicBoolean ready) {
        ready.set(true);
        synchronized (lock) { // blocks here
        }
    }

    /**
     * Test jdk.JavaMonitorEnter recorded for a contended monitor enter.
     */
    @Test
    void testContentedMonitorEnter() throws Exception {
        try (Recording recording = new Recording()) {
            recording.enable("jdk.JavaMonitorEnter").withStackTrace();
            recording.start();

            Thread vthread;
            try {
                FooLock lock = new FooLock();

                synchronized (lock) {
                    // start virtual thread that blocks trying to acquire monitor
                    var ready = new AtomicBoolean();
                    vthread = Thread.ofVirtual().start(() -> enterMonitor(lock, ready));
                    await(ready, vthread, Thread.State.BLOCKED);

                    // sleep before releasing to ensure virtual thread is blocked for >= 2s
                    Thread.sleep(DELAY);
                }
                vthread.join();
            } finally {
                recording.stop();
            }

            RecordedEvent event = findEvent(recording, "jdk.JavaMonitorEnter");
            testMonitorEnterEvent(event, vthread, Thread.currentThread(), MonitorEvents.class, "enterMonitor", DELAY);
        }
    }

    /**
     * Test jdk.JavaMonitorEnter recorded for a contended monitor reenter on Object.wait.
     */
    @Test
    void testContentedMonitorReenter() throws Exception {
        try (Recording recording = new Recording()) {
            recording.enable("jdk.JavaMonitorEnter").withStackTrace();
            recording.start();

            Thread vthread;
            try {
                FooLock lock = new FooLock();

                var ready = new AtomicBoolean();
                vthread = Thread.ofVirtual().start(() -> {
                    synchronized (lock) {
                        ready.set(true);
                        try {
                            lock.wait();
                        } catch (InterruptedException e) {
                        }
                    }
                });
                await(ready, vthread, Thread.State.WAITING);

                synchronized (lock) {
                    vthread.interrupt();
                    await(ready, vthread, Thread.State.BLOCKED);

                    // sleep before releasing to ensure virtual thread is blocked for >= 2s
                    Thread.sleep(DELAY);
                }
                vthread.join();
            } finally {
                recording.stop();
            }

            RecordedEvent event = findEvent(recording, "jdk.JavaMonitorEnter");
            testMonitorEnterEvent(event, vthread, Thread.currentThread(), Object.class, "wait0", DELAY);
        }
    }

    /**
     * Test jdk.JavaMonitorWait recorded for Object.wait when notified.
     */
    @ParameterizedTest
    @ValueSource(booleans = { true, false })
    void testObjectWaitNotify(boolean timed) throws Exception {
        testObjectWait(timed, true, false);
    }

    /**
     * Test jdk.JavaMonitorWait recorded for Object.wait when interrupted.
     */
    @ParameterizedTest
    @ValueSource(booleans = { true, false })
    void testObjectWaitInterrupt(boolean timed) throws Exception {
        testObjectWait(timed, false, true);
    }

    /**
     * Test jdk.JavaMonitorWait recorded for timed Object.wait when timed-out.
     */
    @Test
    void testObjectWaitTimeOut() throws Exception {
        testObjectWait(true, false, false);
    }

    /**
     * Test jdk.JavaMonitorWait recorded for Object.wait.
     * @param timed true for a timed-wait, false for an untimed-wait
     * @param notify true to notify the thread
     * @param interrupt true to interrupt the thread
     */
    private void testObjectWait(boolean timed, boolean notify, boolean interrupt) throws Exception {
        try (Recording recording = new Recording()) {
            recording.enable("jdk.JavaMonitorWait").withStackTrace();
            recording.start();

            Thread vthread;
            long waitTime;
            try {
                FooLock lock = new FooLock();
                boolean timeOutCase = !notify && !interrupt;
                waitTime = timeOutCase ? DELAY : Long.MAX_VALUE;

                // start virtual thread that waits in Object.wait
                var ready = new AtomicBoolean();
                vthread = Thread.ofVirtual().start(() -> {
                    synchronized (lock) {
                        ready.set(true);
                        try {
                            if (timed) {
                                lock.wait(waitTime);
                            } else {
                                lock.wait();
                            }
                        } catch (InterruptedException e) {
                        }
                    }
                });

                if (timeOutCase) {
                    await(ready, vthread);
                } else {
                    await(ready, vthread, timed ? Thread.State.TIMED_WAITING : Thread.State.WAITING);

                    // sleep to ensure virtual thread waits for >= 2s
                    Thread.sleep(DELAY);

                    if (interrupt) {
                        vthread.interrupt();
                    } else {
                        synchronized (lock) {
                            lock.notify();
                        }
                    }
                }
                vthread.join();
            } finally {
                recording.stop();
            }

            RecordedEvent event = findEvent(recording, "jdk.JavaMonitorWait");
            testMonitorWaitEvent(event, vthread, Thread.currentThread(), timed, waitTime, notify, interrupt, DELAY);
        }
    }

    private void testMonitorEnterEvent(RecordedEvent event,
                                       Thread vthread,
                                       Thread previousOwner,
                                       Class topFrameClass,
                                       String topFrameMethod,
                                       int minDuration) {
        assertTrue(vthread.isVirtual());
        assertEquals(vthread.threadId(), event.getThread().getJavaThreadId());

        assertEquals(previousOwner.threadId(), event.getThread("previousOwner").getJavaThreadId());
        Events.assertTopFrame(event, topFrameClass, topFrameMethod);

        long duration = event.getDuration().toMillis();
        assertTrue(duration >= (minDuration - 100),
                "Duration " + duration + "ms, expected >= " + minDuration + "ms");
    }

    private void testMonitorWaitEvent(RecordedEvent event,
                                      Thread vthread,
                                      Thread mainThread,
                                      boolean timed,
                                      long waitTime,
                                      boolean notifyCase,
                                      boolean interruptCase,
                                      int minDuration) {
        assertTrue(vthread.isVirtual());
        assertEquals(vthread.threadId(), event.getThread().getJavaThreadId());

        if (notifyCase) {
            assertEquals(mainThread.threadId(), event.getThread("notifier").getJavaThreadId());
        } else {
            assertEquals(null, event.getThread("notifier"));
        }

        assertEquals(timed ? waitTime : 0L, event.getLong("timeout"));
        assertEquals(!notifyCase && !interruptCase, event.getBoolean("timedOut"));

        Events.assertTopFrame(event, Object.class, "wait0");

        long duration = event.getDuration().toMillis();
        assertTrue(duration >= (minDuration - 100),
                "Duration " + duration + "ms, expected >= " + minDuration + "ms");
    }

    private RecordedEvent findEvent(Recording recording, String eventName) throws Exception {
      List<RecordedEvent> events = Events.fromRecording(recording).stream()
              .filter(e -> e.getEventType().getName().equals(eventName))
              .filter(e -> FooLock.class.getName().equals(e.getClass("monitorClass").getName()))
              .toList();
      log.println(events);
      assertEquals(1, events.size(), "Expected one event for FooLock");
      return events.get(0);
    }

    /**
     * Waits for ready to become true, then waits for the thread to get to the given state.
     */
    private void await(AtomicBoolean ready,
                       Thread thread,
                       Thread.State expectedState) throws InterruptedException {
        while (!ready.get()) {
            Thread.sleep(10);
        }
        Thread.State state = thread.getState();
        while (state != expectedState) {
            Thread.sleep(10);
            state = thread.getState();
        }
    }

    /**
     * Waits for ready to become true.
     */
    private void await(AtomicBoolean ready, Thread thread) throws InterruptedException {
        while (!ready.get()) {
            Thread.sleep(10);
        }
    }
}
