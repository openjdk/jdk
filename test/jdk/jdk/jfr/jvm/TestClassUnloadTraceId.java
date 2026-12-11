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

import jdk.jfr.Event;
import jdk.jfr.Recording;
import jdk.test.lib.Asserts;
import jdk.test.lib.jfr.TestClassLoader;
import jdk.test.whitebox.WhiteBox;

/**
 * @test
 * @bug 8337514
 * @summary Unloading a recorded class preserves the current epoch's cleared bit on its loader class
 * @requires vm.hasJFR & vm.gc.Serial & vm.flagless
 * @library /test/lib /test/jdk
 * @build jdk.jfr.event.runtime.TestClasses jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   -XX:+UseSerialGC -XX:+ClassUnloading jdk.jfr.jvm.TestClassUnloadTraceId
 */
public class TestClassUnloadTraceId {
    private static final WhiteBox WB = WhiteBox.getWhiteBox();

    static class JfrClassEvent extends Event {
        Class<?> target;
    }

    public static void main(String[] args) throws Exception {
        try (var recording = new Recording()) {
            // Keep a single epoch and avoid disk flushpoints while sampling the tag.
            recording.setToDisk(false);
            recording.enable(JfrClassEvent.class).withoutStackTrace();
            recording.start();
            var target = recordClass();

            WB.fullGC();
            Asserts.assertTrue(target.refersTo(null), "The disposable class should have unloaded");

            // The loader instance dies with target. Its app-defined class survives.
            int state = WB.getJfrKlassState(TestClassLoader.class);
            boolean serialized = (state & WhiteBox.JFR_SERIALIZED) != 0;
            boolean cleared = (state & WhiteBox.JFR_CURRENT_EPOCH_CLEARED) != 0;
            System.out.printf("TestClassLoader after unload: serialized=%b, currentEpochCleared=%b%n", serialized, cleared);
            Asserts.assertTrue(serialized, "The unloading writer should have serialized TestClassLoader");
            Asserts.assertTrue(cleared, "The unloading writer cleared TestClassLoader's current-epoch cleared bit");
        }
    }

    private static WeakReference<Class<?>> recordClass() throws ClassNotFoundException {
        var loader = new TestClassLoader();
        Class<?> target = loader.loadClass("jdk.jfr.event.runtime.TestClasses");
        Asserts.assertTrue(target.getClassLoader() == loader, "Expected the disposable defining loader");
        var event = new JfrClassEvent();
        event.target = target;
        event.commit();
        Asserts.assertEQ(WB.getJfrKlassState(TestClassLoader.class), WhiteBox.JFR_CURRENT_EPOCH_CLEARED,
            "TestClassLoader should have its cleared bit set and should not yet be serialized");
        return new WeakReference<>(target);
    }
}
