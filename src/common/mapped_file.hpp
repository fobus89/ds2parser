#pragma once

// Read-only memory-mapped file. Same MappedFile API on every platform:
//   MappedFile(path), data(), size(), empty(), bytes(), move-only.

#if defined(_WIN32)
#include "mapped_file_windows.hpp"
#else
#include "mapped_file_posix.hpp"
#endif
