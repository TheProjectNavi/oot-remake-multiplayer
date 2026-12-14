// SPDX-License-Identifier: GPL-3.0-or-later
// The character files' scan on its worker (lichii/hook/coop_background_scan.h): the game's threads never wait for it.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <random>
#include <string>
#include <stdexcept>
#include <thread>

#include "coop_background_scan.h"

namespace {

bool Reaches(const CoopBackgroundScan::Scan<int>& scan, std::uint64_t finished) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (scan.Finished() < finished) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

}  // namespace

TEST_CASE("background scan: asking and reading never wait for a slow scan, and a later ask sees a change") {
    std::promise<void> disk;   // the first scan is stuck on a slow disk until this is set
    std::shared_future<void> ready = disk.get_future().share();
    std::atomic<int> folder{1};
    CoopBackgroundScan::Scan<int> scan([&] {
        const int seen = folder;
        ready.wait();
        return seen;
    });
    CHECK(scan.Latest() == nullptr);
    scan.Request();
    scan.Request();   // (returns while the scan is stuck)
    CHECK(scan.Latest() == nullptr);
    disk.set_value();
    REQUIRE(Reaches(scan, 1));
    const auto first = scan.Latest();
    REQUIRE(first);
    CHECK(*first == 1);
    folder = 2;   // a new mod pack
    scan.Request();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (*scan.Latest() != 2 && std::chrono::steady_clock::now() < end) std::this_thread::yield();
    CHECK(*scan.Latest() == 2);
    CHECK(*first == 1);   // (a snapshot already handed out stays as it was)
}

TEST_CASE("background scan: First waits for the first scan, asking for it if nobody did") {
    std::atomic<int> scans{0};
    CoopBackgroundScan::Scan<int> scan([&] { return ++scans; });
    REQUIRE(scan.First());
    CHECK(*scan.First() == 1);
    CHECK(scans == 1);   // (a finished scan is not made again)
}

TEST_CASE("background scan: a scan that throws keeps the one before it and does not hang First") {
    std::atomic<bool> fail{true};
    std::atomic<int> said{0};
    CoopBackgroundScan::Scan<int> scan(
        [&] {
            if (fail) throw std::runtime_error("denied");
            return 7;
        },
        [&](const char*) { ++said; });
    CHECK(scan.First() == nullptr);
    CHECK(said == 1);
    fail = false;
    scan.Request();
    REQUIRE(Reaches(scan, 2));
    fail = true;
    scan.Request();
    REQUIRE(Reaches(scan, 3));
    REQUIRE(scan.Latest());
    CHECK(*scan.Latest() == 7);
}

TEST_CASE("background write: the latest text ends up in the file, whole, and an old file is replaced") {
    namespace fs = std::filesystem;
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / ("coop-write-later-" + std::to_string(rd()));
    fs::create_directories(dir);
    const fs::path file = dir / "picks.txt";
    std::ofstream(file) << "old and longer than the new";
    {
        CoopBackgroundScan::WriteLater out(file);
        out.Write("one");
        out.Write("two");
        std::string seen;
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (seen != "two" && std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (out.Finished() == 0) continue;
            out.Retry();   // (Windows: the rename fails while this loop holds the file open; the text is kept for it)
            std::ifstream in(file);
            std::getline(in, seen);
        }
        CHECK(seen == "two");
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("background write: a failed write is kept and Retry writes it once the folder is there") {
    namespace fs = std::filesystem;
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / ("coop-write-retry-" + std::to_string(rd()));
    const fs::path file = dir / "picks.txt";   // (its folder is missing: the write fails)
    std::atomic<int> failed{0};
    CoopBackgroundScan::WriteLater out(file, [&](const char*) { ++failed; });
    out.Write("kept");
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (out.Finished() == 0 && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(failed == 1);
    fs::create_directories(dir);
    out.Retry();
    std::string seen;
    while (seen != "kept" && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::ifstream in(file);
        std::getline(in, seen);
    }
    CHECK(seen == "kept");
    out.Stop();
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("background scan: Stop joins the worker, a text still waiting is written, nothing runs or waits after it") {
    std::atomic<int> made{0};
    CoopBackgroundScan::Scan<int> scan([&] { return ++made; });
    scan.Request();
    scan.Stop();
    const int after_stop = made;
    scan.Request();                                   // (does nothing now)
    scan.Stop();                                      // (twice is fine)
    CHECK(made == after_stop);
    CoopBackgroundScan::Scan<int> never([] { return 1; });
    never.Stop();
    CHECK(never.First() == nullptr);                  // (no hang: no scan will come)

    namespace fs = std::filesystem;
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / ("coop-write-stop-" + std::to_string(rd()));
    fs::create_directories(dir);
    const fs::path file = dir / "picks.txt";
    {
        CoopBackgroundScan::WriteLater out(file);
        out.Write("last");
        out.Stop();                                   // (joined: the file is whole now, on this thread if need be)
        std::ifstream in(file);
        std::string seen;
        std::getline(in, seen);
        CHECK(seen == "last");
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}
