// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

static bool evaluatePropertyGuard(void* raw, std::uint32_t predicate) {
    const auto& binding = *static_cast<const PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    CollectionHold hold{vm};
    const auto& operands = binding.descriptor->operands;
    // The disable guard is asked for as one past the predicates, which end
    // before an optional constant site (SIR_SPEC.md 5.12).
    const auto predicates =
        operands.size() - 8 - (operands.back().kind == Operand::Kind::Const ? 1 : 0);
    const auto index = predicate == predicates ? 5U : 8U + predicate;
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

// The verified program of a concurrent property, word for word as kernel
// nodes (SIR_SPEC, "A module-scope concurrent property").
static std::optional<std::vector<kernel::PropertyNode>> propertyProgram(
    const sir::PropertyProgram& program) {
    using W = sir::PropertyWord;
    using O = kernel::PropertyOp;
    std::vector<kernel::PropertyNode> nodes;
    nodes.reserve(program.nodes.size());
    for (const auto& n : program.nodes) {
        kernel::PropertyNode k;
        k.pred = n.pred;
        k.lo = n.lo;
        k.hi = n.hi;
        k.left = n.left;
        k.right = n.right;
        switch (n.word) {
            case W::B: k.op = O::Bool; break;
            case W::True: k.op = O::True; break;
            case W::Delay: k.op = O::Delay; break;
            case W::Rep: k.op = O::Repeat; break;
            case W::Goto: k.op = O::Goto; break;
            case W::Ncons: k.op = O::NonConsecutive; break;
            case W::And: k.op = O::And; break;
            case W::Or: k.op = O::Or; break;
            case W::Isect: k.op = O::Intersect; break;
            case W::Within: k.op = O::Within; break;
            case W::Thru:
                k.op = O::Throughout;
                k.right = n.left;
                break;
            case W::First: k.op = O::FirstMatch; break;
            case W::Weak: k.op = O::Sequence; break;
            case W::Strong:
                k.op = O::Sequence;
                k.strong = true;
                break;
            case W::Not: k.op = O::Not; break;
            case W::Pand: k.op = O::PropAnd; break;
            case W::Por: k.op = O::PropOr; break;
            case W::Implies: k.op = O::Implies; break;
            case W::Iff: k.op = O::Iff; break;
            case W::Ovl: k.op = O::Overlapped; break;
            case W::Novl: k.op = O::NonOverlapped; break;
            case W::Fol: k.op = O::FollowedBy; break;
            case W::Nfol: k.op = O::NonOverlappedFollowedBy; break;
            case W::If: k.op = O::If; break;
            case W::IfElse:
                k.op = O::If;
                k.hasRight = true;
                break;
            case W::Next: k.op = O::Nexttime; break;
            case W::Snext:
                k.op = O::Nexttime;
                k.strong = true;
                break;
            case W::Always: k.op = O::Always; break;
            case W::Salways:
                k.op = O::Always;
                k.strong = true;
                break;
            case W::Event: k.op = O::Eventually; break;
            case W::Sevent:
                k.op = O::Eventually;
                k.strong = true;
                break;
            case W::Until: k.op = O::Until; break;
            case W::Suntil:
                k.op = O::Until;
                k.strong = true;
                break;
            case W::Untilw:
                k.op = O::Until;
                k.with = true;
                break;
            case W::Suntilw:
                k.op = O::Until;
                k.with = k.strong = true;
                break;
            case W::Accept: k.op = O::AcceptOn; break;
            case W::Reject: k.op = O::RejectOn; break;
            default: return std::nullopt;
        }
        nodes.push_back(k);
    }
    return nodes;
}

// $assertcontrol (20.11; ASSERTION_COVERAGE_SPEC, "Assertion control"): a
// value with x or z bits, a negative one or a control_type outside 1 to 11
// has no effect and is warned of once (UNSPECIFIED_BEHAVIOR.md L8).
bool assertControl(const sir::Instr& in) {
    const auto& ops = in.operands;
    std::uint32_t values[4] = {};
    for (std::size_t i = 0; i < 4; ++i) {
        const W4 v = value(ops[i + 1]);
        const sir::Type t = typeOf(ops[i + 1]);
        const std::uint64_t mask = t.width >= 64 ? ~0ULL : (1ULL << t.width) - 1;
        const bool negative = sir::isSigned(t) && t.width > 0 && ((v.a >> (t.width - 1)) & 1);
        if ((v.b & mask) != 0 || negative || (v.a & mask) > UINT32_MAX) {
            warnOnce(in, "$assertcontrol: an argument is negative, too large or has x or z bits; "
                         "the call has no effect");
            return true;
        }
        values[i] = static_cast<std::uint32_t>(v.a & mask);
    }
    if (values[0] < 1 || values[0] > 11) {
        warnOnce(in, "$assertcontrol: control_type " + std::to_string(values[0]) +
                         " is not a value of 1 to 11; the call has no effect");
        return true;
    }
    std::vector<kernel::AssertionTarget> targets;
    for (std::size_t i = 5; i + 1 < ops.size(); i += 2)
        targets.push_back(
            {ops[i].text == "site", static_cast<std::uint32_t>(value(ops[i + 1]).a)});
    return sched_.assertControl(values[0], values[1], values[2], values[3], targets);
}

bool bindProperty(Frame& frame, const sir::Instr& site) {
    const auto& ops = site.operands;
    kernel::PropertyBinding binding;
    binding.clock = kernelSlot(ops[1].asSlot());
    // An optional constant site comes last (SIR_SPEC.md 5.12).
    const bool hasSite = ops.back().kind == Operand::Kind::Const;
    if (hasSite) binding.site = static_cast<std::uint32_t>(value(ops.back()).a);
    const std::size_t end = ops.size() - (hasSite ? 1 : 0);
    binding.predicates = static_cast<std::uint32_t>(end - 8);
    const auto program = sir::parsePropertyProgram(ops[4].text, binding.predicates);
    if (!program) return false;
    auto nodes = propertyProgram(*program);
    if (!nodes) return false;
    binding.program = std::move(*nodes);
    binding.matches = program->sequence;
    binding.name = d_.processes[frame.process.index()].name;
    binding.disable = ops[5].kind == Operand::Kind::Subroutine;
    binding.passAction = ops[6].kind == Operand::Kind::Subroutine;
    binding.failAction = ops[7].kind == Operand::Kind::Subroutine;
    binding.test = &evaluatePropertyGuard;
    binding.action = &runPropertyAction;
    for (std::size_t i = 5; i < end; ++i) {
        if (i == 6 || i == 7 || ops[i].kind != Operand::Kind::Subroutine) continue;
        const auto& deps = depsOf(bodyOf(ops[i].asSubroutine()));
        if (deps.heap || deps.events || !deps.frames.empty() || !deps.refs.empty()) return false;
        for (const auto& read : deps.reads) {
            if (i == 5)
                binding.disableInputs.push_back(kernelSlot(read.slot));
            else {
                const auto row = std::ranges::find_if(d_.sampledInputs, [&](const auto& sample) {
                    return sample.current == read.slot ||
                           (sample.clock && (sample.clock->previous == read.slot ||
                                             std::ranges::contains(sample.clock->earlier,
                                                                   read.slot)));
                });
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
