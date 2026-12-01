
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
 * @modules jdk.zipfs
 * @run junit NegativeZip64CentralDirectorySize
 */

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.FileSystem;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.jar.JarFile;
import java.util.zip.ZipFile;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import static org.junit.jupiter.api.Assertions.assertThrows;

public class NegativeZip64CentralDirectorySize {

    private static final int ZIP64_END_OFFSET = 1;
    private static final int ZIP64_LOC_OFFSET = ZIP64_END_OFFSET + 56;
    private static final int END_OFFSET = ZIP64_LOC_OFFSET + 20;

    @TempDir
    Path tempDir;

    private static byte[] archive() {
        byte[] zipArray = new byte[END_OFFSET + 22];
        ByteBuffer buffer = ByteBuffer.wrap(zipArray)
                .order(ByteOrder.LITTLE_ENDIAN);

        buffer.putInt(ZIP64_END_OFFSET, 0x06064b50);
        buffer.putLong(ZIP64_END_OFFSET + 4, 44);
        buffer.putShort(ZIP64_END_OFFSET + 12, (short) 45);
        buffer.putShort(ZIP64_END_OFFSET + 14, (short) 45);

        // Set the ZIP64 central directory size to -1.
        buffer.putLong(ZIP64_END_OFFSET + 40, -1L);
        buffer.putInt(ZIP64_LOC_OFFSET, 0x07064b50);
        buffer.putLong(ZIP64_LOC_OFFSET + 8, ZIP64_END_OFFSET);
        buffer.putInt(ZIP64_LOC_OFFSET + 16, 1);
        buffer.putInt(END_OFFSET, 0x06054b50);

        // Indicate that the central directory size is stored in ZIP64 END.
        buffer.putInt(END_OFFSET + 12, 0xffffffff);

        return zipArray;
    }

    private Path createArchive() throws IOException {
        Path path = tempDir.resolve("negative-zip64-cen.zip");
        return Files.write(path, archive());
    }

    @Test
    public void zipFile() throws IOException {
        Path path = createArchive();

        assertThrows(IOException.class, () -> {
            try (ZipFile zip = new ZipFile(path.toFile())) {}
        });
    }

    @Test
    public void jarFile() throws IOException {
        Path path = createArchive();

        assertThrows(IOException.class, () -> {
            try (JarFile jar = new JarFile(path.toFile())) {}
        });
    }

    @Test
    public void zipFileSystem() throws IOException {
        Path path = createArchive();

        assertThrows(IOException.class, () -> {
            try (FileSystem fs = FileSystems.newFileSystem(path)) {}
        });
    }
}
