// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

static bool evaluatePropertyGuard(void* raw, std::uint32_t predicate) {
    const auto& binding = *static_cast<const PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    CollectionHold hold{vm};
    const auto& operands = binding.descriptor->operands;
    const auto index = predicate == operands.size() - 8 ? 5U : 8U + predicate;
    std::uint64_t steps = 0;
    const auto result = vm.guard(frame, operands[index].asSubroutine(), steps);
    vm.counters_.increment(vm.cInstrs_, steps);
    return result.value_or(false);
}

static void runPropertyAction(void* raw, bool pass) {
    const auto& binding = *static_cast<const PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    std::uint64_t steps = 0;
    const auto& site = *binding.descriptor;
    CollectionHold hold{vm};
    try {
        vm.callWith(frame, site, site.operands[pass ? 6 : 7].asSubroutine(), {}, steps);
    } catch (const StorageFailure& failure) {
        vm.frameStatus(failure.error);
    } catch (const std::bad_alloc&) {
        vm.sched_.outOfMemory();
    } catch (const std::length_error&) {
        vm.sched_.outOfMemory();
    }
    vm.counters_.increment(vm.cInstrs_, steps);
}

bool bindProperty(Frame& frame, const sir::Instr& site) {
    const auto& ops = site.operands;
    kernel::PropertyBinding binding;
    binding.clock = kernelSlot(ops[1].asSlot());
    binding.next = ops[4].text == "next";
    binding.predicates = static_cast<std::uint32_t>(ops.size() - 8);
    binding.disable = ops[5].kind == Operand::Kind::Subroutine;
    binding.passAction = ops[6].kind == Operand::Kind::Subroutine;
    binding.failAction = ops[7].kind == Operand::Kind::Subroutine;
    binding.test = &evaluatePropertyGuard;
    binding.action = &runPropertyAction;
    for (std::size_t i = 5; i < ops.size(); ++i) {
        if (i == 6 || i == 7 || ops[i].kind != Operand::Kind::Subroutine) continue;
        const auto& deps = depsOf(bodyOf(ops[i].asSubroutine()));
        if (deps.heap || deps.events || !deps.frames.empty() || !deps.refs.empty()) return false;
        for (const auto& read : deps.reads) {
            if (i == 5)
                binding.disableInputs.push_back(kernelSlot(read.slot));
            else {
                const auto row =
                    std::ranges::find(d_.sampledInputs, read.slot, &sir::SampledInput::current);
                if (row == d_.sampledInputs.end()) return false;
                binding.sampledInputs.push_back(kernelSlot(row->source.slot));
            }
        }
    }
    auto& runtime = propertyBindings_.emplace_back(PropertyRuntime{&frame, &site, {}});
    binding.frame = &runtime;
    runtime.id = sched_.addProperty(std::move(binding));
    return runtime.id.has_value();
}
