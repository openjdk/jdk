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
 * @run junit ${test.main.class}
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

    /*
     * Construct a standalone local file (LOC) record, not a complete
     * ZIP archive. The fixed-size LOC header is followed by the entry
     * name and extra field. No central directory or END record is needed
     * because ZipInputStream reads entries sequentially.
     *
     * The ZIP format uses little-endian byte order. The entry uses the
     * STORED method, with zero CRC, compressed size, and uncompressed
     * size. The name consists of 'a' bytes, and the extra field is
     * filled with zeros.
     */
    private static byte[] createLOCHeader(int nameLength, int extraLength) {
        byte[] zipArray = new byte[
                ZipEntry.LOCHDR + nameLength + extraLength];
        ByteBuffer header = ByteBuffer.wrap(zipArray)
                .order(ByteOrder.LITTLE_ENDIAN);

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

    /*
     * A central directory (CEN) record must fit within 65535 bytes,
     * including its 46-byte fixed header, entry name, and extra field.
     * With a one-byte name, extra field lengths of 65490 and 65535
     * exceed this limit. ZipInputStream must report ZipException
     * rather than exposing IllegalArgumentException from setExtra0().
     */
    @ParameterizedTest
    @ValueSource(ints = {65490, 65535})
    public void testOversizedExtraFieldZipInputStream(int extraLength) {
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (ZipInputStream in = new ZipInputStream(
                    new ByteArrayInputStream(
                            createLOCHeader(1, extraLength)))) {
                in.getNextEntry();
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    /*
     * JarInputStream reads the first LOC record during construction.
     * An oversized extra field must also be rejected with ZipException
     * instead of an unchecked IllegalArgumentException.
     */
    @Test
    public void testOversizedExtraFieldJarInputStream() {
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (JarInputStream in = new JarInputStream(
                    new ByteArrayInputStream(
                            createLOCHeader(1, 65490)), false)) {
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    /*
     * A 65490-byte name without an extra field produces a CEN record
     * of 65536 bytes, exceeding the 65535-byte limit. ZipInputStream
     * must throw ZipException rather than exposing IllegalArgumentException
     * from ZipEntry construction.
     */
    @Test
    public void testOversizedNameZipInputStream() {
        byte[] header = createLOCHeader(65490, 0);

        ZipException ex = assertThrows(ZipException.class, () -> {
            try (ZipInputStream in = new ZipInputStream(
                    new ByteArrayInputStream(header))) {
                in.getNextEntry();
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    /*
     * JarInputStream processes the first LOC record during construction.
     * An oversized entry name without an extra field must also produce
     * ZipException rather than an unchecked IllegalArgumentException.
     */
    @Test
    public void testOversizedNameJarInputStream() {
        byte[] header = createLOCHeader(65490, 0);

        ZipException ex = assertThrows(ZipException.class, () -> {
            try (JarInputStream in = new JarInputStream(
                    new ByteArrayInputStream(header), false)) {
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    /*
     * Verify that a LOC record with a one-byte name and a 100-byte
     * extra field is still accepted. The corresponding CEN record
     * fits within the 65535-byte limit.
     */
    @Test
    public void testValidExtraField() throws Exception {
        try (ZipInputStream in = new ZipInputStream(
                new ByteArrayInputStream(createLOCHeader(1, 100)))) {
            ZipEntry entry = in.getNextEntry();

            assertNotNull(entry);
            assertEquals("a", entry.getName());
        }
    }
}
