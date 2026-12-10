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

import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.helpers.ClassFileInstaller;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.whitebox.WhiteBox;
import jdk.test.whitebox.code.Compiler;

import java.lang.reflect.Method;
import java.util.List;

class AppendixCompilationSetup {

    static final String wbJar = ClassFileInstaller.getJarPath("WhiteBox.jar");
    static final String[] WB_ARGS = {"-Xbatch",
        "-XX:+UnlockDiagnosticVMOptions",
        "-XX:+WhiteBoxAPI",
        "-Xbootclasspath/a:" + wbJar
    };
    static final String[] GENERIC_ARGS = {"-esa",
        "-XX:+AOTClassLinking",
        "-Xlog:aot+resolve=trace",
        "-Xlog:aot+codecache+nmethod=info",
        "-Xlog:cds+class=debug"};
    static final boolean c2Enabled = Compiler.isC2Enabled();
    static final List<String> codes = List.of("\\(A4\\)", "\\(AP4\\)");

    public static SimpleCDSAppTester forClassName(String className) {
        return SimpleCDSAppTester.of(className)
            .addVmArgs(GENERIC_ARGS)
            .addVmArgs(WB_ARGS)
            .setTrainingChecker((OutputAnalyzer output) -> output.shouldContain("Hello " + className));
    }

    public static void assertMethodsCompiledIfC2Enabled(OutputAnalyzer output, String className, List<String> methodNames) {
        output.shouldNotMatch("rejected .* CP entry.*");
        methodNames.forEach(m ->
            output.shouldNotMatch("'%s\\.%s\\(.*store to AOT Code Cache failed".formatted(className, m))
        );
        if (c2Enabled) {
            methodNames.forEach(m -> codes.forEach(c ->
                output.shouldMatch("%s '%s\\.%s\\(.*wrote to AOT Code Cache".formatted(c, className, m))
            ));
        }
    }

}

class AppendixCompilationTestRun {

    private static final WhiteBox WB = WhiteBox.getWhiteBox();
    private static final int C2 = 4;

    public static void runHotMethodsListWithForcedC2(ThrowingRunnable hotCode, Method... hotMethods) throws Throwable {
        hotCode.run();
        for (var m : hotMethods) {
            forceC2(m);
        }
        hotCode.run();
    }

    private static void forceC2(Method m) {
        if (WB.getMethodCompilationLevel(m) != C2) {
            WB.enqueueMethodForCompilation(m, C2);
        }
    }

    public static void runProduction(SimpleCDSAppTester base, String expectedOutput) throws Exception {
        base
            .setVmArgs("-Xlog:cds,aot", "-esa")
            .addVmArgs(AppendixCompilationSetup.WB_ARGS)
            .setProductionChecker((OutputAnalyzer output) -> output.shouldContain(expectedOutput))
            .productionRun();
    }

    @FunctionalInterface
    interface ThrowingRunnable {
        void run() throws Throwable;
    }

}
