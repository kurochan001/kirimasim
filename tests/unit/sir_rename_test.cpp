// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// The root of a design's names (LIB_EXPORT_SPEC.md 4, rule 8; SIR_SPEC.md
// 5.14): every table that holds a name of the top's subtree, and what is left
// as it is.

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/sir/design.h"
#include "kirimasim/sir/rename.h"

namespace kirimasim::sir {
namespace {

Instance row(std::string name, InstanceId parent, InstanceKind kind) {
    Instance r;
    r.scopeName = std::move(name);
    r.parent = parent;
    r.kind = kind;
    return r;
}

Slot slot(std::string name) {
    Slot s;
    s.name = std::move(name);
    return s;
}

Subroutine subroutine(std::string name, InstanceId instance, std::string dpiScope) {
    Subroutine s;
    s.name = std::move(name);
    s.instance = instance;
    s.dpiScope = std::move(dpiScope);
    return s;
}

/// A top `top` with a child `top.u`, a package that has the top's name, and
/// $unit; the names of each table, in the subtree and out of it.
Design design() {
    Design d;
    d.instances = {row("top", InstanceId{kNone}, InstanceKind::Module),
                   row("top.u", InstanceId{0}, InstanceKind::Module),
                   row("top", InstanceId{kNone}, InstanceKind::Package),
                   row("$unit", InstanceId{kNone}, InstanceKind::Unit)};
    d.slots = {slot("top.a"), slot("top.u.b"), slot("top::p"), slot("topx.c")};
    d.names = {{"top.a", SlotId{0}}, {"top::p", SlotId{2}}};
    Process process;
    process.name = "top.initial0";
    BasicBlock block;
    Instr in;
    in.operands = {Operand::name("top.u"), Operand::str("top.u"), Operand::name("top::f"),
                   Operand::name("topx"), Operand::name("top")};
    block.instrs.push_back(in);
    process.blocks.push_back(block);
    d.processes.push_back(process);
    d.subroutines = {subroutine("top.work", InstanceId{0}, "top"),
                     subroutine("top::f", InstanceId{2}, "top")};
    d.subroutines[0].blocks.push_back(block);
    GateDelay gate;
    gate.name = "top.u.g1";
    d.gateDelays.push_back(gate);
    DumpScope scope;
    scope.name = "top";
    scope.path = "top";
    d.dumpScopes.push_back(scope);
    scope.name = "u";
    scope.path = "top.u";
    d.dumpScopes.push_back(scope);
    ForeignObject object;
    object.name = "top.a";
    object.scope = "top";
    d.foreignObjects.push_back(object);
    object.name = "top::p";
    object.scope = "top";
    d.foreignObjects.push_back(object);
    ModelObject row;
    row.type = 21;
    row.declared = "top.u.g1";
    row.name = "g1";
    d.objectModel.push_back(row);
    row.declared = "top::p";
    d.objectModel.push_back(row);
    row.declared.clear();
    d.objectModel.push_back(row);
    return d;
}

TEST(SirRename, EveryNameOfTheSubtreeTakesTheRoot) {
    Design d = design();
    ASSERT_EQ(topPath(d), "top");
    ASSERT_EQ(renameRoot(d, "tb.\\u%d "), "");
    const std::string root = "tb.\\u%d ";
    EXPECT_EQ(d.instances[0].scopeName, root);
    EXPECT_EQ(d.instances[1].scopeName, root + ".u");
    EXPECT_EQ(d.slots[0].name, root + ".a");
    EXPECT_EQ(d.slots[1].name, root + ".u.b");
    EXPECT_EQ(d.names[0].path, root + ".a");
    EXPECT_EQ(d.processes[0].name, root + ".initial0");
    const auto& ops = d.processes[0].blocks[0].instrs[0].operands;
    EXPECT_EQ(ops[0].text, root + ".u");
    EXPECT_EQ(ops[4].text, root);
    EXPECT_EQ(d.subroutines[0].name, root + ".work");
    EXPECT_EQ(d.subroutines[0].dpiScope, root);
    EXPECT_EQ(d.subroutines[0].blocks[0].instrs[0].operands[0].text, root + ".u");
    EXPECT_EQ(d.gateDelays[0].name, root + ".u.g1");
    EXPECT_EQ(d.dumpScopes[0].path, root);
    EXPECT_EQ(d.dumpScopes[1].path, root + ".u");
    EXPECT_EQ(d.foreignObjects[0].name, root + ".a");
    EXPECT_EQ(d.foreignObjects[0].scope, root);
    EXPECT_EQ(d.objectModel[0].declared, root + ".u.g1");
    EXPECT_EQ(d.objectModel[0].name, "g1");
}

TEST(SirRename, PackagesTextsAndOtherNamesStay) {
    Design d = design();
    ASSERT_EQ(renameRoot(d, "tb.u"), "");
    // A package with the top's name, and $unit.
    EXPECT_EQ(d.instances[2].scopeName, "top");
    EXPECT_EQ(d.instances[3].scopeName, "$unit");
    // What is declared in the package, by its name or as its scope.
    EXPECT_EQ(d.slots[2].name, "top::p");
    EXPECT_EQ(d.names[1].path, "top::p");
    EXPECT_EQ(d.subroutines[1].name, "top::f");
    EXPECT_EQ(d.subroutines[1].dpiScope, "top");
    EXPECT_EQ(d.foreignObjects[1].name, "top::p");
    EXPECT_EQ(d.foreignObjects[1].scope, "top");
    EXPECT_EQ(d.objectModel[1].declared, "top::p");
    EXPECT_EQ(d.objectModel[2].declared, "");
    // A name that only begins with the top's characters.
    EXPECT_EQ(d.slots[3].name, "topx.c");
    const auto& ops = d.processes[0].blocks[0].instrs[0].operands;
    EXPECT_EQ(ops[3].text, "topx");
    EXPECT_EQ(ops[2].text, "top::f");
    // A text is the user's, even when it reads as a name.
    EXPECT_EQ(ops[1].text, "top.u");
    // A VCD writes the scopes' own names.
    EXPECT_EQ(d.dumpScopes[0].name, "top");
}

TEST(SirRename, TheTopsOwnNameChangesNothing) {
    Design d = design();
    ASSERT_EQ(renameRoot(d, "top"), "");
    EXPECT_EQ(d.slots[1].name, "top.u.b");
    EXPECT_EQ(d.processes[0].blocks[0].instrs[0].operands[0].text, "top.u");
}

TEST(SirRename, ADesignNeedsOneTopAndARoot) {
    Design d = design();
    EXPECT_NE(renameRoot(d, ""), "");
    d.instances.push_back(row("other", InstanceId{kNone}, InstanceKind::Program));
    EXPECT_EQ(topPath(d), "");
    EXPECT_NE(renameRoot(d, "tb.u"), "");
    // Nothing changes when there is an error.
    EXPECT_EQ(d.slots[0].name, "top.a");
    Design none;
    EXPECT_NE(renameRoot(none, "tb.u"), "");
}

TEST(SirRename, OneNameAtATime) {
    EXPECT_EQ(renamed("top", "top", "tb.u"), "tb.u");
    EXPECT_EQ(renamed("top.x.y", "top", "tb.u"), "tb.u.x.y");
    EXPECT_EQ(renamed("topx.y", "top", "tb.u"), "topx.y");
    EXPECT_EQ(renamed("top::y", "top", "tb.u"), "top::y");
    EXPECT_EQ(renamed("tb.top", "top", "tb.u"), "tb.top");
}

}  // namespace
}  // namespace kirimasim::sir
