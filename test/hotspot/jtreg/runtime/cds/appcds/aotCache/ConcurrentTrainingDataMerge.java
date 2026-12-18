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
 * @bug 8398933
 * @summary End AOT retraining while application threads use the base compilation profile
 * @requires vm.cds.supports.aot.class.linking & vm.compiler1.enabled & vm.compiler2.enabled
 * @library /test/lib
 * @modules jdk.management
 * @build ConcurrentTrainingDataMerge jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar whitebox.jar jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar ConcurrentTrainingDataMergeApp
 * @run driver ConcurrentTrainingDataMerge
 */

import java.lang.management.ManagementFactory;
import java.lang.reflect.Method;
import java.util.concurrent.CountDownLatch;

import jdk.management.HotSpotAOTCacheMXBean;
import jdk.test.lib.StringArrayUtils;
import jdk.test.lib.cds.CDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.whitebox.WhiteBox;

public class ConcurrentTrainingDataMerge extends CDSAppTester {
    ConcurrentTrainingDataMerge() {
        super("ConcurrentTrainingDataMerge");
        useWhiteBox("whitebox.jar");
    }

    public static void main(String[] args) throws Exception {
        new ConcurrentTrainingDataMerge().run("AOT-Iterative2", "--two-step-training");
    }

    @Override
    public String classpath(RunMode mode) {
        return "app.jar";
    }

    @Override
    public String[] vmArgs(RunMode mode) {
        String[] args = {
            "-Xbatch", "-XX:+TieredCompilation", "-XX:TieredStopAtLevel=4",
            "-XX:CompileCommand=compileonly,ConcurrentTrainingDataMergeApp::target",
            mode == RunMode.ASSEMBLY ? "-Xlog:aot+training+data" : "-Xlog:aot"
        };
        if (mode == RunMode.TRAINING && isAOTRetraining()) {
            // Keep eager replay from queuing target while WhiteBox requests each level.
            return StringArrayUtils.concat(args, "-XX:-AOTCompileEagerly");
        }
        return args;
    }

    @Override
    public String[] appCommandLine(RunMode mode) {
        String phase = isAOTRetraining() ? "retrain" : "base";
        return new String[] { "ConcurrentTrainingDataMergeApp", mode == RunMode.PRODUCTION ? "production" : phase };
    }

    @Override
    public void checkExecution(OutputAnalyzer out, RunMode mode) {
        if (mode == RunMode.ASSEMBLY) {
            String compile = "ConcurrentTrainingDataMergeApp.*\\.target\\(I\\)I#\\d+L";
            out.shouldMatch(compile + "3");
            if (isAOTRetraining()) {
                out.shouldMatch(compile + "1");
                out.shouldMatch(compile + "2");
                out.shouldMatch(compile + "4");
            } else {
                out.shouldNotMatch(compile + "4");
            }
        }
    }
}

class ConcurrentTrainingDataMergeApp {
    static volatile boolean done;

    static int target(int value) {
        return value * 31 + 1;
    }

    public static void main(String[] args) throws Exception {
        if (target(2) != 63) {
            throw new AssertionError();
        }
        if (args[0].equals("production")) {
            return;
        }

        WhiteBox wb = WhiteBox.getWhiteBox();
        Method method = ConcurrentTrainingDataMergeApp.class.getDeclaredMethod("target", int.class);
        wb.markMethodProfiled(method);
        int[] levels = args[0].equals("base") ? new int[] { 3 } : new int[] { 1, 2, 3, 4 };
        for (int level : levels) {
            wb.deoptimizeMethod(method);
            if (!wb.enqueueMethodForCompilation(method, level) || wb.getMethodCompilationLevel(method) != level) {
                throw new AssertionError("Failed to compile target at level " + level);
            }
        }
        if (args[0].equals("base")) {
            return;
        }

        // Leave the target interpreted so invocation events keep consulting its training data.
        wb.deoptimizeMethod(method);
        wb.makeMethodNotCompilable(method);
        HotSpotAOTCacheMXBean bean = ManagementFactory.getPlatformMXBean(HotSpotAOTCacheMXBean.class);
        Thread[] workers = new Thread[4];
        CountDownLatch ready = new CountDownLatch(workers.length);
        for (int i = 0; i < workers.length; i++) {
            workers[i] = Thread.ofPlatform().start(() -> {
                int value = 0;
                for (int j = 0; j < 1024; j++) {
                    value = target(value);
                }
                ready.countDown();
                while (!done) {
                    value = target(value);
                }
            });
        }
        try {
            ready.await();
            if (!bean.endRecording()) {
                throw new AssertionError("Recording ended before the workers were ready");
            }
        } finally {
            done = true;
            for (Thread worker : workers) {
                worker.join();
            }
        }
    }
}
