#include "test_cli_support.h"

#include "enhanced_codes_line.h"

namespace {

std::string line_of(const ecuio_module_codes_t& r,
                    const ecuio_channel_diagnostics_t* standard = nullptr)
{
    std::vector<char> buf(cli::kEnhancedCodesLineBytes);
    cli::Line l(buf.data(), buf.size());
    cli::enhanced_codes_line(l, r, standard);
    return std::string(l.data(), l.size());
}

} // namespace

TEST(CliEnhancedCodesTest, ARefusalCarriesItsReplyAndNoCodes)
{
    ecuio_module_codes_t r{};
    r.flags = ECUIO_MODULE_CODES_ASKABLE | ECUIO_MODULE_CODES_COMPLETE;
    r.rx_id = 0x7E9;
    r.read_id = 1;
    r.mask = 0xAF;
    r.count_outcome = ECUIO_DIAG_REFUSED;
    r.count_nrc = 0x12;
    r.list_outcome = ECUIO_DIAG_REFUSED;
    r.list_nrc = 0x7F;
    const std::string line = line_of(r);
    EXPECT_NE(line.find("\"count\":{\"outcome\":\"refused\",\"reply\":"
                        "\"7F 19 12\"}"),
              std::string::npos)
        << line;
    EXPECT_NE(line.find("\"list\":{\"outcome\":\"refused\",\"reply\":"
                        "\"7F 19 7F\"}"),
              std::string::npos)
        << line;
    EXPECT_EQ(line.find("\"codes\""), std::string::npos);
}

