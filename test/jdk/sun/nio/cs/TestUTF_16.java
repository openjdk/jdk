/*
 * Copyright (c) 2008, 2026, Oracle and/or its affiliates. All rights reserved.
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
   @bug 4403848 6348426 6407730 8398314
   @summary Check correctness of the UTF-16 converter in all its flavors
   @run junit ${test.main.class}
 */

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import java.nio.*;
import java.nio.charset.*;
import java.util.stream.Stream;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class TestUTF_16 {

    private static void testDecode(String charset,
                                   String expected,
                                   byte[] input)
    throws Exception
    {
        String out = new String(input, charset);
        if (!out.equals(expected)) {
            failureReport (out, expected);
            throw new Exception("UTF_16 Decoding test failed " + charset);
        }
    }

    private static void testEncode(String charset,
                                   String input,
                                   byte[] expected)
    throws Exception
    {
        byte[] testBytes = input.getBytes(charset);
        for (int i = 0; i< expected.length; i++)
            if (testBytes[i] != expected[i])
                throw new Exception("UTF_16 Encoding test failed " + charset);

    }

    private static void warn(String s) {
        System.err.println("FAILED Test UTF-16" +
                            s) ;
    }

    private static void failureReport(String testStr,
                                      String expected) {

        System.err.println ("Expected Characters:");
        for (int i = 0; i < expected.length() ; i++) {
            warn("expected char[" + i + "] : " +
                  Integer.toHexString((int)expected.charAt(i)) +
                 "obtained char[" + i + "] : " +
                  Integer.toHexString((int)testStr.charAt(i)));
        }
    }

    @Test
    void testEncoderDecoder() throws Exception  {

        // Tests: Check decoding of UTF-16.
        //        Ensures correct endian polarity
        //        of the decoders and appropriate
        //        interpretation of BOM bytes where
        //        they are required.

        // Test 1: BigEndian UTF-16 Decoding

        testDecode("UTF_16BE", "\u0092\u0093",
                    new byte[] { (byte) 0x00, (byte) 0x92,
                                 (byte) 0x00, (byte) 0x93 });

        // Test 1a: BigEndian UTF-16 Decoding. BOM bytes provided.
        testDecode("UTF_16BE", "\ufeff\u0092\u0093",
                    new byte[] { (byte) 0xfe, (byte) 0xff,
                                 (byte) 0x00, (byte) 0x92,
                                 (byte) 0x00, (byte) 0x93 });

        testDecode("UTF_16LE", "\u9200\u9300",
                    new byte[] { (byte) 0x00, (byte) 0x92,
                                 (byte) 0x00, (byte) 0x93 });

        // Test 2a: LittleEndian  UTF-16 Decoding, BOM bytes provided.
        testDecode("UTF_16LE", "\ufeff\u9200\u9300",
                    new byte[] { (byte) 0xff, (byte) 0xfe,
                                 (byte) 0x00, (byte) 0x92,
                                 (byte) 0x00, (byte) 0x93 });

        // Test 3: UTF-16 (with mandatory byte order mark) Decoding

        testDecode("UTF-16", "\u9200\u9300",
                    new byte[] { (byte) 0xfe, (byte) 0xff,
                                 (byte) 0x92, (byte) 0x00,
                                 (byte) 0x93, (byte) 0x00 });


        // Test 3a: UTF-16 BOM omitted. This should decode OK.
        testDecode("UTF-16", "\u9200\u9300",
                    new byte[] { (byte) 0x92, (byte) 0x00,
                                 (byte) 0x93, (byte) 0x00 });


        // Test 4: encoding using UTF-16
        // BOM must be emitted when encoding and must be BigEndian.

        testEncode("UTF-16", "\u0123",
                    new byte[] { (byte) 0xfe, (byte) 0xff,
                                 (byte) 0x01, (byte) 0x23 });

        // Test 5:
        if (CoderResult.OVERFLOW !=
            Charset.forName("UTF_16")
            .newDecoder()
            .decode((ByteBuffer.allocate(4)
                                 .put(new byte[]
                                      {(byte)0xd8,(byte)0x00,
                                       (byte)0xdc,(byte)0x01})
                                 .flip()),
                    CharBuffer.allocate(1),
                    true)) {
            throw new Exception ("REGTEST TestUTF16 Overflow test failed");
        }

        // Test 6: decoding using UTF_16LE_BOM/UnicodeLittle
        // UnicodeLittle should accept non-BOM byte sequence

        testDecode("UnicodeLittle", "Arial",
                    new byte[] { 'A', 0, 'r', 0, 'i', 0, 'a', 0, 'l', 0});

        System.err.println ("\nPASSED UTF-16 encoder/decoder test");
    }

    private static Stream<Arguments> testMalformedSurrogates() {
        return Stream.of(
            Arguments.of(StandardCharsets.UTF_16BE,
                new byte[] { 0, 'a', (byte)0xd8, (byte)0x3d, 0, 'b'},
                "a\ufffdb", "ab", 2),
            Arguments.of(StandardCharsets.UTF_16LE,
                new byte[] { 'a', 0, (byte)0x3d, (byte)0xd8, 'b', 0},
                "a\ufffdb", "ab", 2),

            Arguments.of(StandardCharsets.UTF_16BE,
                new byte[] { 0, 'x', (byte)0xd8, (byte)0x3d, (byte)0xd8, (byte)0x3c, (byte)0xdf, (byte)0x39, 0, 'y'},
                "x\ufffd\ud83c\udf39y", "x\ud83c\udf39y", 2),
            Arguments.of(StandardCharsets.UTF_16LE,
                new byte[] { 'x', 0, (byte)0x3d, (byte)0xd8, (byte)0x3c, (byte)0xd8, (byte)0x39, (byte)0xdf, 'y', 0},
                "x\ufffd\ud83c\udf39y", "x\ud83c\udf39y", 2),

            Arguments.of(StandardCharsets.UTF_16BE,
                new byte[] { 0, 'p', (byte)0xd8, (byte)0x3d, (byte)0xd8, (byte)0x3d, 0, 'q'},
                "p\ufffd\ufffdq", "pq", 2),
            Arguments.of(StandardCharsets.UTF_16LE,
                new byte[] { 'p', 0, (byte)0x3d, (byte)0xd8, (byte)0x3d, (byte)0xd8, 'q', 0},
                "p\ufffd\ufffdq", "pq", 2)
        );
    }

    @ParameterizedTest
    @MethodSource
    void testMalformedSurrogates(Charset cs, byte[] bytes, String expectedReplace,
                                 String expectedIgnore, int expectedReport) throws CharacterCodingException {
        // REPLACE
        var decoder = cs.newDecoder().onMalformedInput(CodingErrorAction.REPLACE);
        var result = decoder.decode(ByteBuffer.wrap(bytes)).toString();
        assertEquals(expectedReplace, result);

        // IGNORE
        decoder.onMalformedInput(CodingErrorAction.IGNORE);
        result = decoder.decode(ByteBuffer.wrap(bytes)).toString();
        assertEquals(expectedIgnore, result);

        // REPORT
        decoder.onMalformedInput(CodingErrorAction.REPORT);
        MalformedInputException e = assertThrows(MalformedInputException.class,
            () -> decoder.decode(ByteBuffer.wrap(bytes)));
        assertEquals(expectedReport, e.getInputLength());
    }
}
