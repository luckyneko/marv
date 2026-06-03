/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/marv.h"

namespace marv
{
	namespace details
	{
		// Translation-unit anchor so the static archive is never empty before
		// the out-of-line milestone code (defaultPool(), the facade impls, and
		// the Pool / Arena method bodies) lands here and in sibling sources.
		// Carries no semantics; removed once real symbols exist.
		int anchor = 0;
	} // namespace details
} // namespace marv
