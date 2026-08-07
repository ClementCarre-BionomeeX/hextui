#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

// How the whole-file algorithms (diff, minimap, hashing) reach the bytes.
//
// Passing a callback rather than a Buffer keeps them free of the windowing and
// the mutex, and lets the tests drive them from a vector. Reads `n` bytes at
// `offset` into `dst` and returns how many were actually available -- a short
// read means the end of the file, never an error.
using BlockReader = std::function<size_t(size_t offset, uint8_t *dst, size_t n)>;
