// File/layer: tests/test_security_store_salt.cpp | test_core, Qt-free
// Testing: UNIT: SecurityStoreTest (security_store.cpp's salt and
//          security_store_owner.cpp's vehicle_for: a salt made once beside
//          the store, one that doesn't read refused and left, the numbers
//          of before the salt moved to their salted ones)

#include "case_rows.h"
#include "security_store_owner.h"

#include "security_store_support.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

using namespace security_store_test;

namespace {

constexpr char kSaltName[] = "security-store.json.salt";

std::string hex16(uint64_t n)
{
    char text[17];
    std::snprintf(text, sizeof text, "%016llX",
                  static_cast<unsigned long long>(n));
    return text;
}

std::string entry_text(uint64_t vehicle, uint32_t rx, uint32_t failed,
                       bool salted = false)
{
    char head[64];
    std::snprintf(head, sizeof head, "\"rx\": \"%X\"", rx);
    return "{\"vehicle\": \"" + hex16(vehicle) + "\", " + head +
           ", \"level\": 1, \"failed\": " + std::to_string(failed) +
           ", \"last_utc\": 1795132800, \"pending_utc\": 0" +
           (salted ? ", \"salted\": true}" : "}");
}

bool salt_file_there(const Folder& f)
{
    std::FILE* made = std::fopen((f.file() + ".salt").c_str(), "rb");
    if (made != nullptr) {
        std::fclose(made);
    }
    return made != nullptr;
}

CASE_ROWS(salt_rows, Folder);

CASE_ROW(salt_rows, a_salt_is_made_beside_the_store_and_kept, f)
{
    store_salt a;
    std::string why;
    ASSERT_EQ(store_salt_of(f.file(), &a, &why), store_io::ok) << why;
    const std::string text = f.TempFolder::read(kSaltName);
    ASSERT_EQ(text.size(), 2 * kStoreSaltBytes + 1) << text;
    EXPECT_EQ(text.back(), '\n');
    EXPECT_EQ(text.find_first_not_of("0123456789ABCDEF"), 2 * kStoreSaltBytes);
    store_salt b;
    ASSERT_EQ(store_salt_of(f.file(), &b, &why), store_io::ok) << why;
    EXPECT_EQ(
        std::string(reinterpret_cast<const char*>(a.bytes), kStoreSaltBytes),
        std::string(reinterpret_cast<const char*>(b.bytes), kStoreSaltBytes))
        << "the file's is the one given again";
    EXPECT_EQ(f.TempFolder::read(kSaltName), text);
    EXPECT_EQ(f.read(), "") << "the store itself is not made";
}

CASE_ROW(salt_rows, two_stores_get_salts_of_their_own, f)
{
    f.TempFolder::write("other/x", "");
    store_salt a;
    store_salt b;
    std::string why;
    ASSERT_EQ(store_salt_of(f.file(), &a, &why), store_io::ok) << why;
    const std::string other_store = f.utf8("other") + "/" + kName;
    ASSERT_EQ(store_salt_of(other_store, &b, &why), store_io::ok) << why;
    EXPECT_NE(f.TempFolder::read(kSaltName),
              f.TempFolder::read(std::string("other/") + kSaltName));
    EXPECT_NE(store_vehicle_of("serial:SN1", a),
              store_vehicle_of("serial:SN1", b));
}

CASE_ROW(salt_rows, a_salt_that_doesnt_read_is_refused_and_left, f)
{
    const std::string bad[] = {
        "not a salt\n",
        "0123456789ABCDEF0123456789ABCDE\n",
        "0123456789ABCDEF0123456789ABCDEFF\n",
        "0123456789abcdef0123456789abcdef\n",
        std::string(200, 'A'),
        "",
    };
    for (const std::string& text : bad) {
        SCOPED_TRACE(text.substr(0, 20));
        f.TempFolder::write(kSaltName, text);
        store_salt s;
        std::string why;
        EXPECT_EQ(store_salt_of(f.file(), &s, &why), store_io::refused);
        EXPECT_NE(why.find("salt"), std::string::npos) << why;
        EXPECT_NE(why.find("forgets the counts"), std::string::npos) << why;
        EXPECT_EQ(why.find(f.file()), std::string::npos) << "names no path";
        EXPECT_EQ(f.TempFolder::read(kSaltName), text) << "never written over";
    }
}

CASE_ROW(salt_rows, an_owner_gives_the_salted_number_and_keeps_its_salt, f)
{
    store_ref r;
    std::string why;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    uint64_t v = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &v, &why), store_io::ok) << why;
    EXPECT_NE(v, store_unsalted_vehicle_of("serial:SN1"));
    store_salt s;
    ASSERT_EQ(store_salt_of(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(v, store_vehicle_of("serial:SN1", s));
    uint64_t again = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &again, &why), store_io::ok) << why;
    EXPECT_EQ(again, v);
    r.reset();
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &again, &why), store_io::ok) << why;
    EXPECT_EQ(again, v) << "across opens";
    EXPECT_EQ(f.read(), "") << "nothing moved, nothing saved";
}

CASE_ROW(salt_rows, an_owner_refuses_a_number_while_its_salt_doesnt_read, f)
{
    f.TempFolder::write(kSaltName, "garbage");
    store_ref r;
    std::string why;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    uint64_t v = 7;
    EXPECT_EQ(r->vehicle_for("serial:SN1", &v, &why), store_io::refused);
    EXPECT_EQ(v, 7u);
    EXPECT_EQ(f.TempFolder::read(kSaltName), "garbage");
}

CASE_ROW(salt_rows, entries_of_before_the_salt_move_to_their_salted_number, f)
{
    const uint64_t old_car = store_unsalted_vehicle_of("serial:SN1");
    const uint64_t other_car = store_unsalted_vehicle_of("serial:SN2");
    f.write(with_entries(entry_text(old_car, 0x7E8, 3) + ", " +
                                entry_text(other_car, 0x7E8, 1)));
    store_ref r;
    std::string why;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    uint64_t v = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &v, &why), store_io::ok) << why;
    EXPECT_EQ(r->counts({v, 0x7E8, 1}).failed, 3u) << "kept, not forgotten";
    EXPECT_EQ(r->counts({old_car, 0x7E8, 1}).failed, 0u);
    EXPECT_EQ(r->counts({other_car, 0x7E8, 1}).failed, 1u)
        << "another car's waits for its own naming";
    const std::string file = f.read();
    EXPECT_NE(file.find(hex16(v)), std::string::npos) << file;
    EXPECT_EQ(file.find(hex16(old_car)), std::string::npos) << file;
    EXPECT_NE(file.find(hex16(other_car)), std::string::npos) << file;
    uint64_t other = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN2", &other, &why), store_io::ok) << why;
    EXPECT_EQ(r->counts({other, 0x7E8, 1}).failed, 1u);
    EXPECT_EQ(f.read().find(hex16(other_car)), std::string::npos);
}

CASE_ROW(salt_rows, a_salted_entry_and_an_old_one_of_a_car_keep_the_larger, f)
{
    store_salt s;
    std::string why;
    ASSERT_EQ(store_salt_of(f.file(), &s, &why), store_io::ok) << why;
    const uint64_t salted = store_vehicle_of("serial:SN1", s);
    const uint64_t old_car = store_unsalted_vehicle_of("serial:SN1");
    f.write(with_entries(entry_text(salted, 0x7E8, 2, true) + ", " +
                         entry_text(old_car, 0x7E8, 5)));
    store_ref r;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    uint64_t v = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &v, &why), store_io::ok) << why;
    EXPECT_EQ(v, salted);
    EXPECT_EQ(r->counts({salted, 0x7E8, 1}).failed, 5u);
    EXPECT_EQ(r->counts({old_car, 0x7E8, 1}).failed, 0u);
}

CASE_ROW(salt_rows, a_missing_salt_with_salted_entries_is_refused_not_reset, f)
{
    store_salt s;
    std::string why;
    ASSERT_EQ(store_salt_of(f.file(), &s, &why), store_io::ok) << why;
    const uint64_t salted = store_vehicle_of("serial:SN1", s);
    const uint64_t old_car = store_unsalted_vehicle_of("serial:SN2");
    f.write(with_entries(entry_text(salted, 0x7E8, 4, true) + ", " +
                         entry_text(old_car, 0x7E8, 1)));
    ASSERT_EQ(std::remove((f.file() + ".salt").c_str()), 0);
    store_ref r;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    for (const char* car : {"serial:SN1", "serial:SN2", "serial:SN3"}) {
        uint64_t v = 7;
        EXPECT_EQ(r->vehicle_for(car, &v, &why), store_io::refused)
            << car << ": a bare entry of the named car makes no salt";
        EXPECT_EQ(v, 7u);
        EXPECT_NE(why.find("salt is missing"), std::string::npos) << why;
    }
    EXPECT_EQ(r->counts({salted, 0x7E8, 1}).failed, 4u) << "kept";
    EXPECT_EQ(r->counts({old_car, 0x7E8, 1}).failed, 1u) << "kept";
    EXPECT_FALSE(salt_file_there(f)) << "no new salt";
}

CASE_ROW(salt_rows, a_store_of_before_with_other_cars_makes_a_salt, f)
{
    const uint64_t other_car = store_unsalted_vehicle_of("serial:SN2");
    f.write(with_entries(entry_text(other_car, 0x7E8, 2)));
    store_ref r;
    std::string why;
    ASSERT_EQ(store_open(f.file(), &r, &why), store_io::ok) << why;
    uint64_t v = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN1", &v, &why), store_io::ok) << why;
    EXPECT_TRUE(salt_file_there(f));
    EXPECT_EQ(r->counts({other_car, 0x7E8, 1}).failed, 2u)
        << "waits as written";
    uint64_t other = 0;
    ASSERT_EQ(r->vehicle_for("serial:SN2", &other, &why), store_io::ok) << why;
    EXPECT_EQ(r->counts({other, 0x7E8, 1}).failed, 2u) << "migrated";
}

CASE_ROW(salt_rows, a_salted_entry_says_so_and_a_bare_one_reads_as_before, f)
{
    (void)f;
    const std::string text = with_entries(entry_text(1, 0x7E8, 1, true) + ", " +
                                          entry_text(2, 0x7E8, 1));
    store s;
    std::string why;
    ASSERT_EQ(store_read(text.data(), text.size(), &s, &why), store_io::ok)
        << why;
    ASSERT_EQ(s.entries.size(), 2u);
    EXPECT_TRUE(s.entries[0].salted);
    EXPECT_FALSE(s.entries[1].salted);
    const std::string written = store_text(s);
    store again;
    ASSERT_EQ(store_read(written.data(), written.size(), &again, &why),
              store_io::ok)
        << why;
    ASSERT_EQ(again.entries.size(), 2u);
    EXPECT_TRUE(again.entries[0].salted);
    EXPECT_FALSE(again.entries[1].salted);
    store_entry* made = store_entry_for(s, 3, 0x7E8, 1);
    ASSERT_NE(made, nullptr);
    EXPECT_TRUE(made->salted);
    EXPECT_NE(refusal(entry_with("\"pending_utc\": 0",
                                 "\"pending_utc\": 0, \"salted\": false")),
              "");
}

} // namespace

TEST(SecurityStoreTest, ASaltBesideTheStoreKeepsItsNumbersAwayFromAHashTable)
{
    CASE_ROWS_RUN(salt_rows);
}
