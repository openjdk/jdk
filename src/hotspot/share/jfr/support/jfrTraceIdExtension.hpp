/*
* Copyright (c) 2012, 2025, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_JFR_SUPPORT_JFRTRACEIDEXTENSION_HPP
#define SHARE_JFR_SUPPORT_JFRTRACEIDEXTENSION_HPP

#include "jfr/recorder/checkpoint/types/traceid/jfrTraceId.hpp"
#include "runtime/atomic.hpp"
#include "utilities/macros.hpp"

// Tagging threads and the recorder access these bytes independently.
// The two cleared bits start set on an assigned artifact or a new Method.
class alignas(2) JfrTraceFlag {
  Atomic<u1> _tag;
  Atomic<u1> _meta;

  static void set_bits(Atomic<u1>& byte, u1 bits) {
    byte.store_relaxed(byte.load_relaxed() | bits);
  }

  static void keep_bits(Atomic<u1>& byte, u1 mask) {
    u1 current = byte.load_relaxed();
    while ((current & mask) != current) {
      const u1 observed = byte.compare_exchange(current, current & mask);
      if (observed == current) {
        break;
      }
      current = observed;
    }
  }

 public:
  static constexpr u1 cleared_epochs = 3;

  explicit constexpr JfrTraceFlag(u1 meta = cleared_epochs) : _tag(0), _meta(meta) {}

  u1 tag() const { return _tag.load_relaxed(); }
  u1 meta() const { return _meta.load_relaxed(); }

  bool has_tag(u1 mask) const { return (tag() & mask) != 0; }
  bool has_meta(u1 mask) const { return (meta() & mask) != 0; }

  bool has_tag_or_meta(u1 tag_mask, u1 meta_mask) const {
    return has_tag(tag_mask) || has_meta(meta_mask);
  }

  bool should_tag(u1 epoch_bit) const {
    // Read the use bit first. Only an already used slot needs its cleared bit checked.
    return !has_tag(epoch_bit) || has_meta(epoch_bit);
  }

  void set_tag(u1 bits) { set_bits(_tag, bits); }
  // Writers of the meta byte hold ClassLoaderDataGraph_lock or have exclusive
  // access at a safepoint. The load and store in set_bits() rely on this.
  void set_meta(u1 bits) { set_bits(_meta, bits); }
  void mask_tag(u1 mask) { keep_bits(_tag, mask); }
  void mask_meta(u1 mask) { keep_bits(_meta, mask); }

  // Initialization, CDS and class transformation have exclusive access.
  void reset(u1 tag, u1 meta) {
    _tag.store_relaxed(tag);
    _meta.store_relaxed(meta);
  }

  static constexpr bool has_expected_layout() {
    return offsetof(JfrTraceFlag, _tag) == 0 && offsetof(JfrTraceFlag, _meta) == 1;
  }
};

static_assert(sizeof(JfrTraceFlag) == 2 && alignof(JfrTraceFlag) == 2);
static_assert(JfrTraceFlag::has_expected_layout());

class alignas(8) JfrArtifactId {
  friend class VMStructs;
  JfrTraceFlag _flags{0};
  u2 _id_low = 0;
  u4 _id_high = 0;

 public:
  JfrTraceFlag& flags() { return _flags; }
  traceid id() const { return (traceid(_id_high) << 16) | _id_low; }

  void initialize(traceid id, u1 tag = 0, u1 meta = JfrTraceFlag::cleared_epochs) {
    assert((id >> 48) == 0, "artifact ID does not fit");
    _id_low = static_cast<u2>(id);
    _id_high = static_cast<u4>(id >> 16);
    _flags.reset(tag, meta);
  }

  // Class transformation has exclusive access to both artifacts.
  void transfer_to(JfrArtifactId& destination) {
    assert(this != &destination, "distinct artifacts required");
    assert(destination.id() == 0, "destination already has a trace ID");
    destination._id_low = _id_low;
    destination._id_high = _id_high;
    destination._flags.reset(_flags.tag(), _flags.meta());
    _id_low = 0;
    _id_high = 0;
    _flags.reset(0, 0);
  }

  static constexpr bool has_expected_layout() {
    return offsetof(JfrArtifactId, _flags) == 0 && offsetof(JfrArtifactId, _id_low) == 2 &&
           offsetof(JfrArtifactId, _id_high) == 4;
  }
};

static_assert(sizeof(JfrArtifactId) == 8 && alignof(JfrArtifactId) == 8);
static_assert(JfrArtifactId::has_expected_layout());

#define DEFINE_TRACE_ID_FIELD mutable JfrArtifactId _trace_id

#define DEFINE_TRACE_ID_METHODS                                                   \
  traceid trace_id() const { return _trace_id.id(); }                              \
  JfrTraceFlag& jfr_trace_flags() const { return _trace_id.flags(); }              \
  void init_trace_id(traceid id, u1 tag = 0, u1 meta = JfrTraceFlag::cleared_epochs) const { \
    _trace_id.initialize(id, tag, meta);                                           \
  }

#define DEFINE_TRACE_FLAG mutable JfrTraceFlag _trace_flags
#define DEFINE_TRACE_FLAG_ACCESSOR \
  JfrTraceFlag& jfr_trace_flags() const { return _trace_flags; }

#define INIT_ID(data) JfrTraceId::assign(data)
#define ASSIGN_PRIMITIVE_CLASS_ID(data) JfrTraceId::assign_primitive_klass_id()
#define REMOVE_ID(k) JfrTraceId::remove(k);
#define REMOVE_METHOD_ID(method) JfrTraceId::remove(method);

#endif // SHARE_JFR_SUPPORT_JFRTRACEIDEXTENSION_HPP
