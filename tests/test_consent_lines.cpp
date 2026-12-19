#include "case_rows.h"
#include "operation_plan_support.h"
#include "plugin_flash_support.h"
#include "sha256.h"

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include <cstring>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using Getter = ecuio_status_t (*)(uint32_t, uint32_t, ecuio_consent_line_t*);

std::vector<ecuio_consent_line_t> lines_of(uint32_t set,
                                           Getter get = ecuio_consent_line)
{
    std::vector<ecuio_consent_line_t> out;
    for (uint32_t i = 0;; ++i) {
        ecuio_consent_line_t l;
        std::memset(&l, 0xA5, sizeof l);
        l.struct_size = sizeof l;
        const ecuio_status_t s = get(set, i, &l);
        if (s != ECUIO_OK) {
            EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
            EXPECT_EQ(l.id, 0xA5A5A5A5u) << "out untouched past the last";
            break;
        }
        EXPECT_EQ(l.struct_size, sizeof l);
        EXPECT_EQ(l.reserved0, 0u);
        for (const uint32_t r : l.reserved) {
            EXPECT_EQ(r, 0u);
        }
        out.push_back(l);
        if (i > 64) {
            ADD_FAILURE() << "no end";
            break;
        }
    }
    return out;
}

std::vector<uint32_t> ids_of(uint32_t set, Getter get = ecuio_consent_line)
{
    std::vector<uint32_t> ids;
    for (const ecuio_consent_line_t& l : lines_of(set, get)) {
        ids.push_back(l.id);
    }
    return ids;
}

std::vector<uint32_t> confirmed(uint32_t confirm)
{
    return ids_of(confirm, ecuio_confirm_line);
}

const std::vector<uint32_t> kConversation = {
    ECUIO_CONSENT_LINE_HAVNE_1,      ECUIO_CONSENT_LINE_HAVNE_2,
    ECUIO_CONSENT_LINE_HAVNE_3,      ECUIO_CONSENT_LINE_HAVNE_4,
    ECUIO_CONSENT_LINE_HAVNE_5,      ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION,
    ECUIO_CONSENT_LINE_ENGINE_STATE, ECUIO_CONSENT_LINE_LOCKOUT,
};

const std::vector<uint32_t> kRead = {
    ECUIO_CONSENT_LINE_HAVNE_1,        ECUIO_CONSENT_LINE_HAVNE_2,
    ECUIO_CONSENT_LINE_HAVNE_3,        ECUIO_CONSENT_LINE_HAVNE_4,
    ECUIO_CONSENT_LINE_HAVNE_5,        ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION,
    ECUIO_CONSENT_LINE_EMISSIONS_READ, ECUIO_CONSENT_LINE_WARRANTY_READ,
    ECUIO_CONSENT_LINE_ENGINE_STATE,   ECUIO_CONSENT_LINE_LOCKOUT,
    ECUIO_CONSENT_LINE_COPY_DATA,      ECUIO_CONSENT_LINE_COPYRIGHT,
};

const std::vector<uint32_t> kWrite = {
    ECUIO_CONSENT_LINE_HAVNE_1,    ECUIO_CONSENT_LINE_HAVNE_2,
    ECUIO_CONSENT_LINE_HAVNE_3,    ECUIO_CONSENT_LINE_HAVNE_4,
    ECUIO_CONSENT_LINE_HAVNE_5,    ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION,
    ECUIO_CONSENT_LINE_EMISSIONS,  ECUIO_CONSENT_LINE_STABILITY,
    ECUIO_CONSENT_LINE_RESTRAINTS, ECUIO_CONSENT_LINE_BRICKED,
    ECUIO_CONSENT_LINE_WARRANTY,   ECUIO_CONSENT_LINE_ENGINE_STATE,
    ECUIO_CONSENT_LINE_LOCKOUT,    ECUIO_CONSENT_LINE_COPYRIGHT,
    ECUIO_CONSENT_LINE_OWN_RISK,
};

const std::vector<uint32_t> kReadAndWrite = {
    ECUIO_CONSENT_LINE_HAVNE_1,        ECUIO_CONSENT_LINE_HAVNE_2,
    ECUIO_CONSENT_LINE_HAVNE_3,        ECUIO_CONSENT_LINE_HAVNE_4,
    ECUIO_CONSENT_LINE_HAVNE_5,        ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION,
    ECUIO_CONSENT_LINE_EMISSIONS_READ, ECUIO_CONSENT_LINE_WARRANTY_READ,
    ECUIO_CONSENT_LINE_EMISSIONS,      ECUIO_CONSENT_LINE_STABILITY,
    ECUIO_CONSENT_LINE_RESTRAINTS,     ECUIO_CONSENT_LINE_BRICKED,
    ECUIO_CONSENT_LINE_WARRANTY,       ECUIO_CONSENT_LINE_ENGINE_STATE,
    ECUIO_CONSENT_LINE_LOCKOUT,        ECUIO_CONSENT_LINE_COPY_DATA,
    ECUIO_CONSENT_LINE_COPYRIGHT,      ECUIO_CONSENT_LINE_OWN_RISK,
};

constexpr uint32_t kSets[] = {ECUIO_CONSENT_SET_CONVERSATION,
                              ECUIO_CONSENT_SET_READ, ECUIO_CONSENT_SET_WRITE,
                              ECUIO_CONSENT_SET_CONVERSATION |
                                  ECUIO_CONSENT_SET_READ |
                                  ECUIO_CONSENT_SET_WRITE};

constexpr uint32_t kConfirms[] = {
    ECUIO_CONFIRM_UNLOCK,
    ECUIO_CONFIRM_DUMP,
    ECUIO_CONFIRM_FLASH,
    ECUIO_CONFIRM_RESTORE_COPY,
    ECUIO_CONFIRM_RESTORE_FILE,
    ECUIO_CONFIRM_RECOVERY,
    ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_REPEAT,
    ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_CLEAR,
    ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_ROUTINE,
    ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_CLEAR_EVERY,
    ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_CLEAR_MODULES};

size_t count(const std::string& text, const std::string& what)
{
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos;
         at = text.find(what, at + 1)) {
        ++n;
    }
    return n;
}

std::vector<ecuio_consent_line_t> confirm_lines()
{
    std::vector<ecuio_consent_line_t> out;
    for (const uint32_t c : kConfirms) {
        for (const ecuio_consent_line_t& l : lines_of(c, ecuio_confirm_line)) {
            out.push_back(l);
        }
    }
    return out;
}

std::vector<ecuio_consent_line_t> consent_lines()
{
    std::vector<ecuio_consent_line_t> out;
    for (const uint32_t set : kSets) {
        for (const ecuio_consent_line_t& l : lines_of(set)) {
            out.push_back(l);
        }
    }
    for (uint32_t id = ECUIO_CONSENT_LINE_AGAIN_TEXT;
         id <= ECUIO_CONSENT_LINE_AGAIN_WRITES; ++id) {
        ecuio_consent_line_t l{};
        l.struct_size = sizeof l;
        EXPECT_EQ(ecuio_consent_line_of(id, &l), ECUIO_OK) << id;
        out.push_back(l);
    }
    for (const uint32_t set : kSets) {
        for (const uint32_t part :
             {ECUIO_CONSENT_PART_TITLE, ECUIO_CONSENT_PART_ALLOW}) {
            ecuio_consent_line_t l{};
            l.struct_size = sizeof l;
            EXPECT_EQ(ecuio_consent_title(set, part, &l), ECUIO_OK);
            out.push_back(l);
        }
    }
    return out;
}

std::vector<ecuio_consent_line_t> every_line()
{
    std::vector<ecuio_consent_line_t> out = consent_lines();
    for (const ecuio_consent_line_t& l : confirm_lines()) {
        out.push_back(l);
    }
    return out;
}

std::string hashed(const std::vector<ecuio_consent_line_t>& lines,
                   const std::map<uint32_t, ecuio_consent_line_t>& left_out)
{
    std::map<uint32_t, ecuio_consent_line_t> by_id;
    for (const ecuio_consent_line_t& l : lines) {
        if (left_out.count(l.id) == 0) {
            by_id[l.id] = l;
        }
    }
    std::string all;
    for (const auto& [id, l] : by_id) {
        all += std::to_string(id) + '\x1f' + l.key + '\x1f' +
               std::to_string(l.flags) + '\x1f' + l.heading + '\x1f' + l.text +
               '\x1e';
    }
    return ecuio_sha256::hex_of(all.data(), all.size());
}

uint32_t set_of(const std::string& json)
{
    conversation_test::Plugin p = conversation_test::load_packed(json);
    uint32_t set = 0xA5A5A5A5u;
    EXPECT_NE(p, nullptr);
    if (p != nullptr) {
        EXPECT_EQ(ecuio_plugin_consent_set(p.get(), &set), ECUIO_OK);
    }
    return set;
}

CASE_ROWS(words_move, case_rows::None);

CASE_ROW(words_move, each_sets_lines_are_in_their_order, no_fixture)
{
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_CONVERSATION), kConversation);
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_READ), kRead);
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_CONVERSATION | ECUIO_CONSENT_SET_READ),
              kRead)
        << "the read set holds the conversation set's lines";
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_WRITE), kWrite);
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_CONVERSATION | ECUIO_CONSENT_SET_WRITE),
              kWrite);
    EXPECT_EQ(ids_of(ECUIO_CONSENT_SET_READ | ECUIO_CONSENT_SET_WRITE),
              kReadAndWrite)
        << "each line once, in the table's order";

    const std::set<uint32_t> actions = {
        ECUIO_CONSENT_LINE_ENGINE_STATE, ECUIO_CONSENT_LINE_LOCKOUT,
        ECUIO_CONSENT_LINE_BRICKED, ECUIO_CONSENT_LINE_OWN_RISK};
    const std::set<uint32_t> exposures = {
        ECUIO_CONSENT_LINE_EMISSIONS_READ, ECUIO_CONSENT_LINE_WARRANTY_READ,
        ECUIO_CONSENT_LINE_COPY_DATA,      ECUIO_CONSENT_LINE_COPYRIGHT,
        ECUIO_CONSENT_LINE_EMISSIONS,      ECUIO_CONSENT_LINE_STABILITY,
        ECUIO_CONSENT_LINE_RESTRAINTS,     ECUIO_CONSENT_LINE_WARRANTY};
    for (const ecuio_consent_line_t& l :
         lines_of(ECUIO_CONSENT_SET_READ | ECUIO_CONSENT_SET_WRITE)) {
        EXPECT_EQ(l.flags, actions.count(l.id) ? ECUIO_CONSENT_LINE_ACTION : 0u)
            << l.key;
        EXPECT_EQ(std::string(l.heading).empty(), exposures.count(l.id) == 0)
            << l.key;
    }
    const ecuio_consent_line_t lockout =
        lines_of(ECUIO_CONSENT_SET_CONVERSATION).back();
    EXPECT_STREQ(lockout.key, "lockout");
    EXPECT_EQ(std::string(lockout.text).find('['), std::string::npos)
        << "the count's sentences are lockout-count's, never consent's";
}

CASE_ROW(words_move, an_unknown_set_or_a_short_struct_is_refused, no_fixture)
{
    ecuio_consent_line_t l;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    for (const uint32_t set :
         {0u, 0x8u, ECUIO_CONSENT_SET_WRITE | 0x8u, 0x80000000u}) {
        EXPECT_EQ(ecuio_consent_line(set, 0, &l), ECUIO_ERR_INVALID_ARGUMENT)
            << set;
    }
    EXPECT_EQ(l.id, 0xA5A5A5A5u);
    l.struct_size = sizeof l - 1;
    EXPECT_EQ(ecuio_consent_line(ECUIO_CONSENT_SET_WRITE, 0, &l),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_consent_line(ECUIO_CONSENT_SET_CONVERSATION, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    for (const uint32_t set : kSets) {
        for (const uint32_t id : ids_of(set)) {
            EXPECT_NE(id, ECUIO_CONSENT_LINE_WRITE_ON_ASK);
            EXPECT_NE(id, ECUIO_CONSENT_LINE_LOCKOUT_COUNT)
                << "a run's count is a confirmation's";
            EXPECT_NE(id, ECUIO_CONSENT_LINE_RECOVERY);
        }
    }
}

CASE_ROW(words_move, each_confirmation_shows_its_lines_in_order, no_fixture)
{
    const uint32_t es = ECUIO_CONSENT_LINE_ENGINE_STATE;
    const uint32_t lo = ECUIO_CONSENT_LINE_LOCKOUT;
    const uint32_t lc = ECUIO_CONSENT_LINE_LOCKOUT_COUNT;
    const uint32_t own = ECUIO_CONSENT_LINE_OWN_RISK;
    const uint32_t risks = ECUIO_CONSENT_LINE_WHAT_RISKS;
    const uint32_t limits = ECUIO_CONSENT_LINE_RESTORE_LIMITS;
    const std::vector<uint32_t> write_run = {lc, ECUIO_CONSENT_LINE_POWER,
                                             ECUIO_CONSENT_LINE_NO_UNDO};
    const uint32_t monitors = ECUIO_CONSENT_LINE_MONITORS;
    const std::vector<uint32_t> write_behind = {risks,
                                                es,
                                                lo,
                                                ECUIO_CONSENT_LINE_BRICKED,
                                                limits,
                                                ECUIO_CONSENT_LINE_EMISSIONS,
                                                ECUIO_CONSENT_LINE_STABILITY,
                                                ECUIO_CONSENT_LINE_RESTRAINTS,
                                                ECUIO_CONSENT_LINE_WARRANTY};
    const auto joined = [](std::vector<std::vector<uint32_t>> parts) {
        std::vector<uint32_t> out;
        for (const auto& p : parts) {
            out.insert(out.end(), p.begin(), p.end());
        }
        return out;
    };
    const uint32_t held = ECUIO_CONSENT_LINE_OWN_RESTORE;
    const uint32_t road = ECUIO_CONSENT_LINE_ROAD_USE;
    const uint32_t data = ECUIO_CONSENT_LINE_COPY_DATA;
    const std::vector<uint32_t> dump_behind = {
        risks,
        es,
        lo,
        limits,
        ECUIO_CONSENT_LINE_WARRANTY_READ,
        data,
        ECUIO_CONSENT_LINE_OWN_RISK_READ};

    EXPECT_EQ(confirmed(ECUIO_CONFIRM_UNLOCK),
              (std::vector<uint32_t>{es, lo, lc, own}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_DUMP),
              joined({{lc, ECUIO_CONSENT_LINE_POWER_READ,
                       ECUIO_CONSENT_LINE_CLEAR_CAUSED},
                      dump_behind}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_FLASH),
              joined({write_run, {held, monitors}, write_behind, {road, own}}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_RESTORE_COPY),
              joined({write_run, {monitors}, write_behind, {data, own}}))
        << "no road-use for the module's own copy";
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_RESTORE_FILE),
              joined({write_run, {monitors}, write_behind, {road, data, own}}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_RECOVERY),
              joined({write_run,
                      {ECUIO_CONSENT_LINE_RECOVERY, monitors},
                      write_behind,
                      {road, data, own}}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_CLEAR |
                        ECUIO_CONFIRM_ROUTINE),
              joined({{lc, ECUIO_CONSENT_LINE_POWER_READ,
                       ECUIO_CONSENT_LINE_CLOSING_ROUTINE,
                       ECUIO_CONSENT_LINE_CLEAR_MODULE,
                       ECUIO_CONSENT_LINE_CLEAR_CAUSED},
                      dump_behind}));
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_CLEAR |
                        ECUIO_CONFIRM_CLEAR_EVERY),
              joined({write_run,
                      {held, ECUIO_CONSENT_LINE_CLEAR_EVERY, monitors},
                      write_behind,
                      {road, own}}))
        << "every module's clear names the wider";
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_CLEAR |
                        ECUIO_CONFIRM_CLEAR_EVERY |
                        ECUIO_CONFIRM_CLEAR_MODULES),
              joined({write_run,
                      {held, ECUIO_CONSENT_LINE_CLEAR_EVERY,
                       ECUIO_CONSENT_LINE_CLEAR_MODULES, monitors},
                      write_behind,
                      {road, own}}))
        << "each module's clear covers the module's own";
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_CLEAR_MODULES),
              joined({write_run,
                      {held, ECUIO_CONSENT_LINE_CLEAR_MODULES, monitors},
                      write_behind,
                      {road, own}}));
    ecuio_consent_line_t none{};
    none.struct_size = sizeof none;
    EXPECT_EQ(ecuio_confirm_line(ECUIO_CONFIRM_UNLOCK | ECUIO_CONFIRM_ROUTINE,
                                 0, &none),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_confirm_line(ECUIO_CONFIRM_UNLOCK | ECUIO_CONFIRM_CLEAR, 0,
                                 &none),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "an unlock clears nothing";

    for (const uint32_t c : kConfirms) {
        bool past = false;
        for (const ecuio_consent_line_t& l : lines_of(c, ecuio_confirm_line)) {
            EXPECT_NE(l.id, ECUIO_CONSENT_LINE_COPYRIGHT)
                << "copyright is consent's and an export's, never a write's";
            EXPECT_NE(l.id, ECUIO_CONSENT_LINE_DRY_RUN_LIMITS)
                << "no write needs a run on the simulated ECU";
            EXPECT_NE(l.id, ECUIO_CONSENT_LINE_EMISSIONS_READ)
                << "a dump clears: reading isn't all it does";
            EXPECT_TRUE((l.flags & ECUIO_CONSENT_LINE_ACTION) != 0 ||
                        l.heading[0] != '\0')
                << l.key << " shows in full or by its heading";
            EXPECT_EQ((l.flags & ECUIO_CONSENT_LINE_BEHIND) != 0, past)
                << l.key << ": the lines past what-risks wait behind it";
            past = past || l.id == risks;
        }
    }
}

CASE_ROW(words_move, a_repeat_flash_shows_its_action_lines_alone, no_fixture)
{
    const std::vector<uint32_t> repeat = {
        ECUIO_CONSENT_LINE_LOCKOUT_COUNT, ECUIO_CONSENT_LINE_POWER,
        ECUIO_CONSENT_LINE_NO_UNDO,       ECUIO_CONSENT_LINE_OWN_RESTORE,
        ECUIO_CONSENT_LINE_MONITORS,      ECUIO_CONSENT_LINE_WHAT_RISKS,
        ECUIO_CONSENT_LINE_ENGINE_STATE,  ECUIO_CONSENT_LINE_LOCKOUT,
        ECUIO_CONSENT_LINE_BRICKED,       ECUIO_CONSENT_LINE_RESTORE_LIMITS,
        ECUIO_CONSENT_LINE_OWN_RISK};
    EXPECT_EQ(confirmed(ECUIO_CONFIRM_FLASH | ECUIO_CONFIRM_REPEAT), repeat);

    std::map<uint32_t, uint32_t> flags;
    for (const ecuio_consent_line_t& l : every_line()) {
        flags[l.id] = l.flags & ~ECUIO_CONSENT_LINE_BEHIND;
    }
    for (const uint32_t id :
         {ECUIO_CONSENT_LINE_POWER_READ, ECUIO_CONSENT_LINE_RECOVERY,
          ECUIO_CONSENT_LINE_MONITORS, ECUIO_CONSENT_LINE_OWN_RISK_READ}) {
        EXPECT_EQ(flags.at(id), ECUIO_CONSENT_LINE_ACTION) << id;
    }
    EXPECT_EQ(flags.at(ECUIO_CONSENT_LINE_ROAD_USE), 0u)
        << "a heading at a confirmation, never in full";
    EXPECT_EQ(flags.at(ECUIO_CONSENT_LINE_WHAT_RISKS), 0u);

    ecuio_consent_line_t l;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    for (const uint32_t c : {0u, 7u, ECUIO_CONFIRM_REPEAT,
                             ECUIO_CONFIRM_DUMP | ECUIO_CONFIRM_REPEAT,
                             ECUIO_CONFIRM_RESTORE_FILE | ECUIO_CONFIRM_REPEAT,
                             ECUIO_CONFIRM_FLASH | 0x8000u}) {
        EXPECT_EQ(ecuio_confirm_line(c, 0, &l), ECUIO_ERR_INVALID_ARGUMENT)
            << c;
    }
    EXPECT_EQ(l.id, 0xA5A5A5A5u);
    l.struct_size = sizeof l - 1;
    EXPECT_EQ(ecuio_confirm_line(ECUIO_CONFIRM_FLASH, 0, &l),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_confirm_line(ECUIO_CONFIRM_FLASH, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

CASE_ROW(words_move, every_line_id_has_its_text_on_a_screen, no_fixture)
{
    std::set<uint32_t> shown;
    for (const ecuio_consent_line_t& l : every_line()) {
        shown.insert(l.id);
    }
    for (uint32_t id = ECUIO_CONSENT_LINE_HAVNE_1;
         id <= ECUIO_CONSENT_LINE_CLOSING_ROUTINE; ++id) {
        EXPECT_EQ(shown.count(id),
                  id == ECUIO_CONSENT_LINE_WRITE_ON_ASK ||
                          id == ECUIO_CONSENT_LINE_DRY_RUN_LIMITS
                      ? 0u
                      : 1u)
            << id;
    }
}

CASE_ROW(words_move, a_title_and_an_allow_line_word_the_widest_class,
         no_fixture)
{
    const auto id_of = [](uint32_t set, uint32_t part) {
        ecuio_consent_line_t l;
        std::memset(&l, 0xA5, sizeof l);
        l.struct_size = sizeof l;
        EXPECT_EQ(ecuio_consent_title(set, part, &l), ECUIO_OK) << set;
        EXPECT_EQ(l.flags, 0u);
        EXPECT_STREQ(l.heading, "");
        return l.id;
    };
    const uint32_t c = ECUIO_CONSENT_SET_CONVERSATION;
    const uint32_t r = ECUIO_CONSENT_SET_READ;
    const uint32_t w = ECUIO_CONSENT_SET_WRITE;
    for (const auto& [set, title, allow] :
         {std::tuple{c, ECUIO_CONSENT_LINE_TITLE_CONVERSATION,
                     ECUIO_CONSENT_LINE_ALLOW_CONVERSATION},
          std::tuple{c | r, ECUIO_CONSENT_LINE_TITLE_READ,
                     ECUIO_CONSENT_LINE_ALLOW_READ},
          std::tuple{r, ECUIO_CONSENT_LINE_TITLE_READ,
                     ECUIO_CONSENT_LINE_ALLOW_READ},
          std::tuple{c | w, ECUIO_CONSENT_LINE_TITLE_WRITE,
                     ECUIO_CONSENT_LINE_ALLOW_WRITE},
          std::tuple{c | r | w, ECUIO_CONSENT_LINE_TITLE_WRITE,
                     ECUIO_CONSENT_LINE_ALLOW_WRITE}}) {
        EXPECT_EQ(id_of(set, ECUIO_CONSENT_PART_TITLE), title) << set;
        EXPECT_EQ(id_of(set, ECUIO_CONSENT_PART_ALLOW), allow) << set;
    }

    ecuio_consent_line_t l;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    for (const auto& [set, part] :
         {std::pair{0u, ECUIO_CONSENT_PART_TITLE}, std::pair{0x8u | c, 1u},
          std::pair{c, 0u}, std::pair{c, 3u}}) {
        EXPECT_EQ(ecuio_consent_title(set, part, &l),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << set << " " << part;
    }
    EXPECT_EQ(l.id, 0xA5A5A5A5u) << "out untouched";
    l.struct_size = sizeof l - 1;
    EXPECT_EQ(ecuio_consent_title(c, ECUIO_CONSENT_PART_TITLE, &l),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_consent_title(c, ECUIO_CONSENT_PART_TITLE, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

CASE_ROW(words_move, a_plugins_set_follows_its_tier_and_its_plans_classes,
         no_fixture)
{
    EXPECT_EQ(set_of(conversation_session::made3().json()),
              ECUIO_CONSENT_SET_CONVERSATION);
    EXPECT_EQ(set_of(session_operation::made().json()),
              ECUIO_CONSENT_SET_CONVERSATION | ECUIO_CONSENT_SET_READ);
    EXPECT_EQ(set_of(flash_test::made(flash_test::Flash()).json()),
              ECUIO_CONSENT_SET_CONVERSATION | ECUIO_CONSENT_SET_WRITE);

    conversation_test::Made data = conversation_session::made3();
    data.has_group = false;
    data.has_code = false;
    data.has_binary = false;
    data.tiers = R"(["data"])";
    EXPECT_EQ(set_of(data.json()), 0u) << "a plugin that talks to nothing";

    uint32_t set = 0;
    EXPECT_EQ(ecuio_plugin_consent_set(nullptr, &set), ECUIO_ERR_NULL_ARGUMENT);
    conversation_test::Plugin p =
        conversation_test::load_packed(conversation_session::made3().json());
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(ecuio_plugin_consent_set(p.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

CASE_ROW(words_move, every_line_is_plain_keyboard_text, no_fixture)
{
    const char* british[] = {"co"
                             "lour",
                             "be"
                             "haviour",
                             "li"
                             "cence",
                             "pr"
                             "ogramme",
                             "an"
                             "alys",
                             "ce"
                             "ntre",
                             "or"
                             "ganis",
                             "fa"
                             "vour",
                             "re"
                             "cognis",
                             "ty"
                             "re",
                             "au"
                             "thoris",
                             "ho"
                             "nour"};
    for (const ecuio_consent_line_t& l : every_line()) {
        for (const char* t : {l.key, l.text, l.heading}) {
            const std::string s(t);
            for (const char c : s) {
                const auto u = static_cast<unsigned char>(c);
                EXPECT_TRUE(u >= 0x20 && u <= 0x7E) << l.key << ": " << s;
                EXPECT_TRUE(c != '<' && c != '&') << l.key;
            }
            EXPECT_EQ(s.find("--"), std::string::npos) << l.key;
            for (const char* b : british) {
                EXPECT_EQ(s.find(b), std::string::npos) << l.key << ": " << b;
            }
        }
        EXPECT_FALSE(std::string(l.text).empty()) << l.key;
        EXPECT_FALSE(std::string(l.key).empty());
        const std::string text(l.text);
        if (l.id == ECUIO_CONSENT_LINE_HAVNE_1 ||
            (l.id >= ECUIO_CONSENT_LINE_ALLOW_CONVERSATION &&
             l.id <= ECUIO_CONSENT_LINE_ALLOW_WRITE)) {
            EXPECT_EQ(count(text, "{name}"), 1u);
            EXPECT_EQ(count(text, "{version}"), 1u);
        } else {
            EXPECT_EQ(text.find('{'), std::string::npos) << l.key;
        }
        if (l.id == ECUIO_CONSENT_LINE_LOCKOUT_COUNT) {
            EXPECT_EQ(count(text, "[K]"), 1u);
            EXPECT_EQ(count(text, "[N]"), 1u);
        } else {
            EXPECT_EQ(text.find('['), std::string::npos) << l.key;
        }
    }
}

CASE_ROW(words_move, a_fill_puts_each_value_in_its_placeholder, no_fixture)
{
    const char* text = "{name} {version}: [K] of [N], {name} again";
    size_t n = 0;
    ASSERT_EQ(ecuio_consent_fill(text, "Talker {version}", "1.2.3", 12,
                                 4294967295u, nullptr, 0, &n),
              ECUIO_OK);
    const std::string want =
        "Talker {version} 1.2.3: 12 of 4294967295, Talker {version} again";
    EXPECT_EQ(n, want.size());
    std::string out(n + 1, 'x');
    EXPECT_EQ(ecuio_consent_fill(text, "Talker {version}", "1.2.3", 12,
                                 4294967295u, &out[0], out.size(), &n),
              ECUIO_OK);
    EXPECT_EQ(out.c_str(), want);

    std::string tight(n, 'x');
    n = 0;
    EXPECT_EQ(ecuio_consent_fill(text, "Talker {version}", "1.2.3", 12,
                                 4294967295u, &tight[0], tight.size(), &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(n, want.size()) << "the length a caller needs";
    EXPECT_EQ(tight, std::string(want.size(), 'x')) << "nothing written";

    char buf[8] = "xxxxxxx";
    EXPECT_EQ(ecuio_consent_fill("{name}[K]", nullptr, nullptr, 0, 0, buf,
                                 sizeof buf, &n),
              ECUIO_OK);
    EXPECT_STREQ(buf, "0");
    EXPECT_EQ(ecuio_consent_fill(nullptr, "", "", 0, 0, buf, sizeof buf, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_consent_fill(text, "", "", 0, 0, buf, sizeof buf, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_consent_fill(text, "", "", 0, 0, nullptr, 1, &n),
              ECUIO_ERR_NULL_ARGUMENT);
}

CASE_ROW(words_move, the_words_move_only_with_their_text_version, no_fixture)
{
    std::map<uint32_t, ecuio_consent_line_t> shown;
    for (const ecuio_consent_line_t& l : consent_lines()) {
        shown[l.id] = l;
    }
    EXPECT_EQ(ECUIO_CONSENT_TEXT_VERSION, 3u);
    EXPECT_EQ(
        hashed(consent_lines(), {}),
        "d3885d1d698ba8248e45492b328fc9e5761d473b345c86e0e523462032ccbdbe")
        << "a changed word a consent shows moves this hash and "
           "ECUIO_CONSENT_TEXT_VERSION together";
    EXPECT_EQ(
        hashed(confirm_lines(), shown),
        "d10016816c68cd3f41847dfad906e77cd0fc9ac73bd5a6b54735c955302ee1e7")
        << "a confirmation's own words";
}
} // namespace

TEST(ConsentLinesTest, TheWordsMoveOnlyWithTheirTextVersion)
{
    CASE_ROWS_RUN(words_move);
}

TEST(ConsentLinesTest, EachUnlockStateHasItsOneSentence)
{
    struct row {
        uint8_t unlock;
        uint8_t nrc;
        uint32_t delay_ms;
        const char* state;
        const char* end;
    };
    const row rows[] = {
        {ECUIO_UNLOCK_NONE, 0, 0, "", ""},
        {ECUIO_UNLOCK_WAITING, 0, 0, "Unlocking...", ""},
        {ECUIO_UNLOCK_SEED, 0, 0, "Unlocking...", ""},
        {ECUIO_UNLOCK_KEY, 0, 0, "Unlocking...", ""},
        {ECUIO_UNLOCK_UNLOCKED, 0, 0, "Unlocked, level 0x01",
         "ECU 0x7E8: Unlocked, level 0x01"},
        {ECUIO_UNLOCK_ALREADY_UNLOCKED, 0, 0, "Unlocked, level 0x01", ""},
        {ECUIO_UNLOCK_FAILED, 0x35, 7001,
         "The module refused the key for level 0x01: invalid key (0x35). "
         "Try again in 8 s",
         "ECU 0x7E8: The module refused the key for level 0x01: invalid key "
         "(0x35). Try again in 8 s"},
        {ECUIO_UNLOCK_FAILED, 0x35, 0,
         "The module refused the key for level 0x01: invalid key (0x35)",
         "ECU 0x7E8: The module refused the key for level 0x01: invalid key "
         "(0x35)"},
        {ECUIO_UNLOCK_FAILED, 0, 0,
         "The module didn't take the key for level 0x01",
         "ECU 0x7E8: The module didn't take the key for level 0x01"},
        {ECUIO_UNLOCK_FAILED, 0xF3, 1000,
         "The module refused the key for level 0x01: 0xF3. Try again in 1 s",
         "ECU 0x7E8: The module refused the key for level 0x01: 0xF3. Try "
         "again in 1 s"},
        {ECUIO_UNLOCK_DELAYED, 0, 30000, "The module asks for a wait: 30 s",
         ""},
        {ECUIO_UNLOCK_ENDED, 0x22, 0,
         "The module refused the seed for level 0x01: conditions not correct "
         "(0x22)",
         "ECU 0x7E8: The module refused the seed for level 0x01: conditions "
         "not correct (0x22)"},
        {ECUIO_UNLOCK_ENDED, 0, 0,
         "The unlock of level 0x01 ended before a key went",
         "ECU 0x7E8: The unlock of level 0x01 ended before a key went"},
        {ECUIO_UNLOCK_LOST, 0, 0, "Locked again, the session was lost",
         "ECU 0x7E8: Locked again, the session was lost"},
        {ECUIO_UNLOCK_NO_LEVEL, 0, 0, "", ""},
        {ECUIO_UNLOCK_KEY_TOO_LONG, 0, 0, "", ""},
        {ECUIO_UNLOCK_BUSY, 0, 0, "", ""},
        {ECUIO_UNLOCK_REFUSED, 0, 0, "", ""},
        {200, 0, 0, "", ""},
    };
    const auto said = [](const ecuio_channel_conversation_t& r, uint32_t kind) {
        char buf[256];
        size_t n = 99;
        EXPECT_EQ(ecuio_unlock_line(&r, kind, buf, sizeof buf, &n), ECUIO_OK);
        EXPECT_EQ(n, std::strlen(buf));
        return std::string(buf);
    };
    for (const row& w : rows) {
        ecuio_channel_conversation_t r{};
        r.rx_id = 0x7E8;
        r.level = 0x01;
        r.unlock = w.unlock;
        r.nrc = w.nrc;
        r.delay_left_ms = w.delay_ms;
        EXPECT_EQ(said(r, ECUIO_UNLOCK_LINE_STATE), w.state) << int{w.unlock};
        EXPECT_EQ(said(r, ECUIO_UNLOCK_LINE_END), w.end) << int{w.unlock};
    }

    ecuio_channel_conversation_t r{};
    r.unlock = ECUIO_UNLOCK_LOST;
    const std::string want = "Locked again, the session was lost";
    size_t n = 0;
    EXPECT_EQ(ecuio_unlock_line(&r, ECUIO_UNLOCK_LINE_STATE, nullptr, 0, &n),
              ECUIO_OK);
    EXPECT_EQ(n, want.size()) << "the length a caller needs";
    std::string tight(want.size(), 'x');
    n = 0;
    EXPECT_EQ(ecuio_unlock_line(&r, ECUIO_UNLOCK_LINE_STATE, &tight[0],
                                tight.size(), &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(n, want.size());
    EXPECT_EQ(tight, std::string(want.size(), 'x')) << "nothing written";
    n = 7;
    EXPECT_EQ(ecuio_unlock_line(&r, 2, nullptr, 0, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(n, 7u) << "length untouched for an unknown kind";
    EXPECT_EQ(ecuio_unlock_line(nullptr, 0, nullptr, 0, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_unlock_line(&r, 0, nullptr, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_unlock_line(&r, 0, nullptr, 1, &n),
              ECUIO_ERR_NULL_ARGUMENT);
}
