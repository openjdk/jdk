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
 * @bug 8398547
 * @summary Reject oversized LOC name and extra fields with ZipException
 * @run junit ZipInputStreamExtraLength
 */

import java.io.ByteArrayInputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.jar.JarInputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class ZipInputStreamExtraLength {

    private static byte[] createLOCHeader(int nameLength, int extraLength) {
        byte[] zipArray = new byte[
                ZipEntry.LOCHDR + nameLength + extraLength];
        ByteBuffer header = ByteBuffer.wrap(zipArray)
                .order(ByteOrder.LITTLE_ENDIAN);

        /*
         * Create only a LOC record, not a complete ZIP archive.
         * All unspecified fields are zero.
         */
        header.putInt(0, (int) ZipEntry.LOCSIG);

        // Version needed: 2.0; general purpose bit flags: 0 (none).
        header.putShort(ZipEntry.LOCVER, (short) 20);
        header.putShort(ZipEntry.LOCFLG, (short) 0);
        header.putShort(ZipEntry.LOCHOW, (short) ZipEntry.STORED);
        header.putShort(ZipEntry.LOCNAM, (short) nameLength);
        header.putShort(ZipEntry.LOCEXT, (short) extraLength);

        Arrays.fill(zipArray, ZipEntry.LOCHDR,
                ZipEntry.LOCHDR + nameLength, (byte) 'a');

        return zipArray;
    }

    private static void expectZipException(int extraLength) {
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (ZipInputStream in = new ZipInputStream(
                    new ByteArrayInputStream(
                            createLOCHeader(0, extraLength)))) {
                in.getNextEntry();
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    @ParameterizedTest
    @ValueSource(ints = {65490, 65535})
    public void oversizedExtraFieldZipInputStream(int extraLength) {
        // Process a LOC with an oversized extra field and no entry name.
        expectZipException(extraLength);
    }

    @Test
    public void oversizedExtraFieldJarInputStream() {
        // JarInputStream processes the first LOC during construction.
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (JarInputStream in = new JarInputStream(
                    new ByteArrayInputStream(
                            createLOCHeader(0, 65490)), false)) {
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    @Test
    public void oversizedNameWithoutExtraField() {
        // CEN header (46) + name (65490) exceeds 65535 bytes.
        byte[] header = createLOCHeader(65490, 0);

        ZipException zipEx = assertThrows(ZipException.class, () -> {
            try (ZipInputStream in = new ZipInputStream(
                    new ByteArrayInputStream(header))) {
                in.getNextEntry();
            }
        });
        assertInstanceOf(IllegalArgumentException.class, zipEx.getCause());

        ZipException jarEx = assertThrows(ZipException.class, () -> {
            try (JarInputStream in = new JarInputStream(
                    new ByteArrayInputStream(header), false)) {
            }
        });
        assertInstanceOf(IllegalArgumentException.class, jarEx.getCause());
    }

    @Test
    public void validExtraField() throws Exception {
        // A LOC with a valid extra field must produce a ZipEntry.
        try (ZipInputStream in = new ZipInputStream(
                new ByteArrayInputStream(createLOCHeader(0, 100)))) {
            ZipEntry entry = in.getNextEntry();

            assertNotNull(entry);
            assertEquals("", entry.getName());
        }
    }
}
