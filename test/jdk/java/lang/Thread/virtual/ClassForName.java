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
 * @test id=default
 * @requires vm.continuations
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm/native --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xint
 * @requires vm.continuations
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xint --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp
 * @requires vm.continuations
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp-TieredStopAtLevel1
 * @requires vm.continuations
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp -XX:TieredStopAtLevel=1
 *     --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp-noTieredCompilation
 * @requires vm.continuations
 * @modules jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp -XX:-TieredCompilation
 *     --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

import java.util.ArrayList;
import java.util.concurrent.Semaphore;
import java.util.concurrent.atomic.AtomicReference;

import jdk.test.lib.thread.VThreadPinner;
import jdk.test.lib.thread.VThreadRunner;   // ensureParallelism requires jdk.management

import org.junit.jupiter.api.Nested;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.BeforeAll;
import static org.junit.jupiter.api.Assertions.*;

class ClassForName {

    @BeforeAll
    static void setup() {
        VThreadRunner.ensureParallelism(2);  // for testing pinning
    }

    /**
     * Test lots of virtual threads waiting in Class.forName for the class initializer
     * to finish. This will hang if the virtual threads do not unmount when waiting.
     */
    @Nested
    class ManyThreadsWaiting {
        static final Semaphore clInitStarted = new Semaphore(0);
        static final Semaphore clInitFinish = new Semaphore(0);

        class TestClass {
            static {
                clInitStarted.release();
                clInitFinish.acquireUninterruptibly();
            }
        }

        @Test
        void test() throws Exception {
            var ex = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform()
                    .uncaughtExceptionHandler((_, e) -> ex.compareAndSet(null, e))
                    .start(TestClass::new);

            var vthreads = new ArrayList<Thread>();
            try {
                // wait for class initializer to start executing
                clInitStarted.acquire();

                // start virtual threads that wait in Class.forName
                String cn = TestClass.class.getName();
                for (int i = 0; i < 1000; i++) {
                    var started = new Semaphore(0);
                    Thread vthread = Thread.ofVirtual().start(() -> {
                        started.release();
                        try {
                            Class<?> cl = Class.forName(cn);
                            assertSame(cl, TestClass.class);
                        } catch (Throwable e) {
                            ex.compareAndSet(null, e);
                        }
                    });
                    started.acquire();
                    vthreads.add(vthread);
                }
            } finally {
                clInitFinish.release();
                initThread.join();
                for (Thread vthread : vthreads) {
                    vthread.join();
                }
            }

            // no exception should have happened
            assertNull(ex.get());
        }
    }

    /**
     * Test a virtual thread invoking Class.forName and the class initializer throws.
     */
    @Test
    void testInitializerThrows() {
        class TestClass {
            static {
                if (true) throw new ArithmeticException();
            }
        }
        VThreadRunner.run(() -> {
            String cn = TestClass.class.getName();

            var err = assertThrows(ExceptionInInitializerError.class, () -> Class.forName(cn));
            assertInstanceOf(ArithmeticException.class, err.getCause());


            assertThrows(NoClassDefFoundError.class,() -> Class.forName(cn));

        });
    }

    /**
     * Test a virtual thread waiting in Class.forName when the class initializer throws.
     */
    @Nested
    class InitializerThrowsWhileWaiting {
        static final Semaphore clInitStarted = new Semaphore(0);
        static final Semaphore readyToThrow = new Semaphore(0);

        class TestClass {
            static {
                clInitStarted.release();
                readyToThrow.acquireUninterruptibly();
                if (true) throw new ArithmeticException();
            }
        }

        @Test
        void test() throws Exception {
            var ex1 = new AtomicReference<Throwable>();
            var ex2 = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform()
                    .uncaughtExceptionHandler((_, e) -> ex1.set(e))
                    .unstarted(TestClass::new);

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
                    .uncaughtExceptionHandler((_, e) -> ex2.set(e))
                    .unstarted(() -> {
                        vthreadStarted.release();
                        try {
                            Class<?> _ = Class.forName(TestClass.class.getName());
                            fail();
                        } catch (Throwable e) {
                            ex2.set(e);
                        }
                    });

            initThread.start();
            try {
                clInitStarted.acquire();
                vthread.start();
                vthreadStarted.acquire();
                Thread.sleep(1000); // give time for virtual thread to unmount
            } finally {
                readyToThrow.release();
                initThread.join();
                vthread.join();
            }

            // initThread have fail with EIIE
            var err = assertInstanceOf(ExceptionInInitializerError.class, ex1.get());
            assertInstanceOf(ArithmeticException.class, err.getCause());

            // vthread should fail with NCDFE
            assertInstanceOf(NoClassDefFoundError.class, ex2.get());
        }
    }

    /**
     * Test interrupting a virtual thread waiting in Class.forName.
     */
    @Nested
    class InterruptWhileWaiting {
        static final Semaphore clInitStarted = new Semaphore(0);
        static final Semaphore clInitFinish = new Semaphore(0);

        class TestClass {
            static {
                clInitStarted.release();
                clInitFinish.acquireUninterruptibly();
            }
        }

        @Test
        void test() throws Exception {
            var ex = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform()
                    .uncaughtExceptionHandler((_, e) -> ex.compareAndSet(null, e))
                    .unstarted(TestClass::new);

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
                    .uncaughtExceptionHandler((_, e) -> ex.compareAndSet(null, e))
                    .unstarted(() -> {
                        vthreadStarted.release();
                        try {
                            Class<?> cl = Class.forName(TestClass.class.getName());
                            assertSame(cl, TestClass.class);
                            assertTrue(Thread.currentThread().isInterrupted());
                        } catch (Throwable e) {
                            ex.set(e);
                        }
                    });

            initThread.start();
            try {
                clInitStarted.acquire();
                vthread.start();
                vthreadStarted.acquire();

                // interrupt virtual thread while it waits
                for (int i = 0; i < 3; i++) {
                    vthread.interrupt();
                    Thread.sleep(100);
                }

            } finally {
                clInitFinish.release();
                initThread.join();
                vthread.join();
            }

            // no exception should have happened
            assertNull(ex.get());
        }
    }

    /**
     * Test a virtual thread waiting in Class.forName when pinned.
     */
    @Nested
    class WaitingWhilePinned {
        static final Semaphore clInitStarted = new Semaphore(0);
        static final Semaphore clInitFinish = new Semaphore(0);

        class TestClass {
            static {
                clInitStarted.release();
                clInitFinish.acquireUninterruptibly();
            }
        }

        @Test
        void test() throws Exception {
            var ex = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform().unstarted(TestClass::new);

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
                    .uncaughtExceptionHandler((_, e) -> ex.set(e))
                    .unstarted(() -> {
                        vthreadStarted.release();
                        VThreadPinner.runPinned(() -> {
                            try {
                                Class<?> cl = Class.forName(TestClass.class.getName());
                                assertSame(cl, TestClass.class);
                            } catch (Throwable e) {
                                ex.set(e);
                            }
                        });
                    });

            initThread.start();
            try {
                clInitStarted.acquire();
                vthread.start();
                vthreadStarted.acquire();
                Thread.sleep(1000); // give time for virtual thread to start waiting
            } finally {
                clInitFinish.release();
                initThread.join();
                vthread.join();
            }

            // no exception should have happened
            assertNull(ex.get());
        }
    }

    /**
     * Tests a virtual thread calling the 3-arg Class.forName a initialize
     * parameter of false or true.
     */
    @Nested
    class InitializeParam {
        static Thread initiator;

        class TestClass {
            static {
                initiator = Thread.currentThread();
            }
        }

        @Test
        void test() throws Exception {
            VThreadRunner.run(() -> {
                ClassLoader loader = TestClass.class.getClassLoader();

                // initialize = false
                assertSame(TestClass.class, Class.forName(TestClass.class.getName(), false, loader));
                assertNull(initiator, "Should not be initialized");

                // initialize has no effect with array class
                assertSame(TestClass[].class,Class.forName(TestClass[].class.getName(), false, loader));
                assertNull(initiator, "Should not be initialized");
                assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), true, loader));
                assertNull(initiator, "Should not be initialized");

                // initialize = true
                assertSame(TestClass.class, Class.forName(TestClass.class.getName(), true, loader));
                assertSame(Thread.currentThread(), initiator);
            });
        }
    }

    /**
     * Tests a virtual thread calling the 3-arg Class.forName with initialize == false
     * while another thread is initializing the class.
     */
    @Nested
    class InitializeFalseDoesNotWait {
        static final Semaphore clInitStarted = new Semaphore(0);
        static final Semaphore clInitFinish = new Semaphore(0);

        class TestClass {
            static {
                clInitStarted.release();
                clInitFinish.acquireUninterruptibly();
            }
        }

        @Test
        void test() throws Exception {
            Thread initThread = Thread.ofPlatform().start(TestClass::new);
            try {
                VThreadRunner.run(() -> {
                    clInitStarted.acquire();

                    // should not wait
                    ClassLoader loader = TestClass.class.getClassLoader();
                    assertSame(TestClass.class, Class.forName(TestClass.class.getName(), false, loader));
                    assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), false, loader));
                    assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), true, loader));
                });
            } finally {
                clInitFinish.release();
                initThread.join();
            }
        }
    }

    /**
     * Test a virtual thread calling Class.forName from the initializer of the same class.
     */
    @Test
    void testRecursiveInitializer() throws Exception {
        class TestClass {
            static {
                try {
                    Class<?> cl = Class.forName(TestClass.class.getName());
                    assertSame(cl, TestClass.class);
                } catch (RuntimeException | Error e) {
                    throw e;
                } catch (Throwable e) {
                    throw new RuntimeException(e);
                }
            }
        }
        VThreadRunner.run(() -> {
            Class<?> cl = Class.forName(TestClass.class.getName());
            assertSame(cl, TestClass.class);
        });
    }
}
