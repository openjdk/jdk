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

import jdk.test.lib.process.ProcessTools;
import org.junit.jupiter.api.AfterAll;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.api.Test;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

import static java.nio.file.StandardOpenOption.*;
import static java.util.zip.ZipEntry.*;

/*
 * @test
 * @bug 8399275
 * @summary Checks whether an oversized ZIP64 entry (over 2**32) or
 *      a negative declared size entry is excluded on loading it as a class
 * @library /test/lib
 * @run junit InvalidZip64ClassLoadingTest
 */
public class InvalidZip64ClassLoadingTest {

    // From ZipConstants64.
    private static final long ZIP64_ENDSIG = 0x06064b50L;
    private static final long ZIP64_LOCSIG = 0x07064b50L;
    private static final int ZIP64_ENDHDR = 56;
    private static final int ZIP64_LOCHDR = 20;
    private static final int ZIP64_MAGICCOUNT = 0xffff;
    private static final long ZIP64_MAGICVAL = 0xffff_ffffL;
    private static final int EXTID_ZIP64 = 0x0001;

    // Additional constants for this archive.
    private static final short ZIP64_VERSION = 45;
    private static final int ZIP64_EXTRA_DATA_SIZE = 2 * Long.BYTES;
    private static final int ZIP64_EXTRA_SIZE =
            2 * Short.BYTES + ZIP64_EXTRA_DATA_SIZE;
    private static final long OVERSIZED_SIZE = 0x1_0000_0040L; // 2**32 + 64
    private static final Path ZIP_PATH = Path.of("InvalidZip64.zip");

    private record Entry(String className, long declaredSize, long dataSize) {
        byte[] nameBytes() {
            return (className + ".class").getBytes(StandardCharsets.UTF_8);
        }
    }

    private static final Entry[] INVALID_ENTRIES = {
        new Entry("NegativeSizeZip64", -1L, 64),
        new Entry("OversizedZip64", OVERSIZED_SIZE, OVERSIZED_SIZE),
    };

    @BeforeAll
    static void createInvalidZip() throws IOException {
        // Creates a ZIP archive containing two entries with invalid sizes:
        // one exceeds INT_MAX, and the other is negative when interpreted
        // as a signed 64-bit integer.
        Files.deleteIfExists(ZIP_PATH);
        long[] localOffsets = new long[INVALID_ENTRIES.length];

        try (FileChannel f = FileChannel.open(ZIP_PATH, CREATE_NEW, WRITE, SPARSE)) {
            for (int i = 0; i < INVALID_ENTRIES.length; i++) {
                Entry entry = INVALID_ENTRIES[i];
                byte[] name = entry.nameBytes();
                localOffsets[i] = f.position();

                ByteBuffer locHdr = ByteBuffer
                        .allocate(LOCHDR + name.length + ZIP64_EXTRA_SIZE)
                        .order(ByteOrder.LITTLE_ENDIAN);

                locHdr.putInt((int) LOCSIG);
                locHdr.putShort(ZIP64_VERSION);
                locHdr.putShort((short) 0);             // flags
                locHdr.putShort((short) STORED);
                locHdr.putShort((short) 0);             // modification time
                locHdr.putShort((short) 0);             // modification date
                locHdr.putInt(0);                       // CRC-32
                locHdr.putInt((int) ZIP64_MAGICVAL);     // compressed size
                locHdr.putInt((int) ZIP64_MAGICVAL);     // uncompressed size
                locHdr.putShort((short) name.length);
                locHdr.putShort((short) ZIP64_EXTRA_SIZE);
                locHdr.put(name);
                locHdr.putShort((short) EXTID_ZIP64);
                locHdr.putShort((short) ZIP64_EXTRA_DATA_SIZE);
                locHdr.putLong(entry.declaredSize());             // uncompressed size
                locHdr.putLong(entry.declaredSize());             // compressed size
                writeFully(f, locHdr);

                // Leave the entry data as a sparse region.
                f.position(f.position() + entry.dataSize());
            }

            long centralOffset = f.position();

            // Central directory
            for (int i = 0; i < INVALID_ENTRIES.length; i++) {
                Entry entry = INVALID_ENTRIES[i];
                byte[] name = entry.nameBytes();

                ByteBuffer cenHDR = ByteBuffer
                        .allocate(CENHDR + name.length + ZIP64_EXTRA_SIZE)
                        .order(ByteOrder.LITTLE_ENDIAN);

                cenHDR.putInt((int) CENSIG);
                cenHDR.putShort(ZIP64_VERSION);       // version made by
                cenHDR.putShort(ZIP64_VERSION);       // version needed
                cenHDR.putShort((short) 0);           // flags
                cenHDR.putShort((short) STORED);
                cenHDR.putShort((short) 0);           // modification time
                cenHDR.putShort((short) 0);           // modification date
                cenHDR.putInt(0);                     // CRC-32
                cenHDR.putInt((int) ZIP64_MAGICVAL);   // compressed size
                cenHDR.putInt((int) ZIP64_MAGICVAL);   // uncompressed size
                cenHDR.putShort((short) name.length);
                cenHDR.putShort((short) ZIP64_EXTRA_SIZE);
                cenHDR.putShort((short) 0);           // comment length
                cenHDR.putShort((short) 0);           // starting disk
                cenHDR.putShort((short) 0);           // internal attributes
                cenHDR.putInt(0);                     // external attributes
                cenHDR.putInt(Math.toIntExact(localOffsets[i])); // local header offset
                cenHDR.put(name);
                cenHDR.putShort((short) EXTID_ZIP64);
                cenHDR.putShort((short) ZIP64_EXTRA_DATA_SIZE);
                cenHDR.putLong(entry.declaredSize());           // uncompressed size
                cenHDR.putLong(entry.declaredSize());           // compressed size
                writeFully(f, cenHDR);
            }

            long centralSize = f.position() - centralOffset;
            long zip64EndOffset = f.position();

            ByteBuffer end = ByteBuffer
                    .allocate(ZIP64_ENDHDR + ZIP64_LOCHDR + ENDHDR)
                    .order(ByteOrder.LITTLE_ENDIAN);

            // ZIP64 end of central directory.
            end.putInt((int) ZIP64_ENDSIG);
            end.putLong(ZIP64_ENDHDR - Integer.BYTES - Long.BYTES);
            end.putShort(ZIP64_VERSION);           // version made by
            end.putShort(ZIP64_VERSION);           // version needed
            end.putInt(0);                         // disk number
            end.putInt(0);                         // central directory disk
            end.putLong(INVALID_ENTRIES.length);                        // entries on this disk
            end.putLong(INVALID_ENTRIES.length);                        // total entries
            end.putLong(centralSize);
            end.putLong(centralOffset);

            // ZIP64 end of central directory locator.
            end.putInt((int) ZIP64_LOCSIG);
            end.putInt(0);                         // ZIP64 end record disk
            end.putLong(zip64EndOffset);
            end.putInt(1);                         // total disks

            // End of central directory.
            end.putInt((int) ENDSIG);
            end.putShort((short) 0);               // disk number
            end.putShort((short) 0);               // central directory disk
            end.putShort((short) ZIP64_MAGICCOUNT);
            end.putShort((short) ZIP64_MAGICCOUNT);
            end.putInt((int) ZIP64_MAGICVAL);       // central directory size
            end.putInt((int) ZIP64_MAGICVAL);       // central directory offset
            end.putShort((short) 0);               // comment length
            writeFully(f, end);
        }
    }

    // FileChannel.write() does not guarantee full write
    private static void writeFully(FileChannel ch, ByteBuffer bb)
            throws IOException {
        bb.flip();
        while (bb.hasRemaining()) {
            ch.write(bb);
        }
    }

    @AfterAll
    static void deleteZip() throws IOException {
        Files.deleteIfExists(ZIP_PATH);
    }

    // Launches a child VM with the ZIP archive on the bootstrap class path
    // and verifies that both entries are rejected during class loading.
    @Test
    void testInvalidZip64ClassLoading() throws Exception {
        var p = ProcessTools.createLimitedTestJavaProcessBuilder(
                        "-Xbootclasspath/a:" + ZIP_PATH.toAbsolutePath(),
                        InvalidZip64ClassLoadingTest.class.getName());

        var output = ProcessTools.executeProcess(p);
        System.out.print(output.getStdout());
        System.err.print(output.getStderr());

        output.shouldHaveExitValue(0);
        for (Entry entry : INVALID_ENTRIES) {
            output.stdoutShouldContain("rejected: " + entry.className());
        }
    }

    // Attempts to load both invalid entries in the child VM.
    public static void main(String[] args) throws Exception {
        for (Entry entry : INVALID_ENTRIES) {
            try {
                Class.forName(entry.className(), true, null);
                throw new AssertionError("unexpectedly loaded: " + entry.className());
            } catch (ClassNotFoundException expected) {
                System.out.println("rejected: " + entry.className());
            }
        }
    }
}
