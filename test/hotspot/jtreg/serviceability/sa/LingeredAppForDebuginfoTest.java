/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
<<<<<<<< HEAD:test/hotspot/jtreg/compiler/lib/template_framework/InternalTemplateFrameworkException.java
========
 * Copyright (c) 2026, NTT DATA
>>>>>>>> jdk/master:test/hotspot/jtreg/serviceability/sa/LingeredAppForDebuginfoTest.java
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

<<<<<<<< HEAD:test/hotspot/jtreg/compiler/lib/template_framework/InternalTemplateFrameworkException.java
package compiler.lib.template_framework;

/**
 * This exception is thrown when there is an internal error in the Template
 * Framework.
 */
@SuppressWarnings("serial")
public class InternalTemplateFrameworkException extends RuntimeException {
    public InternalTemplateFrameworkException(String message) {
        super("Internal exception in Template Framework, please file a bug:" + System.lineSeparator() + message);
========
import jdk.test.lib.apps.LingeredApp;


public class LingeredAppForDebuginfoTest extends LingeredApp {

    static {
        System.loadLibrary("DebuginfoTest");
    }

    public static native void callSleep();

    public static void main(String[] args) {
        Thread.ofPlatform().start(LingeredAppForDebuginfoTest::callSleep);
        LingeredApp.main(args);
>>>>>>>> jdk/master:test/hotspot/jtreg/serviceability/sa/LingeredAppForDebuginfoTest.java
    }
}
