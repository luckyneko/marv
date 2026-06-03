/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"
#include <atomic>
#include <cstdint>

namespace marv
{
	namespace details
	{
		// A lock-free intrusive Treiber stack. Nodes must expose a
		// `std::atomic<T*> next` member; the stack threads them through their
		// own `next` and stores only the head. push()/pop() are a CAS loop.
		// `next` is atomic because a thread holding a stale head may read
		// head->next while another thread that has since popped and re-pushed
		// that node writes it — a genuine race the tag alone doesn't remove.
		// It's accessed relaxed: the head's release/acquire pair already orders
		// a freshly-pushed node's `next` ahead of the reader that observes it.
		//
		// ABA: the Pool recycles chunks (pop, hand out, later push the same
		// node back), which is exactly the pattern that breaks a naive Treiber
		// stack — a node popped and re-pushed by other threads between this
		// thread's head read and its CAS would let a stale `next` slip in. We
		// defeat it with a tagged head: an (pointer, counter) pair updated by a
		// double-width CAS, the counter bumped on every successful op so the
		// pair never repeats. Nodes are never freed while the owning Pool lives
		// (they live in pages until flush/destroy), so dereferencing head->next
		// is always reading live memory — the tag closes the only remaining
		// hazard.
		//
		// The 16-byte atomic is inline (lock-free) on x86-64 (CMPXCHG16B) and
		// AArch64; on platforms where it isn't, the standard library falls back
		// to a lock, which is still correct.
		template <typename T>
		class FreeList
		{
		public:
			FreeList() = default;
			FreeList(const FreeList&) = delete;
			FreeList& operator=(const FreeList&) = delete;

			void push(T* node)
			{
				Head head = m_head.load(std::memory_order_relaxed);
				Head desired;
				desired.ptr = node;
				do
				{
					node->next.store(head.ptr, std::memory_order_relaxed);
					desired.tag = head.tag + 1;
				} while (!m_head.compare_exchange_weak(head, desired,
				                                        std::memory_order_release,
				                                        std::memory_order_relaxed));
			}

			// Pop the head node, or null if the stack is empty.
			T* pop()
			{
				Head head = m_head.load(std::memory_order_acquire);
				Head desired;
				while (head.ptr != nullptr)
				{
					desired.ptr = head.ptr->next.load(std::memory_order_relaxed);
					desired.tag = head.tag + 1;
					// acq_rel on success: ACQUIRE to order our read of head's
					// data with the push that created it, and RELEASE because
					// this store republishes a node (head->next) that other
					// poppers will dereference — without it, a node re-exposed
					// as head doesn't carry forward the happens-before from its
					// construction. acquire on failure so the reloaded head is
					// safe to dereference on the next iteration.
					if (m_head.compare_exchange_weak(head, desired,
					                                 std::memory_order_acq_rel,
					                                 std::memory_order_acquire))
						return head.ptr;
				}
				return nullptr;
			}

			inline bool empty() const
			{
				return m_head.load(std::memory_order_acquire).ptr == nullptr;
			}

		private:
			// (pointer, counter) pair compared and swapped atomically as one
			// 16-byte word. The counter is what makes ABA impossible.
			struct Head
			{
				T* ptr = nullptr;
				uintptr_t tag = 0;
			};

			std::atomic<Head> m_head{Head{}};
		};
	} // namespace details
} // namespace marv
