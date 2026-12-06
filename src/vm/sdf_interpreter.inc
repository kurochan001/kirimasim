// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// $sdf_annotate (P6 M6, SYSTEM_TASKS.md 16, docs/notes/p6-sdf-proposal.md):
// the VM reads the call's arguments and the file, and the kernel's reader
// and annotator do the rest over a model of the design made once from SIR.

std::optional<kernel::sdf::Design> sdfDesign_;

/// The model of the design that the annotator matches SDF with: the
/// instances, and each path declaration with the kernel rows of its pairs of
/// bits, in the order configureModulePaths was given them.
const kernel::sdf::Design& sdfDesign() {
    if (sdfDesign_) return *sdfDesign_;
    namespace sdf = kernel::sdf;
    static_assert(static_cast<int>(sir::ConditionNodeKind::Replicate) ==
                  static_cast<int>(sdf::NodeKind::Replicate));
    static_assert(static_cast<int>(sir::ConditionOperator::LogicalOr) ==
                  static_cast<int>(sdf::Operator::LogicalOr));
    sdf::Design model;
    model.precision = d_.timePrecision;
    std::map<std::string, int> precisions;
    for (const auto& row : d_.foreignObjects)
        if (row.slot == sir::kNone) precisions.try_emplace(row.name, row.scale.precision);
    for (const auto& instance : d_.instances) {
        sdf::DesignInstance made;
        made.name = instance.scopeName;
        made.definition = instance.kind == sir::InstanceKind::Module ? instance.definition : "";
        made.parent = instance.parent == sir::kNone ? UINT32_MAX : instance.parent.index();
        const auto at = precisions.find(instance.scopeName);
        made.precision = at != precisions.end() ? at->second : d_.timePrecision;
        model.instances.push_back(std::move(made));
    }
    const auto terminal = [](const sir::WrittenTerminal& t) {
        return sdf::DesignTerminal{t.name, t.msb, t.lsb, t.select != sir::TerminalSelect::Whole};
    };
    const auto nodes = [](const std::vector<sir::ConditionNode>& tree) {
        std::vector<sdf::DesignNode> out;
        out.reserve(tree.size());
        for (const auto& node : tree) {
            sdf::DesignNode made;
            made.kind = static_cast<sdf::NodeKind>(node.kind);
            made.op = static_cast<sdf::Operator>(node.op);
            made.operands = node.operands;
            made.name = node.name;
            made.select = node.select == sir::TerminalSelect::Bit ? sdf::DesignNode::Select::Bit
                          : node.select == sir::TerminalSelect::Part
                              ? sdf::DesignNode::Select::Part
                              : sdf::DesignNode::Select::Whole;
            made.msb = node.msb;
            made.lsb = node.lsb;
            made.value = node.value;
            made.known = node.known;
            out.push_back(std::move(made));
        }
        return out;
    };
    for (const auto& declared : d_.pathDeclarations) {
        sdf::DesignPath path;
        path.instance = declared.instance.index();
        for (const auto& t : declared.inputs)
            path.inputs.push_back(terminal(t));
        for (const auto& t : declared.outputs)
            path.outputs.push_back(terminal(t));
        path.edge = declared.edge == sir::Edge::Pos    ? sdf::PathEdge::Pos
                    : declared.edge == sir::Edge::Neg  ? sdf::PathEdge::Neg
                    : declared.edge == sir::Edge::Both ? sdf::PathEdge::Both
                                                       : sdf::PathEdge::Any;
        path.enable = declared.enable == sir::ModulePathEnable::Condition
                          ? sdf::PathEnable::Condition
                      : declared.enable == sir::ModulePathEnable::IfNone ? sdf::PathEnable::IfNone
                                                                         : sdf::PathEnable::Always;
        path.condition = nodes(declared.condition);
        model.paths.push_back(std::move(path));
    }
    // The timing checks, in the order configureTimingChecks takes them.
    for (std::uint32_t k = 0; k < d_.timingChecks.size(); ++k) {
        const auto& check = d_.timingChecks[k];
        if (!check.written) continue;
        const auto& w = *check.written;
        sdf::DesignCheck made;
        made.instance = check.instance.index();
        made.order = k;
        made.kind = static_cast<kernel::TimingCheckKind>(check.kind);
        made.reference = terminal(w.reference);
        if (w.data) made.data = terminal(*w.data);
        made.referenceEdges = check.reference.edges;
        made.dataEdges = check.data.edges;
        made.referenceCondition = nodes(w.referenceCondition);
        made.dataCondition = nodes(w.dataCondition);
        made.timestampCondition = nodes(w.timestampCondition);
        made.timecheckCondition = nodes(w.timecheckCondition);
        made.referenceConditioned = check.reference.condition != sir::kNone;
        made.dataConditioned = check.data.condition != sir::kNone;
        made.timestampConditioned = check.timestampCondition != sir::kNone;
        made.timecheckConditioned = check.timecheckCondition != sir::kNone;
        made.referenceText = check.reference.text;
        made.dataText = check.data.text;
        model.checks.push_back(std::move(made));
    }
    // P6 M6 step 3: the gates, in the order of the kernel's tables.
    model.gates.reserve(d_.gateDelays.size());
    for (const auto& gate : d_.gateDelays) {
        sdf::DesignGate made;
        made.name = gate.name;
        made.primitive = gate.primitive;
        made.instance = gate.instance.index();
        for (const auto& drive : gate.drives)
            made.drives.push_back({drive.instance.index(), drive.port, drive.msb, drive.lsb});
        model.gates.push_back(std::move(made));
    }
    // P6 M6 steps 4 and 5: the interconnect nets and load points' rows, in
    // the order of the kernel's load points.
    model.nets.reserve(d_.interconnectNets.size());
    for (const auto& net : d_.interconnectNets) {
        sdf::DesignNet made;
        for (const auto& name : net.names)
            made.names.push_back(
                {name.instance.index(), name.name, name.index,
                 name.direction == sir::TerminalDirection::Input    ? sdf::NetName::Input
                 : name.direction == sir::TerminalDirection::Output ? sdf::NetName::Output
                 : name.direction == sir::TerminalDirection::InOut  ? sdf::NetName::InOut
                                                                    : sdf::NetName::Net});
        made.sources = net.sources;
        model.nets.push_back(std::move(made));
    }
    model.loads.reserve(d_.loadPoints.size());
    for (const auto& point : d_.loadPoints)
        model.loads.push_back({point.instance.index(), point.port, point.index, point.net,
                               point.source == sir::kWholeSource  ? sdf::kLoadWhole
                               : point.source == sir::kRestSource ? sdf::kLoadRest
                                                                  : point.source});
    // A row's bits: the offsets from the least significant bit of its
    // terminals, as declared indices of the declaration's bits.
    const auto index = [](const sdf::DesignTerminal& t, std::uint32_t offset) {
        return t.msb >= t.lsb ? t.lsb + static_cast<std::int64_t>(offset)
                              : t.lsb - static_cast<std::int64_t>(offset);
    };
    std::uint32_t order = 0;
    for (const auto& path : d_.modulePaths) {
        for (const auto& bit : sir::modulePathBits(path)) {
            if (path.declaration < model.paths.size()) {
                auto& made = model.paths[path.declaration];
                if (path.input < made.inputs.size() && path.output < made.outputs.size()) {
                    sdf::DesignPathRow row;
                    row.order = order;
                    row.input = path.input;
                    row.output = path.output;
                    row.source = index(made.inputs[path.input], bit.source.lsb - path.source.lsb);
                    row.destination =
                        index(made.outputs[path.output], bit.origin.index() - path.origin.index());
                    made.rows.push_back(row);
                }
            }
            ++order;
        }
    }
    sdfDesign_ = std::move(model);
    return *sdfDesign_;
}

/// (scope, member, reject, error, sdf_file, config_file, log_file,
/// mtm_spec, scale_factors, scale_type), SYSTEM_TASKS.md 16.
bool sdfAnnotate(const sir::Process& p, const sir::Instr& in) {
    namespace sdf = kernel::sdf;
    const auto& ops = in.operands;
    const auto text = [&](std::size_t i) { return std::string(strings_.get(value(ops[i]).a)); };
    const auto scope = static_cast<std::uint32_t>(value(ops[1]).a);
    const auto tool = static_cast<sdf::Member>(value(ops[2]).a);
    const std::string file = text(5), config = text(6), log = text(7);
    if (!config.empty()) {
        designErrorIn(p, in,
                      "$sdf_annotate: config_file \"" + config +
                          "\": kirimasim reads no configuration file");
        return true;
    }
    sdf::Options options;
    if (const auto error = sdf::readOptions(text(8), text(9), text(10), tool, options)) {
        designErrorIn(p, in, *error);
        return true;
    }
    bool readError = false;
    const auto contents = kernel::readFile(files_.path(file, false), &readError);
    if (!contents) {
        designErrorIn(p, in,
                      std::string("$sdf_annotate: ") +
                          (readError ? "cannot read \"" : "cannot open \"") + file + "\"");
        return true;
    }
    const auto scopeName = d_.instance(instanceOf(p)).scopeName;
    const auto at = [&](sdf::Position position) {
        return kernel::ReportSite{file, scopeName, position.line, position.column, true};
    };
    const auto read = sdf::read(*contents);
    if (!read.file) {
        context_.report(KIRIMA_REPORT_RUNTIME, 0, at(read.at), read.error);
        return true;
    }
    const auto& model = sdfDesign();
    auto design = model;
    design.pulseReject = value(ops[3]).a;
    design.pulseError = value(ops[4]).a;
    const auto result = sdf::annotate(design, scope, *read.file, options, sched_);
    for (const auto& warning : result.warnings) {
        std::string text = file;
        text += ':';
        text += std::to_string(warning.at.line);
        text += ':';
        text += std::to_string(warning.at.column);
        text += ": warning: ";
        text += warning.text;
        text += " [";
        text += scopeName;
        text += " @ ";
        text += sir::diagnosticTime(sched_.time(), d_.timePrecision);
        text += ']';
        output_.message(text);
    }
    if (!log.empty()) {
        std::string lines;
        for (const auto& line : result.log) {
            lines += file;
            lines += ':';
            lines += line;
            lines += '\n';
        }
        if (result.error) {
            lines += file;
            lines += ':';
            lines += std::to_string(result.error->at.line);
            lines += ':';
            lines += std::to_string(result.error->at.column);
            lines += ": error: ";
            lines += result.error->text;
            lines += '\n';
        }
        const auto outcome = kernel::writeMemoryFile(files_.path(log, true), lines);
        if (outcome != kernel::MemoryWrite::Done) {
            designErrorIn(p, in, "$sdf_annotate: cannot write the log file \"" + log + "\"");
            return true;
        }
    }
    if (result.error) {
        if (result.error->at.line == 0)
            designErrorIn(p, in, "$sdf_annotate: " + result.error->text);
        else
            context_.report(KIRIMA_REPORT_RUNTIME, 0, at(result.error->at), result.error->text);
    }
    return true;
}
