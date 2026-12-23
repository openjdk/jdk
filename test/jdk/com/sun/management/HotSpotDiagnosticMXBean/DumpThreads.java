/*
 * Copyright (c) 2021, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @bug 8284161 8287008 8309406 8356870 8365057 8394915 8399622
 * @summary Basic test for com.sun.management.HotSpotDiagnosticMXBean.dumpThreads
 * @requires vm.continuations
 * @modules java.base/java.lang:+open java.base/jdk.internal.vm jdk.management
 * @library /test/lib
 * @run junit/othervm -XX:CompileCommand=exclude,DumpThreads::lambda$testWaitingOnClassInit*
 *     --enable-native-access=ALL-UNNAMED DumpThreads
 * @run junit/othervm -XX:CompileCommand=exclude,DumpThreads::lambda$testWaitingOnClassInit*
 *     --enable-native-access=ALL-UNNAMED -Djdk.trackAllThreads DumpThreads
 * @run junit/othervm -XX:CompileCommand=exclude,DumpThreads::lambda$testWaitingOnClassInit*
 *     --enable-native-access=ALL-UNNAMED -Djdk.trackAllThreads=true DumpThreads
 * @run junit/othervm -XX:CompileCommand=exclude,DumpThreads::lambda$testWaitingOnClassInit*
 *     --enable-native-access=ALL-UNNAMED -Djdk.trackAllThreads=false DumpThreads
 */

import java.lang.management.ManagementFactory;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Path;
import java.time.ZonedDateTime;
import java.util.Arrays;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ForkJoinPool;
import java.util.concurrent.ForkJoinWorkerThread;
import java.util.concurrent.StructuredTaskScope;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.locks.LockSupport;
import java.util.concurrent.locks.ReentrantLock;
import java.util.stream.Collectors;
import java.util.stream.Stream;
import java.util.regex.Pattern;
import java.util.regex.Matcher;
import com.sun.management.HotSpotDiagnosticMXBean;
import com.sun.management.HotSpotDiagnosticMXBean.ThreadDumpFormat;
import static java.lang.Thread.State.*;

import jdk.test.lib.threaddump.ThreadDump;
import jdk.test.lib.thread.VThreadPinner;
import jdk.test.lib.thread.VThreadRunner;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.MethodSource;
import org.junit.jupiter.params.provider.ValueSource;
import static org.junit.jupiter.api.Assertions.*;
import static org.junit.jupiter.api.Assumptions.*;

class DumpThreads {
    private static boolean trackAllThreads;

    @BeforeAll
    static void setup() throws Exception {
        String s = System.getProperty("jdk.trackAllThreads");
        trackAllThreads = (s == null) || s.isEmpty() || Boolean.parseBoolean(s);

        // need >=2 carriers for testing pinning
        VThreadRunner.ensureParallelism(2);
    }

    /**
     * Test thread dump in plain text format.
     */
    @Test
    void testPlainText() throws Exception {
        List<String> lines = dumpThreadsToPlainText();

        // pid should be on the first line
        String pid = Long.toString(ProcessHandle.current().pid());
        assertEquals(pid, lines.get(0));

        // timestamp should be on the second line
        String secondLine = lines.get(1);
        ZonedDateTime.parse(secondLine);

        // runtime version should be on the third line
        String vs = Runtime.version().toString();
        assertEquals(vs, lines.get(2));

        // dump should include current thread
        Thread currentThread = Thread.currentThread();
        if (trackAllThreads || !currentThread.isVirtual()) {
            ThreadFields fields = findThread(currentThread.threadId(), lines);
            assertNotNull(fields, "current thread not found");
            assertEquals(currentThread.getName(), fields.name());
            assertEquals(currentThread.isVirtual(), fields.isVirtual());
            assertEquals(Objects.toIdentityString(currentThread), fields.threadObj());
        }
    }

    /**
     * Test thread dump in JSON format.
     */
    @Test
    void testJsonFormat() throws Exception {
        ThreadDump threadDump = dumpThreadsToJson();

        // dump should include current thread in the root container
        Thread currentThread = Thread.currentThread();
        if (trackAllThreads || !currentThread.isVirtual()) {
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(currentThread.threadId())
                    .orElse(null);
            assertNotNull(ti, "current thread not found");
            assertEquals(currentThread.isVirtual(), ti.isVirtual());
            assertEquals(Objects.toIdentityString(currentThread), ti.threadObj());
        }
    }

    /**
     * ExecutorService implementations that have their object identity in the container
     * name so they can be found in the JSON format.
     */
    static Stream<ExecutorService> executors() {
        return Stream.of(
                Executors.newFixedThreadPool(1),
                Executors.newVirtualThreadPerTaskExecutor()
        );
    }

    /**
     * Test that a thread container for an executor service is in the JSON format thread dump.
     */
    @ParameterizedTest
    @MethodSource("executors")
    void testThreadContainer(ExecutorService executor) throws Exception {
        try (executor) {
            testThreadContainer(executor, Objects.toIdentityString(executor));
        }
    }

    /**
     * Test that a thread container for the common pool is in the JSON format thread dump.
     */
    @Test
    void testCommonPool() throws Exception {
        testThreadContainer(ForkJoinPool.commonPool(), "ForkJoinPool.commonPool");
    }

    /**
     * Test that the JSON thread dump has a thread container for the given executor.
     */
    private void testThreadContainer(ExecutorService executor, String name) throws Exception {
        var threadRef = new CompletableFuture<Thread>();
        var done = new CountDownLatch(1);
        executor.submit(() -> {
            threadRef.complete(Thread.currentThread());
            done.await();
            return null;
        });
        try {
            // executor managed thread
            Thread thread = threadRef.get();

            // dump threads to file and parse as JSON object
            ThreadDump threadDump = dumpThreadsToJson();

            // find the thread container corresponding to the executor
            var container = threadDump.findThreadContainer(name).orElse(null);
            assertNotNull(container, name + " not found");
            assertFalse(container.owner().isPresent());
            var parent = container.parent().orElse(null);
            assertEquals(threadDump.rootThreadContainer(), parent);

            // find the thread in the thread container
            ThreadDump.ThreadInfo ti = container.findThread(thread.threadId()).orElse(null);
            assertNotNull(ti, "thread not found");

        } finally {
            done.countDown();
        }
    }

    /**
     * ThreadFactory implementations for tests.
     */
    static Stream<ThreadFactory> threadFactories() {
        Stream<ThreadFactory> s = Stream.of(Thread.ofPlatform().factory());
        if (trackAllThreads) {
            return Stream.concat(s, Stream.of(Thread.ofVirtual().factory()));
        } else {
            return s;
        }
    }

    /**
     * Test thread dump with a thread blocked on monitor enter.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testBlockedThread(ThreadFactory factory) throws Exception {
        testBlockedThread(factory, false);
    }

    /**
     * Test thread dump with a thread blocked on monitor enter when pinned.
     */
    @Test
    void testBlockedThreadWhenPinned() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");
        testBlockedThread(Thread.ofVirtual().factory(), true);
    }

    void testBlockedThread(ThreadFactory factory, boolean pinned) throws Exception {
        var lock = new Object();
        String lockAsString = Objects.toIdentityString(lock);
        var started = new CountDownLatch(1);

        Thread thread = factory.newThread(() -> {
            if (pinned) {
                VThreadPinner.runPinned(() -> {
                    started.countDown();
                    synchronized (lock) { }  // blocks
                });
            } else {
                started.countDown();
                synchronized (lock) { }  // blocks
            }
        });

        try {
            synchronized (lock) {
                // start thread and wait for it to block
                thread.start();
                started.await();
                await(thread, Thread.State.BLOCKED);
                long tid = thread.threadId();

                // thread dump in plain text should include thread
                List<String> lines = dumpThreadsToPlainText();
                ThreadFields fields = findThread(tid, lines);
                assertNotNull(fields, "thread not found");
                assertEquals("BLOCKED", fields.state());
                assertTrue(contains(lines, "- waiting to lock <" + lockAsString + ">"));

                // thread dump in JSON format should include thread in root container
                ThreadDump threadDump = dumpThreadsToJson();
                ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                        .findThread(tid)
                        .orElse(null);
                assertNotNull(ti, "thread not found");
                assertEquals("BLOCKED", ti.state());
                assertEquals(lockAsString, ti.blockedOn());
                if (pinned) {
                    long carrierTid = ti.carrier().orElse(-1L);
                    assertNotEquals(-1L, carrierTid, "carrier not found");
                    assertForkJoinWorkerThread(carrierTid);
                }
            }
        } finally {
            thread.join();
        }
    }

    /**
     * Test thread dump with a thread waiting in Object.wait.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testWaitingThread(ThreadFactory factory) throws Exception {
        testWaitingThread(factory, false);
    }

    /**
     * Test thread dump with a thread waiting in Object.wait when pinned.
     */
    @Test
    void testWaitingThreadWhenPinned() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");
        testWaitingThread(Thread.ofVirtual().factory(), true);
    }

    void testWaitingThread(ThreadFactory factory, boolean pinned) throws Exception {
        var lock = new Object();
        String lockAsString = Objects.toIdentityString(lock);
        var started = new CountDownLatch(1);

        Thread thread = factory.newThread(() -> {
            try {
                synchronized (lock) {
                    if (pinned) {
                        VThreadPinner.runPinned(() -> {
                            started.countDown();
                            lock.wait();
                        });
                    } else {
                        started.countDown();
                        lock.wait();
                    }
                }
            } catch (InterruptedException _) {
                // expected
            }
        });

        try {
            // start thread and wait for it to wait in Object.wait
            thread.start();
            started.await();
            await(thread, Thread.State.WAITING);
            long tid = thread.threadId();

            // Take the lock to ensure the wait() has actually released it
            synchronized (lock) {
                // thread dump in plain text should include thread
                List<String> lines = dumpThreadsToPlainText();
                ThreadFields fields = findThread(tid, lines);
                assertNotNull(fields, "thread not found");
                assertEquals("WAITING", fields.state());
                assertTrue(contains(lines, "- waiting on <" + lockAsString + ">"));

                // thread dump in JSON format should include thread in root container
                ThreadDump threadDump = dumpThreadsToJson();
                ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                               .findThread(thread.threadId())
                               .orElse(null);
                assertNotNull(ti, "thread not found");
                assertEquals(ti.isVirtual(), thread.isVirtual());
                assertEquals("WAITING", ti.state());
                assertNull(ti.blockedOn());
                assertEquals(lockAsString, ti.waitingOn());
                assertFalse(ti.ownedMonitors().values().stream()
                              .flatMap(List::stream)
                              .anyMatch(lockAsString::equals),
                            "Waiting thread should not own the monitor");
                if (pinned) {
                    long carrierTid = ti.carrier().orElse(-1L);
                    assertNotEquals(-1L, carrierTid, "carrier not found");
                    assertForkJoinWorkerThread(carrierTid);
                }

                // notify the waiter while holding the monitor so it blocks on reenter
                lock.notifyAll();
                await(thread, Thread.State.BLOCKED);

                // check plain text thread dump has thread in BLOCKED state
                lines = dumpThreadsToPlainText();
                fields = findThread(tid, lines);
                assertNotNull(fields, "thread not found");
                assertEquals("BLOCKED", fields.state());
                assertTrue(contains(lines, "- waiting to lock <" + lockAsString + ">"));

                // thread dump in JSON format should include thread in BLOCKED state
                threadDump = dumpThreadsToJson();
                ti = threadDump.rootThreadContainer()
                        .findThread(thread.threadId())
                        .orElse(null);
                assertNotNull(ti, "thread not found");
                assertEquals("BLOCKED", ti.state());
                assertEquals(lockAsString, ti.blockedOn());
                assertNull(ti.waitingOn());
                assertFalse(ti.ownedMonitors().values().stream()
                              .flatMap(List::stream)
                              .anyMatch(lockAsString::equals),
                        "Blocked thread should not own the monitor");
            }
        } finally {
            thread.interrupt();
            thread.join();
        }
    }

    /**
     * Test thread dumps with threads waiting for another thread to initialize a class.
     */
    @Test
    void testWaitingOnClassInit() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");
        assertFalse(TestClass.Control.ready);
        assertFalse(TestClass.Control.done);

        // start thread to initialize test class
        Thread initializerThread = Thread.ofPlatform().start(TestClass::new);
        var waiterThreads = new ArrayList<Thread>();
        try {
            // wait for thread to start executing class initializer
            while (!TestClass.Control.ready) {
                Thread.sleep(10);
            }

            // start 3 threads that should wait for the class to be initialized
            var started = new CountDownLatch(3);
            Runnable task = () -> {
                started.countDown();
                var _ = new TestClass();
            };
            Thread waiterThread1 = Thread.ofPlatform().start(task);
            Thread waiterThread2 = Thread.ofVirtual().start(task);
            Thread waiterThread3 = Thread.ofVirtual()
                    .start(() -> VThreadPinner.runPinned(task::run));  // pinned
            waiterThreads.add(waiterThread1);
            waiterThreads.add(waiterThread2);
            waiterThreads.add(waiterThread3);
            started.await();

            // thread dump in JSON format until the 3 threads are waiting
            ThreadDump threadDump = dumpThreadsToJson();
            while (true) {
                ThreadDump.ThreadContainer root = threadDump.rootThreadContainer();
                long found = waiterThreads.stream()
                        .map(t -> root.findThread(t.threadId())
                                .orElseGet(() -> fail("thread not found: " + t.threadId())))
                        .filter(ti -> ti.waitingOnClassInitClass() != null)
                        .count();
                if (found >= waiterThreads.size()) {
                    break;
                }
                Thread.sleep(200);
                threadDump = dumpThreadsToJson();
            }

            // test JSON format thread dump has waitingOnClassInit member for each thread
            for (Thread t : waiterThreads) {
                ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                        .findThread(t.threadId())
                        .orElse(null);
                assertNotNull(ti, "thread not found");
                //assertEquals("RUNNABLE", ti.state());
                assertEquals(TestClass.class.getName(), ti.waitingOnClassInitClass());

                // waiterThread3 is pinned so should have a carrier
                long carrierTid = ti.carrier().orElse(-1L);
                if (t == waiterThread3) {
                    assertNotEquals(-1L, carrierTid, "carrier not found");
                    assertForkJoinWorkerThread(carrierTid);
                } else {
                    assertEquals(-1L, carrierTid);
                }
            }

            // test plain format thread dump has waiting line for each thread
            List<String> lines = dumpThreadsToPlainText();
            String expected = "- waiting for initialization of class " + TestClass.class.getName();
            for (Thread waiter : waiterThreads) {
                long tid = waiter.threadId();
                String header = "#" + tid + " ";
                lines.stream()
                        .dropWhile(line -> !line.startsWith(header))
                        .skip(1)
                        .takeWhile(line -> !line.isEmpty())
                        .map(String::stripLeading)
                        .filter(expected::equals)
                        .findFirst()
                        .orElseGet(() -> fail("waiting line missing for thread " + tid));
            }
        } finally {
            TestClass.Control.done = true;
            LockSupport.unpark(initializerThread);
            initializerThread.join();
            for (Thread t : waiterThreads) {
                t.join();
            }
        }
    }

    private static class TestClass {
        static class Control {
            static volatile boolean ready;
            static volatile boolean done;
        }
        static {
            Control.ready = true;
            while (!Control.done) {
                LockSupport.park();
            }
        }
    }

    /**
     * Test thread dump with a thread parked on a j.u.c. lock.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testParkedThread(ThreadFactory factory) throws Exception {
        testParkedThread(factory, false);
    }

    /**
     * Test thread dump with a thread parked on a j.u.c. lock and pinned.
     */
    @Test
    void testParkedThreadWhenPinned() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");
        testParkedThread(Thread.ofVirtual().factory(), true);
    }

    void testParkedThread(ThreadFactory factory, boolean pinned) throws Exception {
        var lock = new ReentrantLock();
        var started = new CountDownLatch(1);

        Thread thread = factory.newThread(() -> {
            if (pinned) {
                VThreadPinner.runPinned(() -> {
                    started.countDown();
                    lock.lock();
                    lock.unlock();
                });
            } else {
                started.countDown();
                lock.lock();
                lock.unlock();
            }
        });

        lock.lock();
        try {
            // start thread and wait for it to park
            thread.start();
            started.await();
            await(thread, Thread.State.WAITING);
            long tid = thread.threadId();

            // thread dump in plain text should include thread
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(tid, lines);
            assertNotNull(fields, "thread not found");
            assertEquals("WAITING", fields.state());
            String line = find(lines, "- parking to wait for <java.util.concurrent.locks.ReentrantLock");
            assertNotNull(line, "parking to wait line not found");
            assertTrue(line.endsWith(">, owner #" + Thread.currentThread().threadId()));

            // thread dump in JSON format should include thread in root container
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(thread.threadId())
                    .orElse(null);
            assertNotNull(ti, "thread not found");
            assertEquals(ti.isVirtual(), thread.isVirtual());

            // thread should be waiting on the ReentrantLock
            assertEquals("WAITING", ti.state());
            String parkBlocker = ti.parkBlocker();
            assertNotNull(parkBlocker);
            assertTrue(parkBlocker.contains("java.util.concurrent.locks.ReentrantLock"));

            // the owner of the parkBlocker should be the current thread
            long ownerTid = ti.parkBlockerOwner().orElse(-1L);
            assertNotEquals(-1L, ownerTid, "parkBlockerOwner not found");
            assertEquals(Thread.currentThread().threadId(), ownerTid);

            if (pinned) {
                long carrierTid = ti.carrier().orElse(-1L);
                assertNotEquals(-1L, carrierTid, "carrier not found");
                assertForkJoinWorkerThread(carrierTid);
            }
        } finally {
            lock.unlock();
            thread.join();
        }
    }

    /**
     * Test thread dump with a thread owning monitors.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testThreadOwnsMonitor(ThreadFactory factory) throws Exception {
        testThreadOwnsMonitor(factory, false);
    }

    @Test
    void testThreadOwnsMonitorWhenPinned() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");
        testThreadOwnsMonitor(Thread.ofVirtual().factory(), true);
    }

    void testThreadOwnsMonitor(ThreadFactory factory, boolean pinned) throws Exception {
        var lock1 = new Object();
        var lock2 = new Object();
        var lock3 = new Object();
        String lock1AsString = Objects.toIdentityString(lock1);
        String lock2AsString = Objects.toIdentityString(lock2);
        String lock3AsString = Objects.toIdentityString(lock3);

        var parkingTask = new ParkingTask();
        Thread thread = factory.newThread(() -> {
            synchronized (lock1) {
                synchronized (lock2) {
                    if (pinned) {
                        VThreadPinner.runPinned(() -> {
                            lockAndRun(lock3, parkingTask);
                        });
                    } else {
                        lockAndRun(lock3, parkingTask);
                    }
                }
            }
        });
        thread.start();

        try {
            // wait for park task to start execution
            parkingTask.awaitStarted();
            long tid = thread.threadId();

            // thread dump in plain text should include thread
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(tid, lines);
            assertNotNull(fields, "thread not found");
            assertTrue(contains(lines, "- locked <" + lock1AsString + ">"));
            assertTrue(contains(lines, "- locked <" + lock2AsString + ">"));
            assertTrue(contains(lines, "- locked <" + lock3AsString + ">"));

            // thread dump in JSON format should include thread in root container
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(tid)
                    .orElse(null);
            assertNotNull(ti, "thread not found");

            // depth -> list of locks
            Map<Integer, List<String>> ownedMonitors = ti.ownedMonitors();

            // lock -> list of depths
            Map<String, List<Integer>> monitorDepths = ownedMonitors.entrySet()
                    .stream()
                    .flatMap(e -> e.getValue()
                            .stream()
                            .map(monitor -> Map.entry(monitor, e.getKey())))
                    .collect(Collectors.groupingBy(
                            Map.Entry::getKey,
                            Collectors.mapping(Map.Entry::getValue, Collectors.toList())
                    ));

            // each lock should be owned
            List<Integer> lock1Depths = monitorDepths.getOrDefault(lock1AsString, List.of());
            List<Integer> lock2Depths = monitorDepths.getOrDefault(lock2AsString, List.of());
            List<Integer> lock3Depths = monitorDepths.getOrDefault(lock3AsString, List.of());
            assertEquals(1, lock1Depths.size());
            assertEquals(1, lock2Depths.size());
            assertEquals(1, lock3Depths.size());

            // lock1 and lock2 owned at the same depth, lock3 is the innermost
            int depth1 = lock1Depths.get(0);
            int depth2 = lock2Depths.get(0);
            int depth3 = lock3Depths.get(0);
            assertEquals(depth1, depth2);
            assertTrue(depth3 < depth1);

        } finally {
            parkingTask.unpark();
            thread.join();
        }
    }

    private void lockAndRun(Object lock, Runnable action) {
        synchronized (lock) {
            action.run();
        }
    }

    /**
     * Test mounted virtual thread.
     */
    @Test
    void testMountedVirtualThread() throws Exception {
        assumeTrue(trackAllThreads, "This test requires all threads to be tracked");

        // start virtual thread that spins until done
        var started = new AtomicBoolean();
        var done = new AtomicBoolean();
        var thread = Thread.ofVirtual().start(() -> {
            started.set(true);
            while (!done.get()) {
                Thread.onSpinWait();
            }
        });

        try {
            // wait for thread to start
            awaitTrue(started);
            long tid = thread.threadId();

            // thread dump in plain text should include thread
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(tid, lines);
            assertNotNull(fields, "thread not found");
            assertTrue(fields.isVirtual());

            // thread dump in JSON format should include thread in root container
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(tid)
                    .orElse(null);
            assertNotNull(ti, "thread not found");
            assertTrue(ti.isVirtual());
            long carrierTid = ti.carrier().orElse(-1L);
            assertNotEquals(-1L, carrierTid, "carrier not found");
            assertForkJoinWorkerThread(carrierTid);
        } finally {
            done.set(true);
            thread.join();
        }
    }

    /**
     * Asserts that the given thread identifier is a ForkJoinWorkerThread.
     */
    private void assertForkJoinWorkerThread(long tid) {
        Thread thread = Thread.getAllStackTraces()
                .keySet()
                .stream()
                .filter(t -> t.threadId() == tid)
                .findAny()
                .orElse(null);
        assertNotNull(thread, "thread " + tid + " not found");
        assertTrue(thread instanceof ForkJoinWorkerThread, "not a ForkJoinWorkerThread");
    }

    /**
     * Test thread waiting in Thread.join.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testThreadJoin(ThreadFactory factory) throws Exception {
        var parkingTask = new ParkingTask();
        Thread parkingThread = factory.newThread(parkingTask);
        Thread joinerThread = factory.newThread(() -> {
            try {
                parkingThread.join();
            } catch (Throwable e) {
                e.printStackTrace();
            }
        });
        parkingThread.start();
        joinerThread.start();
        try {
            // wait for joiner thread to wait in Thread.join
            awaitWaiting(joinerThread, "java.lang.Thread.join");
            long joinerTid = joinerThread.threadId();

            // plain text thread dump
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(joinerTid, lines);
            assertNotNull(fields, "thread not found");
            assertEquals("WAITING", fields.state());

            // JSON thread dump
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(joinerTid)
                    .orElse(null);
            assertNotNull(ti, "Thread " + joinerTid + " not found");

            String expectedWaitingOn = Objects.toIdentityString(parkingThread);

            // plain text dump should have "waiting on" line
            assertTrue(contains(lines, "- waiting on <" + expectedWaitingOn + ">"));

            // JSON thread dump should have waitingOn property
            assertEquals(expectedWaitingOn, ti.waitingOn());

        } finally {
            parkingTask.unpark();
            parkingThread.join();
            joinerThread.join();
        }
    }

    /**
     * Test thread parked in StructuredTaskScope.join.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testStructuredTaskScopeJoin(ThreadFactory factory) throws Exception {
        var scopeRef = new CompletableFuture<StructuredTaskScope<?, ?, ?>>();
        var thread = factory.newThread(() -> {
            try (var scope = StructuredTaskScope.open()) {
                scopeRef.complete(scope);
                scope.fork(() -> LockSupport.park());
                scope.join();
            } catch (InterruptedException _) {
                // expected
            } catch (Throwable e) {
                e.printStackTrace();
            }
        });
        thread.start();
        try {
            // wait for thread to start and park in join
            StructuredTaskScope<?, ?, ?> scope = scopeRef.get();
            String scopeId = Objects.toIdentityString(scope);
            awaitWaiting(thread, "java.util.concurrent.StructuredTaskScopeImpl.join");

            // thread dump in plain text should have "parking to wait for" line
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(thread.threadId(), lines);
            assertNotNull(fields, "thread not found");
            assertEquals("WAITING", fields.state());
            String line = find(lines, "- parking to wait for <" + scopeId + ">");
            assertNotNull(line, "parking to wait line not found");

            // JSON thread dump should have the expected parkBlocker
            ThreadDump threadDump = dumpThreadsToJson();
            var ti = threadDump.rootThreadContainer()
                    .findThread(thread.threadId())
                    .orElseThrow();
            assertEquals(scopeId, ti.parkBlocker());
        } finally {
            thread.interrupt();
            thread.join();
        }
    }

    /**
     * Test thread names with control characters.
     */
    @ParameterizedTest
    @ValueSource(strings = {
            "worker-\u0000nul",
            "worker-\u0001soh",
            "worker-\u0007bell",
            "worker-\u000Bvertical-tab",
            "worker-\u001Bescape",
            "worker-\u001Funit-separator",
            "worker-\nnewline",
            "worker-\ttab",
            "worker-\"quote",
            "worker-\\backslash"
    })
    void testThreadName(String threadName) throws Exception {
        var parkingTask = new ParkingTask();
        var thread = Thread.ofPlatform().name(threadName).start(parkingTask);
        try {
            long tid = thread.threadId();

            // plain text thread dump
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(tid, lines);
            assertNotNull(fields, "thread not found");
            assertEquals(threadName, fields.name());

            // JSON thread dump
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(tid)
                    .orElse(null);
            assertNotNull(ti, "thread not found");
            assertEquals(threadName, ti.name());
        } finally {
            parkingTask.unpark();
            thread.join();
        }
    }

    /**
     * Test thread CPU time.
     */
    @ParameterizedTest
    @MethodSource("threadFactories")
    void testCpuTime(ThreadFactory factory) throws Exception {
        var parkingTask = new ParkingTask();
        Thread thread = factory.newThread(parkingTask);
        thread.start();
        try {
            // wait for thread to start executing
            parkingTask.awaitStarted();
            long tid = thread.threadId();

            boolean cpuTimeSupported = ManagementFactory.getThreadMXBean().isThreadCpuTimeSupported();

            // plain text thread dump
            List<String> lines = dumpThreadsToPlainText();
            ThreadFields fields = findThread(tid, lines);
            assertNotNull(fields, "thread not found");
            if (fields.isVirtual() || !cpuTimeSupported) {
                assertEquals(-1L, fields.cpuTime());
            } else {
                assertTrue(fields.cpuTime() != -1L);
            }

            // JSON thread dump
            ThreadDump threadDump = dumpThreadsToJson();
            ThreadDump.ThreadInfo ti = threadDump.rootThreadContainer()
                    .findThread(tid)
                    .orElse(null);
            assertNotNull(ti, "thread not found");
            if (thread.isVirtual() || !cpuTimeSupported) {
                assertFalse(ti.cpuTime().isPresent());
            } else {
                long cpuTime = ti.cpuTime().orElseThrow();
                assertTrue(cpuTime != -1L);
            }
        } finally {
            parkingTask.unpark();
            thread.join();
        }
    }

    /**
     * Test that dumpThreads throws if the output file already exists.
     */
    @Test
    void testFileAlreadyExists() throws Exception {
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        String file = Files.createFile(genOutputPath("txt")).toString();
        assertThrows(FileAlreadyExistsException.class,
                () -> mbean.dumpThreads(file, ThreadDumpFormat.TEXT_PLAIN));
        assertThrows(FileAlreadyExistsException.class,
                () -> mbean.dumpThreads(file, ThreadDumpFormat.JSON));
    }

    /**
     * Test that dumpThreads throws IOException when the output file cannot be created.
     */
    @Test
    void testFileCreateFails() {
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        String badFile = Path.of(".").toAbsolutePath()
                .resolve("does-not-exist")
                .resolve("does-not-exist")
                .resolve("threads.bad")
                .toString();
        assertThrows(IOException.class,
                () -> mbean.dumpThreads(badFile, ThreadDumpFormat.TEXT_PLAIN));
        assertThrows(IOException.class,
                () -> mbean.dumpThreads(badFile, ThreadDumpFormat.JSON));
    }

    /**
     * Test that dumpThreads throws IOException if writing to output file fails.
     */
    @Test
    void testFileWriteFails() {
        var out = new OutputStream() {
            @Override
            public void write(int b) throws IOException {
                throw new IOException("There is not enough space on the disk");
            }
        };
        // need to invoke internal API directly to test this
        assertThrows(IOException.class, () -> jdk.internal.vm.ThreadDumper.dumpThreads(out));
        assertThrows(IOException.class, () -> jdk.internal.vm.ThreadDumper.dumpThreadsToJson(out));
    }

    /**
     * Test that dumpThreads throws if the file path is relative.
     */
    @Test
    void testRelativePath() {
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        assertThrows(IllegalArgumentException.class,
                () -> mbean.dumpThreads("threads.txt", ThreadDumpFormat.TEXT_PLAIN));
        assertThrows(IllegalArgumentException.class,
                () -> mbean.dumpThreads("threads.json", ThreadDumpFormat.JSON));
    }

    /**
     * Test that dumpThreads throws with null parameters.
     */
    @Test
    void testNull() {
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        assertThrows(NullPointerException.class,
                () -> mbean.dumpThreads(null, ThreadDumpFormat.TEXT_PLAIN));
        assertThrows(NullPointerException.class,
                () -> mbean.dumpThreads(genOutputPath("txt").toString(), null));
    }

    /**
     * Represents the data for a thread found in a plain text thread dump.
     */
    private record ThreadFields(long tid,
                                String name,
                                boolean isVirtual,
                                String threadObj,
                                String state,
                                long cpuTime) { }

    /**
     * Find a thread in the lines of a plain text thread dump.
     */
    private ThreadFields findThread(long tid, List<String> lines) {
        String line = lines.stream()
                .filter(l -> l.startsWith("#" + tid + " "))
                .findFirst()
                .orElse(null);
        if (line == null) {
            return null;
        }

        // #3 "main" <java.lang.Thread@6d06d69c> RUNNABLE cpuTime=1190000 2025-04-18T15:22:12.012450Z
        // #36 "" virtual <java.lang.VirtualThread@7852e922> WAITING cpuTime=-1 2025-04-18T15:22:12.012450Z
        Pattern pattern = Pattern.compile(
                "#(\\d+)\\s+\"((?:\\\\.|[^\"\\\\])*)\"\\s+(virtual\\s+)?"
                + "<([^>\\s]+@[0-9a-f]+)>\\s+(\\w+)"
                + "\\s+cpuTime=(-?\\d+)\\s+(\\S+)");
        Matcher matcher = pattern.matcher(line);
        assertTrue(matcher.matches(), line);
        String threadName = unescapeThreadName(matcher.group(2));
        boolean isVirtual = (matcher.group(3) != null);
        String threadObj = matcher.group(4);
        String state = matcher.group(5);
        long cpuTime = Long.parseLong(matcher.group(6));
        return new ThreadFields(tid, threadName, isVirtual, threadObj, state, cpuTime);
    }

    /**
     * Decodes escape sequences in a thread name from a plain text thread dump.
     */
    private static String unescapeThreadName(String value) {
        StringBuilder result = new StringBuilder(value.length());
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (c != '\\') {
                result.append(c);
                continue;
            }
            i++;
            if (i == value.length()) {
                throw new IllegalArgumentException("Trailing escape");
            }
            switch (value.charAt(i)) {
                case '"'  -> result.append('"');
                case '\\' -> result.append('\\');
                case 'b'  -> result.append('\b');
                case 'f'  -> result.append('\f');
                case 'n'  -> result.append('\n');
                case 'r'  -> result.append('\r');
                case 't'  -> result.append('\t');
                case 'u'  -> {
                    if (i + 4 >= value.length()) {
                        throw new IllegalArgumentException("Incomplete Unicode escape");
                    }
                    result.append((char) Integer.parseInt(
                            value.substring(i + 1, i + 5), 16));
                    i += 4;
                }
                default -> throw new IllegalArgumentException("Unknown escape");
            }
        }
        return result.toString();
    }

    /**
     * Returns true if lines of a plain text thread dump contain the given text.
     */
    private boolean contains(List<String> lines, String text) {
        return lines.stream().map(String::trim)
                .anyMatch(l -> l.contains(text));
    }

    /**
     * Finds the line of a plain text thread dump containing the given text.
     */
    private String find(List<String> lines, String text) {
        return lines.stream().map(String::trim)
                .filter(l -> l.contains(text))
                .findAny()
                .orElse(null);
    }

    /**
     * Dump threads to a file in plain text format, return the lines in the file.
     */
    private List<String> dumpThreadsToPlainText() throws Exception {
        Path file = genOutputPath(".txt");
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        mbean.dumpThreads(file.toString(), HotSpotDiagnosticMXBean.ThreadDumpFormat.TEXT_PLAIN);
        System.err.format("Dumped to %s%n", file.getFileName());
        List<String> lines = Files.readAllLines(file);
        return lines;
    }

    /**
     * Dump threads to a file in JSON format, parse and return as a JSON object.
     */
    private static ThreadDump dumpThreadsToJson() throws Exception {
        Path file = genOutputPath(".json");
        var mbean = ManagementFactory.getPlatformMXBean(HotSpotDiagnosticMXBean.class);
        mbean.dumpThreads(file.toString(), HotSpotDiagnosticMXBean.ThreadDumpFormat.JSON);
        System.err.format("Dumped to %s%n", file.getFileName());
        String jsonText = Files.readString(file);
        return ThreadDump.parse(jsonText);
    }

    /**
     * Generate a file path with the given suffix to use as an output file.
     */
    private static Path genOutputPath(String suffix) throws Exception {
        Path dir = Path.of(".").toAbsolutePath();
        Path file = Files.createTempFile(dir, "dump", suffix);
        Files.delete(file);
        return file;
    }

    /**
     * Waits for the given thread to get to a given state.
     */
    private static void await(Thread thread, Thread.State expectedState) throws InterruptedException {
        Thread.State state = thread.getState();
        while (state != expectedState) {
            assertTrue(state != Thread.State.TERMINATED, "Thread has terminated");
            Thread.sleep(10);
            state = thread.getState();
        }
    }

    /**
     * Waits for the given thread to wait at the given location
     * ({@code <class-name>.<method-name>}).
     */
    private static void awaitWaiting(Thread target, String location) throws InterruptedException {
        int index = location.lastIndexOf('.');
        String className = location.substring(0, index);
        String methodName = location.substring(index + 1);
        boolean found = false;
        while (!found) {
            Thread.State state = target.getState();
            assertTrue(state != TERMINATED, "Thread has terminated");
            found = (state == WAITING || state == TIMED_WAITING)
                    && Arrays.stream(target.getStackTrace())
                    .anyMatch(f -> f.getClassName().equals(className)
                            && f.getMethodName().equals(methodName));
            if (!found) {
                Thread.sleep(20);
            }
        }
    }

    /**
     * Waits for the boolean value to become true.
     */
    private static void awaitTrue(AtomicBoolean ref) throws Exception {
        while (!ref.get()) {
            Thread.sleep(20);
        }
    }

    /**
     * A Runnable that parks when executed. It defines a method to wait for the
     * task to start execution, and a method to unpark it.
     */
    private static class ParkingTask implements Runnable {
        private final CountDownLatch started = new CountDownLatch(1);
        private volatile Thread thread;
        private volatile boolean done;

        @Override
        public void run() {
            assertNull(thread);
            thread = Thread.currentThread();  // publish before checking done
            started.countDown();
            while (!done) {
                LockSupport.park();
            }
        }

        /**
         * Waits for the task to start execution.
         */
        void awaitStarted() throws InterruptedException {
            started.await();
        }

        /**
         * Unparks the thread executing the task.
         */
        void unpark() {
            done = true;                  // set done before reading thread
            LockSupport.unpark(thread);   // no-op if thread is null
        }
    }
}
