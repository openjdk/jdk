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


/*
 * @test
 * @summary Sanity test for -Xlog:aot+setting
 * @bug 8392453
 * @requires vm.cds.supports.aot.class.linking
 * @requires vm.flagless
 * @library /test/lib
 * @build AOTSettingLog
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar AOTSettingLogApp
 * @run driver AOTSettingLog
 */

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Collections;

import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;

public class AOTSettingLog {
    static final String required_txt = "required.txt";
    static final String selected_txt = "selected.txt";

    public static void main(String... args) throws Exception {
        SimpleCDSAppTester tester = SimpleCDSAppTester.of("AOTSettingLog")
            .classpath("app.jar")
            .appCommandLine("AOTSettingLogApp")
            .runAOTTraining()
            .runAOTAssembly();

        tester.addVmArgs("-Xlog:aot+setting+required:file=" + required_txt + ":none");
        tester.addVmArgs("-Xlog:aot+setting+selected:file=" + selected_txt + ":none");
        tester.productionRun();
        checkOutput(true, ""); // should be identical

        tester.addVmArgs("-XX:-CompactStrings");
        tester.setCheckExitValue(false); // The production run will fail with mismatch options
        tester.setProductionChecker((OutputAnalyzer out) -> {
                out.shouldNotHaveExitValue(0);
                out.shouldContain("The AOT cache's CompactStrings setting (true) does not equal the current setting (false)");
            });
        tester.productionRun();
        checkOutput(false, "CompactStrings"); // Should be identical, except for CompactStrings

        tester.addVmArgs("-XX:+CompactStrings"); // Restore CompactStrings default

        tester.addVmArgs("-XX:-UseTLAB");
        tester.setCheckExitValue(false); // The production run will fail with mismatch options
        tester.setProductionChecker((OutputAnalyzer out) -> {
                out.shouldNotHaveExitValue(0);
                out.shouldContain("AOT Code Cache disabled: it was created with UseTLAB = true vs current false");
            });
        tester.productionRun();
        checkOutput(false, "UseTLAB"); // Should be identical, except for UseTLAB
    }


    static void checkOutput(boolean sameFlagValue, String flagName) throws Exception {
        ArrayList<String> required = readFile(required_txt);
        ArrayList<String> selected = readFile(selected_txt);

        if (required.size() != selected.size()) {
            throw new RuntimeException(required_txt + " has " + required.size() + "lines, but" +
                                       selected_txt + " has " + selected.size() + "lines");
        }

        for (int i = 0; i < required.size(); i++) {
            String r = required.get(i).trim();
            String s = selected.get(i).trim();
            if (!sameFlagValue && r.contains(flagName)) {
                if (!r.contains("true")) {
                    throw new RuntimeException("Unexpected: " + required_txt + ":" + i + " = \"" + r + "\"");
                }
                if (!s.contains("false")) {
                    throw new RuntimeException("Unexpected: " + selected_txt + ":" + i + " = \"" + s + "\"");
                }
            } else if (!r.equals(s)) {
                if (r.contains("CompressedOops::base()")) {
                  // Different not-null COOP bases are allowed by AOT code
                  // because assembler encoding is the same.
                  continue;
                }
                throw new RuntimeException(required_txt + ":" + i + " =  \"" + r + "\", but " +
                                           selected_txt + ":" + i + " =  \"" + s + "\"");
            }
        }
    }

    static ArrayList<String> readFile(String file) throws Exception {
        ArrayList<String> lines = new ArrayList<>(
            Files.readAllLines(Path.of(file), StandardCharsets.UTF_8)
        );
        Collections.sort(lines);
        return lines;
    }
}

class AOTSettingLogApp {
    public static void main(String[] args) {
        System.out.println("HelloWorld");
    }
}
