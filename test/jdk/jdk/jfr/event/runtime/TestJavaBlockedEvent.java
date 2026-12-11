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
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ThreadFactory;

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
 * @run main/othervm jdk.jfr.event.runtime.TestJavaBlockedEvent platform
 */

/**
 * @test id=virtual
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.runtime.TestJavaBlockedEvent virtual
 */

public class TestJavaBlockedEvent {
    private static final String EVENT_NAME = EventNames.JavaMonitorEnter;

    static class BlockingMarker extends Event {
    }

    static class Lock {
    }

    private static void enterMonitor(Lock lock, AtomicBoolean ready) {
        ready.set(true);
        synchronized (lock) { // blocks here
        }
    }

    public static void main(String[] args) throws Throwable {
        boolean testVirtual = args.length > 0 && args[0].equals("virtual");
        Thread.Builder builder = testVirtual ? Thread.ofVirtual() : Thread.ofPlatform();

        Recording recording = new Recording();
        recording.enable(EVENT_NAME).withoutThreshold();
        recording.enable(BlockingMarker.class).withoutThreshold();
        recording.start();

        final Lock lock = new Lock();
        final CountDownLatch blockerInLock = new CountDownLatch(1);
        final CountDownLatch blockingFinished = new CountDownLatch(1);
        Thread blockerThread = builder.start(new XRun() {
            @Override
            public void xrun() throws Throwable {
                synchronized (lock) {
                    blockerInLock.countDown();
                    blockingFinished.await();
                }
            }
        });
        blockerInLock.await();

        final AtomicBoolean blockedReady = new AtomicBoolean();
        Thread blockedThread = builder.start(() -> enterMonitor(lock, blockedReady));
        await(blockedReady, blockedThread, Thread.State.BLOCKED);

        BlockingMarker marker = new BlockingMarker();
        marker.begin();
        marker.commit();
        blockingFinished.countDown();

        blockedThread.join();
        blockerThread.join();
        recording.stop();

        List<RecordedEvent> events = Events.fromRecording(recording);
        RecordedEvent markerEvent = events.stream()
                .filter(e -> e.getEventType().getName().equals(BlockingMarker.class.getName()))
                .findFirst()
                .orElseThrow(() -> new AssertionError("Blocking marker not found"));
        boolean isAnyFound = false;
        for (RecordedEvent event : events) {
            System.out.println("Event:" + event);
            if (event == markerEvent) {
                continue;
            }
            if (isMyLock(Events.assertField(event, "monitorClass.name").getValue())) {
                assertFalse(isAnyFound, "Found multiple events");
                isAnyFound = true;

                Events.assertEventThread(event, blockedThread);
                Events.assertEventThread(event, "previousOwner", blockerThread);
                Events.assertField(event, "address").above(0L);
                Events.assertTopFrame(event, TestJavaBlockedEvent.class, "enterMonitor");
                assertFalse(event.getStartTime().isAfter(markerEvent.getStartTime()),
                            "Monitor enter starts after the marker: " + event);
                assertFalse(event.getEndTime().isBefore(markerEvent.getEndTime()),
                            "Monitor enter ends before the marker: " + event);
            }
        }
        assertTrue(isAnyFound, "No blocking event from " + blockedThread.getName());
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
