// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "third_party/blink/renderer/core/editing/finder/find_in_context.h"

#include <algorithm>

#include "third_party/blink/public/mojom/frame/find_in_page.mojom-blink.h"
#include "third_party/blink/renderer/core/dom/document.h"
#include "third_party/blink/renderer/core/dom/flat_tree_traversal.h"
#include "third_party/blink/renderer/core/dom/node.h"
#include "third_party/blink/renderer/core/editing/finder/find_buffer.h"
#include "third_party/blink/renderer/core/editing/finder/find_results.h"

namespace blink {
namespace {

// The first match in `range`, or the last one for a search backwards.
EphemeralRangeInFlatTree FindMatchBetween(
    const String& search_text,
    const EphemeralRangeInFlatTree& range,
    FindOptions options) {
  EphemeralRangeInFlatTree last_match;
  if (range.IsNull() || range.IsCollapsed()) {
    return last_match;
  }
  const PositionInFlatTree document_end =
      EphemeralRangeInFlatTree::RangeOfContents(range.GetDocument())
          .EndPosition();
  PositionInFlatTree block = StartOfFindBlock(range.StartPosition());
  while (block.IsNotNull() && block < range.EndPosition()) {
    FindBuffer buffer(EphemeralRangeInFlatTree(block, document_end),
                      RubySupport::kEnabledIfNecessary);
    for (const MatchResultIcu match :
         buffer.FindMatches(search_text, options)) {
      const EphemeralRangeInFlatTree found = buffer.RangeFromBufferIndex(
          match.start, match.start + match.length);
      if (found.StartPosition() < range.StartPosition()) {
        continue;
      }
      if (found.EndPosition() > range.EndPosition()) {
        return last_match;
      }
      // A match that spans tree scopes can't be shown.
      if (ToPositionInDomTree(found.StartPosition()) ==
              ToPositionInDomTree(found.EndPosition()) ||
          found.StartPosition().AnchorNode()->GetTreeScope() !=
              found.EndPosition().AnchorNode()->GetTreeScope()) {
        continue;
      }
      if (!options.IsBackwards()) {
        return found;
      }
      last_match = found;
    }
    block = buffer.PositionAfterBlock();
  }
  return last_match;
}

}  // namespace

bool FindsInContext(const mojom::blink::FindOptions& options) {
  return options.whole_word || options.regex || options.in_selection;
}

FindOptions WithContext(FindOptions find_options,
                        const mojom::blink::FindOptions& options) {
  return find_options.SetRegex(options.regex)
      .SetRequireWordBoundedStart(options.whole_word)
      .SetRequireWordBoundedEnd(options.whole_word);
}

PositionInFlatTree StartOfFindBlock(const PositionInFlatTree& position) {
  Node* const node = position.NodeAsRangeFirstNode();
  Node* start = node ? FindBuffer::ForwardVisibleTextNode(*node) : nullptr;
  if (!start) {
    return position;
  }
  while (Node* before = FlatTreeTraversal::Previous(*start)) {
    before = FindBuffer::BackwardVisibleTextNode(*before);
    if (!before || !FindBuffer::IsInSameUninterruptedBlock(*before, *start)) {
      break;
    }
    start = before;
  }
  return PositionInFlatTree::FirstPositionInNode(*start);
}

EphemeralRangeInFlatTree FindRangeInContext(
    const String& search_text,
    const EphemeralRangeInFlatTree& reference,
    const EphemeralRangeInFlatTree& scope,
    FindOptions options,
    bool* wrapped_around) {
  if (search_text.empty() || scope.IsNull()) {
    return EphemeralRangeInFlatTree();
  }
  PositionInFlatTree start = scope.StartPosition();
  PositionInFlatTree end = scope.EndPosition();
  if (reference.IsNotNull()) {
    const bool inside = options.IsStartingInSelection();
    if (options.IsBackwards()) {
      end = std::min(
          end, inside ? reference.EndPosition() : reference.StartPosition());
    } else {
      start = std::max(
          start, inside ? reference.StartPosition() : reference.EndPosition());
    }
  }
  EphemeralRangeInFlatTree match;
  if (start < end) {
    match = FindMatchBetween(search_text, EphemeralRangeInFlatTree(start, end),
                             options);
  }
  if (match.IsNull() && options.IsWrappingAround()) {
    if (wrapped_around) {
      *wrapped_around = true;
    }
    match = FindMatchBetween(search_text, scope, options);
  }
  return match;
}

}  // namespace blink
