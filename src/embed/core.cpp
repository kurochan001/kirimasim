// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/embed/core.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>  // kirimasim: banned-ok madeAt reads the date once (RUNTIME_ABI.md 9.3.8)
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kirimasim/embed/binding.h"
#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/rename.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/types.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/vm/native_module.h"
#include "kirimasim/vm/vm.h"

namespace kirimasim::embed {
namespace {

/// The time M is made, for its dump's `$date` (WAVEFORM.md 3, 8). A library
/// has no driver: its core reads the time of day once, as a driver reads the
/// start of its run, and gives it to the Context (RUNTIME_ABI.md 9.3.8).
std::string madeAt() {
    // kirimasim: banned-ok the one reading of the time of day (RUNTIME_ABI.md 9.3.8)
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
    std::array<char, 32> date{};
    // kirimasim: banned-ok the same reading, in UTC
    if (gmtime_r(&now, &utc) == nullptr) return {};
    // kirimasim: banned-ok the same reading, written as WAVEFORM.md 3 writes it
    std::strftime(date.data(), date.size(), "%Y-%m-%d %H:%M:%S UTC", &utc);
    return date.data();
}

/// Gives the run what the binding holds, as a direct run of the design
/// gives its VM (LIB_EXPORT_SPEC.md 1): the island members, the limits, the
/// version and the waveform options of `lib-create`, and the generated
/// modules attached and bound by vm, as a direct run's are.
/// An error message, or empty.
std::string applyBinding(const sir::VerifiedDesign& design, const Binding& binding,
                         const Options& options, vm::RunOptions& run, kernel::Limits& limits) {
    if (auto error = checkBinding(design.design(), binding); !error.empty()) return error;
    limits.maxZeroDelay = binding.limits.maxZeroDelay;
    limits.maxSlotEvents = binding.limits.maxSlotEvents;
    limits.maxSccIter = binding.limits.maxSccIter;
    limits.maxProcs = binding.limits.maxProcs;
    run.maxSteps = binding.limits.maxSteps;
    run.islands = binding.islands;
    run.version = binding.version;
    run.waveFile = binding.waveFile;
    run.waveScopes = binding.waveScopes;
    run.waveGlitches = binding.waveGlitches;
    if (!binding.native) return {};
    if (options.regular == nullptr || (binding.hasKnown && options.known == nullptr))
        return "the library does not hold the generated modules that its binding names";
    const auto* api = kirima_get_kernel_api();
    vm::AttachedModule four, two;
    if (auto error =
            vm::attachModule(design, binding.regular,
                             options.regular(api->abi_major, api->abi_minor), binding.digest, four);
        !error.empty())
        return error;
    if (binding.hasKnown) {
        if (auto error = vm::attachModule(design, binding.known,
                                          options.known(api->abi_major, api->abi_minor),
                                          binding.digest, two);
            !error.empty())
            return error;
    }
    vm::bindModules(run, binding.regular, four, binding.hasKnown ? &binding.known : nullptr,
                    binding.hasKnown ? &two : nullptr, binding.guards);
    return {};
}

/// A port bound to its slot, and where its words sit among the values of
/// the inputs or of the outputs.
struct Bound {
    sir::SlotId slot;
    std::size_t offset = 0;
    std::size_t words = 0;
    sir::Type type;
};

bool same(std::span<const std::uint64_t> a, std::span<const std::uint64_t> b) {
    return std::ranges::equal(a, b);
}

}  // namespace

struct Instance::Impl {
    explicit Impl(sir::VerifiedDesign verified) : design(std::move(verified)) {}

    sir::VerifiedDesign design;
    std::unique_ptr<vm::Model> model;
    Options options;
    std::vector<Bound> inputs;
    std::vector<Bound> outputs;
    std::size_t inputWords = 0;
    std::size_t outputWords = 0;
    std::vector<std::uint64_t> driven;     ///< The inputs as last driven (rule 3).
    std::vector<std::uint64_t> returned;   ///< The outputs as last returned (rule 3).
    std::vector<std::uint64_t> beforeNba;  ///< The outputs at the first NBA region of a call.
    std::vector<bool> lateInSlot;          ///< Went out after NBA in this time slot of H.
    std::uint64_t slotTime = 0;
    bool called = false;
    bool nbaSeen = false;
    bool over = false;

    /// The kernel calls this before the first NBA region of a settle
    /// (rule 4): the outputs as they are there decide the groups.
    static void atFirstNba(void* frame) noexcept {
        auto& self = *static_cast<Impl*>(frame);
        self.nbaSeen = true;
        self.readOutputs(self.beforeNba);
    }

    void readOutputs(std::span<std::uint64_t> into) const noexcept {
        for (const auto& o : outputs)
            (void)model->read(o.slot, into.subspan(o.offset, o.words));
    }

    void flush() const noexcept {
        std::fflush(options.out);
        std::fflush(options.err);
    }

    /// M has ended: its state by the reason of the end (rule 6).
    State endState() {
        over = true;
        const auto& result = model->result();
        switch (result.reason) {
            case kernel::EndReason::Finish: return State::Finish;
            case kernel::EndReason::Stop: return State::Stop;
            case kernel::EndReason::Quiescent: return State::Ended;
            case kernel::EndReason::Internal:
                std::fprintf(options.err, "kirimasim: internal error: %s\n", result.error.c_str());
                return State::Fatal;
            default: return State::Fatal;
        }
    }
};

Instance::Instance(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Instance::~Instance() = default;

std::unique_ptr<Instance> Instance::create(std::string_view sir, std::span<const Port> ports,
                                           const Options& options, std::string& error) {
    if (options.out == nullptr || options.err == nullptr) {
        error = "the model needs its output and error streams";
        return {};
    }
    auto parsed = sir::parse1(sir);
    if (!parsed.verified) {
        error = parsed.errors.empty()
                    ? "the saved design does not verify"
                    : parsed.errors.front().where + ": " + parsed.errors.front().message;
        return {};
    }
    std::string top;
    if (!options.scope.empty()) {
        // One place renames every name of the design (SIR_SPEC.md 5.14);
        // the renamed design is verified again.
        auto design = std::move(*parsed.verified).release();
        top = sir::topPath(design);
        if (error = sir::renameRoot(design, options.scope); !error.empty()) return {};
        parsed = sir::verifyDesign(std::move(design));
        if (!parsed.verified) {
            error = "the design with the root '" + std::string(options.scope) +
                    "' does not verify" +
                    (parsed.errors.empty() ? std::string() : ": " + parsed.errors.front().message);
            return {};
        }
    }
    auto impl = std::make_unique<Impl>(std::move(*parsed.verified));
    impl->options = options;
    vm::RunOptions run;
    run.seed = options.seed;
    run.approximateTwoState = options.twoState;
    // The dump's date is the time M is made, and its file and scopes carry
    // W's name (WAVEFORM.md 8).
    run.date = madeAt();
    run.dumpInstance = std::string(options.scope);
    kernel::Limits limits;
    if (!options.binding.empty()) {
        Binding binding;
        if (!parseBinding(options.binding, binding, error)) return {};
        if (error = applyBinding(impl->design, binding, options, run, limits); !error.empty())
            return {};
    }
    auto context =
        std::make_unique<kernel::Context>(kernel::OutputDestinations{options.out, options.err});
    context->scheduler().setLimits(limits);
    vm::RunResult made;
    impl->model = vm::Model::create(impl->design, made, run, std::move(context));
    if (!impl->model) {
        error = made.error.empty() ? "the model cannot be made" : made.error;
        return {};
    }
    for (const auto& port : ports) {
        const auto name = top.empty() ? port.name : sir::renamed(port.name, top, options.scope);
        const auto slot = impl->model->bind(name).value_or(sir::SlotId{sir::kNone});
        const auto words = impl->model->words(slot);
        if (words == 0) {
            error = "'" + port.name + "' is not an integral variable or net of the design";
            return {};
        }
        auto& list = port.output ? impl->outputs : impl->inputs;
        auto& total = port.output ? impl->outputWords : impl->inputWords;
        list.push_back({slot, total, words, impl->design.design().slot(slot).type});
        total += words;
    }
    impl->driven.assign(impl->inputWords, 0);
    impl->returned.assign(impl->outputWords, 0);
    impl->beforeNba.assign(impl->outputWords, 0);
    impl->lateInSlot.assign(impl->outputs.size(), false);
    // W's outputs start with the default values of their types, as M's do.
    impl->readOutputs(impl->returned);
    return std::unique_ptr<Instance>(new Instance(std::move(impl)));
}

std::size_t Instance::words(std::size_t index) const {
    const auto& s = *impl_;
    if (index < s.inputs.size()) return s.inputs[index].words;
    index -= s.inputs.size();
    return index < s.outputs.size() ? s.outputs[index].words : 0;
}

std::uint32_t Instance::width(std::size_t index) const {
    const auto& s = *impl_;
    if (index < s.inputs.size()) return s.inputs[index].type.width;
    index -= s.inputs.size();
    return index < s.outputs.size() ? s.outputs[index].type.width : 0;
}

std::size_t Instance::inputCount() const { return impl_->inputs.size(); }
std::size_t Instance::outputCount() const { return impl_->outputs.size(); }

State Instance::eval(std::uint64_t t, std::span<const std::uint64_t> inputs,
                     std::span<std::uint64_t> outputs, std::span<std::uint32_t> now,
                     std::span<std::uint32_t> afterNba) {
    auto& s = *impl_;
    std::ranges::fill(now, 0U);
    std::ranges::fill(afterNba, 0U);
    if (s.over) return State::Ended;
    const auto maskWords = (s.outputs.size() + 31) / 32;
    if (inputs.size() != s.inputWords || outputs.size() != s.outputWords ||
        now.size() < maskWords || afterNba.size() < maskWords || t < s.model->time()) {
        std::fprintf(s.options.err,
                     "kirimasim: a call of the embedded model at time %llu does not "
                     "match it\n",
                     static_cast<unsigned long long>(t));
        s.model->finish();
        s.flush();
        s.over = true;
        return State::Fatal;
    }
    if (!s.called || t > s.slotTime) std::ranges::fill(s.lateInSlot, false);
    bool running = s.model->enter(t);
    // Every changed input is driven before any process of M runs (rule 3).
    for (const auto& in : s.inputs) {
        if (!running) break;
        const auto value = inputs.subspan(in.offset, in.words);
        const auto last = std::span(s.driven).subspan(in.offset, in.words);
        if (s.called && same(value, last)) continue;
        running = s.model->drive(in.slot, value);
        std::ranges::copy(value, last.begin());
    }
    s.nbaSeen = false;
    if (running) running = s.model->settle({&Impl::atFirstNba, &s});
    s.called = true;
    s.slotTime = t;
    s.readOutputs(outputs);
    for (std::size_t i = 0; i < s.outputs.size(); ++i) {
        const auto& o = s.outputs[i];
        const auto value = outputs.subspan(o.offset, o.words);
        const auto last = std::span(s.returned).subspan(o.offset, o.words);
        if (same(value, last)) continue;
        // Rule 4: a value that differs from the one before the first NBA
        // region changed after it; the group then holds for the time slot.
        const bool late =
            s.lateInSlot[i] ||
            (s.nbaSeen && !same(value, std::span(s.beforeNba).subspan(o.offset, o.words)));
        auto& mask = late ? afterNba : now;
        mask[i / 32] |= std::uint32_t{1} << (i % 32);
        if (late) s.lateInSlot[i] = true;
        std::ranges::copy(value, last.begin());
    }
    // LIB_EXPORT_SPEC.md 2: lib-create refuses what would schedule an event
    // at a later time; one that does all the same would wait for a call
    // that may never come, so M ends here instead of going on wrongly.
    if (running && s.model->laterEvents()) {
        std::fprintf(s.options.err,
                     "kirimasim: internal error: the embedded model scheduled an event at a "
                     "later time than the host's time %llu (LIB_EXPORT_SPEC.md 2)\n",
                     static_cast<unsigned long long>(t));
        s.model->finish();
        s.flush();
        s.over = true;
        return State::Fatal;
    }
    s.flush();
    return running ? State::Running : s.endState();
}

State Instance::finish() {
    auto& s = *impl_;
    const bool ended = s.over;
    // Rule 10: M's held Postponed region and its final procedures run here,
    // once, also when M ended itself in a call (rule 6).
    s.model->finish();
    s.flush();
    return ended ? State::Ended : s.endState();
}

}  // namespace kirimasim::embed
