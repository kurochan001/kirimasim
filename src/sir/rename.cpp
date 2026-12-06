// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/sir/rename.h"

#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::sir {
namespace {

bool inHierarchy(InstanceKind kind) {
    return kind == InstanceKind::Module || kind == InstanceKind::Program;
}

bool inSubtree(std::string_view name, std::string_view top) {
    return name.starts_with(top) && (name.size() == top.size() || name[top.size()] == '.');
}

struct Renamer {
    std::string_view top;
    std::string_view root;

    [[nodiscard]] bool inSubtree(std::string_view name) const { return sir::inSubtree(name, top); }
    void operator()(std::string& name) const {
        if (inSubtree(name)) name.replace(0, top.size(), root);
    }
    void body(std::vector<BasicBlock>& blocks) const {
        for (auto& block : blocks)
            for (auto& in : block.instrs)
                for (auto& operand : in.operands)
                    if (operand.kind == Operand::Kind::Name) (*this)(operand.text);
    }
};

}  // namespace

std::string renamed(std::string_view name, std::string_view top, std::string_view root) {
    if (!inSubtree(name, top)) return std::string(name);
    return std::string(root) + std::string(name.substr(top.size()));
}

std::string topPath(const Design& design) {
    const Instance* top = nullptr;
    for (const auto& row : design.instances) {
        if (row.parent != kNone || !inHierarchy(row.kind)) continue;
        if (top != nullptr) return {};
        top = &row;
    }
    return top == nullptr ? std::string() : top->scopeName;
}

std::string renameRoot(Design& design, std::string_view root) {
    if (root.empty()) return "the root of the names is empty";
    const std::string top = topPath(design);
    if (top.empty()) return "the design has no single top whose names can be renamed";
    if (top == root) return {};
    const Renamer rename{top, root};
    // A package's and $unit's rows keep their names, which are not paths and
    // can be the top's (SIR_SPEC.md 5.14).
    for (auto& row : design.instances)
        if (inHierarchy(row.kind)) rename(row.scopeName);
    for (auto& slot : design.slots)
        rename(slot.name);
    for (auto& entry : design.names)
        rename(entry.path);
    for (auto& process : design.processes) {
        rename(process.name);
        rename.body(process.blocks);
    }
    for (auto& sub : design.subroutines) {
        rename(sub.name);
        // An export of a package has the package's name as its scope.
        if (sub.instance.index() < design.instances.size() &&
            inHierarchy(design.instances[sub.instance.index()].kind))
            rename(sub.dpiScope);
        rename.body(sub.blocks);
    }
    for (auto& gate : design.gateDelays)
        rename(gate.name);
    for (auto& scope : design.dumpScopes)
        rename(scope.path);
    // An object of the subtree is in a scope of it; one of a package, named
    // `<package>::<name>`, keeps its scope, the package's bare name.
    for (auto& object : design.foreignObjects) {
        if (!rename.inSubtree(object.name)) continue;
        rename(object.name);
        rename(object.scope);
    }
    return {};
}

}  // namespace kirimasim::sir
