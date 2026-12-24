// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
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

/// The bits of a variable or net that a port written as an expression is.
struct Selection {
    std::string path;
    std::uint64_t lsb = 0, width = 0;
};

struct Port {
    std::string name, kind, direction, lowKind, low;
    std::optional<TypeSpec> type;
    std::optional<Connection> high;
    std::string interfacePath, modport;
    std::vector<Range> interfaceRanges;
    std::optional<Position> position;
    std::optional<Selection> internal;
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
    std::size_t switches = 0;          // Bidirectional ones, such as `tran`.
    std::optional<std::size_t> graph;  // Row of Design::graphs.
};

/// The declaration of a variable or net. `range` holds the bounds of its only
/// packed dimension.
struct Signal {
    std::optional<Position> position;
    std::optional<Range> range;
    bool inBlock = false;  // Of a procedure or subroutine.
};

/// INTROSPECTION_SPEC 5. Names are relative to the instance.
struct SchematicNode {
    std::string kind, name, definition, direction, value;
    std::optional<Position> position;
    bool incomplete = false;
};
struct SchematicEdge {
    std::size_t from = 0, to = 0;  // Rows of Schematic::nodes.
    std::string fromPin, toPin, signal, select;
    std::uint32_t width = 0;
};
struct Schematic {
    std::string definition;
    std::vector<SchematicNode> nodes;
    std::vector<SchematicEdge> edges;
    std::map<std::string, std::size_t> omitted;
};

struct Design {
    // Preorder. Each parent index precedes all of its children.
    std::vector<Instance> instances;
    std::map<std::string, Signal, std::less<>> signals;  // By path, when asked for.
    // Each different one once, when asked for.
    std::optional<std::vector<Schematic>> graphs;
};

void renderSchematic(const Schematic& graph, std::string& output);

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
