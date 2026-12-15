#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/dump.h>
#include <ecuio/plugin.h>

#include <cstring>
#include <string>

#include "plugin_flash_support.h"

namespace {
using conversation_test::bytes;
using conversation_test::Folder;
using conversation_test::folder_of;
using conversation_test::load_folder;
using conversation_test::load_packed;
using conversation_test::Made;
using conversation_test::packed_refusal;
using conversation_test::Plugin;

using flash_test::Flash;
using flash_test::Image;
using flash_test::made;

std::string why(const Flash& f)
{
    const std::string words = packed_refusal(made(f));
    const size_t at = words.find(": ");
    return at == std::string::npos ? words : words.substr(at + 2);
}

Plugin loaded(const Flash& f)
{
    ecuio_status_t s = ECUIO_ERR_NULL_ARGUMENT;
    Plugin p = load_packed(made(f).json(), &s);
    EXPECT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    return p;
}
} // namespace

TEST(PluginOperationTest, AFlashsDeclarationsReadBack)
{
    Flash f;
    f.pass = "\"A5000102\"";
    f.flash_extra = R"(, "overwrite_safe": true)";
    f.images[0].extra = R"(, "dfi": "11")";
    f.op_extra.clear();
    f.map.boot = R"({"kind": "boot", "address": "00", "bytes": 16}, )"
                 R"({"kind": "boot", "address": "0007F000", "bytes": 4096})";
    const Plugin p = loaded(f);
    ASSERT_NE(p.get(), nullptr);
    ecuio_plugin_operation_flash_t got{};
    got.struct_size = sizeof got;
    ASSERT_EQ(ecuio_plugin_operation_flash(p.get(), 0, &got), ECUIO_OK);
    EXPECT_EQ(got.flags, ECUIO_OPERATION_FLASH_OVERWRITE_SAFE);
    ASSERT_EQ(got.pass_len, 4u);
    EXPECT_EQ(got.pass[0], 0xA5u);
    EXPECT_EQ(got.pass[1], 0x00u);
    EXPECT_EQ(got.pass[2], 0x01u);
    EXPECT_EQ(got.pass[3], 0x02u);
    ASSERT_EQ(got.boot_count, 2u);
    ecuio_plugin_operation_sector_t b{};
    b.struct_size = sizeof b;
    ASSERT_EQ(ecuio_plugin_operation_boot(p.get(), 0, 1, &b), ECUIO_OK);
    EXPECT_EQ(b.address, 0x7F000u);
    EXPECT_EQ(b.bytes, 4096u);
    EXPECT_EQ(ecuio_plugin_operation_boot(p.get(), 0, 2, &b),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    ASSERT_EQ(ecuio_plugin_operation_step(p.get(), 0, 0, &s), ECUIO_OK);
    EXPECT_EQ(s.dfi, 0x11u);
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    ASSERT_EQ(ecuio_plugin_operation(p.get(), 0, &o), ECUIO_OK);
    EXPECT_EQ(o.leave, ECUIO_OPERATION_LEAVE_RESET)
        << "a flash left with no leave still resets";
}

TEST(PluginOperationTest, TheFlashGettersCheckTheirArguments)
{
    const Plugin p = loaded(Flash());
    ASSERT_NE(p.get(), nullptr);
    ecuio_plugin_operation_flash_t f{};
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_operation_flash(nullptr, 0, &f),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_flash(p.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_flash(p.get(), 1, &f),
              ECUIO_ERR_INVALID_ARGUMENT);
    f.struct_size = sizeof f - 1;
    EXPECT_EQ(ecuio_plugin_operation_flash(p.get(), 0, &f),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(f.sector_count, 0u) << "out untouched";

    ecuio_plugin_operation_sector_t c{};
    c.struct_size = sizeof c;
    EXPECT_EQ(ecuio_plugin_operation_sector(nullptr, 0, 0, &c),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_sector(p.get(), 0, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_sector(p.get(), 0, 2, &c),
              ECUIO_ERR_INVALID_ARGUMENT);
    c.struct_size = sizeof c - 1;
    EXPECT_EQ(ecuio_plugin_operation_sector(p.get(), 0, 0, &c),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(c.bytes, 0u) << "out untouched";

    const uint8_t* got = nullptr;
    uint64_t length = 7;
    EXPECT_EQ(ecuio_plugin_operation_step_blob(nullptr, 0, 0, &got, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 0, nullptr, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 0, &got, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 1, &got, &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(length, 7u);

    const Plugin k =
        load_packed(kernel_test::made(kernel_test::Kernel()).json());
    ASSERT_NE(k.get(), nullptr);
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_operation_flash(k.get(), 0, &f),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a kernel read is no flash";
    EXPECT_EQ(ecuio_plugin_operation_step_blob(k.get(), 0, 0, &got, &length),
              ECUIO_ERR_INVALID_ARGUMENT);
}

TEST(PluginOperationTest, AFlashsRefusalsSayWhy)
{
    Flash f;
    f.check = "\"FF00\"";
    EXPECT_EQ(why(f), "operation 'flash-code': its erase and its check are "
                      "one routine");

    f = Flash();
    f.sectors = R"([{"address": "00080100", "bytes": 256}, )"
                R"({"address": "00080000", "bytes": 256}])";
    EXPECT_EQ(why(f), "operation 'flash-code': its sectors are in the order "
                      "of their addresses, none sharing one");

    f = Flash();
    f.sectors = R"([{"address": "00080000", "bytes": 257}, )"
                R"({"address": "00080100", "bytes": 256}])";
    EXPECT_EQ(why(f), "operation 'flash-code': its sectors are in the order "
                      "of their addresses, none sharing one");

    f = Flash();
    f.sectors = R"([{"address": "00080000", "bytes": 256}, )"
                R"({"address": "00080100", "bytes": 257}])";
    EXPECT_EQ(why(f), "operation 'flash-code': a sector runs past the end of "
                      "its download");

    f = Flash();
    f.sectors = R"([{"address": "00080000", "bytes": 256}])";
    EXPECT_EQ(why(f), "operation 'flash-code': its sectors don't cover each "
                      "download whole");

    f = Flash();
    f.sectors = R"([{"address": "00070000", "bytes": 16}, )"
                R"({"address": "00080000", "bytes": 256}, )"
                R"({"address": "00080100", "bytes": 256}])";
    EXPECT_EQ(why(f), "operation 'flash-code': a sector lies outside every "
                      "download");

    f = Flash();
    Image second;
    second.name = "more";
    second.file = "more.bin";
    second.address = "00080100";
    f.images.push_back(second);
    f.sectors = R"([{"address": "00080000", "bytes": 512}])";
    EXPECT_EQ(why(f), "operation 'flash-code': two of its downloads share an "
                      "address");

    f = Flash();
    f.images[0].address = "FFFFFF00";
    f.sectors = R"([{"address": "FFFFFF00", "bytes": 512}])";
    EXPECT_EQ(why(f), "operation 'flash-code': an image doesn't fit its "
                      "address_bytes and size_bytes");

    f = Flash();
    f.erase = "\"0202\"";
    f.op_extra =
        R"(, "leave": "reset", "closing": [{"request": "31 01 02 02"}])";
    EXPECT_EQ(why(f), "operation 'flash-code': its closing routine is its "
                      "erase or its check");

    f = Flash();
    f.ident = R"("ident": [{"did": "D220", "role": "hardware"}])";
    EXPECT_NE(why(f).find("reads no identification of its memory map's did"),
              std::string::npos)
        << why(f);

    f.ident = R"("ident": [{"did": "D221", "role": "hardware", )"
              R"("values": ["A5"]}])";
    EXPECT_NE(why(f).find("an identification's values are its memory map's"),
              std::string::npos)
        << why(f);

    f = Flash();
    f.images[0].sha = std::string(64, '0');
    EXPECT_NE(why(f).find("file 'code.bin' has SHA-256 "), std::string::npos)
        << why(f);
}

TEST(PluginOperationTest, AFlashsBootRangesAreNeverWithinReach)
{
    struct Case {
        const char* boot;
        const char* sectors;
        const char* why;
    };
    const char* const two = R"([{"address": "00080000", "bytes": 256}, )"
                            R"({"address": "00080100", "bytes": 256}])";
    const char* const kFar = R"({"kind": "flash", "address": "00200000", )"
                             R"("bytes": 4096, "erase_unit": 256})";
    const Case cases[] = {
        {R"({"kind": "boot", "address": "00080100", "bytes": 1})", two,
         "a download reaches a boot range"},
        {R"({"kind": "boot", "address": "0007FFFF", "bytes": 2})", two,
         "a download reaches a boot range"},
    };
    for (const Case& c : cases) {
        Flash f;
        f.map.boot = c.boot;
        f.map.flash = kFar;
        f.sectors = c.sectors;
        EXPECT_EQ(why(f), std::string("operation 'flash-code': ") + c.why)
            << c.boot;
    }
    Flash narrow;
    narrow.images[0].address_bytes = 3;
    narrow.map.flash = kFar;
    narrow.map.boot = R"({"kind": "boot", "address": "01000000", "bytes": 16})";
    EXPECT_EQ(why(narrow), "operation 'flash-code': a boot range doesn't fit "
                           "a download's address_bytes")
        << "at 3 address bytes, 01000000 would go out as 000000";
}

TEST(PluginOperationTest, AFlashThatRestoresMayCarryNoImage)
{
    Flash f;
    f.flash_extra = R"(, "restore": true)";
    Plugin p = loaded(f);
    ASSERT_NE(p.get(), nullptr);
    ecuio_plugin_operation_flash_t got{};
    got.struct_size = sizeof got;
    ASSERT_EQ(ecuio_plugin_operation_flash(p.get(), 0, &got), ECUIO_OK);
    EXPECT_EQ(got.flags, ECUIO_OPERATION_FLASH_RESTORE);

    f.images[0].bin = false;
    p = loaded(f);
    ASSERT_NE(p.get(), nullptr);
    got = {};
    got.struct_size = sizeof got;
    ASSERT_EQ(ecuio_plugin_operation_flash(p.get(), 0, &got), ECUIO_OK);
    EXPECT_EQ(got.flags, ECUIO_OPERATION_FLASH_RESTORE |
                             ECUIO_OPERATION_FLASH_RESTORE_ONLY);
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    ASSERT_EQ(ecuio_plugin_operation_step(p.get(), 0, 0, &s), ECUIO_OK);
    EXPECT_EQ(s.bytes, 512u);
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    ASSERT_EQ(ecuio_plugin_operation(p.get(), 0, &o), ECUIO_OK);
    EXPECT_EQ(o.image_bytes, 512u);
    const uint8_t* bytes = nullptr;
    uint64_t length = 1;
    EXPECT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 0, &bytes, &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan carries no image: it only restores a copy");
    EXPECT_EQ(bytes, nullptr);
    EXPECT_EQ(length, 1u);
}

TEST(PluginOperationTest, AFlashsImagesAreItsBinsOrNone)
{
    Flash f;
    f.images[0].bin = false;
    EXPECT_EQ(why(f), "operation 'flash-code''s downloads name no file: only "
                      "a flash that restores a copy (\"restore\": true) has "
                      "none");

    f.flash_extra = R"(, "restore": true)";
    Image second;
    second.name = "more";
    second.file = "more.bin";
    second.address = "00080200";
    f.images.push_back(second);
    f.sectors = R"([{"address": "00080000", "bytes": 512}, )"
                R"({"address": "00080200", "bytes": 512}])";
    EXPECT_EQ(why(f), "operation 'flash-code''s downloads each name a file, "
                      "or none does");

    f = Flash();
    f.images[0].extra = R"(, "bytes": 512)";
    EXPECT_EQ(why(f), "step 'code' has a file, whose length is its bytes");

    f = Flash();
    f.flash_extra = R"(, "restore": true)";
    f.images[0].bin = false;
    f.images[0].extra =
        R"(, "sha256": ")" + conversation_test::sha_of(f.images[0].blob) + "\"";
    EXPECT_EQ(why(f), "step 'code' has no file for its sha256");
}

TEST(PluginOperationTest, AFlashsShapeIsItsOwn)
{
    Flash f;
    f.op_extra = R"(, "leave": "default")";
    EXPECT_EQ(why(f), "operation 'flash-code' is a flash, which ends with "
                      "\"reset\" (11 01) or \"functional_reset\" (a "
                      "functional 11 81)");

    f = Flash();
    f.op_extra = R"(, "close": "ignition_off", "closing": [{"request": "04"}])";
    EXPECT_EQ(why(f), "operation 'flash-code' is a flash, whose close isn't "
                      "\"ignition_off\"");

    f = Flash();
    f.kind = "\"dump\"";
    EXPECT_EQ(why(f), "operation 'flash-code' isn't a flash, which alone "
                      "takes \"flash\"");

    f = Flash();
    f.images[0].extra = R"(, "chunk": 16)";
    EXPECT_NE(why(f).find("a flash's step"), std::string::npos) << why(f);

    f = Flash();
    f.pass = "\"0000000000\"";
    EXPECT_NE(why(f).find("the flash's pass"), std::string::npos) << why(f);

    f = Flash();
    f.sectors = "[]";
    EXPECT_EQ(why(f), "the flash's sectors lists 1 to 64");
}

TEST(PluginOperationTest, AFlashsIdentifiersReadBackWithTheBootloadersMark)
{
    Flash f;
    f.map.did = "D220";
    f.map.values = R"(["A5", "A5B6"])";
    f.op_extra = R"(, "ident": [{"did": "D220", "role": "hardware", )"
                 R"("boot": true}, {"did": "D221", "role": "software"}])";
    const Plugin p = loaded(f);
    ASSERT_NE(p.get(), nullptr);
    ecuio_plugin_operation_ident_t d{};
    d.struct_size = sizeof d;
    ASSERT_EQ(ecuio_plugin_operation_ident(p.get(), 0, 0, &d), ECUIO_OK);
    EXPECT_EQ(d.did, 0xD220u);
    EXPECT_EQ(d.role, ECUIO_DUMP_ROLE_HARDWARE);
    EXPECT_EQ(d.flags, ECUIO_PLUGIN_IDENT_BOOT);
    EXPECT_EQ(d.value_count, 2u);
    uint8_t value[2] = {};
    size_t n = 0;
    ASSERT_EQ(ecuio_plugin_operation_ident_value(p.get(), 0, 0, 1, value,
                                                 sizeof value, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 2u);
    EXPECT_EQ(value[1], 0xB6u);
    EXPECT_EQ(ecuio_plugin_operation_ident_value(p.get(), 0, 0, 2, value,
                                                 sizeof value, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    ASSERT_EQ(ecuio_plugin_operation_ident(p.get(), 0, 1, &d), ECUIO_OK);
    EXPECT_EQ(d.flags, 0u);
    EXPECT_EQ(d.value_count, 0u);

    Made m = made(f);
    m.operations = R"([{"id": "dump-code", "kind": "dump", "title": "Code", )"
                   R"("ecu": "pcm", "level": "01", "ident": [{"did": "D220", )"
                   R"("role": "hardware", "boot": true}], "steps": [)"
                   R"({"step": "read", "name": "cal", "session": "extended", )"
                   R"("address": "00010000", "bytes": 16, "address_bytes": 4, )"
                   R"("size_bytes": 2, "chunk": 16}]}])";
    const std::string words = packed_refusal(m);
    EXPECT_NE(words.find("an identification's boot is a flash's"),
              std::string::npos)
        << words;
}

TEST(PluginOperationTest, AFlashsHelperIsItsFirstTwoStepsAndReadsBack)
{
    Flash f;
    f.helper = true;
    f.op_extra = R"(, "leave": "functional_reset")";
    const Plugin p = loaded(f);
    ASSERT_NE(p.get(), nullptr);
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    ASSERT_EQ(ecuio_plugin_operation(p.get(), 0, &o), ECUIO_OK);
    EXPECT_EQ(o.leave, ECUIO_OPERATION_LEAVE_FUNCTIONAL_RESET);
    EXPECT_EQ(o.step_count, 3u);
    EXPECT_EQ(o.image_bytes, 512u) << "the images alone";
    EXPECT_EQ(o.op_class, ECUIO_OPERATION_CLASS_WRITE);
    ecuio_plugin_operation_flash_t got{};
    got.struct_size = sizeof got;
    ASSERT_EQ(ecuio_plugin_operation_flash(p.get(), 0, &got), ECUIO_OK);
    EXPECT_EQ(got.flags, ECUIO_OPERATION_FLASH_HELPER);
    ecuio_plugin_operation_kernel_t k{};
    k.struct_size = sizeof k;
    ASSERT_EQ(ecuio_plugin_operation_kernel(p.get(), 0, &k), ECUIO_OK);
    EXPECT_EQ(k.stays, 1u);
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    const uint32_t kinds[3] = {ECUIO_STEP_DOWNLOAD, ECUIO_STEP_ROUTINE,
                               ECUIO_STEP_DOWNLOAD};
    for (uint32_t i = 0; i < 3; ++i) {
        ASSERT_EQ(ecuio_plugin_operation_step(p.get(), 0, i, &s), ECUIO_OK);
        EXPECT_EQ(s.kind, kinds[i]) << i;
    }
    EXPECT_EQ(s.address, 0x80000u) << "the image follows the helper";
    const uint8_t* got_bytes = nullptr;
    uint64_t n = 0;
    EXPECT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 0, &got_bytes, &n),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "the helper's bytes are the kernel's blob";
    ASSERT_EQ(ecuio_plugin_operation_step_blob(p.get(), 0, 2, &got_bytes, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 512u);
    ASSERT_EQ(ecuio_plugin_operation_blob(p.get(), 0, &got_bytes, &n),
              ECUIO_OK);
    EXPECT_EQ(n, f.k.blob.size());
}

TEST(PluginOperationTest, AFlashsHelperIsRefusedInItsWords)
{
    Flash f;
    f.op_extra = R"(, "leave": "reset", "kernel": )" + f.k.kernel();
    EXPECT_EQ(why(f), "operation 'flash-code' is a flash with a kernel: a "
                      "download, its routine, then its images");

    f = Flash();
    f.helper = true;
    f.k.stays = "false";
    EXPECT_EQ(why(f), "operation 'flash-code' is a flash, whose helper stays "
                      "for every sector: its kernel's \"stays\" is true");

    f = Flash();
    f.helper = true;
    f.k.start = R"(["0201", "FF01"])";
    EXPECT_EQ(why(f), "operation 'flash-code': a start routine of its kernel "
                      "is its check");

    f = Flash();
    f.helper = true;
    f.k.start = R"(["0201", "FF00"])";
    EXPECT_EQ(why(f), "operation 'flash-code': a start routine of its kernel "
                      "is one of its map's erase routines");

    f = Flash();
    f.helper = true;
    f.k.ram = R"({"address": "00090000", "bytes": 512})";
    f.k.download_address = "\"00090000\"";
    f.k.blob.resize(512);
    EXPECT_EQ(why(f), "operation 'flash-code': its kernel's ram isn't inside "
                      "one of its map's ram ranges")
        << "a helper's window meeting a flash range";

    f = Flash();
    f.helper = true;
    f.kind = "\"dump\"";
    f.op_extra.clear();
    EXPECT_EQ(why(f), "operation 'flash-code' is a dump, which takes no "
                      "\"kernel\"");
}
