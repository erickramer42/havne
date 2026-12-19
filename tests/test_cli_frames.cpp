
#include "test_cli_support.h"
#include "transfer/frames_lines.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace {
std::string why_of(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::FramesArgs fr;
    std::string why;
    EXPECT_FALSE(cli::parse_frames(a.argc(), a.argv.data(), fr, &why));
    return why;
}

} // namespace

TEST(CliFramesTest, BadArgumentsSayWhy)
{
    EXPECT_EQ(why_of({"havne-cli", "frames"}),
              "frames needs a recording's folder");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "b"}),
              "frames takes one recording");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--to", "0"}),
              "--to takes seconds after 0");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--from", "2", "--to", "1"}),
              "--to comes before --from");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--from", "-1"}),
              "--from takes seconds, 0 or more");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--to", "soon"}),
              "--to takes seconds, 0 or more");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--raw"}),
              "unexpected '--raw'");
    EXPECT_EQ(why_of({"havne-cli", "frames", "a", "--from"}),
              "unexpected '--from'");
}

