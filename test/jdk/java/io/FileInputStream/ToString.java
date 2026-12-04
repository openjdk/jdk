/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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
 * @bug 8385144
 * @summary Improve FileInputStream, FileOutputStream, and RandomAccessFile toString()
 * @run main ToString
 */

import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.nio.file.Files;
import java.nio.file.Path;

public class ToString {
    private static final Path DIRECTORY = Path.of("toString");
    private static final Path FILE = DIRECTORY.resolve("file-8385144.txt");

    private static void check(Object object) {
        String expected = FILE.getFileName()
                + "@" + Integer.toHexString(System.identityHashCode(object));
        if (!object.toString().equals(expected)) {
            throw new RuntimeException("Expected: " + expected
                    + ", actual: " + object);
        }
    }

    public static void main(String[] args) throws Exception {
        Files.createDirectory(DIRECTORY);
        Files.createFile(FILE);
        try (FileInputStream stream = new FileInputStream(FILE.toFile())) {
            check(stream);
        }
        try (FileOutputStream stream = new FileOutputStream(FILE.toFile())) {
            check(stream);
        }
        try (RandomAccessFile file = new RandomAccessFile(FILE.toFile(), "rw")) {
            check(file);
        }
    }
}
