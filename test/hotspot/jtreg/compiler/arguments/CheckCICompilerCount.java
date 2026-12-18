/*
 * Copyright (c) 2015, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @test CheckCheckCICompilerCount
 * @bug 8130858 8132525 8162881 8379396 8384124
 * @summary Check that correct range of values for CICompilerCount are allowed depending on whether tiered is enabled or not
 * @library /test/lib /
 * @requires vm.flagless
 * @requires !jdk.static
 * @modules java.base/jdk.internal.misc
 *          java.management
 * @run driver compiler.arguments.CheckCICompilerCount
 */

package compiler.arguments;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;

public class CheckCICompilerCount {
    private static final String[][] NON_TIERED_ARGUMENTS = {
        {
            "-server",
            "-XX:-TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=0",
            "-version"
        },
        {
            "-server",
            "-XX:-TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-server",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-XX:-TieredCompilation",
            "-version"
        },
        {
            "-client",
            "-XX:-TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=0",
            "-version"
        },
        {
            "-client",
            "-XX:-TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-client",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-XX:-TieredCompilation",
            "-version"
        }
    };

    private static final String[] NON_TIERED_EXPECTED_OUTPUTS = {
            "CICompilerCount (0) must be at least 1",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "CICompilerCount (0) must be at least 1",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 1                                         {product} {command line}"
    };

    private static final int[] NON_TIERED_EXIT = {
        1,
        0,
        0,
        1,
        0,
        0
    };

    private static final String[][] TIERED_ARGUMENTS = {
        {
            "-server",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-server",
            "-XX:+TieredCompilation",
            "-XX:TieredStopAtLevel=1",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-server",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-XX:TieredStopAtLevel=1",
            "-version"
        },
        {
            "-server",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=2",
            "-version"
        },
        {
            "-client",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-client",
            "-XX:+TieredCompilation",
            "-XX:TieredStopAtLevel=1",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-version"
        },
        {
            "-client",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=1",
            "-XX:TieredStopAtLevel=1",
            "-version"
        },
        {
            "-client",
            "-XX:+TieredCompilation",
            "-XX:+PrintFlagsFinal",
            "-XX:CICompilerCount=2",
            "-version"
        }
    };

    private static final String[] TIERED_EXPECTED_OUTPUTS = {
            "CICompilerCount (1) must be at least 2",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 2                                         {product} {command line}",
            "CICompilerCount (1) must be at least 2",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 1                                         {product} {command line}",
            "intx CICompilerCount                          = 2                                         {product} {command line}",
    };

    private static final int[] TIERED_EXIT = {
        1,
        0,
        0,
        0,
        1,
        0,
        0,
        0
    };

    private static final String[][] INVALID_ARGUMENTS = {
        {
            "-XX:CICompilerCount=100M",
            "-version"
        },
    };

    private static final String[] INVALID_EXPECTED_OUTPUTS = {
        // "CICompilerCount is too large" is a common prefix for two different messages:
        // - product build: flag constraint fires early: "CICompilerCount is too large for current active processor count N"
        // - debug build: CodeCache overflow guard fires: "CICompilerCount is too large: compiler buffer size exceeds the CodeCache size limit"
        "CICompilerCount is too large"
    };

    private static final int[] INVALID_EXIT = {
        1,
    };

    private static final String[][] ACTIVE_PROCESSOR_ARGUMENTS = {
        {
            "-server",
            "-XX:ActiveProcessorCount=1",
            "-XX:TieredStopAtLevel=0",
            "-XX:+PrintFlagsFinal",
            "-version"
        },
        {
            "-server",
            "-XX:ActiveProcessorCount=1",
            "-XX:TieredStopAtLevel=1",
            "-XX:+PrintFlagsFinal",
            "-version"
        },
        {
            "-server",
            "-XX:ActiveProcessorCount=1",
            "-XX:+PrintFlagsFinal",
            "-version"
        },
    };

    private static final String[] ACTIVE_PROCESSOR_EXPECTED_OUTPUTS = {
            "intx CICompilerCount                          = 0                                         {product}",
            "intx CICompilerCount                          = 1                                         {product}",
            "intx CICompilerCount                          = 2                                         {product}",
    };

    private static final int[] ACTIVE_PROCESSOR_EXIT = {
        0,
        0,
        0,
    };

    private static void verifyOptionBehavior(String[] arguments, String expected_output, int exit, boolean tiered) throws Exception {
        ProcessBuilder pb;
        OutputAnalyzer out;

        pb = ProcessTools.createLimitedTestJavaProcessBuilder(arguments);
        out = new OutputAnalyzer(pb.start());

        try {
            out.shouldHaveExitValue(exit);
            out.shouldContain(expected_output);
        } catch (RuntimeException e) {
            // Check if tiered compilation is available in this JVM
            // Version. Throw exception only if it is available.
            if (!(tiered && out.getOutput().contains("-XX:+TieredCompilation not supported in this VM"))) {
                throw new RuntimeException(e);
            }
        }
    }

    public static void main(String[] args) throws Exception {
        if (NON_TIERED_ARGUMENTS.length != NON_TIERED_EXPECTED_OUTPUTS.length || NON_TIERED_ARGUMENTS.length != NON_TIERED_EXIT.length) {
            throw new RuntimeException("Test is set up incorrectly: length of arguments, expected outputs and exit codes in non-tiered mode of operation do not match.");
        }

        if (TIERED_ARGUMENTS.length != TIERED_EXPECTED_OUTPUTS.length || TIERED_ARGUMENTS.length != TIERED_EXIT.length) {
            throw new RuntimeException("Test is set up incorrectly: length of arguments, expected outputs and exit codes in tiered mode of operation do not match.");
        }

        if (INVALID_ARGUMENTS.length != INVALID_EXPECTED_OUTPUTS.length || INVALID_ARGUMENTS.length != INVALID_EXIT.length) {
            throw new RuntimeException("Test is set up incorrectly: length of arguments, expected outputs and exit codes in invalid arguments cases do not match.");
        }

        if (ACTIVE_PROCESSOR_ARGUMENTS.length != ACTIVE_PROCESSOR_EXPECTED_OUTPUTS.length || ACTIVE_PROCESSOR_ARGUMENTS.length != ACTIVE_PROCESSOR_EXIT.length) {
            throw new RuntimeException("Test is set up incorrectly: length of arguments, expected outputs and exit codes in ActiveProcessorCount cases do not match.");
        }

        for (int i = 0; i < NON_TIERED_ARGUMENTS.length; i++) {
            verifyOptionBehavior(NON_TIERED_ARGUMENTS[i], NON_TIERED_EXPECTED_OUTPUTS[i], NON_TIERED_EXIT[i], false);
        }

        for (int i = 0; i < TIERED_ARGUMENTS.length; i++) {
            verifyOptionBehavior(TIERED_ARGUMENTS[i], TIERED_EXPECTED_OUTPUTS[i], TIERED_EXIT[i], true);
        }

        for (int i = 0; i < INVALID_ARGUMENTS.length; i++) {
            verifyOptionBehavior(INVALID_ARGUMENTS[i], INVALID_EXPECTED_OUTPUTS[i], INVALID_EXIT[i], true);
        }

        for (int i = 0; i < ACTIVE_PROCESSOR_ARGUMENTS.length; i++) {
            verifyOptionBehavior(ACTIVE_PROCESSOR_ARGUMENTS[i],
                                 ACTIVE_PROCESSOR_EXPECTED_OUTPUTS[i],
                                 ACTIVE_PROCESSOR_EXIT[i],
                                 false);
        }
    }
}
