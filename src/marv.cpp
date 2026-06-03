/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/marv.h"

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
		// Lazily-created built-in default; lives until program exit.
		static Pool s_default;
		return &s_default;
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
