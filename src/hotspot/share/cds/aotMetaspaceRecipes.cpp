/*
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "cds/aotConstantPoolResolver.hpp"
#include "cds/aotMetaspaceRecipes.hpp"
#include "cds/aotSystemDictionary.hpp"
#include "cds/archiveBuilder.hpp"
#include "cds/archiveUtils.inline.hpp"
#include "cds/cdsConfig.hpp"
#include "classfile/classLoader.hpp"
#include "classfile/javaClasses.hpp"
#include "classfile/javaStackTraceClasses.hpp"
#include "classfile/symbolTable.hpp"
#include "classfile/systemDictionary.hpp"
#include "classfile/vmClasses.hpp"
#include "classfile/vmIntrinsics.hpp"
#include "memory/oopFactory.hpp"
#include "memory/resourceArea.hpp"
#include "oops/constantPool.inline.hpp"
#include "oops/method.hpp"
#include "prims/methodHandles.hpp"
#include "runtime/handles.inline.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/safepoint.hpp"

static AOTMetaspaceRecipes* _aot_metaspace_recipes = nullptr;

void* AOTMetaspaceRecipes::operator new(size_t size) throw() {
  return ArchiveBuilder::current()->ro_region_alloc(size);
}

void AOTMetaspaceRecipes::record_all_classes() {
  _all_klasses = ArchiveUtils::archive_array(ArchiveBuilder::current()->klasses());
  ArchivePtrMarker::mark_pointer(&_all_klasses);
}

void AOTMetaspaceRecipes::record_recipes_for_constantpool() {
  ResourceMark rm;

  // The recipes are recorded regardless of CDSConfig::is_dumping_{invokedynamic,dynamic_proxies,reflection_data}().
  // If some of these options are not enabled, the corresponding recipes will be
  // ignored during the AOT cache assembly.

  GrowableArray<Array<int>*> tmp_cp_recipes;
  GrowableArray<int> tmp_flags;

  GrowableArray<Klass*>* klasses = ArchiveBuilder::current()->klasses();
  for (int i = 0; i < klasses->length(); i++) {
    GrowableArray<int> cp_indices;
    int flags = 0;

    Klass* k = klasses->at(i);
    if (k->is_instance_klass()) {
      InstanceKlass* ik = InstanceKlass::cast(k);
      ConstantPool* cp = ik->constants();
      ConstantPoolCache* cp_cache = cp->cache();

      if (ik->is_initialized()) {
        flags |= WAS_INITED;
      }

      for (int cp_index = 1; cp_index < cp->length(); cp_index++) { // Index 0 is unused
        if (cp->tag_at(cp_index).value() == JVM_CONSTANT_Class) {
          Klass* k = cp->resolved_klass_at(cp_index);
          if (k->is_instance_klass()) {
            cp_indices.append(cp_index);
            flags |= CP_RESOLVE_CLASS;
          }
        }
      }

      if (cp_cache != nullptr) {
        Array<ResolvedFieldEntry>* field_entries = cp_cache->resolved_field_entries();
        if (field_entries != nullptr) {
          for (int i = 0; i < field_entries->length(); i++) {
            ResolvedFieldEntry* rfe = field_entries->adr_at(i);
            if (rfe->is_resolved(Bytecodes::_getstatic) ||
                rfe->is_resolved(Bytecodes::_putstatic) ||
                rfe->is_resolved(Bytecodes::_getfield) ||
                rfe->is_resolved(Bytecodes::_putfield)) {
              cp_indices.append(rfe->constant_pool_index());
              flags |= CP_RESOLVE_FIELD_AND_METHOD;
            }
          }
        }

        Array<ResolvedMethodEntry>* method_entries = cp_cache->resolved_method_entries();
        if (method_entries != nullptr) {
          for (int i = 0; i < method_entries->length(); i++) {
            ResolvedMethodEntry* rme = method_entries->adr_at(i);
            if (rme->is_resolved(Bytecodes::_invokevirtual) ||
                rme->is_resolved(Bytecodes::_invokespecial) ||
                rme->is_resolved(Bytecodes::_invokeinterface) ||
                rme->is_resolved(Bytecodes::_invokestatic) ||
                rme->is_resolved(Bytecodes::_invokehandle)) {
              cp_indices.append(rme->constant_pool_index());
              flags |= CP_RESOLVE_FIELD_AND_METHOD;
            }
          }
        }

        Array<ResolvedIndyEntry>* indy_entries = cp_cache->resolved_indy_entries();
        if (indy_entries != nullptr) {
          for (int i = 0; i < indy_entries->length(); i++) {
            ResolvedIndyEntry* rie = indy_entries->adr_at(i);
            int cp_index = rie->constant_pool_index();
            if (rie->is_resolved()) {
              cp_indices.append(cp_index);
              flags |= CP_RESOLVE_INDY;
            }
          }
        }
      }
    }

    if (cp_indices.length() > 0) {
      LogStreamHandle(Trace, aot, resolve) log;
      if (log.is_enabled()) {
        log.print("ConstantPool entries for %s to be pre-resolved:", k->external_name());
        for (int i = 0; i < cp_indices.length(); i++) {
          log.print(" %d", cp_indices.at(i));
        }
        log.print("\n");
      }
      tmp_cp_recipes.append(ArchiveUtils::archive_array(&cp_indices));
    } else {
      tmp_cp_recipes.append(nullptr);
    }
    tmp_flags.append(flags);
  }

  _cp_recipes = ArchiveUtils::archive_array(&tmp_cp_recipes);
  ArchivePtrMarker::mark_pointer(&_cp_recipes);

  _flags = ArchiveUtils::archive_array(&tmp_flags);
  ArchivePtrMarker::mark_pointer(&_flags);
}

class MHIntrinsicRecipe {
public:
  Symbol* _signature;
  int     _id; // intrinsic id

  MHIntrinsicRecipe() : _signature(nullptr), _id(0) {}
  MHIntrinsicRecipe(Symbol* signature, int id) : _signature(signature), _id(id) {}
};

static int compare_MH_intrinsic_recipes(MHIntrinsicRecipe* a, MHIntrinsicRecipe* b) {
  int res = a->_id - b->_id;
  if (res != 0) {
    return res;
  }
  Symbol* sa = a->_signature;
  Symbol* sb = b->_signature;
  int sa_len = sa->utf8_length();
  int sb_len = sb->utf8_length();
  int len = MIN2(sa_len, sb_len);
  res = memcmp(sa->bytes(), sb->bytes(), len);
  return res != 0 ? res : sa_len - sb_len;
}

void AOTMetaspaceRecipes::record_recipes_for_MH_intrinsics() {
  precond(SafepointSynchronize::is_at_safepoint());

  // Collect MH instinsics signature and ID
  GrowableArray<Symbol*> mh_signatures;
  GrowableArray<int>     mh_ids;
  SystemDictionary::get_all_method_handle_intrinsic_keys(&mh_signatures, &mh_ids);
  assert(mh_signatures.length() == mh_ids.length(), "must be");

  GrowableArray<MHIntrinsicRecipe> recipes(mh_signatures.length());
  for (int i = 0; i < mh_signatures.length(); i++) {
    recipes.append(MHIntrinsicRecipe(mh_signatures.at(i), mh_ids.at(i)));
  }
  // Sort recipes for deterministic output
  recipes.sort(compare_MH_intrinsic_recipes);

  // Dump sorted MH instinsics recipes (intrinsic ID +  signature)
  GrowableArray<Array<char>*> signatures(recipes.length());
  GrowableArray<int>          ids(recipes.length());
  for (int i = 0; i < recipes.length(); i++) {
    MHIntrinsicRecipe recipe = recipes.at(i);
    Symbol* signature = recipe._signature;
    Array<char>* cached_signature = ArchiveBuilder::new_ro_array<char>(signature->utf8_length());
    memcpy(cached_signature->adr_at(0), signature->bytes(), signature->utf8_length());
    signatures.append(cached_signature);
    ids.append(recipe._id);
  }

  _MH_intrinsic_ids = ArchiveUtils::archive_array(&ids);
  ArchivePtrMarker::mark_pointer(&_MH_intrinsic_ids);

  _MH_intrinsic_signatures = ArchiveUtils::archive_array(&signatures);
  ArchivePtrMarker::mark_pointer(&_MH_intrinsic_signatures);

  log_debug(aot)("Recorded %d MethodHandle intrinsic recipes", recipes.length());
}

void AOTMetaspaceRecipes::apply_recipes_for_constantpool(JavaThread* current) {
  assert(CDSConfig::is_dumping_aot_cache(), "must be");

  for (int i = 0; i < _all_klasses->length(); i++) {
    Array<int>* cp_indices = _cp_recipes->at(i);
    int flags = _flags->at(i);
    if (cp_indices != nullptr) {
      InstanceKlass* ik = InstanceKlass::cast(_all_klasses->at(i));
      if (AOTSystemDictionary::is_excluded_by_alternate_system_loader(ik)) {
        continue;
      }
      if (ik->is_loaded()) {
        ResourceMark rm(current);
        ConstantPool* cp = ik->constants();
        GrowableArray<bool> preresolve_list(cp->length(), cp->length(), false);
        for (int j = 0; j < cp_indices->length(); j++) {
          preresolve_list.at_put(cp_indices->at(j), true);
        }
        if ((flags & CP_RESOLVE_CLASS) != 0) {
          AOTConstantPoolResolver::preresolve_class_cp_entries(current, ik, &preresolve_list);
        }
        if ((flags & CP_RESOLVE_FIELD_AND_METHOD) != 0) {
          AOTConstantPoolResolver::preresolve_field_and_method_cp_entries(current, ik, &preresolve_list);
        }
        if ((flags & CP_RESOLVE_INDY) != 0) {
          AOTConstantPoolResolver::preresolve_indy_cp_entries(current, ik, &preresolve_list);
        }
      }
    }
  }
}

void AOTMetaspaceRecipes::apply_recipes_for_MH_intrinsics(JavaThread* THREAD) {
  if (_MH_intrinsic_ids == nullptr ||
      _MH_intrinsic_signatures == nullptr ||
      _MH_intrinsic_ids->length() != _MH_intrinsic_signatures->length()) {
    log_warning(aot)("Skipping invalid MethodHandle intrinsic recipes");
    return;
  }
  for (int i = 0; i < _MH_intrinsic_ids->length(); i++) {
    ResourceMark rm(THREAD);
    int id = _MH_intrinsic_ids->at(i);
    if (!vmIntrinsics::is_valid_id(id)) {
      log_warning(aot)("Skipping MethodHandle intrinsic recipe with invalid ID: %d",  id);
      continue;
    }
    vmIntrinsicID iid = vmIntrinsics::ID_from(id);
    if (!MethodHandles::is_signature_polymorphic(iid) ||
        !MethodHandles::is_signature_polymorphic_intrinsic(iid)) {
      log_warning(aot)("Skipping invalid MethodHandle intrinsic recipe for ID: %d", id);
      continue;
    }
    Array<char>* cached_signature = _MH_intrinsic_signatures->at(i);
    int signature_len = cached_signature == nullptr ? 0 : cached_signature->length();
    if (signature_len < 3 || signature_len > Symbol::max_length() ||
        cached_signature->at(0) != JVM_SIGNATURE_FUNC) {
      log_warning(aot)("Skipping MethodHandle intrinsic recipe for ID: %d with invalid signature",  id);
      continue;
    }
    TempNewSymbol signature = SymbolTable::new_symbol(cached_signature->adr_at(0), signature_len);
    TempNewSymbol basic_signature = MethodHandles::lookup_basic_type_signature(
                                      signature, MethodHandles::is_signature_polymorphic_static(iid));
    if (basic_signature != signature) {
      log_warning(aot)("Skipping MethodHandle intrinsic recipe %s%s with non-basic signature",
                       vmIntrinsics::name_at(iid), signature->as_C_string());
      continue;
    }
    Method* method = SystemDictionary::find_method_handle_intrinsic(iid, signature, THREAD);
    if (HAS_PENDING_EXCEPTION) {
      oop exception = PENDING_EXCEPTION;
      oop message   = java_lang_Throwable::message(exception);
      log_warning(aot)("Skipping MethodHandle intrinsic recipe %s%s because %s was thrown: %s",
                       vmIntrinsics::name_at(iid), signature->as_C_string(),
                       exception->klass()->external_name(),
                       (message == nullptr ? "(no message)" : java_lang_String::as_utf8_string(message)));
      CLEAR_PENDING_EXCEPTION;
      continue;
    }
    if (method == nullptr) {
      log_warning(aot)("Skipping MethodHandle intrinsic recipe %s%s: intrinsic creation returned null",
                       vmIntrinsics::name_at(iid), signature->as_C_string());
      continue;
    }
    if (!method->is_method_handle_intrinsic() ||
        method->intrinsic_id() != iid ||
        method->signature() != signature) {
      log_warning(aot)("Skipping MethodHandle intrinsic recipe %s%s: intrinsic creation returned an unexpected method",
                       vmIntrinsics::name_at(iid), signature->as_C_string());
      continue;
    }
  }
}

void AOTMetaspaceRecipes::load_all_classes(TRAPS) {
  for (int i = 0; i < _all_klasses->length(); i++) {
    Klass* k = _all_klasses->at(i);
    if (k->is_instance_klass()) {
      InstanceKlass* ik = InstanceKlass::cast(k);
      if (AOTSystemDictionary::is_excluded_by_alternate_system_loader(ik)) {
        assert(!CDSConfig::is_dumping_aot_linked_classes(), "must be");
        continue;
      }
      if (ik->defined_by_other_loaders()) {
        AOTSystemDictionary::copy_unregistered_class(THREAD, ik);
      } else if (!ik->is_hidden()) {
        Handle class_loader;
        // Avoid loading classes defined in an alternate system loader. Classes
        // defined in the boot and platform loaders are safe to be loaded through
        // the platform loader, which will delegate accordingly.
        class_loader = CDSConfig::using_alternate_system_loader() ?
          Handle(THREAD, SystemDictionary::java_platform_loader()) : Handle(THREAD, SystemDictionary::java_system_loader());
        Klass* actual = SystemDictionary::resolve_or_fail(ik->name(), class_loader, true, CHECK);
        if (actual != ik) {
          ResourceMark rm(THREAD);
          log_error(aot)("Unable to resolve class from CDS archive: %s", ik->external_name());
          log_error(aot)("Expected: " INTPTR_FORMAT ", actual: " INTPTR_FORMAT, p2i(ik), p2i(actual));
          log_error(aot)("Please check if your VM command-line is the same as in the training run");
          AOTMetaspace::unrecoverable_writing_error();
        }
        assert(ik->is_loaded(), "must be");
      }
    }
  }
}

void AOTMetaspaceRecipes::link_all_classes(TRAPS) {
  for (int i = 0; i < _all_klasses->length(); i++) {
    Klass* k = _all_klasses->at(i);
    if (k->is_instance_klass()) {
      InstanceKlass* ik = InstanceKlass::cast(k);
      if (!ik->defined_by_other_loaders() && !ik->is_hidden()) {
        if (AOTSystemDictionary::is_excluded_by_alternate_system_loader(ik)) {
          continue;
        }
        assert(ik->is_loaded(), "must be");
        ik->link_class(CHECK);
      }
    }
  }
}

void AOTMetaspaceRecipes::initialize_all_safe_classes(TRAPS) {
  for (int i = 0; i < _all_klasses->length(); i++) {
    Klass* k = _all_klasses->at(i);
    int flags = _flags->at(i);
    if (k->is_instance_klass()) {
      InstanceKlass* ik = InstanceKlass::cast(k);
      if (!ik->defined_by_other_loaders() && !ik->is_hidden()) {
        if (AOTSystemDictionary::is_excluded_by_alternate_system_loader(ik)) {
          continue;
        }
        assert(ik->is_linked(), "must be");
        if (ik->has_aot_safe_initializer() && (flags & WAS_INITED) != 0) {
          assert(ik->class_loader() == nullptr, "supported only for boot classes for now");
          ResourceMark rm(THREAD);
          log_info(aot, init)("Initializing %s", ik->external_name());
          ik->initialize(CHECK);
        }
      }
    }
  }
}

void AOTMetaspaceRecipes::record_recipes() {
  assert(CDSConfig::is_dumping_aot_configuration(), "must be");
  _aot_metaspace_recipes = new AOTMetaspaceRecipes();
  _aot_metaspace_recipes->record_all_classes();
  _aot_metaspace_recipes->record_recipes_for_constantpool();
  _aot_metaspace_recipes->record_recipes_for_MH_intrinsics();
}

void AOTMetaspaceRecipes::apply_recipes(TRAPS) {
  assert(CDSConfig::is_dumping_aot_cache(), "must be");
  if (_aot_metaspace_recipes != nullptr) {
    _aot_metaspace_recipes->apply_recipes_impl(THREAD);
    if (HAS_PENDING_EXCEPTION) {
      log_error(aot)("%s: %s", PENDING_EXCEPTION->klass()->external_name(),
                     java_lang_String::as_utf8_string(java_lang_Throwable::message(PENDING_EXCEPTION)));
      log_error(aot)("Please check if your VM command-line is the same as in the training run");
      AOTMetaspace::unrecoverable_writing_error("Unexpected exception, use -Xlog:aot,exceptions=trace for detail");
    }
  }

  // Set it to null as we don't need to write this table into the AOT cache
  _aot_metaspace_recipes = nullptr;
}

// Follow the same class processing phases as during production run
void AOTMetaspaceRecipes::apply_recipes_impl(TRAPS) {
  assert(CDSConfig::is_dumping_aot_cache(), "sanity");
  load_all_classes(CHECK);
  link_all_classes(CHECK);
  initialize_all_safe_classes(CHECK);
  apply_recipes_for_constantpool(THREAD);
  apply_recipes_for_MH_intrinsics(THREAD);
}

void AOTMetaspaceRecipes::serialize(SerializeClosure* soc) {
  soc->do_ptr((void**)&_aot_metaspace_recipes);
}
