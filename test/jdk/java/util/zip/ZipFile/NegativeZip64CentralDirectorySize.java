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

/**
 * @test
 * @bug 8398553
 * @summary Negative ZIP64 central directory sizes must be reported as IOException
 */

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.file.FileSystem;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.jar.JarFile;
import java.util.zip.ZipFile;

public class NegativeZip64CentralDirectorySize {

    static void write16(ByteArrayOutputStream out, int value) {
        out.write(value);
        out.write(value >>> 8);
    }

    static void write32(ByteArrayOutputStream out, long value) {
        for (int i = 0; i < 4; i++) {
            out.write((int) (value >>> (i * 8)));
        }
    }

    static void write64(ByteArrayOutputStream out, long value) {
        write32(out, value);
        write32(out, value >>> 32);
    }

    static byte[] archive() {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        out.write(0);
        write32(out, 0x06064b50L);
        write64(out, 44);
        write16(out, 45);
        write16(out, 45);
        write32(out, 0);
        write32(out, 0);
        write64(out, 0);
        write64(out, 0);
        write64(out, -1);
        write64(out, 0);
        write32(out, 0x07064b50L);
        write32(out, 0);
        write64(out, 1);
        write32(out, 1);
        write32(out, 0x06054b50L);
        write16(out, 0);
        write16(out, 0);
        write16(out, 0);
        write16(out, 0);
        write32(out, 0xffffffffL);
        write32(out, 0);
        write16(out, 0);
        return out.toByteArray();
    }

    interface Opener {
        void open(Path path) throws Exception;
    }

    static void expectIOException(Path path, Opener opener) throws Exception {
        try {
            opener.open(path);
            throw new RuntimeException("Negative central directory size was accepted");
        } catch (IOException expected) {
        }
    }

    public static void main(String[] args) throws Exception {
        Path path = Files.createTempFile("negative-zip64-cen", ".zip");
        try {
            Files.write(path, archive());
            expectIOException(path, p -> new ZipFile(p.toFile()).close());
            expectIOException(path, p -> new JarFile(p.toFile()).close());
            expectIOException(path, p -> {
                FileSystem fs = FileSystems.newFileSystem(p);
                fs.close();
            });
        } finally {
            Files.deleteIfExists(path);
        }
    }
}
