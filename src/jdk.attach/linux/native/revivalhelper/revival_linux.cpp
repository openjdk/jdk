/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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
 */

#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <signal.h>
#include <cassert>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

//#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/personality.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>

#include <list>
#include <array>

// For dlinfo:
#define _GNU_SOURCE 1
#include <link.h>
#include <dlfcn.h>

#include "revival.hpp"
#include "elffile.hpp"

long vaddr_align;
uint64_t bin_addr;
uint64_t bin_end;
uint64_t heap_end;
uint64_t libc_addr;
uint64_t libc_end;
uint64_t vdso_addr;
uint64_t vdso_end;

char* basename_pd(char* s) {
    return basename(s);
}

uint64_t vaddr_alignment_pd() {
    return vaddr_align;
}

unsigned long long max_user_vaddr_pd() {
    return 0xffff800000000000;
}

/**
 * Return the actual load address for a shared object, given its opaque handle
 * (the value returned from dlopen).
 * More specifically this returns the difference from the preferred address.
 * For a file with no preferred address, that is the loaded address.
 * For a file with a specific address, will return zero if loaded at that address.
 */
void* base_address_for_sharedobject_live(void* h) {
    struct link_map lm;
    struct link_map* lp = &lm;
    struct link_map** lpp = &lp;

    int e = dlinfo(h, RTLD_DI_LINKMAP, (struct link_map **) lpp);
    if (e == -1) {
        warn("base_address_for_sharedobject_live: dlinfo error %d: %s", e, dlerror());
        return (void*) -1;
    }
    return (void*) (*lpp)->l_addr;
}

// Holder struct for dl_iterate_phdr
struct ph_data {
    const char* name;
    uint64_t end;
};

// Callback function for dl_iterate_phdr
int ph_func(struct dl_phdr_info* info, size_t size, void* data) {
    struct ph_data* d = (struct ph_data*) data;
    if (!info->dlpi_name || strcmp(info->dlpi_name, d->name) != 0) {
        return 0;
    }
    logd("ph_func found %s", d->name);
    for (int i = 0; i < info->dlpi_phnum; i++) {
        Elf64_Phdr* ph = (Elf64_Phdr*) &info->dlpi_phdr[i];
        uint64_t end = (uint64_t) info->dlpi_addr + ph->p_vaddr + ph->p_memsz;
        if (end > d->end) {
            d->end = end;
        }
        logd("end: 0x%lx", d->end);
    }
    return 1;
}

uint64_t end_address_for_sharedobject_live(void* h) {
    struct link_map* lm = nullptr;
    if (dlinfo(h, RTLD_DI_LINKMAP, &lm) != 0 || lm == nullptr) {
       return 0;
    }
    struct ph_data x;
    x.name = lm->l_name;
    x.end = 0;
    dl_iterate_phdr(ph_func, &x);
    return x.end;
}

// Lookup the shared library for a symbol, and set base and end addresses.
// Set base address to zero if not resolved.
void library_range_by_symbol(const char* symbol, uint64_t* addr, uint64_t* end) {
    void* sym = dlsym(RTLD_DEFAULT, symbol);
    Dl_info di;
    *addr = 0;
    if (sym != nullptr && dladdr(sym, &di)) {
        if (di.dli_saddr != nullptr) {
            h = dlopen(di.dli_fname, RTLD_NOW);
            if (h == nullptr) {
                warn("revival: library_range_by_symbol: dlopen failed: %s", di.dli_fname);
            } else {
                *addr = (uint64_t) base_address_for_sharedobject_live(h);
                logd("revival: library_range_by_symbol: addr = 0x%lx", *addr);
                *end = (uint64_t) end_address_for_sharedobject_live(h);
                *end += 0x200000; // data area add a generous margin.
                logd("revival: library_range_by_symbol: end = 0x%lx", *end);
            }
        }
    }

}

void init_pd() {
    // Check LD_USE_LOAD_BIAS is set:
    char* env = getenv("LD_USE_LOAD_BIAS");
    if (env == nullptr || strncmp(env, "1", 1) != 0) {
        error("Error: LD_USE_LOAD_BIAS not set.");
    }
    // Warn if ASLR disabled: address clashes are caused and fixed by ASLR.
    int p = personality(0xffffffff);
    logd("revival: init_pd: personality 0x%x", p);
    if (p != -1) {
        if (p & ADDR_NO_RANDOMIZE) {
            warn("revival: Linux personality: ADDR_NO_RANDOMIZE disables ASLR. This can make core file usage unreliable.");
        }
    } else {
        warn("revival: personality() failed: %d: %s", errno, strerror(errno));
    }

    long value = sysconf(_SC_PAGESIZE); // Expect 0x1000
    if (value < 1) {
        warn("revival: init_pd: sysconf retuns 0x%lx: %s", value, strerror(errno));
        value = 0x1000;
    }
    vaddr_align = value - 1;
    logd("revival: init_pd: vaddr_alignment = 0x%llx", (unsigned long long) vaddr_alignment_pd());

    // Addresses for later conflict checking.
    void* h = dlopen(nullptr, RTLD_NOW | RTLD_LOCAL);
    if (h == nullptr) {
        warn("init_pd: dlopen(nullptr) failed");
        bin_addr = 0;
    } else {
        // Main binary has dynamic load address.
        bin_addr = (uint64_t) base_address_for_sharedobject_live(h);
        logv("revival: binary address: 0x%lx", bin_addr);
        bin_end = (uint64_t) end_address_for_sharedobject_live(h);
        logv("revival: binary end: 0x%lx", bin_end);
    }
    // Here in the throwaway revivalhelper launcher app, we expect low native heap usage,
    // no large/mmap allocations. Traditional program break is adequate.
    heap_end = (uint64_t) sbrk(0) + 0x100000;
    logv("revival: heap end: 0x%lx", heap_end);

    // Find "libc" without hard-coding its name:
    library_range_by_symbol("printf", &libc_addr, &libc_end);
    logv("revival: libc: 0x%lx - 0x%lx", libc_addr, libc_end);
    library_range_by_symbol("gettimeofday", &vdso_addr, &vdso_end);
    // VDSO addr also availble in (uint64_t) getauxval(AT_SYSINFO_EHDR);
    logv("revival: vdso: 0x%lx - 0x%lx", vdso_addr, vdso_end);
}

const char* conflict_check_pd(void* vaddr, size_t length) {
    int x;
    uint64_t vaddr_end = (uint64_t) vaddr + (uint64_t) length;
    if (clash_range((uint64_t) vaddr, vaddr_end, (uint64_t) &x - 0x4000, (uint64_t) &x + 0x4000)) {
        return "conflict with local/stack";
    }
    if (bin_addr !=0 && clash_range((uint64_t) vaddr, vaddr_end, bin_addr, bin_end)) {
        return "conflict with this binary";
    }
    // Checking from base of binary to end of heap is simple, if slightly over-cautious:
    if (heap_end != 0 && clash_range((uint64_t) vaddr, vaddr_end, bin_addr, heap_end)) {
        return "conflict with live c heap";
    }
    if (libc_addr != 0 && clash_range((uint64_t) vaddr, vaddr_end, libc_addr, libc_end)) {
        return "conflict with libc";
    }
    if (vdso_addr != 0 && clash_range((uint64_t) vaddr, vaddr_end, vdso_addr, vdso_end)) {
        return "conflict with vdso";
    }
    return nullptr;
}

bool dir_exists_pd(const char* dirname) {
    int fd = open(dirname, O_DIRECTORY);
    if (fd < 0) {
        if (errno != ENOENT) {
            warn("revival: Checking directory exists: '%s': %d: %s", dirname, errno, strerror(errno));
        }
    } else {
        close(fd);
        return true;
    }
    return false;
}

bool dir_isempty_pd(const char* dirname) {
    int count = 0;
    DIR* dir = opendir(dirname);
    if (dir != nullptr) {
        struct dirent* ent;
        while (true) {
            ent = readdir(dir);
            if (ent == nullptr) {
                break;
            }
            count++;
        }
        closedir(dir);
        return count <= 2;
    }
    return false;
}

bool file_exists_pd(const char* filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        logd("%s: error %d: %s", filename, errno, strerror(errno));
        if (errno != ENOENT) {
            return true; // Exists, but e.g. no permission.
        } else {
            return false;
        }
    } else {
        close(fd);
        return true;
    }
}

bool file_canread_pd(const char* filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        return false;
    } else {
        close(fd);
        return true;
    }
}

bool file_exists_indir_pd(const char* dirname, const char* filename) {
    char path[PATH_MAX];
    snprintf(path, PATH_MAX - 1, "%s" FILE_SEPARATOR "%s", dirname, filename);
    return file_exists_pd(path);
}

char* readstring_at_offset_pd(const char* filename, uint64_t offset) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        warn("revival: cannot open %s", filename);
        return (char*) -1;
    }
    off_t pos = lseek(fd, offset, SEEK_SET);
    if (pos < 0) {
        warn("revival: readstring_at_offset_pd: %s: lseek(%ld) fails %d : %s", filename, offset, errno, strerror(errno));
        close(fd);
        return (char*) -1;
    }
    char* s = readstring(fd);
    close(fd);
    return s;
}

char* readstring_from_core_at_vaddr_pd(const char* filename, uint64_t addr) {
    ELFFile elf(filename);
    if (!elf.is_valid()) {
        error("revival: readstring_from_core_at_vaddr_pd: %s invalid", filename);
        return nullptr;
    } else {
        return elf.readstring_at_address(addr);
    }
}

bool mem_canwrite_pd(void* vaddr, size_t length) {
    return true;
}

bool can_lazycopy_pd(void* addr) {
    return true;
}

void* do_mmap_pd(void* addr, size_t length, const char* filename, int fd, size_t offset, int prot) {
    // Parameters given should simply work for a regular Linux core file.
    // Failure with EINVAL is expected on a Linux gcore (gdb) due to unaligned file offsets.
    //
    // MAP_FIXED_NOREPLACE could offer automatic conflict detection, but may cause more retries, and would
    // need to permit replacing when we intentionally map data from a core over that of a loaded shared library.
    int flags = MAP_PRIVATE | MAP_FIXED;
    void* e = mmap(addr, length, prot, flags, fd, offset);
    if (e == (void*) -1L) {
        warn("do_mmap_pd: mmap(%p, %zu, %d, %d, %d, file offset 0x%lx) failed: errno = %d: %s",
            addr, length, prot, flags, fd, offset, errno, strerror(errno));
    }
    return e;
}

void* do_map_allocate_pd(void* vaddr, size_t length, int prot, bool guard) {
    if (guard) {
        prot = PROT_NONE;
    }
    int flags = MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED | MAP_NORESERVE;
    void* h = mmap(vaddr, length, prot, flags, -1, 0);
    logd("do_map_allocate: mmap(%p, %zu, %d, %d, -1, 0) returns: %p", vaddr, length, prot, flags, h);
    if (h == (void*) -1) {
        warn("do_map_allocate: mmap(%p, %zu, %d, %d, -1, 0) failed: returns: %p: errno = %d: %s",
             vaddr, length, prot, flags, h, errno, strerror(errno));
    }
    return h;
}

void* symbol_dynamiclookup_pd(void* h, const char* str) {
    void* s = dlsym(RTLD_NEXT, str);
    logd("symbol_dynamiclookup: %s = %p", str, s);
    if (s == 0) {
        if (logLevel >= LOG_VERBOSE) {
            warn("dlsym: %s", dlerror());
        }
        return (void*) -1;
    }
    return s;
}

/**
 * Signal handler.
 * Catch errors and do mapping of writable areas on demand.
 */
void handler(int sig, siginfo_t* info, void* ucontext) {
    void* addr = (void*) info->si_addr;
    logv("revival: handler: sig = %d for address %p", sig, addr);
    if (addr == nullptr) {
        warn("handler: null address");
        abort();
    }

    // Catch access to areas that need copying in:
    std::list<Segment>::iterator iter;
    for (iter = delayedCopySegments.begin(); iter != delayedCopySegments.end(); iter++) {
        if (iter->contains((uint64_t) addr)) {
            logv("revival: Delayed Copy Segment: si_addr = %p found in segment %p", addr, iter->vaddr);
            // Set mapping permissions and copy data now:
            int e = mprotect(iter->vaddr, iter->length, PROT_READ | PROT_WRITE | PROT_EXEC);
            if (e < 0) {
                error("revival: mprotect failed: %d", e);
            }
            if (revival_mapping_docopy(core_filename, iter->vaddr, iter->length, iter->file_offset) == 0) {
                return;
            } else {
                warn("revival: Delayed Copy Segment: si_addr = %p in segment %p: copy failed.", addr, iter->vaddr);
                break;
            }
        }
    }
    if (logLevel >= LOG_DEBUG) {
        warn("revival: handler: si_addr = %p : not handled.", addr);
        warn("(bad address: %p)", addr);
        diagWait();
        abort();
    } else {
        error("(bad address: %p)", addr);
    }
}

void install_handler_pd() {
    struct sigaction sa, old_sa;
    sigfillset(&sa.sa_mask);
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO|SA_RESTART;
    int e = sigaction(SIGSEGV, &sa, &old_sa);
    if (e) {
        warn("sigaction SIGSEGV: %d", e);
    }
    e = sigaction(SIGBUS, &sa, &old_sa);
    if (e) {
        warn("sigaction SIGBUS: %d", e);
    }
}

void* load_sharedobject_pd(const char* name, void* vaddr) {
    void* actual = nullptr;
    void* h = dlopen(name, RTLD_NOW | RTLD_GLOBAL);
    if (!h) {
        warn("load_sharedobject_pd: dlopen failed: %s: %s", name, dlerror());
        return (void*) -1;
    }
    actual = base_address_for_sharedobject_live(h);
    if (actual != (void*) 0 && actual != vaddr) {
        warn("load_sharedobject_pd: %s: load at address 0x%p != requested 0x%p.", name, actual, vaddr);
        // Wrong address:
        // Most likely, Address Space Layout Randomisation has given us an inhospitable layout,
        // e.g. libc where we want to have libjvm.
        // Trying dlclose and forcing retry is not successful.
        // Terminate, for calling process to retry:
        exitForRetry();
    }
    return h;
}

#define NANOS_PER_SECOND 1000000000

// Set value to be returned by interposed clock_gettime in revival support library (preloaded).
void clock_fixup_pd(struct revival_data* rdata) {
    void (*func)(unsigned long long) = (void(*)(unsigned long long)) dlsym(RTLD_NEXT, "set_revival_time_ns");
    if (func != nullptr) {
        double lifetime_s = 0;
        if (rdata->error_time > 0) {
            logv("revive_image: using JVM first error time"); // ...which is better than relying on core file timestamp.
            lifetime_s = rdata->error_time;
        } else {
            logv("revive_image: using core timestamp");
            if (core_timestamp == 0) {
                warn("core timestamp not found in revival cache data");
            } else {
                lifetime_s = core_timestamp - rdata->initial_time_date;
            }
        }
        if (lifetime_s != 0) {
            func((lifetime_s * NANOS_PER_SECOND) + (rdata->initial_time_count));
        }
    } else {
        // Function lookup failed, e.g. revivalhelper invoked directly without preload.
        logv("set_revival_time_ns: symbol lookup failed.");
    }
}

bool copy_file_pd(const char* srcfile, const char* destfile) {
    bool result = false;
    ssize_t count;
    ssize_t e;
    int fd_src = -1;
    int fd_dest = -1;

    fd_src = open(srcfile, O_RDONLY, S_IRUSR);
    if (fd_src < 0) {
        warn("Cannot open source file %s: %s", srcfile, strerror(errno));
        goto out;
    }
    fd_dest = open(destfile, O_CREAT | O_WRONLY | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd_dest < 0) {
        close(fd_src);
        warn("Cannot open destination file %s: %s", destfile, strerror(errno));
        goto out;
    }
    count = (ssize_t) file_size(srcfile);
    e = sendfile(fd_dest, fd_src, 0, count);
    if (e != count) {
        warn("copy_file_pd: requested copy %ld bytes: got %s", count, strerror(errno));
    } else {
        result = true;
    }
out:
    if (fd_src >= 0) {
        close(fd_src);
    }
    if (fd_dest >= 0) {
        close(fd_dest);
    }
    return result;
}

int relocate_sharedlib_pd(const char* filename, const uint64_t address) {
    ELFFile lib(filename, nullptr, true);
    if (lib.is_sharedlib()) {
        logv("Relocate %s to 0x%lx", filename, address);
        lib.relocate(address /* assume library currently has zero base address */);
        logv("Relocate done");
    }
    return 0;
}

void write_mem_mappings(ELFFile& core, int mappings_fd) {
    core.write_mem_mappings(mappings_fd);
}


const int N_JVM_SYMS = 2;
const char* JVM_SYMS[N_JVM_SYMS] = {
    SYM_REVIVE_VM, SYM_VM_RELEASE
};

void write_symbols(int symbols_fd, const char* symbols[], int count, const char* revival_dirname) {
    char buf[PATH_MAX];
    memset(buf, 0, PATH_MAX);
    snprintf(buf, PATH_MAX - 1, "%s" FILE_SEPARATOR "%s", revival_dirname, JVM_FILENAME);
    ELFFile lib_copy(buf);
    lib_copy.write_symbols(symbols_fd, symbols, count);
}

int open_for_read(const char* filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        warn("Cannot open %s: %s", filename, strerror(errno));
        return -1;
    }
    return fd;
}

int open_for_read_and_write(const char* filename) {
    int fd = open(filename, O_RDWR);
    if (fd < 0) {
        warn("Cannot open %s: %s", filename, strerror(errno));
        return -1;
    }
    return fd;
}

bool create_directory_pd(char* dirname) {
    return mkdir(dirname, S_IRUSR | S_IWUSR | S_IXUSR) == 0;
}

void write_sharedlib_mapping(int mappings_fd, const char* filename, void* address) {
        ELFFile elf(filename);
        if (!elf.is_sharedlib()) {
            return;
        }
        char buf[BUFLEN];
        const char* checksum = "0";
        snprintf(buf, BUFLEN - 1, "L %s %llx %s\n", basename((char*) filename), (unsigned long long) address, checksum);
        write0(mappings_fd, buf);
}

void write_sharedlib_mappings(ELFFile& core, int mappings_fd) {
    logv("write_sharedlib_mappings");

    if (!allLibraries) {
        Segment* jvm_mapping = core.get_file_mapping(JVM_FILENAME);
        write_sharedlib_mapping(mappings_fd, jvm_mapping->name, jvm_mapping->vaddr);
    } else {
        std::list<Segment> libs = core.get_sharedlib_mappings();
        std::list<Segment>::iterator iter;
        for (iter = libs.begin(); iter != libs.end(); iter++) {
            write_sharedlib_mapping(mappings_fd, iter->name, iter->vaddr);
        }
    }
}

void copy_and_relocate(const char* srcfile, const char* destdir, uint64_t address) {
    char copy_path[PATH_MAX];
    char relocate_path[PATH_MAX];

    ELFFile elf(srcfile);
    if (!elf.is_sharedlib()) {
        warn("copy_and_relocate: not an ELF sharedlib: %s", srcfile);
        return;
    }
    memset(copy_path, 0, PATH_MAX);
    memset(relocate_path, 0, PATH_MAX);

    const char* basefilename = strrchr(srcfile, '/');
    if (!basefilename) {
        error("copy_and_relocate: source file should be in a directory");
    }
    snprintf(copy_path, PATH_MAX - 1, "%s" FILE_SEPARATOR "%s", destdir, basefilename + 1);
    logv("Copying %s to %s", srcfile, copy_path);
    if (!copy_file_pd(srcfile, copy_path)) {
        return;
    }
    memcpy(relocate_path, copy_path, PATH_MAX - 1);

    // Copied file will be modified, keep a duplicate of the original:
    snprintf(copy_path, PATH_MAX - 1, "%s" FILE_SEPARATOR "%s.orig", destdir, basefilename + 1);
    logv("Copying %s to %s", srcfile, copy_path);
    if (!copy_file_pd(srcfile, copy_path)) {
        return;
    }

    // Copy .debuginfo if present:
    char debuginfo_path[PATH_MAX];
    char debuginfo_copy_path[PATH_MAX];
    snprintf(debuginfo_path, PATH_MAX - 1, "%s", srcfile);
    char* p = strstr(debuginfo_path, ".so");
    if (p != nullptr) {
        snprintf(p, PATH_MAX - 1, ".debuginfo"); // Append to debuginfo_path in place of .so
        if (file_exists_pd(debuginfo_path)) {
            char basefile_no_ext[20];
            strncpy(basefile_no_ext, basefilename, 19);
            p = strstr(basefile_no_ext, ".");
            if (p != nullptr) {
                *p = 0; // terminate on the . and will append .debuginfo
            }
            snprintf(debuginfo_copy_path, PATH_MAX - 1, "%s" FILE_SEPARATOR "%s.debuginfo", destdir, basefile_no_ext);
            logv("Copying debuginfo %s to %s", debuginfo_path, debuginfo_copy_path);
            copy_file_pd(debuginfo_path, debuginfo_copy_path);
        }
    }

    // Relocate the copy: address of 0 will avoid any relocation.
    if (address != 0) {
        relocate_sharedlib_pd(relocate_path, address);
    }
}

void copy_and_relocate(ELFFile& core, const char* destdir) {
    if (!allLibraries) {
        Segment* jvm_mapping = core.get_file_mapping(JVM_FILENAME);
        copy_and_relocate(jvm_mapping->name, destdir, (uint64_t) jvm_mapping->vaddr);
    } else {
        std::list<Segment> libs = core.get_sharedlib_mappings();
        std::list<Segment>::iterator iter;
        for (iter = libs.begin(); iter != libs.end(); iter++) {
            copy_and_relocate(iter->name, destdir, (uint64_t) iter->vaddr);
        }
    }
}

int create_revival_cache_pd(const char* corename, const char* revival_dirname, const char* libdirs) {
    logv("create_revival_cache_pd");

    ELFFile core(corename, libdirs);
    if  (!core.is_core()) {
        error("Not a core file: %s", corename);
    }

    // Find JVM and its load address from core.
    Segment* jvm_mapping = core.get_file_mapping(JVM_FILENAME);
    if (jvm_mapping == nullptr) {
        warn("JVM library from core not found.");
        error("For cores from other systems, or if JDK at path in core has changed, use -L to specify JVM location.");
    }
    logv("JVM = '%s'", jvm_mapping->name);
    logv("JVM addr = %p", jvm_mapping->vaddr);
    if (!file_exists_pd(jvm_mapping->name)) {
        error("No file for JVM '%s'", jvm_mapping->name);
    }

    // Create mappings file:
    int mappings_fd = mappings_file_create(revival_dirname, corename);
    if (mappings_fd < 0) {
        error("Failed to create mappings file.");
    }
    // Write mappings file:
    write_sharedlib_mappings(core, mappings_fd);
    write_mem_mappings(core, mappings_fd);
    close(mappings_fd);

    // Copy jvm/libraries into core.revival dir
    copy_and_relocate(core, revival_dirname);

    // Create symbols file
    int symbols_fd = symbols_file_create(revival_dirname);
    if (symbols_fd < 0) {
        error("Failed to create symbols file");
    }
    logv("Write symbols");
    write_symbols(symbols_fd, JVM_SYMS, N_JVM_SYMS, revival_dirname);
    close(symbols_fd);
    logv("Write symbols done");
    return 0;
}

