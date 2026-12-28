/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_OOPS_TRAININGDATA_HPP
#define SHARE_OOPS_TRAININGDATA_HPP

#include "cds/cdsConfig.hpp"
#include "classfile/compactHashtable.hpp"
#include "compiler/compiler_globals.hpp"
#include "compiler/compilerDefinitions.hpp"
#include "memory/allocation.hpp"
#include "memory/metaspaceClosure.hpp"
#include "oops/array.inline.hpp"
#include "oops/instanceKlass.hpp"
#include "oops/method.hpp"
#include "oops/objArrayKlass.hpp"
#include "runtime/handles.hpp"
#include "runtime/mutexLocker.hpp"
#include "utilities/resizableHashTable.hpp"

class ciEnv;
class ciBaseObject;
class CompileTask;
class CompileTrainingData;
class KlassTrainingData;
class MethodTrainingData;

// Base class for all the training data varieties
class TrainingData : public Metadata {
  friend KlassTrainingData;
  friend MethodTrainingData;
  friend CompileTrainingData;
public:
  // Key is used to insert any TrainingData (TD) object into a hash tables. The key is currently a
  // pointer to a metaspace object the TD is associated with. For example,
  // for KlassTrainingData it's an InstanceKlass, for MethodTrainingData it's a Method.
  // The utility of the these hash tables is to be able to find a TD object for a given metaspace
  // metaspace object.
  class Key {
    mutable Metadata* _meta;
    // These guys can get to my constructors:
    friend TrainingData;
    friend KlassTrainingData;
    friend MethodTrainingData;
    friend CompileTrainingData;

    // The empty key
    Key() : _meta(nullptr) { }
    bool is_empty() const { return _meta == nullptr; }
  public:
    Key(Metadata* meta) : _meta(meta) { }

    static bool can_compute_cds_hash(const Key* const& k);
    static uint cds_hash(const Key* const& k);
    static unsigned hash(const Key* const& k) {
      return primitive_hash(k->meta());
    }
    static bool equals(const Key* const& k1, const Key* const& k2) {
      return k1->meta() == k2->meta();
    }
    static inline bool equals(TrainingData* value, const TrainingData::Key* key, int unused) {
      return equals(value->key(), key);
    }
    int cmp(const Key* that) const {
      auto m1 = this->meta();
      auto m2 = that->meta();
      if (m1 < m2) return -1;
      if (m1 > m2) return +1;
      return 0;
    }
    Metadata* meta() const { return _meta; }
    void metaspace_pointers_do(MetaspaceClosure *iter);
    void make_empty() const { _meta = nullptr; }
  };

  // TrainingDataLocker is used to guard read/write operations on non-MT-safe data structures.
  // It supports recursive locking and a read-only mode (in which case no locks are taken).
  // It is also a part of the TD collection termination protocol (see the "snapshot" field).
  class TrainingDataLocker {
#if INCLUDE_CDS
    static volatile bool _snapshot; // If true we're not allocating new training data
#endif
    static int _lock_mode;
    const bool _recursive;
    static void lock() {
#if INCLUDE_CDS
      assert(_lock_mode != 0, "Forgot to call TrainingDataLocker::initialize()");
      if (_lock_mode > 0) {
        TrainingData_lock->lock_without_safepoint_check();
      }
#endif
    }
    static void unlock() {
#if INCLUDE_CDS
      if (_lock_mode > 0) {
        TrainingData_lock->unlock();
      }
#endif
    }
    static bool safely_locked() {
#if INCLUDE_CDS
      assert(_lock_mode != 0, "Forgot to call TrainingDataLocker::initialize()");
      if (_lock_mode > 0) {
        return is_self_locked();
      } else {
        return true;
      }
#else
      return true;
#endif
    }
    static bool is_self_locked() {
      return CDS_ONLY(TrainingData_lock->owned_by_self()) NOT_CDS(false);
    }

  public:
    static void snapshot() {
#if INCLUDE_CDS
      assert_locked();
      _snapshot = true;
#endif
    }
    static bool can_add() {
#if INCLUDE_CDS
      assert_locked();
      return !_snapshot;
#else
      return false;
#endif
    }
    static void initialize() {
#if INCLUDE_CDS
      _lock_mode = need_data() ? +1 : -1;   // if -1, we go lock-free
#endif
    }
    static void assert_locked_or_snapshotted() {
#if INCLUDE_CDS
      assert(safely_locked() || _snapshot, "use under TrainingDataLocker or after snapshot");
#endif
    }
    static void assert_locked() {
      assert(safely_locked(), "use under TrainingDataLocker");
    }
    static void assert_can_add() {
      assert(can_add(), "Cannot add TrainingData objects");
    }
    TrainingDataLocker() : _recursive(is_self_locked()) {
      if (!_recursive) {
        lock();
      }
    }
    ~TrainingDataLocker() {
      if (!_recursive) {
        unlock();
      }
    }
  };

  // A set of TD objects that we collect during the training run.
  class TrainingDataSet {
    friend TrainingData;
    ResizeableHashTable<const Key*, TrainingData*,
                                AnyObj::C_HEAP, MemTag::mtCompiler,
                                &TrainingData::Key::hash,
                                &TrainingData::Key::equals>
      _table;

  public:
    template<typename... Arg>
    TrainingDataSet(Arg... arg)
      : _table(arg...) {
    }
    TrainingData* find(const Key* key) const {
      TrainingDataLocker::assert_locked();
      if (TrainingDataLocker::can_add()) {
        auto res = _table.get(key);
        return res == nullptr ? nullptr : *res;
      }
      return nullptr;
    }
    bool remove(const Key* key) {
      return _table.remove(key);
    }
    TrainingData* install(TrainingData* td) {
      TrainingDataLocker::assert_locked();
      TrainingDataLocker::assert_can_add();
      auto key = td->key();
      if (key->is_empty()) {
        return td;  // unkeyed TD not installed
      }
      bool created = false;
      auto prior = _table.put_if_absent(key, td, &created);
      if (prior == nullptr || *prior == td) {
        return td;
      }
      assert(false, "no pre-existing elements allowed");
      return *prior;
    }
    template<typename Function>
    void iterate(Function fn) const { // lambda enabled API
      return _table.iterate_all([&](const TrainingData::Key* k, TrainingData* td) { fn(td); });
    }
    int size() const { return _table.number_of_entries(); }

    void verify() const {
      TrainingDataLocker::assert_locked();
      iterate([&](TrainingData* td) { td->verify(); });
    }
  };

  // A widget to ensure that we visit TD object only once (TD objects can have pointer to
  // other TD object that are sometimes circular).
  class Visitor {
    ResizeableHashTable<TrainingData*, bool> _visited;
    GrowableArray<TrainingData*> _pending_visit_list;
  public:
    Visitor(unsigned size) : _visited(size, 0x3fffffff),  _pending_visit_list() { }
    ~Visitor() {
      assert(_pending_visit_list.length() == 0, "need to call one of the xxx_finish() functions");
    }
    bool is_visited(TrainingData* td) {
      return _visited.contains(td);
    }
    void visit(TrainingData* td) {
      bool created;
      _visited.put_if_absent(td, &created);
      assert(created, "must be");
    }
    void visit_later(TrainingData* td) {
      _pending_visit_list.append(td);
    }
    template <typename FUNC> void finish(FUNC f);
    template <typename FUNC>
    void iterate_visited(FUNC f) const {
      _visited.iterate_all([&](TrainingData* td, bool unused) { f(td); });
    }
  };

  typedef OffsetCompactHashtable<const TrainingData::Key*, TrainingData*, TrainingData::Key::equals> TrainingDataDictionary;
private:
  Key _key;

  // just forward all constructor arguments to the embedded key
  template<typename... Arg>
  TrainingData(Arg... arg)
    : _key(arg...) { }

  // Container for recording TD during training run
  static TrainingDataSet _training_data_set;
  // Containter for replaying the training data (read-only, populated from the AOT image)
  static TrainingDataDictionary _archived_training_data_dictionary;
  // Container used for writing the AOT image
  static TrainingDataDictionary _archived_training_data_dictionary_for_dumping;
  class DumpTimeTrainingDataInfo {
    TrainingData* _training_data;
  public:
    DumpTimeTrainingDataInfo() : DumpTimeTrainingDataInfo(nullptr) {}
    DumpTimeTrainingDataInfo(TrainingData* training_data) : _training_data(training_data) {}
    void metaspace_pointers_do(MetaspaceClosure* it) {
      it->push(&_training_data);
    }
    TrainingData* training_data() {
      return _training_data;
    }
  };
  typedef GrowableArrayCHeap<DumpTimeTrainingDataInfo, mtClassShared> DumptimeTrainingDataDictionary;
  // A temporary container that is used to accumulate and filter TD during dumping
  static DumptimeTrainingDataDictionary* _dumptime_training_data_dictionary;

  static TrainingDataSet* training_data_set() { return &_training_data_set; }
  static TrainingDataDictionary* archived_training_data_dictionary() { return &_archived_training_data_dictionary; }

 public:
  // Returns the key under which this TD is installed, or else
  // Key::EMPTY if it is not installed.
  const Key* key() const { return &_key; }

  static bool have_data() { return AOTReplayTraining;  } // Going to read
  static bool need_data() { return AOTRecordTraining;  } // Going to write
  static bool assembling_data() { return have_data() && CDSConfig::is_dumping_aot_cache() && CDSConfig::is_dumping_aot_linked_classes(); }

  static bool is_klass_loaded(Klass* k) {
    if (have_data()) {
      // If we're running in AOT mode some classes may not be loaded yet
      if (k->is_objArray_klass()) {
        k = ObjArrayKlass::cast(k)->bottom_klass();
      }
      if (k->is_instance_klass()) {
        return InstanceKlass::cast(k)->is_loaded();
      }
    }
    return true;
  }

  template<typename Function>
  static void iterate(Function fn) { // lambda enabled API
    TrainingDataLocker l;
    if (have_data() && !need_data()) {
      archived_training_data_dictionary()->iterate_all(fn);
    }
    if (need_data()) {
      training_data_set()->iterate(fn);
    }
  }

  virtual MethodTrainingData*   as_MethodTrainingData()  const { return nullptr; }
  virtual KlassTrainingData*    as_KlassTrainingData()   const { return nullptr; }
  virtual CompileTrainingData*  as_CompileTrainingData() const { return nullptr; }
  bool is_MethodTrainingData()  const { return as_MethodTrainingData()  != nullptr; }
  bool is_KlassTrainingData()   const { return as_KlassTrainingData()   != nullptr; }
  bool is_CompileTrainingData() const { return as_CompileTrainingData() != nullptr; }

  virtual void prepare(Visitor& visitor) = 0;
  virtual void merge(Visitor& visitor) = 0;
  virtual void cleanup(Visitor& visitor) = 0;
  virtual void remove_invalid_references() = 0;
  virtual bool is_valid() const = 0;

  static void initialize() NOT_CDS_RETURN;

  static void verify() NOT_CDS_RETURN;

  // Widget for recording dependencies, as an N-to-M graph relation,
  // possibly cyclic.
  template<typename E>
  class DepList : public StackObj {
    static const int INITIAL_CAPACITY = 10;

    GrowableArrayCHeap<E, mtCompiler>* _deps_dyn;
    Array<E>*                          _deps;

    void copy_on_write_if_necessary() {
      TrainingDataLocker::assert_locked_or_snapshotted();
      if (_deps != nullptr && _deps_dyn == nullptr) {
        _deps_dyn = new GrowableArrayCHeap<E, mtCompiler>(length() + INITIAL_CAPACITY);
        for (int i = 0; i < _deps->length(); i++) {
          _deps_dyn->append(_deps->at(i));
        }
        _deps = nullptr;
      }
    }
  public:
    DepList() {
      _deps_dyn = nullptr;
      _deps = nullptr;
    }

    int length() const {
      TrainingDataLocker::assert_locked_or_snapshotted();
      return (_deps_dyn != nullptr ? _deps_dyn->length()
              : _deps   != nullptr ? _deps->length()
              : 0);
    }
    E at(int i) const {
      TrainingDataLocker::assert_locked_or_snapshotted();
      assert(i >= 0 && i < length(), "oob");
      if (_deps_dyn != nullptr) {
        return _deps_dyn->at(i);
      } else if (_deps != nullptr) {
        return _deps->at(i);
      } else ShouldNotReachHere();
    }
    void at_put(int i, E dep) {
      TrainingDataLocker::assert_locked_or_snapshotted();
      assert(i >= 0 && i < length(), "oob");
      copy_on_write_if_necessary();
      _deps_dyn->at_put(i, dep);
    }
    bool append_if_missing(E dep) {
      TrainingDataLocker::assert_can_add();
      copy_on_write_if_necessary();
      if (_deps_dyn == nullptr) {
        _deps_dyn = new GrowableArrayCHeap<E, mtCompiler>(INITIAL_CAPACITY);
        _deps_dyn->append(dep);
        return true;
      } else {
        return _deps_dyn->append_if_missing(dep);
      }
    }
    bool remove_if_existing(E dep) {
      TrainingDataLocker::assert_can_add();
      copy_on_write_if_necessary();
      if (_deps_dyn != nullptr) {
        return _deps_dyn->remove_if_existing(dep);
      }
      return false;
    }
    void clear() {
      TrainingDataLocker::assert_locked_or_snapshotted();
      if (_deps_dyn != nullptr)  {
        _deps_dyn->clear();
      }
      _deps = nullptr;
    }
    void append(E dep) {
      TrainingDataLocker::assert_can_add();
      copy_on_write_if_necessary();
      if (_deps_dyn == nullptr) {
        _deps_dyn = new GrowableArrayCHeap<E, mtCompiler>(INITIAL_CAPACITY);
      }
      _deps_dyn->append(dep);
    }
    bool contains(E dep) {
      TrainingDataLocker::assert_locked();
      for (int i = 0; i < length(); i++) {
        if (dep == at(i)) {
          return true; // found
        }
      }
      return false; // not found
    }
    void replace_or_append(E old_dep, E new_dep) {
      TrainingDataLocker::assert_can_add();
      copy_on_write_if_necessary();
      int i = 0;
      for (; i < length(); i++) {
        if (at(i) == old_dep) {
          at_put(i, new_dep);
          break;
        }
      }
      if (i == length()) {
        append(new_dep);
      }
    }
    void trunc_to(int length) {
      TrainingDataLocker::assert_locked_or_snapshotted();
      assert(length >= 0 && length <= this->length(), "oob");
      if (length != this->length()) {
        copy_on_write_if_necessary();
        _deps_dyn->trunc_to(length);
      }
    }

#if INCLUDE_CDS
    void remove_unshareable_info() {
      _deps_dyn = nullptr;
    }
#endif
    void prepare();
    void metaspace_pointers_do(MetaspaceClosure *iter);
  };

  virtual void metaspace_pointers_do(MetaspaceClosure *iter);

  static void init_dumptime_table();

#if INCLUDE_CDS
  virtual void remove_unshareable_info() {}
  static void dumptime_iterate_roots(MetaspaceClosure* it);
  static void runtime_iterate_roots(MetaspaceClosure* it);
  static void dump_training_data();
  static void cleanup_training_data();
  static void serialize(SerializeClosure* soc);
  static void print_archived_training_data_on(outputStream* st);
  static TrainingData* lookup_archived_training_data(const Key* k);
#endif

  template<typename TrainingDataType, typename... ArgTypes>
  static TrainingDataType* allocate(ArgTypes... args) {
    assert(need_data() || have_data(), "");
    if (TrainingDataLocker::can_add()) {
      return new (mtClassShared) TrainingDataType(args...);
    }
    return nullptr;
  }

  static void cleanup_after_redefinition() NOT_CDS_RETURN;
};

// Training data that is associated with an InstanceKlass
class KlassTrainingData : public TrainingData {
  friend TrainingData;
  friend CompileTrainingData;

  // Used by CDS. These classes need to access the private default constructor.
  template <class T> friend class CppVtableTesterA;
  template <class T> friend class CppVtableTesterB;
  template <class T> friend class CppVtableCloner;

  // cross-link to live klass, or null if not loaded or encountered yet
  InstanceKlass* _holder;

  DepList<CompileTrainingData*> _comp_deps; // compiles that depend on me

  KlassTrainingData();
  KlassTrainingData(InstanceKlass* klass);

  int comp_dep_count() const {
    TrainingDataLocker::assert_locked();
    return _comp_deps.length();
  }
  CompileTrainingData* comp_dep(int i) const {
    TrainingDataLocker::assert_locked();
    return _comp_deps.at(i);
  }
  void add_comp_dep(CompileTrainingData* ctd) {
    TrainingDataLocker::assert_locked();
     _comp_deps.append_if_missing(ctd);
  }
  void remove_comp_dep(CompileTrainingData* ctd) {
    TrainingDataLocker::assert_locked();
     _comp_deps.remove_if_existing(ctd);
  }
 public:
  Symbol* name() const {
    precond(has_holder());
    return holder()->name();
  }
  bool has_holder()       const { return _holder != nullptr; }
  InstanceKlass* holder() const { return _holder; }

  static KlassTrainingData* make(InstanceKlass* holder,
                                 bool null_if_not_found = false) NOT_CDS_RETURN_(nullptr);
  static KlassTrainingData* find(InstanceKlass* holder) {
    return make(holder, true);
  }
  virtual KlassTrainingData* as_KlassTrainingData() const { return const_cast<KlassTrainingData*>(this); };

  void notice_fully_initialized() NOT_CDS_RETURN;

  void print_on(outputStream* st, bool name_only) const;
  virtual void print_on(outputStream* st) const { print_on(st, false); }
  virtual void print_value_on(outputStream* st) const { print_on(st, true); }

  virtual void prepare(Visitor& visitor);
  virtual void merge(Visitor& visitor);
  virtual void cleanup(Visitor& visitor) NOT_CDS_RETURN;
  virtual void remove_invalid_references() NOT_CDS_RETURN;
  virtual bool is_valid() const;

  MetaspaceObj::Type type() const {
    return KlassTrainingDataType;
  }

#if INCLUDE_CDS
  virtual void remove_unshareable_info();
#endif

  void metaspace_pointers_do(MetaspaceClosure *iter);

  int size() const {
    return (int)align_metadata_size(align_up(sizeof(KlassTrainingData), BytesPerWord)/BytesPerWord);
  }

  const char* internal_name() const {
    return "{ klass training data }";
  };

  void verify();

  static KlassTrainingData* allocate(InstanceKlass* holder) {
    return TrainingData::allocate<KlassTrainingData>(holder);
  }

  template<typename Function>
  void iterate_comp_deps(Function fn) const { // lambda enabled API
    TrainingDataLocker l;
    for (int i = 0; i < _comp_deps.length(); i++) {
      fn(_comp_deps.at(i));
    }
  }
};

// Information about particular JIT tasks.
class CompileTrainingData : public TrainingData {
  friend TrainingData;
  friend KlassTrainingData;

  // Used by CDS. These classes need to access the private default constructor.
  template <class T> friend class CppVtableTesterA;
  template <class T> friend class CppVtableTesterB;
  template <class T> friend class CppVtableCloner;

  MethodTrainingData* _method;
  const short _level;
  const bool _is_osr;
  const int _compile_id;

  // Size of nmethod's inlineable instructions during training
  int _inline_instructions_size;

  // classes that should be initialized before this JIT task runs
  DepList<KlassTrainingData*> _init_deps;  // set by JIT in TR, read by APH and PR
  // Number of uninitialized classes left, when it's 0, all deps are satisfied
  volatile int _init_deps_left;  // set to deps length at AOT dump, counted down in PR

  // The deps list and counter are crucial to gating the readiness of any nmethod
  // in which clinit (class initialization) barriers have been optimized away.
  // That is the difference between AP4 "preload" code (which has clinit barriers)
  // and A4 code (which runs much faster, because it doesn't have them).
  // The CTD::_init_deps list is built by a JIT task in the training run (TR),
  // is consulted by the AOT compiler in the assembly phase (APH), and eventually
  // is used again in the production run (PR) to ensure that the nmethod (for
  // this CTD) gets loaded only after all its dependency classes have been
  // initialized.  The _init_deps_left down-counter counts the number of remaining
  // not-yet-initialized classes on the deps-list; when it reaches zero, the
  // nmethod can be loaded (from its AOTCodeEntry) by the ac1 or ac2 loader task.
  //
  // Like other metadata, the CTD is built in the TR and used in both APH and PR.
  // Events from the TR JIT task are posted via ciObjectFactory::notice_new_object
  // which calls notice_jit_observation, to add classes to the deps-list for the
  // CTD associated with the TR JIT task.  An AOT compiler task later recapitulates
  // the TR JIT task, calling ciEnv::compute_init_state_for_aot_compile to read the
  // deps-list of the same CTD.  As the AOT cache is dumped, the classes on each CTD
  // deps-list are polled by compute_init_deps_left, so each _init_deps_left
  // down-counter is initialized to the number of classes on the deps-list.
  //
  // After each clinit, CompilationPolicy::replay_training_at_init and then
  // KlassTrainingData::notice_fully_initialized poll each CTD that depends on the
  // newly-initialized class.  This is fast because the KTDs have an inverse
  // list (comp_deps) that indexes back to CTDs that refer to them as init deps.
  // The two functions cooperate to serialize the CTD polling activity.
  // The first enqueues the class on the TrainingReplayQueue, while the second
  // runs inside the unique TrainingReplayThread.
  //
  // The poll decrements the down-counter, and when it reaches zero, invokes
  // the CompilationPolicy method maybe_compile_early on that CTD's method.
  // The compilation policy rechecks each candidate method for suitability, and
  // enqueues a CompileTask to handle the load from the AOTCodeEntry for the CTD
  // which is ready.  CompilationPolicy handles AOT loading as well, as part of its
  // responsibility for the full lifecycle of compiled code.
  //
  // The effect is as if the PR quickly fast-forwards the JIT activity from the TR,
  // replaying each "virtual JIT" task (i.e., AOT load) as soon as the clinit events
  // occur, which each loaded method depends on.  (Thus the term "replay training".)
  // In addition, AP4 "preload" code, is queued for loading at startup, since it
  // does not need to wait for any down counter or clinit event.  This helps the
  // class initializations get done sooner, compared with interpreter-based
  // initialization.
  //
  // Note that AOTCodeEntries and their CTDs do not poll clinit deps-lists for
  // loading.  Rather, the class clinit events push notifications to CTDs, leading
  // to queueing of load requests.  By the time the load request is vetted and
  // queued, the nmethod code is known to be ready to use.  There are some late
  // load-time checks (such as verify_c2_state and read_klass), which are of
  // relatively minor importance, although they can prevent loading.  At worst, the
  // JVM will call in the JIT to cover for an unloadable method.
  //
  // A few special classes, like MethodType, are initialized within the AOT cache.
  // These are present on the clinit deps-lists of many CTDs, but they will never be
  // initialized in the PR.  They contribute to the down-counter state via a special
  // pass at startup called replay_training_at_init_for_preloaded_classes.  This
  // pass finds such pre-initialized classes and calls replay_training_at_init for
  // them, since they will never have a normal clinit.  In effect, their class
  // initialization actions, including CTD down-counts, are fast-forwarded at
  // startup.  See has_aot_initialized_mirror, which recognizes such classes.
  // Whether a class is AOT-initialized or not, if it has CTDs depending on it, it
  // polls them exactly once, gated by the latch has_init_deps_processed.

public:
  // ciRecords is a generic meachanism to memoize CI responses to arbitary queries. For each function we're interested in we record
  // (return_value, argument_values) tuples in a list. Arguments are allowed to have Metaspace pointers in them.
  class ciRecords {
    template <typename... Ts> class Arguments {
    public:
      bool operator==(const Arguments<>&) const { return true; }
      void metaspace_pointers_do(MetaspaceClosure *iter) { }
      void prepare(Visitor& visitor) { }
      bool is_valid() const { return true; }
    };
    template <typename T, typename... Ts> class Arguments<T, Ts...> {
    private:
      T _first;
      Arguments<Ts...> _remaining;

    public:
      constexpr Arguments(const T& first, const Ts&... remaining) noexcept
        : _first(first), _remaining(remaining...) {}
      constexpr Arguments() noexcept : _first(), _remaining() {}
      bool operator==(const Arguments<T, Ts...>& that) const {
        return _first == that._first && _remaining == that._remaining;
      }
      template<typename U = T, ENABLE_IF(std::is_pointer<U>::value && std::is_base_of<MetaspaceObj, typename std::remove_pointer<U>::type>::value)>
      void metaspace_pointers_do(MetaspaceClosure *iter) {
        iter->push(&_first);
        _remaining.metaspace_pointers_do(iter);
      }
      template<typename U = T, ENABLE_IF(!(std::is_pointer<U>::value && std::is_base_of<MetaspaceObj, typename std::remove_pointer<U>::type>::value))>
      void metaspace_pointers_do(MetaspaceClosure *iter) {
        _remaining.metaspace_pointers_do(iter);
      }
      template<typename U = T, ENABLE_IF(std::is_pointer<U>::value && std::is_base_of<TrainingData, typename std::remove_pointer<U>::type>::value)>
      void prepare(Visitor& visitor) {
        if (_first != nullptr) {
          visitor.visit_later(_first);
        }
        _remaining.prepare(visitor);
      }
      template<typename U = T, ENABLE_IF(!(std::is_pointer<U>::value && std::is_base_of<TrainingData, typename std::remove_pointer<U>::type>::value))>
      void prepare(Visitor& visitor) {
        _remaining.prepare(visitor);
      }
      template<typename U = T, ENABLE_IF(std::is_pointer<U>::value && std::is_base_of<TrainingData, typename std::remove_pointer<U>::type>::value)>
      bool is_valid() const {
        return (_first == nullptr || _first->is_valid()) && _remaining.is_valid();
      }
      template<typename U = T, ENABLE_IF(!(std::is_pointer<U>::value && std::is_base_of<TrainingData, typename std::remove_pointer<U>::type>::value))>
      bool is_valid() const {
        return _remaining.is_valid();
      }
    };

    template <typename ReturnType, typename... Args> class ciMemoizedFunction : public StackObj {
    public:
      class OptionalReturnType {
        bool _valid;
        ReturnType _result;
      public:
        OptionalReturnType(bool valid, const ReturnType& result) : _valid(valid), _result(result) {}
        bool is_valid() const { return _valid; }
        ReturnType result() const { return _result; }
      };
    private:
      typedef Arguments<Args...> ArgumentsType;
      class Record : public MetaspaceObj {
        ReturnType    _result;
        ArgumentsType _arguments;
      public:
        Record(const ReturnType& result, const ArgumentsType& arguments) : _result(result), _arguments(arguments) {}
        Record() { }
        ReturnType result() const { return _result; }
        ArgumentsType arguments() const { return _arguments; }
        bool operator==(const Record& that) { return _arguments == that._arguments; }
        void metaspace_pointers_do(MetaspaceClosure *iter) { _arguments.metaspace_pointers_do(iter); }
        void prepare(Visitor& visitor) { _arguments.prepare(visitor); }
        bool is_valid() const { return _arguments.is_valid(); }
      };
      DepList<Record> _data;
    public:
      OptionalReturnType find(const Args&... args) {
        TrainingDataLocker l;
        ArgumentsType a(args...);
        for (int i = 0; i < _data.length(); i++) {
          if (_data.at(i).arguments() == a) {
            return OptionalReturnType(true, _data.at(i).result());
          }
        }
        return OptionalReturnType(false, ReturnType());
      }
      void append_if_missing(const ReturnType& result, const Args&... args) {
        TrainingDataLocker l;
        if (l.can_add()) {
          Record r(result, ArgumentsType(args...));
          _data.replace_or_append(r, r); // == operator will match on arguments only.
        }
      }
#if INCLUDE_CDS
      void remove_unshareable_info() { _data.remove_unshareable_info(); }
#endif
      void prepare(Visitor& visitor) {
        for (int i = 0; i < _data.length(); i++) {
          _data.at(i).prepare(visitor);
        }
        _data.prepare();
      }
      void remove_invalid_references() {
        int j = 0;
        for (int i = 0; i < _data.length(); i++) {
          Record record = _data.at(i);
          if (record.is_valid()) {
            if (i != j) {
              _data.at_put(j, record);
            }
            j++;
          }
        }
        _data.trunc_to(j);
      }
      void clear() {
        _data.clear();
      }
      void metaspace_pointers_do(MetaspaceClosure *iter) {
        _data.metaspace_pointers_do(iter);
      }
    };


public:
    // Record CI answers for the InlineSmallCode heuristic. It is importance since the heuristic is non-commutative and we may want to
    // compile methods in a different order than in the training run.
    typedef ciMemoizedFunction<int, MethodTrainingData*> ciMethod__inline_instructions_size_type;
    ciMethod__inline_instructions_size_type ciMethod__inline_instructions_size;
#if INCLUDE_CDS
    void remove_unshareable_info() {
      ciMethod__inline_instructions_size.remove_unshareable_info();
    }
#endif
    void prepare(Visitor& visitor) {
      ciMethod__inline_instructions_size.prepare(visitor);
    }
    void remove_invalid_references() {
      ciMethod__inline_instructions_size.remove_invalid_references();
    }
    void clear() {
      ciMethod__inline_instructions_size.clear();
    }
    void metaspace_pointers_do(MetaspaceClosure *iter) {
      ciMethod__inline_instructions_size.metaspace_pointers_do(iter);
    }
  };

private:
  ciRecords _ci_records;

  CompileTrainingData();
  CompileTrainingData(MethodTrainingData* mtd,
                      int level,
                      bool is_osr,
                      int compile_id)
      : TrainingData(),  // empty key
        _method(mtd), _level(level), _is_osr(is_osr), _compile_id(compile_id), _inline_instructions_size(0), _init_deps_left(-1) { }
public:
  ciRecords& ci_records() { return _ci_records; }
  static CompileTrainingData* make(CompileTask* task) NOT_CDS_RETURN_(nullptr);

  virtual CompileTrainingData* as_CompileTrainingData() const { return const_cast<CompileTrainingData*>(this); };

  MethodTrainingData* method() const { return _method; }

  int level() const { return _level; }
  bool is_osr() const { return _is_osr; }
  int compile_id() const { return _compile_id; }

  int inline_instructions_size() const { return _inline_instructions_size; }
  void set_inline_instructions_size(int size) { _inline_instructions_size = size; }

  int init_dep_count() const {
    TrainingDataLocker::assert_locked();
    return _init_deps.length();
  }
  KlassTrainingData* init_dep(int i) const {
    TrainingDataLocker::assert_locked();
    return _init_deps.at(i);
  }
  void add_init_dep(KlassTrainingData* ktd) {
    TrainingDataLocker::assert_locked();
    ktd->add_comp_dep(this);
    _init_deps.append_if_missing(ktd);
  }
  void clear_init_deps() {
    TrainingDataLocker::assert_locked();
    for (int i = 0; i < _init_deps.length(); i++) {
      _init_deps.at(i)->remove_comp_dep(this);
    }
    _init_deps.clear();
  }
  void dec_init_deps_left_release(KlassTrainingData* ktd);
  int init_deps_left_acquire() const {
    return AtomicAccess::load_acquire(&_init_deps_left);
  }
  uint compute_init_deps_left(bool count_initialized = false);

  void notice_inlined_method(CompileTask* task, const methodHandle& method) NOT_CDS_RETURN;

  // The JIT looks at classes and objects too and can depend on their state.
  // These simple calls just report the *possibility* of an observation.
  void notice_jit_observation(ciEnv* env, ciBaseObject* what) NOT_CDS_RETURN;

  virtual void prepare(Visitor& visitor);
  virtual void merge(Visitor& visitor);
  virtual void cleanup(Visitor& visitor) NOT_CDS_RETURN;
  virtual void remove_invalid_references() NOT_CDS_RETURN;
  // Validity depends on the method's holder surviving cleanup.
  virtual bool is_valid() const;

  void print_on(outputStream* st, bool name_only) const;
  virtual void print_on(outputStream* st) const { print_on(st, false); }
  virtual void print_value_on(outputStream* st) const { print_on(st, true); }

#if INCLUDE_CDS
  virtual void remove_unshareable_info();
#endif

  virtual void metaspace_pointers_do(MetaspaceClosure* iter);
  virtual MetaspaceObj::Type type() const { return CompileTrainingDataType; }

  virtual const char* internal_name() const {
    return "{ compile training data }";
  };

  virtual int size() const {
    return (int)align_metadata_size(align_up(sizeof(CompileTrainingData), BytesPerWord)/BytesPerWord);
  }

  void verify(bool verify_dep_counter);

  static CompileTrainingData* allocate(MethodTrainingData* mtd, int level, bool is_osr, int compile_id) {
    return TrainingData::allocate<CompileTrainingData>(mtd, level, is_osr, compile_id);
  }
};

// Record information about a method at the time compilation is requested.
class MethodTrainingData : public TrainingData {
  friend TrainingData;
  friend CompileTrainingData;

  // Used by CDS. These classes need to access the private default constructor.
  template <class T> friend class CppVtableTesterA;
  template <class T> friend class CppVtableTesterB;
  template <class T> friend class CppVtableCloner;

  KlassTrainingData* _klass;
  Method* _holder;

  // The compilation policy reads CURRENT, which starts with this method's
  // compilation history from the input archive, or starts empty if there is none.
  // NEXT records compilation activity from this training run. At the dump
  // safepoint we merge NEXT into CURRENT for the output archive.
  enum { CURRENT = 0, NEXT = 1  };
  struct TrainingIteration {
    CompileTrainingData* _last_toplevel_compiles[CompLevel_count - 1];
    int _highest_top_level;
    int _level_mask; // bit-set of all possible levels
    bool _was_toplevel;
    TrainingIteration() : _highest_top_level(CompLevel_none), _level_mask(0), _was_toplevel(false) {
      for (int i = 0; i < CompLevel_count - 1; i++) {
        _last_toplevel_compiles[i] = nullptr;
      }
    }
  };
  TrainingIteration _iterations[2]; // CURRENT and NEXT
  // metadata snapshots of final state:
  MethodData*     _final_profile;

  int _invocation_count;
  int _backedge_count;

  MethodTrainingData();
  MethodTrainingData(Method* method, KlassTrainingData* ktd) : TrainingData(method) {
    _klass = ktd;
    _holder = method;
    _invocation_count = 0;
    _backedge_count = 0;
  }

  static int level_mask(int level) {
    return ((level & 0xF) != level ? 0 : 1 << level);
  }

 public:
  KlassTrainingData* klass()  const { return _klass; }
  bool has_holder()           const { return _holder != nullptr; }
  Method* holder()            const { return _holder; }
  bool only_inlined()         const { return !_iterations[CURRENT]._was_toplevel; }
  bool saw_level(CompLevel l) const { return (_iterations[CURRENT]._level_mask & level_mask(l)) != 0; }
  int highest_top_level()     const { return _iterations[CURRENT]._highest_top_level; }
  MethodData* final_profile() const { return _final_profile; }
  int invocation_count() const { return _invocation_count; }
  int backedge_count() const { return _backedge_count; }

  Symbol* name() const {
    precond(has_holder());
    return holder()->name();
  }
  Symbol* signature() const {
    precond(has_holder());
    return holder()->signature();
  }

  CompileTrainingData* last_toplevel_compile(int level) const {
    if (level > CompLevel_none) {
      return _iterations[CURRENT]._last_toplevel_compiles[level - 1];
    }
    return nullptr;
  }

  CompileTrainingData* compile_data_for_aot_code(int level) const {
    CompileTrainingData* ctd = last_toplevel_compile(level);
    if (ctd == nullptr && level == CompLevel_limited_profile) {
      // We compile CompLevel_limited_profile AOT code for CompLevel_full_profile
      ctd = _iterations[CURRENT]._last_toplevel_compiles[CompLevel_full_profile - 1];
    }
    return ctd;
  }

  void notice_compilation(int level, bool inlined = false) {
    TrainingDataLocker::assert_can_add();
    if (!inlined) {
      _iterations[NEXT]._was_toplevel = true;
    }
    _iterations[NEXT]._level_mask |= level_mask(level);
  }

  void notice_toplevel_compilation(int level) {
    _iterations[NEXT]._highest_top_level = MAX2(_iterations[NEXT]._highest_top_level, level);
  }

  static MethodTrainingData* make(const methodHandle& method,
                                  bool null_if_not_found = false,
                                  bool use_cache = true) NOT_CDS_RETURN_(nullptr);
  static MethodTrainingData* find_fast(const methodHandle& method) { return make(method, true, true); }
  static MethodTrainingData* find(const methodHandle& method) { return make(method, true, false); }

  virtual MethodTrainingData* as_MethodTrainingData() const {
    return const_cast<MethodTrainingData*>(this);
  };

  void print_on(outputStream* st, bool name_only) const;
  virtual void print_on(outputStream* st) const { print_on(st, false); }
  virtual void print_value_on(outputStream* st) const { print_on(st, true); }

  virtual void prepare(Visitor& visitor);
  virtual void merge(Visitor& visitor);
  virtual void cleanup(Visitor& visitor) NOT_CDS_RETURN;
  virtual void remove_invalid_references() NOT_CDS_RETURN;
  virtual bool is_valid() const;

  template<typename Function>
  void iterate_compiles(Function fn) const { // lambda enabled API
    for (int i = 0; i < CompLevel_count - 1; i++) {
      CompileTrainingData* ctd;
      ctd = _iterations[CURRENT]._last_toplevel_compiles[i];
      if (ctd != nullptr) {
        fn(ctd);
      }
      ctd = _iterations[NEXT]._last_toplevel_compiles[i];
      if (ctd != nullptr) {
        fn(ctd);
      }
    }
  }

  virtual void metaspace_pointers_do(MetaspaceClosure* iter);
  virtual MetaspaceObj::Type type() const { return MethodTrainingDataType; }

#if INCLUDE_CDS
  virtual void remove_unshareable_info();
#endif

  virtual int size() const {
    return (int)align_metadata_size(align_up(sizeof(MethodTrainingData), BytesPerWord)/BytesPerWord);
  }

  virtual const char* internal_name() const {
    return "{ method training data }";
  };

  void verify(bool verify_dep_counter);

  static MethodTrainingData* allocate(Method* m, KlassTrainingData* ktd) {
    return TrainingData::allocate<MethodTrainingData>(m, ktd);
  }
};

inline bool KlassTrainingData::is_valid() const { return has_holder(); }
inline bool CompileTrainingData::is_valid() const { return method()->has_holder(); }
inline bool MethodTrainingData::is_valid() const { return has_holder(); }

#endif // SHARE_OOPS_TRAININGDATA_HPP
