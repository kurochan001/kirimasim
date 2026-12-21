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
