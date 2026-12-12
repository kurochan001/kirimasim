// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/sir/verified.h"

namespace kirimasim::analysis {

inline constexpr std::uint32_t kTableSchema = 1;
using Digest = std::array<std::uint8_t, 32>;

/// SHA-256 of bytes given in pieces, in order.
class Sha256 {
public:
    void update(std::string_view bytes);
    [[nodiscard]] Digest finish();

private:
    std::array<std::uint32_t, 8> state_{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t bytes_ = 0;
};

/// SHA-256 of the supplied bytes, including embedded zeroes.
[[nodiscard]] Digest contentDigest(std::string_view bytes);

/// The SHA-256 of the design's canonical format-1 text with its final LF,
/// streamed with no size limit (CODEGEN_SPEC, the design digest, P7 W3).
/// Absent when the design has no format-1 text.
[[nodiscard]] std::optional<Digest> designDigest(const sir::VerifiedDesign& design);

/// Identity of the canonical SIR and the producer's pass/options bytes. Layout
/// and producer IDs include their revisions. Tables that one VM run makes and
/// uses have no design digest; a run computes the digest at most once and its
/// consumers compare with it (CODEGEN_SPEC, P7 W3).
struct TableKey {
    std::uint32_t sirVersion = 0;
    std::uint32_t schemaVersion = 0;
    std::optional<Digest> design;
    Digest options{};
    std::string layout;
    std::string producer;
    bool operator==(const TableKey&) const = default;
};

/// Hash canonical SIR and the exact deterministic options/pass bytes.
std::optional<TableKey> makeTableKey(const sir::VerifiedDesign& design, std::string_view options,
                                     std::string layout, std::string producer);
/// The same key with the design digest a run has already computed, or none.
TableKey makeTableKey(std::optional<Digest> design, std::string_view options, std::string layout,
                      std::string producer);

enum class SiteKind : std::uint8_t { Slot, BlockParameter, Result, Operand };
struct ValueSite {
    SiteKind kind = SiteKind::Slot;
    sir::Owner::Kind owner = sir::Owner::Kind::None;
    std::uint32_t row = 0;  ///< Slot ID or body ID within its owner kind.
    std::uint32_t block = 0;
    std::uint32_t instruction = 0;
    std::uint32_t index = 0;  ///< Block parameter or operand position.
    auto operator<=>(const ValueSite&) const = default;
};

enum class NoXProof : std::uint8_t { Unknown, DeclaredTwoState, Dataflow };
enum class PreserveReason : std::uint8_t { Waveform, Foreign, Force, Explicit };
struct ValueFact {
    ValueSite site;
    std::uint32_t width = 0;
    NoXProof noX = NoXProof::Unknown;
    std::vector<PreserveReason> preserve;  ///< Sorted unique reasons, empty if none reported.
};
struct IslandMember {
    sir::ProcessId process;
    std::uint32_t island;
    std::uint32_t level;
    std::vector<sir::ProcessId> dependencies;
};
enum class ExclusionReason : std::uint8_t {
    Kind,
    Delay,
    MidEventControl,
    SideEffectCall,
    NetResolver,
    HeapValue,
    SystemTask,
    Dpi,
    ReportQueue,
    OverrideTarget,
    Program,
    Scc,
    RuntimeIndex,
    UnknownEntry,
    CodegenUnsupported
};
struct IslandExclusion {
    sir::ProcessId process;
    std::vector<ExclusionReason> reasons;  ///< Nonempty, sorted and unique.
};
struct TableData {
    TableKey key;
    std::vector<ValueFact> values;          ///< Strictly increasing site keys.
    std::vector<IslandMember> members;      ///< Strictly increasing process IDs.
    std::vector<IslandExclusion> excluded;  ///< Sorted IDs disjoint from members.
};

/// Bind only trusted producer output. Identity, types, positions and dependency
/// order are checked here. Proof construction (including island eligibility)
/// belongs to the producing analysis. A missing table or row means unknown.
class BoundTables {
public:
    /// Computes the design's digest to compare with the expected key's.
    static std::optional<BoundTables> bind(const sir::VerifiedDesign& design,
                                           const TableKey& expected, TableData data);
    /// Compares with the digest the run has computed for design instead.
    static std::optional<BoundTables> bind(const sir::VerifiedDesign& design,
                                           const TableKey& expected, TableData data,
                                           const Digest& runDigest);
    [[nodiscard]] const ValueFact* value(const ValueSite& site) const;
    [[nodiscard]] const IslandMember* member(sir::ProcessId process) const;
    [[nodiscard]] const IslandExclusion* exclusion(sir::ProcessId process) const;

private:
    explicit BoundTables(TableData data);
    TableData data_;
};

}  // namespace kirimasim::analysis
