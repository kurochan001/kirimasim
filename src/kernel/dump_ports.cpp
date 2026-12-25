// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/dump_ports.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/dump.h"
#include "kirimasim/kernel/files.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/kernel/strength_drivers.h"
#include "kirimasim/kernel/strength_store.h"

namespace kirimasim::kernel {

namespace {

constexpr std::uint32_t kNoRow = UINT32_MAX;
constexpr std::uint8_t kPull = 5;  ///< 5 to 7 are the strong strengths (21.7.4.3.2).

/// 0, 1, x as 2 and z as 3.
std::size_t valueOf(StrengthRange r) noexcept {
    const auto v = strengthValue(r);
    if (v.b != 0) return v.a != 0 ? 2 : 3;
    return v.a != 0 ? 1 : 0;
}
std::uint8_t zeroOf(StrengthRange r) noexcept {
    return r.lo < 0 ? static_cast<std::uint8_t>(-r.lo) : std::uint8_t{0};
}
std::uint8_t oneOf(StrengthRange r) noexcept {
    return r.hi > 0 ? static_cast<std::uint8_t>(r.hi) : std::uint8_t{0};
}
PortState stated(std::string_view states, StrengthRange r) noexcept {
    return {states[valueOf(r)], zeroOf(r), oneOf(r)};
}
/// A driven value without strengths of its own, a variable's: strong.
StrengthRange strongly(bool a, bool b) noexcept {
    if (b) return a ? StrengthRange{-6, 6} : StrengthRange{};
    return a ? StrengthRange{6, 6} : StrengthRange{-6, -6};
}

}  // namespace

PortState portState(PortDirection direction, StrengthRange held) noexcept {
    return stated(direction == PortDirection::Output ? "LHXT" : "DUNZ", held);
}

PortState portState(std::optional<StrengthRange> outside, std::optional<StrengthRange> inside,
                    StrengthRange held, NetKind kind) noexcept {
    const StrengthRange out = outside.value_or(StrengthRange{});
    const StrengthRange in = inside.value_or(StrengthRange{});
    const bool drivenOutside = out != StrengthRange{};
    const bool drivenInside = in != StrengthRange{};
    // What the net holds can come from elsewhere: a pull, a charge, a
    // switch, a force. No side gives it, so its direction is unknown.
    const std::array<StrengthRange, 2> both{out, in};
    if (valueOf(resolveStrengths(kind, both.data(), 2)) != valueOf(held))
        return stated("01?F", held);
    if (!drivenOutside && !drivenInside) {
        if (outside && inside) return {'f', 0, 0};
        if (outside) return {'Z', 0, 0};
        return {inside ? 'T' : 'F', 0, 0};
    }
    if (!drivenInside) return stated("DUNZ", out);
    if (!drivenOutside) return stated("LHXT", in);
    const auto strongOutside = std::max(zeroOf(out), oneOf(out)) >= kPull;
    const auto strongInside = std::max(zeroOf(in), oneOf(in)) >= kPull;
    if (strongOutside && !strongInside) return stated("duNZ", out);
    if (strongInside && !strongOutside) return stated("lhXT", in);
    // By the value outside, then the value inside: 0, 1, x.
    constexpr std::array<std::string_view, 3> kConflicts{"0Aa", "B1b", "Cc?"};
    return {kConflicts[valueOf(out)][valueOf(in)], std::max(zeroOf(out), zeroOf(in)),
            std::max(oneOf(out), oneOf(in))};
}

std::string portDumpDate(std::string_view date) {
    const auto number = [&](std::size_t at, std::size_t length) -> int {
        int n = -1;
        if (at + length > date.size()) return n;
        const char* end = date.data() + at + length;
        const auto [stop, error] = std::from_chars(date.data() + at, end, n);
        return error == std::errc{} && stop == end ? n : -1;
    };
    const int year = number(0, 4);
    const int month = number(5, 2);
    const int day = number(8, 2);
    if (year < 1 || month < 1 || month > 12 || day < 1 || day > 31 || date.size() < 19)
        return std::string(date);
    constexpr std::string_view kDays = "SunMonTueWedThuFriSat";
    constexpr std::string_view kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
    // The days before each month in a year that begins in March.
    constexpr std::array<int, 12> kShift{0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    const int y = month < 3 ? year - 1 : year;
    const auto weekday = static_cast<std::size_t>(
        (y + y / 4 - y / 100 + y / 400 + kShift[static_cast<std::size_t>(month - 1)] + day) % 7);
    std::string text(kDays.substr(3 * weekday, 3));
    text += ' ';
    text += kMonths.substr(3 * static_cast<std::size_t>(month - 1), 3);
    text += ' ' + std::to_string(day) + ' ';
    text += date.substr(11, 8);
    text += ' ' + std::to_string(year);
    return text;
}

std::string portDumpWarning(PortDumpCall disposition) {
    switch (disposition) {
        case PortDumpCall::Done: break;
        case PortDumpCall::Late: return "an earlier call ran at another time; the call is ignored";
        case PortDumpCall::SameFile: return "an earlier call named this file; the call is ignored";
        case PortDumpCall::SameScope:
            return "an earlier call named one of these scopes; the call is ignored";
    }
    return {};
}

PortDumps::PortDumps(Output& output, const Store& store, const StrengthStorage& strengths,
                     const StrengthDrivers& drivers, const Dump& dump, const Files& files)
    : output_(output), store_(store), strengths_(strengths), drivers_(drivers), dump_(dump),
      directories_(files) {}

PortDumps::~PortDumps() {
    for (File& f : files_)
        if (f.file != nullptr) std::fclose(f.file);
}

PortDumpCall PortDumps::start(std::uint64_t time, std::string name, std::string call,
                              std::span<const std::uint32_t> scopes) {
    if (!files_.empty() && time != startTime_) return PortDumpCall::Late;
    for (const File& f : files_) {
        if (f.name == name) return PortDumpCall::SameFile;
        for (const auto scope : scopes)
            if (std::ranges::find(f.scopes, scope) != f.scopes.end())
                return PortDumpCall::SameScope;
    }
    startTime_ = time;
    File f;
    f.name = std::move(name);
    f.call = std::move(call);
    f.scopes.assign(scopes.begin(), scopes.end());
    files_.push_back(std::move(f));
    return PortDumpCall::Done;
}

void PortDumps::control(Control what, const std::optional<std::string>& name) {
    for (File& f : files_)
        if (f.state != State::Done && (!name || f.name == *name)) f.controls.push_back(what);
}

void PortDumps::limit(std::uint64_t bytes, const std::optional<std::string>& name) {
    for (File& f : files_)
        if (!name || f.name == *name) f.limit = bytes;
}

void PortDumps::flush(const std::optional<std::string>& name) {
    for (const File& f : files_)
        if (f.file != nullptr && (!name || f.name == *name)) std::fflush(f.file);
}

void PortDumps::endSlot(std::uint64_t time) {
    for (File& f : files_) {
        if (f.state == State::Starting)
            open(f, time);
        else if (f.state == State::On)
            changes(f, time);
        // The tasks, after the changes, in the order they ran. One that asks
        // for what the file does already is ignored (21.7.3.2).
        for (const Control c : f.controls) {
            if (c == Control::Off && f.state == State::On) {
                stamp(f, time);
                section(f, "$dumpportsoff", true);
                f.state = State::Off;
            } else if (c == Control::On && f.state == State::Off) {
                stamp(f, time);
                section(f, "$dumpportson", false);
                f.state = State::On;
            } else if (c == Control::All && f.state == State::On) {
                stamp(f, time);
                section(f, "$dumpportsall", false);
            }
        }
        f.controls.clear();
        emit(f);
    }
}

void PortDumps::finish(std::uint64_t time) {
    endSlot(time);
    for (File& f : files_) {
        f.state = State::Done;
        if (f.file == nullptr) continue;
        const std::string close = "$vcdclose #" + std::to_string(time) + " $end\n";
        std::fwrite(close.data(), 1, close.size(), f.file);
        const bool failed = std::ferror(f.file) != 0;
        if ((std::fclose(std::exchange(f.file, nullptr)) != 0) || failed)
            output_.message("kirimasim: warning: $dumpports could not write all of the file \"" +
                            f.name + "\"");
    }
}

void PortDumps::open(File& f, std::uint64_t time) {
    // An embedded model writes files of its own (WAVEFORM.md 8).
    const auto& instance = dump_.configuration().instance;
    const auto name = instance.empty() ? f.name : instanceFileName(f.name, instance);
    const auto path = directories_.path(name, true);
    errno = path.empty() ? EINVAL : 0;
    if (!path.empty()) f.file = std::fopen(path.c_str(), "w");
    if (f.file == nullptr) {
        output_.message("kirimasim: warning: $dumpports cannot open the file \"" + name + "\" (" +
                        std::generic_category().message(errno) + "); its ports are not dumped");
        f.state = State::Done;
        return;
    }
    header(f);
    stamp(f, time);
    section(f, "$dumpports", false);
    f.state = State::On;
}

void PortDumps::header(File& f) {
    const DumpSetup& run = dump_.configuration();
    f.chunk += "$date\n\t" + portDumpDate(run.date) + "\n$end\n";
    f.chunk += "$version\n\t" + run.version + "\n\t" + f.call + "\n$end\n";
    f.chunk += "$timescale\n\t" + run.timescale + "\n$end\n";
    // The scopes named and the modules around them. A VCD of ports has
    // module scopes only (21.7.4.1), so that a generate block goes with the
    // name of the instance in it.
    std::vector<bool> needed(run.scopes.size(), false);
    for (const auto scope : f.scopes)
        needed[scope] = true;
    for (std::size_t i = run.scopes.size(); i-- > 0;)
        if (needed[i] && run.scopes[i].parent != kNoRow) needed[run.scopes[i].parent] = true;
    std::vector<std::string> around;
    if (!run.instance.empty()) around = nameComponents(run.instance);
    const auto scope = [&](const std::string& name) {
        f.chunk += "$scope module " + name + " $end\n";
    };
    for (std::size_t c = 0; c + 1 < around.size(); ++c)
        scope(around[c]);
    struct Open {
        std::uint32_t row;
        std::string prefix;  ///< Of the names below it that are no module's.
        bool module;
    };
    std::vector<Open> open;
    std::size_t next = 0;
    for (std::uint32_t i = 0; i < run.scopes.size(); ++i) {
        if (!needed[i]) continue;
        const DumpScope& row = run.scopes[i];
        while (!open.empty() && open.back().row != row.parent) {
            if (open.back().module) f.chunk += "$upscope $end\n";
            open.pop_back();
        }
        const std::string prefix = open.empty() ? std::string{} : open.back().prefix;
        const bool top = row.parent == kNoRow && !around.empty() && row.path == run.instance;
        const std::string name = prefix + (top ? around.back() : row.name);
        if (row.kind != DumpScopeKind::Module) {
            open.push_back({i, name + ".", false});
            continue;
        }
        scope(name);
        open.push_back({i, {}, true});
        if (std::ranges::find(f.scopes, i) == f.scopes.end()) continue;
        while (next < ports_.size() && ports_[next].scope < i)
            ++next;
        for (; next < ports_.size() && ports_[next].scope == i; ++next) {
            const DumpPort& port = ports_[next];
            const auto size = !port.range.empty() ? port.range : port.real ? "64" : "1";
            f.chunk += "$var port " + size + " <" + std::to_string(f.rows.size()) + " " +
                       port.name + " $end\n";
            f.rows.push_back({static_cast<std::uint32_t>(next), {}});
        }
    }
    for (; !open.empty(); open.pop_back())
        if (open.back().module) f.chunk += "$upscope $end\n";
    for (std::size_t c = 0; c + 1 < around.size(); ++c)
        f.chunk += "$upscope $end\n";
    f.chunk += "$enddefinitions $end\n";
}

void PortDumps::stamp(File& f, std::uint64_t time) {
    if (f.stamped == time) return;
    f.stamped = time;
    f.chunk += "#" + std::to_string(time) + "\n";
}

void PortDumps::read(const DumpPort& port) {
    held_.clear();
    for (const SlotBits& at : port.at) {
        const auto first = held_.size();
        held_.resize(first + at.width);
        if (strengths_.registered(at.slot)) {
            if (strengths_.read(at, std::span(held_).subspan(first)) == StrengthError::None)
                continue;
        }
        // A variable, or a net of a type without strengths.
        const SlotLayout& layout = store_.layout(at.slot);
        const bool four = layout.domain == Domain::Four;
        const std::uint64_t* words = store_.element(at.slot, at.elem);
        for (std::uint32_t k = 0; k < at.width; ++k)
            held_[first + k] = strongly(bitAt(words, four ? 2 : 1, at.lsb + k),
                                        four && bitAt(words + 1, 2, at.lsb + k));
    }
}

void PortDumps::value(const DumpPort& port, bool unknown) {
    text_.clear();
    if (port.real) {
        const auto word = *store_.element(port.at.front().slot, port.at.front().elem);
        const double value =
            port.shortReal
                ? static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(word)))
                : std::bit_cast<double>(word);
        std::array<char, 40> digits{};
        std::snprintf(digits.data(), digits.size(), "r%.16g", value);
        text_ = digits.data();
        return;
    }
    read(port);
    const auto width = held_.size();
    // The states, then the strengths of 0, then those of 1, each from the
    // most significant bit (21.7.4.3).
    text_.assign(3 * width + 3, ' ');
    text_[0] = 'p';
    auto driver = port.drivers.begin();
    for (std::size_t bit = 0; bit < width; ++bit) {
        PortState state;
        if (unknown) {
            state.state = port.direction == PortDirection::Input    ? 'N'
                          : port.direction == PortDirection::Output ? 'X'
                                                                    : '?';
        } else if (port.direction != PortDirection::Inout) {
            state = portState(port.direction, held_[bit]);
        } else {
            std::array<std::optional<StrengthRange>, 2> sides;
            const auto first = driver;
            while (driver != port.drivers.end() && driver->bit == bit)
                ++driver;
            for (const bool inside : {false, true}) {
                sides_.clear();
                for (auto d = first; d != driver; ++d)
                    if (d->inside == inside)
                        if (const auto origin = drivers_.origin(d->origin))
                            sides_.push_back(origin->committed);
                if (!sides_.empty())
                    sides[inside ? 1 : 0] = resolveStrengths(port.kind, sides_.data(),
                                                             static_cast<unsigned>(sides_.size()));
            }
            state = portState(sides[0], sides[1], held_[bit], port.kind);
        }
        const auto place = width - 1 - bit;
        text_[1 + place] = state.state;
        text_[width + 2 + place] = static_cast<char>('0' + state.zero);
        text_[2 * width + 3 + place] = static_cast<char>('0' + state.one);
    }
}

void PortDumps::section(File& f, std::string_view name, bool unknown) {
    f.chunk += name;
    f.chunk += '\n';
    for (std::size_t n = 0; n < f.rows.size(); ++n) {
        const DumpPort& port = ports_[f.rows[n].port];
        if (unknown && port.real) continue;  // A real number has no x.
        value(port, unknown);
        f.chunk += text_ + " <" + std::to_string(n) + '\n';
        if (!unknown) f.rows[n].last = text_;
    }
    f.chunk += "$end\n";
}

void PortDumps::changes(File& f, std::uint64_t time) {
    for (std::size_t n = 0; n < f.rows.size(); ++n) {
        Row& row = f.rows[n];
        value(ports_[row.port], false);
        if (text_ == row.last) continue;
        row.last = text_;
        stamp(f, time);
        f.chunk += text_ + " <" + std::to_string(n) + '\n';
    }
}

void PortDumps::emit(File& f) {
    if (f.chunk.empty()) return;
    if (f.file != nullptr && f.state != State::Done) {
        std::fwrite(f.chunk.data(), 1, f.chunk.size(), f.file);
        f.bytes += f.chunk.size();
        if (f.limit != 0 && f.bytes >= f.limit) {
            const std::string note = "$comment the dump limit of " + std::to_string(f.limit) +
                                     " bytes was reached $end\n";
            std::fwrite(note.data(), 1, note.size(), f.file);
            f.state = State::Done;
        }
    }
    f.chunk.clear();
}

}  // namespace kirimasim::kernel
