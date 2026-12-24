// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/analysis/islands.h"
#include "kirimasim/codegen/model.h"
#include "kirimasim/front/front.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/sir/frame_layout.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/vm/vm.h"
#include <algorithm>
#include <dlfcn.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>
#include <utility>

namespace {
bool exerciseHost(const kirimasim::sir::VerifiedDesign& design,
                  const kirimasim::vm::RunOptions& options) {
    namespace vm = kirimasim::vm;
    using kirimasim::kernel::EndReason;
    vm::RunResult result;
    auto left = vm::Model::create(design, result, options);
    auto right = vm::Model::create(design, result, options);
    if (!left || !right) return false;
    const auto clk = left->bind("top.clk"), d = left->bind("top.data"), q = left->bind("top.q");
    if (!clk || !d || !q || left->bind("top.missing")) return false;
    const std::array<std::uint64_t, 1> low{0}, high{1};
    const std::array<std::uint64_t, 4> mixed{0x12345, 0x8080, 0xabcd, 0x4000};
    const std::array<std::uint64_t, 4> other{9, 0, 1, 0};
    std::array<std::uint64_t, 4> value{};
    for (auto* model : {left.get(), right.get()}) {
        if (!model->drive(*clk, low) || !model->advanceTo(0) || model->drive(*d, low) ||
            model->drive(*d, mixed, 1) || model->read(*q, value, 1))
            return false;
    }
    if (!left->drive(*d, mixed) || !right->drive(*d, other) || !left->advanceTo(2) ||
        !left->drive(*clk, high) || !left->advanceTo(2) || !left->read(*q, value) || mixed != value)
        return false;
    if (right->time() != 0 || !right->drive(*clk, high) || !right->advanceTo(0) ||
        !right->read(*q, value) || other != value)
        return false;
    if (left->advanceTo(1) || left->time() != 2 || left->advanceTo(30) || left->time() != 17 ||
        left->result().reason != EndReason::Finish || left->finish().reason != EndReason::Finish ||
        left->drive(*d, other))
        return false;
    return right->advanceTo(3) && right->finish().reason == EndReason::Quiescent &&
           right->finish().reason == EndReason::Quiescent && !right->advanceTo(17);
}
// Snapshots keep the value without retaining the live Context's observer.
template <class Table, class Grow> bool checkTableTransfers(Grow grow) {
    Table live;
    grow(live);
    std::uint64_t generation = 1;
    live.watchVariableSites(&generation);
    const Table& same = live;
    live = same;
    if (!generation) return false;
    Table snapshot = live;
    grow(snapshot);
    if (!generation) return false;

    Table other = std::move(live);
    if (generation) return false;
    generation = 1;
    grow(other);
    if (!generation) return false;
    live = other;
    if (generation) return false;
    generation = 1;
    std::uint64_t source = 1;
    other.watchVariableSites(&source);
    live = std::move(other);
    return !source && !generation;
}
// The two models share text but have independent storage and generation guards.
bool exerciseVariableSites(const kirimasim::sir::VerifiedDesign& design,
                           const kirimasim::vm::RunOptions& options, bool grow) {
    namespace k = kirimasim::kernel;
    namespace vm = kirimasim::vm;
    if (!checkTableTransfers<k::Store>(
            [](auto& table) { table.add(k::Domain::Two, 1, 1, k::Init::Zero); }) ||
        !checkTableTransfers<k::Counters>([](auto& table) {
            // Fill through at least one relocation after copying/moving the entries.
            for (int i = 0; i < 32; ++i)
                table.add(std::to_string(table.size()));
        }))
        return false;
    auto context = std::make_unique<k::Context>();
    auto& live = *context;
    vm::RunResult result;
    auto left = vm::Model::create(design, result, options, std::move(context));
    auto right = vm::Model::create(design, result, options);
    if (!left || !right || !options.variableModule) return false;
    const auto input = left->bind("top.data");
    const auto output = left->bind("top.q");
    if (!input || !output) return false;
    const auto step = [&](vm::Model& model, unsigned n, unsigned expected) {
        const std::array<std::uint64_t, 1> inputWord{n};
        std::array<std::uint64_t, 1> actual{};
        return model.drive(*input, inputWord) && model.advanceTo(n) &&
               model.read(*output, actual) && actual.front() == expected;
    };
    if (!step(*left, 1, 1) || !step(*right, 1, 1)) return false;
    // This fixture declares only plain scalar slots, without aliases.
    const k::SlotId slot{output->index()};
    const std::uint64_t forced = 7;
    if (grow)
        live.store().add(k::Domain::Two, 64, 1024, k::Init::Zero);
    else
        live.scheduler().forceFromVpi({slot}, &forced, false);
    if (!step(*left, 2, grow ? 0 : 7) || !step(*right, 2, 0)) return false;
    if (!grow) live.scheduler().forceFromVpi({slot}, &forced, true);
    if (!step(*left, 3, 1) || !step(*right, 3, 1)) return false;
    return left->finish().reason == k::EndReason::Quiescent &&
           right->finish().reason == k::EndReason::Quiescent;
}

// P4 2b and independent Contexts: a host force of an intermediate during a
// fused run. Each fused model is compared with a VM model that receives the
// same inputs and the same force, through the kernel entry VPI uses.
bool exerciseFusionHost(const kirimasim::sir::VerifiedDesign& design,
                        const kirimasim::vm::RunOptions& fused,
                        const kirimasim::vm::RunOptions& plain) {
    namespace k = kirimasim::kernel;
    namespace vm = kirimasim::vm;
    struct Run {
        k::Context* live = nullptr;
        std::unique_ptr<vm::Model> model;
    };
    const auto failed = [](const char* what) {
        std::cerr << "fusion host: " << what << '\n';
        return false;
    };
    vm::RunResult result;
    const auto make = [&](const vm::RunOptions& options) {
        auto context = std::make_unique<k::Context>();
        Run run{context.get(), nullptr};
        run.live->scheduler().enableFusionReport();
        run.model = vm::Model::create(design, result, options, std::move(context));
        return run;
    };
    Run left = make(fused), right = make(fused), leftVm = make(plain), rightVm = make(plain);
    if (!left.model || !right.model || !leftVm.model || !rightVm.model)
        return failed("model creation");
    const auto& m = *left.model;
    const auto a = m.bind("top.a"), gate = m.bind("top.gate"), mid = m.bind("top.mid");
    const std::array outputs{mid, m.bind("top.lo"), m.bind("top.side"), m.bind("top.result")};
    if (!a || !gate || !mid || std::ranges::any_of(outputs, [](auto s) { return !s; }))
        return failed("names");
    if (left.live->scheduler().fusionRegion() == UINT32_MAX ||
        right.live->scheduler().fusionRegion() == UINT32_MAX ||
        leftVm.live->scheduler().fusionRegion() != UINT32_MAX)
        return failed("binding");
    using Word = std::array<std::uint64_t, 2>;  // the A and B words of one element
    // Drive the same input into a fused model and its VM model, settle both
    // at the time, and compare every member output word for word.
    const auto step = [&](Run& run, Run& ref, std::uint64_t at, auto slot, Word value) {
        if (!run.model->drive(*slot, value) || !ref.model->drive(*slot, value) ||
            !run.model->advanceTo(at) || !ref.model->advanceTo(at))
            return failed("drive or advance");
        for (const auto s : outputs) {
            Word got{}, want{};
            if (!run.model->read(*s, got) || !ref.model->read(*s, want) || got != want)
                return failed("a member output differs from the VM");
        }
        return true;
    };
    const Word forced{0b0101, 0};
    const auto force = [&](Run& run, bool release) {
        run.live->scheduler().forceFromVpi({k::SlotId{mid->index()}}, forced.data(), release);
    };
    const auto counts = [](const Run& run) { return run.live->scheduler().fusionCounts(); };
    const Word zero{0, 0}, one{1, 0}, unknown{0b1011, 0b1010};
    if (!step(left, leftVm, 0, a, zero) || !step(left, leftVm, 0, gate, zero) ||
        !step(right, rightVm, 0, a, zero) || !step(right, rightVm, 0, gate, one) ||
        !step(left, leftVm, 1, gate, one) || !step(left, leftVm, 2, a, Word{0b1011, 0}))
        return false;
    const auto before = counts(left);
    if (!before.calls || before.observerFallbacks) return failed("no fused batch before the force");
    // While a slot is held, a batch keeps the ordinary path; the other
    // Context keeps fusing.
    force(left, false);
    force(leftVm, false);
    if (!step(left, leftVm, 3, a, Word{0b0111, 0}) || !step(left, leftVm, 4, a, unknown) ||
        !step(right, rightVm, 3, a, Word{0b0111, 0}) || !step(right, rightVm, 4, a, unknown))
        return false;
    Word held{};
    if (!left.model->read(*mid, held) || held != forced) return failed("the force did not hold");
    const auto during = counts(left), other = counts(right);
    if (during.calls != before.calls || during.observerFallbacks < 2)
        return failed("a batch was fused while a slot was held");
    if (other.observerFallbacks || other.calls < 3)
        return failed("the other Context stopped fusing");
    force(left, true);
    force(leftVm, true);
    if (!step(left, leftVm, 5, a, Word{0b0110, 0}) || !step(left, leftVm, 6, gate, zero) ||
        !step(right, rightVm, 5, gate, zero))
        return false;
    if (counts(right).calls <= other.calls) return failed("the other Context stopped fusing");
    for (Run* run : {&left, &right, &leftVm, &rightVm})
        if (run->model->finish().reason != k::EndReason::Quiescent) return failed("finish");
    return true;
}
}  // namespace

int main(int argc, char** argv) try {
    namespace a = kirimasim::analysis;
    namespace k = kirimasim::kernel;
    namespace vm = kirimasim::vm;
    if (argc < 3) return 2;
    std::optional<kirimasim::sir::VerifiedDesign> input;
    if (std::string_view{argv[1]}.ends_with(".sir")) {
        std::ifstream file(argv[1]);
        std::string text{std::istreambuf_iterator<char>{file}, {}};
        input = kirimasim::sir::parse1(text).verified;
    } else {
        const std::array<std::string, 1> sources{argv[1]};
        auto compiled = kirimasim::front::compile(sources);
        if (!compiled.verified) std::cerr << compiled.diagnostics;
        input = std::move(compiled.verified);
    }
    if (!input) return 2;
    const auto& verified = *input;
    const auto& design = verified.design();
    auto table = a::analyzeIslands(verified);
    if (!table) return 2;
    const bool emitCheck = std::string_view{argv[2]} == "emit-site-check";
    const auto emitted = kirimasim::codegen::emitModel(
        verified, *table, 1000000000, false, {.includeOrdinary = true, .checkFusion = emitCheck});
    if (std::string_view{argv[2]} == "islands-only") {
        std::cout << kirimasim::codegen::emitModel(verified, *table, 1000000000, false).source;
        return 0;
    }
    if (emitted.bodies.empty()) return 2;
    if (std::string_view{argv[2]} == "stale") {
        if (!table->key.design) return 2;
        table->key.design->front() ^= 1;
        return kirimasim::codegen::emitModel(verified, *table, 1000000000, false).bodies.empty()
                   ? 0
                   : 1;
    }
    if (std::string_view{argv[2]} == "emit" || emitCheck) {
        std::cout << emitted.source;
        return std::cout ? 0 : 2;
    }
    const auto known = kirimasim::codegen::emitKnownModel(verified, *table, 1000000000, false);
    if (std::string_view{argv[2]} == "emit-known") {
        std::cout << known.model.source;
        return std::cout ? 0 : 2;
    }
    using Library = std::unique_ptr<void, int (*)(void*)>;
    const auto load = [&](const char* path, Library& library,
                          const auto& bodyIds) -> const kirima_module_table* {
        library.reset(dlopen(path, RTLD_NOW | RTLD_LOCAL));
        if (!library) {
            std::cerr << dlerror() << '\n';
            return nullptr;
        }
        auto query = reinterpret_cast<kirima_module_query_fn>(
            dlsym(library.get(), "kirima_get_module_table"));
        const auto* api = kirima_get_kernel_api();
        if (!query) return nullptr;
        const auto* module = query(api->abi_major, api->abi_minor);
        kirima_model_identity identity{1, KIRIMA_MODEL_LAYOUT_64_V1, {}};
        std::ranges::copy(*table->key.design, identity.design_sha256);
        // Bodies that wait keep their frame in the payload, as the driver lays it out.
        std::vector<kirima_model_layout> layouts;
        std::vector<std::vector<kirima_model_field>> fields(bodyIds.size());
        layouts.reserve(bodyIds.size());
        for (auto id : bodyIds) {
            auto& rows = fields[layouts.size()];
            const auto collect = [](void* raw, const kirimasim::sir::FrameVar&,
                                    const kirimasim::sir::FrameFieldLayout& f) {
                static_cast<std::vector<kirima_model_field>*>(raw)->push_back(
                    {f.offset.value_or(UINT64_MAX), f.logicalOffset, f.size, f.elements,
                     f.id.index(), f.chunksPerElement});
            };
            const auto layout =
                kirimasim::sir::framePayloadLayout(design.process(id).frame, collect, &rows);
            if (!layout) return nullptr;
            layouts.push_back({KIRIMA_MODEL_PROCESS, id.index(),
                               static_cast<std::uint32_t>(rows.size()),
                               kirimasim::sir::kFrameCellAlignment, layout->bytes,
                               layout->logicalBytes, rows.data()});
        }
        return kirima_validate_module(api, module, &identity, layouts.data(),
                                      static_cast<uint32_t>(layouts.size())) == KIRIMA_MODULE_OK
                   ? module
                   : nullptr;
    };
    Library four(nullptr, dlclose), two(nullptr, dlclose);
    const kirima_module_table *model = nullptr, *knownModel = nullptr;
    if (std::string_view{argv[2]} != "vm") {
        model = load(argv[2], four, emitted.bodies);
        if (!model) return 2;
    }
    if (argc > 4) {
        knownModel = load(argv[4], two, known.model.bodies);
        if (!knownModel) return 2;
    }
    k::Context ctx;
    vm::RunOptions options;
    options.maxSteps = 1000000000;
    const std::string_view mode = argc > 3 ? argv[3] : "";
    options.tierCheck = mode == "check" || mode.starts_with("check-");
    options.plusargs.push_back("n=32");
    if (knownModel)
        for (const auto& guard : known.guards)
            options.knownIslands.push_back({guard.island, guard.inputs});
    std::size_t m = 0, km = 0;
    for (const auto& row : table->members) {
        vm::IslandMember member{row.process, row.island, row.level,
                                a::islandSensitivity(design, design.process(row.process))};
        if (model && m < emitted.bodies.size() && row.process == emitted.bodies[m])
            member.native = model->bodies[m++].resume;
        if (knownModel && km < known.model.bodies.size() && row.process == known.model.bodies[km])
            member.nativeKnown = knownModel->bodies[km++].resume;
        options.islands.push_back(std::move(member));
    }
    if (model && m < emitted.bodies.size()) {
        // Ordinary bodies follow the island members: an always @* body, or a
        // body that waits and runs some of its entries on the VM.
        options.combinationalBodies.resize(design.processes.size());
        options.waitingCallers.resize(design.processes.size());
        for (; m < emitted.bodies.size(); ++m) {
            const auto id = emitted.bodies[m];
            if (std::ranges::binary_search(emitted.waitingCallers, id))
                options.waitingCallers[id.index()] = &model->bodies[m];
            else
                options.combinationalBodies[id.index()] = model->bodies[m].resume;
        }
        options.generatedEntries.resize(design.processes.size());
        for (const auto& entries : emitted.waitEntries)
            options.generatedEntries[entries.process.index()] = entries.generated;
    }
    if (mode.ends_with("grow-sites") || mode.ends_with("force-sites")) {
        if (!model || model->table_bytes < sizeof(kirima_site_module_v1)) return 2;
        options.variableModule = reinterpret_cast<const kirima_site_module_v1*>(model);
        return exerciseVariableSites(verified, options, mode.ends_with("grow-sites")) ? 0 : 1;
    }
    if (argc > 3 && std::string_view{argv[3]} == "host")
        return exerciseHost(verified, options) ? 0 : 1;
    if (mode == "fusion-host" || mode == "fusion-serial" || mode == "fusion-workers") {
        if (!model || !model->table_bytes || model->table_bytes < sizeof(kirima_fusion_module))
            return 2;
        const auto& extension = *reinterpret_cast<const kirima_fusion_module*>(model);
        if (extension.service.id != KIRIMA_SERVICE_FUSION || !extension.fusion.evaluate) return 2;
        options.combFusion = &extension.fusion;
        if (mode == "fusion-host") {
            vm::RunOptions plain;
            plain.maxSteps = options.maxSteps;
            return exerciseFusionHost(verified, options, plain) ? 0 : 1;
        }
    }
    const bool workers =
        mode == "fusion-workers" || mode == "continuous-workers" || mode == "wide-workers";
    if (workers) options.simThreads = 4;
    const auto result = vm::run(verified, ctx, options);
    if (workers && std::thread::hardware_concurrency() > 1) {
        const auto& activity = ctx.scheduler().parallelActivity();
        if (mode == "wide-workers" && (activity.largestGroup <= 64 || !activity.certifiedPairs ||
                                       activity.workerStarts < activity.dispatches)) {
            std::cerr << "missing wide independent group, largest " << activity.largestGroup
                      << '\n';
            return 1;
        }
        if (!activity.workerEvaluations || !activity.committed ||
            (mode == "fusion-workers") != (activity.fusedCommitted != 0)) {
            std::cerr << "expected worker activity for " << mode << '\n';
            return 1;
        }
    }
    ctx.output().flush();
    std::cout << ctx.counters().toJson();
    if (result.reason == k::EndReason::Internal) {
        std::cerr << result.error << '\n';
        return 3;
    }
    return result.reason == k::EndReason::Quiescent || result.reason == k::EndReason::Finish ? 0
                                                                                             : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 3;
}
