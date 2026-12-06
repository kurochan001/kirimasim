// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

// The core of a library that `kirimasim lib-create` makes: a model M that
// another simulator H calls through the entries of LIB_EXPORT_SPEC.md 5.
// The generated C entries convert DPI-shaped values and call this core;
// the core implements the calling rules of LIB_EXPORT_SPEC.md 4 over the
// embedded time slot of the kernel (SCHEDULER_SPEC.md, "Approved embedded
// time slot").

#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "kirimasim/kernel/model_abi.h"

namespace kirimasim::embed {

/// A port of the top module that the library exposes (LIB_EXPORT_SPEC.md
/// 2): its hierarchical name in the saved design, as the name table gives
/// it, and whether M drives it.
struct Port {
    std::string name;
    bool output = false;
};

/// The state that a call returns (LIB_EXPORT_SPEC.md 4, rules 6 and 10).
enum class State : int {
    Running = 0,  ///< M goes on.
    Finish = 1,   ///< M called `$finish`.
    Stop = 2,     ///< M called `$stop`.
    Fatal = 3,    ///< `$fatal` or a run-time error of M; its message is written.
    Ended = 4,    ///< M had ended before this call; the call did nothing.
};

struct Options {
    /// The seed of `--seed` given at `lib-create` (CLI.md 1).
    std::uint64_t seed = 0;
    /// Where M writes its design's output and its messages (rule 9): C's
    /// standard streams in a library, which its generated entries pass.
    std::FILE* out = nullptr;
    std::FILE* err = nullptr;
    /// `--state=2` at `lib-create` (CLI.md 2.2): the explicit approximation
    /// of a direct run with the same option.
    bool twoState = false;
    /// The binding that `lib-create` wrote (binding.h): the islands, the
    /// limits and the facts of the generated modules of a direct run.
    /// Empty: none, as a run of the VM alone.
    std::string_view binding;
    /// The queries of the generated modules linked into the library, which
    /// the binding names; null when there is none.
    kirima_module_query_fn regular = nullptr;
    kirima_module_query_fn known = nullptr;
    /// W's hierarchical name (rule 1), the root of M's names in place of the
    /// top's (rule 8); empty keeps the top's names.
    std::string_view scope;
};

class Instance {
public:
    /// Loads the saved design (SIR text format 1), verifies it, gives its
    /// names the root `options.scope` (rule 8) and makes M at time 0 (rule
    /// 1). `ports` names the inputs and the outputs, by their paths under
    /// the top, in the order of the calls. Null, with `error` set, when the text does not
    /// verify or a port is not an integral variable or net of the design
    /// that M can drive or read.
    static std::unique_ptr<Instance> create(std::string_view sir, std::span<const Port> ports,
                                            const Options& options, std::string& error);
    ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    /// The words of the value of port `index` in kernel order (two per 64
    /// bits of a four-state value, interleaved; one per 64 bits otherwise).
    [[nodiscard]] std::size_t words(std::size_t index) const;
    /// The width in bits of port `index`.
    [[nodiscard]] std::uint32_t width(std::size_t index) const;
    /// The inputs and the outputs of `ports`, in their order.
    [[nodiscard]] std::size_t inputCount() const;
    [[nodiscard]] std::size_t outputCount() const;

    /// One call at the host's time `t` (rules 2 to 6). `inputs` holds the
    /// values of the inputs, one after another in the order of `ports`, in
    /// kernel order; `outputs` receives the values of all outputs the same
    /// way. Bit i of `now` and of `afterNba` (word i / 32, bit i % 32) says
    /// that output i changed since the last call and goes out in that
    /// group of rule 4; an output that did not change has neither bit.
    State eval(std::uint64_t t, std::span<const std::uint64_t> inputs,
               std::span<std::uint64_t> outputs, std::span<std::uint32_t> now,
               std::span<std::uint32_t> afterNba);

    /// The end (rule 10): M runs its held Postponed region and its final
    /// procedures once. Later calls return State::Ended.
    State finish();

private:
    struct Impl;
    explicit Instance(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace kirimasim::embed
