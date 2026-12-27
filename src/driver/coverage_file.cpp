// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "coverage_file.h"
#include "../json_string.h"
#include "json_reader.h"
#include "kirimasim/analysis/tables.h"
#include "kirimasim/sir/text_v1.h"
#include "result.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <string_view>
#include <utility>

namespace kirimasim::driver {
namespace {
constexpr std::string_view kSchema = "kirimasim.coverage/1", kDefinitions = "functional-1";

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
    out << std::setprecision(std::numeric_limits<double>::max_digits10) << "{\"schema\":\""
        << kSchema << "\",\"definitions\":\"" << kDefinitions << "\",\"design\":\""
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

namespace {
using Status = kernel::CoverageFiles::Status;

/// The rows of a coverage file, in the order in which writeCoverage gives them:
/// instances by their identities, and points and bins by their numbers.
class Rows {
public:
    explicit Rows(std::vector<kernel::LoadedCoverage>& instances) : instances_(instances) {}

    bool read(const Json& document) {
        const auto* instances = array(document, "instances");
        const auto* points = array(document, "points");
        const auto* unmeasured = array(document, "unmeasured");
        if (!instances || !points || !unmeasured) return false;
        for (const auto& row : *instances)
            if (!instance(row)) return false;
        for (const auto& row : *points)
            if (!point(row, false)) return false;
        for (const auto& row : *unmeasured)
            if (!point(row, true)) return false;
        for (std::size_t i = 0; i < instances_.size(); ++i) {
            for (auto& [ordinal, item] : items_[i]) {
                if (item.hits.size() < item.bins) return false;
                instances_[i].items.push_back(std::move(item));
            }
            if (instances_[i].items.size() != counts_[i]) return false;
        }
        return true;
    }

private:
    using Id = std::array<std::uint64_t, 5>;
    std::vector<kernel::LoadedCoverage>& instances_;
    std::vector<std::uint64_t> counts_;
    std::vector<std::map<std::uint32_t, kernel::LoadedCoverage::Item>> items_;

    static const Json::Array* array(const Json& row, std::string_view name) {
        const auto* member = row.find(name);
        return member ? member->array() : nullptr;
    }
    static const std::string* text(const Json& row, std::string_view name) {
        const auto* member = row.find(name);
        return member ? member->text() : nullptr;
    }
    static std::optional<Id> identity(const Json::Array* row) {
        Id id{};
        if (!row || row->size() != id.size()) return {};
        for (std::size_t i = 0; i < id.size(); ++i) {
            const auto n = (*row)[i].natural(i == 4 ? UINT64_MAX : UINT32_MAX);
            if (!n) return {};
            id[i] = *n;
        }
        return id;
    }
    static std::optional<std::uint32_t> count(const Json* row, std::uint32_t limit = UINT32_MAX) {
        if (!row) return {};
        const auto n = row->natural(limit);
        if (!n) return {};
        return static_cast<std::uint32_t>(*n);
    }
    /// An option that is written when it is not the default.
    static bool option(const Json& row, std::string_view name, std::int32_t& value) {
        const auto* member = row.find(name);
        if (!member) return true;
        const auto n = member->int32();
        if (n) value = *n;
        return n.has_value();
    }
    static bool option(const Json& row, std::string_view name, std::string& value) {
        const auto* member = row.find(name);
        if (!member) return true;
        const auto* given = member->text();
        if (given) value = *given;
        return given;
    }

    bool instance(const Json& row) {
        const auto id = identity(array(row, "id"));
        const auto* type = text(row, "type");
        const auto items = count(row.find("items"));
        kernel::LoadedCoverage loaded;
        if (!id || !type || !items || (!instances_.empty() && instances_.back().id >= *id) ||
            !option(row, "weight", loaded.options.weight) ||
            !option(row, "name", loaded.options.name) ||
            !option(row, "goal", loaded.options.goal) ||
            !option(row, "comment", loaded.options.comment))
            return false;
        loaded.id = *id;
        loaded.type = *type;
        instances_.push_back(std::move(loaded));
        counts_.push_back(*items);
        items_.emplace_back();
        return true;
    }

    bool point(const Json& row, bool empty) {
        const auto id = identity(array(row, "instance"));
        if (!id) return false;
        const auto at = std::ranges::lower_bound(instances_, *id, {}, &kernel::LoadedCoverage::id);
        if (at == instances_.end() || at->id != *id) return false;
        const auto ordinal = count(row.find("point"));
        const auto* kind = text(row, "kind");
        const auto* label = text(row, "label");
        const auto* source = array(row, "source");
        const auto bins = count(row.find("bins"));
        kernel::LoadedCoverage::Item item;
        if (!ordinal || !kind || !label || !source || source->size() != item.source.size() ||
            !bins || !count(row.find("at_least"), INT32_MAX) ||
            !count(row.find("weight"), INT32_MAX) ||
            !option(row, "at_least", item.options.atLeast) ||
            !option(row, "weight", item.options.weight) ||
            !option(row, "goal", item.options.goal) ||
            !option(row, "comment", item.options.comment) ||
            !option(row, "cross_num_print_missing", item.options.crossNumPrintMissing) ||
            item.options.atLeast < 1)
            return false;
        for (std::size_t i = 0; i < item.source.size(); ++i) {
            const auto n = count(&(*source)[i]);
            if (!n) return false;
            item.source[i] = *n;
        }
        item.ordinal = *ordinal;
        item.label = *label;
        item.bins = *bins;
        const bool other = *kind == "coverpoint-default-bin";
        item.cross = *kind == "cross-bin";
        if (!other && !item.cross && *kind != "coverpoint-bin") return false;
        auto& items = items_[static_cast<std::size_t>(at - instances_.begin())];
        const auto [found, added] = items.try_emplace(*ordinal, item);
        auto& all = found->second;
        if (!added &&
            !(all.label == item.label && all.cross == item.cross && all.source == item.source &&
              all.bins == item.bins && all.options == item.options))
            return false;
        // An item without bins has a row that says so, after those of its
        // default bins.
        if (empty) return item.bins == 0;
        const auto bin = count(row.find("bin"));
        const auto* hits = row.find("hits");
        const auto n = hits ? hits->natural(UINT64_MAX) : std::nullopt;
        std::string name;
        if (!bin || *bin != all.hits.size() || other != (*bin >= *bins) || !n ||
            !option(row, "name", name))
            return false;
        all.hits.push_back(*n);
        all.names.push_back(std::move(name));
        return true;
    }
};
}  // namespace

Status CoverageReader::read(const std::string& path, std::vector<kernel::LoadedCoverage>& instances,
                            std::string& error) {
    std::error_code ec;
    std::ifstream in(path, std::ios::binary);
    if (!in || std::filesystem::is_directory(path, ec)) return Status::Absent;
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    const auto document = parseJson(bytes);
    const auto says = [&](std::string_view name, std::string_view text) {
        const auto* member = document->find(name);
        return member && member->text() && *member->text() == text;
    };
    if (!document || !says("schema", kSchema) || !says("definitions", kDefinitions)) {
        error = "is no coverage file of this version";
        return Status::Invalid;
    }
    if (design_.empty()) {
        const auto text = sir::print1WithSourceOrdinals(verified_);
        if (text) design_ = sha256Hex(*text);
    }
    if (design_.empty() || !says("design", design_)) {
        error = "is the coverage of another design";
        return Status::Invalid;
    }
    if (!Rows(instances).read(*document)) {
        error = "is malformed";
        return Status::Invalid;
    }
    return Status::Read;
}
}  // namespace kirimasim::driver
