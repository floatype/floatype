// floatype: the candidates of the external dictionaries (#58), the .tsv files
// in ~/.config/floatype/dictionaries.
//
// A conversion whose whole reading is one a file gives has that reading's
// candidates below its first one. Where the conversion cut the reading into
// several segments, a candidate takes them all (ひゃくなな as one HK-107),
// with the segments left as they were.
//
// Only a conversion: predictions show none. The first candidate stays, so
// neither a live conversion nor zenz shows one unasked, and it runs after
// PinnedWordRewriter, so that nothing moves one first: a candidate over
// several segments is the user's to pick. Picking one teaches nothing, a
// candidate the user hid is not offered, and none is in secret mode.
//
// The one the user pinned (#28) is first, where the reading is one segment:
// PinnedWordRewriter has run by then, so the pin is put here.

#ifndef MOZC_REWRITER_EXTERNAL_DICTIONARY_REWRITER_H_
#define MOZC_REWRITER_EXTERNAL_DICTIONARY_REWRITER_H_

#include "converter/segments.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {

class ExternalDictionaryRewriter : public RewriterInterface {
 public:
  int capability(const ConversionRequest& request) const override;
  bool Rewrite(const ConversionRequest& request,
               Segments* segments) const override;
};

}  // namespace mozc

#endif  // MOZC_REWRITER_EXTERNAL_DICTIONARY_REWRITER_H_
