/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"
#include "marv/details/raw_allocator.h"
#include "marv/source_location.h"
#include <cstddef>
#include <functional>
#include <mutex>
#include <unordered_map>

namespace marv
{
	namespace details
	{
		// Per-allocation tracking for the debug tiers. A Pool owns one only when
		// the library was compiled at MARV_TRACK_LEVEL >= 2 (it stays null
		// otherwise, so Tier 1 carries zero tracking cost while Pool's layout
		// is unchanged either way — the tier is fixed at library-build time).
		//
		//   Tier 2: records every live allocation with its size and call site.
		//           Detects (and lets the Pool block) double / foreign frees,
		//           and reports each leak's origin on Pool destruction.
		//   Tier 3: additionally fills the slack between the requested size and
		//           the chunk's capacity with a guard pattern and verifies it on
		//           free — catching small write-past-the-end overflows.
		class Tracker
		{
		public:
			void onAllocate(void* ptr, size_t size, size_t capacity, const SourceLocation& loc);

			// Returns false if ptr was not a live allocation (double or foreign
			// free) — already logged; the caller must not recycle it.
			bool onDeallocate(void* ptr);

			size_t liveCount() const;
			void reportLeaks() const;

		private:
			struct Record
			{
				size_t size = 0;
				size_t capacity = 0;
				SourceLocation loc;
			};

			// malloc-backed (RawAllocator) so tracking never re-enters global
			// operator new when the Pool backs the override (see raw_allocator.h).
			using Map = std::unordered_map<void*, Record, std::hash<void*>, std::equal_to<void*>,
			                               RawAllocator<std::pair<void* const, Record>>>;

			mutable std::mutex m_mutex;
			Map m_live;
		};
	} // namespace details
} // namespace marv
