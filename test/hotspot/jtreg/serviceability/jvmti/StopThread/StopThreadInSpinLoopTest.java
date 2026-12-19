/*
 * Copyright (c) 2026, Loongson Technology Co. Ltd. All rights reserved.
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
 * @bug 8399447
 * @summary Verify JVMTI StopThread delivers async exceptions inside pure bytecode loops,
 *          after contended monitorenter, in zero-offset goto loops, and on ret/wide ret
 * @requires vm.jvmti
 * @run main/othervm/native -agentlib:StopThreadInSpinLoopTest StopThreadInSpinLoopTest
 * @run main/othervm/native -Xint -agentlib:StopThreadInSpinLoopTest StopThreadInSpinLoopTest
 */

import java.lang.classfile.ClassFile;
import java.lang.classfile.Label;
import java.lang.classfile.Opcode;
import java.lang.classfile.instruction.DiscontinuedInstruction;
import java.lang.constant.ClassDesc;
import java.lang.constant.ConstantDescs;
import java.lang.constant.MethodTypeDesc;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.concurrent.CountDownLatch;

public class StopThreadInSpinLoopTest {

    private static final class CustomAsyncError extends Error {
        CustomAsyncError() {
            super("async-stop");
        }
    }

    private static native int stopThread(Thread thread, Throwable exception);

    private static final Object lock = new Object();
    public static volatile boolean keepSpinning = true;
    public static volatile boolean enteredZeroLoop = false;
    public static volatile boolean reachedAfterRet = false;
    private static volatile boolean caught = false;
    private static volatile int sink = 0;

    private static final ClassDesc CD_SELF = ClassDesc.of("StopThreadInSpinLoopTest");
    private static final MethodTypeDesc MTD_V = MethodTypeDesc.of(ConstantDescs.CD_void);

    private static final class BytesClassLoader extends ClassLoader {
        BytesClassLoader(ClassLoader parent) {
            super(parent);
        }
        Class<?> define(String name, byte[] bytes) {
            return defineClass(name, bytes, 0, bytes.length);
        }
    }

    private static void testMonitorenterThenSpin() throws Exception {
        keepSpinning = true;
        caught = false;
        CountDownLatch ready = new CountDownLatch(1);
        Throwable[] unexpected = new Throwable[1];

        Thread worker = new Thread(() -> {
            ready.countDown();
            try {
                synchronized (lock) {
                    int x = 0;
                    while (keepSpinning) {
                        x++;
                    }
                    sink = x;
                }
            } catch (CustomAsyncError e) {
                caught = true;
            } catch (Throwable t) {
                unexpected[0] = t;
            }
        }, "monitorenter-spin-worker");
        worker.setDaemon(true);

        try {
            synchronized (lock) {
                worker.start();
                ready.await();
                while (worker.getState() != Thread.State.BLOCKED) {
                    if (!worker.isAlive()) {
                        throw new AssertionError("Worker exited before blocking on monitor", unexpected[0]);
                    }
                    Thread.sleep(10);
                }
                int err = stopThread(worker, new CustomAsyncError());
                if (err != 0) {
                    throw new AssertionError("JVMTI StopThread failed with error: " + err);
                }
            }
            worker.join();
        } finally {
            keepSpinning = false;
        }

        if (unexpected[0] != null) {
            throw new AssertionError("Unexpected exception in monitorenterThenSpin", unexpected[0]);
        }
        if (!caught) {
            throw new AssertionError("Worker exited without catching CustomAsyncError");
        }
        System.out.println("PASS: monitorenterThenSpin");
    }

    private static byte[] buildGotoZeroClass() {
        return ClassFile.of(ClassFile.StackMapsOption.DROP_STACK_MAPS).build(ClassDesc.of("GenGotoZero"), cb -> {
            cb.withVersion(ClassFile.JAVA_5_VERSION, 0);
            cb.withFlags(ClassFile.ACC_PUBLIC);
            cb.withMethodBody("spin", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label loop = cob.newLabel();
                cob.iconst_1();
                cob.putstatic(CD_SELF, "enteredZeroLoop", ConstantDescs.CD_boolean);
                cob.labelBinding(loop);
                cob.goto_(loop);
            });
        });
    }

    private static void testGotoZeroSpin() throws Exception {
        enteredZeroLoop = false;
        BytesClassLoader cl = new BytesClassLoader(StopThreadInSpinLoopTest.class.getClassLoader());
        Class<?> cls = cl.define("GenGotoZero", buildGotoZeroClass());
        Method spin = cls.getMethod("spin");

        final boolean[] caughtZero = { false };
        final Throwable[] unexpected = { null };
        Thread worker = new Thread(() -> {
            try {
                spin.invoke(null);
            } catch (InvocationTargetException ite) {
                if (ite.getCause() instanceof CustomAsyncError) {
                    caughtZero[0] = true;
                } else {
                    unexpected[0] = ite.getCause();
                }
            } catch (CustomAsyncError e) {
                caughtZero[0] = true;
            } catch (Throwable t) {
                unexpected[0] = t;
            }
        }, "goto-zero-worker");
        worker.setDaemon(true);
        worker.start();

        while (!enteredZeroLoop) {
            if (!worker.isAlive()) {
                throw new AssertionError("goto-zero worker exited before entering loop", unexpected[0]);
            }
            Thread.onSpinWait();
        }
        Thread.sleep(30);
        int err = stopThread(worker, new CustomAsyncError());
        if (err != 0) {
            throw new AssertionError("JVMTI StopThread(goto-zero) failed with error: " + err);
        }

        worker.join();
        if (unexpected[0] != null) {
            throw new AssertionError("Unexpected exception from goto-zero worker", unexpected[0]);
        }
        if (!caughtZero[0]) {
            throw new AssertionError("goto-zero worker exited without catching CustomAsyncError");
        }
        System.out.println("PASS: gotoZeroSpin");
    }

    private static byte[] buildRetPollClass() {
        return ClassFile.of(ClassFile.StackMapsOption.DROP_STACK_MAPS).build(ClassDesc.of("GenRetPoll"), cb -> {
            cb.withVersion(ClassFile.JAVA_5_VERSION, 0);
            cb.withFlags(ClassFile.ACC_PUBLIC);

            for (int mode = 0; mode < 2; mode++) {
                final boolean wide = (mode == 1);
                String name = wide ? "runWideRet" : "runRet";
                int slot = wide ? 260 : 1;
                Opcode retOp = wide ? Opcode.RET_W : Opcode.RET;

                cb.withMethodBody(name, MethodTypeDesc.of(ConstantDescs.CD_void, ConstantDescs.CD_Object),
                        ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                    Label tryStart = cob.newLabel();
                    Label tryEnd = cob.newLabel();
                    Label sub = cob.newLabel();
                    Label exit = cob.newLabel();
                    Label handler = cob.newLabel();
                    cob.iconst_0();
                    cob.putstatic(CD_SELF, "reachedAfterRet", ConstantDescs.CD_boolean);
                    cob.aload(0);
                    cob.monitorenter();
                    cob.labelBinding(tryStart);
                    cob.with(DiscontinuedInstruction.JsrInstruction.of(sub));
                    cob.iconst_1();
                    cob.putstatic(CD_SELF, "reachedAfterRet", ConstantDescs.CD_boolean);
                    cob.goto_(exit);
                    cob.labelBinding(sub);
                    cob.astore(slot);
                    cob.with(DiscontinuedInstruction.RetInstruction.of(retOp, slot));
                    cob.labelBinding(exit);
                    cob.aload(0);
                    cob.monitorexit();
                    cob.labelBinding(tryEnd);
                    cob.return_();
                    cob.labelBinding(handler);
                    cob.aload(0);
                    cob.monitorexit();
                    cob.athrow();
                    cob.exceptionCatchAll(tryStart, tryEnd, handler);
                });
            }
        });
    }

    private static void testRetPoll(Class<?> retCls, String methodName) throws Exception {
        Method m = retCls.getMethod(methodName, Object.class);
        m.invoke(null, new Object());
        reachedAfterRet = false;

        CountDownLatch ready = new CountDownLatch(1);
        final boolean[] caughtRet = { false };
        final Throwable[] unexpected = { null };
        Object retLock = new Object();

        Thread worker = new Thread(() -> {
            ready.countDown();
            try {
                m.invoke(null, retLock);
            } catch (InvocationTargetException ite) {
                if (ite.getCause() instanceof CustomAsyncError) {
                    caughtRet[0] = true;
                } else {
                    unexpected[0] = ite.getCause();
                }
            } catch (CustomAsyncError e) {
                caughtRet[0] = true;
            } catch (Throwable t) {
                unexpected[0] = t;
            }
        }, "ret-poll-" + methodName);
        worker.setDaemon(true);

        synchronized (retLock) {
            worker.start();
            ready.await();
            while (worker.getState() != Thread.State.BLOCKED) {
                if (!worker.isAlive()) {
                    throw new AssertionError("Worker exited before blocking in " + methodName, unexpected[0]);
                }
                Thread.sleep(10);
            }
            int err = stopThread(worker, new CustomAsyncError());
            if (err != 0) {
                throw new AssertionError("JVMTI StopThread failed in " + methodName + ": " + err);
            }
        }

        worker.join();
        if (unexpected[0] != null) {
            throw new AssertionError("Unexpected exception in " + methodName, unexpected[0]);
        }
        if (!caughtRet[0]) {
            throw new AssertionError("Worker did not catch CustomAsyncError in " + methodName);
        }
        if (reachedAfterRet) {
            throw new AssertionError("Async exception was NOT delivered at " + methodName
                    + " (reached bytecode after ret)");
        }
        System.out.println("PASS: " + methodName);
    }

    public static void main(String[] args) throws Exception {
        testMonitorenterThenSpin();
        testGotoZeroSpin();

        String vmName = System.getProperty("java.vm.name", "");
        if (vmName.contains("Zero")) {
            BytesClassLoader cl = new BytesClassLoader(StopThreadInSpinLoopTest.class.getClassLoader());
            Class<?> retCls = cl.define("GenRetPoll", buildRetPollClass());
            testRetPoll(retCls, "runRet");
            testRetPoll(retCls, "runWideRet");
        }
    }
}
