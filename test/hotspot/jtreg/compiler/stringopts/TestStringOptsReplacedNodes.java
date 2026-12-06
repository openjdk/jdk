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

/*
 * @test
 * @bug 8394179
 * @summary Printing the graph after string concatenation optimization must not
 *          read replaced nodes freed with the string opts resource area.
 * @requires vm.compiler2.enabled & vm.debug
 * @run main/othervm -XX:-TieredCompilation -Xbatch
 *                   -XX:CompileCommand=quiet
 *                   -XX:CompileOnly=${test.main.class}::concat
 *                   -XX:CompileCommand=PrintIdealPhase,${test.main.class}::concat,BEFORE_REMOVEUSELESS
 *                   ${test.main.class}
 */

package compiler.stringopts;

public class TestStringOptsReplacedNodes {

    static String concat(String prefix, int index) {
        return new StringBuilder().append(prefix).append(index).toString();
    }

    public static void main(String[] args) {
        for (int i = 0; i < 20_000; i++) {
            String result = concat("p", i);
            if (!result.equals("p" + i)) {
                throw new RuntimeException("Unexpected result: " + result);
            }
        }
    }
}
