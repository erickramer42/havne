#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include <string>

#include "plugin_flash_support.h"

namespace {
using conversation_test::load_packed;
using conversation_test::packed_refusal;
using conversation_test::Plugin;
using flash_test::Flash;
using kernel_test::Kernel;
using kernel_test::Map;

template <typename T> std::string why(const T& made)
{
    const std::string words = packed_refusal(made);
    const size_t at = words.find(": ");
    return at == std::string::npos ? words : words.substr(at + 2);
}

std::string flash_why(const Flash& f)
{
    return why(flash_test::made(f));
}

std::string kernel_why(const Kernel& k)
{
    return why(kernel_test::made(k));
}

std::string range(const char* kind, const char* address, const char* bytes,
                  const char* unit = nullptr)
{
    return std::string(R"({"kind": ")") + kind + R"(", "address": ")" +
           address + R"(", "bytes": )" + bytes +
           (unit != nullptr ? std::string(R"(, "erase_unit": )") + unit : "") +
           "}";
}
}

TEST(PluginMemoryTest, AMapReadsBackThroughItsGetters)
{
    Flash f;
    f.map.erase = R"(["FF00", "FF10"])";
    f.map.extra = R"(, "erase_record": "address_size")";
    ecuio_status_t s = ECUIO_ERR_NULL_ARGUMENT;
    const Plugin p = load_packed(flash_test::made(f).json(), &s);
    ASSERT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    uint32_t n = 0;
    ASSERT_EQ(ecuio_plugin_memory_map_count(p.get(), &n), ECUIO_OK);
    ASSERT_EQ(n, 1u);
    ecuio_plugin_memory_map_t m{};
    m.struct_size = sizeof m;
    ASSERT_EQ(ecuio_plugin_memory_map(p.get(), 0, &m), ECUIO_OK);
    EXPECT_STREQ(m.id, "pcm-map");
    EXPECT_EQ(m.did, 0xD221u);
    EXPECT_EQ(m.flags, ECUIO_MEMORY_ERASE_BARE);
    EXPECT_EQ(m.value_count, 1u);
    EXPECT_EQ(m.erase_count, 2u);
    ASSERT_EQ(m.range_count, 3u);
    ecuio_plugin_memory_range_t r{};
    r.struct_size = sizeof r;
    ASSERT_EQ(ecuio_plugin_memory_range(p.get(), 0, 1, &r), ECUIO_OK);
    EXPECT_EQ(r.kind, ECUIO_MEMORY_FLASH);
    EXPECT_EQ(r.address, 0x80000u);
    EXPECT_EQ(r.erase_unit, 256u);
    uint16_t id = 0;
    ASSERT_EQ(ecuio_plugin_memory_erase(p.get(), 0, 1, &id), ECUIO_OK);
    EXPECT_EQ(id, 0xFF10u);
    uint8_t value[32] = {};
    size_t got = 0;
    ASSERT_EQ(
        ecuio_plugin_memory_value(p.get(), 0, 0, value, sizeof value, &got),
        ECUIO_OK);
    EXPECT_EQ(got, 16u);
    EXPECT_EQ(value[0], 'H');
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    ASSERT_EQ(ecuio_plugin_operation(p.get(), 0, &o), ECUIO_OK);
    EXPECT_EQ(o.memory_map, 1u) << "the map's index plus one";
    ecuio_plugin_operation_sector_t b{};
    b.struct_size = sizeof b;
    ASSERT_EQ(ecuio_plugin_operation_boot(p.get(), 0, 0, &b), ECUIO_OK);
    EXPECT_EQ(b.address, 0x7F000u) << "a flash's boot is its map's";
    size_t vn = 0;
    EXPECT_EQ(
        ecuio_plugin_operation_ident_value(p.get(), 0, 0, 0, nullptr, 0, &vn),
        ECUIO_OK);
    EXPECT_EQ(vn, 16u) << "the plan's identification holds the map's values";

    EXPECT_EQ(ecuio_plugin_memory_map(p.get(), 1, &m),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_memory_range(p.get(), 0, 3, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_memory_erase(p.get(), 0, 2, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_memory_value(p.get(), 0, 1, value, 1, &got),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_memory_map_count(nullptr, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    r.struct_size = sizeof r - 1;
    EXPECT_EQ(ecuio_plugin_memory_range(p.get(), 0, 0, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
}

TEST(PluginMemoryTest, AMapThatCantHoldAWriteIsRefused)
{
    struct Case {
        const char* label;
        std::string boot;
        std::string flash;
        std::string ram;
        const char* why;
    };
    const std::string boot = range("boot", "0007F000", "4096");
    const std::string flash = range("flash", "00080000", "524288", "256");
    const std::string ram = range("ram", "00F00000", "16384");
    const Case cases[] = {
        {"no boot", "", flash, ram, "it declares no boot range"},
        {"boot meets flash", range("boot", "0007F000", "4097"), flash, ram,
         "a boot range meets a flash or ram range"},
        {"boot meets ram", range("boot", "00F03FFF", "1"), flash, ram,
         "a boot range meets a flash or ram range"},
        {"flash meets ram", boot, flash, range("ram", "000FFF00", "512"),
         "two ranges share an address"},
        {"a range wraps", boot + ", " + range("boot", "FFFFFFFF", "2"), flash,
         ram, "a range is empty or runs past the last of 4 address bytes"},
        {"flash bounds", boot, range("flash", "00080080", "512", "256"), ram,
         "a flash range's bounds are whole erase units"},
        {"flash size", boot, range("flash", "00080000", "300", "256"), ram,
         "a flash range's bounds are whole erase units"},
        {"five boot ranges",
         boot + ", " + range("boot", "00070000", "16") + ", " +
             range("boot", "00070010", "16") + ", " +
             range("boot", "00070020", "16") + ", " +
             range("boot", "00070030", "16"),
         flash, ram, "it declares more than 4 boot ranges"},
    };
    for (const Case& c : cases) {
        Flash f;
        f.map.boot = c.boot;
        f.map.flash = c.flash;
        f.map.ram = c.ram;
        EXPECT_EQ(flash_why(f), std::string("memory map 'pcm-map': ") + c.why)
            << c.label;
    }
    Flash f;
    f.map.ram = range("ram", "00F00000", "16384", "256");
    EXPECT_NE(flash_why(f).find("only a flash range takes an erase_unit"),
              std::string::npos)
        << flash_why(f);
    f = Flash();
    f.map.flash = range("flash", "00080000", "524288");
    EXPECT_NE(flash_why(f).find("a flash range needs 'erase_unit'"),
              std::string::npos)
        << flash_why(f);
    f = Flash();
    f.map.erase = R"(["FF00", "FF00"])";
    EXPECT_NE(flash_why(f).find("erase routine is given twice"),
              std::string::npos)
        << flash_why(f);
}

TEST(PluginMemoryTest, APlanItsMapDoesntHoldIsRefused)
{
    const std::string prefix = "operation 'flash-code': ";
    Flash f;
    f.memory.clear();
    EXPECT_NE(flash_why(f).find("writes, so it names its memory map"),
              std::string::npos)
        << flash_why(f);
    f = Flash();
    f.memory = R"(, "memory": "other-map")";
    EXPECT_NE(flash_why(f).find("is none of the manifest's \"memory\""),
              std::string::npos)
        << flash_why(f);
    f = Flash();
    f.flash_extra = R"(, "boot": [{"address": "0007F000", "bytes": 4096}])";
    EXPECT_NE(flash_why(f).find("boot ranges are its memory map's"),
              std::string::npos)
        << flash_why(f);
    f = Flash();
    f.map.flash = range("flash", "00080000", "4096", "512");
    EXPECT_EQ(flash_why(f), prefix + "a sector isn't whole erase units of one "
                                     "of its map's flash ranges")
        << "a 256-byte sector of a 512-byte unit erases its neighbor";
    f = Flash();
    f.map.flash = range("flash", "00080000", "512", "256") + ", " +
                  range("flash", "00080100", "256", "256");
    EXPECT_EQ(flash_why(f), "memory map 'pcm-map': two ranges share an "
                            "address");
    f = Flash();
    f.map.flash = range("flash", "00080100", "256", "256");
    EXPECT_EQ(flash_why(f), prefix + "a sector isn't whole erase units of one "
                                     "of its map's flash ranges")
        << "a byte no range names is protected";
    f = Flash();
    f.map.erase = R"(["FF10"])";
    EXPECT_EQ(flash_why(f),
              prefix + "its erase isn't one of its map's erase routines");
    f = Flash();
    f.map.erase = R"(["FF00", "FF01"])";
    EXPECT_EQ(flash_why(f),
              prefix + "its check is one of its map's erase routines");
    f = Flash();
    f.map.erase = R"(["FF00", "0202"])";
    f.op_extra =
        R"(, "leave": "reset", "closing": [{"request": "31 01 02 02"}])";
    EXPECT_EQ(flash_why(f), prefix + "its closing routine is one of the "
                                     "manifest's erase routines");
}

TEST(PluginMemoryTest, AKernelReadIsHeldToItsMapsRam)
{
    const std::string prefix = "operation 'kernel-read': ";
    Kernel k;
    k.map.ram = range("ram", "00F00000", "8192");
    EXPECT_EQ(kernel_why(k), prefix + "its kernel's ram isn't inside one of "
                                      "its map's ram ranges");
    k = Kernel();
    k.map.ram = "";
    EXPECT_EQ(kernel_why(k), prefix + "its kernel's ram isn't inside one of "
                                      "its map's ram ranges");
    k = Kernel();
    k.map.erase = R"(["FF00", "0201"])";
    EXPECT_EQ(kernel_why(k), prefix + "a start routine of its kernel is one "
                                      "of its map's erase routines");
    k = Kernel();
    k.bind = R"(, "memory": "pcm-map")";
    EXPECT_NE(kernel_why(k).find("reads no identification of its memory "
                                 "map's did"),
              std::string::npos)
        << kernel_why(k);
    k = Kernel();
    k.bind = R"(, "ident": [{"did": "D221", "role": "software"}])";
    EXPECT_NE(kernel_why(k).find("writes, so it names its memory map"),
              std::string::npos)
        << kernel_why(k);
}

TEST(PluginMemoryTest, OnlyAWritingPlanNamesAMap)
{
    Kernel k;
    k.map.erase = R"(["FF00", "0202"])";
    conversation_test::Made m = kernel_test::made(k);
    m.operations =
        R"([{"id": "dump", "kind": "dump", "title": "T", "ecu": "pcm", )"
        R"("level": "01", "memory": "pcm-map", "steps": [{"step": )"
        R"("upload", "name": "code", "session": "extended", "address": )"
        R"("00080000", "bytes": 4096, "address_bytes": 4, "size_bytes": )"
        R"(4}]}])";
    m.files_extra.clear();
    EXPECT_NE(packed_refusal(m).find("is a dump, which writes nothing"),
              std::string::npos)
        << packed_refusal(m);
    const size_t named = m.operations.find(R"("memory": "pcm-map", )");
    m.operations.erase(named, std::string(R"("memory": "pcm-map", )").size());
    m.operations.insert(m.operations.size() - 2,
                        R"(, "closing": [{"request": "31 01 02 02"}])");
    EXPECT_EQ(why(m), "operation 'dump': its closing routine is one of the "
                      "manifest's erase routines")
        << "a dump's closing is held to every map's erase ids";
    m.tiers = R"(["data", "conversation"])";
    m.operations.clear();
    EXPECT_NE(packed_refusal(m).find("\"memory\" is the operation tier's"),
              std::string::npos)
        << packed_refusal(m);
}
