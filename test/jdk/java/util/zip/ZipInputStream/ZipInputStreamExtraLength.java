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
 * @summary Reject oversized LOC extra fields with ZipException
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

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class ZipInputStreamExtraLength {

    private static final int LOC_HEADER_SIZE = 30;

    private static byte[] localHeader(int nameLength, int extraLength) {
        byte[] zipArray = new byte[LOC_HEADER_SIZE + nameLength + extraLength];
        ByteBuffer header = ByteBuffer.wrap(zipArray)
                .order(ByteOrder.LITTLE_ENDIAN);

        header.putInt(0, 0x04034b50);
        header.putShort(4, (short) 20);
        header.putShort(8, (short) ZipEntry.STORED);
        header.putShort(26, (short) nameLength);
        header.putShort(28, (short) extraLength);

        Arrays.fill(zipArray, LOC_HEADER_SIZE,
                LOC_HEADER_SIZE + nameLength, (byte) 'a');

        return zipArray;
    }

    private static void expectZipException(int extraLength) {
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (ZipInputStream in = new ZipInputStream(
                    new ByteArrayInputStream(localHeader(0, extraLength)))) {
                in.getNextEntry();
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    @Test
    public void oversizedExtraFieldZipInputStream() {
        expectZipException(65490);
        expectZipException(65535);
    }

    @Test
    public void oversizedExtraFieldJarInputStream() {
        ZipException ex = assertThrows(ZipException.class, () -> {
            try (JarInputStream in = new JarInputStream(
                    new ByteArrayInputStream(localHeader(0, 65490)), false)) {
            }
        });

        assertInstanceOf(IllegalArgumentException.class, ex.getCause());
    }

    @Test
    public void oversizedNameWithoutExtraField() {
        // 46-byte CEN header + 65490-byte name exceeds 65535 bytes.
        byte[] header = localHeader(65490, 0);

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
        try (ZipInputStream in = new ZipInputStream(
                new ByteArrayInputStream(localHeader(0, 100)))) {
            ZipEntry entry = in.getNextEntry();

            assertNotNull(entry);
            assertEquals("", entry.getName());
        }
    }
}
