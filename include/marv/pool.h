/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/align.h"
#include "marv/details/raw_allocator.h"
#include "marv/source_location.h"
#include <atomic>
#include <cstddef>
#include <vector>

namespace marv
{
	namespace details
	{
		struct Chunk;
		class Tracker;
	}

	// Tuning for a Pool. All three sizes must be powers of two; align must also
	// be at least sizeof(a chunk header) (>= 64 satisfies this comfortably) and
	// maxBlockSize >= align. An invalid config degrades the Pool to a plain
	// malloc/free passthrough (valid() == false) rather than failing hard.
	struct PoolConfig
	{
		size_t align = DefaultAlign;     // base alignment and smallest size class
		size_t pageSize = 1u << 20;      // 1 MiB: granularity pages are carved from
		size_t maxBlockSize = 1u << 20;  // largest pooled size class; larger = passthrough
	};

	// A point-in-time snapshot of a Pool's usage.
	struct PoolReport
	{
		struct BucketStat
		{
			size_t allocSize = 0;      // the size class (a power of two)
			size_t pageCount = 0;      // OS allocations backing this bucket
			size_t liveCount = 0;      // chunks currently handed out
			size_t freeCount = 0;      // chunks held for reuse
			size_t totalCount = 0;     // live + free
			float usage = 0.0f;        // liveCount / totalCount
			size_t activeBytes = 0;    // liveCount * allocSize
			size_t reservedBytes = 0;  // bytes obtained from the OS for this bucket
		};

		std::vector<BucketStat> buckets;
		size_t activeBytes = 0;         // payload bytes currently handed out (all sources)
		size_t reservedBytes = 0;       // total bytes obtained from the OS
		size_t peakReservedBytes = 0;   // high-water mark of reservedBytes
		size_t oversizeBytes = 0;       // live passthrough (un-pooled) payload bytes
		size_t liveAllocations = 0;     // outstanding allocations (non-zero ⇒ leak)
	};

	// A bucketed recycling allocator. Allocations are rounded up to a
	// power-of-two size class; each class keeps freed chunks on a lock-free
	// free list and hands them straight back out instead of returning them to
	// the OS — that reuse is the point. Pages are carved into many chunks for
	// the small classes; classes at or above pageSize get one chunk per OS
	// allocation. Requests larger than maxBlockSize (or needing an alignment
	// finer than the Pool's) pass through to a standalone allocation that is
	// freed on release rather than recycled.
	//
	// Thread-safe: the alloc/free hot paths are lock-free; a per-bucket mutex
	// is taken only to grow a bucket. Object-based by design — create one and
	// pass it around; do not rely on a hidden global (see CLAUDE.md).
	class Pool
	{
	public:
		explicit Pool(const PoolConfig& config = PoolConfig());
		~Pool();

		Pool(const Pool&) = delete;
		Pool& operator=(const Pool&) = delete;

		inline bool valid() const { return m_valid; }
		inline explicit operator bool() const { return m_valid; }
		inline const PoolConfig& config() const { return m_config; }

		// Allocate size bytes aligned to align (a power of two). Returns null on
		// a zero size or on allocation failure. The defaulted SourceLocation is
		// evaluated at the caller and recorded by the tracking tiers (>= 2) so a
		// leak can be traced to this call site.
		void* allocate(size_t size, size_t align, SourceLocation loc = SourceLocation::current());
		inline void* allocate(size_t size, SourceLocation loc = SourceLocation::current())
		{
			return allocate(size, m_config.align, loc);
		}

		// Free a pointer previously returned by this Pool. Bucketed chunks go
		// back on their free list for reuse; passthrough chunks are released.
		void deallocate(void* ptr);

		// Grow/shrink an allocation, preserving contents. Returns null and frees
		// nothing on failure (the original pointer stays valid).
		void* reallocate(void* ptr, size_t newSize, SourceLocation loc = SourceLocation::current());

		// Typed array allocation (uninitialised), aligned to alignof(T).
		template <typename T>
		inline T* allocate(size_t count, SourceLocation loc = SourceLocation::current())
		{
			return static_cast<T*>(allocate(sizeof(T) * count, alignof(T), loc));
		}

		// Live statistics (Tier 1, always on, cheap atomics).
		inline size_t activeBytes() const { return m_activeBytes.load(std::memory_order_relaxed); }
		inline size_t reservedBytes() const { return m_reservedBytes.load(std::memory_order_relaxed); }
		inline size_t peakReservedBytes() const { return m_peakReservedBytes.load(std::memory_order_relaxed); }
		inline size_t liveAllocations() const { return m_liveAllocations.load(std::memory_order_relaxed); }

		// A detailed per-bucket snapshot.
		PoolReport report() const;

		// Release fully-idle buckets' pages back to the OS. Only buckets with no
		// live chunks are reclaimed (per-page liveness isn't tracked). Returns
		// the number of bytes released.
		size_t flush();

	private:
		struct Bucket;

		Bucket* findBucket(size_t size) const;
		details::Chunk* expandBucket(Bucket& bucket); // caller holds bucket.expandLock
		void* allocatePassthrough(size_t size, size_t align);
		void addReserved(size_t bytes);

		PoolConfig m_config;
		bool m_valid = false;
		size_t m_minBucketIdx = 0;
		// Indexed by log2(size class). malloc-backed (RawAllocator + rawNew for
		// the Bucket objects) so the Pool never calls global operator new — see
		// details/raw_allocator.h and src/global_new.cpp.
		std::vector<Bucket*, details::RawAllocator<Bucket*>> m_buckets;

		std::atomic<size_t> m_activeBytes{0};
		std::atomic<size_t> m_reservedBytes{0};
		std::atomic<size_t> m_peakReservedBytes{0};
		std::atomic<size_t> m_oversizeBytes{0};
		std::atomic<size_t> m_liveAllocations{0};

		// Always present (stable layout); created (via rawNew) only when the
		// library is built at MARV_TRACK_LEVEL >= 2, null otherwise. malloc-
		// backed for the same reason as m_buckets. See details/tracking.h.
		details::Tracker* m_tracker = nullptr;
	};

	// --- Process-global default Pool + free-function facade -------------------
	//
	// Convenience for single-binary use and tests. SINGLE-DSO ONLY: under
	// static linking this global is duplicated per DSO, so it must not be used
	// as a shared allocation backbone across library boundaries — pass an
	// explicit Pool& for that (see CLAUDE.md "cross-DSO contract"). The setter
	// is unsynchronised: set it once at startup, before concurrent use.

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
