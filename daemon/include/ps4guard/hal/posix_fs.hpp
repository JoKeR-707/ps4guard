#pragma once

#include <string>

namespace ps4guard::posix_fs {

// Ensures all components of `dir_path` exist (like `mkdir -p`).
bool ensure_directory(const std::string& dir_path);

// Reads an entire file into `out_content`. Returns false if missing or unreadable.
bool read_file(const std::string& path, std::string& out_content);

// Crash-safe write: temp file -> write loop -> fsync(file) -> rename -> fsync(parent dir).
// Shared between the Linux host simulator/tests and the Orbis FreeBSD target.
bool atomic_write_file(const std::string& path, const std::string& content);

}  // namespace ps4guard::posix_fs