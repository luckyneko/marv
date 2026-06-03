/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/facade.h" // Pool (via pool.h) + defaultPool() for the null-pool fallback
#include <cstddef>
#include <deque>
#include <list>
#include <map>
#include <new>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace marv
{
	// A standard-conforming, stateful std::allocator that routes through a
	// marv::Pool. Holding a Pool* (rather than reaching a hidden global) keeps
	// it DSO-agnostic. A null pool resolves to defaultPool() at use time, so a
	// default-constructed Allocator works out of the box for single-binary use.
	//
	// Two allocators are equal when they resolve to the same Pool, so memory
	// from one can be freed through the other (required for container moves).
	//
	// Like any std::allocator, allocate() throws std::bad_alloc on failure —
	// the contract STL containers depend on. This is the interop boundary; the
	// Pool's own API stays exception-free.
	template <typename T>
	class Allocator
	{
	public:
		using value_type = T;

		Allocator() noexcept = default;
		Allocator(Pool* pool) noexcept // implicit: marv::Vector<T> v{&pool}
			: m_pool(pool)
		{
		}

		template <typename U>
		Allocator(const Allocator<U>& other) noexcept
			: m_pool(other.pool())
		{
		}

		inline Pool* pool() const noexcept { return m_pool; }
		inline Pool& effectivePool() const noexcept { return m_pool != nullptr ? *m_pool : *defaultPool(); }

		T* allocate(size_t n)
		{
			if (n > (static_cast<size_t>(-1) / sizeof(T)))
				throw std::bad_alloc();
			void* mem = effectivePool().allocate(n * sizeof(T), alignof(T));
			if (mem == nullptr)
				throw std::bad_alloc();
			return static_cast<T*>(mem);
		}

		void deallocate(T* ptr, size_t /*n*/) noexcept
		{
			effectivePool().deallocate(ptr);
		}

		template <typename U>
		inline bool operator==(const Allocator<U>& rhs) const noexcept
		{
			return &effectivePool() == &rhs.effectivePool();
		}
		template <typename U>
		inline bool operator!=(const Allocator<U>& rhs) const noexcept
		{
			return !(*this == rhs);
		}

	private:
		Pool* m_pool = nullptr;
	};

	// Container aliases that route through marv. Default-constructed instances
	// use the default Pool; pass an Allocator<T>(&pool) to bind a specific one.
	template <typename T>
	using Vector = std::vector<T, Allocator<T>>;

	template <typename T>
	using List = std::list<T, Allocator<T>>;

	template <typename T>
	using Deque = std::deque<T, Allocator<T>>;

	using String = std::basic_string<char, std::char_traits<char>, Allocator<char>>;

	template <typename K, typename V, typename Compare = std::less<K>>
	using Map = std::map<K, V, Compare, Allocator<std::pair<const K, V>>>;

	template <typename T, typename Compare = std::less<T>>
	using Set = std::set<T, Compare, Allocator<T>>;

	template <typename K, typename V, typename Hash = std::hash<K>, typename Eq = std::equal_to<K>>
	using UnorderedMap = std::unordered_map<K, V, Hash, Eq, Allocator<std::pair<const K, V>>>;

	template <typename T, typename Hash = std::hash<T>, typename Eq = std::equal_to<T>>
	using UnorderedSet = std::unordered_set<T, Hash, Eq, Allocator<T>>;
} // namespace marv
