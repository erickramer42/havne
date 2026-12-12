// File/layer: cli/journal_folder.h | havne-cli, Qt-free, header-only
// Testing: UNIT: CliJournalFolderTest (test_cli); HARNESS:
//          CliElm327RunTest (a read's note, tests/cli_elm327.py)

#ifndef HAVNE_CLI_JOURNAL_FOLDER_H
#define HAVNE_CLI_JOURNAL_FOLDER_H

#include <filesystem>
#include <string>
#include <system_error>

namespace cli {

struct JournalPick {
    std::string folder;
    std::string refusal;
    bool unchecked = false;
};

inline JournalPick pick_journal_folder(bool writes, const std::string& own,
                                       const std::string& home)
{
    JournalPick pick;
    std::string folder = own;
    if (folder.empty() && !home.empty()) {
        folder = home + "/backups";
    }
    std::error_code ec;
    if (writes) {
        if (folder.empty()) {
            pick.refusal =
                "no settings folder is known: the flash journals are kept in "
                "its backups folder (set HAVNE_SETTINGS_DIR)";
            return pick;
        }
        std::filesystem::create_directories(std::filesystem::u8path(folder),
                                            ec);
        pick.folder = folder;
        return pick;
    }
    if (!home.empty() && std::filesystem::is_directory(
                             std::filesystem::u8path(home + "/backups"), ec)) {
        pick.folder = home + "/backups";
    } else {
        pick.unchecked = true;
    }
    return pick;
}

} // namespace cli

#endif // HAVNE_CLI_JOURNAL_FOLDER_H
