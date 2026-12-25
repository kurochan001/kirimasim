// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/vpi.h"
#include "sv_vpi_user.h"
#include <cstdint>
#include <gtest/gtest.h>
#include <string>
#include <utility>

namespace {
namespace k = kirimasim::kernel;

TEST(VpiSizeNotifications, StringRetainsOldContentsUntilCallbackReturns) {
    k::Context context;
    context.vpi().configure({"unit"}, "unit", -9, true);
    k::Vpi::Entry enter(context);
    auto slot = context.store().add(k::Domain::Handle, 64, 1, k::Init::Zero);
    k::VpiObjectInfo info;
    info.name = "fixture.text";
    info.kind = vpiStringVar;
    info.managed = true;
    info.binding.slot.slot = slot;
    auto text = context.vpi().object(std::move(info));
    context.vpi().beginRuntime();
    int calls = 0;
    s_vpi_value format{};
    format.format = vpiIntVal;
    s_cb_data data{};
    data.reason = cbSizeChange;
    data.obj = text;
    data.value = &format;
    data.user_data = reinterpret_cast<PLI_BYTE8*>(&calls);
    data.cb_rtn = [](p_cb_data cb) -> PLI_INT32 {
        auto& n = *reinterpret_cast<int*>(cb->user_data);
        ++n;
        EXPECT_EQ(cb->value->value.integer, n == 1 ? 4 : 1);
        const char* leaf = vpi_get_str(vpiName, cb->obj);
        s_vpi_value v{};
        v.format = vpiStringVal;
        vpi_get_value(cb->obj, &v);
        EXPECT_STREQ(leaf, "text");
        EXPECT_STREQ(v.value.str, n == 1 ? "" : "same");
        return 0;
    };
    auto watch = vpi_register_cb(&data);
    ASSERT_NE(watch, nullptr);
    const auto assign = [&](const char* value) {
        auto* location = context.store().element(slot, 0);
        location[0] = context.strings().intern(value);
        context.vpi().changed(slot, 0, location);
    };
    assign("four");
    assign("same");
    assign("x");
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(vpi_remove_cb(watch), 1);
    assign("removed");
    EXPECT_EQ(calls, 2);
}

// Annex L entry points see the same objects through the Verilog view.
extern "C" decltype(vpi_get) vpi_get_1364v2005;
extern "C" decltype(vpi_get_str) vpi_get_str_1364v2005;
extern "C" decltype(vpi_iterate) vpi_iterate_1364v2005;
extern "C" decltype(vpi_control) vpi_control_1800v2012;

TEST(VpiIdentity, IntegerNetKeepsNetMembershipInBothEditions) {
    k::Context context;
    k::Vpi::Entry enter(context);
    k::VpiObjectInfo info;
    info.kind = vpiModule;
    info.name = "top";
    auto top = context.vpi().object(info);
    info.scopeName = info.name;
    info.name = "top.count";
    info.kind = vpiIntNet;
    info.binding.net = true;
    auto count = context.vpi().object(info);
    EXPECT_EQ(vpi_get(vpiType, count), vpiIntNet);
    EXPECT_STREQ(vpi_get_str(vpiType, count), "vpiIntNet");
    EXPECT_EQ(vpi_get_1364v2005(vpiType, count), vpiNet);
    EXPECT_STREQ(vpi_get_str_1364v2005(vpiType, count), "vpiNet");
    for (auto it : {vpi_iterate(vpiNet, top), vpi_iterate(vpiIntNet, top),
                    vpi_iterate_1364v2005(vpiNet, top)}) {
        ASSERT_NE(it, nullptr);
        EXPECT_EQ(vpi_scan(it), count);
        EXPECT_EQ(vpi_scan(it), nullptr);
    }
    EXPECT_EQ(vpi_iterate_1364v2005(vpiIntNet, top), nullptr);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
}

TEST(VpiIdentity, InteractiveScopeIsLocalAndSurvivesRejectedRequests) {
    k::Context context, other;
    EXPECT_EQ(context.vpi().interactiveScope(), nullptr);
    k::Vpi::Entry enter(context);
    k::VpiObjectInfo info;
    info.kind = vpiModule;
    info.name = "top";
    auto top = context.vpi().object(info);
    auto foreign = other.vpi().object(info);
    info.kind = vpiGenScope;
    info.name = "top.block";
    auto block = context.vpi().object(info);
    info.kind = vpiReg;
    info.name = "top.x";
    auto reg = context.vpi().object(info);
    EXPECT_EQ(vpi_control(vpiSetInteractiveScope, top), 0);
    EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    EXPECT_EQ(context.vpi().interactiveScope(), nullptr);
    context.vpi().beginRuntime();
    EXPECT_EQ(vpi_control(vpiSetInteractiveScope, top), 1);
    EXPECT_EQ(context.vpi().interactiveScope(), top);
    EXPECT_EQ(vpi_control_1800v2012(vpiSetInteractiveScope, block), 1);
    EXPECT_EQ(context.vpi().interactiveScope(), block);
    for (auto invalid : {reg, foreign, vpiHandle{}}) {
        EXPECT_EQ(vpi_control(vpiSetInteractiveScope, invalid), 0);
        EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
        EXPECT_EQ(context.vpi().interactiveScope(), block);
    }
    EXPECT_EQ(other.vpi().interactiveScope(), nullptr);
}

// 37.39: the condition is a relation of the path's row in the object model.
TEST(VpiTiming, PathConditionDistinguishesAbsentFromGiven) {
    k::Context context;
    k::Vpi::Entry enter(context);
    context.vpi().model(
        [](void*, std::vector<k::VpiModelObject>& rows, std::vector<std::string>&) {
            rows.resize(4);
            rows[0].type = vpiNet;
            rows[0].declared = "top.gate";
            rows[1].type = vpiOperation;
            rows[2].type = rows[3].type = vpiModPath;
            rows[2].links = {{vpiCondition, {0}}};
            rows[3].links = {{vpiCondition, {1}}};
        },
        nullptr, nullptr, nullptr, nullptr);
    k::VpiObjectInfo info;
    info.kind = vpiNet;
    info.name = "top.gate";
    auto gate = context.vpi().object(info);
    k::VpiTimingObject timing;
    timing.info.kind = vpiModPath;
    // The objects of a design are there before the first request.
    const auto always = context.vpi().timingObject(timing);
    timing.ifNone = true;
    const auto fallback = context.vpi().timingObject(timing);
    timing.ifNone = false;
    timing.model = 3;
    const auto compound = context.vpi().timingObject(timing);
    timing.model = 2;
    const auto simple = context.vpi().timingObject(timing);
    for (const auto path : {always, fallback}) {
        EXPECT_EQ(vpi_handle(vpiCondition, path), nullptr);
        EXPECT_EQ(vpi_chk_error(nullptr), 0);
    }
    const auto condition = vpi_handle(vpiCondition, compound);
    ASSERT_NE(condition, nullptr);
    EXPECT_EQ(vpi_get(vpiType, condition), vpiOperation);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
    EXPECT_EQ(vpi_handle(vpiCondition, simple), gate);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
}

TEST(VpiTiming, TypeNamesAreIndependentOfInstanceNames) {
    k::Context context;
    k::Vpi::Entry enter(context);
    for (const auto& [kind, name] :
         {std::pair{vpiWidth, "vpiWidth"}, std::pair{vpiRecrem, "vpiRecrem"},
          std::pair{vpiSetupHold, "vpiSetupHold"}}) {
        k::VpiTimingObject timing;
        timing.info.kind = vpiTchk;
        timing.checkType = kind;
        const auto check = context.vpi().timingObject(std::move(timing));
        ASSERT_NE(check, nullptr);
        EXPECT_EQ(vpi_get(vpiTchkType, check), kind);
        EXPECT_STREQ(vpi_get_str(vpiTchkType, check), name);
        EXPECT_STREQ(vpi_get_str(vpiType, check), "vpiTchk");
        EXPECT_EQ(vpi_chk_error(nullptr), 0);
        EXPECT_EQ(vpi_get_str(vpiName, check), nullptr);
        EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    }
}

TEST(VpiDiagnostics, NestedErrorsDoNotReenterOrOverwriteTheOriginal) {
    k::Context context;
    k::Vpi::Entry enter(context);
    context.vpi().beginRuntime();
    int count = 0;
    s_cb_data data{};
    data.reason = cbPLIError;
    data.user_data = reinterpret_cast<PLI_BYTE8*>(&count);
    data.cb_rtn = [](p_cb_data cb) -> PLI_INT32 {
        ++*reinterpret_cast<int*>(cb->user_data);
        s_vpi_error_info detail{};
        EXPECT_EQ(vpi_chk_error(&detail), vpiError);
        EXPECT_EQ(detail.state, vpiPLI);
        EXPECT_NE(detail.message, nullptr);
        EXPECT_EQ(vpi_handle_by_name(nullptr, nullptr), nullptr);
        return 0;
    };
    auto registration = vpi_register_cb(&data);
    ASSERT_NE(registration, nullptr);
    k::VpiObjectInfo info;
    info.name = "top.sample";
    auto object = context.vpi().object(std::move(info));
    EXPECT_EQ(vpi_get(-1, object), 0);
    EXPECT_EQ(count, 1);
    s_vpi_error_info detail{};
    EXPECT_EQ(vpi_chk_error(&detail), vpiError);
    EXPECT_STREQ(detail.message, "unsupported VPI property");
    EXPECT_EQ(vpi_remove_cb(registration), 1);
    EXPECT_EQ(vpi_get64(vpiObjId, object), -1);
    EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    EXPECT_EQ(count, 1);
}

// Both unpacked dimensions have identical bounds. A dimension's identity
// must survive iteration independently of the numeric bounds it returns.
vpiHandle rows(k::Context& c, bool net, bool up, std::uint32_t width, std::string name) {
    k::VpiObjectInfo info;
    info.name = std::move(name);
    info.scopeName = "top.g";
    info.kind = net ? vpiNetArray : vpiArrayVar;
    info.type = {width, true, false, false};
    info.dimensions = {{-1, 1}, {-1, 1}};
    info.left = -4;
    info.right = info.left + width - 1;
    if (!up) std::swap(info.left, info.right);
    info.binding.isSlot = true;
    info.binding.net = net;
    info.binding.slot = {c.store().add(k::Domain::Four, width, 9, k::Init::Zero), 0, 0, width};
    return c.vpi().object(std::move(info));
}

TEST(VpiIdentity, DeclarationElementAndBits) {
    for (bool net : {false, true}) {
        for (bool up : {false, true}) {
            for (unsigned width : {1U, 31U, 64U, 65U, 127U}) {
                k::Context c;
                k::Vpi::Entry entry(c);
                auto first = rows(c, net, up, width, "top.g.a");
                auto second = rows(c, net, up, width, "top.g.b");
                auto sub = vpi_handle_by_index(first, -1);
                auto word = vpi_handle_by_index(sub, -1);
                EXPECT_EQ(vpi_compare_objects(first, sub), 0);
                EXPECT_EQ(vpi_compare_objects(sub, word), 0);
                EXPECT_EQ(vpi_compare_objects(word, word), 1);
                EXPECT_EQ(vpi_compare_objects(first, second), 0);
                for (int i = -1; i <= 1; ++i) {
                    for (int j = -1; j <= 1; ++j) {
                        auto element = vpi_handle_by_index(vpi_handle_by_index(first, i), j);
                        ASSERT_NE(element, nullptr);
                        auto it = vpi_iterate(vpiBit, element);
                        ASSERT_NE(it, nullptr);
                        for (unsigned n = 0; n < width; ++n) {
                            const int bit = static_cast<int>(up ? n : width - 1 - n) - 4;
                            PLI_INT32 index[] = {i, j, bit};
                            const auto selected = vpi_handle_by_multi_index(first, 3, index);
                            const auto scanned = vpi_scan(it);
                            ASSERT_NE(scanned, nullptr);
                            EXPECT_EQ(vpi_compare_objects(selected, scanned), 1);
                            EXPECT_EQ(vpi_compare_objects(vpi_handle(vpiIndex, selected),
                                                          vpi_handle(vpiIndex, scanned)),
                                      1);
                            EXPECT_EQ(vpi_compare_objects(vpi_handle(vpiParent, selected), element),
                                      1);
                            EXPECT_EQ(vpi_compare_objects(
                                          selected, vpi_handle_by_multi_index(second, 3, index)),
                                      0);
                            index[1] = j == 1 ? -1 : j + 1;
                            EXPECT_EQ(vpi_compare_objects(
                                          selected, vpi_handle_by_multi_index(first, 3, index)),
                                      0);
                            if (width > 1) {
                                EXPECT_EQ(vpi_compare_objects(selected, element), 0);
                                auto neighbour =
                                    vpi_handle_by_index(element, bit == -4 ? -3 : bit - 1);
                                EXPECT_EQ(vpi_compare_objects(selected, neighbour), 0);
                            }
                        }
                        EXPECT_EQ(vpi_scan(it), nullptr);
                    }
                }
            }
        }
    }
}

TEST(VpiIdentity, UnpackedMembersAndPackedSelections) {
    for (bool net : {false, true}) {
        for (bool up : {false, true}) {
            k::Context context;
            k::Vpi::Entry enter(context);
            auto array = rows(context, net, up, 9, "top.g.table");
            EXPECT_EQ(vpi_get(vpiArrayMember, array), 0);
            EXPECT_EQ(vpi_get(vpiIsMemory, array), 0);
            auto entries = vpi_iterate(net ? vpiNet : vpiReg, array);
            for (int outer = -1; outer <= 1; ++outer) {
                for (int inner = -1; inner <= 1; ++inner) {
                    auto member = vpi_scan(entries);
                    ASSERT_NE(member, nullptr);
                    EXPECT_EQ(vpi_get(vpiArrayMember, member), 1);
                    EXPECT_EQ(vpi_handle(vpiParent, member), array);
                    auto bit = vpi_handle_by_index(member, 3);
                    ASSERT_NE(bit, nullptr);
                    EXPECT_EQ(vpi_handle(vpiParent, bit), member);
                    EXPECT_EQ(vpi_get(vpiConstantSelect, bit), 1);
                    auto indices = vpi_iterate(vpiIndex, bit);
                    for (const auto expected : {3, inner, outer}) {
                        auto index = vpi_scan(indices);
                        ASSERT_NE(index, nullptr);
                        s_vpi_value value{};
                        value.format = vpiIntVal;
                        vpi_get_value(index, &value);
                        EXPECT_EQ(value.value.integer, expected);
                    }
                    EXPECT_EQ(vpi_scan(indices), nullptr);
                }
            }
            EXPECT_EQ(vpi_scan(entries), nullptr);
        }
    }
}

TEST(VpiIdentity, RangeOwnerDimensionAndRelation) {
    k::Context c;
    k::Vpi::Entry entry(c);
    auto first = rows(c, false, true, 17, "top.g.a");
    auto second = rows(c, false, true, 17, "top.g.b");
    auto it = vpi_iterate(vpiRange, first);
    auto begin = vpi_scan(it);
    auto end = vpi_scan(it);
    auto again = vpi_scan(vpi_iterate(vpiRange, first));
    auto other = vpi_scan(vpi_iterate(vpiRange, second));
    EXPECT_EQ(vpi_compare_objects(begin, again), 1);
    EXPECT_EQ(vpi_compare_objects(begin, end), 0);
    EXPECT_EQ(vpi_compare_objects(begin, other), 0);
    for (const int relation : {vpiLeftRange, vpiRightRange}) {
        auto bound = vpi_handle(relation, begin);
        EXPECT_EQ(vpi_compare_objects(bound, vpi_handle(relation, again)), 1);
        EXPECT_EQ(vpi_compare_objects(bound, vpi_handle(relation, end)), 0);
        EXPECT_EQ(vpi_compare_objects(bound, vpi_handle(relation, other)), 0);
    }
    EXPECT_EQ(
        vpi_compare_objects(vpi_handle(vpiLeftRange, begin), vpi_handle(vpiRightRange, again)), 0);
}

TEST(VpiIdentity, AHostSelectionMustFitItsStorage) {
    k::Context c;
    k::Vpi::Entry entry(c);
    k::VpiObjectInfo info;
    info.type = {2, true, false, false};
    info.binding.isSlot = true;
    const auto slot = c.store().add(k::Domain::Four, 17, 2, k::Init::Zero);
    for (unsigned offset : {15U, 16U, 17U, 18U}) {
        for (unsigned element : {0U, 1U, 2U}) {
            info.binding.slot = {slot, element, offset, 2};
            auto selected = c.vpi().object(info);
            EXPECT_EQ(vpi_compare_objects(selected, selected), element < 2 && offset <= 15);
            EXPECT_EQ(vpi_chk_error(nullptr), 0);
        }
    }
}

TEST(VpiIdentity, ErrorsAndEnclosingScopes) {
    k::Context c, other;
    auto foreign = rows(other, true, false, 17, "top.g.a");
    k::Vpi::Entry entry(c);
    k::VpiObjectInfo info;
    info.kind = vpiModule;
    info.name = "top";
    auto top = c.vpi().object(info);
    info.kind = vpiGenScope;
    info.name = "top.g";
    info.scopeName = "top";
    c.vpi().object(info);
    auto first = rows(c, true, false, 17, "top.g.a");
    EXPECT_EQ(vpi_handle(vpiModule, top), nullptr);
    EXPECT_EQ(vpi_compare_objects(top, vpi_handle(vpiModule, first)), 1);
    EXPECT_EQ(vpi_compare_objects(first, foreign), 0);
    EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    EXPECT_EQ(vpi_compare_objects(nullptr, nullptr), 0);
    EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    auto iter = vpi_iterate(vpiRange, first);
    EXPECT_EQ(vpi_compare_objects(iter, iter), 1);
    ASSERT_EQ(vpi_release_handle(iter), 1);
    EXPECT_EQ(vpi_compare_objects(iter, iter), 0);
    EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    PLI_INT32 indices[] = {0, 0, -3, 0};
    EXPECT_EQ(vpi_handle_by_multi_index(first, -1, indices), nullptr);
    EXPECT_EQ(vpi_handle_by_multi_index(first, 0, indices), nullptr);
    EXPECT_EQ(vpi_handle_by_multi_index(first, 1, nullptr), nullptr);
    EXPECT_EQ(vpi_handle_by_multi_index(first, 4, indices), nullptr);
    for (unsigned i = 0; i < 3; ++i) {
        const auto saved = indices[i];
        indices[i] = 13;
        EXPECT_EQ(vpi_handle_by_multi_index(first, 3, indices), nullptr);
        indices[i] = saved;
    }
}
}  // namespace
