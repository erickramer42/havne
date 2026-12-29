#include "../case_rows.h"
#include "sim_memory_support.h"

#include "../../../core/src/sim/sim_session.h"
#include "../../../core/src/sim/sim_uri.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {
using namespace sim_memory_test;

constexpr uint32_t kSector = ECUIO_SIM_FLASH_SECTOR_BYTES;
const Bytes kErased = {0x71, 0x01, 0xFF, 0x00};
const Bytes kCheck = {0x31, 0x01, 0xFF, 0x01};
const Bytes kPassed = {0x71, 0x01, 0xFF, 0x01, 0x00};
const Bytes kFailed = {0x71, 0x01, 0xFF, 0x01, 0x01};

Bytes erase_of(uint32_t address, uint32_t size)
{
    Bytes q = read_of(address, size, 4, 4);
    q[0] = 0x31;
    q.insert(q.begin() + 1, {0x01, 0xFF, 0x00});
    return q;
}

Bytes image_of(uint32_t size, uint8_t salt = 0)
{
    Bytes b(size);
    for (uint32_t i = 0; i < size; ++i) {
        b[i] = static_cast<uint8_t>(i * 29 + 11 + salt);
    }
    return b;
}

Node flash_node(const ecuio_sim_flash_faults& f = {})
{
    Node n;
    EXPECT_TRUE(ecuio_sim_flash_arm(n.s.flash, n.s.memory, f));
    EXPECT_EQ(n.ask({0x10, 0x02}), kProgramming);
    n.unlock();
    return n;
}

Bytes block_of(uint8_t counter, const Bytes& img, uint32_t at, uint32_t n)
{
    Bytes q = {0x36, counter};
    q.insert(q.end(), img.begin() + at, img.begin() + at + n);
    return q;
}

void open_sector(Node& n, uint32_t address)
{
    ASSERT_EQ(n.ask(erase_of(address, kSector)), kErased);
    ASSERT_EQ(n.ask(download_of(address, kSector)), kOpened);
}

void write_sector(Node& n, uint32_t address, const Bytes& img)
{
    open_sector(n, address);
    uint8_t counter = 1;
    for (uint32_t at = 0; at < kSector; at += 1024, ++counter) {
        ASSERT_EQ(n.ask(block_of(counter, img, at, 1024)),
                  (Bytes{0x76, counter}));
    }
    ASSERT_EQ(n.ask({0x37}), (Bytes{0x77}));
}

Bytes read_back(Node& n, uint32_t address, uint32_t size)
{
    EXPECT_EQ(n.ask(upload_of(address, size)), (Bytes{0x75, 0x20, 0x04, 0x02}));
    Bytes got;
    uint8_t counter = 1;
    while (got.size() < size) {
        const Bytes b = n.ask({0x36, counter++});
        if (b.size() < 2 || b[0] != 0x76) {
            ADD_FAILURE() << "the upload stopped";
            return got;
        }
        got.insert(got.end(), b.begin() + 2, b.end());
    }
    EXPECT_EQ(n.ask({0x37}), (Bytes{0x77}));
    return got;
}

CASE_ROWS(erased_sector, case_rows::None);

CASE_ROW(erased_sector, an_erased_sector_left_unwritten_fails_the_check,
         no_fixture)
{
    {
        Node n = flash_node();
        const Bytes img = image_of(kSector);
        write_sector(n, kCode + kSector, img);
        EXPECT_EQ(n.ask(kCheck), kPassed);
        EXPECT_EQ(read_back(n, kCode + kSector, kSector), img);
        const Bytes before = read_back(n, kCode, 16);
        for (uint32_t i = 0; i < 16; ++i) {
            EXPECT_EQ(before[i], ecuio_sim_memory_fill(kCode + i))
                << "a sector not erased keeps its bytes";
        }
        EXPECT_EQ(n.s.flash.erases, 1u);
        EXPECT_EQ(n.s.flash.downloads, 1u);
    }
    Node n = flash_node();
    ASSERT_EQ(n.ask(erase_of(kCode, 2 * kSector)), kErased);
    EXPECT_EQ(read_back(n, kCode, 4), (Bytes{0xFF, 0xFF, 0xFF, 0xFF}));
    write_sector(n, kCode, image_of(kSector));
    EXPECT_EQ(n.ask(kCheck), kFailed);
    write_sector(n, kCode + kSector, image_of(kSector, 3));
    EXPECT_EQ(n.ask(kCheck), kPassed);
}

CASE_ROWS(refusals_come, case_rows::None);

CASE_ROW(refusals_come, the_refusals_come_in_their_order, no_fixture)
{
    Node off;
    ASSERT_TRUE(ecuio_sim_flash_arm(off.s.flash, off.s.memory, {}));
    EXPECT_EQ(off.ask(erase_of(kCode, kSector)), nrc(0x31, 0x7F))
        << "outside the programming session";
    ASSERT_EQ(off.ask({0x10, 0x02}), kProgramming);
    EXPECT_EQ(off.ask(erase_of(kCode, kSector)), nrc(0x31, 0x33)) << "locked";

    Node n = flash_node();
    EXPECT_EQ(n.ask(erase_of(kCode + 16, kSector)), nrc(0x31, 0x31))
        << "not on a sector's start";
    EXPECT_EQ(n.ask(erase_of(kCode, kSector + 1)), nrc(0x31, 0x31));
    EXPECT_EQ(n.ask(download_of(kCode, kSector)), nrc(0x34, 0x70))
        << "a sector not erased takes no download";
    ASSERT_EQ(n.ask(erase_of(kCode, kSector)), kErased);
    Bytes compressed = download_of(kCode, kSector);
    compressed[1] = 0x11;
    EXPECT_EQ(n.ask(compressed), nrc(0x34, 0x31));
    ASSERT_EQ(n.ask(download_of(kCode, kSector)), kOpened);
    EXPECT_EQ(n.ask(download_of(kCode, kSector)), nrc(0x34, 0x22))
        << "one download at a time";
    EXPECT_EQ(n.ask(erase_of(kCode, kSector)), nrc(0x31, 0x22))
        << "no erase under a download";
    const Bytes img = image_of(kSector);
    EXPECT_EQ(n.ask(block_of(2, img, 0, 1024)), nrc(0x36, 0x73));
    EXPECT_EQ(n.ask({0x37}), nrc(0x37, 0x24))
        << "an exit before the last block";
    EXPECT_EQ(n.ask(kCheck), kFailed) << "a check under a download fails";
}

CASE_ROW(refusals_come, each_fault_strikes_where_it_is_named, no_fixture)
{
    const Bytes img = image_of(kSector);
    struct Row {
        bool ecuio_sim_flash_faults::* fault;
        std::vector<Bytes> replies;
    };
    const Row rows[] = {
        {&ecuio_sim_flash_faults::counter, {nrc(0x36, 0x73), {0x76, 0x01}}},
        {&ecuio_sim_flash_faults::volts, {nrc(0x36, 0x93), {0x76, 0x01}}},
        {&ecuio_sim_flash_faults::general, {{0x76, 0x01}, nrc(0x36, 0x72)}},
        {&ecuio_sim_flash_faults::silent, {{0x76, 0x01}, {0x76, 0x02}, {}}},
    };
    for (const Row& row : rows) {
        ecuio_sim_flash_faults f;
        f.*row.fault = true;
        Node n = flash_node(f);
        open_sector(n, kCode);
        uint8_t counter = 1;
        for (const Bytes& reply : row.replies) {
            SCOPED_TRACE(&reply - row.replies.data());
            EXPECT_EQ(n.ask(block_of(counter, img, (counter - 1) * 1024, 1024)),
                      reply);
            counter += reply.size() == 2 ? 1 : 0;
        }
        if (f.silent) {
            EXPECT_EQ(n.ask(kCheck), Bytes{}) << "the power is gone";
        }
    }

    ecuio_sim_flash_faults f;
    f.erase = true;
    Node erase = flash_node(f);
    EXPECT_EQ(erase.ask(erase_of(kCode, kSector)), nrc(0x31, 0x22));

    f = {};
    f.check = true;
    Node check = flash_node(f);
    write_sector(check, kCode, img);
    EXPECT_EQ(check.ask(kCheck), kFailed);
}

CASE_ROW(refusals_come, the_uris_flash_key_takes_its_words, no_fixture)
{
    ecuio_sim_config c;
    char why[256] = {};
    ASSERT_EQ(ecuio_sim_parse_uri("mock://sim?flash=counter,silent", &c, why,
                                  sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_TRUE(c.flash);
    EXPECT_TRUE(c.flash_faults.counter);
    EXPECT_TRUE(c.flash_faults.silent);
    EXPECT_FALSE(c.flash_faults.general);
    EXPECT_EQ(ecuio_sim_parse_uri("mock://sim?flash=burn", &c, why, sizeof why),
              ecuio_sim_uri_result::bad);
    EXPECT_STREQ(why, "flash takes 1, or counter, general, volts, check, "
                      "erase, silent, boot[:<sector>], locked, bootid and "
                      "pending:<ms>, comma-separated");
    ASSERT_EQ(
        ecuio_sim_parse_uri("mock://sim?flash=boot:3,locked,bootid,pending:250",
                            &c, why, sizeof why),
        ecuio_sim_uri_result::ok)
        << why;
    EXPECT_TRUE(c.flash_faults.bootid);
    EXPECT_TRUE(c.flash_faults.boot);
    EXPECT_EQ(c.flash_faults.boot_erased, 3u);
    EXPECT_TRUE(c.flash_faults.locked);
    EXPECT_EQ(c.flash_faults.pending_ms, 250u);
    for (const char* bad :
         {"mock://sim?flash=boot:17", "mock://sim?flash=boot:-1",
          "mock://sim?flash=pending", "mock://sim?flash=pending:600001",
          "mock://sim?flash=boot:x"}) {
        EXPECT_EQ(ecuio_sim_parse_uri(bad, &c, why, sizeof why),
                  ecuio_sim_uri_result::bad)
            << bad;
    }
    EXPECT_EQ(ecuio_sim_parse_uri("replay://C:/x?flash=1", &c, why, sizeof why),
              ecuio_sim_uri_result::bad)
        << "a replay ECU has no memory to write";
}

CASE_ROW(refusals_come, a_request_reaching_the_bootloader_marks_it, no_fixture)
{
    constexpr uint32_t boot = ECUIO_SIM_FLASH_BOOT_ADDRESS;
    Node n = flash_node();
    EXPECT_EQ(n.ask(download_of(kCode, kSector)),
              nrc(0x34, ECUIO_SIM_NRC_UPLOAD));
    EXPECT_FALSE(n.s.flash.boot_struck) << "a code sector, unerased";
    EXPECT_EQ(n.ask(erase_of(boot + ECUIO_SIM_FLASH_BOOT_BYTES - 1, 2)),
              nrc(0x31, ECUIO_SIM_NRC_RANGE));
    EXPECT_TRUE(n.s.flash.boot_struck);
}

TEST(SimFlashTest, TheRefusalsComeInTheirOrder)
{
    CASE_ROWS_RUN(refusals_come);
}

CASE_ROW(erased_sector,
         a_part_written_module_answers_as_its_bootloader_until_checked,
         no_fixture)
{
    ecuio_sim_flash_faults f;
    f.boot = true;
    f.boot_erased = 1;
    Node n;
    ASSERT_TRUE(ecuio_sim_flash_arm(n.s.flash, n.s.memory, f));
    EXPECT_EQ(n.ask({0x01, 0x00}), nrc(0x01, 0x11));
    EXPECT_EQ(n.ask({0x22, 0xF1, 0x90}), nrc(0x22, 0x11));
    EXPECT_EQ(n.ask({0x01, 0x0C}, true), Bytes{}) << "no functional answer";
    EXPECT_EQ(n.ask({0x3E, 0x00}), (Bytes{0x7E, 0x00}));
    ASSERT_EQ(n.ask({0x10, 0x02}), kProgramming);
    n.unlock();
    EXPECT_EQ(read_back(n, kCode, 4)[0], ecuio_sim_memory_fill(kCode))
        << "the first sector is kept";
    EXPECT_EQ(read_back(n, kCode + 2 * kSector, 4)[0],
              ecuio_sim_memory_fill(kCode + 2 * kSector))
        << "and the third";
    EXPECT_EQ(read_back(n, kCode + kSector, 4),
              (Bytes{0xFF, 0xFF, 0xFF, 0xFF}));
    EXPECT_EQ(n.ask(kCheck), kFailed);
    EXPECT_EQ(n.ask({0x11, 0x01}), (Bytes{0x51, 0x01}));
    EXPECT_EQ(n.ask({0x01, 0x00}), Bytes{}) << "silent while it restarts";
    n.now += ECUIO_SIM_REBOOT_US;
    EXPECT_EQ(n.ask({0x01, 0x00}), nrc(0x01, 0x11))
        << "a failed check keeps the bootloader";

    ASSERT_EQ(n.ask({0x10, 0x02}), kProgramming);
    n.unlock();
    for (uint32_t i = 1; i < ECUIO_SIM_FLASH_SECTORS; ++i) {
        write_sector(n, kCode + i * kSector, image_of(kSector));
    }
    EXPECT_EQ(n.ask(kCheck), kPassed);
    EXPECT_EQ(n.ask({0x01, 0x00}), nrc(0x01, 0x11))
        << "still in the programming session";
    EXPECT_EQ(n.ask({0x11, 0x01}), (Bytes{0x51, 0x01}));
    EXPECT_EQ(n.ask({0x01, 0x00}), Bytes{}) << "silent while it restarts";
    n.now += ECUIO_SIM_REBOOT_US;
    const Bytes app = n.ask({0x01, 0x00});
    ASSERT_FALSE(app.empty());
    EXPECT_EQ(app[0], 0x41) << "the application runs again";
}

CASE_ROW(erased_sector,
         a_bootloader_under_bootid_answers_the_hardware_id_in_programming,
         no_fixture)
{
    ecuio_sim_flash_faults f;
    f.boot = true;
    f.bootid = true;
    Node n;
    ASSERT_TRUE(ecuio_sim_flash_arm(n.s.flash, n.s.memory, f));
    const Bytes ask = {0x22, 0xD2, 0x20};
    EXPECT_EQ(n.ask(ask), nrc(0x22, 0x11)) << "outside programming";
    ASSERT_EQ(n.ask({0x10, 0x02}), kProgramming);
    Bytes hw = {0x62, 0xD2, 0x20};
    for (const char c : std::string(ECUIO_SIM_HARDWARE_TEXT)) {
        hw.push_back(static_cast<uint8_t>(c));
    }
    EXPECT_EQ(n.ask(ask), hw);
    EXPECT_EQ(n.ask({0x22, 0xD2, 0x21}), nrc(0x22, 0x11))
        << "the hardware DID alone";

    f.bootid = false;
    Node plain;
    ASSERT_TRUE(ecuio_sim_flash_arm(plain.s.flash, plain.s.memory, f));
    ASSERT_EQ(plain.ask({0x10, 0x02}), kProgramming);
    EXPECT_EQ(plain.ask(ask), nrc(0x22, 0x11));
}

CASE_ROW(erased_sector, an_erase_leaves_the_bootloader_until_a_check_passes,
         no_fixture)
{
    Node n = flash_node();
    ASSERT_EQ(n.ask(erase_of(kCode, kSector)), kErased);
    EXPECT_EQ(n.ask({0x10, 0x01}).at(0), 0x50);
    EXPECT_EQ(n.ask({0x01, 0x00}), nrc(0x01, 0x11));
}

CASE_ROW(erased_sector,
         a_pending_module_answers_only_still_working_for_its_time, no_fixture)
{
    ecuio_sim_flash_faults f;
    f.pending_ms = 300;
    Node n;
    ASSERT_TRUE(ecuio_sim_flash_arm(n.s.flash, n.s.memory, f));
    n.now = 1000000;
    EXPECT_EQ(n.ask({0x3E, 0x00}), nrc(0x3E, 0x78));
    n.now += 299999;
    EXPECT_EQ(n.ask({0x10, 0x02}), nrc(0x10, 0x78));
    n.now += 1;
    EXPECT_EQ(n.ask({0x3E, 0x00}), (Bytes{0x7E, 0x00}));
}

TEST(SimFlashTest, AnErasedSectorLeftUnwrittenFailsTheCheck)
{
    CASE_ROWS_RUN(erased_sector);
}
} // namespace
