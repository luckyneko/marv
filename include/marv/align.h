/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"
#include "marv/details/bits.h"
#include <cassert>

namespace marv
{
	// Default alignment for marv allocations (cache-line sized).
	constexpr size_t DefaultAlign = 64;

	// Round size up to a multiple of align. align must be a power of two.
	inline size_t alignUp(size_t size, size_t align)
	{
		assert(details::bits::isPow2(align));
		return (size + (align - 1)) & ~(align - 1);
	}

	// True if ptr is aligned to align bytes. align must be a power of two.
	inline bool isAligned(const void* ptr, size_t align)
	{
		assert(details::bits::isPow2(align));
		return (reinterpret_cast<uintptr_t>(ptr) & (align - 1)) == 0;
	}

	// Worst-case bytes needed to fit `size` aligned to `align` from an arbitrary
	// start: reserve up to align-1 of leading slack to reach the first boundary,
	// then round the whole span up to a multiple of align. align must be a power
	// of two.
	inline size_t sizeForAlloc(size_t size, size_t align)
	{
		return alignUp(size + (align - 1), align);
	}

	// Minimum buffer size to place an array of `count` T aligned to `align`.
	template <typename T>
	inline size_t sizeForAlloc(size_t count, size_t align)
	{
		return sizeForAlloc(sizeof(T) * count, align);
	}
} // namespace marv
