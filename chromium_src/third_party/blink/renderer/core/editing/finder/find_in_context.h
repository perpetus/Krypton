// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_EDITING_FINDER_FIND_IN_CONTEXT_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_EDITING_FINDER_FIND_IN_CONTEXT_H_

#include "third_party/blink/public/mojom/frame/find_in_page.mojom-blink-forward.h"
#include "third_party/blink/renderer/core/editing/ephemeral_range.h"
#include "third_party/blink/renderer/core/editing/finder/find_options.h"
#include "third_party/blink/renderer/core/editing/position.h"
#include "third_party/blink/renderer/platform/wtf/text/wtf_string.h"

namespace blink {

// A find-in-page whose matches depend on the text around them, or on where they
// are: a regular expression, whole words, or only in the selection. It can't
// start in the middle of a block, where the rest would look like all of it. So
// it searches whole blocks and leaves out what isn't in the range.
bool FindsInContext(const mojom::blink::FindOptions& options);

// Adds what such a search needs to know of `options`.
FindOptions WithContext(FindOptions find_options,
                        const mojom::blink::FindOptions& options);

// The start of the block of text that a search from `position` would be in.
PositionInFlatTree StartOfFindBlock(const PositionInFlatTree& position);

// The match in `scope` that comes after `reference`, or before it, as the
// options say. A null reference stands for either end. A search that may start
// in the reference can return exactly that.
EphemeralRangeInFlatTree FindRangeInContext(
    const String& search_text,
    const EphemeralRangeInFlatTree& reference,
    const EphemeralRangeInFlatTree& scope,
    FindOptions options,
    bool* wrapped_around);

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_EDITING_FINDER_FIND_IN_CONTEXT_H_
