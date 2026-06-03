/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  M2 allocation primitive: Chunk header + lock-free FreeList.
 */

#include <algorithm>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <marv/details/chunk.h>
#include <marv/details/freelist.h>
#include <thread>
#include <vector>

using namespace marv;
using marv::details::Chunk;

TEST_CASE("Chunk: alloc, recover, align, free")
{
	Chunk* c = details::allocChunk(100, 64);
	REQUIRE(c != nullptr);
	CHECK(c->valid());
	CHECK(c->bytes == 100);
	CHECK(c->base != nullptr);
	CHECK(isAligned(c->payload, 64));
	CHECK(c->payload == reinterpret_cast<uint8_t*>(c) + sizeof(Chunk));

	// Payload is usable.
	for (size_t i = 0; i < c->bytes; ++i)
		c->payload[i] = static_cast<uint8_t>(i);
	CHECK(c->payload[99] == 99);

	// chunkFromData round-trips back to the same header.
	CHECK(details::chunkFromData(c->payload) == c);

	details::deallocChunk(c);
}

TEST_CASE("Chunk: allocChunkData / deallocChunkData round-trip")
{
	uint8_t* data = details::allocChunkData(256, 64);
	REQUIRE(data != nullptr);
	CHECK(isAligned(data, 64));
	CHECK(details::chunkFromData(data)->bytes == 256);
	// Frees the chunk that owns this payload (clean under ASan).
	details::deallocChunkData(data);
}

TEST_CASE("Chunk: initChunk places a header inside a caller buffer")
{
	// A buffer big enough for slack + header + aligned payload.
	const size_t rootSize = sizeof(Chunk) + 64 + 200;
	auto* root = static_cast<uint8_t*>(std::malloc(rootSize));
	REQUIRE(root != nullptr);

	Chunk* c = details::initChunk(root, rootSize, 200, 64, /*owner*/ root);
	REQUIRE(c != nullptr);
	CHECK(c->valid());
	CHECK(c->bytes == 200);
	CHECK(c->base == root);
	CHECK(c->owner == root);
	CHECK(isAligned(c->payload, 64));
	CHECK(c->payload >= root + sizeof(Chunk));
	CHECK(c->payload + c->bytes <= root + rootSize);

	std::free(root);
}

TEST_CASE("Chunk: rejects bad alignment and undersized regions")
{
	uint8_t buf[256];
	CHECK(details::initChunk(buf, sizeof(buf), 32, 63 /*not pow2*/) == nullptr);
	CHECK(details::initChunk(buf, 8 /*too small*/, 32, 64) == nullptr);
	CHECK(details::allocChunk(0) == nullptr);
}

namespace
{
	struct Node
	{
		std::atomic<Node*> next{nullptr};
		int id = 0;
	};
} // namespace

TEST_CASE("FreeList: single-threaded LIFO + empty")
{
	details::FreeList<Node> list;
	CHECK(list.empty());
	CHECK(list.pop() == nullptr);

	Node a, b, c;
	a.id = 1;
	b.id = 2;
	c.id = 3;
	list.push(&a);
	list.push(&b);
	list.push(&c);
	CHECK_FALSE(list.empty());

	CHECK(list.pop() == &c); // LIFO
	CHECK(list.pop() == &b);
	CHECK(list.pop() == &a);
	CHECK(list.pop() == nullptr);
	CHECK(list.empty());
}

TEST_CASE("FreeList: concurrent pop/push conserves every node (ABA stress)")
{
	constexpr size_t NodeCount = 2000;
	constexpr int ThreadCount = 8;
	constexpr int IterationsPerThread = 200000;

	std::vector<Node> nodes(NodeCount);
	details::FreeList<Node> list;
	for (size_t i = 0; i < NodeCount; ++i)
	{
		nodes[i].id = static_cast<int>(i);
		list.push(&nodes[i]);
	}

	// Every thread repeatedly pops a node and immediately pushes it back. With
	// a naive Treiber stack this churn triggers ABA and loses/duplicates
	// nodes; the tagged head must keep the multiset intact.
	auto worker = [&]() {
		for (int i = 0; i < IterationsPerThread; ++i)
		{
			Node* n = list.pop();
			if (n != nullptr)
				list.push(n);
		}
	};

	std::vector<std::thread> threads;
	for (int t = 0; t < ThreadCount; ++t)
		threads.emplace_back(worker);
	for (auto& th : threads)
		th.join();

	// Drain and verify each original node appears exactly once — no losses,
	// no duplicates, no foreign pointers.
	std::vector<int> seen(NodeCount, 0);
	size_t drained = 0;
	for (Node* n = list.pop(); n != nullptr; n = list.pop())
	{
		REQUIRE(n >= nodes.data());
		REQUIRE(n < nodes.data() + nodes.size());
		++seen[static_cast<size_t>(n->id)];
		++drained;
	}
	CHECK(drained == NodeCount);
	CHECK(std::all_of(seen.begin(), seen.end(), [](int v) { return v == 1; }));
}
