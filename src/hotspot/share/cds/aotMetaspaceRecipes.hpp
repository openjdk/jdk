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

#ifndef SHARE_CDS_AOTMETASPACERECIPES_HPP
#define SHARE_CDS_AOTMETASPACERECIPES_HPP

#include "oops/oopsHierarchy.hpp"
#include "utilities/exceptions.hpp"

class InstanceKlass;
class Klass;
class SerializeClosure;

template <typename T> class GrowableArray;
template <typename T> class Array;

// This class is used for recoding AOT metaspace optimizations to be applied
// to the AOT cache:
//   - The recipes are recorded when CDSConfig::is_dumping_aot_configuration() is true.
//   - The recipes are applied when CDSConfig::is_dumping_aot_cache() is true.
// The following information are recorded:
//   - The list of all classes that are stored in the AOTConfiguration file.
//   - The list of all classes that require AOT resolution of invokedynamic call sites.
//   - The list of signature-polymorphic MethodHandle intrinsic encountered during training.
class AOTMetaspaceRecipes {
  static constexpr int CP_RESOLVE_CLASS            = 0x1 << 0; // CP has preresolved class entries
  static constexpr int CP_RESOLVE_FIELD_AND_METHOD = 0x1 << 1; // CP has preresolved field/method entries
  static constexpr int CP_RESOLVE_INDY             = 0x1 << 2; // CP has preresolved indy entries
  static constexpr int WAS_INITED                  = 0x1 << 3; // Class was initialized during training run

  // A list of all the archived classes from the AOT configuration. We want to transfer all of these
  // into the AOT cache.
  Array<Klass*>* _all_klasses;

  // For each klass k _all_klasses->at(i): _cp_recipes->at(i) lists all the {klass,field,method,indy}
  // cp indices that were resolved for k during the training run; _flags->at(i) has extra info about k.
  Array<Array<int>*>* _cp_recipes;
  Array<int>* _flags;

  // The intrinsic ID and signature for each signature-polymorphic MethodHandle
  // intrinsic encountered during the training run. Signatures are stores as
  // bytes instead of Symbols because recipes are recorded after metadata graph
  // has been gathered.
  Array<int>*          _MH_intrinsic_ids;
  Array<Array<char>*>* _MH_intrinsic_signatures;

  AOTMetaspaceRecipes() :
    _all_klasses(nullptr),
    _cp_recipes(nullptr),
    _flags(nullptr),
    _MH_intrinsic_ids(nullptr),
    _MH_intrinsic_signatures(nullptr) {}

  void* operator new(size_t size) throw();

  // Called when dumping AOT configuration.
  void record_all_classes();
  void record_recipes_for_constantpool();
  void record_recipes_for_MH_intrinsics();

  // Called when dumping AOT cache
  void apply_recipes_impl(TRAPS);
  void load_all_classes(TRAPS);
  void link_all_classes(TRAPS);
  void initialize_all_safe_classes(TRAPS);
  void apply_recipes_for_constantpool(JavaThread* current);
  void apply_recipes_for_MH_intrinsics(JavaThread* current);

public:
  static void serialize(SerializeClosure* soc);

  // Called when dumping AOT configuration
  static void record_recipes();

  // Called when dumping AOT cache
  static void apply_recipes(TRAPS);
};

#endif // SHARE_CDS_AOTMETASPACERECIPES_HPP
