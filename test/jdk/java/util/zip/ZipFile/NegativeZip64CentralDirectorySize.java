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
 * @summary Reject negative ZIP64 central directory sizes and offsets
 * @modules jdk.zipfs
 * @run junit ${test.main.class}
 */

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.FileSystem;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.jar.JarFile;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class NegativeZip64CentralDirectorySize {

    // Constants from ZipConstants64.
    private static final long ZIP64_ENDSIG = 0x06064b50L;
    private static final long ZIP64_LOCSIG = 0x07064b50L;
    private static final long ZIP64_MAGICVAL = 0xffffffffL;

    private static final int ZIP64_ENDHDR = 56;
    private static final int ZIP64_LOCHDR = 20;
    private static final int ZIP64_ENDLEN = 4;
    private static final int ZIP64_ENDVEM = 12;
    private static final int ZIP64_ENDVER = 14;
    private static final int ZIP64_ENDSIZ = 40;
    private static final int ZIP64_ENDOFF = 48;
    private static final int ZIP64_LOCOFF = 8;
    private static final int ZIP64_LOCTOT = 16;

    private static final int ZIP64_END_OFFSET = 1;
    private static final int ZIP64_LOC_OFFSET =
            ZIP64_END_OFFSET + ZIP64_ENDHDR;
    private static final int END_OFFSET =
            ZIP64_LOC_OFFSET + ZIP64_LOCHDR;

    private static final String ERROR =
            "invalid END header (negative central directory size or offset)";

    /*
     * Construct a minimal ZIP64 archive with a one-byte prefix,
     * followed by a ZIP64 END record, ZIP64 locator, and standard
     * END record. No central directory entries are needed.
     *
     * When negativeOffset is false, the ZIP64 central directory
     * size is -1. Otherwise, the central directory offset is -1.
     * The corresponding standard END field contains the ZIP64
     * sentinel, forcing the parser to read the malformed value.
     */
    private static byte[] createZip64Archive(boolean negativeOffset) {
        byte[] zipArray = new byte[END_OFFSET + ZipEntry.ENDHDR];
        ByteBuffer buffer = ByteBuffer.wrap(zipArray)
                .order(ByteOrder.LITTLE_ENDIAN);

        // ZIP64 END signature.
        buffer.putInt(ZIP64_END_OFFSET, (int) ZIP64_ENDSIG);

        // Size of ZIP64 END, excluding the signature and size fields.
        buffer.putLong(ZIP64_END_OFFSET + ZIP64_ENDLEN,
                ZIP64_ENDHDR - 12L);

        // Version made by (4.5).
        buffer.putShort(ZIP64_END_OFFSET + ZIP64_ENDVEM, (short) 45);

        // Version needed to extract (4.5).
        buffer.putShort(ZIP64_END_OFFSET + ZIP64_ENDVER, (short) 45);

        // ZIP64 central directory size.
        buffer.putLong(ZIP64_END_OFFSET + ZIP64_ENDSIZ,
                negativeOffset ? 0 : -1L);

        // ZIP64 central directory offset.
        buffer.putLong(ZIP64_END_OFFSET + ZIP64_ENDOFF,
                negativeOffset ? -1L : 0);

        // ZIP64 locator signature.
        buffer.putInt(ZIP64_LOC_OFFSET, (int) ZIP64_LOCSIG);

        // Offset of the ZIP64 END record.
        buffer.putLong(ZIP64_LOC_OFFSET + ZIP64_LOCOFF,
                ZIP64_END_OFFSET);

        // Total number of disks.
        buffer.putInt(ZIP64_LOC_OFFSET + ZIP64_LOCTOT, 1);

        // Standard END record signature.
        buffer.putInt(END_OFFSET, (int) ZipEntry.ENDSIG);

        // Central directory size; use the ZIP64 sentinel when needed.
        buffer.putInt(END_OFFSET + ZipEntry.ENDSIZ,
                negativeOffset ? 0 : (int) ZIP64_MAGICVAL);

        // Central directory offset; use the ZIP64 sentinel when needed.
        buffer.putInt(END_OFFSET + ZipEntry.ENDOFF,
                negativeOffset ? (int) ZIP64_MAGICVAL : 0);

        return zipArray;
    }

    private static Path createArchive(boolean negativeOffset)
            throws IOException {
        return Files.write(
                Path.of("negative-zip64.zip"),
                createZip64Archive(negativeOffset));
    }

    /*
     * Verify that ZipFile rejects both a negative ZIP64 central
     * directory size and a negative offset with IOException,
     * rather than an unchecked exception during archive opening.
     */
    @ParameterizedTest
    @ValueSource(booleans = {false, true})
    public void testZipFile(boolean negativeOffset) throws IOException {
        Path path = createArchive(negativeOffset);

        IOException ex = assertThrows(IOException.class, () -> {
            try (ZipFile zip = new ZipFile(path.toFile())) {
            }
        });
        assertEquals(ERROR, ex.getMessage());
    }

    /*
     * JarFile extends ZipFile and uses the same central directory
     * parsing logic. Verify that opening a malformed JAR also
     * reports IOException for both negative ZIP64 fields.
     */
    @ParameterizedTest
    @ValueSource(booleans = {false, true})
    public void testJarFile(boolean negativeOffset) throws IOException {
        Path path = createArchive(negativeOffset);

        IOException ex = assertThrows(IOException.class, () -> {
            try (JarFile jar = new JarFile(path.toFile())) {
            }
        });
        assertEquals(ERROR, ex.getMessage());
    }

    /*
     * The ZIP file system provider has its own ZIP64 END parsing
     * implementation. Verify that FileSystems.newFileSystem()
     * rejects both negative fields with IOException.
     */
    @ParameterizedTest
    @ValueSource(booleans = {false, true})
    public void testZipFileSystem(boolean negativeOffset) throws IOException {
        Path path = createArchive(negativeOffset);

        IOException ex = assertThrows(IOException.class, () -> {
            try (FileSystem fs = FileSystems.newFileSystem(path)) {
            }
        });
        assertEquals(ERROR, ex.getMessage());
    }
}
