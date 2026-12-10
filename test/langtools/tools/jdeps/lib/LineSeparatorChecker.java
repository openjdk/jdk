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

import java.util.Arrays;
import java.util.Set;
import java.util.regex.Pattern;
import java.util.stream.Collectors;

/**
 * A utility class to check line separators.
 */
public class LineSeparatorChecker {

    private static final Set<Pattern> BAD_SEPARATORS;

    static {
        Set<String> stings = switch (System.lineSeparator()) {
            case "\n" -> Set.of("\r", "\r\n");
            // use lookahead and lookbehind to match freestanding \r or \n
            case "\r\n" -> Set.of("(?<!\r)\n", "\r(?!\n)");
            default -> throw new AssertionError("Unexpected platform line separator: "
                    + codePoints(System.lineSeparator()));
        };
        BAD_SEPARATORS = stings.stream().map(Pattern::compile)
                .collect(Collectors.toSet());
    }

    // line separators are expected to be non-printable characters,
    // so printing code points is more helpful
    private static String codePoints(String s) {
        return s.codePoints()
                .mapToObj(String::valueOf)
                .collect(Collectors.joining(","));
    }

    public static void check(String s, String... context) {
        for (var sep : BAD_SEPARATORS) {
            var m = sep.matcher(s);
            if (m.find()) {
                var msg = String.format("Bad line separator at index %d: %s",
                        m.start(), codePoints(m.group()));
                if (context != null && context.length != 0) {
                    msg += ". Context: " + Arrays.toString(context);
                }
                throw new AssertionError(msg);
            }
        }
    }
}
