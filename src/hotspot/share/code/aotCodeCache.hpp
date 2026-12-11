/*
 * Copyright (c) 2023, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_CODE_AOTCODECACHE_HPP
#define SHARE_CODE_AOTCODECACHE_HPP

#include "gc/shared/collectedHeap.hpp"
#include "memory/allocation.hpp"
#include "nmt/memTag.hpp"
#include "oops/oopsHierarchy.hpp"
#include "runtime/stubInfo.hpp"
#include "runtime/vm_version.hpp"
#include "utilities/exceptions.hpp"
#include "utilities/hashTable.hpp"

/*
 * AOTCodeCache compiles AOT code during "assembly" phase by using metadata
 * (classes and profiling) collected during application training run.
 * Additionally special AOT "preload" code is generated with class initialization
 * barriers which can be called on first Java method invocation.
 * Compiled AOT code is collected and stored in AOT cache in the "ac" region.
 * In following "production" runs this code and data can be loaded from
 * AOT cache skipping execution in the Interpreter and JIT compilation
 * for corresponding hot methods.
 */

class AbstractCompiler;
class AOTCodeCache;
class AsmRemarks;
class ciEnv;
class ciMethod;
class CodeBlob;
class CompileTask;
class DbgStrings;
template<typename E>
class GrowableArray;
class ImmutableOopMapSet;
class JavaThread;
class Klass;
class methodHandle;
class Metadata;
class Method;
class nmethod;
class OopRecorder;
class outputStream;
class RelocIterator;

#define DO_AOTCODEENTRY_KIND(Fn) \
  Fn(None) \
  Fn(Adapter) \
  Fn(SharedBlob) \
  Fn(C1Blob) \
  Fn(C2Blob) \
  Fn(StubGenBlob) \
  Fn(Nmethod) \

// Descriptor of AOT Code Cache's entry
//
// These entries live in two, regular and preload, arrays in the AOT code cache.
// State bits are mutated in place (monotonically) to manage the AOT code asset.
// Main states are stored only, loaded, loaded & not_entrant nmethod.
//
// For an nmethod, the id field is a narrow Method pointer.
// For an adapter or blob, it is an adapter ID or BlobId.
// Many fields are used only for nmethods; see comments per declaration.
//
// The nmethod is not directly pointed at from here; we indirect through Method::code,
// which adds some uncertainty, since code is subject to concurrent update.
//
// Most of the ac region is read-only (never copied on write), but the AOTCodeEntry
// blocks are modified.  An alternative could be to move all remaining mutable ac data
// into unmapped per-process data, indexed in parallel to the AOTCodeEntry blocks.
// That does not seem to pay off, although it may if large pages ever store the ac bits.
// The current organization is simpler, given small pages.
class AOTCodeEntry {
  friend class VMStructs;
public:
  enum Kind : s1 {
#define DECL_KIND_ENUM(kind) kind,
    DO_AOTCODEENTRY_KIND(DECL_KIND_ENUM)
#undef DECL_KIND_ENUM
    Kind_count
  };

private:
  Kind    _kind;
  // Next field is exposed to external profilers - keep it as boolean.
  bool    _for_preload;           // AOT preload code
  bool    _not_entrant;           // AOT code is invalidated - it should not be used any more
  bool    _verified;              // VerifyAOTCode
  uint8_t _has_clinit_barriers:1, // Generated code has class init checks (only in for_preload code)
          _has_oop_maps:1,
          _has_vectors:1,         // nmethod uses Vector API
          _loaded:1,              // Code was loaded for use
          _load_fail:1;           // Failed to load while restoring or validating the entry
  // Note: Both _loaded and _load_fail are written only by a compiler thread which owns
  // this AOTCodeEntry.  The other bitfields are constants (set at AOT dump).  Still,
  // consider refactoring this loose cluster of booleans.

  uint   _id;          // Adapter's id, BlobId for stub or Method's offset in AOTCache for nmethod
  uint   _offset;      // Offset to entry
  uint   _size;        // Entry size
  uint   _name_offset; // Compiled method name, adapter name, StubInfo::name()
  uint   _name_size;
  uint   _code_offset; // Start of code in cache (zero for blobs)

  union {
    uint   _embedded_stub_offset; // Start of embedded stubs in StubGenBlobs
    uint   _comp_level;           // compilation level, nmethod only
  };
  uint   _comp_id;     // compilation id, nmethod only
  uint   _num_inlined_bytecodes;    // nmethod only
  uint   _inline_instructions_size; // size from training run, nmethod only
public:
  AOTCodeEntry(Kind kind,         uint id,
               uint offset,       uint size,
               uint name_offset,  uint name_size,
               uint code_offset,  bool has_oop_maps,
               uint comp_level = 0,
               uint comp_id = 0,
               bool has_clinit_barriers = false,
               bool for_preload = false) {
    _kind         = kind;

    _for_preload  = for_preload;
    _has_clinit_barriers = has_clinit_barriers;
    _has_oop_maps = has_oop_maps;
    _has_vectors  = false; // will be set later
    _loaded       = false;
    _load_fail    = false;
    _not_entrant  = false;
    _verified     = false;

    _id           = id;
    _offset       = offset;
    _size         = size;
    _name_offset  = name_offset;
    _name_size    = name_size;
    _code_offset  = code_offset;

    if (_kind == StubGenBlob) {
      _embedded_stub_offset = 0;
    } else {
      _comp_level = comp_level;
    }

    _comp_id      = comp_id;
    _num_inlined_bytecodes = 0;
    _inline_instructions_size = 0;
  }

  void* operator new(size_t x, AOTCodeCache* cache);
  // Delete is a NOP
  void operator delete( void *ptr ) {}

  Method* method() const;

  Kind kind()         const { return _kind; }
  uint id()           const { return _id; }

  uint offset()       const { return _offset; }
  void set_offset(uint off) { _offset = off; }

  uint size()         const { return _size; }
  uint name_offset()  const { return _name_offset; }
  uint name_size()    const { return _name_size; }
  uint code_offset()  const { return _code_offset; }

  void set_embedded_stub_offset(const uint off) {
    precond(_kind == StubGenBlob);
    _embedded_stub_offset = off;
  }
  uint embedded_stub_offset()  const {
    precond(_kind == StubGenBlob);
    return _embedded_stub_offset;
  }

  bool has_oop_maps() const { return _has_oop_maps; }

  bool has_vectors()  const { return _has_vectors; }
  void set_has_vectors(bool val) { _has_vectors = val; }

  uint num_inlined_bytecodes() const { return _num_inlined_bytecodes; }
  void set_inlined_bytecodes(int bytes) { _num_inlined_bytecodes = bytes; }

  uint inline_instructions_size() const { return _inline_instructions_size; }
  void set_inline_instructions_size(int size) { _inline_instructions_size = size; }

  uint comp_level()   const {
    precond(_kind != StubGenBlob);
    return _comp_level;
  }
  uint comp_id()      const { return _comp_id; }

  bool has_clinit_barriers() const { return _has_clinit_barriers; }
  bool for_preload()  const { return _for_preload; }
  bool is_loaded()    const { return _loaded; }
  void set_loaded()         { _loaded = true; }

  bool is_verified()  const NOT_CDS_RETURN_(false);
  void set_verified();

  // Use atomic access to _not_entrant field.
  bool not_entrant() const NOT_CDS_RETURN_(false);
  void set_not_entrant();
  bool try_set_not_entrant();

  bool load_fail()  const { return _load_fail; }
  void set_load_fail()    { _load_fail = true; }

  void print(outputStream* st) const NOT_CDS_RETURN;

  static bool is_valid_entry_kind(Kind kind) { return kind > None && kind < Kind_count; }
  static bool is_blob(Kind kind) { return kind == SharedBlob || kind == C1Blob || kind == C2Blob || kind == StubGenBlob; }
  static bool is_single_stub_blob(Kind kind) { return kind == SharedBlob || kind == C1Blob || kind == C2Blob; }
  static bool is_multi_stub_blob(Kind kind) { return kind == StubGenBlob; }
  static bool is_adapter(Kind kind) { return kind == Adapter; }
  bool is_nmethod() const { return _kind == Nmethod; }
};

// we use a hash table to speed up translation of external addresses
// or stub addresses to their corresponding indexes when dumping stubs
// or nmethods to the AOT code cache.
class AOTCodeAddressHashTable : public HashTable<
  address,
  int,
  36137, // prime number
  AnyObj::C_HEAP,
  mtCode> {};

// Addresses of stubs, blobs and runtime functions called from compiled code.
// There is a separate naming/indexing scheme for each.
//
//  - The extrs are native C addresses used by code (via relocInfo::external_word).
//    They are keyed by their insertion position, according to the order of calls to
//    ADD_EXTERNAL_ADDRESS.  The indexes must agree across the processes sharing the
//    AOT cache.  The JVM currently checks only the lengths, to detect missing or
//    extra calls to ADD_EXTERNAL_ADDRESS in the APH or PR, perhaps due to flag
//    mismatches, which should have been caught earlier.  Consider making an enum
//    for these guys, like the stubs have.
//
//  - The stubs are well-known runtime support subroutines used by compiled code.
//    They are keyed by an enum EntryId, and populated by publish_stub_addresses. They are
//    not C addresses but rather pointers to JVM-assembled code.  Some stubs are
//    found in the AOT cache, but they are always OK to regenerate.  Some stubs are
//    optional, in which case their array slots could be empty (null), and then you
//    get a fatal crash if you try to refer to one. Consistency of stub presence/absence
//    and stub (code) format and content between assembly and production runs should be
//    guaranteed by checks which enforce compatible command line compiler and runtime
//    configuration options across those runs. Missing checks or incorrect assumptions
//    regarding compatibility may also lead to a crash.
//
//  - C strings are addresses of strings that are used in compiled code.  They are
//    addressed by content.  That is, if you need a string, spell it out, and either
//    a pre-existing string of the same spelling will be found for you, or a new
//    string will be added.  They are sequentially assigned id numbers, one per
//    unique string, in the order of request.
//
class AOTCodeAddressTable : public CHeapObj<mtCode> {
private:
  AOTCodeAddressHashTable* _hash_table;

  address* _extrs_addr;         // array sequenced by dynamic ADD_EXTERNAL_ADDRESS calls
  address* _stubs_addr;         // array indexed by statically defined enum EntryId
  uint     _extrs_length;
  uint     _extrs2_length;      // recorded in init_extrs2()
  uint     _final_extrs_length; // expected final count
  //GrowableArray<ccstr> _C_strings; // array searched by content, indexed by int id
  // _C_strings is a C static pointer, not a field; see init_C_strings_caching.

  bool _extrs_complete;
  bool _shared_stubs_complete;
  bool _c1_stubs_complete;
  bool _c2_stubs_complete;
  bool _stubgen_stubs_complete;

  void hash_address(address addr, int idx);
public:
  AOTCodeAddressTable() :
    _hash_table(nullptr),
    _extrs_addr(nullptr),
    _stubs_addr(nullptr),
    _extrs_length(0),
    _extrs2_length(0),
    _final_extrs_length(0),
    _extrs_complete(false),
    _shared_stubs_complete(false),
    _c1_stubs_complete(false),
    _c2_stubs_complete(false),
    _stubgen_stubs_complete(false)
  { }
  void init_extrs();
  void init_extrs2();
  uint extrs_length() const { return _extrs_length; }
  uint extrs2_length() const { return _extrs2_length; }
  uint final_extrs_length() const { return _final_extrs_length;}
  void add_stub_entry(EntryId entry_id, address entry);
  void add_external_addresses(GrowableArray<address>& addresses) NOT_CDS_RETURN;
  uint add_c1_extrs_blobs(bool count_only);
  void set_shared_stubs_complete();
  void set_c1_stubs_complete();
  void set_c2_stubs_complete();
  void set_stubgen_stubs_complete();
  const char* add_C_string(const char* str);
  int  id_for_C_string(address str);
  address address_for_C_string(int idx);
  int  id_for_address(address addr, RelocIterator iter, CodeBlob* code_blob, bool assert_for_unknown_address);
  address address_for_id(int id);
};

// Auxiliary class used by AOTStubData to locate addresses owned by a
// stub in the _address_array.

class StubAddrRange {
private:
  // Index of the first address owned by a stub or -1 if none present
  int _start_index;
  // Total number of addresses owned by a stub, including in order:
  // start address for stub code and first entry, (exclusive) end
  // address for stub code, all secondary entry addresses, any
  // auxiliary addresses
  uint _naddr;
 public:
  StubAddrRange() : _start_index(-1), _naddr(0) {}
  int start_index() { return _start_index; }
  int count() { return _naddr; }

  void default_init() {
    _start_index = -1;
    _naddr = 0;
  }

  void init_entry(int start_index, int naddr) {
    _start_index = start_index;
    _naddr = naddr;
  }
};

// class used to save and restore details of stubs embedded in a
// multi-stub (StubGen) blob

class AOTStubData : public StackObj {
  friend class AOTCodeCache;
  friend class AOTCodeReader;
private:
  BlobId _blob_id; // must be a stubgen blob id
  // whatever buffer blob was successfully loaded from the AOT cache
  // following a call to load_code_blob or nullptr
  CodeBlob *_cached_blob;
  // Array of addresses owned by stubs. Each stub appends addresses to
  // this array as a block, whether at the end of generation or at the
  // end of restoration from the cache. The first two addresses in
  // each block are the "start" and "end" address of the stub. Any
  // other visible addresses located within the range [start,end)
  // follow, either extra entries, data addresses or SEGV-protected
  // subrange start, end and handler addresses. In the special case
  // that the SEGV handler address is the (external) common address
  // handler the array will hold value nullptr.
  GrowableArray<address> _address_array;
  // count of how many stubs exist in the current blob (not all of
  // which may actually be generated)
  int _stub_cnt;
  // array identifying range of entries in _address_array for each stub
  // indexed by offset of stub in blob
  StubAddrRange* _ranges;

  // flags indicating whether the AOT code cache is open and, if so,
  // whether we are loading or storing stubs or have encountered any
  // invalid stubs.
  enum Flags {
    OPEN    = 1 << 0,            // cache is open
    USING   = 1 << 1,            // open and loading stubs
    DUMPING = 1 << 2,            // open and storing stubs
    INVALID = 1 << 3,            // found invalid stub when loading
  };

  uint32_t _flags;

  void set_invalid() { _flags |= INVALID; }

  StubAddrRange& get_range(int idx) const { return _ranges[idx]; }
  GrowableArray<address>& address_array() { return _address_array; }
  // accessor for entry/auxiliary addresses defaults to start entry
public:
  AOTStubData(BlobId blob_id) NOT_CDS({});

  ~AOTStubData()    CDS_ONLY({FREE_C_HEAP_ARRAY(_ranges);}) NOT_CDS({})

  bool is_open()    CDS_ONLY({ return (_flags & OPEN) != 0; }) NOT_CDS_RETURN_(false);
  bool is_using()   CDS_ONLY({ return (_flags & USING) != 0; }) NOT_CDS_RETURN_(false);
  bool is_dumping() CDS_ONLY({ return (_flags & DUMPING) != 0; }) NOT_CDS_RETURN_(false);
  bool is_invalid() CDS_ONLY({ return (_flags & INVALID) != 0; }) NOT_CDS_RETURN_(false);

  BlobId blob_id() { return _blob_id; }
  bool load_code_blob() NOT_CDS_RETURN_(true);
  bool store_code_blob(CodeBlob& new_blob, CodeBuffer *code_buffer) NOT_CDS_RETURN_(true);

  address load_archive_data(StubId stub_id, address &end, GrowableArray<address>* entries = nullptr, GrowableArray<address>* extras = nullptr) NOT_CDS_RETURN_(nullptr);
  void store_archive_data(StubId stub_id, address start, address end, GrowableArray<address>* entries = nullptr, GrowableArray<address>* extras = nullptr) NOT_CDS_RETURN;

  void stub_epilog(StubId stub_id) NOT_CDS_RETURN;
#ifdef ASSERT
  void check_stored(StubId stub_id) NOT_CDS_RETURN;
#endif
  const AOTStubData* as_const() { return (const AOTStubData*)this; }
};

#define AOTCODECACHE_CONFIGS_GENERIC_DO(do_var, do_fun)                 \
  do_var(int,   AllocateInstancePrefetchLines)          /* stubs and nmethods */ \
  do_var(int,   AllocatePrefetchDistance)               /* stubs and nmethods */ \
  do_var(int,   AllocatePrefetchLines)                  /* stubs and nmethods */ \
  do_var(int,   AllocatePrefetchStepSize)               /* stubs and nmethods */ \
  do_var(uint,  CodeEntryAlignment)                     /* array copy stubs and nmethods */ \
  do_var(bool,  EnableContended)                        /* nmethods */ \
  do_var(intx,  OptoLoopAlignment)                      /* array copy stubs and nmethods */ \
  do_var(bool,  RestrictContended)                      /* nmethods */ \
  do_var(int,   ContendedPaddingWidth) \
  do_var(uint,  GCCardSizeInBytes) \
  do_var(bool,  AlwaysSafeConstructors) \
  do_var(bool,  UseCondCardMark) \
  do_var(bool,  DoJVMTIVirtualThreadTransitions) \
  do_var(bool,  PreserveFramePointer) \
  do_var(intx,  StackReservedPages) \
  do_var(intx,  StackShadowPages) \
  do_var(bool,  UseTLAB) \
  do_var(bool,  ZeroTLAB) \
  do_var(bool,  UseAdler32Intrinsics) \
  do_var(bool,  UseAESCTRIntrinsics) \
  do_var(bool,  UseAESIntrinsics) \
  do_var(bool,  UseBASE64Intrinsics) \
  do_var(bool,  UseChaCha20Intrinsics) \
  do_var(bool,  UseCRC32CIntrinsics) \
  do_var(bool,  UseCRC32Intrinsics) \
  do_var(bool,  UseDilithiumIntrinsics) \
  do_var(bool,  UseGHASHIntrinsics) \
  do_var(bool,  UseIntPoly25519Intrinsics) \
  do_var(bool,  UseIntPolyP384Intrinsics) \
  do_var(bool,  UseKyberIntrinsics) \
  do_var(bool,  UseMD5Intrinsics) \
  do_var(bool,  UsePoly1305Intrinsics) \
  do_var(bool,  UseSecondarySupersTable) \
  do_var(bool,  UseSHA1Intrinsics) \
  do_var(bool,  UseSHA256Intrinsics) \
  do_var(bool,  UseSHA3Intrinsics) \
  do_var(bool,  UseSHA512Intrinsics) \
  do_var(bool,  UseIntPolyIntrinsics) \
  do_var(bool,  UseVectorizedHashCodeIntrinsic) \
  do_var(bool,  UseVectorizedMismatchIntrinsic) \
  do_var(bool,  VMContinuations) \
  do_var(bool,  VerifyOops) \
  do_var(bool,  CountCompiledCalls) \
  do_var(bool,  DTraceMethodProbes) \
  do_var(bool,  DTraceAllocProbes) \
  do_fun(int,   CompressedKlassPointers_shift,          CompressedKlassPointers::shift()) \
  do_fun(bool,  JavaAssertions_systemClassDefault,      JavaAssertions::systemClassDefault()) \
  do_fun(bool,  JavaAssertions_userClassDefault,        JavaAssertions::userClassDefault()) \
  do_fun(bool,  COOP_use_implicit_null_checks,          CompressedOops::use_implicit_null_checks()) \
  do_fun(size_t, os_vm_page_size,                       os::vm_page_size()) \
  do_fun(CollectedHeap::Name, Universe_heap_kind,       Universe::heap()->kind()) \
  // END

#if INCLUDE_ZGC
#define AOTCODECACHE_CONFIGS_ZGC_DO(do_var, do_fun) \
  do_fun(uintptr_t, ZAddressHeapBaseShift_for_VerifyOops, (UseZGC && VerifyOops) ? ZAddressHeapBaseShift : 0) \
  // END
#else
#define AOTCODECACHE_CONFIGS_ZGC_DO(do_var, do_fun)
#endif

#if INCLUDE_SHENANDOAHGC
#define AOTCODECACHE_CONFIGS_SHENANDOAHGC_DO(do_var, do_fun) \
  do_var(bool,  ExplicitGCInvokesConcurrent) \
  do_var(bool,  ShenandoahLoadRefBarrier) \
  do_var(bool,  ShenandoahSATBBarrier) \
  do_var(bool,  ShenandoahCloneBarrier) \
  do_var(bool,  ShenandoahCardBarrier) \
  // END
#else
#define AOTCODECACHE_CONFIGS_SHENANDOAHGC_DO(do_var, do_fun)
#endif

#ifdef COMPILER2
#define AOTCODECACHE_CONFIGS_COMPILER2_DO(do_var, do_fun) \
  do_var(intx,  ArrayOperationPartialInlineSize)        /* array copy stubs and nmethods */ \
  do_var(intx,  MaxVectorSize)                          /* array copy/fill stubs */ \
  do_var(bool,  UseMontgomeryMultiplyIntrinsic) \
  do_var(bool,  UseMontgomerySquareIntrinsic) \
  do_var(bool,  UseMulAddIntrinsic) \
  do_var(bool,  UseMultiplyToLenIntrinsic) \
  do_var(bool,  UseSquareToLenIntrinsic) \
  do_var(bool,  StackTraceInThrowable) \
  do_var(bool,  OmitStackTraceInFastThrow) \
  // END
#else
#define AOTCODECACHE_CONFIGS_COMPILER2_DO(do_var, do_fun)
#endif

#if defined(AARCH64) && !defined(ZERO)
#define AOTCODECACHE_CONFIGS_AARCH64_DO(do_var, do_fun) \
  do_var(intx,  BlockZeroingLowLimit)                   /* array fill stubs */ \
  do_var(intx,  PrefetchCopyIntervalInBytes)            /* array copy stubs */ \
  do_var(int,   SoftwarePrefetchHintDistance)           /* array fill stubs */ \
  do_var(bool,  UseBlockZeroing) \
  do_var(bool,  UseCryptoPmullForCRC32) \
  do_var(bool,  UseSecondarySupersCache) \
  do_var(bool,  UseSIMDForArrayEquals)                  /* array copy stubs and nmethods */ \
  do_var(bool,  UseSIMDForBigIntegerShiftIntrinsics) \
  do_var(bool,  UseSIMDForMemoryOps)                    /* array copy stubs and nmethods */ \
  do_var(bool,  UseSIMDForSHA3Intrinsic)                /* SHA3 stubs */  \
  do_var(bool,  UseSimpleArrayEquals) \
  do_fun(int,   VM_zva_length, UseBlockZeroing ? VM_Version::zva_length() : 0) \
  do_fun(int,   VM_dcache_line_size, VM_Version::dcache_line_size()) \
  do_fun(bool,  VM_use_rop_protection, VM_Version::use_rop_protection()) \
  /* changes the trap sites of C2 code */ \
  do_var(bool,  AvoidLosableStateAtTraps)               /* C2 nmethods */ \
  // END
#else
#define AOTCODECACHE_CONFIGS_AARCH64_DO(do_var, do_fun)
#endif

#if defined(X86) && !defined(ZERO)
#define AOTCODECACHE_CONFIGS_X86_DO(do_var, do_fun) \
  do_var(int,   AVX3Threshold)                          /* array copy stubs and nmethods */ \
  do_var(int,   CopyAVX3Threshold) \
  do_var(bool,  EnableX86ECoreOpts)                     /* nmethods */ \
  do_var(bool,  UseCountTrailingZerosInstruction) \
  /* changes the trap sites of C1 and C2 code */ \
  do_var(bool,  AvoidLosableStateAtTraps)               /* C1 and C2 nmethods */ \
  do_var(bool,  UseLibmIntrinsic) \
  do_var(bool,  UseSSE42Intrinsics) \
  do_var(bool,  CheckJNICalls) \
  // END
#else
#define AOTCODECACHE_CONFIGS_X86_DO(do_var, do_fun)
#endif

#if defined(RISCV64) && !defined(ZERO)
#define AOTCODECACHE_CONFIGS_RISCV_DO(do_var, do_fun) \
  do_var(intx,  BlockZeroingLowLimit)                   /* array clear nmethods */ \
  do_var(bool,  UseConservativeFence)                   /* fence encoding in stubs and nmethods */ \
  do_var(bool,  UseCtxFencei)                           /* method entry barrier stub */ \
  do_var(bool,  UseSecondarySupersCache)                /* secondary supers cache in nmethods */ \
  do_var(bool,  UseZabha)                               /* narrow cmpxchg selection in nmethods */ \
  do_var(bool,  UsePopCountInstruction)                 /* other platforms record it in CPU features */ \
  do_fun(int,   SatpMode,                               (int)VM_Version::satp_mode.value()) \
  // END
#else
#define AOTCODECACHE_CONFIGS_RISCV_DO(do_var, do_fun)
#endif

#define AOTCODECACHE_CONFIGS_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_GENERIC_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_ZGC_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_SHENANDOAHGC_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_COMPILER2_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_AARCH64_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_X86_DO(do_var, do_fun) \
  AOTCODECACHE_CONFIGS_RISCV_DO(do_var, do_fun) \
  // END

#define AOTCODECACHE_DECLARE_VAR(type, name) type _saved_ ## name;
#define AOTCODECACHE_DECLARE_FUN(type, name, func) type _saved_ ## name;

enum class DataKind: int {
  No_Data    = -1,
  Null       = 0,
  Klass      = 1,
  ArrayKlass = 2,
  Method     = 3,
  String     = 4,
  MH_Oop     = 5,
  Primitive  = 6, // primitive Class object
  SysLoader  = 7, // java_system_loader
  PlaLoader  = 8, // java_platform_loader
  MethodCnts = 9
};

struct AOTCodeEntryStats;

// The AOT code cache lives in two places: First, an AOTCache file that contains code
// also has a memory-mappable "ac region", which in turn contains mappable C data
// structures.  Second, a per-process, heap-allocated AOTCodeCache contains all the
// pointers and metadata required to properly read or write the mapped ac region.
// The AOTCodeCache object is always only using or dumping the region, never both.
//
// The region layout is described in detail below, near the field declarations.
// Most of the region is used read-only, but AOTCodeEntry state flags are updated.
// The region has very few relocatable pointers (unlike other AOT cache regions).
// Barring AOT cache load failure, the whole AOT cache lives forever (in the process).
// This makes the ac region a good place to keep immutable data that might be needed
// in the future, such as code, metadata, strings, and tables.
//
// Each code asset is described by an AOTCodeEntry block, with an offset to more data.
// That data is a pre-image of an AOT-compiled nmethod, not directly executable.
// It can be quickly copied into the JVM code heap and patched to make it executable.
// Some immutable, position-independent parts of the nmethod are kept in the ac region.
// These parts do not need to be copied.  They include scopes, dependencies, PC tables.
//
// General compatibility of the enclosing AOT archive is validated separately.
// After the AOTCodeCache is mapped, additional code-specific validation is done:
//  - Header::verify() checks the structural integrity of the AOT code cache
//  - Header::verify_config() checks CPU features and code-sensitive flags
//  - each entry lookup/load also checks flags (verify_c2_state, is_compilation_valid)
//
// Compiled code in the JVM depends on several environmental assumptions.
//  - clinit (state, order) - this is guarded in code (AP4) or before load (A1/A2/A4)
//  - constants (stable/final) - the JIT can just read and trust; AOT must always load
//  - native addresses/data - link via relocInfo; AOT sometimes needs a GOT indirection
//  - machine features - the JIT can just assume; AOT refuses to load mismatched code
//
// AOT and JIT use many of the same relocInfo features.  Some constants have to be
// AOT-compiled using extra indirection through a GOT-like table (AOTRuntimeConstants).
// While the JIT often compiles native constants straight into code, the AOT compiler
// needs to perform link-editing when installing code, for addresses which could not be
// determined when the AOT cache was dumped.  The AOTCodeAddressTable provides the
// mappings required when link-editing the installed AOT code.  One subtle disadvantage
// of AOT is that the size of the JVM code heap, and its placement relative to native C
// addresses, are hard to predict, so AOT code must prepare its call sites and external
// data references to handle the longest possible addressing distances.  A JIT can
// sometimes predict that a short call will be just fine, and avoid the overhead of a
// long call instruction sequence.
//
// In light of how JIT and AOT code work, here is the value of joining them together.
//
// Because the JIT always compiles with full knowledge of the present machine, and the
// most recent application code (classes) and behavior (clinit states, profiles), the
// JIT can usually produce better, faster code than an AOT compiler that must guess at
// future conditions on the same machine.  This is why AOT code does not replace JIT
// code.  Rather it allows the JIT to focus on the most important optimization tasks,
// while less performance sensitive parts of the application, which used to run in the
// interpreter or lower tiers, can run faster in high-tier AOT modes (AP4 and A4).
//
// Because AP4 executes clinit barriers like the interpreter, it can serve as a faster
// alternative to the interpreter.  This is why AP4 methods are loaded very eagerly at
// startup.  (Note that they are in their own array, ready to load ASAP.)  However, as
// soon as all the clinits required by an A4 method are done, the JVM prefers it to the
// AP4 method, since performing clinit barriers is expensive, even in optimized code.
// So the AP4 method is a win, but only until the corresponding A4 method is done
// waiting for the clinits it depends on.  (See the declaration of CompileTrainingData
// for a full discussion of how that waiting is managed.)
//
// After the A4 method is swapped in, there is still a mild performance penalty due to
// constants being loaded (instead of folded into other constants, which is normal
// business for the JIT).  To enable replacement of A4 methods by faster code, each A4
// method has an invocation counter (like a T2/T3 method).  When that invocation counter
// reaches a level similar to what was seen in the training run (before the training
// run JIT compiled a T4 method), the JVM launches a JIT task to recompile the A4
// method with a fresh T4 method.  When that JIT task is done, calls to the T4 method
// run at full speed.
//
// Because there was less reliance on the interpreter during startup, and because the
// JIT didn't have to work so hard to speed startup (since AOT code filled the gap),
// the JIT can get right to work on the methods that need the most attention.
//
class AOTCodeCache : public CHeapObj<mtCode> {
  friend class AOTMapLogger;

// Classes used to describe AOT code cache.
protected:
  class Config {
    AOTCODECACHE_CONFIGS_DO(AOTCODECACHE_DECLARE_VAR, AOTCODECACHE_DECLARE_FUN)

    // Special configs that cannot be checked with macros
    address _compressedOopBase;
    int     _compressedOopShift;
    address _compressedKlassBase;
    size_t  _codeCacheSize;

#if defined(X86) && !defined(ZERO)
    bool _useUnalignedLoadStores;
#endif

#if (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)
    bool _avoidUnalignedAccesses;
#endif

#if defined(RISCV64) && defined(COMPILER2)
    bool _alignVector;
#endif

#ifdef COMPILER2
    bool _reduceInitialCardMarks;
    uint _c2_ea_state;
#endif

    uint _jvmti_state;
  public:
    void record();
    void print_on(outputStream* st, bool actual_jvm_setting) const;
    void log_settings() const;
    bool verify() const;

#ifdef COMPILER2
    bool reduce_initial_cm() const { return _reduceInitialCardMarks; }
    uint c2_ea_state() const { return _c2_ea_state; }
#endif
    uint jvmti_state() const { return _jvmti_state; }
  };

  // Header of the "ac" region within the AOT cache.
  class Header : public CHeapObj<mtCode> {
  private:
    enum {
      // Bump this number in JDK releases where AOT code layout
      // had major changes.
      // No need to update the version for minor layout changes.
      // FileMapInfo::init_from_file() uses jvm_ident to reject
      // AOT cache generated by different VM build.
      AOT_CODE_VERSION = 3
    };
    uint   _version;         // AOT code version (should match when reading code cache)
    uint   _cache_size;      // cache size in bytes
    uint   _preload_entries_count; // entries for pre-loading code
    uint   _preload_entries_offset;
    uint   _preload_table_offset;  // offset of table for looking up an preload entry
    uint   _entries_count;   // number of recorded entries
    uint   _entries_offset;  // offset of AOTCodeEntry array describing entries
    uint   _search_table_offset; // offset of table for looking up an AOTCodeEntry
    uint   _strings_count;   // number of recorded C strings
    uint   _strings_offset;  // offset to recorded C strings
    uint   _adapters_count;
    uint   _shared_blobs_count;
    uint   _stubgen_blobs_count;
    uint   _C1_blobs_count;
    uint   _C2_blobs_count;
    uint   _extrs2_length;      // recorded in init_extrs2()
    uint   _final_extrs_length; // final external addresses count

    Config _config; // must be the last element as there is trailing data stored immediately after Config

    bool contains(uint offset, uint size) const {
      return offset <= _cache_size && size <= (_cache_size - offset);
    }

  public:
    void init(uint cache_size,
              uint preload_entries_count, uint preload_entries_offset,
              uint preload_table_offset,
              uint entries_count,         uint entries_offset,
              uint search_table_offset,
              uint strings_count,         uint strings_offset,
              uint adapters_count,        uint shared_blobs_count,
              uint stubgen_blobs_count,
              uint C1_blobs_count,        uint C2_blobs_count,
              uint extrs2_length,         uint final_extrs_length) {
      _version                = AOT_CODE_VERSION;
      _cache_size             = cache_size;
      _preload_entries_count  = preload_entries_count;
      _preload_entries_offset = preload_entries_offset;
      _preload_table_offset   = preload_table_offset;
      _entries_count          = entries_count;
      _entries_offset         = entries_offset;
      _search_table_offset    = search_table_offset;
      _strings_count          = strings_count;
      _strings_offset         = strings_offset;
      _adapters_count         = adapters_count;
      _shared_blobs_count     = shared_blobs_count;
      _stubgen_blobs_count    = stubgen_blobs_count;
      _C1_blobs_count         = C1_blobs_count;
      _C2_blobs_count         = C2_blobs_count;
      _extrs2_length          = extrs2_length;
      _final_extrs_length     = final_extrs_length;

      _config.record();
    }

    uint cache_size()     const { return _cache_size; }
    uint preload_entries_count()  const { return _preload_entries_count; }
    uint preload_entries_offset() const { return _preload_entries_offset; }
    uint preload_table_offset()   const { return _preload_table_offset; }
    uint entries_count()  const { return _entries_count; }
    uint entries_offset() const { return _entries_offset; }
    uint strings_count()  const { return _strings_count; }
    uint strings_offset() const { return _strings_offset; }
    uint search_table_offset() const { return _search_table_offset; }
    uint adapters_count() const { return _adapters_count; }
    uint stubgen_blobs_count()   const { return _stubgen_blobs_count; }
    uint shared_blobs_count()    const { return _shared_blobs_count; }
    uint C1_blobs_count() const { return _C1_blobs_count; }
    uint C2_blobs_count() const { return _C2_blobs_count; }
    uint extrs2_length()  const { return _extrs2_length; }
    uint final_extrs_length() const { return _final_extrs_length; }
    uint nmethods_count() const { return _preload_entries_count
                                         + _entries_count
                                         - _stubgen_blobs_count
                                         - _shared_blobs_count
                                         - _C1_blobs_count
                                         - _C2_blobs_count
                                         - _adapters_count; }
    void print_cpu_features(outputStream* st, bool actual_jvm_setting) const;
    void log_cpu_features() const;
#ifdef COMPILER2
    bool verify_c2_state() const;
#endif
    bool verify_jvmti_state(ciEnv* env) const;
    bool verify_cpu_features(AOTCodeCache* cache) const;
    bool verify(uint load_size)  const;
    size_t verify_section(uint offset,
                          uint count,
                          size_t unit_size,
                          size_t low_limit,
                          const char* section_name) const;
    bool verify_config(AOTCodeCache* cache) const { // Called after Universe initialized
      log_cpu_features();
      _config.log_settings();
      // check CPU features before checking flags that may be
      // auto-configured in response to them
      if (!verify_cpu_features(cache)) {
        return false;
      }
      return _config.verify();
    }
  };

// Continue with AOTCodeCache class definition.
private:
  Header* _load_header;
  char*   _load_buffer;    // Aligned buffer for loading AOT code
  char*   _store_buffer;   // Aligned buffer for storing AOT code
  char*   _C_store_buffer; // Original unaligned buffer

  uint   _write_position;  // Position in _store_buffer
  uint   _load_size;       // Used when reading cache
  uint   _store_size;      // Used when writing cache
  bool   _for_use;         // AOT cache is open for using AOT code
  bool   _for_dump;        // AOT cache is open for dumping AOT code
  bool   _failed;          // Failed read/write to/from cache (cache is broken?)
  bool   _lookup_failed;   // Failed to lookup for info (skip only this code load)

  AOTCodeAddressTable* _table;

  // What's in the AOT cache "ac" region?  (It's what this object indexes.)
  //
  // The first read is of a CDS-style size/pointer handle to the ac region.
  // CachedCodeDirectory { uint ac_size; char* ac_data; }
  // After this, the @N values are relative to ac_data.
  // It might be right after the CachedCodeDirectory.  It might be far away.
  //
  // @0: Header (all the fixed fields that size and place objects in the ac region.
  // See AOTCodeCache::Header::verify for a detailed walk through what follows.
  //
  // @preload_entries_offset: AOTCodeEntry[preload_entries_count] "preload" AP4 code
  // Sorted by compile_id (from the training run).
  // Queued for load at startup, in that order (see preload_aot_code).
  // See AOTCodePreload{Start,Stop} if bisection debugging needed.
  //
  // @(preload_entries[0]._offset):  nmethod preimage for preload entry #0
  // @(preload_entries[1]._offset):  nmethod preimage for preload entry #1
  // ...
  //
  // @preload_table_offset: uint[preload_entries_count] index, sorted by id.
  // The id matches AOTCodeEntry::_id. The index point into the preload entries array.
  //
  // @entries_offset: AOTCodeEntry[entries_count] other code (A1/A2/A4/stub/adapter)
  // Main (non-preload) code array, presented in dump order (arbitrary).
  //
  // @(entries[0]._offset):  preimage for main entry #0 (nmethod, blob, etc.)
  // @(entries[1]._offset):  preimage for main entry #1
  // ...
  //
  // @search_table_offset: uint[entries_count][2]  id/index pairs, sorted by id
  // The id matches AOTCodeEntry::_id.  The index point into the entries array.
  // If several entries for one id, use local linear search.
  //
  // @strings_offset: uint[strings_count]  length of each C string, in recording order
  // @strings_offset+4*strings_count: each string, in recording order
  // This is not indexed; it is linearly processed at startup into _cached_C_strings.
  // The AOTCodeAddressTable provides access to them.
  //
  // _table: AOTCodeAddressTable (in C heap)
  // This table contains all the extrs, stubs, C strings, organized in heap arrays.
  //
  // compiled code also refers to oops and metadata, not accessed here.
  // They are stored in other parts of the AOT cache, found via AOTCacheAccess.

  // The following items are used for reading and writing the AOT cache.
  AOTCodeEntry* _load_entries;   // Used when reading cache @entries_offset
  uint*         _search_entries; // sorted by ID table [id, index] @search_table_offset
  AOTCodeEntry* _store_entries;  // Used when writing cache
  uint          _store_entries_cnt; // total entries count
  uint          _store_nmethod_cnt; // total nmethod count

  // These guys can stash data to help log messages in the APH.  Move to the writer obj?
  uint _compile_id;
  uint _comp_level;
  uint compile_id() const { return _compile_id; }
  uint comp_level() const { return _comp_level; }

  ReservedSpace _reserved_space; // Reserved space to map AOT code cache

  static AOTCodeCache* open_for_use();
  static AOTCodeCache* open_for_dump();

  bool set_write_position(uint pos);
  bool align_write();
  bool align_write_int();
  bool align_write_bytes(uint alignment);
  address reserve_bytes(uint nbytes);
  bool write_bytes(const void* buffer, uint nbytes);
  bool write_int(const int val);
  bool write_kind(DataKind kind) {
    return write_int(static_cast<int>(kind));
  }
  Header* load_header() const { return _load_header; }
  const char* addr(uint offset) const { return _load_buffer + offset; }
  static AOTCodeAddressTable* addr_table() {
    return is_on() && (cache()->_table != nullptr) ? cache()->_table : nullptr;
  }

  void set_lookup_failed()     { _lookup_failed = true; }
  void clear_lookup_failed()   { _lookup_failed = false; }
  bool lookup_failed()   const { return _lookup_failed; }

  void add_stub_entry(EntryId entry_id, address entry) NOT_CDS_RETURN;

  ~AOTCodeCache();

public:
  AOTCodeCache(bool is_dumping, bool is_using);

  const char* cache_buffer() const { return _load_buffer; }

  // Use atomic access to _failed field.
  bool failed() const;
  void set_failed();

  static bool is_address_in_aot_cache(address p) NOT_CDS_RETURN_(false);
  static uint max_aot_code_size();

  uint load_size() const { return _load_size; }
  uint write_position() const { return _write_position; }

  static void init_C_strings_caching();
  bool load_strings();
  int store_strings();

  static void set_shared_stubs_complete() NOT_CDS_RETURN;
  static void set_c1_stubs_complete() NOT_CDS_RETURN ;
  static void set_c2_stubs_complete() NOT_CDS_RETURN;
  static void set_stubgen_stubs_complete() NOT_CDS_RETURN;

  void add_stub_entries(StubId stub_id, address start, GrowableArray<address> *entries = nullptr, int offset = -1) NOT_CDS_RETURN;

  address address_for_C_string(int idx) const { return _table->address_for_C_string(idx); }
  address address_for_id(int id) const { return _table->address_for_id(id); }

  bool for_use()  const { return _for_use  && !failed(); }
  bool for_dump() const { return _for_dump && !failed(); }

  AOTCodeEntry* add_entry() {
    _store_entries_cnt++;
    _store_entries -= 1;
    return _store_entries;
  }
  void preload_aot_code(TRAPS);

  void set_load_entries();
  bool verify_nmethod_entry(AOTCodeEntry* entry, uint id, uint low_bound, uint high_bound);
  AOTCodeEntry* find_entry(AOTCodeEntry::Kind kind, uint id, uint comp_level = 0);
  AOTCodeEntry* search_entry(AOTCodeEntry::Kind kind, uint id, uint comp_level);
  AOTCodeEntry* find_preload_entry(uint method_id);
  void invalidate_entry(AOTCodeEntry* entry);

  static uint get_jvmti_state();

  bool finish_write();

  void log_stats_on_exit(AOTCodeEntryStats& stats);

  bool write_klass(Klass* klass);
  bool write_array_klass(ArrayKlass* klass);
  bool write_method(Method* method);
  bool write_fingerprint(Method* method);

  bool write_relocations(CodeBlob& code_blob, RelocIterator& iter,
                         bool assert_for_unknown_external_address,
                         GrowableArray<Handle>* oop_list = nullptr,
                         GrowableArray<Metadata*>* metadata_list = nullptr);

  bool write_oop_map_set(CodeBlob& cb);
  bool write_nmethod_reloc_immediates(GrowableArray<Handle>& oop_list, GrowableArray<Metadata*>& metadata_list);

  bool write_oop(jobject& jo);
  bool write_oop(oop obj);
  bool write_metadata(Metadata* m);
  bool write_oops(nmethod* nm);
  bool write_metadata(nmethod* nm);
  bool write_stub_data(CodeBlob& blob, AOTStubData* stub_data, uint* stubs_offset = nullptr);

#ifndef PRODUCT
  bool write_asm_remarks(AsmRemarks& asm_remarks, GrowableArray<const char*>& remarks, GrowableArray<uint>& remarks_len, uint* size);
  bool write_dbg_strings(DbgStrings& dbg_strings, GrowableArray<const char*>& strings, GrowableArray<uint>&strings_len, uint* size);
  bool write_asm_rem_and_dbg_str(AsmRemarks& asm_remarks, DbgStrings& dbg_strings);
#endif // PRODUCT

private:
  // internal private API to save and restore blobs
  static bool store_code_blob(CodeBlob& blob,
                              AOTCodeEntry::Kind entry_kind,
                              uint id,
                              const char* name,
                              AOTStubData* stub_data,
                              CodeBuffer* code_buffer) NOT_CDS_RETURN_(false);

  static CodeBlob* load_code_blob(AOTCodeEntry::Kind kind,
                                  uint id,
                                  const char* name,
                                  AOTStubData* stub_data) NOT_CDS_RETURN_(nullptr);

  AOTCodeEntry* write_nmethod(nmethod* nm, GrowableArray<ciMethod*>* java_callees, bool for_preload);

public:
  // save and restore API for adapters
  static bool store_adapter(CodeBlob& blob, uint id, const char* name) NOT_CDS_RETURN_(false);

  static CodeBlob* load_adapter(uint id, const char* name) NOT_CDS_RETURN_(nullptr);

  // save and restore for single-stub blobs
  static bool store_code_blob(CodeBlob& blob, AOTCodeEntry::Kind entry_kind,
                              BlobId id) NOT_CDS_RETURN_(false);

  static CodeBlob* load_code_blob(AOTCodeEntry::Kind kind, BlobId id) NOT_CDS_RETURN_(nullptr);

  // save and restore for multi-stub blobs - for use by class StubGenerator
  static bool store_multi_stub_blob(CodeBlob& blob, BlobId id, AOTStubData* stub_data,
                                    CodeBuffer *code_buffer) NOT_CDS_RETURN_(false);

  static CodeBlob* load_multi_stub_blob(BlobId id, AOTStubData* stub_data) NOT_CDS_RETURN_(nullptr);

  // save and restore API nmethods
  static AOTCodeEntry* store_nmethod(nmethod* nm, GrowableArray<ciMethod*>* java_callees,
                                     AbstractCompiler* compiler, bool for_preload) NOT_CDS_RETURN_(nullptr);

  static bool load_nmethod(ciEnv* env, ciMethod* target, int entry_bci, AbstractCompiler* compiler) NOT_CDS_RETURN_(false);

  static void publish_external_addresses(GrowableArray<address>& addresses) NOT_CDS_RETURN;
  // publish all entries for a code blob in code cache address table
  static void publish_stub_addresses(CodeBlob &code_blob, BlobId id, AOTStubData *stub_data) NOT_CDS_RETURN;

  static uint store_nmethod_cnt() {
    if (is_on()) {
      return cache()->_store_nmethod_cnt;
    }
    return 0;
  }

// Static access

private:
  static AOTCodeCache* _cache;
  DEBUG_ONLY( static bool _passed_init2; )

  static bool open_cache(bool is_dumping, bool is_using);

  bool verify_config_on_use() {
    if (for_use()) {
      return _load_header->verify_config(this);
    }
    return true;
  }
public:
  // marker used where an address offset needs to be stored for later
  // retrieval and the address turns out to be null
  static const uint NULL_ADDRESS_MARKER = UINT_MAX;

  static AOTCodeCache* cache() { assert(_passed_init2, "Too early to ask"); return _cache; }
  static void initialize() NOT_CDS_RETURN;
  static void init2() NOT_CDS_RETURN;
  static void init3() NOT_CDS_RETURN;
  static bool dump() NOT_CDS_RETURN_(false);
  static bool is_code_load_thread_on() NOT_CDS_RETURN_(false);
  static bool is_on() CDS_ONLY({ return cache() != nullptr; }) NOT_CDS_RETURN_(false);
  static bool is_on_for_use()  CDS_ONLY({ return is_on() && _cache->for_use(); }) NOT_CDS_RETURN_(false);
  static bool is_on_for_dump() CDS_ONLY({ return is_on() && _cache->for_dump(); }) NOT_CDS_RETURN_(false);
  static bool is_dumping_code() NOT_CDS_RETURN_(false);
  static bool is_dumping_stub() NOT_CDS_RETURN_(false);
  static bool is_dumping_adapter() NOT_CDS_RETURN_(false);
  static bool is_using_code() NOT_CDS_RETURN_(false);
  static bool is_using_stub() NOT_CDS_RETURN_(false);
  static bool is_using_adapter() NOT_CDS_RETURN_(false);
  static void enable_caching() NOT_CDS_RETURN;
  static void disable_caching() NOT_CDS_RETURN;
  static bool is_caching_enabled() NOT_CDS_RETURN_(false);
  static bool verify_jvmti_state(ciEnv* env) NOT_CDS_RETURN_(true);

  //Helper for logging
  static const char* get_kind_name(AOTCodeEntry::Kind kind);

  // It is used before AOTCodeCache is initialized.
  static bool maybe_dumping_code() NOT_CDS_RETURN_(false);

  static void invalidate(AOTCodeEntry* entry) NOT_CDS_RETURN;
  static bool skip_aot_code(uint comp_level) NOT_CDS_RETURN_(true);
  static AOTCodeEntry* find_code_entry(const methodHandle& method, uint comp_level) NOT_CDS_RETURN_(nullptr);
  static void preload_code(JavaThread* thread) NOT_CDS_RETURN;

  static const char* add_C_string(const char* str) NOT_CDS_RETURN_(str);

  static void print_on(outputStream* st) NOT_CDS_RETURN;
  static void print_statistics_on(outputStream* st) NOT_CDS_RETURN;
  static void print_timers_on(outputStream* st) NOT_CDS_RETURN;

  typedef void (*embedded_stub_func)(intptr_t pointer, uint size, uint stub_id, const char* stub_name, uint entry_id) ;
  void iterate_embedded_stubs(const AOTCodeEntry* entry, embedded_stub_func func);
};

// Control block for loading a single AOTCodeEntry asset from the "ac" region
// into the code cache.  We use a few JIT-like worker threads to do this work,
// so loading is done concurrently.  Each AOTCodeEntry is processed as its own
// sequential task within a worker thread, using the reader's position cursor.
// Loading copies code from the "ac" region, and also fixes up pointers used by
// the code, including reloc-info and oops and metadata arrays.
class AOTCodeReader {
private:
  AOTCodeCache*  _cache;
  AOTCodeEntry*  _entry;
  address        _entry_buffer; // AOT code buffer for this entry
  uint  _read_position;         // Position in _entry_buffer
  uint  _read_limit;            // for bound checks
  uint  read_position() const { return _read_position; }

  // convenience method to convert offset in AOTCodeEntry data to its address
  address addr(uint offset) const {
    assert(offset <= _read_limit, "%u > %u ", offset, _read_limit);
    return _entry_buffer + offset;
  }
  address position_addr() const { return addr(_read_position); }
  bool get_set_read_position(address* pos, uint nbytes);
  bool update_read_position(uint nbytes);
  bool align_read_position(uint alignment);
  bool read_int(int* val);
  bool read_kind(DataKind* kind) {
    return read_int(reinterpret_cast<int*>(kind));
  }
  bool is_valid_count(int count) {
    return count >= 0 && static_cast<uint>(count) <= (_read_limit - _read_position) / sizeof(uint);
  }

  uint _compile_id;
  uint _comp_level;
  uint compile_id() const { return _compile_id; }
  uint comp_level() const { return _comp_level; }

  // Values used by restore(code_blob).
  // They should be set before calling it.
  AOTCodeEntry::Kind  _entry_kind;
  int                 _id;
  AOTStubData*        _stub_data;

  const char*         _name;
  int                 _reloc_count;
  address             _reloc_data;
  ImmutableOopMapSet* _oop_maps;
  address             _immutable_data;

  int                 _cached_stub_data_count;
  uint*               _cached_stub_data; // uint[] array

  int                 _id_for_reloc_count;
  uint*               _id_for_reloc;

#ifndef PRODUCT
  struct AsmRemData {
    uint offset;     // remark's offset in code
    uint str_offset; // string's offset in code's entry
    uint str_len;    // string's len for bound check
  };

  struct DbgStrData {
    uint str_offset; // string's offset in code's entry
    uint str_len;    // string's len for bound check
  };

  int                 _asm_remarks_count;
  AsmRemData*         _asm_remarks_data;
  const char**        _asm_remarks_strings;

  int                 _dbg_strings_count;
  DbgStrData*         _dbg_strings_data;
  const char**        _dbg_strings;
#endif

  GrowableArray<Handle>*    _oop_list;
  GrowableArray<Metadata*>* _metadata_list;
  GrowableArray<Handle>*    _reloc_imm_oop_list;
  GrowableArray<Metadata*>* _reloc_imm_metadata_list;

  const char* _failure;  // Failed to lookup for info (skip only this code load)
  void set_lookup_failed(const char* failure) { _failure = failure; }

  Klass* read_klass();
  Klass* read_array_klass(JavaThread* thread);
  Method* read_method();
  bool verify_fingerprint(Method* method);

  oop read_oop(JavaThread* thread);
  Metadata* read_metadata(JavaThread* thread);

  bool read_oop_metadata_list(JavaThread* thread, GrowableArray<Handle> &oop_list, GrowableArray<Metadata*> &metadata_list, OopRecorder* oop_recorder);

  ImmutableOopMapSet* read_oop_map_set();
  void read_stub_data(CodeBlob* code_blob, AOTStubData *stub_data);

  void read_relocations(CodeBlob* code_blob, RelocIterator& iter,
                        GrowableArray<Handle>* oop_list = nullptr,
                        GrowableArray<Metadata*>* metadata_list = nullptr);

#ifndef PRODUCT
  void restore_asm_remarks(AsmRemarks& asm_remarks);
  void restore_dbg_strings(DbgStrings& dbg_strings);
  bool read_asm_rem_and_dbg_str();
#endif // PRODUCT

public:
  AOTCodeReader(AOTCodeCache* cache, AOTCodeEntry* entry, CompileTask* task);

  bool compile_nmethod(ciEnv* env, ciMethod* target, AbstractCompiler* compiler);

  CodeBlob* compile_code_blob(const char* name, AOTCodeEntry::Kind entry_kind, int id, AOTStubData* stub_data = nullptr);

  void restore(CodeBlob* code_blob);

  bool lookup_failed() const { return _failure != nullptr; }
  const char* lookup_failure() const { return _failure; }
};

// code cache internal runtime constants area used by AOT code
class AOTRuntimeConstants {
 friend class AOTCodeCache;
 private:
  address _card_table_base;
  uint    _grain_shift;
  address _cset_base;
  uintptr_t _verify_oop_mask;
  uintptr_t _verify_oop_bits;

  static address _field_addresses_list[];
  static AOTRuntimeConstants _aot_runtime_constants;
  // private constructor for unique singleton
  AOTRuntimeConstants() { }
  // private for use by friend class AOTCodeCache
  static void initialize_from_runtime();
 public:
#if INCLUDE_CDS
  static bool contains(address adr) {
    address base = (address)&_aot_runtime_constants;
    address hi = base + sizeof(AOTRuntimeConstants);
    return (base <= adr && adr < hi);
  }
  static address card_table_base_address();
  static address grain_shift_address() { return (address)&_aot_runtime_constants._grain_shift; }
  static address cset_base_address() { return (address)&_aot_runtime_constants._cset_base; }
  static address verify_oop_mask_address() { return (address)&_aot_runtime_constants._verify_oop_mask; }
  static address verify_oop_bits_address() { return (address)&_aot_runtime_constants._verify_oop_bits; }
  static address* field_addresses_list() {
    return _field_addresses_list;
  }
#else
  static bool contains(address adr)        { return false; }
  static address card_table_base_address() { return nullptr; }
  static address grain_shift_address()     { return nullptr; }
  static address cset_base_address()       { return nullptr; }
  static address verify_oop_mask_address() { return nullptr; }
  static address verify_oop_bits_address() { return nullptr; }
  static address* field_addresses_list()   { return nullptr; }
#endif
};

#endif // SHARE_CODE_AOTCODECACHE_HPP
