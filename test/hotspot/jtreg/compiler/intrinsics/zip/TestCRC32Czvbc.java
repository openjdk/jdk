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
 * @bug 8401000
 * @summary Test the RISC-V Zvbc accelerated CRC32C intrinsic
 * @requires os.arch == "riscv64" & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*zvbc.*"
 * @library /test/lib /
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @compile TestCRC32C.java
 * @run main/othervm/timeout=720 -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI compiler.intrinsics.zip.TestCRC32Czvbc
 */

package compiler.intrinsics.zip;

import java.util.ArrayList;
import java.util.List;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;
import jdk.test.whitebox.WhiteBox;
import jdk.test.whitebox.cpuinfo.CPUInfo;

public class TestCRC32Czvbc {
    private static final WhiteBox WB = WhiteBox.getWhiteBox();
    private static final String WORKER_ARG = "--worker";

    public static void main(String[] args) throws Exception {
        if (args.length > 0 && WORKER_ARG.equals(args[0])) {
            runWorkload();
        } else {
            runModes();
        }
    }

    private static void runModes() throws Exception {
        runMode("Zvbc only", true, "-XX:+UseZvbc", "-XX:-UseZbc");
        if (CPUInfo.hasFeature("zbc")) {
            runMode("Zvbc + Zbc", true, "-XX:+UseZvbc", "-XX:+UseZbc");
        }
        runMode("Zvbc default enablement", false, "-XX:+UseZvbc", "-XX:-UseZbc");
    }

    private static void runMode(String label, boolean explicitIntrinsic, String... modeFlags) throws Exception {
        System.out.println("Running mode [" + label + "]");

        List<String> cmd = new ArrayList<>();
        cmd.add("-Xbootclasspath/a:.");
        cmd.add("-Xbatch");
        cmd.add("-XX:+UnlockDiagnosticVMOptions");
        cmd.add("-XX:+WhiteBoxAPI");
        if (explicitIntrinsic) {
            cmd.add("-XX:+UseCRC32CIntrinsics");
        }
        for (String flag : modeFlags) {
            cmd.add(flag);
        }
        cmd.add(TestCRC32Czvbc.class.getName());
        cmd.add(WORKER_ARG);

        OutputAnalyzer output = ProcessTools.executeTestJava(cmd);
        output.shouldHaveExitValue(0);
    }

    private static void runWorkload() throws Exception {
        verifyIntrinsicEnablement();
        runBoundaryCoverage();
        TestCRC32C.main(new String[] {"-m", "2000"});
    }

    private static void verifyIntrinsicEnablement() {
        if (!WB.getBooleanVMFlag("UseZvbc") ||
            !WB.getBooleanVMFlag("UseRVV") ||
            !WB.getBooleanVMFlag("UseCRC32CIntrinsics")) {
            throw new RuntimeException("Expected UseZvbc, UseRVV and UseCRC32CIntrinsics to be enabled");
        }
    }

    private static void runBoundaryCoverage() throws Exception {
        int[] offsets = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 31};
        int[] sizes = {
                0, 1, 2, 3, 4, 7, 8, 15, 16, 17,
                31, 32, 33, 63, 64, 65,
                127, 128, 129,
                255, 256, 257,
                383, 384, 385,
                4095, 4096, 4097,
                8191, 8192, 8193
        };

        for (int offset : offsets) {
            for (int size : sizes) {
                TestCRC32C.verifyArrayUpdate(offset, size);
                TestCRC32C.verifyDirectByteBufferUpdate(offset, size);
            }
        }
    }
}
