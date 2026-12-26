#include "../operation/session_flash_map_support.h"

#include <gtest/gtest.h>

#include <ecuio/plugin.h>

#include <fstream>
#include <string>

namespace {
using namespace flash_map;

std::string file_of(const Bytes& bytes)
{
    const std::string path =
        testing::TempDir() + "pick-" +
        ::testing::UnitTest::GetInstance()->current_test_info()->name() +
        ".bin";
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return path;
}

struct Picked {
    ecuio_status_t status = ECUIO_OK;
    ecuio_plugin_flash_pick_t pick{};
    std::string words;
};

Picked pick(const conversation_test::Plugin& plugin, const Bytes& bytes,
            const std::string& sha = {})
{
    Picked out;
    out.pick.struct_size = sizeof out.pick;
    const std::string path = file_of(bytes);
    out.status = ecuio_plugin_flash_pick(
        plugin.get(), 0, path.c_str(),
        (sha.empty() ? session_flash::sha_of(bytes) : sha).c_str(), &out.pick);
    out.words = ecuio_last_error_detail();
    return out;
}

Package unmarked(size_t maps)
{
    Package p;
    p.maps.resize(maps);
    for (size_t i = 0; i < maps; ++i) {
        p.maps[i].id = i == 0 ? "map-a" : "map-b";
        p.maps[i].hardware = i == 0 ? kHardware : kOtherHardware;
        p.maps[i].marks = " ";
    }
    return p;
}
}

TEST(PluginFormat4PickTest, AFlashListsNoStepAndNamesNoMapUntilAFilePicksOne)
{
    const conversation_test::Plugin plugin = load(Package{});
    ASSERT_NE(plugin, nullptr);
    uint32_t count = 0;
    ASSERT_EQ(ecuio_plugin_operation_count(plugin.get(), &count), ECUIO_OK);
    ASSERT_EQ(count, 1u);
    ecuio_plugin_operation_t o{};
    o.struct_size = sizeof o;
    ASSERT_EQ(ecuio_plugin_operation(plugin.get(), 0, &o), ECUIO_OK);
    EXPECT_EQ(o.kind, ECUIO_OPERATION_KIND_FLASH);
    EXPECT_NE(o.flags & ECUIO_OPERATION_MAP_BY_FILE, 0u);
    EXPECT_EQ(o.memory_map, 0u);
    EXPECT_EQ(o.step_count, 0u);
    EXPECT_EQ(o.image_bytes, 0u);
    EXPECT_EQ(o.op_class, ECUIO_OPERATION_CLASS_WRITE)
        << "a flash with no step listed still asks the write consent";
    EXPECT_EQ(o.unlock_sessions, 1u);
    ecuio_plugin_operation_flash_t f{};
    f.struct_size = sizeof f;
    ASSERT_EQ(ecuio_plugin_operation_flash(plugin.get(), 0, &f), ECUIO_OK);
    EXPECT_EQ(f.sector_count, 0u);
    EXPECT_EQ(f.boot_count, 0u);
}

TEST(PluginFormat4PickTest, TheMapWhoseMarksTheFileHoldsIsPicked)
{
    const conversation_test::Plugin plugin = load(Package{});
    ASSERT_NE(plugin, nullptr);
    const Picked a = pick(plugin, window_file("AB"));
    ASSERT_EQ(a.status, ECUIO_OK) << a.words;
    EXPECT_EQ(a.pick.map, 1u);
    EXPECT_STREQ(a.pick.map_id, "map-a");
    EXPECT_EQ(a.pick.sector_count, 2u);
    EXPECT_EQ(a.pick.flags, ECUIO_FLASH_PICK_NO_READ_BACK)
        << "a format 4 dump plan is lowered but not listed yet, so no listed "
           "plan reads the flash back, whatever the manifest declares";
    EXPECT_EQ(a.pick.file_bytes, kWindow);
    EXPECT_EQ(a.pick.write_bytes, 8192u);
    ecuio_plugin_operation_sector_t s{};
    s.struct_size = sizeof s;
    ASSERT_EQ(
        ecuio_plugin_flash_pick_sector(plugin.get(), 0, a.pick.map, 1, &s),
        ECUIO_OK);
    EXPECT_EQ(s.address, 0x81000u);
    EXPECT_EQ(s.bytes, 4096u);
    EXPECT_EQ(
        ecuio_plugin_flash_pick_sector(plugin.get(), 0, a.pick.map, 2, &s),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_flash_pick_sector(plugin.get(), 0, 3, 0, &s),
              ECUIO_ERR_INVALID_ARGUMENT);

    const Picked b = pick(plugin, window_file("ZZ", "CD"));
    ASSERT_EQ(b.status, ECUIO_OK) << b.words;
    EXPECT_EQ(b.pick.map, 2u);
    EXPECT_STREQ(b.pick.map_id, "map-b");
}

TEST(PluginFormat4PickTest, AFileNoMapHoldsOrSeveralHoldIsRefusedNamingThem)
{
    const conversation_test::Plugin plugin = load(Package{});
    ASSERT_NE(plugin, nullptr);
    const Picked none = pick(plugin, window_file("ZZ"));
    EXPECT_EQ(none.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(none.pick.map, 0u);
    EXPECT_NE(none.words.find("matches no memory map"), std::string::npos)
        << none.words;
    EXPECT_NE(none.words.find("'map-a': a mark"), std::string::npos)
        << none.words;
    EXPECT_NE(none.words.find("'map-b': a mark"), std::string::npos)
        << none.words;

    const Picked both = pick(plugin, window_file("AB", "CD"));
    EXPECT_EQ(both.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(both.pick.map, 0u);
    EXPECT_NE(both.words.find("several memory maps, 'map-a', 'map-b'"),
              std::string::npos)
        << both.words;
}

TEST(PluginFormat4PickTest, ASizeThatIsNotTheMapsAndAWrongHashAreRefused)
{
    const conversation_test::Plugin plugin = load(Package{});
    ASSERT_NE(plugin, nullptr);
    Bytes shorter = window_file("AB");
    shorter.pop_back();
    const Picked small = pick(plugin, shorter);
    EXPECT_EQ(small.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(small.words.find("file window"), std::string::npos)
        << small.words;

    const Picked other = pick(plugin, window_file("AB"),
                              session_flash::sha_of(window_file("ZZ")));
    EXPECT_EQ(other.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(other.words.c_str(), "the file's SHA-256 isn't the one named");

    ecuio_plugin_flash_pick_t k{};
    k.struct_size = sizeof k;
    EXPECT_EQ(ecuio_plugin_flash_pick(plugin.get(), 0, "no-such-file.bin",
                                      std::string(64, '0').c_str(), &k),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_flash_pick(plugin.get(), 1,
                                      file_of(window_file()).c_str(),
                                      std::string(64, '0').c_str(), &k),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_flash_pick(plugin.get(), 0, nullptr,
                                      std::string(64, '0').c_str(), &k),
              ECUIO_ERR_NULL_ARGUMENT);
}

TEST(PluginFormat4PickTest, AMapThatStatesNoMarksHoldsAnyFileOfItsSizeAlone)
{
    const conversation_test::Plugin one = load(unmarked(1));
    ASSERT_NE(one, nullptr);
    const Picked taken = pick(one, window_file("ZZ"));
    ASSERT_EQ(taken.status, ECUIO_OK) << taken.words;
    EXPECT_EQ(taken.pick.map, 1u);

    const conversation_test::Plugin two = load(unmarked(2));
    ASSERT_NE(two, nullptr);
    const Picked both = pick(two, window_file("ZZ"));
    EXPECT_EQ(both.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(both.words.find("several memory maps"), std::string::npos)
        << both.words;
}

TEST(PluginFormat4PickTest, AMapWithNoMarksIsNeverPickedBesideAMapThatHasThem)
{
    Package p = unmarked(2);
    p.maps[0].marks.clear();
    const conversation_test::Plugin plugin = load(p);
    ASSERT_NE(plugin, nullptr);
    const Picked other = pick(plugin, window_file("ZZ"));
    EXPECT_EQ(other.status, ECUIO_ERR_INVALID_ARGUMENT)
        << "a file that fails the marked map's marks is not the unmarked one's";
    EXPECT_NE(other.words.find("states no marks beside a map that does"),
              std::string::npos)
        << other.words;
    const Picked held = pick(plugin, window_file("AB"));
    ASSERT_EQ(held.status, ECUIO_OK) << held.words;
    EXPECT_EQ(held.pick.map, 1u);
}

TEST(PluginFormat4PickTest, AMapWithNoMarksIsPickedBySizeAndSaysSo)
{
    const conversation_test::Plugin plugin = load(unmarked(1));
    ASSERT_NE(plugin, nullptr);
    const Picked held = pick(plugin, window_file("ZZ"));
    ASSERT_EQ(held.status, ECUIO_OK) << held.words;
    EXPECT_NE(held.pick.flags & ECUIO_FLASH_PICK_BY_SIZE, 0u);
    const Picked marked = pick(load(Package{}), window_file("AB"));
    ASSERT_EQ(marked.status, ECUIO_OK) << marked.words;
    EXPECT_EQ(marked.pick.flags & ECUIO_FLASH_PICK_BY_SIZE, 0u);
}

TEST(PluginFormat4PickTest,
     AFileWithNoWindowIsTheRegionsEndToEndAndItsMarkIsInOne)
{
    Package p;
    p.maps.resize(1);
    p.maps[0].window.clear();
    p.maps[0].mark_at = "00081010";
    const conversation_test::Plugin plugin = load(p);
    ASSERT_NE(plugin, nullptr);
    Bytes file(8192);
    for (size_t i = 0; i < file.size(); ++i) {
        file[i] = static_cast<uint8_t>(i * 3);
    }
    file[0x1010] = 'A';
    file[0x1011] = 'B';
    const Picked held = pick(plugin, file);
    ASSERT_EQ(held.status, ECUIO_OK) << held.words;
    EXPECT_EQ(held.pick.file_bytes, 8192u);
    file[0x1011] = 'C';
    EXPECT_EQ(pick(plugin, file).status, ECUIO_ERR_INVALID_ARGUMENT);
    file[0x1011] = 'B';
    file[0x10] = 'A';
    file.push_back(0);
    EXPECT_EQ(pick(plugin, file).status, ECUIO_ERR_INVALID_ARGUMENT)
        << "a size other than the regions' is no file of the map";
}

TEST(PluginFormat4PickTest, AMarkInARegionThePlanLeavesOutHoldsNoFile)
{
    Package p;
    p.maps.resize(1);
    p.maps[0].window.clear();
    p.maps[0].mark_at = "00081010";
    p.regions = R"(["cal"])";
    const conversation_test::Plugin plugin = load(p);
    ASSERT_NE(plugin, nullptr);
    Bytes file(4096);
    file[0x10] = 'A';
    file[0x11] = 'B';
    const Picked out = pick(plugin, file);
    EXPECT_EQ(out.status, ECUIO_ERR_INVALID_ARGUMENT)
        << "the mark can't be read from a file that lacks its region";
    EXPECT_NE(out.words.find("a mark"), std::string::npos) << out.words;
}
