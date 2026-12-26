/*
 * Copyright (c) 2013, 2019, Red Hat, Inc. All rights reserved.
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHHEAPREGION_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHHEAPREGION_HPP

#include "gc/shared/gc_globals.hpp"
#include "gc/shared/spaceDecorator.hpp"
#include "gc/shared/tlab_globals.hpp"
#include "gc/shenandoah/shenandoahAffiliation.hpp"
#include "gc/shenandoah/shenandoahAllocRequest.hpp"
#include "gc/shenandoah/shenandoahAsserts.hpp"
#include "gc/shenandoah/shenandoahHeap.hpp"
#include "gc/shenandoah/shenandoahPadding.hpp"
#include "runtime/atomic.hpp"
#include "utilities/sizes.hpp"

class VMStructs;
class ShenandoahHeapRegionStateConstant;

class ShenandoahHeapRegion {
  friend class VMStructs;
  friend class ShenandoahHeapRegionStateConstant;
private:

  /*
    Region state is described by a state machine. Transitions are guarded by
    heap lock, which allows changing the state of several regions atomically.
    Region states can be logically aggregated in groups.

      "Empty":
      .................................................................
      .                                                               .
      .                                                               .
      .         Uncommitted  <-------  Committed <------------------------\
      .              |                     |                          .   |
      .              \---------v-----------/                          .   |
      .                        |                                      .   |
      .........................|.......................................   |
                               |                                          |
      "Active":                |                                          |
      .........................|.......................................   |
      .                        |                                      .   |
      .      /-----------------^-------------------\                  .   |
      .      |                                     |                  .   |
      .      v                                     v    "Humongous":  .   |
      .   Regular ---\-----\     ..................O................  .   |
      .     |  ^     |     |     .                 |               .  .   |
      .     |  |     |     |     .                 *---------\     .  .   |
      .     v  |     |     |     .                 v         v     .  .   |
      .    Pinned  Cset    |     .  HStart <--> H/Start   H/Cont   .  .   |
      .       ^    / |     |     .  Pinned         v         |     .  .   |
      .       |   /  |     |     .                 *<--------/     .  .   |
      .       |  v   |     |     .                 |               .  .   |
      .  CsetPinned  |     |     ..................O................  .   |
      .              |     |                       |                  .   |
      .              \-----\---v-------------------/                  .   |
      .                        |                                      .   |
      .........................|.......................................   |
                               |                                          |
      "Trash":                 |                                          |
      .........................|.......................................   |
      .                        |                                      .   |
      .                        v                                      .   |
      .                      Trash ---------------------------------------/
      .                                                               .
      .                                                               .
      .................................................................

    Transition from "Empty" to "Active" is first allocation. It can go from {Uncommitted, Committed}
    to {Regular, "Humongous"}. The allocation may happen in Regular regions too, but not in Humongous.

    Transition from "Active" to "Trash" is reclamation. It can go from CSet during the normal cycle,
    and from {Regular, "Humongous"} for immediate reclamation. The existence of Trash state allows
    quick reclamation without actual cleaning up.

    Transition from "Trash" to "Empty" is recycling. It cleans up the regions and corresponding metadata.
    Can be done asynchronously and in bulk.

    Note how internal transitions disallow logic bugs:
      a) No region can go Empty, unless properly reclaimed/recycled;
      b) No region can go Uncommitted, unless reclaimed/recycled first;
      c) Only Regular regions can go to CSet;
      d) Pinned cannot go Trash, thus it could never be reclaimed until unpinned;
      e) Pinned cannot go CSet, thus it never moves;
      f) Humongous cannot be used for regular allocations;
      g) Humongous cannot go CSet, thus it never moves;
      h) Humongous start can go pinned, and thus can be protected from moves (humongous continuations should
         follow associated humongous starts, not pinnable/movable by themselves);
      i) Empty cannot go Trash, avoiding useless work;
      j) ...
   */

  enum RegionState {
    _empty_uncommitted,       // region is empty and has memory uncommitted
    _empty_committed,         // region is empty and has memory committed
    _regular,                 // region is for regular allocations
    _humongous_start,         // region is the humongous start
    _humongous_cont,          // region is the humongous continuation
    _pinned_humongous_start,  // region is both humongous start and pinned
    _cset,                    // region is in collection set
    _pinned,                  // region is pinned
    _pinned_cset,             // region is pinned and in cset (evac failure path)
    _trash,                   // region contains only trash
    _REGION_STATES_NUM        // last
  };

public:
  static const char* region_state_to_string(RegionState s) {
    switch (s) {
      case _empty_uncommitted:       return "Empty Uncommitted";
      case _empty_committed:         return "Empty Committed";
      case _regular:                 return "Regular";
      case _humongous_start:         return "Humongous Start";
      case _humongous_cont:          return "Humongous Continuation";
      case _pinned_humongous_start:  return "Humongous Start, Pinned";
      case _cset:                    return "Collection Set";
      case _pinned:                  return "Pinned";
      case _pinned_cset:             return "Collection Set, Pinned";
      case _trash:                   return "Trash";
      default:
        ShouldNotReachHere();
        return "";
    }
  }

private:
  // This method protects from accidental changes in enum order:
  int region_state_to_ordinal(RegionState s) const {
    switch (s) {
      case _empty_uncommitted:      return 0;
      case _empty_committed:        return 1;
      case _regular:                return 2;
      case _humongous_start:        return 3;
      case _humongous_cont:         return 4;
      case _cset:                   return 5;
      case _pinned:                 return 6;
      case _trash:                  return 7;
      case _pinned_cset:            return 8;
      case _pinned_humongous_start: return 9;
      default:
        ShouldNotReachHere();
        return -1;
    }
  }

  void report_illegal_transition(const char* method);
  void recycle_internal();

public:
  static int region_states_num() {
    return _REGION_STATES_NUM;
  }
  static const uint32_t UndefinedRegionIndex = UINT32_MAX;

  // Allowed transitions from the outside code:
  void make_regular_allocation(ShenandoahAffiliation affiliation);
  void make_regular_for_partial_recycling();
  void make_affiliated_maybe();
  void make_regular_bypass();
  void make_humongous_start();
  void make_humongous_cont(uint32_t start);
  void make_humongous_start_bypass(ShenandoahAffiliation affiliation);
  void make_humongous_cont_bypass(ShenandoahAffiliation affiliation, uint32_t start);
  void make_pinned();
  void make_unpinned();
  void make_cset();
  void make_trash();
  void make_trash_immediate();
  void make_empty();
  void make_uncommitted();
  void make_committed_bypass();

  // Primitive state predicates
  bool is_empty_uncommitted()      const { return state() == _empty_uncommitted; }
  bool is_empty_committed()        const { return state() == _empty_committed; }
  bool is_regular()                const { return state() == _regular; }
  bool is_humongous_continuation() const { return state() == _humongous_cont; }
  bool is_regular_pinned()         const { return state() == _pinned; }
  bool is_trash()                  const { return is_trash(state()); }

  // Derived state predicates (boolean combinations of individual states)
  bool static is_trash(RegionState state) { return state == _trash; }
  bool static is_empty_state(RegionState state) { return state == _empty_committed || state == _empty_uncommitted; }
  bool static is_humongous_start_state(RegionState state) { return state == _humongous_start || state == _pinned_humongous_start; }
  bool is_empty_or_trash()         const { auto cur_state = state(); return is_empty_state(cur_state) || cur_state == _trash; }
  bool is_empty()                  const { return is_empty_state(this->state()); }
  bool is_active()                 const { auto cur_state = state(); return !is_empty_state(cur_state) && cur_state != _trash; }
  bool is_humongous_start()        const { return is_humongous_start_state(state()); }
  bool is_humongous()              const { auto cur_state = state(); return is_humongous_start_state(cur_state) || cur_state == _humongous_cont; }
  bool is_committed()              const { return !is_empty_uncommitted(); }
  bool is_cset()                   const { auto cur_state = state(); return cur_state == _cset || cur_state == _pinned_cset; }
  bool is_pinned()                 const { auto cur_state = state(); return cur_state == _pinned || cur_state == _pinned_cset || cur_state == _pinned_humongous_start; }
  bool is_regular_or_regular_pinned() const { auto cur_state = state(); return cur_state == _regular || cur_state == _pinned; }

  inline bool is_young() const;
  inline bool is_old() const;
  inline bool is_affiliated() const;

  // Macro-properties:
  bool is_alloc_allowed()          const { auto cur_state = state(); return is_empty_state(cur_state) || cur_state == _regular || cur_state == _pinned; }
  bool is_stw_move_allowed()       const { auto cur_state = state(); return cur_state == _regular || cur_state == _cset || (ShenandoahHumongousMoves && cur_state == _humongous_start); }
  bool is_update_required()        const { return is_active() && (!is_cset() || has_self_forwards()); }

  RegionState state()              const { return _state.load_acquire(); }
  int  state_ordinal()             const { return region_state_to_ordinal(state()); }

  inline void record_pin(size_t value = 1);
  inline void record_unpin(size_t value = 1);
  size_t pin_count() const;

private:
  static size_t RegionCount;
  static size_t RegionSizeBytes;
  static size_t RegionSizeWords;
  static size_t RegionSizeBytesShift;
  static size_t RegionSizeWordsShift;
  static size_t RegionSizeBytesMask;
  static size_t RegionSizeWordsMask;
  static size_t MaxTLABSizeBytes;
  static size_t MaxTLABSizeWords;

  // NOTE: This class is allocated specially by ShenandoahHeap, starting on cache line
  // boundary. We have to carefully manage the order of these fields and the total density
  // of the instance. Sometimes we arrange the fields in "unnatural" order to get more
  // compact memory representation. If you change/rearrange the fields here, check the new
  // layout with pahole. ShenandoahHeap::initialize() statically asserts the size limit.

  // We split fields in two groups to hit two different cache lines. The first cache line contains fields
  // that are read very often but written rarely. The second cache line contains fields updated frequently
  // during allocation and marking, where/ contention is unfortunate but at least contained.

  HeapWord* const _bottom;
  HeapWord* const _end;
  uint32_t const _index;

  // Role while the region is an active CAS alloc region. Read on the barrier fast path.
  enum AllocRegionType {
    _not_alloc_region,
    _mutator_alloc_region,
    _gc_alloc_region
  };
  Atomic<AllocRegionType> _alloc_region_type;

  // If this is a humongous region, this index identifies the corresponding humongous start region.
  // If this is not a humongous region, this field is not used. In debug builds, it is assigned the value
  // UndefinedRegionIndex to facilitate debugging of state machine.
  uint32_t _humongous_start_region_index;

  Atomic<RegionState> _state;

  // Set when an evacuation failure self-forwarded at least one object in this
  // region. The flag is cleared when the region is partially recycled during final-update-refs.
  Atomic<bool> _has_self_forwards;

  // Region age, clamped at markWord::max_age
  uint8_t _age;

  // This is only read/written by a gc worker to avoid unnecessary bitmap resets
  bool _needs_bitmap_reset;

  bool _promoted_in_place;

  HeapWord* _new_top;
  HeapWord* _top_before_promoted;
  HeapWord* _top_at_evac_start;

  Atomic<double> _uncommit_time;

  size_t _mixed_candidate_garbage_words;

  // For old regions not selected as collection set candidates
  HeapWord* _coalesce_and_fill_boundary;

  Atomic<size_t> _critical_pins;

  Atomic<HeapWord*> _update_watermark;

  // Bumped with CAS while the region is an active CAS alloc region. Such a region is never
  // allocated from once it has less than PLAB::min_size() free, so an exhausted region can be
  // released off-safepoint even though threads may still hold a stale reference to it.
  HeapWord* volatile _top;

  // Live data can include humongous region size.
  Atomic<size_t> _live_data;

  // Lab allocation counters, in heap words. Their sum is bounded by region_size_words()
  // only count allocations between bottom() and top(); reset_alloc_metadata() resets them to zero whenever top is reset.
  uint32_t _tlab_allocs;
  uint32_t _gclab_allocs;
  uint32_t _plab_allocs;

  // Used to indicate that the region is being recycled; see try_recycle*()
  Atomic<bool> _recycling;

  // Top when the region was activated as a CAS alloc region. Written under the heap lock at
  // activation, then read and cleared by whichever thread wins the slot CAS.
  Atomic<HeapWord*> _top_at_alloc_region_activation;
  // Shared (non-LAB) CAS alloc words in the current activation, only maintained with UseTLAB.
  Atomic<size_t> _shared_cas_alloc_words;

public:
  ShenandoahHeapRegion(HeapWord* start, size_t index, bool committed);

  // Absolute minimums and maximums we should not ever break.
  static const size_t MIN_NUM_REGIONS = 10;
  static const size_t MIN_REGION_SIZE = 256*K;
  static const size_t MAX_REGION_SIZE = 32*M;

  static constexpr double UNCOMMIT_TIME_BLANK = DBL_MAX;

  // Return adjusted max heap size
  static size_t setup_sizes(size_t max_heap_size);

  double uncommit_time() {
    return _uncommit_time.load_relaxed();
  }

  void set_uncommit_time(double time) {
    _uncommit_time.store_relaxed(time);
  }

  inline static size_t required_regions(size_t bytes) {
    return (bytes + ShenandoahHeapRegion::region_size_bytes() - 1) >> ShenandoahHeapRegion::region_size_bytes_shift();
  }

  inline static bool requires_humongous(size_t words) {
    return words > ShenandoahHeapRegion::RegionSizeWords;
  }

  inline static size_t region_count() {
    return ShenandoahHeapRegion::RegionCount;
  }

  inline static size_t region_size_bytes() {
    return ShenandoahHeapRegion::RegionSizeBytes;
  }

  inline static size_t region_size_words() {
    return ShenandoahHeapRegion::RegionSizeWords;
  }

  inline static size_t region_size_bytes_shift() {
    return ShenandoahHeapRegion::RegionSizeBytesShift;
  }

  inline static size_t region_size_words_shift() {
    return ShenandoahHeapRegion::RegionSizeWordsShift;
  }

  inline static size_t region_size_bytes_mask() {
    return ShenandoahHeapRegion::RegionSizeBytesMask;
  }

  inline static size_t region_size_words_mask() {
    return ShenandoahHeapRegion::RegionSizeWordsMask;
  }

  // Convert to jint with sanity checking
  inline static jint region_size_bytes_jint() {
    assert (ShenandoahHeapRegion::RegionSizeBytes <= (size_t)max_jint, "sanity");
    return (jint)ShenandoahHeapRegion::RegionSizeBytes;
  }

  // Convert to jint with sanity checking
  inline static jint region_size_words_jint() {
    assert (ShenandoahHeapRegion::RegionSizeWords <= (size_t)max_jint, "sanity");
    return (jint)ShenandoahHeapRegion::RegionSizeWords;
  }

  // Convert to jint with sanity checking
  inline static jint region_size_bytes_shift_jint() {
    assert (ShenandoahHeapRegion::RegionSizeBytesShift <= (size_t)max_jint, "sanity");
    return (jint)ShenandoahHeapRegion::RegionSizeBytesShift;
  }

  // Convert to jint with sanity checking
  inline static jint region_size_words_shift_jint() {
    assert (ShenandoahHeapRegion::RegionSizeWordsShift <= (size_t)max_jint, "sanity");
    return (jint)ShenandoahHeapRegion::RegionSizeWordsShift;
  }

  inline static size_t max_tlab_size_bytes() {
    return ShenandoahHeapRegion::MaxTLABSizeBytes;
  }

  inline static size_t max_tlab_size_words() {
    return ShenandoahHeapRegion::MaxTLABSizeWords;
  }

  inline size_t index() const {
    return _index;
  }

  static bool is_in_same_region(const void* p, oop obj) {
    return (((uintptr_t) p ^ cast_from_oop<uintptr_t>(obj)) >> region_size_bytes_shift()) == 0;
  }

  inline void save_top_before_promote();
  inline HeapWord* get_top_before_promote() const { return _top_before_promoted; }

  inline void set_promoted_in_place() {
    _promoted_in_place = true;
  }

  // Returns true iff this region was promoted in place subsequent to the most recent start of concurrent old marking.
  bool was_promoted_in_place() const {
    return _promoted_in_place;
  }
  inline void restore_top_before_promote();
  inline size_t garbage_before_padded_for_promote() const;

  HeapWord* get_top_at_evac_start() const { return _top_at_evac_start; }
  void record_top_at_evac_start()         { _top_at_evac_start = top(); }

  // Allocation (return nullptr if full)
  inline HeapWord* allocate(size_t word_size, const ShenandoahAllocRequest& req);

  // Allocate fill after top
  inline HeapWord* allocate_fill(size_t word_size);

  // Allocate object with CAS, return nullptr if full or not enough space for the req.
  // Never allocates once the region has less than PLAB::min_size() free.
  ALWAYSINLINE HeapWord* allocate_atomic(ShenandoahAllocRequest &req, bool& ready_to_replenish);

  // Allocate lab with CAS, return nullptr if full or not enough space for the req.
  // Never allocates once the region has less than PLAB::min_size() free.
  ALWAYSINLINE HeapWord* allocate_lab_atomic(ShenandoahAllocRequest &req, bool& ready_to_replenish);

  inline void clear_live_data();
  void set_live_data(size_t s);

  // Increase live data for newly allocated region
  inline void increase_live_data_alloc_words(size_t s);

  // Increase live data for region scanned with GC
  inline void increase_live_data_gc_words(size_t s);

  inline bool has_live() const;

  // Represents the number of live bytes identified by most recent marking effort.  Does not include the bytes
  // above TAMS.
  inline size_t get_live_data_bytes() const;

  // Represents the number of live words identified by most recent marking effort.  Does not include the words
  // above TAMS.
  inline size_t get_live_data_words() const;

  inline size_t get_mixed_candidate_live_data_bytes() const;
  inline size_t get_mixed_candidate_live_data_words() const;

  inline void capture_mixed_candidate_garbage();

  // Returns garbage by calculating difference between used and get_live_data_words.  The value returned is only
  // meaningful immediately following completion of marking.  If there have been subsequent allocations in this region,
  // use a different approach to determine garbage, such as (used() - get_mixed_candidate_live_data_bytes())
  inline size_t garbage() const;

  void print_on(outputStream* st) const;

  void try_recycle_under_lock();

  void try_recycle();

  inline void begin_preemptible_coalesce_and_fill() {
    _coalesce_and_fill_boundary = _bottom;
  }

  inline void end_preemptible_coalesce_and_fill() {
    _coalesce_and_fill_boundary = _end;
  }

  inline void suspend_coalesce_and_fill(HeapWord* next_focus) {
    _coalesce_and_fill_boundary = next_focus;
  }

  inline HeapWord* resume_coalesce_and_fill() {
    return _coalesce_and_fill_boundary;
  }

  // Coalesce contiguous spans of garbage objects by filling header and registering start locations with remembered set.
  // This is used by old-gen GC following concurrent marking to make old-gen HeapRegions parsable. Old regions must be
  // parsable because the mark bitmap is not reliable during the concurrent old mark.
  // Return true iff region is completely coalesced and filled.  Returns false if cancelled before task is complete.
  bool oop_coalesce_and_fill(bool cancellable, bool do_card_table_updates = true);

  // Invoke closure on every reference contained within the humongous object that spans this humongous
  // region if the reference is contained within a DIRTY card and the reference is no more than words following
  // start within the humongous object.
  void oop_iterate_humongous_slice_dirty(OopIterateClosure* cl, HeapWord* start, size_t words, bool write_table) const;

  // Invoke closure on every reference contained within the humongous object starting from start and
  // ending at start + words.
  void oop_iterate_humongous_slice_all(OopIterateClosure* cl, HeapWord* start, size_t words) const;

  HeapWord* block_start(const void* p) const;
  size_t block_size(const HeapWord* p) const;
  bool block_is_obj(const HeapWord* p) const { return p < top(); }

  // Find humongous start region that this region belongs to
  inline uint32_t humongous_start_region() const;

  // May advance concurrently while the region is an active CAS alloc region.
  HeapWord* top() const         { return AtomicAccess::load(&_top); }

  void set_top(HeapWord* v) {
    assert(!is_atomic_alloc_region(), "Must not be an atomic alloc region");
    AtomicAccess::store(&_top, v);
  }

  HeapWord* new_top() const     { return _new_top; }
  void set_new_top(HeapWord* v) { _new_top = v;    }

  HeapWord* bottom() const      { return _bottom;  }
  HeapWord* end() const         { return _end;     }

  size_t capacity() const       { return byte_size(bottom(), end()); }
  size_t used() const           { return byte_size(bottom(), top()); }
  size_t used_before_promote() const { return byte_size(bottom(), get_top_before_promote()); }
  size_t free() const           { return byte_size(top(),    end()); }
  size_t free_words() const     { return pointer_delta(end(), top()); }

  // Does this region contain this address?
  bool contains(HeapWord* p) const {
    return (bottom() <= p) && (p < top());
  }

  inline void adjust_alloc_metadata(const ShenandoahAllocRequest &req, size_t);
  void reset_alloc_metadata();
  size_t get_shared_allocs() const;
  size_t get_tlab_allocs() const;
  size_t get_gclab_allocs() const;
  size_t get_plab_allocs() const;

  inline HeapWord* get_update_watermark() const;
  inline void set_update_watermark(HeapWord* w);
  inline void set_update_watermark_at_safepoint(HeapWord* w);

  inline ShenandoahAffiliation affiliation() const;
  inline const char* affiliation_name() const;

  void set_affiliation(ShenandoahAffiliation new_affiliation);

  // Region ageing
  uint age() const { return _age; }

  void increment_age() {
    const uint max_age = markWord::max_age;
    assert(_age <= max_age, "Error");
    if (_age++ >= max_age) {
      _age = max_age;   // clamp
    }
  }

  void reset_age() {
    assert(get_top_before_promote() == nullptr, "Cannot reset age on region (%zu) scheduled for promotion", index());
    _age = 0;
  }

  void partially_recycle();

  inline bool need_bitmap_reset() const {
    return _needs_bitmap_reset;
  }

  inline void set_needs_bitmap_reset() {
    _needs_bitmap_reset = true;
  }

  inline void unset_needs_bitmap_reset() {
    _needs_bitmap_reset = false;
  }

  inline void set_active_alloc_region(bool is_gc_alloc_region) {
    shenandoah_assert_heaplocked();
    assert(!is_atomic_alloc_region(), "Must not be an atomic alloc region");
    _top_at_alloc_region_activation.store_relaxed(top());
    if (UseTLAB) {
      _shared_cas_alloc_words.store_relaxed(0);
    }
    _alloc_region_type.release_store(is_gc_alloc_region ? _gc_alloc_region : _mutator_alloc_region);
  }

  // Defined in shenandoahHeapRegion.inline.hpp (depends on ShenandoahHeap via is_young()).
  inline void unset_active_alloc_region();

  bool is_atomic_alloc_region() const {
    return _alloc_region_type.load_acquire() != _not_alloc_region;
  }

  bool is_gc_alloc_region() const {
    return _alloc_region_type.load_acquire() == _gc_alloc_region;
  }

  // Self-forward accounting: set by an evacuating thread after it successfully
  // installs a self-forward mark on an object in this region. Tested and cleared
  // when the region is partially recycled in final-update-refs.
  bool has_self_forwards() const { return _has_self_forwards.load_acquire(); }
  void set_has_self_forwards()   { if (!_has_self_forwards.load_acquire()) _has_self_forwards.release_store(true); }
  void clear_has_self_forwards() { _has_self_forwards.release_store(false); }

private:
  void decrement_humongous_waste();
  void do_commit();
  void do_uncommit();

  inline void internal_increase_live_data(size_t s);

  void set_state(RegionState to);
};

#endif // SHARE_GC_SHENANDOAH_SHENANDOAHHEAPREGION_HPP
