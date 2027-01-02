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
 * @bug 8399835
 * @summary Set and clear breakpoint on getfield and putfield in a method which has an old version
 * @requires vm.jvmti
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm/native
 *      -agentlib:BreakpointMethodVersions
 *      -Xbootclasspath/a:.
 *      -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *      BreakpointMethodVersions
 * @run main/othervm/native
 *      -agentlib:BreakpointMethodVersions
 *      -Xbootclasspath/a:.
 *      -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *      -Xint
 *      BreakpointMethodVersions
 */

import java.io.InputStream;
import java.lang.classfile.ClassFile;
import java.lang.classfile.CodeElement;
import java.lang.classfile.Instruction;
import java.lang.classfile.MethodModel;
import java.lang.classfile.Opcode;
import java.lang.ref.WeakReference;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.concurrent.CountDownLatch;
import java.util.function.IntConsumer;
import java.util.function.IntSupplier;

import jdk.test.lib.Platform;
import jdk.test.whitebox.WhiteBox;

public class BreakpointMethodVersions {

    static native void retransform(Class<?> klass);
    static native void setBreakpoint(Method method, int bci);
    static native void clearBreakpoint(Method method, int bci);
    static native int breakpointEvents();

    public static class Target implements IntSupplier, IntConsumer, Runnable {
        public int value = 1000;
        private final CountDownLatch entered;
        private final CountDownLatch release;

        public Target(CountDownLatch entered, CountDownLatch release) {
            this.entered = entered;
            this.release = release;
        }

        @Override
        public int getAsInt() {
            return value;
        }

        @Override
        public void accept(int newValue) {
            value = newValue;
        }

        @Override
        public void run() {
            entered.countDown();
            try {
                release.await();
            } catch (InterruptedException e) {
                throw new RuntimeException(e);
            }
        }
    }

    static class OldVersionTarget {
        // Set by reflection only. The old class version should not resolve the field before the test reads it.
        int value;

        int waitAndGet(CountDownLatch entered, CountDownLatch release) throws InterruptedException {
            if (entered != null) {
                entered.countDown();
                release.await();
            }
            return value;
        }
    }

    static int fieldInstructionBci(Method method, Opcode opcode) throws Exception {
        Class<?> klass = method.getDeclaringClass();
        byte[] bytes;
        try (InputStream in = klass.getResourceAsStream(klass.getName() + ".class")) {
            bytes = in.readAllBytes();
        }
        for (MethodModel m : ClassFile.of().parse(bytes).methods()) {
            if (m.methodName().equalsString(method.getName())) {
                int bci = 0;
                for (CodeElement element : m.code().orElseThrow()) {
                    if (element instanceof Instruction instruction) {
                        if (instruction.opcode() == opcode) {
                            return bci;
                        }
                        bci += instruction.sizeInBytes();
                    }
                }
            }
        }
        throw new RuntimeException("No " + opcode + " in " + method);
    }

    static void check(String what, int actual, int expected) {
        System.out.println(what + ": " + actual);
        if (actual != expected) {
            throw new RuntimeException(what + ": " + actual + ", expected: " + expected);
        }
    }

    // The new method version should execute its own bytecode at breakpoint and after breakpoint is cleared.
    static void testNewVersion(Class<?> targetClass, boolean hitBreakpoint, boolean dropOldVersion) throws Exception {
        System.out.println("testNewVersion: hitBreakpoint: " + hitBreakpoint + ", dropOldVersion: " + dropOldVersion);
        CountDownLatch entered = new CountDownLatch(1);
        CountDownLatch release = new CountDownLatch(1);
        Object target = targetClass.getConstructor(CountDownLatch.class, CountDownLatch.class)
                                   .newInstance(entered, release);
        IntSupplier getter = (IntSupplier) target;
        IntConsumer setter = (IntConsumer) target;
        Method get = targetClass.getMethod("getAsInt");
        Method set = targetClass.getMethod("accept", int.class);
        Field value = targetClass.getField("value");
        int getBci = fieldInstructionBci(get, Opcode.GETFIELD);
        int putBci = fieldInstructionBci(set, Opcode.PUTFIELD);

        // The interpreter rewrites getfield and putfield in the old version.
        setter.accept(getter.getAsInt());

        // The old version is kept while its method is executed.
        Thread thread = new Thread((Runnable) target);
        thread.setDaemon(true);
        thread.start();
        entered.await();
        retransform(targetClass);

        setBreakpoint(get, getBci);
        setBreakpoint(set, putBci);
        if (dropOldVersion) {
            WhiteBox wb = WhiteBox.getWhiteBox();
            String name = targetClass.getName();
            wb.cleanMetaspaces();
            // Old class versions are counted too.
            int versions = wb.countAliveClasses(name);
            release.countDown();
            thread.join();
            wb.cleanMetaspaces();
            // Compiled code can keep the old version.
            if (Platform.isInt()) {
                check("class versions", wb.countAliveClasses(name), versions - 1);
            }
        }
        int events = breakpointEvents();
        if (hitBreakpoint) {
            check("get at breakpoint", getter.getAsInt(), 1000);
            check("breakpoint events", breakpointEvents() - events, 1);
            setter.accept(2000);
            check("value set at breakpoint", value.getInt(target), 2000);
            check("breakpoint events", breakpointEvents() - events, 2);
        }
        clearBreakpoint(get, getBci);
        clearBreakpoint(set, putBci);

        events = breakpointEvents();
        int expected = hitBreakpoint ? 2000 : 1000;
        check("get after breakpoint is cleared", getter.getAsInt(), expected);
        setter.accept(3000);
        check("value set after breakpoint is cleared", value.getInt(target), 3000);
        check("breakpoint events after breakpoint is cleared", breakpointEvents() - events, 0);

        release.countDown();
        thread.join();
    }

    // The old method version should not get the bytecode rewritten in the new version.
    static void testOldVersion() throws Exception {
        System.out.println("testOldVersion");
        CountDownLatch entered = new CountDownLatch(1);
        CountDownLatch release = new CountDownLatch(1);
        OldVersionTarget target = new OldVersionTarget();
        OldVersionTarget.class.getDeclaredField("value").setInt(target, 1000);
        Method waitAndGet = OldVersionTarget.class.getDeclaredMethod("waitAndGet",
                                                                     CountDownLatch.class, CountDownLatch.class);
        int getBci = fieldInstructionBci(waitAndGet, Opcode.GETFIELD);

        int[] result = new int[1];
        Thread thread = new Thread(() -> {
            try {
                result[0] = target.waitAndGet(entered, release);
            } catch (InterruptedException e) {
                throw new RuntimeException(e);
            }
        });
        thread.setDaemon(true);
        thread.start();
        entered.await();
        retransform(OldVersionTarget.class);

        // The interpreter rewrites getfield in the new version.
        check("get in new version", target.waitAndGet(null, null), 1000);

        setBreakpoint(waitAndGet, getBci);
        clearBreakpoint(waitAndGet, getBci);

        int events = breakpointEvents();
        release.countDown();
        thread.join();
        check("get in old version after breakpoint is cleared", result[0], 1000);
        check("breakpoint events after breakpoint is cleared", breakpointEvents() - events, 0);
    }

    // The old version is dropped while breakpoint is set.
    static WeakReference<Class<?>> testDroppedVersion() throws Exception {
        String name = Target.class.getName();
        byte[] bytes;
        try (InputStream in = Target.class.getResourceAsStream(name + ".class")) {
            bytes = in.readAllBytes();
        }
        Class<?> targetClass = new ClassLoader() {
            Class<?> define() {
                return defineClass(name, bytes, 0, bytes.length);
            }
        }.define();
        testNewVersion(targetClass, false, true);
        testNewVersion(targetClass, true, true);
        return new WeakReference<>(targetClass);
    }

    public static void main(String[] args) throws Exception {
        testNewVersion(Target.class, false, false);
        testNewVersion(Target.class, true, false);
        testOldVersion();

        // A debug VM checks breakpoints of the class when it is unloaded.
        WeakReference<Class<?>> targetClass = testDroppedVersion();
        for (int i = 0; i < 5 && targetClass.get() != null; i++) {
            System.gc();
        }
        System.out.println("Class unloaded: " + (targetClass.get() == null));
    }
}
