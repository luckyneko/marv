/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/marv.h"

#include <new>

namespace marv
{
	namespace
	{
		// Optional override installed by setDefaultPool. Unsynchronised by
		// contract (single-DSO, set once at startup — see pool.h).
		Pool* g_override = nullptr;
	} // namespace

	Pool* defaultPool()
	{
		if (g_override != nullptr)
			return g_override;
		// Immortal default: constructed once in static storage and never
		// destroyed. This keeps it valid through static destruction at program
		// exit, so the opt-in global new/delete override (src/global_new.cpp)
		// can route shutdown-time frees here without a use-after-free. The
		// placement-new also avoids calling operator new during construction
		// (which the override would otherwise recurse into). The Pool's own
		// bookkeeping is malloc-backed (see raw_allocator.h), so nothing here
		// touches operator new.
		alignas(Pool) static unsigned char s_storage[sizeof(Pool)];
		static Pool* s_default = ::new (static_cast<void*>(s_storage)) Pool();
		return s_default;
	}

	void setDefaultPool(Pool* pool)
	{
		g_override = pool;
	}

	void* alloc(size_t size, size_t align)
	{
		return defaultPool()->allocate(size, align);
	}

	void dealloc(void* ptr)
	{
		defaultPool()->deallocate(ptr);
	}

	void* realloc(void* ptr, size_t newSize)
	{
		return defaultPool()->reallocate(ptr, newSize);
	}
} // namespace marv
