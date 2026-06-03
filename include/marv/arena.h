/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/align.h"
#include "marv/buffer.h"
#include <cassert>
#include <cstdlib>
#include <new>
#include <utility>

namespace marv
{
	// A single-threaded linear (bump) allocator over a fixed Buffer. Each
	// allocate() returns the next suitably-aligned slice; there is no
	// per-allocation free. Reclaim everything at once with reset(), or roll
	// back to a saved point with mark() / rewind(). Out of space → nullptr,
	// leaving the cursor untouched. Move-only: two arenas must never share one
	// buffer's cursor.
	class Arena
	{
	public:
		using Marker = size_t;

		Arena() = default;
		explicit Arena(Buffer buffer, size_t align = DefaultAlign)
			: m_buffer(std::move(buffer))
			, m_align(align)
			, m_offset(0)
		{
			assert(details::bits::isPow2(align));
		}

		Arena(const Arena&) = delete;
		Arena& operator=(const Arena&) = delete;
		Arena(Arena&&) noexcept = default;
		Arena& operator=(Arena&&) noexcept = default;

		inline const Buffer& buffer() const { return m_buffer; }
		inline size_t capacity() const { return m_buffer.size(); }
		inline size_t used() const { return m_offset; }
		inline size_t remaining() const { return m_buffer.size() - m_offset; }

		// Raw allocation of `size` bytes aligned to `align` (a power of two).
		// Returns nullptr on a zero size or when the slice won't fit.
		void* allocate(size_t size, size_t align)
		{
			assert(details::bits::isPow2(align));
			if (size == 0 || m_buffer.data() == nullptr)
				return nullptr;

			const uintptr_t base = reinterpret_cast<uintptr_t>(m_buffer.data());
			const uintptr_t aligned = (base + m_offset + (align - 1)) & ~(uintptr_t(align) - 1);
			const size_t newOffset = (aligned - base) + size;
			if (newOffset > m_buffer.size())
				return nullptr;

			m_offset = newOffset;
			return reinterpret_cast<void*>(aligned);
		}

		inline void* allocate(size_t size) { return allocate(size, m_align); }

		// True if `size` bytes aligned to `align` would currently fit.
		inline bool canAlloc(size_t size, size_t align) const
		{
			if (size == 0 || m_buffer.data() == nullptr)
				return false;
			const uintptr_t base = reinterpret_cast<uintptr_t>(m_buffer.data());
			const uintptr_t aligned = (base + m_offset + (align - 1)) & ~(uintptr_t(align) - 1);
			return (aligned - base) + size <= m_buffer.size();
		}
		inline bool canAlloc(size_t size) const { return canAlloc(size, m_align); }

		// Typed array allocation (uninitialised storage), aligned to alignof(T).
		template <typename T>
		inline T* allocate(size_t count)
		{
			return static_cast<T*>(allocate(sizeof(T) * count, alignof(T)));
		}

		// Allocate and default/args-construct `count` T in place. Returns null
		// (constructing nothing) if the storage won't fit.
		template <typename T, typename... Args>
		T* create(size_t count, Args const&... args)
		{
			T* first = allocate<T>(count);
			if (first != nullptr)
			{
				for (size_t i = 0; i < count; ++i)
					::new (static_cast<void*>(first + i)) T(args...);
			}
			return first;
		}

		// Run destructors for `count` T previously created here. The storage is
		// not individually reclaimed — that happens on reset()/rewind().
		template <typename T>
		void destroy(T* first, size_t count)
		{
			for (size_t i = 0; i < count; ++i)
				(first + i)->~T();
		}

		// Save the current cursor for a later rewind().
		inline Marker mark() const { return m_offset; }

		// Roll the cursor back to a marker from mark() (must not be ahead of
		// the current cursor). Does NOT run destructors — call destroy() first
		// if the rolled-back region held non-trivial objects.
		inline void rewind(Marker marker)
		{
			assert(marker <= m_offset);
			m_offset = marker;
		}

		// Reclaim the whole arena (cursor back to the start).
		inline void reset() { m_offset = 0; }

	private:
		Buffer m_buffer;
		size_t m_align = DefaultAlign;
		size_t m_offset = 0;
	};

	// Convenience: an Arena over a freshly malloc'd, self-freeing buffer of
	// `bytes` bytes. If the allocation fails the arena is empty (every
	// allocate() returns null).
	inline Arena makeArena(size_t bytes, size_t align = DefaultAlign)
	{
		Buffer buffer(static_cast<uint8_t*>(std::malloc(bytes)), bytes,
		              [](uint8_t* p) { std::free(p); });
		return Arena(std::move(buffer), align);
	}
} // namespace marv
