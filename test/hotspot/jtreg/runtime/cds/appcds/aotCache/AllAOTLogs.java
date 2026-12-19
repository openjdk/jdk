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
 * @summary Sanity test for -Xlog:aot*=trace
 * @bug 8400432
 * @requires vm.cds.supports.aot.class.linking
 * @library /test/lib
 * @build AllAOTLogs
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar AllAOTLogsApp
 * @run driver AllAOTLogs AOT
 * @run driver AllAOTLogs AOT-Iterative1
 */

import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;

public class AllAOTLogs {
    public static void main(String... args) throws Exception {
        SimpleCDSAppTester.of("AllAOTLogs")
            .addVmArgs("-Xlog:aot*=trace:file=allaot.log:none:filesize=0")
            .classpath("app.jar")
            .appCommandLine("AllAOTLogsApp")
            .run(args);
    }
}

class AllAOTLogsApp {
    public static void main(String[] args) {
        System.out.println("HelloWorld");
    }
}
