/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"
#include <functional>
#include <memory>
#include <utility>

namespace marv
{
	// An owned, refcounted region of raw bytes paired with the deleter that
	// releases it. The deleter runs once, when the last owner drops. A region
	// with no pointer (or zero length) is the empty Block and owns nothing.
	// Move-only — share it through BlockPtr.
	class Block
	{
	public:
		using Deleter = std::function<void(uint8_t*)>;

		Block() noexcept = default;

		Block(uint8_t* data, size_t bytes, Deleter deleter) noexcept
			: m_data(bytes != 0 ? data : nullptr)
			, m_bytes(data != nullptr ? bytes : 0)
			, m_free(std::move(deleter))
		{
		}

		Block(const Block&) = delete;
		Block& operator=(const Block&) = delete;

		// Move via swap: the source is left holding our (empty) state, so its
		// eventual destruction is a no-op. Move-assign builds a temporary from
		// the source and swaps it in, so our previous region is released when
		// that temporary dies at the end of the statement.
		Block(Block&& other) noexcept
			: Block()
		{
			swap(other);
		}
		Block& operator=(Block&& other) noexcept
		{
			Block(std::move(other)).swap(*this);
			return *this;
		}

		~Block()
		{
			if (m_free && m_data != nullptr)
				m_free(m_data);
		}

		void swap(Block& other) noexcept
		{
			using std::swap;
			swap(m_data, other.m_data);
			swap(m_bytes, other.m_bytes);
			swap(m_free, other.m_free);
		}

		inline uint8_t* data() const noexcept { return m_data; }
		inline size_t size() const noexcept { return m_bytes; }
		inline explicit operator bool() const noexcept { return m_data != nullptr; }

	private:
		uint8_t* m_data = nullptr;
		size_t m_bytes = 0;
		Deleter m_free = nullptr;
	};

	using BlockPtr = std::shared_ptr<Block>;
} // namespace marv
