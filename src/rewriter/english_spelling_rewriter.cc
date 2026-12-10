#include "rewriter/english_spelling_rewriter.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>

#include "absl/strings/ascii.h"
#include "absl/strings/string_view.h"
#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "floatype/english/english_words.h"
#include "protocol/config.pb.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {

int EnglishSpellingRewriter::capability(
    const ConversionRequest& request) const {
  return request.config().mixed_english() ? RewriterInterface::ALL
                                          : RewriterInterface::NOT_AVAILABLE;
}

bool EnglishSpellingRewriter::Rewrite(const ConversionRequest& request,
                                      Segments* segments) const {
  if (segments->conversion_segments_size() != 1) {
    return false;
  }
  // A word written in letters already has its keys in the case it shows.
  const std::string raw = request.composer().GetRawString();
  if (!std::all_of(raw.begin(), raw.end(), [](char c) {
        return absl::ascii_islower(static_cast<unsigned char>(c));
      })) {
    return false;
  }
  const std::shared_ptr<const floatype::EnglishWords> words =
      floatype::CurrentEnglishWords();
  const absl::string_view spelling = words->OfferedSpelling(raw);
  Segment* segment = segments->mutable_conversion_segment(0);
  if (spelling.empty() || segment->segment_type() == Segment::FIXED_VALUE) {
    return false;
  }
  const bool predicting =
      request.request_type() != ConversionRequest::CONVERSION;
  const size_t place =
      predicting ? 0 : std::min<size_t>(1, segment->candidates_size());
  for (size_t i = 0; i < segment->candidates_size(); ++i) {
    if (segment->candidate(i).value != spelling) {
      continue;
    }
    if (i == place || segment->candidates_size() == 1) {
      return false;
    }
    segment->move_candidate(i, place);
    return true;
  }
  converter::Candidate* candidate = segment->insert_candidate(place);
  if (candidate == nullptr) {
    return false;
  }
  // As the candidate beside it, so that the segment's costs stay in order.
  if (segment->candidates_size() > 1) {
    const converter::Candidate& beside =
        segment->candidate(place == 0 ? 1 : place - 1);
    candidate->lid = beside.lid;
    candidate->rid = beside.rid;
    candidate->cost = beside.cost;
    candidate->wcost = beside.wcost;
    candidate->structure_cost = beside.structure_cost;
  }
  candidate->key = segment->key();
  candidate->content_key = segment->key();
  candidate->value = std::string(spelling);
  candidate->content_value = std::string(spelling);
  // Offered each time, so nothing is to learn from picking it.
  candidate->attributes |= converter::Attribute::NO_VARIANTS_EXPANSION |
                           converter::Attribute::NO_EXTRA_DESCRIPTION |
                           converter::Attribute::NO_LEARNING;
  return true;
}

}  // namespace mozc
