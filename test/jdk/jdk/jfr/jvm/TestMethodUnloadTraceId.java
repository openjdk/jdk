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

package jdk.jfr.jvm;

import java.lang.ref.WeakReference;
import java.lang.reflect.Method;

import jdk.jfr.Event;
import jdk.jfr.Recording;
import jdk.test.lib.Asserts;
import jdk.test.lib.jfr.TestClassLoader;
import jdk.test.whitebox.WhiteBox;

/**
 * @test
 * @bug 8337514
 * @summary Unloading a recorded class preserves the current epoch's cleared bit on a tagged loader method
 * @requires vm.hasJFR & vm.gc.Serial & vm.flagless
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   -XX:+UseSerialGC -XX:+ClassUnloading jdk.jfr.jvm.TestMethodUnloadTraceId
 */
public class TestMethodUnloadTraceId {
    private static final WhiteBox WB = WhiteBox.getWhiteBox();

    static class Payload {}

    static class JfrClassEvent extends Event {
        Class<?> target;
    }

    static final class Loader extends TestClassLoader {
        WeakReference<Class<?>> recordPayload() throws ClassNotFoundException {
            Class<?> payload = loadClass(Payload.class.getName());
            Asserts.assertTrue(payload.getClassLoader() == this, "Expected this loader to define the payload");
            var event = new JfrClassEvent();
            event.target = payload;
            // The event references the payload and its stack trace tags this loader method.
            event.commit();
            return new WeakReference<>(payload);
        }
    }

    public static void main(String[] args) throws Exception {
        try (var recording = new Recording()) {
            recording.setToDisk(false);
            recording.enable(JfrClassEvent.class).withStackTrace();
            recording.start();

            Method method = Loader.class.getDeclaredMethod("recordPayload");
            var payload = new Loader().recordPayload();
            Asserts.assertEQ(WB.getJfrMethodState(method), WhiteBox.JFR_CURRENT_EPOCH_CLEARED,
                "The method should have its cleared bit set and should not yet be serialized");

            WB.fullGC();
            Asserts.assertTrue(payload.refersTo(null), "The disposable payload class should have unloaded");

            int state = WB.getJfrMethodState(method);
            boolean serialized = (state & WhiteBox.JFR_SERIALIZED) != 0;
            boolean cleared = (state & WhiteBox.JFR_CURRENT_EPOCH_CLEARED) != 0;
            System.out.printf("Loader.recordPayload after unload: serialized=%b, currentEpochCleared=%b%n", serialized, cleared);
            Asserts.assertTrue(serialized, "The unloading writer should have serialized the loader method");
            Asserts.assertTrue(cleared, "The unloading writer cleared the current-epoch cleared bit on the loader method");
        }
    }
}
