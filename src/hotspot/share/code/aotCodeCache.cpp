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


#include "asm/macroAssembler.hpp"
#include "cds/aotCacheAccess.hpp"
#include "cds/aotCompressedPointers.hpp"
#include "cds/aotLogging.hpp"
#include "cds/aotMetaspace.hpp"
#include "cds/cds_globals.hpp"
#include "cds/cdsConfig.hpp"
#include "ci/ciEnv.hpp"
#include "ci/ciMethod.hpp"
#include "ci/ciUtilities.inline.hpp"
#include "classfile/javaAssertions.hpp"
#include "classfile/systemDictionary.hpp"
#include "code/aotCodeCache.hpp"
#include "code/codeBlob.hpp"
#include "code/codeCache.hpp"
#include "code/nativeInst.hpp"
#include "code/oopRecorder.inline.hpp"
#include "code/relocInfo.hpp"
#include "compiler/abstractCompiler.hpp"
#include "compiler/compilationPolicy.hpp"
#include "compiler/compileBroker.hpp"
#include "compiler/compilerDefinitions.inline.hpp"
#include "compiler/compileTask.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "gc/shared/barrierSetNMethod.hpp"
#include "gc/shared/cardTableBarrierSet.hpp"
#include "gc/shared/gcConfig.hpp"
#include "logging/logStream.hpp"
#include "memory/memoryReserver.hpp"
#include "memory/universe.hpp"
#include "oops/flatArrayKlass.hpp"
#include "oops/klass.inline.hpp"
#include "oops/method.inline.hpp"
#include "prims/jvmtiThreadState.hpp"
#include "prims/upcallLinker.hpp"
#include "runtime/atomicAccess.hpp"
#include "runtime/deoptimization.hpp"
#include "runtime/flags/flagSetting.hpp"
#include "runtime/globals_extension.hpp"
#include "runtime/handles.inline.hpp"
#include "runtime/icache.hpp"
#include "runtime/java.hpp"
#include "runtime/jniHandles.inline.hpp"
#include "runtime/mountUnmountDisabler.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/objectMonitorTable.hpp"
#include "runtime/os.inline.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubCodeGenerator.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/threadIdentifier.hpp"
#include "runtime/timerTrace.hpp"
#include "utilities/copy.hpp"
#include "utilities/ostream.hpp"
#include "utilities/quickSort.hpp"
#ifdef COMPILER1
#include "c1/c1_Runtime1.hpp"
#include "gc/g1/c1/g1BarrierSetC1.hpp"
#include "gc/shared/c1/barrierSetC1.hpp"
#if INCLUDE_SHENANDOAHGC
#include "gc/shenandoah/c1/shenandoahBarrierSetC1.hpp"
#endif // INCLUDE_SHENANDOAHGC
#include "gc/z/c1/zBarrierSetC1.hpp"
#endif // COMPILER1
#ifdef COMPILER2
#include "opto/c2_MacroAssembler.hpp"
#include "opto/parse.hpp"
#include "opto/runtime.hpp"
#endif
#if INCLUDE_JFR
#include "jfr/support/jfrIntrinsics.hpp"
#endif
#if INCLUDE_G1GC
#include "gc/g1/g1BarrierSetRuntime.hpp"
#include "gc/g1/g1HeapRegion.hpp"
#endif
#if INCLUDE_SHENANDOAHGC
#include "gc/shenandoah/shenandoahHeapRegion.hpp"
#include "gc/shenandoah/shenandoahRuntime.hpp"
#endif
#if INCLUDE_ZGC
#include "gc/z/zBarrierSetRuntime.hpp"
#endif
#if defined(X86) && !defined(ZERO)
#include "rdtsc_x86.hpp"
#endif

#include <errno.h>
#include <sys/stat.h>

const char* aot_code_entry_kind_name[] = {
#define DECL_KIND_STRING(kind) XSTR(kind),
  DO_AOTCODEENTRY_KIND(DECL_KIND_STRING)
#undef DECL_KIND_STRING
};

// Used when logging, we need the human-readable name
const char* AOTCodeCache::get_kind_name(const AOTCodeEntry::Kind kind) {
  return aot_code_entry_kind_name[kind];
}

// Stream to printing AOTCodeCache loading failure.
// Print to error channel when -XX:AOTMode is set to "on"
static LogStream& load_failure_log() {
  static LogStream err_stream(LogLevel::Error, LogTagSetMapping<LOG_TAGS(aot, codecache, init)>::tagset());
  static LogStream inf_stream(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot, codecache, init)>::tagset());
  if (RequireSharedSpaces || AbortVMOnAOTCodeFailure) {
    return err_stream;
  } else {
    static LogStream aot_stream(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot)>::tagset());
    return inf_stream.is_enabled() ? inf_stream : aot_stream;
  }
}

// Stream to print AOT code loading info
static LogStream& load_info_log() {
  static LogStream  log_aot(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot)>::tagset());
  static LogStream log_init(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot, codecache, init)>::tagset());
  return log_init.is_enabled() ? log_init : log_aot;
}

static elapsedTimer _t_totalLoad;
static elapsedTimer _t_totalPreload;
static elapsedTimer _t_totalRegister;
static elapsedTimer _t_totalFind;
static elapsedTimer _t_totalStore;

static bool enable_timers() {
  return CITime || log_is_enabled(Info, aot, codecache, stats);
}

// Report AOT code cache failure and exit VM
// if (AOTMode is `on` and AbortVMOnAOTCodeFailure is default)
//     or AbortVMOnAOTCodeFailure is `true`.
//
// Note, specifying -XX:-AbortVMOnAOTCodeFailure on command line
// will prevent aborting VM when AOTMode is `on`. It is used for testing.

static void report_load_failure() {
  bool abort_vm = AbortVMOnAOTCodeFailure ||
                  (FLAG_IS_DEFAULT(AbortVMOnAOTCodeFailure) && RequireSharedSpaces);
  if (abort_vm) {
    vm_exit_during_initialization("Unable to use AOT Code Cache.", nullptr);
  }
  load_failure_log().print_cr("Unable to use AOT Code Cache");
  AOTCodeCache::disable_caching();
}

static void report_store_failure() {
  if (AbortVMOnAOTCodeFailure) {
    tty->print_cr("Unable to create AOT Code Cache");
    vm_abort(false);
  }
  log_error(aot, codecache, exit)("Unable to create AOT Code Cache");
  AOTCodeCache::disable_caching();
}

// The sequence of AOT code caching flags and parameters settings.
//
// 1. The initial AOT code caching flags setting is done
// during call to CDSConfig::check_vm_args_consistency().
//
// 2. The earliest AOT code state check done in compilationPolicy_init()
// where we set number of compiler threads for AOT assembly phase.
//
// 3. We determine presence of AOT code in AOT Cache in
// AOTMetaspace::get_aot_code_region_size() which is called
// after compilationPolicy_init() but before codeCache_init().
//
// 4. AOTCodeCache::initialize() is called during universe_init()
// and does final AOT state and flags settings.
//
// 5. AOTCodeCache::init2() is called after universe_init()
// when all GC settings are finalized. AOT code cache is
// verified and AOTCodeAddressTable is populated by
// external addresses.
//
// 6. AOTCodeCache::init3() is called just before
// continuation_stubs_init() to add more addresses
// to AOTCodeAddressTable to be used by these stubs.

// Next methods determine which action we do with AOT code depending
// on phase of AOT process: assembly or production.

bool AOTCodeCache::is_dumping_adapter() {
  return AOTAdapterCaching && is_on_for_dump();
}

bool AOTCodeCache::is_using_adapter()   {
  return AOTAdapterCaching && is_on_for_use();
}

bool AOTCodeCache::is_dumping_stub() {
  return AOTStubCaching && is_on_for_dump();
}

bool AOTCodeCache::is_using_stub()   {
  return AOTStubCaching && is_on_for_use();
}

bool AOTCodeCache::is_dumping_code() {
  return AOTCodeCaching && is_on_for_dump();
}

bool AOTCodeCache::is_using_code() {
  return AOTCodeCaching && is_on_for_use();
}

// This is used before AOTCodeCache is initialized
// but after AOT (CDS) Cache flags consistency is checked.
bool AOTCodeCache::maybe_dumping_code() {
  return AOTCodeCaching && CDSConfig::is_dumping_aot_cache();
}

// Next methods could be called regardless of AOT code cache status.
// Initially they are called during AOT flags parsing and finalized
// in AOTCodeCache::initialize().
void AOTCodeCache::enable_caching() {
#if defined(ZERO) || !(defined(AMD64) || defined(AARCH64) || defined(RISCV64))
  load_info_log().print_cr("AOT Code Cache is not supported on this platform");
  disable_caching();
#else
  FLAG_SET_ERGO_IF_DEFAULT(AOTCodeCaching, true);
  FLAG_SET_ERGO_IF_DEFAULT(AOTStubCaching, true);
  FLAG_SET_ERGO_IF_DEFAULT(AOTAdapterCaching, true);
#endif
}

void AOTCodeCache::disable_caching() {
  FLAG_SET_ERGO(AOTCodeCaching, false);
  FLAG_SET_ERGO(AOTStubCaching, false);
  FLAG_SET_ERGO(AOTAdapterCaching, false);
}

bool AOTCodeCache::is_caching_enabled() {
  return AOTCodeCaching || AOTStubCaching || AOTAdapterCaching;
}

static uint32_t encode_id(AOTCodeEntry::Kind kind, int id) {
  assert(AOTCodeEntry::is_valid_entry_kind(kind), "invalid AOTCodeEntry kind %d", (int)kind);
  // There can be a conflict of id between an Adapter and *Blob, but that should not cause any functional issue
  // becasue both id and kind are used to find an entry, and that combination should be unique
  if (kind == AOTCodeEntry::Adapter) {
    return id;
  } else if (kind == AOTCodeEntry::SharedBlob) {
    assert(StubInfo::is_shared(static_cast<BlobId>(id)), "not a shared blob id %d", id);
    return id;
  } else if (kind == AOTCodeEntry::C1Blob) {
    assert(StubInfo::is_c1(static_cast<BlobId>(id)), "not a c1 blob id %d", id);
    return id;
  } else if (kind == AOTCodeEntry::C2Blob) {
    assert(StubInfo::is_c2(static_cast<BlobId>(id)), "not a c2 blob id %d", id);
    return id;
  } else {
    // kind must be AOTCodeEntry::StubGenBlob
    assert(StubInfo::is_stubgen(static_cast<BlobId>(id)), "not a stubgen blob id %d", id);
    return id;
  }
}

static uint _max_aot_code_size = 0;
uint AOTCodeCache::max_aot_code_size() {
  return _max_aot_code_size;
}

bool AOTCodeCache::is_code_load_thread_on() {
  return AOTCodeCaching && !CDSConfig::is_dumping_aot_cache();
}

// It is called from AOTMetaspace::initialize_shared_spaces()
// which is called from universe_init().
// At this point all AOT class linking settings are finalized
// and AOT cache is open so we can map AOT code region.
void AOTCodeCache::initialize() {
  if (!is_caching_enabled()) {
    load_info_log().print_cr("AOT Code Cache is not used: disabled");
    return;
  }
  assert(!FLAG_IS_DEFAULT(AOTCache), "AOTCache should be specified");

  bool is_dumping = false;
  bool is_using   = false;
  if (CDSConfig::is_dumping_aot_cache() && CDSConfig::is_dumping_aot_linked_classes()) {
    is_dumping = is_caching_enabled();
  } else if (CDSConfig::is_using_archive() && CDSConfig::is_using_aot_linked_classes()) {
    is_using = is_caching_enabled();
  }
  if (!(is_dumping || is_using)) {
    load_info_log().print_cr("AOT Code Cache is not used");
    disable_caching();
    return;
  }
  // Set AOT Code Cache max size when dumping.
  _max_aot_code_size = AOTCodeMaxSize;
  if (is_dumping && !FLAG_IS_DEFAULT(AOTCodeMaxSize)) {
    if (!is_aligned(AOTCodeMaxSize, os::vm_allocation_granularity())) {
      _max_aot_code_size = align_up(AOTCodeMaxSize, os::vm_allocation_granularity());
      log_debug(aot,codecache,init)("Max AOT Code Cache size is aligned up to %uK", (int)(max_aot_code_size()/K));
    }
  }
  size_t aot_code_size = is_using ? AOTCacheAccess::get_aot_code_region_size() : 0;
  if (is_using && aot_code_size == 0) {
    load_info_log().print_cr("AOT Code Cache is empty");
    disable_caching();
    return;
  }
  if (!open_cache(is_dumping, is_using)) {
    if (is_using) {
      report_load_failure();
    } else {
      report_store_failure();
    }
    return;
  }
  if (is_dumping) {
    // We cannot dump the AOT code if these flags get set wrong.
    // FoldStableValues=true can compile bad code, folding the wrong values for production runs.
    // ForceUnreachable=false calls might not reach their targets in the production.
    // DelayCompilerStubsGeneration=true the address table would fail to mention stubs.
    // Such settings must be enforced.
    FLAG_SET_ERGO(FoldStableValues, false);
    FLAG_SET_ERGO(ForceUnreachable, true);
#if defined(COMPILER2) && !defined(PRODUCT)
    // With PrintLockStatistics=true C2 creates dynamic named counters embedded
    // into code. We can't record dynamic addresses in AOT external address table
    // and, as result, can't patch them when loading AOT code.
    FLAG_SET_ERGO(PrintLockStatistics, false);
#endif
  }
  FLAG_SET_ERGO(DelayCompilerStubsGeneration, false);
}

static AOTCodeCache*  opened_cache = nullptr; // Use this until we verify the cache
AOTCodeCache* AOTCodeCache::_cache = nullptr;
DEBUG_ONLY( bool AOTCodeCache::_passed_init2 = false; )

// It is called after universe_init() when all GC settings are finalized.
void AOTCodeCache::init2() {
  DEBUG_ONLY( _passed_init2 = true; )
  if (opened_cache == nullptr) {
    return;
  }
  // After Universe initialized
  if (!opened_cache->verify_config_on_use()) { // Check on AOT code loading
    delete opened_cache;
    opened_cache = nullptr;
    report_load_failure();
    return;
  }

  // Report contents of AOT code cache after verification passed
  Header* header = opened_cache->_load_header;
  if (header != nullptr) { // Loading AOT code
    // Read strings
    if (!opened_cache->load_strings()) {
      delete opened_cache;
      opened_cache = nullptr;
      report_load_failure();
      return;
    }
    uint count = header->entries_count();
    uint total_count = count + header->preload_entries_count();
    load_info_log().print_cr("Loaded %u AOT code entries from AOT Code Cache", total_count);
    LogStreamHandle(Info, aot, codecache, init) log;
    if (log.is_enabled()) {
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::Adapter], header->adapters_count());
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::SharedBlob], header->shared_blobs_count());
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::C1Blob], header->C1_blobs_count());
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::C2Blob], header->C2_blobs_count());
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::StubGenBlob], header->stubgen_blobs_count());
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[AOTCodeEntry::Nmethod], header->nmethods_count());
      log.print_cr("  AOT code total size: %u bytes", header->cache_size());
    }
    // Set code entry table
    opened_cache->set_load_entries();
  } else if (opened_cache->for_dump()) {
    init_C_strings_caching();
  }
  // initialize aot runtime constants as appropriate to this runtime
  AOTRuntimeConstants::initialize_from_runtime();

  // initialize the table of external routines and initial stubs so we can save
  // generated code blobs that reference them
  AOTCodeAddressTable* table = opened_cache->_table;
  assert(table != nullptr, "should be initialized already");
  table->init_extrs();

  // Now cache and address table are ready for AOT code generation
  _cache = opened_cache;

  if (is_using_code()) {
    FLAG_SET_ERGO_IF_DEFAULT(AOTCompileEagerly, true);
  }
  // Set ClassInitBarrierMode after all checks since it affects code generation
  if (is_dumping_code()) {
    FLAG_SET_ERGO_IF_DEFAULT(ClassInitBarrierMode, 1);
  } else {
    if (ClassInitBarrierMode > 0) {
      log_info(aot, codecache, init)("Set ClassInitBarrierMode to 0 because AOT Code caching is off");
    }
    FLAG_SET_ERGO(ClassInitBarrierMode, 0);
  }
}

bool AOTCodeCache::open_cache(bool is_dumping, bool is_using) {
  opened_cache = new AOTCodeCache(is_dumping, is_using);
  if (opened_cache->failed()) {
    delete opened_cache;
    opened_cache = nullptr;
    return false;
  }
  return true;
}

// Called after continuations_init() when continuation stub callouts
// have been initialized
void AOTCodeCache::init3() {
  if (opened_cache == nullptr) {
    return;
  }
  // initialize external routines for continuations so we can save
  // generated continuation blob that references them
  AOTCodeAddressTable* table = opened_cache->_table;
  assert(table != nullptr, "should be initialized already");
  table->init_extrs2();

  // Verify extrs lengths in production run
  Header* header = opened_cache->load_header();
  if (header != nullptr) {
    uint cached_extrs2_length = header->extrs2_length();
    uint extrs2_len = table->extrs2_length();
    if (cached_extrs2_length != extrs2_len) {
      load_failure_log().print_cr("AOT Code Cache disabled: different extrs2_length %u vs current %u",
                                  cached_extrs2_length, extrs2_len);
      opened_cache->set_failed();
      report_load_failure();
      return;
    }
  }
}

static uint _dump_jvmti_state = 0;

bool AOTCodeCache::dump() {
  if (is_on_for_dump()) { // It will also return false if there was failure
    _dump_jvmti_state = get_jvmti_state(); // call before Compile_lock
    MutexLocker ml(Compile_lock);
    return _cache->finish_write();
  }
  return false;
}

class CachedCodeDirectory {
public:
  uint _aot_code_size;
  char* _aot_code_data;

  void set_aot_code_data(uint size, char* aot_data) {
    _aot_code_size = size;
    AOTCacheAccess::set_pointer(&_aot_code_data, aot_data);
  }

  static CachedCodeDirectory* create();
};

// Storing AOT code in the AOT code region (ac) of AOT Cache:
//
// [1] Use CachedCodeDirectory to keep track of all of data related to AOT code.
//     E.g., you can build a hash table to record what methods have been archived.
//
// [2] Memory for all data for AOT code, including CachedCodeDirectory, should be
//     allocated using AOTCacheAccess::allocate_aot_code_region().
//
// [3] CachedCodeDirectory must be the very first allocation.
//
// [4] Two kinds of pointer can be stored:
//     - A pointer p that points to metadata. AOTCacheAccess::can_generate_aot_code(p) must return true.
//     - A pointer to a buffer returned by AOTCacheAccess::allocate_aot_code_region().
//       (It's OK to point to an interior location within this buffer).
//     Such pointers must be stored using AOTCacheAccess::set_pointer()
//
// The buffers allocated by AOTCacheAccess::allocate_aot_code_region() are in a contiguous region. At runtime, this
// region is mapped to the process address space. All the pointers in this buffer are relocated as necessary
// (e.g., to account for the runtime location of the CodeCache).
//
// This is always at the very beginning of the mmapped CDS "ac" (AOT code) region
static CachedCodeDirectory* _aot_code_directory = nullptr;

CachedCodeDirectory* CachedCodeDirectory::create() {
  assert(AOTCacheAccess::is_aot_code_region_empty(), "must be");
  CachedCodeDirectory* dir = (CachedCodeDirectory*)AOTCacheAccess::allocate_aot_code_region(sizeof(CachedCodeDirectory));
  dir->set_aot_code_data(0, nullptr);
  return dir;
}

#define DATA_ALIGNMENT HeapWordSize

AOTCodeCache::~AOTCodeCache() {
  if (_reserved_space.is_reserved()) {
    AOTCacheAccess::unmap_aot_code_region();
    MemoryReserver::release(_reserved_space);
    _reserved_space = {};
  }
}

AOTCodeCache::AOTCodeCache(bool is_dumping, bool is_using) :
  _load_header(nullptr),
  _load_buffer(nullptr),
  _store_buffer(nullptr),
  _C_store_buffer(nullptr),
  _write_position(0),
  _load_size(0),
  _store_size(0),
  _for_use(is_using),
  _for_dump(is_dumping),
  _failed(false),
  _lookup_failed(false),
  _table(nullptr),
  _load_entries(nullptr),
  _search_entries(nullptr),
  _store_entries(nullptr),
  _store_entries_cnt(0),
  _store_nmethod_cnt(0),
  _compile_id(0),
  _comp_level(0)
{
  // Read header at the begining of cache
  if (_for_use) {
    // Read cache
    size_t load_size = AOTCacheAccess::get_aot_code_region_size();
    size_t header_size = sizeof(CachedCodeDirectory) + sizeof(Header);
    assert(load_size >= header_size, "aot code region is too small: %zu < %zu", load_size, header_size);
    ReservedSpace rs = MemoryReserver::reserve(load_size, mtCode);
    if (!rs.is_reserved()) {
      log_warning(aot, codecache, init)("Failed to reserve %u bytes of memory for mapping AOT code region from AOT Cache", (uint)load_size);
      set_failed();
      return;
    }
    _reserved_space = rs;
    if (!AOTCacheAccess::map_aot_code_region(rs)) {
      log_warning(aot, codecache, init)("Failed to read/mmap AOT code region from AOT Cache");
      set_failed();
      return;
    }
    _aot_code_directory = (CachedCodeDirectory*)rs.base();

    // Do several checks to make sure cache is valid.

    _load_size = _aot_code_directory->_aot_code_size;
    if (_load_size < (uint)sizeof(Header)) {
      load_failure_log().print_cr("AOT Code Cache disabled: _aot_code_size is small %u", _load_size);
      set_failed();
      return;
    }

    _load_buffer = _aot_code_directory->_aot_code_data;
    if (!is_aligned(_load_buffer, DATA_ALIGNMENT)) {
      load_failure_log().print_cr("AOT Code Cache disabled: _aot_code_data is not aligned");
      set_failed();
      return;
    }
    if (p2u(_load_buffer) < p2u(rs.base())) {
      load_failure_log().print_cr("AOT Code Cache disabled: _aot_code_data " INTPTR_FORMAT " points outside reserved space " INTPTR_FORMAT, p2i(_load_buffer), p2i(rs.base()));
      set_failed();
      return;
    }
    uintptr_t offset = p2u(_load_buffer) - p2u(rs.base());
    if (offset < sizeof(CachedCodeDirectory) || offset > load_size || _load_size > load_size - offset) {
      load_failure_log().print_cr("AOT Code Cache disabled: damaged CachedCodeDirectory data");
      set_failed();
      return;
    }

    _load_header = (Header*)addr(0);
    if (!_load_header->verify(_load_size)) {
      set_failed();
      return;
    }
    load_info_log().print_cr("Mapped %u bytes at address " INTPTR_FORMAT " from AOT Code Cache", _load_size, p2i(_load_buffer));
  }
  if (_for_dump) {
    _C_store_buffer = NEW_C_HEAP_ARRAY(char, max_aot_code_size() + DATA_ALIGNMENT, mtCode);
    _store_buffer = align_up(_C_store_buffer, DATA_ALIGNMENT);
    // Entries allocated at the end of buffer in reverse (as on stack).
    _store_entries = (AOTCodeEntry*)align_up(_C_store_buffer + max_aot_code_size(), DATA_ALIGNMENT);
    log_debug(aot, codecache, init)("Allocated store buffer at address " INTPTR_FORMAT " of size %u", p2i(_store_buffer), max_aot_code_size());
  }
  _table = new AOTCodeAddressTable();
}

void AOTCodeCache::invalidate(AOTCodeEntry* entry) {
  // Invalidate AOT code during production run.
  // This could be concurrent execution.
  if (entry != nullptr && is_on_for_use()) {
    _cache->invalidate_entry(entry);
  }
}

void AOTCodeCache::add_stub_entries(StubId stub_id, address start, GrowableArray<address> *entries, int begin_idx) {
  EntryId entry_id = StubInfo::entry_base(stub_id);
  add_stub_entry(entry_id, start);
  // skip past first entry
  entry_id = StubInfo::next_in_stub(stub_id, entry_id);
  // now check for any more entries
  int count = StubInfo::entry_count(stub_id) - 1;
  assert(start != nullptr, "invalid start address for stub %s", StubInfo::name(stub_id));
  assert(entries == nullptr || begin_idx + count <= entries->length(), "sanity");
  // write any extra entries
  for (int i = 0; i < count; i++) {
    assert(entry_id != EntryId::NO_ENTRYID, "not enough entries for stub %s", StubInfo::name(stub_id));
    address a = entries->at(begin_idx + i);
    add_stub_entry(entry_id, a);
    entry_id = StubInfo::next_in_stub(stub_id, entry_id);
  }
  assert(entry_id == EntryId::NO_ENTRYID, "too many entries for stub %s", StubInfo::name(stub_id));
}

void AOTCodeCache::add_stub_entry(EntryId entry_id, address a) {
  if (a != nullptr) {
    if (_table != nullptr) {
      log_trace(aot, codecache, stubs)("Publishing stub entry %s at address " INTPTR_FORMAT, StubInfo::name(entry_id), p2i(a));
      return _table->add_stub_entry(entry_id, a);
    }
  }
}

void AOTCodeCache::set_shared_stubs_complete() {
  AOTCodeAddressTable* table = addr_table();
  if (table != nullptr) {
    table->set_shared_stubs_complete();
  }
}

void AOTCodeCache::set_c1_stubs_complete() {
  AOTCodeAddressTable* table = addr_table();
  bool success = true;
  if (table != nullptr) {
    // Called by C1 compiler thread set_c1_stubs_complete() concurrently
    // modifies external address table while other threads read it.
    bool for_dump = opened_cache->_for_dump;
    bool for_use  = opened_cache->_for_use;
    ConditionalMutexLocker mld(Compile_lock, for_dump,   // Used during assembly phase
                               Mutex::_safepoint_check_flag);
    ConditionalMutexLocker mlu(CodeCache_lock, for_use,  // Used during production run
                               Mutex::_no_safepoint_check_flag);
    if (opened_cache->failed()) {
      return;
    }
    table->set_c1_stubs_complete();
    Header* header = opened_cache->_load_header;
    if (header != nullptr) { // Production run
      uint cached_extrs2_length = header->extrs2_length();
      uint cached_final_extrs_length = header->final_extrs_length();
      // During assembly phase C1 may not be used, in such case
      // extrs2 and final_extrs lengths will be equal.
      // Do not discard AOT code cache if C1 was enabled only in production run.
      if ((cached_final_extrs_length != cached_extrs2_length) &&
          (cached_final_extrs_length != table->extrs_length())) {
        load_failure_log().print_cr("AOT Code Cache disabled: different final_extrs_length %u vs current %u",
                                    cached_final_extrs_length, table->extrs_length());
        opened_cache->set_failed();
        success = false;
      }
    }
  }
  if (!success) {
    report_load_failure();
  }
}

void AOTCodeCache::set_c2_stubs_complete() {
  AOTCodeAddressTable* table = addr_table();
  if (table != nullptr) {
    table->set_c2_stubs_complete();
  }
}

void AOTCodeCache::set_stubgen_stubs_complete() {
  AOTCodeAddressTable* table = addr_table();
  if (table != nullptr) {
    table->set_stubgen_stubs_complete();
  }
}

#ifdef COMPILER2
static uint get_c2_ea_state() {
  uint state = 0;
  bool eliminate_alloc = (DoEscapeAnalysis && EliminateAllocations)
                          || EliminateAutoBox
                          || EnableVectorAggressiveReboxing;
  bool eliminate_lock  = (DoEscapeAnalysis || EliminateNestedLocks)
                          && EliminateLocks;
  state += DoEscapeAnalysis ? 1 : 0;
  state += eliminate_alloc  ? 2 : 0;
  state += eliminate_lock   ? 4 : 0;
  return state;
}
#endif // COMPILER2

void AOTCodeCache::Config::record() {

#define AOTCODECACHE_SAVE_VAR(type, name) _saved_ ## name =  name;
#define AOTCODECACHE_SAVE_FUN(type, name, fun) _saved_ ## name =  fun;

  AOTCODECACHE_CONFIGS_DO(AOTCODECACHE_SAVE_VAR, AOTCODECACHE_SAVE_FUN);

  // Special configs that cannot be checked with macros
  _compressedOopBase     = CompressedOops::base();
  _compressedOopShift    = CompressedOops::shift();
  _compressedKlassBase   = CompressedKlassPointers::base();
  _codeCacheSize         = pointer_delta(CodeCache::high_bound(), CodeCache::low_bound(), 1);

#if defined(X86) && !defined(ZERO)
  _useUnalignedLoadStores = UseUnalignedLoadStores;
#endif

#if (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)
  _avoidUnalignedAccesses = AvoidUnalignedAccesses;
#endif

#if defined(RISCV64) && defined(COMPILER2)
  _alignVector = AlignVector;
#endif

#ifdef COMPILER2
  _reduceInitialCardMarks = ReduceInitialCardMarks;
  _c2_ea_state = get_c2_ea_state();
#endif // COMPILER2

  _jvmti_state = _dump_jvmti_state;
}

static uint encode_jvmti_state(bool hotswap_or_breakpoint,
                               bool access_local,
                               bool post_on_exceptions,
                               bool pop_frame,
                               bool owned_monitor_info,
                               bool walk_any_space) {
  return (hotswap_or_breakpoint ? 1u << 0 : 0u) |
         (access_local          ? 1u << 1 : 0u) |
         (post_on_exceptions    ? 1u << 2 : 0u) |
         (pop_frame             ? 1u << 3 : 0u) |
         (owned_monitor_info    ? 1u << 4 : 0u) |
         (walk_any_space        ? 1u << 5 : 0u);
}

uint AOTCodeCache::get_jvmti_state() {
  // Get Jvmti capabilities under lock to get consistent values.
  MutexLocker mu(JvmtiThreadState_lock);
  return encode_jvmti_state(JvmtiExport::can_hotswap_or_post_breakpoint(),
                            JvmtiExport::can_access_local_variables(),
                            JvmtiExport::can_post_on_exceptions(),
                            JvmtiExport::can_pop_frame(),
                            JvmtiExport::can_get_owned_monitor_info(),
                            JvmtiExport::can_walk_any_space());
}

bool AOTCodeCache::Header::verify_jvmti_state(ciEnv* env) const {
  uint cached_state = _config.jvmti_state();
  // Conservatively require exact match.
  uint state = encode_jvmti_state(env->jvmti_can_hotswap_or_post_breakpoint(),
                            env->jvmti_can_access_local_variables(),
                            env->jvmti_can_post_on_exceptions(),
                            env->jvmti_can_pop_frame(),
                            env->jvmti_can_get_owned_monitor_info(),
                            env->jvmti_can_walk_any_space());
  return cached_state == state;
}

bool AOTCodeCache::verify_jvmti_state(ciEnv* env) {
  AOTCodeCache* cache = open_for_use();
  if (cache == nullptr) {
    return false;
  }
  return cache->_load_header->verify_jvmti_state(env);
}

#ifdef COMPILER2
bool AOTCodeCache::Header::verify_c2_state() const {
  uint current_c2_ea_state = get_c2_ea_state();
  uint cached_c2_ea_state  = _config.c2_ea_state();
  if ((cached_c2_ea_state & ~current_c2_ea_state) != 0) {
    log_trace(aot, codecache, nmethod)("AOT Tier4 code skipped: incompatible C2 EA state: %u vs current %u",  cached_c2_ea_state, current_c2_ea_state);
    return false;
  }
  bool cached_reduce_initial_cm = _config.reduce_initial_cm();
  if (cached_reduce_initial_cm && !ReduceInitialCardMarks) {
    log_trace(aot, codecache, nmethod)("AOT Tier4 code skipped: incompatible ReduceInitialCardMarks: %u vs current %u", cached_reduce_initial_cm, ReduceInitialCardMarks);
    return false;
  }
  return true;
}
#endif // COMPILER2

void AOTCodeCache::Header::print_cpu_features(outputStream* st, bool actual_jvm_setting) const {
  ResourceMark rm;
  stringStream ss;
  int archived_cpu_features_size;
  int cpu_features_size_jvm = VM_Version::cpu_features_size();
  void* archived_cpu_features = AOTCacheAccess::archived_cpu_features(archived_cpu_features_size);
  st->print_cr("- cpu features size:                         %d", actual_jvm_setting ? cpu_features_size_jvm : archived_cpu_features_size);
  if (archived_cpu_features != nullptr) {
    VM_Version::get_cpu_features_name(archived_cpu_features, ss);
    stringStream ss_jvm;
    void* cpu_features_jvm = NEW_RESOURCE_ARRAY(char, VM_Version::cpu_features_size());
    VM_Version::cpu_features_for_aot_cache(cpu_features_jvm);
    VM_Version::get_cpu_features_name(cpu_features_jvm, ss_jvm);
    st->print_cr("- cpu features:                             %s", actual_jvm_setting ? ss_jvm.as_string() : ss.as_string());
  }
}

void AOTCodeCache::Header::log_cpu_features() const {
  if (log_is_enabled(Info, aot, setting, required)) {
    LogStreamHandle(Info, aot, setting, required) aot_settings_log;
    print_cpu_features(&aot_settings_log, /* actual_jvm_setting */ false);
  }
  if (log_is_enabled(Info, aot, setting, selected)) {
    LogStreamHandle(Info, aot, setting, selected) jvm_settings_log;
    print_cpu_features(&jvm_settings_log, /* actual_jvm_setting */ true);
  }
}

bool AOTCodeCache::Header::verify_cpu_features(AOTCodeCache* cache) const {
  LogStreamHandle(Debug, aot, codecache, init) log;
  int cpu_features_size;
  void* cached_cpu_features_buffer = AOTCacheAccess::archived_cpu_features(cpu_features_size);
  if (cached_cpu_features_buffer == nullptr) {
    load_failure_log().print_cr("AOT Code Cache disabled: no cpu features found in AOT cache");
    return false;
  }
  if (cpu_features_size != VM_Version::cpu_features_size()) {
    if (load_failure_log().is_enabled()) {
      ResourceMark rm;
      load_failure_log().print_cr("AOT Code Cache disabled: different cpu features size %d vs current %d",
                                  cpu_features_size, (uint)VM_Version::cpu_features_size());
    }
    // Assert in debug VM
    assert(false, "different cpu features size %d vs current %d",
           cpu_features_size, (uint)VM_Version::cpu_features_size());
    return false;
  }

  if (log.is_enabled()) {
    ResourceMark rm; // required for stringStream::as_string()
    stringStream ss;
    VM_Version::get_cpu_features_name(cached_cpu_features_buffer, ss);
    log.print_cr("CPU features recorded in AOTCodeCache: %s", ss.as_string());
  }

  if (!VM_Version::verify_aot_code_cache_features(cached_cpu_features_buffer)) {
    if (load_failure_log().is_enabled()) {
      ResourceMark rm; // required for stringStream::as_string()
      load_failure_log().print_cr("AOT Code Cache disabled: cpu features are incompatible");
      char* runtime_cpu_features = NEW_RESOURCE_ARRAY(char, VM_Version::cpu_features_size());
      VM_Version::cpu_features_for_aot_cache(runtime_cpu_features);

      stringStream missing_features;
      VM_Version::get_missing_features_name(cached_cpu_features_buffer, runtime_cpu_features, missing_features);
      if (!missing_features.is_empty()) {
        load_failure_log().print_cr("cpu features that are required: \"%s\"", missing_features.as_string());
      }

      stringStream additional_features;
      VM_Version::get_missing_features_name(runtime_cpu_features, cached_cpu_features_buffer, additional_features);
      if (!additional_features.is_empty()) {
        load_failure_log().print("cpu features that are additional: \"%s\"", additional_features.as_string());
      }
      load_failure_log().print_cr("");
    }
    return false;
  }
  return true;
}

#define AOTCODECACHE_DISABLED_MSG "AOT Code Cache disabled: it was created with %s = "

// Special case, print "GC = ..." to be more understandable.
inline void log_config_mismatch(CollectedHeap::Name saved, CollectedHeap::Name current, const char* name/*unused*/) {
  load_failure_log().print_cr("AOT Code Cache disabled: it was created with GC = \"%s\" vs current \"%s\"",
                              GCConfig::hs_err_name(saved), GCConfig::hs_err_name(current));
}

inline void log_config_mismatch(bool saved, bool current, const char* name) {
  load_failure_log().print_cr(AOTCODECACHE_DISABLED_MSG "%s vs current %s", name,
                              saved ? "true" : "false", current ? "true" : "false");
}

inline void log_config_mismatch(int saved, int current, const char* name) {
  load_failure_log().print_cr(AOTCODECACHE_DISABLED_MSG "%d vs current %d", name, saved, current);
}

inline void log_config_mismatch(uint saved, uint current, const char* name) {
  load_failure_log().print_cr(AOTCODECACHE_DISABLED_MSG "%u vs current %u", name, saved, current);
}

#ifdef _LP64
inline void log_config_mismatch(intx saved, intx current, const char* name) {
  load_failure_log().print_cr(AOTCODECACHE_DISABLED_MSG "%zd vs current %zd", name, saved, current);
}

inline void log_config_mismatch(uintx saved, uintx current, const char* name) {
  load_failure_log().print_cr(AOTCODECACHE_DISABLED_MSG "%zu vs current %zu", name, saved, current);
}
#endif

template <typename T>
bool check_config(T saved, T current, const char* name) {
  if (saved != current) {
    log_config_mismatch(saved, current, name);
    return false;
  } else {
    return true;
  }
}

// Helpers to output aot cache config and actual jvm config to make an easy diff between them.
inline void print_config_prefix(outputStream* st, const char* name) {
  st->print("- %s:%*s", name, MAX2(1, 41 - (int)strlen(name)), "");
}

inline void print_config_value(outputStream* st, const char* name, CollectedHeap::Name value) {
  print_config_prefix(st, name);
  st->print_cr("%s", GCConfig::hs_err_name(value));
}

inline void print_config_value(outputStream* st, const char* name, bool value) {
  print_config_prefix(st, name);
  st->print_cr("%s", value ? "true" : "false");
}

inline void print_config_value(outputStream* st, const char* name, int value) {
  print_config_prefix(st, name);
  st->print_cr("%d", value);
}

inline void print_config_value(outputStream* st, const char* name, uint value) {
  print_config_prefix(st, name);
  st->print_cr("%u", value);
}

inline void print_config_value(outputStream* st, const char* name, address value) {
  print_config_prefix(st, name);
  st->print_cr("%p", value);
}

#ifdef _LP64
inline void print_config_value(outputStream* st, const char* name, intx value) {
  print_config_prefix(st, name);
  st->print_cr("%zd", value);
}

inline void print_config_value(outputStream* st, const char* name, uintx value) {
  print_config_prefix(st, name);
  st->print_cr("%zu", value);
}
#endif

void AOTCodeCache::Config::print_on(outputStream* st, bool actual_jvm_setting) const {
#define AOTCODECACHE_LOG_VAR(type, name) \
  print_config_value(st, #name, actual_jvm_setting ? name : _saved_ ## name);
#define AOTCODECACHE_LOG_FUN(type, name, fun) \
  print_config_value(st, #name, actual_jvm_setting ? fun : _saved_ ## name);

  AOTCODECACHE_CONFIGS_DO(AOTCODECACHE_LOG_VAR, AOTCODECACHE_LOG_FUN);

#undef AOTCODECACHE_LOG_VAR
#undef AOTCODECACHE_LOG_FUN

  // Special configs that cannot be checked with macros.
  // Conditions for logging them should match with Config::verify().
#if defined(X86) && !defined(ZERO)
  print_config_value(st, "UseUnalignedLoadStores", actual_jvm_setting ? UseUnalignedLoadStores : _useUnalignedLoadStores);
#endif

#if (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)
  print_config_value(st, "AvoidUnalignedAccesses", actual_jvm_setting ? AvoidUnalignedAccesses : _avoidUnalignedAccesses);
#endif

#if defined(RISCV64) && defined(COMPILER2)
  print_config_value(st, "AlignVector", actual_jvm_setting ? AlignVector : _alignVector);
#endif

  print_config_value(st, "JVMTI state", actual_jvm_setting ? AOTCodeCache::get_jvmti_state() : _jvmti_state);
}

void AOTCodeCache::Config::log_settings() const {
  if (log_is_enabled(Info, aot, setting, required)) {
    LogStreamHandle(Info, aot, setting, required) aot_config_log;
    print_on(&aot_config_log, false);
  }
  if (log_is_enabled(Info, aot, setting, selected)) {
    LogStreamHandle(Info, aot, setting, selected) jvm_config_log;
    print_on(&jvm_config_log, true);
  }
}

bool AOTCodeCache::Config::verify() const {
  // Check configuration options that may affect the validity of adapters,
  // stubs, or nmethods. For now, any mismatch invalidates the entire cache.

#define AOTCODECACHE_CHECK_VAR(type, name) \
  if (!check_config(_saved_ ## name, name, #name)) { return false; }
#define AOTCODECACHE_CHECK_FUN(type, name, fun) \
  if (!check_config(_saved_ ## name, fun, #fun)) { return false; }

  AOTCODECACHE_CONFIGS_DO(AOTCODECACHE_CHECK_VAR, AOTCODECACHE_CHECK_FUN);

  // Special configs that cannot be checked with macros
#define COMPRESSED_OOPS_HINT "Consider adding -XX:+AOTCompatibleOopCompression when creating the AOT cache"

  if ((_compressedOopBase == nullptr || CompressedOops::base() == nullptr) && (_compressedOopBase != CompressedOops::base())) {
    load_failure_log().print_cr("AOT Code Cache disabled: incompatible CompressedOops::base(): %p vs current %p",
                                _compressedOopBase, CompressedOops::base());
    load_failure_log().print_cr(COMPRESSED_OOPS_HINT);
    return false;
  }

  if (!check_config(_compressedOopShift, CompressedOops::shift(), "CompressedOops::shift()")) {
    load_failure_log().print_cr(COMPRESSED_OOPS_HINT);
    return false;
  }
  if ((_compressedKlassBase == nullptr || CompressedKlassPointers::base() == nullptr) && (_compressedKlassBase != CompressedKlassPointers::base())) {
    load_failure_log().print_cr("AOT Code Cache disabled: incompatible CompressedKlassPointers::base(): %p vs current %p", _compressedKlassBase, CompressedKlassPointers::base());
    return false;
  }

#if defined(X86) && !defined(ZERO)
  // switching off UseUnalignedLoadStores can affect validity of fill
  // stubs
  if (_useUnalignedLoadStores && !UseUnalignedLoadStores) {
    log_config_mismatch(_useUnalignedLoadStores, UseUnalignedLoadStores, "UseUnalignedLoadStores");
    return false;
  }
#endif // defined(X86) && !defined(ZERO)

#if (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)
  // switching on AvoidUnalignedAccesses may affect validity of array
  // copy stubs and nmethods
  if (!_avoidUnalignedAccesses && AvoidUnalignedAccesses) {
    log_config_mismatch(_avoidUnalignedAccesses, AvoidUnalignedAccesses, "AvoidUnalignedAccesses");
    return false;
  }
#endif // (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)

#if defined(RISCV64) && defined(COMPILER2)
  // Cached vector accesses may be unaligned even when the runtime requires alignment.
  if (!_alignVector && AlignVector) {
    log_config_mismatch(_alignVector, AlignVector, "AlignVector");
    return false;
  }
#endif

  uint current_jvmti_state = AOTCodeCache::get_jvmti_state();
  if (AOTCodeCaching &&_jvmti_state != current_jvmti_state) {
    load_failure_log().print_cr("AOT nmethod loading disabled: incompatible JVMTI state: %u vs current %u", _jvmti_state, current_jvmti_state);
    FLAG_SET_ERGO(AOTCodeCaching, false);
  }

  return true;
}

// Layout of AOT code cache
//
// Header
// AOT preload code entries 'AOTCodeEntry preload_entries[preload_entries_count]' array
// AOT preload code
// 'uint preload_table[preload_entries_count]' array
// AOT entries for adapters, stubs, code 'AOTCodeEntry load_entries[entries_count]' array
// AOT adapters, stubs, code
// 'uint search_entries[2 * entries_count]' array
// C strings data
//     'uint string_lengths[strings_count]' array
//     const char* strings; all strings
//

// returns end of section offset
size_t AOTCodeCache::Header::verify_section(uint offset,
                                            uint count,
                                            size_t unit_size,
                                            size_t low_limit,
                                            const char* section_name) const {
  if ((size_t)offset < low_limit || !is_aligned(offset, DATA_ALIGNMENT)) {
    load_failure_log().print_cr("AOT Code Cache disabled: %s offset %u is invalid", section_name, offset);
    return 0;
  }
  size_t end_offset = 0;
  if (count > 0) {
    size_t ssize = count * unit_size;
    uint size = (uint)ssize;
    if (ssize != (size_t)size) { // overflow
      load_failure_log().print_cr("AOT Code Cache disabled: %s count too big %u", section_name, count);
      return 0;
    }
    if (!contains(offset, size)) {
      load_failure_log().print_cr("AOT Code Cache disabled: %s offset %u + size %u >= %u AOT Code Cache size", section_name, offset, size, _cache_size);
      return 0;
    }
    end_offset = align_up(offset + ssize, DATA_ALIGNMENT);
  } else { // count == 0
    if (offset > _cache_size) {
      load_failure_log().print_cr("AOT Code Cache disabled: %s offset %u + 0 >= %u AOT Code Cache size", section_name, offset, _cache_size);
      return 0;
    }
    end_offset = offset;
  }
  return end_offset;
}

bool AOTCodeCache::Header::verify(uint load_size) const {
  if (_version != AOT_CODE_VERSION) {
    load_failure_log().print_cr("AOT Code Cache disabled: different AOT Code version %d vs %d recorded in AOT Code header", AOT_CODE_VERSION, _version);
    return false;
  }
  if (load_size != _cache_size) {
    load_failure_log().print_cr("AOT Code Cache disabled: AOT Code Cache size %u != %u recorded in AOT Code header", load_size, _cache_size);
    return false;
  }

  // Check preload entries
  uint preload_offset = preload_entries_offset();
  uint preload_count  = preload_entries_count();
  size_t entry_size   = sizeof(AOTCodeEntry);
  size_t head_end = align_up(sizeof(Header), DATA_ALIGNMENT);
  size_t preload_end  = verify_section(preload_offset, preload_count, entry_size, head_end, "preload entries");
  if (preload_end == 0) {
    return false;
  }

  uint pre_table_offset = preload_table_offset();
  size_t pre_table_end  = verify_section(pre_table_offset, preload_count, sizeof(uint), preload_end, "preload table");
  if (pre_table_end == 0) {
    return false;
  }

  // Check normal entries
  uint normal_offset = entries_offset();
  uint normal_count  = entries_count();
  size_t normal_end  = verify_section(normal_offset, normal_count, entry_size, pre_table_end, "normal entries");
  if (normal_end == 0) {
    return false;
  }

  uint search_offset = search_table_offset();
  uint search_count  = normal_count * 2;
  size_t search_end  = verify_section(search_offset, search_count, sizeof(uint), normal_end, "search table");
  if (search_end  == 0) {
    return false;
  }

  // Check strings
  uint str_offset = strings_offset();
  uint str_count  = strings_count();
  if ((size_t)str_offset != search_end) {
    load_failure_log().print_cr("AOT Code Cache disabled: strings table offset %u is invalid", str_offset);
    return 0;
  }
  size_t str_end  = verify_section(str_offset, str_count, sizeof(uint), search_end, "strings table");
  if (str_end  == 0) {
    return false;
  }
  return true;
}

bool AOTCodeCache::failed() const {
  return AtomicAccess::load(&_failed);
}

void AOTCodeCache::set_failed() {
  AtomicAccess::store(&_failed, true);
}

AOTCodeCache* AOTCodeCache::open_for_use() {
  if (AOTCodeCache::is_on_for_use()) {
    return AOTCodeCache::cache();
  }
  return nullptr;
}

AOTCodeCache* AOTCodeCache::open_for_dump() {
  if (AOTCodeCache::is_on_for_dump()) {
    AOTCodeCache* cache = AOTCodeCache::cache();
    cache->clear_lookup_failed(); // Reset bit
    return cache;
  }
  return nullptr;
}

bool AOTCodeCache::is_address_in_aot_cache(address p) {
  // AOT code cache may be not opened yet.
  // There could be a failure reading from AOT code cache
  // at some point and we can't use open_for_use() after that.
  // cache_buffer() should not be null when cache is used
  // unless there was failure loading AOT code cache.
  AOTCodeCache* cache = _cache;
  if (cache == nullptr || cache->cache_buffer() == nullptr) {
    return false;
  }
  if ((p >= (address)cache->cache_buffer()) &&
      (p < (address)(cache->cache_buffer() + cache->load_size()))) {
    return true;
  }
  return false;
}

AOTCodeReader::AOTCodeReader(AOTCodeCache* cache, AOTCodeEntry* entry, CompileTask* task) {
  precond(cache != nullptr);
  _cache = cache;
  _entry = entry;

  // entry's offset bound checks were done in find_entry() and verify_nmethod_entry().
  _entry_buffer = (address)cache->cache_buffer() + entry->offset();

  // Next two fields will be reset when processing entry's code
  _read_position = 0;
  _read_limit = entry->size();

  _failure = nullptr;

  // Values used by restore(code_blob).
  _entry_kind    = AOTCodeEntry::None;
  _id            = -1;
  _stub_data     = nullptr;
  if (task != nullptr) {
    _compile_id  = task->compile_id();
    _comp_level  = task->comp_level();
    assert((uint)task->comp_level() == entry->comp_level(), "sanity");
    assert(task->is_aot_preload() == entry->for_preload(), "sanity");
  } else {
    _compile_id  = 0;
    _comp_level  = 0;
  }
  _name           = nullptr;
  _reloc_data     = nullptr;
  _reloc_count    = 0;
  _oop_maps       = nullptr;
  _immutable_data = nullptr;

  _cached_stub_data_count = 0;
  _cached_stub_data       = nullptr;

  _id_for_reloc_count = 0;
  _id_for_reloc       = nullptr;

#ifndef PRODUCT
  _asm_remarks_count   = 0;
  _asm_remarks_data    = nullptr;
  _asm_remarks_strings = nullptr;

  _dbg_strings_count   = 0;
  _dbg_strings_data    = nullptr;
  _dbg_strings         = nullptr;
#endif

  _oop_list       = nullptr;
  _metadata_list  = nullptr;
  _reloc_imm_oop_list      = nullptr;
  _reloc_imm_metadata_list = nullptr;
}

// Get current pointer to AOT code entry and update it to next position.
bool AOTCodeReader::get_set_read_position(address* pos, uint nbytes) {
  if (_read_position > _read_limit || nbytes > (_read_limit - _read_position)) {
    set_lookup_failed("Damaged AOT code");
    return false;
  }
  *pos = position_addr();
  _read_position += nbytes;
  return true;
}

bool AOTCodeReader::update_read_position(uint nbytes) {
  address dummy;
  return get_set_read_position(&dummy, nbytes);
}

bool AOTCodeReader::align_read_position(uint alignment) {
  uint padding = alignment - (_read_position & (alignment - 1));
  if (padding == alignment) {
    return true;
  }
  return update_read_position(padding);
}

bool AOTCodeReader::read_int(int* val) {
  if (!align_read_position(sizeof(int))) {
    return false;
  }
  address pos;
  if (!get_set_read_position(&pos, sizeof(int))) {
    return false;
  }
  *val = *(int*)pos;
  return true;
}

bool AOTCodeCache::set_write_position(uint pos) {
  if (pos == _write_position) {
    return true;
  }
  if (_store_size < _write_position) {
    _store_size = _write_position; // Adjust during write
  }
  assert(pos < _store_size, "offset:%d >= file size:%d", pos, _store_size);
  _write_position = pos;
  return true;
}

static char align_buffer[256] = { 0 };

bool AOTCodeCache::align_write_bytes(uint alignment) {
  uint padding = alignment - (_write_position & (alignment - 1));
  if (padding == alignment) {
    return true;
  }
  if (!write_bytes((const void*)&align_buffer, padding)) {
    return false;
  }
  log_trace(aot, codecache)("Adjust write alignment to %d bytes in AOT Code Cache", alignment);
  return true;
}

bool AOTCodeCache::align_write() {
  // We are not executing code from cache - we copy it by bytes first.
  // No need for big alignment (or at all).
  return align_write_bytes(DATA_ALIGNMENT);
}

bool AOTCodeCache::align_write_int() {
  return align_write_bytes(sizeof(int));
}

// Check to see if AOT code cache has required space to store "nbytes" of data
address AOTCodeCache::reserve_bytes(uint nbytes) {
  precond((int)nbytes > 0);
  assert(for_dump(), "Code Cache file is not created");
  uint new_position = _write_position + nbytes;
  // Take into account new AOTCodeEntry created after code and data are stored
  AOTCodeEntry* entries = _store_entries - 1; // Allocated in reverse
  if (new_position >= (uint)((char*)entries - _store_buffer)) {
    log_error(aot, codecache)("Failed to ensure %d bytes at offset %d in AOT Code Cache. Increase AOTCodeMaxSize.",
                              nbytes, _write_position);
    set_failed();
    report_store_failure();
    return nullptr;
  }
  address buffer = (address)(_store_buffer + _write_position);
  log_trace(aot, codecache)("Reserved %d bytes at offset %d in AOT Code Cache", nbytes, _write_position);
  _write_position += nbytes;
  if (_store_size < _write_position) {
    _store_size = _write_position;
  }
  return buffer;
}

static void copy_bytes(const char* from, address to, uint size) {
  precond((int)size > 0); // size <= max_jint which is AOTCodeMaxSize limit
  memcpy(to, from, size);
  log_trace(aot, codecache)("Copied %d bytes from " INTPTR_FORMAT " to " INTPTR_FORMAT, size, p2i(from), p2i(to));
}

bool AOTCodeCache::write_bytes(const void* buffer, uint nbytes) {
  if (nbytes == 0) {
    return true;
  }
  address dest = reserve_bytes(nbytes);
  if (dest == nullptr) {
    return false;
  }
  copy_bytes((const char* )buffer, dest, nbytes);
  return true;
}

bool AOTCodeCache::write_int(const int value) {
  if (!align_write_int()) {
    return false;
  }
  int* dest = (int*)reserve_bytes(sizeof(int));
  if (dest == nullptr) {
    return false;
  }
  *dest = value;
  return true;
}

bool AOTCodeCache::skip_aot_code(uint comp_level) {
  // DisableAOTCode uses decimal values as bitmask:
  // Tier 1 (A1)                  |     1
  // Tier 2 (A1 + counters)       |    10
  // Tier 3 (A1 + counters + mdo) |   100 (not used now - Tier3 is not cached)
  // Tier 4 (A4)                  |  1000
  // Tier 5 (AP4)                 | 10000
  // All C1 tiers                 |   111
  // All tiers                    | 11111
  switch (comp_level) {
    case CompLevel_simple:
      if ((DisableAOTCode % 10) == 1) {
        return true;
      }
      break;
    case CompLevel_limited_profile:
      if ((DisableAOTCode / 10) % 10 == 1) {
        return true;
      }
      break;
    case CompLevel_full_profile: {
      return true; // Tier3 is not cached now
    }
    case CompLevel_full_optimization:
      if ((DisableAOTCode / 1000) % 10 == 1) {
        return true;
      }
      break;
    case CompLevel_preload_optimization:
      if ((DisableAOTCode / 10000) % 10 == 1) {
        return true;  // skip AOT preload code (level 5);
      }
      break;
    default: return true;
  }
  return false;
}

AOTCodeEntry* AOTCodeCache::find_code_entry(const methodHandle& method, uint comp_level) {
  assert(is_using_code(), "AOT code caching should be enabled");
  if (!method->in_aot_cache()) {
    return nullptr;
  }

  MethodCounters* mc = method->method_counters();
  // Generically, the carry bit means that the counter has reached a saturation value.
  // In that ending state, the counter has finished its work of gathering information.
  // Therefore AOT T4 code uses the carry bit to indicate a recompilation request.
  if (mc != nullptr && mc->invocation_counter()->carry()) {
    return nullptr; // Already requested JIT compilation
  }

  if (skip_aot_code(comp_level)) {
    return nullptr;
  }

#ifdef COMPILER2
  if (comp_level == CompLevel_full_optimization && !_cache->_load_header->verify_c2_state()) {
    return nullptr; // Mismatched C2 flags
  }
#endif

  TraceTime t1("Total time to find AOT code", &_t_totalFind, enable_timers(), false);
  if (is_on() && _cache->cache_buffer() != nullptr) {
    uint id = (uint)cast_to_u4(AOTCacheAccess::method_to_narrow_ptr(method()));
    AOTCodeEntry* entry = _cache->find_entry(AOTCodeEntry::Nmethod, id, comp_level);
    if (entry == nullptr) {
      LogStreamHandle(Info, aot, codecache, nmethod) log;
      if (log.is_enabled()) {
        ResourceMark rm;
        const char* target_name = method->name_and_sig_as_C_string();
        log.print_cr("Missing entry for '%s' (comp_level %d, id: " UINT32_FORMAT_X_0 ")", target_name, (uint)comp_level, id);
      }
      return nullptr;
#ifdef ASSERT
    } else {
      assert(!entry->has_clinit_barriers(), "only preload code should have clinit barriers");
      ResourceMark rm;
      assert(method() == entry->method(), "AOTCodeCache: saved nmethod's method %p (name: %s id: " UINT32_FORMAT_X_0
             ") is different from the method %p (name: %s, id: " UINT32_FORMAT_X_0 ") being looked up" ,
             entry->method(), entry->method()->name_and_sig_as_C_string(), entry->id(), method(), method()->name_and_sig_as_C_string(), id);
#endif
    }

    if (entry->not_entrant()) {
      return nullptr;
    }

    // There is harmless concurrency here when reading fields in the AOTCodeEntry.
    // The _loaded field is monotonic. It is set in nmethod::new_nmethod under
    // CodeCache_lock while ciEnv::register_aot_method holds MethodCompileQueue_lock.
    // We might race with other threads which quickly queue and then load
    // the method, and harmlessly conclude that this code entry is still loadable.
    // Even if we manage to queue a second load concurrently,
    // CompileBroker::compile_method_base checks, under the MCQ lock, with
    // compilation_is_in_queue and compilation_is_complete, to avoid duplicate work.
    if (entry->is_loaded()) {
      return nullptr; // AOT code for this entry was loaded already by other thread.
    }

    if (entry->is_verified()) {
      // With VerifyAOTCode AOT code is only verified without installation
      assert(VerifyAOTCode, "sanity");
      return nullptr; // AOT code was already verified
    }

#ifdef COMPILER2
    if (entry->has_vectors() && !EnableVectorSupport) {
      log_debug(aot, codecache, nmethod)("AOT Tier4 code skipped: incompatible EnableVectorSupport: true vs current %u", EnableVectorSupport);
      return nullptr;
    }
#endif

    CompilerDirectiveMatcher matcher(method, comp_level);
    DirectiveSet* directives = matcher.directive_set();
    if (directives->IgnoreAOTCompiledOption || directives->ExcludeOption) {
      LogStreamHandle(Info, aot, compilation) log;
      if (log.is_enabled()) {
        log.print_cr("Ignore AOT code entry on level %d for ", comp_level);
        method->print_value_on(&log);
      }
      return nullptr;
    }

    return entry;
  }
  return nullptr;
}

Method* AOTCodeEntry::method() const {
  assert(_kind == Nmethod, "invalid kind %d", _kind);
  assert(AOTCodeCache::is_on_for_use(), "must be");
  return AOTCacheAccess::narrow_ptr_to_method(cast_from_u4(_id));
}

void* AOTCodeEntry::operator new(size_t x, AOTCodeCache* cache) {
  return (void*)(cache->add_entry());
}

bool AOTCodeEntry::not_entrant() const {
  return AtomicAccess::load(&_not_entrant);
}

void AOTCodeEntry::set_not_entrant() {
  AtomicAccess::store(&_not_entrant, true);
}

bool AOTCodeEntry::is_verified() const {
  return AtomicAccess::load(&_verified);
}

void AOTCodeEntry::set_verified() {
  AtomicAccess::store(&_verified, true);
}

bool AOTCodeEntry::try_set_not_entrant() {
  // If old value is 'true' - other thread set it already.
  return AtomicAccess::xchg(&_not_entrant, true);
}

void AOTCodeCache::set_load_entries() {
  // Get address of entry tables
  precond(_load_header != nullptr); // Loading AOT code
  uint count  = _load_header->entries_count();
  uint offset = _load_header->entries_offset();
  _load_entries   = (AOTCodeEntry*)addr(offset);
  _search_entries = (uint*)addr(_load_header->search_table_offset()); // [id, index]
  log_debug(aot, codecache, init)("Read %d entries table at offset %d from AOT Code Cache", count, offset);
}

// Bound checks for AOT nmethod.
bool AOTCodeCache::verify_nmethod_entry(AOTCodeEntry* entry, uint id, uint low_bound, uint high_bound) {
  uint entry_offset = entry->offset();
  uint entry_size = entry->size();
  // entry_size for preload should be at least sizeof(uint) to read cached id.
  if (entry_offset < low_bound || entry_offset >= high_bound ||
      !is_aligned(entry_offset, DATA_ALIGNMENT) ||
      entry_size < sizeof(uint) ||  entry_size > (high_bound - entry_offset)) {
    log_warning(aot, codecache, nmethod)("Damaged AOT nmethod entry %u " INTPTR_FORMAT " [%u + %u]", id, p2i(entry), entry_offset, entry_size);
    return false; // Data is damaged, skip the rest of entries
  }
  // First is cached 'uint id' and then method's name
  uint name_off = entry->name_offset();
  uint name_sz  = entry->name_size();
  if (name_sz == 0 || name_off != sizeof(uint) || name_off >= entry_size ||
      name_sz > (entry_size - name_off) ||
      *addr(entry_offset + name_off + name_sz - 1) != '\0') {
    log_warning(aot, codecache, nmethod)("Damaged method's name in AOT nmethod entry %u " INTPTR_FORMAT " [%u + %u], name [%u + %u] ", id, p2i(entry), entry_offset, entry_size, name_off, name_sz);
    return false;
  }
  uint code_off = entry->code_offset();
  if (code_off < (name_off + name_sz) || code_off >= entry_size ||
      sizeof(nmethod) > (entry_size - code_off) ||
      !is_aligned(entry_offset + code_off, DATA_ALIGNMENT)) {
    log_warning(aot, codecache, nmethod)("Damaged code offset in AOT nmethod entry %u " INTPTR_FORMAT " [%u + %u], code [%u] ", id, p2i(entry), entry_offset, entry_size, code_off);
    return false;
  }
  uint archived_nm_offset = entry_offset + code_off;
  nmethod* archived_nm = (nmethod*)addr(archived_nm_offset);
  if (!archived_nm->is_nmethod()) {
    log_warning(aot, codecache, nmethod)("Damaged code kind in AOT nmethod entry %u " INTPTR_FORMAT " [%u + %u], code [%u] ", id, p2i(entry), entry_offset, entry_size, code_off);
    return false;
  }
  int nm_size = archived_nm->size();
  if (nm_size < (int)sizeof(nmethod) || (uint)nm_size > (entry_size - code_off) ||
      !is_aligned(nm_size, oopSize)) {
    log_warning(aot, codecache, nmethod)("Damaged nmethod size in AOT nmethod entry %u " INTPTR_FORMAT " [%u + %u], nmethod [%u + %d] ", id, p2i(entry), entry_offset, entry_size, code_off, nm_size);
    return false;
  }
  return true;
}

AOTCodeEntry* AOTCodeCache::find_entry(AOTCodeEntry::Kind kind, uint id, uint comp_level) {
  AOTCodeEntry* entry = search_entry(kind, id, comp_level);
  if (entry != nullptr) {
    // Verify entry
    uint entries_offset = _load_header->entries_offset();
    uint low_bound  = entries_offset + _load_header->entries_count() * sizeof(AOTCodeEntry);
    uint high_bound = _load_header->search_table_offset(); // Following section

    if (kind == AOTCodeEntry::Nmethod) {
      if (!verify_nmethod_entry(entry, id, low_bound, high_bound)) {
        return nullptr; // Data is damaged, skip
      }
    } else { // stubs, adapters
      uint entry_offset = entry->offset();
      uint entry_size = entry->size();
      if (entry_offset < low_bound || entry_offset >= high_bound ||
          !is_aligned(entry_offset, DATA_ALIGNMENT) ||
          entry_size == 0 || entry_size > (high_bound - entry_offset)) {
        log_warning(aot, codecache, stubs)("Damaged AOT code blob entry %u " INTPTR_FORMAT " [%u + %u]", id, p2i(entry), entry_offset, entry_size);
        return nullptr; // Data is damaged, skip
      }
      uint code_off = entry->code_offset();
      // Non-nmethod blobs record code first and name last.
      // sizeof(int) for _reloc_count.
      if (code_off != 0 || entry_size < (sizeof(CodeBlob) + sizeof(int))) {
        log_warning(aot, codecache, stubs)("Damaged code offset in AOT code blob entry %u " INTPTR_FORMAT " [%u + %u], code [%u] ", id, p2i(entry), entry_offset, entry_size, code_off);
        return nullptr;
      }
      uint name_off = entry->name_offset();
      uint name_sz  = entry->name_size();
      if (name_sz == 0 || name_off >= entry_size ||
          name_off < (sizeof(CodeBlob) + sizeof(int)) ||
          name_sz > (entry_size - name_off) ||
          *addr(entry_offset + name_off + name_sz - 1) != '\0') {
        log_warning(aot, codecache, stubs)("Damaged code blob name in AOT code blob entry %u " INTPTR_FORMAT " [%u + %u], name [%u + %u] ", id, p2i(entry), entry_offset, entry_size, name_off, name_sz);
        return nullptr;
      }
      CodeBlob* archived_blob = (CodeBlob*)addr(entry_offset); // + code_off (0)
      if ((kind == AOTCodeEntry::Adapter) && !archived_blob->is_adapter_blob()) {
        log_warning(aot, codecache, stubs)("Damaged code blob kind in AOT code blob entry %u " INTPTR_FORMAT " [%u + %u], code [%u] ", id, p2i(entry), entry_offset, entry_size, code_off);
        return nullptr;
      }
      int blob_size = archived_blob->size();
      uint code_to_name_dist = name_off - code_off;
      // sizeof(int) for the following _reloc_count
      if (blob_size < (int)sizeof(CodeBlob) || (uint)blob_size > (code_to_name_dist - sizeof(int)) ||
          !is_aligned(blob_size, oopSize)) {
        log_warning(aot, codecache, stubs)("Damaged code blob size in AOT code blob entry %u " INTPTR_FORMAT " [%u + %u], code [%u + %d] ", id, p2i(entry), entry_offset, entry_size, code_off, blob_size);
        return nullptr;
      }
    }
  }
  return entry;
}

static bool check_entry(AOTCodeEntry::Kind kind, uint id, uint comp_level, AOTCodeEntry* entry) {
  if (entry->kind() == kind && entry->id() == id) {
    if (kind != AOTCodeEntry::Nmethod || // adapters and stubs have only one version
        // Look only for normal AOT code entry, preload code is handled separately
        (!entry->not_entrant() && (entry->comp_level() == comp_level))) {
      return true; // Found
    }
  }
  return false;
}

AOTCodeEntry* AOTCodeCache::search_entry(AOTCodeEntry::Kind kind, uint id, uint comp_level) {
  assert(_for_use, "sanity");
  uint count = _load_header->entries_count();
  assert(_load_entries != nullptr && _search_entries != nullptr, "should be set in init2");
  // Binary search
  int l = 0;
  int h = count - 1;
  while (l <= h) {
    int mid = (l + h) >> 1;
    int ix = mid * 2;
    uint is = _search_entries[ix];
    if (is == id) {
      uint index = _search_entries[ix + 1];
      if (index >= count) {
        log_warning(aot, codecache)("Damaged entries search table: index %u >= count %u", index, count);
        return nullptr;
      }
      AOTCodeEntry* entry = &(_load_entries[index]);
      if (check_entry(kind, id, comp_level, entry)) {
        return entry; // Found
      }
      // Linear search around
      for (int i = mid - 1; i >= l; i--) { // search back
        ix = i * 2;
        is = _search_entries[ix];
        if (is != id) {
          break;
        }
        index = _search_entries[ix + 1];
        if (index >= count) {
          log_warning(aot, codecache)("Damaged entries search table: index %u >= count %u", index, count);
          return nullptr;
        }
        AOTCodeEntry* entry = &(_load_entries[index]);
        if (check_entry(kind, id, comp_level, entry)) {
          return entry; // Found
        }
      }
      for (int i = mid + 1; i <= h; i++) { // search forward
        ix = i * 2;
        is = _search_entries[ix];
        if (is != id) {
          break;
        }
        index = _search_entries[ix + 1];
        if (index >= count) {
          log_warning(aot, codecache)("Damaged entries search table: index %u >= count %u", index, count);
          return nullptr;
        }
        AOTCodeEntry* entry = &(_load_entries[index]);
        if (check_entry(kind, id, comp_level, entry)) {
          return entry; // Found
        }
      }
      break; // No match found
    } else if (is < id) {
      l = mid + 1;
    } else {
      h = mid - 1;
    }
  }
  return nullptr;
}

AOTCodeEntry* AOTCodeCache::find_preload_entry(uint method_id) {
  assert(is_using_code(), "AOT code caching should be enabled");
  uint count = _load_header->preload_entries_count();
  if (count == 0) {
    return nullptr;
  }
  AOTCodeEntry* preload_entry = (AOTCodeEntry*)addr(_load_header->preload_entries_offset());
  uint* preload_table = (uint*)addr(_load_header->preload_table_offset());

  // Binary search
  uint l = 0;
  uint h = count;
  while (l < h) {
    uint mid = l + ((h - l) >> 1);
    uint index = preload_table[mid];
    if (index >= count) {
      log_warning(aot, codecache)("Damaged preload table: index %u >= count %u", index, count);
      return nullptr;
    }
    uint id = preload_entry[index].id();
    if (id < method_id) {
      l = mid + 1;
    } else {
      h = mid;
    }
  }
  if (l == count) {
    return nullptr;
  }
  uint index = preload_table[l];
  if (index >= count) {
    log_warning(aot, codecache)("Damaged preload table: index %u >= count %u", index, count);
    return nullptr;
  }
  AOTCodeEntry* entry = &preload_entry[index];
  return (entry->for_preload() && entry->id() == method_id) ? entry : nullptr;
}

void AOTCodeCache::invalidate_entry(AOTCodeEntry* entry) {
  assert(entry!= nullptr, "all entries should be read already");
  if (entry->try_set_not_entrant()) {
    return; // Someone invalidated it already
  }
#ifdef ASSERT
  assert(_load_entries != nullptr, "sanity");
  assert(entry->is_loaded() || entry->for_preload(), "invalidate only AOT code in use or a preload code");
  bool found = false;
  uint i = 0;
  uint count = 0;
  if (entry->for_preload()) {
    count = _load_header->preload_entries_count();
    AOTCodeEntry* preload_entry = (AOTCodeEntry*)addr(_load_header->preload_entries_offset());
    for (; i < count; i++) {
      if (entry == &preload_entry[i]) {
        break;
      }
    }
  } else {
    count = _load_header->entries_count();
    for(; i < count; i++) {
      if (entry == &(_load_entries[i])) {
        break;
      }
    }
  }
  found = (i < count);
  assert(found, "entry should exist");
#endif // ASSERT

  uint name_offset = entry->offset() + entry->name_offset();
  const char* name = _load_buffer + name_offset;
  uint level       = entry->comp_level();
  uint comp_id     = entry->comp_id();
  bool for_preload = entry->for_preload();
  bool clinit_brs  = entry->has_clinit_barriers();
  log_info(aot, codecache, nmethod)("Invalidated entry for '%s' (comp_id %d, comp_level %d, hash: " UINT32_FORMAT_X_0 "%s%s)",
                                    name, comp_id, level, entry->id(), (for_preload ? "P" : "A"), (clinit_brs ? ", has clinit barriers" : ""));

  if (!for_preload && (entry->comp_level() == CompLevel_full_optimization)) {
    // Invalidate preload code if normal AOT C2 code is invalidated,
    // most likely because some dependencies changed during run.
    // We can still use normal AOT code if preload code is
    // invalidated - normal AOT code has less restrictions.
    AOTCodeEntry* preload_entry = find_preload_entry(entry->id());
    if (preload_entry != nullptr) {
      assert(preload_entry->for_preload(), "expecting only such entries here");
      invalidate_entry(preload_entry);
    }
  }
}

// +1 for preload code
const int AOTCompLevel_count = CompLevel_count + 1; // 6 levels indexed from 0 to 5

struct AOTCodeEntryStats {
private:
  uint _kind_cnt[AOTCodeEntry::Kind_count];
  uint _nmethod_cnt[AOTCompLevel_count];
  uint _clinit_barriers_cnt;

public:
  static void check_kind(uint kind) {
    assert(kind > AOTCodeEntry::None && kind < AOTCodeEntry::Kind_count, "Invalid AOTCodeEntry kind %d", kind);
  }
  static void check_complevel(uint lvl) {
    assert(lvl > CompLevel_none && lvl < AOTCompLevel_count, "Invalid compilation level %d", lvl);
  }

  void inc_entry_cnt(uint kind)  { check_kind(kind); _kind_cnt[kind] += 1; }
  void inc_nmethod_cnt(uint lvl) { check_complevel(lvl); _nmethod_cnt[lvl] += 1; }
  void inc_clinit_barriers_cnt() { _clinit_barriers_cnt += 1; }

  AOTCodeEntryStats() {
    memset(this, 0, sizeof(AOTCodeEntryStats));
  }

  void collect_entry_stats(AOTCodeEntry* entry) {
    inc_entry_cnt(entry->kind());
    if (entry->is_nmethod()) {
      entry->for_preload() ? inc_nmethod_cnt(AOTCompLevel_count-1)
                           : inc_nmethod_cnt(entry->comp_level());
      if (entry->has_clinit_barriers()) {
        inc_clinit_barriers_cnt();
      }
    }
  }

  uint entry_count(uint kind)  const { check_kind(kind); return _kind_cnt[kind]; }
  uint nmethod_count(uint lvl) const { check_complevel(lvl); return _nmethod_cnt[lvl]; }
  uint clinit_barriers_count() const { return _clinit_barriers_cnt; }
};

static int uint_cmp(const void *i, const void *j) {
  uint a = *(uint *)i;
  uint b = *(uint *)j;
  return a > b ? 1 : a < b ? -1 : 0;
}

static int preload_cmp(const void *i, const void *j) {
  AOTCodeEntry* ea = *(AOTCodeEntry**)i;
  AOTCodeEntry* eb = *(AOTCodeEntry**)j;
  uint a = ea->comp_id();
  uint b = eb->comp_id();
  return a > b ? 1 : a < b ? -1 : 0;
}

bool AOTCodeCache::finish_write() {
  if (!align_write()) {
    return false;
  }
  // End of AOT code
  uint code_size = _write_position;
  uint strings_offset = code_size;
  int strings_count = store_strings();
  if (strings_count < 0) {
    return false;
  }
  if (!align_write()) {
    return false;
  }
  uint strings_size = _write_position - strings_offset;

  uint code_count = _store_entries_cnt;
  if (code_count == 0) {
    log_info(aot, codecache, exit)("AOT Code Cache was not created: no entries");
    return false; // Nothing to write
  }
  {
    _aot_code_directory = CachedCodeDirectory::create();
    assert(_aot_code_directory != nullptr, "Sanity check");

    uint header_size = (uint)align_up(sizeof(AOTCodeCache::Header), DATA_ALIGNMENT);
    uint search_count = code_count * 2;
    uint search_size = search_count * sizeof(uint);
    uint preload_table_size = code_count * sizeof(uint);
    uint entries_size = (uint)align_up(code_count * sizeof(AOTCodeEntry), DATA_ALIGNMENT); // In bytes
    // _write_position should include code and strings
    uint code_alignment = code_count * DATA_ALIGNMENT; // We align_up code size when storing it.
    uint total_size = header_size + _write_position + code_alignment + search_size + preload_table_size + entries_size;
    assert(total_size < max_aot_code_size(), "AOT Code size (" UINT32_FORMAT " bytes) is greater than AOTCodeMaxSize(" UINT32_FORMAT " bytes).", total_size, max_aot_code_size());

    // Allocate in AOT Cache buffer
    char* buffer = (char *)AOTCacheAccess::allocate_aot_code_region(total_size + DATA_ALIGNMENT);
    assert(buffer != nullptr, "CDS should already throw OOM error");
    char* start = align_up(buffer, DATA_ALIGNMENT);
    char* current = start + header_size; // Skip header

    // Create ordered search table for entries [id, index];
    uint* search = NEW_C_HEAP_ARRAY(uint, search_count, mtCode);

    AOTCodeEntry* entries_address = _store_entries; // Pointer to latest entry
    AOTCodeEntryStats stats;
    uint max_size = 0;

    // First, sort preload entries based on compile_id.
    AOTCodeEntry** preload_sorted = NEW_C_HEAP_ARRAY(AOTCodeEntry*, code_count, mtCode);
    uint preload_entries_cnt = 0;
    // AOTCodeEntry entries were allocated in reverse in store buffer.
    // Process them in reverse order to cache first code first.
    for (int i = code_count - 1; i >= 0; i--) {
      AOTCodeEntry* entry = &entries_address[i];
      if (entry->for_preload()) {
        assert(!entry->not_entrant(), "AOT code should not be not_entrant during assembly phase");
        preload_sorted[preload_entries_cnt] = entry;
        stats.collect_entry_stats(entry);
        preload_entries_cnt++;
      }
    }
    if (preload_entries_cnt > 0) {
      qsort(preload_sorted, preload_entries_cnt, sizeof(AOTCodeEntry*), preload_cmp);
    }
    // Store AOTCodeEntry for preload code first.
    current = align_up(current, DATA_ALIGNMENT);
    uint preload_entries_offset = current - start;
    AOTCodeEntry* preload_entries = (AOTCodeEntry*)current;
    for (int i = 0; i < (int)preload_entries_cnt; i++) {
      AOTCodeEntry* entry = preload_sorted[i];
      assert(entry->for_preload(), "sanity");
      copy_bytes((const char*)entry, (address)current, sizeof(AOTCodeEntry));
      current += sizeof(AOTCodeEntry);
    }

    // Now write the data for preload AOTCodeEntry
    current = align_up(current, DATA_ALIGNMENT);
    for (int i = 0; i < (int)preload_entries_cnt; i++) {
      AOTCodeEntry* entry = &preload_entries[i];
      uint size = align_up(entry->size(), DATA_ALIGNMENT);
      if (size > max_size) {
        max_size = size;
      }
      copy_bytes((_store_buffer + entry->offset()), (address)current, size);
      entry->set_offset(current - start); // New offset
      current += size;
    }
    FREE_C_HEAP_ARRAY(preload_sorted);

    current = align_up(current, DATA_ALIGNMENT);
    uint preload_table_offset = current - start;
    if (preload_entries_cnt > 0) {
      // Create ordered search table for preload entries [id].
      // The table is used only in AOTCodeCache::invalidate_entry().
      uint* preload_table = NEW_C_HEAP_ARRAY(uint, preload_entries_cnt, mtCode);
      for (int i = 0; i < (int)preload_entries_cnt; i++) {
        preload_table[i] = i;
      }
      // Sort preload entry indices based on _id (Method's offset in AOT cache).
      QuickSort::sort(preload_table, preload_entries_cnt,
                      [preload_entries](uint i, uint j) {
                        uint a = preload_entries[i].id();
                        uint b = preload_entries[j].id();
                        return a > b ? 1 : a < b ? -1 : 0;
                      });
      uint sz = preload_entries_cnt * sizeof(uint);
      copy_bytes((const char*)preload_table, (address)current, sz);
      current += sz;
      FREE_C_HEAP_ARRAY(preload_table);
    }

    // Store the rest of AOTCodeEntry
    uint entries_count = 0;
    current = align_up(current, DATA_ALIGNMENT);
    uint new_entries_offset = current - start;
    AOTCodeEntry* code_entries = (AOTCodeEntry*)current;
    for (int i = code_count - 1; i >= 0; i--) {
      AOTCodeEntry* entry = &entries_address[i];
      if (entry->for_preload()) {
        continue;
      }
      assert(!entry->not_entrant(), "AOT code should not be not_entrant during assembly phase");
      copy_bytes((const char*)entry, (address)current, sizeof(AOTCodeEntry));
      stats.collect_entry_stats(entry);
      current += sizeof(AOTCodeEntry);
      search[entries_count*2 + 0] = entry->id();
      search[entries_count*2 + 1] = entries_count;
      entries_count++;
    }

    // Now write the data for AOTCodeEntry
    current = align_up(current, DATA_ALIGNMENT);
    for (int i = 0; i < (int)entries_count; i++) {
      AOTCodeEntry* entry = &code_entries[i];
      uint size = align_up(entry->size(), DATA_ALIGNMENT);
      if (size > max_size) {
        max_size = size;
      }
      copy_bytes((_store_buffer + entry->offset()), (address)current, size);
      entry->set_offset(current - start); // New offset
      current += size;
    }

    uint total_entries_cnt = preload_entries_cnt + entries_count;
    assert(total_entries_cnt == code_count, "%d != %d", total_entries_cnt, code_count);

    current = align_up(current, DATA_ALIGNMENT);
    uint search_table_offset = current - start;
    if (entries_count > 0) {
      // Sort and store search table
      qsort(search, entries_count, 2*sizeof(uint), uint_cmp);
      search_size = 2 * entries_count * sizeof(uint);
      copy_bytes((const char*)search, (address)current, search_size);
      current += search_size;
    }
    FREE_C_HEAP_ARRAY(search);

    // Write strings
    if (strings_count > 0) {
      copy_bytes((_store_buffer + strings_offset), (address)current, strings_size);
      strings_offset = (current - start); // New offset
      current += strings_size;
    } else {
      strings_offset = (current - start); // New offset
    }

    // align end to get aligned size
    current = align_up(current, DATA_ALIGNMENT);
    uint size = (current - start);
    assert(size <= total_size, "%d > %d", size , total_size);

    uint extrs_len  = _table->extrs_length();
    uint extrs2_len = _table->extrs2_length();
    assert(_table->final_extrs_length() == extrs_len, "%u != %u",
           _table->final_extrs_length(), extrs_len);

    // Finalize header
    AOTCodeCache::Header* header = (AOTCodeCache::Header*)start;
    header->init(size,
                 preload_entries_cnt, preload_entries_offset, preload_table_offset,
                 entries_count, new_entries_offset, search_table_offset,
                 (uint)strings_count, strings_offset,
                 stats.entry_count(AOTCodeEntry::Adapter), stats.entry_count(AOTCodeEntry::SharedBlob),
                 stats.entry_count(AOTCodeEntry::StubGenBlob), stats.entry_count(AOTCodeEntry::C1Blob),
                 stats.entry_count(AOTCodeEntry::C2Blob),
                 extrs2_len, extrs_len);

    _aot_code_directory->set_aot_code_data(size, start);

    log_stats_on_exit(stats);
    LogStreamHandle(Info, aot, codecache, exit) log;
    if (log.is_enabled()) {
      log.print_cr("  AOT code cache size: %u bytes", size);
      log.print_cr("    header size:        %u", header_size);
      log.print_cr("    total code size:    %u (max code's size: %u)", code_size, max_size);
      log.print_cr("    entries size:       %u", entries_size);
      log.print_cr("    entry search table: %u", search_size);
      log.print_cr("    C strings size:     %u", strings_size);
      log.print_cr("Wrote %d AOT code entries to AOT Code Cache", total_entries_cnt);
    }
  }
  return true;
}

//------------------Store/Load AOT code ----------------------

// It is called during production run too to publish stub addresses.
bool AOTCodeCache::store_code_blob(CodeBlob& blob, AOTCodeEntry::Kind entry_kind, uint id, const char* name, AOTStubData* stub_data, CodeBuffer* code_buffer) {
  assert(AOTCodeEntry::is_valid_entry_kind(entry_kind), "invalid entry_kind %d", entry_kind);

  // we only expect stub data and a code buffer for a multi stub blob
  bool is_multi_stub = AOTCodeEntry::is_multi_stub_blob(entry_kind);
  assert(is_multi_stub == (stub_data != nullptr),
         "entry_kind %d does not match stub_data pointer %p",
         entry_kind, stub_data);

  assert((stub_data == nullptr) == (code_buffer == nullptr),
         "stub data and code buffer must both be null or both non null");

  // we need to take a lock to prevent race between compiler threads generating AOT code
  // and the main thread generating adapter
  MutexLocker ml(Compile_lock);
  if (!is_on() || (is_on_for_dump() && _aot_code_directory != nullptr)) {
    return false; // AOT code cache was already dumped or failed.
  }

  // If this is a stub and the cache is on for either load or dump we
  // need to insert the stub entries into the AOTCacheAddressTable so
  // that relocs which refer to entries defined by this blob get
  // translated correctly.
  //
  // Entry insertion needs to be be done up front before writing the
  // blob because some blobs rely on internal daisy-chain references
  // from one entry to another.
  //
  // Entry insertion also needs to be done even if the cache is open
  // for use but not for dump. This may be needed when an archived
  // blob omits some entries -- either because of a config change or a
  // load failure -- with the result that the entries end up being
  // generated. These generated entry addresses may be needed to
  // resolve references from subsequently loaded blobs (for either
  // stubs or nmethods).

  if (is_on() && AOTCodeEntry::is_blob(entry_kind)) {
    publish_stub_addresses(blob, (BlobId)id, stub_data);
  }

  AOTCodeCache* cache = open_for_dump();
  if (cache == nullptr) {
    return false;
  }
  if (AOTCodeEntry::is_adapter(entry_kind) && !is_dumping_adapter()) {
    return false;
  }
  if (AOTCodeEntry::is_blob(entry_kind) && !is_dumping_stub()) {
    return false;
  }
  log_debug(aot, codecache, stubs)("Writing blob '%s' (id=%u, kind=%s) to AOT Code Cache",
                                   name, id, aot_code_entry_kind_name[entry_kind]);

#ifdef ASSERT
  LogStreamHandle(Trace, aot, codecache, stubs) log;
  if (log.is_enabled()) {
    FlagSetting fs(PrintRelocations, true);
    blob.print_on(&log);
  }
#endif

  if (!cache->align_write()) {
    return false;
  }
  uint entry_position = cache->_write_position;

  uint blob_offset = cache->_write_position - entry_position;
  // Code blob's size is aligned to oopSize
  address archive_buffer = cache->reserve_bytes(blob.size());
  if (archive_buffer == nullptr) {
    return false;
  }
  CodeBlob::archive_blob(&blob, archive_buffer);

  // For a relocatable code blob its relocations are linked from the
  // blob. However, for a non-relocatable (stubgen) blob we only have
  // transient relocations attached to the code buffer that are added
  // in order to support AOT-load time patching. in either case, we
  // need to explicitly save these relocs when storing the blob to the
  // archive so we can then reload them and reattach them to either
  // the blob or to a code buffer when we reload the blob into a
  // production JVM.
  //
  // Either way we are then in a position to iterate over the relocs
  // and AOT patch the ones that refer to code that may move between
  // assembly and production time. We also need to save and restore
  // AOT address table indexes for the target addresses of affected
  // relocs. That happens below.

  int reloc_count;
  address reloc_data;
  if (is_multi_stub) {
    CodeSection* cs = code_buffer->code_section(CodeBuffer::SECT_INSTS);
    reloc_count = (cs->has_locs() ? cs->locs_count() : 0);
    reloc_data = (reloc_count > 0 ? (address)cs->locs_start() : nullptr);
  } else {
    reloc_count = blob.relocation_size() / sizeof(relocInfo);
    reloc_data = (address)blob.relocation_begin();
  }

  if (!cache->write_int(reloc_count)) {
    return false;
  }
  bool store_relocations = (reloc_count > 0);
  if (store_relocations) {
    if (is_multi_stub) {
      // align to heap word size before writing the relocs so we can
      // install them into a code buffer when they get restored
      if (!cache->align_write()) {
        return false;
      }
    }
    uint reloc_data_size = (uint)(reloc_count * sizeof(relocInfo));
    if (!cache->write_bytes(reloc_data, reloc_data_size)) {
      return false;
    }
  }

  bool has_oop_maps = false;
  if (blob.oop_maps() != nullptr) {
    if (!cache->write_oop_map_set(blob)) {
      return false;
    }
    has_oop_maps = true;
  }

  // In the case of a multi-stub blob we need to write start, end,
  // secondary entries and extras. For any other blob entry addresses
  // beyond the blob start will be stored in the blob as offsets.
  uint embedded_stub_offset = 0;
  if (stub_data != nullptr) {
    if (!cache->write_stub_data(blob, stub_data, &embedded_stub_offset)) {
      return false;
    }
  }

  // All addresses referenced by the blob have now been added to the address
  // table, so their IDs can be recorded in the relocation data.

  // Don't skip assert for unknown external address in adapter and stub code.
  bool assert_for_unknown_address = true;

  bool write_ok = true;
  if (store_relocations) {
    if (is_multi_stub) {
      CodeSection* cs = code_buffer->code_section(CodeBuffer::SECT_INSTS);
      RelocIterator iter(cs);
      write_ok = cache->write_relocations(blob, iter, assert_for_unknown_address);
    } else {
      RelocIterator iter(&blob);
      write_ok = cache->write_relocations(blob, iter, assert_for_unknown_address);
    }
  }

  if (!write_ok) {
    if (!cache->failed()) {
      // We may miss an address in AOT table - skip this code blob.
      cache->set_write_position(entry_position);
    }
    return false;
  }

#ifndef PRODUCT
  // Write asm remarks and dbg strings after relocation info
  if (!cache->write_asm_rem_and_dbg_str(blob.asm_remarks(), blob.dbg_strings())) {
    return false;
  }
#endif /* PRODUCT */

  // Write name after code comments
  uint name_offset = cache->_write_position - entry_position;
  uint name_size = (uint)strlen(name) + 1; // Includes '/0'
  if (!cache->write_bytes(name, name_size)) {
    return false;
  }

  uint entry_size = cache->_write_position - entry_position;

  AOTCodeEntry* entry = new(cache) AOTCodeEntry(entry_kind, encode_id(entry_kind, id),
                                                entry_position, entry_size, name_offset, name_size,
                                                blob_offset, has_oop_maps);
  if (embedded_stub_offset != 0) {
    entry->set_embedded_stub_offset(embedded_stub_offset - entry_position);
  }
  log_debug(aot, codecache, stubs)("Wrote code blob '%s' (id=%u, kind=%s) to AOT Code Cache", name, id, aot_code_entry_kind_name[entry_kind]);
  return true;
}

bool AOTCodeCache::store_adapter(CodeBlob& blob, uint id, const char* name) {
  return store_code_blob(blob, AOTCodeEntry::Adapter, id, name, nullptr, nullptr);
}

bool AOTCodeCache::store_code_blob(CodeBlob& blob, AOTCodeEntry::Kind entry_kind, BlobId id) {
  assert(AOTCodeEntry::is_single_stub_blob(entry_kind),
         "wrong entry kind for blob %u '%s'", (uint)id, StubInfo::name(id));
  return store_code_blob(blob, entry_kind, (uint)id, StubInfo::name(id), nullptr, nullptr);
}

bool AOTCodeCache::store_multi_stub_blob(CodeBlob& blob, BlobId id, AOTStubData* stub_data, CodeBuffer* code_buffer) {
  return store_code_blob(blob, AOTCodeEntry::StubGenBlob, (uint)id, StubInfo::name(id), stub_data, code_buffer);
}

bool AOTCodeCache::write_stub_data(CodeBlob& blob, AOTStubData* stub_data, uint* stubs_offset) {
  if (!align_write_int()) {
    return false;
  }

  if (stubs_offset != nullptr) {
    *stubs_offset = _write_position;
  }

  uint* count_ptr = (uint *)reserve_bytes(sizeof(uint));
  if (count_ptr == nullptr) {
    return false;
  }
  uint count = 0;

  BlobId blob_id = stub_data->blob_id();
  StubId stub_id = StubInfo::stub_base(blob_id);
  assert(sizeof(StubId) == sizeof(int), "sanity");
  address blob_base = blob.code_begin();
  int stub_cnt = StubInfo::stub_count(blob_id);

  LogStreamHandle(Trace, aot, codecache, stubs) log;

  if (log.is_enabled()) {
    log.print_cr("======== Stub data starts at offset %d", _write_position);
  }

  for (int i = 0; i < stub_cnt; i++, stub_id = StubInfo::next_in_blob(blob_id, stub_id)) {
    // for each stub we find in the ranges list we write an int
    // sequence <stubid,start,end,N,offset1, ... offsetN> where
    //
    // - start_pos is the stub start address encoded as a code section offset
    //
    // - end is the stub end address encoded as an offset from start
    //
    // - N counts the number of stub-local entries/extras
    //
    // - offseti is a stub-local entry/extra address encoded as len for
    // a null address otherwise as an offset in range [1,len-1]

    StubAddrRange& range = stub_data->get_range(i);
    GrowableArray<address>& addresses = stub_data->address_array();
    int base = range.start_index();
    if (base >= 0) {
      if (!write_int(checked_cast<int>(stub_id))) {
        return false;
      }
      count++;
      address start = addresses.at(base);
      assert (blob_base <= start, "sanity");
      uint offset = (uint)(start - blob_base);
      if (!write_int(offset)) {
        return false;
      }
      count++;
      address end = addresses.at(base + 1);
      assert (start < end, "sanity");
      offset = (uint)(end - start);
      if (!write_int(offset)) {
        return false;
      }
      count++;
      // write number of secondary and extra entries
      int range_count =  range.count() - 2;
      if (!write_int(range_count)) {
        return false;
      }
      count++;
      for (int j = 0; j < range_count; j++) {
        address next = addresses.at(base + 2 + j);
        if (next != nullptr) {
          // n.b. This maps next == end to the stub length which
          // means we will reconstitute the address as nullptr. That
          // happens when we have a handler range covers the end of
          // a stub and needs to be handled specially by the client
          // that restores the extras.
          assert(start <= next && next <= end, "sanity");
          offset = (uint)(next - start);
        } else {
          // this can happen when a stub is not generated or an
          // extra is the common handler target
          offset = NULL_ADDRESS_MARKER;
        }
        if (!write_int(offset)) {
          return false;
        }
        count++;
      }
      if (log.is_enabled()) {
        log.print_cr("======== wrote stub %s and %d addresses up to offset %d",
                     StubInfo::name(stub_id), range.count(), _write_position);
      }
    }
  }
  // we should have exhausted all stub ids in the blob
  assert(stub_id == StubId::NO_STUBID, "sanity");
  // write NO_STUBID as an end marker
  if (!write_int(checked_cast<int>(stub_id))) {
    return false;
  }
  count++;
  *count_ptr = count;

  if (log.is_enabled()) {
    log.print_cr("======== Stub data ends at offset %d", _write_position);
  }

  return true;
}

CodeBlob* AOTCodeCache::load_code_blob(AOTCodeEntry::Kind entry_kind, uint id, const char* name, AOTStubData* stub_data) {
  AOTCodeCache* cache = open_for_use();
  if (cache == nullptr) {
    return nullptr;
  }
  assert(AOTCodeEntry::is_valid_entry_kind(entry_kind), "invalid entry_kind %d", entry_kind);

  assert(AOTCodeEntry::is_multi_stub_blob(entry_kind) == (stub_data != nullptr),
         "entry_kind %d does not match stub_data pointer %p",
         entry_kind, stub_data);

  if (AOTCodeEntry::is_adapter(entry_kind) && !is_using_adapter()) {
    return nullptr;
  }
  if (AOTCodeEntry::is_blob(entry_kind) && !is_using_stub()) {
    return nullptr;
  }
  log_debug(aot, codecache, stubs)("Loading blob '%s' (id=%u, kind=%s) from AOT Code Cache",
                                   name, id, aot_code_entry_kind_name[entry_kind]);

  AOTCodeEntry* entry = cache->find_entry(entry_kind, encode_id(entry_kind, id));
  if (entry == nullptr) {
    return nullptr;
  }
  AOTCodeReader reader(cache, entry, nullptr);
  CodeBlob* blob = reader.compile_code_blob(name, entry_kind, id, stub_data);

  log_debug(aot, codecache, stubs)("%s blob '%s' (id=%u, kind=%s) from AOT Code Cache",
                                   (blob == nullptr? "Failed to load" : "Loaded"), name, id,
                                   aot_code_entry_kind_name[entry_kind]);
  return blob;
}

CodeBlob* AOTCodeCache::load_adapter(uint id, const char* name) {
  return load_code_blob(AOTCodeEntry::Adapter, id, name, nullptr);
}

CodeBlob* AOTCodeCache::load_code_blob(AOTCodeEntry::Kind entry_kind, BlobId id) {
  assert(AOTCodeEntry::is_single_stub_blob(entry_kind),
         "wrong entry kind for blob %u %s", (uint)id, StubInfo::name(id));
  return load_code_blob(entry_kind, (uint)id, StubInfo::name(id), nullptr);
}

CodeBlob* AOTCodeCache::load_multi_stub_blob(BlobId id, AOTStubData* stub_data) {
  return load_code_blob(AOTCodeEntry::StubGenBlob, (uint)id, StubInfo::name(id), stub_data);
}

// Cached code blob layout
// - copy of CodeBlob
// - reloc_count
// - relocations
// - oop maps
// - multi-stub blob data
//   - count
//   - int[]
// - id_for_relocations array
// - asm_remarks
// - dbg_strings
// - name

CodeBlob* AOTCodeReader::compile_code_blob(const char* name, AOTCodeEntry::Kind entry_kind, int id, AOTStubData* stub_data) {
  bool is_multi_stub = AOTCodeEntry::is_multi_stub_blob(entry_kind);

  // Read name. Name's bound checks were done in find_entry().
  uint name_offset = _entry->name_offset();
  const char* stored_name = (const char*)addr(name_offset);
  if (strcmp(stored_name, name) != 0) {
    log_warning(aot, codecache, stubs)("Saved blob's name '%s' is different from the expected name '%s'",
                                       stored_name, name);
    set_lookup_failed("Saved blob's name is different"); // Skip this blob
    return nullptr;
  }
  _name = stored_name;

  // Name was recorded last in this entry. Use its offset as read limit.
  _read_limit = name_offset;

  // Read archived code blob and related info.
  // Code's bound checks were done in find_entry().
  assert(_entry->code_offset() == _read_position, "code offset for non-nmethod code blobs should be 0");
  CodeBlob* archived_blob = (CodeBlob*)position_addr();
  if (!update_read_position(archived_blob->size())) {
    return nullptr;
  }

  if (!read_int(&_reloc_count)) {
    return nullptr;
  }
  int blob_reloc_count = (int)(archived_blob->relocation_size() / sizeof(relocInfo));
  if (!is_multi_stub &&_reloc_count != blob_reloc_count) {
    log_warning(aot, codecache, stubs)("Saved blob '%s' has different relocation count %d vs cached %d ",
                                       name, blob_reloc_count, _reloc_count);
    set_lookup_failed("Saved blob's relocation count is different"); // Skip this blob
    return nullptr;
  }
  bool load_relocations = (_reloc_count > 0);

  if (load_relocations) {
    if (is_multi_stub) {
      // position of relocs will have been aligned to heap word size so
      // we can install them into a code buffer
      if (!align_read_position(DATA_ALIGNMENT)) {
        return nullptr;
      }
    }
    uint reloc_size = _reloc_count * sizeof(relocInfo);
    if (!get_set_read_position(&_reloc_data, reloc_size)) {
      return nullptr;
    }
  }

  if (_entry->has_oop_maps()) {
    _oop_maps = read_oop_map_set();
    if (_oop_maps == nullptr) {
      return nullptr;
    }
  }

  if (stub_data != nullptr) {
    if (!read_int(&_cached_stub_data_count)) {
      return nullptr;
    }
    if (!is_valid_count(_cached_stub_data_count)) {
      set_lookup_failed("Damaged AOT blob: invalid stub data count");
      return nullptr;
    }
    uint stub_data_size = (uint)_cached_stub_data_count * sizeof(uint);
    if (!get_set_read_position((address*)&_cached_stub_data, stub_data_size)) {
      return nullptr;
    }
  }

  if (load_relocations) {
    if (!read_int(&_id_for_reloc_count)) {
      return nullptr;
    }
    if (!is_valid_count(_id_for_reloc_count)) {
      set_lookup_failed("Damaged AOT blob: invalid reloc count");
      return nullptr;
    }
    uint id_for_reloc_size = (uint)_id_for_reloc_count * sizeof(uint);
    if (!get_set_read_position((address*)&_id_for_reloc, id_for_reloc_size)) {
      return nullptr;
    }
  }

#ifndef PRODUCT
  if (!read_asm_rem_and_dbg_str()) {
    return nullptr;
  }
#endif

  if (_read_position != _read_limit) {
    assert(false, " _read_position '%u' != _read_limit '%u'", _read_position, _read_limit);
    set_lookup_failed("Damaged AOT code blob: unaccounted data");
    return nullptr;
  }

  // record current context for use by that callback
  _stub_data = stub_data;
  _entry_kind = entry_kind;
  _id = id;

  // CodeBlob::restore() calls AOTCodeReader::restore()

  CodeBlob* code_blob = CodeBlob::create(archived_blob, this);

  if (code_blob == nullptr) { // no space left in CodeCache
    return nullptr;
  }

#ifdef ASSERT
  LogStreamHandle(Trace, aot, codecache, stubs) log;
  if (log.is_enabled()) {
    FlagSetting fs(PrintRelocations, true);
    code_blob->print_on(&log);
  }
#endif
  return code_blob;
}

void AOTCodeReader::restore(CodeBlob* code_blob) {
  precond(AOTCodeCache::is_on_for_use());
  precond(_name != nullptr);
  precond(_reloc_data != nullptr || _reloc_count == 0);

  bool is_multi_stub = AOTCodeEntry::is_multi_stub_blob(_entry_kind);
  code_blob->set_name(_name);
  // Saved relocations need restoring except for the case of a
  // multi-stub blob which has no runtime relocations. However, we may
  // still have saved some (re-)load time relocs that were attached to
  // the generator's code buffer. We don't attach them to the blob but
  // they get processed below by read_relocations.
  if (!is_multi_stub) {
    // Allocates space for mutable data and copy relocation data
    code_blob->restore_mutable_data(_reloc_data);
  }
  code_blob->set_oop_maps(_oop_maps);

  // if this is a multi stub blob load its entries
  if (AOTCodeEntry::is_blob(_entry_kind)) {
    BlobId blob_id = static_cast<BlobId>(_id);
    if (StubInfo::is_stubgen(blob_id)) {
      assert(_stub_data != nullptr, "sanity");
      read_stub_data(code_blob, _stub_data);
    }
    // publish entries found either in stub_data or as offsets in blob
    AOTCodeCache::publish_stub_addresses(*code_blob, blob_id, _stub_data);
  } else if (code_blob->is_nmethod()) {
    nmethod* nm = code_blob->as_nmethod();
    nm->set_compile_id(_compile_id);
    nm->set_aot_code_entry(_entry);
    nm->set_immutable_data(_immutable_data);
    // Restore metadata and oops sections which are used
    // by read_relocations().
    nm->copy_values(_oop_list);
    nm->copy_values(_metadata_list);
  }

  // Now that all the entry points are in the address table we can
  // read all the extra reloc info and fix up any addresses that need
  // patching to adjust for a new location in a new JVM. We can be
  // sure to correctly update all runtime references, including
  // cross-linked stubs that are internally daisy-chained. If
  // relocation fails and we have to re-generate any of the stubs then
  // the entry points for newly generated stubs will get updated,
  // ensuring that any other stubs or nmethods we need to relocate
  // will use the correct address.

  // if we have a relocatable code blob then the relocs are already
  // attached to the blob and we can iterate over it to find the ones
  // we need to patch. With a non-relocatable code blob we need to
  // wrap it with a CodeBuffer and then reattach the relocs to the
  // code buffer.

  if (is_multi_stub) {
    // the blob doesn't have any proper runtime relocs but we can
    // reinstate the AOT-load time relocs we saved from the code
    // buffer that generated this blob in a new code buffer and use
    // the latter to iterate over them
    if (_reloc_count > 0) {
      CodeBuffer code_buffer(code_blob);
      relocInfo* locs = (relocInfo*)_reloc_data;
      code_buffer.insts()->initialize_shared_locs(locs, _reloc_count);
      code_buffer.insts()->set_locs_end(locs + _reloc_count);
      CodeSection* cs = code_buffer.code_section(CodeBuffer::SECT_INSTS);
      RelocIterator reloc_iter(cs);
      read_relocations(code_blob, reloc_iter);
    }
  } else {
    // the AOT-load time relocs will be in the blob's restored relocs
    RelocIterator reloc_iter(code_blob);
    read_relocations(code_blob, reloc_iter, _reloc_imm_oop_list, _reloc_imm_metadata_list);
  }

#ifndef PRODUCT
  code_blob->asm_remarks().init();
  restore_asm_remarks(code_blob->asm_remarks());
  code_blob->dbg_strings().init();
  restore_dbg_strings(code_blob->dbg_strings());
#endif // PRODUCT
}

void AOTCodeReader::read_stub_data(CodeBlob* code_blob, AOTStubData* stub_data) {
  GrowableArray<address>& addresses = stub_data->address_array();
  // Read the list of stub ids and associated start, end, secondary
  // and extra addresses and install them in the stub data.
  //
  // Also insert all start and secondary addresses into the AOTCache
  // address table so we correctly relocate this blob and any followng
  // blobs/nmethods.
  //
  // n.b. if an error occurs and we need to regenerate any of these
  // stubs the address table will be updated as a side-effect of
  // regeneration.

  address blob_base = code_blob->code_begin();
  uint blob_size = (uint)(code_blob->code_end() - blob_base);
  uint offset = (uint)((address)_cached_stub_data - _entry_buffer);
  LogStreamHandle(Trace, aot, codecache, stubs) log;
  if (log.is_enabled()) {
    log.print_cr("======== Stub data starts at offset %u", offset);
  }
  int iter = 0;
  // read stub and entries until we see NO_STUBID
  StubId stub_id = (StubId)_cached_stub_data[iter++];

  // we ought to have at least one saved stub in the blob
  assert(stub_id != StubId::NO_STUBID, "blob %s contains no stubs!", StubInfo::name(stub_data->blob_id()));
  while (stub_id != StubId::NO_STUBID) {
    assert(StubInfo::blob(stub_id) == stub_data->blob_id(), "sanity");
    int idx = StubInfo::stubgen_offset_in_blob(stub_data->blob_id(), stub_id);
    StubAddrRange& range = stub_data->get_range(idx);
    // we should only see a stub once
    assert(range.start_index() < 0, "repeated entry for stub %s", StubInfo::name(stub_id));
    int address_base = addresses.length();
    // start is an offset from the blob base
    uint start = _cached_stub_data[iter++];
    assert(start < blob_size, "stub %s start offset %d exceeds buffer length %d", StubInfo::name(stub_id), start, blob_size);
    address stub_start = blob_base + start;
    addresses.append(stub_start);
    // end is an offset from the stub start
    uint end = _cached_stub_data[iter++];
    assert(start + end <= blob_size, "stub %s end offset %d exceeds remaining buffer length %d", StubInfo::name(stub_id), end, blob_size - start);
    addresses.append(stub_start + end);
    // read count of secondary entries plus extras
    int entries_count = _cached_stub_data[iter++];
    assert(entries_count >= (StubInfo::entry_count(stub_id) - 1), "not enough entries for %s", StubInfo::name(stub_id));
    for (int i = 0; i < entries_count; i++) {
      // entry offset is an offset from the stub start less than or
      // equal to end
      uint entry = _cached_stub_data[iter++];
      if (entry <= end) {
        // entry addresses may not address end but extras can
        assert(entry < end || i >= StubInfo::entry_count(stub_id),
               "entry offset 0x%x exceeds stub length 0x%x for stub %s",
               entry, end, StubInfo::name(stub_id));
        addresses.append(stub_start + entry);
      } else {
        // special case: entry encodes a nullptr
        assert(entry == AOTCodeCache::NULL_ADDRESS_MARKER, "stub %s entry offset %d lies beyond stub end %d and does not equal NULL_ADDRESS_MARKER", StubInfo::name(stub_id), entry, end);
        addresses.append(nullptr);
      }
    }
    if (log.is_enabled()) {
      log.print_cr("======== read stub %s and %d addresses up to offset %d",
                   StubInfo::name(stub_id),  2 + entries_count, (int)(offset + iter*sizeof(uint)));
    }
    range.init_entry(address_base, 2 + entries_count);
    // move on to next stub or NO_STUBID
    stub_id = (StubId)_cached_stub_data[iter++];
  }
  if (log.is_enabled()) {
    log.print_cr("======== Stub data ends at offset %d", (int)(offset + iter * sizeof(uint)));
  }
  assert(iter == _cached_stub_data_count, "%u != %u", iter, _cached_stub_data_count);
}

void AOTCodeCache::publish_external_addresses(GrowableArray<address>& addresses) {
  DEBUG_ONLY( _passed_init2 = true; )
  if (opened_cache == nullptr) {
    return;
  }

  cache()->_table->add_external_addresses(addresses);
}

void AOTCodeCache::publish_stub_addresses(CodeBlob &code_blob, BlobId blob_id, AOTStubData *stub_data) {
  if (stub_data != nullptr) {
    // register all entries in stub
    assert(StubInfo::stub_count(blob_id) > 1,
           "multiple stub data provided for single stub blob %s",
           StubInfo::name(blob_id));
    assert(blob_id == stub_data->blob_id(),
           "blob id %s does not match id in stub data %s",
           StubInfo::name(blob_id),
           StubInfo::name(stub_data->blob_id()));
    // iterate over all stubs in the blob
    StubId stub_id = StubInfo::stub_base(blob_id);
    int stub_cnt = StubInfo::stub_count(blob_id);
    GrowableArray<address>& addresses = stub_data->address_array();
    for (int i = 0; i < stub_cnt; i++) {
      assert(stub_id != StubId::NO_STUBID, "sanity");
      StubAddrRange& range = stub_data->get_range(i);
      int base = range.start_index();
      if (base >= 0) {
        cache()->add_stub_entries(stub_id, addresses.at(base), &addresses, base + 2);
      }
      stub_id = StubInfo::next_in_blob(blob_id, stub_id);
    }
    // we should have exhausted all stub ids in the blob
    assert(stub_id == StubId::NO_STUBID, "sanity");
  } else {
    // register entry or entries for a single stub blob
    StubId stub_id = StubInfo::stub_base(blob_id);
    assert(StubInfo::stub_count(blob_id) == 1,
           "multiple stub blob %s provided without stub data",
           StubInfo::name(blob_id));
    address start = code_blob.code_begin();
    if (StubInfo::entry_count(stub_id) == 1) {
      assert(!code_blob.is_deoptimization_stub(), "expecting multiple entries for stub %s", StubInfo::name(stub_id));
      // register the blob base address as the only entry
      cache()->add_stub_entries(stub_id, start);
    } else {
      assert(code_blob.is_deoptimization_stub(), "only expecting one entry for stub %s", StubInfo::name(stub_id));
      DeoptimizationBlob *deopt_blob = code_blob.as_deoptimization_blob();
      assert(deopt_blob->unpack() == start, "unexpected offset 0x%x for deopt stub entry", (int)(deopt_blob->unpack() - start));
      GrowableArray<address> addresses;
      addresses.append(deopt_blob->unpack_with_exception());
      addresses.append(deopt_blob->unpack_with_reexecution());
      addresses.append(deopt_blob->unpack_with_exception_in_tls());
      cache()->add_stub_entries(stub_id, start, &addresses, 0);
    }
  }
}

AOTCodeEntry* AOTCodeCache::store_nmethod(nmethod* nm, GrowableArray<ciMethod*>* java_callees,
                                          AbstractCompiler* compiler, bool for_preload) {
  if (!is_dumping_code()) {
    return nullptr;
  }
  assert(CDSConfig::is_dumping_aot_code(), "should be called only when allowed");
  AOTCodeCache* cache = open_for_dump();
  precond(cache != nullptr);
  precond(!nm->is_osr_method()); // AOT compilation is requested only during AOT cache assembly phase
  if (!compiler->is_c1() && !compiler->is_c2()) {
    // Only c1 and c2 compilers
    return nullptr;
  }
  int comp_level = nm->comp_level();
  if (comp_level == CompLevel_full_profile) {
    // Do not cache C1 compiles with full profile i.e. tier3
    return nullptr;
  }
  assert(comp_level == CompLevel_simple || comp_level == CompLevel_limited_profile || comp_level == CompLevel_full_optimization, "must be");

  TraceTime t1("Total time to store AOT code", &_t_totalStore, enable_timers(), false);
  AOTCodeEntry* entry = cache->write_nmethod(nm, java_callees, for_preload);
  if (entry != nullptr) {
    cache->_store_nmethod_cnt++;
  }
  {
    ResourceMark rm;
    const char* name = nm->method()->name_and_sig_as_C_string();
    const char* msg = (entry != nullptr) ? ": wrote to AOT Code Cache" :
                                           "is skipped: store to AOT Code Cache failed";
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s' AOT%s %s",
             nm->compile_id(), (for_preload ? "P" : ""), comp_level, name,
             (nm->has_clinit_barriers() ? ", has clinit barriers" : ""), msg);
  }
  return entry;
}

AOTCodeEntry* AOTCodeCache::write_nmethod(nmethod* nm, GrowableArray<ciMethod*>* java_callees, bool for_preload) {
  assert(!nm->has_clinit_barriers() || (ClassInitBarrierMode > 0), "sanity");
  _compile_id = nm->compile_id();
  _comp_level = nm->comp_level();
  Method* method = nm->method();
  if (!AOTCacheAccess::can_generate_aot_code(method)) {
    ResourceMark rm;
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s' AOT is skipped: method is not in AOT cache",
             compile_id(), (for_preload ? "P" : ""), comp_level(), method->name_and_sig_as_C_string());
    assert(AOTCacheAccess::can_generate_aot_code(method), "sanity");
    return nullptr;
  }
  InstanceKlass* holder = method->method_holder();
  bool builtin_loader = holder->class_loader_data()->is_builtin_class_loader_data();
  if (!builtin_loader) {
    ResourceMark rm;
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s' AOT is skipped: loaded by custom class loader %s",
             compile_id(), (for_preload ? "P" : ""), comp_level(), method->name_and_sig_as_C_string(),
             holder->class_loader_data()->loader_name());
    assert(builtin_loader, "sanity");
    return nullptr;
  }

  assert(!nm->has_clinit_barriers() || for_preload, "only preload code has clinit barriers");

  if (!align_write()) {
    return nullptr;
  }

  uint entry_position = _write_position;

  uint id = (uint)cast_to_u4(AOTCacheAccess::to_narrow_ptr(nm->method()));
  // Write id to compare with AOTCodeEntry::_id during production run.
  if (!write_int(id)) {
    return nullptr;
  }
  // Write name
  uint name_offset = 0;
  uint name_size   = 0;
  {
    ResourceMark rm;
    const char* name = method->name_and_sig_as_C_string();
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s' AOT%s: writing to AOT Code Cache",
             compile_id(), (for_preload ? "P" : ""), comp_level(), name,
             (nm->has_clinit_barriers() ? ", has clinit barriers" : ""));

    LogStreamHandle(Info, aot, codecache, loader) log;
    if (log.is_enabled()) {
      oop loader = holder->class_loader();
      oop domain = holder->protection_domain();
      stringStream ss;
      ss.print("Holder: ");
      holder->print_value_on(&ss);
      ss.print(" loader: ");
      if (loader == nullptr) {
        ss.print("nullptr");
      } else {
        loader->print_value_on(&ss);
       }
      ss.print(" domain: ");
      if (domain == nullptr) {
        ss.print("nullptr");
      } else {
        domain->print_value_on(&ss);
       }
      log.print_cr("%s", ss.freeze());
    }
    name_offset = _write_position  - entry_position;
    name_size   = (uint)strlen(name) + 1; // Includes '\0'
    if (!write_bytes(name, name_size)) {
      return nullptr;
    }
  }

  if (ValueTypePassFieldsAsArgs) {
    // Record method fingerprint to match it on load.
    if (!write_fingerprint(method)) {
      if (lookup_failed() && !failed()) {
        // Skip this method and reposition file
        set_write_position(entry_position);
      }
      return nullptr;
    }
    // Record not inlined Java callee fingerprints
    int callee_cnt = java_callees == nullptr ? 0 : java_callees->length();
    if (!write_int(callee_cnt)) {
      return nullptr;
    }
    for (int i = 0; i < callee_cnt; i++) {
      Method* m = java_callees->at(i)->get_Method();
      if (!write_method(m)) {
        if (lookup_failed() && !failed()) {
          // Skip this method and reposition file
          set_write_position(entry_position);
        }
        return nullptr;
      }
      if (!write_fingerprint(m)) {
        if (lookup_failed() && !failed()) {
          // Skip this method and reposition file
          set_write_position(entry_position);
        }
        return nullptr;
      }
    }
  } // ValueTypePassFieldsAsArgs

  // Write nmethod's code blob
  if (!align_write()) {
    return nullptr;
  }
  uint blob_offset = _write_position - entry_position;
  address archive_buffer = reserve_bytes(nm->size());
  if (archive_buffer == nullptr) {
    return nullptr;
  }
  CodeBlob::archive_blob(nm, archive_buffer);

  uint reloc_data_size = nm->relocation_size();
  if (!write_int(reloc_data_size)) { // for verification on load
    return nullptr;
  }
  if (!write_bytes((address)nm->relocation_begin(), reloc_data_size)) {
    return nullptr;
  }

  // Write oops and metadata present in the nmethod's data region
  if (!write_oops(nm)) {
    if (lookup_failed() && !failed()) {
      // Skip this method and reposition file
      set_write_position(entry_position);
    }
    return nullptr;
  }
  if (!write_metadata(nm)) {
    if (lookup_failed() && !failed()) {
      // Skip this method and reposition file
      set_write_position(entry_position);
    }
    return nullptr;
  }

  bool has_oop_maps = false;
  if (nm->oop_maps() != nullptr) {
    if (!write_oop_map_set(*nm)) {
      return nullptr;
    }
    has_oop_maps = true;
  }

  uint immutable_data_size = nm->immutable_data_size();
  if (!write_int(immutable_data_size)) { // for verification on load
    return nullptr;
  }
  if (!write_bytes(nm->immutable_data_begin(), immutable_data_size)) {
    return nullptr;
  }

  JavaThread* thread = JavaThread::current();
  HandleMark hm(thread);
  GrowableArray<Handle> oop_list;
  GrowableArray<Metadata*> metadata_list;

  nm->create_reloc_immediates_list(thread, oop_list, metadata_list);
  if (!write_nmethod_reloc_immediates(oop_list, metadata_list)) {
    if (lookup_failed() && !failed()) {
      // Skip this method and reposition file
      set_write_position(entry_position);
    }
    return nullptr;
  }

  RelocIterator iter(nm);
  if (!write_relocations(*nm, iter, AOTAssertOnUnknownExternalAddress,
                         &oop_list, &metadata_list)) {
    if (!failed()) {
      // Skip this method and reposition file
      set_write_position(entry_position);
    }
    return nullptr;
  }

#ifndef PRODUCT
  // Write asm remarks and dbg strings after relocation info
  if (!write_asm_rem_and_dbg_str(nm->asm_remarks(), nm->dbg_strings())) {
    return nullptr;
  }
#endif /* PRODUCT */

  uint entry_size = _write_position - entry_position;
  AOTCodeEntry* entry = new (this) AOTCodeEntry(AOTCodeEntry::Nmethod, id,
                                                entry_position, entry_size,
                                                name_offset, name_size,
                                                blob_offset, has_oop_maps,
                                                comp_level(), compile_id(),
                                                nm->has_clinit_barriers(), for_preload);
  return entry;
}

bool AOTCodeCache::load_nmethod(ciEnv* env, ciMethod* target, int entry_bci, AbstractCompiler* compiler) {
  precond(is_using_code());
  assert(entry_bci == InvocationEntryBci, "unexpected entry_bci=%d", entry_bci);
  CompileTask* task = env->task();
  AOTCodeEntry* entry = task->aot_code_entry();
  precond(entry != nullptr);
  if (entry->not_entrant()) {
    // AOT entry could be invalidated while task was in queue
    task->set_failure_reason("AOT code entry was marked not-entrant while waiting in compilation queue");
    return false;
  }
  TraceTime t1("Total time to load AOT code", &_t_totalLoad, enable_timers(), false);
  task->mark_aot_load_start(os::elapsed_counter());

  AOTCodeCache* cache = open_for_use();
  if (cache == nullptr) {
    return false;
  }
  AOTCodeReader reader(cache, entry, task);
  bool success = reader.compile_nmethod(env, target, compiler);
  if (reader.lookup_failed()) {
    assert(!success, "sanity");
    task->set_failure_reason(reader.lookup_failure());
  }
  if (success) {
    assert(task->is_success(), "sanity");
    task->set_num_inlined_bytecodes(entry->num_inlined_bytecodes());
  } else if (!env->failing() || !env->codecache_full()) {
    task->set_failure_reason(reader.lookup_failure());
    // Invalidate AOT entry if there were issues in restoring AOT code or in dependencies
    entry->set_load_fail();
    entry->set_not_entrant();
  }
  task->mark_aot_load_finish(os::elapsed_counter());
  return success;
}

// Cached nmethod layout
// - id (encoded Method*)
// - name of method
// - method's adapter fingerprint
// - copy of nmethod
// - relocation_size
// - relocations
// - oops
// - metadata
// - oop maps
// - immutable_data_size
// - immutable_data
// - embedded oops and metadata
// - id_for_relocations array
// - asm_remarks
// - dbg_strings

bool AOTCodeReader::compile_nmethod(ciEnv* env, ciMethod* target, AbstractCompiler* compiler) {
  CompileTask* task = env->task();
  nmethod* nm = nullptr;

  // Read ID.
  uint cached_id;
  if (!read_int((int*)&cached_id)) {
    return false;
  }
  // Read name next. Name's bound checks were done in find_entry().
  const char* cached_name;
  if (!get_set_read_position((address*)&cached_name, _entry->name_size())) {
    return false;
  }
  bool preload = task->is_aot_preload();
  {
    VM_ENTRY_MARK;
    ResourceMark rm;
    methodHandle method(THREAD, target->get_Method());
    const char* target_name = method->name_and_sig_as_C_string();
    uint id = (uint)cast_to_u4(AOTCacheAccess::method_to_narrow_ptr(method()));
    if (id != cached_id) {
      log_warning(aot, codecache, nmethod)("Cached method id '%u' is different from the expected '%u'",
                                           cached_id, id);
      set_lookup_failed("Cached method id is different"); // Skip this nmethod
      return false;
    }
    if (strcmp(cached_name, target_name) != 0) {
      log_warning(aot, codecache, nmethod)("Saved method name '%s' is different from the expected name '%s'",
                                           cached_name, target_name);
      set_lookup_failed("Saved method name is different"); // Skip this nmethod
      return false;
    }
    bool clinit_brs = _entry->has_clinit_barriers();
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s' AOT nmethod id: " UINT32_FORMAT_X_0 "%s: %sloading from AOT Code Cache",
             compile_id(), (preload ? "P" : ""), comp_level(), target_name, id,
             (clinit_brs ? ", has clinit barriers" : ""), (preload ? "pre" : ""));

    if (ValueTypePassFieldsAsArgs) {
      // Verify recorded method fingerprint.
      if (!verify_fingerprint(method())) {
        return false;
      }
      // Verify recorded not inlined Java callee fingerprints
      int callee_cnt;
      if (!read_int(&callee_cnt)) {
        return false;
      }
      if (callee_cnt < 0) {
        set_lookup_failed("Damaged AOT code: negative callee count");
        return false;
      }
      for (int i = 0; i < callee_cnt; i++) {
        DataKind kind;
        if (!read_kind(&kind)) {
          return false;
        }
        if (kind != DataKind::Method) {
          set_lookup_failed("Invalid DataKind when Method is expected");
          return false;
        }
        Method* m = read_method();
        if (m == nullptr) {
          return false;
        }
        if (!verify_fingerprint(m)) {
          return false;
        }
      }
    } // ValueTypePassFieldsAsArgs
  }

  if (!align_read_position(DATA_ALIGNMENT)) {
    return false;
  }
  if (_entry->code_offset() != _read_position) {
    set_lookup_failed("Cached nmethod code offset is wrong"); // Skip this nmethod
    return false;
  }
  assert(_entry->code_offset() == _read_position, "code for nmethod should be after name");
  nmethod* archived_nm = (nmethod*)position_addr();
  if (!update_read_position(archived_nm->size())) {
    return false;
  }

  OopRecorder* oop_recorder = new OopRecorder(env->arena());
  env->set_oop_recorder(oop_recorder);

  // Set fields for AOTCodeReader::restore()
  _name = "nmethod";

  int reloc_size;
  if (!read_int(&reloc_size)) {
    return false;
  }
  if (reloc_size != archived_nm->relocation_size()) {
    set_lookup_failed("Cached nmethod relocation size is wrong"); // Skip this nmethod
    return false;
  }
  if (!get_set_read_position(&_reloc_data, (uint)reloc_size)) {
    return false;
  }

  // Read oops and metadata
  VM_ENTRY_MARK
  GrowableArray<Handle> oop_list;
  GrowableArray<Metadata*> metadata_list;

  if (!read_oop_metadata_list(THREAD, oop_list, metadata_list, oop_recorder)) {
    return false;
  }
  _oop_list      = &oop_list;
  _metadata_list = &metadata_list;

  if (_entry->has_oop_maps()) {
    _oop_maps = read_oop_map_set();
    if (_oop_maps == nullptr) {
      return false;
    }
  }

  int immutable_data_size;
  if (!read_int(&immutable_data_size)) {
    return false;
  }
  if (immutable_data_size != archived_nm->immutable_data_size()) {
    set_lookup_failed("Cached nmethod immutable_data size is wrong"); // Skip this nmethod
    return false;
  }
  if (!get_set_read_position(&_immutable_data, (uint)immutable_data_size)) {
    return false;
  }

  GrowableArray<Handle> reloc_immediate_oop_list;
  GrowableArray<Metadata*> reloc_immediate_metadata_list;
  if (!read_oop_metadata_list(THREAD, reloc_immediate_oop_list, reloc_immediate_metadata_list, nullptr)) {
    return false;
  }
  _reloc_imm_oop_list      = &reloc_immediate_oop_list;
  _reloc_imm_metadata_list = &reloc_immediate_metadata_list;

  if (!read_int(&_id_for_reloc_count)) {
    return false;
  }
  if (!is_valid_count(_id_for_reloc_count)) {
    set_lookup_failed("Damaged AOT nmethod: invalid reloc count");
    return false;
  }

  uint id_for_reloc_size = (uint)_id_for_reloc_count * sizeof(uint);
  if (!get_set_read_position((address*)&_id_for_reloc, id_for_reloc_size)) {
    return false;
  }

#ifndef PRODUCT
  if (!read_asm_rem_and_dbg_str()) {
    return false;
  }
#endif

  if (_read_position != _read_limit) {
    assert(false, " _read_position '%u' != _read_limit '%u'", _read_position, _read_limit);
    set_lookup_failed("Damaged AOT nmethod: unaccounted data");
    return false;
  }

  // Read Dependencies (compressed already)
  Dependencies* dependencies = new Dependencies(env);
  dependencies->set_content(_immutable_data, archived_nm->dependencies_size());
  env->set_dependencies(dependencies);

  TraceTime t1("Total time to register AOT nmethod", &_t_totalRegister, enable_timers(), false);
  bool install_code = !VerifyAOTCode;
  nm = env->register_aot_method(THREAD, target, compiler, archived_nm, this, install_code);

  if (VerifyAOTCode && !env->failing()) {
    // AOT code is not installed in CodeCache with VerifyAOTCode.
    // Report AOT code sizes as the task result.
    _entry->set_verified();
    task->mark_success();
    task->set_nm_content_size(archived_nm->content_size());
    task->set_nm_insts_size(archived_nm->insts_size());
    task->set_nm_total_size(archived_nm->total_size());
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s': Verified nmethod from AOT Code Cache",
                                      compile_id(), (preload ? "P" : ""), comp_level(), cached_name);
    return true;
  }
  bool success = task->is_success();
  if (success) {
    log_info(aot, codecache, nmethod)("%d (A%s%d) '%s': Loaded nmethod from AOT Code Cache",
                                      compile_id(), (preload ? "P" : ""), comp_level(), cached_name);
#ifdef ASSERT
    LogStreamHandle(Debug, aot, codecache, nmethod) log;
    if (log.is_enabled()) {
      FlagSetting fs(PrintRelocations, true);
      nm->print_on(&log);
      nm->decode2(&log);
    }
#endif
  }

  return success;
}

bool skip_preload(methodHandle mh) {
  if (!mh->method_holder()->is_loaded()) {
    return true;
  }
  CompilerDirectiveMatcher matcher(mh, CompLevel_full_optimization);
  DirectiveSet* directives = matcher.directive_set();
  if (directives->DontPreloadOption || directives->ExcludeOption) {
    LogStreamHandle(Info, aot, codecache, init) log;
    if (log.is_enabled()) {
      ResourceMark rm;
      stringStream ss;
      ss.print("Exclude preloading code for ");
      mh->print_value_on(&ss);
      log.print_cr("%s", ss.freeze());
    }
    return true;
  }
  return false;
}

void AOTCodeCache::preload_code(JavaThread* thread) {
  if (!is_using_code()) {
    return;
  }
  if (!CompilerConfig::is_c2_enabled()) {
    log_debug(aot, codecache, init)("AOT preload code skipped: C2 compiler disabled");
    return;
  }

  if (skip_aot_code(CompLevel_preload_optimization)) {
    return; // no preloaded code (level 5);
  }

  if (CompilationPolicy::compiler_count(CompLevel_full_optimization) == 0) {
    // Since we reuse the CompilerBroker API to install AOT code, we're required to have a JIT compiler for the
    // level we want (that is CompLevel_full_optimization).
    return;
  }

#ifdef COMPILER2
  // Check C2 flags
  if (!_cache->_load_header->verify_c2_state()) {
    return;
  }
#endif

  _cache->preload_aot_code(thread);
}

void AOTCodeCache::preload_aot_code(TRAPS) {
  TraceTime t1("Total time to preload AOT code", &_t_totalPreload, enable_timers(), false);
  assert(_for_use, "sanity");
  uint preload_entries_count = _load_header->preload_entries_count();
  if (preload_entries_count > 0) {
    load_info_log().print_cr("Read %d preload entries from AOT Code Cache", preload_entries_count);
    uint entries_offset = _load_header->preload_entries_offset();
    // Boundaries of preload code
    uint low_bound  = entries_offset + preload_entries_count * sizeof(AOTCodeEntry);
    uint high_bound = _load_header->preload_table_offset(); // Following section
    AOTCodeEntry* preload_entry = (AOTCodeEntry*)addr(entries_offset);
    // AOTCodePreloadStop is inclusive
    uint last_preload_index = MIN2(preload_entries_count - 1, AOTCodePreloadStop);
    for (uint i = AOTCodePreloadStart; i <= last_preload_index; i++) {
      AOTCodeEntry* entry = &preload_entry[i];
      if (!entry->for_preload()) {
        continue;
      }
      if (!verify_nmethod_entry(entry, i, low_bound, high_bound)) {
        return; // Data is damaged, skip the rest of entries
      }
      uint entry_offset = entry->offset();
      uint entry_size = entry->size();

      // Check entry->id() vs cached id - should match
      uint cached_id = *(uint*)addr(entry_offset);
      if (!check_entry(AOTCodeEntry::Nmethod, cached_id, CompLevel_full_optimization, entry)) {
        continue;
      }
      Method* m = AOTCacheAccess::narrow_ptr_to_method(cast_from_u4(entry->id()));
      if (m == nullptr) {
        log_warning(aot, codecache, init)("Damaged method id '%u' in preload AOT code entry %u " INTPTR_FORMAT " [%u + %u]", entry->id(), i, p2i(entry), entry_offset, entry_size);
        continue;
      }
      methodHandle mh(THREAD, m);
      if (skip_preload(mh)) {
        continue; // Exclude preloading for this method
      }
      assert(mh->method_holder()->is_loaded(), "");
      if (!mh->method_holder()->is_linked()) {
        ResourceMark rm;
        log_debug(aot, codecache, init)("Preload AOT code for %s skipped: method holder is not linked",
                                        mh->name_and_sig_as_C_string());
        continue; // skip
      }
#ifdef COMPILER2
      if (entry->has_vectors() && !EnableVectorSupport) {
        log_debug(aot, codecache, init)("AOT preload code skipped: incompatible EnableVectorSupport: true vs current %u", EnableVectorSupport);
        continue;
      }
#endif
      CompileBroker::preload_aot_method(mh, entry, CHECK);
    }
  }
}

// ------------ process code and data --------------

// Do nothing for relocation when:
//  - call's destination is trampoline in nmethod
//  - jump's destination is address of the instruction itself
//  - jump's destination is (address)-1
// See NativeJump::jump_destination() for example.

#define NO_RELOCATION_ID -1

// Bad address - skip this method compilation.

#define BAD_ADDRESS_ID -2

// The next two functions, write_relocations and read_relocations,
// handle relocation information for AOT code.  The relocations are written
// by the compiler backend during AOT cache assembly.  Their targeting information
// gets re-encoded into the AOT cache so that the relocations can be restored later
// during the production run.
//
// Relocs targeting oops and metadata record a global list index.
// Relocs targeting internal addresses record a local offset.
// Relocs targeting external addresses (including calls) record a global address ID.
// Certain special non-address constants are treated like external addresses.
// In all cases, the reloc is edited to replace a live address with a small integer,
// as the nmethod is placed into the AOT cache.  During the production run, the process
// is reversed, as the small integers are decoded back into live addresses.
//
// Consider a later refactoring cleanup that moves more of this logic into
// relocInfo.cpp.  Perhaps relocInfo.cpp should "know more about" the external
// address IDs and oop indexes?  Perhaps we want a protocol for relocs
// named [un]pack_aot_data?
bool AOTCodeCache::write_relocations(CodeBlob& code_blob, RelocIterator& iter,
                                     bool assert_for_unknown_external_address,
                                     GrowableArray<Handle>* oop_list,
                                     GrowableArray<Metadata*>* metadata_list) {
  if (!align_write_int()) {
    return false;
  }
  GrowableArray<uint> reloc_data;
  LogStreamHandle(Trace, aot, codecache, reloc) log;
  while (iter.next()) {
    int idx = reloc_data.append(0); // default value
    switch (iter.type()) {
      case relocInfo::none:
      break;
      case relocInfo::oop_type: {
        oop_Relocation* r = (oop_Relocation*)iter.reloc();
        if (r->oop_is_immediate()) {
          assert(oop_list != nullptr, "sanity check");
          // store index of oop in the reloc immediate oop list
          Handle h(JavaThread::current(), r->oop_value());
          int oop_idx = oop_list->find(h);
          assert(oop_idx != -1, "sanity check");
          reloc_data.at_put(idx, (uint)oop_idx);
        }
        break;
      }
      case relocInfo::metadata_type: {
        metadata_Relocation* r = (metadata_Relocation*)iter.reloc();
        if (r->metadata_is_immediate()) {
          assert(metadata_list != nullptr, "sanity check");
          // store index of metadata in the reloc immediate metadata list
          int metadata_idx = metadata_list->find(r->metadata_value());
          assert(metadata_idx != -1, "sanity check");
          reloc_data.at_put(idx, (uint)metadata_idx);
        }
        break;
      }
      case relocInfo::virtual_call_type:  // Fall through. They all call resolve_*_call blobs.
      case relocInfo::opt_virtual_call_type:
      case relocInfo::static_call_type:
      case relocInfo::runtime_call_type: {
        CallRelocation* r = (CallRelocation*)iter.reloc();
        address dest = r->destination();
        int id;
        if (dest == r->addr() || dest == (address)-1) {
          // Unresolved jumps, see NativeJump::jump_destination() for example.
          // Do nothing in this case when loading this relocation
          id = NO_RELOCATION_ID;
        } else {
#ifdef USE_TRAMPOLINE_STUB_FIX_OWNER
          if (code_blob.is_nmethod()) {
            address tr = trampoline_stub_Relocation::get_trampoline_for(r->addr(), code_blob.as_nmethod());
            // During assembly phase call's target should be trampoline.
            // See trampoline_stub_Relocation::pd_fix_owner_after_move().
            if (tr != nullptr) {
              if (nativeCall_at(r->addr())->raw_destination() != tr) {
                return false; // Skip this entry
              }
              id = NO_RELOCATION_ID;
              reloc_data.at_put(idx, id);
              break;
            }
          }
#endif
          id = _table->id_for_address(dest, iter, &code_blob, true /* assert_for_unknown_address */);
          if (id == BAD_ADDRESS_ID) {
            return false;
          }
        }
        reloc_data.at_put(idx, id);
        break;
      }
      case relocInfo::runtime_call_w_cp_type:
        log_debug(aot, codecache, reloc)("runtime_call_w_cp_type relocation is not implemented");
        return false;
      case relocInfo::trampoline_stub_type: {
        address dest = ((trampoline_stub_Relocation*)iter.reloc())->destination();
        int id = _table->id_for_address(dest, iter, &code_blob, true /* assert_for_unknown_address */);
        if (id == BAD_ADDRESS_ID) {
          return false;
        }
        reloc_data.at_put(idx, id);
        break;
      }
      case relocInfo::address_stub_type: {
        address dest = iter.address_stub_reloc()->destination();
        int id = _table->id_for_address(dest, iter, &code_blob, true /* assert_for_unknown_address */);
        if (id == BAD_ADDRESS_ID) {
          return false;
        }
        reloc_data.at_put(idx, id);
        break;
      }
      case relocInfo::static_stub_type:
        break;
      case relocInfo::external_word_type: {
        // Record offset of runtime target
        address target = ((external_word_Relocation*)iter.reloc())->target();
        int id = _table->id_for_address(target, iter, &code_blob, assert_for_unknown_external_address);
        if (id == BAD_ADDRESS_ID) {
          return false;
        }
        reloc_data.at_put(idx, id);
        break;
      }
      case relocInfo::internal_word_type: {
        address target = ((internal_word_Relocation*)iter.reloc())->target();
        // assert to make sure that delta fits into 32 bits
        assert(CodeCache::contains((void *)target), "Wrong internal_word_type relocation");
        uint delta = (uint)(target - code_blob.content_begin());
        reloc_data.at_put(idx, delta);
        break;
      }
      case relocInfo::section_word_type: {
        address target = ((section_word_Relocation*)iter.reloc())->target();
        assert(CodeCache::contains((void *)target), "Wrong section_word_type relocation");
        uint delta = (uint)(target - code_blob.content_begin());
        reloc_data.at_put(idx, delta);
        break;
      }
      case relocInfo::patchable_barrier_type: // fall through
      case relocInfo::barrier_type: {
        // Patched by GC during nmethod registration
        assert(code_blob.is_nmethod(), "Only nmethod has barrier relocation");
        if (!code_blob.is_nmethod()) {
          log_debug(aot, codecache, reloc)("barrier relocation is used only for nmethods");
          return false;
        }
        break;
      }
      case relocInfo::poll_type:
        break;
      case relocInfo::poll_return_type:
        break;
      case relocInfo::post_call_nop_type:
        break;
      default:
        log_debug(aot, codecache, reloc)("relocation %d unimplemented", (int)iter.type());
        return false;
        break;
    }
    if (log.is_enabled()) {
      iter.print_current_on(&log);
    }
  }

  // Write additional relocation data: uint per relocation
  // Write the count first
  int count = reloc_data.length();
  if (!write_int(count)) {
    return false;
  }
  if (log.is_enabled()) {
    log.print_cr("======== extra relocations count=%d", count);
    log.print(   "  {");
  }
  bool first = true;
  for (GrowableArrayIterator<uint> iter = reloc_data.begin();
       iter != reloc_data.end(); ++iter) {
    uint value = *iter;
    if (!write_int(value)) {
      return false;
    }
    if (log.is_enabled()) {
      if (first) {
        first = false;
        log.print("%d", value);
      } else {
        log.print(", %d", value);
      }
    }
  }
  if (log.is_enabled()) {
    log.print_cr("}");
  }
  return true;
}

void AOTCodeReader::read_relocations(CodeBlob *code_blob, RelocIterator& iter,
                                     GrowableArray<Handle>* oop_list,
                                     GrowableArray<Metadata*>* metadata_list) {
  uint* reloc_data = _id_for_reloc;

  LogStreamHandle(Trace, aot, codecache, reloc) log;
  if (log.is_enabled()) {
    log.print_cr("======== extra relocations count=%d", _id_for_reloc_count);
    log.print("  {");
    for(int i = 0; i < _id_for_reloc_count; i++) {
      if (i == 0) {
        log.print("%d", reloc_data[i]);
      } else {
        log.print(", %d", reloc_data[i]);
      }
    }
    log.print_cr("}");
  }

  int j = 0;
  while (iter.next()) {
    switch (iter.type()) {
      case relocInfo::none:
        break;
      case relocInfo::oop_type: {
        assert(code_blob->is_nmethod(), "sanity check");
        oop_Relocation* r = (oop_Relocation*)iter.reloc();
        if (r->oop_is_immediate()) {
          assert(oop_list != nullptr, "sanity check");
          Handle h = oop_list->at(reloc_data[j]);
          r->set_value(cast_from_oop<address>(h()));
        } else {
          r->fix_oop_relocation();
        }
        break;
      }
      case relocInfo::metadata_type: {
        assert(code_blob->is_nmethod(), "sanity check");
        metadata_Relocation* r = (metadata_Relocation*)iter.reloc();
        Metadata* m;
        if (r->metadata_is_immediate()) {
          assert(metadata_list != nullptr, "sanity check");
          m = metadata_list->at(reloc_data[j]);
        } else {
          // Get already updated value from nmethod.
          int index = r->metadata_index();
          m = code_blob->as_nmethod()->metadata_at(index);
        }
        r->set_value((address)m);
        break;
      }
      case relocInfo::virtual_call_type:   // Fall through. They all call resolve_*_call blobs.
      case relocInfo::opt_virtual_call_type:
      case relocInfo::static_call_type:
      case relocInfo::runtime_call_type: {
        int id = reloc_data[j];
        if (id != NO_RELOCATION_ID) { // Skip relocation with such ID
          address dest = _cache->address_for_id(id);
          ((CallRelocation*)iter.reloc())->set_destination(dest);
        }
        break;
      }
      case relocInfo::runtime_call_w_cp_type:
        // this relocation should not be in cache (see write_relocations)
        assert(false, "runtime_call_w_cp_type relocation is not implemented");
        break;
      case relocInfo::trampoline_stub_type: {
        int id = reloc_data[j];
        address dest = _cache->address_for_id(id);
        trampoline_stub_Relocation* r = (trampoline_stub_Relocation*)iter.reloc();
        r->set_destination(dest);
#ifdef USE_TRAMPOLINE_STUB_FIX_OWNER
        if (code_blob->is_nmethod()) {
          assert(nativeCall_at(r->owner())->raw_destination() == r->addr(),
                 "Unpatched call's target should be trampoline");
          // Change call's destination to direct target if distance allows.
          r->fix_owner_after_move();
        }
#endif // USE_TRAMPOLINE_STUB_FIX_OWNER
        break;
      }
      case relocInfo::address_stub_type: {
        address dest = _cache->address_for_id(reloc_data[j]);
        iter.address_stub_reloc()->set_destination(dest);
        break;
      }
      case relocInfo::static_stub_type:
        break;
      case relocInfo::external_word_type: {
        address target = _cache->address_for_id(reloc_data[j]);
        // Add external address to global table
        int index = ExternalsRecorder::find_index(target);
        // Update index in relocation
        Relocation::add_jint(iter.data(), index);
        external_word_Relocation* reloc = (external_word_Relocation*)iter.reloc();
        assert(reloc->target() == target, "sanity");
        reloc->set_value(target); // Patch address in the code
        break;
      }
      case relocInfo::internal_word_type: {
        uint delta = reloc_data[j];
        internal_word_Relocation* r = (internal_word_Relocation*)iter.reloc();
        r->fix_relocation_after_aot_load(code_blob->content_begin(), delta);
        break;
      }
      case relocInfo::section_word_type: {
        uint delta = reloc_data[j];
        section_word_Relocation* r = (section_word_Relocation*)iter.reloc();
        r->fix_relocation_after_aot_load(code_blob->content_begin(), delta);
        break;
      }
      case relocInfo::patchable_barrier_type: // fall through
      case relocInfo::barrier_type: {
        // Patched by GC during nmethod registration
        assert(code_blob->is_nmethod(), "Only nmethod has barrier relocation");
        break;
      }
      case relocInfo::poll_type:
        break;
      case relocInfo::poll_return_type:
        break;
      case relocInfo::post_call_nop_type:
        break;
      default:
        assert(false,"relocation %d unimplemented", (int)iter.type());
        break;
    }
    if (log.is_enabled()) {
      iter.print_current_on(&log);
    }
    j++;
  }
  assert(j == _id_for_reloc_count, "%d != %d", j, _id_for_reloc_count);
}

bool AOTCodeCache::write_nmethod_reloc_immediates(GrowableArray<Handle>& oop_list, GrowableArray<Metadata*>& metadata_list) {
  int count = oop_list.length();
  if (!write_int(count)) {
    return false;
  }
  for (GrowableArrayIterator<Handle> iter = oop_list.begin();
       iter != oop_list.end(); ++iter) {
    Handle h = *iter;
    if (!write_oop(h())) {
      return false;
    }
  }

  count = metadata_list.length();
  if (!write_int(count)) {
    return false;
  }
  for (GrowableArrayIterator<Metadata*> iter = metadata_list.begin();
       iter != metadata_list.end(); ++iter) {
    Metadata* m = *iter;
    if (!write_metadata(m)) {
      return false;
    }
  }
  return true;
}

bool AOTCodeCache::write_metadata(nmethod* nm) {
  int count = nm->metadata_count()-1;
  if (!write_int(count)) {
    return false;
  }
  for (Metadata** p = nm->metadata_begin(); p < nm->metadata_end(); p++) {
    if (!write_metadata(*p)) {
      return false;
    }
  }
  return true;
}

bool AOTCodeCache::write_metadata(Metadata* m) {
  if (m == nullptr) {
    DataKind kind = DataKind::Null;
    if (!write_kind(kind)) {
      return false;
    }
  } else if (m == (Metadata*)Universe::non_oop_word()) {
    DataKind kind = DataKind::No_Data;
    if (!write_kind(kind)) {
      return false;
    }
  } else if (m->is_klass()) {
    if (!write_klass((Klass*)m)) {
      return false;
    }
  } else if (m->is_method()) {
    if (!write_method((Method*)m)) {
      return false;
    }
  } else if (m->is_methodCounters()) {
    DataKind kind = DataKind::MethodCnts;
    if (!write_kind(kind)) {
      return false;
    }
    if (!write_method(((MethodCounters*)m)->method())) {
      return false;
    }
    log_debug(aot, codecache, metadata)("%d (A%d): Wrote MethodCounters : " INTPTR_FORMAT, compile_id(), comp_level(), p2i(m));
  } else { // Not supported
    fatal("metadata : " INTPTR_FORMAT " unimplemented", p2i(m));
    return false;
  }
  return true;
}

Metadata* AOTCodeReader::read_metadata(JavaThread* thread) {
  DataKind kind;
  if (!read_kind(&kind)) {
    return nullptr;
  }
  Metadata* m = nullptr;
  if (kind == DataKind::Null) {
    m = (Metadata*)nullptr;
  } else if (kind == DataKind::No_Data) {
    m = (Metadata*)Universe::non_oop_word();
  } else if (kind == DataKind::Klass) {
    m = (Metadata*)read_klass();
  } else if (kind == DataKind::ArrayKlass) {
    m = (Metadata*)read_array_klass(thread);
  } else if (kind == DataKind::Method) {
    m = (Metadata*)read_method();
  } else if (kind == DataKind::MethodCnts) {
    if (!read_kind(&kind)) {
      return nullptr;
    }
    assert(kind == DataKind::Method, "%d is wrong kind for method", (int)kind);
    m = (Metadata*)read_method();
    if (m != nullptr) {
      Method* method = (Method*)m;
      m = method->get_method_counters(Thread::current());
      if (m == nullptr) {
        set_lookup_failed("Failed to read MethodCounters");
        log_debug(aot, codecache, metadata)("%d (A%d): Failed to read MethodCounters", compile_id(), comp_level());
      } else {
        log_debug(aot, codecache, metadata)("%d (A%d): Read MethodCounters : " INTPTR_FORMAT, compile_id(), comp_level(), p2i(m));
      }
    }
  } else {
    set_lookup_failed("Unknown metadata kind");
    log_debug(aot, codecache, metadata)("%d (A%d): Unknown metadata's kind: %d", compile_id(), comp_level(), (int)kind);
  }
  return m;
}

bool AOTCodeCache::write_fingerprint(Method* method) {
  if (method->adapter() == nullptr) {
    ResourceMark rm;
    log_debug(aot, codecache, metadata)("%d (A%d): Method is missing adapter: %s",
              compile_id(), comp_level(), method->name_and_sig_as_C_string());
    set_lookup_failed();
    return false;
  }
  AdapterFingerPrint* fp = method->adapter()->fingerprint();
  int sz = BytesPerWord * method->adapter()->fingerprint_size();
  if (!write_int(sz)) {
    return false;
  }
  if (!align_write_bytes(BytesPerWord)) {
    return false;
  }
  if (!write_bytes((address)fp, sz)) {
    return false;
  }
  return true;
}

bool AOTCodeReader::verify_fingerprint(Method* method) {
  int fp_size = BytesPerWord * method->adapter()->fingerprint_size();
  int archived_fp_size;
  if (!read_int(&archived_fp_size)) {
    return false;
  }
  if (archived_fp_size != fp_size) {
    set_lookup_failed("Cached method's adapter fingerprint size is different from the expected");
    return false; // Skip this nmethod
  }
  if (!align_read_position(BytesPerWord)) {
    return false;
  }
  AdapterFingerPrint* archived_fp;
  if (!get_set_read_position((address*)&archived_fp, (uint)fp_size)) {
    return false;
  }
  if (!method->adapter()->fingerprint_equals(archived_fp)) {
    set_lookup_failed("Cached method's adapter fingerprint is different from the expected");
    return false; // Skip this nmethod
  }
  return true;
}

bool AOTCodeCache::write_method(Method* method) {
  ResourceMark rm; // To method's name printing
  if (AOTCacheAccess::can_generate_aot_code(method)) {
    DataKind kind = DataKind::Method;
    if (!write_kind(kind)) {
      return false;
    }
    narrowPtr method_narrow_ptr = AOTCacheAccess::to_narrow_ptr(method);
    if (!write_int((int)checked_cast<u4>(method_narrow_ptr))) {
      return false;
    }
    log_debug(aot, codecache, metadata)("%d (A%d): Registered method: %s @ 0x%08x",
              compile_id(), comp_level(), method->name_and_sig_as_C_string(), cast_to_u4(method_narrow_ptr));
    return true;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Method can not be registered: %s",
            compile_id(), comp_level(), method->name_and_sig_as_C_string());
  set_lookup_failed();
  return false;
}

Method* AOTCodeReader::read_method() {
  narrowPtr method_narrow_ptr;
  if (!read_int((int*)&method_narrow_ptr)) {
    return nullptr;
  }

  Method* m = AOTCacheAccess::narrow_ptr_to_method(method_narrow_ptr);
  if (m == nullptr || !AOTMetaspace::in_aot_cache((address)m)) {
    // Something changed in CDS
    set_lookup_failed("Method is not in AOT cache");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for method: " INTPTR_FORMAT " is not in AOT cache",
              compile_id(), comp_level(), p2i((address)m));
    return nullptr;
  }
  assert(m->is_method(), "sanity");
  ResourceMark rm;
  if (m->is_old()) {
    set_lookup_failed("Method was redefined");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for '%s': method was redefined",
              compile_id(), comp_level(), m->name_and_sig_as_C_string());
    return nullptr;
  }
  Klass* k = m->method_holder();
  if (!AOTMetaspace::in_aot_cache((address)k) || !Klass::is_valid_aot_klass(k)) {
    set_lookup_failed("Method holder is not AOT klass");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for '%s': holder " INTPTR_FORMAT " is not AOT klass",
              compile_id(), comp_level(), m->name_and_sig_as_C_string(), p2i((address)k));
    return nullptr;
  }
  if (!k->is_instance_klass()) {
    set_lookup_failed("Method holder is not instance klass");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for '%s': holder %s is not instance klass",
              compile_id(), comp_level(), m->name_and_sig_as_C_string(), k->external_name());
    return nullptr;
  }
  InstanceKlass* ik = InstanceKlass::cast(k);
  if (!ik->is_loaded() || !ik->is_linked()) {
    set_lookup_failed("Method holder is not loaded or not linked");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for '%s': holder %s is not %s",
              compile_id(), comp_level(), m->name_and_sig_as_C_string(), k->external_name(),
              (!ik->is_loaded() ? "loaded" : "linked"));
    return nullptr;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Found method '%s' in AOT cache",
            compile_id(), comp_level(), m->name_and_sig_as_C_string());
  return m;
}

bool AOTCodeCache::write_klass(Klass* klass) {
  if (klass->is_array_klass()) {
    return write_array_klass(ArrayKlass::cast(klass));
  }
  ResourceMark rm;
  InstanceKlass* ik = InstanceKlass::cast(klass);
  if (AOTCacheAccess::can_generate_aot_code_for(ik)) {
    DataKind kind = DataKind::Klass;
    if (!write_kind(kind)) {
      return false;
    }
    narrowPtr klass_narrow_ptr = AOTCacheAccess::to_narrow_ptr(klass);
    if (!write_int((int)checked_cast<u4>(klass_narrow_ptr))) {
      return false;
    }
    log_debug(aot, codecache, metadata)("%d (A%d): Registered klass: %s%s @ 0x%08x",
              compile_id(), comp_level(), klass->external_name(),
              (ik->is_initialized() ? " (initialized)" : " (not-initialized)"),
              cast_to_u4(klass_narrow_ptr));
    return true;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Klass is not registered: %s%s",
            compile_id(), comp_level(), klass->external_name(),
            (ik->is_initialized() ? " (initialized)" : " (not-initialized)"));
  set_lookup_failed();
  return false;
}

Klass* AOTCodeReader::read_klass() {
  narrowPtr klass_narrow_ptr;
  if (!read_int((int*)&klass_narrow_ptr)) {
    return nullptr;
  }
  Klass* k = AOTCacheAccess::narrow_ptr_to_klass(klass_narrow_ptr);
  if (k == nullptr || !AOTMetaspace::in_aot_cache((address)k) || !k->is_klass()) {
    // Something changed in CDS
    set_lookup_failed("Klass is not in AOT cache");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed klass: " INTPTR_FORMAT " is not in AOT cache",
              compile_id(), comp_level(), p2i((address)k));
    return nullptr;
  }
  ResourceMark rm;
  if (!k->is_instance_klass()) {
    set_lookup_failed("Klass is not instance klass");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for klass %s: not instance klass",
              compile_id(), comp_level(), k->external_name());
    return nullptr;
  }
  if (!InstanceKlass::cast(k)->is_loaded()) {
    set_lookup_failed("Klass is not loaded");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for klass %s: not loaded",
              compile_id(), comp_level(), k->external_name());
    return nullptr;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Found klass %s",
              compile_id(), comp_level(), k->external_name());
  return k;
}

bool AOTCodeCache::write_array_klass(ArrayKlass* klass) {
  uint array_dim = klass->dimension();
  uint array_desc = ArrayProperties::Invalid().value();
  Klass* bottom = klass;
  if (klass->is_objArray_klass()) {
    // We must check klass and its bottom_klass.
    ObjArrayKlass* oak = ObjArrayKlass::cast(klass);
    bottom = oak->bottom_klass();
    // Preserve property of object array
    if (klass->is_flatArray_klass()) {
      array_desc = ArrayDescription::flat(oak->properties(), FlatArrayKlass::cast(klass)->layout_kind()).value();
    } else if (klass->is_refArray_klass()) {
      array_desc = ArrayDescription::reference(oak->properties()).value();
    }
  }
  bool can_write = AOTCacheAccess::can_generate_aot_code(klass);
  if (bottom->is_instance_klass()) {
    InstanceKlass* ik = InstanceKlass::cast(bottom);
    can_write &= AOTCacheAccess::can_generate_aot_code_for(ik);
  } else {
    assert(bottom->is_typeArray_klass(), "must be");
    can_write &= AOTCacheAccess::can_generate_aot_code(bottom);
  }
  ResourceMark rm;
  if (can_write) {
    DataKind kind = DataKind::ArrayKlass;
    if (!write_kind(kind)) {
      return false;
    }
    // Record array dimensions.
    if (!write_int(array_dim)) {
      return false;
    }
    // Record array's properties
    if (!write_int(array_desc)) {
      return false;
    }
    narrowPtr klass_narrow_ptr = AOTCacheAccess::to_narrow_ptr(bottom);
    if (!write_int((int)checked_cast<u4>(klass_narrow_ptr))) {
      return false;
    }
    log_debug(aot, codecache, metadata)("%d (A%d): Registered klass: %s%s (array) @ 0x%08x",
              compile_id(), comp_level(), klass->external_name(),
              (!bottom->is_instance_klass() ? "" : (InstanceKlass::cast(bottom)->is_initialized() ?
                                                    " (initialized)" : " (not-initialized)")),
              cast_to_u4(klass_narrow_ptr));
    return true;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Klass is not registered: %s%s (array)",
            compile_id(), comp_level(), klass->external_name(),
            (!bottom->is_instance_klass() ? "" : (InstanceKlass::cast(bottom)->is_initialized() ?
                                                  " (initialized)" : " (not-initialized)")));
  set_lookup_failed();
  return false;
}

Klass* AOTCodeReader::read_array_klass(JavaThread* thread) {
  uint array_dim;
  if (!read_int((int*)&array_dim)) {
    return nullptr;
  }
  uint array_desc;
  if (!read_int((int*)&array_desc)) {
    return nullptr;
  }
  narrowPtr klass_narrow_ptr;
  if (!read_int((int*)&klass_narrow_ptr)) {
    return nullptr;
  }
  Klass* k = AOTCacheAccess::narrow_ptr_to_klass(klass_narrow_ptr);
  if (k == nullptr || !AOTMetaspace::in_aot_cache((address)k) || !k->is_klass()) {
    // Something changed in CDS
    set_lookup_failed("Klass is not in AOT cache");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed klass: " INTPTR_FORMAT " is not in AOT cache",
              compile_id(), comp_level(), p2i((address)k));
    return nullptr;
  }
  ResourceMark rm;
  if (k->is_instance_klass() && !InstanceKlass::cast(k)->is_loaded()) {
    set_lookup_failed("Klass is not loaded");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for klass %s: not loaded",
              compile_id(), comp_level(), k->external_name());
    return nullptr;
  }
  if (!k->is_instance_klass() && !k->is_typeArray_klass()) {
    set_lookup_failed("Klass is not instance or array");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for klass %s: not instance or array",
              compile_id(), comp_level(), k->external_name());
    return nullptr;
  }
  if (array_dim < 1 || array_dim > 255) {
    set_lookup_failed("Lookup failed for array klass");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for array klass %s: wrong dimension %u",
              compile_id(), comp_level(), k->external_name(), array_dim);
    return nullptr;
  }
  Klass* ak = k->array_klass_or_null(array_dim);
  if (ak != nullptr && array_desc != ArrayProperties::Invalid().value()) {
    if (!ak->is_objArray_klass()) {
      set_lookup_failed("Lookup failed for object array klass");
      log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for %d-dimensions array klass %s: not object array",
                compile_id(), comp_level(), array_dim, k->external_name());
      return nullptr;
    }
    ArrayDescription adesc = ArrayDescription::from_value(array_desc);
    ak = ObjArrayKlass::cast(ak)->klass_from_description(adesc, thread);
  }
  if (ak == nullptr) {
    set_lookup_failed("Lookup failed for array klass");
    log_debug(aot, codecache, metadata)("%d (A%d): Lookup failed for %d-dimensions array klass %s",
              compile_id(), comp_level(), array_dim, k->external_name());
    return nullptr;
  }
  log_debug(aot, codecache, metadata)("%d (A%d): Found %d-dimensions array klass %s",
            compile_id(), comp_level(), array_dim, k->external_name());
  return ak;
}

bool AOTCodeCache::write_oop(jobject& jo) {
  oop obj = JNIHandles::resolve(jo);
  return write_oop(obj);
}

bool AOTCodeCache::write_oop(oop obj) {
  DataKind kind;
  if (obj == nullptr) {
    kind = DataKind::Null;
    if (!write_kind(kind)) {
      return false;
    }
  } else if (cast_from_oop<void *>(obj) == Universe::non_oop_word()) {
    kind = DataKind::No_Data;
    if (!write_kind(kind)) {
      return false;
    }
  } else if (java_lang_Class::is_instance(obj)) {
    if (java_lang_Class::is_primitive(obj)) {
      int bt = (int)java_lang_Class::primitive_type(obj);
      kind = DataKind::Primitive;
      if (!write_kind(kind)) {
        return false;
      }
      if (!write_int(bt)) {
        return false;
      }
      log_debug(aot, codecache, oops)("%d (A%d): Wrote primitive type klass: %s",
                compile_id(), comp_level(), type2name((BasicType)bt));
      return true;
    } else {
      Klass* klass = java_lang_Class::as_Klass(obj);
      if (!write_klass(klass)) {
        return false;
      }
    }
  } else if (java_lang_String::is_instance(obj)) {
    int k = AOTCacheAccess::get_archived_object_permanent_index(obj);  // k >= 0 means obj is a "permanent heap object"
    ResourceMark rm;
    size_t length_sz = 0;
    const char* string = java_lang_String::as_utf8_string(obj, length_sz);
    if (k >= 0) {
      kind = DataKind::String;
      if (!write_kind(kind)) {
        return false;
      }
      if (!write_int(k)) {
        return false;
      }
      log_debug(aot, codecache, oops)("%d (A%d): Wrote String object: " PTR_FORMAT " : %s",
                compile_id(), comp_level(), p2i(obj), string);
      return true;
    }
    // Not archived String object - bailout
    set_lookup_failed();
    log_debug(aot, codecache, oops)("%d (A%d): Failed to write String object: " PTR_FORMAT " : %s",
              compile_id(), comp_level(), p2i(obj), string);
    return false;
  } else if (java_lang_Module::is_instance(obj)) {
    set_lookup_failed();
    log_debug(aot, codecache, oops)("%d (A%d): Module object is not supported: " PTR_FORMAT " : %s",
              compile_id(), comp_level(), p2i(obj), obj->klass()->external_name());
    return false;
  } else if (java_lang_ClassLoader::is_instance(obj)) {
    if (obj == SystemDictionary::java_system_loader()) {
      kind = DataKind::SysLoader;
    } else if (obj == SystemDictionary::java_platform_loader()) {
      kind = DataKind::PlaLoader;
    } else {
      ResourceMark rm;
      set_lookup_failed();
      log_debug(aot, codecache, oops)("%d (A%d): Not supported Class Loader: " PTR_FORMAT " : %s",
                compile_id(), comp_level(), p2i(obj), obj->klass()->external_name());
      return false;
    }
    if (!write_kind(kind)) {
      return false;
    }
    log_debug(aot, codecache, oops)("%d (A%d): Wrote ClassLoader: java_%s_loader",
              compile_id(), comp_level(), (kind == DataKind::SysLoader ? "system" : "platform"));
    return true;
  } else {
    ResourceMark rm;
    int k = AOTCacheAccess::get_archived_object_permanent_index(obj);  // k >= 0 means obj is a "permanent heap object"
    if (k >= 0) {
      kind = DataKind::MH_Oop;
      if (!write_kind(kind)) {
        return false;
      }
      if (!write_int(k)) {
        return false;
      }
      log_debug(aot, codecache, oops)("%d (A%d): Wrote MH object: " PTR_FORMAT " : %s",
                compile_id(), comp_level(), p2i(obj), obj->klass()->external_name());
      return true;
    }
    // Not archived Java object - bailout
    set_lookup_failed();
    log_debug(aot, codecache, oops)("%d (A%d): Failed to write Java object: " PTR_FORMAT " : %s",
              compile_id(), comp_level(), p2i(obj), obj->klass()->external_name());
    return false;
  }
  return true;
}

oop AOTCodeReader::read_oop(JavaThread* thread) {
  oop obj = nullptr;
  DataKind kind;
  if (!read_kind(&kind)) {
    return nullptr;
  }
  if (kind == DataKind::Null) {
    return nullptr;
  } else if (kind == DataKind::No_Data) {
    return cast_to_oop(Universe::non_oop_word());
  } else if (kind == DataKind::Klass || kind == DataKind::ArrayKlass) {
    Klass* k = (kind == DataKind::Klass) ? read_klass() :
                                           read_array_klass(thread);
    if (k == nullptr) {
      return nullptr;
    }
    obj = k->java_mirror();
    if (obj == nullptr) {
      set_lookup_failed("Lookup failed for java_mirror");
      log_debug(aot, codecache, oops)("%d (A%d): Lookup failed for java_mirror of klass %s",
                compile_id(), comp_level(), k->external_name());
      return nullptr;
    }
  } else if (kind == DataKind::Primitive) {
    BasicType bt;
    if (!read_int((int*)&bt)) {
      return nullptr;
    }
    if (!is_java_primitive(bt) && bt != T_VOID) {
      set_lookup_failed("Lookup failed for primitive type: invalid BasicType");
      return nullptr;
    }
    obj = java_lang_Class::primitive_mirror(bt);
    log_debug(aot, codecache, oops)("%d (A%d): Read primitive type klass: %s", compile_id(), comp_level(), type2name(bt));
  } else if (kind == DataKind::String) {
    int k;
    if (!read_int(&k)) {
      return nullptr;
    }
    obj = AOTCacheAccess::get_archived_object(k);
    if (obj == nullptr) {
      set_lookup_failed("Lookup failed for String object");
      log_debug(aot, codecache, oops)("%d (A%d): Lookup failed for String object", compile_id(), comp_level());
      return nullptr;
    }
    assert(java_lang_String::is_instance(obj), "must be string");

    ResourceMark rm;
    size_t length_sz = 0;
    const char* string = java_lang_String::as_utf8_string(obj, length_sz);
    log_debug(aot, codecache, oops)("%d (A%d): Read String object: %s", compile_id(), comp_level(), string);
  } else if (kind == DataKind::SysLoader) {
    obj = SystemDictionary::java_system_loader();
    log_debug(aot, codecache, oops)("%d (A%d): Read java_system_loader", compile_id(), comp_level());
  } else if (kind == DataKind::PlaLoader) {
    obj = SystemDictionary::java_platform_loader();
    log_debug(aot, codecache, oops)("%d (A%d): Read java_platform_loader", compile_id(), comp_level());
  } else if (kind == DataKind::MH_Oop) {
    int k;
    if (!read_int(&k)) {
      return nullptr;
    }
    obj = AOTCacheAccess::get_archived_object(k);
    if (obj == nullptr) {
      set_lookup_failed("Lookup failed for MH object");
      log_debug(aot, codecache, oops)("%d (A%d): Lookup failed for MH object", compile_id(), comp_level());
      return nullptr;
    }
    ResourceMark rm;
    log_debug(aot, codecache, oops)("%d (A%d): Read MH object: " PTR_FORMAT " : %s",
              compile_id(), comp_level(), p2i(obj), obj->klass()->external_name());
  } else {
    set_lookup_failed("Unknown oop's kind");
    log_debug(aot, codecache, oops)("%d (A%d): Unknown oop's kind: %d",
              compile_id(), comp_level(), (int)kind);
    return nullptr;
  }
  return obj;
}

bool AOTCodeReader::read_oop_metadata_list(JavaThread* current, GrowableArray<Handle> &oop_list, GrowableArray<Metadata*> &metadata_list, OopRecorder* oop_recorder) {
  assert(oop_recorder == nullptr || oop_recorder->is_unused(), "only use fresh new OopRecorder");
  int count;
  if (!read_int(&count)) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    oop obj = read_oop(current);
    if (lookup_failed()) {
      return false;
    }
    Handle h(current, obj);
    oop_list.append(h);
    if (oop_recorder != nullptr) {
      jobject jo = JNIHandles::make_local(current, obj);
      // Use allocate_oop_index() to preserve indexes recorded in Dependencies
      oop_recorder->allocate_oop_index(jo);
    }
    LogStreamHandle(Trace, aot, codecache, oops) log;
    if (log.is_enabled()) {
      ResourceMark rm;
      stringStream ss;
      ss.print("%d (A%d): %d: " INTPTR_FORMAT " ", compile_id(), comp_level(), i, p2i(obj));
      if (obj == Universe::non_oop_word()) {
        ss.print("non-oop word");
      } else if (obj == nullptr) {
        ss.print("nullptr-oop");
      } else {
        obj->print_value_on(&ss);
      }
      log.print_cr("%s", ss.freeze());
    }
  }

  if (!read_int(&count)) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    Metadata* m = read_metadata(current);
    if (lookup_failed()) {
      return false;
    }
    metadata_list.append(m);
    if (oop_recorder != nullptr) {
      // Use allocate_metadata_index() to preserve indexes recorded in Dependencies
      oop_recorder->allocate_metadata_index(m);
    }
    LogStreamHandle(Trace, aot, codecache, metadata) log;
    if (log.is_enabled()) {
      ResourceMark rm;
      stringStream ss;
      ss.print("%d (A%d): %d: " INTPTR_FORMAT " ", compile_id(), comp_level(), i, p2i(m));
      if (m == (Metadata*)Universe::non_oop_word()) {
        ss.print("non-metadata word");
      } else if (m == nullptr) {
        ss.print("nullptr-metadata");
      } else {
        Metadata::print_value_on_maybe_null(&ss, m);
      }
      log.print_cr("%s", ss.freeze());
    }
  }
  return true;
}

bool AOTCodeCache::write_oop_map_set(CodeBlob& cb) {
  ImmutableOopMapSet* oopmaps = cb.oop_maps();
  int oopmaps_size = oopmaps->nr_of_bytes();
  if (!write_int(oopmaps_size)) {
    return false;
  }
  if (!write_bytes(oopmaps, oopmaps->nr_of_bytes())) {
    return false;
  }
  return true;
}

ImmutableOopMapSet* AOTCodeReader::read_oop_map_set() {
  int size;
  if (!read_int(&size)) {
    return nullptr;
  }
  address oopmaps;
  if (!get_set_read_position(&oopmaps, (uint)size)) {
    return nullptr;
  }
  return (ImmutableOopMapSet*)oopmaps;
}

bool AOTCodeCache::write_oops(nmethod* nm) {
  int count = nm->oops_count()-1;
  if (!write_int(count)) {
    return false;
  }
  for (oop* p = nm->oops_begin(); p < nm->oops_end(); p++) {
    if (!write_oop(*p)) {
      return false;
    }
  }
  return true;
}

#ifndef PRODUCT
bool AOTCodeCache::write_asm_rem_and_dbg_str(AsmRemarks& asm_remarks, DbgStrings& dbg_strings) {
  GrowableArray<const char*> remarks_str;
  GrowableArray<uint> remarks_str_len;
  uint remarks_str_size = 0;
  if (!write_asm_remarks(asm_remarks, remarks_str, remarks_str_len, &remarks_str_size)) {
    return false;
  }
  if (!write_int(remarks_str_size)) {
    return false;
  }

  GrowableArray<const char*> dbg_str;
  GrowableArray<uint> dbg_str_len;
  uint dbg_str_size = 0;
  if (!write_dbg_strings(dbg_strings, dbg_str, dbg_str_len, &dbg_str_size)) {
    return false;
  }
  if (!write_int(dbg_str_size)) {
    return false;
  }

  uint remarks_str_start = _write_position;
  assert(remarks_str.length() == remarks_str_len.length(), "sanity");
  for (int i = 0; i < remarks_str.length(); i++) {
    const char* str = remarks_str.at(i);
    uint len = remarks_str_len.at(i);
    if (!write_bytes(str, len)) {
      return false;
    }
  }
  assert(remarks_str_size == (_write_position - remarks_str_start), "%u != (%u - %u)",
         remarks_str_size, _write_position, remarks_str_start);

  uint dbg_str_start = _write_position;
  for (int i = 0; i < dbg_str.length(); i++) {
    const char* str = dbg_str.at(i);
    uint len = dbg_str_len.at(i);
    if (!write_bytes(str, len)) {
      return false;
    }
    log_trace(aot, codecache)("Wrote dbg string %d '%s'", i, str);
  }
  assert(dbg_str_size == (_write_position - dbg_str_start), "%u != (%u - %u)",
         dbg_str_size, _write_position, dbg_str_start);
  return true;
}

bool AOTCodeReader::read_asm_rem_and_dbg_str() {
  if (!read_int(&_asm_remarks_count)) {
    return false;
  }
  if (_asm_remarks_count < 0) {
    log_warning(aot, codecache)("Damaged asm remarks: negative count %d", _asm_remarks_count);
    return false;
  }
  uint asm_remarks_size = (uint)_asm_remarks_count * sizeof(AsmRemData);
  if (!get_set_read_position((address*)&_asm_remarks_data, asm_remarks_size)) {
    return false;
  }
  int asm_remarks_str_size;
  if (!read_int(&asm_remarks_str_size)) {
    return false;
  }
  if (asm_remarks_str_size < 0) {
    log_warning(aot, codecache)("Damaged asm remarks: negative size %d", asm_remarks_str_size);
    return false;
  }

  if (!read_int(&_dbg_strings_count)) {
    return false;
  }
  if (_dbg_strings_count < 0) {
    log_warning(aot, codecache)("Damaged dbg strings: negative count %d", _dbg_strings_count);
    return false;
  }
  uint dbg_str_size = (uint)_dbg_strings_count * sizeof(DbgStrData);
  if (!get_set_read_position((address*)&_dbg_strings_data, dbg_str_size)) {
    return false;
  }
  int dbg_strings_size;
  if (!read_int(&dbg_strings_size)) {
    return false;
  }
  if (dbg_strings_size < 0) {
    log_warning(aot, codecache)("Damaged dbg strings: negative size %d", dbg_strings_size);
    return false;
  }

  uint strings_size = static_cast<uint>(asm_remarks_str_size);
  const char* strings_base;
  if (!get_set_read_position((address*)&strings_base, strings_size)) {
    return false;
  }
  _asm_remarks_strings = _asm_remarks_count == 0 ? nullptr :
                                                   NEW_C_HEAP_ARRAY(const char*, _asm_remarks_count, mtCode);
  uint offset = 0;
  int  i   = 0;
  uint off = 0;
  uint len = 0;
  for (; i < _asm_remarks_count; i++) {
    off = _asm_remarks_data[i].str_offset;
    len = _asm_remarks_data[i].str_len;
    if (offset != off || len == 0 || off > strings_size || len > (strings_size - off)) {
      break;
    }
    const char* str = strings_base + off;
    if (str[len - 1] != '\0') {
      break;
    }
    _asm_remarks_strings[i] = str;
    offset += len;
  }
  if (i < _asm_remarks_count) {
    log_warning(aot, codecache)("Damaged asm remark %d [%u + %u] in AOT entry %u " INTPTR_FORMAT " [%u + %u]", i, off, len, _entry->id(), p2i(_entry), _entry->offset(), _entry->size());
    return false;
  }
  if (offset != strings_size) {
    log_warning(aot, codecache)("Damaged asm remarks: size %u vs cached %u , in AOT entry %u " INTPTR_FORMAT " [%u + %u]", offset, (uint)asm_remarks_str_size, _entry->id(), p2i(_entry), _entry->offset(), _entry->size());
    return false;
  }

  strings_size = static_cast<uint>(dbg_strings_size);
  if (!get_set_read_position((address*)&strings_base, strings_size)) {
    return false;
  }
  _dbg_strings = _dbg_strings_count == 0 ? nullptr :
                                          NEW_C_HEAP_ARRAY(const char*, _dbg_strings_count, mtCode);
  offset = 0;
  i   = 0;
  off = 0;
  len = 0;
  for (; i < _dbg_strings_count; i++) {
    off = _dbg_strings_data[i].str_offset;
    len = _dbg_strings_data[i].str_len;
    if (offset != off || len == 0 || off > strings_size || len > (strings_size - off)) {
      break;
    }
    const char* str = strings_base + off;
    if (str[len - 1] != '\0') {
      break;
    }
    _dbg_strings[i] = str;
    offset += len;
  }
  if (i < _dbg_strings_count) {
    log_warning(aot, codecache)("Damaged dbg strings %d [%u + %u] in AOT entry %u " INTPTR_FORMAT " [%u + %u]", i, off, len, _entry->id(), p2i(_entry), _entry->offset(), _entry->size());
    return false;
  }
  if (offset != strings_size) {
    log_warning(aot, codecache)("Damaged dbg strings: size %u vs cached %u , in AOT entry %u " INTPTR_FORMAT " [%u + %u]", offset, (uint)dbg_strings_size, _entry->id(), p2i(_entry), _entry->offset(), _entry->size());
    return false;
  }
  return true;
}

bool AOTCodeCache::write_asm_remarks(AsmRemarks& asm_remarks, GrowableArray<const char*>& remarks, GrowableArray<uint>& remarks_len, uint* size) {
  if (!align_write_int()) {
    return false;
  }
  // Write asm remarks
  uint* count_ptr = (uint *)reserve_bytes(sizeof(uint));
  if (count_ptr == nullptr) {
    return false;
  }
  uint count = 0;
  uint str_offset = 0;
  bool result = asm_remarks.iterate([&] (uint offset, const char* str) -> bool {
    if (!write_int(offset)) {
      return false;
    }
    if (!write_int(str_offset)) {
      return false;
    }
    uint len = (uint)strlen(str) + 1;
    if (!write_int(len)) {
      return false;
    }
    remarks.append(str);
    remarks_len.append(len);
    str_offset += len;
    count += 1;
    return true;
  });
  if (result) {
    *count_ptr = count;
    *size = str_offset;
    log_trace(aot, codecache)("Wrote asm remarks count=%u size=%u", count, str_offset);
  } else {
    *count_ptr = 0;
    *size = 0;
    log_trace(aot, codecache)("Failed write asm remark %u offset=%u", count, str_offset);
  }
  return result;
}

void AOTCodeReader::restore_asm_remarks(AsmRemarks& asm_remarks) {
  // Read asm remarks
  int count = _asm_remarks_count;
  log_trace(aot, codecache)("Restoring %d asm remarks", count);
  for (int i = 0; i < count; i++) {
    uint remark_offset = _asm_remarks_data[i].offset;
    const char* remark = _asm_remarks_strings[i];
    asm_remarks.insert(remark_offset, remark);
  }
  if (_asm_remarks_strings != nullptr) {
    FREE_C_HEAP_ARRAY(_asm_remarks_strings);
  }
}

bool AOTCodeCache::write_dbg_strings(DbgStrings& dbg_strings, GrowableArray<const char*>& strings, GrowableArray<uint>&strings_len, uint* size) {
  if (!align_write_int()) {
    return false;
  }
  // Write dbg strings
  uint* count_ptr = (uint *)reserve_bytes(sizeof(uint));
  if (count_ptr == nullptr) {
    return false;
  }
  uint count = 0;
  uint str_offset = 0;
  bool result = dbg_strings.iterate([&] (const char* str) -> bool {
    if (!write_int(str_offset)) {
      return false;
    }
    uint len = (uint)strlen(str) + 1;
    if (!write_int(len)) {
      return false;
    }
    strings.append(str);
    strings_len.append(len);
    str_offset += len;

    count += 1;
    return true;
  });
  if (result) {
    *count_ptr = count;
    *size = str_offset;
    log_trace(aot, codecache)("Wrote dbg strings count=%u size=%u", count, str_offset);
  } else {
    *count_ptr = 0;
    *size = 0;
    log_trace(aot, codecache)("Failed write dbg string %u offset=%u", count, str_offset);
  }
  return result;
}

void AOTCodeReader::restore_dbg_strings(DbgStrings& dbg_strings) {
  // Read dbg strings
  int count = _dbg_strings_count;
  log_trace(aot, codecache)("Restoring %d dbg strings", count);
  for (int i = 0; i < count; i++) {
    const char* str = _dbg_strings[i];
    dbg_strings.insert(str);
  }
  if (_dbg_strings != nullptr) {
    FREE_C_HEAP_ARRAY(_dbg_strings);
  }
}
#endif // PRODUCT

//======================= AOTCodeAddressTable ===============

// address table ids for generated routine entry adresses, external
// addresses and C string addresses are partitioned into positive
// integer ranges defined by the following positive base and max
// values i.e.
//   [_extrs_base, _extrs_base + _extrs_max -1],
//   [_stubs_base, _stubs_base + _stubs_max -1],
//   [_c_str_base, _c_str_base + _C_strings_count],

#define _extrs_max 500
#define _stubs_max static_cast<int>(EntryId::NUM_ENTRYIDS)

#define _extrs_base 0
#define _stubs_base (_extrs_base + _extrs_max)
#define _all_max    (_stubs_base + _stubs_max)

// setter for external addresses and string addresses inserts new
// addresses in the order they are encountered them which must remain
// the same across an assembly run and subsequent production run

#define ADD_EXTERNAL_ADDRESS(addr)                               \
  {                                                              \
    hash_address((address) addr, _extrs_base + _extrs_length);   \
    _extrs_addr[_extrs_length++] = (address) (addr);             \
    assert(_extrs_length < _extrs_max, "increase size");        \
  }

// insert into to the address hash table the index of an external
// address or a stub address in the list of external or stub
// addresses, respectively, keyed by the relevant address

void AOTCodeAddressTable::hash_address(address addr, int idx) {
  // only do this if we have a non-null address to record and the
  // cache is open for dumping
  if (addr == nullptr) {
    return;
  }
  // check opened_cache because this can be called before the cache is
  // properly initialized and only continue when dumping is enabled
  if (opened_cache != nullptr && opened_cache->for_dump()) {
    if (_hash_table == nullptr) {
      _hash_table = new (mtCode) AOTCodeAddressHashTable();
    }
    assert(_hash_table->get(addr) == nullptr, "repeated insert of address " INTPTR_FORMAT, p2i(addr));
    _hash_table->put(addr, idx);
    log_trace(aot, codecache)("Address " INTPTR_FORMAT " inserted into AOT Code Cache address hash table with index '%d'",
                              p2i(addr), idx);
  }
}

static bool initializing_extrs = false;

void AOTCodeAddressTable::init_extrs() {
  if (_extrs_complete || initializing_extrs) return; // Done already

  initializing_extrs = true;
  _extrs_addr = NEW_C_HEAP_ARRAY(address, _extrs_max, mtCode);
  memset(_extrs_addr, 0, _extrs_max * sizeof(address));

  {
    // Required by initial stubs
    ADD_EXTERNAL_ADDRESS(SharedRuntime::exception_handler_for_return_address); // used by forward_exception
    ADD_EXTERNAL_ADDRESS(CompressedKlassPointers::base_addr());
    ADD_EXTERNAL_ADDRESS(CompressedOops::base_addr()); // used by call_stub
    ADD_EXTERNAL_ADDRESS(Thread::current); // used by call_stub
    ADD_EXTERNAL_ADDRESS(SharedRuntime::throw_StackOverflowError);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::throw_delayed_StackOverflowError);
    ADD_EXTERNAL_ADDRESS(StubRoutines::crc_table_addr());
    ADD_EXTERNAL_ADDRESS(StubRoutines::verify_oop_count_addr()); // used by generate_verify_oop()
    ADD_EXTERNAL_ADDRESS(StubRoutines::verify_oop_subroutine_entry_address());
    if (ValueTypeReturnedAsFields) {
      ADD_EXTERNAL_ADDRESS(SharedRuntime::store_value_type_fields_to_buf);
    }
  }

  // Record addresses of VM runtime methods
  ADD_EXTERNAL_ADDRESS(SharedRuntime::fixup_callers_callsite);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::handle_wrong_method);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::handle_wrong_method_abstract);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::handle_wrong_method_ic_miss);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::allocate_value_types);
#if defined(AARCH64) && !defined(ZERO)
  ADD_EXTERNAL_ADDRESS(JavaThread::aarch64_get_thread_helper);
#endif
#if (defined(AARCH64) || defined(RISCV64)) && !defined(ZERO)
  ADD_EXTERNAL_ADDRESS(BarrierSetAssembler::patching_epoch_addr());
#endif

#ifndef PRODUCT
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_jbyte_array_copy_ctr); // used by arraycopy stub on arm32 and x86_64
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_jshort_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_jint_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_jlong_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_oop_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_checkcast_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_unsafe_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_generic_array_copy_ctr); // used by arraycopy stub
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_unsafe_set_memory_ctr); // used by arraycopy stub
#endif /* PRODUCT */

  ADD_EXTERNAL_ADDRESS(SharedRuntime::enable_stack_reserved_zone);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::rc_trace_method_entry);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::reguard_yellow_pages);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dtrace_method_entry);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dtrace_method_exit);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::complete_monitor_unlocking_C);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::OSR_migration_end);

#if defined(AMD64) && !defined(ZERO)
  ADD_EXTERNAL_ADDRESS(SharedRuntime::montgomery_multiply);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::montgomery_square);
#endif // defined(AMD64) && !defined(ZERO)

  ADD_EXTERNAL_ADDRESS(SharedRuntime::d2f);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::d2i);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::d2l);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dcos);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dexp);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dlog);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dlog10);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dpow);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dsin);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::dtan);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::f2i);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::f2l);
#ifndef ZERO
  ADD_EXTERNAL_ADDRESS(SharedRuntime::drem);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::frem);
#endif
  ADD_EXTERNAL_ADDRESS(SharedRuntime::l2d);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::l2f);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::ldiv);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::lmul);
  ADD_EXTERNAL_ADDRESS(SharedRuntime::lrem);

  ADD_EXTERNAL_ADDRESS(ThreadIdentifier::unsafe_offset());
  ADD_EXTERNAL_ADDRESS(ObjectMonitorTable::current_table_address());

  ADD_EXTERNAL_ADDRESS(os::javaTimeMillis);
  ADD_EXTERNAL_ADDRESS(os::javaTimeNanos);
#ifndef PRODUCT
  ADD_EXTERNAL_ADDRESS(os::breakpoint);
  ADD_EXTERNAL_ADDRESS(&SharedRuntime::_partial_subtype_ctr);
#if defined(AARCH64)
  ADD_EXTERNAL_ADDRESS(JavaThread::verify_cross_modify_fence_failure);
#endif
#endif // !PRODUCT

#if INCLUDE_JVMTI
  ADD_EXTERNAL_ADDRESS(&JvmtiExport::_should_notify_object_alloc);
#endif /* INCLUDE_JVMTI */
  // For JVMTI
  ADD_EXTERNAL_ADDRESS(MountUnmountDisabler::notify_jvmti_events_address());
  ADD_EXTERNAL_ADDRESS(MountUnmountDisabler::global_vthread_transition_disable_count_address());

#if INCLUDE_JFR
  ADD_EXTERNAL_ADDRESS(JfrIntrinsicSupport::write_checkpoint);
  ADD_EXTERNAL_ADDRESS(JfrIntrinsicSupport::return_lease);
  ADD_EXTERNAL_ADDRESS(JfrIntrinsicSupport::epoch_generation_address());
  ADD_EXTERNAL_ADDRESS(&VMContinuations)
#endif
  // For JFR
  ADD_EXTERNAL_ADDRESS(os::elapsed_counter);
#if defined(X86) && !defined(ZERO)
  ADD_EXTERNAL_ADDRESS(Rdtsc::elapsed_counter);
#endif

  ADD_EXTERNAL_ADDRESS(UpcallLinker::handle_uncaught_exception); // used by upcall_stub_exception_handler

  {
    // Required by Shared blobs
    ADD_EXTERNAL_ADDRESS(Deoptimization::fetch_unroll_info);
    ADD_EXTERNAL_ADDRESS(Deoptimization::unpack_frames);
    ADD_EXTERNAL_ADDRESS(SafepointSynchronize::handle_polling_page_exception);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::resolve_opt_virtual_call_C);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::resolve_virtual_call_C);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::resolve_static_call_C);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::throw_AbstractMethodError);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::throw_IncompatibleClassChangeError);
    ADD_EXTERNAL_ADDRESS(SharedRuntime::throw_NullPointerException_at_call);
  }

#ifdef COMPILER1
  {
    // Required by C1 blobs
    ADD_EXTERNAL_ADDRESS(static_cast<int (*)(oopDesc*)>(SharedRuntime::dtrace_object_alloc));
    ADD_EXTERNAL_ADDRESS(SharedRuntime::register_finalizer);
    ADD_EXTERNAL_ADDRESS(Runtime1::is_instance_of);
    ADD_EXTERNAL_ADDRESS(Runtime1::exception_handler_for_pc);
    ADD_EXTERNAL_ADDRESS(Runtime1::check_abort_on_vm_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::new_instance);
    ADD_EXTERNAL_ADDRESS(Runtime1::counter_overflow);
    ADD_EXTERNAL_ADDRESS(Runtime1::new_type_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::new_object_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::new_multi_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_range_check_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_index_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_div0_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_null_pointer_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_array_store_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_class_cast_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_incompatible_class_change_error);
    ADD_EXTERNAL_ADDRESS(Runtime1::monitorenter);
    ADD_EXTERNAL_ADDRESS(Runtime1::monitorexit);
    ADD_EXTERNAL_ADDRESS(Runtime1::deoptimize);
    ADD_EXTERNAL_ADDRESS(Runtime1::access_field_patching);
    ADD_EXTERNAL_ADDRESS(Runtime1::move_klass_patching);
    ADD_EXTERNAL_ADDRESS(Runtime1::move_mirror_patching);
    ADD_EXTERNAL_ADDRESS(Runtime1::move_appendix_patching);
    ADD_EXTERNAL_ADDRESS(Runtime1::predicate_failed_trap);
    ADD_EXTERNAL_ADDRESS(Runtime1::unimplemented_entry);
    ADD_EXTERNAL_ADDRESS(Runtime1::trace_block_entry);
    ADD_EXTERNAL_ADDRESS(Runtime1::new_null_free_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::load_flat_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::store_flat_array);
    ADD_EXTERNAL_ADDRESS(Runtime1::substitutability_check);
    ADD_EXTERNAL_ADDRESS(Runtime1::buffer_value_args);
    ADD_EXTERNAL_ADDRESS(Runtime1::buffer_value_args_no_receiver);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_identity_exception);
    ADD_EXTERNAL_ADDRESS(Runtime1::throw_illegal_monitor_state_exception);

    ResourceMark rm;
    GrowableArray<address> external_addresses;
    // publish static addresses referred to by C1 runtime
    Runtime1::init_AOTAddressTable(external_addresses);
    add_external_addresses(external_addresses);
  }
#endif // COMPILER1

#ifdef COMPILER2
  {
    // Required by C2 blobs
    ADD_EXTERNAL_ADDRESS(Deoptimization::uncommon_trap);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::handle_exception_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::new_instance_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::new_array_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::new_array_nozero_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::multianewarray2_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::multianewarray3_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::multianewarray4_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::multianewarray5_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::multianewarrayN_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::complete_monitor_locking_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::monitor_notify_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::monitor_notifyAll_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::rethrow_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::slow_arraycopy_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::register_finalizer_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::compile_method_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::load_unknown_value_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::store_unknown_value_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::vthread_end_first_transition_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::vthread_start_final_transition_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::vthread_start_transition_C);
    ADD_EXTERNAL_ADDRESS(OptoRuntime::vthread_end_transition_C);
    ADD_EXTERNAL_ADDRESS(Parse::trap_stress_counter_address());
    // Used by lookup_secondary_supers_table
    ADD_EXTERNAL_ADDRESS(Klass::on_secondary_supers_verification_failure);
  }
#if defined(AMD64) || defined(AARCH64)
  ADD_EXTERNAL_ADDRESS(C2_MacroAssembler::abort_verify_int_in_range);
  ADD_EXTERNAL_ADDRESS(C2_MacroAssembler::abort_verify_long_in_range);
#endif // defined(AMD64) || defined(AARCH64)

#ifndef PRODUCT
  if (CountCompiledCalls) {
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_normal_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_static_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_interface_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_inlined_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_inlined_static_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_inlined_interface_calls_addr());
    ADD_EXTERNAL_ADDRESS(SharedRuntime::nof_megamorphic_calls_addr());
  }
#endif // NOT PRODUCT
#endif // COMPILER2

  ADD_EXTERNAL_ADDRESS(BarrierSetNMethod::nmethod_stub_entry_barrier); // used by method_entry_barrier
#if INCLUDE_G1GC
  if (UseG1GC) {
    ADD_EXTERNAL_ADDRESS(G1BarrierSetRuntime::write_ref_field_pre_entry);
    ADD_EXTERNAL_ADDRESS(G1BarrierSetRuntime::write_ref_array_pre_narrow_oop_entry); // used by arraycopy stubs
    ADD_EXTERNAL_ADDRESS(G1BarrierSetRuntime::write_ref_array_pre_oop_entry); // used by arraycopy stubs
    ADD_EXTERNAL_ADDRESS(G1BarrierSetRuntime::write_ref_array_post_entry); // used by arraycopy stubs
    ADD_EXTERNAL_ADDRESS(G1BarrierSetRuntime::clone_addr());
  }
#endif
#if INCLUDE_SHENANDOAHGC
  if (UseShenandoahGC) {
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::write_barrier_pre);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::write_barrier_pre_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_strong);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_strong_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_strong_narrow_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_weak);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_weak_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_weak_narrow_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_phantom);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_phantom_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::load_reference_barrier_phantom_narrow_narrow);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::arraycopy_barrier_oop);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::arraycopy_barrier_narrow_oop);
    ADD_EXTERNAL_ADDRESS(ShenandoahRuntime::clone);
  }
#endif
#if INCLUDE_ZGC
  if (UseZGC) {
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::load_barrier_on_oop_field_preloaded_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::load_barrier_on_oop_field_preloaded_store_good_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::load_barrier_on_weak_oop_field_preloaded_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::load_barrier_on_phantom_oop_field_preloaded_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::no_keepalive_load_barrier_on_weak_oop_field_preloaded_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::no_keepalive_load_barrier_on_phantom_oop_field_preloaded_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::store_barrier_on_oop_field_with_healing_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::store_barrier_on_oop_field_without_healing_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::no_keepalive_store_barrier_on_oop_field_without_healing_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::store_barrier_on_native_oop_field_without_healing_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::load_barrier_on_oop_array_addr());
    ADD_EXTERNAL_ADDRESS(ZBarrierSetRuntime::clone_addr());

    ADD_EXTERNAL_ADDRESS(ZPointerVectorLoadBadMask);
    ADD_EXTERNAL_ADDRESS(ZPointerVectorStoreBadMask);
    ADD_EXTERNAL_ADDRESS(ZPointerVectorStoreGoodMask);
#if defined(AMD64)
    ADD_EXTERNAL_ADDRESS(&ZPointerLoadShift);
    extern address ZPointerLoadShiftTableAddr;
    ADD_EXTERNAL_ADDRESS(&ZPointerLoadShiftTableAddr);
#endif
  } // UseZGC
#endif // INCLUDE_ZGC

#ifndef ZERO
#if defined(AMD64) || defined(AARCH64) || defined(RISCV64)
  ADD_EXTERNAL_ADDRESS(MacroAssembler::debug64);
#endif // defined(AMD64) || defined(AARCH64) || defined(RISCV64)
#if defined(AMD64)
  ADD_EXTERNAL_ADDRESS(warning);
#endif // defined(AMD64)
#endif // ZERO

  // addresses of fields in AOT runtime constants area
  address* p = AOTRuntimeConstants::field_addresses_list();
  while (*p != nullptr) {
    address to_add = (address)*p++;
    ADD_EXTERNAL_ADDRESS(to_add);
  }

  log_debug(aot, codecache, init)("External addresses opened and recorded");
  // allocate storage for stub entries
  _stubs_addr = NEW_C_HEAP_ARRAY(address, _stubs_max, mtCode);
  memset(_stubs_addr, 0, _stubs_max * sizeof(address));
  log_debug(aot, codecache, init)("Stub addresses opened");
}

void AOTCodeAddressTable::init_extrs2() {
  assert(initializing_extrs && !_extrs_complete,
         "invalid sequence for init_extrs2");
  {
    ADD_EXTERNAL_ADDRESS(Continuation::prepare_thaw); // used by cont_thaw
    ADD_EXTERNAL_ADDRESS(Continuation::thaw_entry()); // used by cont_thaw
    ADD_EXTERNAL_ADDRESS(ContinuationEntry::thaw_call_pc_address()); // used by cont_preempt_stub
    ADD_EXTERNAL_ADDRESS(Continuation::freeze_entry()); // used by gen_continuation_yield
  }
  _extrs2_length = _extrs_length;
  _final_extrs_length = _extrs_length + add_c1_extrs_blobs(true /* count_only*/);
  // C1 GC blobs have to be recorded later but we need to mark current
  // extrs table as complete for stubs loading.
  _extrs_complete = true;
  initializing_extrs = false;
  log_info(aot, codecache, init)("External addresses %d recorded", _extrs_length);
}

void AOTCodeAddressTable::add_external_addresses(GrowableArray<address>& addresses) {
  assert(initializing_extrs && !_extrs_complete,
         "invalid sequence for add_external_addresses");
  for (int i = 0; i < addresses.length(); i++) {
    ADD_EXTERNAL_ADDRESS(addresses.at(i));
  }
  log_debug(aot, codecache, init)("Recorded %d additional external addresses",
                                  addresses.length());
}

void AOTCodeAddressTable::add_stub_entry(EntryId entry_id, address a) {
  assert(_extrs_complete || initializing_extrs,
         "recording stub entry address before external addresses complete");
  assert(!(StubInfo::is_shared(StubInfo::stub(entry_id)) && _shared_stubs_complete), "too late to add shared entry");
  assert(!(StubInfo::is_stubgen(StubInfo::stub(entry_id)) && _stubgen_stubs_complete), "too late to add stubgen entry");
  assert(!(StubInfo::is_c1(StubInfo::stub(entry_id)) && _c1_stubs_complete), "too late to add c1 entry");
  assert(!(StubInfo::is_c2(StubInfo::stub(entry_id)) && _c2_stubs_complete), "too late to add c2 entry");
  log_debug(aot, stubs)("Recording address 0x%p for %s entry %s", a, StubInfo::name(StubInfo::stubgroup(entry_id)), StubInfo::name(entry_id));
  int idx = static_cast<int>(entry_id);
  hash_address(a, _stubs_base + idx);
  _stubs_addr[idx] = a;
}

void AOTCodeAddressTable::set_shared_stubs_complete() {
  assert(!_shared_stubs_complete, "repeated close for shared stubs!");
  _shared_stubs_complete = true;
  log_info(aot, codecache, init)("Shared stubs recorded and closed");
}

uint AOTCodeAddressTable::add_c1_extrs_blobs(bool count_only) {
  if (CompilationPolicy::c1_count() == 0 && CompilationPolicy::ac1_count() == 0) {
    assert(count_only, "should be called only from init_extrs2 when C1 is disabled");
    return 0;
  }
  uint count = 0;
  // Use the same conditions as in set_c1_stubs_complete()
#ifdef COMPILER1
#if INCLUDE_G1GC
  if (UseG1GC) {
    if (!count_only) {
      G1BarrierSetC1* bs = (G1BarrierSetC1*)BarrierSet::barrier_set()->barrier_set_c1();
      ADD_EXTERNAL_ADDRESS(bs->pre_barrier_c1_runtime_code_blob()->code_begin());
    }
    count += 1;
  }
#endif // INCLUDE_G1GC
#if INCLUDE_ZGC
  if (UseZGC) {
    if (!count_only) {
      ZBarrierSetC1* bs = (ZBarrierSetC1*)BarrierSet::barrier_set()->barrier_set_c1();
      ADD_EXTERNAL_ADDRESS(bs->_load_barrier_on_oop_field_preloaded_runtime_stub);
      ADD_EXTERNAL_ADDRESS(bs->_load_barrier_on_weak_oop_field_preloaded_runtime_stub);
      ADD_EXTERNAL_ADDRESS(bs->_store_barrier_on_oop_field_with_healing);
      ADD_EXTERNAL_ADDRESS(bs->_store_barrier_on_oop_field_without_healing);
    }
    count += 4;
  }
#endif // INCLUDE_ZGC
#if INCLUDE_SHENANDOAHGC
  if (UseShenandoahGC) {
    ShenandoahBarrierSetC1* bs = (ShenandoahBarrierSetC1*)BarrierSet::barrier_set()->barrier_set_c1();
    if (ShenandoahSATBBarrier) {
      if (!count_only) {
        ADD_EXTERNAL_ADDRESS(bs->keepalive_barrier_c1_runtime_code_blob()->code_begin());
      }
      count += 1;
    }
    if (ShenandoahLoadRefBarrier) {
      if (!count_only) {
        ADD_EXTERNAL_ADDRESS(bs->load_reference_barrier_strong_rt_code_blob()->code_begin());
        ADD_EXTERNAL_ADDRESS(bs->load_reference_barrier_strong_native_rt_code_blob()->code_begin());
        ADD_EXTERNAL_ADDRESS(bs->load_reference_barrier_weak_rt_code_blob()->code_begin());
        ADD_EXTERNAL_ADDRESS(bs->load_reference_barrier_phantom_rt_code_blob()->code_begin());
      }
      count += 4;
    }
  }
#endif // INCLUDE_SHENANDOAHGC
#endif // COMPILER1
  return count;
}

void AOTCodeAddressTable::set_c1_stubs_complete() {
  assert(!_c1_stubs_complete, "repeated close for c1 stubs!");
  assert(_extrs_length == _extrs2_length, "%u != %u", _extrs_length, _extrs2_length);

  uint count = add_c1_extrs_blobs(false /* count_only*/);
  assert(_extrs2_length == _extrs_length - count, "%u != %u", _extrs2_length, (_extrs_length - count));
  assert(_extrs_length  == _final_extrs_length, "%u != %u", _extrs_length, _final_extrs_length);

  _c1_stubs_complete = true;
  log_info(aot, codecache, init)("C1 stubs recorded and closed");
  log_info(aot, codecache, init)("External C1 addresses %u recorded", count);
}

void AOTCodeAddressTable::set_c2_stubs_complete() {
  assert(!_c2_stubs_complete, "repeated close for c2 stubs!");
  _c2_stubs_complete = true;
  log_info(aot, codecache, init)("C2 stubs recorded and closed");
}

void AOTCodeAddressTable::set_stubgen_stubs_complete() {
  assert(!_stubgen_stubs_complete, "repeated close for stubgen stubs!");
  _stubgen_stubs_complete = true;
  log_info(aot, codecache, init)("StubGen stubs recorded and closed");
}

#ifdef PRODUCT
#define INITIAL_STR_CACHE_SIZE 200
#else
#define INITIAL_STR_CACHE_SIZE 2000
#endif
static const int _c_str_base = _all_max;

static GrowableArray<const char*>* _C_strings = nullptr; // Cached duplicates
static GrowableArray<int>* _C_strings_id = nullptr;  // id corresponding to index in _C_strings[]
static GrowableArray<int>* _C_strings_ix = nullptr;  // index in _C_strings[] corresponding to id

static const char** _cached_C_strings = nullptr;
static int _C_strings_count = 0;
static int _C_strings_used = 0;

void AOTCodeCache::init_C_strings_caching() {
  assert(_C_strings == nullptr, "Initialize only once");
  // Allocate arrays in C heap
  _C_strings = new(mtCode) GrowableArray<const char*>(INITIAL_STR_CACHE_SIZE, 0, nullptr, mtCode);
  _C_strings_id  = new(mtCode) GrowableArray<int>(INITIAL_STR_CACHE_SIZE, 0, -1, mtCode);
  _C_strings_ix  = new(mtCode) GrowableArray<int>(INITIAL_STR_CACHE_SIZE, 0, -1, mtCode);
}

bool AOTCodeCache::load_strings() {
  uint strings_count = _load_header->strings_count();
  if (strings_count == 0) {
    return true;
  }
  uint strings_offset = _load_header->strings_offset();

  // First is the array of cached strings length
  uint* string_lengths = (uint*)addr(strings_offset);
  strings_offset += (strings_count * sizeof(uint));
  uint space_left = _load_size - strings_offset;

  // We don't need to duplcate strings from AOT cache to C heap
  // because we don't remove AOT code cache anymore.
  const char** strings_ref = NEW_C_HEAP_ARRAY(const char*, strings_count, mtCode);
  uint  strings_size = 0;
  char* start = (char*)addr(strings_offset);
  char* p = start;
  for (uint i = 0; i < strings_count; i++) {
    uint len = string_lengths[i];
    strings_size += len;
    if (len == 0 || len > space_left || start[strings_size - 1] != '\0') {
      load_failure_log().print_cr("AOT Code Cache disabled: C string %u is damaged", i);
      FREE_C_HEAP_ARRAY(strings_ref);
      return false;
    }
    space_left -= len;
    strings_ref[i] = p;
    log_trace(aot, codecache, stringtable)("load_strings: _C_strings[%d] " INTPTR_FORMAT " '%s'", i, p2i(p), p);
    p += len;
  }
  if (space_left >= DATA_ALIGNMENT) {
    load_failure_log().print_cr("AOT Code Cache disabled: unaccounted space after C strings");
    FREE_C_HEAP_ARRAY(strings_ref);
    return false;
  }

  _cached_C_strings = strings_ref;
  _C_strings_count  = strings_count;
  log_info(aot, codecache, init)("  Loaded %d C strings of total length %d at offset %d from AOT Code Cache", _C_strings_count, strings_size, strings_offset);
  return true;
}

int AOTCodeCache::store_strings() {
  MutexLocker ml(AOTCodeCStrings_lock, Mutex::_no_safepoint_check_flag);
  if (_C_strings_used > 0) {
    uint offset = _write_position;
    uint length = 0;
    uint* lengths = (uint *)reserve_bytes(sizeof(uint) * _C_strings_used);
    if (lengths == nullptr) {
      return -1;
    }
    // Write strings into AOT cache in `id` order.
    for (int i = 0; i < _C_strings_used; i++) {
      const char* str = _C_strings->at(_C_strings_ix->at(i));
      log_trace(aot, codecache, stringtable)("store_strings: _C_strings[%d] " INTPTR_FORMAT " '%s'", i, p2i(str), str);
      uint len = (uint)strlen(str) + 1;
      length += len;
      assert(len < 1000, "big string: %s", str);
      lengths[i] = len;
      if (!write_bytes(str, len)) {
        return -1;
      }
    }
    log_debug(aot, codecache, exit)("  Wrote %d C strings of total length %d at offset %d to AOT Code Cache",
                                    _C_strings_used, length, offset);
  }
  return _C_strings_used;
}

const char* AOTCodeCache::add_C_string(const char* str) {
  if (is_on_for_dump() && str != nullptr) {
    MutexLocker ml(AOTCodeCStrings_lock, Mutex::_no_safepoint_check_flag);
    AOTCodeAddressTable* table = addr_table();
    assert(table != nullptr, "should be initialized already");
    return table->add_C_string(str);
  }
  return str;
}

// Identical C strings get the same ID
const char* AOTCodeAddressTable::add_C_string(const char* str) {
  assert_lock_strong(AOTCodeCStrings_lock);
  for (int i = 0; i < _C_strings_count; i++) {
    const char* dup = _C_strings->at(i);
    if (strcmp(dup, str) == 0) {
      return dup;
    }
  }
  // Add one new string.
  // Passed in string can be freed and used space become inaccessible.
  // Duplicate string for future compare.
  const char* dup = os::strdup(str, mtCode);
  _C_strings->at_put_grow(_C_strings_count, dup);
  _C_strings_id->at_put_grow(_C_strings_count, -1);
  log_trace(aot, codecache, stringtable)("add_C_string: [%d] " INTPTR_FORMAT " '%s'", _C_strings_count, p2i(dup), dup);
  _C_strings_count++;
  return dup;
}

int AOTCodeAddressTable::id_for_C_string(address str) {
  assert(AOTCodeCache::is_on_for_dump(), "should be called only during AOT code cache dump");
  if (str == nullptr) {
    return BAD_ADDRESS_ID;
  }
  MutexLocker ml(AOTCodeCStrings_lock, Mutex::_no_safepoint_check_flag);
  for (int i = 0; i < _C_strings_count; i++) {
    if (_C_strings->at(i) == (const char*)str) { // found
      int id = _C_strings_id->at(i);
      if (id >= 0) {
        assert(id < _C_strings_used, "%d >= %d", id , _C_strings_used);
        return id; // Found recorded
      }
      // Not found in recorded, add new
      id = _C_strings_used++;
      _C_strings_ix->at_put_grow(id, i);
      _C_strings_id->at_put_grow(i, id);
      log_trace(aot, codecache, stringtable)("id_for_C_string: _C_strings[%d ==> %d] " INTPTR_FORMAT " '%s'", i, id, p2i(str), str);
      return id;
    }
  }
  return BAD_ADDRESS_ID;
}

address AOTCodeAddressTable::address_for_C_string(int idx) {
  assert(AOTCodeCache::is_on_for_use(), "should be called only when loading from AOT code cache");
  assert((uint)idx < (uint)_C_strings_count, " %d >= %d", idx, _C_strings_count);
  precond(_cached_C_strings != nullptr);
  return (address)_cached_C_strings[idx];
}

static int search_address(address addr, address* table, uint length) {
  for (int i = 0; i < (int)length; i++) {
    if (table[i] == addr) {
      return i;
    }
  }
  return BAD_ADDRESS_ID;
}

address AOTCodeAddressTable::address_for_id(int idx) {
  assert(_extrs_complete || initializing_extrs, "AOT Code Cache VM runtime addresses table is not complete");
  if (idx >= (_c_str_base + _C_strings_count)) {
    fatal("recorded id: %d > recorded count %d", idx, (_c_str_base + _C_strings_count));
    return nullptr;
  }
  if (idx < 0) {
    fatal("Incorrect id %d for AOT Code Cache addresses table", idx);
    return nullptr;
  }
  uint id = (uint)idx;
  address result = nullptr;
  // no need to compare unsigned id against 0
  if (id < _extrs_length) {
    result = _extrs_addr[id - _extrs_base];
  } else
  if (id >= _stubs_base && id < _c_str_base) {
    result = _stubs_addr[id - _stubs_base];
  } else
  if (id >= _c_str_base && id < (uint)(_c_str_base + _C_strings_count)) {
    result = address_for_C_string(id - _c_str_base);
  }
  if (result == nullptr) {
    fatal("Incorrect id %d for AOT Code Cache addresses table", id);
  }
  log_trace(aot, codecache)("Address " INTPTR_FORMAT " retrieved from AOT Code Cache address table for index '%u'",
                            p2i(result), id);

  return result;
}

int AOTCodeAddressTable::id_for_address(address addr, RelocIterator reloc, CodeBlob* code_blob, bool assert_for_unknown_address) {
  assert(_extrs_complete || initializing_extrs, "AOT Code Cache VM runtime addresses table is not complete");
  // fast path for stubs and external addresses
  if (_hash_table != nullptr) {
    int* result = _hash_table->get(addr);
    if (result != nullptr) {
      int id = *result;
      log_trace(aot, codecache)("Address " INTPTR_FORMAT " retrieved from AOT Code Cache address hash table with index '%d'",
                                p2i(addr), id);
      return id;
    }
  }
  // Seach for C string
  int id = id_for_C_string(addr);
  if (id != BAD_ADDRESS_ID) {
    return id + _c_str_base;
  }
  if (StubRoutines::contains(addr) || CodeCache::find_blob(addr) != nullptr) {
    // Search for a matching stub entry
    id = search_address(addr, _stubs_addr, _stubs_max);
    if (id != BAD_ADDRESS_ID) {
      return id + _stubs_base;
    } else if (assert_for_unknown_address) {
#ifdef ASSERT
      StubCodeDesc* desc = StubCodeDesc::desc_for(addr);
      reloc.print_current_on(tty);
      code_blob->print_on(tty);
      code_blob->print_code_on(tty);
      const char* sub_name = (desc != nullptr) ? desc->name() : "<unknown>";
      assert(false, "Address " INTPTR_FORMAT " for Stub:%s is missing in AOT Code Cache addresses table", p2i(addr), sub_name);
#endif
    }
  } else {
    // Search in runtime functions.
    // Until C1 runtime finish initialization search only addresses
    // recorded before it.
    uint len = _c1_stubs_complete ? _extrs_length : _extrs2_length;
    id = search_address(addr, _extrs_addr, len);
    if (id != BAD_ADDRESS_ID) {
      return _extrs_base + id;
    } else if (assert_for_unknown_address) {
#ifdef ASSERT
      ResourceMark rm;
      const int buflen = 1024;
      char* func_name = NEW_RESOURCE_ARRAY(char, buflen);
      int offset = 0;
      if (os::dll_address_to_function_name(addr, func_name, buflen, &offset)) {
        reloc.print_current_on(tty);
        code_blob->print_on(tty);
        code_blob->print_code_on(tty);
        assert(false, "Address " INTPTR_FORMAT " for runtime target <%s+%d> is missing in AOT Code Cache addresses table", p2i(addr), func_name, offset);
      } else {
        reloc.print_current_on(tty);
        code_blob->print_on(tty);
        code_blob->print_code_on(tty);
        os::find(addr, tty);
        assert(false, "Address " INTPTR_FORMAT " for <unknown> is missing in AOT Code Cache addresses table", p2i(addr));
      }
#endif
    }
  }
  assert(id == BAD_ADDRESS_ID, "id: %d", id);
  log_debug(aot, codecache)("Address " INTPTR_FORMAT " is missing in AOT Code Cache addresses table", p2i(addr));
  return id;
}

#undef _extrs_max
#undef _stubs_max
#undef _extrs_base
#undef _stubs_base
#undef _all_max

AOTRuntimeConstants AOTRuntimeConstants::_aot_runtime_constants;

void AOTRuntimeConstants::initialize_from_runtime() {
  BarrierSet* bs = BarrierSet::barrier_set();
  address card_table_base = nullptr;
  uint grain_shift = 0;
  address cset_base = nullptr;
#if INCLUDE_G1GC
  if (bs->is_a(BarrierSet::G1BarrierSet)) {
    grain_shift = G1HeapRegion::LogOfHRGrainBytes;
  } else
#endif
#if INCLUDE_SHENANDOAHGC
  if (bs->is_a(BarrierSet::ShenandoahBarrierSet)) {
    grain_shift = ShenandoahHeapRegion::region_size_bytes_shift_jint();
    cset_base = ShenandoahHeap::in_cset_fast_test_addr();
  } else
#endif
  if (bs->is_a(BarrierSet::CardTableBarrierSet)) {
    CardTable::CardValue* base = ci_card_table_address_const();
    assert(base != nullptr, "unexpected byte_map_base");
    card_table_base = base;
    CardTableBarrierSet* ctbs = barrier_set_cast<CardTableBarrierSet>(bs);
    grain_shift = ctbs->grain_shift();
  }
  _aot_runtime_constants._card_table_base = card_table_base;
  _aot_runtime_constants._grain_shift = grain_shift;
  _aot_runtime_constants._cset_base = cset_base;
  _aot_runtime_constants._verify_oop_mask = Universe::verify_oop_mask();
  _aot_runtime_constants._verify_oop_bits = Universe::verify_oop_bits();
}

address AOTRuntimeConstants::_field_addresses_list[] = {
  ((address)&_aot_runtime_constants._card_table_base),
  ((address)&_aot_runtime_constants._grain_shift),
  ((address)&_aot_runtime_constants._cset_base),
  ((address)&_aot_runtime_constants._verify_oop_mask),
  ((address)&_aot_runtime_constants._verify_oop_bits),
  nullptr
};

address AOTRuntimeConstants::card_table_base_address() {
  assert(UseSerialGC || UseParallelGC, "Only these GCs have constant card table base");
  return (address)&_aot_runtime_constants._card_table_base;
}

void AOTCodeEntry::print(outputStream* st) const {
  st->print_cr(" AOT Code Cache entry " INTPTR_FORMAT " [kind: %d, id: " UINT32_FORMAT_X_0 ", offset: %d, size: %d, comp_level: %d, comp_id: %d, %s%s%s%s]",
               p2i(this), (int)_kind, _id, _offset, _size, _comp_level, _comp_id,
               (_not_entrant? "not_entrant" : "entrant"),
               (_loaded ? ", loaded" : ""),
               (_has_clinit_barriers ? ", has_clinit_barriers" : ""),
               (_for_preload ? ", for_preload" : ""));
}

// This is called after initialize() but before init2()
// and _cache is not set yet - use `opened_cache`.
void AOTCodeCache::print_on(outputStream* st) {
  if (opened_cache != nullptr && opened_cache->for_use()) {
    st->print_cr("\nAOT Code Cache Preload entries");

    uint preload_count = opened_cache->_load_header->preload_entries_count();
    AOTCodeEntry* preload_entries = (AOTCodeEntry*)opened_cache->addr(opened_cache->_load_header->preload_entries_offset());
    for (uint i = 0; i < preload_count; i++) {
      AOTCodeEntry* entry = &preload_entries[i];

      uint entry_position = entry->offset();
      uint name_offset = entry->name_offset() + entry_position;
      const char* saved_name = opened_cache->addr(name_offset);

      st->print_cr("%4u: %10s Id:%u %u AP%u size=%u '%s' %s%s%s",
                   i, aot_code_entry_kind_name[entry->kind()], entry->id(),
                   entry->comp_id(), entry->comp_level(),
                   entry->size(),  saved_name,
                   entry->has_clinit_barriers() ? " has_clinit_barriers" : "",
                   entry->is_loaded()           ? " loaded"              : "",
                   entry->not_entrant()         ? " not_entrant"         : "");
    }

    st->print_cr("\nAOT Code Cache entries");

    uint count = opened_cache->_load_header->entries_count();
    uint* search_entries = (uint*)opened_cache->addr(opened_cache->_load_header->search_table_offset()); // [id, index]
    AOTCodeEntry* load_entries = (AOTCodeEntry*)opened_cache->addr(opened_cache->_load_header->entries_offset());

    for (uint i = 0; i < count; i++) {
      int index = search_entries[2*i + 1];
      AOTCodeEntry* entry = &(load_entries[index]);

      uint entry_position = entry->offset();
      uint name_offset = entry->name_offset() + entry_position;
      const char* saved_name = opened_cache->addr(name_offset);

      if (entry->is_nmethod()) {
        st->print_cr("%4u: %10s idx:%4u Id:%u %u A%u size=%u '%s' %s%s",
                     i, aot_code_entry_kind_name[entry->kind()], index, entry->id(),
                     entry->comp_id(), entry->comp_level(),
                     entry->size(),  saved_name,
                     entry->is_loaded()           ? " loaded"              : "",
                     entry->not_entrant()         ? " not_entrant"         : "");
      } else {
        st->print_cr("%4u: %10s idx:%4u Id:%u size=%u '%s'",
                     i, aot_code_entry_kind_name[entry->kind()], index, entry->id(),
                     entry->size(),  saved_name);
      }
    }
  }
}

// methods for managing entries in multi-stub blobs

AOTStubData::AOTStubData(BlobId blob_id) :
  _blob_id(blob_id),
  _cached_blob(nullptr),
  _stub_cnt(0),
  _ranges(nullptr),
  _flags(0) {
  assert(StubInfo::is_stubgen(blob_id),
         "AOTStubData expects a multi-stub blob not %s",
         StubInfo::name(blob_id));

  // we cannot save or restore preuniversestubs because the cache
  // cannot be accessed before initialising the universe
  if (blob_id == BlobId::stubgen_preuniverse_id) {
    // invalidate any attempt to use this
    _flags = INVALID;
    return;
  }
  if (AOTCodeCache::is_on()) {
    _flags = OPEN;
    // allow update of stub entry addresses
    if (AOTCodeCache::is_using_stub()) {
      // allow stub loading
      _flags |= USING;
    }
    if (AOTCodeCache::is_dumping_stub()) {
      // allow stub saving
      _flags |= DUMPING;
    }
    // we need to track all the blob's entries
    _stub_cnt = StubInfo::stub_count(_blob_id);
    _ranges = NEW_C_HEAP_ARRAY(StubAddrRange, _stub_cnt, mtCode);
    for (int i = 0; i < _stub_cnt; i++) {
      _ranges[i].default_init();
    }
  }
}

bool AOTStubData::load_code_blob() {
  assert(is_using(), "should not call");
  assert(!is_invalid() && _cached_blob == nullptr, "repeated init");
  _cached_blob = AOTCodeCache::load_multi_stub_blob(_blob_id, this);
  if (_cached_blob == nullptr) {
    set_invalid();
    return false;
  } else {
    return true;
  }
}

bool AOTStubData::store_code_blob(CodeBlob& new_blob, CodeBuffer *code_buffer) {
  assert(is_dumping(), "should not call");
  assert(_cached_blob == nullptr, "should not be loading and storing!");
  if (!AOTCodeCache::store_multi_stub_blob(new_blob, _blob_id, this, code_buffer)) {
    set_invalid();
    return false;
  } else {
    return true;
  }
}

address AOTStubData::load_archive_data(StubId stub_id, address& end, GrowableArray<address>* entries, GrowableArray<address>* extras) {
  assert(StubInfo::blob(stub_id) == _blob_id, "sanity check");
  if (is_invalid()) {
    return nullptr;
  }
  int idx = StubInfo::stubgen_offset_in_blob(_blob_id, stub_id);
  assert(idx >= 0 && idx < _stub_cnt, "invalid index %d for stub count %d", idx, _stub_cnt);
  // ensure we have a valid associated range
  StubAddrRange &range = _ranges[idx];
  int base = range.start_index();
  if (base < 0) {
    return nullptr;
  }
  int count = range.count();
  assert(base >= 0, "sanity");
  assert(count >= 2, "sanity");
  // first two saved addresses are start and end
  address start = _address_array.at(base);
  end = _address_array.at(base + 1);
  assert(start != nullptr, "failed to load start address of stub %s", StubInfo::name(stub_id));
  assert(end != nullptr, "failed to load end address of stub %s", StubInfo::name(stub_id));
  assert(start < end, "start address %p should be less than end %p address for stub %s", start, end, StubInfo::name(stub_id));

  int entry_count = StubInfo::entry_count(stub_id);
  // the address count must at least include the stub start, end
  // and secondary addresses
  assert(count >= entry_count + 1, "stub %s requires %d saved addresses but only has %d", StubInfo::name(stub_id), entry_count + 1, count);

  // caller must retrieve secondary entries if and only if they exist
  assert((entry_count == 1) == (entries == nullptr), "trying to retrieve wrong number of entries for stub %s", StubInfo::name(stub_id));
  int index = 2;
  if (entries != nullptr) {
    assert(entries->length() == 0, "non-empty array when retrieving entries for stub %s!", StubInfo::name(stub_id));
    while (index < entry_count + 1) {
      address entry = _address_array.at(base + index++);
      assert(entry == nullptr || (start < entry && entry < end), "entry address %p not in range (%p, %p) for stub %s", entry, start, end, StubInfo::name(stub_id));
      entries->append(entry);
    }
  }
  // caller must retrieve extras if and only if they exist
  assert((index < count) == (extras != nullptr), "trying to retrieve wrong number of extras for stub %s", StubInfo::name(stub_id));
  if (extras != nullptr) {
    assert(extras->length() == 0, "non-empty array when retrieving extras for stub %s!", StubInfo::name(stub_id));
    while (index < count) {
      address extra = _address_array.at(base + index++);
      assert(extra == nullptr || (start <= extra && extra <= end), "extra address %p not in range (%p, %p) for stub %s", extra, start, end, StubInfo::name(stub_id));
      extras->append(extra);
    }
  }

  return start;
}

void AOTStubData::store_archive_data(StubId stub_id, address start, address end, GrowableArray<address>* entries, GrowableArray<address>* extras) {
  assert(StubInfo::blob(stub_id) == _blob_id, "sanity check");
  assert(start != nullptr, "start address cannot be null");
  assert(end != nullptr, "end address cannot be null");
  assert(start < end, "start address %p should be less than end %p address for stub %s", start, end, StubInfo::name(stub_id));
  int idx = StubInfo::stubgen_offset_in_blob(_blob_id, stub_id);
  StubAddrRange& range = _ranges[idx];
  assert(range.start_index() == -1, "sanity");
  int base = _address_array.length();
  assert(base >= 0, "sanity");
  // first two saved addresses are start and end
  _address_array.append(start);
  _address_array.append(end);
  // caller must save secondary entries if and only if they exist
  assert((StubInfo::entry_count(stub_id) == 1) == (entries == nullptr), "trying to save wrong number of entries for stub %s", StubInfo::name(stub_id));
  if (entries != nullptr) {
    assert(entries->length() == StubInfo::entry_count(stub_id) - 1, "incorrect entry count %d when saving entries for stub %s!", entries->length(), StubInfo::name(stub_id));
    for (int i = 0; i < entries->length(); i++) {
      address entry = entries->at(i);
      assert(entry == nullptr || (start < entry && entry < end), "entry address %p not in range (%p, %p) for stub %s", entry, start, end, StubInfo::name(stub_id));
      _address_array.append(entry);
    }
  }
  // caller may wish to save extra addresses
  if (extras != nullptr) {
    for (int i = 0; i < extras->length(); i++) {
      address extra = extras->at(i);
      // handler range end may be end -- it gets restored as nullptr
      assert(extra == nullptr || (start <= extra && extra <= end), "extra address %p not in range (%p, %p) for stub %s", extra, start, end, StubInfo::name(stub_id));
      _address_array.append(extra);
    }
  }
  range.init_entry(base, _address_array.length() - base);
}

void AOTStubData::stub_epilog(StubId stub_id) {
  DEBUG_ONLY(check_stored(stub_id));
}

#ifdef ASSERT
void AOTStubData::check_stored(StubId stub_id) {
  // Only need to check if we are dumping
  //
  // This excludes cases where the cache got closed because of error
  // plus the pre-universe stubs we can never store because they are
  // generated prior to cache opening.
  if (is_dumping()) {
    int idx = StubInfo::stubgen_offset_in_blob(_blob_id, stub_id);
    assert(idx >= 0 && idx < _stub_cnt, "invalid index %d for stub count %d", idx, _stub_cnt);
    StubAddrRange& range = _ranges[idx];
    assert(range.start_index() != -1, "missing store_archive_data for generated stub %s", StubInfo::name(stub_id));
  }
}
#endif

//This is a helper function that executes a function over each embedded stub available
// Embedded StubGenBlobs are assumed to have the following structure
// [ count | StubId | offset | size | N | offset_1 | offset_2 | ... | offset_N ]
void AOTCodeCache::iterate_embedded_stubs(const AOTCodeEntry* entry, const embedded_stub_func func) {
  assert(entry->kind() == AOTCodeEntry::Kind::StubGenBlob, "invalid call");
  // jump to the embedded stubs section
  uint pos = entry->offset() + entry->embedded_stub_offset();
  // skip stub count
  pos += sizeof(uint);

  // Now we can get the information we want to log (embedded stubs)
  // get the first embedded stub id
  StubId stub_id = *(StubId*)(_store_buffer + pos);
  pos += sizeof(StubId);

  // loop until we run out of stubs (no stubid)
  while (stub_id != StubId::NO_STUBID) {
    assert(stub_id > StubId::NO_STUBID && stub_id < StubId::NUM_STUBIDS, "Embedded Stub ID is not valid.");
    assert(StubInfo::blob(stub_id) == (BlobId) entry->id(), "We found an embedded stub that doesn't belong here.");
    uint offset = *(uint*)(_store_buffer + pos);
    pos += sizeof(uint);
    uint size = *(uint*)(_store_buffer + pos);
    pos += sizeof(uint);

    //Call the function on the embedded stub
    (*func)(p2i(_store_buffer + entry->offset() + entry->code_offset() + offset),
      size, (uint) stub_id, StubInfo::name(stub_id), (uint) entry->id());

    //Get the number of secondary/extra entry offsets
    int n = *(int*) (_store_buffer + pos);
    pos += sizeof(int);
    //to skip them and prepare for the following stub (if exists)
    pos += n * sizeof(uint);
    // the entry+extras count for the stub read from the file should exceed the declared entry count
    assert(n >= StubInfo::entry_count(stub_id) - 1, "We are missing entries on this stub.");

    // position ourselves in the potential following stub
    stub_id = *(StubId*)(_store_buffer + pos);
    pos += sizeof(StubId);
  }
}

//============ Statistic ============

void AOTCodeCache::print_timers_on(outputStream* st) {
  if (is_using_code()) {
    st->print_cr ("    AOT Code Preload Time:  %7.3f s", _t_totalPreload.seconds());
    st->print_cr ("    AOT Code Load Time:     %7.3f s", _t_totalLoad.seconds());
    st->print_cr ("      nmethod register:     %7.3f s", _t_totalRegister.seconds());
    st->print_cr ("      find AOT code entry:  %7.3f s", _t_totalFind.seconds());
  }
  if (is_dumping_code()) {
    st->print_cr ("    AOT Code Store Time:  %7.3f s", _t_totalStore.seconds());
  }
}

void AOTCodeCache::log_stats_on_exit(AOTCodeEntryStats& stats) {
  LogStream log_aot(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot)>::tagset());
  LogStream log_exit(LogLevel::Info, LogTagSetMapping<LOG_TAGS(aot, codecache, exit)>::tagset());
  LogStream& log = log_aot.is_enabled() ? log_aot : log_exit;
  if (log.is_enabled()) {
    for (uint kind = AOTCodeEntry::Adapter; kind < AOTCodeEntry::Kind_count; kind++) {
      log.print_cr("  %s: total=%u", aot_code_entry_kind_name[kind], stats.entry_count(kind));
      if (kind == AOTCodeEntry::Nmethod) {
        for (uint lvl = CompLevel_simple; lvl < AOTCompLevel_count; lvl++) {
          log.print("    Tier %d: total=%u", lvl, stats.nmethod_count(lvl));
          if (lvl == AOTCompLevel_count-1) { // AOT Preload
            log.print(", has_clinit_barriers=%u", stats.clinit_barriers_count());
          }
          log.cr();
        }
      }
    }
  }
}

struct AOTCodeStats {
private:
  struct {
    uint _loaded_cnt;
    uint _invalidated_cnt;
    uint _load_failed_cnt;
  } _entry_kinds[AOTCodeEntry::Kind_count],
    _nmethods[AOTCompLevel_count];

  static void check_kind(uint kind) {
    AOTCodeEntryStats::check_kind(kind);
  }
  static void check_complevel(uint lvl) {
    AOTCodeEntryStats::check_complevel(lvl);
  }
  void inc_entry_loaded_cnt(uint kind)      { check_kind(kind); _entry_kinds[kind]._loaded_cnt += 1; }
  void inc_entry_invalidated_cnt(uint kind) { check_kind(kind); _entry_kinds[kind]._invalidated_cnt += 1; }
  void inc_entry_load_failed_cnt(uint kind) { check_kind(kind); _entry_kinds[kind]._load_failed_cnt += 1; }

  void inc_nmethod_loaded_cnt(uint lvl)      { check_complevel(lvl); _nmethods[lvl]._loaded_cnt += 1; }
  void inc_nmethod_invalidated_cnt(uint lvl) { check_complevel(lvl); _nmethods[lvl]._invalidated_cnt += 1; }
  void inc_nmethod_load_failed_cnt(uint lvl) { check_complevel(lvl); _nmethods[lvl]._load_failed_cnt += 1; }

  void inc_loaded_cnt(AOTCodeEntry* entry) {
    inc_entry_loaded_cnt(entry->kind());
    if (entry->is_nmethod()) {
      entry->for_preload() ? inc_nmethod_loaded_cnt(CompLevel_preload_optimization)
                           : inc_nmethod_loaded_cnt(entry->comp_level());
    }
  }

  void inc_invalidated_cnt(AOTCodeEntry* entry) {
    inc_entry_invalidated_cnt(entry->kind());
    if (entry->is_nmethod()) {
      entry->for_preload() ? inc_nmethod_invalidated_cnt(CompLevel_preload_optimization)
                           : inc_nmethod_invalidated_cnt(entry->comp_level());
    }
  }

  void inc_load_failed_cnt(AOTCodeEntry* entry) {
    inc_entry_load_failed_cnt(entry->kind());
    if (entry->is_nmethod()) {
      entry->for_preload() ? inc_nmethod_load_failed_cnt(CompLevel_preload_optimization)
                           : inc_nmethod_load_failed_cnt(entry->comp_level());
    }
  }
public:
  AOTCodeStats() {
    memset(this, 0, sizeof(AOTCodeStats));
  }
  void collect_entry_runtime_stats(AOTCodeEntry* entry) {
    if (entry->is_loaded()) {
      inc_loaded_cnt(entry);
    }
    if (entry->not_entrant()) {
      inc_invalidated_cnt(entry);
    }
    if (entry->load_fail()) {
      inc_load_failed_cnt(entry);
    }
  }

  uint entry_loaded_count(uint kind)      const { check_kind(kind); return _entry_kinds[kind]._loaded_cnt; }
  uint entry_invalidated_count(uint kind) const { check_kind(kind); return _entry_kinds[kind]._invalidated_cnt; }
  uint entry_load_failed_count(uint kind) const { check_kind(kind); return _entry_kinds[kind]._load_failed_cnt; }

  uint nmethod_loaded_count(uint lvl)      const { check_complevel(lvl); return _nmethods[lvl]._loaded_cnt; }
  uint nmethod_invalidated_count(uint lvl) const { check_complevel(lvl); return _nmethods[lvl]._invalidated_cnt; }
  uint nmethod_load_failed_count(uint lvl) const { check_complevel(lvl); return _nmethods[lvl]._load_failed_cnt; }
};

static void print_helper(outputStream* st, const char* name, int count) {
  if (count > 0) {
    st->print(" %s=%d", name, count);
  }
}

void AOTCodeCache::print_statistics_on(outputStream* st) {
  AOTCodeCache* cache = open_for_use();
  if (cache != nullptr) {
    AOTCodeEntryStats estats;
    AOTCodeStats      cstats;

    uint preload_count = cache->_load_header->preload_entries_count();
    uint count = cache->_load_header->entries_count();
    if ((preload_count + count) == 0) {
      return;
    }
    AOTCodeEntry* preload_entries = (AOTCodeEntry*)cache->addr(cache->_load_header->preload_entries_offset());
    for (uint i = 0; i < preload_count; i++) {
      AOTCodeEntry* entry = &preload_entries[i];
      estats.collect_entry_stats(entry);
      cstats.collect_entry_runtime_stats(entry);

    }

    AOTCodeEntry* load_entries = (AOTCodeEntry*)cache->addr(cache->_load_header->entries_offset());
    for (uint i = 0; i < count; i++) {
      AOTCodeEntry* entry = &load_entries[i];
      estats.collect_entry_stats(entry);
      cstats.collect_entry_runtime_stats(entry);
    }

    st->print_cr("AOT Code Cache: ");

    for (uint kind = AOTCodeEntry::Adapter; kind < AOTCodeEntry::Kind_count; kind++) {
      if (estats.entry_count(kind) > 0) {
        st->print("  %s:", aot_code_entry_kind_name[kind]);
        print_helper(st, "total", estats.entry_count(kind));
        print_helper(st, "loaded", cstats.entry_loaded_count(kind));
        print_helper(st, "invalidated", cstats.entry_invalidated_count(kind));
        print_helper(st, "failed", cstats.entry_load_failed_count(kind));
        st->cr();
      }
      if (kind == AOTCodeEntry::Nmethod) {
        for (uint lvl = CompLevel_simple; lvl < AOTCompLevel_count; lvl++) {
          if (estats.nmethod_count(lvl) > 0) {
            st->print("    AOT Code T%d", lvl);
            print_helper(st, "total", estats.nmethod_count(lvl));
            print_helper(st, "loaded", cstats.nmethod_loaded_count(lvl));
            print_helper(st, "invalidated", cstats.nmethod_invalidated_count(lvl));
            print_helper(st, "failed", cstats.nmethod_load_failed_count(lvl));
            if (lvl == AOTCompLevel_count-1) {
              print_helper(st, "has_clinit_barriers", estats.clinit_barriers_count());
            }
            st->cr();
          }
        }
      }
    }
  }
}
