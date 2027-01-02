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

#include "jfr/recorder/checkpoint/types/jfrTypeSetUtils.hpp"
#include "unittest.hpp"

namespace {
  class TestArtifact {
    DEFINE_TRACE_ID_FIELD;
   public:
    DEFINE_TRACE_ID_METHODS
  };
}

// Both epochs can have a serialized bit after the last use tag is cleared.
// Each closing walk must still retire its own bit.
TEST_VM(JfrTraceIdSerialization, artifact_epoch_cleanup) {
  TestArtifact artifact;
  const traceid id = 7;
  artifact.set_trace_id((id << TRACE_ID_SHIFT) | EPOCH_CLEARED_BITS);

  SET_SERIALIZED(&artifact, false /* previous */);
  EXPECT_FALSE(IS_SERIALIZED_PREVIOUS_EPOCH(&artifact));
  SET_SERIALIZED(&artifact, true /* previous */);
  EXPECT_FALSE(USED_PREVIOUS_EPOCH(&artifact));
  EXPECT_TRUE(IS_SERIALIZED_PREVIOUS_EPOCH(&artifact));

  ClearArtifact<const TestArtifact*> clear;
  clear(&artifact);
  EXPECT_FALSE(IS_SERIALIZED_PREVIOUS_EPOCH(&artifact));
  EXPECT_TRUE(IS_SERIALIZED_THIS_EPOCH(&artifact));
  EXPECT_EQ(id, TRACE_ID(&artifact));
}

TEST_VM(JfrTraceIdSerialization, method_epoch_cleanup) {
  Method method;
  MethodFlagPredicate<false> closing(true /* previous_epoch */, false /* class_unload */);

  SET_METHOD_SERIALIZED(&method, false /* previous */);
  EXPECT_FALSE(closing(&method));
  SET_METHOD_SERIALIZED(&method, true /* previous */);
  EXPECT_FALSE(METHOD_FLAG_USED_PREVIOUS_EPOCH(&method));
  EXPECT_TRUE(closing(&method));

  ClearArtifact<const Method*> clear;
  clear(&method);
  EXPECT_FALSE(closing(&method));
  EXPECT_TRUE(METHOD_IS_SERIALIZED_THIS_EPOCH(&method));
}
