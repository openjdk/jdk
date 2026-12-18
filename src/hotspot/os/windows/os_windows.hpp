/*
 * Copyright (c) 1997, 2025, Oracle and/or its affiliates. All rights reserved.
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

#ifndef OS_WINDOWS_OS_WINDOWS_HPP
#define OS_WINDOWS_OS_WINDOWS_HPP

#include "runtime/os.hpp"

// Win32_OS defines the interface to windows operating systems

class outputStream;
class Thread;

typedef void (*signal_handler_t)(int);

class os::win32 {
  friend class os;

 protected:
  static int                       _processor_type;
  static int                       _processor_level;
  static physical_memory_size_type _physical_memory;
  static bool                      _is_windows_server;
  static bool                      _has_exit_bug;
  static bool                      _processor_group_warning_displayed;
  static bool                      _job_object_processor_group_warning_displayed;

  static int                       _major_version;
  static int                       _minor_version;
  static int                       _build_number;
  static int                       _build_minor;

  static void print_windows_version(outputStream* st);
  static void print_uptime_info(outputStream* st);

  static bool platform_print_native_stack(outputStream* st, const void* context,
                                          char *buf, int buf_size, address& lastpc);

  static bool register_code_area(char *low, char *high);

 public:
  // Windows-specific interface:
  static void   initialize_system_info();
  static void   setmode_streams();
  static bool   is_windows_11_or_greater();
  static bool   is_windows_server_2022_or_greater();
  static bool   request_lock_memory_privilege();
  static size_t large_page_init_decide_size();
  static int windows_major_version() {
    assert(_major_version > 0, "windows version not initialized.");
    return _major_version;
  }
  static int windows_minor_version() {
    assert(_major_version > 0, "windows version not initialized.");
    return _minor_version;
  }
  static int windows_build_number() {
    assert(_major_version > 0, "windows version not initialized.");
    return _build_number;
  }
  static int windows_build_minor() {
    assert(_major_version > 0, "windows version not initialized.");
    return _build_minor;
  }

  static void set_processor_group_warning_displayed(bool displayed)  {
    _processor_group_warning_displayed = displayed;
  }
  static bool processor_group_warning_displayed() {
    return _processor_group_warning_displayed;
  }
  static void set_job_object_processor_group_warning_displayed(bool displayed)  {
    _job_object_processor_group_warning_displayed = displayed;
  }
  static bool job_object_processor_group_warning_displayed() {
    return _job_object_processor_group_warning_displayed;
  }

  // Processor info as provided by NT
  static int processor_type()  { return _processor_type;  }
  static int processor_level() {
    return _processor_level;
  }
  static bool available_memory(physical_memory_size_type& value);
  static bool free_memory(physical_memory_size_type& value);
  static physical_memory_size_type get_available_mem(physical_memory_size_type total,
                                                     physical_memory_size_type free_phys,
                                                     physical_memory_size_type cache,
                                                     physical_memory_size_type free_commit);
  static physical_memory_size_type physical_memory() { return _physical_memory; }

  // load dll from Windows system directory or Windows directory
  static HINSTANCE load_Windows_dll(const char* name, char *ebuf, int ebuflen);

  // Resolve a symbol from KernelBase.dll, returns nullptr if not found.
  static void* lookup_kernelbase_symbol(const char* name);

  // VirtualAlloc2 (since Windows version 1803)
  // Resolved from KernelBase during os::init_2() or nullptr if unavailable.
  typedef PVOID (WINAPI *VirtualAlloc2Fn)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
  static VirtualAlloc2Fn VirtualAlloc2;

  // MapViewOfFile3 (since Windows version 1803)
  // Resolved from KernelBase during os::init_2() or nullptr if unavailable.
  typedef PVOID (WINAPI *MapViewOfFile3Fn)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
  static MapViewOfFile3Fn MapViewOfFile3;

  // A "reserved" region of address space that can be split or converted to a
  // normal reservation. Conceptually distinct from a reserved region:
  // callers must NOT call commit_memory, map_memory, or other operations
  // directly on the raw address. They must first convert it via
  // convert_to_reserved().
  class PlaceholderRegion {
      char* const  _base;
      size_t const _size;
  public:
      PlaceholderRegion() : _base(nullptr), _size(0) {}
      PlaceholderRegion(char* base, size_t size) : _base(base), _size(size) {
        if (base != nullptr) {
          assert(size > 0, "Non-empty Placeholder must have positive size.");
          assert(is_aligned(base, os::vm_allocation_granularity()), "New Placeholder base should be aligned to allocation granularity.");
          assert(is_aligned(size, os::vm_page_size()), "New Placeholder size should be page-aligned");
        } else {
          assert(size == 0, "Empty Placeholder must have zero size.");
        }
      }
      PlaceholderRegion(const PlaceholderRegion& source) : PlaceholderRegion(source._base, source._size) {}
      char*  base() const { return _base; }
      size_t size() const { return _size; }
      bool   is_empty() const { return _base == nullptr; }
  };

  struct PlaceholderRegionPair {
    PlaceholderRegion left;
    PlaceholderRegion right;
  };

  // Reserves a virtual memory region that can be split after allocation.
  // The returned region must be converted via convert_to_reserved() before committing.
  // If the returned PlaceholderRegion is empty, the reservation failed.
  // This should only be called after os::init_2() has completed, otherwise the Windows API may not be initialized.
  // Uses VirtualAlloc2, which requires the base address be null or aligned to allocation granularity.
  static PlaceholderRegion reserve_placeholder_memory(size_t bytes, char* addr);

  // Split 'orig' at 'offset'. Returns left and right placeholder pieces as a PlaceholderRegionPair.
  // The caller must not use 'orig' afterward.
  // Offset must be aligned to allocation granularity.
  // If offset == orig.size(), returns { orig, empty }.
  // If offset == 0, returns { empty, orig }.
  // This should not fail. If unsuccessful, this function fails fatally.
  static PlaceholderRegionPair split_memory(const PlaceholderRegion& orig, size_t offset);

  // Convert a placeholder region into a regular reserved region via VirtualAlloc2(MEM_REPLACE_PLACEHOLDER).
  // After conversion the Placeholder region should no longer be used.
  // This should not fail. If unsuccessful, this function fails fatally.
  // If numa_node >= 0, binds the reservation to that NUMA node.
  static char* convert_to_reserved(PlaceholderRegion region, int numa_node = -1);

 private:

  static void initialize_performance_counter();
  static void initialize_windows_version();
  static DWORD active_processors_in_job_object(DWORD* active_processor_groups = nullptr);

 public:
  // Generic interface:

  // Tells whether this is a server version of Windows
  static bool is_windows_server() { return _is_windows_server; }

  // Tells whether there can be the race bug during process exit on this platform
  static bool has_exit_bug() { return _has_exit_bug; }

  // Read the headers for the executable that started the current process into
  // the structure passed in (see winnt.h).
  static void read_executable_headers(PIMAGE_NT_HEADERS);

  static bool get_frame_at_stack_banging_point(JavaThread* thread,
                          struct _EXCEPTION_POINTERS* exceptionInfo,
                          address pc, frame* fr);

  struct mapping_info_t {
    // Start of allocation (AllocationBase)
    address base;
    // Total size of allocation over all regions
    size_t size;
    // Total committed size
    size_t committed_size;
    // Number of regions
    int regions;
  };
  // Given an address p which points into an area allocated with VirtualAlloc(),
  // return information about that area.
  static bool find_mapping(address p, mapping_info_t* mapping_info);

public:
  // signal support
  static void* install_signal_handler(int sig, signal_handler_t handler);
  static void* user_handler();

  static void context_set_pc(CONTEXT* uc, address pc);
};

#endif // OS_WINDOWS_OS_WINDOWS_HPP
