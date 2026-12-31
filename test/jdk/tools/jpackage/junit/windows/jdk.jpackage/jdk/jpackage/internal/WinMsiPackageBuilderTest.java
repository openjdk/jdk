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

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotEquals;

import java.nio.charset.StandardCharsets;
import java.util.UUID;
import jdk.internal.util.Architecture;
import org.junit.jupiter.api.Test;

class WinMsiPackageBuilderTest {

    @Test
    void testProductCodeX64Unchanged() {
        // Product codes of x64 packages must stay the same as before the architecture was taken into account
        var expected = UUID.nameUUIDFromBytes("ProductCode/Acme/Foo/1.0".getBytes(StandardCharsets.UTF_8));
        assertEquals(expected, WinMsiPackageBuilder.productCode("Acme", "Foo", "1.0", Architecture.X64));
    }

    @Test
    void testProductCodeDependsOnArchitecture() {
        var x64 = WinMsiPackageBuilder.productCode("Acme", "Foo", "1.0", Architecture.X64);
        var aarch64 = WinMsiPackageBuilder.productCode("Acme", "Foo", "1.0", Architecture.AARCH64);
        assertNotEquals(x64, aarch64);
    }
}
