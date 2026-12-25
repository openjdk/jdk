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

package jdk.jpackage.internal;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import jdk.jpackage.internal.resources.ResourceLocator;
import jdk.jpackage.test.Annotations.Parameter;
import jdk.jpackage.test.Annotations.Test;
import jdk.jpackage.test.Executor;
import jdk.jpackage.test.JUnitAdapter;
import jdk.jpackage.test.TKit;
import jdk.jpackage.test.WindowsHelper;


public class LauncherManifestTest extends JUnitAdapter {

    /**
     * Tests that the app launchers have the same application manifest as the
     * standard JDK launcher.
     */
    @Test
    @Parameter("jpackageapplauncher.exe")
    @Parameter("jpackageapplauncherw.exe")
    public static void test(String launcherName) throws IOException {
        final var workDir = TKit.createTempDirectory("manifest");

        final var launcher = workDir.resolve(launcherName);
        try (var in = ResourceLocator.class.getResourceAsStream(launcherName)) {
            Files.copy(in, launcher);
        }

        final var javaExe = Path.of(System.getProperty("java.home")).resolve("bin/java.exe");

        final var launcherManifest = readManifest(workDir, launcher);
        final var javaExeManifest = readManifest(workDir, javaExe);

        TKit.assertFalse(launcherManifest.isEmpty(), String.format(
                "Check [%s] launcher has an application manifest", launcherName));

        // The build puts the name of the executable in the manifest, they are the same otherwise.
        TKit.assertEquals(javaExeManifest.replace(assemblyName(javaExe), assemblyName(launcher)), launcherManifest,
                String.format("Check the application manifest of [%s] launcher matches the one of [%s]",
                        launcherName, javaExe.getFileName()));
    }

    private static String readManifest(Path outputDir, Path executable) throws IOException {
        final var extractedManifest = outputDir.resolve(executable.getFileName() + ".manifest");

        Executor.of(WindowsHelper.PowerShellPath(), "-NoLogo", "-NoProfile", "-ExecutionPolicy", "Unrestricted",
                "-File", EXTRACT_MANIFEST_PS1.toString(),
                "-InputExecutable", executable.toAbsolutePath().normalize().toString(),
                "-OutputManifest", extractedManifest.toAbsolutePath().normalize().toString()
        ).executeAndRepeatUntilExitCode(0, 5, 10);

        return Files.readString(extractedManifest);
    }

    private static String assemblyName(Path executable) {
        return String.format("name=\"%s\"", executable.getFileName());
    }

    private static final Path EXTRACT_MANIFEST_PS1 = TKit.TEST_SRC_ROOT.resolve(Path.of("resources/read-executable-manifest.ps1")).normalize();
}
