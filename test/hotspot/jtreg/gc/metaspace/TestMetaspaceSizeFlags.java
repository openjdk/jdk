/*
 * Copyright (c) 2013, 2026, Oracle and/or its affiliates. All rights reserved.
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

package gc.metaspace;

import java.util.ArrayList;
import java.util.List;
import jdk.test.lib.Asserts;
import jdk.test.lib.Platform;
import jdk.test.lib.process.ProcessTools;
import jdk.test.lib.process.OutputAnalyzer;

/*
 * @test TestMetaspaceSizeFlags
 * @bug 8024650 8395825
 * @summary Test that metaspace size flags can be set correctly
 * @library /test/lib
 * @modules java.base/jdk.internal.misc
 *          java.management
 * @run driver gc.metaspace.TestMetaspaceSizeFlags
 */
public class TestMetaspaceSizeFlags {
  public static final long K = 1024L;
  public static final long M = 1024L * K;

  // HotSpot uses a number of different values to align memory size flags.
  // This is currently the largest alignment (unless huge large pages are used).
  public static final long MAX_ALIGNMENT = 32 * M;
  // The minimum MaxMetaspaceSize is specified in globals.hpp:
  public static final long MIN_MAXMETASPACE_SIZE = 128L * K;
  // On AIX we have different requirements, because we have no CDS
  public static final long MIN_MAXMETASPACE_SIZE_AIX = 5L * M;

  public static void main(String [] args) throws Exception {
    testMaxMetaspaceSizeEQMetaspaceSize(MAX_ALIGNMENT, MAX_ALIGNMENT);
    // 8024650: MaxMetaspaceSize was adjusted instead of MetaspaceSize.
    // Specifying MaxMetaspaceSize < MetaspaceSize, both on the
    // cmd line in either order is a mis-configuration.
    testMaxHalfFlagValues(MAX_ALIGNMENT);
    testMaxMetaspaceSizeGTMetaspaceSize(MAX_ALIGNMENT * 2, MAX_ALIGNMENT);
    // Test MaxMetaspaceSize=0 and verify a range failure.
    testMaxMetaspaceSizeIsOutOfRange(0);
    // Test minimum MaxMetaspaceSize value for both flags in either
    // order.
    if (Platform.isAix()) {
        testEQFlagValues(MIN_MAXMETASPACE_SIZE_AIX);
    } else {
        testEQFlagValues(MIN_MAXMETASPACE_SIZE);
        // Test MaxMetaspaceSize just below minimum and verify a range failure.
        testMaxMetaspaceSizeIsOutOfRange(MIN_MAXMETASPACE_SIZE - 1);
    }
  }

  // Test equal flag values for MetaspaceSize and MaxMetaspaceSize
  // in both flag orders.
  private static void testEQFlagValues(long value) throws Exception {
    List<String> command = new ArrayList<String>();
    command.addFirst("-XX:MetaspaceSize=" + value);
    command.addLast("-XX:MaxMetaspaceSize=" + value);
    MetaspaceFlags mf = runAndGetValue(command);
    Asserts.assertEQ(value, mf.maxMetaspaceSize);
    Asserts.assertEQ(value, mf.metaspaceSize);

    // Swap the flag order and test again:
    command = new ArrayList<String>();
    command.addFirst("-XX:MaxMetaspaceSize=" + value);
    command.addLast("-XX:MetaspaceSize=" + value);
    mf = runAndGetValue(command);
    Asserts.assertEQ(value, mf.maxMetaspaceSize);
    Asserts.assertEQ(value, mf.metaspaceSize);
  }

  private static void testMaxMetaspaceSizeEQMetaspaceSize(long maxMetaspaceSize, long metaspaceSize) throws Exception {
    MetaspaceFlags mf = runAndGetValue(maxMetaspaceSize, metaspaceSize);
    Asserts.assertEQ(maxMetaspaceSize, metaspaceSize);
    Asserts.assertEQ(mf.maxMetaspaceSize, maxMetaspaceSize);
    Asserts.assertEQ(mf.metaspaceSize, metaspaceSize);
  }

  // Test MaxMetaspaceSize Half of MetaspaceSize in both flag orders.
  private static void testMaxHalfFlagValues(long value) throws Exception {
    List<String> command = new ArrayList<String>();
    command.addFirst("-XX:MetaspaceSize=" + value * 2);
    command.addLast("-XX:MaxMetaspaceSize=" + value);
    // With MetaspaceSize specified first, we'll fail when we try to
    // specify MaxMetaspaceSize with half the value.
    runAndFailWithBadOption(command);

    // Swap the flag order and test again:
    command = new ArrayList<String>();
    command.addFirst("-XX:MaxMetaspaceSize=" + value);
    command.addLast("-XX:MetaspaceSize=" + value * 2);
    // With MaxMetaspaceSize specified first, we'll fail when we try to
    // specify MetaspaceSize with 2X the value.
    runAndFailWithBadOption(command);
  }

  private static void testMaxMetaspaceSizeGTMetaspaceSize(long maxMetaspaceSize, long metaspaceSize) throws Exception {
    MetaspaceFlags mf = runAndGetValue(maxMetaspaceSize, metaspaceSize);
    Asserts.assertGT(maxMetaspaceSize, metaspaceSize);
    Asserts.assertGT(mf.maxMetaspaceSize, mf.metaspaceSize);
    Asserts.assertEQ(mf.maxMetaspaceSize, maxMetaspaceSize);
    Asserts.assertEQ(mf.metaspaceSize, metaspaceSize);
  }

  private static void testMaxMetaspaceSizeIsOutOfRange(long value) throws Exception {
    List<String> command = new ArrayList<String>();
    command.addFirst("-XX:MaxMetaspaceSize=" + value);
    runAndFailWithRangeFailure(command, value);
  }

  private static void runAndFailWithBadOption(List<String> command) throws Exception {
    OutputAnalyzer output = run(command);
    // AfterErgo constraint functions produce output for each constraint
    // function that fails and not just the first function.
    output.shouldContain("MetaspaceSize (67108864) must be less than or equal to MaxMetaspaceSize (33554432)");
    output.shouldContain("MaxMetaspaceSize (33554432) must be greater than or equal to MetaspaceSize (67108864)");
    output.shouldContain("Error: Could not create the Java Virtual Machine.");
    output.shouldNotHaveExitValue(0);
  }

  private static void runAndFailWithRangeFailure(List<String> command, long value) throws Exception {
    OutputAnalyzer output = run(command);
    output.shouldContain("size_t MaxMetaspaceSize=" + value + " is outside the allowed range");
    output.shouldContain("Error: Could not create the Java Virtual Machine.");
    output.shouldNotHaveExitValue(0);
  }

  private static MetaspaceFlags runAndGetValue(List<String> command) throws Exception {
    OutputAnalyzer output = run(command);
    output.shouldNotMatch("java.lang.OutOfMemoryError: Metaspace\n.*");
    output.shouldNotMatch("Error occurred during initialization of VM\n.*");
    output.shouldNotMatch("Error: Could not create the Java Virtual Machine.\n.*");
    output.shouldHaveExitValue(0);

    String stringMaxMetaspaceSize = output.firstMatch(".* MaxMetaspaceSize .* = (\\d+).*", 1);
    String stringMetaspaceSize = output.firstMatch(".* MetaspaceSize .* = (\\d+).*", 1);

    return new MetaspaceFlags(Long.parseLong(stringMaxMetaspaceSize),
                              Long.parseLong(stringMetaspaceSize));
  }

  private static MetaspaceFlags runAndGetValue(long maxMetaspaceSize, long metaspaceSize) throws Exception {
    OutputAnalyzer output = run(maxMetaspaceSize, metaspaceSize);
    output.shouldNotMatch("Error occurred during initialization of VM\n.*");

    String stringMaxMetaspaceSize = output.firstMatch(".* MaxMetaspaceSize .* = (\\d+).*", 1);
    String stringMetaspaceSize = output.firstMatch(".* MetaspaceSize .* = (\\d+).*", 1);

    return new MetaspaceFlags(Long.parseLong(stringMaxMetaspaceSize),
                              Long.parseLong(stringMetaspaceSize));
  }

  private static OutputAnalyzer run(List<String> command) throws Exception {
    // 'command' already contains the flag value(s) that are specific to
    // the test case so now we add the common flags and run the test:
    command.addLast("-XX:-UseLargePages");  // Prevent us from using huge large pages so that the MAX_ALIGNMENT value defined above will work.
    command.addLast("-XX:+PrintFlagsFinal");
    command.addLast("-version");
    return ProcessTools.executeLimitedTestJava(command);
  }

  private static OutputAnalyzer run(long maxMetaspaceSize, long metaspaceSize) throws Exception {
    return ProcessTools.executeLimitedTestJava(
        "-XX:MaxMetaspaceSize=" + maxMetaspaceSize,
        "-XX:MetaspaceSize=" + metaspaceSize,
        "-XX:-UseLargePages", // Prevent us from using 2GB large pages on solaris + sparc.
        "-XX:+PrintFlagsFinal",
        "-version");
  }

  private static class MetaspaceFlags {
    public long maxMetaspaceSize;
    public long metaspaceSize;
    public MetaspaceFlags(long maxMetaspaceSize, long metaspaceSize) {
      this.maxMetaspaceSize = maxMetaspaceSize;
      this.metaspaceSize = metaspaceSize;
    }
  }
}
