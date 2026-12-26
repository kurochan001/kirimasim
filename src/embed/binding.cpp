// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/embed/binding.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::embed {
namespace {

constexpr std::string_view kHeader = "kirimasim-binding 1";
constexpr std::string_view kDigits = "0123456789abcdef";

void number(std::string& out, std::uint64_t value) {
    out += ' ';
    out += std::to_string(value);
}

/// A string as its bytes in hexadecimal, so that any bytes fit in a word.
void stringLine(std::string& out, std::string_view key, std::string_view value) {
    out += key;
    out += ' ';
    for (const char c : value) {
        const auto u = static_cast<unsigned char>(c);
        out += kDigits[u >> 4];
        out += kDigits[u & 15];
    }
    out += '\n';
}

bool readText(std::string_view hex, std::string& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const auto hi = kDigits.find(hex[i]), lo = kDigits.find(hex[i + 1]);
        if (hi == std::string_view::npos || lo == std::string_view::npos) return false;
        out += static_cast<char>(hi * 16 + lo);
    }
    return true;
}

void range(std::string& out, const sir::SlotRange& r) {
    for (const std::uint64_t v :
         {std::uint64_t{r.slot.index()}, std::uint64_t{r.firstElem}, std::uint64_t{r.numElems},
          std::uint64_t{r.lsb}, std::uint64_t{r.width}})
        number(out, v);
}

void processes(std::string& out, std::string_view key, const std::vector<sir::ProcessId>& list) {
    out += key;
    number(out, list.size());
    for (const auto p : list)
        number(out, p.index());
    out += '\n';
}

void facts(std::string& out, std::string_view name, const vm::NativeFacts& f) {
    out += "facts ";
    out += name;
    out += '\n';
    processes(out, "bodies", f.bodies);
    processes(out, "waiting", f.waitingCallers);
    out += "flags";
    number(out, f.callsWaitingTasks ? 1 : 0);
    number(out, f.hasFusion ? 1 : 0);
    out += "\nsites";
    number(out, f.variableSites.size());
    for (const auto& s : f.variableSites)
        for (const std::uint64_t v :
             {s.process, s.ordinal, s.slot, s.element, s.lsb, s.width, s.elementWidth, s.domain})
            number(out, v);
    out += '\n';
    for (const auto& [process, body] : f.sharedBodies) {
        out += "shared";
        number(out, process.index());
        number(out, body.blocks.size());
        for (const bool t : body.tokens)
            number(out, t ? 1 : 0);
        for (const auto role : body.blocks)
            number(out, role);
        out += '\n';
    }
    for (const auto& [process, slot] : f.countedLoopSlots) {
        out += "loop";
        number(out, process.index());
        number(out, slot.index());
        out += '\n';
    }
    processes(out, "checkpoints", f.checkpointBodies);
}

/// The numbers of one line of the text, read from the front.
class Line {
public:
    explicit Line(std::string_view text) : rest_(text) {}
    [[nodiscard]] std::string_view word() {
        skip();
        const auto end = rest_.find(' ');
        const auto w = rest_.substr(0, end);
        rest_.remove_prefix(end == std::string_view::npos ? rest_.size() : end);
        return w;
    }
    [[nodiscard]] bool number(std::uint64_t& out) {
        const auto w = word();
        if (w.empty()) return false;
        const char* first = &w.front();
        const char* last = first + w.size();
        const auto r = std::from_chars(first, last, out);
        return r.ec == std::errc() && r.ptr == last;
    }
    [[nodiscard]] bool small(std::uint32_t& out) {
        std::uint64_t v = 0;
        if (!number(v) || v > std::numeric_limits<std::uint32_t>::max()) return false;
        out = static_cast<std::uint32_t>(v);
        return true;
    }
    /// A count of items that each take at least `width` words of the line.
    [[nodiscard]] bool count(std::size_t& out, std::size_t width) {
        std::uint64_t v = 0;
        if (!number(v)) return false;
        skip();
        if (v > rest_.size() / (2 * width) + 1) return false;
        out = static_cast<std::size_t>(v);
        return true;
    }
    [[nodiscard]] bool done() {
        skip();
        return rest_.empty();
    }

private:
    void skip() {
        while (!rest_.empty() && rest_.front() == ' ')
            rest_.remove_prefix(1);
    }
    std::string_view rest_;
};

bool readRange(Line& line, sir::SlotRange& r) {
    std::uint32_t slot = 0;
    if (!line.small(slot) || !line.small(r.firstElem) || !line.small(r.numElems) ||
        !line.small(r.lsb) || !line.small(r.width))
        return false;
    r.slot = sir::SlotId{slot};
    return true;
}

bool readProcesses(Line& line, std::vector<sir::ProcessId>& out) {
    std::size_t n = 0;
    if (!line.count(n, 1)) return false;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::uint32_t p = 0;
        if (!line.small(p)) return false;
        out.emplace_back(p);
    }
    return true;
}

bool readIsland(Line& line, vm::IslandMember& m) {
    std::uint32_t process = 0;
    std::size_t n = 0;
    if (!line.small(process) || !line.small(m.island) || !line.small(m.level) ||
        !line.small(m.component) || !line.count(n, 8))
        return false;
    m.process = sir::ProcessId{process};
    m.triggers.resize(n);
    for (auto& t : m.triggers) {
        std::uint32_t edge = 0, guard = 0, watch = 0, twoState = 0;
        if (!readRange(line, t.range) || !line.small(edge) || edge > 3 || !line.small(guard) ||
            !line.small(watch) || !line.small(twoState) || twoState > 1)
            return false;
        t.edge = static_cast<sir::Edge>(edge);
        t.guard = sir::SubroutineId{guard};
        t.watch = sir::SubroutineId{watch};
        t.twoState = twoState != 0;
    }
    return true;
}

/// One line of a facts block. False when the line is not one.
bool readFacts(std::string_view key, Line& line, vm::NativeFacts& f) {
    if (key == "bodies") return readProcesses(line, f.bodies);
    if (key == "waiting") return readProcesses(line, f.waitingCallers);
    if (key == "checkpoints") return readProcesses(line, f.checkpointBodies);
    if (key == "flags") {
        std::uint32_t calls = 0, fusion = 0;
        if (!line.small(calls) || !line.small(fusion) || calls > 1 || fusion > 1) return false;
        f.callsWaitingTasks = calls == 1;
        f.hasFusion = fusion == 1;
        return true;
    }
    if (key == "sites") {
        std::size_t n = 0;
        if (!line.count(n, 8)) return false;
        f.variableSites.resize(n);
        for (auto& s : f.variableSites)
            for (auto* field : {&s.process, &s.ordinal, &s.slot, &s.element, &s.lsb, &s.width,
                                &s.elementWidth, &s.domain})
                if (!line.small(*field)) return false;
        return true;
    }
    if (key == "shared") {
        std::uint32_t process = 0;
        std::size_t n = 0;
        if (!line.small(process) || !line.count(n, 2)) return false;
        vm::SharedBody body;
        for (std::size_t i = 0; i < n + 1; ++i) {
            std::uint32_t t = 0;
            if (!line.small(t) || t > 1) return false;
            body.tokens.push_back(t == 1);
        }
        for (std::size_t i = 0; i < n; ++i) {
            std::uint32_t role = 0;
            if (!line.small(role) || role > 2) return false;
            body.blocks.push_back(static_cast<std::uint8_t>(role));
        }
        f.sharedBodies.emplace_back(sir::ProcessId{process}, std::move(body));
        return true;
    }
    if (key == "loop") {
        std::uint32_t process = 0, slot = 0;
        if (!line.small(process) || !line.small(slot)) return false;
        f.countedLoopSlots.emplace_back(sir::ProcessId{process}, sir::SlotId{slot});
        return true;
    }
    return false;
}

}  // namespace

std::string bindingText(const Binding& b) {
    std::string out(kHeader);
    out += "\nlimits";
    for (const auto v : {b.limits.maxSteps, b.limits.maxZeroDelay, b.limits.maxSlotEvents,
                         b.limits.maxSccIter, b.limits.maxProcs})
        number(out, v);
    out += '\n';
    stringLine(out, "version", b.version);
    if (!b.waveFile.empty()) stringLine(out, "wave", b.waveFile);
    for (const auto& pattern : b.waveScopes)
        stringLine(out, "wave-scope", pattern);
    if (b.waveGlitches) out += "wave-glitches\n";
    for (const auto& m : b.islands) {
        out += "island";
        for (const std::uint64_t v :
             {std::uint64_t{m.process.index()}, std::uint64_t{m.island}, std::uint64_t{m.level},
              std::uint64_t{m.component}, std::uint64_t{m.triggers.size()}})
            number(out, v);
        for (const auto& t : m.triggers) {
            range(out, t.range);
            number(out, static_cast<std::uint64_t>(t.edge));
            number(out, t.guard.index());
            number(out, t.watch.index());
            number(out, t.twoState);
        }
        out += '\n';
    }
    if (b.native) {
        out += "native ";
        for (const auto byte : b.digest) {
            out += kDigits[byte >> 4];
            out += kDigits[byte & 15];
        }
        out += '\n';
        facts(out, "regular", b.regular);
        if (b.hasKnown) facts(out, "known", b.known);
        for (const auto& g : b.guards) {
            out += "guard";
            number(out, g.island);
            number(out, g.inputs.size());
            for (const auto& r : g.inputs)
                range(out, r);
            out += '\n';
        }
    }
    out += "end\n";
    return out;
}

bool parseBinding(std::string_view text, Binding& out, std::string& error) {
    out = {};
    vm::NativeFacts* facts = nullptr;
    std::size_t number = 0;
    bool ended = false;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        if (newline == std::string_view::npos) break;
        const auto content = text.substr(0, newline);
        text.remove_prefix(newline + 1);
        ++number;
        const auto fail = [&] {
            error = "line " + std::to_string(number) + " of the binding is not one of its lines";
            return false;
        };
        if (ended) return fail();
        if (number == 1) {
            if (content != kHeader) return fail();
            continue;
        }
        Line line(content);
        const auto key = line.word();
        bool ok = true;
        if (key == "end") {
            ended = true;
        } else if (key == "limits") {
            ok = line.number(out.limits.maxSteps) && line.number(out.limits.maxZeroDelay) &&
                 line.number(out.limits.maxSlotEvents) && line.number(out.limits.maxSccIter) &&
                 line.number(out.limits.maxProcs);
        } else if (key == "version" && out.islands.empty() && !out.native) {
            // The version and the waveform options come before the islands,
            // in the order bindingText writes them.
            ok = out.waveFile.empty() && out.waveScopes.empty() && !out.waveGlitches &&
                 readText(line.word(), out.version);
        } else if (key == "wave" && out.islands.empty() && !out.native) {
            ok = out.waveScopes.empty() && !out.waveGlitches &&
                 readText(line.word(), out.waveFile) && !out.waveFile.empty();
        } else if (key == "wave-scope" && out.islands.empty() && !out.native) {
            ok = !out.waveGlitches && readText(line.word(), out.waveScopes.emplace_back()) &&
                 !out.waveScopes.back().empty();
        } else if (key == "wave-glitches" && out.islands.empty() && !out.native) {
            ok = !out.waveGlitches;
            out.waveGlitches = true;
        } else if (key == "island" && !out.native) {
            out.islands.emplace_back();
            ok = readIsland(line, out.islands.back());
        } else if (key == "native" && !out.native) {
            const auto hex = line.word();
            ok = hex.size() == 64;
            for (std::size_t i = 0; ok && i < 32; ++i) {
                const auto hi = kDigits.find(hex[2 * i]), lo = kDigits.find(hex[2 * i + 1]);
                ok = hi != std::string_view::npos && lo != std::string_view::npos;
                if (ok) out.digest[i] = static_cast<std::uint8_t>(hi * 16 + lo);
            }
            out.native = ok;
        } else if (key == "facts" && out.native && out.guards.empty()) {
            const auto which = line.word();
            if (which == "regular" && facts == nullptr) {
                facts = &out.regular;
            } else if (which == "known" && facts == &out.regular) {
                facts = &out.known;
                out.hasKnown = true;
            } else {
                ok = false;
            }
        } else if (key == "guard" && facts != nullptr) {
            vm::KnownIsland g;
            std::size_t n = 0;
            ok = line.small(g.island) && line.count(n, 5);
            g.inputs.resize(ok ? n : 0);
            for (auto& r : g.inputs)
                ok = ok && readRange(line, r);
            out.guards.push_back(std::move(g));
        } else {
            ok = facts != nullptr && out.guards.empty() && readFacts(key, line, *facts);
        }
        if (!ok || !line.done()) return fail();
    }
    if (!ended || !text.empty()) {
        error = "the binding has no end";
        return false;
    }
    return true;
}

std::string checkBinding(const sir::Design& design, const Binding& b) {
    const auto process = [&](sir::ProcessId p) { return p.index() < design.processes.size(); };
    const auto slot = [&](sir::SlotId s) {
        return s == sir::kNone || s.index() < design.slots.size();
    };
    const auto subroutine = [&](sir::SubroutineId s) {
        return s == sir::kNone || s.index() < design.subroutines.size();
    };
    const auto processes = [&](const std::vector<sir::ProcessId>& list) {
        return std::ranges::all_of(list, process);
    };
    const auto facts = [&](const vm::NativeFacts& f) {
        return processes(f.bodies) && processes(f.waitingCallers) &&
               processes(f.checkpointBodies) &&
               std::ranges::all_of(f.variableSites,
                                   [&](const vm::NativeSite& s) {
                                       return s.process < design.processes.size() &&
                                              s.slot < design.slots.size();
                                   }) &&
               std::ranges::all_of(f.sharedBodies,
                                   [&](const auto& b) {
                                       return process(b.first) &&
                                              b.second.blocks.size() ==
                                                  design.process(b.first).blocks.size();
                                   }) &&
               std::ranges::all_of(f.countedLoopSlots, [&](const auto& c) {
                   return process(c.first) && slot(c.second);
               });
    };
    const bool islands = std::ranges::all_of(b.islands, [&](const vm::IslandMember& m) {
        return process(m.process) && std::ranges::all_of(m.triggers, [&](const sir::Trigger& t) {
                   return slot(t.range.slot) && subroutine(t.guard) && subroutine(t.watch);
               });
    });
    const bool guards = std::ranges::all_of(b.guards, [&](const vm::KnownIsland& g) {
        return std::ranges::all_of(g.inputs, [&](const sir::SlotRange& r) { return slot(r.slot); });
    });
    if (!islands || !guards || !facts(b.regular) || !facts(b.known))
        return "the binding names a process, slot or subroutine that the design does not have";
    return {};
}

}  // namespace kirimasim::embed
