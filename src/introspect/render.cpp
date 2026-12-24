// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/introspect/design.h"

#include <algorithm>
#include <limits>
#include <set>

#include "../json_string.h"

namespace kirimasim::introspect {
namespace {

void emitRanges(std::string& output, const std::vector<Range>& ranges) {
    output += '[';
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        if (i) output += ',';
        output += R"({"left":)" + std::to_string(ranges[i].left) + R"(,"right":)" +
                  std::to_string(ranges[i].right) + '}';
    }
    output += ']';
}

void emitType(std::string& output, const TypeSpec& type) {
    output += R"({"text":)";
    appendJsonString(output, type.text);
    if (!type.alias.empty()) {
        output += R"(,"typedef":)";
        appendJsonString(output, type.alias);
    }
    if (type.size) output += R"(,"size":)" + std::to_string(*type.size);
    if (type.signedness) {
        output += R"(,"signed":)";
        output += *type.signedness ? "true" : "false";
    }
    if (type.fourState) {
        output += R"(,"fourState":)";
        output += *type.fourState ? "true" : "false";
    }
    output += R"(,"packed":)";
    emitRanges(output, type.packed);
    output += R"(,"unpacked":)";
    emitRanges(output, type.unpacked);
    output += '}';
}

void emitPosition(std::string& output, std::string_view name, const Position& position) {
    output += R"(,")";
    output += name;
    output += R"(":{"file":)";
    appendJsonString(output, position.file);
    output += R"(,"line":)" + std::to_string(position.line) + R"(,"column":)" +
              std::to_string(position.column) + '}';
}

void emitPort(std::string& output, const Port& port, std::size_t index) {
    output += R"({"index":)" + std::to_string(index) + R"(,"kind":)";
    appendJsonString(output, port.kind);
    if (!port.name.empty()) {
        output += R"(,"name":)";
        appendJsonString(output, port.name);
    }
    if (!port.direction.empty()) {
        output += R"(,"direction":)";
        appendJsonString(output, port.direction);
    }
    if (port.position) emitPosition(output, "location", *port.position);
    if (port.type) {
        if (port.type->size) output += R"(,"size":)" + std::to_string(*port.type->size);
        if (!port.type->packed.empty() ||
            (port.type->unpacked.empty() && port.type->size && *port.type->size > 1))
            output += R"(,"vector":true)";
        else if (port.type->size)
            output += R"(,"vector":false)";
        output += R"(,"type":)";
        emitType(output, *port.type);
    }
    if (!port.low.empty()) {
        output += R"(,"lowConnKind":)";
        appendJsonString(output, port.lowKind);
        output += R"(,"lowConn":)";
        appendJsonString(output, port.low);
    }
    if (port.high) {
        output += R"(,"highConn":{"text":)";
        appendJsonString(output, port.high->text);
        if (!port.high->object.empty()) {
            output += R"(,"object":)";
            appendJsonString(output, port.high->object);
        }
        output += '}';
    }
    if (port.kind == "interface") {
        output += R"(,"interface":{"ranges":)";
        emitRanges(output, port.interfaceRanges);
        if (!port.interfacePath.empty()) {
            output += R"(,"path":)";
            appendJsonString(output, port.interfacePath);
        }
        if (!port.modport.empty()) {
            output += R"(,"modport":)";
            appendJsonString(output, port.modport);
        }
        output += '}';
    }
    if (!port.parts.empty()) {
        output += R"(,"parts":[)";
        for (std::size_t i = 0; i < port.parts.size(); ++i) {
            if (i) output += ',';
            emitPort(output, port.parts[i], i);
        }
        output += ']';
    }
    output += '}';
}

void emit(std::string& output, const Design& design, const Instance& instance,
          std::optional<std::size_t> graph) {
    output += R"({"path":)";
    appendJsonString(output, instance.path);
    if (instance.parent) {
        output += R"(,"parentPath":)";
        appendJsonString(output, design.instances[*instance.parent].path);
    }
    output += R"(,"definition":)";
    appendJsonString(output, instance.definition);
    output += R"(,"kind":)";
    appendJsonString(output, instance.kind);
    if (instance.location) {
        output += R"(,"location":{"file":)";
        appendJsonString(output, instance.location->file);
        output += R"(,"line":)" + std::to_string(instance.location->line) + '}';
    }
    if (instance.position) emitPosition(output, "instanceLocation", *instance.position);
    if (graph) output += R"(,"graph":)" + std::to_string(*graph);
    if (!instance.library.empty()) {
        output += R"(,"library":)";
        appendJsonString(output, instance.library);
    }
    if (!instance.timescale.empty()) {
        output += R"(,"timescale":)";
        appendJsonString(output, instance.timescale);
    }
    if (instance.fromBind || instance.boundAncestor) {
        output += R"(,"bind":)";
        appendJsonString(output, instance.fromBind ? "direct" : "ancestor");
    }
    output += R"(,"ports":[)";
    for (std::size_t index = 0; index < instance.ports.size(); ++index) {
        if (index != 0) output += ',';
        emitPort(output, instance.ports[index], index);
    }
    output += R"(],"parameters":[)";
    bool first = true;
    for (const auto& parameter : instance.parameters) {
        if (!first) output += ',';
        first = false;
        output += R"({"name":)";
        appendJsonString(output, parameter.name);
        output += R"(,"local":)";
        output += parameter.local ? "true" : "false";
        output += R"(,"override":)";
        appendJsonString(output, parameter.origin);
        if (parameter.type) {
            output += R"(,"kind":"type","type":)";
            emitType(output, *parameter.type);
        } else {
            output += R"(,"kind":"value","constType":)";
            appendJsonString(output, parameter.constantKind);
            output += R"(,"value":)";
            if (parameter.constantKind == "integral") {
                output += R"({"bin":)";
                appendJsonString(output, parameter.value);
                if (parameter.knownDecimal) {
                    output += R"(,"dec":)";
                    appendJsonString(output, *parameter.knownDecimal);
                }
                output += '}';
            } else {
                const bool utf8 = appendJsonString(output, parameter.value);
                if (!utf8 && parameter.constantKind == "string") {
                    // Escaping invalid bytes alone aliases them with valid Unicode.
                    constexpr std::string_view hex = "0123456789abcdef";
                    output += R"(,"valueHex":")";
                    for (const unsigned char byte : parameter.value) {
                        output += hex[byte >> 4];
                        output += hex[byte & 15];
                    }
                    output += '"';
                }
            }
        }
        output += '}';
    }
    output += "]}";
}

void textPort(std::string& out, const Port& port, std::size_t index, std::string_view indent) {
    out += indent;
    out += "port " + std::to_string(index) + " ";
    out += port.direction.empty() ? port.kind : port.direction;
    if (!port.name.empty()) out += " " + port.name;
    if (port.type) {
        out += " " + port.type->text;
        if (port.type->size) out += " (" + std::to_string(*port.type->size) + " bits)";
    }
    if (!port.low.empty()) out += " " + port.lowKind + " " + port.low;
    if (port.high) out += " connected to " + port.high->text;
    if (!port.interfacePath.empty()) out += " " + port.interfacePath;
    if (!port.modport.empty()) out += "." + port.modport;
    out += '\n';
    for (std::size_t i = 0; i < port.parts.size(); ++i)
        textPort(out, port.parts[i], i, "    ");
}

void textInstance(std::string& out, const Instance& instance) {
    out += instance.kind + " " + instance.path + " (" + instance.definition + ")";
    if (instance.location)
        out += " " + instance.location->file + ":" + std::to_string(instance.location->line);
    out += '\n';
    for (const auto& p : instance.parameters) {
        out += p.local ? "  localparam " : "  parameter ";
        if (p.type) out += "type ";
        out += p.name + " = ";
        if (p.type)
            out += p.type->text;
        else if (p.constantKind == "string")
            appendJsonString(out, p.value);
        else if (p.knownDecimal)
            out += *p.knownDecimal;
        else if (p.constantKind == "integral")
            out += std::to_string(p.value.size()) + "'b" + p.value;
        else
            out += p.value;
        if (p.origin != "none") out += " (" + p.origin + ")";
        out += '\n';
    }
    for (std::size_t i = 0; i < instance.ports.size(); ++i)
        textPort(out, instance.ports[i], i, "  ");
}

}  // namespace

void renderSchematic(const Schematic& graph, std::string& output) {
    const auto text = [&](std::string_view name, const std::string& value) {
        if (value.empty()) return;
        output += R"(,")";
        output += name;
        output += R"(":)";
        appendJsonString(output, value);
    };
    output += R"({"definition":)";
    appendJsonString(output, graph.definition);
    output += R"(,"nodes":[)";
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        const auto& node = graph.nodes[i];
        output += i ? R"(,{"kind":)" : R"({"kind":)";
        appendJsonString(output, node.kind);
        text("name", node.name);
        text("definition", node.definition);
        text("direction", node.direction);
        text("value", node.value);
        if (node.position) emitPosition(output, "location", *node.position);
        if (node.incomplete) output += R"(,"incomplete":true)";
        output += '}';
    }
    output += R"(],"edges":[)";
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        const auto& edge = graph.edges[i];
        output += i ? R"(,{"from":)" : R"({"from":)";
        output += std::to_string(edge.from) + R"(,"to":)" + std::to_string(edge.to);
        text("fromPin", edge.fromPin);
        text("toPin", edge.toPin);
        text("signal", edge.signal);
        text("select", edge.select);
        if (edge.width) output += R"(,"width":)" + std::to_string(edge.width);
        output += '}';
    }
    output += R"(],"omitted":{)";
    bool first = true;
    for (const auto& [why, count] : graph.omitted) {
        if (!first) output += ',';
        first = false;
        appendJsonString(output, why);
        output += ':' + std::to_string(count);
    }
    output += "}}";
}

std::string renderTo(const Design& design, const Query& query, bool json, Tool tool,
                     const std::function<bool(std::string_view)>& sink) {
    const auto& instances = design.instances;
    // Propagate depth along instance edges. Dots and brackets in escaped
    // identifiers and generate scopes do not add levels.
    std::set<std::string_view> missing(query.paths.begin(), query.paths.end());
    std::vector<std::optional<std::uint64_t>> remaining(instances.size());
    for (std::size_t i = 0; i < instances.size(); ++i) {
        const auto& instance = instances[i];
        const auto parent = instance.parent;
        if ((!parent && query.paths.empty()) || missing.erase(instance.path))
            remaining[i] = query.depth;
        else if (parent) {
            const auto depth = remaining[*parent].value_or(0);
            if (depth == 0) continue;
            remaining[i] = depth == std::numeric_limits<std::uint64_t>::max() ? depth : depth - 1;
        }
    }
    if (!missing.empty()) return "unknown instance " + std::string(*missing.begin());

    // Reuse the buffer for one instance at a time, even for a full hierarchy.
    std::string output;
    if (json) {
        output += R"({"schema":"kirimasim.introspect/1","tool":{"name":"kirimasim","version":)";
        appendJsonString(output, tool.version);
        output += R"(,"slang":)";
        appendJsonString(output, tool.slang);
        output += R"(},"instances":[)";
    }
    // Number the graphs in the order in which the selected instances use them.
    std::vector<std::size_t> graphs;
    const auto number = [&](std::optional<std::size_t> graph) -> std::optional<std::size_t> {
        if (!graph) return std::nullopt;
        const std::size_t row = std::ranges::find(graphs, *graph) - graphs.begin();
        if (row == graphs.size()) graphs.push_back(*graph);
        return row;
    };
    bool first = true;
    for (std::size_t i = 0; i < instances.size(); ++i) {
        if (!remaining[i]) continue;
        if (json) {
            if (!first) output += ',';
            emit(output, design, instances[i], number(instances[i].graph));
            first = false;
        } else
            textInstance(output, instances[i]);
        if (!sink(output)) return "cannot write inspection output";
        output.clear();
    }
    if (json && design.graphs) {
        output += R"(],"graphs":[)";
        for (std::size_t i = 0; i < graphs.size(); ++i) {
            if (i) output += ',';
            renderSchematic((*design.graphs)[graphs[i]], output);
            if (!sink(output)) return "cannot write inspection output";
            output.clear();
        }
    }
    if (json) output += "]}\n";
    if (!output.empty() && !sink(output)) return "cannot write inspection output";
    return {};
}

std::string render(const Design& design, const Query& query, bool json, Tool tool,
                   std::string& output) {
    return renderTo(design, query, json, tool, [&](std::string_view chunk) {
        output += chunk;
        return true;
    });
}

}  // namespace kirimasim::introspect
