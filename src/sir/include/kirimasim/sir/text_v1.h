// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "kirimasim/sir/verified.h"

namespace kirimasim::sir {

inline constexpr std::uint32_t kTextV1Version = 1;

/// The maximum input size for a format-1 design, including whitespace and comments.
inline constexpr std::size_t kMaxTextV1Bytes = std::size_t{256} * 1024 * 1024;

/// Produce the canonical format-1 bytes of a verified design within the format limits.
/// If requested, clear refusal on success or describe the first limit or value that failed.
std::optional<std::string> print1(const VerifiedDesign& design, std::string* refusal = nullptr);
/// Where write1 puts the canonical bytes: in order, in pieces of about a MiB.
struct TextSink {
    void* frame = nullptr;
    void (*write)(void* frame, std::string_view bytes) noexcept = nullptr;
};
/// Write the canonical format-1 bytes of a verified design to sink, without the
/// reader's limits and without holding the whole text (CODEGEN_SPEC, the design
/// digest, P7 W3). Where print1 gives a text, these are its bytes. False when
/// the design has no format-1 text; the sink may then have had part of it.
bool write1(const VerifiedDesign& design, TextSink sink);
/// Canonical coverage identity bytes, with only the source-name table normalized.
std::optional<std::string> print1WithSourceOrdinals(const VerifiedDesign& design);
VerifyOutcome parse1(std::string_view text);

}  // namespace kirimasim::sir
