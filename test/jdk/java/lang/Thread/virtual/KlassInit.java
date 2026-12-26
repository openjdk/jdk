/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @test id=default
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run junit/othervm/timeout=480 -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit*
 *      -XX:CompileCommand=exclude,KlassInit$$Lambda*::run -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

/*
 * @test id=Xint
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run junit/othervm/timeout=480 -Xint -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit*
 *      -XX:CompileCommand=exclude,KlassInit$$Lambda*::run -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

/*
 * @test id=Xcomp
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run junit/othervm/timeout=480 -Xcomp -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit*
 *      -XX:CompileCommand=exclude,KlassInit$$Lambda*::run -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

/*
 * @test id=Xcomp-TieredStopAtLevel1
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run junit/othervm/timeout=480 -Xcomp -XX:TieredStopAtLevel=1 -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit*
 *      -XX:CompileCommand=exclude,KlassInit$$Lambda*::run -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

/*
 * @test id=Xcomp-noTieredCompilation
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run junit/othervm/timeout=480 -Xcomp -XX:-TieredCompilation -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit*
 *      -XX:CompileCommand=exclude,KlassInit$$Lambda*::run -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

/*
 * @test id=gc
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.debug == true & vm.continuations
 * @run junit/othervm/timeout=480 -XX:+UnlockDiagnosticVMOptions -XX:+FullGCALot -XX:FullGCALotInterval=1000
 *      -XX:CompileCommand=exclude,KlassInit::lambda$testReleaseAtKlassInit* -XX:CompileCommand=exclude,KlassInit$$Lambda*::run
 *      -XX:CompileCommand=exclude,KlassInit$1Driver::foo KlassInit
 */

import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import java.util.concurrent.Phaser;
import java.util.concurrent.Semaphore;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;
import java.util.stream.Collectors;
import java.util.stream.Stream;

import jdk.test.lib.thread.VThreadRunner;  // ensureParallelism requires jdk.management

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.MethodSource;
import org.junit.jupiter.params.provider.Arguments;
import static org.junit.jupiter.api.Assertions.*;

class KlassInit {
    private static final int MAX_VTHREAD_COUNT = 8 * Runtime.getRuntime().availableProcessors();

    @BeforeAll
    static void setup() {
        // need >=2 carriers for testing pinning
        VThreadRunner.ensureParallelism(2);
    }

    /**
     * Test that threads blocked waiting for klass to be initialized
     * on invokestatic bytecode release the carrier.
     */
    @Test
    void testReleaseAtKlassInitInvokeStatic1() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            static void m() {
            }
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        try {
            var started = new Phaser(MAX_VTHREAD_COUNT + 1);
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    TestClass.m();
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }
    }

    /**
     * Test with static method that takes arguments.
     */
    @Test
    void testReleaseAtKlassInitInvokeStatic2() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            static void m(ArrayList<String> list, int id) {
                String str = list.get(0);
                if (str != null && str.equals("VThread#" + id)) {
                    list.add("Success");
                }
            }
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        ArrayList<String>[] lists = new ArrayList[MAX_VTHREAD_COUNT];
        try {
            var started = new Phaser(MAX_VTHREAD_COUNT + 1);
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                final int id = i;
                lists[i] = new ArrayList<>(List.of("VThread#" + i));
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    TestClass.m(lists[id], id);
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }

            System.gc();
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }

        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            assertEquals(lists[i].get(1), "Success");
        }
    }

    /**
     * Test invokestatic as first bytecode in method.
     */
    @Test
    void testReleaseAtKlassInitInvokeStatic3() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            static void m() {
            }
        }
        class Driver {
            static void foo() {
                TestClass.m();
            }
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        try {
            vthreads[0] = Thread.ofVirtual().start(() -> {
                TestClass.m();
            });
            InitSignals.started.acquire();

            var started = new Phaser(MAX_VTHREAD_COUNT);
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    Driver.foo();
                });
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }
    }

    /**
     * Test that threads blocked waiting for klass to be initialized
     * on new bytecode release the carrier.
     */
    @Test
    void testReleaseAtKlassInitNew() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            void m() {
            }
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        try {
            var started = new Phaser(MAX_VTHREAD_COUNT + 1);
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    TestClass x = new TestClass();
                    x.m();
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }
    }

    /**
     * Test that threads blocked waiting for klass to be initialized
     * on getstatic bytecode release the carrier.
     */
    @Test
    void testReleaseAtKlassInitGetStatic() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            public static int NUMBER = 150;
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        AtomicInteger[] result = new AtomicInteger[MAX_VTHREAD_COUNT];
        try {
            var started = new Phaser(MAX_VTHREAD_COUNT + 1);
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                final int id = i;
                var vthreadStarted = new Semaphore(0);
                result[i] = new AtomicInteger();
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    result[id].set(TestClass.NUMBER);
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }

        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            assertEquals(result[i].get(), TestClass.NUMBER);
        }
    }

    /**
     * Test that threads blocked waiting for klass to be initialized
     * on putstatic release the carrier.
     */
    @Test
    void testReleaseAtKlassInitPutStatic() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
            }
            public static int NUMBER;
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        var started = new Phaser(MAX_VTHREAD_COUNT + 1);
        try {
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                final int id = i;
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    TestClass.NUMBER = id;
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }
    }

    /**
     * Test interrupting a virtual thread waiting for class initialization
     * preserves the interrupted status.
     */
    @ParameterizedTest
    @MethodSource("interruptTestCases")
    void testReleaseAtKlassInitPreserveInterrupt(ClassInitControl control,
                                                 Runnable action) throws Exception {

        var exception = new AtomicReference<Throwable>();
        var lock = new Object();

        Thread initializerThread = Thread.ofVirtual().start(action);
        Thread waiterThread = null;
        try {
            // waits for initializer thread to start executing class initializer
            control.awaitStarted();

            waiterThread = Thread.ofVirtual().start(() -> {
                action.run();

                if (Thread.currentThread().isInterrupted()) {
                    synchronized (lock) {
                        try {
                            if (control.timeout == 0) {
                                lock.wait();
                            } else {
                                lock.wait(control.timeout);
                            }
                        } catch (Throwable e) {
                            exception.set(e);
                        }
                    }
                }
            });
            VThreadRunner.awaitClassInitWait(waiterThread);
            waiterThread.interrupt();
        } finally {
            control.signalDone();
            initializerThread.join();
            if (waiterThread != null) {
                waiterThread.join();
            }
        }

        // waiter thread should have thrown InterruptedException, check stack trace
        var ie = assertInstanceOf(InterruptedException.class, exception.get(),
                "Object.wait should throw InterruptedException");
        Set<String> methods = Stream.of(ie.getStackTrace())
                .map(StackTraceElement::getMethodName)
                .collect(Collectors.toSet());
        assertTrue(methods.containsAll(Set.of("wait0", "wait", "run")),
                () -> "Unexpected stack trace methods: " + methods);
    }

    private static class ClassInitControl {
        final Semaphore started = new Semaphore(0);
        final Semaphore done = new Semaphore(0);
        final int timeout;
        ClassInitControl(int timeout) {
            this.timeout = timeout;
        }
        void awaitStarted() {
            started.acquireUninterruptibly();
        }
        void signalDone() {
            done.release();
        }
        void signalStartedAndAwaitDone() {
            started.release();
            done.acquireUninterruptibly();
        }
    }

    static Stream<Arguments> interruptTestCases() {
        class Controls {
            static final ClassInitControl NO_TIMEOUT = new ClassInitControl(0);
            static final ClassInitControl TIMEOUT = new ClassInitControl(30_000);
            static final ClassInitControl MAX_TIMEOUT = new ClassInitControl(Integer.MAX_VALUE);
        }
        class TestClass0 {
            static {
                Controls.NO_TIMEOUT.signalStartedAndAwaitDone();
            }
            static void m() {}
        }
        class TestClass30000 {
            static {
                Controls.TIMEOUT.signalStartedAndAwaitDone();
            }
            static void m() {}
        }
        class TestClassMax {
            static {
                Controls.MAX_TIMEOUT.signalStartedAndAwaitDone();
            }
            static void m() {}
        }
        return Stream.of(
                Arguments.of(Controls.NO_TIMEOUT, (Runnable) TestClass0::m),
                Arguments.of(Controls.TIMEOUT, (Runnable) TestClass30000::m),
                Arguments.of(Controls.MAX_TIMEOUT, (Runnable) TestClassMax::m));
    }

    /**
     * Test case of threads blocked waiting for klass to be initialized
     * when the klass initialization fails.
     */
    @Test
    void testReleaseAtKlassInitFailedInit() throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
        }
        class TestClass {
            static int[] a = {1, 2, 3};
            static {
                InitSignals.started.release();
                InitSignals.done.acquireUninterruptibly();
                a[3] = 4;
            }
            static void m() {
            }
        }

        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        var eiiErrorCount = new AtomicInteger();
        var ncdfeCount = new AtomicInteger();
        try {
            var started = new Phaser(MAX_VTHREAD_COUNT + 1);
            for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
                vthreads[i] = Thread.ofVirtual().start(() -> {
                    started.arrive();
                    try {
                        TestClass.m();
                    } catch (ExceptionInInitializerError _) {
                        eiiErrorCount.getAndIncrement();
                    } catch (NoClassDefFoundError _) {
                        ncdfeCount.getAndIncrement();
                    }
                });
                if (i == 0) {
                    InitSignals.started.acquire();
                }
            }
            started.arriveAndAwaitAdvance();
            for (int i = 1; i < MAX_VTHREAD_COUNT; i++) {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        } finally {
            InitSignals.done.release();
            for (Thread t : vthreads) {
                if (t != null) t.join();
            }
        }
        assertEquals(1, eiiErrorCount.get());
        assertEquals(MAX_VTHREAD_COUNT - 1, ncdfeCount.get());
    }
}
