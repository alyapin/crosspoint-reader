#pragma once

#include <fcntl.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifndef O_WRITE
#define O_WRITE O_WRONLY
#endif

using oflag_t = int;

struct FileEntry {
  std::vector<uint8_t> bytes;
  int seeks = 0;
};

// In-memory file: a handle onto one entry of HalStorage::files.
class HalFile {
  friend class HalStorage;

 public:
  explicit operator bool() const { return data != nullptr; }
  size_t fileSize() const { return data ? data->bytes.size() : 0; }
  size_t position() const { return pos; }
  bool seekSet(size_t offset) {
    if (!data || offset > data->bytes.size()) return false;
    data->seeks++;
    pos = offset;
    return true;
  }
  int read() { return data && pos < data->bytes.size() ? data->bytes[pos++] : -1; }
  int read(void* dst, size_t len) {
    if (!data) return -1;
    const size_t count = std::min(len, data->bytes.size() - pos);
    std::memcpy(dst, data->bytes.data() + pos, count);
    pos += count;
    return static_cast<int>(count);
  }
  size_t write(const void* src, size_t len) {
    if (!data) return 0;
    if (pos + len > data->bytes.size()) data->bytes.resize(pos + len);
    std::memcpy(data->bytes.data() + pos, src, len);
    pos += len;
    return len;
  }
  bool close() {
    data.reset();
    pos = 0;
    return true;
  }

 private:
  std::shared_ptr<FileEntry> data;
  size_t pos = 0;
};

class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage instance;
    return instance;
  }

  bool exists(const char* path) const { return files.count(path) != 0; }
  bool openFileForRead(const char*, const std::string& path, HalFile& file) {
    const auto it = files.find(path);
    if (it == files.end()) return false;
    file.data = it->second;
    file.pos = 0;
    return true;
  }
  bool openFileForWrite(const char*, const std::string& path, HalFile& file) {
    file.data = files[path] = std::make_shared<FileEntry>();
    file.pos = 0;
    return true;
  }
  HalFile open(const char* path, oflag_t) {
    HalFile file;
    openFileForWrite("", path, file);
    return file;
  }
  bool remove(const char* path) { return files.erase(path) != 0; }

  void put(const std::string& path, const std::string& bytes) {
    files[path] = std::make_shared<FileEntry>(FileEntry{{bytes.begin(), bytes.end()}});
  }
  void clear() { files.clear(); }
  int seeks(const std::string& path) const { return files.at(path)->seeks; }

 private:
  std::map<std::string, std::shared_ptr<FileEntry>> files;
};

#define Storage HalStorage::getInstance()
