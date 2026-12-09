#include "rewriter/external_dictionary_rewriter.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>

#include "base/file/temp_dir.h"
#include "base/file_util.h"
#include "config/config_handler.h"
#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "floatype/config/settings_file.h"
#include "floatype/zenz/zenz_memory.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "request/conversion_request.h"
#include "rewriter/rewriter_interface.h"
#include "testing/gmock.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace {

class ExternalDictionaryRewriterTest
    : public testing::TestWithTempUserProfile {
 protected:
  void SetUp() override {
    floatype::SetUserFilesDir(dir_.path(), /*report_errors=*/false);
    const std::string folder = FileUtil::JoinPath(dir_.path(), "dictionaries");
    ASSERT_OK(FileUtil::CreateDirectory(folder));
    ASSERT_OK(FileUtil::SetContents(
        FileUtil::JoinPath(folder, "parts.tsv"),
        "かいぎ\tKAIGI-2026\n"
        "かいぎ\t懐疑\n"
        "ひゃくなな\tHK-107\n"
        "ひゃくなな\t百ナナ\n"
        "ひゃくなな\tHK-107B\n"
        "ひゃく\tHK-100\n"));
  }
  void TearDown() override { floatype::SetUserFilesDir("", false); }

  // A segment for `key` with candidates of `values` in order.
  static void AddSegment(Segments& segments, const std::string& key,
                         std::initializer_list<std::string> values) {
    Segment* segment = segments.add_segment();
    segment->set_key(key);
    for (const std::string& value : values) {
      converter::Candidate* candidate = segment->add_candidate();
      candidate->key = key;
      candidate->content_key = key;
      candidate->value = value;
      candidate->content_value = value;
    }
  }

  bool Rewrite(Segments& segments,
               ConversionRequest::RequestType type =
                   ConversionRequest::CONVERSION) const {
    const ConversionRequest request = ConversionRequestBuilder()
                                          .SetRequest(request_)
                                          .SetConfig(config_)
                                          .SetRequestType(type)
                                          .Build();
    const ExternalDictionaryRewriter rewriter;
    // As the merged rewriter asks: a conversion's rewriter for a conversion.
    return type == ConversionRequest::CONVERSION &&
           (rewriter.capability(request) & RewriterInterface::CONVERSION) &&
           rewriter.Rewrite(request, &segments);
  }

  // The candidates of a segment, one that takes N segments as "value/N".
  static std::string Candidates(const Segment& segment) {
    std::string out;
    for (size_t i = 0; i < segment.candidates_size(); ++i) {
      const converter::Candidate& candidate = segment.candidate(i);
      out += (i == 0 ? "" : " ") + candidate.value;
      if (candidate.converted_segment_count != 1) {
        out += "/" + std::to_string(candidate.converted_segment_count);
      }
    }
    return out;
  }

  TempDirectory dir_ = TempDirectory::Default().CreateTempDirectory().value();
  commands::Request request_;
  config::Config config_ = config::ConfigHandler::DefaultConfig();
};

TEST_F(ExternalDictionaryRewriterTest, OffersItsCandidatesBelowTheFirst) {
  Segments segments;
  AddSegment(segments, "かいぎ", {"会議", "懐疑", "回議"});
  ASSERT_TRUE(Rewrite(segments));
  const Segment& segment = segments.conversion_segment(0);
  // 懐疑 is the conversion's own already.
  EXPECT_EQ(Candidates(segment), "会議 KAIGI-2026 懐疑 回議");
  const converter::Candidate& offered = segment.candidate(1);
  EXPECT_EQ(offered.key, "かいぎ");
  EXPECT_EQ(offered.content_key, "かいぎ");
  EXPECT_EQ(offered.content_value, "KAIGI-2026");
  // Picking it teaches nothing, and it is written as the file has it.
  constexpr uint32_t kAsWritten = converter::Attribute::NO_LEARNING |
                                  converter::Attribute::NO_VARIANTS_EXPANSION |
                                  converter::Attribute::NO_EXTRA_DESCRIPTION;
  EXPECT_EQ(offered.attributes & kAsWritten, kAsWritten);
  EXPECT_EQ(segment.candidate(0).attributes & kAsWritten, 0);
}

TEST_F(ExternalDictionaryRewriterTest, ACandidateTakesAllTheSegments) {
  Segments segments;
  AddSegment(segments, "ひゃく", {"百", "100"});
  AddSegment(segments, "なな", {"ナナ", "七"});
  ASSERT_TRUE(Rewrite(segments));
  // 百ナナ is what the conversion writes as it is; HK-100 reads a part only.
  EXPECT_EQ(Candidates(segments.conversion_segment(0)),
            "百 HK-107/2 HK-107B/2 100");
  EXPECT_EQ(Candidates(segments.conversion_segment(1)), "ナナ 七");
  const converter::Candidate& offered =
      segments.conversion_segment(0).candidate(1);
  EXPECT_EQ(offered.key, "ひゃくなな");
  EXPECT_EQ(offered.content_key, "ひゃくなな");
}

TEST_F(ExternalDictionaryRewriterTest, OnlyTheWholeReading) {
  Segments segments;
  AddSegment(segments, "ひゃく", {"百"});
  AddSegment(segments, "ななです", {"ナナです"});
  EXPECT_FALSE(Rewrite(segments));
  EXPECT_EQ(Candidates(segments.conversion_segment(0)), "百");

  // A history segment is not part of what is read.
  Segments after;
  AddSegment(after, "ひゃく", {"百"});
  after.mutable_segment(0)->set_segment_type(Segment::HISTORY);
  AddSegment(after, "かいぎ", {"会議"});
  ASSERT_TRUE(Rewrite(after));
  EXPECT_EQ(Candidates(after.conversion_segment(0)), "会議 KAIGI-2026 懐疑");
  EXPECT_EQ(Candidates(after.history_segment(0)), "百");
}

TEST_F(ExternalDictionaryRewriterTest, NotForPredictionsNorInSecretMode) {
  Segments predicted;
  AddSegment(predicted, "かいぎ", {"会議"});
  EXPECT_FALSE(Rewrite(predicted, ConversionRequest::PREDICTION));
  EXPECT_FALSE(Rewrite(predicted, ConversionRequest::SUGGESTION));
  EXPECT_EQ(Candidates(predicted.conversion_segment(0)), "会議");

  config_.set_incognito_mode(true);
  Segments secret;
  AddSegment(secret, "かいぎ", {"会議"});
  EXPECT_FALSE(Rewrite(secret));
  EXPECT_EQ(Candidates(secret.conversion_segment(0)), "会議");
}

TEST_F(ExternalDictionaryRewriterTest, ACandidateTheUserHidIsNotOffered) {
  floatype::ZenzMemory::Hidden().Add("ひゃくなな", "HK-107");
  Segments segments;
  AddSegment(segments, "ひゃく", {"百"});
  AddSegment(segments, "なな", {"ナナ"});
  ASSERT_TRUE(Rewrite(segments));
  EXPECT_EQ(Candidates(segments.conversion_segment(0)), "百 HK-107B/2");
  floatype::ZenzMemory::Hidden().Remove("ひゃくなな", "HK-107");
}

TEST_F(ExternalDictionaryRewriterTest, APinnedCandidateOfOneSegmentIsFirst) {
  floatype::ZenzMemory::Pinned().Add("かいぎ", "KAIGI-2026");
  floatype::ZenzMemory::Pinned().Add("ひゃくなな", "HK-107");
  Segments segments;
  AddSegment(segments, "かいぎ", {"会議", "回議"});
  ASSERT_TRUE(Rewrite(segments));
  EXPECT_EQ(Candidates(segments.conversion_segment(0)),
            "KAIGI-2026 会議 懐疑 回議");
  EXPECT_EQ(segments.conversion_segment(0).candidate(0).description, "📌");
  EXPECT_TRUE(segments.conversion_segment(0).candidate(2).description.empty());

  // One that takes several segments stays below the first.
  Segments two;
  AddSegment(two, "ひゃく", {"百"});
  AddSegment(two, "なな", {"ナナ"});
  ASSERT_TRUE(Rewrite(two));
  EXPECT_EQ(Candidates(two.conversion_segment(0)), "百 HK-107/2 HK-107B/2");
  EXPECT_TRUE(two.conversion_segment(0).candidate(1).description.empty());
  floatype::ZenzMemory::Pinned().Clear();
}

}  // namespace
}  // namespace mozc
