// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

bool coverageCall(const sir::Process& process, const sir::Instr& in, SysTask task) {
    const auto& ops = in.operands;
    auto& coverage = context_.coverage();
    const auto arg = [&](std::size_t n) { return value(ops[n]).a; };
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
        auto& constructor = coverageSites_.at(&in);
        if (!constructor.type) {
            std::vector<kernel::CoverageItem> items;
            for (std::size_t j = layout.firstItem; j < ops.size(); j += layout.itemSize) {
                kernel::CoverageItem item;
                item.label = ops[j].text;
                if (layout.merged) item.typeWeight = static_cast<std::uint32_t>(arg(j + 9));
                for (std::size_t k = 0; k < item.source.size(); ++k)
                    item.source[k] = static_cast<std::uint32_t>(arg(j + 1 + k));
                const auto i = j + 4;
                item.bins = static_cast<std::uint32_t>(arg(i));
                item.threshold = static_cast<std::uint32_t>(arg(i + 1));
                item.weight = static_cast<std::uint32_t>(arg(i + 2));
                if (arg(i + 3) != UINT32_MAX)
                    item.cross =
                        kernel::CoverageItem::Cross{static_cast<std::uint32_t>(arg(i + 3)),
                                                    static_cast<std::uint32_t>(arg(i + 4))};
                items.push_back(item);
            }
            std::optional<kernel::Coverage::Declaration> declaration;
            if (layout.typed) {
                declaration = kernel::Coverage::Declaration{
                    static_cast<std::uint32_t>(arg(layout.name + 1)),
                    static_cast<std::uint32_t>(arg(layout.name + 2)), layout.merged,
                    layout.merged && arg(layout.name + 3) == 3};
            }
            constructor.type = coverage.define(std::move(items), constructor.site,
                                               ops[layout.name].text, declaration);
            if (!constructor.type) {
                fail(process, "invalid coverage definition");
                return false;
            }
        }
        if (auto handle = coverage.construct(*constructor.type)) {
            if (owned) coverageOwners_.emplace(*handle, std::move(owner));
            temp(in.result) = {*handle, 0};
            return true;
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
                const auto bins = arg(i++);
                const auto readRanges = [&](auto& bin) {
                    const auto ranges = arg(i++);
                    for (std::uint32_t r = 0; r < ranges; ++r) {
                        const auto right = value(ops[i + 1]);
                        if (ops[i].kind == sir::Operand::Kind::Text)
                            bin.emplace_back(right, right);
                        else
                            bin.emplace_back(value(ops[i]), right);
                        i += 2;
                    }
                };
                for (std::uint32_t b = 0; b < bins; ++b)
                    readRanges(item.bins.emplace_back());
                while (i < ops.size() && ops[i].kind == sir::Operand::Kind::Text) {
                    ++i;  // Verified illegal marker.
                    auto& bin = item.illegal.emplace_back();
                    bin.name = ops[i++].text;
                    readRanges(bin.ranges);
                }
                if (!item.illegal.empty())
                    item.site = reportSite(in.loc, d_.instance(instanceOf(process)).scopeName);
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
        if (task == SysTask::CoverageSample) {
            std::vector<std::vector<std::uint32_t>> matched;
            std::vector<kernel::CoverageSample> points;
            for (std::size_t i = 2; i < ops.size();) {
                const auto count = arg(i++);
                const bool enabled = arg(i++) != 0;
                auto& bins = matched.emplace_back();
                for (std::uint32_t j = 0; j < count; ++j)
                    if (arg(i++) != 0) bins.push_back(j);
                while (i < ops.size() && ops[i].kind == sir::Operand::Kind::Text) {
                    if (enabled && arg(i + 2) && coverage.enabled(handle).value_or(false)) {
                        designErrorIn(process, in,
                                      "illegal coverage bin '" + ops[i + 1].text + "' matched");
                        return false;
                    }
                    i += 3;
                }
                points.push_back({bins, enabled});
            }
            if (coverage.sample(handle, points)) return true;
        }
        const bool typeQuery =
            task == SysTask::CoverageTypePercent || task == SysTask::CoverageTypeCount;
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
