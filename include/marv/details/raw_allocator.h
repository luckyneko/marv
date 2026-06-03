/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include <cstddef>
#include <cstdlib>
#include <new>

namespace marv
{
	namespace details
	{
		// A stateless std::allocator backed directly by malloc/free. The Pool
		// uses it for its own bookkeeping (bucket list, page lists, the tracking
		// map) so the Pool NEVER calls global operator new — which is what makes
		// it safe to install as the global operator new/delete (src/global_new
		// .cpp): otherwise the Pool's internal growth would recurse back into
		// the override, including during the default Pool's own construction.
		template <typename T>
		struct RawAllocator
		{
			using value_type = T;

			RawAllocator() noexcept = default;
			template <typename U>
			RawAllocator(const RawAllocator<U>&) noexcept {}

			T* allocate(size_t n)
			{
				if (n > (static_cast<size_t>(-1) / sizeof(T)))
					throw std::bad_alloc();
				void* p = std::malloc(n * sizeof(T));
				if (p == nullptr)
					throw std::bad_alloc();
				return static_cast<T*>(p);
			}

			void deallocate(T* p, size_t) noexcept { std::free(p); }

			template <typename U>
			bool operator==(const RawAllocator<U>&) const noexcept { return true; }
			template <typename U>
			bool operator!=(const RawAllocator<U>&) const noexcept { return false; }
		};

		// malloc-backed construct/destroy for single objects (Bucket, Tracker)
		// that must likewise stay off operator new.
		template <typename T, typename... Args>
		T* rawNew(Args&&... args)
		{
			void* mem = std::malloc(sizeof(T));
			if (mem == nullptr)
				throw std::bad_alloc();
			return ::new (mem) T(static_cast<Args&&>(args)...);
		}

		template <typename T>
		void rawDelete(T* ptr) noexcept
		{
			if (ptr != nullptr)
			{
				ptr->~T();
				std::free(ptr);
			}
		}
	} // namespace details
} // namespace marv
