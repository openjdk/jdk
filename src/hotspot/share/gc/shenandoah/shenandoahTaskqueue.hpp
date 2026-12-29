/*
 * Copyright (c) 2016, 2024, Red Hat, Inc. All rights reserved.
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_HPP

#include "gc/shenandoah/shenandoahPadding.hpp"
#include "memory/allocation.hpp"
#include "memory/reservedSpace.hpp"
#include "nmt/memTag.hpp"
#include "oops/oopsHierarchy.hpp"
#include "runtime/atomic.hpp"
#include "runtime/mutex.hpp"
#include "utilities/align.hpp"
#include "utilities/debug.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/powerOfTwo.hpp"

// ShenandoahTask
//
// Encodes both regular oops, and the array oops plus chunking data for parallel array processing.
// The design goal is to make the regular oop ops very fast, because that would be the prevailing
// case. On the other hand, it should not block parallel array processing from efficiently dividing
// the array work.
//
// The idea is to steal the bits from the 64-bit oop to encode array data, if needed. For the
// proper divide-and-conquer strategies, we want to encode the "blocking" data. It turns out, the
// most efficient way to do this is to encode the array block as (chunk * 2^pow), where it is assumed
// that the block has the size of 2^pow. This requires for pow to have only 5 bits (2^32) to encode
// all possible arrays.
//
//    |xx-------oop---------|-pow-|--chunk---|
//    0                    49     54        64
//
// By definition, chunk == 0 means "no chunk", i.e. chunking starts from 1.
//
// Lower bits of oop are reserved to handle "skip_live" and "strong" properties. Since this encoding
// stores uncompressed oops, those bits are always available. These bits default to zero for "skip_live"
// and "weak". This aligns with their frequent values: strong/counted-live references.
//
// This encoding gives a few interesting benefits:
//
// a) Encoding/decoding regular oops is very simple, because the upper bits are zero in that task:
//
//    |---------oop---------|00000|0000000000| // no chunk data
//
//    This helps the most ubiquitous path. The initialization amounts to putting the oop into the word
//    with zero padding. Testing for "chunkedness" is testing for zero with chunk mask.
//
// b) Splitting tasks for divide-and-conquer is possible. Suppose we have chunk <C, P> that covers
// interval [ (C-1)*2^P; C*2^P ). We can then split it into two chunks:
//      <2*C - 1, P-1>, that covers interval [ (2*C - 2)*2^(P-1); (2*C - 1)*2^(P-1) )
//      <2*C, P-1>,     that covers interval [ (2*C - 1)*2^(P-1);       2*C*2^(P-1) )
//
//    Observe that the union of these two intervals is:
//      [ (2*C - 2)*2^(P-1); 2*C*2^(P-1) )
//
//    ...which is the original interval:
//      [ (C-1)*2^P; C*2^P )
//
// c) The divide-and-conquer strategy could even start with chunk <1, round-log2-len(arr)>, and split
//    down in the parallel threads, which alleviates the upfront (serial) splitting costs.
//
// Encoding limitations caused by current bitscales mean:
//    10 bits for chunk: max 1024 blocks per array
//     5 bits for power: max 2^32 array
//    49 bits for   oop: max 512 TB of addressable space
//
// Stealing bits from oop trims down the addressable space. Stealing too few bits for chunk ID limits
// potential parallelism. Stealing too few bits for pow limits the maximum array size that can be handled.
// In future, these might be rebalanced to favor one degree of freedom against another. For example,
// if/when Arrays 2.0 bring 2^64-sized arrays, we might need to steal another bit for power. We could regain
// some bits back if chunks are counted in ObjArrayMarkingStride units.

#ifdef _MSC_VER
#pragma warning(push)
// warning C4522: multiple assignment operators specified
#pragma warning( disable:4522 )
#endif

class ShenandoahTask {
  // Everything is encoded into this field...
  uint64_t _obj;

  // ...with these:
  static const uint8_t chunk_bits  = 10;
  static const uint8_t pow_bits    = 5;
  static const uint8_t oop_bits    = sizeof(uintptr_t)*8 LP64_ONLY(- chunk_bits - pow_bits);

  static const uint8_t oop_shift   = 0;
  static const uint8_t pow_shift   = oop_bits;
  static const uint8_t chunk_shift = oop_bits + pow_bits;

  static const uint64_t oop_extract_mask       = right_n_bits<uint64_t>(oop_bits) - 3;
  static const uint64_t skip_live_extract_mask = 1 << 0;
  static const uint64_t weak_extract_mask      = 1 << 1;
  static const uint64_t chunk_pow_extract_mask = ~right_n_bits<uint64_t>(oop_bits);

  static const int chunk_range_mask = right_n_bits<int>(chunk_bits);
  static const int pow_range_mask   = right_n_bits<int>(pow_bits);

  oop decode_oop(uint64_t val) const {
    static_assert(oop_shift == 0);
    return cast_to_oop<uintptr_t>(val & oop_extract_mask);
  }

  bool decode_not_chunked(uint64_t val) const {
    // No need to shift for a comparison to zero
    return (val & chunk_pow_extract_mask) == 0;
  }

  int decode_chunk(uint64_t val) const {
    return (int) ((val >> chunk_shift) & chunk_range_mask);
  }

  int decode_pow(uint64_t val) const {
    return (int) ((val >> pow_shift) & pow_range_mask);
  }

  bool decode_weak(uint64_t val) const {
    return (val & weak_extract_mask) != 0;
  }

  bool decode_cnt_live(uint64_t val) const {
    return (val & skip_live_extract_mask) == 0;
  }

  uint64_t encode_oop(oop obj, bool skip_live, bool weak) const {
    static_assert(oop_shift == 0);
    uint64_t encoded = (uint64_t)cast_from_oop<uintptr_t>(obj);
    if (skip_live) {
      encoded |= skip_live_extract_mask;
    }
    if (weak) {
      encoded |= weak_extract_mask;
    }
    return encoded;
  }

  uint64_t encode_chunk(int chunk) const {
    return ((uint64_t) chunk) << chunk_shift;
  }

  uint64_t encode_pow(int pow) const {
    return ((uint64_t) pow) << pow_shift;
  }

public:
  ShenandoahTask() = default;

  ShenandoahTask(oop o, bool skip_live = false, bool weak = false) {
    uint64_t enc = encode_oop(o, skip_live, weak);
    assert(decode_oop(enc) == o,     "oop encoding should work: " PTR_FORMAT, p2i(o));
    assert(decode_cnt_live(enc) == !skip_live, "skip_live encoding should work");
    assert(decode_weak(enc) == weak, "weak encoding should work");
    assert(decode_not_chunked(enc),  "task should not be chunked");
    _obj = enc;
  }

  ShenandoahTask(oop o, bool skip_live, bool weak, int chunk, int pow) {
    uint64_t enc_oop = encode_oop(o, skip_live, weak);
    uint64_t enc_chunk = encode_chunk(chunk);
    uint64_t enc_pow = encode_pow(pow);
    uint64_t enc = enc_oop | enc_chunk | enc_pow;
    assert(decode_oop(enc) == o,       "oop encoding should work: " PTR_FORMAT, p2i(o));
    assert(decode_cnt_live(enc) == !skip_live, "skip_live should be true for chunked tasks");
    assert(decode_weak(enc) == weak,   "weak encoding should work");
    assert(decode_chunk(enc) == chunk, "chunk encoding should work: %d", chunk);
    assert(decode_pow(enc) == pow,     "pow encoding should work: %d", pow);
    assert(!decode_not_chunked(enc),   "task should be chunked");
    _obj = enc;
  }

  // Trivially copyable.

public:
  oop  obj()            const { return decode_oop(_obj);   }
  int  chunk()          const { return decode_chunk(_obj); }
  int  pow()            const { return decode_pow(_obj);   }

  bool is_not_chunked() const { return decode_not_chunked(_obj); }
  bool is_weak()        const { return decode_weak(_obj);        }
  bool count_liveness() const { return decode_cnt_live(_obj);    }

  static uintptr_t max_addressable() {
    return LP64_ONLY(nth_bit(oop_bits)) NOT_LP64(UINTPTR_MAX);
  }

  static int chunk_size() {
    return nth_bit<int>(chunk_bits);
  }
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

// The overall architecture of task queues is as follows:
//
//   /-----------------------------  queue set -------------------------------  .....
//  /
// /
//
//   /----------- segment ------------\  ...  /------------ segment ------------\    ...
//  /                                  \ ... /                                   \   ...
//   stack
//  /      \
// |******--|***-----|***-----|***-----| ... |******--|***-----|***-----|***-----|  ...
// ^ TaskQueue                ^ TaskQueue                      ^ TaskQueue
//
// Stacks are the units of load balancing. Every stack is the collection of tasks,
// pushes and pops happen into them.
//
// Every task queue has the stack "attached" to it, where all the operations from
// a single worker are done. When stack is attached, it is in thread-confined state:
// no other workers can use it.
//
// A stack can be "shared", which makes it amenable for atomic attach. This is the major way
// workers balance work: workers push out stacks to "shared" state when they have excess work,
// and look for "shared" stacks when they are running short on work. The transitions from and to
// the "shared" states are atomic, so no two workers can work on the same "shared" stack
// without attaching it first. This allows for non-synchronized pushes/pops on the hot path.
//
// Stacks can also naturally be "free", which makes them amenable for atomic attach as well.
// Like with "shared", transitions from and to the "free" state are atomic. This effectively
// maintains the "free" list of stacks that workers can use when they need to "grow" their queue.
//
// Segments are the units of allocation. Every segment is a contiguous collection of stacks,
// plus metadata describing stack state. Implementation takes a great care to avoid false sharing
// between the stacks. Segments are allocated and deallocated in full, and we expect only a handful
// of segments for reasonable amount of work. Segments are allocated on-demand and trimmed down
// when queue set is quiescent. This avoids dealing with a whole class of ABA problems around
// memory allocation.
//
// TaskQueueSet is the overall structure that manages global state of the whole thing.
//
// Load balancing is driven by producing workers. When the local stack is full, the worker shares
// a part of its own work into a new "shared" stack. This lets others discover the shared work and
// start working on it. The publishing worker keeps working on the remaining work in its stack.
// Sharing the non-full stacks also help to mitigate edge effects when a worker taking a "full"
// shared stack would have no space in it for pushes, prompting it to be "shared" again.
//
// Termination is achieved by gaining consensus that all local task queues are empty (attached stacks
// are empty), plus that there is no shared work. Additionally, work loops check if the whole task
// queue has shared work, and produce "shared" chunks to feed potentially starving workers otherwise.
// This proactively balances the queues. Note that proactive queue balancing helps termination.
// The fact that some worker has entered termination means there is no shared work anywhere, and
// likely nothing to steal from anyone. Therefore, termination is likely close to completion at
// the initial attempt, and does not require advanced spinning schemes like OWST.
//

class ShenandoahTaskQueueSegment;
class ShenandoahTaskQueueStack;
class ShenandoahTaskQueueSet;

class ShenandoahTaskQueue {
  friend class ShenandoahTaskQueueSet;

  // Cached stack fields, used on hot path.
  size_t _stack_top;
  ShenandoahTask* _stack_tasks;

  // Current stack
  ShenandoahTaskQueueStack* _stack;

  // The whole queue set
  ShenandoahTaskQueueSet* const _qs;

  // Whether this queue is online. Atomic serves as publication witness for queue state.
  Atomic<bool> _online;

  // Online/offline the queue. Should only be done at quiescence.
  void online();
  void offline();

  // Checks if queue is online.
  bool is_online();

  // Slow paths are not inlined to avoid inflating work loops.
  NOINLINE void push_slow(ShenandoahTask task);
  NOINLINE bool pop_slow(ShenandoahTask& task);
  NOINLINE void share_slow();

  inline void attach(ShenandoahTaskQueueStack* stack);
  inline void detach();

  ShenandoahTaskQueue(ShenandoahTaskQueueSet* qs) : _stack_top(0), _stack_tasks(nullptr), _stack(nullptr), _qs(qs), _online(false) {}

public:
  ALWAYSINLINE
  void push(ShenandoahTask task);

  ALWAYSINLINE
  bool pop(ShenandoahTask& task);

  // Share part of the available local work.
  ALWAYSINLINE
  bool share();

  // Flush the queue to its default state. Existing work would be shared.
  void flush();

  // Clear the queue, dropping all elements.
  void clear();

  // Checks if local queue is empty. Does not check the existence of shared work.
  bool is_empty();
};

class ShenandoahTaskQueueStack {
  friend class ShenandoahTaskQueue;

  // Target one 4K page per stack
  static constexpr size_t TARGET_FOOTPRINT = 4096;
  static constexpr size_t MAX_SIZE = (TARGET_FOOTPRINT - sizeof(size_t) - sizeof(ShenandoahTaskQueueSegment*)) / sizeof(ShenandoahTask);

  // Minimum size after splits.
  static constexpr size_t MIN_SIZE = 1;

  // Segment this stack belongs to
  ShenandoahTaskQueueSegment* _segment;

  // Tasks and the cursor
  size_t _top;
  ShenandoahTask _tasks[MAX_SIZE];

  ALWAYSINLINE
  static bool push(ShenandoahTask* tasks, size_t& top, ShenandoahTask task);

  ALWAYSINLINE
  static bool pop(ShenandoahTask* tasks, size_t& top, ShenandoahTask& task);

  ALWAYSINLINE
  static void slice_top(ShenandoahTask* tasks, size_t& top, ShenandoahTaskQueueStack* to_stack);

  ALWAYSINLINE
  static bool can_slice(size_t top) {
    return top >= MIN_SIZE * 2;
  }

public:
  ShenandoahTaskQueueStack() : _segment(nullptr), _top(SIZE_MAX) {}
  ShenandoahTaskQueueStack(ShenandoahTaskQueueSegment* segment) : _segment(segment), _top(0) {}

  ShenandoahTaskQueueSegment* segment() const {
    return _segment;
  }

  // Makes the stack appear clear, drops all tasks.
  void clear();

  // Checks if stack is empty
  bool is_empty();
};

class ShenandoahTaskQueueSegment {
  friend class ShenandoahTaskQueueSet;

  static constexpr int SEGMENT_SIZE = 64;
  static_assert(is_power_of_2(sizeof(ShenandoahTaskQueueStack)), "False-sharing avoidance");
  static_assert(SEGMENT_SIZE <= 64, "Bitmap encoding");

  // Segment is aligned itself, no leading padding is necessary
  ShenandoahTaskQueueStack _stacks[SEGMENT_SIZE];
  shenandoah_padding(1);

  // Free/shared bitmaps, likely contended
  Atomic<uint64_t> _free_bm;
  shenandoah_padding(2);
  Atomic<uint64_t> _shared_bm;
  shenandoah_padding(3);

  // Memory storage and links, seldom updated
  ShenandoahTaskQueueSegment* _next;
  ReservedSpace _rs;
  shenandoah_padding(4);

  static ShenandoahTaskQueueSegment* create();
  static void destroy(ShenandoahTaskQueueSegment* seg);
  static size_t size_in_bytes();

  inline ShenandoahTaskQueueStack* pick(Atomic<uint64_t>* bm, bool reverse);
  inline ShenandoahTaskQueueStack* pick_shared();
  inline ShenandoahTaskQueueStack* pick_free();

  inline void mark(ShenandoahTaskQueueStack* stack, Atomic<uint64_t>* bm);
  inline void mark_shared(ShenandoahTaskQueueStack* stack);
  inline void mark_free(ShenandoahTaskQueueStack* stack);

  bool is_fully_free() const;

  void clear();

  ShenandoahTaskQueueSegment* next() { return _next; }
  void set_next(ShenandoahTaskQueueSegment* next) { _next = next; }

  ShenandoahTaskQueueSegment(ReservedSpace& rs);
};

class ShenandoahTaskQueueSet : public CHeapObj<mtGC> {
  friend class ShenandoahTaskQueue;

  // Queues are only a few, it is safer to over-pad them a little for extra safety.
  static constexpr size_t TQ_GRANULE = align_up(sizeof(ShenandoahTaskQueue), 2*SHENANDOAH_CACHE_LINE_SIZE);
  static_assert(is_power_of_2(TQ_GRANULE), "False-sharing avoidance");

  // Try to maintain this many shared stacks per worker, for the sake of better balancing.
  static constexpr size_t TARGET_STACKS_PER_WORKER = 1;

  shenandoah_padding(0);
  ReservedSpace _queues_rs;
  size_t _queue_count;
  Atomic<uint> _active_workers;
  shenandoah_padding(1);

  Atomic<ShenandoahTaskQueueSegment*> _segments_head;
  Atomic<size_t> _num_segments;
  shenandoah_padding(2);

  Atomic<size_t> _peak_scan_depth;
  shenandoah_padding(3);

  Atomic<size_t> _shared_count;
  shenandoah_padding(4);

  inline ShenandoahTaskQueueStack* pick_shared();
  inline ShenandoahTaskQueueStack* pick_free();

  inline void mark_shared(ShenandoahTaskQueueStack* stack);
  inline void mark_free(ShenandoahTaskQueueStack* stack);

  inline void try_grow(ShenandoahTaskQueueSegment* seen_head);
  inline void update_peak(size_t depth);

public:
  ShenandoahTaskQueueSet(uint queue_count);
  ~ShenandoahTaskQueueSet();

  inline ShenandoahTaskQueue* queue(uint i);
  inline ShenandoahTaskQueue* queue_raw(uint i);

  // Checks if the entire set is completely empty, including local queues.
  // Gives precise answer only when queue set is quiescent.
  bool is_empty();

  // Checks if we (don't) have any shared work
  inline bool has_shared_work();
  inline bool has_no_shared_work();
  inline bool is_starving();
  inline bool is_starving(size_t workers);
  inline size_t shared_count() { return _shared_count.load_relaxed(); }

  // Clears the entire task queue set, dropping work
  void clear();

  // Configure queue for expected active worker count
  void resize(uint active_workers);

  // Trim memory storage, safe only during quiescence
  void trim();

  // Flush all online queues (supports old, elastic marking)
  void flush();
};

class ShenandoahHeap;

class ShenandoahTaskTerminator {
  static constexpr size_t MAX_SPINS = 1024;

  enum Action {
    Retry,
    Spin,
    Resume,
    Terminate,
  };

  shenandoah_padding(0);

  ShenandoahHeap* _heap;
  ShenandoahTaskQueueSet* _queues;
  shenandoah_padding(1);

  Atomic<uint> _active_workers;
  shenandoah_padding(2);

  Mutex _lock;
  shenandoah_padding(3);

  ALWAYSINLINE
  Action step(bool cancellable);

public:
  ShenandoahTaskTerminator(uint workers, ShenandoahTaskQueueSet* queues);

  NOINLINE // Method should be reasonably fast. Show it in profiles prominently.
  bool offer_termination(bool cancellable);

  // For threads that start after the worker count is increased. Threads cannot
  // join if the termination condition is already met (i.e., _active_workers = 0).
  bool try_join();
};

#endif // SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_HPP
