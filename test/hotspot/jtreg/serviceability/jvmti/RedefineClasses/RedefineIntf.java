/*
<<<<<<<< HEAD:test/langtools/tools/javac/diags/examples/NotApplicableTypes.java
 * Copyright (c) 2022, 2026, Oracle and/or its affiliates. All rights reserved.
========
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
>>>>>>>> jdk/master:test/hotspot/jtreg/serviceability/jvmti/RedefineClasses/RedefineIntf.java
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
<<<<<<<< HEAD:test/langtools/tools/javac/diags/examples/NotApplicableTypes.java

// key: compiler.misc.not.applicable.types
// key: compiler.err.prob.found.req

class NotApplicableTypes {
    void t(int i) {
        switch (i) {
            case Integer j -> {}
        }
========
public interface RedefineIntf {
    int ORIGINAL_RETURN = 1;
    int NEW_RETURN = 2;
    public default int defaultMethod() {
        return ORIGINAL_RETURN;
>>>>>>>> jdk/master:test/hotspot/jtreg/serviceability/jvmti/RedefineClasses/RedefineIntf.java
    }
}
