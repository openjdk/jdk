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

/**
 * @test
 * @bug 8399077
 * @summary Test that C1 does not emit null-free profiling, when Valhalla is disabled.
 * @comment This test will fail once Valhalla is out of preview and should be removed.
 * @requires vm.flagless & vm.compiler1.enabled & vm.bits == 64
 * @modules java.base/jdk.internal.misc
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

package compiler.valhalla.valuetypes;

import jdk.internal.misc.Unsafe;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;

public class TestNullFreeProfilingDisabledWithoutValhalla {
    public static void main(String[] args) throws Exception {
        ProcessBuilder pb = ProcessTools.createLimitedTestJavaProcessBuilder(
            "-Xbatch", "-XX:+UnlockDiagnosticVMOptions", "-XX:+PrintMethodData",
            "-XX:-ProfileInterpreter", // only interested in C1 profiling
            "-XX:TieredStopAtLevel=3",
            "--add-opens", "java.base/jdk.internal.misc=ALL-UNNAMED",
            "-XX:CompileCommand=compileonly,compiler.valhalla.valuetypes.TestNullFreeProfilingDisabledWithoutValhalla::test",
            Launcher.class.getName());

        OutputAnalyzer analyzer = new OutputAnalyzer(pb.start());
        analyzer.shouldHaveExitValue(0);
        analyzer.shouldMatch("bci: \\d+\\h+ArrayLoad");
        analyzer.shouldNotMatch("bci: \\d+\\h+ArrayLoad\\h+flags\\(\\d+\\)");
    }

    static Object test(Object[] a1, Object[] a2, int i, boolean flag) {
        Object[] merge = flag ? a1 : a2;
        // The merge makes the array type unknown. With --enable-preview C1 would
        // profile null-freeness. This should not happen without --enable-preview.
        return merge[i & 1];
    }

    static class Launcher {
        private static final Unsafe UNSAFE = Unsafe.getUnsafe();

        public static void main(String[] args) throws Exception {
            Integer[] a1 = { 1, 2 };
            String[] a2 = { "a", "b" };

            // In orde to make the null-free profiling visible without Valhalla
            // enabled, we set the null-free bit in the mark word using Unsafe.
            final long nullFreeBit = 1 << 8;
            UNSAFE.putLong(a1, 0L, UNSAFE.getLong(a1, 0L) | nullFreeBit);
            UNSAFE.putLong(a2, 0L, UNSAFE.getLong(a2, 0L) | nullFreeBit);

            for (int i = 0; i < 10_000; i++) {
                test(a1, a2, i, i % 2 == 0);
            }
        }
    }
}
