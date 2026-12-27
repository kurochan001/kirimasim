// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/// The instances of the design and the points that each has: what the
/// functions of clause 40 ask, made at the first call.
kernel::CoverageAccess& coverageAccess() {
    if (coverageAccess_) return *coverageAccess_;
    using Type = kernel::CoverageAccess::Type;
    auto& access = coverageAccess_.emplace(context_.coverage(), store_, &identifyPoint, &d_);
    const auto selected = sir::selectCodeScopes(d_, d_.codeScopes).selected;
    std::map<std::string_view, std::uint32_t> rows;
    for (std::uint32_t i = 0; i < d_.instances.size(); ++i) {
        const auto& instance = d_.instances[i];
        rows.emplace(instance.scopeName, i);
        access.addScope(instance.scopeName, instance.parent.index(),
                        !sir::inHierarchy(instance.kind), selected[i]);
    }
    for (const auto& definition : d_.coverageDefinitions) {
        std::vector<std::uint32_t> scopes;
        scopes.reserve(definition.instances.size());
        for (const auto id : definition.instances)
            scopes.push_back(id.index());
        access.addDefinition(definition.name, std::move(scopes));
    }
    for (std::uint32_t i = 0; i < d_.codePoints.size(); ++i) {
        const auto& point = d_.codePoints[i];
        const auto type = point.kind == "line"        ? std::optional(Type::Statement)
                          : point.kind == "toggle"    ? std::optional(Type::Toggle)
                          : point.kind == "fsm"       ? std::optional(Type::FsmState)
                          : point.kind == "assertion" ? std::optional(Type::Assertion)
                                                      : std::nullopt;
        // Code outside every instance belongs to none.
        if (!type || point.instance.empty()) continue;
        const auto scope = rows.at(point.instance);
        const std::string_view arm = point.arm;
        if (point.reason == "unpacked" || point.reason == "array" || point.reason == "no-storage")
            access.addUnmeasured(*type, scope);
        else if (point.reason.empty())
            access.addPoint(
                *type, scope, i,
                type == Type::Statement || arm.starts_with("rise@") ||
                    arm == sir::kAssertionArms.front() ||
                    (arm.starts_with("state@") && arm != "state@other" && arm != "state@unknown"));
    }
    for (const auto& toggle : d_.codeToggles)
        access.addSignal(kernelSlot(toggle.slot), rows.at(d_.codePoints[toggle.first].instance),
                         toggle.first);
    return access;
}
/// A point as a saved file names it: by its instance, its place and its arm.
static std::string identifyPoint(const void* design, std::uint32_t index) {
    const auto& d = *static_cast<const sir::Design*>(design);
    const auto& point = d.codePoints[index];
    auto name = point.instance + '\t' + d.sources[point.loc.file] + ':' +
                std::to_string(point.loc.line) + ':' + std::to_string(point.loc.column) + '\t' +
                std::to_string(point.ordinal) + '\t' + point.arm;
    std::ranges::replace(name, '\n', ' ');
    return name;
}

/// $coverage_control and the others of 40.3.2.
std::int32_t coverageFunction(const sir::Instr& in, SysTask task) {
    const auto& ops = in.operands;
    auto& access = coverageAccess();
    const auto number = [&](std::size_t n) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(value(ops[n]).a));
    };
    const auto text = [&](std::size_t n) { return strings_.get(value(ops[n]).a); };
    if (task == SysTask::CoverageSave) return access.save(number(1), text(2));
    if (task == SysTask::CoverageMerge) return access.merge(number(1), text(2));
    kernel::CoverageAccess::Target target;
    if (typeOf(ops[4]).kind == sir::TypeKind::String)
        target.name = text(4);
    else
        target.scope = static_cast<std::uint32_t>(value(ops[4]).a);
    if (task == SysTask::CoverageControl)
        return access.control(number(1), number(2), number(3), target);
    return (value(ops[1]).a & 1) != 0 ? access.covered(number(2), number(3), target)
                                      : access.maximum(number(2), number(3), target);
}

/// The elements of the queues and dynamic arrays that bins read, by operand.
using CoverageArrays = std::map<const Operand*, std::vector<sir::BinValue>>;

/// Reads those of an operand (19.5.1.2).
bool coverageElements(Frame& f, const sir::Instr& in, const Operand& op, CoverageArrays& arrays) {
    const auto element = d_.types[typeOf(op).detail.index()].value;
    const kernel::ContainerToken token{value(op).a};
    const auto heapType = valueHeapType(typeOf(op), token);
    if (!heapStatus(f, in, heapType.status)) return false;
    const auto size = heap_.size(heapType.value, token);
    if (!heapStatus(f, in, size.status)) return false;
    auto& out = arrays[&op];
    out.reserve(size.value);
    std::vector<W4> cell(chunksOf(element));
    for (std::uint64_t n = 0; n < size.value; ++n) {
        if (!heapStatus(f, in,
                        heap_.read(heapType.value, token, static_cast<std::int64_t>(n), cell)))
            return false;
        std::vector<std::uint64_t> a, b;
        for (const auto& word : cell) {
            a.push_back(word.a);
            b.push_back(word.b);
        }
        out.push_back(
            sir::BinValue::of(element.width, sir::isSigned(element), std::move(a), std::move(b)));
    }
    return true;
}

/// What reads the operands of a declaration.
auto coverageOperandReader() {
    return [this](const Operand& op) {
        const auto type = typeOf(op);
        std::vector<std::uint64_t> a, b;
        for (const auto& word : chunks(op)) {
            a.push_back(word.a);
            b.push_back(word.b);
        }
        return detail::BinOperand{
            sir::BinValue::of(type.width, sir::isSigned(type), std::move(a), std::move(b)),
            sir::isFourState(type)};
    };
}

/// Gives a point the bins that its declarations make of the values of the
/// operands (19.3, 19.5), or ends the run with the error of a declaration.
bool coverageBins(const sir::Process& process,
                  const sir::CoverageItemGroups::Declared& declared,
                  const CoverageArrays& arrays, kernel::CoverageItem& item,
                  std::vector<std::uint32_t>& counted) {
    auto point = detail::readDeclaredPoint(
        declared, coverageOperandReader(), [&](const Operand& op) { return arrays.at(&op); });
    const auto error = detail::layOutCoverageBins(declared, point, item);
    for (const auto& [source, text] : point.warnings) {
        if (context_.requested() || !coverageWarned_.insert(source).second) continue;
        output_.message(d_.sources[source[0]] + ":" + std::to_string(source[1]) + ":" +
                        std::to_string(source[2]) + ": warning: " + text);
    }
    if (error) coverageError(process, error->source, error->text);
    counted = std::move(point.counted);
    return !error;
}

/// The items of a covergroup that a construction makes, and for those whose
/// bins it lays out the declaration of each bin.
struct CoverageItemsMade {
    std::vector<kernel::CoverageItem> items;
    std::vector<std::vector<std::uint32_t>> counted;
};

/// Adds the item of a record of `ops`, but for the bins that a cross makes of
/// its declarations.
bool coverageItem(const sir::Process& process, std::span<const Operand> ops,
                  const sir::CoverageItemRecord& record, const CoverageArrays& arrays,
                  CoverageItemsMade& made) {
    const auto j = record.at;
    const auto arg = [&](std::size_t n) { return value(ops[n]).a; };
    kernel::CoverageItem item;
    item.label = ops[j].text;
    for (std::size_t k = 0; k < item.source.size(); ++k)
        item.source[k] = static_cast<std::uint32_t>(arg(j + 1 + k));
    const auto i = j + 4;
    item.bins = static_cast<std::uint32_t>(arg(i));
    item.threshold = static_cast<std::uint32_t>(arg(i + 1));
    item.weight = static_cast<std::uint32_t>(arg(i + 2));
    const auto& groups = record.groups;
    item.counted = !groups.onlyInCrosses;
    for (const auto& run : groups.names)
        item.names.push_back({run.text, run.count, run.first, run.size});
    if (arg(i + 3) != UINT32_MAX) {
        auto& cross = item.cross.emplace();
        cross.points = groups.crossPoints;
        if (cross.points.empty())
            cross.points = {static_cast<std::uint32_t>(arg(i + 3)),
                            static_cast<std::uint32_t>(arg(i + 4))};
        for (const auto& bin : groups.crossBins)
            cross.bins.push_back({static_cast<kernel::CoverageCrossBin::Role>(bin.role),
                                  bin.name, bin.guard, bin.boxes});
        cross.retainAutomatic = !groups.withoutAutomatic;
    }
    bool ordered = false;
    const auto ranges = [&](const sir::CoverageRangeList& list) {
        std::vector<kernel::CoverageRange> out;
        for (const auto& range : list) {
            auto& r = out.emplace_back();
            r.kind = static_cast<kernel::CoverageRange::Kind>(range.kind);
            r.low = value(*range.low);
            r.high = range.high ? value(*range.high) : r.low;
            // Every bound has the width of the sampled value; an
            // ordered range also has its signedness.
            const auto type = typeOf(*range.low);
            if (!item.width) item.width = type.width;
            if (range.kind == sir::CoverageRangeOperands::Kind::Range && !ordered) {
                item.isSigned = sir::isSigned(type);
                ordered = true;
            }
        }
        return out;
    };
    for (const auto& set : groups.sets)
        item.sets.push_back(ranges(set));
    for (const auto& v : groups.valueBins)
        item.values.push_back({v.role == sir::CoverageItemGroups::Role::Counted
                                   ? kernel::CoverageValueBin::Role::Counted
                                   : kernel::CoverageValueBin::Role::Illegal,
                               v.name, v.guard, v.set});
    for (const auto& transition : groups.transitions) {
        auto& t = item.transitions.emplace_back();
        t.role = static_cast<kernel::CoverageTransition::Role>(transition.role);
        t.name = transition.name;
        t.guard = transition.guard;
        for (const auto& alternative : transition.alternatives) {
            auto& steps = t.alternatives.emplace_back();
            for (const auto& step : alternative)
                steps.push_back({step.set,
                                 static_cast<kernel::CoverageStep::Kind>(step.kind),
                                 step.min, step.max});
        }
    }
    for (const auto& d : groups.defaults) {
        auto& out = item.defaults.emplace_back();
        out.kind = static_cast<kernel::CoverageDefault::Kind>(d.kind);
        out.name = d.name;
        out.guard = d.guard;
        for (const auto& set : d.sets)
            out.sets.push_back(ranges(set));
    }
    item.guards = groups.guards;
    auto& counted = made.counted.emplace_back();
    if (groups.declared && !coverageBins(process, *groups.declared, arrays, item, counted))
        return false;
    item.bins += groups.counted();
    made.items.push_back(std::move(item));
    return true;
}

/// The bins of some of the items as a cross takes them, whose types the
/// constants `types` have.
std::vector<sir::CrossAxis<sir::BinValue>>
coverageAxes(const CoverageItemsMade& made, const std::vector<std::uint32_t>& points,
             const std::vector<detail::BinOperand>& types) {
    std::vector<sir::CrossAxis<sir::BinValue>> axes;
    axes.reserve(points.size());
    for (std::size_t k = 0; k < points.size(); ++k)
        axes.push_back(
            detail::crossAxis(made.items[points[k]], types[k], made.counted[points[k]]));
    return axes;
}
std::vector<detail::BinOperand> coverageTypes(const std::vector<const Operand*>& constants) {
    std::vector<detail::BinOperand> types;
    types.reserve(constants.size());
    for (const auto* type : constants)
        types.push_back(coverageOperandReader()(*type));
    return types;
}

/// Gives a cross the bins that its declarations make of the bins of its
/// points (19.6.1).
bool coverageCrossBins(const sir::Process& process,
                       const sir::CoverageItemGroups::DeclaredCross& declared,
                       const CoverageArrays& arrays, CoverageItemsMade& made, std::size_t cross) {
    auto& item = made.items[cross];
    if (!item.cross) {
        fail(process, "invalid coverage definition");
        return false;
    }
    const auto types = coverageTypes(declared.types);
    std::vector<std::vector<detail::CrossStep>> read;
    read.reserve(declared.bins.size());
    for (const auto& bin : declared.bins)
        read.push_back(detail::readCrossSelect(bin.select, types, coverageOperandReader(),
                                               [&](const Operand& op) { return arrays.at(&op); }));
    const auto error = detail::layOutCrossBins(
        declared, coverageAxes(made, item.cross->points, types), read, item);
    if (error) coverageError(process, error->source, error->text);
    return !error;
}

/// Gives the value tuples of the bin tuples that a select expression selects
/// (19.6.1.2), which a `with` clause of a cross is asked about.
bool coverageTuples(Frame& f, const sir::Process& process, const sir::Instr& in) {
    const auto& ops = in.operands;
    const auto asked = sir::parseCoverageTuples(
        ops, [this](const Operand& o) { return constantU32(o); },
        [this](const Operand& o) { return constantS64(o); });
    if (!asked) {
        fail(process, "invalid coverage definition");
        return false;
    }
    if (!prepareHeap(f, in)) return false;
    CoverageArrays arrays;
    for (const auto& op : ops)
        if (op.kind == Operand::Kind::Temp && sir::isContainer(typeOf(op)) &&
            !coverageElements(f, in, op, arrays))
            return false;
    CoverageItemsMade made;
    for (const auto& point : asked->points)
        if (!coverageItem(process, ops, point, arrays, made)) return false;
    const auto types = coverageTypes(asked->types);
    std::vector<std::uint32_t> points(types.size());
    std::iota(points.begin(), points.end(), 0U);
    auto tuples = sir::CrossTuples<sir::BinValue>::over(coverageAxes(made, points, types));
    const char* error = tuples ? nullptr : detail::kTooManyCrossTuples;
    std::vector<W4> words;
    if (tuples) {
        const auto read =
            detail::readCrossSelect(asked->select, types, coverageOperandReader(),
                                    [&](const Operand& op) { return arrays.at(&op); });
        if (auto set = detail::selectCrossTuples(*tuples, asked->select, read, error)) {
            const std::vector<std::size_t> used(asked->reads.begin(), asked->reads.end());
            error = detail::crossTuplesError(tuples->with(
                *set, used, std::nullopt,
                [&](std::span<const sir::BinValue* const> values, std::size_t) {
                    for (const auto* v : values)
                        words.push_back({v->a.front(), v->b.front()});
                    if (values.empty()) words.push_back({});
                    return std::optional(true);
                }));
        }
    }
    if (error) {
        designErrorIn(process, in, error);
        return false;
    }
    const auto queue = heap_.fromValues(heapPlan().containers()[in.type.detail.index()], words);
    if (!heapStatus(f, in, queue.status)) return false;
    temp(in.result) = {queue.value.bits, 0};
    return true;
}

/// Gives the values of a declaration that a point holds, which a `with`
/// clause is asked about (19.5.1.1). The construction warns of the others.
bool coverageMembers(Frame& f, const sir::Process& process, const sir::Instr& in) {
    const auto members =
        sir::parseCoverageMembers(in.operands, [this](const Operand& o) { return constantU32(o); });
    if (!members) {
        fail(process, "invalid coverage definition");
        return false;
    }
    if (!prepareHeap(f, in)) return false;
    CoverageArrays arrays;
    for (const auto& v : members->values)
        if (v.ofElements() && !coverageElements(f, in, *v.low, arrays)) return false;
    const auto read = coverageOperandReader();
    std::vector<sir::BinRange<sir::BinValue>> ranges;
    detail::addDeclaredValues(
        members->values, read(*members->type), read,
        [&](const Operand& op) { return arrays.at(&op); }, [](const detail::CoverageNotice&) {},
        ranges);
    const auto values = sir::binMembers<sir::BinValue>(ranges);
    if (!values) {
        designErrorIn(process, in, "a with clause over more than 65536 values");
        return false;
    }
    std::vector<W4> words;
    words.reserve(values->size());
    for (const auto& v : *values)
        words.push_back({v.a.front(), v.b.front()});
    const auto made = heap_.fromValues(heapPlan().containers()[in.type.detail.index()], words);
    if (!heapStatus(f, in, made.status)) return false;
    temp(in.result) = {made.value.bits, 0};
    return true;
}

/// The value of an operand that has to be an unsigned 32-bit constant.
std::optional<std::uint32_t> constantU32(const Operand& o) {
    if (o.kind != Operand::Kind::Const) return {};
    const auto v = value(o);
    if (v.b || v.a > UINT32_MAX) return {};
    return static_cast<std::uint32_t>(v.a);
}

std::optional<std::int64_t> constantS64(const Operand& o) {
    if (o.kind != Operand::Kind::Const || value(o).b) return {};
    return static_cast<std::int64_t>(value(o).a);
}

/// A run-time error at a place of a covergroup's declaration.
void coverageError(const sir::Process& process, const std::array<std::uint32_t, 3>& source,
                   const std::string& what) {
    context_.report(
        KIRIMA_REPORT_RUNTIME, 0,
        reportSite({source[0], source[1], source[2]}, d_.instance(instanceOf(process)).scopeName),
        what);
}

/// Whether the counters of the items, among them those of the crosses over
/// bins that the run has made, have ordinals of 32 bits; if not, the run ends.
bool coverageCrossesFit(const sir::Process& process,
                        const std::vector<kernel::CoverageItem>& items) {
    std::uint64_t total = 0;
    for (const auto& item : items) {
        std::uint64_t counters = std::uint64_t{item.bins} + item.defaultCounters();
        if (item.cross) {
            counters = 1;
            for (const auto point : item.cross->points)
                counters = std::min<std::uint64_t>(counters * items[point].bins, UINT32_MAX);
        }
        total += counters;
        if (total < UINT32_MAX) continue;
        coverageError(process, item.source, "a covergroup of more than 4294967295 bins");
        return false;
    }
    return true;
}

/// The operands that the bins of a constructor read; none for constant bins.
const std::vector<std::uint32_t>& coverageReads(const sir::Instr& in) {
    auto& reads = coverageSites_.at(&in).reads;
    if (!reads) {
        reads.emplace();
        const sir::CoverageConstructorLayout layout(in.operands);
        for (std::size_t n = layout.firstItem; n < in.operands.size(); ++n)
            if (in.operands[n].kind == Operand::Kind::Temp)
                reads->push_back(static_cast<std::uint32_t>(n));
    }
    return *reads;
}

/// The declaration that a constructor names, and the records of its items.
std::optional<kernel::Coverage::Declaration>
coverageDeclaration(const sir::Instr& in, const sir::CoverageConstructorLayout& layout) {
    if (!layout.typed) return {};
    const auto arg = [&](std::size_t n) { return value(in.operands[n]).a; };
    // Bit 0 of the flags merges the instances; bit 1 keeps the instance query
    // individual.
    const auto flags = layout.merged ? arg(layout.name + 3) : 0;
    return kernel::Coverage::Declaration{
        static_cast<std::uint32_t>(arg(layout.name + 1)),
        static_cast<std::uint32_t>(arg(layout.name + 2)), (flags & 1) != 0, (flags & 2) != 0,
        layout.merged ? static_cast<std::uint32_t>(arg(layout.name + 4)) : 1U};
}
std::optional<std::vector<sir::CoverageItemRecord>>
coverageRecords(const sir::Process& process, const sir::Instr& in,
                const sir::CoverageConstructorLayout& layout) {
    const auto u32 = [&](const Operand& o) { return constantU32(o); };
    const auto s64 = [&](const Operand& o) { return constantS64(o); };
    const char* why = nullptr;
    auto records = sir::parseCoverageItems(in.operands, layout, u32, s64, why);
    if (!records) fail(process, "invalid coverage definition");
    return records;
}

/// The definition that a constructor gives its instance now, or nothing after
/// an error. Constructions whose bins read equal values share a definition.
std::optional<kernel::Coverage::Type> coverageDefinition(Frame& f, const sir::Process& process,
                                                         const sir::Instr& in) {
    const auto& ops = in.operands;
    const sir::CoverageConstructorLayout layout(ops);
    auto& constructor = coverageSites_.at(&in);
    std::vector<std::uint64_t> read;
    CoverageArrays arrays;
    for (const auto n : coverageReads(in)) {
        if (!sir::isContainer(typeOf(ops[n]))) {
            for (const auto& word : chunks(ops[n]))
                read.insert(read.end(), {word.a, word.b});
            continue;
        }
        if (!coverageElements(f, in, ops[n], arrays)) return {};
        const auto& elements = arrays.at(&ops[n]);
        read.push_back(elements.size());
        for (const auto& element : elements) {
            read.insert(read.end(), element.a.begin(), element.a.end());
            read.insert(read.end(), element.b.begin(), element.b.end());
        }
    }
    if (const auto type = constructor.types.find(read); type != constructor.types.end())
        return type->second;
    const auto records = coverageRecords(process, in, layout);
    if (!records) return {};
    CoverageItemsMade made;
    for (const auto& record : *records) {
        if (!coverageItem(process, ops, record, arrays, made)) return {};
        if (layout.merged)
            made.items.back().typeWeight =
                static_cast<std::uint32_t>(value(ops[record.at + 9]).a);
    }
    for (std::size_t k = 0; k < records->size(); ++k)
        if (const auto& declared = (*records)[k].groups.declaredCross;
            declared && !coverageCrossBins(process, *declared, arrays, made, k))
            return {};
    if (!constructor.reads->empty() && !coverageCrossesFit(process, made.items)) return {};
    const auto defined =
        context_.coverage().define(std::move(made.items), constructor.site, ops[layout.name].text,
                                   coverageDeclaration(in, layout));
    if (!defined) {
        fail(process, "invalid coverage definition");
        return {};
    }
    constructor.types.emplace(std::move(read), *defined);
    return defined;
}

/// The definition of an instance of a coverage file that this run has not
/// constructed: that of its constructor or, when the construction would lay out
/// the bins, one with those of the file.
std::optional<kernel::Coverage::Type> loadedDefinition(Frame& f, const sir::Process& process,
                                                       const sir::Instr& in,
                                                       const kernel::LoadedCoverage& loaded) {
    if (coverageReads(in).empty()) return coverageDefinition(f, process, in);
    const auto& ops = in.operands;
    const sir::CoverageConstructorLayout layout(ops);
    const auto records = coverageRecords(process, in, layout);
    if (!records) return {};
    const auto number = [&](std::size_t n) {
        return static_cast<std::uint32_t>(value(ops[n]).a);
    };
    std::vector<kernel::CoverageItem> items;
    for (const auto& record : *records) {
        auto& item = items.emplace_back();
        item.label = ops[record.at].text;
        for (std::size_t k = 0; k < item.source.size(); ++k)
            item.source[k] = number(record.at + 1 + k);
        if (number(record.at + 7) != UINT32_MAX) item.cross.emplace();
        item.counted = !record.groups.onlyInCrosses;
        if (layout.merged) item.typeWeight = number(record.at + 9);
    }
    return context_.coverage().defineLoaded(std::move(items), loaded,
                                            coverageDeclaration(in, layout));
}

/// $load_coverage_db (19.9; ASSERTION_COVERAGE_SPEC, "Results of P5.5"): adds
/// the counts of a coverage file of this design to those of the run. An instance
/// that the run has not constructed is there from now on.
bool loadCoverage(Frame& f, const sir::Process& process, const sir::Instr& in,
                  const std::string& name) {
    using Status = kernel::CoverageFiles::Status;
    std::vector<kernel::LoadedCoverage> instances;
    std::string error;
    auto* files = context_.coverageFiles();
    const auto status = files ? files->read(name, instances, error) : Status::Absent;
    if (status == Status::Absent) {
        warnOnce(in, "$load_coverage_db cannot read '" + name + "'; no coverage is loaded");
        return true;
    }
    auto& coverage = context_.coverage();
    std::map<std::array<std::uint64_t, 5>, kernel::Coverage::Handle> present;
    for (kernel::Coverage::Handle h = 1; h <= coverage.size(); ++h)
        if (const auto known = coverage.describe(h)) present.emplace(known->id, h);
    std::map<kernel::Coverage::Site, const sir::Instr*> sites;
    for (const auto& [site, constructor] : coverageSites_)
        sites.emplace(constructor.site, site);
    // Nothing changes before every instance has found its place.
    std::vector<std::pair<kernel::Coverage::Handle, kernel::Coverage::Type>> places;
    if (status == Status::Read) {
        for (const auto& loaded : instances) {
            const auto handle = present.find(loaded.id);
            std::optional<kernel::Coverage::Type> type;
            if (handle != present.end()) {
                type = coverage.typeOf(handle->second);
            } else {
                kernel::Coverage::Site at{};
                for (std::size_t k = 0; k < at.size(); ++k)
                    at[k] = static_cast<std::uint32_t>(loaded.id[k]);
                if (const auto site = sites.find(at); site != sites.end())
                    type = loadedDefinition(f, process, *site->second, loaded);
                if (context_.requested()) return false;
            }
            if (!type || !coverage.fits(*type, loaded)) {
                error = "has other bins for an instance of '" + loaded.type + "'";
                break;
            }
            places.emplace_back(handle == present.end() ? 0 : handle->second, *type);
        }
    }
    if (!error.empty()) {
        designErrorWithResultIn(
            process, in, "$load_coverage_db: '" + name + "' " + error + "; no coverage is loaded");
        return true;
    }
    for (std::size_t k = 0; k < instances.size(); ++k) {
        const auto [handle, type] = places[k];
        const auto at = handle ? handle : coverage.expect(type, instances[k]);
        if (!at || !coverage.load(*at, instances[k])) {
            fail(process, "a covergroup instance without a place");
            return false;
        }
    }
    return true;
}

bool coverageCall(Frame& f, const sir::Process& process, const sir::Instr& in, SysTask task) {
    const auto& ops = in.operands;
    auto& coverage = context_.coverage();
    const auto arg = [&](std::size_t n) { return value(ops[n]).a; };
    // $get_coverage and $set_coverage_db_name (ASSERTION_COVERAGE_SPEC,
    // "Results of P5.5").
    if (task == SysTask::CoverageOverall) {
        if (in.result != sir::kNone)
            temp(in.result) = {std::bit_cast<std::uint64_t>(coverage.overall()), 0};
        return true;
    }
    if (task == SysTask::CoverageControl || task == SysTask::CoverageItems ||
        task == SysTask::CoverageSave || task == SysTask::CoverageMerge) {
        const auto result = coverageFunction(in, task);
        if (in.result != sir::kNone) temp(in.result) = {static_cast<std::uint32_t>(result), 0};
        return true;
    }
    if (task == SysTask::CoverageMembers) return coverageMembers(f, process, in);
    if (task == SysTask::CoverageTuples) return coverageTuples(f, process, in);
    if (task == SysTask::CoverageDatabase) {
        coverage.setDatabase(std::string(strings_.get(arg(1))));
        return true;
    }
    if (task == SysTask::CoverageLoad)
        return loadCoverage(f, process, in, std::string(strings_.get(arg(1))));
    // The others, but for the constructor, take an instance or, for the
    // queries and options of a type, the ordinal of the declaration. No
    // instance has the handle 0, which is null (8.4, 19.3).
    const bool typeQuery =
        task == SysTask::CoverageTypePercent || task == SysTask::CoverageTypeCount;
    const bool ofInstance = task != SysTask::CoverageNew && task != SysTask::CoverageSelf &&
                            task != SysTask::CoverageStrobed &&
                            task != SysTask::CoverageTypeOption &&
                            task != SysTask::CoverageSetTypeOption && !typeQuery;
    if (ofInstance && arg(1) == 0) {
        designErrorIn(process, in, "null covergroup handle access");
        return false;
    }
    if (task == SysTask::CoverageNew) {
        const sir::CoverageConstructorLayout layout(ops);
        const bool owned = layout.name == 2;
        kernel::ObjectPin owner;
        if (owned) {
            const auto object = detail::localObject(heap_, typeOf(ops[1]), value(ops[1]));
            if (object.error != kernel::ObjectError::None || !object.value.bits) {
                fail(process, "invalid embedded covergroup owner");
                return false;
            }
            auto pin = heap_.pinObject(object.value);
            if (pin.error != kernel::ObjectError::None) {
                fail(process, "unable to retain embedded covergroup owner");
                return false;
            }
            owner = std::move(pin.value);
        }
        const auto type = coverageDefinition(f, process, in);
        if (!type) return false;
        bool dropped = false;
        if (auto handle = coverage.construct(*type, &dropped)) {
            if (dropped)
                warnOnce(in, "$load_coverage_db has read other bins for this covergroup instance; "
                             "its counts are left out");
            if (owned) coverageOwners_.emplace(*handle, std::move(owner));
            temp(in.result) = {*handle, 0};
            return true;
        }
    } else if (task == SysTask::CoverageSelf) {
        if (f.coverageHandle != 0) {
            temp(in.result) = {f.coverageHandle, 0};
            return true;
        }
    } else if (task == SysTask::CoverageStrobe) {
        // One sample in a time slot, however often its event occurs there.
        if (coverage.enabled(arg(1))) {
            auto& waiting = coverageStrobes_[ops[2].id];
            if (waiting.empty()) sched_.strobe(overrides_[ops[2].id]->kernelId);
            if (!std::ranges::contains(waiting, arg(1))) waiting.push_back(arg(1));
            return true;
        }
    } else if (task == SysTask::CoverageStrobed) {
        auto& waiting = coverageStrobes_[f.process.index()];
        std::uint64_t next = 0;
        if (!waiting.empty()) {
            next = waiting.front();
            waiting.pop_front();
        }
        temp(in.result) = {next, 0};
        return true;
    } else if (task == SysTask::CoverageSampler) {
        // A process of its own, not a child of this one (19.3; 9.6). It
        // runs here up to the wait of its sampling event, so that the event
        // samples from the construction on, as an override process starts.
        if (coverage.enabled(arg(1))) {
            Frame& sampler = newFrame(ops[2].asProcess());
            sampler.coverageHandle = arg(1);
            sampler.kernelId = sched_.addProcess(&resume, &sampler, kernel::Group::Active);
            if (sampler.kernelId == kernel::kNone)
                throw StorageFailure{kernel::ActivationError::ResourceLimit};
            if (sched_.tracingRace())
                sched_.nameRaceProcess(sampler.kernelId, sampler.process.index());
            const Act caller = act_;
            enter({bodyOfProcess(sampler.process), caller.base + bodyTemps(caller.body),
                   sampler.varsId});
            W4 ret{0, 0};
            std::uint64_t steps = 0;
            const Exit armed = runBody(sampler, sir::kEntryBlock, steps, ret);
            act_ = caller;
            counters_.increment(cInstrs_, steps);
            if (armed == Exit::Waiting) return true;
            if (armed == Exit::Stop) return false;
        }
    } else if (task == SysTask::CoverageBind) {
        if (coverage.enabled(arg(1)) && !coverageArguments_.contains(arg(1))) {
            auto& stored = coverageArguments_[arg(1)];
            for (std::size_t i = 2; i < ops.size(); ++i) {
                const bool reference = typeOf(ops[i]).kind == sir::TypeKind::Ref;
                const W4 v = value(ops[i]);
                if (reference && (isFrameRef(v) || isHeapRef(v))) {
                    fail(process, "a ref argument of a covergroup needs a static variable");
                    return false;
                }
                stored.push_back({v, reference});
            }
            return true;
        }
    } else if (task == SysTask::CoverageArgument) {
        const auto found = coverageArguments_.find(arg(1));
        if (found != coverageArguments_.end() && arg(2) < found->second.size()) {
            const auto& [v, reference] = found->second[arg(2)];
            // A ref formal reads its actual when read (19.3).
            temp(in.result) = reference ? readSlot(leafSlot(refSlot(v), 0), refElem(v), 0, 0) : v;
            return true;
        }
    } else if (task == SysTask::CoverageTypeOption || task == SysTask::CoverageSetTypeOption) {
        // Options of the declaration, kept apart from any instance (19.7.1).
        const auto declaration = static_cast<std::uint32_t>(arg(1));
        const auto item = static_cast<std::uint32_t>(arg(2));
        const auto which = kernel::coverageTypeOption(ops[3].text);
        const bool text = typeOf(ops[4]).kind == sir::TypeKind::String;
        if (which && task == SysTask::CoverageTypeOption) {
            if (text) {
                const auto result = coverage.typeTextOption(declaration, item, *which,
                                                            std::string(strings_.get(arg(4))));
                temp(in.result) = {strings_.intern(result), 0};
            } else {
                const auto declared = static_cast<std::int32_t>(static_cast<std::uint32_t>(arg(4)));
                temp(in.result) = {static_cast<std::uint32_t>(
                                       coverage.typeOption(declaration, item, *which, declared)),
                                   0};
            }
            return true;
        }
        if (which && text) {
            coverage.setTypeTextOption(declaration, item, *which,
                                       std::string(strings_.get(arg(4))));
            return true;
        }
        if (which &&
            coverage.setTypeOption(declaration, item, *which,
                                   static_cast<std::int32_t>(static_cast<std::uint32_t>(arg(4)))))
            return true;
        if (which) {
            designErrorIn(process, in, "a negative coverage type_option.weight");
            return false;
        }
    } else if (task == SysTask::CoverageOwner) {
        if (const auto owner = coverageOwners_.find(arg(1)); owner != coverageOwners_.end()) {
            const auto result = detail::objectValue(heap_, in.type, owner->second.token());
            if (result.error == kernel::ObjectError::None) {
                temp(in.result) = result.value;
                return true;
            }
        }
    } else {
        const auto handle = arg(1);
        if (task == SysTask::CoverageWatch) {
            const auto owner = coverageOwners_.find(handle);
            const auto binding =
                [&](const Operand& operand) -> std::optional<kernel::CoverageRead> {
                kernel::CoverageRead read;
                auto type = typeOf(operand);
                if (operand.kind == Operand::Kind::ClassField) {
                    if (owner == coverageOwners_.end()) return {};
                    type = d_.classes[operand.id].fields[operand.member].type;
                    const auto cell = heap_.objectCell(
                        owner->second.token(), {kernel::ObjectClassId{operand.id}, operand.member});
                    if (!cell) return {};
                    read.storage = cell.value;
                } else if (operand.kind == Operand::Kind::Slot) {
                    read.storage = kernelSlot(operand.asSlot());
                } else {
                    read.storage = value(operand);
                }
                read.width = type.width;
                read.isSigned = sir::isSigned(type);
                return read;
            };
            const auto clock = binding(ops[3]);
            if (!clock) {
                fail(process, "invalid covergroup clock binding");
                return false;
            }
            std::vector<kernel::ClockedCoverageItem> items;
            const auto site = reportSite(in.loc, d_.instance(instanceOf(process)).scopeName);
            for (std::size_t i = 4; i < ops.size();) {
                auto guard = binding(ops[i++]);
                auto subject = binding(ops[i++]);
                if (!guard || !subject) {
                    fail(process, "invalid clocked covergroup input binding");
                    return false;
                }
                auto& item = items.emplace_back();
                item.guard = *guard;
                item.subject = *subject;
                item.site = site;
                const auto bins = arg(i++);
                bool bound = true;
                const auto readBin = [&](kernel::ClockedCoverageItem::Bin& bin) {
                    if (ops[i].kind == sir::Operand::Kind::Text && ops[i].text == "iff") {
                        bin.guard = binding(ops[i + 1]);
                        bound = bound && bin.guard.has_value();
                        i += 2;
                    }
                    const auto ranges = arg(i++);
                    for (std::uint32_t r = 0; r < ranges; ++r) {
                        auto& range = bin.ranges.emplace_back();
                        if (ops[i].kind == sir::Operand::Kind::Text) {
                            range.kind = ops[i].text == "exact"
                                             ? kernel::CoverageRange::Kind::Exact
                                             : kernel::CoverageRange::Kind::Wildcard;
                            range.low = range.high = value(ops[i + 1]);
                        } else {
                            range.low = value(ops[i]);
                            range.high = value(ops[i + 1]);
                        }
                        i += 2;
                    }
                };
                for (std::uint32_t b = 0; b < bins; ++b)
                    readBin(item.bins.emplace_back());
                while (i < ops.size() && ops[i].kind == sir::Operand::Kind::Text &&
                       ops[i].text == "illegal") {
                    ++i;  // Verified illegal marker.
                    auto& bin = item.illegal.emplace_back();
                    bin.name = ops[i++].text;
                    readBin(bin);
                }
                if (i < ops.size() && ops[i].kind == sir::Operand::Kind::Text &&
                    ops[i].text == "guards") {
                    ++i;
                    const auto count = coverage.describe(handle)->items[items.size() - 1].guards;
                    for (std::uint32_t g = 0; g < count; ++g) {
                        auto read = binding(ops[i++]);
                        bound = bound && read.has_value();
                        if (read) item.guards.push_back(*read);
                    }
                }
                if (!bound) {
                    fail(process, "invalid clocked covergroup input binding");
                    return false;
                }
            }
            // Reserve the teardown entry before registering kernel observers.
            coverageWatches_.push_back(handle);
            if (sched_.addCoverageClock(handle, *clock, ops[2].text == "posedge", std::move(items)))
                return true;
            coverageWatches_.pop_back();
        }
        if (task == SysTask::CoverageActive) {
            if (const auto active = coverage.enabled(handle)) {
                temp(in.result) = {static_cast<std::uint64_t>(*active), 0};
                return true;
            }
        }
        if (task == SysTask::CoverageEnable && coverage.enable(handle, arg(2) != 0)) return true;
        if (task == SysTask::CoverageItemEnable &&
            coverage.enableItem(handle, static_cast<std::uint32_t>(arg(2)), arg(3) != 0))
            return true;
        if (task == SysTask::CoverageOption || task == SysTask::CoverageSetOption) {
            // An option of the instance or of one of its items (19.7).
            const auto item = static_cast<std::uint32_t>(arg(2));
            const auto which = kernel::coverageOption(ops[3].text);
            if (which && task == SysTask::CoverageOption) {
                if (in.type.kind == sir::TypeKind::String) {
                    if (const auto* text = coverage.textOption(handle, item, *which)) {
                        temp(in.result) = {strings_.intern(*text), 0};
                        return true;
                    }
                } else if (const auto number = coverage.option(handle, item, *which)) {
                    temp(in.result) = {static_cast<std::uint32_t>(*number), 0};
                    return true;
                }
            } else if (which && typeOf(ops[4]).kind == sir::TypeKind::String) {
                if (coverage.setTextOption(handle, item, *which, std::string(strings_.get(arg(4)))))
                    return true;
            } else if (which) {
                const auto n = static_cast<std::int32_t>(static_cast<std::uint32_t>(arg(4)));
                if (coverage.setOption(handle, item, *which, n)) return true;
                if (coverage.enabled(handle) && (*which == kernel::CoverageOption::Weight ||
                                                 *which == kernel::CoverageOption::AtLeast)) {
                    designErrorIn(process, in,
                                  *which == kernel::CoverageOption::Weight
                                      ? "a negative coverage option.weight"
                                      : "unsupported: a coverage option.at_least below 1");
                    return false;
                }
            }
        }
        if (task == SysTask::CoverageSample) {
            std::vector<std::vector<std::uint32_t>> matched;
            std::vector<std::vector<std::uint8_t>> guards;
            std::vector<kernel::CoverageSample> points;
            for (std::size_t i = 2; i < ops.size();) {
                const auto count = arg(i++);
                const bool enabled = arg(i++) != 0;
                auto& bins = matched.emplace_back();
                auto& bits = guards.emplace_back();
                for (std::uint32_t j = 0; j < count; ++j)
                    if (arg(i++) != 0) bins.push_back(j);
                kernel::CoverageSample point;
                point.enabled = enabled;
                while (i < ops.size() && ops[i].kind == sir::Operand::Kind::Text) {
                    if (ops[i].text == "guards") {
                        const auto n = arg(i + 1);
                        for (std::uint32_t g = 0; g < n; ++g)
                            bits.push_back(arg(i + 2 + g) != 0);
                        i += 2 + n;
                        break;
                    }
                    if (ops[i].text == "value") {
                        const auto type = typeOf(ops[i + 1]);
                        point.value = value(ops[i + 1]);
                        point.width = type.width;
                        point.isSigned = sir::isSigned(type);
                        const auto n = arg(i + 2);
                        for (std::uint32_t g = 0; g < n; ++g)
                            bits.push_back(arg(i + 3 + g) != 0);
                        i += 3 + n;
                        break;
                    }
                    if (enabled && arg(i + 2) && coverage.enabled(handle).value_or(false)) {
                        designErrorIn(process, in,
                                      "illegal coverage bin '" + ops[i + 1].text + "' matched");
                        return false;
                    }
                    i += 3;
                }
                points.push_back(point);
            }
            for (std::size_t p = 0; p < points.size(); ++p) {
                points[p].hits = matched[p];
                points[p].guards = guards[p];
            }
            const auto outcome = coverage.sample(handle, points);
            if (outcome.illegal) {
                designErrorIn(process, in,
                              "illegal coverage bin '" + *outcome.illegal + "' matched");
                return false;
            }
            if (outcome.valid) return true;
        }
        const bool percent =
            task == SysTask::CoveragePercent || task == SysTask::CoverageTypePercent;
        if (typeQuery || percent || task == SysTask::CoverageCount) {
            const auto item = static_cast<std::uint32_t>(arg(2));
            const auto score = typeQuery
                                   ? coverage.typeScore(static_cast<std::uint32_t>(handle), item)
                                   : coverage.instanceQuery(handle, item);
            if (score) {
                const auto result =
                    percent ? std::bit_cast<std::uint64_t>(score->percentage)
                            : static_cast<std::uint32_t>(arg(3) ? score->total : score->covered);
                temp(in.result) = {result, 0};
                return true;
            }
        }
    }
    fail(process, "invalid covergroup instance or sample");
    return false;
}
