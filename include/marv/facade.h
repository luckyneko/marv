/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/pool.h"

namespace marv
{
	// --- Process-global default Pool + free-function facade -------------------
	//
	// The convenience layer for single-binary use and tests: a settable global
	// Pool plus alloc/dealloc/realloc that forward to it. Kept out of pool.h so
	// the Pool class header has no dependency on a global; allocator.h pulls
	// this in for its default-pool fallback, and marv.h re-exports it.
	//
	// SINGLE-DSO ONLY: under static linking this global is duplicated per DSO,
	// so it must not be used as a shared allocation backbone across library
	// boundaries — pass an explicit Pool& for that (see CLAUDE.md "cross-DSO
	// contract"). The setter is unsynchronised: set it once at startup, before
	// concurrent use.

	// The default Pool: a process-wide instance lazily created on first use,
	// unless overridden by setDefaultPool.
	Pool* defaultPool();

	// Override the default Pool (nullptr restores the built-in instance).
	void setDefaultPool(Pool* pool);

	// Allocate / free / resize through the default Pool.
	void* alloc(size_t size, size_t align = DefaultAlign);
	void dealloc(void* ptr);
	void* realloc(void* ptr, size_t newSize);
} // namespace marv
