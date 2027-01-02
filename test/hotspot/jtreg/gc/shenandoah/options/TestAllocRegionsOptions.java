/*
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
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
 * @summary Verify alloc-region option validation (power-of-2 and range rejection) and effective counts
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 * @requires os.maxMemory > 2G
 * @library /test/lib
 * @modules java.base/jdk.internal.misc
 *          java.management
 * @run driver TestAllocRegionsOptions
 */

import jdk.test.lib.process.ProcessTools;
import jdk.test.lib.process.OutputAnalyzer;

public class TestAllocRegionsOptions {
    private static final String[] FLAGS = {
        "ShenandoahMutatorAllocRegions",
        "ShenandoahCollectorAllocRegions",
        "ShenandoahOldCollectorAllocRegions",
    };

    public static void main(String[] args) throws Exception {
        testPowerOfTwoRejection();
        testOutOfRangeRejection();
        testPowerOfTwoAcceptance();
        testEffectiveCounts();
    }

    private static void testPowerOfTwoRejection() throws Exception {
        for (String flag : FLAGS) {
            for (int bad : new int[]{3, 6, 12, 24, 31}) {
                OutputAnalyzer output = ProcessTools.executeLimitedTestJava(
                        "-Xmx128m",
                        "-XX:+UnlockDiagnosticVMOptions",
                        "-XX:+UnlockExperimentalVMOptions",
                        "-XX:+UseShenandoahGC",
                        "-XX:" + flag + "=" + bad,
                        "-version");
                output.shouldContain(flag + " to be a power of 2");
                output.shouldNotHaveExitValue(0);
            }
        }
    }

    private static void testOutOfRangeRejection() throws Exception {
        // The flags are declared range(1, 32), so 0 and anything above 32 are rejected by the
        // flag machinery itself.
        for (String flag : FLAGS) {
            for (int bad : new int[]{0, 64}) {
                OutputAnalyzer output = ProcessTools.executeLimitedTestJava(
                        "-Xmx128m",
                        "-XX:+UnlockDiagnosticVMOptions",
                        "-XX:+UnlockExperimentalVMOptions",
                        "-XX:+UseShenandoahGC",
                        "-XX:" + flag + "=" + bad,
                        "-version");
                output.shouldContain(flag);
                output.shouldNotHaveExitValue(0);
            }
        }
    }

    private static void testPowerOfTwoAcceptance() throws Exception {
        for (String flag : FLAGS) {
            for (int good : new int[]{1, 2, 32}) {
                OutputAnalyzer output = ProcessTools.executeLimitedTestJava(
                        "-Xmx256m",
                        "-XX:+UnlockDiagnosticVMOptions",
                        "-XX:+UnlockExperimentalVMOptions",
                        "-XX:+UseShenandoahGC",
                        "-XX:" + flag + "=" + good,
                        "-version");
                output.shouldHaveExitValue(0);
            }
        }
    }

    private static void testEffectiveCounts() throws Exception {
        // Defaults are hardcoded at mutator 8, collector 4 and old collector 2. They are not
        // derived from CPU count or heap size, so heap size does not change them.
        assertEffectiveCount(8, 4, 2, "-Xmx256m");
        assertEffectiveCount(8, 4, 2, "-Xmx2g", "-XX:ShenandoahRegionSize=256K");

        // Explicit values are honored verbatim, independent of heap size.
        assertEffectiveCount(32, 16, 8,
                "-Xmx256m",
                "-XX:ShenandoahMutatorAllocRegions=32",
                "-XX:ShenandoahCollectorAllocRegions=16",
                "-XX:ShenandoahOldCollectorAllocRegions=8");

        // Striping fully disabled.
        assertEffectiveCount(1, 1, 1,
                "-Xmx256m",
                "-XX:ShenandoahMutatorAllocRegions=1",
                "-XX:ShenandoahCollectorAllocRegions=1",
                "-XX:ShenandoahOldCollectorAllocRegions=1");
    }

    private static void assertEffectiveCount(int expectedMutator, int expectedCollector,
                                             int expectedOldCollector,
                                             String... extraFlags) throws Exception {
        String[] baseFlags = {
            "-XX:+UseShenandoahGC",
            "-XX:+UnlockDiagnosticVMOptions",
            "-XX:+UnlockExperimentalVMOptions",
            "-Xlog:gc+init",
        };
        String[] allFlags = new String[baseFlags.length + extraFlags.length + 1];
        System.arraycopy(baseFlags, 0, allFlags, 0, baseFlags.length);
        System.arraycopy(extraFlags, 0, allFlags, baseFlags.length, extraFlags.length);
        allFlags[allFlags.length - 1] = "-version";

        OutputAnalyzer output = ProcessTools.executeLimitedTestJava(allFlags);
        output.shouldHaveExitValue(0);
        output.shouldContain("CAS Alloc Regions: mutator=" + expectedMutator
                             + ", collector=" + expectedCollector
                             + ", old collector=" + expectedOldCollector);
    }
}
