// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Private Interpreter methods. All stored bindings are numeric capabilities.
static kernel::VpiType foreignType(sir::Type type) {
    if (type.kind == sir::TypeKind::String) return {.text = true};
    if (type.kind == sir::TypeKind::ShortReal) return {.width = 32, .real = true};
    return {type.kind == sir::TypeKind::Real ? 64U : type.width, sir::isFourState(type),
            sir::isSigned(type), type.kind == sir::TypeKind::Real};
}
// Decode frame references using the same generation-checked locations as
// refPlace. No read, write, evaluation or retention of the activation.
static bool sameForeignActivation(const kernel::VpiBinding& a, const kernel::VpiBinding& b) {
    const auto& vm = *static_cast<const Interpreter*>(a.owner);
    return vm.foreignPlace(a).same(vm.foreignPlace(b));
}
/// The storage of a binding that is not to a slot: what a reference to a
/// variable of an activation leads to, or a variable of a frame by its row.
detail::FrameValue foreignPlace(const kernel::VpiBinding& binding) const {
    const auto element = std::uint64_t{binding.slot.elem};
    if (binding.read != &readFrameVariable)
        return refPlace({binding.first, binding.second},
                        element * kernel::wide::chunks(binding.rootWidth), binding.rootWidth);
    const VarsId vars{static_cast<std::uint32_t>(binding.first >> 32U)};
    if (vars.index() >= varSets_.size() || !varSets_[vars.index()].live ||
        varSets_[vars.index()].referenceGeneration != binding.generation)
        return {{}, 0};
    return framePlace(varSets_[vars.index()].body, vars,
                      sir::FrameVarId{static_cast<std::uint32_t>(binding.first)}, element);
}
static bool readForeignBinding(const kernel::VpiBinding& binding, std::span<W4> out) {
    return static_cast<const Interpreter*>(binding.owner)
               ->foreignPlace(binding)
               .read(out, binding.slot.lsb, binding.slot.width) == kernel::ActivationError::None;
}
/// The container that an argument was at the call, until the call is over.
static bool readHeldContainer(const kernel::VpiBinding& binding, std::span<W4> out) {
    if (!std::ranges::contains(static_cast<const Interpreter*>(binding.owner)->foreignCalls_,
                               binding.generation))
        return false;
    out.front() = {binding.first, 0};
    return true;
}
static bool readFrameVariable(const kernel::VpiBinding& binding, std::span<W4> out) {
    return readForeignBinding(binding, out);
}
static bool writeForeignBinding(const kernel::VpiBinding& binding, std::span<const W4> value) {
    return static_cast<const Interpreter*>(binding.owner)
               ->foreignPlace(binding)
               .write(value, binding.slot.lsb, binding.slot.width) == kernel::ActivationError::None;
}
struct ArgumentEvaluation {
    Frame& frame;
    VarsId variables;
    std::uint64_t& steps;
    bool failed = false;
};
static bool evaluateArgument(void* context, std::uint32_t id, std::span<W4> out) {
    auto& call = *static_cast<ArgumentEvaluation*>(context);
    auto& vm = *call.frame.vm;
    W4 result{};
    if (call.failed || vm.sched_.ending()) return false;
    if (!vm.runInFrame(call.frame, sir::SubroutineId{id}, call.steps, result, call.variables)) {
        call.failed = !vm.sched_.ending();
        return false;
    }
    if (out.size() > 1)
        std::copy_n(vm.retWide_.begin(), out.size(), out.begin());
    else
        out.front() = result;
    return true;
}
static void argumentMetadata(kernel::VpiArgument& arg, const std::string& kind) {
    if (kind == "scope" || kind == "object") {
        arg.reflected = true;
        arg.available = false;
    } else if (kind == "container") {
        arg.kind =
            arg.elements.empty() && arg.value.words.front().a != 0 ? vpiStringVar : vpiArrayVar;
        arg.available = false;
    } else if (kind == "empty" || kind == "null") {
        // 37.42, detail 8.
        arg.kind = kind == "empty" ? vpiOperation : vpiConstant;
        arg.constantType = kind == "null" ? vpiNullConst : 0;
        arg.operation = kind == "empty" ? vpiNullOp : 0;
        arg.available = false;
    } else if (kind == "variable-value") {
        // The declaration of an integral one says which it is.
        arg.kind = arg.value.type.text ? vpiStringVar : arg.value.type.real ? vpiRealVar : 0;
        arg.variable = true;
    } else if (kind == "parameter-value") {
        arg.kind = vpiParameter;
        arg.constantType = vpiStringConst;
    } else if (kind.ends_with("-literal")) {
        arg.kind = vpiConstant;
        arg.constantType = kind == "string-literal"    ? vpiStringConst
                           : kind == "decimal-literal" ? vpiDecConst
                           : kind == "octal-literal"   ? vpiOctConst
                           : kind == "hex-literal"     ? vpiHexConst
                           : kind == "real-literal"    ? vpiRealConst
                           : kind == "time-literal"    ? vpiTimeConst
                                                       : vpiBinaryConst;
    } else if (kind == "parameter" || kind == "value") {
        arg.kind = kind == "parameter" ? vpiParameter : vpiConstant;
        arg.constantType = arg.value.type.real ? vpiRealConst : vpiBinaryConst;
    } else if (kind == "system-function") {
        arg.kind = vpiSysFuncCall;
    } else if (kind == "function") {
        arg.kind = vpiFuncCall;
    } else if (kind == "select") {
        arg.kind = arg.value.type.width == 1 ? vpiBitSelect : vpiVarSelect;
    } else if (kind == "operation") {
        arg.kind = vpiOperation;
    }
}
/// Whether an argument of this access is a net, or a part of one, that VPI
/// may write (sir::isNetWriteSlot).
static bool netWrites(std::string_view access) {
    return access == "net-whole" || access == "net-part";
}
std::vector<kernel::VpiArgument> foreignArguments(const sir::Instr& in, ArgumentEvaluation& call) {
    const auto& ops = in.operands;
    const auto site = static_cast<std::uint32_t>(value(ops[3]).a);
    std::vector<kernel::VpiArgument> arguments;
    arguments.reserve((ops.size() - 7) / 5);
    for (std::size_t i = 7; i < ops.size(); i += 5) {
        kernel::VpiArgument arg;
        const bool deferred = ops[i].kind == Operand::Kind::Subroutine;
        const auto type =
            deferred ? d_.subroutine(ops[i].asSubroutine()).returnType : typeOf(ops[i]);
        arg.value.type = foreignType(type);
        if (deferred) {
            arg.context = &call;
            arg.evaluator = ops[i].id;
            arg.evaluate = &evaluateArgument;
        } else if (sir::isContainer(type)) {
            arg.elements = containerElements(type);
            auto& b = arg.binding;
            b.owner = this;
            b.first = value(ops[i]).a;
            b.generation = foreignCalls_.back();
            b.rootWidth = b.slot.width = 64;
            b.read = &readHeldContainer;
        } else {
            arg.value.words = chunks(ops[i]);
        }
        arg.name = ops[i + 3].text;
        argumentMetadata(arg, ops[i + 4].text);
        if (ops[i + 1].kind != Operand::Kind::Text) {
            const auto r = value(ops[i + 1]), position = value(ops[i + 2]);
            if (position.b == 0 && position.a <= UINT32_MAX) {
                auto& b = arg.binding;
                b.writable = ops[i + 4].text == "variable" && !readonlyRef(r);
                b.netWritable = netWrites(ops[i + 4].text);
                b.net = b.netWritable || ops[i + 4].text == "net";
                b.slot.lsb = static_cast<std::uint32_t>(position.a);
                b.slot.width = arg.value.type.width;
                if (!isFrameRef(r) && !isHeapRef(r)) {
                    const auto source = refSlot(r);
                    arg.name = sir::reflectedName(d_, source);
                    b.isSlot = true;
                    b.atomic = d_.slot(source).kind == sir::SlotKind::Nettype;
                    b.slot.slot = kernelSlot(source);
                    b.slot.elem = refElem(r);
                    b.rootWidth = foreignType(d_.slot(source).type).width;
                } else if (isFrameRef(r)) {
                    b.owner = this;
                    b.first = r.a;
                    b.second = r.b;
                    if (!isScopedRef(r)) b.generation = detail::OrdinaryReference::generation(r);
                    b.sameActivation = &sameForeignActivation;
                    b.read = &readForeignBinding;
                    b.write = &writeForeignBinding;
                    b.rootWidth = site < vpiWidths_.size() && (i - 7) / 5 < vpiWidths_[site].size()
                                      ? vpiWidths_[site][(i - 7) / 5]
                                      : type.width;
                }
                if (b.rootWidth == 0 || b.slot.lsb > b.rootWidth ||
                    b.slot.width > b.rootWidth - b.slot.lsb)
                    b = {};
            }
        }
        arguments.push_back(std::move(arg));
    }
    return arguments;
}
// The VPI type of a declared variable or net (VPI_SPEC.md, "Objects and
// iteration"); a row without a declared type keeps the older reading.
static int declaredType(sir::ForeignVariableKind kind, bool integer, bool real, bool net = false) {
    using V = sir::ForeignVariableKind;
    const auto type = [&] {
        switch (kind) {
            case V::Logic: return vpiLogicTypespec;
            case V::Bit: return vpiBitTypespec;
            case V::Byte: return vpiByteTypespec;
            case V::ShortInt: return vpiShortIntTypespec;
            case V::Int: return vpiIntTypespec;
            case V::LongInt: return vpiLongIntTypespec;
            case V::Integer: return vpiIntegerTypespec;
            case V::Time: return vpiTimeTypespec;
            case V::Real: return vpiRealTypespec;
            case V::ShortReal: return vpiShortRealTypespec;
            case V::Enum: return vpiEnumTypespec;
            case V::Struct: return vpiStructTypespec;
            case V::Union: return vpiUnionTypespec;
            case V::PackedArray: return vpiPackedArrayTypespec;
            // An interconnect net has no type of its own (6.6.8).
            case V::Interconnect:
            case V::InterconnectVector:
            case V::None: break;
        }
        return net       ? vpiLogicTypespec
               : real    ? vpiRealTypespec
               : integer ? vpiIntegerTypespec
                         : vpiLogicTypespec;
    }();
    return kernel::vpiDeclaredType(type, net);
}
/// 37.16, detail 12: what the storage of a net is, 0 for a variable.
int vpiKindOf(sir::SlotId slot) const {
    using K = sir::SlotKind;
    switch (d_.slot(sir::physicalSlot(d_, slot)).kind) {
        case K::Var: break;
        case K::Wire: return vpiWire;
        case K::Tri: return vpiTri;
        case K::Wand: return vpiWand;
        case K::Triand: return vpiTriAnd;
        case K::Wor: return vpiWor;
        case K::Trior: return vpiTriOr;
        case K::Tri0: return vpiTri0;
        case K::Tri1: return vpiTri1;
        case K::Supply0: return vpiSupply0;
        case K::Supply1: return vpiSupply1;
        case K::Uwire: return vpiUwire;
        case K::Trireg: return vpiTriReg;
        case K::Nettype: return vpiNettypeNet;
    }
    return 0;
}
void vpiAttributes(const sir::ForeignObject& declaration, vpiHandle owner) {
    for (const auto& attribute : declaration.attributes) {
        const auto& constant = d_.constant(attribute.value);
        vpi_.attribute(owner, attribute.name,
                       {foreignType(constant.type), chunks(Operand::constant(attribute.value))});
    }
}
// An interconnect net is a name of bits of other nets (6.6.8, 37.24).
void vpiConnectedNet(const sir::ForeignObject& declaration, kernel::VpiObjectInfo info) {
    const bool vector = declaration.variable == sir::ForeignVariableKind::InterconnectVector;
    info.elementKind = vector ? vpiInterconnectArray : vpiInterconnectNet;
    info.kind = declaration.dims.empty() ? info.elementKind : vpiInterconnectArray;
    info.left = declaration.left;
    info.right = declaration.right;
    info.scalar = declaration.scalar;
    for (const auto& dim : declaration.dims)
        info.dimensions.emplace_back(dim.left, dim.right);
    for (const auto& range : declaration.packedRanges) {
        info.packedRanges.emplace_back(range.left, range.right);
        const auto count = static_cast<std::uint32_t>(std::abs(range.left - range.right)) + 1;
        info.type.width = std::max(info.type.width, 1U) * count;
    }
    std::vector<kernel::VpiNetPlace> places;
    for (const auto& place : declaration.places) {
        const auto& slot = d_.slot(place.bits.slot);
        places.push_back(
            {place.element,
             place.lsb,
             {kernelSlot(place.bits.slot), place.bits.firstElem, place.bits.lsb, place.bits.width},
             foreignType(slot.type),
             sir::isNetWriteSlot(d_, place.bits.slot),
             slot.kind == sir::SlotKind::Nettype,
             vpiKindOf(place.bits.slot)});
    }
    vpiAttributes(declaration, vpi_.interconnect(std::move(info), std::move(places)));
}
// P6 M7: the path declarations and timing checks of each instance, with
// their terms (VPI_SPEC.md, "Module paths, timing checks and their delays").
bool prepareVpiTiming() {
    const auto scaleOf = [&](const std::string& scope) {
        const auto found = vpiScopes_.find(scope);
        return found != vpiScopes_.end() ? found->second
                                         : sir::TimeScale{d_.timePrecision, d_.timePrecision};
    };
    const auto place = [&](kernel::VpiObjectInfo& info, sir::InstanceId instance,
                           const sir::SourceLoc& at) {
        info.scopeName = info.parentName = d_.instances[instance.index()].scopeName;
        info.file = at.file < d_.sources.size() ? d_.sources[at.file] : std::string{};
        info.line = at.line;
        const auto scale = scaleOf(info.scopeName);
        info.unit = scale.unit;
        info.precision = scale.precision;
    };
    // A terminal names the reflected object of its declaration, the one in
    // its own instance when ports share the storage.
    const auto term = [&](const sir::WrittenTerminal& written, const std::string& scope) {
        kernel::VpiTerm made;
        made.select = written.select == sir::TerminalSelect::Bit    ? kernel::VpiTermSelect::Bit
                      : written.select == sir::TerminalSelect::Part ? kernel::VpiTermSelect::Part
                      : written.select == sir::TerminalSelect::Expression
                          ? kernel::VpiTermSelect::Expression
                          : kernel::VpiTermSelect::Whole;
        made.index = written.index;
        made.direction = written.direction == sir::TerminalDirection::Input    ? vpiInput
                         : written.direction == sir::TerminalDirection::Output ? vpiOutput
                         : written.direction == sir::TerminalDirection::InOut  ? vpiInout
                                                                               : vpiNoDirection;
        made.edge = vpiNoEdge;
        const sir::ForeignObject* found = nullptr;
        if (written.select != sir::TerminalSelect::Expression)
            for (const auto& row : d_.foreignObjects)
                if (row.slot == written.declaration && (found == nullptr || row.scope == scope))
                    found = &row;
        if (found != nullptr) made.object = found->name;
        return made;
    };
    const auto polarity = [](sir::PathPolarity p) {
        return p == sir::PathPolarity::Positive   ? vpiPositive
               : p == sir::PathPolarity::Negative ? vpiNegative
                                                  : vpiUnknown;
    };
    // The kernel rows of each declaration: one per pair of bits of each of
    // its rows, in the order the rows were configured.
    std::vector<std::vector<std::uint32_t>> rowsOf(d_.pathDeclarations.size());
    std::uint32_t kernelRow = 0;
    for (const auto& path : d_.modulePaths) {
        const auto bits = static_cast<std::uint32_t>(sir::modulePathBits(path).size());
        if (path.declaration < rowsOf.size())
            for (std::uint32_t k = 0; k < bits; ++k)
                rowsOf[path.declaration].push_back(kernelRow + k);
        kernelRow += bits;
    }
    for (std::size_t i = 0; i < d_.pathDeclarations.size(); ++i) {
        const auto& declared = d_.pathDeclarations[i];
        kernel::VpiTimingObject object;
        object.info.kind = vpiModPath;
        place(object.info, declared.instance, declared.loc);
        object.pathType =
            declared.connection == sir::ModulePathConnection::Full ? vpiPathFull : vpiPathParallel;
        object.polarity = polarity(declared.polarity);
        object.dataPolarity = polarity(declared.dataPolarity);
        object.ifNone = declared.enable == sir::ModulePathEnable::IfNone;
        object.delays = delayChoices(declared.delays);
        object.pulses = delayChoices(declared.limits);
        object.model = declared.object;
        const int edge = declared.edge == sir::Edge::Pos    ? vpiPosedge
                         : declared.edge == sir::Edge::Neg  ? vpiNegedge
                         : declared.edge == sir::Edge::Both ? vpiAnyEdge
                                                            : vpiNoEdge;
        for (const auto& input : declared.inputs) {
            object.inputs.push_back(term(input, object.info.scopeName));
            object.inputs.back().edge = edge;
        }
        for (const auto& output : declared.outputs)
            object.outputs.push_back(term(output, object.info.scopeName));
        if (declared.data) object.data = term(*declared.data, object.info.scopeName);
        object.rows = std::move(rowsOf[i]);
        vpi_.timingObject(std::move(object));
    }
    // The transitions of an event as the bits of vpiEdge (31.5).
    const auto edges = [](std::uint8_t bits) {
        int made = vpiNoEdge;
        if ((bits & sir::kTimingEdge01) != 0) made |= vpiEdge01;
        if ((bits & sir::kTimingEdge0x) != 0) made |= vpiEdge0x;
        if ((bits & sir::kTimingEdge10) != 0) made |= vpiEdge10;
        if ((bits & sir::kTimingEdge1x) != 0) made |= vpiEdge1x;
        if ((bits & sir::kTimingEdgeX0) != 0) made |= vpiEdgex0;
        if ((bits & sir::kTimingEdgeX1) != 0) made |= vpiEdgex1;
        return made;
    };
    for (std::uint32_t i = 0; i < d_.timingChecks.size(); ++i) {
        const auto& check = d_.timingChecks[i];
        if (!check.written) continue;
        kernel::VpiTimingObject object;
        object.info.kind = vpiTchk;
        place(object.info, check.instance, check.loc);
        using K = sir::TimingCheckKind;
        switch (check.kind) {
            case K::Setup: object.checkType = vpiSetup; break;
            case K::Hold: object.checkType = vpiHold; break;
            case K::SetupHold: object.checkType = vpiSetupHold; break;
            case K::Removal: object.checkType = vpiRemoval; break;
            case K::Recovery: object.checkType = vpiRecovery; break;
            case K::RecRem: object.checkType = vpiRecrem; break;
            case K::Skew: object.checkType = vpiSkew; break;
            case K::TimeSkew: object.checkType = vpiTimeskew; break;
            case K::FullSkew: object.checkType = vpiFullskew; break;
            case K::Period: object.checkType = vpiPeriod; break;
            case K::Width: object.checkType = vpiWidth; break;
            case K::NoChange: object.checkType = vpiNoChange; break;
        }
        const auto& written = *check.written;
        object.reference = term(written.reference, object.info.scopeName);
        object.reference->edge = edges(check.reference.edges);
        if (written.data) {
            object.data = term(*written.data, object.info.scopeName);
            object.data->edge = edges(check.data.edges);
        }
        if (written.notifier)
            object.notifier = term(*written.notifier, object.info.scopeName).object;
        object.rows = {i};
        object.limits = written.limits;
        object.delays = delayChoices(written.choices);
        object.model = written.object;
        object.limitCount =
            kernel::timingCheckLimitCount(static_cast<kernel::TimingCheckKind>(check.kind));
        vpi_.timingObject(std::move(object));
    }
    return true;
}
// The value of a constant as VPI gives it, and its vpiConstType.
std::pair<kernel::VpiValue, int> foreignConstant(sir::ConstId id) {
    const auto& constant = d_.constant(id);
    kernel::VpiValue made;
    if (constant.type.kind == sir::TypeKind::String) {
        const auto width =
            static_cast<std::uint32_t>(std::max<std::size_t>(constant.bytes.size(), 1) * 8);
        made.type = {width, false, false, false};
        made.words.resize(kernel::wide::chunks(width));
        kernel::wide::fromText(made.words.data(), width, constant.bytes);
        return {std::move(made), vpiStringConst};
    }
    if (constant.type.kind == sir::TypeKind::ShortReal ||
        constant.type.kind == sir::TypeKind::Real) {
        auto bits = constant.aWords.front();
        if (constant.type.kind == sir::TypeKind::ShortReal)
            bits = std::bit_cast<std::uint64_t>(double(std::bit_cast<float>(std::uint32_t(bits))));
        made.type = {64, false, true, true};
        made.words.push_back({bits, 0});
        return {std::move(made), vpiRealConst};
    }
    made.type = foreignType(constant.type);
    made.words = chunks(Operand::constant(id));
    return {std::move(made), vpiBinaryConst};
}
static std::vector<kernel::VpiDelayChoice>
delayChoices(const std::vector<sir::DelayChoice>& source) {
    std::vector<kernel::VpiDelayChoice> made;
    made.reserve(source.size());
    for (const auto& one : source)
        made.push_back({one.min, one.typ, one.max});
    return made;
}
// The rows of the object model for the kernel (VPI_SPEC.md, "The object
// model"): the same graph, with constants and positions resolved.
void vpiModel(std::vector<kernel::VpiModelObject>& rows, std::vector<std::string>& files) {
    files = d_.sources;
    rows.reserve(d_.objectModel.size());
    for (const auto& source : d_.objectModel) {
        auto& row = rows.emplace_back();
        row.type = source.type;
        row.declared = source.declared;
        row.name = source.name;
        row.scope = source.scope;
        row.reads = source.reads;
        row.site = source.site;
        row.file = source.location.file;
        row.line = source.location.line;
        if (source.value != sir::kNone) {
            if (const auto& constant = d_.constant(source.value);
                constant.type.kind == sir::TypeKind::String)
                row.string = constant.bytes;
            row.value = foreignConstant(source.value).first;
        }
        row.computes = source.evaluator != sir::kNone;
        row.effects = source.effects;
        row.coverable = source.coverable;
        row.point = source.point;
        row.outcomes = source.outcomes;
        row.delays = delayChoices(source.delays);
        row.numbers.reserve(source.numbers.size());
        for (const auto& number : source.numbers)
            row.numbers.push_back({number.property, number.value});
        row.texts.reserve(source.texts.size());
        for (const auto& text : source.texts)
            row.texts.push_back({text.property, text.value});
        row.links.reserve(source.links.size());
        for (const auto& link : source.links)
            row.links.push_back({link.relation, link.rows, link.copies});
        row.asserts.reserve(source.asserts.size());
        for (const auto& assertion : source.asserts)
            row.asserts.push_back({assertion.site, assertion.predicates});
    }
    for (const auto& execution : d_.modelExecutions)
        rows[execution.row].executes = !execution.places.empty();
    for (std::uint32_t gate = 0; gate < d_.gateDelays.size(); ++gate)
        if (const auto row = d_.gateDelays[gate].object; row != UINT32_MAX) rows[row].gate = gate;
}
/// The value now of a row that is an expression (37.3.5). The function for it
/// runs apart from every process; the first or the running one only answers
/// for errors, as for a static condition (UNSPECIFIED_BEHAVIOR.md O8).
bool vpiEvaluate(std::uint32_t row, kernel::VpiValue& out, std::string& text) {
    const auto& source = d_.objectModel[row];
    const auto* owner = running_ != nullptr ? running_
                        : frames_.empty()   ? nullptr
                                            : &frames_.front();
    if (owner == nullptr || sched_.ending()) return false;
    const auto& function = d_.subroutine(source.evaluator);
    const auto body = bodyOf(source.evaluator);
    const auto type = source.temporary == sir::kNone
                          ? function.returnType
                          : tempTypes_[body.index()][source.temporary.index()];
    CollectionHold callback{*this};
    Frame scratch;
    scratch.vm = this;
    scratch.process = owner->process;
    scratch.kernelId = owner->kernelId;
    sir::Instr site;
    site.loc = function.loc;
    std::uint64_t steps = 0;
    const auto caller = act_;
    const auto base = caller.base + bodyTemps(caller.body);
    bool ok = false;
    std::string error;
    struct Asked {
        kernel::Context& context;
        std::string* outer;
        ~Asked() { context.setRequestError(outer); }
    } asked{context_, context_.setRequestError(&error)};
    try {
        std::vector<W4> words(chunksOf(type)), wide;
        ok = callWith(scratch, site, source.evaluator, {}, steps, &words.front(), &wide) ==
             Exit::Ret;
        if (ok && source.temporary != sir::kNone)
            std::copy_n(tempStack_.begin() +
                            static_cast<std::ptrdiff_t>(
                                base + tempOff_[body.index()][source.temporary.index()]),
                        words.size(), words.begin());
        else if (ok && words.size() > 1)
            words = std::move(wide);
        out.type = foreignType(type);
        if (out.type.text) text = strings_.get(words.front().a);
        if (type.kind == sir::TypeKind::ShortReal) {
            // VPI has every real value as a double.
            const auto bits = static_cast<std::uint32_t>(words.front().a);
            words.front().a = std::bit_cast<std::uint64_t>(double(std::bit_cast<float>(bits)));
            out.type.width = 64;
        }
        out.words = std::move(words);
    } catch (const StorageFailure& failure) {
        frameStatus(failure.error);
        ok = false;
    }
    act_ = caller;
    counters_.increment(cInstrs_, steps);
    if (ok) return true;
    text = std::move(error);
    return false;
}
/// The parts of slots that the value of such a row depends on.
bool vpiReads(std::uint32_t row, std::vector<kernel::SlotPart>& parts) {
    const auto& deps = depsOf(bodyOf(d_.objectModel[row].evaluator));
    if (deps.strength || deps.heap || deps.events || !deps.privateContainers.empty() ||
        !deps.refs.empty())
        return false;
    parts = deps.slots;
    return true;
}
/// Where a row of the object model is in the bodies.
const sir::ModelExecution& executionOf(std::uint32_t row) const {
    const auto found =
        std::ranges::lower_bound(d_.modelExecutions, row, {}, &sir::ModelExecution::row);
    return found != d_.modelExecutions.end() && found->row == row ? *found : nowhere_;
}
const sir::ModelExecution nowhere_;
bool vpiInEffect(std::uint32_t row, const kernel::SlotPart* part) const {
    return std::ranges::any_of(d_.objectModel[row].overrides, [&](const auto process) {
        const auto* frame =
            process.index() < overrides_.size() ? overrides_[process.index()] : nullptr;
        return frame != nullptr && frame->holding &&
               sched_.holdsAny(frame->level, frame->kernelId, part);
    });
}
/// The rows of the statements that have a callback (38.36.1), by the
/// instruction before which they are about to execute or have executed. For a
/// disable, that is the instruction that does it. The instruction itself
/// says that it is watched, so that no other pays for the question.
/// What happens to a scope at an instruction.
enum class ScopeMark : std::uint8_t { Start, Begin, End };
struct Watched {
    std::vector<std::uint32_t> ended;  ///< Those that have executed.
    std::vector<std::uint32_t> rows;   ///< In order: a statement before those in it.
    /// The scopes that begin or end here, while the threads are watched.
    std::vector<std::pair<std::uint32_t, ScopeMark>> scopes;
    bool kept = false;           ///< Watched also without any of these.
    ScalarCode* word = nullptr;  ///< Its decoded word, and what that does.
    ScalarOp op = ScalarOp::Watched;
};
std::map<const sir::Instr*, Watched> watched_;
/// The rows of the event controls that processes wait at from the start.
std::set<std::uint32_t> watchedStarts_;
bool interpretsAll_ = false;

void watchStatement(std::uint32_t row, bool after, bool on) {
    const auto& execution = executionOf(row);
    for (const auto& place : after ? execution.ends : execution.places) {
        if (place.instr == sir::ModelPlace::kStart) {
            if (on)
                watchedStarts_.insert(row);
            else
                watchedStarts_.erase(row);
            continue;
        }
        const auto body = bodyAt(place.body);
        const auto b = place.block.index();
        if (on) {
            auto& entry = watchInstruction(body, b, place.instr);
            auto& rows = after ? entry.ended : entry.rows;
            rows.insert(std::ranges::lower_bound(rows, row), row);
        } else {
            const auto& in = instrAt(place);
            auto& entry = watched_[&in];
            std::erase(after ? entry.ended : entry.rows, row);
            if (entry.kept || !entry.rows.empty() || !entry.ended.empty()) continue;
            info_[body.index()][b][place.instr].apart &=
                static_cast<std::uint8_t>(~InstrInfo::kWatched);
            if (entry.word) entry.word->op = entry.op;
            watched_.erase(&in);
        }
    }
    // Generated code does not stop at a statement. It has no wait of its own
    // in a design with a VPI library, so the VM takes over at any activation.
    if (on && !std::exchange(interpretsAll_, true))
        for (auto& f : frames_)
            interpretFrame(f);
}
Watched& watchInstruction(BodyId body, std::size_t b, std::size_t k) {
    const auto& in = bodyBlocks(body)[b].instrs[k];
    auto& info = info_[body.index()][b][k];
    auto& entry = watched_[&in];
    if ((info.apart & InstrInfo::kWatched) != 0) return entry;
    info.apart |= InstrInfo::kWatched;
    // A copy of a slot has no instructions of its own to stop at.
    transfers_[body.index()] = nullptr;
    auto& words = scalarBlocks_[body.index()][b];
    const auto word = std::ranges::find(words, &in, &ScalarCode::source);
    if (word == words.end()) return entry;
    // Words that run as one are apart again.
    for (auto at = word; word - at < 3; --at) {
        if (at->op == ScalarOp::ScaledOffset) at->op = ScalarOp::Move;
        if (at == words.begin()) break;
    }
    entry.word = &*word;
    entry.op = std::exchange(word->op, ScalarOp::Watched);
    return entry;
}
static void interpretFrame(Frame& f) {
    f.island = nullptr;
    f.ordinaryNative = nullptr;
}
/// Whether the instruction is a disable that the interpreter tells about itself:
/// only when it has ended something.
static bool endsActivity(const sir::Instr& in) {
    return in.op == Op::DisableScope || in.op == Op::DisableTask;
}
/// Statements have executed, or are about to, at an instruction.
[[gnu::noinline]] std::optional<Exit> statementsAt(Frame& f, const sir::Instr& in, bool wasStopped,
                                                   bool wasFinished) {
    // A callback may take any of them away.
    const auto [ended, rows, noted, kept, word, op] = watched_.at(&in);
    auto scopes = noted;
    const auto tell = [&](std::uint32_t row, bool after) {
        const bool watching = threadRows_ != nullptr;
        const At at(*this, here(f, in, row));
        vpi_.atStatement(row, after);
        if (watching || threadRows_ == nullptr) return !sched_.ending();
        // The callback asked for a thread: from this statement on, what begins
        // here is noted as it does.
        scopes = watched_.at(&in).scopes;
        std::erase_if(scopes, [&](const auto& scope) {
            return after ? scope.second == ScopeMark::End : scope.first < row;
        });
        return !sched_.ending();
    };
    for (const auto row : ended) {
        if (endsActivity(in) && d_.objectModel[row].type == vpiDisable) continue;
        if (!tell(row, true)) return Exit::Stop;
    }
    auto next = rows.begin();
    for (std::size_t i = 0; i < scopes.size(); ++i) {
        const auto [scope, mark] = scopes[i];
        // A block starts after its statement, and ends after those in it.
        while (next != rows.end() &&
               (mark == ScopeMark::End ? rowIn(*next, scope) : *next <= scope))
            if (!tell(*next++, false)) return Exit::Stop;
        const At at(*this, here(f, in));
        scopeAt(f, scope, mark, in);
        if (sched_.ending()) return Exit::Stop;
    }
    while (next != rows.end())
        if (!tell(*next++, false)) return Exit::Stop;
    if (&f == running_ && !f.records.empty() && f.records.back().body == act_.body)
        f.records.back().at = &in;
    if (!wasStopped && sched_.programStopped(f.kernelId)) return Exit::Killed;
    if (!wasFinished && f.finished) return Exit::Killed;
    return std::nullopt;
}
/// The always procedures whose event control is their list of triggers wait at
/// it from the start of the simulation.
void startStatements() {
    const auto rows = watchedStarts_;
    for (const auto row : rows)
        if (!sched_.ending()) vpi_.atStatement(row, false);
}
/// A disable has ended something (38.36.1).
[[gnu::noinline]] void toldOfDisable(const sir::Instr& in) {
    const auto found = watched_.find(&in);
    if (found == watched_.end()) return;
    const auto ended = found->second.ended;
    for (const auto row : ended)
        if (d_.objectModel[row].type == vpiDisable && !sched_.ending()) vpi_.atStatement(row, true);
}
bool prepareVpi() {
    // The time scale of each reflected scope, by its name.
    vpiScopes_.clear();
    std::set<std::string_view> clocking;
    for (const auto& declaration : d_.foreignObjects) {
        if (declaration.slot == sir::kNone)
            vpiScopes_.try_emplace(declaration.name, declaration.scale);
        if (declaration.scopeKind == sir::ForeignScopeKind::Clocking)
            clocking.insert(declaration.name);
    }
    for (const auto& instance : d_.instances) {
        if (vpiScopes_.contains(instance.scopeName)) continue;
        kernel::VpiObjectInfo info;
        info.unitScope = instance.kind == sir::InstanceKind::Unit;
        info.kind =
            info.unitScope || instance.kind == sir::InstanceKind::Package ? vpiPackage : vpiModule;
        info.name = instance.scopeName;
        info.definition = instance.definition;
        info.precision = d_.timePrecision;
        if (instance.parent != sir::kNone)
            info.scopeName = info.parentName = d_.instances[instance.parent.index()].scopeName;
        vpi_.object(std::move(info));
    }
    // The objects with a place for a value, and which of them are parts of an
    // element of an array of structures.
    std::vector<vpiHandle> declared(d_.foreignObjects.size());
    std::vector<bool> inArray(d_.foreignObjects.size());
    for (std::size_t i = 0; i < d_.foreignObjects.size(); ++i)
        for (const auto member : d_.foreignObjects[i].members)
            if (member != UINT32_MAX)
                inArray[member] = inArray[i] || !d_.foreignObjects[i].dims.empty() ||
                                  d_.foreignObjects[i].containers != 0;
    // A structure is a net when the storage of its members is.
    const auto ofNet = [&](std::size_t row) {
        while (row < d_.foreignObjects.size() && !d_.foreignObjects[row].members.empty())
            row = d_.foreignObjects[row].members.front();
        return row < d_.foreignObjects.size() && d_.foreignObjects[row].slot != sir::kNone &&
               d_.slot(d_.foreignObjects[row].slot).kind != sir::SlotKind::Var;
    };
    for (std::size_t row = 0; row < d_.foreignObjects.size(); ++row) {
        const auto& declaration = d_.foreignObjects[row];
        if (declaration.slot == sir::kNone) {
            kernel::VpiObjectInfo info;
            info.name = declaration.name;
            info.automatic = declaration.automatic;
            info.cell = declaration.cell;
            info.virtualMethod = declaration.virtualMethod;
            info.localParameter = declaration.localParameter;
            info.leafName = declaration.leafName;
            info.scopeName = info.parentName = declaration.scope;
            info.unit = declaration.scale.unit;
            info.precision = declaration.scale.precision;
            info.line = declaration.location.line;
            info.file = declaration.location.file < d_.sources.size()
                            ? d_.sources[declaration.location.file]
                            : std::string{};
            if (const auto& udp = declaration.udp) {
                const auto drive = sir::sequentialUdpDrive(d_, udp->process, udp->state);
                if (!drive) return false;
                const auto p = udp->process.index();
                const auto& in = d_.processes[p].blocks[drive->block].instrs[drive->instruction];
                const auto delayed = in.op == Op::DriveDelay
                                         ? info_[p][drive->block][drive->instruction].driver
                                         : UINT32_MAX;
                const auto& out = udp->driver;
                info.kind = vpiUdp;
                info.type = {1, true, false, false};
                info.scalar = true;
                info.binding.isSlot = true;
                info.binding.slot = {kernelSlot(udp->state), 0, 0, 1};
                info.binding.rootWidth = 1;
                info.udp = kernel::VpiUdpDriver{{kernelSlot(out.slot), out.firstElem, out.lsb, 1},
                                                delayed};
                vpi_.object(std::move(info));
                continue;
            }
            if (declaration.parameter != sir::kNone) {
                const auto& constant = d_.constant(declaration.parameter);
                info.kind = vpiParameter;
                info.left = declaration.left;
                info.right = declaration.right;
                info.scalar = declaration.scalar;
                auto [effective, constantType] = foreignConstant(declaration.parameter);
                info.type = effective.type;
                vpi_.parameter(std::move(info), std::move(effective), constantType,
                               declaration.localParameter, constant.bytes);
                continue;
            }
            switch (declaration.scopeKind) {
                case sir::ForeignScopeKind::Module:
                case sir::ForeignScopeKind::Interface:
                case sir::ForeignScopeKind::Program: {
                    using S = sir::ForeignScopeKind;
                    info.kind = declaration.scopeKind == S::Interface ? vpiInterface
                                : declaration.scopeKind == S::Program ? vpiProgram
                                                                      : vpiModule;
                    const auto instance = std::ranges::find(d_.instances, declaration.name,
                                                            &sir::Instance::scopeName);
                    if (instance != d_.instances.end()) info.definition = instance->definition;
                    for (const auto& port : declaration.ports) {
                        kernel::VpiObjectInfo pin;
                        pin.kind = vpiPort;
                        pin.name = declaration.name + "." + port.name;
                        pin.leafName = port.name;
                        pin.scopeName = declaration.name;
                        pin.type.width = port.width;
                        pin.scalar = port.width == 1;
                        pin.portDirection = port.direction == sir::Direction::Input    ? vpiInput
                                            : port.direction == sir::Direction::Output ? vpiOutput
                                                                                       : vpiInout;
                        pin.portIndex = static_cast<int>(port.index);
                        vpi_.object(std::move(pin));
                    }
                    break;
                }
                case sir::ForeignScopeKind::Begin: info.kind = vpiNamedBegin; break;
                case sir::ForeignScopeKind::Fork: info.kind = vpiNamedFork; break;
                case sir::ForeignScopeKind::Task: info.kind = vpiTask; break;
                case sir::ForeignScopeKind::Function: info.kind = vpiFunction; break;
                case sir::ForeignScopeKind::Generate:
                    info.kind = vpiGenScope;
                    info.generateArray = declaration.generateArray;
                    info.generateIndex = declaration.generateIndex;
                    break;
                case sir::ForeignScopeKind::GenerateArray: info.kind = vpiGenScopeArray; break;
                case sir::ForeignScopeKind::Clocking: info.kind = vpiClockingBlock; break;
                case sir::ForeignScopeKind::Class: info.kind = vpiClassDefn; break;
                case sir::ForeignScopeKind::ClassParameter: info.kind = vpiParameter; break;
                case sir::ForeignScopeKind::Property: info.kind = vpiPropertyDecl; break;
                case sir::ForeignScopeKind::Assertion: info.kind = vpiAssertion; break;
                case sir::ForeignScopeKind::Nettype: info.kind = vpiNettypeDecl; break;
                case sir::ForeignScopeKind::None:
                    if (sir::isInterconnect(declaration)) {
                        vpiConnectedNet(declaration, std::move(info));
                        continue;
                    }
                    if (!declaration.members.empty()) {
                        const bool net = ofNet(row);
                        info.elementKind = declaredType(declaration.variable, false, false, net);
                        info.kind = declaration.dims.empty() ? info.elementKind
                                    : net                    ? vpiNetArray
                                                             : vpiArrayVar;
                        info.binding.net = net;
                        for (const auto& dim : declaration.dims)
                            info.dimensions.emplace_back(dim.left, dim.right);
                        info.inArray = inArray[row];
                        declared[row] = vpi_.object(std::move(info));
                        continue;
                    }
                    if (!declaration.automatic) return false;
                    info.kind = declaredType(declaration.variable, declaration.integer, false);
                    info.left = declaration.left;
                    info.right = declaration.right;
                    info.scalar = declaration.scalar;
                    info.type.width =
                        static_cast<std::uint32_t>(std::abs(info.left - info.right) + 1);
                    break;
            }
            vpi_.object(std::move(info));
            continue;
        }
        const auto& slot = d_.slot(declaration.slot);
        kernel::VpiObjectInfo info;
        info.name = declaration.name;
        info.leafName = declaration.leafName;
        info.scopeName = info.parentName = declaration.scope;
        info.type = foreignType(slot.type);
        info.unitScope = d_.instance(slot.instance).kind == sir::InstanceKind::Unit;
        info.expanded = declaration.expanded;
        info.scalar = declaration.scalar;
        const bool net = slot.kind != sir::SlotKind::Var;
        info.elementKind =
            declaredType(declaration.variable, declaration.integer, info.type.real, net);
        info.inArray = inArray[row];
        // Managed handles expose identity and relations, never their raw storage as bits.
        const bool opaque = slot.type.kind == sir::TypeKind::Event ||
                            slot.type.kind == sir::TypeKind::Class ||
                            slot.type.kind == sir::TypeKind::VirtualInterface ||
                            slot.type.kind == sir::TypeKind::Chandle ||
                            slot.type.kind == sir::TypeKind::String || sir::isContainer(slot.type);
        info.managed = opaque;
        for (const auto& range : declaration.packedRanges)
            info.packedRanges.emplace_back(range.left, range.right);
        info.elements = containerElements(slot.type);
        if (declaration.containers != 0) {
            // The storage of a member says what the containers around the
            // structure are.
            info.elements.resize(declaration.containers);
            auto& held = info.elements.back();
            held.kind = declaredType(declaration.variable, false, false);
            held.type = {};
            held.dimensions.clear();
        }
        if (opaque) {
            info.elementKind = sir::isContainer(slot.type)               ? vpiArrayVar
                               : slot.type.kind == sir::TypeKind::String ? vpiStringVar
                               : slot.type.kind == sir::TypeKind::Event  ? vpiNamedEvent
                               : slot.type.kind == sir::TypeKind::Class  ? vpiClassVar
                               : slot.type.kind == sir::TypeKind::Chandle
                                   ? vpiChandleVar
                                   : vpiVirtualInterfaceVar;
        }
        info.kind = slot.dims.empty()                        ? info.elementKind
                    : net                                    ? vpiNetArray
                    : slot.type.kind == sir::TypeKind::Event ? vpiNamedEventArray
                                                             : vpiArrayVar;
        info.file = declaration.location.file < d_.sources.size()
                        ? d_.sources[declaration.location.file]
                        : std::string{};
        info.line = declaration.location.line;
        info.unit = declaration.scale.unit;
        info.precision = declaration.scale.precision;
        info.left = declaration.left;
        info.right = declaration.right;
        info.binding.isSlot = !opaque;
        // 14.13, 14.16: only the clocking event and synchronous drives write
        // the variables of a clocking block.
        info.binding.writable =
            (!opaque || sir::isContainer(slot.type) || slot.type.kind == sir::TypeKind::String) &&
            slot.kind == sir::SlotKind::Var && !clocking.contains(declaration.scope);
        info.binding.net = slot.kind != sir::SlotKind::Var;
        info.binding.netWritable = declaration.netWritable;
        info.binding.atomic = slot.kind == sir::SlotKind::Nettype;
        info.netType = vpiKindOf(declaration.slot);
        info.throughPort = declaration.throughPort;
        info.binding.slot = {kernelSlot(declaration.slot), 0, 0, info.type.width};
        info.binding.rootWidth = info.type.width;
        for (const auto& dim : slot.dims)
            info.dimensions.emplace_back(dim.left, dim.right);
        declared[row] = vpi_.object(std::move(info));
        vpiAttributes(declaration, declared[row]);
    }
    // Inner structures first: their rows come after those around them.
    for (auto row = d_.foreignObjects.size(); row-- > 0;) {
        if (d_.foreignObjects[row].members.empty()) continue;
        std::vector<vpiHandle> members;
        for (const auto member : d_.foreignObjects[row].members)
            members.push_back(member == UINT32_MAX ? nullptr : declared[member]);
        vpi_.structure(declared[row], std::move(members));
    }
    vpi_.model([](void* owner, auto& rows,
                  auto& files) { static_cast<Interpreter*>(owner)->vpiModel(rows, files); },
               [](void* owner, std::uint32_t row, const kernel::SlotPart* part) {
                   return static_cast<Interpreter*>(owner)->vpiInEffect(row, part);
               },
               [](void* owner, std::uint64_t handle) -> std::string {
                   // 25.9: the value of a virtual interface is null or an instance.
                   const auto& instances = static_cast<Interpreter*>(owner)->d_.instances;
                   return handle == 0 || handle > instances.size()
                              ? std::string{}
                              : instances[handle - 1].scopeName;
               },
               [](void* owner, std::uint32_t row, bool after, bool on) {
                   static_cast<Interpreter*>(owner)->watchStatement(row, after, on);
               },
               this);
    vpi_.threads(vpiThreads());
    vpi_.classes(vpiClasses());
    vpi_.delays({this,
                 [](void* vm) -> const kernel::sdf::Design* {
                     auto& self = *static_cast<Interpreter*>(vm);
                     return self.d_.loadPoints.empty() ? nullptr : &self.sdfDesign();
                 },
                 static_cast<unsigned>(d_.delayMember + 1)});
    vpi_.coverage({this, [](void* vm) -> kernel::CoverageAccess& {
                       return static_cast<Interpreter*>(vm)->coverageAccess();
                   }});
    vpi_.expressions(
        {this,
         [](void* owner, std::uint32_t row, kernel::VpiValue& value, std::string& text) {
             return static_cast<Interpreter*>(owner)->vpiEvaluate(row, value, text);
         },
         [](void* owner, std::uint32_t row, std::vector<kernel::SlotPart>& parts) {
             return static_cast<Interpreter*>(owner)->vpiReads(row, parts);
         }});
    if (!prepareVpiTiming()) return false;
    const auto routines = vpi_.routines();
    for (std::uint32_t b = 0; b < info_.size(); ++b) {
        const BodyId body{b};
        std::map<std::uint32_t, const sir::Instr*> definitions;
        for (const auto& block : bodyBlocks(body))
            for (const auto& in : block.instrs)
                if (in.result != sir::kNone) definitions.emplace(in.result.index(), &in);
        for (const auto& block : bodyBlocks(body))
            for (const auto& in : block.instrs) {
                if (in.op != Op::Syscall || in.operands.empty() ||
                    in.operands[0].text != "$vpi.call")
                    continue;
                const auto& ops = in.operands;
                const auto routine = static_cast<std::uint32_t>(value(ops[1]).a),
                           site = static_cast<std::uint32_t>(value(ops[3]).a);
                const auto binding =
                    routine >= routines.size() && in.type.kind == sir::TypeKind::Void
                        ? vpi_.unresolvedTask(ops[2].text)
                        : routine;
                if ((routine >= routines.size() &&
                     (binding == UINT32_MAX || in.type.kind != sir::TypeKind::Void)) ||
                    (routine < routines.size() && routines[routine].name != ops[2].text)) {
                    vpi_.reportError("VPI routine registration differs from the design manifest");
                    return false;
                }
                std::vector<kernel::VpiArgument> arguments;
                if (vpiWidths_.size() <= site) vpiWidths_.resize(std::size_t{site} + 1);
                for (std::size_t i = 7; i < ops.size(); i += 5) {
                    kernel::VpiArgument arg;
                    const auto type = ops[i].kind == Operand::Kind::Subroutine
                                          ? d_.subroutine(ops[i].asSubroutine()).returnType
                                          : typeIn(body, ops[i]);
                    arg.value.type = foreignType(type);
                    arg.value.words.resize(kernel::wide::chunks(arg.value.type.width));
                    arg.name = ops[i + 3].text;
                    arg.available = false;
                    for (const auto& declaration : d_.foreignArguments)
                        if (declaration.site == site && declaration.argument == (i - 7) / 5)
                            arg.declaration = kernel::VpiDeclaration{
                                declaration.left, declaration.right, declaration.scalar,
                                declaration.integer,
                                declaration.partSelect ? vpiPartSelect
                                : declaration.variable == sir::ForeignVariableKind::None
                                    ? 0
                                    : declaredType(declaration.variable, declaration.integer,
                                                   false)};
                    if (ops[i].kind == Operand::Kind::Const) {
                        arg.value.words = chunks(ops[i]);
                        arg.available = true;
                    }
                    arg.elements = containerElements(type);
                    argumentMetadata(arg, ops[i + 4].text);
                    std::uint32_t rootWidth = type.width;
                    if (ops[i + 1].kind == Operand::Kind::Temp) {
                        const auto found = definitions.find(ops[i + 1].id);
                        if (found != definitions.end() && found->second->op == Op::RefMake) {
                            const auto& target = found->second->operands[0];
                            if (target.kind == Operand::Kind::Frame) {
                                const auto& frame = bodyFrame(body)[target.id];
                                rootWidth = frame.type.kind == sir::TypeKind::Ref
                                                ? foreignType(frame.target).width
                                                : foreignType(frame.type).width;
                            } else if (target.kind == Operand::Kind::Slot) {
                                rootWidth = d_.slot(target.asSlot()).type.width;
                                if ((found->second->operands.size() == 1 ||
                                     (found->second->operands.size() == 2 &&
                                      found->second->operands.back().kind ==
                                          Operand::Kind::Text)) &&
                                    ops[i + 2].kind == Operand::Kind::Const) {
                                    arg.binding.isSlot = true;
                                    arg.binding.slot = {
                                        kernelSlot(target.asSlot()), 0,
                                        static_cast<std::uint32_t>(value(ops[i + 2]).a),
                                        type.width};
                                    arg.binding.netWritable = netWrites(ops[i + 4].text);
                                    arg.binding.net =
                                        arg.binding.netWritable || ops[i + 4].text == "net";
                                    arg.binding.atomic =
                                        d_.slot(target.asSlot()).kind == sir::SlotKind::Nettype;
                                    arg.binding.rootWidth = rootWidth;
                                }
                            }
                        }
                    }
                    vpiWidths_[site].push_back(rootWidth);
                    arguments.push_back(std::move(arg));
                }
                const auto unit = static_cast<std::int32_t>(value(ops[5]).a),
                           precision = static_cast<std::int32_t>(value(ops[6]).a);
                if (!vpi_.compileCall(site, binding, ops[4].text, arguments, foreignType(in.type),
                                      unit, precision,
                                      in.loc.file < d_.sources.size() ? d_.sources[in.loc.file]
                                                                      : std::string{},
                                      in.loc.line))
                    return false;
            }
    }
    return true;
}
