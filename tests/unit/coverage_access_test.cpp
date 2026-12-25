// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The coverage functions of IEEE 1800-2023 40.3 below the VM: scopes, the
// files of a save and what a merge refuses. tests/cli/run_coverage_control_tests.py
// runs them in designs.

#include "kirimasim/kernel/coverage_access.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/store.h"

namespace k = kirimasim::kernel;

namespace {

constexpr int kStart = 0, kStop = 1, kReset = 2, kCheck = 3, kModule = 10, kHierarchy = 11;
constexpr int kAssertion = 20, kState = 21, kStatement = 22, kToggle = 23;
using Access = k::CoverageAccess;

/// top holds sub; four statements in top, two in sub, and one bit in sub.
class CoverageAccessTest : public testing::Test {
protected:
    void SetUp() override {
        folder_ = std::filesystem::temp_directory_path() /
                  ("kirimasim-coverage-" +
                   std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
        std::filesystem::remove_all(folder_);
        std::filesystem::create_directories(folder_);
        coverage_.resetCode(8);
        slot_ = store_.add(k::Domain::Four, 1, 1, k::Init::X);
        coverage_.bindToggle(store_, slot_, 6);
        access_.addScope("top", Access::kNoScope, false, true);
        access_.addScope("top.sub", 0, false, true);
        access_.addScope("pack", Access::kNoScope, true, false);
        access_.addDefinition("leaf", {1});
        for (std::uint32_t i = 0; i < 6; ++i)
            access_.addPoint(Access::Type::Statement, i < 4 ? 0 : 1, i, true);
        access_.addPoint(Access::Type::Toggle, 1, 6, true);
        access_.addPoint(Access::Type::Toggle, 1, 7, false);
    }
    void TearDown() override { std::filesystem::remove_all(folder_); }

    std::string file(std::string_view name) const { return (folder_ / name).string(); }
    std::string read(std::string_view name) const {
        std::ifstream in(file(name) + ".kirimacov", std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    void write(std::string_view name, std::string_view text) const {
        std::ofstream(file(name) + ".kirimacov", std::ios::binary) << text;
    }
    void drive(bool value) {
        *store_.element(slot_, 0) = value ? 1 : 0;
        store_.element(slot_, 0)[1] = 0;
    }
    static std::string identify(const void*, std::uint32_t point) {
        return "p" + std::to_string(point);
    }

    std::filesystem::path folder_;
    k::Store store_;
    k::SlotId slot_{};
    k::Coverage coverage_;
    Access access_{coverage_, store_, &identify, nullptr};
};

TEST_F(CoverageAccessTest, ScopesNameInstancesDefinitionsAndTheRoot) {
    const auto items = [&](int extent, Access::Target t) {
        return access_.maximum(kStatement, extent, t);
    };
    EXPECT_EQ(items(kHierarchy, {}), 6);
    EXPECT_EQ(items(kModule, {}), 0);
    EXPECT_EQ(items(kModule, {.scope = 0}), 4);
    EXPECT_EQ(items(kHierarchy, {.scope = 0}), 6);
    EXPECT_EQ(items(kHierarchy, {.name = "leaf"}), 2);
    EXPECT_EQ(items(kModule, {.name = "top"}), 4);
    EXPECT_EQ(items(kModule, {.name = "pack"}), 0);
    EXPECT_EQ(items(kModule, {.name = "none"}), Access::kError);
    EXPECT_EQ(items(kModule, {.name = ""}), Access::kError);
    EXPECT_EQ(items(9, {}), Access::kError);
    EXPECT_EQ(access_.maximum(kStatement + 2, kModule, {}), Access::kError);
    EXPECT_EQ(access_.control(kCheck + 1, kStatement, kModule, {}), Access::kError);
    EXPECT_EQ(access_.control(kCheck, kAssertion, kHierarchy, {}), Access::kNoCoverage);
    EXPECT_EQ(access_.control(kStop, kState, kHierarchy, {}), Access::kOk);
    EXPECT_EQ(access_.control(kCheck, kStatement, kHierarchy, {}), Access::kOk);
    access_.addScope("top.outside", 0, false, false);
    EXPECT_EQ(access_.control(kCheck, kStatement, kHierarchy, {}), Access::kPartial);
    EXPECT_EQ(access_.control(kStart, kStatement, kModule, {.scope = 3}), Access::kNoCoverage);
}

TEST_F(CoverageAccessTest, AStopKeepsCountsAndAResetClearsThem) {
    coverage_.hitCode(0);
    EXPECT_EQ(access_.control(kStop, kStatement, kModule, {.scope = 0}), Access::kOk);
    coverage_.hitCode(0);
    coverage_.hitCode(1);
    coverage_.hitCode(4);
    EXPECT_EQ(coverage_.codeCounts()[0], 1U);
    EXPECT_EQ(access_.covered(kStatement, kHierarchy, {}), 2);
    EXPECT_EQ(access_.control(kReset, kStatement, kHierarchy, {}), Access::kOk);
    EXPECT_EQ(access_.covered(kStatement, kHierarchy, {}), 0);
    coverage_.hitCode(1);
    EXPECT_EQ(access_.control(kStart, kStatement, kModule, {.scope = 0}), Access::kOk);
    coverage_.hitCode(2);
    EXPECT_EQ(access_.covered(kStatement, kHierarchy, {}), 1);
}

TEST_F(CoverageAccessTest, ACallReadsTheSignalsAndABitNeedsBothValues) {
    EXPECT_EQ(access_.covered(kToggle, kHierarchy, {}), 0);
    drive(true);
    EXPECT_EQ(access_.covered(kToggle, kHierarchy, {}), 0);
    EXPECT_EQ(access_.control(kStop, kToggle, kHierarchy, {}), Access::kOk);
    drive(false);
    EXPECT_EQ(access_.covered(kToggle, kHierarchy, {}), 0);
    EXPECT_EQ(access_.control(kStart, kToggle, kHierarchy, {}), Access::kOk);
    EXPECT_EQ(access_.covered(kToggle, kHierarchy, {}), 1);
    EXPECT_EQ(coverage_.codeCounts()[7], 0U);  // The fall was during the stop.
}

TEST_F(CoverageAccessTest, SavesKeepTheOtherTypesAndMergesAddWithSaturation) {
    coverage_.hitCode(3);
    drive(false);
    ASSERT_EQ(access_.save(kStatement, file("a")), Access::kOk);
    EXPECT_EQ(read("a"),
              "kirimasim.coverage-data/1\n[statement]\np0\t0\np1\t0\np2\t0\np3\t1\np4\t0\np5\t0\n");
    ASSERT_EQ(access_.save(kToggle, file("a")), Access::kOk);
    EXPECT_NE(read("a").find("[statement]\np0\t0\n"), std::string::npos);
    EXPECT_NE(read("a").find("[toggle]\np6\t1\t0\np7\t1\t0\n"), std::string::npos);
    EXPECT_EQ(access_.save(kAssertion, file("a")), Access::kNoCoverage);
    EXPECT_EQ(access_.merge(kAssertion, file("a")), Access::kNoCoverage);
    ASSERT_EQ(access_.merge(kStatement, file("a")), Access::kOk);
    EXPECT_EQ(coverage_.codeCounts()[3], 2U);
    ASSERT_EQ(access_.control(kReset, kToggle, kHierarchy, {}), Access::kOk);
    drive(true);
    ASSERT_EQ(access_.merge(kToggle, file("a")), Access::kOk);
    EXPECT_EQ(access_.covered(kToggle, kHierarchy, {}), 1);
    write("a", "kirimasim.coverage-data/1\n[statement]\np0\t0\np1\t18446744073709551615\np2\t0\n"
               "p3\t18446744073709551614\np4\t0\np5\t0\n");
    ASSERT_EQ(access_.merge(kStatement, file("a")), Access::kOk);
    EXPECT_EQ(coverage_.codeCounts()[1], UINT64_MAX);
    EXPECT_EQ(coverage_.codeCounts()[3], UINT64_MAX);
}

TEST_F(CoverageAccessTest, AFileOfAnotherRunIsReplacedByTheFirstSave) {
    write("a", "kirimasim.coverage-data/1\n[toggle]\np6\t3\t5\np7\t3\t5\n");
    ASSERT_EQ(access_.save(kStatement, file("a")), Access::kOk);
    EXPECT_EQ(read("a").find("[toggle]"), std::string::npos);
    EXPECT_EQ(access_.merge(kToggle, file("a")), Access::kNoCoverage);
}

TEST_F(CoverageAccessTest, AMalformedOrForeignFileChangesNothing) {
    const std::string head = "kirimasim.coverage-data/1\n[statement]\n";
    const std::string good = "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\np5\t1\n";
    std::string twice = head + good;
    twice.append("[statement]\n").append(good);
    for (const auto& text :
         {std::string{}, std::string{"\n"}, std::string{"other/1\n[statement]\n"} + good,
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\n",  // A line is missing,
          head + good + "p6\t1\n",                       // or is too many,
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\np5\t1",
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np5\t1\np4\t1\n",
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\np5\tx\n",
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\np5\t\n",
          head + "p0\t1\np1\t1\np2\t1\np3\t1\np4\t1\np5\t18446744073709551616\n", twice,
          head + good + "[other]\n", head + good + "[toggle]\np6\t0\t0\n[toggle]\np6\t0\t0\n",
          std::string{"kirimasim.coverage-data/1\np0\t1\n[statement]\n"} + good}) {
        write("bad", text);
        EXPECT_EQ(access_.merge(kStatement, file("bad")), Access::kError) << text;
        EXPECT_EQ(access_.covered(kStatement, kHierarchy, {}), 0) << text;
    }
    write("bad", "kirimasim.coverage-data/1\n[toggle]\np6\t4\t0\np7\t0\t0\n");
    EXPECT_EQ(access_.merge(kToggle, file("bad")), Access::kError);
    EXPECT_EQ(access_.merge(kStatement, file("absent")), Access::kError);
    EXPECT_EQ(access_.merge(kStatement, ""), Access::kError);
    EXPECT_EQ(access_.merge(kToggle + 1, file("bad")), Access::kError);
}

TEST_F(CoverageAccessTest, AFailedSaveLeavesNoFile) {
    EXPECT_EQ(access_.save(kStatement, file("missing/a")), Access::kError);
    EXPECT_EQ(access_.save(kStatement, ""), Access::kError);
    EXPECT_EQ(access_.save(kStatement - 3, file("a")), Access::kError);
    // A folder of that name is in the way of the rename.
    std::filesystem::create_directories(file("b") + ".kirimacov");
    EXPECT_EQ(access_.save(kStatement, file("b")), Access::kError);
    EXPECT_FALSE(std::filesystem::exists(file("b") + ".kirimacov.tmp"));
    EXPECT_FALSE(std::filesystem::exists(file("a") + ".kirimacov"));
}

// The points of an assertion count whether or not an application of VPI
// watches it (39.5.2).
TEST(AssertionPoints, CountWhileAnApplicationComesAndGoes) {
    k::Context context;
    auto& scheduler = context.scheduler();
    context.coverage().resetCode(6);
    scheduler.countAssertion(3, 0);
    for (const std::uint8_t watch : {k::kWatchEvents, std::uint8_t{0}}) {
        scheduler.watchAssertion(3, watch);
        scheduler.assertionResult(k::ProcessId{0}, 3, watch != 0, false, false, k::kNone);
    }
    const auto counts = context.coverage().codeCounts();
    EXPECT_EQ(std::vector(counts.begin(), counts.end()),
              (std::vector<std::uint64_t>{2, 1, 0, 1, 0, 0}));
}

}  // namespace
