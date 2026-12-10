// floatype: offers how an English word is spelled (#57). For a composition
// typed with the keys of a word that english_words.txt or the presets give a
// spelling (Apple for apple, GitHub for github), the spelling is the first
// of the predictions and the second candidate of a conversion: the first one
// stays what it was, so that neither a live conversion nor zenz takes the
// spelling of a word that only offers it (とよた stays トヨタ).
// It runs before PinnedWordRewriter, which takes out what the user hid.

#ifndef MOZC_REWRITER_ENGLISH_SPELLING_REWRITER_H_
#define MOZC_REWRITER_ENGLISH_SPELLING_REWRITER_H_

#include "converter/segments.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"

namespace mozc {

class EnglishSpellingRewriter : public RewriterInterface {
 public:
  // All, with mixed English input on.
  int capability(const ConversionRequest& request) const override;

  // shortcut: only where the keys are the whole composition, and a conversion
  // is one segment (での of deno is two: the predictions still offer Deno).
  // Offer it over several segments if users miss it there.
  bool Rewrite(const ConversionRequest& request,
               Segments* segments) const override;
};

}  // namespace mozc

#endif  // MOZC_REWRITER_ENGLISH_SPELLING_REWRITER_H_
