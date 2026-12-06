// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// The generator of a library's C entries (LIB_EXPORT_SPEC.md 5): from the
// top's ports and the saved design, the C source of km_<name>_abi, _create,
// _eval, _finish and _destroy, the header <name>.h that a host includes, and
// the wrapper module <name>.sv that a SystemVerilog host instantiates.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::embed {

/// A port of the top as the entries pass it (LIB_EXPORT_SPEC.md 2 and 5).
struct PortShape {
    std::string name;  ///< Its identifier in the top, for comments only.
    std::string path;  ///< Its hierarchical name in the saved design.
    std::uint32_t width = 1;
    bool output = false;
    bool fourState = true;  ///< svLogic or svLogicVecVal; otherwise svBit or svBitVecVal.
    bool scalar = false;    ///< svLogic or svBit; otherwise a vector.
    std::string spelling;   ///< Its name as source text writes it; `name` when empty.
    bool isSigned = false;
};

/// A value parameter of the top that the wrapper declares and checks
/// (LIB_EXPORT_SPEC.md 2, "Parameters"; front::TopParameter).
struct ParameterShape {
    enum class Kind : std::uint8_t { Integral, Real, ShortReal, String };
    std::string name;
    std::string spelling;  ///< As source text writes it.
    Kind kind = Kind::Integral;
    /// Its type comes from its value (IEEE 1800-2023 6.20.2), with the
    /// keyword `signing` (`signed`, `unsigned` or none).
    bool typeFromValue = false;
    std::string signing;
    std::uint32_t width = 0;
    bool isSigned = false;
    bool fourState = false;
    std::string value;  ///< Bits from the most significant (0, 1, x, z), or a string's bytes.
    std::uint64_t realBits = 0;
};

/// What the wrapper repeats of the top's definition (LIB_EXPORT_SPEC.md 3).
struct WrapperShape {
    std::string module;     ///< The top's name as source text writes it.
    bool timeUnit = false;  ///< The top has a time unit, so W declares one.
    int precision = -9;     ///< The model's global precision, a power of ten of a second.
    std::vector<ParameterShape> parameters;
    std::vector<std::string> undeclared;  ///< The parameters W does not declare.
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

/// The wrapper module <name>.sv of library `name` (LIB_EXPORT_SPEC.md 3):
/// a module named like the top, with its ports and parameters, whose one
/// process calls the entries of `name`.
[[nodiscard]] std::string wrapperSource(std::string_view name, const WrapperShape& wrapper,
                                        std::span<const PortShape> ports);

/// The text of kirimasim/embed/entry_abi.h, which the source repeats.
[[nodiscard]] std::string_view entryAbiText();

}  // namespace kirimasim::embed
