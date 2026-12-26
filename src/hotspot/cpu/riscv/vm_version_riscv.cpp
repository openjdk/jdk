/*
 * Copyright (c) 1997, 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2020, 2023, Huawei Technologies Co., Ltd. All rights reserved.
 * Copyright (c) 2023, Rivos Inc. All rights reserved.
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

#include "classfile/vmIntrinsics.hpp"
#include "code/aotCodeCache.hpp"
#include "runtime/flags/jvmFlagAccess.hpp"
#include "runtime/java.hpp"
#include "runtime/os.inline.hpp"
#include "runtime/vm_version.hpp"
#include "utilities/formatBuffer.hpp"
#include "utilities/macros.hpp"
#include "utilities/ostream.hpp"

#include <ctype.h>

// The Zalasr (Table A.7 / RCsc) sequences emitted by the JIT for volatile
// accesses only interoperate with C++ code compiled using the psABI atomics
// mapping (A6S: seq_cst stores carry a trailing full fence), i.e.
// gcc >= 13.3 or clang >= 19. libjvm itself and the bundled JDK native
// libraries are the closest such C++ code, so gate UseZalasr on the
// toolchain that built this VM. See riscv-elf-psabi-doc,
// "RISC-V Atomics Mappings" (note 3: do not combine with older mappings).
static constexpr bool toolchain_uses_psabi_atomics() {
#if defined(__clang_major__)
  return __clang_major__ >= 19;
#elif defined(__GNUC__)
  return (__GNUC__ > 13) || (__GNUC__ == 13 && __GNUC_MINOR__ >= 3);
#else
  return false;
#endif
}

uint32_t VM_Version::_initial_vector_length = 0;
VM_Version::AtomicAccessMode VM_Version::_atomic_access_mode = AtomicAccessMode::RVWMO;
VM_Version::AtomicCasMode VM_Version::_atomic_cas_mode = AtomicCasMode::BASELINE;

#define DEF_RV_EXT_DEPENDENCIES(PRETTY, LINUX_BIT, FSTRING, FLAG, ...) \
VM_Version::RVExtFeatureValue* const VM_Version::_ext_##PRETTY##_dependencies[] = { __VA_ARGS__ };
RV_EXT_FEATURE_FLAGS(DEF_RV_EXT_DEPENDENCIES)
#undef DEF_RV_EXT_DEPENDENCIES

#define DEF_RV_EXT_FEATURE(PRETTY, LINUX_BIT, FSTRING, FLAG, ...) \
VM_Version::RVExtFeatureValue VM_Version::ext_##PRETTY(           \
    #PRETTY, LINUX_BIT, RVExtFeatureSet::CPU_##ext_##PRETTY, FSTRING, FLAG, _ext_##PRETTY##_dependencies);
RV_EXT_FEATURE_FLAGS(DEF_RV_EXT_FEATURE)
#undef DEF_RV_EXT_FEATURE

#define DEF_RV_NON_EXT_FEATURE(PRETTY, LINUX_BIT, FSTRING) \
VM_Version::RVNonExtFeatureValue VM_Version::PRETTY(#PRETTY, LINUX_BIT, FSTRING);
RV_NON_EXT_FEATURE_FLAGS(DEF_RV_NON_EXT_FEATURE)
#undef DEF_RV_NON_EXT_FEATURE

#define ADD_RV_EXT_FEATURE_IN_LIST(PRETTY, LINUX_BIT, FSTRING, FLAG, ...) \
    &VM_Version::ext_##PRETTY,
#define ADD_RV_NON_EXT_FEATURE_IN_LIST(PRETTY, LINUX_BIT, FSTRING) \
    &VM_Version::PRETTY,
VM_Version::RVFeatureValue* const VM_Version::_feature_list[] = {
  RV_EXT_FEATURE_FLAGS(ADD_RV_EXT_FEATURE_IN_LIST)
  RV_NON_EXT_FEATURE_FLAGS(ADD_RV_NON_EXT_FEATURE_IN_LIST)
  nullptr
};
VM_Version::RVExtFeatureValue* const VM_Version::_ext_feature_list[] = {
  RV_EXT_FEATURE_FLAGS(ADD_RV_EXT_FEATURE_IN_LIST)
};
#undef ADD_RV_NON_EXT_FEATURE_IN_LIST
#undef ADD_RV_EXT_FEATURE_IN_LIST

VM_Version::RVExtFeatureSet VM_Version::_rv_ext_features;
VM_Version::RVExtFeatureSet VM_Version::_rv_ext_features_disabled_by_aot_cache;

static bool _vm_version_initialized = false;

void VM_Version::RVExtFeatureValue::update_flag() {
  if (_flag == INVALID_JVMFlagsEnum) {
    return;
  }

  JVMFlag* flag = JVMFlag::flag_from_enum(_flag);
  if (!feature_enabled()) {
    bool value = false;
    JVMFlag::Error result = JVMFlagAccess::set_bool(flag, &value, JVMFlagOrigin::ERGONOMIC);
    guarantee(result == JVMFlag::SUCCESS, "Could not disable unsupported extension flag");
    return;
  }

  DEBUG_ONLY(verify_deps());
  if (!flag->is_default() && !flag->get_bool()) {
    disable_feature();
    return;
  }

  // Direct writes preserve the flag origin, matching FLAG_SET_DEFAULT.
  if (deps_all_enabled()) {
    if (flag->is_default()) {
      flag->write<bool>(true);
    }
    return;
  }

  flag->write<bool>(false);
  disable_feature();
  stringStream ss;
  ss.print("missing dependent extension(s): ");
  deps_string(ss);
  log_disabled(ss.as_string(true));
}

bool VM_Version::RVExtFeatureValue::deps_all_enabled() const {
  for (RVExtFeatureValue* const* dep = _dependencies; *dep != nullptr; ++dep) {
    if (!(*dep)->feature_enabled()) {
      return false;
    }
  }
  return true;
}

void VM_Version::RVExtFeatureValue::deps_string(stringStream& ss) const {
  const char* sep = "";
  for (RVExtFeatureValue* const* dep = _dependencies; *dep != nullptr; ++dep) {
    ss.print("%s%s (%s)", sep, (*dep)->pretty(), (*dep)->feature_enabled() ? "enabled" : "disabled");
    sep = ", ";
  }
}

#ifdef ASSERT
void VM_Version::RVExtFeatureValue::verify_deps() const {
  for (RVExtFeatureValue* const* dep = _dependencies; *dep != nullptr; ++dep) {
    assert(cpu_feature_index() >= 0, "must");
    assert((*dep)->cpu_feature_index() >= 0, "must");
    // Dependencies must precede their users so flag updates can run in one pass.
    assert(cpu_feature_index() > (*dep)->cpu_feature_index(), "Invalid");
  }
}
#endif // ASSERT

void VM_Version::useRVA20U64Profile() {
  RV_USE_RVA20U64;
}

void VM_Version::useRVA22U64Profile() {
  RV_USE_RVA22U64;
}

void VM_Version::useRVA23U64Profile() {
  RV_USE_RVA23U64;
}

void VM_Version::initialize() {
  static_assert(ARRAY_SIZE(_ext_feature_list) == RVExtFeatureSet::CPU_FEATURE_COUNT);
  common_initialize();
#ifdef COMPILER2
  c2_initialize();
#endif // COMPILER2
  _vm_version_initialized = true;
}

void VM_Version::common_initialize() {
  _supports_atomic_getset4 = true;
  _supports_atomic_getadd4 = true;
  _supports_atomic_getset8 = true;
  _supports_atomic_getadd8 = true;

  setup_cpu_available_features();

  if (UseRVA20U64) {
    useRVA20U64Profile();
  }
  if (UseRVA22U64) {
    useRVA22U64Profile();
  }
  if (UseRVA23U64) {
    useRVA23U64Profile();
  }

  if (!FLAG_IS_DEFAULT(CacheLineSize) && !is_power_of_2(CacheLineSize)) {
    warning("CacheLineSize must be a power of 2");
    FLAG_SET_DEFAULT(CacheLineSize, DEFAULT_CACHE_LINE_SIZE);
  }

  if (FLAG_IS_DEFAULT(UseFMA)) {
    FLAG_SET_DEFAULT(UseFMA, true);
  }

  if (FLAG_IS_DEFAULT(AllocatePrefetchDistance)) {
    FLAG_SET_DEFAULT(AllocatePrefetchDistance, 0);
  }

  if (UseVectorizedMismatchIntrinsic) {
    warning("VectorizedMismatch intrinsic is not available on this CPU.");
    FLAG_SET_DEFAULT(UseVectorizedMismatchIntrinsic, false);
  }

  if (FLAG_IS_DEFAULT(UseCopySignIntrinsic)) {
    FLAG_SET_DEFAULT(UseCopySignIntrinsic, true);
  }

  if (FLAG_IS_DEFAULT(UseSignumIntrinsic)) {
    FLAG_SET_DEFAULT(UseSignumIntrinsic, true);
  }

  if (UseRVC && !ext_c.feature_enabled()) {
    warning("RVC is not supported on this CPU");
    FLAG_SET_DEFAULT(UseRVC, false);

    if (UseRVA20U64) {
      warning("UseRVA20U64 is not supported on this CPU");
      FLAG_SET_DEFAULT(UseRVA20U64, false);
    }
  }

  if (UseZalasr && !toolchain_uses_psabi_atomics()) {
    // A JVM built by a pre-psABI toolchain contains C++ atomics whose mapping
    // is incompatible with the Zalasr sequences the JIT would emit; mixing them
    // can break Java volatile semantics. Only warn when Zalasr was asked for
    // explicitly: where the extension is detected it is enabled by default, and
    // a plain start-up should stay quiet.
    if (!FLAG_IS_DEFAULT(UseZalasr)) {
      warning("UseZalasr requires a JVM built with a toolchain using the "
              "psABI atomics mapping (gcc >= 13.3 or clang >= 19); "
              "disabling Zalasr");
    }
    FLAG_SET_DEFAULT(UseZalasr, false);
  }

  if (FLAG_IS_DEFAULT(AvoidUnalignedAccesses)) {
    FLAG_SET_DEFAULT(AvoidUnalignedAccesses,
      unaligned_scalar.value() != MISALIGNED_SCALAR_FAST);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UsePoly1305Intrinsics)) {
      FLAG_SET_DEFAULT(UsePoly1305Intrinsics, true);
    }
  } else if (UsePoly1305Intrinsics) {
    warning("Intrinsics for Poly1305 crypto hash functions not available on this CPU.");
  }

  // See JDK-8026049
  // This machine has fast unaligned memory accesses
  if (FLAG_IS_DEFAULT(UseUnalignedAccesses)) {
    FLAG_SET_DEFAULT(UseUnalignedAccesses,
      (unaligned_scalar.value() == MISALIGNED_SCALAR_FAST));
  }

#ifdef __riscv_ztso
  // Hotspot is compiled with TSO support, it will only run on hardware which
  // supports Ztso
  if (FLAG_IS_DEFAULT(UseZtso)) {
    FLAG_SET_DEFAULT(UseZtso, true);
  }
#endif

  // Zalasr and Ztso are mutually exclusive. Under Ztso the acquire and release fences
  // are elided anyway, see MacroAssembler::membar(), so all Zalasr would still buy is
  // eliding the trailing StoreLoad fence of a volatile store, which is a separate
  // optimization. Ztso takes precedence for now, so Zalasr is turned off.
  if (UseZtso && UseZalasr) {
    if (!FLAG_IS_DEFAULT(UseZalasr)) {
      warning("UseZalasr is not supported together with UseZtso, disabling Zalasr.");
    }
    FLAG_SET_DEFAULT(UseZalasr, false);
  }

  // Latch the native AtomicAccess dispatch mode only after every UseZalasr and
  // UseZtso adjustment above has settled. See the comment on
  // _atomic_access_mode in vm_version_riscv.hpp.
  if (UseZalasr && !UseZtso) {
    _atomic_access_mode = AtomicAccessMode::RVWMO_ZALASR;
  } else if (UseZtso) {
    _atomic_access_mode = AtomicAccessMode::RVTSO;
  } else {
    _atomic_access_mode = AtomicAccessMode::RVWMO;
  }

  if (UseZacas && UseZabha) {
    _atomic_cas_mode = AtomicCasMode::ZACAS_ZABHA;
  } else if (UseZacas) {
    _atomic_cas_mode = AtomicCasMode::ZACAS;
  } else {
    _atomic_cas_mode = AtomicCasMode::BASELINE;
  }

  if (UseZbb) {
    if (FLAG_IS_DEFAULT(UsePopCountInstruction)) {
      FLAG_SET_DEFAULT(UsePopCountInstruction, true);
    }
  } else {
    FLAG_SET_DEFAULT(UsePopCountInstruction, false);
  }

  if (UseRVV) {
    // read vector length from vector CSR vlenb
    _initial_vector_length = cpu_vector_length();
  }

  // Misc Intrinsics that could depend on RVV.

  if (!AvoidUnalignedAccesses && (UseZba || UseRVV)) {
    if (FLAG_IS_DEFAULT(UseCRC32Intrinsics)) {
      FLAG_SET_DEFAULT(UseCRC32Intrinsics, true);
    }
  } else {
    if (!FLAG_IS_DEFAULT(UseCRC32Intrinsics)) {
      warning("CRC32 intrinsic is not available on this CPU.");
    }
    FLAG_SET_DEFAULT(UseCRC32Intrinsics, false);
  }

  if (UseZbc) {
    if (FLAG_IS_DEFAULT(UseCRC32CIntrinsics)) {
      FLAG_SET_DEFAULT(UseCRC32CIntrinsics, true);
    }
  } else {
    if (UseCRC32CIntrinsics) {
      warning("CRC32C intrinsic is not available on this CPU.");
      FLAG_SET_DEFAULT(UseCRC32CIntrinsics, false);
    }
  }

  if (ValueTypePassFieldsAsArgs) {
    warning("ValueTypePassFieldsAsArgs is not supported on this CPU");
    FLAG_SET_DEFAULT(ValueTypePassFieldsAsArgs, false);
  }
  if (ValueTypeReturnedAsFields) {
    warning("ValueTypeReturnedAsFields is not supported on this CPU");
    FLAG_SET_DEFAULT(ValueTypeReturnedAsFields, false);
  }
}

#ifdef COMPILER2
void VM_Version::c2_initialize() {
  if (!UseRVV) {
    FLAG_SET_DEFAULT(MaxVectorSize, 0);
  } else {
    if (!FLAG_IS_DEFAULT(MaxVectorSize) && MaxVectorSize != _initial_vector_length) {
      warning("Current system does not support RVV vector length for MaxVectorSize %d. Set MaxVectorSize to %d",
               (int)MaxVectorSize, _initial_vector_length);
    }
    MaxVectorSize = _initial_vector_length;
    if (MaxVectorSize < 16) {
      warning("RVV does not support vector length less than 16 bytes. Disabling RVV.");
      UseRVV = false;
      FLAG_SET_DEFAULT(MaxVectorSize, 0);
    }
  }

  if (FLAG_IS_DEFAULT(AlignVector)) {
    FLAG_SET_DEFAULT(AlignVector,
      unaligned_vector.value() != MISALIGNED_VECTOR_FAST);
  }

  // NOTE: Make sure codes dependent on UseRVV are put after MaxVectorSize initialize,
  //       as there are extra checks inside it which could disable UseRVV
  //       in some situations.

  // SiFive MAL-9174 (MAL-9191): a trap partway through an indexed load can
  // clobber the indices needed to resume the instruction on P870-D.
  if (UseRVV) {
    // An ID may be zero (unimplemented) or unavailable if harts disagree.
    const bool maybe_sifive = !mvendorid.feature_enabled() || mvendorid.value() == 0 || mvendorid.value() == SIFIVE;
    const bool maybe_p870_d = !marchid.feature_enabled() || marchid.value() == 0 ||
                              static_cast<uint64_t>(marchid.value()) == P870_D_MARCHID;
    if (AOTCodeCache::maybe_dumping_code()) {
      // The AOT cache records ISA extensions but not the CPU IDs. Keep
      // cached nmethods safe even if the workaround was explicitly disabled.
      FLAG_SET_ERGO(AvoidVectorIndexedLoadOverlap, true);
    } else if (maybe_sifive && maybe_p870_d) {
      FLAG_SET_ERGO_IF_DEFAULT(AvoidVectorIndexedLoadOverlap, true);
    }
  }

  // Base64
  if (FLAG_IS_DEFAULT(UseBASE64Intrinsics)) {
    FLAG_SET_DEFAULT(UseBASE64Intrinsics, true);
  }

  if (FLAG_IS_DEFAULT(UseVectorizedHashCodeIntrinsic)) {
    FLAG_SET_DEFAULT(UseVectorizedHashCodeIntrinsic, true);
  }

  if (!UseZicbop) {
    if (!FLAG_IS_DEFAULT(AllocatePrefetchStyle)) {
      warning("Zicbop is not available on this CPU");
    }
    FLAG_SET_DEFAULT(AllocatePrefetchStyle, 0);
  } else {
    // Limit AllocatePrefetchDistance so that it does not exceed the
    // static constraint of 512 defined in runtime/globals.hpp.
    if (FLAG_IS_DEFAULT(AllocatePrefetchDistance)) {
      FLAG_SET_DEFAULT(AllocatePrefetchDistance, MIN2(512, 3 * (int)CacheLineSize));
    }
    if (FLAG_IS_DEFAULT(AllocatePrefetchStepSize)) {
      FLAG_SET_DEFAULT(AllocatePrefetchStepSize, (int)CacheLineSize);
    }
    if (FLAG_IS_DEFAULT(PrefetchScanIntervalInBytes)) {
      FLAG_SET_DEFAULT(PrefetchScanIntervalInBytes, 3 * (int)CacheLineSize);
    }
    if (FLAG_IS_DEFAULT(PrefetchCopyIntervalInBytes)) {
      FLAG_SET_DEFAULT(PrefetchCopyIntervalInBytes, 3 * (int)CacheLineSize);
    }

    if (PrefetchCopyIntervalInBytes != -1 &&
        ((PrefetchCopyIntervalInBytes & 7) || (PrefetchCopyIntervalInBytes >= 32768))) {
      warning("PrefetchCopyIntervalInBytes must be -1, or a multiple of 8 and < 32768");
      PrefetchCopyIntervalInBytes &= ~7;
      if (PrefetchCopyIntervalInBytes >= 32768) {
        PrefetchCopyIntervalInBytes = 32760;
      }
    }
    if (AllocatePrefetchDistance !=-1 && (AllocatePrefetchDistance & 7)) {
      warning("AllocatePrefetchDistance must be multiple of 8");
      AllocatePrefetchDistance &= ~7;
    }
    if (AllocatePrefetchStepSize & 7) {
      warning("AllocatePrefetchStepSize must be multiple of 8");
      AllocatePrefetchStepSize &= ~7;
    }
  }

  if (FLAG_IS_DEFAULT(UseMulAddIntrinsic)) {
    FLAG_SET_DEFAULT(UseMulAddIntrinsic, true);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseMultiplyToLenIntrinsic)) {
      FLAG_SET_DEFAULT(UseMultiplyToLenIntrinsic, true);
    }
  } else if (UseMultiplyToLenIntrinsic) {
    warning("Intrinsics for BigInteger.multiplyToLen() not available on this CPU.");
    FLAG_SET_DEFAULT(UseMultiplyToLenIntrinsic, false);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseSquareToLenIntrinsic)) {
      FLAG_SET_DEFAULT(UseSquareToLenIntrinsic, true);
    }
  } else if (UseSquareToLenIntrinsic) {
    warning("Intrinsics for BigInteger.squareToLen() not available on this CPU.");
    FLAG_SET_DEFAULT(UseSquareToLenIntrinsic, false);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseMontgomeryMultiplyIntrinsic)) {
      FLAG_SET_DEFAULT(UseMontgomeryMultiplyIntrinsic, true);
    }
  } else if (UseMontgomeryMultiplyIntrinsic) {
    warning("Intrinsics for BigInteger.montgomeryMultiply() not available on this CPU.");
    FLAG_SET_DEFAULT(UseMontgomeryMultiplyIntrinsic, false);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseMontgomerySquareIntrinsic)) {
      FLAG_SET_DEFAULT(UseMontgomerySquareIntrinsic, true);
    }
  } else if (UseMontgomerySquareIntrinsic) {
    warning("Intrinsics for BigInteger.montgomerySquare() not available on this CPU.");
    FLAG_SET_DEFAULT(UseMontgomerySquareIntrinsic, false);
  }

  // Adler32
  if (UseRVV) {
    if (FLAG_IS_DEFAULT(UseAdler32Intrinsics)) {
      FLAG_SET_DEFAULT(UseAdler32Intrinsics, true);
    }
  } else if (UseAdler32Intrinsics) {
    if (!FLAG_IS_DEFAULT(UseAdler32Intrinsics)) {
      warning("Adler32 intrinsic requires RVV instructions (not available on this CPU).");
    }
    FLAG_SET_DEFAULT(UseAdler32Intrinsics, false);
  }

  // ChaCha20
  if (UseRVV && MaxVectorSize >= 32) {
    // performance tests on hardwares (MaxVectorSize == 16, 32) show that
    // it brings regression when MaxVectorSize == 16.
    if (FLAG_IS_DEFAULT(UseChaCha20Intrinsics)) {
      FLAG_SET_DEFAULT(UseChaCha20Intrinsics, true);
    }
  } else if (UseChaCha20Intrinsics) {
    if (!FLAG_IS_DEFAULT(UseChaCha20Intrinsics)) {
      warning("Chacha20 intrinsic requires RVV instructions (not available on this CPU)");
    }
    FLAG_SET_DEFAULT(UseChaCha20Intrinsics, false);
  }

  if (!AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseMD5Intrinsics)) {
      FLAG_SET_DEFAULT(UseMD5Intrinsics, true);
    }
  } else if (UseMD5Intrinsics) {
    warning("Intrinsics for MD5 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseMD5Intrinsics, false);
  }

  // SHA's
  if (FLAG_IS_DEFAULT(UseSHA)) {
    FLAG_SET_DEFAULT(UseSHA, true);
  }

  // SHA-1, no RVV required though.
  if (UseSHA && !AvoidUnalignedAccesses) {
    if (FLAG_IS_DEFAULT(UseSHA1Intrinsics)) {
      FLAG_SET_DEFAULT(UseSHA1Intrinsics, true);
    }
  } else if (UseSHA1Intrinsics) {
    warning("Intrinsics for SHA-1 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA1Intrinsics, false);
  }

  // SHA-2, depends on Zvkn.
  if (UseSHA) {
    if (UseZvkn) {
      if (FLAG_IS_DEFAULT(UseSHA256Intrinsics)) {
        FLAG_SET_DEFAULT(UseSHA256Intrinsics, true);
      }
      if (FLAG_IS_DEFAULT(UseSHA512Intrinsics)) {
        FLAG_SET_DEFAULT(UseSHA512Intrinsics, true);
      }
    } else {
      if (UseSHA256Intrinsics) {
        warning("Intrinsics for SHA-224 and SHA-256 crypto hash functions not available on this CPU, UseZvkn needed.");
        FLAG_SET_DEFAULT(UseSHA256Intrinsics, false);
      }
      if (UseSHA512Intrinsics) {
        warning("Intrinsics for SHA-384 and SHA-512 crypto hash functions not available on this CPU, UseZvkn needed.");
        FLAG_SET_DEFAULT(UseSHA512Intrinsics, false);
      }
    }
  } else {
    if (UseSHA256Intrinsics) {
      warning("Intrinsics for SHA-224 and SHA-256 crypto hash functions not available on this CPU, as UseSHA disabled.");
      FLAG_SET_DEFAULT(UseSHA256Intrinsics, false);
    }
    if (UseSHA512Intrinsics) {
      warning("Intrinsics for SHA-384 and SHA-512 crypto hash functions not available on this CPU, as UseSHA disabled.");
      FLAG_SET_DEFAULT(UseSHA512Intrinsics, false);
    }
  }

  // SHA-3
  if (UseSHA3Intrinsics) {
    warning("Intrinsics for SHA3-224, SHA3-256, SHA3-384 and SHA3-512 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA3Intrinsics, false);
  }

  // AES
  if (UseZvkn) {
    UseAES = UseAES || FLAG_IS_DEFAULT(UseAES);
    UseAESIntrinsics =
        UseAESIntrinsics || (UseAES && FLAG_IS_DEFAULT(UseAESIntrinsics));
    if (UseAESIntrinsics && !UseAES) {
      warning("UseAESIntrinsics enabled, but UseAES not, enabling");
      UseAES = true;
    }

    if (FLAG_IS_DEFAULT(UseAESCTRIntrinsics) && UseZbb) {
      FLAG_SET_DEFAULT(UseAESCTRIntrinsics, true);
    }

    if (UseAESCTRIntrinsics && !UseZbb) {
      warning("Cannot enable UseAESCTRIntrinsics on cpu without UseZbb support.");
      FLAG_SET_DEFAULT(UseAESCTRIntrinsics, false);
    }
  } else {
    if (UseAES) {
      warning("AES instructions are not available on this CPU");
      FLAG_SET_DEFAULT(UseAES, false);
    }
    if (UseAESIntrinsics) {
      warning("AES intrinsics are not available on this CPU");
      FLAG_SET_DEFAULT(UseAESIntrinsics, false);
    }
    if (UseAESCTRIntrinsics) {
      warning("Cannot enable UseAESCTRIntrinsics on cpu without UseZvkn support.");
      FLAG_SET_DEFAULT(UseAESCTRIntrinsics, false);
    }
  }

  if (UseZvkg) {
    if (FLAG_IS_DEFAULT(UseGHASHIntrinsics) && UseZvbb) {
      FLAG_SET_DEFAULT(UseGHASHIntrinsics, true);
    }

    if (UseGHASHIntrinsics && !UseZvbb) {
      warning("Cannot enable UseGHASHIntrinsics on cpu without UseZvbb support");
      FLAG_SET_DEFAULT(UseGHASHIntrinsics, false);
    }
  } else {
    if (UseGHASHIntrinsics) {
      warning("Cannot enable UseGHASHIntrinsics on cpu without UseZvkg support");
      FLAG_SET_DEFAULT(UseGHASHIntrinsics, false);
    }
  }
}

#endif // COMPILER2

void VM_Version::initialize_cpu_information(void) {
  // do nothing if cpu info has been initialized
  if (_initialized) {
    return;
  }

  _no_of_cores  = os::processor_count();
  _no_of_threads = _no_of_cores;
  _no_of_sockets = _no_of_cores;
  os::snprintf_checked(_cpu_name, CPU_TYPE_DESC_BUF_SIZE - 1, "RISCV64");
  os::snprintf_checked(_cpu_desc, CPU_DETAILED_DESC_BUF_SIZE, "RISCV64 %s", cpu_info_string());
  _initialized = true;
}

bool VM_Version::is_intrinsic_supported(vmIntrinsicID id) {
  assert(id != vmIntrinsics::_none, "must be a VM intrinsic");
  switch (id) {
  case vmIntrinsics::_floatToFloat16:
  case vmIntrinsics::_float16ToFloat:
    if (!supports_float16_float_conversion()) {
      return false;
    }
    break;
  default:
    break;
  }
  return true;
}

int VM_Version::cpu_features_size() {
  return sizeof(RVExtFeatureSet);
}

void VM_Version::cpu_features_for_aot_cache(void* buf) {
  assert(_vm_version_initialized, "should have initialized VM_Version");
  assert(is_aligned(buf, cpu_features_alignment()), "sanity check");
  memcpy(buf, RVExtFeatureSet::current(), sizeof(RVExtFeatureSet));
}

void VM_Version::get_cpu_features_disabled_by_aot_cache(void* buf) {
  assert(_vm_version_initialized, "should have initialized VM_Version");
  assert(is_aligned(buf, cpu_features_alignment()), "sanity check");
  memcpy(buf, &_rv_ext_features_disabled_by_aot_cache, sizeof(RVExtFeatureSet));
}

bool VM_Version::verify_aot_code_cache_features(void* features_buffer) {
  assert(_vm_version_initialized, "should have initialized VM_Version");
  assert(is_aligned(features_buffer, cpu_features_alignment()), "sanity check");
  RVExtFeatureSet* features_to_test = (RVExtFeatureSet*)features_buffer;
  return RVExtFeatureSet::current()->verify_aot_code_cache_features(features_to_test);
}

// Print one feature using the same spelling as features_string(): single letter
// extensions appear as "rvc"/"rvv" and multi-character extensions with a lower
// case leading character ("Zba" -> "zba"). Must stay in sync with the feature
// string built in VM_Version::setup_cpu_available_features().
void VM_Version::print_feature_name(stringStream& ss, RVFeatureValue* feature) {
  const char* pretty = feature->pretty();
  if (strlen(pretty) == 1) {
    ss.print("rv%s", pretty);
  } else {
    ss.print("%c%s", (char)tolower(pretty[0]), &pretty[1]);
  }
}

void VM_Version::insert_features_names(RVExtFeatureSet* features, stringStream& ss) {
  const char* sep = "";
  int i = 0;
  while (i < RVExtFeatureSet::CPU_FEATURE_COUNT) {
    if (features->support_feature(i)) {
      ss.print("%s", sep);
      print_feature_name(ss, _feature_list[i]);
      sep = ", ";
    }
    i += 1;
  }
}

void VM_Version::get_cpu_features_name(void* features_buffer, stringStream& ss) {
  assert(is_aligned(features_buffer, cpu_features_alignment()), "sanity check");
  RVExtFeatureSet* features = (RVExtFeatureSet*)features_buffer;
  insert_features_names(features, ss);
}

void VM_Version::get_missing_features_name(void* features_set1, void* features_set2, stringStream& ss) {
  assert(is_aligned(features_set1, cpu_features_alignment()), "sanity check");
  assert(is_aligned(features_set2, cpu_features_alignment()), "sanity check");
  RVExtFeatureSet* rv_ext_features_set1 = (RVExtFeatureSet*)features_set1;
  RVExtFeatureSet* rv_ext_features_set2 = (RVExtFeatureSet*)features_set2;
  const char* sep = "";
  int i = 0;
  while (i < RVExtFeatureSet::CPU_FEATURE_COUNT) {
    if (rv_ext_features_set1->support_feature(i) && !rv_ext_features_set2->support_feature(i)) {
      ss.print("%s", sep);
      print_feature_name(ss, _feature_list[i]);
      sep = ", ";
    }
    i += 1;
  }
}
