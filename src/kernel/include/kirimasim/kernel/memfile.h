// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The files of $readmemb, $readmemh, $writememb and $writememh
// (SYSTEM_TASKS.md 7, 21.4, 21.5): which elements of a memory get which
// words of a file, decided here for every tier (SIR_SPEC.md 8).
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

/// A dimension of a memory as declared: [left:right].
struct MemDim {
    std::int64_t left = 0;
    std::int64_t right = 0;
};

/// The index of an associative array, by which its elements are addressed
/// (21.4.1): at most 64 bits.
struct MemKey {
    std::uint32_t width = 0;
    bool isSigned = false;
};

/// The elements that a memory file task can address.
struct MemShape {
    std::vector<MemDim> dims;  ///< The first is the one of the addresses.
    /// A dynamic array or a queue without elements: no address has one, and
    /// the bounds of the first dimension are not used.
    bool empty = false;
    /// An associative array: its addresses are the values of its index, each
    /// of which has an element or gets one, and the bounds of the first
    /// dimension are not used.
    std::optional<MemKey> key;
};

/// A word put into a memory: the element, numbered as slots number them
/// (row-major, each dimension counted from its left bound), and its value
/// in chunks of the element's width. In an associative array `elem` counts
/// within what the index `address` names.
struct MemWord {
    std::uint32_t elem = 0;
    std::int64_t address = 0;
    std::vector<W4> value;
};

/// What $readmemb or $readmemh does to a memory (SYSTEM_TASKS.md 7.1).
/// Each text is empty when it does not happen.
struct MemLoad {
    std::vector<MemWord> words;  ///< In the order they are read.
    /// An address in the file outside the range: an error whose result
    /// the standard gives, loading stopped there with the words read
    /// before kept (21.4; SYSTEM_TASKS.md 7.1, SCHEDULER_SPEC.md 16.2).
    std::string address;
    /// kirima-readmem-range: an address of the range outside the memory;
    /// reading stopped.
    std::string range;
    /// kirima-readmem-short: a file with no address whose number of words
    /// differs from the number of words in the range.
    std::string count;
    /// Text that is no number, address or comment, or a word that is no
    /// value of the memory's enumerated type; reading stopped there.
    std::string error;
};

/// Reads `text` as $readmemh (hex) or $readmemb does into a memory of
/// `dims` whose elements have `width` bits, 2-state ones taking x and z
/// as 0; start and finish are the task's address arguments, when given.
/// For a memory of an enumerated type, `items` holds the values of its
/// items, each in chunks of the width, and a word that is none of them
/// stops reading (21.4.2, SYSTEM_TASKS.md 7.1).
MemLoad loadMemory(std::string_view text, bool hex, const std::vector<MemDim>& dims,
                   std::uint32_t width, std::optional<std::int64_t> start,
                   std::optional<std::int64_t> finish, bool twoState,
                   std::span<const std::vector<W4>> items = {});
MemLoad loadMemory(std::string_view text, bool hex, const MemShape& memory, std::uint32_t width,
                   std::optional<std::int64_t> start, std::optional<std::int64_t> finish,
                   bool twoState, std::span<const std::vector<W4>> items = {});

/// The elements $writememb or $writememh writes, in order, for the same
/// arguments: the range of $readmem, each dimension below the first from
/// its low to its high index (21.4.3, 21.5).
std::vector<std::uint32_t> dumpOrder(const std::vector<MemDim>& dims,
                                     std::optional<std::int64_t> start,
                                     std::optional<std::int64_t> finish);
std::vector<std::uint32_t> dumpOrder(const MemShape& memory, std::optional<std::int64_t> start,
                                     std::optional<std::int64_t> finish);

/// The same for an associative array: of its indices, which ascend, the
/// numbers of those that are in the range, in the order of the range. An
/// index above the largest signed 64-bit number is in the range of a call
/// without addresses only.
std::vector<std::uint32_t> dumpKeys(MemKey key, std::span<const std::int64_t> indices,
                                    std::optional<std::int64_t> start,
                                    std::optional<std::int64_t> finish);
/// The line before the words of an index (21.5.3): @ and the bits of the
/// index in hexadecimal, a negative one in two's complement.
std::string addressLine(MemKey key, std::int64_t index);

/// The whole content of a file, or nothing on failure. readError distinguishes
/// a failed read after opening from a file that could not be opened.
std::optional<std::string> readFile(const std::string& name, bool* readError = nullptr);

}  // namespace kirimasim::kernel
