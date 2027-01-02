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

/* @test
 * @bug 8398183
 * @summary Verify that ZipFS throws a ZipException when the
 * CEN header size + name length + comment length + extra length exceeds
 * 65,535 bytes when writing out the CEN header
 * @library /test/lib
 * @run junit ZipFSMaxCenHdrTest
 */
import java.io.IOException;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.BasicFileAttributeView;
import java.nio.file.attribute.FileTime;
import java.util.Map;
import java.util.stream.Stream;
import java.util.zip.ZipException;
import java.util.zip.ZipFile;

import jdk.test.lib.Platform;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class ZipFSMaxCenHdrTest {
    // CEN header size + name length + comment length + extra length
    // should not exceed 65,535 bytes per the PKWare APP.NOTE
    // 4.4.10, 4.4.11, & 4.4.12.
    private static final int MAX_COMBINED_CEN_HEADER_SIZE = 0xFFFF;
    // ZipFS writes NTFS timestamps on Windows and extended timestamps otherwise.
    private static final int EXTENDED_TIMESTAMP_EXTRABLOCK_SIZE =
            Platform.isWindows() ? 36 : 9;
    // Entry time specified as lastModifiedTime, lastAccessTime, createTime when adding
    // the Zip entry via ZipFS
    private static final FileTime ENTRY_TIME = FileTime.fromMillis(0);

    /**
     * Method used to provide arguments for testing the combined CEN size limit.
     * A ZipException is expected from ZipFileSystem::close() when the CEN Header,
     * name length, comment length, and extra data length exceeds 65,535 bytes
     * <p>
     * Each argument pair contains the final combined CEN size and a boolean
     * indicating whether to set the lastModifiedTime, lastAccessTime, createTime.
     *
     * @return stream of test arguments
     */
    private static Stream<Arguments> CEN_header_test_params() {
        // Validate that an ZipException is not thrown when setting the Extended timestamp,
        // specifying an entry name, and  the combined CEN header length does not exceed 65,535 bytes
        int shortNameCenSize = ZipFile.CENHDR + 5 + EXTENDED_TIMESTAMP_EXTRABLOCK_SIZE;
        return Stream.of(Arguments.of(shortNameCenSize, true),
                Arguments.of(65_534, false),
                Arguments.of(65_534, true),
                Arguments.of(65_535, false),
                Arguments.of(65_535, true),
                Arguments.of(65_536, false),
                Arguments.of(65_536, true)
        );
    }

    /**
     * Validate an ZipException is thrown when the combined CEN Header, name
     * length, comment length, and extra data length exceeds 65,535 bytes when
     * the ZipFileSystem::close is called which writes out the CEN headers.
     * @param  cenSize size of the combined CEN header to test
     * @param  setTimes true if the Zip entry has its lastModifiedTime, lastAccessTime, createTime
     *                  set; false otherwise
     */
    @ParameterizedTest
    @MethodSource("CEN_header_test_params")
    void nameExtraSizeTest(int cenSize, boolean setTimes) throws IOException {
        Path zipFile = Path.of("maxCENHdrTest-" + cenSize + "-" + setTimes + ".zip");
        Files.deleteIfExists(zipFile);
        // Determine the size of the Zip entry to be added to the Zip file
        int nameLength = cenSize - ZipFile.CENHDR - EXTENDED_TIMESTAMP_EXTRABLOCK_SIZE;
        String name = "a".repeat(nameLength);

        try (var fs = FileSystems.newFileSystem(
                zipFile, Map.of("create", "true"))) {
            Path path = Files.write(fs.getPath(name), new byte[0]);
            if (setTimes) {
                BasicFileAttributeView fileAttributes =
                        Files.getFileAttributeView(path, BasicFileAttributeView.class);
                assertNotNull(fileAttributes);
                fileAttributes.setTimes(ENTRY_TIME, ENTRY_TIME, ENTRY_TIME);
            }

            if (cenSize > MAX_COMBINED_CEN_HEADER_SIZE) {
                // Expect a ZipException as we exceeded the max CEN header size
                ZipException exception = assertThrows(ZipException.class, fs::close);
                assertEquals("invalid CEN header (bad header size)",
                        exception.getMessage());
            } else {
                // As the CEN size does not exceed 65,535 bytes, we should not receive an
                // ZipException when writing out the CEN.
                assertDoesNotThrow(fs::close);
                // Additionally verify that the Zip file can be opened via ZipFile
                assertDoesNotThrow(() -> {
                    try (ZipFile _ = new ZipFile(zipFile.toFile())) {
                    }
                });
            }
        }
    }
}
