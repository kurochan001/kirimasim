// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The SDF annotator (P6 M6, docs/notes/p6-sdf-proposal.md sections 2 to 10):
// cells located below the scope, their items matched with the design in
// file order, values selected, scaled, converted and written through the
// scheduler's writes that VPI uses (Scheduler::writeModulePathDelays).

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <new>
#include <span>
#include <string>
#include <utility>

#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/sdf_annotate.h"
#include "kirimasim/kernel/sim.h"

namespace kirimasim::kernel::sdf {
namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t'))
        s.remove_suffix(1);
    return s;
}

/// A name in an instance's hierarchical name: its text without escapes, and
/// whether it was an escaped identifier.
struct Component {
    std::string text;
    bool escaped = false;
};
/// The components of `name` after `prefix` and its dot, or of all of it.
std::vector<Component> components(std::string_view name) {
    std::vector<Component> parts;
    std::size_t i = 0;
    while (i < name.size()) {
        Component c;
        if (name[i] == '\\') {
            c.escaped = true;
            ++i;
            while (i < name.size() && name[i] != ' ')
                c.text += name[i++];
            if (i < name.size()) ++i;  // the space that ends it
        } else {
            while (i < name.size() && name[i] != '.')
                c.text += name[i++];
        }
        parts.push_back(std::move(c));
        if (i < name.size() && name[i] == '.') ++i;
    }
    return parts;
}

/// One transition's limit as the run keeps it.
struct Limit {
    std::uint64_t value = 0;
    bool percent = false;
};

/// The delays and limits of one row after an item, before they are written.
struct RowWrite {
    std::uint32_t order = 0;
    std::uint32_t path = 0;
    const DesignPathRow* row = nullptr;
    ModulePathDelays delays{};
    ModulePathTransitionLimits limits{};
};

/// The place in a list of 1, 2, 3, 6 or 12 values that gives each of the
/// first six transitions (30.5.1).
constexpr std::array<std::array<std::uint8_t, 6>, 13> kSource = [] {
    std::array<std::array<std::uint8_t, 6>, 13> s{};
    s[1] = {0, 0, 0, 0, 0, 0};
    s[2] = {0, 1, 0, 0, 1, 1};
    s[3] = {0, 1, 2, 0, 2, 1};
    s[6] = {0, 1, 2, 3, 4, 5};
    s[12] = {0, 1, 2, 3, 4, 5};
    return s;
}();
/// The x transitions: the two transitions each takes the least or the most
/// of (30.5.1), as places in ModulePathDelays.
struct XFormula {
    std::uint8_t a, b;
    bool most;
};
constexpr std::array<XFormula, 6> kX = {
    {{0, 2, false}, {0, 3, true}, {1, 4, false}, {1, 5, true}, {2, 4, true}, {3, 5, false}}};

class Annotator {
public:
    Annotator(const Design& design, std::uint32_t scope, const File& file, const Options& options,
              Scheduler& scheduler, Result& result)
        : d_(design), scope_(scope), f_(file), o_(options), s_(scheduler), r_(result) {}

    void run() {
        prepare();
        // Every cell is located and checked before anything changes
        // (section 3, 1497 5.3.2).
        std::vector<std::vector<Located>> located(f_.cells.size());
        for (std::size_t c = 0; c < f_.cells.size(); ++c) {
            const auto& cell = f_.cells[c];
            located[c] = locate(cell);
            // INTERCONNECT on a net with several sources whose drivers
            // the front could not tell apart (lowering's loadGroups).
            for (const auto& item : cell.items)
                if (const auto* delay = std::get_if<Delay>(&item);
                    delay != nullptr && delay->kind == DelayKind::Interconnect)
                    for (const auto target : located[c]) {
                        if (target.gate) continue;
                        const auto at = find(target.index, delay->to.path);
                        if (!at) continue;
                        for (const auto l : loadsAt(*at, delay->to))
                            if (d_.loads[l].source == kLoadWhole &&
                                d_.nets[d_.loads[l].net].sources > 1)
                                return fail(delay->at,
                                            "unsupported: SDF INTERCONNECT on a net with several "
                                            "sources whose drivers are not apart: joined to "
                                            "another net by a switch, or of a kind other than "
                                            "wire and tri (not implemented)");
                    }
            if (r_.error) return;
        }
        for (std::size_t c = 0; c < f_.cells.size(); ++c) {
            const auto& cell = f_.cells[c];
            if (located[c].empty()) {
                warn(cell.instanceAt,
                     cell.form == InstanceForm::All
                         ? "no instance of cell type \"" + cell.type + "\" at or below " +
                               d_.instances[scope_].name + "; the cell is skipped"
                         : "no instance " + pathText(cell.instance) + " below " +
                               d_.instances[scope_].name + "; the cell is skipped");
                continue;
            }
            for (const auto target : located[c])
                for (const auto& item : cell.items) {
                    if (target.gate)
                        applyGate(target.index, item);
                    else
                        apply(target.index, item);
                }
        }
        // With negative timing checks, O14 is solved again once for each
        // instance whose solved checks the file wrote (step 2b): limits
        // written by separate items, such as SETUP and HOLD, are solved
        // together. Limits whose solve passes the largest time go back to
        // what they were.
        for (const auto& t : solving_) {
            const auto failure = s_.solveTimingCheckGroup(t.writes.front().first);
            if (failure.error == NegativeTimingError::None) continue;
            for (const auto& [check, before] : t.writes)
                (void)s_.writeTimingCheckLimits(
                    check, before, timingCheckLimitCount(d_.checks[t.of.at(check)].kind), false);
            warn(t.at, d_.instances[t.instance].name + ": " +
                           std::string(negativeTimingErrorText(failure.error)) +
                           "; the instance's timing checks are not annotated");
        }
    }

private:
    const Design& d_;
    std::uint32_t scope_;
    const File& f_;
    const Options& o_;
    Scheduler& s_;
    Result& r_;
    /// Each instance's components below its parent.
    std::vector<std::vector<Component>> own_;
    /// The paths of each instance.
    std::vector<std::vector<std::uint32_t>> pathsOf_;
    /// The timing checks of each instance.
    std::vector<std::vector<std::uint32_t>> checksOf_;
    /// The instances below the scope by their components, joined.
    std::map<std::string, std::vector<std::uint32_t>> below_;
    /// Each gate's name below its instance (P6 M6 step 3), as components.
    std::vector<std::vector<Component>> gateOwn_;
    /// The load points of each instance (P6 M6 step 4), and whether each is
    /// a bit of a vector port.
    std::vector<std::vector<std::uint32_t>> loadsOf_;
    std::vector<bool> vectorLoad_;
    /// A located cell: a module instance, or a gate.
    struct Located {
        std::uint32_t index = 0;
        bool gate = false;
    };
    /// The instances whose solved checks the file writes, in the order of
    /// their first writes: the last item, and each check's limits before.
    struct Solving {
        std::uint32_t instance = 0;
        Position at;
        std::vector<std::pair<std::uint32_t, std::array<std::int64_t, 2>>> writes;
        std::map<std::uint32_t, std::uint32_t> of;  ///< The design's check of each write.
    };
    std::vector<Solving> solving_;

    void fail(Position at, std::string text) {
        if (!r_.error) r_.error = Message{at, std::move(text)};
    }
    void warn(Position at, std::string text) {
        r_.log.push_back(std::to_string(at.line) + ":" + std::to_string(at.column) +
                         ": warning: " + text);
        r_.warnings.push_back({at, std::move(text)});
    }

    static std::string kindName(DelayKind k) {
        switch (k) {
            case DelayKind::IoPath: return "IOPATH";
            case DelayKind::Port: return "PORT";
            case DelayKind::Interconnect: return "INTERCONNECT";
            case DelayKind::NetDelay: return "NETDELAY";
            case DelayKind::Device: return "DEVICE";
            case DelayKind::PathPulse: return "PATHPULSE";
            case DelayKind::PathPulsePercent: return "PATHPULSEPERCENT";
        }
        return "?";
    }
    std::string pathText(const std::vector<std::string>& path) const {
        std::string s;
        for (const auto& p : path) {
            if (!s.empty()) s += f_.divider;
            s += p;
        }
        return s;
    }
    static std::string portText(const Port& p, char divider) {
        std::string s;
        for (const auto& part : p.path)
            s += part + divider;
        s += p.name;
        if (p.msb && p.lsb) {
            s += '[';
            s += std::to_string(*p.msb);
            if (*p.lsb != *p.msb) {
                s += ':';
                s += std::to_string(*p.lsb);
            }
            s += ']';
        }
        return s;
    }
    std::string itemText(const Delay& d) const {
        std::string s = kindName(d.kind);
        if (d.condition == PathCondition::Cond) s = "COND " + s;
        if (d.condition == PathCondition::CondElse) s = "CONDELSE " + s;
        if (!d.ports) return s;
        if (d.kind == DelayKind::Device || d.kind == DelayKind::Port ||
            d.kind == DelayKind::NetDelay)
            return s + " " + portText(d.to, f_.divider);
        s += ' ';
        static constexpr const char* edges[] = {"",   "posedge", "negedge", "01", "10",
                                                "0z", "z1",      "1z",      "z0"};
        if (d.from.edge != Edge::None)
            s += "(" + std::string(edges[static_cast<int>(d.from.edge)]) + " " +
                 portText(d.from.port, f_.divider) + ")";
        else
            s += portText(d.from.port, f_.divider);
        return s + " " + portText(d.to, f_.divider);
    }

    void prepare() {
        own_.resize(d_.instances.size());
        pathsOf_.resize(d_.instances.size());
        for (std::size_t i = 0; i < d_.instances.size(); ++i) {
            const auto& instance = d_.instances[i];
            std::string_view rest = instance.name;
            if (instance.parent < d_.instances.size()) {
                const auto& parent = d_.instances[instance.parent].name;
                if (rest.size() > parent.size() && rest.substr(0, parent.size()) == parent &&
                    rest[parent.size()] == '.')
                    rest.remove_prefix(parent.size() + 1);
            }
            own_[i] = components(rest);
        }
        for (std::uint32_t p = 0; p < d_.paths.size(); ++p)
            if (d_.paths[p].instance < pathsOf_.size()) pathsOf_[d_.paths[p].instance].push_back(p);
        checksOf_.resize(d_.instances.size());
        for (std::uint32_t k = 0; k < d_.checks.size(); ++k)
            if (d_.checks[k].instance < checksOf_.size())
                checksOf_[d_.checks[k].instance].push_back(k);
        for (std::uint32_t i = 0; i < d_.instances.size(); ++i)
            if (const auto rel = relative(i, scope_); rel && !rel->empty())
                below_[key(*rel)].push_back(i);
        loadsOf_.resize(d_.instances.size());
        vectorLoad_.assign(d_.loads.size(), false);
        for (std::uint32_t l = 0; l < d_.loads.size(); ++l) {
            const auto& load = d_.loads[l];
            if (load.instance >= loadsOf_.size()) continue;
            // Another bit of the port, not another row of the same bit.
            for (const auto other : loadsOf_[load.instance])
                if (d_.loads[other].port == load.port && d_.loads[other].index != load.index)
                    vectorLoad_[l] = vectorLoad_[other] = true;
            vectorLoad_[l] = vectorLoad_[l] || load.index != 0;
            loadsOf_[load.instance].push_back(l);
        }
        gateOwn_.resize(d_.gates.size());
        for (std::size_t g = 0; g < d_.gates.size(); ++g) {
            const auto& gate = d_.gates[g];
            if (gate.name.empty() || gate.instance >= d_.instances.size()) continue;
            const auto& holder = d_.instances[gate.instance].name;
            std::string_view rest = gate.name;
            if (rest.size() > holder.size() && rest.substr(0, holder.size()) == holder &&
                rest[holder.size()] == '.')
                rest.remove_prefix(holder.size() + 1);
            gateOwn_[g] = components(rest);
        }
    }
    /// The gate that `path` names below `outer` (P6 M6 step 3).
    std::optional<std::uint32_t> findGate(std::uint32_t outer,
                                          const std::vector<std::string>& path) const {
        for (std::uint32_t g = 0; g < d_.gates.size(); ++g) {
            if (gateOwn_[g].empty()) continue;
            auto rel = relative(d_.gates[g].instance, outer);
            if (!rel) continue;
            rel->insert(rel->end(), gateOwn_[g].begin(), gateOwn_[g].end());
            if (key(*rel) == key(path)) return g;
        }
        return std::nullopt;
    }
    std::string gateName(std::uint32_t g) const {
        const auto& gate = d_.gates[g];
        return gate.name.empty()
                   ? "an unnamed " + gate.primitive + " of " + d_.instances[gate.instance].name
                   : gate.name;
    }
    /// The components of `inner` below `outer`, or none when it is not below.
    std::optional<std::vector<Component>> relative(std::uint32_t inner, std::uint32_t outer) const {
        std::vector<const std::vector<Component>*> chain;
        auto at = inner;
        while (at != outer) {
            if (at >= d_.instances.size()) return std::nullopt;
            chain.push_back(&own_[at]);
            at = d_.instances[at].parent;
        }
        std::vector<Component> made;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            made.insert(made.end(), (*it)->begin(), (*it)->end());
        return made;
    }
    static std::string key(const std::vector<Component>& parts) {
        std::string k;
        for (const auto& p : parts)
            k += p.text + '\x1f';
        return k;
    }
    static std::string key(const std::vector<std::string>& parts) {
        std::string k;
        for (const auto& p : parts)
            k += p + '\x1f';
        return k;
    }
    /// The instance that `path` names below `outer`: one with that exact
    /// name before an element of an array or a loop (section 4).
    std::optional<std::uint32_t> find(std::uint32_t outer,
                                      const std::vector<std::string>& path) const {
        if (path.empty()) return outer;
        const std::vector<std::uint32_t>* candidates = nullptr;
        std::vector<std::uint32_t> scanned;
        if (outer == scope_) {
            const auto it = below_.find(key(path));
            if (it == below_.end()) return std::nullopt;
            candidates = &it->second;
        } else {
            for (std::uint32_t i = 0; i < d_.instances.size(); ++i)
                if (const auto rel = relative(i, outer); rel && key(*rel) == key(path))
                    scanned.push_back(i);
            candidates = &scanned;
        }
        std::optional<std::uint32_t> best;
        std::size_t bestEscaped = 0;
        for (const auto i : *candidates) {
            const auto rel = relative(i, outer);
            if (!rel) continue;
            const auto escaped = static_cast<std::size_t>(std::count_if(
                rel->begin(), rel->end(), [](const Component& c) { return c.escaped; }));
            if (!best || escaped > bestEscaped) {
                best = i;
                bestEscaped = escaped;
            }
        }
        return best;
    }
    std::vector<Located> locate(const Cell& cell) {
        std::vector<Located> found;
        if (cell.form == InstanceForm::All) {
            for (std::uint32_t i = 0; i < d_.instances.size(); ++i)
                if (relative(i, scope_) && d_.instances[i].definition == cell.type)
                    found.push_back({i, false});
            // A gate instance's cell type is its primitive (section 4).
            for (std::uint32_t g = 0; g < d_.gates.size(); ++g)
                if (relative(d_.gates[g].instance, scope_) && d_.gates[g].primitive == cell.type)
                    found.push_back({g, true});
            return found;
        }
        const auto at = find(scope_, cell.form == InstanceForm::Region ? std::vector<std::string>{}
                                                                       : cell.instance);
        if (!at && cell.form == InstanceForm::Path) {
            if (const auto gate = findGate(scope_, cell.instance)) {
                if (d_.gates[*gate].primitive != cell.type) {
                    fail(cell.at, "CELLTYPE \"" + cell.type + "\" differs from the primitive of " +
                                      gateName(*gate) + ", \"" + d_.gates[*gate].primitive +
                                      "\" (IEEE 1497-2001 5.3.2)");
                    return found;
                }
                found.push_back({*gate, true});
            }
            return found;
        }
        if (!at) return found;
        if (d_.instances[*at].definition != cell.type) {
            fail(cell.at, "CELLTYPE \"" + cell.type + "\" differs from the module of " +
                              d_.instances[*at].name + ", \"" + d_.instances[*at].definition +
                              "\" (IEEE 1497-2001 5.3.2)");
            return found;
        }
        found.push_back({*at, false});
        return found;
    }

    /// The member that the options select from a value, scaled; none for an
    /// empty member (section 2).
    std::optional<long double> select(const Value& v) const {
        const auto m = static_cast<std::size_t>(o_.member);
        const std::size_t base =
            o_.scaleType == ScaleType::FromMtm ? m : static_cast<std::size_t>(o_.scaleType) - 1;
        const auto& x = v.members[base];
        if (!x) return std::nullopt;
        return static_cast<long double>(*x) * static_cast<long double>(o_.scale[m]);
    }
    /// A time of the file's unit, rounded to the precision of the module
    /// that holds the item and given in ticks (section 4).
    long double ticks(long double x, std::uint32_t instance) const {
        const int precision = d_.instances[instance].precision;
        const auto rounded = std::round(x * std::pow(10.0L, f_.timescale - precision));
        return rounded * std::pow(10.0L, precision - d_.precision);
    }
    std::optional<long double> time(const Value& v, std::uint32_t instance) const {
        const auto x = select(v);
        if (!x) return std::nullopt;
        return ticks(*x, instance);
    }
    /// A delay or limit as ticks, never below 0 (1497 5.4.3, 32.7); none at
    /// 2^64 ticks or more.
    static std::optional<std::uint64_t> clamp(long double t) {
        if (!(t >= 0)) return 0;
        if (t >= std::ldexp(1.0L, 64)) return std::nullopt;
        return static_cast<std::uint64_t>(t);
    }
    std::uint64_t ticksOf(const Limit& l, std::uint64_t delay) const {
        return l.percent ? pulseLimitTicks(ModulePathPulseLimits::Percent, l.value, delay)
                         : l.value;
    }

    /// Whether a row's bit lies in a port's bits.
    static bool within(const Port& p, std::int64_t index) {
        if (!p.msb || !p.lsb) return true;
        const auto lo = std::min(*p.msb, *p.lsb), hi = std::max(*p.msb, *p.lsb);
        return index >= lo && index <= hi;
    }
    static bool conditionMatches(const Condition& sdf, const DesignPath& path) {
        return treeMatches(sdf.expression, path.condition);
    }
    /// Condition matching by structure (section 9).
    static bool treeMatches(const Expression& e, const std::vector<DesignNode>& m) {
        if (e.size() != m.size()) return false;
        for (std::size_t i = 0; i < e.size(); ++i) {
            const auto& a = e[i];
            const auto& b = m[i];
            if (a.kind == NodeKind::Signal && a.constantName) {
                // `b1` and the like: a signal of that name, or the constant.
                if (b.kind == NodeKind::Constant) {
                    if (!b.known || b.value != a.value) return false;
                    continue;
                }
            }
            if (a.kind != b.kind || a.op != b.op || a.operands != b.operands) return false;
            if (a.kind == NodeKind::Constant && (!b.known || a.value != b.value)) return false;
            if (a.kind == NodeKind::Signal) {
                if (!a.signal.path.empty() || a.signal.name != b.name) return false;
                const auto& msb = a.signal.msb;
                const auto& lsb = a.signal.lsb;
                if (!msb || !lsb) {
                    if (b.select != DesignNode::Select::Whole) return false;
                } else if (*msb == *lsb && b.select == DesignNode::Select::Bit) {
                    if (b.msb != *msb) return false;
                } else if (b.select != DesignNode::Select::Part || b.msb != *msb || b.lsb != *lsb) {
                    return false;
                }
            }
        }
        return true;
    }

    /// The rows of the paths of `instance` that an item names: by ports,
    /// bits, edge and condition (section 6).
    std::vector<std::pair<std::uint32_t, const DesignPathRow*>>
    rowsFor(std::uint32_t instance, const Delay& d, bool all) const {
        std::vector<std::pair<std::uint32_t, const DesignPathRow*>> rows;
        for (const auto p : pathsOf_[instance]) {
            const auto& path = d_.paths[p];
            if (!all) {
                if (d.from.edge == Edge::Posedge && path.edge != PathEdge::Pos) continue;
                if (d.from.edge == Edge::Negedge && path.edge != PathEdge::Neg) continue;
                if (d.condition == PathCondition::CondElse && path.enable != PathEnable::IfNone)
                    continue;
                if (d.condition == PathCondition::Cond &&
                    (path.enable != PathEnable::Condition || !conditionMatches(d.cond, path)))
                    continue;
            }
            for (const auto& row : path.rows) {
                if (!all) {
                    if (row.input >= path.inputs.size() || row.output >= path.outputs.size())
                        continue;
                    if (path.inputs[row.input].name != d.from.port.name ||
                        path.outputs[row.output].name != d.to.name)
                        continue;
                    if (!within(d.from.port, row.source) || !within(d.to, row.destination))
                        continue;
                }
                rows.emplace_back(p, &row);
            }
        }
        return rows;
    }

    std::string rowName(std::uint32_t instance, const DesignPath& path,
                        const DesignPathRow& row) const {
        const auto bit = [](const DesignTerminal& t, std::int64_t index) {
            return t.select || t.msb != t.lsb ? t.name + "[" + std::to_string(index) + "]" : t.name;
        };
        return d_.instances[instance].name + ".(" + bit(path.inputs[row.input], row.source) +
               " => " + bit(path.outputs[row.output], row.destination) + ")";
    }
    void logRow(Position at, std::uint32_t instance, const RowWrite& w) {
        logValues(at, rowName(instance, d_.paths[w.path], *w.row), w);
    }
    void logValues(Position at, const std::string& name, const RowWrite& w) {
        std::string line =
            std::to_string(at.line) + ":" + std::to_string(at.column) + ": " + name + ": delays =";
        for (const auto& delay : w.delays)
            line += " " + std::to_string(delay.value_or(0));
        const auto limits = [&](const char* what, const std::array<std::uint64_t, 12>& v,
                                const std::array<bool, 12>& percent) {
            line += std::string(", ") + what + " =";
            for (std::size_t t = 0; t < 12; ++t)
                line += " " + std::to_string(v[t]) + (percent[t] ? "%" : "");
        };
        limits("reject", w.limits.reject, w.limits.rejectPercent);
        limits("error", w.limits.error, w.limits.errorPercent);
        r_.log.push_back(std::move(line));
    }

    void apply(std::uint32_t instance, const Item& item) {
        if (const auto* label = std::get_if<Label>(&item)) {
            warn(label->at,
                 "LABEL " + label->name + ": specparams are not annotated (IEEE 1800-2023 32.4.3)");
            return;
        }
        if (const auto* check = std::get_if<Check>(&item)) {
            applyCheck(instance, *check);
            return;
        }
        const auto& d = std::get<Delay>(item);
        if (d.kind == DelayKind::Device) {
            applyDevice(instance, d);
            return;
        }
        if (d.kind == DelayKind::Port || d.kind == DelayKind::NetDelay ||
            d.kind == DelayKind::Interconnect) {
            applyInterconnect(instance, d);
            return;
        }
        std::uint32_t at = instance;
        if (d.ports && !d.from.port.path.empty()) {
            // Ports of an instance below the cell's (A.1.3).
            if (d.to.path != d.from.port.path) {
                warn(d.at, itemText(d) + ": the ports are in different instances; not annotated");
                return;
            }
            const auto found = find(instance, d.from.port.path);
            if (!found) {
                warn(d.at, itemText(d) + ": no instance " + pathText(d.from.port.path) + " below " +
                               d_.instances[instance].name + "; not annotated");
                return;
            }
            at = *found;
        }
        if (d.kind == DelayKind::IoPath) {
            if (d.retain)
                warn(d.at, itemText(d) + ": RETAIN is ignored (IEEE 1800-2023 Table 32-1); the "
                                         "delays are annotated");
            if (d.from.edge != Edge::None && d.from.edge != Edge::Posedge &&
                d.from.edge != Edge::Negedge) {
                warn(d.at, itemText(d) + ": an edge of 01, 10, 0z, z1, 1z or z0 matches no "
                                         "module path; not annotated");
                return;
            }
        }
        const auto rows = rowsFor(at, d, !d.ports);
        if (rows.empty()) {
            warn(d.at, itemText(d) + ": no module path of " + d_.instances[at].name +
                           " matches; not annotated");
            return;
        }
        writeRows(d, at, rows);
    }

    /// The values of an item to rows of module paths of `at`, all or none.
    void writeRows(const Delay& d, std::uint32_t at,
                   const std::vector<std::pair<std::uint32_t, const DesignPathRow*>>& rows) {
        std::vector<RowWrite> writes;
        writes.reserve(rows.size());
        for (const auto& [p, row] : rows) {
            RowWrite w;
            w.order = row->order;
            w.path = p;
            w.row = row;
            const auto* spec = s_.modulePathAt(row->order);
            const auto limits = s_.modulePathLimits(row->order);
            if (spec == nullptr || !limits) {
                fail(d.at,
                     "the module path rows of " + d_.instances[at].name + " are not configured");
                return;
            }
            w.delays = spec->delays;
            w.limits = *limits;
            const auto problem =
                d.kind == DelayKind::PathPulse || d.kind == DelayKind::PathPulsePercent
                    ? pulses(d, at, w)
                    : delays(d, at, w);
            if (!problem.empty()) {
                warn(d.at, itemText(d) + ": " + problem + "; not annotated");
                return;
            }
            writes.push_back(w);
        }
        for (const auto& w : writes) {
            const std::uint32_t order = w.order;
            const auto error = s_.writeModulePathDelays(std::span(&order, 1), w.delays, &w.limits);
            if (error == StrengthError::ResourceLimit) {
                fail(d.at, "out of memory");
                return;
            }
            if (error != StrengthError::None) {
                warn(d.at, itemText(d) + ": the module path refused the values; not annotated");
                return;
            }
            logRow(d.at, at, w);
        }
    }

    // Interconnect delays (P6 M6 step 4; section 8, 32.4.4, Table 32-3).

    /// The load points of a port of `instance`, by its name and bits.
    std::vector<std::uint32_t> loadsAt(std::uint32_t instance, const Port& p) const {
        std::vector<std::uint32_t> out;
        if (instance >= loadsOf_.size()) return out;
        for (const auto l : loadsOf_[instance])
            if (d_.loads[l].port == p.name && within(p, d_.loads[l].index)) out.push_back(l);
        return out;
    }
    /// Whether instance `inner` is `outer` or lies inside it.
    bool atOrInside(std::uint32_t inner, std::uint32_t outer) const {
        for (auto at = inner; at < d_.instances.size(); at = d_.instances[at].parent)
            if (at == outer) return true;
        return false;
    }
    /// The load points on the net that `p` names in `instance` (NETDELAY):
    /// of every bit it names, and of the bits inside load points of it.
    std::vector<std::uint32_t> netLoads(std::uint32_t instance, const Port& p) const {
        std::vector<bool> on(d_.nets.size(), false);
        for (std::uint32_t n = 0; n < d_.nets.size(); ++n)
            for (const auto& name : d_.nets[n].names)
                if (name.kind == NetName::Net && name.instance == instance && name.name == p.name &&
                    within(p, name.index))
                    on[n] = true;
        std::vector<std::uint32_t> out;
        for (std::uint32_t l = 0; l < d_.loads.size(); ++l)
            if (on[d_.loads[l].net]) out.push_back(l);
        return out;
    }
    /// An INTERCONNECT up the hierarchy (32.4.4; O17, P7 #221): its load,
    /// in `at`, an output or inout port with no load point of its own, and
    /// its source inside `at`. The delay to the load is the delay to every
    /// port above it or connecting to its net above it: the load points on
    /// the port's net outside `at`, the outermost of them, as an item to a
    /// load point reaches those inside it. Nothing when the item is no such
    /// one; an empty list when no load point is there.
    std::optional<std::vector<std::uint32_t>> upLoads(std::uint32_t instance, std::uint32_t at,
                                                      const Delay& d) const {
        const auto source = find(instance, d.from.port.path);
        if (!source || *source == at || !atOrInside(*source, at)) return std::nullopt;
        std::vector<bool> on(d_.nets.size(), false);
        bool named = false;
        for (std::uint32_t n = 0; n < d_.nets.size(); ++n)
            for (const auto& name : d_.nets[n].names)
                if (name.instance == at && name.name == d.to.name && within(d.to, name.index) &&
                    (name.kind == NetName::Output || name.kind == NetName::InOut)) {
                    on[n] = true;
                    named = true;
                }
        if (!named) return std::nullopt;
        std::vector<bool> inner(d_.loads.size(), false);
        std::vector<std::uint32_t> pending;
        std::vector<std::uint32_t> out;
        for (std::uint32_t l = 0; l < d_.loads.size(); ++l)
            if (on[d_.loads[l].net] && !atOrInside(d_.loads[l].instance, at)) {
                out.push_back(l);
                for (const auto c : s_.loadPointsInside(l))
                    pending.push_back(c);
            }
        for (std::size_t k = 0; k < pending.size(); ++k)
            if (pending[k] < inner.size() && !inner[pending[k]]) {
                inner[pending[k]] = true;
                for (const auto c : s_.loadPointsInside(pending[k]))
                    pending.push_back(c);
            }
        std::erase_if(out, [&](std::uint32_t l) { return inner[l]; });
        return out;
    }
    std::string loadName(std::uint32_t l) const {
        const auto& load = d_.loads[l];
        return d_.instances[load.instance].name + "." + load.port +
               (vectorLoad_[l] ? "[" + std::to_string(load.index) + "]" : "");
    }
    /// A row of a bit with several, by the source whose drivers it
    /// publishes.
    std::string rowName(std::uint32_t l) const {
        const auto& load = d_.loads[l];
        if (load.source == kLoadRest) return loadName(l) + " from no source port";
        const auto& names = d_.nets[load.net].names;
        const auto& n = names[load.source];
        const bool vector = std::any_of(d_.nets.begin(), d_.nets.end(), [&](const DesignNet& net) {
            return std::any_of(net.names.begin(), net.names.end(), [&](const DesignNetName& m) {
                return m.instance == n.instance && m.name == n.name && m.index != n.index;
            });
        });
        return loadName(l) + " from " + d_.instances[n.instance].name + "." + n.name +
               (vector || n.index != 0 ? "[" + std::to_string(n.index) + "]" : "");
    }
    void applyInterconnect(std::uint32_t instance, const Delay& d) {
        // The load, or NETDELAY's port or net, in the cell's instance or
        // one below it (A.1.3).
        const auto at = find(instance, d.to.path);
        if (!at) {
            warn(d.at, itemText(d) + ": no instance " + pathText(d.to.path) + " below " +
                           d_.instances[instance].name + "; not annotated");
            return;
        }
        auto loads = loadsAt(*at, d.to);
        if (loads.empty() && d.kind == DelayKind::NetDelay) loads = netLoads(*at, d.to);
        if (loads.empty() && d.kind == DelayKind::Interconnect)
            if (auto up = upLoads(instance, *at, d)) {
                if (up->empty()) {
                    Port own = d.to;
                    own.path.clear();
                    warn(d.at, itemText(d) + ": no load point is above " + d_.instances[*at].name +
                                   "." + portText(own, f_.divider) +
                                   " or connects to its net above it (IEEE 1800-2023 32.4.4); "
                                   "not annotated");
                    return;
                }
                loads = std::move(*up);
            }
        if (loads.empty()) {
            Port own = d.to;
            own.path.clear();
            warn(d.at,
                 itemText(d) + ": " + d_.instances[*at].name + " has no load point " +
                     portText(own, f_.divider) +
                     ": only an input or inout port between nets with no driver inside is one "
                     "(IEEE 1800-2023 32.4.4); not annotated");
            return;
        }
        if (d.kind == DelayKind::Interconnect) {
            // A source that is not found, or not on the load's net, leaves
            // the delay a PORT delay (32.4.4); on a net with one source, the
            // two are the same.
            const auto source = find(instance, d.from.port.path);
            // The name it gives on the load's net; a port's name as a port
            // rather than as the net inside it.
            const auto nameOn = [&](std::uint32_t l) -> std::optional<std::uint32_t> {
                const auto& load = d_.loads[l];
                const auto& names = d_.nets[load.net].names;
                std::optional<std::uint32_t> found;
                for (std::uint32_t k = 0; source && k < names.size(); ++k)
                    if (const auto& n = names[k];
                        n.instance == *source && n.name == d.from.port.name &&
                        within(d.from.port, n.index) &&
                        !(n.instance == load.instance && n.name == load.port) &&
                        (!found || names[*found].kind == NetName::Net))
                        found = k;
                return found;
            };
            std::vector<std::uint32_t> named;
            for (const auto l : loads)
                if (const auto k = nameOn(l)) named.push_back(*k);
            // A source port is an output or inout port (32.4.4), or an
            // input port around the load, which stands for what reaches it
            // from above.
            const auto around = [&](std::uint32_t l, const DesignNetName& n) {
                const auto& load = d_.loads[l];
                return load.instance != n.instance && atOrInside(load.instance, n.instance);
            };
            const auto notSource = [&]() -> const DesignNetName* {
                for (std::size_t i = 0; i < loads.size(); ++i) {
                    const auto& n = d_.nets[d_.loads[loads[i]].net].names[named[i]];
                    if (n.kind != NetName::Output && n.kind != NetName::InOut &&
                        !(n.kind == NetName::Input && around(loads[i], n)))
                        return &n;
                }
                return nullptr;
            };
            if (named.size() != loads.size()) {
                warn(d.at, itemText(d) + ": the source port is not found on the load's net; "
                                         "annotated as a PORT delay (IEEE 1800-2023 32.4.4)");
            } else if (const auto* wrong = notSource()) {
                const auto& n = *wrong;
                warn(d.at, itemText(d) + ": " + portText(d.from.port, f_.divider) + " is " +
                               (n.kind == NetName::Input ? "an input port" : "a net") +
                               ", not an output or inout port, and not around the load; "
                               "annotated as a PORT delay (IEEE 1800-2023 32.4.4)");
            } else {
                // P6 M6 step 5: on a bit whose sources are apart, a source
                // port's delay is its own rows' alone. A source port beside
                // the load or below it stands for the sources at it or
                // inside it, whose drivers lie behind it; one around the
                // load (down the hierarchy) for those outside it and the
                // drivers behind no source port, which reach the load from
                // above it (32.4.4).
                std::vector<std::uint32_t> own;
                for (std::size_t i = 0; i < loads.size(); ++i) {
                    const auto l = loads[i];
                    const auto& load = d_.loads[l];
                    const auto& names = d_.nets[load.net].names;
                    const auto& n = names[named[i]];
                    bool mine = load.source == kLoadWhole;
                    if (!mine && around(l, n))
                        mine = load.source == kLoadRest ||
                               !atOrInside(names[load.source].instance, n.instance);
                    else if (!mine)
                        mine = load.source != kLoadRest &&
                               atOrInside(names[load.source].instance, n.instance);
                    if (mine) own.push_back(l);
                }
                if (own.empty()) {
                    warn(d.at, itemText(d) + ": the source port drives nothing on the load's "
                                             "net; not annotated");
                    return;
                }
                loads = std::move(own);
            }
        }
        writeLoads(d, loads);
    }
    /// The values of an item to load points, all or none (32.4.4: as a
    /// path's twelve transitions and limits).
    void writeLoads(const Delay& d, const std::vector<std::uint32_t>& loads) {
        std::vector<std::pair<std::uint32_t, RowWrite>> writes;
        writes.reserve(loads.size());
        for (const auto l : loads) {
            const auto order = s_.loadPointPath(l);
            const auto* spec = order ? s_.modulePathAt(*order) : nullptr;
            const auto limits = order ? s_.modulePathLimits(*order) : std::nullopt;
            if (spec == nullptr || !limits) {
                fail(d.at, "the load points of the design are not configured");
                return;
            }
            RowWrite w;
            w.order = *order;
            w.delays = spec->delays;
            w.limits = *limits;
            const auto problem = delays(d, d_.loads[l].instance, w);
            if (!problem.empty()) {
                warn(d.at, itemText(d) + ": " + problem + "; not annotated");
                return;
            }
            writes.emplace_back(l, w);
        }
        // An item to a load point is an item to every load point inside it
        // (32.4.4: the subset at or within the port), each from its own
        // values, so that a later item replaces or adds to all of them in
        // the file's order (32.5).
        std::vector<std::pair<std::uint32_t, RowWrite>> inside;
        {
            std::vector<bool> seen(d_.loads.size(), false);
            for (const auto& [l, w] : writes)
                seen[l] = true;
            std::vector<std::uint32_t> pending;
            for (const auto& [l, w] : writes)
                for (const auto c : s_.loadPointsInside(l))
                    pending.push_back(c);
            for (std::size_t k = 0; k < pending.size(); ++k) {
                const auto l = pending[k];
                if (l >= seen.size() || seen[l]) continue;
                seen[l] = true;
                const auto order = s_.loadPointPath(l);
                const auto* spec = order ? s_.modulePathAt(*order) : nullptr;
                const auto limits = order ? s_.modulePathLimits(*order) : std::nullopt;
                if (spec == nullptr || !limits) {
                    fail(d.at, "the load points of the design are not configured");
                    return;
                }
                RowWrite w;
                w.order = *order;
                w.delays = spec->delays;
                w.limits = *limits;
                const auto problem = delays(d, d_.loads[l].instance, w);
                if (!problem.empty()) {
                    warn(d.at, itemText(d) + ": " + problem + "; not annotated");
                    return;
                }
                inside.emplace_back(l, w);
                for (const auto c : s_.loadPointsInside(l))
                    pending.push_back(c);
            }
        }
        for (const auto* list : {&writes, &inside})
            for (const auto& [l, w] : *list) {
                const auto error = s_.writeLoadPoint(l, w.delays, w.limits);
                if (error == StrengthError::ResourceLimit) {
                    fail(d.at, "out of memory");
                    return;
                }
                if (error != StrengthError::None) {
                    warn(d.at, itemText(d) + ": the load point refused the values; not annotated");
                    return;
                }
            }
        // One line for each bit, or for each of its rows where they differ
        // or only some of them were written (the rows of a bit follow one
        // another).
        for (std::size_t i = 0; i < writes.size();) {
            const auto& first = d_.loads[writes[i].first];
            std::size_t end = i + 1;
            while (end < writes.size() && d_.loads[writes[end].first].instance == first.instance &&
                   d_.loads[writes[end].first].port == first.port &&
                   d_.loads[writes[end].first].index == first.index)
                ++end;
            const auto rows = static_cast<std::size_t>(
                std::count_if(d_.loads.begin(), d_.loads.end(), [&](const DesignLoad& load) {
                    return load.instance == first.instance && load.port == first.port &&
                           load.index == first.index;
                }));
            const bool same =
                end - i == rows &&
                std::all_of(writes.begin() + static_cast<std::ptrdiff_t>(i),
                            writes.begin() + static_cast<std::ptrdiff_t>(end),
                            [&](const auto& other) {
                                const auto &x = other.second, &y = writes[i].second;
                                return x.delays == y.delays && x.limits.reject == y.limits.reject &&
                                       x.limits.error == y.limits.error &&
                                       x.limits.rejectPercent == y.limits.rejectPercent &&
                                       x.limits.errorPercent == y.limits.errorPercent;
                            });
            if (same)
                logValues(d.at, loadName(writes[i].first), writes[i].second);
            else
                for (auto k = i; k < end; ++k)
                    logValues(d.at, rowName(writes[k].first), writes[k].second);
            i = end;
        }
    }

    // DEVICE (P6 M6 step 3; section 6, Table 32-1, 1497 5.4.13).

    /// Whether a port's bits, when it gives them, meet a gate's.
    static bool overlaps(const Port& p, const DesignDrive& drive) {
        if (!p.msb || !p.lsb) return true;
        return std::max(std::min(*p.msb, *p.lsb), std::min(drive.msb, drive.lsb)) <=
               std::min(std::max(*p.msb, *p.lsb), std::max(drive.msb, drive.lsb));
    }
    /// On a module instance: the rows of its paths to the port, or to every
    /// output without one; with none, the gates that drive the port, or
    /// any output; a port that is neither an output nor driven, but names
    /// an instance or a gate below, is DEVICE without a port on it.
    void applyDevice(std::uint32_t instance, const Delay& d) {
        std::uint32_t at = instance;
        if (d.ports && !d.to.path.empty()) {
            const auto found = find(instance, d.to.path);
            if (!found) {
                warn(d.at, itemText(d) + ": no instance " + pathText(d.to.path) + " below " +
                               d_.instances[instance].name + "; not annotated");
                return;
            }
            at = *found;
        }
        std::vector<std::pair<std::uint32_t, const DesignPathRow*>> rows;
        for (const auto p : pathsOf_[at]) {
            const auto& path = d_.paths[p];
            for (const auto& row : path.rows) {
                if (d.ports &&
                    (row.output >= path.outputs.size() ||
                     path.outputs[row.output].name != d.to.name || !within(d.to, row.destination)))
                    continue;
                rows.emplace_back(p, &row);
            }
        }
        if (!rows.empty()) {
            writeRows(d, at, rows);
            return;
        }
        std::vector<std::uint32_t> gates;
        for (std::uint32_t g = 0; g < d_.gates.size(); ++g)
            for (const auto& drive : d_.gates[g].drives)
                if (drive.instance == at &&
                    (!d.ports || (drive.port == d.to.name && overlaps(d.to, drive)))) {
                    gates.push_back(g);
                    break;
                }
        if (!gates.empty()) {
            for (const auto g : gates)
                applyGateDelays(d, g);
            return;
        }
        if (d.ports && !d.to.msb) {
            auto path = d.to.path;
            path.push_back(d.to.name);
            Delay whole = d;
            whole.ports = false;
            whole.to = {};
            if (const auto inner = find(instance, path)) {
                applyDevice(*inner, whole);
                return;
            }
            if (const auto gate = findGate(instance, path)) {
                applyGateDelays(whole, *gate);
                return;
            }
        }
        warn(d.at, itemText(d) + ": no module path or gate of " + d_.instances[at].name +
                       " matches; not annotated");
    }

    /// On a gate instance only DEVICE without a port applies (section 4).
    void applyGate(std::uint32_t g, const Item& item) {
        if (const auto* label = std::get_if<Label>(&item)) {
            warn(label->at,
                 "LABEL " + label->name + ": specparams are not annotated (IEEE 1800-2023 32.4.3)");
            return;
        }
        const auto only = gateName(g) + " is a gate; only DEVICE without a port applies to it "
                                        "(IEEE 1800-2023 Table 32-1); not annotated";
        if (const auto* check = std::get_if<Check>(&item)) {
            warn(check->at, checkText(*check) + ": " + only);
            return;
        }
        const auto& d = std::get<Delay>(item);
        if (d.kind != DelayKind::Device || d.ports) {
            warn(d.at, itemText(d) + ": " + only);
            return;
        }
        applyGateDelays(d, g);
    }

    /// A gate's delays from the first three values, fewer expanded by Table
    /// 28-9 (32.8): one for all three, and with two the turn-off delay the
    /// smaller. An empty value keeps the delay.
    std::string gateValues(const Delay& d, std::uint32_t g,
                           std::array<std::optional<std::uint64_t>, 3>& out) const {
        const auto current = s_.gateDelays(g);
        if (!current) return "the gate's delays are not configured";
        out = *current;
        const auto instance = d_.gates[g].instance;
        const auto n = d.values.size();
        std::array<std::optional<long double>, 3> given{};
        for (std::size_t k = 0; k < n && k < 3; ++k)
            given[k] = time(d.values[k].delay, instance);
        if (n == 1) given[1] = given[2] = given[0];
        if (n == 2) {
            const auto rise = given[0], fall = given[1];
            given[2] = rise && fall ? std::optional(std::min(*rise, *fall)) : std::nullopt;
        }
        for (std::size_t k = 0; k < 3; ++k) {
            const auto add = given[k];
            if (!add) continue;
            long double sum = *add;
            if (d.increment) {
                const auto kept = out[k];
                if (!kept) return "a delay of 2^64 ticks or more";
                sum += static_cast<long double>(*kept);
            }
            const auto value = clamp(sum);
            if (!value) return "a delay of 2^64 ticks or more";
            out[k] = value;
        }
        return {};
    }
    void applyGateDelays(const Delay& d, std::uint32_t g) {
        const auto text = itemText(d) + ": " + gateName(g);
        const bool limits =
            std::any_of(d.values.begin(),
                        d.values.begin() +
                            static_cast<std::ptrdiff_t>(std::min<std::size_t>(d.values.size(), 3)),
                        [](const DelayValue& v) { return v.count > 1; });
        if (limits)
            warn(d.at, text + ": a gate's delays are inertial; its pulse limits are not "
                              "annotated (IEEE 1800-2023 28.16)");
        std::array<std::optional<std::uint64_t>, 3> values{};
        if (const auto problem = gateValues(d, g, values); !problem.empty()) {
            warn(d.at, text + ": " + problem + "; not annotated");
            return;
        }
        const auto error = s_.writeGateDelays(g, values);
        if (error == StrengthError::ResourceLimit) {
            fail(d.at, "out of memory");
            return;
        }
        if (error != StrengthError::None) {
            warn(d.at, text + ": the gate refused the values; not annotated");
            return;
        }
        std::string line = std::to_string(d.at.line) + ":" + std::to_string(d.at.column) + ": " +
                           gateName(g) + ": delays =";
        for (const auto& value : values)
            line += value ? " " + std::to_string(*value) : std::string(" past the largest time");
        r_.log.push_back(std::move(line));
    }

    // Timing checks (section 7).

    static std::string checkName(TimingCheckKind k) { return std::string(timingCheckTaskName(k)); }
    static const char* checkKeyword(CheckKind k) {
        static constexpr const char* names[] = {"SETUP",   "HOLD",   "SETUPHOLD", "RECOVERY",
                                                "REMOVAL", "RECREM", "SKEW",      "BIDIRECTSKEW",
                                                "WIDTH",   "PERIOD", "NOCHANGE"};
        return names[static_cast<std::size_t>(k)];
    }
    std::string checkText(const Check& c) const {
        static constexpr const char* edges[] = {"",   "posedge", "negedge", "01", "10",
                                                "0z", "z1",      "1z",      "z0"};
        const auto port = [&](const CheckPort& p) {
            std::string s = portText(p.spec.port, f_.divider);
            if (p.spec.edge != Edge::None)
                s = "(" + std::string(edges[static_cast<int>(p.spec.edge)]) + " " + s + ")";
            if (p.cond) s = "(COND " + s + ")";
            return s;
        };
        std::string s = checkKeyword(c.kind);
        s += ' ';
        s += port(c.first);
        if (c.second) {
            s += ' ';
            s += port(*c.second);
        }
        return s;
    }

    /// The transitions an SDF edge names (1497 5.5.1): `posedge` and
    /// `negedge` those of the keywords (31.5), the others one transition, z
    /// standing as x does in an edge-control specifier.
    static std::uint8_t edgeMask(Edge e) {
        switch (e) {
            case Edge::Posedge: return kTimingEdge01 | kTimingEdge0x | kTimingEdgeX1;
            case Edge::Negedge: return kTimingEdge10 | kTimingEdge1x | kTimingEdgeX0;
            case Edge::E01: return kTimingEdge01;
            case Edge::E10: return kTimingEdge10;
            case Edge::E0z: return kTimingEdge0x;
            case Edge::Ez1: return kTimingEdgeX1;
            case Edge::E1z: return kTimingEdge1x;
            case Edge::Ez0: return kTimingEdgeX0;
            case Edge::None: break;
        }
        return 0;
    }
    /// A port names a check's terminal by its name and, when it gives bits,
    /// by exactly the terminal's bits in either order.
    static bool terminalMatches(const Port& p, const DesignTerminal& t) {
        if (p.name != t.name) return false;
        const auto& msb = p.msb;
        const auto& lsb = p.lsb;
        if (!msb || !lsb) return true;
        return std::min(*msb, *lsb) == std::min(t.msb, t.lsb) &&
               std::max(*msb, *lsb) == std::max(t.msb, t.lsb);
    }
    /// An event of the SDF check against one of the check's: the edge and
    /// the condition that SDF gives must be the check's; one it omits
    /// matches anything (32.4.2, 1497 5.5.1, 5.5.2).
    static bool eventMatches(const CheckPort& p, const DesignTerminal& t, std::uint8_t edges,
                             const std::vector<DesignNode>& condition, bool conditioned) {
        if (!terminalMatches(p.spec.port, t)) return false;
        if (p.spec.edge != Edge::None && edgeMask(p.spec.edge) != edges) return false;
        if (p.cond && (!conditioned || !treeMatches(p.cond->expression, condition))) return false;
        return true;
    }
    /// Table 32-2: the limits of a check of kind `k` that the values of an
    /// SDF check set, as (limit, value) pairs; none when it sets none.
    static std::vector<std::pair<unsigned, unsigned>> assignments(CheckKind sdf,
                                                                  TimingCheckKind k) {
        using K = TimingCheckKind;
        switch (sdf) {
            case CheckKind::Setup:
                if (k == K::Setup || k == K::SetupHold) return {{0, 0}};
                break;
            case CheckKind::Hold:
                if (k == K::Hold) return {{0, 0}};
                if (k == K::SetupHold) return {{1, 0}};
                break;
            case CheckKind::SetupHold:
                if (k == K::Setup) return {{0, 0}};
                if (k == K::Hold) return {{0, 1}};
                if (k == K::SetupHold) return {{0, 0}, {1, 1}};
                break;
            case CheckKind::Recovery:
                if (k == K::Recovery || k == K::RecRem) return {{0, 0}};
                break;
            case CheckKind::Removal:
                if (k == K::Removal) return {{0, 0}};
                if (k == K::RecRem) return {{1, 0}};
                break;
            case CheckKind::RecRem:
                if (k == K::Recovery) return {{0, 0}};
                if (k == K::Removal) return {{0, 1}};
                if (k == K::RecRem) return {{0, 0}, {1, 1}};
                break;
            case CheckKind::Skew:
                if (k == K::Skew || k == K::TimeSkew) return {{0, 0}};
                break;
            case CheckKind::BidirectSkew:
                if (k == K::FullSkew) return {{0, 0}, {1, 1}};
                break;
            case CheckKind::Width:
                if (k == K::Width) return {{0, 0}};
                break;
            case CheckKind::Period:
                if (k == K::Period) return {{0, 0}};
                break;
            case CheckKind::NoChange:
                if (k == K::NoChange) return {{0, 0}, {1, 1}};
                break;
        }
        return {};
    }
    /// The first port of SETUP, HOLD and SETUPHOLD is the data event, of
    /// the others the reference (1497 5.5.4 to 5.5.12).
    static bool dataFirst(CheckKind k) {
        return k == CheckKind::Setup || k == CheckKind::Hold || k == CheckKind::SetupHold;
    }
    /// A SKEW whose value, as selected and scaled, is negative names the
    /// checks whose reference is its second port, with the value's
    /// magnitude (1497 5.5.10; section 7).
    bool reversedSkew(const Check& c) const {
        if (c.kind != CheckKind::Skew) return false;
        const auto x = select(c.limits[0]);
        return x && *x < 0;
    }
    /// The instance whose checks an item names: the cell's, or the one below
    /// it that both ports name (A.1.3); none, with the reason, otherwise.
    std::optional<std::uint32_t> checkInstance(std::uint32_t instance, const Check& c,
                                               std::string* why = nullptr) const {
        const auto& path = c.first.spec.port.path;
        if (c.second && c.second->spec.port.path != path) {
            if (why != nullptr) *why = "the ports are in different instances";
            return std::nullopt;
        }
        if (path.empty()) return instance;
        const auto found = find(instance, path);
        if (!found && why != nullptr)
            *why = "no instance " + pathText(path) + " below " + d_.instances[instance].name;
        return found;
    }
    /// The checks of `instance` that an item names.
    std::vector<std::uint32_t> checksFor(std::uint32_t instance, const Check& c) const {
        std::vector<std::uint32_t> found;
        const bool swap = dataFirst(c.kind) != reversedSkew(c);
        for (const auto k : checksOf_[instance]) {
            const auto& m = d_.checks[k];
            if (assignments(c.kind, m.kind).empty()) continue;
            if (!c.second) {
                if (!eventMatches(c.first, m.reference, m.referenceEdges, m.referenceCondition,
                                  m.referenceConditioned))
                    continue;
            } else {
                if (!m.data) continue;
                const auto& reference = swap ? *c.second : c.first;
                const auto& data = swap ? c.first : *c.second;
                if (!eventMatches(reference, m.reference, m.referenceEdges, m.referenceCondition,
                                  m.referenceConditioned) ||
                    !eventMatches(data, *m.data, m.dataEdges, m.dataCondition, m.dataConditioned))
                    continue;
            }
            if (c.scond && (!m.timestampConditioned ||
                            !treeMatches(c.scond->expression, m.timestampCondition)))
                continue;
            if (c.ccond && (!m.timecheckConditioned ||
                            !treeMatches(c.ccond->expression, m.timecheckCondition)))
                continue;
            found.push_back(k);
        }
        return found;
    }

    void applyCheck(std::uint32_t instance, const Check& c) {
        std::string why;
        const auto at = checkInstance(instance, c, &why);
        if (!at) {
            warn(c.at, checkText(c) + ": " + why + "; not annotated");
            return;
        }
        const auto targets = checksFor(*at, c);
        if (targets.empty()) {
            warn(c.at, checkText(c) + ": no timing check of " + d_.instances[*at].name +
                           " matches; not annotated");
            return;
        }
        const bool reversed = reversedSkew(c);
        struct Write {
            std::uint32_t check;
            std::array<std::int64_t, 2> limits;
        };
        std::vector<Write> writes;
        std::vector<std::uint32_t> zeroed;
        for (const auto k : targets) {
            const auto& m = d_.checks[k];
            const auto current = s_.timingCheckLimits(m.order);
            if (!current) {
                fail(c.at,
                     "the timing checks of " + d_.instances[*at].name + " are not configured");
                return;
            }
            Write w{k, *current};
            bool zero = false;
            for (const auto& [limit, value] : assignments(c.kind, m.kind)) {
                if (value >= c.count) continue;
                const auto given = time(c.limits[value], *at);
                if (!given) continue;  // An empty value keeps its limit.
                auto x = reversed ? -*given : *given;
                if (!(std::fabs(x) < std::ldexp(1.0L, 63))) {
                    warn(c.at, checkText(c) + ": a limit of 2^63 ticks or more; not annotated");
                    return;
                }
                // With negative timing checks, a solved `$setuphold` or
                // `$recrem` keeps the sign (O14).
                const bool kept =
                    (m.kind == TimingCheckKind::SetupHold || m.kind == TimingCheckKind::RecRem) &&
                    s_.timingCheckSolved(m.order);
                if (x < 0 && !kept && !(m.kind == TimingCheckKind::NoChange && limit == 0)) {
                    if (m.kind == TimingCheckKind::NoChange) {
                        warn(c.at, checkText(c) +
                                       ": a negative end offset of $nochange is not supported; "
                                       "not annotated");
                        return;
                    }
                    // O11: a check whose table allows no negative limit
                    // uses 0.
                    zero = true;
                    x = 0;
                }
                w.limits[limit] = static_cast<std::int64_t>(x);
            }
            if (zero) zeroed.push_back(k);
            writes.push_back(w);
        }
        for (const auto k : zeroed) {
            const auto kind = d_.checks[k].kind;
            std::string text =
                checkText(c) + ": negative limit of " + checkName(kind) + " used as 0";
            if (kind == TimingCheckKind::SetupHold || kind == TimingCheckKind::RecRem)
                text += "; --negative-timing-checks=on uses it";
            text += " [kirima-negative-timing-limit]";
            warn(c.at, std::move(text));
        }
        for (const auto& w : writes) {
            const auto& m = d_.checks[w.check];
            const bool solved = s_.timingCheckSolved(m.order);
            const auto before = s_.timingCheckLimits(m.order);
            const auto error = s_.writeTimingCheckLimits(m.order, w.limits,
                                                         timingCheckLimitCount(m.kind), !solved);
            if (error != StrengthError::None) {
                warn(c.at, checkText(c) + ": the timing check refused the limits; not annotated");
                return;
            }
            if (solved && before) {
                auto at = std::find_if(solving_.begin(), solving_.end(),
                                       [&](const Solving& s) { return s.instance == m.instance; });
                if (at == solving_.end()) {
                    solving_.push_back({m.instance, c.at, {}, {}});
                    at = std::prev(solving_.end());
                }
                at->at = c.at;
                if (at->of.emplace(m.order, w.check).second)
                    at->writes.emplace_back(m.order, *before);
            }
            logCheck(c.at, m, w.limits);
        }
    }
    void logCheck(Position at, const DesignCheck& m, const std::array<std::int64_t, 2>& limits) {
        // The events in the order of the task's arguments: `$setup` names
        // the data event first (31.3.1).
        const bool dataFirst = m.kind == TimingCheckKind::Setup && m.data;
        std::string line = std::to_string(at.line) + ":" + std::to_string(at.column) + ": " +
                           d_.instances[m.instance].name + "." + checkName(m.kind) + "(" +
                           (dataFirst ? m.dataText : m.referenceText);
        if (m.data) {
            line += ", ";
            line += dataFirst ? m.referenceText : m.dataText;
        }
        line += "): limits =";
        for (unsigned i = 0; i < timingCheckLimitCount(m.kind); ++i) {
            line += ' ';
            line += std::to_string(limits[i]);
        }
        r_.log.push_back(std::move(line));
    }

    /// IOPATH's delays and limits for one row (section 5); the problem, or
    /// nothing.
    std::string delays(const Delay& d, std::uint32_t instance, RowWrite& w) const {
        const auto n = d.values.size();
        const std::size_t length = n <= 3 ? n : n <= 6 ? 6 : 12;
        std::array<std::optional<long double>, 12> given{};
        for (std::size_t i = 0; i < n; ++i)
            given[i] = time(d.values[i].delay, instance);
        const auto spread = spreadTransitions<long double>(
            std::span<const std::optional<long double>>(given.data(), length));
        if (!spread) return "a list of " + std::to_string(n) + " delay values";
        const auto old = w.delays;
        for (std::size_t t = 0; t < 12; ++t) {
            const auto& step = (*spread)[t];
            if (!step) continue;
            long double sum = *step;
            if (d.increment) {
                const auto& before = old[t];
                if (!before) return "a delay of 2^64 ticks or more";
                sum += static_cast<long double>(*before);
            }
            const auto value = clamp(sum);
            if (!value) return "a delay of 2^64 ticks or more";
            w.delays[t] = value;
        }
        // The delays after the item, every one of them now known.
        std::array<std::uint64_t, 12> after{};
        for (std::size_t t = 0; t < 12; ++t) {
            const auto& delay = w.delays[t];
            if (!delay) return "a delay of 2^64 ticks or more";
            after[t] = *delay;
        }
        // The limits of the first six transitions, each from the value that
        // gives it; the x transitions from those (30.5.1).
        const auto oldLimits = w.limits;
        std::array<std::optional<std::uint64_t>, 12> reject{}, error{};
        std::array<bool, 12> keepReject{}, keepError{};
        const auto limitOf = [&](const Value& v, const Limit& current, std::uint64_t oldDelay,
                                 std::optional<std::uint64_t>& out, bool& keep) -> std::string {
            const auto given = time(v, instance);
            if (!given) {
                keep = true;
                return {};
            }
            const auto value =
                clamp(d.increment ? static_cast<long double>(ticksOf(current, oldDelay)) + *given
                                  : *given);
            if (!value) return "a pulse limit of 2^64 ticks or more";
            out = value;
            return {};
        };
        const std::size_t direct = length == 12 ? 12 : 6;
        for (std::size_t t = 0; t < direct; ++t) {
            const auto i = length == 12 ? t : kSource[length][t];
            if (i >= n) {
                keepReject[t] = keepError[t] = true;
                continue;
            }
            const auto& value = d.values[i];
            if (value.count == 1 && !(*spread)[t]) {
                // An empty value changes nothing, its limits included.
                keepReject[t] = keepError[t] = true;
                continue;
            }
            if (value.count == 1) {
                // A delay alone: the limits of --pulse-reject and
                // --pulse-error, as times of the new delay (section 5).
                reject[t] =
                    pulseLimitTicks(ModulePathPulseLimits::Percent, d_.pulseReject, after[t]);
                error[t] = pulseLimitTicks(ModulePathPulseLimits::Percent, d_.pulseError, after[t]);
                continue;
            }
            const Limit oldReject{oldLimits.reject[t], oldLimits.rejectPercent[t]};
            const Limit oldError{oldLimits.error[t], oldLimits.errorPercent[t]};
            const auto oldDelay = old[t].value_or(after[t]);
            if (auto p = limitOf(value.reject, oldReject, oldDelay, reject[t], keepReject[t]);
                !p.empty())
                return p;
            if (auto p = limitOf(value.error, oldError, oldDelay, error[t], keepError[t]);
                !p.empty())
                return p;
        }
        if (length != 12)
            for (std::size_t x = 0; x < kX.size(); ++x) {
                const auto t = 6 + x;
                const auto& f = kX[x];
                const auto pick = [&](const std::array<std::optional<std::uint64_t>, 12>& v,
                                      const std::array<bool, 12>& keep,
                                      std::optional<std::uint64_t>& out, bool& kept) {
                    if (keep[f.a] || keep[f.b] || !v[f.a] || !v[f.b]) {
                        kept = true;
                        return;
                    }
                    out = f.most ? std::max(*v[f.a], *v[f.b]) : std::min(*v[f.a], *v[f.b]);
                };
                pick(reject, keepReject, reject[t], keepReject[t]);
                pick(error, keepError, error[t], keepError[t]);
            }
        for (std::size_t t = 0; t < 12; ++t) {
            // A limit that the item leaves as it was holds its time (32.5;
            // 1497 3.2.9): one kept as a percentage would otherwise follow
            // the new delay, so it becomes that percentage of the old one.
            const auto oldDelay = old[t].value_or(after[t]);
            const bool moved = oldDelay != after[t];
            if (const auto& r = reject[t]; r && !keepReject[t]) {
                w.limits.reject[t] = *r;
                w.limits.rejectPercent[t] = false;
            } else if (moved && oldLimits.rejectPercent[t]) {
                w.limits.reject[t] = ticksOf({oldLimits.reject[t], true}, oldDelay);
                w.limits.rejectPercent[t] = false;
            }
            if (const auto& e = error[t]; e && !keepError[t]) {
                w.limits.error[t] = *e;
                w.limits.errorPercent[t] = false;
            } else if (moved && oldLimits.errorPercent[t]) {
                w.limits.error[t] = ticksOf({oldLimits.error[t], true}, oldDelay);
                w.limits.errorPercent[t] = false;
            }
        }
        return checkLimits(w);
    }

    /// PATHPULSE's or PATHPULSEPERCENT's limits for one row (section 6).
    std::string pulses(const Delay& d, std::uint32_t instance, RowWrite& w) const {
        const bool percent = d.kind == DelayKind::PathPulsePercent;
        std::optional<std::uint64_t> values[2];
        for (std::uint8_t i = 0; i < d.pulseCount; ++i) {
            if (percent) {
                // A percentage is no time: selected, not scaled, and kept
                // as a whole percentage (UNSPECIFIED_BEHAVIOR.md O17).
                const auto m = static_cast<std::size_t>(o_.member);
                const std::size_t base = o_.scaleType == ScaleType::FromMtm
                                             ? m
                                             : static_cast<std::size_t>(o_.scaleType) - 1;
                if (const auto& x = d.pulse[i].members[base])
                    values[i] =
                        static_cast<std::uint64_t>(std::llround(std::clamp(*x, 0.0, 100.0)));
                continue;
            }
            if (const auto t = time(d.pulse[i], instance)) {
                values[i] = clamp(*t);
                if (!values[i]) return "a pulse limit of 2^64 ticks or more";
            }
        }
        const auto reject = values[0];
        const auto error = d.pulseCount == 2 ? values[1] : values[0];
        for (std::size_t t = 0; t < 12; ++t) {
            if (reject) {
                w.limits.reject[t] = *reject;
                w.limits.rejectPercent[t] = percent;
            }
            if (error) {
                w.limits.error[t] = *error;
                w.limits.errorPercent[t] = percent;
            }
        }
        return checkLimits(w);
    }

    std::string checkLimits(const RowWrite& w) const {
        for (std::size_t t = 0; t < 12; ++t) {
            const auto delay = w.delays[t].value_or(0);
            if (ticksOf({w.limits.error[t], w.limits.errorPercent[t]}, delay) <
                ticksOf({w.limits.reject[t], w.limits.rejectPercent[t]}, delay))
                return "an error limit below its reject limit";
        }
        return {};
    }
};

}  // namespace

std::optional<std::string> readOptions(std::string_view mtm, std::string_view factors,
                                       std::string_view type, Member tool, Options& out) {
    out = Options{};
    mtm = trim(mtm);
    if (mtm.empty() || same(mtm, "TOOL_CONTROL"))
        out.member = tool;
    else if (same(mtm, "MINIMUM"))
        out.member = Member::Minimum;
    else if (same(mtm, "TYPICAL"))
        out.member = Member::Typical;
    else if (same(mtm, "MAXIMUM"))
        out.member = Member::Maximum;
    else
        return "$sdf_annotate: mtm_spec \"" + std::string(mtm) +
               "\" is none of MAXIMUM, MINIMUM, TYPICAL and TOOL_CONTROL";
    factors = trim(factors);
    if (!factors.empty()) {
        const std::string text(factors);
        const char* at = text.c_str();
        for (std::size_t i = 0; i < 3; ++i) {
            while (*at == ' ' || *at == '\t')
                ++at;
            char* end = nullptr;
            const bool number = (*at >= '0' && *at <= '9') || *at == '.';
            const double v = number ? std::strtod(at, &end) : 0.0;
            if (!number || end == at || !std::isfinite(v) || v < 0)
                return "$sdf_annotate: scale_factors \"" + text +
                       "\" is not three numbers not below 0, as 1.0:1.0:1.0";
            out.scale[i] = v;
            at = end;
            while (*at == ' ' || *at == '\t')
                ++at;
            if (i < 2) {
                if (*at != ':')
                    return "$sdf_annotate: scale_factors \"" + text +
                           "\" is not three numbers not below 0, as 1.0:1.0:1.0";
                ++at;
            }
        }
        if (*at != '\0')
            return "$sdf_annotate: scale_factors \"" + text +
                   "\" is not three numbers not below 0, as 1.0:1.0:1.0";
    }
    type = trim(type);
    if (type.empty() || same(type, "FROM_MTM"))
        out.scaleType = ScaleType::FromMtm;
    else if (same(type, "FROM_MINIMUM"))
        out.scaleType = ScaleType::FromMinimum;
    else if (same(type, "FROM_TYPICAL"))
        out.scaleType = ScaleType::FromTypical;
    else if (same(type, "FROM_MAXIMUM"))
        out.scaleType = ScaleType::FromMaximum;
    else
        return "$sdf_annotate: scale_type \"" + std::string(type) +
               "\" is none of FROM_MINIMUM, FROM_TYPICAL, FROM_MAXIMUM and FROM_MTM";
    return std::nullopt;
}

Result annotate(const Design& design, std::uint32_t scope, const File& file, const Options& options,
                Scheduler& scheduler) noexcept {
    Result result;
    try {
        if (scope >= design.instances.size()) {
            result.error = Message{{}, "$sdf_annotate: the scope is not a module instance"};
            return result;
        }
        Annotator(design, scope, file, options, scheduler, result).run();
    } catch (...) {
        // Out of memory, bad_alloc or length_error: the annotator throws
        // nothing else. Rows written before it stay written.
        try {
            result.error = Message{{}, "out of memory"};
        } catch (...) {
            result.error.reset();  // not reached: small strings hold the text
        }
    }
    return result;
}

}  // namespace kirimasim::kernel::sdf
