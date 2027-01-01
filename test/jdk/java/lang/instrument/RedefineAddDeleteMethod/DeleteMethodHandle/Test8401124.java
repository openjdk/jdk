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
 * @bug 8401124
 * @summary ResolvedMethodTable: treat NSME targets as dead entries to avoid grow failure
 * @library /test/lib
 * @modules java.compiler
 *          java.instrument
 * @requires vm.jvmti
 * @run main RedefineClassHelper
 * @run main/othervm -XX:+AllowRedefinitionToAddDeleteMethods -javaagent:redefineagent.jar Test8401124
 */

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.net.URI;
import java.nio.file.DirectoryStream;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.TreeSet;
import java.util.concurrent.TimeUnit;

import jdk.test.lib.compiler.InMemoryJavaCompiler;

public class Test8401124 {
    private static final int TARGET_COUNT = 3000;
    private static final List<MethodHandle> retained = new ArrayList<>(TARGET_COUNT);

    private static final String SAMPLE_ORIGINAL =
        "class Sample { static int value() { return 0; } }";
    private static final String SAMPLE_WITH_HELPER =
        "class Sample { static int value() { return helper(); } " +
        "private static int helper() { return 1; } }";

    public static void main(String[] args) throws Throwable {
        if (Sample.value() != 0) {
            throw new RuntimeException("Unexpected initial value");
        }

        RedefineClassHelper.redefineClass(Sample.class,
                InMemoryJavaCompiler.compile("Sample", SAMPLE_WITH_HELPER));
        if (Sample.value() != 1) {
            throw new RuntimeException("Unexpected value after adding helper");
        }
        MethodHandle deleted = MethodHandles.privateLookupIn(Sample.class, MethodHandles.lookup())
                .findStatic(Sample.class, "helper", MethodType.methodType(int.class));
        if ((int) deleted.invokeExact() != 1) {
            throw new RuntimeException("Unexpected helper result");
        }

        RedefineClassHelper.redefineClass(Sample.class,
                InMemoryJavaCompiler.compile("Sample", SAMPLE_ORIGINAL));
        if (Sample.value() != 0 || Sample.class.getDeclaredMethods().length != 1) {
            throw new RuntimeException("Unexpected class shape after deleting helper");
        }

        collectPublicHandles();
        if (retained.size() < TARGET_COUNT) {
            throw new RuntimeException("Not enough handles collected: " + retained.size());
        }
        System.gc();
        TimeUnit.SECONDS.sleep(1L);

        try {
            int r = (int) deleted.invokeExact();
            throw new RuntimeException("Expected NoSuchMethodError, got " + r);
        } catch (NoSuchMethodError expected) {
        }
        System.out.println("Passed with " + retained.size() + " retained handles");
    }

    private static void collectPublicHandles() throws Exception {
        Module base = Object.class.getModule();
        for (String pkg : new TreeSet<>(base.getPackages())) {
            if (!base.isExported(pkg) || !pkg.startsWith("java.")) {
                continue;
            }
            Path folder = FileSystems.getFileSystem(URI.create("jrt:/"))
                    .getPath("/modules/java.base", pkg.replace('.', '/'));
            try (DirectoryStream<Path> entries = Files.newDirectoryStream(folder, "*.class")) {
                for (Path entry : entries) {
                    collectClass(pkg, entry.getFileName().toString());
                    if (retained.size() >= TARGET_COUNT) {
                        return;
                    }
                }
            }
        }
    }

    private static void collectClass(String pkg, String file) throws Exception {
        if (file.contains("$")) {
            return;
        }
        Class<?> type = Class.forName(pkg + "." + file.substring(0, file.length() - 6), false, null);
        if (!Modifier.isPublic(type.getModifiers()) ||
            type == MethodHandle.class || type == java.lang.invoke.VarHandle.class) {
            return;
        }
        for (Method method : type.getDeclaredMethods()) {
            if (Modifier.isPublic(method.getModifiers())) {
                retained.add(MethodHandles.lookup().unreflect(method));
            }
        }
    }
}

class Sample {
    static int value() {
        return 0;
    }
}

