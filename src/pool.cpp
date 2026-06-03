/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/pool.h"

#include "marv/details/chunk.h"
#include "marv/details/freelist.h"
#include "marv/details/log.h"
#include "marv/details/tracking.h"

#include <cstring>
#include <mutex>

namespace marv
{
	using details::Chunk;

	// One power-of-two size class. Freed chunks sit on a lock-free free list and
	// are recycled; the mutex is taken only to carve a new page. `pages` owns
	// the OS allocations backing the bucket (one large parent per multi-chunk
	// page, or one standalone chunk each for single-chunk classes).
	struct Pool::Bucket
	{
		size_t allocSize = 0;       // 2^idx
		size_t chunkSize = 0;       // sub-chunk stride within a page (allocSize + align)
		size_t chunksPerPage = 0;
		bool singleChunk = false;   // class too big to fit >=2 per page

		mutable std::mutex expandLock;
		details::FreeList<Chunk> freeChunks;
		// malloc-backed so growth never calls global operator new (see
		// raw_allocator.h); guarded by expandLock.
		std::vector<Chunk*, details::RawAllocator<Chunk*>> pages;
		size_t reservedBytes = 0; // guarded by expandLock

		std::atomic<size_t> liveChunks{0};
		std::atomic<size_t> totalChunks{0};
	};

	Pool::Pool(const PoolConfig& config)
		: m_config(config)
	{
#if MARV_TRACK_LEVEL >= 2
		// Tracking compiled in for this library build: record every allocation.
		// rawNew (malloc) keeps it off operator new — see raw_allocator.h.
		m_tracker = details::rawNew<details::Tracker>();
#endif

		// Validate. On any failure the Pool stays valid()==false with no
		// buckets, so every request takes the passthrough path — a correct (if
		// unaccelerated) malloc/free wrapper rather than a hard error.
		const bool ok =
			details::bits::isPow2(config.align) &&
			details::bits::isPow2(config.pageSize) &&
			details::bits::isPow2(config.maxBlockSize) &&
			config.align >= sizeof(Chunk) &&
			config.maxBlockSize >= config.align &&
			config.pageSize >= config.align;
		if (!ok)
		{
			details::logf(LogLevel::Error,
			              "Pool: invalid config (align=%zu pageSize=%zu maxBlockSize=%zu); "
			              "falling back to malloc passthrough",
			              config.align, config.pageSize, config.maxBlockSize);
			// Normalise align so the passthrough path still has a valid,
			// power-of-two alignment to hand to allocChunk.
			m_config.align = DefaultAlign;
			return;
		}

		// Buckets indexed by log2(size class). Slots below minBucketIdx stay
		// null and are never selected (findBucket clamps up to it).
		m_minBucketIdx = static_cast<size_t>(details::bits::width(config.align - 1));
		const size_t numBuckets = static_cast<size_t>(details::bits::width(config.maxBlockSize));
		m_buckets.resize(numBuckets, nullptr);
		for (size_t idx = m_minBucketIdx; idx < numBuckets; ++idx)
		{
			Bucket* bucket = details::rawNew<Bucket>();
			bucket->allocSize = size_t(1) << idx;
			bucket->chunkSize = bucket->allocSize + config.align;
			bucket->chunksPerPage = config.pageSize / bucket->chunkSize;
			bucket->singleChunk = bucket->chunksPerPage < 2;
			m_buckets[idx] = bucket;
		}
		m_valid = true;
	}

	Pool::~Pool()
	{
		const size_t liveAllocs = m_liveAllocations.load(std::memory_order_relaxed);
		size_t leakedBytes = 0;

		for (Bucket* slot : m_buckets)
		{
			if (slot == nullptr)
				continue;
			{
				std::lock_guard<std::mutex> lk(slot->expandLock);
				if (slot->liveChunks.load(std::memory_order_relaxed) != 0)
				{
					// Users still hold chunks from these pages. Freeing now would
					// be a use-after-free, so we deliberately leak the page memory.
					leakedBytes += slot->reservedBytes;
				}
				else
				{
					for (Chunk* page : slot->pages)
						details::deallocChunk(page);
				}
			}
			details::rawDelete(slot); // frees the Bucket bookkeeping itself
		}
		m_buckets.clear();

		const size_t leakedOversize = m_oversizeBytes.load(std::memory_order_relaxed);
		leakedBytes += leakedOversize;
		if (m_tracker != nullptr)
			m_tracker->reportLeaks(); // names each leak's allocation site (Tier 2+)
		if (liveAllocs != 0)
		{
			details::logf(LogLevel::Error,
			              "Pool destroyed with %zu allocation(s) still live; leaked ~%zu bytes "
			              "(pages held by live chunks are not freed to avoid use-after-free)",
			              liveAllocs, leakedBytes);
		}
		details::rawDelete(m_tracker);
		m_tracker = nullptr;
	}

	Pool::Bucket* Pool::findBucket(size_t size) const
	{
		size_t idx = static_cast<size_t>(details::bits::width(size - 1));
		if (idx < m_minBucketIdx)
			idx = m_minBucketIdx;
		if (idx >= m_buckets.size())
			return nullptr; // larger than the biggest class — passthrough
		return m_buckets[idx];
	}

	void Pool::addReserved(size_t bytes)
	{
		const size_t now = m_reservedBytes.fetch_add(bytes, std::memory_order_relaxed) + bytes;
		size_t peak = m_peakReservedBytes.load(std::memory_order_relaxed);
		while (now > peak && !m_peakReservedBytes.compare_exchange_weak(peak, now, std::memory_order_relaxed))
		{
		}
	}

	Chunk* Pool::expandBucket(Bucket& bucket)
	{
		if (bucket.singleChunk)
		{
			// One standalone, individually-owned chunk (its own "page").
			Chunk* chunk = details::allocChunk(bucket.allocSize, m_config.align, &bucket);
			if (chunk == nullptr)
				return nullptr;
			bucket.pages.push_back(chunk);
			bucket.reservedBytes += chunk->bytes;
			bucket.totalChunks.fetch_add(1, std::memory_order_relaxed);
			addReserved(chunk->bytes);
			return chunk;
		}

		// Carve one large parent page into chunksPerPage fixed-stride sub-chunks.
		Chunk* parent = details::allocChunk(m_config.pageSize, m_config.align);
		if (parent == nullptr)
			return nullptr;
		bucket.pages.push_back(parent);
		bucket.reservedBytes += parent->bytes;
		addReserved(parent->bytes);

		uint8_t* pageData = parent->payload;
		Chunk* first = nullptr;
		for (size_t i = 0; i < bucket.chunksPerPage; ++i)
		{
			uint8_t* slot = pageData + i * bucket.chunkSize;
			Chunk* sub = details::initChunk(slot, bucket.chunkSize, bucket.allocSize, m_config.align, &bucket);
			// Sub-chunks live inside the parent page; clear base so they are
			// never freed individually (the parent frees them all at once).
			sub->base = nullptr;
			bucket.totalChunks.fetch_add(1, std::memory_order_relaxed);
			if (first == nullptr)
				first = sub; // hand the first one straight to the caller
			else
				bucket.freeChunks.push(sub);
		}
		return first;
	}

	void* Pool::allocatePassthrough(size_t size, size_t align)
	{
		// Standalone chunk (owner == null marks it un-pooled for deallocate).
		Chunk* chunk = details::allocChunk(size, align);
		if (chunk == nullptr)
			return nullptr;
		m_activeBytes.fetch_add(size, std::memory_order_relaxed);
		m_oversizeBytes.fetch_add(size, std::memory_order_relaxed);
		m_liveAllocations.fetch_add(1, std::memory_order_relaxed);
		addReserved(size);
		return chunk->payload;
	}

	void* Pool::allocate(size_t size, size_t align, SourceLocation loc)
	{
		if (size == 0)
			return nullptr;

		// A finer alignment than the Pool provides, or a request bigger than the
		// largest class, takes the passthrough path.
		Bucket* bucket = (align <= m_config.align) ? findBucket(size) : nullptr;
		if (bucket == nullptr)
		{
			void* ptr = allocatePassthrough(size, align);
			if (ptr != nullptr && m_tracker)
				m_tracker->onAllocate(ptr, size, size, loc);
			return ptr;
		}

		Chunk* chunk = bucket->freeChunks.pop();
		if (chunk == nullptr)
		{
			// Empty free list — grow under the lock, re-checking first in case
			// another thread grew it while we waited.
			std::lock_guard<std::mutex> lk(bucket->expandLock);
			chunk = bucket->freeChunks.pop();
			if (chunk == nullptr)
				chunk = expandBucket(*bucket);
		}
		if (chunk == nullptr)
			return nullptr;

		bucket->liveChunks.fetch_add(1, std::memory_order_relaxed);
		m_activeBytes.fetch_add(bucket->allocSize, std::memory_order_relaxed);
		m_liveAllocations.fetch_add(1, std::memory_order_relaxed);
		if (m_tracker)
			m_tracker->onAllocate(chunk->payload, size, bucket->allocSize, loc);
		return chunk->payload;
	}

	void Pool::deallocate(void* ptr)
	{
		if (ptr == nullptr)
			return;

		Chunk* chunk = details::chunkFromData(static_cast<uint8_t*>(ptr));
		Bucket* bucket = static_cast<Bucket*>(chunk->owner);

		// Tier 2+: verify this was a live allocation. A double or foreign free
		// is logged and dropped here rather than corrupting a free list.
		if (m_tracker && !m_tracker->onDeallocate(ptr))
			return;

		m_liveAllocations.fetch_sub(1, std::memory_order_relaxed);

		if (bucket == nullptr)
		{
			// Passthrough chunk — release it.
			const size_t size = chunk->bytes;
			m_activeBytes.fetch_sub(size, std::memory_order_relaxed);
			m_oversizeBytes.fetch_sub(size, std::memory_order_relaxed);
			m_reservedBytes.fetch_sub(size, std::memory_order_relaxed);
			details::deallocChunk(chunk);
			return;
		}

		// Pooled chunk — recycle it.
		m_activeBytes.fetch_sub(bucket->allocSize, std::memory_order_relaxed);
		bucket->liveChunks.fetch_sub(1, std::memory_order_relaxed);
		bucket->freeChunks.push(chunk);
	}

	void* Pool::reallocate(void* ptr, size_t newSize, SourceLocation loc)
	{
		if (ptr == nullptr)
			return allocate(newSize, m_config.align, loc);
		if (newSize == 0)
		{
			deallocate(ptr);
			return nullptr;
		}

		Chunk* chunk = details::chunkFromData(static_cast<uint8_t*>(ptr));
		const size_t oldSize = chunk->bytes; // chunk capacity
		if (newSize <= oldSize)
		{
			// The existing chunk already holds newSize. Re-record so the tracked
			// size (and Tier-3 guard region) reflect the larger logical size.
			if (m_tracker)
			{
				m_tracker->onDeallocate(ptr);
				m_tracker->onAllocate(ptr, newSize, oldSize, loc);
			}
			return ptr;
		}

		void* fresh = allocate(newSize, m_config.align, loc);
		if (fresh == nullptr)
			return nullptr; // original left intact
		std::memcpy(fresh, ptr, oldSize);
		deallocate(ptr);
		return fresh;
	}

	PoolReport Pool::report() const
	{
		PoolReport out;
		out.reservedBytes = m_reservedBytes.load(std::memory_order_relaxed);
		out.peakReservedBytes = m_peakReservedBytes.load(std::memory_order_relaxed);
		out.oversizeBytes = m_oversizeBytes.load(std::memory_order_relaxed);
		out.liveAllocations = m_liveAllocations.load(std::memory_order_relaxed);

		for (const auto& slot : m_buckets)
		{
			if (!slot)
				continue;
			Bucket& bucket = *slot;
			std::lock_guard<std::mutex> lk(bucket.expandLock);

			const size_t total = bucket.totalChunks.load(std::memory_order_relaxed);
			if (total == 0)
				continue; // never touched

			const size_t live = bucket.liveChunks.load(std::memory_order_relaxed);
			PoolReport::BucketStat stat;
			stat.allocSize = bucket.allocSize;
			stat.pageCount = bucket.pages.size();
			stat.liveCount = live;
			stat.freeCount = total - live;
			stat.totalCount = total;
			stat.usage = total != 0 ? static_cast<float>(live) / static_cast<float>(total) : 0.0f;
			stat.activeBytes = live * bucket.allocSize;
			stat.reservedBytes = bucket.reservedBytes;
			out.buckets.push_back(stat);
		}

		// activeBytes from the atomic (consistent across bucketed + passthrough).
		out.activeBytes = m_activeBytes.load(std::memory_order_relaxed);
		return out;
	}

	size_t Pool::flush()
	{
		size_t released = 0;
		for (auto& slot : m_buckets)
		{
			if (!slot)
				continue;
			Bucket& bucket = *slot;
			std::lock_guard<std::mutex> lk(bucket.expandLock);
			if (bucket.liveChunks.load(std::memory_order_relaxed) != 0)
				continue; // can't reclaim while any chunk is out

			// Drain the free list first so it no longer references the pages,
			// then free the pages.
			while (bucket.freeChunks.pop() != nullptr)
			{
			}
			for (Chunk* page : bucket.pages)
				details::deallocChunk(page);
			bucket.pages.clear();

			released += bucket.reservedBytes;
			m_reservedBytes.fetch_sub(bucket.reservedBytes, std::memory_order_relaxed);
			bucket.reservedBytes = 0;
			bucket.totalChunks.store(0, std::memory_order_relaxed);
		}
		return released;
	}
} // namespace marv
