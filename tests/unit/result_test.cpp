// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "result.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include <gtest/gtest.h>

TEST(ResultFile, VerifierFaultReportsInternalCodeWithoutStartingSimulation) {
    auto directory = (std::filesystem::temp_directory_path() / "kirimasim-result-XXXXXX").string();
    ASSERT_NE(mkdtemp(directory.data()), nullptr);
    kirimasim::front::CompileResult input;
    input.verifyErrors = "SIR verifier: invalid result";
    kirimasim::driver::RunResult report;
    report.path = directory + "/result.json";
    report.observe(input);
    EXPECT_EQ(report.finish(3, {}, 0), 3);
    std::ifstream file(report.path);
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    EXPECT_NE(text.find(R"("stage":"lowering","exit_code":3)"), std::string::npos);
    EXPECT_NE(text.find(R"("kind":"internal","message":"SIR verifier: invalid result")"),
              std::string::npos);
    EXPECT_EQ(text.find(R"("end":)"), std::string::npos);
    std::filesystem::remove_all(directory);
}
