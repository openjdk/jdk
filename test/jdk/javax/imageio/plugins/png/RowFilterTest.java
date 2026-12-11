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

/*
 * @test
 * @bug     8399211
 * @summary Test verifies RowFilter uses adaptive filtering to pick filters.
 *
 * @run     main RowFilterTest none
 * @run     main RowFilterTest sub
 * @run     main RowFilterTest up
 * @run     main RowFilterTest average
 * @run     main RowFilterTest paeth
 *
 * @modules java.desktop/com.sun.imageio.plugins.png
 */

import com.sun.imageio.plugins.png.RowFilter;
import java.util.Arrays;

public class RowFilterTest {

    private static final int PNG_COLOR_GRAY = 0;
    private static final int PNG_COLOR_RGB = 2;
    private static final int PNG_COLOR_PALETTE = 3;
    private static final int PNG_COLOR_GRAY_ALPHA = 4;
    private static final int PNG_COLOR_RGB_ALPHA = 6;

    private static final int[] TYPES = new int[] {
            PNG_COLOR_GRAY,
            PNG_COLOR_RGB,
            PNG_COLOR_PALETTE,
            PNG_COLOR_GRAY_ALPHA,
            PNG_COLOR_RGB_ALPHA
    };

    public static void main(String[] args) {
        System.out.println("args = " + Arrays.asList(args));
        if ("none".equalsIgnoreCase(args[0])) {
            testFilter(
                new byte[] {0, 88, 82, 93, 17, 30, 59, 45, 78},
                new byte[] {0, 32, 1, 2, 95, 0, 86, 3, 1},
                0,
                new byte[] {0, 32, 1, 2, 95, 0, 86, 3, 1}
            );
        } else if ("sub".equalsIgnoreCase(args[0])) {
            testFilter(
                new byte[] {0, 84, 90, 42, 94, 47, 61, 4, 15},
                new byte[] {0, 5, 8, 10, 7, 2, 78, 82, 83},
                1,
                new byte[] {0, 5, 3, 2, -3, -5, 76, 4, 1}
            );
        } else if ("up".equalsIgnoreCase(args[0])) {
            testFilter(
                new byte[] {0, 86, 19, 38, 36, 54, 61, 67, 84},
                new byte[] {0, 93, 7, 92, 25, 72, 6, 97, 31},
                2,
                new byte[] {0, 7, -12, 54, -11, 18, -55, 30, -53}
            );
        } else if ("average".equalsIgnoreCase(args[0])) {
            testFilter(
                new byte[] {0, 98, 81, 9, 85, 33, 79, 16, 2},
                new byte[] {0, 51, 73, 40, 55, 37, 91, 73, 44},
                3,
                new byte[] {0, 2, 7, -1, -7, -7, 33, 20, 7}
            );
        } else if ("paeth".equalsIgnoreCase(args[0])) {
            testFilter(
                new byte[] {0, 8, 8, 2, 2, 69, 27, 84, 19},
                new byte[] {0, 88, 80, 81, 93, 89, 8, 99, 32},
                4,
                new byte[] {0, 80, -8, 1, 12, -4, -19, 15, 13}
            );
        } else {
            throw new IllegalArgumentException("Unsupported: " +
                    Arrays.asList(args));
        }
    }

    private static void testFilter(byte[] prevRow, byte[] currRow,
                                   int filterChoice, byte[] expectedResult) {
        RowFilter filter = new RowFilter();

        for (int type : TYPES) {
            System.out.println("type = " + type);
            byte[][] scratchRows = new byte[5][prevRow.length];
            int filterIndex = filter.filterRow(type,
                    currRow, prevRow, scratchRows, 8, 1);
            if (type == PNG_COLOR_PALETTE) {
                // for PNG_COLOR_PALETTE: we always expect no filter
                if (filterIndex != 0) {
                    throw new RuntimeException("expected = 0, actual = " +
                            filterIndex);
                }
                testEquals(currRow, scratchRows[0]);
            } else {
                // otherwise we check against the adaptive filtering result
                if (filterIndex != filterChoice) {
                    throw new RuntimeException("expected = " + filterChoice +
                            ", actual = " + filterIndex);
                }
                testEquals(expectedResult, scratchRows[filterIndex]);
            }
        }
    }

    private static void testEquals(byte[] expectedResult, byte[] actualResult) {
        String expectedStr = Arrays.toString(expectedResult);
        String resultsStr = Arrays.toString(actualResult);
        if (!expectedStr.equals(resultsStr)) {
            throw new RuntimeException("expected = " + expectedStr +
                    ", actual = " + resultsStr);
        }
    }
}