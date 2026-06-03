/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M4 the centerpiece: Pool — bucketed recycling allocator.
 */

#include <atomic>
#include <catch2/catch_all.hpp>
#include <cstring>
#include <marv/details/log.h>
#include <marv/pool.h>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace marv;

// Detect AddressSanitizer so the deliberate-leak test can opt out (it leaks by
// design, which ASan would otherwise flag at exit).
#if defined(__has_feature)
#	if __has_feature(address_sanitizer)
#		define MARV_ASAN 1
#	endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#	define MARV_ASAN 1
#endif

TEST_CASE("Pool: allocates aligned chunks across size classes")
{
	Pool pool;
	REQUIRE(pool.valid());

	for (size_t size : {1u, 64u, 65u, 200u, 4096u, 100000u})
	{
		void* p = pool.allocate(size);
		REQUIRE(p != nullptr);
		CHECK(isAligned(p, pool.config().align));
		std::memset(p, 0xAB, size); // usable for the full request
		pool.deallocate(p);
	}
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Pool: frees are recycled, not returned to the OS")
{
	Pool pool;

	SECTION("a freed chunk is handed straight back")
	{
		void* a = pool.allocate(200);
		pool.deallocate(a);
		void* b = pool.allocate(200);
		CHECK(b == a); // same class, LIFO free list
		pool.deallocate(b);
	}

	SECTION("alloc/free churn does not keep growing reserved memory")
	{
		size_t reservedAfterFirst = 0;
		for (int i = 0; i < 50000; ++i)
		{
			void* p = pool.allocate(300);
			REQUIRE(p != nullptr);
			pool.deallocate(p);
			if (i == 0)
				reservedAfterFirst = pool.reservedBytes();
		}
		CHECK(pool.reservedBytes() == reservedAfterFirst); // reused every time
		CHECK(pool.liveAllocations() == 0);
	}
}

TEST_CASE("Pool: concurrently-live chunks do not overlap")
{
	Pool pool;
	std::vector<uint8_t*> ptrs;
	for (int i = 0; i < 64; ++i)
	{
		auto* p = static_cast<uint8_t*>(pool.allocate(128));
		REQUIRE(p != nullptr);
		std::memset(p, i, 128); // stamp each region with its index
		ptrs.push_back(p);
	}
	for (int i = 0; i < 64; ++i)
		for (size_t b = 0; b < 128; ++b)
			REQUIRE(ptrs[static_cast<size_t>(i)][b] == static_cast<uint8_t>(i));
	for (auto* p : ptrs)
		pool.deallocate(p);
}

TEST_CASE("Pool: oversize requests pass through and are released")
{
	Pool pool; // maxBlockSize == 1 MiB by default
	const size_t big = 2u * 1024 * 1024;
	void* p = pool.allocate(big);
	REQUIRE(p != nullptr);
	std::memset(p, 0xCD, big);
	CHECK(pool.report().oversizeBytes >= big);

	pool.deallocate(p);
	CHECK(pool.report().oversizeBytes == 0);
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Pool: honours an alignment finer than the pool's")
{
	Pool pool;
	void* p = pool.allocate(64, 256);
	REQUIRE(p != nullptr);
	CHECK(isAligned(p, 256));
	pool.deallocate(p);
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Pool: reallocate grows, shrinks, and edge-cases")
{
	Pool pool;

	auto* p = static_cast<uint8_t*>(pool.allocate(64));
	REQUIRE(p != nullptr);
	for (int i = 0; i < 64; ++i)
		p[i] = static_cast<uint8_t>(i);

	// Grow past the class → new chunk, contents preserved.
	auto* grown = static_cast<uint8_t*>(pool.reallocate(p, 1000));
	REQUIRE(grown != nullptr);
	for (int i = 0; i < 64; ++i)
		CHECK(grown[i] == static_cast<uint8_t>(i));

	// Shrink within the chunk → same pointer.
	void* shrunk = pool.reallocate(grown, 10);
	CHECK(shrunk == grown);

	// realloc(nullptr, n) behaves as allocate; realloc(ptr, 0) frees.
	void* fromNull = pool.reallocate(nullptr, 50);
	CHECK(fromNull != nullptr);
	CHECK(pool.reallocate(fromNull, 0) == nullptr);

	pool.deallocate(shrunk);
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Pool: report and flush reconcile")
{
	Pool pool;
	std::vector<void*> held;
	for (int i = 0; i < 100; ++i)
		held.push_back(pool.allocate(256));

	PoolReport r = pool.report();
	CHECK(r.liveAllocations == 100);
	size_t bucketActive = 0;
	size_t bucketLive = 0;
	for (const auto& b : r.buckets)
	{
		bucketActive += b.activeBytes;
		bucketLive += b.liveCount;
		CHECK(b.totalCount == b.liveCount + b.freeCount);
	}
	CHECK(bucketLive == 100);
	CHECK(r.activeBytes == bucketActive); // no oversize in play
	CHECK(r.reservedBytes >= r.activeBytes);

	for (void* p : held)
		pool.deallocate(p);
	CHECK(pool.liveAllocations() == 0);

	// Everything idle → flush reclaims the pages.
	const size_t reservedBeforeFlush = pool.reservedBytes();
	CHECK(reservedBeforeFlush > 0);
	const size_t released = pool.flush();
	CHECK(released == reservedBeforeFlush);
	CHECK(pool.reservedBytes() == 0);
}

TEST_CASE("Pool: flush keeps pages while chunks are live")
{
	Pool pool;
	void* keep = pool.allocate(128);
	void* drop = pool.allocate(128);
	pool.deallocate(drop);

	// The 128 bucket has a live chunk, so flush must not touch it.
	CHECK(pool.flush() == 0);
	CHECK(pool.reservedBytes() > 0);

	pool.deallocate(keep);
	CHECK(pool.flush() > 0);
}

TEST_CASE("Pool: invalid config degrades to a working passthrough")
{
	// Silence the expected error diagnostic for this case.
	setLogHandler([](LogLevel, const char*) {});

	PoolConfig bad;
	bad.align = 63; // not a power of two
	Pool pool(bad);
	CHECK_FALSE(pool.valid());

	void* p = pool.allocate(100);
	REQUIRE(p != nullptr); // still allocates, via passthrough
	std::memset(p, 0, 100);
	pool.deallocate(p);
	CHECK(pool.liveAllocations() == 0);

	setLogHandler(nullptr); // restore default
}

namespace
{
	[[maybe_unused]] std::atomic<bool> g_sawLeakWarning{false};
} // namespace

TEST_CASE("Pool: destruction warns about live allocations (leak detection)")
{
#if defined(MARV_ASAN)
	SKIP("intentionally leaks; would trip the ASan leak checker");
#else
	g_sawLeakWarning = false;
	setLogHandler([](LogLevel level, const char* msg) {
		if (level == LogLevel::Error && std::string(msg).find("still live") != std::string::npos)
			g_sawLeakWarning = true;
	});

	{
		Pool pool;
		(void)pool.allocate(128); // deliberately never freed
	} // destructor should warn

	CHECK(g_sawLeakWarning.load());
	setLogHandler(nullptr);
#endif
}

TEST_CASE("Pool: concurrent alloc/free is correct and balanced")
{
	Pool pool;
	constexpr int ThreadCount = 8;
	constexpr int OpsPerThread = 40000;

	auto worker = [&](unsigned seed) {
		std::mt19937 rng(seed);
		std::uniform_int_distribution<size_t> sizeDist(1, 8192);
		std::vector<void*> held;
		held.reserve(64);
		for (int i = 0; i < OpsPerThread; ++i)
		{
			// Bias toward allocating until we hold a few, then mix in frees.
			if (held.empty() || (rng() & 1))
			{
				void* p = pool.allocate(sizeDist(rng));
				if (p != nullptr)
					held.push_back(p);
			}
			else
			{
				size_t idx = rng() % held.size();
				pool.deallocate(held[idx]);
				held[idx] = held.back();
				held.pop_back();
			}
		}
		for (void* p : held)
			pool.deallocate(p);
	};

	std::vector<std::thread> threads;
	for (int t = 0; t < ThreadCount; ++t)
		threads.emplace_back(worker, static_cast<unsigned>(t + 1));
	for (auto& th : threads)
		th.join();

	CHECK(pool.liveAllocations() == 0);
	CHECK(pool.activeBytes() == 0);
}
