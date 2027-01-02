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
 * @bug 8394825
 * @summary Check the local L3 arraycopy threshold and explicit overrides.
 * @requires os.family == "linux" & os.simpleArch == "x64"
 * @library /test/lib
 * @run driver compiler.arraycopy.TestArrayCopyNonTemporalThreshold
 */

package compiler.arraycopy;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.Set;

import jdk.test.lib.Asserts;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;

public class TestArrayCopyNonTemporalThreshold {
    public static void main(String[] args) throws Exception {
        for (long value : new long[] {0, 65536, 0xffff_ffffL}) {
            Asserts.assertEQ(threshold("-XX:ArrayCopyNonTemporalThreshold=" + value), value);
        }

        long actual = threshold("-XX:UseAVX=2");
        // A hypervisor may expose caches to Linux but omit deterministic CPUID data.
        if (actual == 0) {
            System.out.println("No usable deterministic L3 information; automatic NT stores are disabled.");
            return;
        }

        String vendor = Files.readString(Path.of("/proc/cpuinfo")).lines()
                .filter(line -> line.startsWith("vendor_id"))
                .findFirst().orElseThrow().split(":")[1].trim();
        Set<Long> expected = new HashSet<>();
        // Include every domain because the child JVM may start on a different CPU.
        try (var cpus = Files.newDirectoryStream(Path.of("/sys/devices/system/cpu"), "cpu[0-9]*")) {
            for (Path cpu : cpus) {
                Path caches = cpu.resolve("cache");
                if (!Files.isDirectory(caches)) {
                    continue;
                }
                try (var entries = Files.newDirectoryStream(caches, "index*")) {
                    for (Path cache : entries) {
                        if (!Files.readString(cache.resolve("level")).trim().equals("3")) {
                            continue;
                        }
                        String size = Files.readString(cache.resolve("size")).trim();
                        Asserts.assertTrue(size.endsWith("K"), "Unexpected cache size: " + size);
                        long bytes = Long.parseLong(size.substring(0, size.length() - 1)) * 1024;
                        long value = switch (vendor) {
                            case "HygonGenuine" -> bytes * 3 / 8;
                            case "GenuineIntel" -> bytes / 4;
                            case "AuthenticAMD" -> bytes * 3 / 4;
                            default -> bytes;
                        };
                        expected.add(value);
                    }
                }
            }
        }
        Asserts.assertTrue(expected.contains(actual),
                "Expected a local L3 threshold from " + expected + ", got " + actual);
    }

    private static long threshold(String option) throws Exception {
        OutputAnalyzer output = new OutputAnalyzer(ProcessTools.createLimitedTestJavaProcessBuilder(
                "-XX:+UnlockDiagnosticVMOptions", "-XX:+PrintFlagsFinal", option, "-version").start());
        output.shouldHaveExitValue(0);
        return Long.parseLong(output.firstMatch("ArrayCopyNonTemporalThreshold\\s*=\\s*(\\d+)", 1));
    }
}
