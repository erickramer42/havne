
#include "test_signal_merge_support.h"

TEST(MergeTest, AnOwnKeyTakesAKeyKeptForAReplacedSignal)
{
    File a = load(doc("Alpha", num("a", "D100")));
    File b = load(doc("Beta", num("x", "D100")));
    File c = load(doc("Gamma", num("a", "D300")));
    const Merged m = merge({a.get(), b.get(), c.get()});
    ASSERT_EQ(m.status, ECUIO_OK) << m.words;
    const ecuio_signal_file_t* f = m.file.get();
    EXPECT_EQ(keys_of(f), (Words{"x", "a"}));
    EXPECT_TRUE(replaced_keys(f, "x").empty()) << "x lost the key";
    EXPECT_EQ(ecuio_signal_file_find(f, "a")->mux_key, 0x62D300u);
    const Words said = sentences(f);
    ASSERT_EQ(said.size(), 2u);
    EXPECT_EQ(said[1], "3: 'N a' (Gamma) takes the key 'a' from 'N x' (Beta), "
                       "which kept it for a signal it replaced");
    const ecuio_signal_note_t taken = notes_of(f)[1];
    EXPECT_EQ(taken.part, 2u);
    EXPECT_EQ(taken.other_part, 1u);
    EXPECT_EQ(taken.def, place_of(f, "a"));

    File d = load(doc("Delta", num("y", "D100")));
    const Merged twice = merge({a.get(), b.get(), d.get()});
    ASSERT_EQ(twice.status, ECUIO_OK) << twice.words;
    EXPECT_EQ(keys_of(twice.file.get()), (Words{"y"}));
    EXPECT_EQ(replaced_keys(twice.file.get(), "y"), (Words{"x", "a"}));
    const std::vector<ecuio_signal_note_t> both = notes_of(twice.file.get());
    ASSERT_EQ(both.size(), 2u);
    EXPECT_EQ(both[0].def, place_of(twice.file.get(), "y"));
    EXPECT_EQ(both[0].part, 1u) << "the note is still Beta's over Alpha's";
}

TEST(MergeTest, TheNoteBesideObd2FollowsTheSignalThatStands)
{
    File old =
        load(doc("Old",
                 num("my_rpm", "D100", "", "RPM") + "," + num("keep", "D300") +
                     "," + calc("half", "obd2.rpm / 2"),
                 R"("extends":"obd2",)", 2));
    ASSERT_NE(old, nullptr) << ecuio_last_error_detail();
    File later = load(doc("Later", num("y", "D100")));
    const Merged m = merge({old.get(), later.get()});
    ASSERT_EQ(m.status, ECUIO_OK) << m.words;
    const ecuio_signal_file_t* f = m.file.get();
    EXPECT_EQ(keys_of(f), (Words{"y", "keep", "half"}));
    EXPECT_EQ(sentences(f),
              (Words{"4: 'N y' (Later) is read beside obd2's 'RPM' in the "
                     "place of 'RPM' (Old): a merged set replaces no obd2 "
                     "signal; 'C half' reads obd2's",
                     "1: 'N y' (Later) replaces 'RPM' (Old): both read PCM 22 "
                     "D100, byte 0"}));
    const ecuio_signal_note_t beside = notes_of(f)[0];
    EXPECT_EQ(beside.def, place_of(f, "y"));
    EXPECT_EQ(beside.part, 0u) << "the note is still Old's";
    EXPECT_EQ(beside.other_part, ECUIO_SIGNAL_PART_NONE);
    const ecuio_signal_set_t* set = ecuio_signal_file_set(f);
    ASSERT_LT(beside.base_def, ecuio_obd2_signal_set()->count);
    EXPECT_EQ(set->defs[beside.base_def].id, ECUIO_OBD2_SIG_RPM_ID)
        << "obd2's def, whichever signal stands beside it";
    EXPECT_EQ(notes_of(f)[1].base_def, UINT32_MAX) << "a replacement's note";

    File unmet = load(doc("Unmet", calc("my_rpm", "130 - oil"),
                          R"("needs":["oil"],)", 3, ""));
    ASSERT_NE(unmet, nullptr) << ecuio_last_error_detail();
    const Merged gone = merge({old.get(), unmet.get()});
    ASSERT_EQ(gone.status, ECUIO_OK) << gone.words;
    EXPECT_EQ(keys_of(gone.file.get()), (Words{"keep", "half"}));
    EXPECT_EQ(sentences(gone.file.get()),
              (Words{"2: 'C my_rpm' (Unmet) replaces 'RPM' (Old) by its key "
                     "'my_rpm'",
                     "8: 'C my_rpm' (Unmet) is left out: it reads 'oil', "
                     "which its part needs and no part gives"}));
    for (const ecuio_signal_note_t& n : notes_of(gone.file.get())) {
        EXPECT_EQ(n.base_def, UINT32_MAX) << n.text;
    }
}

TEST(MergeTest, WhatTheSetCannotComputeIsLeftOut)
{
    const std::string needing =
        doc("Beta",
            num("plain", "D200") + "," + calc("margin", "130 - oil") + "," +
                calc("twice", "margin * 2") + "," + calc("thrice", "twice + 1"),
            R"("needs":["oil"],)");
    File b = load(needing);
    ASSERT_NE(b, nullptr) << ecuio_last_error_detail();

    const Merged unmet = merge({b.get()});
    ASSERT_EQ(unmet.status, ECUIO_OK) << unmet.words;
    EXPECT_EQ(keys_of(unmet.file.get()), (Words{"plain"}));
    EXPECT_EQ(sentences(unmet.file.get()),
              (Words{"8: 'C margin' (Beta) is left out: it reads 'oil', which "
                     "its part needs and no part gives",
                     "8: 'C twice' (Beta) is left out: it reads 'margin', "
                     "which is left out",
                     "8: 'C thrice' (Beta) is left out: it reads 'twice', "
                     "which is left out"}));
    const ecuio_signal_note_t gone = notes_of(unmet.file.get())[0];
    EXPECT_EQ(gone.def, UINT32_MAX);
    EXPECT_EQ(gone.part, 0u);
    EXPECT_EQ(gone.other_part, ECUIO_SIGNAL_PART_NONE);

    File text =
        load(doc("Alpha", R"({"key":"oil","name":"N oil","kind":"text",)"
                          R"("read":{"service":"22","number":"D100"},)"
                          R"("field":{"byte":0}})"));
    ASSERT_NE(text, nullptr) << ecuio_last_error_detail();
    const Merged as_text = merge({text.get(), b.get()});
    ASSERT_EQ(as_text.status, ECUIO_OK) << as_text.words;
    EXPECT_EQ(sentences(as_text.file.get())[0],
              "8: 'C margin' (Beta) is left out: it reads 'oil', which is "
              "text");

    File one = load(doc("One", num("a", "D100") + "," + calc("c1", "c2 + 1"),
                        R"("needs":["c2"],)"));
    File two =
        load(doc("Two", calc("c2", "c1 + 1"), R"("needs":["c1"],)", 3, ""));
    ASSERT_NE(two, nullptr) << ecuio_last_error_detail();
    const Merged circle = merge({one.get(), two.get()});
    ASSERT_EQ(circle.status, ECUIO_OK) << circle.words;
    EXPECT_EQ(keys_of(circle.file.get()), (Words{"a"}));
    EXPECT_EQ(sentences(circle.file.get()),
              (Words{"8: 'C c1' (One) is left out: it is on a circle of "
                     "computed signals, or reads one that is",
                     "8: 'C c2' (Two) is left out: it is on a circle of "
                     "computed signals, or reads one that is"}));

    std::string chain = num("x", "D100") + "," + calc("c1", "x + 1");
    for (int i = 2; i <= 8; ++i) {
        chain += "," + calc("c" + std::to_string(i),
                            "c" + std::to_string(i - 1) + " + 1");
    }
    File deep = load(doc("Deep", chain));
    ASSERT_NE(deep, nullptr) << ecuio_last_error_detail();
    File ninth =
        load(doc("Ninth", calc("c9", "c8 + 1"), R"("needs":["c8"],)", 3, ""));
    const Merged nine = merge({deep.get(), ninth.get()});
    ASSERT_EQ(nine.status, ECUIO_OK) << nine.words;
    EXPECT_EQ(keys_of(nine.file.get()).size(), 9u);
    EXPECT_EQ(sentences(nine.file.get()),
              (Words{"8: 'C c9' (Ninth) is left out: it sits 9 computed "
                     "signals deep: a chain goes 8 deep at most, through "
                     "'C c9', which reads 'C c8', which reads 'C c7', which "
                     "reads 'C c6', which reads 'C c5', which reads 'C c4', "
                     "which reads 'C c3', wh..."}));

    File aged =
        load(doc("Aged", num("n", "D100") + "," +
                             calc("r", "n * 2", R"(,"max_age":{"n":5})")));
    File remade =
        load(doc("Remade", num("x", "D200") + "," + calc("n", "x + 1")));
    ASSERT_NE(aged, nullptr) << ecuio_last_error_detail();
    const Merged bound = merge({aged.get(), remade.get()});
    ASSERT_EQ(bound.status, ECUIO_OK) << bound.words;
    EXPECT_EQ(keys_of(bound.file.get()), (Words{"n", "x"}));
    EXPECT_EQ(sentences(bound.file.get()),
              (Words{"2: 'C n' (Remade) replaces 'N n' (Aged) by its key 'n'",
                     "8: 'C r' (Aged) is left out: its max_age names 'n', "
                     "which is a computed signal in the set"}));

    File only = load(
        doc("Only", calc("margin", "130 - oil"), R"("needs":["oil"],)", 3, ""));
    const Merged none = merge({only.get()});
    EXPECT_EQ(none.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(none.words, "no signal of the 1 part is left to read");
}

TEST(MergeTest, TheLongestNoteFitsItsRoom)
{
    const std::string long_name(31, 'W');
    const std::string long_key(31, 'k');
    const std::string unit(15, 'u');
    std::string part_a = "A\\n";
    std::string part_b = "B";
    for (int i = 0; i < 30; ++i) {
        part_a += "Å";
        part_b += "Ø";
    }
    const std::string ecus =
        R"([{"id":"m","rx":"7E8","name":")" + std::string(31, 'M') + R"("}])";
    const std::string field = R"(,"unit":")" + unit + R"(")";
    File a = load(doc(part_a,
                      num(long_key, "FFFF", field, long_name) + "," +
                          calc("r", long_key + " * 2"),
                      "", 3, ecus));
    ASSERT_NE(a, nullptr) << ecuio_last_error_detail();
    const std::string other_unit =
        R"(,"unit":")" + std::string(15, 'v') + R"(")";
    File by_key = load(
        doc(part_b, num(long_key, "FFFE", other_unit, long_name), "", 3, ecus));
    File by_address = load(
        doc(part_b, num(std::string(31, 'j'), "FFFF", other_unit, long_name),
            "", 3, ecus));
    for (const ecuio_signal_file_t* later : {by_key.get(), by_address.get()}) {
        ASSERT_NE(later, nullptr) << ecuio_last_error_detail();
        const Merged m = merge({a.get(), later});
        ASSERT_EQ(m.status, ECUIO_OK) << m.words;
        const std::vector<ecuio_signal_note_t> notes = notes_of(m.file.get());
        ASSERT_EQ(notes.size(), 1u);
        const std::string text = notes[0].text;
        EXPECT_LT(text.size(), size_t{ECUIO_NOTE_TEXT_LEN} - 4) << text;
        EXPECT_TRUE(has(text, ("was '" + unit + "'").c_str()))
            << "whole to its last clause: " << text;
        EXPECT_TRUE(has(text, "ÅÅÅ...")) << "a part's name cut at a character";
        for (const char c : text) {
            EXPECT_GE(static_cast<unsigned char>(c), 0x20u) << text;
        }
    }
}

TEST(MergeTest, ASignalKeepsItsDescriptionInTheMergedSet)
{
    const std::string about = R"(,"description":"The battery's voltage")";
    File a = load(doc("Alpha", num("volts", "D100", about) + "," +
                                   calc("half", "volts / 2", about)));
    File b = load(doc("Beta", num("temp", "D101")));
    const Merged m = merge({a.get(), b.get()});
    ASSERT_EQ(m.status, ECUIO_OK) << m.words;
    const ecuio_signal_file_t* f = m.file.get();
    for (const char* key : {"volts", "half", "temp"}) {
        const ecuio_signal_def_t* d = ecuio_signal_file_find(f, key);
        ASSERT_NE(d, nullptr) << key;
        const bool described = std::string(key) != "temp";
        EXPECT_EQ((d->flags & ECUIO_DEF_FLAG_DESCRIBED) != 0, described) << key;
        EXPECT_STREQ(ecuio_signal_file_description(f, d),
                     described ? "The battery's voltage" : "")
            << key;
    }
    size_t length = 0;
    const char* text = ecuio_signal_file_text(f, &length);
    ecuio_signal_file_t* back = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(text, length, &back), ECUIO_OK)
        << ecuio_last_error_detail();
    for (const char* key : {"volts", "half", "temp"}) {
        const ecuio_signal_def_t* d = ecuio_signal_file_find(back, key);
        ASSERT_NE(d, nullptr) << key;
        EXPECT_STREQ(ecuio_signal_file_description(back, d),
                     std::string(key) != "temp" ? "The battery's voltage" : "")
            << key << " in the written text";
    }
    ecuio_signal_file_free(back);
}

TEST(MergeTest, AnAgedExpressionReadsOneSignalByTwoKeys)
{
    File a = load(doc("Alpha", num("x", "D100") + "," + num("y", "D200") + "," +
                                   calc("r", "x + y",
                                        R"(,"max_age":{"x":5,"y":6})")));
    File b = load(doc("Beta", num("x", "D200")));
    ASSERT_TRUE(a && b) << ecuio_last_error_detail();
    const Merged m = merge({a.get(), b.get()});
    ASSERT_EQ(m.status, ECUIO_OK) << m.words;
    const ecuio_signal_file_t* f = m.file.get();
    const ecuio_signal_def_t* r = ecuio_signal_file_find(f, "r");
    ASSERT_NE(r, nullptr);
    const ecuio_computed_t& p = ecuio_signal_file_set(f)->computed[r->table_first];
    ASSERT_EQ(p.input_count, 1u) << "x and y are one signal in the set";
    EXPECT_EQ(p.max_age_us[0], 5000000u) << "the shorter bound holds";
}

TEST(MergeTest, AReplacementNoteCountsReadersOfAnEarlierKey)
{
    const auto unit = [](const char* u) {
        return std::string(R"(,"unit":")") + u + R"(")";
    };
    File a = load(doc("Alpha", num("a", "D100", unit("kPa")) + "," +
                                   calc("r", "a * 2")));
    File b = load(doc("Beta", num("b", "D100", unit("bar"))));
    File c = load(doc("Gamma", num("c", "D100", unit("psi"))));
    ASSERT_TRUE(a && b && c) << ecuio_last_error_detail();
    const Merged m = merge({a.get(), b.get(), c.get()});
    ASSERT_EQ(m.status, ECUIO_OK) << m.words;
    const std::vector<ecuio_signal_note_t> notes = notes_of(m.file.get());
    ASSERT_EQ(notes.size(), 2u);
    EXPECT_TRUE(has(notes[0].text, "1 computed signal reads 'a'; unit 'bar', "
                                   "was 'kPa'"))
        << notes[0].text;
    EXPECT_TRUE(has(notes[1].text, "1 computed signal reads 'a'; unit 'psi', "
                                   "was 'bar'"))
        << notes[1].text;
}
