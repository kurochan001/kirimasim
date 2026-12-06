// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The internal entries that a library's generated C entries call, with
// values in the forms DPI-C passes (LIB_EXPORT_SPEC.md 5), and the generator
// of those entries.

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/embed/entry_abi.h"
#include "kirimasim/embed/generate.h"
#include "kirimasim/front/front.h"
#include "kirimasim/sir/text_v1.h"
#include "svdpi.h"

namespace {
namespace e = kirimasim::embed;
namespace f = kirimasim::front;

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-embed-entry-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = path.string();
    }
    ~Source() {
        if (!directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }
};

struct Capture {
    std::FILE* file = std::tmpfile();
    ~Capture() {
        if (file) std::fclose(file);
    }
    [[nodiscard]] std::string text() const {
        EXPECT_EQ(std::fflush(file), 0);
        EXPECT_EQ(std::fseek(file, 0, SEEK_SET), 0);
        std::string result;
        std::array<char, 512> buffer{};
        while (const auto count = std::fread(buffer.data(), 1, buffer.size(), file))
            result.append(buffer.data(), count);
        EXPECT_EQ(std::fseek(file, 0, SEEK_END), 0);
        return result;
    }
};

std::string saved(std::string_view text) {
    Source source(text);
    EXPECT_FALSE(source.file.empty());
    const auto compiled = f::compile(std::vector<std::string>{source.file}, f::CompileOptions{});
    EXPECT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    if (!compiled.verified) return {};
    return kirimasim::sir::print1(*compiled.verified).value_or("");
}

constexpr std::string_view kThrough = R"(
module top(input logic a, input logic [32:0] b, input logic [64:0] c, input logic [128:0] d,
           input bit s, input bit [39:0] v,
           output logic ya, output logic [32:0] yb, output logic [64:0] yc,
           output logic [128:0] yd, output bit ys, output bit [39:0] yv);
  assign ya = a;
  assign yb = b;
  assign yc = c;
  assign yd = d;
  assign ys = s;
  assign yv = v;
endmodule
)";

constexpr std::uint8_t kOut = KIRIMA_EMBED_PORT_OUTPUT;
constexpr std::uint8_t kFour = KIRIMA_EMBED_PORT_FOUR_STATE;
constexpr std::uint8_t kScalar = KIRIMA_EMBED_PORT_SCALAR;

struct Through {
    bool twoState = false;
    Capture out;
    Capture err;
    std::string sir = saved(kThrough);
    std::array<const char*, 12> names{"top.a",  "top.b",  "top.c",  "top.d",  "top.s",  "top.v",
                                      "top.ya", "top.yb", "top.yc", "top.yd", "top.ys", "top.yv"};
    std::array<std::uint32_t, 12> widths{1, 33, 65, 129, 1, 40, 1, 33, 65, 129, 1, 40};
    std::array<std::uint8_t, 12> flags{
        kFour | kScalar,        kFour,        kFour,        kFour,        kScalar,        0,
        kOut | kFour | kScalar, kOut | kFour, kOut | kFour, kOut | kFour, kOut | kScalar, kOut};
    void* make() {
        return kirima_embed_create(reinterpret_cast<const unsigned char*>(sir.data()), sir.size(),
                                   nullptr, 0, nullptr, nullptr, names.size(), names.data(),
                                   widths.data(), flags.data(), "tb.u", 0,
                                   twoState ? KIRIMA_EMBED_TWO_STATE : 0, out.file, err.file);
    }
};

TEST(EmbedEntry, ValuesCrossInTheFormsOfDpi) {
    Through t;
    void* m = t.make();
    ASSERT_NE(m, nullptr) << t.err.text();
    // Four-state chunks with x and z in each chunk, the bits past the width
    // of the top chunk set to show that they are dropped.
    svLogic a = sv_z;
    const std::array<svLogicVecVal, 2> b{{{0x89ABCDEF, 0x0000FF00}, {0xFFFFFFFF, 0xFFFFFFFE}}};
    const std::array<svLogicVecVal, 3> c{{{1, 2}, {0x80000000, 0x80000000}, {3, 0}}};
    std::array<svLogicVecVal, 5> d{};
    for (std::size_t i = 0; i < d.size(); ++i)
        d[i] = {static_cast<std::uint32_t>(0x01020304 * (i + 1)),
                static_cast<std::uint32_t>(0x10000001 << i)};
    svBit s = 1;
    const std::array<svBitVecVal, 2> v{0xDEADBEEF, 0xFFFFFF5A};
    svLogic ya = 0;
    std::array<svLogicVecVal, 2> yb{};
    std::array<svLogicVecVal, 3> yc{};
    std::array<svLogicVecVal, 5> yd{};
    svBit ys = 0;
    std::array<svBitVecVal, 2> yv{};
    std::array<svBitVecVal, 1> now{};
    std::array<svBitVecVal, 1> after{};
    const std::array<const void*, 6> in{&a, b.data(), c.data(), d.data(), &s, v.data()};
    const std::array<void*, 6> out{&ya, yb.data(), yc.data(), yd.data(), &ys, yv.data()};
    ASSERT_EQ(kirima_embed_eval(m, 0, in.data(), out.data(), now.data(), after.data()), 0);
    EXPECT_EQ(now[0], 0b111111U);
    EXPECT_EQ(after[0], 0U);
    EXPECT_EQ(ya, sv_z);
    EXPECT_EQ(yb[0].aval, b[0].aval);
    EXPECT_EQ(yb[0].bval, b[0].bval);
    EXPECT_EQ(yb[1].aval, 1U);
    EXPECT_EQ(yb[1].bval, 0U);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_EQ(yc[i].aval, c[i].aval);
        EXPECT_EQ(yc[i].bval, c[i].bval);
    }
    EXPECT_EQ(yc[2].aval, 1U);
    EXPECT_EQ(yc[2].bval, 0U);
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_EQ(yd[i].aval, d[i].aval);
        EXPECT_EQ(yd[i].bval, d[i].bval);
    }
    EXPECT_EQ(yd[4].aval, d[4].aval & 1U);
    EXPECT_EQ(yd[4].bval, d[4].bval & 1U);
    EXPECT_EQ(ys, 1);
    EXPECT_EQ(yv[0], v[0]);
    EXPECT_EQ(yv[1], 0x5AU);
    // The same values again: nothing goes out; an x on a: only ya.
    ASSERT_EQ(kirima_embed_eval(m, 1, in.data(), out.data(), now.data(), after.data()), 0);
    EXPECT_EQ(now[0] | after[0], 0U);
    a = sv_x;
    ASSERT_EQ(kirima_embed_eval(m, 2, in.data(), out.data(), now.data(), after.data()), 0);
    EXPECT_EQ(now[0], 1U);
    EXPECT_EQ(ya, sv_x);
    kirima_embed_finish(m);
    EXPECT_EQ(kirima_embed_eval(m, 3, in.data(), out.data(), now.data(), after.data()), 4);
    kirima_embed_destroy(m);
    EXPECT_EQ(t.err.text(), "");
}

TEST(EmbedEntry, ATwoStateLibraryPassesEveryPortAsBits) {
    // --state=2: the model is the explicit approximation, and every port
    // crosses as svBit or svBitVecVal (UNSPECIFIED_BEHAVIOR.md M12).
    Through t;
    t.twoState = true;
    for (auto& f : t.flags)
        f = static_cast<std::uint8_t>(f & ~kFour);
    void* m = t.make();
    ASSERT_NE(m, nullptr) << t.err.text();
    svBit a = 1;
    const std::array<svBitVecVal, 2> b{0x89ABCDEF, 0xFFFFFFFF};
    const std::array<svBitVecVal, 3> c{1, 0x80000000, 3};
    const std::array<svBitVecVal, 5> d{5, 6, 7, 8, 0xFFFFFFFF};
    svBit s = 1;
    const std::array<svBitVecVal, 2> v{0xDEADBEEF, 0x5A};
    svBit ya = 0;
    std::array<svBitVecVal, 2> yb{};
    std::array<svBitVecVal, 3> yc{};
    std::array<svBitVecVal, 5> yd{};
    svBit ys = 0;
    std::array<svBitVecVal, 2> yv{};
    std::array<svBitVecVal, 1> now{};
    std::array<svBitVecVal, 1> after{};
    const std::array<const void*, 6> in{&a, b.data(), c.data(), d.data(), &s, v.data()};
    const std::array<void*, 6> out{&ya, yb.data(), yc.data(), yd.data(), &ys, yv.data()};
    ASSERT_EQ(kirima_embed_eval(m, 0, in.data(), out.data(), now.data(), after.data()), 0);
    EXPECT_EQ(now[0], 0b111111U);
    EXPECT_EQ(ya, 1);
    EXPECT_EQ(yb[0], b[0]);
    EXPECT_EQ(yb[1], 1U);
    EXPECT_EQ(yc[0], c[0]);
    EXPECT_EQ(yc[1], c[1]);
    EXPECT_EQ(yc[2], 1U);
    for (std::size_t i = 0; i < 4; ++i)
        EXPECT_EQ(yd[i], d[i]);
    EXPECT_EQ(yd[4], 1U);
    EXPECT_EQ(ys, 1);
    EXPECT_EQ(yv[0], v[0]);
    EXPECT_EQ(yv[1], v[1]);
    kirima_embed_destroy(m);
    // A four-state DPI form does not fit a two-state model.
    Through u;
    u.twoState = true;
    EXPECT_EQ(u.make(), nullptr);
    EXPECT_NE(u.err.text().find("port 0"), std::string::npos);
}

TEST(EmbedEntry, AnEntryOfAnotherShapeThanThePortIsRefused) {
    Through t;
    t.widths[1] = 32;  // top.b has 33 bits
    EXPECT_EQ(t.make(), nullptr);
    EXPECT_NE(t.err.text().find("port 1"), std::string::npos);
    Through u;
    u.flags[0] = kScalar;  // top.a is four-state
    EXPECT_EQ(u.make(), nullptr);
    EXPECT_NE(u.err.text().find("port 0"), std::string::npos);
    Through w;
    w.names[2] = "top.missing";
    EXPECT_EQ(w.make(), nullptr);
    EXPECT_NE(w.err.text().find("top.missing"), std::string::npos);
}

TEST(EmbedEntry, TheGeneratedEntriesCollectTheirArgumentsInOrder) {
    const std::vector<e::PortShape> ports{
        {"q", "top.q", 4, true, true, false},
        {"clk", "top.clk", 1, false, true, true},
        {"d", "top.d", 4, false, true, false},
        {"y", "top.y", 1, true, false, true},
        {"\\odd+name ", "top.\\odd+name ", 70, false, false, false}};
    EXPECT_TRUE(e::validLibraryName("reg_file2"));
    EXPECT_FALSE(e::validLibraryName("2reg"));
    EXPECT_FALSE(e::validLibraryName("reg-file"));
    EXPECT_FALSE(e::validLibraryName(""));
    const auto header = e::entryHeader("regs", ports);
    EXPECT_NE(header.find("int km_regs_eval(\n    void* m,\n    long long t,\n"
                          "    svLogic i0_clk,\n    const svLogicVecVal* i1_d,\n"
                          "    const svBitVecVal* i2__odd_name_,\n    svLogicVecVal* o3_q,\n"
                          "    svBit* o4_y,\n    svBitVecVal* now,\n    svBitVecVal* after_nba);"),
              std::string::npos)
        << header;
    for (const auto* entry : {"int km_regs_abi(void);", "void* km_regs_create(const char* scope);",
                              "void km_regs_finish(void* m);", "void km_regs_destroy(void* m);"})
        EXPECT_NE(header.find(entry), std::string::npos) << entry;
    // The states are the same in every library's header, so that a host
    // can include the headers of several libraries.
    EXPECT_NE(header.find("#ifndef KM_STATES\n#define KM_STATES\nenum {\n    KM_RUNNING = 0,"),
              std::string::npos)
        << header;
    const auto source = e::entrySource("regs", ports, "AB", 7, false);
    EXPECT_NE(source.find(e::entryAbiText()), std::string::npos);
    EXPECT_NE(source.find("static const unsigned char kirima_sir[] = {\n    65, 66,\n    0};"),
              std::string::npos)
        << source;
    EXPECT_NE(source.find("\"top.clk\",\n    \"top.d\",\n    \"top.\\134odd+name \",\n"
                          "    \"top.q\",\n    \"top.y\",\n"),
              std::string::npos)
        << source;
    EXPECT_NE(source.find("kirima_widths[] = {1, 4, 70, 4, 1, 0};"), std::string::npos);
    EXPECT_NE(source.find("kirima_flags[] = {6, 2, 0, 3, 5, 0};"), std::string::npos);
    EXPECT_NE(source.find("const void* in[3] = {&i0_clk, i1_d, i2__odd_name_, };"),
              std::string::npos)
        << source;
    EXPECT_NE(source.find("void* out[2] = {o3_q, o4_y, };"), std::string::npos);
    EXPECT_NE(source.find("UINT64_C(7), 0,\n        stdout, stderr);"), std::string::npos);
    const std::vector<e::PortShape> none;
    const auto empty = e::entrySource("none", none, "", 0, true);
    EXPECT_NE(empty.find("const void* in[1] = {0};"), std::string::npos);
    EXPECT_NE(empty.find("void* out[1] = {0};"), std::string::npos);
    EXPECT_NE(empty.find("UINT64_C(0), 1,\n"), std::string::npos);
}

}  // namespace
