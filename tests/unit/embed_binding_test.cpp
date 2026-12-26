// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The binding of a library (kirimasim/embed/binding.h): what a direct run
// gives its VM beside the design, written by lib-create as text and read
// back by the library.

#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/embed/binding.h"
#include "kirimasim/sir/design.h"

namespace {
namespace e = kirimasim::embed;
namespace s = kirimasim::sir;
namespace v = kirimasim::vm;

/// A binding with every kind of record, and numbers at their limits.
e::Binding full() {
    e::Binding b;
    b.limits = {1000000000, 1000000, 100000000, 65536, UINT64_MAX};
    b.version = "kirimasim 0.0.0";
    b.waveFile = "out dir/w\n.fst";
    b.waveScopes = {"tb.*", "a,b ?"};
    b.waveGlitches = true;
    v::IslandMember plain{s::ProcessId{0}, 0, 0, {}};
    plain.triggers.push_back({{s::SlotId{1}, 0, 1, 0, 8}, s::Edge::Pos, s::kNone, s::kNone});
    plain.triggers.push_back(
        {{s::SlotId{s::kNone}, 0, 0, 0, 0}, s::Edge::Any, s::SubroutineId{0}, s::SubroutineId{0}});
    v::IslandMember bare{s::ProcessId{1}, 1, 2, {}};
    bare.component = 3;
    b.islands = {plain, bare};
    b.native = true;
    for (std::size_t i = 0; i < b.digest.size(); ++i)
        b.digest[i] = static_cast<std::uint8_t>(i * 9);
    b.regular.bodies = {s::ProcessId{0}, s::ProcessId{1}};
    b.regular.waitingCallers = {s::ProcessId{1}};
    b.regular.callsWaitingTasks = true;
    b.regular.hasFusion = true;
    b.regular.variableSites = {{1, 0, 1, 0, 4, 1, 1, 1}};
    b.regular.sharedBodies = {{s::ProcessId{1}, {{true, false, true}, {0, 2}}}};
    b.regular.countedLoopSlots = {{s::ProcessId{0}, s::SlotId{1}}};
    b.regular.checkpointBodies = {s::ProcessId{0}};
    b.hasKnown = true;
    b.known.bodies = {s::ProcessId{0}};
    b.guards = {{0, {{s::SlotId{1}, 0, 1, 0, 8}}}, {1, {}}};
    return b;
}

/// A design with two processes, two slots and one subroutine.
s::Design small() {
    s::Design d;
    d.processes.resize(2);
    d.processes[1].blocks.resize(2);
    d.slots.resize(2);
    d.subroutines.resize(1);
    return d;
}

TEST(EmbedBinding, TheTextReadsBackAsItWasWritten) {
    for (const auto& binding : {e::Binding{}, full()}) {
        const auto text = e::bindingText(binding);
        e::Binding read;
        std::string error;
        ASSERT_TRUE(e::parseBinding(text, read, error)) << error << "\n" << text;
        EXPECT_EQ(e::bindingText(read), text);
        EXPECT_EQ(read.native, binding.native);
        EXPECT_EQ(read.hasKnown, binding.hasKnown);
        EXPECT_EQ(read.islands.size(), binding.islands.size());
        EXPECT_EQ(read.limits.maxProcs, binding.limits.maxProcs);
    }
    const auto read = [] {
        e::Binding b;
        std::string error;
        EXPECT_TRUE(e::parseBinding(e::bindingText(full()), b, error)) << error;
        return b;
    }();
    ASSERT_EQ(read.islands.size(), 2U);
    ASSERT_EQ(read.islands[0].triggers.size(), 2U);
    EXPECT_EQ(read.islands[0].triggers[0].edge, s::Edge::Pos);
    EXPECT_EQ(read.islands[0].triggers[0].range, (s::SlotRange{s::SlotId{1}, 0, 1, 0, 8}));
    EXPECT_TRUE(read.islands[0].triggers[1].range.slot == s::kNone);
    EXPECT_EQ(read.islands[0].triggers[1].watch, s::SubroutineId{0});
    EXPECT_EQ(read.islands[1].component, 3U);
    EXPECT_EQ(read.islands[0].component, UINT32_MAX);
    EXPECT_EQ(read.digest, full().digest);
    EXPECT_EQ(read.regular.sharedBodies.front().second.tokens,
              (std::vector<bool>{true, false, true}));
    EXPECT_EQ(read.regular.sharedBodies.front().second.blocks, (std::vector<std::uint8_t>{0, 2}));
    EXPECT_TRUE(read.regular.callsWaitingTasks);
    EXPECT_TRUE(read.regular.hasFusion);
    ASSERT_EQ(read.guards.size(), 2U);
    EXPECT_EQ(read.guards[0].inputs.size(), 1U);
    EXPECT_TRUE(read.guards[1].inputs.empty());
    // The version and the waveform options of lib-create, any bytes.
    EXPECT_EQ(read.version, "kirimasim 0.0.0");
    EXPECT_EQ(read.waveFile, "out dir/w\n.fst");
    EXPECT_EQ(read.waveScopes, (std::vector<std::string>{"tb.*", "a,b ?"}));
    EXPECT_TRUE(read.waveGlitches);
}

TEST(EmbedBinding, TextThatBindingTextDoesNotWriteIsRefused) {
    const auto text = e::bindingText(full());
    const auto refused = [](std::string_view bad) {
        e::Binding b;
        std::string error;
        const bool read = e::parseBinding(bad, b, error);
        EXPECT_FALSE(read) << bad;
        EXPECT_FALSE(error.empty());
        return !read;
    };
    EXPECT_TRUE(refused(""));
    EXPECT_TRUE(refused("kirimasim-binding 2\nend\n"));
    EXPECT_TRUE(refused(text.substr(0, text.size() - 4)));  // no end
    EXPECT_TRUE(refused(text + "end\n"));                   // after the end
    EXPECT_TRUE(refused(text.substr(0, text.size() - 1)));  // no last newline
    for (const std::string_view line :
         {"limits 1 2 3 4", "limits 1 2 3 4 5 6", "limits 1 2 3 4 -5", "island 0 0 0 0 1 1 0",
          "island 0 0 0 0 1 1 0 0 0 0 4 0 0", "island 0 0 0 0 99", "island 4294967296 0 0 0 0",
          "native 00", "facts regular", "bodies 1 0", "unknown 1", "version 6", "version 6g",
          "wave", "wave 61 62", "wave-scope", "wave-glitches 1"}) {
        const std::string bad = "kirimasim-binding 1\n" + std::string(line) + "\nend\n";
        EXPECT_TRUE(refused(bad));
    }
    // A facts block comes after the native line, regular before known, and
    // the guards last.
    const std::string native = "kirimasim-binding 1\nnative " + std::string(64, 'a') + "\n";
    EXPECT_TRUE(refused(native + "facts known\nend\n"));
    EXPECT_TRUE(refused(native + "facts regular\nguard 0 0\nbodies 0\nend\n"));
    EXPECT_TRUE(refused(native + "facts regular\nflags 2 0\nend\n"));
    EXPECT_TRUE(refused(native + "facts regular\nguard 0 0\nfacts known\nend\n"));
    EXPECT_TRUE(refused("kirimasim-binding 1\nnative " + std::string(64, 'g') + "\nend\n"));
    // The version and the waveform options come before the islands, in the
    // order bindingText writes them, each once.
    const std::string head = "kirimasim-binding 1\nlimits 1 2 3 4 5\n";
    EXPECT_TRUE(refused(head + "island 0 0 0 0 0\nversion 61\nend\n"));
    EXPECT_TRUE(refused(head + "wave 61\nversion 61\nend\n"));
    EXPECT_TRUE(refused(head + "wave-scope 61\nwave 61\nend\n"));
    EXPECT_TRUE(refused(head + "wave-glitches\nwave-glitches\nend\n"));
    EXPECT_TRUE(refused(head + "wave-glitches\nwave-scope 61\nend\n"));
}

TEST(EmbedBinding, EveryIdMustBeOneOfTheDesign) {
    const auto design = small();
    EXPECT_EQ(e::checkBinding(design, full()), "");
    EXPECT_EQ(e::checkBinding(design, {}), "");
    const auto refused = [&](const e::Binding& b) { return !e::checkBinding(design, b).empty(); };
    auto b = full();
    b.islands[1].process = s::ProcessId{2};
    EXPECT_TRUE(refused(b));
    b = full();
    b.islands[0].triggers[0].range.slot = s::SlotId{2};
    EXPECT_TRUE(refused(b));
    b = full();
    b.islands[0].triggers[1].guard = s::SubroutineId{1};
    EXPECT_TRUE(refused(b));
    b = full();
    b.regular.bodies.push_back(s::ProcessId{5});
    EXPECT_TRUE(refused(b));
    b = full();
    b.regular.variableSites[0].slot = 2;
    EXPECT_TRUE(refused(b));
    b = full();
    b.regular.countedLoopSlots[0].second = s::SlotId{9};
    EXPECT_TRUE(refused(b));
    b = full();
    b.known.sharedBodies.push_back({s::ProcessId{3}, {{true}, {}}});
    EXPECT_TRUE(refused(b));
    b = full();
    b.regular.sharedBodies[0].second = {{true, false}, {1}};  // One block too few.
    EXPECT_TRUE(refused(b));
    b = full();
    b.guards[0].inputs[0].slot = s::SlotId{7};
    EXPECT_TRUE(refused(b));
}

}  // namespace
