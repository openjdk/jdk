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

import java.io.IOException;
import java.lang.module.ModuleFinder;
import java.nio.file.Files;
import java.nio.file.Paths;
import org.junit.jupiter.api.Assumptions;
import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

/*
 * @test
 * @bug 8397898
 * @summary Tests that --print-module-deps emits non-result output only
 *          to the error stream
 * @library ../lib
 * @build CompilerUtils JdepsRunner JdepsUtil
 * @run junit PrintModuleDeps
 */
public class PrintModuleDeps {

    private static final String TEST_SRC = System.getProperty("test.src");

    /*
     * Although "Warning: split package" could be triggered easier, this test
     * goes the extra mile to simulate the real life setup where the bug was
     * first observed.
     */
    @Test
    public void testSplitPackage() throws IOException {
        // java.transaction.xa is required to simulate a split package condition
        // between a system module and a jar file available on the classpath
        Assumptions.assumeTrue(ModuleFinder.ofSystem().find("java.transaction.xa")
                .isPresent());
        // limit modules to exclude java.transaction.xa, or else compilation will fail
        CompilerUtils.compile(Paths.get(TEST_SRC, "src"), Paths.get("out"),
                "--limit-modules", "java.base");
        var jarRoot = Paths.get("out");
        var javax = Paths.get("out", "javax");
        try (var files = Files.find(jarRoot, Integer.MAX_VALUE, (p, a) -> a.isRegularFile() && p.startsWith(javax))) {
            JdepsUtil.createJar(Paths.get("j2ee.jar"), jarRoot, files);
        }
        var jdeps = JdepsRunner.run("--print-module-deps",
                "--recursive",
                "--class-path",
                "j2ee.jar",
                "out/MyApp.class");
        checkWarnings(jdeps, "Warning: split package: javax.transaction.xa "
                + "jrt:/java.transaction.xa j2ee.jar");
    }

    @Test
    public void testMissingDeps() throws IOException {
        CompilerUtils.compile(Paths.get(TEST_SRC, "src2"), Paths.get("out2"));
        var jdeps = new JdepsRunner("--print-module-deps", "--recursive", "out2/B.class");
        jdeps.run();
        checkWarnings(jdeps, "Error: Missing dependencies: classes not found "
                + "from the module path and classpath.");
    }

    @Test
    public void testMissingPath() {
        var nonExistentPath = "non-existent-file.jar";
        var jdeps = JdepsRunner.run("--print-module-deps", nonExistentPath);
        checkWarnings(jdeps, "Warning: Path does not exist: " + nonExistentPath);
    }

    private static void checkWarnings(JdepsRunner jdeps, String... warnings) {
        String out = jdeps.out();
        String err = jdeps.err();
        for (var w : warnings) {
            assertFalse(out.contains(w), "'" + out + "' vs '" + w + "'");
            assertTrue(err.contains(w), "'" + err + "' vs '" + w + "'");
        }
    }
}
