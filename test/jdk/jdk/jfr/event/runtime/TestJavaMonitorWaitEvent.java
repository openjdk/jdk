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

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.CountDownLatch;

import jdk.jfr.Event;
import jdk.jfr.Recording;
import jdk.jfr.consumer.RecordedEvent;
import jdk.test.lib.jfr.EventNames;
import jdk.test.lib.jfr.Events;
import jdk.test.lib.thread.XRun;

/**
 * @test id=platform
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.runtime.TestJavaMonitorWaitEvent platform
 */

/**
 * @test id=virtual
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.runtime.TestJavaMonitorWaitEvent virtual
 */

public class TestJavaMonitorWaitEvent {

    private final static String EVENT_NAME = EventNames.JavaMonitorWait;

    static class WaitMarker extends Event {
    }

    static class Lock {
    }

    public static void main(String[] args) throws Throwable {
        boolean testVirtual = args.length > 0 && args[0].equals("virtual");
        Thread.Builder builder = testVirtual ? Thread.ofVirtual() : Thread.ofPlatform();

        Recording recording = new Recording();
        recording.enable(EVENT_NAME).withoutThreshold();
        recording.enable(WaitMarker.class).withoutThreshold();
        recording.start();

        final Lock lock = new Lock();
        final AtomicBoolean waitReady = new AtomicBoolean();
        Thread waitThread = builder.start(new XRun() {
            @Override
            public void xrun() throws Throwable {
                synchronized (lock) {
                    waitReady.set(true);
                    lock.wait();
                }
            }
        });

        try {
            await(waitReady, waitThread, Thread.State.WAITING);
            synchronized (lock) {
                WaitMarker marker = new WaitMarker();
                marker.begin();
                marker.commit();
                lock.notifyAll();
            }
        } finally {
            waitThread.join();
            recording.stop();
        }

        var events = Events.fromRecording(recording);
        RecordedEvent markerEvent = events.stream()
                .filter(e -> e.getEventType().getName().equals(WaitMarker.class.getName()))
                .findFirst()
                .orElseThrow(() -> new AssertionError("Wait marker not found"));

        boolean isAnyFound = false;
        for (RecordedEvent event : events) {
            System.out.println("Event:" + event);
            if (event == markerEvent) {
                continue;
            }
            if (isMyLock(Events.assertField(event, "monitorClass.name").getValue())) {
                assertFalse(isAnyFound, "Found more than 1 event");
                isAnyFound = true;

                Events.assertEventThread(event, waitThread);
                Events.assertField(event, "address").notEqual(0L);
                Events.assertField(event, "timeout").equal(0L);
                Events.assertField(event, "timedOut").equal(false);
                Events.assertEventThread(event, "notifier", Thread.currentThread());
                Events.assertTopFrame(event, Object.class, "wait0");
                assertFalse(event.getStartTime().isAfter(markerEvent.getStartTime()),
                            "Wait event starts after the marker: " + event);
                assertFalse(event.getEndTime().isBefore(markerEvent.getEndTime()),
                            "Wait event ends before the marker: " + event);
            }
        }
        assertTrue(isAnyFound, "Correct event not found");
    }

    private static boolean isMyLock(String className) {
        return Lock.class.getName().replace('.', '/').equals(className);
    }

    private static void await(AtomicBoolean ready, Thread thread, Thread.State expectedState) throws InterruptedException {
        while (!ready.get()) {
            Thread.sleep(10);
        }
        Thread.State state = thread.getState();
        while (state != expectedState) {
            Thread.sleep(10);
            state = thread.getState();
        }
    }
}
