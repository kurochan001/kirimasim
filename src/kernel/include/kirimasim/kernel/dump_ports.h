// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The extended VCD files of $dumpports (IEEE 1800-2023 21.7.3, 21.7.4;
// WAVEFORM.md 9): the states and strengths of the ports of module
// instances, one file for each call.
//
// The tier gives the ports before the run starts. The tasks say what to
// write and when; the scheduler calls endSlot() at the end of every time
// slot. This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/strength.h"

namespace kirimasim::kernel {

class Dump;
class Files;
class Output;
class StrengthDrivers;
class StrengthStorage;

enum class PortDirection : std::uint8_t { Input, Output, Inout };

/// One driver of one bit of an inout port. `inside`: a statement of the
/// port's module, or of an instance below it, drives.
struct PortDriver {
    std::uint32_t bit = 0;
    std::uint32_t origin = 0;  ///< Its row of the drivers with strengths.
    bool inside = false;
};

/// A port that $dumpports can write. The rows of a scope come in the order
/// of the module's port list.
struct DumpPort {
    std::uint32_t scope = 0;  ///< Its row of the scopes that Dump holds.
    std::string name;
    std::string range;  ///< "[msb:lsb]", or empty.
    PortDirection direction = PortDirection::Input;
    bool real = false;
    bool shortReal = false;
    /// How several drivers of one side meet: Wire, Wand or Wor.
    NetKind kind = NetKind::Wire;
    std::vector<SlotBits> at;         ///< From the least significant bit.
    std::vector<PortDriver> drivers;  ///< Of an inout port, bit by bit.
};

/// The state character and the two strengths of a bit (21.7.4.3).
struct PortState {
    char state = '?';
    std::uint8_t zero = 6;
    std::uint8_t one = 6;
    friend bool operator==(const PortState&, const PortState&) = default;
};
/// Of an input or output port, by what its net holds.
[[nodiscard]] PortState portState(PortDirection direction, StrengthRange held) noexcept;
/// Of an inout port, by what each side drives, nothing for a side without
/// drivers, and by what the net holds.
[[nodiscard]] PortState portState(std::optional<StrengthRange> outside,
                                  std::optional<StrengthRange> inside, StrengthRange held,
                                  NetKind kind) noexcept;

/// What became of a call of $dumpports: done, or ignored (the warnings of
/// UNSPECIFIED_BEHAVIOR.md P9).
enum class PortDumpCall : std::uint8_t { Done, Late, SameFile, SameScope };

/// The extended VCD files of one Context.
class PortDumps {
public:
    PortDumps(Output& output, const Store& store, const StrengthStorage& strengths,
              const StrengthDrivers& drivers, const Dump& dump, const Files& files);
    ~PortDumps();
    PortDumps(const PortDumps&) = delete;
    PortDumps& operator=(const PortDumps&) = delete;

    /// Given once, before the run starts, after the scopes went to Dump.
    void setup(std::vector<DumpPort> ports) { ports_ = std::move(ports); }

    /// $dumpports at `time`: the ports of the scope rows go to a file from
    /// the end of this time slot. `call` is the call as written.
    PortDumpCall start(std::uint64_t time, std::string name, std::string call,
                       std::span<const std::uint32_t> scopes);
    /// $dumpportsoff, $dumpportson, $dumpportsall and $dumpportsflush for the
    /// file of that name, or for all; a name that no call gave is ignored.
    void off(const std::optional<std::string>& name) { control(Control::Off, name); }
    void on(const std::optional<std::string>& name) { control(Control::On, name); }
    void all(const std::optional<std::string>& name) { control(Control::All, name); }
    void flush(const std::optional<std::string>& name);
    /// $dumpportslimit: the size at which a file ends with a comment.
    void limit(std::uint64_t bytes, const std::optional<std::string>& name);
    /// The files that a call made or will make.
    [[nodiscard]] std::size_t fileCount() const noexcept { return files_.size(); }

    /// Whether endSlot() has anything to do.
    [[nodiscard]] bool busy() const noexcept { return !files_.empty(); }
    /// The end of a time slot: the first values, the changes, and the
    /// tasks that wait for it.
    void endSlot(std::uint64_t time);
    /// The end of the run: what the last time slot left, then the final time
    /// in each file, which is closed (21.7.3.6.1).
    void finish(std::uint64_t time);

private:
    enum class State : std::uint8_t { Starting, On, Off, Done };
    enum class Control : std::uint8_t { Off, On, All };
    struct Row {
        std::uint32_t port = 0;
        std::string last;  ///< What was written last, without the code.
    };
    struct File {
        std::string name, call;
        std::vector<std::uint32_t> scopes;
        State state = State::Starting;
        std::vector<Control> controls;
        std::vector<Row> rows;
        std::uint64_t limit = 0, bytes = 0;
        std::uint64_t stamped = UINT64_MAX;
        std::string chunk;
        std::FILE* file = nullptr;
    };

    Output& output_;
    const Store& store_;
    const StrengthStorage& strengths_;
    const StrengthDrivers& drivers_;
    const Dump& dump_;
    const Files& directories_;
    std::vector<DumpPort> ports_;
    std::vector<File> files_;
    std::uint64_t startTime_ = 0;
    std::string text_;                  ///< The value being made.
    std::vector<StrengthRange> held_;   ///< The bits of the port being read.
    std::vector<StrengthRange> sides_;  ///< The drivers of one side of a bit.

    void control(Control what, const std::optional<std::string>& name);
    void open(File& f, std::uint64_t time);
    void header(File& f);
    static void stamp(File& f, std::uint64_t time);
    /// The value of a port into text_; `unknown`: x ($dumpportsoff).
    void value(const DumpPort& port, bool unknown);
    void read(const DumpPort& port);
    void section(File& f, std::string_view name, bool unknown);
    void changes(File& f, std::uint64_t time);
    static void emit(File& f);
};

/// The date of an extended VCD, "day month date time year", from the
/// "YYYY-MM-DD hh:mm:ss UTC" of a run; anything else is given back.
[[nodiscard]] std::string portDumpDate(std::string_view date);

/// The text after "$dumpports: " of a call that is ignored.
[[nodiscard]] std::string portDumpWarning(PortDumpCall disposition);

}  // namespace kirimasim::kernel
