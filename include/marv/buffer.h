/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/block.h"

namespace marv
{
	// A cheap value-type view into a refcounted Block: an (offset, size)
	// window that shares the backing Block's lifetime. A sub-buffer holds its
	// own reference, so it keeps the parent storage alive even after the
	// original Buffer is gone.
	class Buffer
	{
	public:
		Buffer() = default;
		Buffer(uint8_t* ptr, size_t size, Block::Deleter deleter)
			: m_block(std::make_shared<Block>(ptr, size, std::move(deleter)))
			, m_ptr(m_block->data())
			, m_offset(0)
			, m_size(m_block->size())
		{
		}

		inline uint8_t* data() const { return m_ptr; }
		inline size_t size() const { return m_size; }

		inline void reset()
		{
			m_block.reset();
			m_ptr = nullptr;
			m_offset = 0;
			m_size = 0;
		}

		// A window [offset, offset+length) within this buffer, clamped to the
		// bytes available from `offset`. Shares the backing Block. An offset at
		// or past the end yields the empty Buffer.
		Buffer subBuffer(size_t offset, size_t length) const
		{
			if (!m_block || offset >= m_size)
				return Buffer();
			const size_t available = m_size - offset;
			return Buffer(m_block, m_offset + offset, length < available ? length : available);
		}

		// True if this view lies entirely within other and shares its Block.
		inline bool isSubBufferOf(const Buffer& other) const
		{
			return m_block == other.m_block &&
			       m_ptr >= other.m_ptr &&
			       (m_ptr + m_size) <= (other.m_ptr + other.m_size);
		}

		inline explicit operator bool() const { return m_ptr != nullptr; }
		inline const uint8_t& operator[](size_t i) const { return m_ptr[i]; }
		inline uint8_t& operator[](size_t i) { return m_ptr[i]; }

		inline bool operator==(const Buffer& rhs) const { return m_ptr == rhs.m_ptr && m_size == rhs.m_size; }
		inline bool operator!=(const Buffer& rhs) const { return !(*this == rhs); }

	private:
		Buffer(BlockPtr block, size_t offset, size_t size)
			: m_block(std::move(block))
			, m_ptr(m_block->data() + offset)
			, m_offset(offset)
			, m_size(size)
		{
		}

		BlockPtr m_block;
		uint8_t* m_ptr = nullptr;
		size_t m_offset = 0;
		size_t m_size = 0;
	};
} // namespace marv
