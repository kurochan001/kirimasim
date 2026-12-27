// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

static bool evaluatePropertyGuard(void* raw, std::uint32_t predicate) {
    const auto& binding = *static_cast<const PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    CollectionHold hold{vm};
    const auto& operands = binding.descriptor->operands;
    // The disable guard is asked for as one past the predicates.
    const auto index = predicate == binding.subroutines ? 5U : 8U + predicate;
    std::uint64_t steps = 0;
    const auto result = vm.guard(frame, operands[index].asSubroutine(), steps);
    vm.counters_.increment(vm.cInstrs_, steps);
    return result.value_or(false);
}

// The local variables of a property live in hidden slots that only its
// guards and items read. Before one runs, the slots take the valuation of
// its thread; an unassigned local reads as the default of its type.
void loadPropertyLocals(PropertyRuntime& binding, std::span<const std::uint64_t> valuation) {
    if (std::ranges::equal(binding.loaded, valuation)) return;
    binding.loaded.assign(valuation.begin(), valuation.end());
    std::size_t at = 1;
    for (std::size_t i = 0; i < binding.locals.size(); ++i) {
        const auto slot = binding.locals[i];
        const auto& layout = store_.layout(slot);
        const auto chunks = binding.chunks[i];
        const bool assigned = ((valuation[0] >> i) & 1) != 0;
        const bool four = layout.domain == kernel::Domain::Four;
        std::uint64_t* p = store_.element(slot, 0);
        for (std::uint32_t k = 0; k < chunks; ++k) {
            const unsigned bits = k + 1 < chunks ? 64 : layout.width - 64 * k;
            const std::uint64_t mask =
                bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
            const bool x = !assigned && four && !store_.approximateTwoState();
            const std::size_t w = 2 * std::size_t{k};
            const std::uint64_t a = assigned ? valuation[at + w] & mask : x ? mask : 0;
            const std::uint64_t b = assigned ? valuation[at + w + 1] & mask : x ? mask : 0;
            if (four) {
                p[w] = a;
                p[w + 1] = b;
            } else {
                p[k] = a;
            }
        }
        at += 2 * std::size_t{chunks};
    }
}

static bool evaluatePropertyGuardIn(void* raw, std::uint32_t predicate,
                                    std::span<const std::uint64_t> valuation) {
    auto& binding = *static_cast<PropertyRuntime*>(raw);
    binding.frame->vm->loadPropertyLocals(binding, valuation);
    return evaluatePropertyGuard(raw, predicate);
}

// (1, v = e): the value of e under the valuation, in v's chunks.
static void applyPropertyItem(void* raw, std::uint32_t item,
                              std::span<const std::uint64_t> valuation,
                              std::span<std::uint64_t> value) {
    auto& binding = *static_cast<PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    CollectionHold hold{vm};
    vm.loadPropertyLocals(binding, valuation);
    const auto g = binding.descriptor->operands[8 + item].asSubroutine();
    std::uint64_t steps = 0;
    W4 ret{0, 0};
    if (vm.runWaiter(frame, g, steps, ret)) {
        const auto chunks = value.size() / 2;
        const W4* words = chunks > 1 ? vm.retWide_.data() : &ret;
        for (std::size_t k = 0; k < chunks; ++k) {
            value[2 * k] = words[k].a;
            value[2 * k + 1] = words[k].b;
        }
    }
    vm.counters_.increment(vm.cInstrs_, steps);
}

// A subroutine call of a match item, in the Reactive region, its arguments
// read with the valuation of its end point (16.11).
static void runPropertyCall(void* raw, std::uint32_t item,
                            std::span<const std::uint64_t> valuation) {
    auto& binding = *static_cast<PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    std::uint64_t steps = 0;
    const auto& site = *binding.descriptor;
    CollectionHold hold{vm};
    try {
        vm.loadPropertyLocals(binding, valuation);
        vm.callWith(frame, site, site.operands[8 + item].asSubroutine(), {}, steps);
    } catch (const StorageFailure& failure) {
        vm.frameStatus(failure.error);
    } catch (const std::bad_alloc&) {
        vm.sched_.outOfMemory();
    } catch (const std::length_error&) {
        vm.sched_.outOfMemory();
    }
    vm.counters_.increment(vm.cInstrs_, steps);
}

static void runPropertyAction(void* raw, bool pass, std::span<const std::uint64_t> captured) {
    auto& binding = *static_cast<PropertyRuntime*>(raw);
    auto& frame = *binding.frame;
    auto& vm = *frame.vm;
    std::uint64_t steps = 0;
    const auto& site = *binding.descriptor;
    CollectionHold hold{vm};
    try {
        if (!captured.empty()) vm.loadPropertyLocals(binding, captured);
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
static std::optional<std::vector<kernel::PropertyNode>>
propertyProgram(const sir::PropertyProgram& program) {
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
        k.clock = n.clock;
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
            case W::Aaccept:
                k.op = O::AcceptOn;
                k.async = true;
                break;
            case W::Areject:
                k.op = O::RejectOn;
                k.async = true;
                break;
            case W::Prop: k.op = O::Named; break;
            case W::Rec: k.op = O::Again; break;
            case W::Assign: k.op = O::Assign; break;
            case W::Call: k.op = O::Call; break;
            case W::Scope: k.op = O::Scope; break;
            case W::Detect: k.op = O::Detect; break;
            case W::Ends: k.op = O::Ends; break;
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
        targets.push_back({ops[i].text == "site", static_cast<std::uint32_t>(value(ops[i + 1]).a)});
    return sched_.assertControl(static_cast<kernel::AssertionControl>(values[0]), values[1],
                                values[2], values[3], targets);
}

// The property of a site, and the values that one attempt of it keeps from
// the pairs of a local and a value in [at, end) (16.14.6.1).
const PropertyRuntime* propertyInstance(const sir::Process& p, const sir::Instr& in,
                                        std::size_t site, std::size_t at, std::size_t end,
                                        std::vector<std::uint64_t>& captured) {
    const auto& ops = in.operands;
    const auto wanted = static_cast<std::uint32_t>(value(ops[site]).a);
    const auto* found = wanted < propertyOfSite_.size() ? propertyOfSite_[wanted] : nullptr;
    if (!found) {
        fail(p, "an instance of no property");
        return nullptr;
    }
    if (at < end) {
        std::size_t words = 1;
        for (const auto chunks : found->chunks)
            words += 2 * std::size_t{chunks};
        captured.assign(words, 0);
    }
    for (; at < end; at += 2) {
        const auto local = static_cast<std::uint32_t>(value(ops[at]).a);
        if (local >= found->chunks.size()) {
            fail(p, "a value of no local of its property");
            return nullptr;
        }
        std::size_t word = 1;
        for (std::uint32_t i = 0; i < local; ++i)
            word += 2 * std::size_t{found->chunks[i]};
        std::vector<W4> kept(found->chunks[local]);
        readOperand(ops[at + 1], kept.data(), found->chunks[local]);
        for (const W4& w : kept) {
            captured[word++] = w.a;
            captured[word++] = w.b;
        }
        captured[0] |= std::uint64_t{1} << local;
    }
    return found;
}

bool queueProperty(Frame& f, const sir::Process& p, const sir::Instr& in) {
    const auto& ops = in.operands;
    std::size_t at = 2;
    std::uint32_t assertion = kernel::kNone;
    if (at < ops.size() && ops[at].kind == Operand::Kind::Scope) assertion = ops[at++].id;
    std::vector<std::uint64_t> captured;
    const auto* property = propertyInstance(p, in, 1, at, ops.size(), captured);
    if (!property || !property->id) return false;
    sched_.queueProperty(f.kernelId, *property->id, std::move(captured), assertion);
    return true;
}

// The process waits for one attempt, and goes on at the block of its result
// (16.17).
bool expectProperty(Frame& f, const sir::Process& p, const sir::Instr& in) {
    std::vector<std::uint64_t> captured;
    const auto* property = propertyInstance(p, in, 0, 1, in.operands.size() - 3, captured);
    if (!property || !property->id) return false;
    f.expecting = &in;
    const auto ended = [](void* frame, kernel::Scheduler::ExpectEnd how) {
        auto& waiting = *static_cast<Frame*>(frame);
        const auto& ops = waiting.expecting->operands;
        resumeAt(waiting) = ops[ops.size() - 3 + static_cast<std::size_t>(how)].asBlock();
    };
    sched_.expectProperty(f.kernelId, *property->id, std::move(captured), ended, &f);
    return true;
}

// The free variables of a checker instance and its assume set (17.7.2).
bool bindFreeSet(const sir::Process& p) {
    const auto& ops = p.blocks[0].instrs[0].operands;
    kernel::FreeSetBinding binding;
    binding.random = &initRngs_[p.instance.index()];
    std::size_t i = 1;
    for (; i < ops.size() && ops[i].kind == Operand::Kind::Slot; ++i) {
        const auto count =
            ops[i].numElems != 0
                ? ops[i].numElems
                : static_cast<std::uint32_t>(sir::elementCount(d_.slot(ops[i].asSlot())));
        for (std::uint32_t k = 0; k < count; ++k)
            binding.variables.push_back({kernelSlot(ops[i].asSlot()), ops[i].firstElem + k});
    }
    for (; i < ops.size(); ++i) {
        const auto site = static_cast<std::uint32_t>(value(ops[i]).a);
        const auto* found = site < propertyOfSite_.size() ? propertyOfSite_[site] : nullptr;
        if (!found || !found->id) return false;
        binding.assumptions.push_back(*found->id);
    }
    return sched_.addFreeSet(std::move(binding));
}

bool bindProperty(Frame& frame, const sir::Instr& site) {
    const auto& ops = site.operands;
    kernel::PropertyBinding binding;
    const auto parts = sir::propertyOperands(ops);
    // A null event never occurs (15.5.5.1).
    const auto eventOf = [&](kernel::SlotId slot) {
        const auto handle = *store_.element(slot, 0);
        return handle == 0 ? kernel::EventId{kernel::kNone}
                           : kernel::EventId{static_cast<std::uint32_t>(handle - 1)};
    };
    const auto addClock = [&](std::size_t i) {
        auto& clock = binding.clocks.emplace_back();
        clock.slot = kernelSlot(ops[i].asSlot());
        if (ops[i + 1].text == "event") clock.event = eventOf(clock.slot);
    };
    addClock(1);
    for (std::size_t i = parts.clocks; i < parts.future; i += 2)
        addClock(i);
    // The samples that wait for the next tick of the global clock (16.9.4), by
    // the slot where the predicates read them.
    std::map<sir::SlotId, sir::SlotId> kept;
    if (parts.future < ops.size()) {
        auto& future = binding.future.emplace();
        future.tick = eventOf(kernelSlot(ops[parts.future + 1].asSlot()));
        for (std::size_t i = parts.future + 2; i + 1 < ops.size(); i += 2) {
            const auto from = ops[i].asSlot(), to = ops[i + 1].asSlot();
            future.kept.emplace_back(kernelSlot(from), kernelSlot(to));
            kept.emplace(to, from);
        }
    }
    const bool hasSite = parts.site != parts.clocks;
    if (hasSite) binding.site = static_cast<std::uint32_t>(value(ops[parts.site]).a);
    const std::size_t end = parts.site, locals = parts.locals;
    binding.predicates = static_cast<std::uint32_t>(locals - 8);
    std::vector<kernel::SlotId> localSlots;
    std::vector<std::uint32_t> chunks;
    for (std::size_t i = locals; i < end; ++i) {
        if (ops[i].kind != Operand::Kind::Slot) return false;
        const auto slot = kernelSlot(ops[i].asSlot());
        const auto& layout = store_.layout(slot);
        if (layout.domain != kernel::Domain::Two && layout.domain != kernel::Domain::Four)
            return false;
        localSlots.push_back(slot);
        chunks.push_back(kernel::wordsFor(layout.width));
    }
    const auto program = sir::parsePropertyProgram(
        ops[4].text, binding.predicates, nullptr, static_cast<std::uint32_t>(localSlots.size()),
        static_cast<std::uint32_t>(binding.clocks.size()));
    if (!program) return false;
    // The items that call: they run as actions do, not as guards.
    std::vector<bool> calls(binding.predicates, false);
    for (const auto& n : program->nodes)
        if (n.word == sir::PropertyWord::Call) calls[n.pred] = true;
    auto nodes = propertyProgram(*program);
    if (!nodes) return false;
    binding.program = std::move(*nodes);
    binding.matches = program->sequence;
    binding.name = d_.processes[frame.process.index()].name;
    const std::string_view directive = ops[3].text;
    binding.queued = directive.starts_with("queued ");
    binding.expect = directive == "expect";
    binding.cover = directive.ends_with("cover");
    if (directive == "detect") {
        const auto handle = *store_.element(kernelSlot(ops[6].asSlot()), 0);
        if (handle == 0) return false;
        binding.matchEvent = kernel::EventId{static_cast<std::uint32_t>(handle - 1)};
    }
    binding.source = {site.loc.file, site.loc.line, site.loc.column};
    binding.disable = ops[5].kind == Operand::Kind::Subroutine;
    binding.passAction = ops[6].kind == Operand::Kind::Subroutine;
    binding.failAction = ops[7].kind == Operand::Kind::Subroutine;
    binding.test = &evaluatePropertyGuard;
    binding.action = &runPropertyAction;
    binding.call = &runPropertyCall;
    if (!localSlots.empty()) {
        binding.localChunks = chunks;
        binding.testIn = &evaluatePropertyGuardIn;
        binding.apply = &applyPropertyItem;
    }
    for (std::size_t i = 5; i < locals; ++i) {
        if (i == 6 || i == 7 || ops[i].kind != Operand::Kind::Subroutine) continue;
        if (i >= 8 && calls[i - 8]) continue;
        const auto& deps = depsOf(bodyOf(ops[i].asSubroutine()));
        if (deps.events || !deps.frames.empty() || !deps.refs.empty()) return false;
        if (i == 5) {
            if (deps.heap) return false;
            for (const auto& read : deps.reads)
                binding.disableInputs.push_back(kernelSlot(read.slot));
            continue;
        }
        // What the predicate reads itself: private samples, also those of
        // containers, so it has no sensitivity to writes on the live heap. A
        // function that it calls reads static variables as they are when it
        // runs (16.5.1).
        for (const auto& block : d_.subroutines[ops[i].id].blocks)
            for (const auto& in : block.instrs) {
                if (in.op != Op::Load && in.op != Op::LoadElem) continue;
                const auto read = in.operands.front().asSlot();
                if (std::ranges::contains(localSlots, kernelSlot(read))) continue;
                const auto from = kept.find(read);
                const auto slot = from == kept.end() ? read : from->second;
                const auto row = std::ranges::find_if(d_.sampledInputs, [&](const auto& sample) {
                    return sample.current == slot ||
                           (sample.clock && (sample.clock->previous == slot ||
                                             std::ranges::contains(sample.clock->earlier, slot)));
                });
                if (row != d_.sampledInputs.end())
                    binding.sampledInputs.push_back(kernelSlot(row->source.slot));
                else if (sir::isClockingInput(d_, read))
                    // The block samples it (16.18); read as it is now.
                    binding.sampledInputs.push_back(kernelSlot(read));
                else
                    return false;
            }
    }
    auto& runtime = propertyBindings_.emplace_back(PropertyRuntime{
        &frame, &site, {}, binding.predicates, std::move(localSlots), std::move(chunks), {}});
    if (hasSite && binding.site < d_.assertionSites.size()) {
        propertyOfSite_.resize(d_.assertionSites.size(), nullptr);
        propertyOfSite_[binding.site] = &runtime;
    }
    binding.frame = &runtime;
    runtime.id = sched_.addProperty(std::move(binding));
    return runtime.id.has_value();
}
