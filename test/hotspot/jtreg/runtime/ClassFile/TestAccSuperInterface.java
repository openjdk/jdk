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
 * @test id=nonpreview-toplevel
 * @bug 8398445
 * @summary Test correct handling of old and new interfaces when
 *          ACC_SUPER/ACC_IDENTITY is set
 * @library /test/lib
 * @requires vm.flagless
 * @compile TestAccSuperInterface.jasm
 * @run main/othervm TestAccSuperInterface top
 */

/*
 * @test id=nonpreview-nested
 * @library /test/lib
 * @requires vm.flagless
 * @compile TestAccSuperInterface.jasm
 * @run main/othervm TestAccSuperInterface nested
 */

/*
 * @test id=preview-toplevel
 * @library /test/lib
 * @requires vm.flagless
 * @compile TestAccSuperInterface.jasm
 * @run main/othervm --enable-preview TestAccSuperInterface top preview
 */

/*
 * @test id=preview-nested
 * @library /test/lib
 * @requires vm.flagless
 * @compile TestAccSuperInterface.jasm
 * @run main/othervm --enable-preview TestAccSuperInterface nested preview
 */

import java.lang.reflect.AccessFlag;
import jdk.test.lib.Asserts;

public class TestAccSuperInterface {

    static void loadLegacy(String name) throws Exception {
        System.out.println("Loading interface: " + name);
        Class<?> intf = Class.forName(name);
        boolean set = intf.accessFlags().contains(AccessFlag.SUPER);
        Asserts.assertFalse(set, "ACC_SUPER bit should not be set");
        set = intf.accessFlags().contains(AccessFlag.IDENTITY);
        Asserts.assertFalse(set, "ACC_IDENTITY bit should not be set");
        System.out.println(" - Succeeded");
    }

    static void loadIllegal(String name) throws Exception {
        System.out.println("Loading interface: " + name);
        try {
            Class<?> intf = Class.forName(name);
            throw new RuntimeException("Missing ClassFormatError");
        }
        catch (ClassFormatError cfe) {
            if (cfe.getMessage().contains("Illegal class modifiers")) {
                System.out.println(" - Got expected ClassFormatError");
            } else {
                throw new RuntimeException("Wrong ClassFormatError", cfe);
            }
        }
    }

    public static void main(String[] args) throws Exception {
        boolean topLevel = args[0].equals("top");
        boolean previewMode = args.length > 1;

        System.out.print("Testing " +
                         (previewMode ? "preview " : "non-preview ") + "mode ");
        if (topLevel) {
            System.out.println("for top-level interfaces");
            loadLegacy("LegacyIntf");
            loadIllegal("IllegalIntf");
        } else {
            System.out.println("for nested interfaces");
            loadLegacy("LegacyOuter$Intf");
            loadIllegal("IllegalOuter$Intf");
        }
    }
}
