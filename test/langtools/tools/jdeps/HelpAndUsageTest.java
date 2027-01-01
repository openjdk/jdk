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

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

/*
 * @test
 * @bug 8397898
 * @summary Tests which stream various help/usage/version output goes to,
 *          possibly depending on context
 * @library lib
 * @build JdepsRunner
 * @run junit HelpAndUsageTest
 */
public class HelpAndUsageTest {

    /*
     * Help is requested, so output must appear on stdout.
     */
    @ParameterizedTest
    @ValueSource(strings = {"-h", "-?", "--help"})
    public void testHelp(String helpOption) {
        assertOnlyOutContains(JdepsRunner.run(helpOption), """
                Possible options include:
                  -h -? --help                  Print this help message""");
    }

    /*
     * There is an error in the tool call, so output must appear on stderr.
     */
    @Test
    public void testNoArguments() {
        var r = new JdepsRunner();
        r.run();
        assertOnlyErrContains(r, """
                Usage: jdeps <options> <path ...>
                <path> can be a pathname to a .class file, a directory, a JAR file.

                Possible options include:
                  -h -? --help                  Print this help message""");
    }

    /*
     * There is an error in the tool call, so output must appear on stderr.
     */
    @Test
    public void testUsageOnError() {
        var r = new JdepsRunner("--foo");
        r.run();
        assertOnlyErrContains(r, """
                Error: unknown option: --foo
                Usage: jdeps <options> <path ...>
                use --help for a list of possible options""");
    }

    /*
     * Version is requested, so it must appear on stdout.
     */
    @ParameterizedTest
    @ValueSource(strings = {"-version", "--version"})
    public void testVersion(String versionOption) {
        var r = JdepsRunner.run(versionOption);
        assertOnlyOutContains(r, String.valueOf(Runtime.version().feature()));
    }

    private static void assertOnlyErrContains(JdepsRunner r, String s) {
        var out = r.outNormalized();
        assertFalse(out.contains(s), "'" + out + "' vs '" + s + "'");
        var err = r.errNormalized();
        assertTrue(err.contains(s), "'" + err + "' vs '" + s + "'");
    }

    private static void assertOnlyOutContains(JdepsRunner r, String s) {
        var out = r.outNormalized();
        assertTrue(out.contains(s), "'" + out + "' vs '" + s + "'");
        var err = r.errNormalized();
        assertFalse(err.contains(s), "'" + err + "' vs '" + s + "'");
    }
}
