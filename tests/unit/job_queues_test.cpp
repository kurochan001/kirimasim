// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The queues of $q_initialize and its like (1800-2023 20.15; SYSTEM_TASKS.md
// 17), and the operands that their system calls take.
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/job_queues.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;
using k::QueueStatus;
using k::QueueWord;

TEST(JobQueues, FullLengthAndNumbersKeepTheirBits) {
    k::JobQueues queues;
    const QueueWord most{0x7fffffff, 0}, first{1, 0}, last{2, 0}, low{0x80000000, 0};
    ASSERT_EQ(queues.create(low, last, most), QueueStatus::Ok);
    EXPECT_EQ(queues.create(low, first, first), QueueStatus::Duplicate);
    ASSERT_EQ(queues.add(low, {5, 1}, {~0U, 0}, 0), QueueStatus::Ok);
    ASSERT_EQ(queues.add(low, {6, 0}, {0, 0}, 1), QueueStatus::Ok);
    QueueWord job, inform;
    EXPECT_EQ(queues.remove(low, job, inform, 2), QueueStatus::Ok);
    EXPECT_EQ(job, (QueueWord{6, 0}));
    EXPECT_EQ(queues.remove(low, job, inform, 2), QueueStatus::Ok);
    EXPECT_EQ(job, (QueueWord{5, 1}));
    EXPECT_EQ(inform, (QueueWord{~0U, 0}));
    EXPECT_EQ(queues.remove(low, job, inform, 2), QueueStatus::Empty);
    EXPECT_EQ(job, QueueWord::unknown());
}

TEST(JobQueues, TimesRoundHalvesUpAndKeepTheirLowBits) {
    k::JobQueues queues;
    const QueueWord one{1, 0};
    ASSERT_EQ(queues.create(one, one, {4, 0}), QueueStatus::Ok);
    ASSERT_EQ(queues.add(one, one, one, 0), QueueStatus::Ok);
    const auto longest = [&](std::uint64_t unit, std::uint64_t now) {
        QueueWord value;
        EXPECT_EQ(queues.exam(one, {5, 0}, unit, now, value), QueueStatus::Ok);
        EXPECT_EQ(value.b, 0U);
        return value.a;
    };
    EXPECT_EQ(longest(10, 14), 1U);
    EXPECT_EQ(longest(10, 15), 2U);
    EXPECT_EQ(longest(1, (std::uint64_t{3} << 32) + 7), 7U);
    EXPECT_EQ(longest(1, ~std::uint64_t{0}), 0U);  // Held at 2^63.
}

TEST(SystemCalls, OperandsOfTheQueueTasks) {
    // A program with one call, and the errors that its operands give.
    const auto errors = [](s::Type result, std::vector<s::Operand> operands) {
        s::Design d;
        d.instances = {{"top", "top", s::kNone}};
        d.constants = {{s::s4(32), {1}, {0}}, {s::u2(64), {10}, {}}, {s::u2(64), {0}, {}}};
        d.sources.emplace_back("t.sv");
        const s::SourceLoc at{0, 1, 1};
        s::Process p;
        p.name = "top.initial0";
        p.kind = s::ProcessKind::Initial;
        p.frame = {{"a", s::s4(32)}, {"b", s::s2(32)}};
        p.numTemps = 1;
        p.blocks.resize(1);
        p.blocks[0].instrs = {{s::Op::Syscall, result, s::TempId{0}, std::move(operands), at},
                              {s::Op::Ret, s::voidType(), s::kNone, {}, at}};
        d.processes.push_back(std::move(p));
        std::string out;
        for (const auto& error : s::verify(d))
            out += error.message + '\n';
        return out;
    };
    const auto c = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    const auto f = [](std::uint32_t id) { return s::Operand::frame(s::FrameVarId{id}); };
    const auto t = [](const char* text) { return s::Operand::str(text); };
    EXPECT_EQ(errors(s::s2(32), {t("$q_remove"), c(0), f(0), f(0)}), "");
    EXPECT_EQ(errors(s::s2(32), {t("$q_exam"), c(0), c(0), c(1), f(0)}), "");
    EXPECT_NE(errors(s::s2(32), {t("$q_remove"), c(0), f(0), f(1)}), "");
    EXPECT_NE(errors(s::s2(32), {t("$q_exam"), c(0), c(0), c(2), f(0)}), "");
    EXPECT_NE(errors(s::s2(32), {t("$q_full"), c(0), f(0), f(0)}), "");
    EXPECT_NE(errors(s::s4(32), {t("$q_add"), c(0), c(0), c(0)}), "");
}
}  // namespace
