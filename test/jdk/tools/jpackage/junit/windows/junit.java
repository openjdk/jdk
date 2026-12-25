/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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

/* @test
 * @summary Test function reading OS version from PE file
 * @requires (os.family == "windows")
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/ExecutableOSVersionTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.ExecutableOSVersionTest
 */

/* @test
 * @summary Test app launchers have the same application manifest as java.exe
 * @requires (os.family == "windows")
 * @library /test/jdk/tools/jpackage/helpers
 * @library /test/jdk/tools/jpackage/junit/tools
 * @build jdk.jpackage.test.*
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/LauncherManifestTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.LauncherManifestTest
 */

/* @test
 * @summary WixVariables unit tests
 * @requires (os.family == "windows")
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/WixVariablesTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.WixVariablesTest
 */

/* @test
 * @summary UiSpec unit tests
 * @requires (os.family == "windows")
 * @modules jdk.jpackage/jdk.jpackage.internal.wixui:open
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/wixui/UISpecTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.wixui.UISpecTest
 */

/* @test
 * @summary Test WiX Toolset lookup algorithm
 * @requires (os.family == "windows")
 * @library /test/jdk/tools/jpackage/helpers
 * @build jdk.jpackage.test.*
 * @build jdk.jpackage.test.mock.*
 * @build jdk.jpackage.test.stdmock.*
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/WixToolTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.WixToolTest
 */

/* @test
 * @summary WinMsiPackageBuilder unit tests
 * @requires (os.family == "windows")
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/WinMsiPackageBuilderTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.WinMsiPackageBuilderTest
 */

/* @test
 * @summary RtfConverter unit tests
 * @requires (os.family == "windows")
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/RtfConverterTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.RtfConverterTest
 */

/* @test
 * @summary WixComponentKeyTest unit tests
 * @requires (os.family == "windows")
 * @compile/module=jdk.jpackage -Xlint:all -Werror
 *    jdk/jpackage/internal/WixComponentKeyTest.java
 * @run junit jdk.jpackage/jdk.jpackage.internal.WixComponentKeyTest
 */
