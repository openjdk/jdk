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

import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.nio.file.Files;
import java.nio.file.Path;

public class ToString {
    private static final Path DIRECTORY = Path.of("toString");
    private static final Path FILE = DIRECTORY.resolve("file-8385144.txt");

    private static void check(Object object) {
        check(object, "[name=" + FILE.getFileName()
                + "]@" + Integer.toHexString(System.identityHashCode(object)));
    }

    private static void check(Object object, String expected) {
        if (!object.toString().equals(expected)) {
            throw new RuntimeException("Expected: " + expected
                    + ", actual: " + object);
        }
    }

    private static void checkDescriptor(Object object) {
        // Descriptor streams retain Object.toString(), which calls
        // overridden hashCode().
        check(object, object.getClass().getName()
                + "@" + Integer.toHexString(object.hashCode()));
    }

    public static void main(String[] args) throws Exception {
        Files.createDirectory(DIRECTORY);
        Files.createFile(FILE);
        try (var stream = new FileInputStream(FILE.toFile());
             var fromDescriptor = new FileInputStream(stream.getFD());
             var subclassFromDescriptor = new TestFileInputStream(stream.getFD())) {
            check(stream);
            checkDescriptor(fromDescriptor);
            checkDescriptor(subclassFromDescriptor);
        }
        try (var stream = new FileOutputStream(FILE.toFile());
             var fromDescriptor = new FileOutputStream(stream.getFD());
             var subclassFromDescriptor = new TestFileOutputStream(stream.getFD())) {
            check(stream);
            checkDescriptor(fromDescriptor);
            checkDescriptor(subclassFromDescriptor);
        }
        try (var file = new RandomAccessFile(FILE.toFile(), "rw")) {
            check(file);
        }

        // Check that file-backed toString() uses the identity hash,
        // even when hashCode() is overridden.
        try (var stream = new TestFileInputStream(FILE.toFile())) {
            check(stream);
        }
        try (var stream = new TestFileOutputStream(FILE.toFile())) {
            check(stream);
        }
        try (var file = new TestRandomAccessFile(FILE.toFile(), "rw")) {
            check(file);
        }

        try (var stream = new CustomFileInputStream(FILE.toFile())) {
            check(stream, "CustomFileInputStream");
        }
        try (var stream = new CustomFileOutputStream(FILE.toFile())) {
            check(stream, "CustomFileOutputStream");
        }
        try (var file = new CustomRandomAccessFile(FILE.toFile(), "rw")) {
            check(file, "CustomRandomAccessFile");
        }
    }

    private static class TestFileInputStream extends FileInputStream {
        TestFileInputStream(File file) throws FileNotFoundException {
            super(file);
        }

        TestFileInputStream(FileDescriptor descriptor) {
            super(descriptor);
        }

        @Override
        public int hashCode() {
            return 0;
        }
    }

    private static class TestFileOutputStream extends FileOutputStream {
        TestFileOutputStream(File file) throws FileNotFoundException {
            super(file);
        }

        TestFileOutputStream(FileDescriptor descriptor) {
            super(descriptor);
        }

        @Override
        public int hashCode() {
            return 0;
        }
    }

    private static class TestRandomAccessFile extends RandomAccessFile {
        TestRandomAccessFile(File file, String mode) throws FileNotFoundException {
            super(file, mode);
        }

        @Override
        public int hashCode() {
            return 0;
        }
    }

    private static class CustomFileInputStream extends FileInputStream {
        CustomFileInputStream(File file) throws FileNotFoundException {
            super(file);
        }

        @Override
        public String toString() {
            return "CustomFileInputStream";
        }
    }

    private static class CustomFileOutputStream extends FileOutputStream {
        CustomFileOutputStream(File file) throws FileNotFoundException {
            super(file);
        }

        @Override
        public String toString() {
            return "CustomFileOutputStream";
        }
    }

    private static class CustomRandomAccessFile extends RandomAccessFile {
        CustomRandomAccessFile(File file, String mode) throws FileNotFoundException {
            super(file, mode);
        }

        @Override
        public String toString() {
            return "CustomRandomAccessFile";
        }
    }
}
