/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, NTT DATA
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

import java.nio.file.Path;
import java.util.Collections;
import java.util.Map;
import java.util.stream.Collectors;

import jdk.incubator.json.Json;

import jtreg.SkippedException;

import jdk.test.lib.JDKToolFinder;
import jdk.test.lib.JDKToolLauncher;
import jdk.test.lib.Platform;
import jdk.test.lib.SA.SATestUtils;
import jdk.test.lib.Utils;
import jdk.test.lib.apps.LingeredApp;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.util.CoreUtils;

/**
 * @test
 * @bug 8376269 8399452
 * @requires vm.hasSA
 * @requires vm.gc != "Z"
 * @requires os.family == "linux"
 * @requires os.arch == "amd64"
 * @library /test/lib
 * @modules jdk.incubator.json
 * @run driver TestJhsdbJstackMixedWithVDSOCallCore
 */
public class TestJhsdbJstackMixedWithVDSOCallCore {

    /**
     * Checks whether debuginfo for the target binary is available on debuginfod.
     * TODO: Better to move this method to SATestUtils for other tests in future
     *       when JSON API is graduated.
     * @param target path of ELF binary to check.
     * @return true if debuginfo is available on debuginfod.
     */
    public static boolean isDebuginfoAvailableOnDebuginfod(Path target) {
        boolean result = false;
        var envvars = SATestUtils.getDebuginfodEnvVars();
        if (!envvars.isEmpty()) {
            var pb = new ProcessBuilder("debuginfod-find",
                                        "metadata",
                                        "file",
                                        target.toString());
            pb.environment().putAll(envvars);
            pb.redirectErrorStream(true);
            try (var p = pb.start();
                 var in = p.inputReader()) {
                p.waitFor();
                var root = Json.parse(in.readAllAsString());
                if (root.get("results").asList().size() > 0) {
                    result = root.get("complete").asBoolean();
                }
            } catch (Exception e) {
                throw new SkippedException("debuginfod-find failed.", e);
            }
        }
        return result;
    }

    private static void runJstackMixed(String coreFileName, Map<String, String> envvars) throws Exception {
        JDKToolLauncher launcher = JDKToolLauncher.createUsingTestJDK("jhsdb");
        launcher.addVMArgs(Utils.getTestJavaOpts());
        launcher.addToolArg("jstack");
        launcher.addToolArg("--mixed");
        launcher.addToolArg("--exe");
        launcher.addToolArg(JDKToolFinder.getTestJDKTool("java"));
        launcher.addToolArg("--core");
        launcher.addToolArg(coreFileName);

        ProcessBuilder pb = SATestUtils.createProcessBuilder(launcher);
        if (!envvars.isEmpty()) {
            pb.environment().putAll(envvars);
            pb.environment().put("SA_DEBUGINFOD_ENABLED", "1");
        }
        Process jhsdb = pb.start();
        OutputAnalyzer out = new OutputAnalyzer(jhsdb);

        jhsdb.waitFor();

        System.out.println(out.getStdout());
        System.err.println(out.getStderr());

        out.shouldContain("vdso_gettimeofday");
    }

    public static void main(String... args) throws Throwable {
        if (Platform.isMusl()) {
            throw new SkippedException("This test does not work on musl libc.");
        }

        var kernelVersion = System.getProperty("os.version");
        var vdso = Path.of("/lib", "modules", kernelVersion, "vdso", "vdso64.so");
        var debuginfodEnv = Collections.EMPTY_MAP;
        if (isDebuginfoAvailableOnDebuginfod(vdso)) {
            debuginfodEnv = SATestUtils.getDebuginfodEnvVars();
        } else if (SATestUtils.getDebugInfo(vdso.toString()) == null) {
            // Skip this test if debuginfo of vDSO not found because internal
            // function of gettimeofday() would not be exported, and vDSO
            // binary might be stripped.
            throw new SkippedException("vDSO debuginfo not found (" + vdso.toString() + ")");
        }

        var app = new LingeredAppWithVDSOCall();
        app.setForceCrash(true);
        LingeredApp.startApp(app, CoreUtils.getAlwaysPretouchArg(true));
        app.waitAppTerminate();

        String crashOutput = app.getOutput().getStdout();
        String coreFileName = CoreUtils.getCoreFileLocation(crashOutput, app.getPid());
        runJstackMixed(coreFileName, debuginfodEnv);
    }
}
