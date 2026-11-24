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
 */

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.util.jar.JarInputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;

public class ZipInputStreamExtraLength {

    static void write16(ByteArrayOutputStream out, int value) {
        out.write(value);
        out.write(value >>> 8);
    }

    static void write32(ByteArrayOutputStream out, long value) {
        for (int i = 0; i < 4; i++) {
            out.write((int) (value >>> (i * 8)));
        }
    }

    static byte[] localHeader(int extraLength) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        write32(out, 0x04034b50L);
        write16(out, 20);
        write16(out, 0);
        write16(out, ZipEntry.STORED);
        write32(out, 0);
        write32(out, 0);
        write32(out, 0);
        write32(out, 0);
        write16(out, 0);
        write16(out, extraLength);
        out.writeBytes(new byte[extraLength]);
        return out.toByteArray();
    }

    static void expectZipException(int extraLength, boolean jar) throws Exception {
        byte[] header = localHeader(extraLength);
        try {
            if (jar) {
                new JarInputStream(new ByteArrayInputStream(header), false).close();
            } else {
                try (ZipInputStream in = new ZipInputStream(
                        new ByteArrayInputStream(header))) {
                    in.getNextEntry();
                }
            }
            throw new RuntimeException("Oversized extra field was accepted");
        } catch (ZipException expected) {
            if (!(expected.getCause() instanceof IllegalArgumentException)) {
                throw new RuntimeException("Missing original failure cause", expected);
            }
        }
    }

    public static void main(String[] args) throws Exception {
        expectZipException(65490, false);
        expectZipException(65535, false);
        expectZipException(65490, true);

        try (ZipInputStream in = new ZipInputStream(
                new ByteArrayInputStream(localHeader(100)))) {
            ZipEntry entry = in.getNextEntry();
            if (entry == null || !entry.getName().isEmpty()) {
                throw new RuntimeException("Valid local header was rejected");
            }
        }
    }
}
