/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M5 std::allocator adapter + free-function facade.
 */

#include <catch2/catch_all.hpp>
#include <cstring>
#include <marv/allocator.h>
#include <marv/marv.h>
#include <numeric>

using namespace marv;

TEST_CASE("Allocator: routes container storage through a given Pool")
{
	Pool pool;
	REQUIRE(pool.liveAllocations() == 0);

	{
		Vector<int> v{Allocator<int>(&pool)};
		for (int i = 0; i < 1000; ++i)
			v.push_back(i);
		CHECK(v.size() == 1000);
		CHECK(std::accumulate(v.begin(), v.end(), 0LL) == 1000LL * 999 / 2);
		CHECK(pool.liveAllocations() > 0); // the vector's buffer lives in the pool
	}
	// Container destroyed → storage returned to the pool.
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Allocator: equality follows the resolved Pool")
{
	Pool a;
	Pool b;
	Allocator<int> ax(&a);
	Allocator<int> ax2(&a);
	Allocator<int> bx(&b);

	CHECK(ax == ax2);
	CHECK(ax != bx);

	// Cross-type comparison (rebind) follows the same pool.
	Allocator<double> ad(&a);
	CHECK(ax == ad);

	// A null allocator resolves to the default pool.
	Allocator<int> def;
	CHECK((def == Allocator<int>(defaultPool())));
}

TEST_CASE("Allocator: String and Map work through marv")
{
	Pool pool;
	{
		String s{Allocator<char>(&pool)};
		s = "marv allocates this string's heap buffer";
		s += " — and grows it through the pool";
		CHECK(s.size() > 40);

		Map<int, int> m{Allocator<std::pair<const int, int>>(&pool)};
		for (int i = 0; i < 200; ++i)
			m[i] = i * i;
		CHECK(m.size() == 200);
		CHECK(m[199] == 199 * 199);

		CHECK(pool.liveAllocations() > 0);
	}
	CHECK(pool.liveAllocations() == 0);
}

TEST_CASE("Facade: alloc/dealloc round-trip through the default pool")
{
	void* p = marv::alloc(256);
	REQUIRE(p != nullptr);
	CHECK(isAligned(p, DefaultAlign));
	std::memset(p, 0, 256);

	void* q = marv::realloc(p, 4096);
	REQUIRE(q != nullptr);
	marv::dealloc(q);

	CHECK(defaultPool() != nullptr);
}

TEST_CASE("Facade: setDefaultPool redirects the facade")
{
	Pool custom;
	const size_t before = custom.liveAllocations();
	REQUIRE(before == 0);

	setDefaultPool(&custom);
	CHECK(defaultPool() == &custom);

	void* p = marv::alloc(128);
	REQUIRE(p != nullptr);
	CHECK(custom.liveAllocations() == 1); // routed to our pool
	marv::dealloc(p);
	CHECK(custom.liveAllocations() == 0);

	setDefaultPool(nullptr); // restore built-in default before custom goes away
	CHECK(defaultPool() != &custom);
}
