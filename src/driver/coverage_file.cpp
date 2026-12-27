// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_file.h"
#include "../json_string.h"
#include "kirimasim/analysis/tables.h"
#include "kirimasim/sir/text_v1.h"
#include "result.h"
#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>

namespace kirimasim::driver {
namespace {
std::string sha256Hex(std::string_view bytes) {
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    const auto digest = analysis::contentDigest(bytes);
    result.reserve(2 * digest.size());
    for (const auto byte : digest) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

std::string quotedText(std::string_view value) {
    std::string result;
    appendJsonString(result, value);
    return result;
}

// The source table is positional. Keep an empty entry when the name
// cannot be expressed beneath the root, even through a symbolic link.
std::string coverageSource(const CoveragePaths& paths, const std::string& name) {
    if (name.empty() || name.find('\0') != std::string::npos || paths.workingDirectory.empty())
        return {};
    const auto& root = paths.root.empty() ? paths.workingDirectory : paths.root;
    std::error_code ec;
    // A saved design or a `line directive can name a file that is absent.
    const auto file = std::filesystem::weakly_canonical(paths.workingDirectory / name, ec);
    if (ec) return {};
    const auto relative = file.lexically_relative(root);
    if (relative.empty() || relative == "." || *relative.begin() == "..") return {};
    return relative.generic_string();
}

template <typename T, std::size_t N>
void writeIndices(std::ostream& out, const std::array<T, N>& indices) {
    out << '[';
    for (std::size_t i = 0; i < N; ++i) {
        if (i) out << ',';
        out << indices[i];
    }
    out << ']';
}
void writeCode(std::ostream& out, const sir::Design& design,
               std::span<const std::uint64_t> counts) {
    const auto strings = [&](const auto& values) {
        out << '[';
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) out << ',';
            out << quotedText(values[i]);
        }
        out << ']';
    };
    out << ",\"code\":{\"definitions\":\""
        << (design.codeKinds.back() == "assertion"    ? "code-5"
            : design.codeKinds.back() == "fsm"        ? "code-4"
            : design.codeKinds.back() == "expression" ? "code-3"
            : design.codeKinds.back() == "toggle"     ? "code-2"
                                                      : "code-1")
        << "\",\"kinds\":";
    strings(design.codeKinds);
    out << ",\"scopes\":";
    strings(design.codeScopes);
    for (const bool measured : {true, false}) {
        out << (measured ? ",\"points\":[" : ",\"unmeasured\":[");
        bool first = true;
        for (std::size_t i = 0; i < design.codePoints.size(); ++i) {
            const auto& p = design.codePoints[i];
            if (p.reason.empty() != measured) continue;
            if (!first) out << ',';
            first = false;
            out << "{\"kind\":" << quotedText(p.kind) << ",\"instance\":" << quotedText(p.instance)
                << ",\"source\":";
            writeIndices(out, std::array{p.loc.file, p.loc.line, p.loc.column});
            out << ",\"ordinal\":" << p.ordinal << ",\"arm\":" << quotedText(p.arm);
            if (measured)
                out << ",\"count\":" << counts[i];
            else
                out << ",\"reason\":" << quotedText(p.reason);
            out << '}';
        }
        out << ']';
    }
    out << '}';
}
}  // namespace

std::string writeCoverage(const std::string& path, const CoveragePaths& paths,
                          const sir::VerifiedDesign& design, const kernel::Coverage& coverage,
                          std::span<const kernel::CoverResult> covers, RunResult& report) {
    const auto text = sir::print1WithSourceOrdinals(design);
    if (!text) return "cannot fingerprint the coverage design";
    struct Instance {
        kernel::Coverage::Handle handle;
        kernel::Coverage::View view;
        double percentage;
    };
    std::vector<Instance> instances;
    for (kernel::Coverage::Handle handle = 1; handle <= coverage.size(); ++handle) {
        const auto view = coverage.describe(handle);
        const auto score = coverage.groupScore(handle);
        if (!view || !score) return "cannot enumerate functional coverage instance";
        instances.push_back({handle, *view, *score});
    }
    std::ranges::sort(instances, {}, [](const Instance& row) { return row.view.id; });

    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10)
        << "{\"schema\":\"kirimasim.coverage/1\",\"definitions\":\"functional-1\",\"design\":\""
        << sha256Hex(*text) << "\",\"sources\":[";
    const auto& sources = design.design().sources;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (i) out << ',';
        out << quotedText(coverageSource(paths, sources[i]));
    }
    out << "],\"instances\":[";
    for (std::size_t i = 0; i < instances.size(); ++i) {
        const auto& [handle, instance, score] = instances[i];
        if (i) out << ',';
        out << "{\"id\":";
        writeIndices(out, instance.id);
        out << ",\"type\":" << quotedText(instance.name) << ",\"items\":"
            << std::ranges::count(instance.items, true, &kernel::CoverageItem::counted)
            << ",\"percentage\":" << score;
        if (!instance.weight) out << ",\"weight\":0";
        // Options that only shape reports, when they are not the defaults
        // (19.7): a name that the design gives, the goal and the comment.
        const auto& group = instance.options[0];
        if (!group.name.empty()) out << ",\"name\":" << quotedText(group.name);
        if (group.goal != 100) out << ",\"goal\":" << group.goal;
        if (!group.comment.empty()) out << ",\"comment\":" << quotedText(group.comment);
        out << '}';
    }
    out << "],\"points\":[";
    const auto writeItems = [&](bool empty) {
        bool first = true;
        for (const auto& instance : instances) {
            const auto& view = instance.view;
            std::size_t offset = 0;
            for (std::size_t ordinal = 0; ordinal < view.items.size(); ++ordinal) {
                const auto& item = view.items[ordinal];
                // A point's default bins follow its counted bins and stay
                // outside its coverage (19.5.1).
                const auto counters = item.bins + item.defaultCounters();
                const auto begin = offset;
                offset += counters;
                if (!item.counted || (empty && item.bins != 0)) continue;
                const auto rows = empty ? 1U : counters;
                for (std::uint32_t bin = 0; bin < rows; ++bin) {
                    if (!first) out << ',';
                    first = false;
                    out << "{\"instance\":";
                    writeIndices(out, view.id);
                    out << ",\"point\":" << ordinal;
                    if (!empty) out << ",\"bin\":" << bin;
                    out << ",\"kind\":\""
                        << (item.cross                 ? "cross-bin"
                            : empty || bin < item.bins ? "coverpoint-bin"
                                                       : "coverpoint-default-bin")
                        << "\",\"label\":" << quotedText(item.label);
                    // The bin's name (19.5.1 to 19.5.3, 19.6).
                    if (!empty)
                        if (const auto name = coverage.binName(
                                instance.handle, static_cast<std::uint32_t>(ordinal), bin);
                            !name.empty())
                            out << ",\"name\":" << quotedText(name);
                    out << ",\"source\":";
                    writeIndices(out, item.source);
                    // The instance's own at_least and weight, as last written.
                    const auto& options = view.options[ordinal + 1];
                    out << ",\"bins\":" << item.bins << ",\"at_least\":" << options.atLeast
                        << ",\"weight\":" << options.weight;
                    if (options.goal != 100) out << ",\"goal\":" << options.goal;
                    if (!options.comment.empty())
                        out << ",\"comment\":" << quotedText(options.comment);
                    if (item.cross && options.crossNumPrintMissing != 0)
                        out << ",\"cross_num_print_missing\":" << options.crossNumPrintMissing;
                    if (empty)
                        out << ",\"reason\":\"no-bins\"";
                    else
                        out << ",\"hits\":" << view.hits[begin + bin];
                    out << '}';
                }
            }
        }
    };
    writeItems(false);
    out << "],\"unmeasured\":[";
    writeItems(true);
    // Cover statements (16.14.3; "Results of P5.5"), as the scheduler
    // orders them.
    out << "],\"directives\":[";
    for (std::size_t i = 0; i < covers.size(); ++i) {
        const auto& cover = covers[i];
        if (i) out << ',';
        out << "{\"kind\":\"" << (cover.sequence ? "cover-sequence" : "cover-property")
            << "\",\"name\":" << quotedText(cover.name) << ",\"source\":";
        writeIndices(out, cover.source);
        out << ",\"attempts\":" << cover.counts.attempts;
        if (cover.sequence)
            out << ",\"matches\":" << cover.counts.successes;
        else
            out << ",\"successes\":" << cover.counts.successes
                << ",\"vacuous\":" << cover.counts.vacuous;
        out << '}';
    }
    out << ']';
    if (!design.design().codeKinds.empty()) {
        if (coverage.codeCounts().size() != design.design().codePoints.size())
            return "missing code coverage counters";
        writeCode(out, design.design(), coverage.codeCounts());
    }
    out << "}\n";
    if (!out) return "cannot write coverage file " + path;
    const auto bytes = std::move(out).str();
    if (!writeReportFile(path, bytes)) return "cannot write coverage file " + path;
    // Another run can replace the path immediately after the rename.
    if (!report.path.empty()) report.coverageFiles.push_back({path, sha256Hex(bytes)});
    return {};
}
}  // namespace kirimasim::driver
