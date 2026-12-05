/*
 * Copyright (c) 2013, 2026, Oracle and/or its affiliates. All rights reserved.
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

package jdk.jfr.event.runtime;

import static jdk.test.lib.Asserts.assertFalse;
import static jdk.test.lib.Asserts.assertTrue;

import java.util.List;

import jdk.jfr.Recording;
import jdk.jfr.consumer.RecordedClass;
import jdk.jfr.consumer.RecordedEvent;
import jdk.jfr.consumer.RecordedThread;
import jdk.test.lib.Asserts;
import jdk.test.lib.jfr.EventNames;
import jdk.test.lib.jfr.Events;

/**
 * @test id=platform
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.runtime.TestJavaMonitorWaitTimeOut platform
 */

/**
 * @test id=virtual
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.runtime.TestJavaMonitorWaitTimeOut virtual
 */

public class TestJavaMonitorWaitTimeOut {

    static final class Lock {

    }

    private static final String THREAD_NAME = "Notifier";

    static class Notifier implements Runnable {
        private final Object lock;

        Notifier(Object lock) {
            this.lock = lock;
        }

        public void run() {
            synchronized (lock) {
                lock.notify();
            }
        }
    }

    public static void main(String[] args) throws Throwable {
        boolean testVirtual = args.length > 0 && args[0].equals("virtual");
        Thread.Builder builder = testVirtual ? Thread.ofVirtual() : Thread.ofPlatform();

        try (Recording recording = new Recording()) {
            recording.enable(EventNames.JavaMonitorWait).withoutThreshold();
            recording.start();

            Lock lock = new Lock();
            Thread waitThread1 = builder.start(() -> {
                try {
                    synchronized (lock) {
                        // event without notifier, should be null
                        lock.wait(2000);
                    }
                } catch (InterruptedException e) {}
            });
            waitThread1.join();

            Thread notifier = builder.name(THREAD_NAME).unstarted(new Notifier(lock));
            Thread waitThread2 = builder.start(() -> {
                try {
                    synchronized (lock) {
                        notifier.start();
                        // event with a notifier
                        lock.wait(1_000_000);
                        notifier.join();
                    }
                } catch (InterruptedException e) {}
            });
            waitThread2.join();

            Thread waitThread3 = builder.start(() -> {
                try {
                    synchronized (lock) {
                        // event without a notifier, should be null
                        lock.wait(2100);
                    }
                } catch (InterruptedException e) {}
            });
            waitThread3.join();

            recording.stop();
            List<RecordedEvent> events = Events.fromRecording(recording);
            for (RecordedEvent e : events) {
                if (isWaitEvent(e)) {
                    System.out.println(e);
                }
            }
            assertTimeOutEvent(events, 2000, waitThread1, null);
            assertTimeOutEvent(events, 1_000_000, waitThread2, notifier);
            assertTimeOutEvent(events, 2100, waitThread3, null);
        }
    }

    private static boolean isWaitEvent(RecordedEvent event) {
        RecordedClass t = event.getValue("monitorClass");
        return t != null && t.getName().equals(Lock.class.getName());
    }

    private static void assertTimeOutEvent(List<RecordedEvent> events, long timeout, Thread waitThread, Thread notifier) {
        boolean isAnyFound = false;
        for (RecordedEvent e : events) {
            if (isWaitEvent(e)) {
                Long l = e.getValue("timeout");
                if (l == timeout) {
                    assertFalse(isAnyFound, "Found more than 1 event");
                    isAnyFound = true;

                    Events.assertEventThread(e, waitThread);
                    Events.assertField(e, "address").notEqual(0L);
                    Events.assertField(e, "timedOut").equal(notifier == null);
                    Events.assertTopFrame(e, Object.class, "wait0");
                    if (notifier == null) {
                        Events.assertField(e, "notifier").isNull();
                        long duration = e.getDuration().toMillis();
                        assertTrue(duration >= timeout - 100, "Duration " + duration + "ms, expected >= " + (timeout - 100) + "ms");
                    } else {
                        Events.assertEventThread(e, "notifier", notifier);
                    }
                }
            }
        }
        assertTrue(isAnyFound, "Correct event not found");
    }
}
