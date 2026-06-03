/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M1 foundations: bit helpers, alignment maths, Block, Buffer.
 */

#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <marv/align.h>
#include <marv/block.h>
#include <marv/buffer.h>

using namespace marv;

TEST_CASE("bits: isPow2 / width / popcount")
{
	using namespace marv::details::bits;

	CHECK_FALSE(isPow2(0));
	CHECK(isPow2(1));
	CHECK(isPow2(2));
	CHECK_FALSE(isPow2(3));
	CHECK(isPow2(64));
	CHECK_FALSE(isPow2(65));

	CHECK(width(0) == 0);
	CHECK(width(1) == 1);
	CHECK(width(2) == 2);
	CHECK(width(3) == 2);
	CHECK(width(4) == 3);
	CHECK(width(255) == 8);
	CHECK(width(256) == 9);

	CHECK(popcount(0) == 0);
	CHECK(popcount(0b1011) == 3);
	CHECK(popcount(~uint64_t(0)) == 64);
}

TEST_CASE("align: alignUp / isAligned / sizeForAlloc")
{
	CHECK(alignUp(0, 64) == 0);
	CHECK(alignUp(1, 64) == 64);
	CHECK(alignUp(64, 64) == 64);
	CHECK(alignUp(65, 64) == 128);
	CHECK(alignUp(100, 16) == 112);

	alignas(64) static unsigned char buf[64];
	CHECK(isAligned(buf, 64));
	CHECK_FALSE(isAligned(buf + 1, 64));
	CHECK(isAligned(buf + 1, 1));

	// Worst case: enough that `size` bytes fit aligned from any start address.
	// A 64-byte buffer holds 1 aligned byte even with a 63-byte start offset;
	// 64 bytes needs 128 (a 63-byte offset leaves 65 ≥ 64).
	CHECK(sizeForAlloc(1, 64) == 64);
	CHECK(sizeForAlloc(64, 64) == 128);
	CHECK(sizeForAlloc(65, 64) == 128);
	CHECK(sizeForAlloc(129, 64) == 192);
	CHECK(sizeForAlloc<int>(16, 64) == sizeForAlloc(sizeof(int) * 16, 64));
}

TEST_CASE("Block: ownership, move, and deleter run")
{
	SECTION("empty block is falsy and runs no deleter")
	{
		bool ran = false;
		{
			Block b(nullptr, 0, [&](uint8_t*) { ran = true; });
			CHECK_FALSE(static_cast<bool>(b));
			CHECK(b.data() == nullptr);
			CHECK(b.size() == 0);
		}
		CHECK_FALSE(ran);
	}

	SECTION("deleter runs exactly once at end of life")
	{
		int runs = 0;
		auto* raw = static_cast<uint8_t*>(std::malloc(32));
		{
			Block b(raw, 32, [&](uint8_t* p) { ++runs; std::free(p); });
			CHECK(static_cast<bool>(b));
			CHECK(b.data() == raw);
			CHECK(b.size() == 32);
		}
		CHECK(runs == 1);
	}

	SECTION("move transfers ownership; moved-from runs no deleter")
	{
		int runs = 0;
		auto* raw = static_cast<uint8_t*>(std::malloc(16));
		{
			Block a(raw, 16, [&](uint8_t* p) { ++runs; std::free(p); });
			Block b(std::move(a));
			CHECK(b.data() == raw);
			CHECK(a.data() == nullptr);
			CHECK_FALSE(static_cast<bool>(a));
		}
		CHECK(runs == 1);
	}
}

namespace
{
	// Make a 256-byte Buffer backed by malloc/free.
	Buffer makeBuffer(size_t size)
	{
		return Buffer(static_cast<uint8_t*>(std::malloc(size)), size,
		              [](uint8_t* p) { std::free(p); });
	}
} // namespace

TEST_CASE("Buffer: views, sub-buffers, and shared lifetime")
{
	Buffer buf = makeBuffer(256);
	REQUIRE(static_cast<bool>(buf));
	REQUIRE(buf.size() == 256);

	for (size_t i = 0; i < buf.size(); ++i)
		buf[i] = static_cast<uint8_t>(i);

	SECTION("sub-buffer points into the parent and is clamped to range")
	{
		Buffer sub = buf.subBuffer(64, 32);
		CHECK(sub.size() == 32);
		CHECK(sub.data() == buf.data() + 64);
		CHECK(sub[0] == 64);
		CHECK(sub.isSubBufferOf(buf));

		// Size that runs past the end is clamped.
		Buffer tail = buf.subBuffer(200, 1000);
		CHECK(tail.size() == 56);

		// Offset past the end yields the empty buffer.
		Buffer none = buf.subBuffer(256, 8);
		CHECK_FALSE(static_cast<bool>(none));
	}

	SECTION("a sub-buffer keeps the backing storage alive after the parent drops")
	{
		Buffer sub = buf.subBuffer(0, 16);
		buf.reset();
		CHECK_FALSE(static_cast<bool>(buf));
		// sub still valid — the shared Block kept the malloc'd region alive.
		REQUIRE(static_cast<bool>(sub));
		CHECK(sub[5] == 5);
	}
}
