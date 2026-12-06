// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/embed/generate.h"

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "entry_abi_text.h"
#include "kirimasim/embed/entry_abi.h"
#include "kirimasim/sir/timescale.h"

// The generated entries are mechanical (CLAUDE.md, "Decide meaning in one
// place"): they collect their arguments into arrays and call the internal
// entries of entry_abi.h, where the values are converted and the calling
// rules are kept.

namespace kirimasim::embed {
namespace {

bool identifierStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool identifierPart(char c) { return identifierStart(c) || (c >= '0' && c <= '9'); }

/// A name that is safe inside a C comment and a C identifier.
std::string plain(std::string_view name) {
    std::string out;
    for (const char c : name)
        out += identifierPart(c) ? c : '_';
    return out;
}

/// A C string literal of `text`, every byte that is not plain printed in
/// octal.
std::string literal(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7F && c != '"' && c != '\\' && c != '?') {
            out += c;
        } else {
            out += '\\';
            out += static_cast<char>('0' + ((u >> 6) & 7));
            out += static_cast<char>('0' + ((u >> 3) & 7));
            out += static_cast<char>('0' + (u & 7));
        }
    }
    return out + "\"";
}

/// The C type of a parameter of the eval entry.
std::string parameterType(const PortShape& p) {
    if (p.scalar) {
        const std::string type = p.fourState ? "svLogic" : "svBit";
        return p.output ? type + "*" : type;
    }
    const std::string type = p.fourState ? "svLogicVecVal*" : "svBitVecVal*";
    return p.output ? type : "const " + type;
}

/// The ports in the order of the entries: the inputs, then the outputs.
std::vector<const PortShape*> ordered(std::span<const PortShape> ports) {
    std::vector<const PortShape*> list;
    for (const bool output : {false, true})
        for (const auto& p : ports)
            if (p.output == output) list.push_back(&p);
    return list;
}

/// The parameter list of the eval entry after `void* m, long long t`.
std::string evalParameters(std::span<const PortShape> ports) {
    std::string out;
    std::size_t index = 0;
    for (const auto* p : ordered(ports)) {
        out += ",\n    " + parameterType(*p) + " " + (p->output ? "o" : "i") +
               std::to_string(index++) + "_" + plain(p->name);
    }
    out += ",\n    svBitVecVal* now,\n    svBitVecVal* after_nba";
    return out;
}

std::string prototypes(std::string_view name, std::span<const PortShape> ports) {
    const std::string p = "km_" + std::string(name);
    return "int " + p + "_abi(void);\n" + "void* " + p + "_create(const char* scope);\n" + "int " +
           p + "_eval(\n    void* m,\n    long long t" + evalParameters(ports) + ");\n" + "void " +
           p + "_finish(void* m);\n" + "void " + p + "_destroy(void* m);\n";
}

/// The packed type that the wrapper gives a port or a parameter: `logic`
/// or `bit`, signed or not, a scalar or a vector of `width` bits.
std::string packedType(bool fourState, bool isSigned, std::uint32_t width, bool scalar) {
    std::string out = fourState ? "logic" : "bit";
    if (isSigned) out += " signed";
    if (!scalar) out += " [" + std::to_string(width - 1) + ":0]";
    return out;
}

/// `bits` as `digits` hexadecimal digits.
std::string hex(std::uint64_t bits, int digits) {
    std::string out(static_cast<std::size_t>(digits), '0');
    for (int i = digits; i-- > 0; bits >>= 4)
        out[static_cast<std::size_t>(i)] = "0123456789abcdef"[bits & 15];
    return out;
}

/// `text` inside a format string, where a `%` begins a conversion.
std::string formatText(std::string_view text) {
    std::string out;
    for (const char c : text)
        out += c == '%' ? std::string("%%") : std::string(1, c);
    return out;
}

/// A literal of the value that elaboration gave a parameter, keeping every
/// bit: `<width>'b...` with x and z, a real from its bits, a string.
std::string valueLiteral(const ParameterShape& p) {
    switch (p.kind) {
        case ParameterShape::Kind::Integral:
            return std::to_string(p.width) + "'" + (p.isSigned ? "s" : "") + "b" + p.value;
        case ParameterShape::Kind::Real: return "$bitstoreal(64'h" + hex(p.realBits, 16) + ")";
        case ParameterShape::Kind::ShortReal:
            return "$bitstoshortreal(32'h" + hex(p.realBits, 8) + ")";
        case ParameterShape::Kind::String:
            return p.typeFromValue ? "string'(" + literal(p.value) + ")" : literal(p.value);
    }
    return {};
}

/// A parameter's declaration in the wrapper's parameter port list.
std::string parameterDeclaration(const ParameterShape& p) {
    std::string type;
    if (p.typeFromValue) {
        // 6.20.2: the type comes from the value, as in the top.
        type = p.kind == ParameterShape::Kind::Integral ? p.signing : "";
    } else {
        switch (p.kind) {
            case ParameterShape::Kind::Integral:
                type = packedType(p.fourState, p.isSigned, p.width, false);
                break;
            case ParameterShape::Kind::Real: type = "real"; break;
            case ParameterShape::Kind::ShortReal: type = "shortreal"; break;
            case ParameterShape::Kind::String: type = "string"; break;
        }
    }
    return "parameter " + (type.empty() ? "" : type + " ") + p.spelling + " = " + valueLiteral(p);
}

/// The elaboration-time check that H gives a parameter the value, and the
/// type when it comes from the value, that the library was made with.
std::string parameterCheck(const ParameterShape& p, std::string_view module) {
    const std::string& n = p.spelling;
    const std::string value = valueLiteral(p);
    std::string same;
    // How the message shows the value: a conversion and its argument.
    std::string conversion;
    std::string argument = value;
    switch (p.kind) {
        case ParameterShape::Kind::Integral:
            same = n + " === " + value;
            // A value of another width or signedness would give the top
            // another type (6.20.2); `(P & 0) - 1` is negative exactly
            // when P is signed, whatever its bits.
            if (p.typeFromValue)
                same = "$bits(" + n + ") == " + std::to_string(p.width) + " && (((" + n +
                       " & 0) - 1) < 0) == 1'b" + (p.isSigned ? "1" : "0") + " && " + same;
            conversion = "%s";
            argument = literal(value);
            break;
        case ParameterShape::Kind::Real:
        case ParameterShape::Kind::ShortReal: {
            const bool real = p.kind == ParameterShape::Kind::Real;
            same = std::string(real ? "$realtobits(" : "$shortrealtobits(") + n +
                   ") === " + (real ? "64'h" + hex(p.realBits, 16) : "32'h" + hex(p.realBits, 8));
            if (p.typeFromValue)
                same = "type(" + n + ") == type(" + (real ? "real" : "shortreal") + ") && " + same;
            conversion = "%g";
            break;
        }
        case ParameterShape::Kind::String:
            same = n + " == " + value;
            if (p.typeFromValue) same = "type(" + n + ") == type(string) && " + same;
            conversion = "\"%s\"";
            break;
    }
    const std::string message =
        formatText(std::string(module) + ": the library was made with " + p.name + " = ") +
        conversion;
    return "  if (" + same + ") begin\n  end else\n    $fatal(1, " + literal(message) + ", " +
           argument + ");\n";
}

/// The bytes of `text` as the elements of a C array, 16 to a line.
std::string bytes(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i % 16 == 0) out += "\n   ";
        out += " " + std::to_string(static_cast<unsigned char>(text[i])) + ",";
    }
    return out;
}

}  // namespace

bool validLibraryName(std::string_view name) {
    if (name.empty() || !identifierStart(name.front())) return false;
    for (const char c : name)
        if (!identifierPart(c)) return false;
    return true;
}

std::string_view entryAbiText() { return kEntryAbiText; }

std::string entryHeader(std::string_view name, std::span<const PortShape> ports) {
    const std::string guard = "KM_" + plain(name) + "_H";
    std::string out = "/* Generated by kirimasim lib-create: the entries of library " +
                      std::string(name) + " (LIB_EXPORT_SPEC.md 5). */\n";
    out += "#ifndef " + guard + "\n#define " + guard + "\n\n#include \"svdpi.h\"\n\n";
    out += "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n";
    // Every library's header names the same states, so that a host can
    // include the headers of several libraries.
    out += "/* The states that km_" + std::string(name) + "_eval returns (rules 6 and 10). */\n";
    out += "#ifndef KM_STATES\n#define KM_STATES\n";
    out += "enum {\n    KM_RUNNING = 0,\n    KM_FINISH = 1,\n    KM_STOP = 2,\n    KM_FATAL = 3,\n"
           "    KM_ENDED = 4\n};\n#endif\n\n";
    out += prototypes(name, ports);
    out += "\n#ifdef __cplusplus\n}\n#endif\n\n#endif\n";
    return out;
}

std::string entrySource(std::string_view name, std::span<const PortShape> ports,
                        std::string_view sir, std::uint64_t seed, bool twoState,
                        std::string_view binding, LinkedModules linked) {
    const auto list = ordered(ports);
    std::size_t inputs = 0;
    for (const auto* p : list)
        inputs += p->output ? 0 : 1;
    const std::size_t outputs = list.size() - inputs;
    std::string out = "/* Generated by kirimasim lib-create: the entries of library " +
                      std::string(name) + " (LIB_EXPORT_SPEC.md 5). */\n";
    out += "#include <stdint.h>\n#include <stdio.h>\n#include \"svdpi.h\"\n\n";
    out += entryAbiText();
    out += "\n/* The saved design (SIR text format 1). */\n";
    out += "static const unsigned char kirima_sir[] = {" + bytes(sir) + "\n    0};\n\n";
    out += "/* What a direct run of the design gives its VM. */\n";
    out += "static const char kirima_binding[] = {" + bytes(binding) + "\n    0};\n\n";
    for (const auto& [held, table] : {std::pair{linked.regular, "kirima_embed_regular_table"},
                                      std::pair{linked.known, "kirima_embed_known_table"}})
        if (held)
            out += "const struct kirima_module_table* " + std::string(table) +
                   "(uint32_t kernel_major, uint32_t kernel_minor);\n";
    if (linked.regular || linked.known) out += '\n';
    out += "static const char* const kirima_names[] = {\n";
    for (const auto* p : list)
        out += "    " + literal(p->path) + ",\n";
    out += "    0};\n";
    out += "static const uint32_t kirima_widths[] = {";
    for (const auto* p : list)
        out += std::to_string(p->width) + ", ";
    out += "0};\n";
    out += "static const uint8_t kirima_flags[] = {";
    for (const auto* p : list) {
        const int flags = (p->output ? KIRIMA_EMBED_PORT_OUTPUT : 0) |
                          (p->fourState ? KIRIMA_EMBED_PORT_FOUR_STATE : 0) |
                          (p->scalar ? KIRIMA_EMBED_PORT_SCALAR : 0);
        out += std::to_string(flags) + ", ";
    }
    out += "0};\n\n";
    const std::string p = "km_" + std::string(name);
    out += "int " + p + "_abi(void) { return 1; }\n\n";
    out += "void* " + p + "_create(const char* scope) {\n";
    out += "    return kirima_embed_create(kirima_sir, sizeof kirima_sir - 1, kirima_binding, "
           "sizeof kirima_binding - 1,\n        " +
           std::string(linked.regular ? "kirima_embed_regular_table" : "0") + ", " +
           std::string(linked.known ? "kirima_embed_known_table" : "0") + ", " +
           std::to_string(list.size()) +
           ", kirima_names, kirima_widths, kirima_flags, scope, UINT64_C(" + std::to_string(seed) +
           "), " + std::to_string(twoState ? KIRIMA_EMBED_TWO_STATE : 0) + ",\n";
    // M writes through C's streams of the host's process (LIB_EXPORT_SPEC.md 4, rule 9).
    // kirimasim: banned-ok generated text for the library, not kirimasim's own output
    out += "        stdout, stderr);\n}\n\n";
    out += "int " + p + "_eval(\n    void* m,\n    long long t" + evalParameters(ports) + ") {\n";
    // C has no array of zero elements: an empty group holds one null.
    out += "    const void* in[" + std::to_string(inputs == 0 ? 1 : inputs) + "] = {";
    std::size_t index = 0;
    for (const auto* q : list) {
        if (q->output) continue;
        const std::string arg = "i" + std::to_string(index++) + "_" + plain(q->name);
        out += (q->scalar ? "&" : "") + arg + ", ";
    }
    if (inputs == 0) out += '0';
    out += "};\n    void* out[" + std::to_string(outputs == 0 ? 1 : outputs) + "] = {";
    for (const auto* q : list) {
        if (!q->output) continue;
        out += "o" + std::to_string(index++) + "_" + plain(q->name) + ", ";
    }
    if (outputs == 0) out += '0';
    out += "};\n";
    out += "    return kirima_embed_eval(m, (int64_t)t, in, out, now, after_nba);\n}\n\n";
    out += "void " + p + "_finish(void* m) { kirima_embed_finish(m); }\n\n";
    out += "void " + p + "_destroy(void* m) { kirima_embed_destroy(m); }\n";
    return out;
}

std::string wrapperSource(std::string_view name, const WrapperShape& wrapper,
                          std::span<const PortShape> ports) {
    const auto list = ordered(ports);
    const auto spelled = [](const PortShape& q) {
        return q.spelling.empty() ? q.name : q.spelling;
    };
    // The wrapper's own names begin with a prefix that no port or parameter
    // of the top begins with.
    std::string prefix = "km_";
    for (int k = 1;; ++k) {
        bool taken = false;
        for (const auto& q : ports)
            taken = taken || q.name.starts_with(prefix);
        for (const auto& q : wrapper.parameters)
            taken = taken || q.name.starts_with(prefix);
        if (!taken) break;
        prefix = "km" + std::to_string(k) + "_";
    }
    const std::string p = "km_" + std::string(name);
    const std::string m = prefix + "m";
    const std::string state = prefix + "state";
    const std::string now = prefix + "now";
    const std::string after = prefix + "after";
    std::size_t outputs = 0;
    for (const auto* q : list)
        outputs += q->output ? 1 : 0;
    const std::string masks = "bit [" + std::to_string(outputs == 0 ? 0 : outputs - 1) + ":0]";

    std::string out = "// Generated by kirimasim lib-create: the wrapper of library " +
                      std::string(name) + " (LIB_EXPORT_SPEC.md 3).\n";
    out += "module " + wrapper.module;
    if (!wrapper.parameters.empty()) {
        out += " #(";
        for (std::size_t i = 0; i < wrapper.parameters.size(); ++i)
            out += std::string(i == 0 ? "\n" : ",\n") + "    " +
                   parameterDeclaration(wrapper.parameters[i]);
        out += "\n)";
    }
    out += " (";
    for (std::size_t i = 0; i < ports.size(); ++i) {
        const auto& q = ports[i];
        out += std::string(i == 0 ? "\n" : ",\n") + "    " + (q.output ? "output " : "input ") +
               packedType(q.fourState, q.isSigned, q.width, q.scalar) + " " + spelled(q);
    }
    out += "\n);\n";
    // A time unit exactly when the top has one, so that W joins H's design
    // when the top would (3.14.2.3).
    if (wrapper.timeUnit) {
        const std::string unit = sir::timeExponentText(wrapper.precision);
        out += "  timeunit " + unit + ";\n  timeprecision " + unit + ";\n";
    }
    if (!wrapper.parameters.empty()) {
        out += "\n  // The values the library was made with.\n";
        for (const auto& q : wrapper.parameters)
            out += parameterCheck(q, wrapper.module);
    }
    if (!wrapper.undeclared.empty()) {
        out += "\n  // Not declared, so that H cannot set them:";
        for (std::size_t i = 0; i < wrapper.undeclared.size(); ++i)
            out += (i == 0 ? " " : ", ") + wrapper.undeclared[i];
        out += ".\n";
    }

    out += "\n  import \"DPI-C\" function int " + p + "_abi();\n";
    out += "  import \"DPI-C\" function chandle " + p + "_create(input string scope);\n";
    out += "  import \"DPI-C\" function int " + p + "_eval(\n      input chandle m,\n" +
           "      input longint t";
    std::size_t index = 0;
    for (const auto* q : list)
        out += ",\n      " + std::string(q->output ? "output " : "input ") +
               packedType(q->fourState, false, q->width, q->scalar) + " a" +
               std::to_string(index++);
    out += ",\n      output " + masks + " now,\n      output " + masks + " after_nba);\n";
    out += "  import \"DPI-C\" function void " + p + "_finish(input chandle m);\n";
    out += "  import \"DPI-C\" function void " + p + "_destroy(input chandle m);\n\n";

    out +=
        "  chandle " + m + ";\n  int " + state + ";\n  " + masks + " " + now + ", " + after + ";\n";
    index = 0;
    for (const auto* q : list)
        if (q->output)
            out += "  " + packedType(q->fourState, false, q->width, q->scalar) + " " + prefix +
                   "o" + std::to_string(index++) + ";\n";

    // The one process that calls M (rule 2): it makes its first call when
    // it starts at time 0, and one each time an input changes. It does not
    // wait for a variable that an initial block sets, as no order is
    // implied between initial and always procedures (9.2). %m outside a
    // named block is W's name (rule 1).
    std::string inputs;
    for (const auto* q : list)
        if (!q->output) inputs += (inputs.empty() ? "" : ", ") + spelled(*q);
    out += "\n  " + std::string(inputs.empty() ? "initial" : "always") + " begin\n";
    out += "    if (" + m + " == null) begin\n";
    out += "      if (" + p + "_abi() != 1)\n";
    out += "        $fatal(1, \"%m: the entries of library " + std::string(name) +
           " have version %0d; this wrapper needs 1\", " + p + "_abi());\n";
    out += "      " + m + " = " + p + "_create($sformatf(\"%m\"));\n";
    out += "      if (" + m + " == null) $fatal(1, \"%m: library " + std::string(name) +
           " could not create its model\");\n";
    out += "    end\n";
    out += "    " + state + " = " + p + "_eval(" + m + ", $time";
    index = 0;
    for (const auto* q : list)
        out += ", " + (q->output ? prefix + "o" + std::to_string(index++) : spelled(*q));
    out += ", " + now + ", " + after + ");\n";
    // Rule 4: the group *now* with blocking assignments, the group *after
    // NBA* with nonblocking ones.
    index = 0;
    for (const auto* q : list) {
        if (!q->output) continue;
        const std::string bit = std::to_string(index);
        const std::string value = prefix + "o" + std::to_string(index++);
        for (const auto& [mask, assign] : {std::pair{now, " = "}, std::pair{after, " <= "}})
            out.append("    if (")
                .append(mask)
                .append("[")
                .append(bit)
                .append("]) ")
                .append(spelled(*q))
                .append(assign)
                .append(value)
                .append(";\n");
    }
    // Rule 6: the ends that M reports.
    out += "    case (" + state + ")\n      1: $finish;\n      2: $stop;\n";
    out += "      3: $fatal(1, \"%m: the model of library " + std::string(name) +
           " ended with an error\");\n      default: ;\n    endcase\n";
    if (!inputs.empty()) out += "    @(" + inputs + ");\n";
    out += "  end\n";

    // Rule 10.
    out += "\n  final\n    if (" + m + " != null) begin\n      " + p + "_finish(" + m +
           ");\n      " + p + "_destroy(" + m + ");\n    end\nendmodule\n";
    return out;
}

}  // namespace kirimasim::embed
