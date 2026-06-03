/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/details/tracking.h"

#include "marv/details/log.h"
#include <cstdint>
#include <cstring>

namespace marv
{
	namespace details
	{
#if MARV_TRACK_LEVEL >= 3
		namespace
		{
			// Guard pattern written into the unused slack of an allocation at
			// Tier 3, checked on free to catch small write-past-the-end bugs.
			constexpr uint8_t GuardByte = 0x5A;
		} // namespace
#endif

		void Tracker::onAllocate(void* ptr, size_t size, size_t capacity, const SourceLocation& loc)
		{
			{
				std::lock_guard<std::mutex> lk(m_mutex);
				m_live[ptr] = Record{size, capacity, loc};
			}
#if MARV_TRACK_LEVEL >= 3
			if (capacity > size)
				std::memset(static_cast<uint8_t*>(ptr) + size, GuardByte, capacity - size);
#endif
		}

		bool Tracker::onDeallocate(void* ptr)
		{
			Record rec;
			{
				std::lock_guard<std::mutex> lk(m_mutex);
				auto it = m_live.find(ptr);
				if (it == m_live.end())
				{
					logf(LogLevel::Error, "double-free or foreign free of pointer %p", ptr);
					return false;
				}
				rec = it->second;
				m_live.erase(it);
			}
#if MARV_TRACK_LEVEL >= 3
			if (rec.capacity > rec.size)
			{
				const uint8_t* guard = static_cast<const uint8_t*>(ptr) + rec.size;
				for (size_t i = 0; i < rec.capacity - rec.size; ++i)
				{
					if (guard[i] != GuardByte)
					{
						logf(LogLevel::Error,
						     "buffer overflow: %zu-byte allocation at %p written past its end "
						     "(allocated at %s:%d)",
						     rec.size, ptr, rec.loc.file, rec.loc.line);
						break;
					}
				}
			}
#endif
			return true;
		}

		size_t Tracker::liveCount() const
		{
			std::lock_guard<std::mutex> lk(m_mutex);
			return m_live.size();
		}

		void Tracker::reportLeaks() const
		{
			std::lock_guard<std::mutex> lk(m_mutex);
			for (const auto& entry : m_live)
			{
				const Record& r = entry.second;
				logf(LogLevel::Error, "leak: %zu bytes at %p allocated at %s:%d (%s)",
				     r.size, entry.first, r.loc.file, r.loc.line, r.loc.function);
			}
		}
	} // namespace details
} // namespace marv
