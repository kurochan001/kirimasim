// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/analysis/values.h"
#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/strength.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"
#include "verified_run.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;
namespace f = kirimasim::front;
struct Capture {
    std::FILE* file = std::tmpfile();
    ~Capture() {
        if (file) std::fclose(file);
    }
    std::string text() {
        std::fflush(file);
        EXPECT_EQ(std::fseek(file, 0, SEEK_SET), 0);
        std::string out;
        std::array<char, 1024> b{};
        while (const auto n = std::fread(b.data(), 1, b.size(), file))
            out.append(b.data(), n);
        return out;
    }
};
struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto path = (std::filesystem::temp_directory_path() / "kirimasim-vpi-unit-XXXXXX").string();
        if (!mkdtemp(path.data())) return;
        directory = path;
        file = (directory / "top.sv").string();
        std::ofstream(file) << text;
    }
    ~Source() {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }
};
struct Calls {
    unsigned compile = 0, run = 0, size = 0;
    bool write = false;
    int writeError = 0;
    std::vector<unsigned> widths;
};
PLI_INT32 compileCall(PLI_BYTE8* data) {
    auto& calls = *reinterpret_cast<Calls*>(data);
    ++calls.compile;
    const auto site = vpi_handle(vpiSysTfCall, nullptr);
    const auto iterator = vpi_iterate(vpiArgument, site);
    if (iterator) {
        const auto arg = vpi_scan(iterator);
        calls.widths.push_back(static_cast<unsigned>(vpi_get(vpiSize, arg)));
        vpi_free_object(iterator);
    }
    return 0;
}
PLI_INT32 sized(PLI_BYTE8* data) {
    ++reinterpret_cast<Calls*>(data)->size;
    return 129;
}
PLI_INT32 call(PLI_BYTE8* data) {
    auto& calls = *reinterpret_cast<Calls*>(data);
    ++calls.run;
    const auto site = vpi_handle(vpiSysTfCall, nullptr);
    s_vpi_value value{};
    value.format = vpiIntVal;
    value.value.integer = 7;
    if (calls.write) {
        const auto iterator = vpi_iterate(vpiArgument, site);
        const auto arg = vpi_scan(iterator);
        vpi_put_value(arg, &value, nullptr, vpiNoDelay);
        calls.writeError = vpi_chk_error(nullptr);
        vpi_free_object(iterator);
    } else
        vpi_put_value(site, &value, nullptr, vpiNoDelay);
    return 0;
}
std::vector<f::ForeignRoutine> registration(k::Context& context, Calls& calls,
                                            int kind = vpiIntFunc) {
    k::Vpi::Entry enter(context);
    char name[] = "$test_vpi";
    s_vpi_systf_data data{};
    data.type = vpiSysFunc;
    data.sysfunctype = kind;
    data.tfname = name;
    data.calltf = &call;
    data.compiletf = &compileCall;
    data.sizetf = &sized;
    data.user_data = reinterpret_cast<char*>(&calls);
    EXPECT_NE(vpi_register_systf(&data), nullptr);
    std::vector<f::ForeignRoutine> out;
    for (const auto& routine : context.vpi().routines())
        out.push_back({routine.name, routine.result.real          ? s::Type{s::TypeKind::Real, 0}
                                     : routine.result.signedValue ? s::s4(routine.result.width)
                                                                  : s::u4(routine.result.width)});
    return out;
}
f::CompileResult compile(Source& source, std::span<const f::ForeignRoutine> declarations) {
    return f::compile(std::vector<std::string>{source.file},
                      {.foreignRoutines = declarations, .foreignEnabled = true});
}

TEST(VpiFront, UnresolvedTaskNotificationPreservesRegisteredUserData) {
    Capture out;
    k::Context context({out.file, out.file});
    context.vpi().configure({"unit"}, "unit", -9, true);
    k::Vpi::Entry enter(context);
    char marker[] = "registration";
    s_cb_data cb{};
    cb.reason = cbUnresolvedSystf;
    cb.user_data = marker;
    cb.cb_rtn = [](p_cb_data data) -> PLI_INT32 {
        vpi_printf("%s\n", data->user_data);
        return 0;
    };
    auto handle = vpi_register_cb(&cb);
    ASSERT_NE(handle, nullptr);
    Source source(
        "module top; initial begin $missing_a; $missing_b(8); $missing_a; end endmodule\n");
    const auto compiled = f::compile(
        std::vector<std::string>{source.file},
        {.foreignEnabled = true, .unresolvedTasks = context.vpi().observesUnresolvedTasks()});
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(out.text(), "missing_a\nmissing_b\nmissing_a\n");
    s_cb_data copy{};
    vpi_get_cb_info(handle, &copy);
    EXPECT_EQ(copy.user_data, marker);
}

// VPI_SPEC.md, "The object model": a design that only DPI-C reflects has no
// rows, as nothing can ask for them.
TEST(VpiFront, ObjectModelNeedsALibraryThatCanAsk) {
    Source source(R"(
module top;
    export "DPI-C" function given;
    function int given(); return 1; endfunction
    initial $display("%0d", given());
endmodule
)");
    const std::vector<std::string> files{source.file};
    const auto alone = f::compile(files, {});
    ASSERT_TRUE(alone.success) << alone.diagnostics << alone.verifyErrors;
    EXPECT_TRUE(alone.design().foreignReflection);
    EXPECT_TRUE(alone.design().objectModel.empty());
    const auto dpi = f::compile(files, {.dpiLibrary = true});
    ASSERT_TRUE(dpi.success) << dpi.diagnostics << dpi.verifyErrors;
    EXPECT_FALSE(dpi.design().objectModel.empty());
    const auto vpi = f::compile(files, {.foreignEnabled = true});
    ASSERT_TRUE(vpi.success) << vpi.diagnostics << vpi.verifyErrors;
    EXPECT_EQ(vpi.design().objectModel.size(), dpi.design().objectModel.size());
}

TEST(VpiFront, DeclarationMetadataSurvivesInterchange) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source(R"(
module top(input logic enable);
    (* weight = 23 *) logic [0:1][4:2] data;
    for (genvar i=1; i<6; i+=4) begin : lane
        logic flag;
    end
    initial $test_vpi();
endmodule
)");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "VPI metadata failed verification";
    const auto printed = s::print1(*checked.verified);
    if (!printed) FAIL() << "cannot print VPI metadata";
    auto parsed = s::parse1(*printed);
    if (!parsed.verified) FAIL() << "cannot reload VPI metadata";
    const auto result =
        kirimasim::test::runVerified(parsed.verified->design(), context, {.vpiCompileOnly = true});
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    k::Vpi::Entry enter(context);
    auto top = vpi_handle_by_name(const_cast<char*>("top"), nullptr);
    ASSERT_NE(top, nullptr);
    auto ports = vpi_iterate(vpiPort, top);
    ASSERT_NE(ports, nullptr);
    auto port = vpi_scan(ports);
    ASSERT_NE(port, nullptr);
    EXPECT_EQ(vpi_get(vpiPortIndex, port), 0);
    EXPECT_EQ(vpi_get(vpiDirection, port), vpiInput);
    EXPECT_EQ(vpi_scan(ports), nullptr);
    auto lane = vpi_handle_by_name(const_cast<char*>("lane"), top);
    ASSERT_NE(lane, nullptr);
    EXPECT_EQ(vpi_get(vpiType, lane), vpiGenScopeArray);
    EXPECT_EQ(vpi_handle_by_index(lane, 2), nullptr);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
    auto last = vpi_handle_by_index(lane, 5);
    ASSERT_NE(last, nullptr);
    EXPECT_STREQ(vpi_get_str(vpiFullName, last), "top.lane[5]");
    auto data = vpi_handle_by_name(const_cast<char*>("data"), top);
    ASSERT_NE(data, nullptr);
    auto attributes = vpi_iterate(vpiAttribute, data);
    ASSERT_NE(attributes, nullptr);
    auto weight = vpi_scan(attributes);
    ASSERT_NE(weight, nullptr);
    EXPECT_STREQ(vpi_get_str(vpiName, weight), "weight");
    s_vpi_value v{};
    v.format = vpiIntVal;
    vpi_get_value(weight, &v);
    EXPECT_EQ(v.value.integer, 23);
    auto bits = vpi_iterate(vpiBit, data);
    ASSERT_NE(bits, nullptr);
    for (const int i : {0, 1}) {
        for (const int j : {4, 3, 2}) {
            const auto bit = vpi_scan(bits);
            ASSERT_NE(bit, nullptr);
            const auto name = "top.data[" + std::to_string(i) + "][" + std::to_string(j) + "]";
            EXPECT_STREQ(vpi_get_str(vpiFullName, bit), name.c_str());
            EXPECT_EQ(vpi_compare_objects(vpi_handle(vpiParent, bit), data), 1);
        }
    }
    EXPECT_EQ(vpi_scan(bits), nullptr);
}

// A design that an earlier version saved has the attributes of an object with
// its declaration, and none in the object model.
TEST(VpiFront, AttributesOfADesignSavedBefore) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source(R"(
module top;
    (* weight = 23 *) logic [3:0] data;
    initial $test_vpi();
endmodule
)");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto saved = compiled.design();
    for (auto& object : saved.foreignObjects)
        EXPECT_TRUE(object.attributes.empty());
    for (auto& row : saved.objectModel) {
        if (row.type == vpiAttribute)
            for (auto& object : saved.foreignObjects)
                if (object.name == "top.data") object.attributes.push_back({"weight", row.value});
        std::erase_if(row.links, [](const auto& link) { return link.relation == vpiAttribute; });
    }
    auto checked = s::verifyDesign(saved);
    if (!checked.verified) FAIL() << "the design failed verification";
    const auto result =
        kirimasim::test::runVerified(checked.verified->design(), context, {.vpiCompileOnly = true});
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    k::Vpi::Entry enter(context);
    auto data = vpi_handle_by_name(const_cast<char*>("top.data"), nullptr);
    auto attributes = vpi_iterate(vpiAttribute, data);
    ASSERT_NE(attributes, nullptr);
    auto weight = vpi_scan(attributes);
    ASSERT_NE(weight, nullptr);
    EXPECT_STREQ(vpi_get_str(vpiName, weight), "weight");
    s_vpi_value v{};
    v.format = vpiIntVal;
    vpi_get_value(weight, &v);
    EXPECT_EQ(v.value.integer, 23);
    EXPECT_EQ(vpi_compare_objects(vpi_handle(vpiParent, weight), data), 1);
    EXPECT_EQ(vpi_scan(attributes), nullptr);
}

// IEEE 1800-2023 29.6 and 38.34: the transition reads the edited state,
// the driver still uses its ordinary delay, and a rejected edit is inert.
struct UdpEdit {
    std::string name;
    bool pending = false;
    unsigned calls = 0;
};
PLI_INT32 editUdp(PLI_BYTE8* user) {
    auto& edit = *reinterpret_cast<UdpEdit*>(user);
    ++edit.calls;
    auto target = vpi_handle_by_name(edit.name.data(), nullptr);
    char sibling[] = "top.sibling";
    auto other = vpi_handle_by_name(sibling, nullptr);
    if (!target || !other) {
        ADD_FAILURE() << "missing primitive " << edit.name;
        return 0;
    }
    EXPECT_EQ(vpi_get(vpiType, target), vpiUdp);
    EXPECT_STREQ(vpi_get_str(vpiType, target), "vpiUdp");
    EXPECT_STREQ(vpi_get_str(vpiFullName, target), edit.name.c_str());
    EXPECT_EQ(vpi_compare_objects(target, other), 0);
    EXPECT_EQ(vpi_compare_objects(target, vpi_handle_by_name(edit.name.data(), nullptr)), 1);
    s_vpi_value value{};
    value.format = vpiScalarVal;
    const int next = edit.pending ? vpi0 : vpi1;
    value.value.scalar = next;
    vpi_put_value(target, &value, nullptr, vpiNoDelay);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
    vpi_get_value(target, &value);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
    EXPECT_EQ(value.value.scalar, next);
    if (edit.pending) {
        s_vpi_time delay{};
        delay.type = vpiSimTime;
        delay.low = 1;
        for (int mode : {vpiInertialDelay, vpiTransportDelay, vpiPureTransportDelay}) {
            value.value.scalar = vpi0;
            EXPECT_EQ(vpi_put_value(other, &value, &delay, mode), nullptr);
            s_vpi_error_info error{};
            EXPECT_EQ(vpi_chk_error(&error), vpiError);
            if (error.message) {
                EXPECT_NE(std::string_view(error.message).find("vpiNoDelay"),
                          std::string_view::npos);
            }
            vpi_get_value(other, &value);
            EXPECT_EQ(value.value.scalar, vpi1);
        }
    }
    return 0;
}

TEST(VpiFront, SequentialUdpWritesReachOnlyTheirDriverAndPreserveInputHistory) {
    for (const std::string place :
         {"top", "generate", "child", "bit", "resolved", "signed", "array", "array_bit", "bank"}) {
        for (bool delayed : {false, true}) {
            for (bool pending : {false, true}) {
                if (pending && !delayed) continue;
                SCOPED_TRACE(place + (delayed ? " delayed" : " direct") +
                             (pending ? " pending" : ""));
                const std::string delay = delayed ? "#4 " : "";
                std::string text = R"(
primitive flip(q, step);
    output q; reg q; input step;
    initial q = 0;
    table
        0 : ? : -;
        1 : 0 : 1;
        1 : 1 : 0;
    endtable
endprimitive
)";
                const std::string gate = "flip " + delay + "sample(q, step);";
                if (place == "child")
                    text += "module child(input step, output q); " + gate + " endmodule\n";
                text += "module top; bit step; wire q, ref_q;\n";
                text += "flip " + delay + "sibling(ref_q, step);\n";
                UdpEdit edit{"top.sample", pending};
                if (place == "generate") {
                    edit.name = "top.g[2].sample";
                    text += "for (genvar j=2;j<3;++j) begin : g " + gate + " end\n";
                } else if (place == "child") {
                    edit.name = "top.u.sample";
                    text += "child u(step, q);\n";
                } else if (place == "signed") {
                    text += "wire signed net_s; assign q = net_s; flip " + delay +
                            "sample(net_s,step);\n";
                } else if (place == "array" || place == "array_bit") {
                    const std::string packed = place == "array_bit" ? "[4:3]" : "";
                    const std::string target = place == "array_bit" ? "a[3][4]" : "a[3]";
                    text += "wire " + packed + " a[5:2]; assign q = ";
                    text += target;
                    text += "; flip ";
                    text += delay;
                    text += "sample(" + target + ",step);\n";
                } else if (place == "bank") {
                    edit.name = "top.sample[3]";
                    text += "wire [3:2] pair; assign q = pair[3]; flip " + delay +
                            "sample[3:2](pair,step);\n";
                } else if (place == "bit") {
                    text += "wire [2:1] bus; assign q = bus[2]; flip " + delay +
                            "sample(bus[2],step);\n";
                } else {
                    text += gate + "\n";
                    if (place == "resolved") text += "assign q = 1'b0;\n";
                }
                text += "initial begin #10; ";
                if (pending)
                    text += "step = 1; #1 $edit_udp; ";
                else
                    text += "$edit_udp; #1 $display(\"%b%b\",q,ref_q); step = 1; ";
                text += "#1 $display(\"%b%b\",q,ref_q); #5 $display(\"%b%b\",q,ref_q); "
                        "end endmodule\n";
                Capture out, err;
                k::Context context({out.file, err.file});
                k::Vpi::Entry enter(context);
                char name[] = "$edit_udp";
                s_vpi_systf_data task{};
                task.type = vpiSysTask;
                task.tfname = name;
                task.calltf = &editUdp;
                task.user_data = reinterpret_cast<PLI_BYTE8*>(&edit);
                ASSERT_NE(vpi_register_systf(&task), nullptr);
                Source source(text);
                const std::vector<f::ForeignRoutine> routines{{name, s::voidType()}};
                auto compiled = compile(source, routines);
                ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
                auto checked = s::verifyDesign(compiled.design());
                if (!checked.verified) FAIL() << "UDP metadata failed verification";
                auto printed = s::print1(*checked.verified);
                if (!printed) FAIL() << "cannot save UDP";
                EXPECT_EQ(printed->find("udp=none"), std::string::npos);
                auto parsed = s::parse1(*printed);
                if (!parsed.verified) FAIL() << "cannot load UDP";
                const auto result =
                    kirimasim::test::runVerified(parsed.verified->design(), context);
                ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
                EXPECT_EQ(edit.calls, 1U);
                const std::string edited = place == "resolved" ? "x0\n" : "10\n";
                const auto want =
                    pending ? "00\n01\n" : edited + (delayed ? edited : "01\n") + "01\n";
                EXPECT_EQ(out.text(), want);
                if (pending)
                    EXPECT_NE(err.text().find("vpiNoDelay"), std::string::npos);
                else
                    EXPECT_EQ(err.text(), "");
            }
        }
    }
}

TEST(VpiFront, SequentialUdpLinksCannotGrantAccessToAnotherInstance) {
    Source source(R"(
primitive keep(q, data);
    output q; reg q; input data;
    table
        0 : ? : -;
        1 : ? : 1;
    endtable
endprimitive
primitive copy_bit(q, data);
    output q; input data;
    table
        0 : 0;
        1 : 1;
    endtable
endprimitive
module top;
    wire a, b, c, d;
    keep one(a, 1'b1);
    keep two(b, 1'b1);
    keep (c, 1'b1);
    copy_bit comb(d, 1'b1);
endmodule
)");
    auto compiled = compile(source, {});
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& objects = compiled.design().foreignObjects;
    ASSERT_EQ(std::ranges::count_if(objects, [](const auto& o) { return o.udp.has_value(); }), 2);
    const auto one =
        std::ranges::find(objects, std::string_view("top.one"), &s::ForeignObject::name);
    const auto two =
        std::ranges::find(objects, std::string_view("top.two"), &s::ForeignObject::name);
    ASSERT_NE(one, objects.end());
    ASSERT_NE(two, objects.end());
    const auto& second = *two;
    if (!second.udp) FAIL() << "missing sequential UDP";
    const auto sibling = *second.udp;
    for (unsigned fault = 0; fault < 7; ++fault) {
        auto bad = compiled.design();
        auto& row = bad.foreignObjects[static_cast<std::size_t>(one - objects.begin())];
        if (!row.udp) FAIL() << "missing UDP metadata in copy";
        auto& udp = *row.udp;
        switch (fault) {
            case 0: udp.state = sibling.state; break;
            case 1: udp.driver = sibling.driver; break;
            case 2: udp.process = sibling.process; break;
            case 3: udp = sibling; break;
            case 4: udp.driver.lsb = 1; break;
            case 5: udp.process = s::kNone; break;
            default: row.slot = udp.state; break;
        }
        EXPECT_FALSE(s::verify(bad).empty()) << fault;
    }
}

// 6.6.8, 37.24: an interconnect net has no storage; its row says where its
// bits are.
TEST(VpiFront, PlacesOfInterconnectNetsAreVerified) {
    Source source(R"(
module leaf(input wire [3:0] p);
endmodule
module top;
    wire [3:0] w;
    logic [3:0] v;
    interconnect [3:0] vector;
    interconnect whole;
    interconnect pair [0:1];
    assign w = 4'd5;
    initial v = 4'd6;
    leaf a(vector), b(whole), c(pair[0]), d(pair[1]);
endmodule
)");
    auto compiled = compile(source, {});
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& objects = compiled.design().foreignObjects;
    const auto position = [&](std::string_view name) {
        return static_cast<std::size_t>(std::ranges::find(objects, name, &s::ForeignObject::name) -
                                        objects.begin());
    };
    const auto vector = position("top.vector"), whole = position("top.whole"),
               pair = position("top.pair"), net = position("top.w"), variable = position("top.v");
    for (const auto at : {vector, whole, pair, net, variable})
        ASSERT_LT(at, objects.size());
    ASSERT_EQ(objects[vector].places.size(), 1U);
    ASSERT_EQ(objects[whole].places.size(), 1U);
    ASSERT_EQ(objects[pair].places.size(), 2U);
    EXPECT_EQ(objects[vector].variable, s::ForeignVariableKind::InterconnectVector);
    EXPECT_EQ(objects[whole].variable, s::ForeignVariableKind::Interconnect);
    EXPECT_EQ(objects[vector].slot, s::kNone);
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    for (unsigned fault = 0; fault < 17; ++fault) {
        auto bad = compiled.design();
        auto& rows = bad.foreignObjects;
        auto& first = rows[vector].places.front();
        switch (fault) {
            case 0: std::swap(rows[pair].places[0], rows[pair].places[1]); break;
            case 1: rows[pair].places[1].element = 2; break;
            case 2: rows[pair].places[1] = rows[pair].places[0]; break;
            case 3: first.lsb = 1; break;
            case 4: first.bits.width = 0; break;
            case 5: first.bits.width = 5; break;
            case 6: first.bits.slot = rows[variable].slot; break;
            case 7:
                first.bits.slot = s::SlotId{static_cast<std::uint32_t>(bad.slots.size())};
                break;
            case 8: first.bits.firstElem = 1; break;
            case 9: first.bits.numElems = 0; break;
            case 10: rows[vector].packedRanges.clear(); break;
            case 11: rows[pair].packedRanges = {{3, 0}}; break;
            case 12: rows[pair].dims = {{0, INT64_MAX}}; break;
            case 13: rows[whole].netWritable = true; break;
            case 14: rows[net].places = rows[whole].places; break;
            case 15: rows[whole].places.front().bits.lsb = 1; break;
            default: rows[whole].slot = rows[net].slot; break;
        }
        EXPECT_FALSE(s::verify(bad).empty()) << fault;
    }
}

// A net that connects terminals alone has no declaration with a type
// (23.3.3.7.2), but VPI reads it through its places.
TEST(VpiFront, BitsOfInterconnectNetsAreSeenFromOutside) {
    Source source(R"(
module top;
    interconnect n;
    buf (n, 1'b1);
    not (o, n);
endmodule
)");
    auto compiled = compile(source, {});
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& objects = compiled.design().foreignObjects;
    const auto net = std::ranges::find(objects, std::string_view("top.n"), &s::ForeignObject::name);
    ASSERT_NE(net, objects.end());
    ASSERT_EQ(net->places.size(), 1U);
    const auto slot = net->places.front().bits.slot;
    EXPECT_EQ(std::ranges::find(objects, slot, &s::ForeignObject::slot), objects.end());
    const auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "the design is refused";
    const auto facts = kirimasim::analysis::analyzeValues(*checked.verified, false);
    const auto fact = std::ranges::find_if(facts, [&](const auto& at) {
        return at.site.kind == kirimasim::analysis::SiteKind::Slot && at.site.row == slot.index();
    });
    ASSERT_NE(fact, facts.end());
    EXPECT_TRUE(
        std::ranges::contains(fact->preserve, kirimasim::analysis::PreserveReason::Foreign));
}

TEST(VpiFront, EveryReferenceOfTheObjectModelIsVerified) {
    Source source(R"(
module top;
    logic a, b;
    wire [1:0] w;
    assign w = {a, b};
    initial begin : outer
        a = b & 1'b1;
        $inspect(a);
        $inspect(b);
        force a = b;
    end
endmodule
)");
    const std::vector<f::ForeignRoutine> routines{{"$inspect", s::voidType()}};
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& rows = compiled.design().objectModel;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    const auto position = [&](auto&& wanted) {
        return static_cast<std::size_t>(std::ranges::find_if(rows, wanted) - rows.begin());
    };
    const auto scoped = position([](const auto& row) { return row.scope != UINT32_MAX; });
    const auto linked = position([](const auto& row) { return !row.links.empty(); });
    const auto copied = position([](const auto& row) {
        return std::ranges::any_of(row.links, [](const auto& link) { return link.copies != 0; });
    });
    const auto constant = position([](const auto& row) { return row.value != s::kNone; });
    const auto call = position([](const auto& row) { return row.site == 1; });
    const auto forced = position([](const auto& row) { return !row.overrides.empty(); });
    for (const auto found : {scoped, linked, copied, constant, call, forced})
        ASSERT_LT(found, rows.size());
    const auto count = static_cast<std::uint32_t>(rows.size());
    for (unsigned fault = 0; fault < 14; ++fault) {
        auto bad = compiled.design();
        auto& model = bad.objectModel;
        switch (fault) {
            case 0: model[scoped].scope = count; break;
            case 1: model[scoped].reads = count; break;
            case 2: model[model[scoped].scope].scope = static_cast<std::uint32_t>(scoped); break;
            case 3: model[scoped].reads = static_cast<std::uint32_t>(scoped); break;
            case 4: model[linked].links.front().rows.push_back(count); break;
            case 5: model[linked].links.front().rows.clear(); break;
            case 6: model[linked].links.front().relation = -1; break;
            case 7:
                for (auto& link : model[copied].links)
                    if (link.copies != 0) link.rows.push_back(0);
                break;
            case 8:
                model[constant].value =
                    s::ConstId{static_cast<std::uint32_t>(bad.constants.size())};
                break;
            case 9: model[call].site = 0; break;
            case 10: model[linked].type = 0; break;
            case 11:
                model[forced].overrides.front() =
                    s::ProcessId{static_cast<std::uint32_t>(bad.processes.size())};
                break;
            case 12: {
                const auto other = std::ranges::find_if(bad.processes, [](const auto& process) {
                    return process.kind != s::ProcessKind::Override;
                });
                ASSERT_NE(other, bad.processes.end());
                model[forced].overrides.front() =
                    s::ProcessId{static_cast<std::uint32_t>(other - bad.processes.begin())};
                break;
            }
            default: bad.foreignReflection = false; break;
        }
        EXPECT_FALSE(s::verify(bad).empty()) << fault;
    }
}

// 39.4, 39.5: the rows of the assertions name their sites and what their
// predicates test, and an immediate assertion says what its condition was.
TEST(VpiFront, AssertionsNameTheirSitesAndPredicates) {
    Source source(R"(
module top;
    logic clk, a, b;
    property p(x); x |=> b; endproperty
    whole: assert property (@(posedge clk) disable iff (a) p(a));
    always @(posedge clk) begin
        now: assert (a);
        later: assert #0 (b);
        last: cover final (a);
    end
endmodule
)");
    const std::vector<f::ForeignRoutine> routines{{"$inspect", s::voidType()}};
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& design = compiled.design();
    ASSERT_TRUE(s::verify(design).empty());
    std::map<std::string, std::size_t> named;
    std::set<std::uint32_t> sites;
    for (std::size_t i = 0; i < design.objectModel.size(); ++i) {
        const auto& row = design.objectModel[i];
        if (row.asserts.empty()) continue;
        ASSERT_EQ(row.asserts.size(), 1U);
        named.emplace(row.name.empty() ? "instance" : row.name, i);
        sites.insert(row.asserts.front().site);
    }
    ASSERT_EQ(named.size(), 5U);
    EXPECT_EQ(sites.size(), 4U);
    const auto& whole = design.objectModel[named.at("whole")];
    EXPECT_EQ(whole.asserts, design.objectModel[named.at("instance")].asserts);
    ASSERT_GE(whole.asserts.front().predicates.size(), 2U);
    for (const auto label : {"now", "later", "last"})
        EXPECT_TRUE(design.objectModel[named.at(label)].asserts.front().predicates.empty());
    EXPECT_NE(
        s::toText(design).find(" asserts " + std::to_string(whole.asserts.front().site) + "("),
        std::string::npos);

    std::vector<std::string> kinds;
    const auto results = [](s::Design& d) {
        std::vector<s::Instr*> found;
        for (auto& process : d.processes)
            for (auto& block : process.blocks)
                for (auto& instr : block.instrs)
                    if (instr.op == s::Op::Syscall && instr.operands[0].text == "$assert.result")
                        found.push_back(&instr);
        return found;
    };
    auto copy = design;
    for (const auto* result : results(copy))
        kinds.push_back(result->operands[2].text);
    EXPECT_EQ(kinds, (std::vector<std::string>{"simple", "#0", "final"}));
    for (unsigned fault = 0; fault < 6; ++fault) {
        auto bad = design;
        auto& result = *results(bad).front();
        auto& asserts = bad.objectModel[named.at("whole")].asserts.front();
        switch (fault) {
            case 0: asserts.site = static_cast<std::uint32_t>(bad.assertionSites.size()); break;
            case 1:
                asserts.predicates.front() = static_cast<std::uint32_t>(bad.objectModel.size());
                break;
            case 2: result.operands[2].text = "observed"; break;
            case 3: result.operands[1] = result.operands[3]; break;
            case 4: result.operands[3] = result.operands[1]; break;
            default: result.operands.pop_back(); break;
        }
        EXPECT_FALSE(s::verify(bad).empty()) << fault;
    }
    // Without a library nothing is said.
    const auto alone = f::compile(std::vector<std::string>{source.file}, {});
    ASSERT_TRUE(alone.success);
    copy = alone.design();
    EXPECT_TRUE(results(copy).empty());
}

TEST(VpiFront, ScopeArgumentsKeepIdentityAcrossInterchangeAndCalls) {
    Capture out;
    k::Context context({out.file, out.file});
    k::Vpi::Entry enter(context);
    unsigned visits = 0;
    char name[] = "$inspect_hierarchy";
    s_vpi_systf_data task{};
    task.type = vpiSysTask;
    task.tfname = name;
    task.user_data = reinterpret_cast<char*>(&visits);
    task.compiletf = task.calltf = [](PLI_BYTE8* user) -> PLI_INT32 {
        ++*reinterpret_cast<unsigned*>(user);
        auto args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, nullptr));
        for (const auto& [path, kind] :
             {std::pair{"top.region", vpiGenScope}, std::pair{"top.region.u", vpiModule},
              std::pair{"top.total", vpiIntNet}}) {
            auto arg = vpi_scan(args);
            auto named = vpi_handle_by_name(const_cast<char*>(path), nullptr);
            EXPECT_NE(named, nullptr);
            EXPECT_EQ(vpi_get(vpiType, arg), kind);
            EXPECT_EQ(vpi_compare_objects(named, arg), 1);
            if (kind != vpiIntNet) {
                s_vpi_value value{};
                value.format = vpiIntVal;
                vpi_get_value(arg, &value);
                EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
            }
        }
        EXPECT_EQ(vpi_scan(args), nullptr);
        return 0;
    };
    ASSERT_NE(vpi_register_systf(&task), nullptr);
    std::vector<f::ForeignRoutine> routines{{name, s::voidType()}};
    Source source(R"(
module leaf; bit x; endmodule
module top(input int total);
    if (1) begin : region leaf u(); end
    initial $inspect_hierarchy(region, region.u, total);
endmodule
)");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "scope argument failed verification";
    auto printed = s::print1(*checked.verified);
    if (!printed) FAIL() << "cannot print scope argument";
    auto parsed = s::parse1(*printed);
    if (!parsed.verified) FAIL() << "cannot reload scope argument";
    const auto result = kirimasim::test::runVerified(parsed.verified->design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(visits, 2U);
}

TEST(VpiFront, CompileOnlyDoesNotRunForeignCodeOrSimulation) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top; initial $display(\"%0d\",$test_vpi(1)); endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    EXPECT_EQ(calls.compile, 0U);
    EXPECT_EQ(calls.run, 0U);
    const auto result =
        kirimasim::test::runVerified(compiled.design(), context, {.vpiCompileOnly = true});
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.compile, 1U);
    EXPECT_EQ(calls.run, 0U);
    EXPECT_EQ(out.text(), "");
}
TEST(VpiFront, CompiletfsArePerCallSiteNotPerExecution) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top; initial repeat(3) $display(\"%0d\",$test_vpi(1)); endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.compile, 1U);
    EXPECT_EQ(calls.run, 3U);
    EXPECT_EQ(out.text(), "7\n7\n7\n");
}
TEST(VpiFront, RefusedWriteDoesNotEvaluateTheArrayIndex) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    calls.write = true;
    const auto routines = registration(context, calls);
    Source source("module top; int a[2]='{0,0}; int i=0;initial begin "
                  "$test_vpi(a[i++]);$display(\"%0d %0d %0d\",a[0],a[1],i);end endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.writeError, vpiError);
    EXPECT_EQ(out.text(), "0 0 0\n");
}
TEST(VpiFront, SizedFunctionWidthIsCapturedAtRegistration) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls, vpiSizedFunc);
    Source source("module top;initial repeat(2)$display(\"%0d\",$test_vpi());endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.size, 1U);
    EXPECT_EQ(calls.run, 2U);
    EXPECT_EQ(out.text(), "7\n7\n");
}
TEST(VpiFront, ForeignFunctionsAreNotConstantFolded) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source(
        "module top;localparam int VALUE=$test_vpi();initial $display(\"%0d\",VALUE);endmodule\n");
    auto compiled = compile(source, routines);
    EXPECT_FALSE(compiled.success);
    EXPECT_EQ(calls.run, 0U);
    EXPECT_EQ(calls.compile, 0U);
    EXPECT_FALSE(compiled.diagnostics.empty());
}
TEST(VpiFront, MalformedForeignTransportIsRejectedBeforeExecution) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;initial $display(\"%0d\",$test_vpi(1));endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    for (unsigned fault = 0; fault < 6; ++fault) {
        auto design = compiled.design();
        s::Instr* found = nullptr;
        for (auto& body : design.processes)
            for (auto& block : body.blocks)
                for (auto& in : block.instrs)
                    if (in.op == s::Op::Syscall && !in.operands.empty() &&
                        in.operands[0].text == "$vpi.call")
                        found = &in;
        ASSERT_NE(found, nullptr);
        switch (fault) {
            case 0: found->operands.pop_back(); break;
            case 1: found->operands[1] = s::Operand::str("bad"); break;
            case 2: found->operands[8] = found->operands[7]; break;
            case 3: found->operands[9] = s::Operand::str("bad"); break;
            case 4: found->operands[11] = s::Operand::str("invalid"); break;
            case 5: design.constant(found->operands[3].asConst()).aWords[0] = UINT32_MAX; break;
            default: FAIL() << fault;
        }
        EXPECT_FALSE(s::verify(design).empty()) << fault;
    }
    EXPECT_EQ(calls.run, 0U);
    EXPECT_EQ(calls.compile, 0U);
}
TEST(VpiFront, UnreferencedStaticNamesAndDeclaredBoundsAreRetained) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top; logic[0:64] unused; int a[-2:0]; initial $test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result =
        kirimasim::test::runVerified(compiled.design(), context, {.vpiCompileOnly = true});
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    k::Vpi::Entry enter(context);
    auto value = vpi_handle_by_name(const_cast<char*>("top.unused"), nullptr);
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(vpi_get(vpiSize, value), 65);
    auto array = vpi_handle_by_name(const_cast<char*>("top.a"), nullptr);
    ASSERT_NE(array, nullptr);
    EXPECT_NE(vpi_handle_by_index(array, -2), nullptr);
    EXPECT_EQ(vpi_handle_by_index(array, 1), nullptr);
}

TEST(VpiFront, RefusedWriteLeavesAnOutOfBoundsIndexUntouched) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    calls.write = true;
    const auto routines = registration(context, calls);
    Source source("module top; int a[2]='{3,4};int i=9;initial begin "
                  "$test_vpi(a[i++]);$display(\"%0d %0d %0d\",a[0],a[1],i);end endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.writeError, vpiError);
    EXPECT_EQ(out.text(), "3 4 9\n");
}
TEST(VpiFront, EscapedLeafNamesRetainEmbeddedDots) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top; int \\a.b ;initial $test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result =
        kirimasim::test::runVerified(compiled.design(), context, {.vpiCompileOnly = true});
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    k::Vpi::Entry enter(context);
    vpiHandle object = nullptr;
    for (const auto& row : compiled.design().foreignObjects)
        if (row.leafName == "a.b")
            object = vpi_handle_by_name(const_cast<char*>(row.name.c_str()), nullptr);
    ASSERT_NE(object, nullptr);
    EXPECT_STREQ(vpi_get_str(vpiName, object), "a.b");
}
TEST(VpiFront, NullableReferencesCannotEscapeForeignBindings) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    calls.write = true;
    const auto routines = registration(context, calls);
    Source source("module top;int a;initial $test_vpi(a);endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto design = compiled.design();
    for (auto& body : design.processes)
        for (auto& block : body.blocks) {
            for (std::size_t i = 0; i < block.instrs.size(); ++i) {
                const auto& in = block.instrs[i];
                if (in.op != s::Op::Syscall || in.operands.empty() ||
                    in.operands[0].text != "$vpi.call")
                    continue;
                s::Instr escaped;
                escaped.op = s::Op::LoadRef;
                escaped.type = s::s4(32);
                escaped.result = s::TempId{body.numTemps++};
                escaped.operands = {in.operands[8]};
                escaped.loc = in.loc;
                block.instrs.insert(block.instrs.begin() + static_cast<std::ptrdiff_t>(i),
                                    std::move(escaped));
                break;
            }
        }
    std::string messages;
    for (const auto& error : s::verify(design))
        messages += error.message + "\n";
    EXPECT_NE(messages.find("nullable foreign reference escapes"), std::string::npos) << messages;
    auto ordinary = design;
    for (auto& body : ordinary.processes)
        for (auto& block : body.blocks)
            for (auto& in : block.instrs)
                if (in.op == s::Op::RefMake && !in.operands.empty() &&
                    in.operands.back().kind == s::Operand::Kind::Text)
                    in.operands.pop_back();
    std::string ordinaryErrors;
    for (const auto& error : s::verify(ordinary))
        ordinaryErrors += error.message + "\n";
    EXPECT_TRUE(ordinaryErrors.empty()) << ordinaryErrors;
}
TEST(VpiFront, AggregateRefLeafKeepsItsOwnBinding) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    calls.write = true;
    const auto routines = registration(context, calls);
    Source source(
        "module top;typedef struct {int a;int b;} pair;pair value;task automatic run(ref pair "
        "x);$test_vpi(x.b);endtask initial begin value.a=1;value.b=2;run(value);$display(\"%0d "
        "%0d\",value.a,value.b);end endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(out.text(), "1 7\n");
}
TEST(VpiFront, WholeNetCapabilitiesPreservePhysicalAliasesAndExecute) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module leaf(input wire[32:0]a,output wire[32:0]n);assign n=a;endmodule "
                  "module top;logic[32:0]a=0;wire[32:0]n;leaf u(a,n);"
                  "initial begin #1;$display(\"%0d\",$test_vpi(n));end endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    const auto object = [&](std::string_view name) -> const s::ForeignObject* {
        for (const auto& row : compiled.design().foreignObjects)
            if (row.name == name) return &row;
        return nullptr;
    };
    const auto* net = object("top.n");
    const auto* alias = object("top.u.n");
    const auto* input = object("top.u.a");
    const auto* variable = object("top.a");
    ASSERT_NE(net, nullptr);
    ASSERT_NE(alias, nullptr);
    ASSERT_NE(input, nullptr);
    ASSERT_NE(variable, nullptr);
    EXPECT_TRUE(net->netWritable);
    EXPECT_TRUE(alias->netWritable);
    EXPECT_TRUE(input->netWritable);
    EXPECT_FALSE(variable->netWritable);
    EXPECT_EQ(s::physicalSlot(compiled.design(), net->slot),
              s::physicalSlot(compiled.design(), alias->slot));
    // One driver of strong strength: held storage, not the strength network
    // (VPI_SPEC.md, held net-write amendment).
    EXPECT_TRUE(s::isHeldNetWriteSlot(compiled.design(), net->slot));
    EXPECT_FALSE(s::isWholeNetWriteSlot(compiled.design(), net->slot));
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.run, 1U);
    EXPECT_EQ(out.text(), "7\n");
}
TEST(VpiFront, WholeNetCapabilitiesOfStrengthNetsPreservePhysicalAliasesAndExecute) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module leaf(input wire[32:0]a,output wire[32:0]n);assign (weak0,weak1) n=a;"
                  "endmodule module top;logic[32:0]a=0;wire[32:0]n;leaf u(a,n);"
                  "initial begin #1;$display(\"%0d\",$test_vpi(n));end endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    const s::ForeignObject* net = nullptr;
    const s::ForeignObject* alias = nullptr;
    for (const auto& row : compiled.design().foreignObjects) {
        if (row.name == "top.n") net = &row;
        if (row.name == "top.u.n") alias = &row;
    }
    ASSERT_NE(net, nullptr);
    ASSERT_NE(alias, nullptr);
    EXPECT_TRUE(net->netWritable);
    EXPECT_TRUE(alias->netWritable);
    EXPECT_EQ(s::physicalSlot(compiled.design(), net->slot),
              s::physicalSlot(compiled.design(), alias->slot));
    // A driver of weak strength keeps the net on the strength network.
    EXPECT_TRUE(s::isWholeNetWriteSlot(compiled.design(), net->slot));
    EXPECT_FALSE(s::isHeldNetWriteSlot(compiled.design(), net->slot));
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(calls.run, 1U);
    EXPECT_EQ(out.text(), "7\n");
}
TEST(VpiFront, MalformedWholeNetCapabilitiesFailBeforeRuntimeAllocation) {
    Capture out;
    k::Context compileContext({out.file, out.file});
    Calls compileCalls;
    const auto routines = registration(compileContext, compileCalls);
    // A driver of weak strength keeps the net on the strength network
    // (VPI_SPEC.md, held net-write amendment).
    Source source("module top;logic[32:0]a=0;wire (weak0,weak1)[32:0]n=a;"
                  "initial #1 $display(\"%0d\",$test_vpi(n));endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    for (unsigned fault = 0; fault < 14; ++fault) {
        SCOPED_TRACE(fault);
        auto design = compiled.design();
        auto object = std::find_if(design.foreignObjects.begin(), design.foreignObjects.end(),
                                   [](const auto& row) { return row.name == "top.n"; });
        ASSERT_NE(object, design.foreignObjects.end());
        const auto root = s::physicalSlot(design, object->slot);
        auto variable = std::find_if(design.slots.begin(), design.slots.end(),
                                     [](const auto& row) { return row.name == "top.a"; });
        ASSERT_NE(variable, design.slots.end());
        s::Instr* callSite = nullptr;
        s::Instr* reference = nullptr;
        for (auto& process : design.processes)
            for (auto& block : process.blocks)
                for (auto& in : block.instrs) {
                    if (in.op == s::Op::Syscall && !in.operands.empty() &&
                        in.operands[0].text == "$vpi.call")
                        callSite = &in;
                    if (in.op == s::Op::RefMake) reference = &in;
                }
        ASSERT_NE(callSite, nullptr);
        ASSERT_NE(reference, nullptr);
        switch (fault) {
            case 0:
                object->slot =
                    s::SlotId{static_cast<std::uint32_t>(variable - design.slots.begin())};
                break;
            case 1: object->slot = s::kNone; break;
            case 2: object->slot = s::SlotId{UINT32_MAX - 1}; break;
            case 3: design.slot(root).flags &= ~s::kNeedsStrength; break;
            case 4: design.slot(root).dims.push_back({1, 0}); break;
            case 5: design.slot(root).kind = s::SlotKind::Var; break;
            case 6: design.slot(root).type = s::u2(33); break;
            case 7: design.strengthNodes.clear(); break;
            case 8:
                ASSERT_GT(design.strengthNodes.size(), 1U);
                design.strengthNodes.front().component = UINT32_MAX;
                break;
            case 9: object->scalar = true; break;
            case 10: design.constant(callSite->operands[9].asConst()).aWords[0] = 1; break;
            case 11: callSite->operands[11] = s::Operand::str("variable"); break;
            case 12: reference->operands.pop_back(); break;
            case 13: design.slot(root).subroutine = s::SubroutineId{UINT32_MAX - 1}; break;
            default: FAIL();
        }
        EXPECT_FALSE(s::verify(design).empty());
        // The gate keeps this Design from any run (docs/notes/verified-design.md).
        const auto outcome = s::verifyDesign(std::move(design));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
TEST(VpiFront, MalformedHeldNetCapabilitiesFailBeforeRuntimeAllocation) {
    // A net outside the strength network is net-writable only while one
    // driver or none writes it, with no pull or supply of its own
    // (VPI_SPEC.md, held net-write amendment; sir::isHeldNetWriteSlot).
    Capture out;
    k::Context compileContext({out.file, out.file});
    Calls compileCalls;
    const auto routines = registration(compileContext, compileCalls);
    Source source("module top;logic[32:0]a=0;wire[32:0]n=a;"
                  "initial #1 $display(\"%0d\",$test_vpi(n));endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    for (unsigned fault = 0; fault < 9; ++fault) {
        SCOPED_TRACE(fault);
        auto design = compiled.design();
        auto object = std::find_if(design.foreignObjects.begin(), design.foreignObjects.end(),
                                   [](const auto& row) { return row.name == "top.n"; });
        ASSERT_NE(object, design.foreignObjects.end());
        ASSERT_TRUE(object->netWritable);
        const auto root = s::physicalSlot(design, object->slot);
        ASSERT_TRUE(s::isHeldNetWriteSlot(design, root));
        auto variable = std::find_if(design.slots.begin(), design.slots.end(),
                                     [](const auto& row) { return row.name == "top.a"; });
        ASSERT_NE(variable, design.slots.end());
        switch (fault) {
            case 0:
                object->slot =
                    s::SlotId{static_cast<std::uint32_t>(variable - design.slots.begin())};
                break;
            case 1: design.slot(root).flags |= s::kMultiDriver; break;
            case 2: design.slot(root).flags |= s::kNeedsStrength; break;
            case 3: design.slot(root).kind = s::SlotKind::Tri1; break;
            case 4: design.slot(root).kind = s::SlotKind::Supply0; break;
            case 5: design.slot(root).dims.push_back({1, 0}); break;
            case 6: design.slot(root).type = s::u2(33); break;
            case 7: design.slot(root).subroutine = s::SubroutineId{UINT32_MAX - 1}; break;
            case 8: object->slot = s::SlotId{UINT32_MAX - 1}; break;
            default: FAIL();
        }
        EXPECT_FALSE(s::verify(design).empty());
        const auto outcome = s::verifyDesign(std::move(design));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
TEST(VpiFront, MalformedCapabilitiesOfPartsFailBeforeRuntimeAllocation) {
    // VPI_SPEC.md, "Parts of nets, elements and strengths": an argument that
    // is a part of a net has the capability of that net.
    Capture out;
    k::Context compileContext({out.file, out.file});
    Calls compileCalls;
    const auto routines = registration(compileContext, compileCalls);
    Source source("module top;logic[32:0]a=0,b=0;wire[32:0]n=a;"
                  "initial #1 $display(\"%0d\",$test_vpi(n[4:1]));endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    for (unsigned fault = 0; fault < 5; ++fault) {
        SCOPED_TRACE(fault);
        auto design = compiled.design();
        const auto object = std::ranges::find(design.foreignObjects, std::string_view("top.n"),
                                              &s::ForeignObject::name);
        ASSERT_NE(object, design.foreignObjects.end());
        const auto other =
            std::ranges::find(design.slots, std::string_view("top.b"), &s::Slot::name);
        ASSERT_NE(other, design.slots.end());
        s::Instr* reference = nullptr;
        s::Instr* callSite = nullptr;
        for (auto& process : design.processes)
            for (auto& block : process.blocks)
                for (auto& in : block.instrs) {
                    if (in.op == s::Op::Syscall && !in.operands.empty() &&
                        in.operands[0].text == "$vpi.call")
                        callSite = &in;
                    if (in.op == s::Op::RefMake) reference = &in;
                }
        ASSERT_NE(reference, nullptr);
        ASSERT_NE(callSite, nullptr);
        ASSERT_EQ(callSite->operands[11].text, "net-part");
        switch (fault) {
            case 0:
                reference->operands[0] = s::Operand::slot(
                    s::SlotId{static_cast<std::uint32_t>(other - design.slots.begin())});
                break;
            case 1: reference->operands.pop_back(); break;
            case 2: callSite->operands[11] = s::Operand::str("net-half"); break;
            case 3: design.slot(object->slot).kind = s::SlotKind::Var; break;
            case 4:
                // The object of the net agrees that VPI cannot write it.
                object->netWritable = false;
                design.slot(s::physicalSlot(design, object->slot)).kind = s::SlotKind::Tri1;
                break;
            default: FAIL();
        }
        const auto errors = s::verify(design);
        EXPECT_FALSE(errors.empty());
        if (fault != 2) {
            EXPECT_TRUE(std::ranges::contains(
                errors, std::string_view("VPI net-part capability differs from physical storage"),
                &s::VerifyError::message));
        }
    }
}
TEST(VpiFront, WholeAutomaticArgumentDeclarationsKeepSourceShapes) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;task automatic run();logic signed[-3:61] a;logic b;"
                  "logic[7:7] c;integer d;$display(\"%0d\",$test_vpi(a,b,c,d));"
                  "endtask initial run();endmodule");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& rows = compiled.design().foreignArguments;
    ASSERT_EQ(rows.size(), 4U);
    for (unsigned i = 0; i < rows.size(); ++i) {
        EXPECT_EQ(rows[i].site, 0U);
        EXPECT_EQ(rows[i].argument, i);
    }
    EXPECT_EQ(rows[0].left, -3);
    EXPECT_EQ(rows[0].right, 61);
    EXPECT_FALSE(rows[0].scalar);
    EXPECT_TRUE(rows[1].scalar);
    EXPECT_EQ(rows[2].left, 7);
    EXPECT_EQ(rows[2].right, 7);
    EXPECT_FALSE(rows[2].scalar);
    EXPECT_TRUE(rows[3].integer);
    EXPECT_NE(
        s::toText(compiled.design()).find("foreign.argument site 0 index 0 bounds -3:61 vector"),
        std::string::npos);
    EXPECT_TRUE(s::verify(compiled.design()).empty());
}
TEST(VpiFront, NestedCallsAssociateDeclarationsWithTheirOwnSitesAndArguments) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;function automatic void run();logic[-3:61] a;int b;"
                  "$display(\"%0d\",$test_vpi(1,a,$test_vpi(b)));"
                  "endfunction initial run();endmodule");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& rows = compiled.design().foreignArguments;
    ASSERT_EQ(rows.size(), 2U);
    EXPECT_EQ(rows[0].site, 0U);
    EXPECT_EQ(rows[0].argument, 1U);
    EXPECT_EQ(rows[0].left, -3);
    EXPECT_EQ(rows[1].site, 1U);
    EXPECT_EQ(rows[1].argument, 0U);
    EXPECT_TRUE(rows[1].integer);
    EXPECT_TRUE(s::verify(compiled.design()).empty());
}
TEST(VpiFront, MalformedArgumentDeclarationsFailBeforeRuntimeAllocation) {
    Capture out;
    k::Context compileContext({out.file, out.file});
    Calls compileCalls;
    const auto routines = registration(compileContext, compileCalls);
    Source source("module top;task automatic run();logic[-3:61] a;"
                  "$display(\"%0d\",$test_vpi(a,7));endtask initial run();endmodule");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_EQ(compiled.design().foreignArguments.size(), 1U);
    for (unsigned fault = 0; fault < 12; ++fault) {
        SCOPED_TRACE(fault);
        auto design = compiled.design();
        auto& row = design.foreignArguments.front();
        switch (fault) {
            case 0: ++row.left; break;
            case 1: row.scalar = true; break;
            case 2: row.integer = true; break;
            case 3: row.site = UINT32_MAX; break;
            case 4: row.argument = UINT32_MAX; break;
            case 5: design.foreignArguments.push_back(row); break;
            case 6:
                row.left = INT64_MIN;
                row.right = INT64_MAX;
                break;
            case 7:
                row.left = INT64_MAX;
                row.right = INT64_MIN;
                break;
            case 8:
                for (auto& body : design.subroutines)
                    for (auto& block : body.blocks)
                        for (auto& in : block.instrs)
                            if (in.op == s::Op::Syscall && in.operands[0].text == "$vpi.call")
                                design.constant(in.operands[9].asConst()).aWords[0] = 1;
                break;
            case 9:
                row.left = INT32_MAX;
                row.right = std::int64_t{INT32_MAX} + 64;
                break;
            case 10:
                row.left = std::int64_t{INT32_MIN} - 64;
                row.right = INT32_MIN;
                break;
            case 11: row.argument = 1; break;
            default: FAIL();
        }
        EXPECT_FALSE(s::verify(design).empty());
        // The gate keeps this Design from any run (docs/notes/verified-design.md).
        const auto outcome = s::verifyDesign(std::move(design));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
TEST(VpiFront, OptionalArgumentDeclarationsDoNotInvalidateLegacyTransport) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;task automatic run();int a=1;"
                  "$display(\"%0d\",$test_vpi(a));endtask initial run();endmodule");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto design = compiled.design();
    design.foreignArguments.clear();
    EXPECT_TRUE(s::verify(design).empty());
    const auto result = kirimasim::test::runVerified(design, context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(out.text(), "7\n");
}
TEST(VpiFront, HostRejectsMalformedArgumentDeclarationsBeforeCompiletf) {
    for (unsigned fault = 0; fault < 7; ++fault) {
        SCOPED_TRACE(fault);
        Capture out;
        k::Context context({out.file, out.file});
        Calls calls;
        ASSERT_FALSE(registration(context, calls).empty());
        k::VpiArgument argument;
        argument.value.type = {65, true, true, false};
        argument.declaration = k::VpiDeclaration{-3, 61, false, false};
        switch (fault) {
            case 0: argument.declaration->left = 0; break;
            case 1: argument.declaration->scalar = true; break;
            case 2: argument.declaration->integer = true; break;
            case 3: argument.value.type.real = true; break;
            case 4: argument.value.type.width = 0; break;
            case 5:
                argument.declaration->left = INT32_MAX;
                argument.declaration->right = std::int64_t{INT32_MAX} + 64;
                break;
            case 6:
                argument.declaration->left = std::int64_t{INT32_MIN} - 64;
                argument.declaration->right = INT32_MIN;
                break;
            default: FAIL();
        }
        EXPECT_FALSE(context.vpi().compileCall(0, 0, "top", {&argument, 1},
                                               context.vpi().routines().front().result));
        EXPECT_EQ(calls.compile, 0U);
        EXPECT_EQ(context.store().size(), 0U);
    }
}
}  // namespace

namespace {
TEST(VpiFront, DeclaredScalarMetadataDoesNotCollapseOneBitVectors) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;typedef logic scalar_t;scalar_t scalar;"
                  "logic [0:0] vector;logic [64:0] wide;int word;"
                  "initial $test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto design = compiled.design();
    const auto find = [&](const std::string& name) -> s::ForeignObject* {
        for (auto& object : design.foreignObjects)
            if (object.name == name) return &object;
        return nullptr;
    };
    const auto scalar = find("top.scalar"), vector = find("top.vector");
    ASSERT_NE(scalar, nullptr);
    ASSERT_NE(vector, nullptr);
    EXPECT_TRUE(scalar->scalar);
    EXPECT_FALSE(vector->scalar);
    EXPECT_EQ(design.slot(scalar->slot).type.width, 1U);
    EXPECT_EQ(design.slot(vector->slot).type.width, 1U);
    const auto text = s::toText(design);
    // The shape, then the declared type of the variable (SIR_SPEC).
    EXPECT_NE(text.find(" scalar var logic\n"), std::string::npos);
    EXPECT_NE(text.find(" vector var logic\n"), std::string::npos);
    auto wide = find("top.wide");
    ASSERT_NE(wide, nullptr);
    wide->scalar = true;
    const auto errors = s::verify(design);
    bool diagnosed = false;
    for (const auto& error : errors)
        diagnosed |= error.message == "reflected scalar requires one-bit integral storage";
    EXPECT_TRUE(diagnosed);
}

// The declared type of a reflected variable fits its storage (SIR_SPEC, the
// foreign object rows): each row below is changed to one that does not fit,
// and the verifier names it.
TEST(VpiFront, DeclaredVariableTypesMustFitTheirStorage) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;byte y;int i;time t;real r;logic [3:0] l;wire w;bit [31:0] b;"
                  "initial $test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    using V = s::ForeignVariableKind;
    const auto expected = std::vector<std::pair<std::string, V>>{
        {"top.y", V::Byte}, {"top.i", V::Int},   {"top.t", V::Time},
        {"top.r", V::Real}, {"top.l", V::Logic}, {"top.w", V::Logic}};
    for (const auto& [name, kind] : expected) {
        bool found = false;
        for (const auto& object : compiled.design().foreignObjects)
            if (object.name == name) {
                found = true;
                EXPECT_EQ(object.variable, kind) << name;
            }
        EXPECT_TRUE(found) << name;
    }
    // The field survives the interchange form (SIR_SPEC, format 1).
    auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "the design does not verify";
    const auto printed = s::print1(*checked.verified);
    if (!printed) FAIL() << "the design cannot be printed";
    const auto parsed = s::parse1(*printed);
    if (!parsed.verified) FAIL() << "the design cannot be read back";
    for (const auto& [name, kind] : expected)
        for (const auto& object : parsed.verified->design().foreignObjects)
            if (object.name == name) {
                EXPECT_EQ(object.variable, kind) << name;
            }
    const auto misfits = std::vector<std::pair<std::string, V>>{
        {"top.y", V::ShortInt}, {"top.i", V::LongInt}, {"top.i", V::Integer},
        {"top.t", V::Int},      {"top.r", V::Logic},   {"top.l", V::Real},
        {"top.l", V::Int},      {"top.w", V::Bit},     {"top.l", static_cast<V>(99)},
        {"top.b", V::Int}};
    for (const auto& [name, kind] : misfits) {
        auto design = compiled.design();
        for (auto& object : design.foreignObjects)
            if (object.name == name) object.variable = kind;
        bool diagnosed = false;
        for (const auto& error : s::verify(design))
            diagnosed |= error.message == "declared variable type does not fit storage";
        EXPECT_TRUE(diagnosed) << name << " " << static_cast<int>(kind);
    }
    // SIR_SPEC 3.5: only a net can take its value through a port. A logic
    // variable and a wire have the same declared variable kind here.
    for (const auto& [name, kind] : expected) {
        auto design = compiled.design();
        for (auto& object : design.foreignObjects)
            if (object.name == name) object.throughPort = true;
        const auto errors = s::verify(design);
        if (name == "top.w")
            EXPECT_TRUE(errors.empty()) << name;
        else
            EXPECT_TRUE(std::ranges::contains(errors, "only a net takes its value through a port",
                                              &s::VerifyError::message))
                << name;
    }
}

// IEEE 1800-2023 37.26: a structure whose members have the storage is a row
// that names theirs, also through the text form, and the verifier refuses rows
// that are not of one structure.
TEST(VpiFront, StructuresNameTheRowsOfTheirMembers) {
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;typedef struct {byte c;logic [1:0] m[0:1];} in_t;"
                  "struct {int n;in_t in[2:1];union tagged {void none;real r;} u;} x;"
                  "int other;initial $test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto tree = [](const s::Design& design) {
        std::vector<std::string> lines;
        for (const auto& row : design.foreignObjects) {
            if (row.members.empty()) continue;
            auto line = row.name + (row.variable == s::ForeignVariableKind::Union ? " union" : "") +
                        " dims " + std::to_string(row.dims.size()) + ":";
            for (const auto member : row.members)
                line += " " + (member == UINT32_MAX ? "-" : design.foreignObjects[member].name);
            lines.push_back(std::move(line));
        }
        return lines;
    };
    const std::vector<std::string> expected{"top.x dims 0: top.x.n top.x.in top.x.u",
                                            "top.x.in dims 1: top.x.in.c top.x.in.m",
                                            "top.x.u union dims 0: - top.x.u.r"};
    EXPECT_EQ(tree(compiled.design()), expected);
    auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "the design does not verify";
    const auto printed = s::print1(*checked.verified);
    if (!printed) FAIL() << "the design cannot be printed";
    const auto parsed = s::parse1(*printed);
    if (!parsed.verified) FAIL() << "the design cannot be read back";
    EXPECT_EQ(tree(parsed.verified->design()), expected);

    const auto rowOf = [](const s::Design& design, std::string_view name) {
        const auto found = std::ranges::find(design.foreignObjects, name, &s::ForeignObject::name);
        return static_cast<std::uint32_t>(found - design.foreignObjects.begin());
    };
    using Change =
        void (*)(s::Design&, std::uint32_t whole, std::uint32_t inner, std::uint32_t other);
    const std::pair<const char*, Change> faults[] = {
        {"invalid member of a structure",
         [](auto& d, auto whole, auto, auto) { d.foreignObjects[whole].members[0] = whole; }},
        {"invalid member of a structure",
         [](auto& d, auto whole, auto, auto) {
             d.foreignObjects[whole].members[0] =
                 static_cast<std::uint32_t>(d.foreignObjects.size());
         }},
        {"invalid member of a structure",
         [](auto& d, auto whole, auto inner, auto) { d.foreignObjects[whole].members[0] = inner; }},
        {"a member is not of its structure",
         [](auto& d, auto, auto inner, auto) { d.foreignObjects[inner].dims.push_back({3, 4}); }},
        {"a member is not of its structure",
         [](auto& d, auto, auto inner, auto) { d.foreignObjects[inner].dims[0] = {7, 6}; }},
        {"only a structure or a union has members",
         [](auto& d, auto whole, auto, auto) {
             d.foreignObjects[whole].variable = s::ForeignVariableKind::Int;
         }},
        {"dimensions without a structure",
         [](auto& d, auto, auto, auto other) { d.foreignObjects[other].dims.push_back({1, 0}); }},
        {"reflected scope kind does not match storage",
         [](auto& d, auto, auto, auto other) { d.foreignObjects[other].members = {UINT32_MAX}; }}};
    for (const auto& [message, change] : faults) {
        auto design = compiled.design();
        change(design, rowOf(design, "top.x"), rowOf(design, "top.x.in"),
               rowOf(design, "top.other"));
        const auto errors = s::verify(design);
        EXPECT_TRUE(std::ranges::contains(errors, message, &s::VerifyError::message)) << message;
    }
}

TEST(VpiFront, StructuresInContainersNameTheContainersOfTheirMembers) {
    // SIR_SPEC.md 5.8: a structure that containers hold has the same
    // containers around each member.
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;typedef struct {int n;struct {string s;logic [3:0] v;} in;} row_t;"
                  "row_t q[$][string];row_t d[];int other[$],keys[$][int],kinds[$][$];initial "
                  "$test_vpi();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto rowOf = [](s::Design& design, std::string_view name) -> s::ForeignObject& {
        return *std::ranges::find(design.foreignObjects, name, &s::ForeignObject::name);
    };
    const auto check = [&](s::Design design) {
        for (const auto* name : {"top.q", "top.q.in"})
            EXPECT_EQ(rowOf(design, name).containers, 2);
        for (const auto* name : {"top.d", "top.d.in"})
            EXPECT_EQ(rowOf(design, name).containers, 1);
        for (const auto* name : {"top.q.n", "top.q.in.v", "top.other"})
            EXPECT_EQ(rowOf(design, name).containers, 0);
        // The slot is that of the last member.
        EXPECT_EQ(rowOf(design, "top.q").slot, rowOf(design, "top.q.in.v").slot);
    };
    check(compiled.design());
    EXPECT_NE(s::toText(compiled.design()).find("foreign.members \"top.q\" in 2 \"n\" \"in\""),
              std::string::npos);
    auto checked = s::verifyDesign(compiled.design());
    if (!checked.verified) FAIL() << "the design does not verify";
    const auto printed = s::print1(*checked.verified);
    if (!printed) FAIL() << "the design cannot be printed";
    const auto parsed = s::parse1(*printed);
    if (!parsed.verified) FAIL() << "the design cannot be read back";
    check(parsed.verified->design());

    static constexpr auto mistype = [](s::Design& design, const s::ForeignObject& whole,
                                       std::string_view like) {
        const auto row = std::ranges::find(design.foreignObjects, like, &s::ForeignObject::name);
        design.slot(design.foreignObjects[whole.members[0]].slot).type =
            design.slot(row->slot).type;
    };
    constexpr const char* outside = "a structure is not in its containers";
    using Row = s::ForeignObject;
    using Change = void (*)(s::Design&, Row& whole, Row& inner, Row& other);
    const std::pair<const char*, Change> faults[] = {
        {outside, [](auto&, auto& whole, auto&, auto&) { whole.containers = 3; }},
        {outside, [](auto&, auto& whole, auto&, auto&) { whole.dims.push_back({1, 0}); }},
        {outside, [](auto&, auto& whole, auto&, auto&) { whole.slot = s::kNone; }},
        {outside, [](auto& d, auto& whole, auto&,
                     auto&) { whole.slot = d.foreignObjects[whole.members[0]].slot; }},
        {outside, [](auto&, auto&, auto& inner, auto&) { inner.containers = 1; }},
        // A member in other containers: of another depth, index and kind.
        {outside, [](auto& d, auto& whole, auto&, auto&) { mistype(d, whole, "top.other"); }},
        {outside, [](auto& d, auto& whole, auto&, auto&) { mistype(d, whole, "top.keys"); }},
        {outside, [](auto& d, auto& whole, auto&, auto&) { mistype(d, whole, "top.kinds"); }},
        {outside,
         [](auto& d, auto& whole, auto&, auto&) { d.slot(whole.slot).dims.push_back({1, 0}); }},
        // Other dimensions around a member alone, and around a structure
        // none of whose members has a row.
        {outside,
         [](auto& d, auto& whole, auto&, auto&) {
             d.slot(d.foreignObjects[whole.members[0]].slot).dims.push_back({1, 0});
         }},
        {outside,
         [](auto&, auto& whole, auto&, auto&) {
             whole.members = {UINT32_MAX};
             whole.dims.push_back({1, 0});
         }},
        {"dimensions without a structure",
         [](auto&, auto&, auto&, auto& other) { other.containers = 1; }}};
    for (std::size_t i = 0; i < std::size(faults); ++i) {
        SCOPED_TRACE(i);
        auto design = compiled.design();
        faults[i].second(design, rowOf(design, "top.q"), rowOf(design, "top.q.in"),
                         rowOf(design, "top.other"));
        EXPECT_TRUE(
            std::ranges::contains(s::verify(design), faults[i].first, &s::VerifyError::message));
    }
}
TEST(VpiFront, ContainersOfActivationsAreArgumentsOnlyAsContainers) {
    // SIR_SPEC.md 5.8, "VPI argument evaluation".
    Capture out;
    k::Context context({out.file, out.file});
    Calls calls;
    const auto routines = registration(context, calls);
    Source source("module top;task automatic run();int q[$];$test_vpi(q);endtask "
                  "initial run();endmodule\n");
    auto compiled = compile(source, routines);
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    for (const auto* access : {"container", "value", "variable-value", "string-literal", "null"}) {
        SCOPED_TRACE(access);
        auto design = compiled.design();
        unsigned found = 0;
        for (auto& routine : design.subroutines)
            for (auto& block : routine.blocks)
                for (auto& in : block.instrs)
                    if (in.op == s::Op::Syscall && !in.operands.empty() &&
                        in.operands[0].text == "$vpi.call") {
                        ASSERT_EQ(in.operands.size(), 12U);
                        ASSERT_EQ(in.operands[11].text, "container");
                        in.operands[11] = s::Operand::str(access);
                        ++found;
                    }
        EXPECT_EQ(found, 1U);
        EXPECT_EQ(s::verify(design).empty(), std::string_view(access) == "container");
    }
}

// A force and a release from VPI act on a variable as the statements do
// (10.6.2, SCHEDULER_SPEC.md 14.4): one that a continuous assignment drives
// takes the driver's value again when released, and one without a driver
// keeps the forced value until it is assigned. The matrix: the type x the
// driver (a continuous assignment, the output port of an instance, none) x
// the place of the variable (the top module, a generate block, an instance
// below). Each cell forces one variable from VPI and its twin with the
// statements, and prints both at each step.
PLI_INT32 forceOrRelease(PLI_BYTE8* data) {
    const auto site = vpi_handle(vpiSysTfCall, nullptr);
    const auto iterator = vpi_iterate(vpiArgument, site);
    const auto arg = vpi_scan(iterator);
    s_vpi_value value{};
    value.format = vpiIntVal;
    value.value.integer = 5;
    vpi_put_value(arg, &value, nullptr, data[0] == 'f' ? vpiForceFlag : vpiReleaseFlag);
    vpi_free_object(iterator);
    return 0;
}
std::vector<f::ForeignRoutine> forceTasks(k::Context& context) {
    k::Vpi::Entry enter(context);
    char force[] = "$vforce", release[] = "$vrelease";
    // The tag is read at each call, long after this function returns: a
    // string literal lives that long.
    for (const auto& [name, tag] : {std::pair{force, "f"}, std::pair{release, "r"}}) {
        s_vpi_systf_data data{};
        data.type = vpiSysTask;
        data.tfname = name;
        data.calltf = &forceOrRelease;
        data.user_data = const_cast<PLI_BYTE8*>(tag);
        EXPECT_NE(vpi_register_systf(&data), nullptr);
    }
    std::vector<f::ForeignRoutine> out;
    for (const auto& routine : context.vpi().routines())
        out.push_back({routine.name, s::voidType()});
    return out;
}
// The design of one cell of the force matrix, and what it prints.
std::string forceDesign(const std::string& t, const std::string& driver, const std::string& place) {
    const std::string declare =
        t + " v, w;" +
        (driver == "assign" ? " assign v = a; assign w = a;"
         : driver == "port" ? " pass pv(.i(a), .o(v)); pass pw(.i(a), .o(w));"
                            : "");
    const std::string prefix = place == "top" ? "" : place == "generate" ? "g." : "u.";
    std::string text =
        "module pass(input " + t + " i, output " + t + " o); assign o = i; endmodule\n";
    if (place == "instance") text += "module low(input " + t + " a); " + declare + " endmodule\n";
    text += "module top; " + t + " a;\n";
    if (place == "top") text += declare + "\n";
    if (place == "generate") text += "if (1) begin : g " + declare + " end\n";
    if (place == "instance") text += "low u(.a(a));\n";
    const std::string v = prefix + "v", w = prefix + "w";
    const std::string show = "%0d %0d\\n\", " + v + ", " + w + ");\n";
    text += "initial begin a = 6; #1 $vforce(" + v + "); force " + w + " = 5;\n";
    text += "#1 $write(\"forced " + show;
    text += "a = 2;\n#1 $write(\"driver changed " + show;
    text += "$vrelease(" + v + "); release " + w + ";\n";
    text += "#1 $write(\"released " + show;
    text += driver == "none" ? v + " = 4; " + w + " = 4;\n" : "a = 4;\n";
    text += "#1 $write(\"next " + show + "end endmodule\n";
    return text;
}
std::string forceWant(unsigned mask, bool driven) {
    const auto pair = [&](unsigned value) {
        const std::string one = std::to_string(value & mask);
        return one + " " + one + "\n";
    };
    return "forced " + pair(5) + "driver changed " + pair(5) + "released " + pair(driven ? 2 : 5) +
           "next " + pair(4);
}
TEST(VpiFront, ForceAndReleaseOfAVariableActAsTheStatementsDo) {
    struct TypeCell {
        const char* type;
        unsigned mask;
    };
    const TypeCell types[] = {{"logic", 1}, {"logic [3:0]", 15}, {"bit [7:0]", 255}, {"int", ~0U}};
    const char* const drivers[] = {"assign", "port", "none"};
    const char* const places[] = {"top", "generate", "instance"};
    unsigned cells = 0;
    for (const auto& type : types)
        for (const std::string driver : drivers)
            for (const std::string place : places) {
                // The output port of an instance drives a variable of the
                // module that holds the instance.
                if (driver == "port" && place == "instance") continue;
                const std::string text = forceDesign(type.type, driver, place);
                const std::string want = forceWant(type.mask, driver != "none");
                Capture out;
                k::Context context({out.file, out.file});
                const auto routines = forceTasks(context);
                Source source(text);
                auto compiled = compile(source, routines);
                ASSERT_TRUE(compiled.success)
                    << text << compiled.diagnostics << compiled.verifyErrors;
                const auto result = kirimasim::test::runVerified(compiled.design(), context);
                EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
                EXPECT_EQ(out.text(), want) << type.type << ", " << driver << ", " << place;
                ++cells;
            }
    EXPECT_EQ(cells, 32U);
}

// A cbAfterDelay with delay 0 placed once the Pre-Active region has run is
// called in the same time slot, as an event of the region group that is
// running, and so before the Postponed region (SCHEDULER_SPEC.md 17.2).
// The matrix: the time (0, a later one, the last of the run) x the place
// of the call that registers it (an initial procedure, a procedure that an
// NBA wakes, a procedure after #0, a program) x what else the time slot
// holds after the call (an Inactive event, an NBA, nothing).
PLI_INT32 calledBack(p_cb_data) {
    s_vpi_time now{};
    now.type = vpiSimTime;
    vpi_get_time(nullptr, &now);
    vpi_printf(const_cast<PLI_BYTE8*>("callback @%u\n"), static_cast<unsigned>(now.low));
    return 0;
}
PLI_INT32 afterNoDelay(PLI_BYTE8*) {
    s_vpi_time none{};
    none.type = vpiSimTime;
    s_cb_data data{};
    data.reason = cbAfterDelay;
    data.cb_rtn = &calledBack;
    data.time = &none;
    vpi_register_cb(&data);
    return 0;
}
// The design of one cell of the cbAfterDelay matrix, and what it prints.
std::string afterDelayDesign(const std::string& time, const std::string& place,
                             const std::string& rest, bool last) {
    // What the registering procedure does after the call.
    const std::string after = rest == "inactive" ? " #0 $display(\"rest\");"
                              : rest == "nba"    ? " b <= 1;"
                                                 : "";
    const std::string call = "$strobe(\"strobe\"); $after0; $display(\"placed\");";
    std::string text = "module top; logic a = 0, b = 0;\n";
    if (place == "initial") text += "initial begin " + time + call + after + " end\n";
    if (place == "nba")
        text +=
            "initial begin " + time + "a <= 1; end\nalways @(a) begin " + call + after + " end\n";
    if (place == "inactive") text += "initial begin " + time + "#0; " + call + after + " end\n";
    if (place == "program") text += "p u();\n";
    text += "always @(b) $display(\"rest\");\n";
    if (!last) text += "initial #9 $display(\"later\");\n";
    text += "endmodule\n";
    // The program stays alive past the time of the call, so that its end
    // does not end the run there.
    if (place == "program")
        text += "program p; initial begin " + time + call +
                (rest == "nba" ? " top.b <= 1;" : after) + " #20; end endprogram\n";
    return text;
}
std::string afterDelayWant(const std::string& at, const std::string& rest, bool last) {
    std::string want = "placed\ncallback @" + at + "\n";
    if (rest != "nothing") want += "rest\n";
    want += "strobe\n";
    if (!last) want += "later\n";
    return want;
}
TEST(VpiFront, AfterDelayOfZeroPlacedInATimeSlotIsCalledInThatTimeSlot) {
    const char* const times[] = {"", "#3 "};
    const char* const places[] = {"initial", "nba", "inactive", "program"};
    const char* const rests[] = {"inactive", "nba", "nothing"};
    unsigned cells = 0;
    for (const std::string time : times)
        for (const std::string place : places)
            for (const std::string rest : rests)
                for (const bool last : {false, true}) {
                    const std::string text = afterDelayDesign(time, place, rest, last);
                    const std::string want = afterDelayWant(time.empty() ? "0" : "3", rest, last);
                    Capture out;
                    k::Context context({out.file, out.file});
                    std::vector<f::ForeignRoutine> routines;
                    {
                        k::Vpi::Entry enter(context);
                        char name[] = "$after0";
                        s_vpi_systf_data data{};
                        data.type = vpiSysTask;
                        data.tfname = name;
                        data.calltf = &afterNoDelay;
                        EXPECT_NE(vpi_register_systf(&data), nullptr);
                        routines.push_back({name, s::voidType()});
                    }
                    Source source(text);
                    auto compiled = compile(source, routines);
                    ASSERT_TRUE(compiled.success)
                        << text << compiled.diagnostics << compiled.verifyErrors;
                    const auto result = kirimasim::test::runVerified(compiled.design(), context);
                    EXPECT_NE(result.reason, k::EndReason::Error) << result.error;
                    EXPECT_EQ(out.text(), want) << text;
                    ++cells;
                }
    EXPECT_EQ(cells, 48U);
}
}  // namespace
