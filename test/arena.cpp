/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M3 linear allocator: Arena bump/rewind.
 */

#include <catch2/catch_all.hpp>
#include <cstdint>
#include <marv/arena.h>

using namespace marv;

TEST_CASE("Arena: bump allocation is contiguous and aligned")
{
	Arena arena = makeArena(1024, 64);
	REQUIRE(arena.capacity() == 1024);
	REQUIRE(arena.used() == 0);

	void* a = arena.allocate(10, 16);
	void* b = arena.allocate(10, 16);
	REQUIRE(a != nullptr);
	REQUIRE(b != nullptr);
	CHECK(isAligned(a, 16));
	CHECK(isAligned(b, 16));
	// b sits after a (aligned up from a+10).
	CHECK(static_cast<uint8_t*>(b) >= static_cast<uint8_t*>(a) + 10);
	CHECK(arena.used() >= 20);

	void* c = arena.allocate(1, 64);
	CHECK(isAligned(c, 64));
}

TEST_CASE("Arena: exhaustion returns null and leaves the cursor intact")
{
	Arena arena = makeArena(128, 16);
	void* a = arena.allocate(64, 16);
	REQUIRE(a != nullptr);
	const size_t usedBefore = arena.used();

	CHECK_FALSE(arena.canAlloc(1000));
	CHECK(arena.allocate(1000) == nullptr);
	CHECK(arena.used() == usedBefore); // failed alloc didn't advance

	// A fitting allocation still succeeds afterwards.
	CHECK(arena.allocate(16, 16) != nullptr);

	// Zero size never allocates.
	CHECK(arena.allocate(0) == nullptr);
}

TEST_CASE("Arena: mark / rewind / reset reuse storage")
{
	Arena arena = makeArena(256, 16);
	void* first = arena.allocate(32, 16);
	REQUIRE(first != nullptr);

	Arena::Marker mark = arena.mark();
	void* second = arena.allocate(32, 16);
	REQUIRE(second != nullptr);
	CHECK(arena.used() > static_cast<size_t>(32));

	arena.rewind(mark);
	// The next allocation reuses the slot freed by the rewind.
	void* reused = arena.allocate(32, 16);
	CHECK(reused == second);

	arena.reset();
	CHECK(arena.used() == 0);
	void* afterReset = arena.allocate(32, 16);
	CHECK(afterReset == first);
}

namespace
{
	struct Tracked
	{
		static int liveCount;
		int value;
		explicit Tracked(int v = 7)
			: value(v)
		{
			++liveCount;
		}
		~Tracked() { --liveCount; }
	};
	int Tracked::liveCount = 0;
} // namespace

TEST_CASE("Arena: create constructs and destroy runs destructors")
{
	REQUIRE(Tracked::liveCount == 0);
	Arena arena = makeArena(1024, 64);

	Tracked* items = arena.create<Tracked>(5, 42);
	REQUIRE(items != nullptr);
	CHECK(Tracked::liveCount == 5);
	for (size_t i = 0; i < 5; ++i)
		CHECK(items[i].value == 42);
	CHECK(isAligned(items, alignof(Tracked)));

	arena.destroy(items, 5);
	CHECK(Tracked::liveCount == 0);
}

TEST_CASE("Arena: works over caller-owned (stack) storage")
{
	alignas(64) uint8_t storage[256];
	Buffer view(storage, sizeof(storage), [](uint8_t*) {}); // no-op deleter
	Arena arena(std::move(view), 64);

	void* p = arena.allocate(100, 64);
	REQUIRE(p != nullptr);
	CHECK(p == storage); // first aligned slice is the buffer start
	CHECK(arena.allocate(200) == nullptr); // doesn't fit in what's left
}
