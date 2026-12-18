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
package gc.serial;

import java.lang.ref.Reference;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;
import jdk.test.whitebox.WhiteBox;

/*
 * @test TestUpgradeToFullGC
 * @bug 8397891 8399608
 * @summary Tests that upgrades to full gc occur properly or not depending on the
 *          allocation and type of garbage collection if the old gen is expanded.
 * @requires vm.gc.Serial
 * @requires vm.flagless
 * @library /test/lib
 * @modules java.base/jdk.internal.misc
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run driver gc.serial.TestUpgradeToFullGC
 */
public class TestUpgradeToFullGC {

    private static final int MB = 1024 * 1024;
    private static final String UPGRADE_STRING = "Upgrade to full collection";
    private static enum TestCase {
        DirectFull,      // Allocation does not fit young gen, direct allocation into old gen. No young collection will be executed.
        AllocationFits,  // Allocation fits into old generation without expanding old gen. A young collection will NOT upgrade to full collection.
        Upgrade,         // Allocation does not fit into old generation expands old gen. A young collection will upgrade to full collection.
        WhiteBox         // Allocation does not fit into old generation expands old gen. A whitebox young collection will not upgrade to full collection anyway.
    };

    private static void runTest(TestCase test) throws Exception {
        OutputAnalyzer output = ProcessTools.executeLimitedTestJava(
                "-Xms34m",
                "-Xmn30m",
                "-Xmx128m",
                "-XX:+UseSerialGC",
                "-Xbootclasspath/a:.",
                "-XX:+UnlockDiagnosticVMOptions", "-XX:+WhiteBoxAPI",
                "-cp", System.getProperty("java.class.path"),
                "-Xlog:gc=trace,gc+heap",
                GCTest.class.getName(),
                test.name());
        System.out.println(output.getStdout());
        System.out.println(output.getStderr());
        System.out.flush();
        switch (test) {
            case DirectFull : {
                output.shouldNotContain("Pause Young (Allocation Failure)");
                output.shouldNotContain(UPGRADE_STRING);
                output.shouldContain("Pause Full (Allocation Failure)");
                break;
            }
            case AllocationFits: {
                output.shouldContain("Pause Young (Allocation Failure)");
                output.shouldNotContain(UPGRADE_STRING);
                output.shouldNotContain("Pause Full (Allocation Failure)");
                break;
            }
            case Upgrade: {
                output.shouldContain("Pause Young (Allocation Failure)");
                output.shouldContain(UPGRADE_STRING);
                output.shouldContain("Pause Full (Allocation Failure)");
                break;
            }
            case WhiteBox: {
                output.shouldContain("Pause Full (WhiteBox Initiated Full GC)");
                output.shouldNotContain(UPGRADE_STRING);
                output.shouldContain("Pause Young (WhiteBox Initiated Young GC)");
                output.shouldNotContain("Pause Full (WhiteBox Initiated Young GC)");
                break;
            }
        }
        output.shouldHaveExitValue(0);
    }

    public static void main(String args[]) throws Exception {
        runTest(TestCase.DirectFull);
        runTest(TestCase.AllocationFits);
        runTest(TestCase.Upgrade);
        runTest(TestCase.WhiteBox);
    }

    static class GCTest {

        static final WhiteBox wb = WhiteBox.getWhiteBox();
        static Object sink;

        public static void main(String[] args) {
            System.out.println("Test case: " + args[0]);
            wb.fullGC();
            Object obj = null;

            switch (TestCase.valueOf(args[0])) {
                case TestCase.DirectFull: {
                    // Can not be accomodated in young generation, so a full GC should occur immediately.
                    obj = new byte[40 * MB];
                    break;
                }
                case TestCase.AllocationFits: {
                    // Can be allocated in Old gen without expansion, so no upgrade to full gc occurs.
                    obj = new byte[2 * MB];
                    // Induce a young collection with an allocation failure cause. Cause it by regular allocation
                    // so that there is the possibility to upgrade to full gc (it should not).
                    for (int i = 0; i < 100000; i++) {
                        sink = new byte[1000];
                    }
                    break;
                }
                case TestCase.Upgrade: {
                    // Can not be allocated in Old gen without expansion, so upgrade to full gc occurs.
                    obj = new byte[18 * MB];
                    // Induce a young collection with an allocation failure cause. Cause it by regular allocation
                    // so that Serial GC will upgrade to full gc as the promotion of obj will expand old gen.
                    for (int i = 0; i < 10000; i++) {
                        sink = new byte[1000];
                    }
                    break;
                }
                case TestCase.WhiteBox: {
                    // Can not be allocated in Old gen without expansion, but since it is a whitebox induced
                    // garbage collection, no upgrade to full gc occurs.
                    obj = new byte[18 * MB];
                    wb.youngGC();
                    break;
                }
            }
            Reference.reachabilityFence(obj);
        }
    }
}
