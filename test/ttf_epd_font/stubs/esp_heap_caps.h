#pragma once
// Host stub: the host always has room, so TtfEpdFont's heap gates pass.
#include <cstddef>
#include <cstdint>
constexpr uint32_t MALLOC_CAP_SPIRAM = 2;
constexpr uint32_t MALLOC_CAP_INTERNAL = 4;
constexpr uint32_t MALLOC_CAP_8BIT = 8;
inline size_t heap_caps_get_free_size(uint32_t) { return size_t{64} << 20; }
inline size_t heap_caps_get_largest_free_block(uint32_t) { return size_t{64} << 20; }
