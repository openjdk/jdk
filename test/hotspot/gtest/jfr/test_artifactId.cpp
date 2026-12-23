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
*
*/

#include "jfr/support/jfrTraceIdExtension.hpp"
#include "unittest.hpp"

TEST(JfrArtifactId, flags_preserve_numeric_identity) {
  JfrArtifactId artifact;
  ASSERT_EQ(traceid(0), artifact.id());
  ASSERT_EQ(0, artifact.flags().tag());
  ASSERT_EQ(0, artifact.flags().meta());
  const traceid ids[] = { 1, 0xffff, 0x10000, 0x123456789abcULL, (traceid(1) << 48) - 1 };
  for (traceid id : ids) {
    artifact.initialize(id);
    JfrTraceFlag& flags = artifact.flags();
    ASSERT_EQ(0, flags.tag());
    ASSERT_EQ(JfrTraceFlag::cleared_epochs, flags.meta());
    flags.set_tag(0x5a);
    flags.set_meta(0x20);
    EXPECT_TRUE(flags.has_tag(0x10));
    EXPECT_FALSE(flags.has_meta(0x10));
    EXPECT_FALSE(flags.has_tag(0x20));
    EXPECT_TRUE(flags.has_meta(0x20));
    EXPECT_TRUE(flags.has_tag_or_meta(0x10, 0x10));
    EXPECT_TRUE(flags.has_tag_or_meta(0x20, 0x20));
    EXPECT_FALSE(flags.has_tag_or_meta(0x20, 0x10));
    flags.mask_tag(0x0f);
    flags.mask_meta(0x03);
    EXPECT_EQ(0x0a, flags.tag());
    EXPECT_EQ(0x03, flags.meta());
    EXPECT_EQ(id, artifact.id());
  }
}

TEST(JfrArtifactId, transfer_to) {
  JfrArtifactId source;
  JfrArtifactId destination;
  const traceid id = 0x123456789abcULL;
  source.initialize(id, 0x5a, 0x31);
  destination.initialize(0, 0xff, 0xff);

  source.transfer_to(destination);

  EXPECT_EQ(id, destination.id());
  EXPECT_EQ(0x5a, destination.flags().tag());
  EXPECT_EQ(0x31, destination.flags().meta());
  EXPECT_EQ(traceid(0), source.id());
  EXPECT_EQ(0, source.flags().tag());
  EXPECT_EQ(0, source.flags().meta());
}

TEST(JfrArtifactId, epoch_tagging) {
  JfrTraceFlag flags; // Method flags start with both epoch slots cleared.
  for (u1 epoch : { u1(1), u1(2) }) {
    flags.reset(0, 0);
    EXPECT_TRUE(flags.should_tag(epoch));
    flags.reset(0, JfrTraceFlag::cleared_epochs);
    EXPECT_TRUE(flags.should_tag(epoch));
    flags.set_tag(epoch);
    EXPECT_TRUE(flags.should_tag(epoch)); // A stale use bit still needs an enqueue.
    flags.mask_meta(static_cast<u1>(~epoch));
    EXPECT_FALSE(flags.should_tag(epoch));
    const u1 other = 3 ^ epoch;
    EXPECT_TRUE(flags.should_tag(other));
    flags.set_tag(other);
    flags.set_meta(epoch);
    flags.mask_tag(static_cast<u1>(~epoch));
    EXPECT_EQ(other, flags.tag());
    EXPECT_TRUE(flags.should_tag(epoch));
    EXPECT_TRUE(flags.should_tag(other));
  }
}
