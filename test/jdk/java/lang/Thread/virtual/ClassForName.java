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
 * @bug 8400673
 * @requires vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xint
 * @requires vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xint --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp
 * @requires vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp-TieredStopAtLevel1
 * @requires vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp -XX:TieredStopAtLevel=1
 *     --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=Xcomp-noTieredCompilation
 * @requires vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480 -Xcomp -XX:-TieredCompilation
 *     --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

/*
 * @test id=gc
 * @requires vm.debug == true & vm.continuations
 * @modules java.base/java.lang:+open jdk.management
 * @library /test/lib
 * @run junit/othervm/native/timeout=480
 *     -XX:+UnlockDiagnosticVMOptions -XX:+FullGCALot -XX:FullGCALotInterval=1000
 *     --enable-native-access=ALL-UNNAMED ${test.main.class}
 */

import java.io.InputStream;
import java.lang.classfile.ClassFile;
import java.lang.classfile.ClassModel;
import java.lang.classfile.MethodModel;
import java.lang.constant.ClassDesc;
import java.lang.invoke.MethodHandles;
import java.util.ArrayList;
import java.util.concurrent.Phaser;
import java.util.concurrent.Semaphore;
import java.util.concurrent.atomic.AtomicReference;

import jdk.test.lib.thread.VThreadPinner;
import jdk.test.lib.thread.VThreadRunner;   // ensureParallelism requires jdk.management

import org.junit.jupiter.api.Nested;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.BeforeAll;
import static org.junit.jupiter.api.Assertions.*;

class ClassForName {
    private static int threadCount;

    @BeforeAll
    static void setup() {
        // need a min of two carriers to test pinning
        int initialParallelism = VThreadRunner.ensureParallelism(2);

        // 8 virtual threads per carrier to test that they unmount when waiting
        threadCount = Math.max(initialParallelism, 2) * 8;
    }

    /**
     * Test lots of virtual threads waiting in Class.forName for another thread to
     * initialize a class. This will hang if the virtual threads do not unmount when
     * waiting.
     */
    @Nested
    class ManyWaitersOneClass {
        static final Semaphore CLINIT_STARTED = new Semaphore(0);
        static final Semaphore CLINIT_FINISH = new Semaphore(0);
        static volatile boolean clinitFinished;

        class TestClass {
            static {
                CLINIT_STARTED.release();
                CLINIT_FINISH.acquireUninterruptibly();
                clinitFinished = true;
            }
        }

        @Test
        void test() throws Exception {
            Thread initThread = Thread.ofPlatform().start(TestClass::new);

            var ex = new AtomicReference<Throwable>();
            var vthreads = new ArrayList<Thread>();
            try {
                // wait for class initializer to start executing
                CLINIT_STARTED.acquire();

                String cn = TestClass.class.getName();
                ClassLoader loader = TestClass.class.getClassLoader();

                // start virtual threads that wait in Class.forName
                for (int i = 0; i < threadCount; i++) {
                    boolean isEven = (i % 2) == 0;
                    var started = new Semaphore(0);
                    Thread vthread = Thread.ofVirtual().start(() -> {
                        started.release();
                        try {
                            Class<?> cl = isEven
                                    ? Class.forName(cn)
                                    : Class.forName(cn, true, loader);
                            assertSame(cl, TestClass.class);
                            assertTrue(clinitFinished, "<clinit> finished??");
                        } catch (Throwable e) {
                            ex.compareAndSet(null, e);
                        }
                    });
                    started.acquire();
                    vthreads.add(vthread);
                }
            } finally {
                CLINIT_FINISH.release();
                initThread.join();
                for (Thread vthread : vthreads) {
                    vthread.join();
                }
            }
            assertNull(ex.get(), "Virtual thread failed");
        }
    }

    /**
     * Test lots of virtual threads waiting in Class.forName for others thread to
     * initialize classes. This will hang if the virtual threads do not unmount
     * when waiting.
     */
    @Nested
    class ManyWaitersManyClasses {
        static final Phaser BARRIER = new Phaser(threadCount + 1);

        class TestClass {
            static {
                // phase 0: wait for all initializer threads and main thread to arrive
                BARRIER.arriveAndAwaitAdvance();
                // phase 1: wait in clinit until released by main thread
                BARRIER.arriveAndAwaitAdvance();
            }
        }

        @Test
        void test() throws Exception {
            // copy TestClass to create TestClass__0, TestClass__1, ..
            String rn = TestClass.class.getName().replace('.', '/') + ".class";
            InputStream in = TestClass.class.getResourceAsStream(rn);
            assertNotNull(in);
            ClassModel model;
            try (in) {
                model = ClassFile.of().parse(in.readAllBytes());
            }
            var classes = new ArrayList<Class<?>>();
            for (int i = 0; i < threadCount; i++) {
                String cn = TestClass.class.getName() + "__" + i;
                byte[] classBytes = ClassFile.of().transformClass(
                        model,
                        ClassDesc.of(cn),
                        (builder, element) -> {
                            if (element instanceof MethodModel method
                                    && method.methodName().equalsString("<clinit>")) {
                                builder.with(method);
                            }
                        });
                Class<?> cl = MethodHandles.lookup().defineClass(classBytes);
                classes.add(cl);
            }

            var ex = new AtomicReference<Throwable>();
            var threads = new ArrayList<Thread>();
            try {
                // start threads to initialize the classes
                for (Class<?> cl : classes) {
                    Thread initThread = Thread.ofPlatform()
                            .start(() -> {
                                try {
                                    MethodHandles.lookup().ensureInitialized(cl);
                                } catch (Throwable e) {
                                    ex.compareAndSet(null, e);
                                }
                            });
                    threads.add(initThread);
                }

                // wait for all to park in class initializer
                BARRIER.arriveAndAwaitAdvance();

                // start virtual threads that invoke Class.forName and wait
                ClassLoader loader = TestClass.class.getClassLoader();
                int i = 0;
                for (Class<?> cl : classes) {
                    boolean isEven = (i % 2) == 0;
                    var started = new Semaphore(0);
                    Thread vthread = Thread.ofVirtual()
                            .start(() -> {
                                try {
                                    started.release();
                                    Class<?> clazz = isEven
                                            ? Class.forName(cl.getName())
                                            : Class.forName(cl.getName(), true, loader);
                                    assertSame(cl, clazz);
                                    assertEquals(2, BARRIER.getPhase(), "Class.forName returned too early");
                                } catch (Throwable e) {
                                    ex.compareAndSet(null, e);
                                }
                            });
                    threads.add(vthread);
                    started.acquire();
                    i++;
                }

                BARRIER.arriveAndDeregister();  // release initializer threads

            } catch (Throwable e) {
                BARRIER.forceTermination();
                ex.compareAndSet(null, e);
            } finally {
                for (Thread t : threads) {
                    t.join();
                }
            }
            assertNull(ex.get(), "Virtual thread failed");
        }
    }

    /**
     * Test a virtual thread invoking Class.forName and the class initializer throws.
     */
    @Test
    void testInitializerThrows() throws Exception {
        class TestClass {
            static {
                if (true) throw new ArithmeticException();
            }
        }
        VThreadRunner.run(() -> {
            String cn = TestClass.class.getName();
            var err = assertThrows(ExceptionInInitializerError.class, () -> Class.forName(cn));
            assertInstanceOf(ArithmeticException.class, err.getCause());

            // class is in an erroneous state
            ClassLoader loader = TestClass.class.getClassLoader();
            assertThrows(NoClassDefFoundError.class, () -> Class.forName(cn));
            assertThrows(NoClassDefFoundError.class, () -> Class.forName(cn, true, loader));
            assertSame(TestClass.class, Class.forName(cn, false, loader));

            // the array class does not depend on class initialization
            String acn = TestClass[].class.getName();
            assertSame(TestClass[].class, Class.forName(acn));
            assertSame(TestClass[].class, Class.forName(acn, true, loader));
            assertSame(TestClass[].class, Class.forName(acn, false, loader));
        });
    }

    /**
     * Test a virtual thread waiting in Class.forName for another thread to
     * execute the class initializer and the class initializer throws.
     */
    @Nested
    class InitializerThrowsWhileWaiting {
        static final Semaphore CLINIT_STARTED = new Semaphore(0);
        static final Semaphore READY_TO_THROW = new Semaphore(0);

        class TestClass {
            static {
                CLINIT_STARTED.release();
                READY_TO_THROW.acquireUninterruptibly();
                if (true) throw new ArithmeticException();
            }
        }

        @Test
        void test() throws Exception {
            var ex1 = new AtomicReference<Throwable>();
            var ex2 = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform()
                    .unstarted(() -> {
                        try {
                            var _ = new TestClass();
                        } catch (Throwable e) {
                            ex1.set(e);
                        }
                    });

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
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
                CLINIT_STARTED.acquire();
                vthread.start();
                vthreadStarted.acquire();
                VThreadRunner.awaitClassInitWait(vthread);
            } finally {
                READY_TO_THROW.release();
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
        static final Semaphore CLINIT_STARTED = new Semaphore(0);
        static final Semaphore CLINIT_FINISH = new Semaphore(0);
        static volatile boolean clinitFinished;

        class TestClass {
            static {
                CLINIT_STARTED.release();
                CLINIT_FINISH.acquireUninterruptibly();
                clinitFinished = true;
            }
        }

        @Test
        void test() throws Exception {
            var ex = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform().unstarted(TestClass::new);

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
                    .unstarted(() -> {
                        vthreadStarted.release();
                        try {
                            Class<?> cl = Class.forName(TestClass.class.getName());
                            assertSame(cl, TestClass.class);
                            assertTrue(clinitFinished, "<clinit> finished??");
                            assertTrue(Thread.currentThread().isInterrupted());
                        } catch (Throwable e) {
                            ex.set(e);
                        }
                    });

            initThread.start();
            try {
                CLINIT_STARTED.acquire();
                vthread.start();
                vthreadStarted.acquire();

                // interrupt virtual thread while it waits
                for (int i = 0; i < 3; i++) {
                    vthread.interrupt();
                    Thread.sleep(100);
                }

            } finally {
                CLINIT_FINISH.release();
                initThread.join();
                vthread.join();
            }

            assertNull(ex.get(), "Thread executing or waiting for <clinit> failed");
        }
    }

    /**
     * Test a virtual thread waiting in Class.forName when pinned.
     */
    @Nested
    class WaitingWhilePinned {
        static final Semaphore CLINIT_STARTED = new Semaphore(0);
        static final Semaphore CLINIT_FINISH = new Semaphore(0);
        static volatile boolean clinitFinished;

        class TestClass {
            static {
                CLINIT_STARTED.release();
                CLINIT_FINISH.acquireUninterruptibly();
                clinitFinished = true;
            }
        }

        @Test
        void test() throws Exception {
            var ex = new AtomicReference<Throwable>();

            Thread initThread = Thread.ofPlatform().unstarted(TestClass::new);

            var vthreadStarted = new Semaphore(0);
            Thread vthread = Thread.ofVirtual()
                    .unstarted(() -> {
                        vthreadStarted.release();
                        VThreadPinner.runPinned(() -> {
                            try {
                                Class<?> cl = Class.forName(TestClass.class.getName());
                                assertSame(cl, TestClass.class);
                                assertTrue(clinitFinished, "<clinit> finished??");
                            } catch (Throwable e) {
                                ex.set(e);
                            }
                        });
                    });

            initThread.start();
            try {
                CLINIT_STARTED.acquire();
                vthread.start();
                vthreadStarted.acquire();
                Thread.sleep(1000); // give time for virtual thread to start waiting
            } finally {
                CLINIT_FINISH.release();
                initThread.join();
                vthread.join();
            }

            assertNull(ex.get(), "Thread waiting for <clinit> failed");
        }
    }

    /**
     * Test a virtual thread calling the 3-arg Class.forName method.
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
                assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), false, loader));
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
     * Test a virtual thread calling the 3-arg Class.forName with initialize==false
     * while another thread is initializing the class.
     */
    @Nested
    class InitializeFalseDoesNotWait {
        static final Semaphore CLINIT_STARTED = new Semaphore(0);
        static final Semaphore CLINIT_FINISH = new Semaphore(0);
        static volatile boolean clinitFinished;

        class TestClass {
            static {
                CLINIT_STARTED.release();
                CLINIT_FINISH.acquireUninterruptibly();
                clinitFinished = true;
            }
        }

        @Test
        void test() throws Exception {
            Thread initThread = Thread.ofPlatform().start(TestClass::new);
            try {
                VThreadRunner.run(() -> {
                    CLINIT_STARTED.acquire();

                    // should not wait
                    ClassLoader loader = TestClass.class.getClassLoader();
                    assertSame(TestClass.class, Class.forName(TestClass.class.getName(), false, loader));
                    assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), false, loader));
                    assertSame(TestClass[].class, Class.forName(TestClass[].class.getName(), true, loader));
                    assertFalse(clinitFinished, "<clinit> finished??");
                });
            } finally {
                CLINIT_FINISH.release();
                initThread.join();
            }
            assertTrue(clinitFinished, "<clinit> did not finish");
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

    /**
     * Test a virtual thread calling Class.forName to locate interface class.
     */
    @Test
    void testInterfaces() throws Exception {
        interface I1 { }
        interface I2 {
            int x = init();
            private static int init() {
                throw new ArithmeticException();
            }
        }

        VThreadRunner.run(() -> {
            assertSame(I1.class, Class.forName(I1.class.getName()));

            // class initializer fails
            String cn = I2.class.getName();
            var err = assertThrows(ExceptionInInitializerError.class, () -> Class.forName(cn));
            assertInstanceOf(ArithmeticException.class, err.getCause());
            assertThrows(NoClassDefFoundError.class, () -> Class.forName(cn));
        });
    }

    /**
     * Test a virtual thread calling Class.forName to locate primitive array class.
     */
    @Test
    void testPrimitiveArrays() throws Exception {
        VThreadRunner.run(() -> {
            assertSame(int[].class, Class.forName(int[].class.getName()));
            assertSame(int[][].class, Class.forName(int[][].class.getName()));
        });
    }
}
