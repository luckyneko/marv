/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

// Umbrella header for marv — the C++ memory allocation, recycling and
// verification library. Pull this in to get the whole public surface; the
// individual headers (block.h, buffer.h, arena.h, pool.h, allocator.h) can
// also be included directly.
//
// The public API lives in namespace marv; implementation detail lives in
// marv::details. See CLAUDE.md for the architecture and WORK.md for the
// milestone backlog.

#include "marv/align.h"
#include "marv/allocator.h"
#include "marv/arena.h"
#include "marv/block.h"
#include "marv/buffer.h"
#include "marv/config.h"
#include "marv/details/log.h"
#include "marv/facade.h"
#include "marv/pool.h"
#include "marv/source_location.h"
#include "marv/version.h"
