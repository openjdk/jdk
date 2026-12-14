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
import jdk.test.lib.Asserts;
import sun.security.util.HexDumpEncoder;

/*
 * @test
 * @bug 8399214
 * @summary HEX dump should show all chars from ' ' to '~'
 * @modules java.base/sun.security.util
 * @library /test/lib
 */
public class AllHexChars {
    public static void main(String[] args) throws Exception {
        byte[] bb = new byte[128];
        for (int i = 0; i < bb.length; i++) {
            bb[i] = (byte) i;
        }
        Asserts.assertEquals("""
                0000: 00 01 02 03 04 05 06 07   08 09 0A 0B 0C 0D 0E 0F  ................
                0010: 10 11 12 13 14 15 16 17   18 19 1A 1B 1C 1D 1E 1F  ................
                0020: 20 21 22 23 24 25 26 27   28 29 2A 2B 2C 2D 2E 2F   !"#$%&'()*+,-./
                0030: 30 31 32 33 34 35 36 37   38 39 3A 3B 3C 3D 3E 3F  0123456789:;<=>?
                0040: 40 41 42 43 44 45 46 47   48 49 4A 4B 4C 4D 4E 4F  @ABCDEFGHIJKLMNO
                0050: 50 51 52 53 54 55 56 57   58 59 5A 5B 5C 5D 5E 5F  PQRSTUVWXYZ[\\]^_
                0060: 60 61 62 63 64 65 66 67   68 69 6A 6B 6C 6D 6E 6F  `abcdefghijklmno
                0070: 70 71 72 73 74 75 76 77   78 79 7A 7B 7C 7D 7E 7F  pqrstuvwxyz{|}~.
                """,
                new HexDumpEncoder().encodeBuffer(bb).replace("\r\n", "\n"));
    }
}
