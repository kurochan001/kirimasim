// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/analysis/tables.h"
#include <span>

namespace kirimasim::analysis {
/// Build the optional optimization table from verified, immutable SIR.
struct IterationRow {
    std::uint32_t component = UINT32_MAX;
    std::vector<sir::ProcessId> internalPredecessors;
};
/// When requested, retain the internal cycle edges in a companion to the
/// portable table of dependencies between levels. Both index verified SIR rows.
/// The table's key carries the design's digest, computed here; none when the
/// design has no format-1 text.
std::optional<TableData> analyzeIslands(const sir::VerifiedDesign& verified,
                                        std::vector<IterationRow>* iterations = nullptr);
/// The table's key carries the digest the run has computed, or none for a
/// table that one VM run makes and uses (CODEGEN_SPEC, P7 W3).
TableData analyzeIslands(const sir::VerifiedDesign& verified, std::vector<IterationRow>* iterations,
                         std::optional<Digest> design);
/// Rebind a supplied table to the current design and the static-island pass.
/// With runDigest, compare with the digest the run has computed for the
/// design; without, compute it. A table with no design digest never matches.
bool matchesIslandAnalysis(const sir::VerifiedDesign&, const TableData&,
                           const Digest* runDigest = nullptr);
/// Narrow implicit whole-vector waits when every use of a load selects a
/// constant range. Explicit event controls retain their exact SIR triggers.
std::vector<sir::Trigger> islandSensitivity(const sir::Design&, const sir::Process&);
std::string_view exclusionName(ExclusionReason reason);
/// Stable process order, followed by totals. A missing table has unknown entries.
std::string islandReport(const sir::Design& design, const TableData* table,
                         std::span<const std::uint32_t> unsupportedIslands = {},
                         std::span<const IterationRow> iterations = {});
}  // namespace kirimasim::analysis
