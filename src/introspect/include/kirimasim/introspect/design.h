// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::introspect {

/// Owned elaboration data (INTROSPECTION_SPEC 1–3). No compiler objects
/// are needed to select or print instances.
struct Range {
    int left, right;
};

struct TypeSpec {
    std::string text;
    std::string alias;
    std::optional<std::uint64_t> size;
    std::optional<bool> signedness, fourState;
    std::vector<Range> packed, unpacked;
};

struct Connection {
    std::string text;
    std::string object;
};

/// Where a port or an instance is written. The column counts bytes from one.
struct Position {
    std::string file;
    std::size_t line, column;
};

struct Port {
    std::string name, kind, direction, lowKind, low;
    std::optional<TypeSpec> type;
    std::optional<Connection> high;
    std::string interfacePath, modport;
    std::vector<Range> interfaceRanges;
    std::optional<Position> position;
    std::vector<Port> parts;
};

struct Parameter {
    std::string name, path;
    bool local = false;
    std::string origin;
    std::optional<TypeSpec> type;
    std::string constantKind;
    std::string value;
    std::optional<std::string> knownDecimal;
};

struct SourceLocation {
    std::string file;
    std::size_t line;
};

struct Instance {
    std::string path;
    std::string definition;
    std::string kind, library, timescale;
    std::optional<SourceLocation> location;  // of the definition
    std::optional<Position> position;        // of the instance, none on a top
    bool fromBind = false, boundAncestor = false;
    std::optional<std::size_t> parent;
    std::vector<Port> ports;
    std::vector<Parameter> parameters;
};

struct Design {
    // Preorder. Each parent index precedes all of its children.
    std::vector<Instance> instances;
};

struct Query {
    std::vector<std::string> paths;
    std::uint64_t depth = 0;
};

struct Tool {
    std::string_view version, slang;
};

/// Validate all paths first. The sink consumes each chunk before returning
/// and returns false to stop on a write error.
std::string renderTo(const Design& design, const Query& query, bool json, Tool tool,
                     const std::function<bool(std::string_view)>& sink);

/// Append the same output to a string for in-memory readers.
std::string render(const Design& design, const Query& query, bool json, Tool tool,
                   std::string& output);

}  // namespace kirimasim::introspect
