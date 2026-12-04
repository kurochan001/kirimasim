// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

bool coverageCall(const sir::Process& process, const sir::Instr& in, SysTask task) {
    const auto& ops = in.operands;
    auto& coverage = context_.coverage();
    const auto arg = [&](std::size_t n) { return value(ops[n]).a; };
    if (task == SysTask::CoverageNew) {
        const bool owned = ops[1].kind != Operand::Kind::Text;
        const std::size_t nameIndex = owned ? 2 : 1;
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
            for (std::size_t j = nameIndex + 1; j < ops.size(); j += 9) {
                kernel::CoverageItem item;
                item.label = ops[j].text;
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
            constructor.type =
                coverage.define(std::move(items), constructor.site, ops[nameIndex].text);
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
                points.push_back({bins, enabled});
            }
            if (coverage.sample(handle, points)) return true;
        }
        if (task == SysTask::CoverageCount || task == SysTask::CoveragePercent) {
            const auto index = static_cast<std::uint32_t>(arg(2));
            if (task == SysTask::CoveragePercent && index == UINT32_MAX) {
                if (const auto score = coverage.groupScore(handle)) {
                    temp(in.result) = {std::bit_cast<std::uint64_t>(*score), 0};
                    return true;
                }
            } else if (const auto score = coverage.itemScore(handle, index)) {
                const auto result = task == SysTask::CoveragePercent
                                        ? std::bit_cast<std::uint64_t>(score->percentage)
                                        : (arg(3) != 0 ? score->total : score->covered);
                temp(in.result) = {result, 0};
                return true;
            }
        }
    }
    fail(process, "invalid covergroup instance or sample");
    return false;
}
