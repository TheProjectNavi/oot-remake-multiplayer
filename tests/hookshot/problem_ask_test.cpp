// SPDX-License-Identifier: GPL-3.0-or-later
// After a crash, the title's ask to send /bugreport (hookshot/src/coop_problem_ask.h).
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "coop_i18n.h"
#include "coop_problem_ask.h"
#include "coop_title_native.h"
#include "../test_temp.h"

using namespace CoopProblemAsk;

namespace {
// 2026-11-21 12:00:00 UTC
constexpr std::int64_t kNow = 1795262400;
}  // namespace

TEST_CASE("problem ask: a crash record's time from its name") {
    CHECK(CrashTime("crash-19700101T000000Z.txt") == 0);
    CHECK(CrashTime("crash-20261121T120000Z.txt") == kNow);
    CHECK(CrashTime("crash-20261121T115959Z-4812-2.txt") == kNow - 1);
    CHECK(CrashTime("crash-20240229T000000Z.txt") == 1709164800);   // (a leap day)
    // not crash records: an unclean end, Longshot's ledger, ours, broken names
    CHECK_FALSE(CrashTime("unclean-20261121T120000Z.txt"));
    CHECK_FALSE(CrashTime("shown.txt"));
    CHECK_FALSE(CrashTime("crash-20261121T120000Z.log"));
    CHECK_FALSE(CrashTime("crash-20261121X120000Z.txt"));
    CHECK_FALSE(CrashTime("crash-20261121T120000Z-.txt"));
    CHECK_FALSE(CrashTime("crash-20261121T120000Z-12.txt"));
    CHECK_FALSE(CrashTime("crash-20261321T120000Z.txt"));
    CHECK_FALSE(CrashTime("crash-2026112"));
}

TEST_CASE("problem ask: the newest crash not asked about, once") {
    const std::vector<std::string> pending{"unclean-20261121T115000Z.txt", "crash-20261120T120000Z.txt",
                                           "crash-20261121T110000Z-77-1.txt", "notes.txt"};
    CHECK(Due(pending, "", kNow) == "crash-20261121T110000Z-77-1.txt");
    // after the ask, every crash pending is listed: no second ask for the older one
    const std::string asked = AskedAfter(pending);
    CHECK(asked == "crash-20261120T120000Z.txt\ncrash-20261121T110000Z-77-1.txt\n");
    CHECK_FALSE(Due(pending, asked, kNow));
    // a new crash later: asked about again; a Windows file's line ends still match
    std::vector<std::string> later = pending;
    later.push_back("crash-20261121T113000Z.txt");
    CHECK(Due(later, asked, kNow) == "crash-20261121T113000Z.txt");
    CHECK_FALSE(Due(later, "crash-20261121T113000Z.txt\r\n", kNow) == "crash-20261121T113000Z.txt");
}

TEST_CASE("problem ask: old crashes, a clock set wrong, no crash") {
    CHECK_FALSE(Due(std::vector<std::string>{"crash-20261118T115959Z.txt"}, "", kNow));   // (over three days)
    CHECK(Due(std::vector<std::string>{"crash-20261118T120001Z.txt"}, "", kNow));
    CHECK_FALSE(Due(std::vector<std::string>{"crash-20261121T121000Z.txt"}, "", kNow));   // (10 minutes ahead)
    CHECK(Due(std::vector<std::string>{"crash-20261121T120400Z.txt"}, "", kNow));
    CHECK_FALSE(Due(std::vector<std::string>{"unclean-20261121T115000Z.txt"}, "", kNow));
    CHECK_FALSE(Due(std::vector<std::string>{}, "", kNow));
}

TEST_CASE("problem ask: the words fit the title's buttons") {
    for (const auto& words : {kWords, kStuckWords}) {
        for (const char* w : words) {
            CHECK(std::string(w).size() <= CoopTitleNative::kTextBytes);
        }
    }
}

TEST_CASE("problem ask: the words fit the title's buttons in Chinese too") {
    for (const char* code : {"zh-Hans", "zh-Hant"}) {
        const CoopI18n::Lang* lang = nullptr;
        for (int i = 0; i < CoopI18n::kLangCount; ++i) {
            if (std::string(CoopI18n::kLangs[i].code) == code) lang = &CoopI18n::kLangs[i];
        }
        REQUIRE(lang != nullptr);
        for (const auto& words : {kWords, kStuckWords}) {
            for (const char* w : words) {
                const std::string text = CoopI18n::Tr(lang, w);
                CHECK_MESSAGE(text != w, w);   // (each has its line)
                CHECK(text.size() <= CoopTitleNative::kTextBytes);
            }
        }
    }
}

TEST_CASE("problem ask: the bug-reports folder's files") {
    namespace fs = std::filesystem;
    const fs::path game = ModTestDir("coop-problem-ask");
    const fs::path dir = game / "bug-reports";
    CHECK(PendingNames(dir).empty());   // (no folder)
    CHECK(ReadAsked(dir).empty());
    fs::create_directories(dir / "pending");
    std::ofstream(dir / "pending" / "crash-20261121T110000Z.txt") << "run_id: x\n";
    const auto names = PendingNames(dir);
    REQUIRE(names.size() == 1);
    CHECK(names[0] == "crash-20261121T110000Z.txt");
    CHECK(WriteAsked(dir, AskedAfter(names)));
    CHECK(ReadAsked(dir) == "crash-20261121T110000Z.txt\n");
    CHECK_FALSE(Due(PendingNames(dir), ReadAsked(dir), kNow));
    // A crash the kit already sent (bug-reports/coop-sent.txt, CRLF or LF) is not asked about; another one still is.
    CHECK(ReadSent(dir).empty());
    std::ofstream(dir / "pending" / "crash-20261121T113000Z-4242-1.txt") << "run_id: y\n";
    CHECK(Due(PendingNames(dir), ReadAsked(dir) + "\n" + ReadSent(dir), kNow) ==
          std::optional<std::string>("crash-20261121T113000Z-4242-1.txt"));
    std::ofstream(dir / "coop-sent.txt", std::ios::binary) << "crash-20261121T113000Z-4242-1.txt\r\n";
    CHECK(ReadSent(dir) == "crash-20261121T113000Z-4242-1.txt\r\n");
    CHECK_FALSE(Due(PendingNames(dir), ReadAsked(dir) + "\n" + ReadSent(dir), kNow));
    CHECK(Due(PendingNames(dir), ReadSent(dir), kNow) == std::optional<std::string>("crash-20261121T110000Z.txt"));
    std::error_code ec;
    fs::remove_all(game, ec);
}

TEST_CASE("problem ask: a stuck load's record (black-01112)") {
    CHECK(StuckName(kNow) == "stuck-20261121T120000Z.txt");
    CHECK(StuckName(0) == "stuck-19700101T000000Z.txt");
    CHECK(StuckName(1709164800 + 86399) == "stuck-20240229T235959Z.txt");   // (a leap day's last second)
    CHECK(CrashTime(StuckName(kNow - 61)) == kNow - 61);
    CHECK(IsStuck("stuck-20261121T120000Z.txt"));
    CHECK_FALSE(IsStuck("crash-20261121T120000Z.txt"));
    CHECK_FALSE(CrashTime("stuck-2026"));
    // the newest of a crash and a stuck load is asked about; once asked, neither again
    const std::vector<std::string> pending{"crash-20261121T100000Z.txt", "stuck-20261121T110000Z.txt"};
    CHECK(Due(pending, "", kNow) == std::optional<std::string>("stuck-20261121T110000Z.txt"));
    CHECK_FALSE(Due(pending, AskedAfter(pending), kNow));
    CHECK_FALSE(Due(std::vector<std::string>{"stuck-20261118T115959Z.txt"}, "", kNow));   // (over three days)
}

TEST_CASE("problem ask: stuck records in bug-reports/coop-stuck") {
    namespace fs = std::filesystem;
    const fs::path game = ModTestDir("coop-stuck-ask");
    const fs::path dir = game / "bug-reports";
    CHECK(StuckNames(dir).empty());   // (no folder)
    const std::string name = StuckName(kNow - 30);
    CHECK(WriteStuck(dir, name, "a scene load ran 120 s\n"));
    std::ofstream(dir / "coop-stuck" / "notes.txt") << "x";   // (not a record)
    const auto names = StuckNames(dir);
    REQUIRE(names.size() == 1);
    CHECK(names[0] == name);
    CHECK(PendingNames(dir).empty());   // (Longshot's pending folder is not ours)
    CHECK(Due(names, "", kNow) == std::optional<std::string>(name));
    CHECK(RemoveStuck(dir, name));
    CHECK(StuckNames(dir).empty());
    CHECK(RemoveStuck(dir, name));   // (gone already: fine)
    std::error_code ec;
    fs::remove_all(game, ec);
}

TEST_CASE("problem ask: a stuck load's record is taken back from the folder it was written to") {
    // fix-stuck-load-path: the frame wrote it under the bug-reports folder and removed it from coop.ini's folder, so
    // a load that ended after all left its record and the next title asked about it.
    namespace fs = std::filesystem;
    const fs::path game = ModTestDir("coop-stuck-take");
    const fs::path reports = game / "diagnostics" / "bug-reports";
    StuckRecord record;
    CHECK(record.Take());   // (none written: nothing to do)
    CHECK(record.Write(reports, StuckName(kNow), "a scene load ran 120 s\n"));
    REQUIRE(StuckNames(reports).size() == 1);
    CHECK(record.Take());
    CHECK(StuckNames(reports).empty());   // (the next title does not ask)
    CHECK(record.name().empty());
    CHECK(record.Take());   // (taken already: fine)
    std::error_code ec;
    fs::remove_all(game, ec);
}

TEST_CASE("problem ask: a stuck record takes later lines, a failed write says why") {
    // tooling-stuck-load-record-0143: "left with the load on" / "still loading" go to the record; the log says why
    // a record could not be written.
    namespace fs = std::filesystem;
    const fs::path game = ModTestDir("coop-stuck-append");
    const fs::path reports = game / "bug-reports";
    StuckRecord record;
    CHECK_FALSE(record.Append("x\n"));   // (none written)
    REQUIRE(record.Write(reports, StuckName(kNow), "a scene load ran 120 s\n"));
    CHECK(record.why().empty());
    CHECK(record.Append("left with the load on after 130 s (title)\n"));
    std::ifstream in(reports / "coop-stuck" / record.name(), std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    CHECK(text == "a scene load ran 120 s\nleft with the load on after 130 s (title)\n");
    CHECK(record.Take());
    CHECK_FALSE(record.Append("x\n"));   // (taken back: nothing to add to)
    StuckRecord none;
    CHECK_FALSE(none.Write(fs::path(), StuckName(kNow), "x\n"));
    CHECK(none.why() == "no bug-reports folder known");
    std::ofstream(game / "file") << "x";   // (a file where the folder should be)
    StuckRecord blocked;
    CHECK_FALSE(blocked.Write(game / "file", StuckName(kNow), "x\n"));
    CHECK_FALSE(blocked.why().empty());
    std::error_code ec;
    fs::remove_all(game, ec);
}

TEST_CASE("problem ask: where Longshot keeps its bug reports (v4 diagnostics/bug-reports, v3 beside the game)") {
    namespace fs = std::filesystem;
    const fs::path root = ModTestDir("coop-reports-folder");
    const fs::path build = root / "builds" / "default", home = root / "squadala";
    fs::create_directories(build / "data");
    // v3 (no data/image.bin in the program's folder): bug-reports in the folder the bridge names.
    CHECK(ReportsFolder(build, home) == home / "bug-reports");
    CHECK(ReportsFolder(fs::path(), home) == home / "bug-reports");
    // v4 (every v4 build has data/image.bin, longshot-game layout.rs arrange): diagnostics/bug-reports in the game folder.
    std::ofstream(build / "data" / "image.bin") << "x";
    CHECK(ReportsFolder(build, home) == build / "diagnostics" / "bug-reports");
    CHECK_FALSE(ProgramFolder().empty());   // (the test program's own folder)
    std::error_code ec;
    fs::remove_all(root, ec);
}
