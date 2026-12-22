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

package gc.g1;

/*
 * @test
 * @bug 8304649
 * @summary Verify G1 full GC log titles and causes for explicit collections and allocation pressure.
 * @requires vm.gc.G1
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run driver gc.g1.TestG1FullGCLogCause
 */

import java.util.regex.Pattern;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;
import jdk.test.whitebox.WhiteBox;

public class TestG1FullGCLogCause {
    public static void main(String[] args) throws Exception {
        OutputAnalyzer regular = run("regular");
        verifyPause(regular, "Pause Full (System.gc())");
        verifyAllocationPauses(regular, "Allocation Failure");

        OutputAnalyzer humongous = run("humongous");
        verifyAllocationPauses(humongous, "G1 Humongous Allocation");

        OutputAnalyzer noRegions = run("no-regions");
        verifyPause(noRegions, "Pause Full (G1 Compaction Pause) (No Available Regions)");
    }

    private static OutputAnalyzer run(String scenario) throws Exception {
        return ProcessTools.executeLimitedTestJava(
                "-XX:+UseG1GC", "-Xms32m", "-Xmx32m", "-XX:G1HeapRegionSize=1m",
                "-XX:-UseGCOverheadLimit", "-XX:+UnlockDiagnosticVMOptions",
                "-XX:+WhiteBoxAPI", "-Xbootclasspath/a:.", "-Xlog:gc",
                RunGC.class.getName(), scenario).shouldHaveExitValue(0);
    }

    private static void verifyAllocationPauses(OutputAnalyzer output, String cause) {
        verifyPause(output, "Pause Full (G1 Compaction Pause) (" + cause + ")");
        verifyPause(output, "Pause Full (G1 Maximal Compaction Pause) (" + cause + ")");
    }

    private static void verifyPause(OutputAnalyzer output, String title) {
        // The heap usage starts with a digit immediately after the title and cause.
        output.shouldMatch(Pattern.quote(title) + " \\d");
    }

    public static class RunGC {
        private static final WhiteBox WB = WhiteBox.getWhiteBox();
        private static byte[][] live;

        public static void main(String[] args) {
            int humongousSize = WB.g1RegionSize() / 2 + 1;
            int allocationSize = args[0].equals("regular") ? 8 * 1024 : humongousSize;
            live = new byte[(int) (Runtime.getRuntime().maxMemory() / allocationSize) + 1][];
            System.gc();

            if (args[0].equals("no-regions")) {
                // Each humongous allocation consumes one region. Request a young GC
                // once the fixed-size heap has no regions available for evacuation.
                for (int i = 0; WB.g1NumFreeRegions() > 0; i++) {
                    live[i] = new byte[humongousSize];
                }
                WB.youngGC();
                return;
            }

            try {
                for (int i = 0; i < live.length; i++) {
                    live[i] = new byte[allocationSize];
                }
            } catch (OutOfMemoryError expected) {
                return;
            }
            throw new AssertionError("Expected allocation to fail with a full heap");
        }
    }
}
