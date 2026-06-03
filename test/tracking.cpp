/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M6 tracking tiers. These adapt to the tier the library was built at
 *  (MARV_TRACK_LEVEL): Tier 2 enables double-free detection and leak-origin
 *  reporting; Tier 3 adds guard-byte overflow detection. The default Debug
 *  build is Tier 2; configure -DMARV_TRACK_LEVEL=3 to exercise the rest.
 */

#include <catch2/catch_all.hpp>
#include <cstdint>
#include <marv/config.h>
#include <marv/details/log.h>
#include <marv/pool.h>
#include <marv/source_location.h>
#include <string>

using namespace marv;

#if defined(__has_feature)
#	if __has_feature(address_sanitizer)
#		define MARV_ASAN 1
#	endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#	define MARV_ASAN 1
#endif

TEST_CASE("SourceLocation: current() captures the call site")
{
	SourceLocation loc = SourceLocation::current();
	CHECK(loc.line > 0);
	CHECK(std::string(loc.file).find("tracking") != std::string::npos);
	CHECK(std::string(loc.function).size() > 0);
}

#if MARV_TRACK_LEVEL >= 2

namespace
{
	std::string g_log;
	void captureHandler(LogLevel, const char* msg) { g_log += msg; g_log += '\n'; }
	bool logContains(const char* needle) { return g_log.find(needle) != std::string::npos; }
} // namespace

TEST_CASE("Tracking: double-free is detected, blocked, and non-corrupting")
{
	g_log.clear();
	setLogHandler(&captureHandler);

	Pool pool;
	void* p = pool.allocate(64);
	REQUIRE(p != nullptr);
	pool.deallocate(p);
	REQUIRE(pool.liveAllocations() == 0);

	pool.deallocate(p); // double free
	CHECK(logContains("double-free"));
	CHECK(pool.liveAllocations() == 0); // not driven negative

	// The pool is still healthy after the rejected double free.
	void* q = pool.allocate(64);
	CHECK(q != nullptr);
	pool.deallocate(q);
	CHECK(pool.liveAllocations() == 0);

	setLogHandler(nullptr);
}

TEST_CASE("Tracking: leaks are reported with their allocation site")
{
#	if defined(MARV_ASAN)
	SKIP("intentionally leaks; would trip the ASan leak checker");
#	else
	g_log.clear();
	setLogHandler(&captureHandler);

	{
		Pool pool;
		void* leaked = pool.allocate(64); // never freed
		(void)leaked;
	} // destructor reports the leak with origin

	CHECK(logContains("leak:"));
	CHECK(logContains("tracking.cpp")); // names this file as the origin
	setLogHandler(nullptr);
#	endif
}

#endif // MARV_TRACK_LEVEL >= 2

#if MARV_TRACK_LEVEL >= 3

TEST_CASE("Tracking: a write past the requested size is caught on free (Tier 3)")
{
	g_log.clear();
	setLogHandler(&captureHandler);

	Pool pool;
	// 100 bytes rounds up to the 128 class, leaving guard bytes in [100, 128).
	auto* p = static_cast<uint8_t*>(pool.allocate(100));
	REQUIRE(p != nullptr);
	p[100] = 0xFF; // one byte past the requested size, into the guard region

	pool.deallocate(p);
	CHECK(logContains("overflow"));

	setLogHandler(nullptr);
}

#endif // MARV_TRACK_LEVEL >= 3
