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

/**
 * @test
 * @bug 8399497
 * @summary Test AOT code for a default method in an uninitialized interface
 * @requires vm.cds.supports.aot.code.caching
 * @requires vm.compiler2.enabled
 * @requires vm.flagless
 * @comment The C2 JIT compiler is required because the test verifies
 *          level 4 code generation and recompilation.
 * @library /test/lib /test/setup_aot
 * @build ${test.main.class}
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar
 *                 I S C TestUninitializedInterface
 * @run driver/timeout=480 ${test.main.class}
 */

import java.util.ArrayList;
import java.util.List;

import jdk.test.lib.cds.CDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;

public class TestAOTUninitializedInterface {

    public static void main(String... args) throws Exception {
        Tester t = new Tester();
        t.run(new String[] {"AOT", "--two-step-training"});
    }

    static class Tester extends CDSAppTester {
        public Tester() {
            super("TestAOTUninitializedInterface");
        }

        @Override
        public String classpath(RunMode runMode) {
            return "app.jar";
        }

        @Override
        public String[] vmArgs(RunMode runMode) {
            List<String> args = new ArrayList<String>();

            // Ensure compilations are finished before the JVM exits.
            args.add("-Xbatch");

            // Enable the logging checked by checkExecution().
            args.addAll(List.of("-Xlog:aot+codecache+init=debug",
                                "-Xlog:aot+codecache+nmethod=info",
                                "-Xlog:aot+codecache+exit=debug"));

            // Use a low AOT code invocation threshold to trigger C2 recompilation quickly.
            args.addAll(List.of("-XX:+UnlockDiagnosticVMOptions",
                                "-XX:+UseAOTCodeCounters",
                                "-XX:AOTCodeInvokeBase=1.0",
                                "-XX:AOTCodeInvokeScale=0.001",
                                "-XX:+AbortVMOnAOTCodeFailure"));

            if (runMode == RunMode.PRODUCTION) {
                args.addAll(List.of("-DuninitializedInvocations=300000",
                                    "-Xlog:jit+compilation"));
            }
            return args.toArray(new String[args.size()]);
        }

        @Override
        public String[] appCommandLine(RunMode runMode) {
            return new String[] { "TestUninitializedInterface" };
        }

        @Override
        public void checkExecution(OutputAnalyzer out, RunMode runMode) throws Exception {
            if (runMode == RunMode.TRAINING) {
                out.shouldContain("Result: 200015050");
            } else if (runMode == RunMode.ASSEMBLY) {
                out.shouldMatch("aot,codecache,nmethod.*\\(A4\\).*I\\.m\\(I\\)I.*wrote to AOT Code Cache");
                out.shouldMatch("aot,codecache,exit.*\\s+AOT code cache size: [1-9]\\d+ bytes");
            } else if (runMode == RunMode.PRODUCTION) {
                // AP4 may transition directly to JIT level 4 or through A4.
                out.shouldMatch("aot,codecache,nmethod.*\\(AP4\\).*I\\.m\\(I\\)I.*Loaded nmethod from AOT Code Cache");
                out.shouldMatch("jit,compilation.*b\\s+(?:A\\s+)?4\\s+I::m");
                out.shouldMatch("aot,codecache,init.*\\s+Loaded [1-9]\\d+ AOT code entries from AOT Code Cache");
                // The result differs from training because S.<clinit> executes more loop iterations.
                out.shouldContain("Result: -2044480256");
            }
            out.shouldHaveExitValue(0);
        }
    }
}

interface I {
    default int m(int x) {
        return x + 1;
    }
}
class S {
    static int sum;
    static {
        // C's superclass S is initialized before its interface I, which
        // declares a default method, so I is still not initialized here.
        C c = new C();
        int n = Integer.getInteger("uninitializedInvocations", 100);
        for (int i = 0; i < n; i++) {
            sum += c.m(i);
        }
    }
}
class C extends S implements I {
}
class TestUninitializedInterface {
    public static void main(String[] args) {
        C c = new C();
        int s = 0;
        // Now that I is initialized, invoke m() enough times to trigger C2 compilation.
        for (int i = 0; i < 20_000; i++) {
            s += c.m(i);
        }
        s += S.sum;
        System.out.println("Result: " + s);
    }
}
