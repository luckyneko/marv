/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  OPT-IN global operator new/delete override.
 *
 *  Linking this translation unit installs marv as the process-wide allocator:
 *  every operator new/delete routes through marv::defaultPool(). It is NOT part
 *  of the marv library — link the `marv_global_new` target (or add this source/
 *  object to your executable) to opt in. SINGLE-DSO / single-binary only (see
 *  CLAUDE.md "cross-DSO contract"); point defaultPool() at the pool you want via
 *  marv::setDefaultPool() early in startup.
 *
 *  Why this is safe (no reentrancy guard / no pointer tagging needed):
 *    - The Pool never itself calls operator new — its bookkeeping is malloc-
 *      backed (details/raw_allocator.h) — so neither the default Pool's lazy
 *      construction nor its growth recurses back into this override.
 *    - The default Pool is immortal (src/marv.cpp), so shutdown-time frees stay
 *      valid through static destruction.
 *    - Every pointer delete sees was produced here through the Pool, carrying a
 *      marv chunk header, so deallocate() always routes it correctly.
 *
 *  Note: failure throws std::bad_alloc (the nothrow forms return null); the
 *  new_handler retry loop is not implemented (a prototype simplification).
 */

#include "marv/facade.h" // defaultPool() (brings in pool.h)

#include <cstddef>
#include <new>

namespace
{
	void* marvAllocate(std::size_t n, std::size_t align)
	{
		if (n == 0)
			n = 1; // new(0) must return a unique, freeable pointer
		return marv::defaultPool()->allocate(n, align);
	}

	void* marvAllocateNoThrow(std::size_t n, std::size_t align) noexcept
	{
		try
		{
			return marvAllocate(n, align);
		}
		catch (...)
		{
			return nullptr;
		}
	}

	void marvRelease(void* p) noexcept
	{
		if (p != nullptr)
			marv::defaultPool()->deallocate(p);
	}
} // namespace

// --- throwing forms ---------------------------------------------------------
void* operator new(std::size_t n)
{
	void* p = marvAllocate(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
	if (p == nullptr)
		throw std::bad_alloc();
	return p;
}
void* operator new[](std::size_t n)
{
	void* p = marvAllocate(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
	if (p == nullptr)
		throw std::bad_alloc();
	return p;
}
void* operator new(std::size_t n, std::align_val_t a)
{
	void* p = marvAllocate(n, static_cast<std::size_t>(a));
	if (p == nullptr)
		throw std::bad_alloc();
	return p;
}
void* operator new[](std::size_t n, std::align_val_t a)
{
	void* p = marvAllocate(n, static_cast<std::size_t>(a));
	if (p == nullptr)
		throw std::bad_alloc();
	return p;
}

// --- nothrow forms ----------------------------------------------------------
void* operator new(std::size_t n, const std::nothrow_t&) noexcept
{
	return marvAllocateNoThrow(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept
{
	return marvAllocateNoThrow(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept
{
	return marvAllocateNoThrow(n, static_cast<std::size_t>(a));
}
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept
{
	return marvAllocateNoThrow(n, static_cast<std::size_t>(a));
}

// --- delete forms (all route the same; the chunk header carries what we need)-
void operator delete(void* p) noexcept { marvRelease(p); }
void operator delete[](void* p) noexcept { marvRelease(p); }
void operator delete(void* p, std::size_t) noexcept { marvRelease(p); }
void operator delete[](void* p, std::size_t) noexcept { marvRelease(p); }
void operator delete(void* p, std::align_val_t) noexcept { marvRelease(p); }
void operator delete[](void* p, std::align_val_t) noexcept { marvRelease(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { marvRelease(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { marvRelease(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { marvRelease(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { marvRelease(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { marvRelease(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { marvRelease(p); }
