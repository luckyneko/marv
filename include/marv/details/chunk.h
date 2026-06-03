/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/align.h"
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

namespace marv
{
	namespace details
	{
		// Header that sits flush in front of an allocation's aligned payload:
		//
		//   [ slack ][ Chunk header ][ payload (aligned) ............... ]
		//   ^base                    ^payload = (uint8_t*)chunk + sizeof(Chunk)
		//
		// A `signature` cookie marks the header as marv's, so a payload pointer
		// can be turned back into its header (the header is always exactly
		// sizeof(Chunk) bytes ahead of the payload). Fields:
		//   signature — set to Chunk::Magic on a live header; valid() checks it.
		//   base      — malloc base to free. Null on a sub-chunk carved from a
		//               Pool page (freed with the page, never on its own).
		//   payload   — aligned region handed to the caller.
		//   bytes     — payload length.
		//   owner     — opaque back-pointer (the owning Bucket, for pooled chunks).
		//   next      — links the chunk into a FreeList while idle. Atomic: a
		//               stale-head pop may read it while another push writes it
		//               (see details/freelist.h); accessed relaxed, ordered by
		//               the FreeList head's acquire/release.
		struct Chunk
		{
			static constexpr uint32_t Magic = 0x6D617276u; // "marv"

			uint32_t signature = 0;
			uint8_t* base = nullptr;
			uint8_t* payload = nullptr;
			size_t bytes = 0;
			void* owner = nullptr;
			std::atomic<Chunk*> next{nullptr};

			inline bool valid() const { return signature == Magic; }
		};

		// Lay a Chunk header inside [base, base+capacity) so its payload of
		// `bytes` bytes lands on an `align` boundary. Returns null if base is
		// null, align isn't a power of two (and at least alignof(Chunk)), or the
		// region is too small.
		inline Chunk* initChunk(uint8_t* base, size_t capacity, size_t bytes, size_t align = DefaultAlign, void* owner = nullptr)
		{
			if (base == nullptr || !bits::isPow2(align) || align < alignof(Chunk))
				return nullptr;

			// First align boundary at or past room for the header; the header
			// then sits in the sizeof(Chunk) bytes immediately before it.
			const uintptr_t afterHeader = reinterpret_cast<uintptr_t>(base) + sizeof(Chunk);
			uint8_t* payload = reinterpret_cast<uint8_t*>(alignUp(afterHeader, align));
			if (payload + bytes > base + capacity)
				return nullptr;

			// Construct in place so the atomic `next` is initialised.
			Chunk* chunk = ::new (static_cast<void*>(payload - sizeof(Chunk))) Chunk();
			chunk->signature = Chunk::Magic;
			chunk->base = base;
			chunk->payload = payload;
			chunk->bytes = bytes;
			chunk->owner = owner;
			assert(chunk->valid());
			assert(isAligned(payload, align));
			return chunk;
		}

		// Allocate a standalone, malloc-backed chunk of `bytes` payload.
		inline Chunk* allocChunk(size_t bytes, size_t align = DefaultAlign, void* owner = nullptr)
		{
			if (bytes == 0)
				return nullptr;

			// Header + worst-case alignment slack + payload.
			const size_t capacity = sizeof(Chunk) + (align - 1) + bytes;
			uint8_t* base = static_cast<uint8_t*>(std::malloc(capacity));
			if (base == nullptr)
				return nullptr;

			Chunk* chunk = initChunk(base, capacity, bytes, align, owner);
			if (chunk == nullptr)
				std::free(base);
			return chunk;
		}

		// Convenience: allocate a standalone chunk and return its payload.
		inline uint8_t* allocChunkData(size_t bytes, size_t align = DefaultAlign, void* owner = nullptr)
		{
			Chunk* chunk = allocChunk(bytes, align, owner);
			return chunk != nullptr ? chunk->payload : nullptr;
		}

		// Free a standalone chunk. No-op on a page sub-chunk (base == null). The
		// signature is cleared first so a stray double-free is caught instead of
		// re-freeing base.
		inline void deallocChunk(Chunk* chunk)
		{
			if (chunk == nullptr || chunk->base == nullptr)
				return;
			assert(chunk->valid());
			uint8_t* base = chunk->base;
			chunk->signature = 0;
			std::free(base);
		}

		// Recover the Chunk header from a payload pointer marv handed out. The
		// pointer MUST be a marv payload — the header is read from
		// payload - sizeof(Chunk); valid() asserts the signature as a debug
		// guard, not a classifier for foreign memory.
		inline Chunk* chunkFromData(uint8_t* payload)
		{
			if (payload == nullptr)
				return nullptr;
			Chunk* chunk = reinterpret_cast<Chunk*>(payload - sizeof(Chunk));
			assert(chunk->valid());
			return chunk;
		}

		// Free a marv payload pointer (from allocChunkData). Same contract as
		// chunkFromData.
		inline void deallocChunkData(uint8_t* payload)
		{
			if (payload != nullptr)
				deallocChunk(chunkFromData(payload));
		}
	} // namespace details
} // namespace marv
