// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// The generator of a library's C entries (LIB_EXPORT_SPEC.md 5): from the
// top's ports and the saved design, the C source of km_<name>_abi, _create,
// _eval, _finish and _destroy, and the header <name>.h that a host includes.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace kirimasim::embed {

/// A port of the top as the entries pass it (LIB_EXPORT_SPEC.md 2 and 5).
struct PortShape {
    std::string name;  ///< Its identifier in the top, for comments only.
    std::string path;  ///< Its hierarchical name in the saved design.
    std::uint32_t width = 1;
    bool output = false;
    bool fourState = true;  ///< svLogic or svLogicVecVal; otherwise svBit or svBitVecVal.
    bool scalar = false;    ///< svLogic or svBit; otherwise a vector.
};

/// Whether `name` can be the <name> of a library: a C identifier, so that
/// km_<name>_create and the others are C identifiers too.
[[nodiscard]] bool validLibraryName(std::string_view name);

/// The generated modules (tier 2) linked into a library beside its entries:
/// their queries are kirima_embed_regular_table and kirima_embed_known_table.
struct LinkedModules {
    bool regular = false;
    bool known = false;  ///< The module of known two-state values.
};

/// The C source (C11) of the entries of library `name`, holding the saved
/// design `sir` (SIR text format 1), the seed, the state mode (`--state=2`:
/// `twoState`), the binding (binding.h) and the generated modules linked
/// with it. The inputs come before the outputs in the entries, each group
/// in the order of `ports`.
[[nodiscard]] std::string entrySource(std::string_view name, std::span<const PortShape> ports,
                                      std::string_view sir, std::uint64_t seed, bool twoState,
                                      std::string_view binding = {}, LinkedModules linked = {});

/// The header <name>.h with the prototypes of the entries.
[[nodiscard]] std::string entryHeader(std::string_view name, std::span<const PortShape> ports);

/// The text of kirimasim/embed/entry_abi.h, which the source repeats.
[[nodiscard]] std::string_view entryAbiText();

}  // namespace kirimasim::embed
