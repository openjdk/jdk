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
 *
 */


/*
 * @test
 * @summary Test AOT archive unmapping with diagnostic flag AOTHeapRootSegmentEdgeTest
 * @bug 8396190
 * @requires vm.cds
 * @requires vm.flagless
 * @requires vm.gc != "Z"
 * @requires vm.debug == true
 * @library /test/lib
 * @build HeapRootSegmentEdgeTest
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar HeapRootSegmentEdgeTestApp
 * @run driver HeapRootSegmentEdgeTest
 */

import java.io.File;
import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.Platform;
import jdk.test.lib.process.OutputAnalyzer;

public class HeapRootSegmentEdgeTest {
    public static void main(String... args) throws Exception {
        SimpleCDSAppTester.of("HeapRootSegmentEdgeTest")
            .classpath("app.jar")
            .addVmArgs("-XX:+AOTHeapRootSegmentEdgeTest",
                       "-Xlog:aot")
            .appCommandLine("HeapRootSegmentEdgeTestApp")
            .setAssemblyChecker((OutputAnalyzer out) -> {
                    out.shouldMatch("remainder = [0-9]+ bytes, appending one dummy root @ .* for alignment");
                })
            .runAOTWorkflow();
    }
}

class HeapRootSegmentEdgeTestApp {
    public static void main(String[] args) {
        System.out.println("HelloWorld");
    }
}
