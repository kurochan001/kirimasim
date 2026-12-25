// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage_access.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace kirimasim::kernel {

namespace {

enum : std::int32_t { kStart, kStop, kReset, kCheck };
constexpr std::int32_t kInstance = 10, kHierarchy = 11;
constexpr std::int32_t kFirstType = 20;
constexpr std::string_view kHeader = "kirimasim.coverage-data/1";
constexpr std::array<std::string_view, CoverageAccess::kTypes> kNames{"assertion", "fsm-state",
                                                                      "statement", "toggle"};

std::optional<CoverageAccess::Type> typeOf(std::int32_t type) {
    if (type < kFirstType || type >= kFirstType + static_cast<std::int32_t>(kNames.size()))
        return {};
    return static_cast<CoverageAccess::Type>(type - kFirstType);
}

std::int32_t number(std::uint64_t n) {
    return n > INT32_MAX ? CoverageAccess::kOverflow : static_cast<std::int32_t>(n);
}

/// The parts of a saved file by the names of their types, or none when it is
/// no such file.
using Parts = std::map<std::string_view, std::vector<std::string_view>>;
std::optional<Parts> parse(std::string_view text) {
    Parts parts;
    std::vector<std::string_view>* part = nullptr;
    bool first = true;
    while (!text.empty()) {
        const auto end = text.find('\n');
        if (end == std::string_view::npos) return {};
        const auto line = text.substr(0, end);
        text.remove_prefix(end + 1);
        if (std::exchange(first, false)) {
            if (line != kHeader) return {};
        } else if (line.starts_with('[') && line.ends_with(']')) {
            const auto name = line.substr(1, line.size() - 2);
            if (std::ranges::find(kNames, name) == kNames.end() || parts.contains(name)) return {};
            part = &parts[name];
        } else if (part != nullptr) {
            part->push_back(line);
        } else {
            return {};
        }
    }
    if (first) return {};
    return parts;
}

std::optional<std::string> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string text{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) return {};
    return text;
}

/// The last field of a line, taken off it.
std::optional<std::uint64_t> takeNumber(std::string_view& line) {
    const auto tab = line.rfind('\t');
    if (tab == std::string_view::npos) return {};
    const auto digits = line.substr(tab + 1);
    std::uint64_t n = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
    if (error != std::errc{} || end != digits.data() + digits.size()) return {};
    line = line.substr(0, tab);
    return n;
}

std::string fileOf(std::string_view name) { return std::string(name) + ".kirimacov"; }

}  // namespace

void CoverageAccess::addScope(std::string path, std::uint32_t parent, bool package, bool selected) {
    scopes_.push_back({std::move(path), parent, package, selected, {}});
}

void CoverageAccess::addDefinition(std::string name, std::vector<std::uint32_t> scopes) {
    definitions_.insert_or_assign(std::move(name), std::move(scopes));
}

void CoverageAccess::addPoint(Type type, std::uint32_t scope, std::uint32_t point, bool item) {
    auto& rows = scopes_[scope].rows[static_cast<std::size_t>(type)];
    rows.points.push_back(point);
    if (item) rows.items.push_back(point);
}

void CoverageAccess::addUnmeasured(Type type, std::uint32_t scope) {
    scopes_[scope].rows[static_cast<std::size_t>(type)].unmeasured = true;
}

void CoverageAccess::addSignal(SlotId slot, std::uint32_t scope, std::uint32_t first) {
    signals_[slot.index()].push_back({scope, first});
}

std::optional<std::uint32_t> CoverageAccess::scopeNamed(std::string_view path) const {
    const auto found = std::ranges::find(scopes_, path, &Scope::path);
    if (path.empty() || found == scopes_.end()) return std::nullopt;
    return static_cast<std::uint32_t>(found - scopes_.begin());
}

std::optional<std::uint32_t> CoverageAccess::signal(SlotId slot, std::string_view scope) const {
    const auto known = signals_.find(slot.index());
    if (known == signals_.end()) return std::nullopt;
    const Signal* best = nullptr;
    for (const auto& one : known->second) {
        const auto& path = scopes_[one.scope].path;
        const bool around =
            scope.starts_with(path) && (scope.size() == path.size() || scope[path.size()] == '.');
        if (around && (best == nullptr || path.size() > scopes_[best->scope].path.size()))
            best = &one;
    }
    return best == nullptr ? std::nullopt : std::optional(best->first);
}

// The instances of 40.3.2.1, table 40-2, each one once.
std::optional<CoverageAccess::Selection>
CoverageAccess::select(std::int32_t type, std::int32_t extent, Target target) const {
    const auto known = typeOf(type);
    if (!known || (extent != kInstance && extent != kHierarchy)) return {};
    Selection selection{*known, {}};
    std::vector<bool> in(scopes_.size(), false);
    if (target.name) {
        if (const auto found = definitions_.find(*target.name); found != definitions_.end()) {
            for (const auto scope : found->second)
                in[scope] = true;
        } else {
            const auto scope = std::ranges::find(scopes_, *target.name, &Scope::path);
            if (scope == scopes_.end() || scope->path.empty()) return {};
            in[static_cast<std::size_t>(scope - scopes_.begin())] = true;
        }
    } else if (target.scope != kNoScope) {
        in[target.scope] = true;
    } else if (extent == kHierarchy) {
        for (std::size_t i = 0; i < scopes_.size(); ++i)
            in[i] = scopes_[i].parent == kNoScope && !scopes_[i].package;
    }
    for (std::uint32_t i = 0; i < scopes_.size(); ++i) {
        // A parent comes before what is in it.
        const auto parent = scopes_[i].parent;
        if (extent == kHierarchy && parent != kNoScope && in[parent]) in[i] = true;
        if (in[i]) selection.scopes.push_back(i);
    }
    return selection;
}

std::int32_t CoverageAccess::availability(const Selection& s) const {
    bool some = false, missing = false;
    for (const auto scope : s.scopes) {
        some = some || !rows(s, scope).items.empty();
        missing = missing || !scopes_[scope].selected || rows(s, scope).unmeasured;
    }
    return !some ? kNoCoverage : missing ? kPartial : kOk;
}

void CoverageAccess::sample() {
    if (coverage_.hasToggles()) coverage_.sampleToggles(store_);
    if (coverage_.hasFsms()) coverage_.sampleFsms(store_);
}

std::int32_t CoverageAccess::control(std::int32_t control, std::int32_t type, std::int32_t extent,
                                     Target target) {
    const auto s = select(type, extent, target);
    if (!s || control < kStart || control > kCheck) return kError;
    if (control != kCheck) sample();
    std::vector<std::uint32_t> points;
    if (control != kCheck)
        for (const auto scope : s->scopes) {
            const auto& more = rows(*s, scope).points;
            points.insert(points.end(), more.begin(), more.end());
        }
    apply(control, points);
    return control == kStart || control == kCheck ? availability(*s) : kOk;
}

void CoverageAccess::apply(std::int32_t control, std::vector<std::uint32_t>& points) {
    if (control == kReset) {
        std::ranges::sort(points);
        coverage_.clearPoints(points);
    } else if (control != kCheck) {
        coverage_.collectPoints(points, control == kStart);
    }
}

std::int32_t CoverageAccess::controlPoints(std::int32_t control,
                                           std::vector<std::uint32_t> points) {
    if (control < kStart || control > kCheck) return kError;
    if (control != kCheck) sample();
    apply(control, points);
    return points.empty() && (control == kStart || control == kCheck) ? kNoCoverage : kOk;
}

std::int32_t CoverageAccess::maximum(std::int32_t type, std::int32_t extent, Target target) const {
    const auto s = select(type, extent, target);
    if (!s) return kError;
    std::uint64_t n = 0;
    for (const auto scope : s->scopes)
        n += rows(*s, scope).items.size();
    return number(n);
}

// Which counts make an item covered (40.2.2). The points of an assertion are
// its attempts, then its successes.
bool CoverageAccess::isCovered(Type type, std::uint32_t item) const {
    switch (type) {
        case Type::Assertion: return coverage_.codeCounts()[item + 1] != 0;
        case Type::Toggle: return coverage_.valuesSeen(item) == 3;
        case Type::FsmState:
        case Type::Statement: break;
    }
    return coverage_.codeCounts()[item] != 0;
}

std::int32_t CoverageAccess::covered(std::int32_t type, std::int32_t extent, Target target) {
    const auto s = select(type, extent, target);
    if (!s) return kError;
    sample();
    std::uint64_t n = 0;
    for (const auto scope : s->scopes)
        for (const auto item : rows(*s, scope).items)
            n += isCovered(s->type, item) ? 1U : 0U;
    return number(n);
}

// The first save under a name in a run starts the file; later ones replace
// the part of their type. A save that fails leaves no file (40.3.2.5).
std::int32_t CoverageAccess::save(std::int32_t type, std::string_view name) {
    const auto s = select(type, kHierarchy, {});
    if (!s || name.empty()) return kError;
    if (availability(*s) == kNoCoverage) return kNoCoverage;
    sample();
    const auto path = fileOf(name);
    const auto part = kNames[static_cast<std::size_t>(s->type)];
    const auto before = saved_.contains(path) ? readFile(path) : std::nullopt;
    const auto kept = before ? parse(*before) : std::nullopt;
    std::error_code ignored;
    const auto fail = [&](const std::string& file) {
        std::filesystem::remove(file, ignored);
        std::filesystem::remove(path, ignored);
        return kError;
    };
    const auto fresh = path + ".tmp";
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out << kHeader << '\n';
        if (kept)
            for (const auto& [other, lines] : *kept) {
                if (other == part) continue;
                out << '[' << other << "]\n";
                for (const auto line : lines)
                    out << line << '\n';
            }
        out << '[' << part << "]\n";
        for (const auto scope : s->scopes)
            for (const auto point : rows(*s, scope).points) {
                out << identify_(design_, point);
                if (s->type == Type::Toggle) out << '\t' << coverage_.valuesSeen(point);
                out << '\t' << coverage_.codeCounts()[point] << '\n';
            }
        out.close();
        if (!out) return fail(fresh);
    }
    std::error_code error;
    std::filesystem::rename(fresh, path, error);
    if (error) return fail(fresh);
    saved_.insert(path);
    return kOk;
}

// Nothing changes unless every line names the point of the design in its
// place (40.3.2.4).
std::int32_t CoverageAccess::merge(std::int32_t type, std::string_view name) {
    const auto s = select(type, kHierarchy, {});
    if (!s || name.empty()) return kError;
    const auto text = readFile(fileOf(name));
    const auto parts = text ? parse(*text) : std::nullopt;
    if (!parts) return kError;
    const auto part = parts->find(kNames[static_cast<std::size_t>(s->type)]);
    if (part == parts->end()) return kNoCoverage;
    struct Row {
        std::uint32_t point;
        std::uint32_t values;
        std::uint64_t count;
    };
    std::vector<Row> found;
    auto line = part->second.begin();
    for (const auto scope : s->scopes)
        for (const auto point : rows(*s, scope).points) {
            if (line == part->second.end()) return kError;
            auto rest = *line++;
            const auto count = takeNumber(rest);
            const auto values =
                s->type == Type::Toggle ? takeNumber(rest) : std::optional<std::uint64_t>{0};
            if (!count || !values || *values > 3 || rest != identify_(design_, point))
                return kError;
            found.push_back({point, static_cast<std::uint32_t>(*values), *count});
        }
    if (line != part->second.end()) return kError;
    sample();
    for (const auto& row : found)
        coverage_.addPoint(row.point, row.count, row.values);
    return kOk;
}

}  // namespace kirimasim::kernel
