/*
 * Copyright (c) 2003, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "cds/aotClassLocation.hpp"
#include "cds/aotHeap.hpp"
#include "cds/aotLogging.hpp"
#include "cds/aotMetaspace.hpp"
#include "cds/aotSystemDictionary.hpp"
#include "cds/archiveBuilder.hpp"
#include "cds/cdsConfig.hpp"
#include "cds/dynamicArchive.hpp"
#include "cds/filemap.hpp"
#include "cds/serializeClosure.hpp"
#include "classfile/classFileStream.hpp"
#include "classfile/classLoader.hpp"
#include "classfile/classLoaderData.hpp"
#include "classfile/javaStackTraceClasses.hpp"
#include "logging/log.hpp"
#include "logging/logStream.hpp"
#include "memory/metadataFactory.hpp"
#include "memory/metaspaceClosure.hpp"
#include "memory/resourceArea.hpp"
#include "oops/array.hpp"
#include "oops/klass.inline.hpp"
#include "oops/objArrayKlass.hpp"
#include "runtime/arguments.hpp"
#include "runtime/handles.inline.hpp"
#include "utilities/classpathStream.hpp"
#include "utilities/formatBuffer.hpp"
#include "utilities/resizableHashTable.hpp"
#include "utilities/stringUtils.hpp"

#include <errno.h>
#include <sys/stat.h>

static char* _boot_classpath = nullptr;

Array<ClassPathZipEntry*>* AOTClassLocationConfig::_dumptime_jar_files = nullptr;
AOTClassLocationConfig* AOTClassLocationConfig::_dumptime_instance = nullptr;
const AOTClassLocationConfig* AOTClassLocationConfig::_runtime_instance = nullptr;
AOTClassLocationConfig::RuntimePathInfo AOTClassLocationConfig::_runtime_path_info = { false, nullptr, 0 };

// A ClassLocationStream represents a list of code locations, which can be iterated using
// start() and has_next().
class ClassLocationStream {
protected:
  GrowableArray<const char*> _array;
  int _current;

  // Add one path to this stream.
  void add_one_path(const char* path) {
    _array.append(path);
  }

  // Add all paths specified in cp; cp must be from -classpath or -Xbootclasspath/a.
  void add_paths_in_classpath(const char* cp) {
    ClasspathStream cp_stream(cp);
    while (cp_stream.has_next()) {
      add_one_path(cp_stream.get_next());
    }
  }

public:
  ClassLocationStream() : _array(), _current(0) {}

  void print(outputStream* st) const {
    const char* sep = "";
    for (int i = 0; i < _array.length(); i++) {
      st->print("%s%s", sep, _array.at(i));
      sep = os::path_separator();
    }
  }

  void add(ClassLocationStream& css) {
    for (css.start(); css.has_next();) {
      add_one_path(css.get_next());
    }
  }

  // Iteration
  void start() { _current = 0; }
  bool has_next() const { return _current < _array.length(); }
  const char* get_next() {
    return _array.at(_current++);
  }

  int current() const { return _current; }
  bool is_empty() const { return _array.length() == 0; }
  int size() const { return _array.length(); }
};

class BootCpClassLocationStream : public ClassLocationStream {
public:
  BootCpClassLocationStream() : ClassLocationStream() {
    assert(_boot_classpath, "must have been initialized");
    for (const char* bootcp = _boot_classpath; *bootcp != '\0'; ++bootcp) {
      if (*bootcp == *os::path_separator()) {
        // Note: this skips the very first element of _boot_classpath ($JAVA_HOME/lib/modules)
        // which is not handled by AllClassLocationStreams.
        ++bootcp;
        add_paths_in_classpath(bootcp);
        break;
      }
    }
  }
};

class AppCpClassLocationStream : public ClassLocationStream {
public:
  AppCpClassLocationStream() : ClassLocationStream() {
    const char* appcp = Arguments::get_appclasspath();
    if (strcmp(appcp, ".") == 0) {
      appcp = "";
    }
    add_paths_in_classpath(appcp);
  }
};

class ModulePathClassLocationStream : public ClassLocationStream {
  bool _has_non_jar_modules;
public:
  ModulePathClassLocationStream();
  bool has_non_jar_modules() { return _has_non_jar_modules; }
};

// AllClassLocationStreams is used to iterate over all the code locations that
// are available to the application from -Xbootclasspath, -classpath and --module-path.
// When creating an AOT cache, we store the contents from AllClassLocationStreams
// into an array of AOTClassLocations. See AOTClassLocationConfig::dumptime_init_helper().
// When loading the AOT cache in a production run, we compare the contents of the
// stored AOTClassLocations against the current AllClassLocationStreams to determine whether
// the AOT cache is compatible with the current JVM. See AOTClassLocationConfig::validate().
class AllClassLocationStreams {
  BootCpClassLocationStream _boot_cp;          // Specified by -Xbootclasspath/a
  AppCpClassLocationStream _app_cp;            // Specified by -classpath
  ModulePathClassLocationStream _module_path;  // Specified by --module-path
  ClassLocationStream _boot_and_app_cp;        // Convenience for iterating over both _boot and _app
public:
  BootCpClassLocationStream& boot_cp()             { return _boot_cp; }
  AppCpClassLocationStream& app_cp()               { return _app_cp; }
  ModulePathClassLocationStream& module_path()     { return _module_path; }
  ClassLocationStream& boot_and_app_cp()           { return _boot_and_app_cp; }

  AllClassLocationStreams() : _boot_cp(), _app_cp(), _module_path(), _boot_and_app_cp() {
    _boot_and_app_cp.add(_boot_cp);
    _boot_and_app_cp.add(_app_cp);
  }
};

static bool has_jar_suffix(const char* filename) {
  // In jdk.internal.module.ModulePath.readModule(), it checks for the ".jar" suffix.
  // Performing the same check here.
  const char* dot = strrchr(filename, '.');
  if (dot != nullptr && strcmp(dot + 1, "jar") == 0) {
    return true;
  }
  return false;
}

static int compare_module_path_by_name(const char** p1, const char** p2) {
  return strcmp(*p1, *p2);
}

ModulePathClassLocationStream::ModulePathClassLocationStream() : ClassLocationStream(), _has_non_jar_modules(false) {
  // Note: for handling of --module-path, see
  //   https://openjdk.org/jeps/261#Module-paths
  //   https://docs.oracle.com/en/java/javase/23/docs/api/java.base/java/lang/module/ModuleFinder.html#of(java.nio.file.Path...)

  const char* jdk_module_path = Arguments::get_property("jdk.module.path");
  if (jdk_module_path == nullptr) {
    return;
  }

  ClasspathStream cp_stream(jdk_module_path);
  while (cp_stream.has_next()) {
    const char* path = cp_stream.get_next();
    DIR* dirp = os::opendir(path);
    if (dirp != nullptr) {
      // Is a directory
      struct dirent* dentry;
      bool found_jar = false;
      while ((dentry = os::readdir(dirp)) != nullptr) {
        const char* file_name = dentry->d_name;
        if (has_jar_suffix(file_name)) {
          size_t full_name_len = strlen(path) + strlen(file_name) + strlen(os::file_separator()) + 1;
          char* full_name = NEW_RESOURCE_ARRAY(char, full_name_len);
          int n = os::snprintf(full_name, full_name_len, "%s%s%s", path, os::file_separator(), file_name);
          assert((size_t)n == full_name_len - 1, "Unexpected number of characters in string");
          add_one_path(full_name);
          found_jar = true;
        } else if (strcmp(file_name, ".") != 0 && strcmp(file_name, "..") != 0) {
          // Found some non jar entries
          _has_non_jar_modules = true;
          log_info(class, path)("Found non-JAR path: '%s%s%s'", path, os::file_separator(), file_name);
        }
      }
      if (!found_jar) {
        log_info(class, path)("Found exploded module path: '%s'", path);
        _has_non_jar_modules = true;
      }
      os::closedir(dirp);
    } else {
      // Not a directory
      if (errno == ENOTDIR) {
        if (has_jar_suffix(path)) {
          log_info(class, path)("Module path points to a single JAR file: '%s'", path);
          add_one_path(path);
        } else {
          log_info(class, path)("Module path points to a single non-JAR file: '%s'", path);
          _has_non_jar_modules = true;
        }
      } else if (errno == ENOENT) {
        log_info(class, path)("Found non-existent module path (ignored): '%s'", path);
      }  else {
        aot_log_error(aot)("Unable to open file %s.", path);
        AOTMetaspace::unrecoverable_loading_error();
      }
    }
  }

  _array.sort(compare_module_path_by_name);
}

AOTClassLocation* AOTClassLocation::allocate(JavaThread* current, const char* path, int index,
                                             Group group, bool from_cpattr, bool is_jrt) {
  size_t path_length = 0;
  size_t manifest_length = 0;
  bool check_time = false;
  time_t timestamp = 0;
  int64_t filesize = 0;
  FileType type = FileType::NORMAL;
  // Do not record the actual path of the jrt, as the entire JDK can be moved to a different
  // directory.
  const char* recorded_path = is_jrt ? "" : path;
  path_length = strlen(recorded_path);

  struct stat st;
  if (os::stat(path, &st) == 0) {
    if ((st.st_mode & S_IFMT) == S_IFDIR) {
      type = FileType::DIR;
    } else {
      timestamp = st.st_mtime;
      filesize = st.st_size;

      // The timestamp of $JAVA_HOME/lib/modules is not checked at runtime.
      check_time = !is_jrt;
    }
  } else if (errno == ENOENT) {
    // We allow the file to not exist, as long as it also doesn't exist during runtime.
    type = FileType::NOT_EXIST;
  } else {
    aot_log_error(aot)("Unable to open file %s.", path);
    AOTMetaspace::unrecoverable_loading_error();
  }

  ResourceMark rm(current);
  char* manifest = nullptr;

  if (!is_jrt && type == FileType::NORMAL) {
    manifest = read_manifest(current, path, manifest_length); // resource allocated
  }

  size_t cs_size = header_size() +
    + path_length + 1 /* nul-terminated */
    + manifest_length + 1; /* nul-terminated */

  AOTClassLocation* cs = (AOTClassLocation*)os::malloc(cs_size, mtClassShared);
  memset(cs, 0, cs_size);
  cs->_path_length = path_length;
  cs->_manifest_length = manifest_length;
  cs->_check_time = check_time;
  cs->_from_cpattr = from_cpattr;
  cs->_timestamp = check_time ? timestamp : 0;
  cs->_filesize = filesize;
  cs->_file_type = type;
  cs->_group = group;
  cs->_index = index;

  strcpy(((char*)cs) + cs->path_offset(), recorded_path);
  if (manifest_length > 0) {
    memcpy(((char*)cs) + cs->manifest_offset(), manifest, manifest_length);
  }
  assert(*(cs->manifest() + cs->manifest_length()) == '\0', "should be nul-terminated");

  const char* multi_release = cs->get_attr("Multi-Release: ");
  if (multi_release != nullptr && strcasecmp(multi_release, "true") == 0) {
    cs->_is_multi_release_jar = true;
  }

  if (strstr(cs->manifest(), "Extension-List:") != nullptr) {
    vm_exit_during_cds_dumping(err_msg("-Xshare:dump does not support Extension-List in JAR manifest: %s", path));
  }

  return cs;
}

char* AOTClassLocation::read_manifest(JavaThread* current, const char* path, size_t& manifest_length) {
  manifest_length = 0;

  struct stat st;
  if (os::stat(path, &st) != 0) {
    return nullptr;
  }

  ClassPathEntry* cpe = ClassLoader::create_class_path_entry(current, path, &st);
  if (cpe == nullptr) {
    // <path> is a file, but not a JAR file
    return nullptr;
  }
  assert(cpe->is_jar_file(), "should not be called with a directory");

  const char* name = "META-INF/MANIFEST.MF";
  char* manifest;
  jint size;
  manifest = (char*) ((ClassPathZipEntry*)cpe)->open_entry(current, name, &size, true);

  if (manifest == nullptr || size <= 0) { // No Manifest
    manifest_length = 0;
  } else {
    manifest_length = (size_t)size;
  }

  delete cpe;
  return manifest;
}

// The result is resource allocated.
char* AOTClassLocation::get_attr(const char* tag) const {
  if (_manifest_length == 0) {
    return nullptr;
  }

  size_t buf_size = _manifest_length + 1;
  char* buf = NEW_RESOURCE_ARRAY(char, buf_size);
  memcpy(buf, manifest(), _manifest_length);
  buf[_manifest_length] = 0; // make sure it's 0-terminated

  // See http://docs.oracle.com/javase/6/docs/technotes/guides/jar/jar.html#JAR%20Manifest
  // Replace all CR/LF and CR with LF
  StringUtils::replace_no_expand(buf, "\r\n", "\n");
  // Remove all new-line continuation (remove all "\n " substrings)
  StringUtils::replace_no_expand(buf, "\n ", "");

  size_t tag_len = strlen(tag);
  char* found = nullptr;
  char* line_start = buf;
  char* end = buf + _manifest_length;

  assert(*end == 0, "must be nul-terminated");

  while (line_start < end) {
    char* line_end = strchr(line_start, '\n');
    if (line_end == nullptr) {
      // JAR spec require the manifest file to be terminated by a new line.
      break;
    }

    if (line_start == line_end) {
      break;
    }

    // Attribute names are case insensitive
    if (strncasecmp(tag, line_start, tag_len) == 0) {
      if (found != nullptr) {
        // Same behavior as jdk/src/share/classes/java/util/jar/Attributes.java
        // If duplicated entries are found, the last one is used.
        log_warning(aot)("Warning: Duplicate name in Manifest: %s.\n"
                         "Ensure that the manifest does not have duplicate entries, and\n"
                         "that blank lines separate individual sections in both your\n"
                         "manifest and in the META-INF/MANIFEST.MF entry in the jar file:\n%s\n", tag, path());
      }
      found = line_start + tag_len;
      assert(found <= line_end, "sanity");
      *line_end = '\0';
    }
    line_start = line_end + 1;
  }

  return found;
}

// The result is resource allocated.
char* AOTClassLocation::get_cpattr() const {
  return get_attr("Class-Path: ");
}

AOTClassLocation* AOTClassLocation::write_to_archive() const {
  AOTClassLocation* archived_copy = (AOTClassLocation*)ArchiveBuilder::ro_region_alloc(total_size());
  memcpy((char*)archived_copy, (char*)this, total_size());
  return archived_copy;
}

const char* AOTClassLocation::file_type_string() const {
  switch (_file_type) {
  case FileType::NORMAL: return "file";
  case FileType::DIR: return "dir";
  case FileType::NOT_EXIST: default: return "not-exist";
  }
}

bool AOTClassLocation::check(const char* runtime_path, bool has_aot_linked_classes) const {
  struct stat st;
  if (os::stat(runtime_path, &st) != 0) {
    if (_file_type != FileType::NOT_EXIST) {
      aot_log_warning(aot)("Required classpath entry does not exist: %s", runtime_path);
      return false;
    }
  } else if ((st.st_mode & S_IFMT) == S_IFDIR) {
    if (_file_type == FileType::NOT_EXIST) {
      aot_log_warning(aot)("'%s' must not exist", runtime_path);
      return false;
    }
    if (_file_type == FileType::NORMAL) {
      aot_log_warning(aot)("'%s' must be a file", runtime_path);
      return false;
    }
    if (!os::dir_is_empty(runtime_path)) {
      aot_log_warning(aot)("directory is not empty: '%s'", runtime_path);
      return false;
    }
  } else {
    if (_file_type == FileType::NOT_EXIST) {
      aot_log_warning(aot)("'%s' must not exist", runtime_path);
      if (has_aot_linked_classes) {
        aot_log_error(aot)("CDS archive has aot-linked classes. It cannot be used because the "
                       "file %s exists", runtime_path);
        return false;
      } else {
        aot_log_warning(aot)("Archived non-system classes are disabled because the "
                         "file %s exists", runtime_path);
        FileMapInfo::static_input_archive()->set_has_platform_or_app_classes(false);
        if (DynamicArchive::is_mapped()) {
          FileMapInfo::dynamic_input_archive()->set_has_platform_or_app_classes(false);
        }
      }
    }
    if (_file_type == FileType::DIR) {
      aot_log_warning(aot)("'%s' must be a directory", runtime_path);
      return false;
    }
    bool size_differs = _filesize != st.st_size;
    bool time_differs = _check_time && (_timestamp != st.st_mtime);
    if (size_differs || time_differs) {
      aot_log_warning(aot)("This file is not the one used while building the %s: '%s'%s%s",
                       CDSConfig::type_of_archive_being_loaded(),
                       runtime_path,
                       time_differs ? ", timestamp has changed" : "",
                       size_differs ? ", size has changed" : "");
      return false;
    }
  }

  log_info(class, path)("ok (file size and timestamp have not changed)");
  return true;
}

// Save a copy of the bootclasspath before it's (potentially) appended to by JVMTI.
// As a result, we will exclude all classes loaded from the bootclasspath(s) of the
// agent(s). Note that we also exclude all app classes loaded from the agent JARs.
void AOTClassLocationConfig::init_boot_classpath() {
  _boot_classpath = os::strdup_check_oom(Arguments::get_boot_class_path(), mtClassShared);
}

inline unsigned cstring_hash(const char* const& s) {
  return java_lang_String::hash_code((const jbyte*)s, checked_cast<int>(strlen(s)));
}

inline bool cstring_equals(const char* const& a, const char* const& b) {
  return strcmp(a, b) == 0;
}

typedef ResizeableHashTable<const char*, int, AnyObj::C_HEAP, MemTag::mtClassShared,
                            &cstring_hash, &cstring_equals> AOTClassLocationIndexHashtableBase;

class AOTClassLocationIndexHashtable: public AOTClassLocationIndexHashtableBase {
public:
  AOTClassLocationIndexHashtable(bool is_named_module) : AOTClassLocationIndexHashtableBase(/*min*/107, /*max*/4049) {
    AOTClassLocationConfig::dumptime_iterate([&] (AOTClassLocation* cl) {
      if (!cl->is_modules_image() && cl->from_module_path() == is_named_module) {
        int i = cl->index();
        assert(i > 0, "module image is always at index 0");
        ResourceMark rm;
        const char* canon_path = ClassLoader::get_canonical_path(cl->path(), JavaThread::current()); // resource allocated
        if (canon_path != nullptr) { // invalid paths are ignored
          const char* canon_path_dup = os::strdup(canon_path, mtClassShared);
          bool created;
          put_if_absent(canon_path_dup, i, &created);
          if (!created) {
            // If the exact same path appears more than once, only the first one is recorded.
            os::free((void*)canon_path_dup);
          }
        }
      }
      return true; // Keep iterating
    });
  }
};

// We need to use two tables as the same pathname can appear in both Group::MODULE_PATH, and
// Group::{BOOT_CLASSPATH,APP_CLASSPATH}. If a class is defined in a named module, we must use
// its index from _named_module_table, and vice versa.
static AOTClassLocationIndexHashtable* _named_module_table = nullptr;     // MODULE_PATH
static AOTClassLocationIndexHashtable* _unnamed_module_table = nullptr;   // BOOT_CLASSPATH + APP_CLASSPATH

int AOTClassLocationConfig::get_path_index_from_table(const char* path, bool is_named_module) {
  assert(CDSConfig::is_dumping_archive(), "");

  // The `ClassFileStream::source` computed by the Java class loader code may not have the exact same
  // output as ClassLoader::get_canonical_path(). E.g., when the source is a directory, the Java
  // code would append a trailing "/" character, while the C code doesn't. To be safe, always
  // canonicalize again with the C code.
  ResourceMark rm;
  const char* canon_path = ClassLoader::get_canonical_path(path, JavaThread::current());
  if (canon_path != nullptr) {
    int* saved = is_named_module ?
      _named_module_table->get(canon_path) : _unnamed_module_table->get(canon_path);
    if (saved != nullptr) {
      return *saved;
    }
  }

  return -1;
}

void AOTClassLocationConfig::dumptime_init(JavaThread* current) {
  assert(CDSConfig::is_dumping_archive(), "");
  _dumptime_instance = NEW_C_HEAP_OBJ(AOTClassLocationConfig, mtClassShared);
  _dumptime_instance->dumptime_init_helper(current);
  if (current->has_pending_exception()) {
    // we can get an exception only when we run out of metaspace, but that
    // shouldn't happen this early in bootstrap.
    java_lang_Throwable::print(current->pending_exception(), tty);
    vm_exit_during_initialization("AOTClassLocationConfig::dumptime_init_helper() failed unexpectedly");
  }

  if (CDSConfig::is_dumping_aot_cache()) {
    // The _max_used_index is normally updated by on_klass_creation()
    // as classes are loaded. During AOT cache assembly, classes from
    // the AOT configuration file are mapped rather than created,
    // so initialize the _max_used_index from the value recorded
    // during training.
    dumptime_update_max_used_index(runtime()->_max_used_index); // Same value as recorded in the training run.
  }

  _named_module_table = new (mtClassShared)AOTClassLocationIndexHashtable(true);
  _unnamed_module_table = new (mtClassShared)AOTClassLocationIndexHashtable(false);
}

void AOTClassLocationConfig::dumptime_init_helper(TRAPS) {
  ResourceMark rm;
  GrowableClassLocationArray tmp_array;
  AllClassLocationStreams all_css;

  AOTClassLocation* jrt = AOTClassLocation::allocate(THREAD, ClassLoader::get_jrt_entry()->name(),
                                               0, Group::MODULES_IMAGE,
                                               /*from_cpattr*/false, /*is_jrt*/true);
  log_info(class, path)("path [%d] = (modules image)", tmp_array.length());
  tmp_array.append(jrt);

  parse(THREAD, tmp_array, all_css.boot_cp(), Group::BOOT_CLASSPATH, /*parse_manifest*/true);
  _boot_classpath_end = tmp_array.length();

  parse(THREAD, tmp_array, all_css.app_cp(), Group::APP_CLASSPATH, /*parse_manifest*/true);
  _app_classpath_end = tmp_array.length();

  parse(THREAD, tmp_array, all_css.module_path(), Group::MODULE_PATH, /*parse_manifest*/false);
  _module_end = tmp_array.length();

  _class_locations =  MetadataFactory::new_array<AOTClassLocation*>(ClassLoaderData::the_null_class_loader_data(),
                                                               tmp_array.length(), CHECK);
  for (int i = 0; i < tmp_array.length(); i++) {
    _class_locations->at_put(i, tmp_array.at(i));
  }

  _dumptime_jar_files = MetadataFactory::new_array<ClassPathZipEntry*>(ClassLoaderData::the_null_class_loader_data(),
                                                                       tmp_array.length(), CHECK);
  for (int i = 1; i < tmp_array.length(); i++) {
    ClassPathZipEntry* jar_file = ClassLoader::create_class_path_zip_entry(tmp_array.at(i)->path());
    _dumptime_jar_files->at_put(i, jar_file); // may be null if the path is not a valid JAR file
  }

  const char* lcp = find_lcp(all_css.boot_and_app_cp(), _dumptime_lcp_len);
  if (_dumptime_lcp_len > 0) {
    log_info(class, path)("Longest common prefix = %s (%zu chars)", lcp, _dumptime_lcp_len);
    os::free((void*)lcp);
  } else {
    assert(_dumptime_lcp_len == 0, "sanity");
    log_info(class, path)("Longest common prefix = <none> (0 chars)");
  }

  _has_non_jar_modules = all_css.module_path().has_non_jar_modules();
  _has_platform_classes = false;
  _has_app_classes = false;
  _max_used_index = 0;
}

const char* AOTClassLocationConfig::get_runtime_path(int path_index, const char* path) const {
  const char* real_path = path;
  if (_runtime_path_info.use_lcp_match && _dumptime_lcp_len > 0 && !class_location_at(path_index)->from_module_path()) {
    // lcp match is not done for module paths
    real_path = AOTClassLocationConfig::substitute(path, _dumptime_lcp_len, _runtime_path_info.runtime_lcp, _runtime_path_info.runtime_lcp_len);
  }
  return real_path;
}

// Find the longest common prefix of two paths, up to max_lcp_len.
// E.g.   p1 = "/a/b/foo"
//        p2 = "/a/b/bar"
//        max_lcp_len = 3
// -> returns 3
static size_t find_lcp_of_two_paths(const char* p1, const char* p2, size_t max_lcp_len) {
  size_t lcp_len = 0;
  char sep = os::file_separator()[0];
  for (size_t i = 0; ; i++) {
    char c1 = *p1++;
    char c2 = *p2++;
    if (c1 == 0 || c2 == 0 || c1 != c2) {
      break;
    }
    if (c1 == sep) {
      lcp_len = i + 1;
      assert(lcp_len <= max_lcp_len, "sanity");
      if (lcp_len == max_lcp_len) {
        break;
      }
    }
  }
  return lcp_len;
}

// cheap-allocated if lcp_len > 0
const char* AOTClassLocationConfig::find_lcp(ClassLocationStream& css, size_t& lcp_len) {
  const char* first_path = nullptr;
  char sep = os::file_separator()[0];

  for (css.start(); css.has_next(); ) {
    const char* path = css.get_next();
    if (first_path == nullptr) {
      first_path = path;
      const char* p = strrchr(first_path, sep);
      if (p == nullptr) {
        lcp_len = 0;
        return "";
      } else {
        lcp_len = p - first_path + 1;
      }
    } else {
      lcp_len = find_lcp_of_two_paths(first_path, path, lcp_len);
      if (lcp_len == 0) {
        return "";
      }
    }
  }

  if (first_path != nullptr && lcp_len > 0) {
    char* lcp = NEW_C_HEAP_ARRAY(char, lcp_len + 1, mtClassShared);
    lcp[0] = 0;
    strncat(lcp, first_path, lcp_len);
    return lcp;
  } else {
    lcp_len = 0;
    return "";
  }
}

void AOTClassLocationConfig::parse(JavaThread* current, GrowableClassLocationArray& tmp_array,
                                   ClassLocationStream& css, Group group, bool parse_manifest) {
  for (css.start(); css.has_next(); ) {
    add_class_location(current, tmp_array, css.get_next(), group, parse_manifest, /*from_cpattr*/false);
  }
}

void AOTClassLocationConfig::add_class_location(JavaThread* current, GrowableClassLocationArray& tmp_array,
                                                const char* path, Group group, bool parse_manifest, bool from_cpattr) {
  AOTClassLocation* cs = AOTClassLocation::allocate(current, path, tmp_array.length(), group, from_cpattr);
  log_info(class, path)("path [%d] = %s%s", tmp_array.length(), path, from_cpattr ? " (from cpattr)" : "");
  tmp_array.append(cs);

  if (!parse_manifest) {
    // parse_manifest is true for -classpath and -Xbootclasspath/a, and false for --module-path.
    return;
  }

  ResourceMark rm;
  char* cp_attr = cs->get_cpattr(); // resource allocated
  if (cp_attr != nullptr && strlen(cp_attr) > 0) {
    //trace_class_path("found Class-Path: ", cp_attr); FIXME

    char sep = os::file_separator()[0];
    const char* dir_name = cs->path();
    const char* dir_tail = strrchr(dir_name, sep);
#ifdef _WINDOWS
    // On Windows, we also support forward slash as the file separator when locating entries in the classpath entry.
    const char* dir_tail2 = strrchr(dir_name, '/');
    if (dir_tail == nullptr) {
      dir_tail = dir_tail2;
    } else if (dir_tail2 != nullptr && dir_tail2 > dir_tail) {
      dir_tail = dir_tail2;
    }
#endif
    int dir_len;
    if (dir_tail == nullptr) {
      dir_len = 0;
    } else {
      dir_len = pointer_delta_as_int(dir_tail, dir_name) + 1;
    }

    // Split the cp_attr by spaces, and add each file
    char* file_start = cp_attr;
    char* end = file_start + strlen(file_start);

    while (file_start < end) {
      char* file_end = strchr(file_start, ' ');
      if (file_end != nullptr) {
        *file_end = 0;
        file_end += 1;
      } else {
        file_end = end;
      }

      size_t name_len = strlen(file_start);
      if (name_len > 0) {
        ResourceMark rm(current);
        char* libname;

        if (strncasecmp(file_start, "file:", 5) == 0) {
          // If the "file:" prefix is present in the attribute, the subsequent
          // path is absolute. Remove this prefix from the path name and use
          // the absolute path rather than appending to the parent directory.
          libname = ClassLoader::uri_to_path(file_start);
        } else {
          size_t libname_len = dir_len + name_len;
          libname = NEW_RESOURCE_ARRAY(char, libname_len + 1);
          int n = os::snprintf(libname, libname_len + 1, "%.*s%s", dir_len, dir_name, file_start);
          assert((size_t)n == libname_len, "Unexpected number of characters in string");
        }

        // Avoid infinite recursion when two JAR files refer to each
        // other via cpattr.
        bool found_duplicate = false;
        for (int i = boot_cp_start_index(); i < tmp_array.length(); i++) {
          if (os::same_files(tmp_array.at(i)->path(), libname)) {
            found_duplicate = true;
            break;
          }
        }
        if (!found_duplicate) {
          add_class_location(current, tmp_array, libname, group, parse_manifest, /*from_cpattr*/true);
        }
      }

      file_start = file_end;
    }
  }
}

const AOTClassLocation* AOTClassLocationConfig::class_location_at(int index) const {
  return _class_locations->at(index);
}

const AOTClassLocation* AOTClassLocationConfig::class_location_not_null(const InstanceKlass* ik) const {
  precond(ik->in_aot_cache());
  int index = to_path_index(ik->aot_class_location_id());
  assert(index >= 0, "must be aot class for built-in loaders");
  return class_location_at(index);
}

int AOTClassLocationConfig::get_path_index(const InstanceKlass* ik) {
  return to_path_index(ik->aot_class_location_id());
}

int AOTClassLocationConfig::get_boot_classpath_index(const InstanceKlass* ik) const {
  int index = to_path_index(ik->aot_class_location_id());
  assert(index >= 0 && index < boot_cp_end_index(), "sanity");
  return index;
}

AOTClassLocationID AOTClassLocationConfig::get_module_location_id(Symbol* location) const {
  if (location->starts_with("jrt:", 4)) {
    assert(class_location_at(0)->is_modules_image(), "sanity");
    return AOTClassLocationID::MODULES_IMAGE;
  }

  if (num_module_paths() == 0) {
    // The archive(s) were created without --module-path option
    return AOTClassLocationID::INVALID;
  }

  if (!location->starts_with("file:", 5)) {
    return AOTClassLocationID::INVALID;
  }

  // skip_uri_protocol was also called during dump time -- see ClassLoaderExt::process_module_table()
  ResourceMark rm;
  const char* file = ClassLoader::uri_to_path(location->as_C_string());
  for (int i = module_path_start_index(); i < module_path_end_index(); i++) {
    const AOTClassLocation* cs = class_location_at(i);
    assert(!cs->has_unnamed_module(), "must be");
    bool same = os::same_files(file, cs->path());
    log_debug(class, path)("get_module_location_id (%d) %s : %s = %s", i,
                           location->as_C_string(), cs->path(), same ? "same" : "different");
    if (same) {
      return to_aot_location_id(i);
    }
  }
  return AOTClassLocationID::INVALID;
}

// We allow non-empty dirs as long as no classes have been loaded from them.
void AOTClassLocationConfig::check_nonempty_dirs() const {
  assert(CDSConfig::is_dumping_archive(), "sanity");

  bool has_nonempty_dir = false;
  dumptime_iterate([&](AOTClassLocation* cs) {
    if (cs->index() > _max_used_index) {
      return false; // stop iterating
    }
    if (cs->is_dir()) {
      if (!os::dir_is_empty(cs->path())) {
        aot_log_error(aot)("Error: non-empty directory '%s'", cs->path());
        has_nonempty_dir = true;
      }
    }
    return true; // keep iterating
  });

  if (has_nonempty_dir) {
    vm_exit_during_cds_dumping("Cannot have non-empty directory in paths", nullptr);
  }
}

// It's possible to use reflection+setAccessible to call into ClassLoader::defineClass() to
// pretend that a dynamically generated class comes from a JAR file in the classpath.
// Detect such classes so that they can be excluded from the archive.
bool AOTClassLocationConfig::is_valid_path_index(int path_index, InstanceKlass* ik) {
  if (1 <= path_index && path_index < length()) {
    ClassPathZipEntry *zip = _dumptime_jar_files->at(path_index);
    if (zip != nullptr) {
      JavaThread* current = JavaThread::current();
      ResourceMark rm(current);
      const char* const class_name = ik->name()->as_C_string();
      const char* const file_name = ClassLoader::file_name_for_class_name(class_name,
                                                                          ik->name()->utf8_length());
      Handle class_loader(current, ik->class_loader());
      const AOTClassLocation* cl = AOTClassLocationConfig::class_location_at(path_index);
      bool found = zip->has_entry(file_name, class_loader, cl->is_multi_release_jar(), current);
      if (current->has_pending_exception()) {
        AOTMetaspace::writing_error(current->pending_exception());
        aot_log_warning(aot)("class %s cannot be archived because an exception was thrown when checking %s",
                             class_name, zip->name());
        current->clear_pending_exception();
        // Treat it as if the zip file didn't contain this class. This means transient OOM would
        // not be catastrophic -- just fewer classes would be cached.
        return false;
      }
      if (!found) {
        aot_log_warning(aot)("class %s cannot be archived because it was not defined from %s as claimed",
                         class_name, zip->name());
        return false;
      }
    }
  }

  return true;
}

// Record the class_location_index and loader type for classes loaded
// by the builtin loaders at dump time.
void AOTClassLocationConfig::on_klass_creation(InstanceKlass* ik, const ClassFileStream* stream,
                                               bool redefined) {
  if (!CDSConfig::is_dumping_archive()) {
    return;
  }

  assert(stream != nullptr, "sanity");
  assert(dumptime_is_ready(), "sanity");
  assert(ClassLoader::has_jrt_entry(), "AOT does not support exploded JDK build");

  if (ik->is_hidden()) {
    record_hidden_class(ik);
    return;
  }

  if (get_path_index(ik) == 0 && ik->defined_by_boot_loader()) {
    return;
  }

  if (!AOTSystemDictionary::is_builtin_loader(ik->class_loader_data())) {
    // A class loaded by a user-defined classloader.
    assert(ik->aot_class_location_id() == AOTClassLocationID::INVALID, "not assigned yet");
    ik->set_aot_class_location_id(AOTClassLocationID::UNREGISTERED);
    AOTSystemDictionary::set_shared_class_misc_info(ik, (ClassFileStream*)stream);
    return;
  }

  int path_index = compute_path_index(ik, stream);
  if (CDSConfig::is_dumping_aot_configuration() || CDSConfig::is_dumping_dynamic_archive()) {
    if (!dumptime()->is_valid_path_index(path_index, ik)) {
      path_index = -1;
    }
  }

  if (log_is_enabled(Debug, aot, path)) {
    ResourceMark rm;
    log_debug(aot, path)("path_index %s = %d", ik->external_name(), path_index);
  }

  update_aot_class_location_id(ik, path_index, redefined);
}

void AOTClassLocationConfig::update_aot_class_location_id(InstanceKlass* ik, int path_index, bool redefined) {
  if (path_index < 0 || path_index > max_jshort) {
    ik->set_aot_class_location_id(AOTClassLocationID::INVALID); // unsupported location
  } else {
    oop loader = ik->class_loader();
    if (SystemDictionary::is_system_class_loader(loader)) {
      dumptime_set_has_app_classes();
    } else if (SystemDictionary::is_platform_class_loader(loader)) {
      dumptime_set_has_platform_classes();
    } else {
      assert(loader == nullptr, "must be");
    }

    dumptime_update_max_used_index(path_index);
    ik->set_aot_class_location_id(to_aot_location_id(path_index));
  }
}

void AOTClassLocationConfig::record_hidden_class(InstanceKlass* ik) {
  assert(ik->is_hidden(), "must be");

  if (ik->defined_by_other_loaders()) {
    // We don't archive hidden classes for non-builtin loaders.
    return;
  }

  if (AOTHeap::is_lambda_proxy_klass(ik)) {
    InstanceKlass* nest_host = ik->nest_host_not_null();
    ik->set_aot_class_location_id(nest_host->aot_class_location_id());
  } else if (AOTHeap::is_lambda_form_klass(ik)) {
    ik->set_aot_class_location_id(to_aot_location_id(0));
  } else {
    // Generated invoker classes.
    if (ik->defined_by_app_loader()) {
      ik->set_aot_class_location_id(to_aot_location_id(dumptime()->app_cp_start_index()));
    } else {
      ik->set_aot_class_location_id(to_aot_location_id(0));
    }
  }
}

int AOTClassLocationConfig::compute_path_index(InstanceKlass* ik, const ClassFileStream* stream) {
  precond(CDSConfig::is_dumping_archive());
  const char* src = stream->source();
  if (src == nullptr) {
    return -1;
  }

  if (stream->from_boot_loader_modules_image() || strncmp(src, "jrt:", 4) == 0) {
    assert(dumptime()->class_location_at(0)->is_modules_image(), "sanity check");
    return 0;
  } else if (!ik->is_hidden() && ik->class_loader() == nullptr
             && ik->name()->starts_with("java/lang/invoke/BoundMethodHandle$Species_")) {
    // This class is dynamically generated by the JDK, but its contents are predictable so we
    // treat it as if it came from the modules image.
    //
    // However, the modules image has no classfile for it, so the classfile data cannot be
    // supplied to a JVMTI ClassFileLoadHook at runtime. Mark it as generated, so that it's
    // not loaded from the archive while the CFLH is enabled; the JDK will generate it again.
    // See AOTSystemDictionary::find_builtin_class().
    ik->set_is_aot_generated_class();
    return 0;
  } else {
    ResourceMark rm;
    const char* path = ClassLoader::uri_to_path(src);
    PackageEntry* pkg_entry = ik->package();
    if ((pkg_entry != nullptr) && !pkg_entry->in_unnamed_module()) {
      // A class in a named module from the --module-path. Note that classes from the modules image
      // are handled above and get an index of 0.
      return get_path_index_from_table(path, /*is_named_module=*/ true);
    } else {
      // A class in an unnamed module
      int i = get_path_index_from_table(path, /*is_named_module=*/ false);
      assert(i != 0, "must not be from module image");
      if (i > 0) {
        AOTClassLocation const* cl = dumptime()->class_location_at(i);
        oop loader = ik->class_loader();
        // null pkg_entry and pkg_entry in an unnamed module implies the class
        // is from the -cp or boot loader append path which consists of -Xbootclasspath/a
        // and jvmti appended entries.
        if ((pkg_entry == nullptr) || (pkg_entry->in_unnamed_module())) {
          if (SystemDictionary::is_system_class_loader(loader) && cl->from_app_classpath()) {
            return i;
          } else if (loader == nullptr && cl->from_boot_classpath()) {
            return i;
          }
        }
      }
    }
  }

  return -1;
}

AOTClassLocationConfig* AOTClassLocationConfig::write_to_archive() const {
  log_locations(CDSConfig::output_archive_path(), /*is_write=*/true);

  Array<AOTClassLocation*>* archived_copy = ArchiveBuilder::new_ro_array<AOTClassLocation*>(_class_locations->length());
  for (int i = 0; i < _class_locations->length(); i++) {
    archived_copy->at_put(i, _class_locations->at(i)->write_to_archive());
    ArchivePtrMarker::mark_pointer((address*)archived_copy->adr_at(i));
  }

  AOTClassLocationConfig* dumped = (AOTClassLocationConfig*)ArchiveBuilder::ro_region_alloc(sizeof(AOTClassLocationConfig));
  memcpy(dumped, this, sizeof(AOTClassLocationConfig));
  dumped->_class_locations = archived_copy;
  ArchivePtrMarker::mark_pointer(&dumped->_class_locations);

  return dumped;
}

bool AOTClassLocationConfig::check_classpaths(bool is_boot_classpath, bool has_aot_linked_classes,
                                              int index_start, int index_end,
                                              ClassLocationStream& runtime_css,
                                              RuntimePathInfo& path_info) const {
  if (index_start >= index_end && runtime_css.is_empty()) { // nothing to check
    return true;
  }

  ResourceMark rm;
  const char* which = is_boot_classpath ? "boot" : "app";
  LogTarget(Info, class, path) lt;
  if (lt.is_enabled()) {
    LogStream ls(lt);
    ls.print("Checking %s classpath from index [%d]", which, index_start);
    ls.print_cr("%s", path_info.use_lcp_match ? " (with longest common prefix substitution)" : "");
    ls.print("- expected : '");
    print_dumptime_classpath(ls, index_start, index_end, path_info.use_lcp_match, _dumptime_lcp_len,
                             path_info.runtime_lcp, path_info.runtime_lcp_len);
    ls.print_cr("'");
    ls.print("- actual   : '");
    runtime_css.print(&ls);
    ls.print_cr("'");
  }

  runtime_css.start();
  for (int i = index_start; i < index_end; i++) {
    ResourceMark rm;
    const AOTClassLocation* cs = class_location_at(i);
    const char* effective_dumptime_path = cs->path();
    if (path_info.use_lcp_match && _dumptime_lcp_len > 0) {
      effective_dumptime_path = substitute(effective_dumptime_path, _dumptime_lcp_len,
                                           path_info.runtime_lcp, path_info.runtime_lcp_len);
    }

    log_info(class, path)("Checking [%d] '%s' %s%s", i, effective_dumptime_path, cs->file_type_string(),
                          cs->from_cpattr() ? " (from JAR manifest ClassPath attribute)" : "");
    if (!cs->from_cpattr() && file_exists(effective_dumptime_path)) {
      if (!runtime_css.has_next()) {
        aot_log_warning(aot)("%s classpath has fewer elements than expected", which);
        return false;
      }
      const char* runtime_path = runtime_css.get_next();
      while (!file_exists(runtime_path) && runtime_css.has_next()) {
        runtime_path = runtime_css.get_next();
      }
      if (!os::same_files(effective_dumptime_path, runtime_path)) {
        aot_log_warning(aot)("The name of %s classpath [%d] does not match: expected '%s', got '%s'",
                         which, runtime_css.current(), effective_dumptime_path, runtime_path);
        return false;
      }
    }

    if (!cs->check(effective_dumptime_path, has_aot_linked_classes)) {
      return false;
    }
  }

  // Check if the runtime boot classpath has more entries than the one stored in the archive and if the app classpath
  // or the module path requires validation.
  if (is_boot_classpath && runtime_css.has_next() && (need_to_check_app_classpath() || num_module_paths() > 0)) {
    // the check passes if all the extra runtime boot classpath entries are non-existent
    if (check_paths_existence(runtime_css)) {
      aot_log_warning(aot)("boot classpath is longer than expected");
      return false;
    }
  }

  return true;
}

bool AOTClassLocationConfig::file_exists(const char* filename) const{
  struct stat st;
  return (os::stat(filename, &st) == 0 && st.st_size > 0);
}

bool AOTClassLocationConfig::check_paths_existence(ClassLocationStream& runtime_css) const {
  bool exist = false;
  while (runtime_css.has_next()) {
    const char* path = runtime_css.get_next();
    if (file_exists(path)) {
      exist = true;
      break;
    }
  }
  return exist;
}

bool AOTClassLocationConfig::check_module_paths(bool has_aot_linked_classes, bool has_full_module_graph,
                                                ModulePathClassLocationStream& runtime_module_css) const {
  const int index_start = module_path_start_index();
  const int index_end = module_path_end_index();
  ResourceMark rm;

  LogTarget(Info, class, path) lt;
  if (lt.is_enabled()) {
    LogStream ls(lt);
    ls.print_cr("Checking module paths from index [%d]", index_start);
    ls.print("- expected : '");
    print_dumptime_classpath(ls, index_start, index_end, false, 0, nullptr, 0);
    ls.print_cr("'");
    ls.print("- actual   : '");
    runtime_module_css.print(&ls);
    ls.print_cr("'");
  }

  // All JAR files in the dumptime module paths must exist and must be unchanged,
  // or else we have a "hard" failure, as we can no longer guarantee that archived
  // classes from the module paths remain unchanged at runtime.
  for (int i = index_start; i < index_end; i++) {
    const AOTClassLocation* cs = class_location_at(i);
    const char* dumptime_path = cs->path();

    assert(!cs->from_cpattr(), "not applicable for module path");
    log_info(class, path)("Checking [%d] '%s' %s", i, dumptime_path, cs->file_type_string());

    if (!cs->check(dumptime_path, has_aot_linked_classes)) {
      return false;
    }
  }

  if (!check_module_paths_exact_match(runtime_module_css)) {
    if (CDSConfig::new_aot_flags_used()) {
      // New AOT workflow requires an exact match for --module-paths.
      return false;
    } else {
      // For classical CDS, we have a "soft" failure if the runtime module paths are
      // not an exact match with the dumptime module paths:
      //   Classes from the module path will not be loaded if they are
      //   rejected by SystemDictionary::is_shared_class_visible().
      if (has_full_module_graph) {
        CDSConfig::disable_full_module_graph();
        AOTMetaspace::report_loading_error("full module graph: disabled because extra module path(s) are specified");
      }

      if (CDSConfig::is_dumping_dynamic_archive() && num_module_paths() > 0) {
        CDSConfig::disable_dumping_dynamic_archive();
        aot_log_warning(aot)("Dynamic archiving is disabled because base layer archive has a different module path");
      }
    }
  }

  return true;
}

bool AOTClassLocationConfig::check_module_paths_exact_match(ModulePathClassLocationStream& runtime_module_css) const {
  if (runtime_module_css.has_non_jar_modules()) {
    AOTMetaspace::report_loading_error("module path contains sub-directories or non-JAR files (incompatible with full module graph)");
    return false;
  }

  const int index_start = module_path_start_index();
  const int index_end = module_path_end_index();

  runtime_module_css.start();
  for (int i = index_start; i < index_end; i++) {
    const AOTClassLocation* cs = class_location_at(i);
    const char* dumptime_path = cs->path();

    if (!runtime_module_css.has_next()) {
      AOTMetaspace::report_loading_error("module path has fewer elements (%d) than expected (%d)", runtime_module_css.size(), num_module_paths());
      return false;
    }
    const char* runtime_path = runtime_module_css.get_next();
    // Both dumptime and runtime module paths are alphabetically sorted, so we just need to
    // compare each element at the same position.
    if (!os::same_files(dumptime_path, runtime_path)) {
      AOTMetaspace::report_loading_error("module path at [%d] is different: expected %s actual %s",
                                         i, dumptime_path, runtime_path);
      return false;
    }
  }

  if (runtime_module_css.has_next()) {
    AOTMetaspace::report_loading_error("module path has more elements (%d) than expected (%d)", runtime_module_css.size(), num_module_paths());
    return false;
  }

  return true;
}

void AOTClassLocationConfig::print_dumptime_classpath(LogStream& ls, int index_start, int index_end,
                                                      bool do_substitute, size_t remove_prefix_len,
                                                      const char* prepend, size_t prepend_len) const {
  const char* sep = "";
  for (int i = index_start; i < index_end; i++) {
    ResourceMark rm;
    const AOTClassLocation* cs = class_location_at(i);
    const char* path = cs->path();
    if (!cs->from_cpattr()) {
      ls.print("%s", sep);
      if (do_substitute) {
        path = substitute(path, remove_prefix_len, prepend, prepend_len);
      }
      ls.print("%s", path);
      sep = os::path_separator();
    }
  }
}

// Returned path is resource-allocated
const char* AOTClassLocationConfig::substitute(const char* path,         // start with this path (which was recorded from dump time)
                                               size_t remove_prefix_len, // remove this number of chars from the beginning
                                               const char* prepend,      // prepend this string
                                               size_t prepend_len) {     // length of the prepended string
  size_t len = strlen(path);
  assert(len > remove_prefix_len, "sanity");
  assert(prepend_len == strlen(prepend), "sanity");
  len -= remove_prefix_len;
  len += prepend_len;

  char* buf = NEW_RESOURCE_ARRAY(char, len + 1);
  int n = os::snprintf(buf, len + 1, "%s%s", prepend, path + remove_prefix_len);
  assert(size_t(n) == len, "sanity");

  return buf;
}

// For performance, we avoid using LCP match if there's at least one
// AOTClassLocation can be matched exactly: this means all other AOTClassLocations must be
// matched exactly.
bool AOTClassLocationConfig::need_lcp_match(AllClassLocationStreams& all_css) const {
  if (app_cp_end_index() == boot_cp_start_index()) {
    // No need to use lcp-match when there are no boot/app paths.
    // TODO: LCP-match not yet supported for modules.
    return false;
  }

  if (need_lcp_match_helper(boot_cp_start_index(), boot_cp_end_index(), all_css.boot_cp()) &&
      need_lcp_match_helper(app_cp_start_index(), app_cp_end_index(), all_css.app_cp())) {
    return true;
  } else {
    return false;
  }
}

bool AOTClassLocationConfig::need_lcp_match_helper(int start, int end, ClassLocationStream& css) const {
  int i = start;
  for (css.start(); i < end && css.has_next(); ) {
    const AOTClassLocation* cs = class_location_at(i++);
    const char* runtime_path = css.get_next();
    if (cs->must_exist() && os::same_files(cs->path(), runtime_path)) {
      // Most likely, we will come to here at the first iteration.
      return false;
    }
  }
  return true;
}

bool AOTClassLocationConfig::validate_helper(const char* cache_filename, bool has_aot_linked_classes,
                                             bool has_full_module_graph, RuntimePathInfo& path_info) const {
  ResourceMark rm;
  AllClassLocationStreams all_css;

  log_locations(cache_filename, /*is_write=*/false);

  if (!check_jrt(has_aot_linked_classes)) {
    return false;
  }

  if (!check_classpaths(has_aot_linked_classes, all_css, path_info)) {
    return false;
  }

  bool status = check_module_paths(has_aot_linked_classes, has_full_module_graph, all_css.module_path());
  log_info(class, path)("Archived module path validation: %s", status ? "passed" : "failed");
  return status;
}

bool AOTClassLocationConfig::check_jrt(bool has_aot_linked_classes) const {
  const char* jrt = ClassLoader::get_jrt_entry()->name();
  log_info(class, path)("Checking [0] (modules image)");
  bool status = class_location_at(0)->check(jrt, has_aot_linked_classes);
  log_info(class, path)("Modules image %s validation: %s", jrt, status ? "passed" : "failed");
  return status;
}

bool AOTClassLocationConfig::check_classpaths(bool has_aot_linked_classes, AllClassLocationStreams& all_css,
                                              RuntimePathInfo& path_info) const {
  path_info.use_lcp_match = need_lcp_match(all_css);
  log_info(class, path)("Longest common prefix substitution in boot/app classpath matching: %s",
                        path_info.use_lcp_match ? "yes" : "no");
  if (path_info.use_lcp_match) {
    path_info.runtime_lcp = find_lcp(all_css.boot_and_app_cp(), path_info.runtime_lcp_len);
    log_info(class, path)("Longest common prefix: %s (%zu chars)", path_info.runtime_lcp, path_info.runtime_lcp_len);
  }

  bool status = check_classpaths(true, has_aot_linked_classes, boot_cp_start_index(),
                                 boot_cp_end_index(), all_css.boot_cp(), path_info);
  log_info(class, path)("Archived boot classpath validation: %s", status ? "passed" : "failed");

  if (status && need_to_check_app_classpath()) {
    status = check_classpaths(false, has_aot_linked_classes, app_cp_start_index(),
                              app_cp_end_index(), all_css.app_cp(), path_info);
    log_info(class, path)("Archived app classpath validation: %s", status ? "passed" : "failed");
  }

  return status;
}

bool AOTClassLocationConfig::validate(const char* cache_filename, bool has_aot_linked_classes, bool has_full_module_graph) const {
  RuntimePathInfo path_info { false, nullptr, 0 };
  if (!validate_helper(cache_filename, has_aot_linked_classes, has_full_module_graph, path_info)) {
    const char* mismatch_msg = "shared class paths mismatch";
    const char* hint_msg = log_is_enabled(Info, class, path) ?
        "" : " (hint: enable -Xlog:class+path=info to diagnose the failure)";
    if (RequireSharedSpaces && !PrintSharedArchiveAndExit) {
      if (CDSConfig::is_dumping_aot_cache()) {
        aot_log_error(aot)("class path and/or module path are not compatible with the "
                       "ones specified when the AOTConfiguration file was recorded%s", hint_msg);
        AOTMetaspace::unrecoverable_writing_error("Unable to use create AOT cache.");
      } else {
        aot_log_error(aot)("%s%s", mismatch_msg, hint_msg);
        AOTMetaspace::unrecoverable_loading_error();
      }
    } else {
      AOTMetaspace::report_loading_error("%s%s", mismatch_msg, hint_msg);
    }

    if (path_info.runtime_lcp_len > 0) {
      os::free((void*)path_info.runtime_lcp);
    }

    return false;
  }

  if (CDSConfig::is_dumping_dynamic_archive()) {
    // Only support dynamic dumping with the usage of the default CDS archive
    // or a simple base archive.
    // If the base layer archive contains additional path component besides
    // the runtime image and the -cp, dynamic dumping is disabled.
    if (num_boot_classpaths() > 0) {
      CDSConfig::disable_dumping_dynamic_archive();
      aot_log_warning(aot)(
        "Dynamic archiving is disabled because base layer archive has appended boot classpath");
    }
  }

  if (_runtime_path_info.runtime_lcp_len > 0) {
    os::free((void*)_runtime_path_info.runtime_lcp);
  }

  _runtime_path_info = path_info;
  _runtime_instance = this;
  return true;
}

void AOTClassLocationConfig::log_locations(const char* cache_filename, bool is_write) const {
  if (log_is_enabled(Info, class, path)) {
    LogStreamHandle(Info, class, path) st;
    st.print_cr("%s classpath(s) %s %s (size = %d)",
                is_write ? "Writing" : "Reading",
                is_write ? "into" : "from",
                cache_filename, class_locations()->length());
    print_on(&st);
  }
}

void AOTClassLocationConfig::print() {
  if (CDSConfig::is_dumping_archive()) {
    tty->print_cr("AOTClassLocationConfig::_dumptime_instance = %p", _dumptime_instance);
    if (_dumptime_instance != nullptr) {
      _dumptime_instance->print_on(tty);
    }
  }
  if (CDSConfig::is_using_archive()) {
    tty->print_cr("AOTClassLocationConfig::_runtime_instance = %p", _runtime_instance);
    if (_runtime_instance != nullptr) {
      _runtime_instance->print_on(tty);
    }
  }
}

void AOTClassLocationConfig::print_on(outputStream* st) const {
  const char* type = "boot";
  int n = class_locations()->length();
  for (int i = 0; i < n; i++) {
    if (i >= boot_cp_end_index()) {
      type = "app";
    }
    if (i >= app_cp_end_index()) {
      type = "module";
    }
    const AOTClassLocation* cs = class_location_at(i);
    const char* path;
    if (i == 0) {
      path = ClassLoader::get_jrt_entry()->name();
    } else {
      path = cs->path();
    }
    st->print_cr("(%-6s) [%d] = %s", type, i, path);
  }
}
