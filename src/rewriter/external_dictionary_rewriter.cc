#include "rewriter/external_dictionary_rewriter.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "floatype/config/external_dictionary.h"
#include "floatype/zenz/zenz_memory.h"
#include "request/conversion_request.h"
#include "rewriter/pinned_word_rewriter.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {
namespace {

// A reading cut into more segments than this is not looked up.
constexpr size_t kMaxSegments = 16;

}  // namespace

int ExternalDictionaryRewriter::capability(
    const ConversionRequest& request) const {
  return RewriterInterface::CONVERSION;
}

bool ExternalDictionaryRewriter::Rewrite(const ConversionRequest& request,
                                         Segments* segments) const {
  const size_t size = segments->conversion_segments_size();
  if (size == 0 || size > kMaxSegments || request.incognito_mode()) {
    return false;
  }
  const std::shared_ptr<const floatype::ExternalDictionary> dictionary =
      floatype::CurrentExternalDictionary();
  if (dictionary->empty()) {
    return false;
  }
  // What the conversion reads, and what it writes as it is.
  std::string key, written;
  for (const Segment& segment : segments->conversion_segments()) {
    if (segment.candidates_size() == 0) {
      return false;
    }
    key += segment.key();
    written += segment.candidate(0).value;
  }
  const std::vector<std::string> values = dictionary->Candidates(key);
  if (values.empty()) {
    return false;
  }
  Segment* segment = segments->mutable_conversion_segment(0);
  const converter::Candidate first = segment->candidate(0);
  const uint16_t rid =
      segments->conversion_segment(size - 1).candidate(0).rid;
  const floatype::ZenzMemory& hidden = floatype::ZenzMemory::Hidden();
  const floatype::ZenzMemory& pinned = floatype::ZenzMemory::Pinned();
  bool modified = false;
  size_t place = 1;
  for (const std::string& value : values) {
    // What the conversion writes already stays the conversion's, and so does
    // a candidate of the one segment that writes it.
    bool offered = value == written || hidden.Contains(key, value);
    for (size_t i = 0; size == 1 && !offered && i < segment->candidates_size();
         ++i) {
      offered = segment->candidate(i).value == value;
    }
    if (offered) {
      continue;
    }
    // The word the user pinned for the reading goes first, as a pinned word
    // of Mozc's does (#28): of one segment, as the first candidates are.
    const bool pin = size == 1 &&
                     segment->segment_type() != Segment::FIXED_VALUE &&
                     pinned.Latest(key) == value;
    converter::Candidate* candidate =
        segment->insert_candidate(pin ? 0 : place);
    if (candidate == nullptr) {
      break;
    }
    ++place;
    modified = true;
    // As the conversion's first candidates, so that the costs stay in order.
    candidate->lid = first.lid;
    candidate->rid = rid;
    candidate->cost = first.cost;
    candidate->wcost = first.wcost;
    candidate->structure_cost = first.structure_cost;
    candidate->key = key;
    candidate->content_key = key;
    candidate->value = value;
    candidate->content_value = value;
    candidate->converted_segment_count = size;
    // Offered each time, as the file writes it.
    candidate->attributes |= converter::Attribute::NO_VARIANTS_EXPANSION |
                             converter::Attribute::NO_EXTRA_DESCRIPTION |
                             converter::Attribute::NO_LEARNING;
    if (pin) {
      PinnedWordRewriter::Mark(*candidate, true);
    }
  }
  return modified;
}

}  // namespace mozc
