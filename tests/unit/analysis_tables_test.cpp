// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <gtest/gtest.h>

#include "../streamed_text.h"
#include "kirimasim/analysis/islands.h"
#include "kirimasim/analysis/tables.h"
#include "kirimasim/analysis/values.h"
#include "kirimasim/sir/text_v1.h"

namespace {
namespace a = kirimasim::analysis;
namespace s = kirimasim::sir;
std::string digestHex(std::string_view bytes) {
    static constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    for (auto byte : a::contentDigest(bytes)) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

s::VerifyOutcome design() {
    s::Design d;
    d.sources = {"design.sv"};
    d.instances = {{"top", "top", s::kNone}};
    s::Slot slot;
    slot.name = "top.q";
    slot.type = s::u2(8);
    slot.instance = s::InstanceId{0};
    d.slots = {slot};
    s::Process p;
    p.name = "top.comb0";
    p.instance = s::InstanceId{0};
    p.kind = s::ProcessKind::Comb;
    p.loc = {0, 1, 1};
    p.numTemps = 2;
    p.blocks = {{{},
                 {{s::Op::Load, s::u2(8), s::TempId{0}, {s::Operand::slot(s::SlotId{0})}, p.loc},
                  {s::Op::Not, s::u2(8), s::TempId{1}, {s::Operand::temp(s::TempId{0})}, p.loc},
                  {s::Op::Ret, s::voidType(), s::kNone, {}, p.loc}}}};
    d.processes = {p, p, p};
    d.processes[1].name = "top.comb1";
    d.processes[2].name = "top.initial2";
    d.processes[2].kind = s::ProcessKind::Initial;
    return s::verifyDesign(std::move(d));
}

TEST(AnalysisTables, MissingStaleAndMalformedFactsYieldNoOptimization) {
    EXPECT_EQ(digestHex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(digestHex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(digestHex(std::string(55, 'a')),
              "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    EXPECT_EQ(digestHex(std::string(56, 'a')),
              "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
    EXPECT_EQ(digestHex(std::string(64, 'a')),
              "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    EXPECT_EQ(digestHex(std::string(1000, '\0')),
              "541b3e9daa09b20bf85fa273e5cbd3e80185aa4ec298e765db87742b70138a53");
    auto source = design();
    if (!source.verified) FAIL() << "fixture design failed verification";
    const auto& verified = *source.verified;
    const auto derived = a::makeTableKey(verified, "test-options", "layout-v1", "fixture-1");
    if (!derived) FAIL() << "missing derived";
    const auto& key = *derived;
    const auto text = s::print1(verified);
    if (!text) FAIL() << "missing text";
    EXPECT_EQ(key.design, a::contentDigest(*text));
    EXPECT_EQ(key.options, a::contentDigest("test-options"));
    a::TableData empty{key, {}, {}, {}};
    const a::ValueSite slot{};
    auto unknown = a::BoundTables::bind(verified, key, empty);
    if (!unknown) FAIL() << "missing unknown";
    EXPECT_EQ(unknown->value(slot), nullptr);
    EXPECT_EQ(unknown->member(s::ProcessId{0}), nullptr);
    const a::ValueSite temp{a::SiteKind::Result, s::Owner::Kind::Process, 0, 0, 0, 0};
    const a::ValueSite use{a::SiteKind::Operand, s::Owner::Kind::Process, 0, 0, 1, 0};
    a::TableData data{key,
                      {{slot,
                        8,
                        a::NoXProof::DeclaredTwoState,
                        {a::PreserveReason::Waveform, a::PreserveReason::Force}},
                       {temp, 8, a::NoXProof::Dataflow, {}},
                       {use, 8, a::NoXProof::DeclaredTwoState, {}}},
                      {{s::ProcessId{0}, 0, 0, {}}, {s::ProcessId{1}, 0, 1, {s::ProcessId{0}}}},
                      {{s::ProcessId{2}, {a::ExclusionReason::Kind, a::ExclusionReason::Delay}}}};
    auto bound = a::BoundTables::bind(verified, key, data);
    if (!bound) FAIL() << "missing bound";
    ASSERT_NE(bound->value(slot), nullptr);
    EXPECT_EQ(bound->value(slot)->preserve, data.values.front().preserve);
    ASSERT_NE(bound->value(use), nullptr);
    ASSERT_NE(bound->member(s::ProcessId{1}), nullptr);
    EXPECT_EQ(bound->member(s::ProcessId{1})->level, 1u);
    ASSERT_NE(bound->exclusion(s::ProcessId{2}), nullptr);
    EXPECT_EQ(bound->exclusion(s::ProcessId{2})->reasons, data.excluded.front().reasons);
    ASSERT_NE(bound->value(temp), nullptr);
    EXPECT_EQ(bound->value(temp)->noX, a::NoXProof::Dataflow);
    for (unsigned change = 0; change < 6; ++change) {
        auto stale = key;
        if (!stale.design) FAIL() << "missing design digest";
        switch (change) {
            case 0: ++stale.sirVersion; break;
            case 1: ++stale.schemaVersion; break;
            case 2: ++(*stale.design)[0]; break;
            case 3: ++stale.options[0]; break;
            case 4: stale.layout += "-other"; break;
            case 5: stale.producer += "-other"; break;
            default: FAIL() << "unexpected identity field";
        }
        EXPECT_FALSE(a::BoundTables::bind(verified, stale, data));
    }
    auto wrongDesign = key;
    if (!wrongDesign.design) FAIL() << "missing design digest";
    ++wrongDesign.design->front();
    empty.key = wrongDesign;
    EXPECT_FALSE(a::BoundTables::bind(verified, wrongDesign, empty));
    auto invalid = data;
    invalid.values.back().width = 32;
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.values.push_back(data.values.front());
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.values.back().site.block = 4;
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.members.front().dependencies = {s::ProcessId{1}};
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.members.back().dependencies = {s::ProcessId{2}};
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.excluded.front().process = s::ProcessId{0};
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
    invalid = data;
    invalid.excluded.front().reasons.clear();
    EXPECT_FALSE(a::BoundTables::bind(verified, key, invalid));
}
TEST(AnalysisTables, KnownBitsFollowVerifiedOperandsAndPreserveFourStateStorage) {
    auto initial = design();
    if (!initial.verified) FAIL() << "missing initial.verified";
    auto d = std::move(*initial.verified).release();
    auto& body = d.processes.front();
    d.slots[0].type = s::u4(8);
    d.slots[0].flags |= s::kObservable;
    for (auto& p : d.processes) {
        p.blocks[0].instrs[0].type = s::u4(8);
        p.blocks[0].instrs[1].type = s::u4(8);
    }
    body.numTemps = 5;
    auto& instructions = body.blocks.front().instrs;
    const auto loc = body.loc;
    const auto input = s::Operand::temp(s::TempId{0});
    instructions.resize(1);
    instructions.push_back({s::Op::Ceq, s::u2(1), s::TempId{1}, {input, input}, loc});
    instructions.push_back(
        {s::Op::To4, s::u4(1), s::TempId{4}, {s::Operand::temp(s::TempId{1})}, loc});
    instructions.push_back(
        {s::Op::Not, s::u4(1), s::TempId{2}, {s::Operand::temp(s::TempId{4})}, loc});
    instructions.push_back({s::Op::Div, s::u4(8), s::TempId{3}, {input, input}, loc});
    instructions.push_back({s::Op::Ret, s::voidType(), s::kNone, {}, loc});
    auto verified = s::verifyDesign(std::move(d));
    if (!verified.verified) FAIL() << "missing verified.verified";
    auto table = a::analyzeIslands(*verified.verified);
    if (!table) FAIL() << "missing table";
    table->values = a::analyzeValues(*verified.verified, false);
    const auto key = table->key;
    const auto bound = a::BoundTables::bind(*verified.verified, key, std::move(*table));
    if (!bound) FAIL() << "missing bound";
    const auto* slot = bound->value({a::SiteKind::Slot, s::Owner::Kind::None, 0, 0, 0, 0});
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->noX, a::NoXProof::Unknown);
    EXPECT_EQ(slot->preserve, (std::vector{a::PreserveReason::Explicit}));
    const auto result = [&](std::uint32_t i) {
        return bound->value({a::SiteKind::Result, s::Owner::Kind::Process, 0, 0, i, 0});
    };
    EXPECT_EQ(result(0), nullptr);
    ASSERT_NE(result(1), nullptr);
    ASSERT_NE(result(2), nullptr);
    EXPECT_EQ(result(2)->noX, a::NoXProof::Dataflow);
    EXPECT_EQ(result(4), nullptr);
}

// Every range of a small array, read by a process of its own, beside one
// writer: the predecessors are those of a comparison of every pair.
TEST(AnalysisTables, WritersReachEveryReaderThatSharesABit) {
    s::Design d;
    d.sources = {"design.sv"};
    d.instances = {{"top", "top", s::kNone}};
    s::Slot array;
    array.name = "top.q";
    array.type = s::u2(4);
    array.instance = s::InstanceId{0};
    array.dims = {{0, 2}};
    auto source = array;
    source.name = "top.d";
    source.dims.clear();
    d.slots = {array, source};
    const s::SourceLoc loc{0, 1, 1};
    std::vector<s::SlotRange> ranges;
    for (std::uint32_t first = 0; first < 3; ++first)
        for (std::uint32_t elements = 0; first + elements <= 3; ++elements)
            for (std::uint32_t lsb = 0; lsb < 4; ++lsb)
                for (std::uint32_t width = 0; lsb + width <= 4; ++width)
                    if ((elements != 0 || first == 0) && (width != 0 || lsb == 0))
                        ranges.push_back({s::SlotId{0}, first, elements, lsb, width});
    s::Process p;
    p.instance = s::InstanceId{0};
    p.kind = s::ProcessKind::Comb;
    p.loc = loc;
    p.blocks = {{{}, {{s::Op::Ret, s::voidType(), s::kNone, {}, loc}}}};
    for (const auto& range : ranges) {
        p.name = "top.reader" + std::to_string(d.processes.size());
        p.triggers = {{range, s::Edge::Any}};
        d.processes.push_back(p);
    }
    const auto writer = static_cast<std::uint32_t>(d.processes.size());
    std::size_t edges = 0;
    for (std::uint32_t element = 0; element < 3; ++element)
        for (std::uint32_t lsb = 0; lsb < 4; ++lsb)
            for (std::uint32_t width = 1; lsb + width <= 4; ++width) {
                SCOPED_TRACE(testing::Message() << element << ' ' << lsb << ' ' << width);
                const s::SlotRange written{s::SlotId{0}, element, 1, lsb, width};
                auto design = d;
                design.constants = {{s::s2(32), {element}}, {s::s2(32), {lsb}}};
                p.name = "top.writer";
                p.triggers = {{{s::SlotId{1}}, s::Edge::Any}};
                p.writes = {written};
                p.numTemps = 1;
                p.blocks[0].instrs = {
                    {s::Op::Load,
                     s::u2(width),
                     s::TempId{0},
                     {s::Operand::slot(s::SlotId{1}, 0, width)},
                     loc},
                    {s::Op::StoreBits,
                     s::voidType(),
                     s::kNone,
                     {s::Operand::slot(s::SlotId{0}), s::Operand::constant(s::ConstId{0}),
                      s::Operand::constant(s::ConstId{1}), s::Operand::temp(s::TempId{0})},
                     loc},
                    {s::Op::Ret, s::voidType(), s::kNone, {}, loc}};
                design.processes.push_back(p);
                const auto verified = s::verifyDesign(std::move(design));
                for (const auto& error : verified.errors)
                    ADD_FAILURE() << error.where << ": " << error.message;
                if (!verified.verified) return;
                const auto table = a::analyzeIslands(*verified.verified, nullptr, std::nullopt);
                ASSERT_EQ(table.members.size(), ranges.size() + 1);
                for (std::size_t i = 0; i < ranges.size(); ++i) {
                    const bool shared = s::overlaps(d.slots[0], written, ranges[i]);
                    edges += shared ? 1 : 0;
                    EXPECT_EQ(table.members[i].dependencies, shared
                                                                 ? std::vector{s::ProcessId{writer}}
                                                                 : std::vector<s::ProcessId>{})
                        << "reader " << i;
                }
            }
    EXPECT_GT(edges, 0U);
}

// The design digest (CODEGEN_SPEC, P7 W3): SHA-256 in pieces, write1 with no
// limit, the key with or without the digest, and bind against a run's digest.
TEST(AnalysisTables, ShaInPiecesEqualsShaAtOnce) {
    std::string bytes;
    for (int i = 0; i < 1000; ++i)
        bytes += static_cast<char>((i * 37) & 0xff);
    for (std::size_t piece : {1U, 7U, 55U, 56U, 63U, 64U, 65U, 128U, 999U}) {
        a::Sha256 hash;
        for (std::size_t at = 0; at < bytes.size(); at += piece)
            hash.update(std::string_view(bytes).substr(at, piece));
        EXPECT_EQ(hash.finish(), a::contentDigest(bytes)) << piece;
    }
    a::Sha256 empty;
    EXPECT_EQ(empty.finish(), a::contentDigest(""));
}

TEST(AnalysisTables, Write1GivesPrint1BytesAndTheDesignDigest) {
    auto source = design();
    if (!source.verified) FAIL() << "fixture design failed verification";
    const auto& verified = *source.verified;
    const auto text = s::print1(verified);
    if (!text) FAIL() << "missing text";
    kirimasim::test::StreamedText written(*text);
    ASSERT_TRUE(s::write1(verified, written.sink()));
    EXPECT_TRUE(written.matches());
    EXPECT_EQ(a::designDigest(verified), a::contentDigest(*text));
    EXPECT_FALSE(s::write1(verified, {}));
}

TEST(AnalysisTables, Write1InManyPiecesGivesPrint1Bytes) {
    // A few MiB of text, so the writer hands it over in several pieces.
    s::Design d;
    d.sources = {"design.sv"};
    d.instances = {{"top", "top", s::kNone}};
    for (std::size_t i = 0; i < 5; ++i) {
        s::Slot slot;
        slot.name = std::string((std::size_t{3} << 19) + i, static_cast<char>('a' + i));
        slot.type = s::u2(8);
        slot.instance = s::InstanceId{0};
        d.slots.push_back(std::move(slot));
    }
    auto verified = s::verifyDesign(std::move(d));
    if (!verified.verified) FAIL() << "fixture design failed verification";
    const auto text = s::print1(*verified.verified);
    if (!text) FAIL() << "missing text";
    kirimasim::test::StreamedText pieces(*text);
    ASSERT_TRUE(s::write1(*verified.verified, pieces.sink()));
    EXPECT_GT(pieces.pieces(), 1U);
    EXPECT_TRUE(pieces.matches());
    EXPECT_EQ(a::designDigest(*verified.verified), a::contentDigest(*text));
}

TEST(AnalysisTables, DesignsPastTheFileLimitHaveADigestAndTables) {
    // Long names exceed the saved-SIR text limit (CLI.md 2.3) with few slots.
    // The digest has no such limit.
    s::Design d;
    d.sources = {"design.sv"};
    d.instances = {{"top", "top", s::kNone}};
    constexpr std::size_t length = std::size_t{8} << 20;
    constexpr std::size_t count = s::kMaxTextV1Bytes / length + 1;
    for (std::size_t i = 0; i < count; ++i) {
        s::Slot slot;
        slot.name = std::string(length, static_cast<char>('0' + i));
        slot.type = s::u2(8);
        slot.instance = s::InstanceId{0};
        d.slots.push_back(std::move(slot));
    }
    auto verified = s::verifyDesign(std::move(d));
    if (!verified.verified) FAIL() << "fixture design failed verification";
    EXPECT_FALSE(s::print1(*verified.verified));
    std::size_t bytes = 0;
    ASSERT_TRUE(
        s::write1(*verified.verified, {&bytes, [](void* frame, std::string_view piece) noexcept {
                                           *static_cast<std::size_t*>(frame) += piece.size();
                                       }}));
    EXPECT_GT(bytes, s::kMaxTextV1Bytes);
    const auto digest = a::designDigest(*verified.verified);
    if (!digest) FAIL() << "missing design digest";
    const auto table = a::analyzeIslands(*verified.verified);
    if (!table) FAIL() << "missing table";
    EXPECT_EQ(table->key.design, digest);
}

TEST(AnalysisTables, VmTablesCarryNoDigestAndKeepTheirMembers) {
    auto source = design();
    if (!source.verified) FAIL() << "fixture design failed verification";
    const auto& verified = *source.verified;
    const auto keyed = a::analyzeIslands(verified);
    if (!keyed) FAIL() << "missing keyed table";
    const auto vm = a::analyzeIslands(verified, nullptr, std::nullopt);
    EXPECT_FALSE(vm.key.design);
    EXPECT_FALSE(keyed->members.empty());
    ASSERT_EQ(vm.members.size(), keyed->members.size());
    for (std::size_t i = 0; i < vm.members.size(); ++i) {
        EXPECT_EQ(vm.members[i].process, keyed->members[i].process);
        EXPECT_EQ(vm.members[i].island, keyed->members[i].island);
        EXPECT_EQ(vm.members[i].level, keyed->members[i].level);
    }
    // A table without a digest never matches generated code; one with the
    // run's digest matches without the design being printed again.
    EXPECT_FALSE(a::matchesIslandAnalysis(verified, vm));
    const auto digest = a::designDigest(verified);
    if (!digest) FAIL() << "missing design digest";
    EXPECT_TRUE(a::matchesIslandAnalysis(verified, *keyed, &*digest));
    auto other = *digest;
    other.front() ^= 1;
    EXPECT_FALSE(a::matchesIslandAnalysis(verified, *keyed, &other));
    EXPECT_TRUE(a::BoundTables::bind(verified, keyed->key, *keyed, *digest));
    EXPECT_FALSE(a::BoundTables::bind(verified, keyed->key, *keyed, other));
}

}  // namespace
