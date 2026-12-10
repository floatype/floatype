#include "rewriter/english_spelling_rewriter.h"

#include <initializer_list>
#include <memory>
#include <string>

#include "base/file/temp_dir.h"
#include "base/file_util.h"
#include "composer/composer.h"
#include "composer/table.h"
#include "config/config_handler.h"
#include "converter/segments.h"
#include "floatype/config/settings_file.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "request/conversion_request.h"
#include "testing/gmock.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace {

class EnglishSpellingRewriterTest : public ::testing::Test {
 protected:
  void SetUp() override {
    floatype::SetUserFilesDir(dir_.path(), /*report_errors=*/false);
    ASSERT_OK(FileUtil::SetContents(
        FileUtil::JoinPath(dir_.path(), floatype::kEnglishWordsFile),
        "GitHub\n?Toyota\n?Apple\njest\n"));
    config_.set_mixed_english(true);
    table_->InitializeWithRequestAndConfig(request_, config_);
  }
  void TearDown() override { floatype::SetUserFilesDir("", false); }

  // The candidates of a composition typed with `keys`, whose one segment
  // had `values`, after the rewriter.
  std::string Rewritten(const std::string& keys,
                        std::initializer_list<std::string> values,
                        ConversionRequest::RequestType type) {
    composer::Composer composer(table_, request_, config_);
    for (const char c : keys) {
      commands::KeyEvent key;
      key.set_key_code(c);
      composer.InsertCharacterKeyEvent(key);
    }
    Segments segments;
    Segment* segment = segments.add_segment();
    segment->set_key(composer.GetQueryForConversion());
    for (const std::string& value : values) {
      converter::Candidate* candidate = segment->add_candidate();
      candidate->key = segment->key();
      candidate->content_key = segment->key();
      candidate->value = value;
      candidate->content_value = value;
    }
    const ConversionRequest request = ConversionRequestBuilder()
                                          .SetComposer(composer)
                                          .SetRequest(request_)
                                          .SetConfig(config_)
                                          .SetRequestType(type)
                                          .Build();
    const EnglishSpellingRewriter rewriter;
    if (rewriter.capability(request) != RewriterInterface::NOT_AVAILABLE) {
      rewriter.Rewrite(request, &segments);
    }
    std::string out;
    for (size_t i = 0; i < segment->candidates_size(); ++i) {
      out += (i == 0 ? "" : " ") + segment->candidate(i).value;
    }
    return out;
  }

  TempDirectory dir_ = TempDirectory::Default().CreateTempDirectory().value();
  commands::Request request_;
  config::Config config_ = config::ConfigHandler::DefaultConfig();
  std::shared_ptr<composer::Table> table_ = std::make_shared<composer::Table>();
};

TEST_F(EnglishSpellingRewriterTest, ASpellingIsTheFirstPrediction) {
  EXPECT_EQ(Rewritten("toyota", {"トヨタ自動車", "豊田"},
                      ConversionRequest::SUGGESTION),
            "Toyota トヨタ自動車 豊田");
  EXPECT_EQ(Rewritten("toyota", {"トヨタ自動車"}, ConversionRequest::PREDICTION),
            "Toyota トヨタ自動車");
  EXPECT_EQ(Rewritten("apple", {}, ConversionRequest::SUGGESTION), "Apple")
      << "a prediction that found nothing";
  EXPECT_EQ(Rewritten("github", {"ぎてゅb"}, ConversionRequest::SUGGESTION),
            "GitHub ぎてゅb")
      << "a word written so on its own offers its spelling too";
  EXPECT_EQ(Rewritten("toyota", {"豊田", "Toyota"},
                      ConversionRequest::SUGGESTION),
            "Toyota 豊田")
      << "one already there moves";
}

TEST_F(EnglishSpellingRewriterTest, ASpellingIsTheSecondOfAConversion) {
  EXPECT_EQ(Rewritten("toyota", {"トヨタ", "豊田", "とよた"},
                      ConversionRequest::CONVERSION),
            "トヨタ Toyota 豊田 とよた");
  EXPECT_EQ(Rewritten("toyota", {"Toyota", "トヨタ", "豊田"},
                      ConversionRequest::CONVERSION),
            "トヨタ Toyota 豊田")
      << "never the first, which a live conversion shows";
  EXPECT_EQ(Rewritten("toyota", {"トヨタ", "Toyota"},
                      ConversionRequest::CONVERSION),
            "トヨタ Toyota");
  EXPECT_EQ(Rewritten("toyota", {"Toyota"}, ConversionRequest::CONVERSION),
            "Toyota")
      << "the only candidate stays";
}

TEST_F(EnglishSpellingRewriterTest, LeavesOtherCompositionsAlone) {
  EXPECT_EQ(Rewritten("toyotano", {"トヨタの"}, ConversionRequest::SUGGESTION),
            "トヨタの")
      << "more than the word";
  EXPECT_EQ(Rewritten("jest", {"じぇst"}, ConversionRequest::SUGGESTION),
            "じぇst")
      << "a word with no spelling";
  EXPECT_EQ(Rewritten("kikai", {"機会"}, ConversionRequest::SUGGESTION), "機会");
  config_.set_mixed_english(false);
  EXPECT_EQ(Rewritten("toyota", {"豊田"}, ConversionRequest::SUGGESTION), "豊田");
}

}  // namespace
}  // namespace mozc
