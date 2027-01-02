// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The kirimasim command line and exit codes follow CLI.md.
// Keep printUsage in sync with parseArgs and the subcommand restrictions.

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <pthread.h>
#include <sys/resource.h>

#include "../front/elaborate.h"
#include "../introspect/builder.h"
#include "../introspect/schematic.h"
#include "build_info.h"
#include "coverage_file.h"
#include "kirimasim/analysis/islands.h"
#include "kirimasim/analysis/race.h"
#include "kirimasim/analysis/values.h"
#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/code_coverage.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/timescale.h"
#include "kirimasim/vm/vm.h"
#if KIRIMASIM_WITH_Z3
#include "kirimasim/solver_adapter/bitvector.h"
#endif
#include "dpi_loader.h"
#include "lib_create.h"
#ifdef KIRIMASIM_WITH_DPI
#include "dpi_call.h"
#endif
#include "native_model.h"
#include "race_files.h"
#include "race_trace.h"
#include "result.h"
#include "stop_dialogue.h"
#include "tier_report.h"
#include "vpi_loader.h"
#include "wave_capture.h"
#include <climits>
#include <unistd.h>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitInputError = 2;
constexpr int kExitInternalError = 3;
constexpr int kExitResourceLimit = 6;

// The one variable outside the Context (RUNTIME_ABI.md 9.4, listed in
// tools/global_state_allowlist.txt): the flag of SIGINT, as a signal
// handler can reach nothing else. The scheduler reads it through the
// pointer the driver gives it (RUNTIME_ABI.md 4.4).
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables,custom-kirimasim-global-state)
volatile std::sig_atomic_t interruptRequested = 0;

}  // namespace

// The first SIGINT asks the run to stop; a second one ends kirimasim at
// once, with the code of the reason interrupted (SCHEDULER_SPEC.md 16.2,
// CLI.md 5).
extern "C" void kirimasimOnInterrupt(int /*signal*/) {
    if (interruptRequested != 0) std::_Exit(130);
    interruptRequested = 1;
}

namespace {

/// The CPU time and the peak resident memory of the process, which
/// $finish(2) and $stop(2) report (20.2, SYSTEM_TASKS.md 10.2).
void printResourceUsage() {
    rusage u{};
    if (getrusage(RUSAGE_SELF, &u) != 0) return;
    const double cpu = static_cast<double>(u.ru_utime.tv_sec + u.ru_stime.tv_sec) +
                       static_cast<double>(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
#ifdef __APPLE__
    const auto memory = static_cast<unsigned long long>(u.ru_maxrss);  // in bytes
#else
    const auto memory = static_cast<unsigned long long>(u.ru_maxrss) * 1024;  // in KiB
#endif
    std::fprintf(stderr, "kirimasim: info: usage cpu %.3f s, memory %llu bytes\n", cpu, memory);
}

void printUsage(std::FILE* out) {
    std::fputs(R"(usage: kirimasim [options] <file>... [+plusarg]...
       kirimasim --load-sir=<file> [simulation options] [+plusarg]...
       kirimasim parse [options] <file>...
       kirimasim inspect [input options] <file>... [--instance=<path>]
                [--depth=<n>|all] [--format=text|json] [--schematic]
       kirimasim lib-create [input options] [--tier=vm|native] [--state=2|4]
                [--seed=<n>] [waveform options] [--lib-name=<name>]
                --out-dir=<dir> <file>...
       kirimasim --help | -h | --version

With no subcommand, compile and run. Use parse to check and elaborate only.
inspect prints the hierarchy (default depth 0, text). Repeat --instance to
select several paths. lib-create builds a DPI-C library for one top module
and requires a source build of kirimasim.

Source input
  -f <file>   --top=<name> or --top <name>   --single-unit
  -I<dir> or -I <dir>   -D<name>[=<value>] or -D <name>[=<value>]
  -G<name>=<value> or -G <name>=<value>  Override a parameter of the top modules
  -y<dir> or -y <dir>   --libdir=<dir>   +libext+<ext>
  --libmap=<file> or --libmap <file>   Read a library map file.
  -L<library> or -L <library>          Search the libraries in this order.
  +incdir+<dir>   +define+<name>[=<value>]   --timescale=<unit>/<precision>
  --isystem=<dir> or --isystem <dir>   Search `include <file> here.
  --keywords=<version>[+<file pattern>,...]
      Default keywords (22.14), such as 1364-2005, of all files or of some.
  -W<name>   -Wno-<name>   -Werror[=<name>]   -Wno-error=<name>
  --compat=default|vcs|all   --error-limit=<n>
  --max-hierarchy-depth=<n>   --max-generate-steps=<n>
  --max-constexpr-depth=<n>   --max-constexpr-steps=<n>

Saved designs
  --dump-sir[=0|1]   Print SIR to stdout and exit. Format 0 (default) is
                     diagnostic. Save format 1 for later simulation.
  --load-sir=<file>  Run format 1 without source files or frontend options.
  Omit --stats=json with --dump-sir=1. For example, save and run with
    kirimasim --dump-sir=1 top.sv > design.sir
    kirimasim --load-sir=design.sir

Simulation
  --tier=vm|auto|native   --state=2|4   --seed=<n>   --sim-threads=<n>
  Defaults are VM, 4-state, seed 0 and one simulation thread.
  --sim-threads counts the simulation thread and its workers.
  Specify it at most once on a source or saved-SIR run.
  --tier-check   --cxx=<compiler>   --cache-dir=<dir>
  --enable-pass=islands   --disable-pass=islands
  --init-values=x|zero|one|random   --collect=pressure|every-safe-point
  --public=<pattern>   --preserve=none|ports|all
  --race-check=<n>   --race-seed=<n>   --race-nba
  --run-args [argument ...]   Put inputs and simulator options first.
                              All following tokens go to the application.

Limits and diagnostics
  --max-time=<time> (e.g. 10us)   --max-time-ok   --max-wall-time=<seconds>
  --max-zero-delay=<n>   --max-slot-events=<n>   --max-steps=<n>
  --max-scc-iter=<n>   --max-call-depth=<n>   --max-procs=<n>
  --stop=finish|ignore|error|suspend   --fail-on-error   --autoflush
  --allow-system     Let $system run commands of the host.
  --logfile=<file>   Mirror simulation output to a new file.
  --bounds-check=off|warn   --cond-x=off|warn|error
  --randomize-fail=warn|error   --assert-incomplete=ignore|warn|fail

Timing
  --mintypmax=min|typ|max   --timing-violations=warn|fail
  --timing-checks=on|off   --negative-timing-checks=on|off
  --pulse-reject=<percent>   --pulse-error=<percent>
  --pulse-style=on-event|on-detect   --show-cancelled=on|off   --report-pulses

DPI and VPI
  -sv_root <directory>   -sv_lib <stem>   -sv_liblist <file>
  --uvm-dpi   Enable the UVM functions in a DPI-enabled build.
  --vpi=<file>
  --vpi-default=<edition>   For plugins built without a VPI edition.
                1364v1995, 1364v2001, 1364v2005, 1800v2005, 1800v2009,
                1800v2012, 1800v2017 or 1800v2023 (default).
  --vpi-delays   Let VPI write the delays of ports, paths between modules and primitives.

Waveforms
  --wave=<file>.vcd or --wave=<file>.fst   --wave-glitches
  --wave-digest=sha256   With --result, identify the waveform after closing it.
  --wave-scope=<pattern>[,<pattern>...]

Coverage
  --coverage=<file>   --coverage-root=<dir>
  List sources relative to this directory (default current directory).
  Files outside it have empty names.
  --code-coverage=<kinds>   --coverage-scope=<instance>
  List kinds once: line, branch, toggle, expression, fsm and assertion.
  Code coverage requires --coverage for simulation, unless the design
  calls $coverage_control or its like, or --vpi is given. With
  --code-coverage, repeat --coverage-scope to select subtrees (default all).
  Use the same kinds and scopes when saving and loading SIR.

Reports
  --no-concurrent-assertions   Omit concurrent checks at compile time and
  report their count. Keep immediate assertions and blocking expect statements.
  --stats=json   Append counters to stdout as the last line.
  --result=<file>   Write the run result as JSON.
  --report-islands=<file>   --report-state-opt
  --report-tier=<file>   --report-fusion=<file>   (single simulation only)

Exit codes
  0 success   1 simulation failure   2 input or design error   3 internal fault
  4 time limit   5 zero-time limit   6 resource limit   130 interrupted
  --max-time-ok changes the exit code for --max-time to 0.
  Reaching --max-wall-time still gives exit code 4.
)",
               out);
}

std::string versionText() {
    return std::string("kirimasim ") + kirimasim::driver::kVersion + " (commit " +
           kirimasim::driver::kCommit + ")";
}

void printVersion() {
    std::printf("%s, built with %s %s\n", versionText().c_str(), kirimasim::driver::kCompilerId,
                kirimasim::driver::kCompilerVersion);
}

using kirimasim::driver::RunResult;
using kirimasim::kernel::VpiEdition;

std::optional<VpiEdition> vpiEdition(std::string_view name) {
    if (name == "1364v1995") return VpiEdition::V1995;
    if (name == "1364v2001") return VpiEdition::V2001;
    if (name == "1364v2005") return VpiEdition::V2005;
    if (name == "1800v2005") return VpiEdition::SV2005;
    if (name == "1800v2009") return VpiEdition::SV2009;
    if (name == "1800v2012" || name == "1800v2017" || name == "1800v2023") return VpiEdition::SV;
    return std::nullopt;
}

enum class DumpFormat { Legacy, Canonical };

enum class IncompletePolicy { Ignore, Warn, Fail };

struct Options {
    std::string command;  // Empty for compile and run.
    kirimasim::introspect::Query inspection;
    bool inspectJson = false, inspectSchematic = false;
    kirimasim::driver::LibCreateOptions libCreate;  // lib-create's own options (CLI.md 1)
    bool uvmDpi = false;
    std::vector<std::string> vpiFiles;
    std::optional<VpiEdition> vpiDefault;
    std::vector<kirimasim::driver::DpiLibrarySource> dpiFiles;
    std::vector<std::string> slangArgs;  // files and options handed to slang
    std::vector<std::string> plusargs;   // run-time plusargs, in order
    std::vector<std::string> original;   // the arguments as given, for the version line
    bool islands = false;
    std::optional<bool> islandSwitch;
    kirimasim::driver::NativeOptions native;
    bool reportState = false;
    std::string executable;
    std::uint64_t raceCount = 0, raceSeed = 0;
    int raceRecord = -1;
    std::optional<bool> racePipe;
    std::string raceDirectory;
    bool raceNba = false;
    std::vector<std::string> publicNames;
    bool blockingRaceWarning = false;
    std::optional<bool> blockingRaceError;
    bool warningsAsErrors = false;
    enum class Preserve { None, Ports, All };
    Preserve preserve = Preserve::None;
    std::string islandReport;
    std::string tierReport;
    std::string fusionReport;
    std::string coverageFile;
    kirimasim::driver::CoveragePaths coveragePaths;
    std::vector<std::string> codeKinds;
    std::vector<std::string> codeScopes;
    bool statsJson = false;
    bool omitConcurrentAssertions = false;
    std::optional<DumpFormat> dumpSir;
    std::string sirFile;
    std::string maxTime;  // as given; converted once the time precision is known
    bool maxTimeOk = false;
    bool failOnError = false;
    // When the VM collects at safe points (CLI.md 2.2; RUNTIME_ABI.md 6).
    kirimasim::kernel::Context::Collection collection =
        kirimasim::kernel::Context::Collection::Pressure;
    std::uint64_t maxZeroDelay = 1000000;  // the defaults of CLI.md 2.6; 0: no limit
    std::uint64_t maxSlotEvents = 100000000;
    std::uint64_t maxSteps = kirimasim::driver::kDefaultMaxSteps;
    std::uint32_t simThreads = 0;  // 0 means omitted, including for subcommands.
    std::uint64_t maxWallTime = 0;
    std::uint64_t maxProcs = kirimasim::kernel::Limits{}.maxProcs;
    std::uint64_t maxSccIter = 65536;
    std::uint64_t maxCallDepth = kirimasim::vm::kDefaultCallDepth;  // CLI.md 2.7
    std::uint64_t seed = 0;                                         // --seed (SYSTEM_TASKS.md 13.2)
    std::string waveFile;                                           // --wave
    std::vector<std::string> waveScopes;                            // --wave-scope
    bool waveGlitches = false;
    bool boundsCheck = false;
    IncompletePolicy incomplete = IncompletePolicy::Ignore;
    bool randomizeFailError = false;  // --randomize-fail (CLI.md 2.3)
    kirimasim::vm::CondXMode condX = kirimasim::vm::CondXMode::Off;
    kirimasim::vm::InitValuesMode initValues = kirimasim::vm::InitValuesMode::X;
    bool autoFlush = false;
    bool allowSystem = false;
    std::string logFile;
    bool reportPulses = false;
    bool timingChecks = true;               // --timing-checks (CLI.md 2.2)
    bool negativeTimingChecks = false;      // --negative-timing-checks (CLI.md 2.2)
    kirimasim::front::PulseOptions pulses;  // --pulse-* and --show-cancelled (CLI.md 2.2)
    bool timingViolationsFail = false;      // --timing-violations (CLI.md 2.2)
    bool vpiDelays = false;                 // --vpi-delays (CLI.md 2.2)
    kirimasim::kernel::StopAction stopAction = kirimasim::kernel::StopAction::Finish;
};

/// Reads the number of --name=<n>. False if it is not a whole number.
bool parseCount(std::string_view arg, std::string_view name, std::uint64_t& out) {
    std::string_view text = arg;
    text.remove_prefix(std::min(text.size(), name.size() + 1));  // past "--name=
    const char* first = std::to_address(text.begin());
    const char* last = std::to_address(text.end());
    const auto r = std::from_chars(first, last, out);
    return !text.empty() && r.ec == std::errc() && r.ptr == last;
}

/// Reads --max-call-depth=<n> (CLI.md 2.7): a whole number above 0, as
/// the stack of the simulation thread is sized by it (RUNTIME_ABI.md 5).
/// False, with the line written, if it is not one.
bool parseCallDepth(std::string_view arg, std::uint64_t& out, RunResult& report) {
    if (parseCount(arg, "--max-call-depth", out) && out != 0) return true;
    report.error("%.*s needs a whole number above 0", static_cast<int>(arg.size()), arg.data());
    return false;
}

bool isSlangPlusOption(std::string_view arg) {
    return arg.starts_with("+incdir+") || arg.starts_with("+define+") ||
           arg.starts_with("+libext+");
}

/// The value of slang's --map-keyword-version for one of --keywords: every
/// file, or those that match a pattern. A pattern without a directory is the
/// name of a file anywhere; another is taken from the working directory, as a
/// file of the command line is, and slang compares it with the real path.
std::string keywordFiles(std::string_view choice, const std::filesystem::path& from) {
    const auto plus = choice.find('+');
    if (plus == std::string_view::npos) return std::string(choice) + "+...";
    std::string all(choice.substr(0, plus + 1));
    for (auto rest = choice.substr(plus + 1); !rest.empty();) {
        const auto comma = rest.find(',');
        const auto pattern = rest.substr(0, comma);
        rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 1);
        if (all.back() != '+') all += ',';
        if (pattern.starts_with("..."))
            all += pattern;
        else if (!pattern.contains('/'))
            all += "..." + std::string(pattern);
        else {
            std::error_code ec;
            const auto path = std::filesystem::weakly_canonical(from / pattern, ec);
            all += ec ? std::string(pattern) : path.string();
        }
    }
    return all;
}

/// Source inputs of CLI.md 2.1, including the common informational options.
bool isInputArgument(std::string_view arg) {
    if (!arg.starts_with('-') && !arg.starts_with('+')) return true;
    for (const std::string_view exact :
         {"-f", "--top", "--libmap", "--isystem", "--single-unit", "--help", "-h", "--version"})
        if (arg == exact) return true;
    for (const std::string_view prefix : {"-I",
                                          "-D",
                                          "-G",
                                          "-y",
                                          "-L",
                                          "--libdir=",
                                          "--libmap=",
                                          "--isystem=",
                                          "--keywords=",
                                          "--top=",
                                          "--vpi=",
                                          "--vpi-default=",
                                          "-W",
                                          "--compat=",
                                          "--max-hierarchy-depth=",
                                          "--max-generate-steps=",
                                          "--max-constexpr-depth=",
                                          "--max-constexpr-steps=",
                                          "--error-limit=",
                                          "--timescale="})
        if (arg.starts_with(prefix)) return true;
    return isSlangPlusOption(arg);
}

bool libCreateTakes(std::string_view arg) {
    return isInputArgument(arg) || arg == "--tier=vm" || arg == "--tier=native" ||
           arg == "--state=2" || arg == "--state=4" || arg == "--wave-glitches" ||
           arg.starts_with("--seed=") || arg.starts_with("--wave=") ||
           arg.starts_with("--wave-scope=");
}

bool inspectOption(std::string_view arg, Options& o, RunResult& report) {
    constexpr std::string_view instance = "--instance=";
    if (arg.starts_with(instance) && arg.size() > instance.size()) {
        o.inspection.paths.emplace_back(arg.substr(instance.size()));
    } else if (arg == "--depth=all") {
        o.inspection.depth = UINT64_MAX;
    } else if (arg.starts_with("--depth=") && parseCount(arg, "--depth", o.inspection.depth)) {
        return true;
    } else if (arg == "--format=json" || arg == "--format=text") {
        o.inspectJson = arg == "--format=json";
    } else if (arg == "--schematic") {
        o.inspectSchematic = true;
    } else {
        report.error("invalid inspect option '%.*s' (CLI.md 2.9)", static_cast<int>(arg.size()),
                     arg.data());
        return false;
    }
    return true;
}

/// Parses the command line. Returns -1 to go on, or an exit code.
int parseArgs(int argc, char** argv, Options& o, RunResult& report) {
    o.executable = argv[0];
    // Resolve even a saved SIR's relative names from the invocation
    // directory. A foreign routine may change directories during a run.
    std::error_code cwdError;
    o.coveragePaths.workingDirectory = std::filesystem::canonical(".", cwdError);
    std::filesystem::path dpiRoot = ".";
    o.original.assign(argv + 1, argv + argc);
    // These subcommands occupy the first word (CLI.md 1).
    int first = 1;
    if (argc > 1 &&
        (std::string_view(argv[1]) == "lib-create" || std::string_view(argv[1]) == "inspect")) {
        o.command = argv[1];
        first = 2;
    }
    for (int i = first; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (o.command == "inspect" && !isInputArgument(arg)) {
            if (!inspectOption(arg, o, report)) return kExitInputError;
            continue;
        }
        if (o.command == "lib-create") {
            if (arg.starts_with("--out-dir=") || arg.starts_with("--lib-name=")) {
                const bool dir = arg.starts_with("--out-dir=");
                auto& field = dir ? o.libCreate.outDir : o.libCreate.libName;
                const auto value = arg.substr(arg.find('=') + 1);
                if (value.empty() || !field.empty()) {
                    report.error("%s needs exactly one %s", dir ? "--out-dir" : "--lib-name",
                                 dir ? "directory" : "name");
                    return kExitInputError;
                }
                field = value;
                continue;
            }
            if (!libCreateTakes(arg)) {
                report.error("lib-create does not take %s (CLI.md 1)", argv[i]);
                return kExitInputError;
            }
        }
        if (arg == "--uvm-dpi") {
#ifdef KIRIMASIM_WITH_DPI
            o.uvmDpi = true;
            continue;
#else
            report.error("--uvm-dpi requires a DPI-enabled build");
            return kExitInputError;
#endif
        }
        if (arg == "--run-args") {
            for (++i; i < argc; ++i) {
                const std::string_view value(argv[i]);
                if (value.starts_with('+')) o.plusargs.emplace_back(value);
            }
            break;
        }
        if (arg == "--version") {
            printVersion();
            return kExitOk;
        }
        if (arg == "--help" || arg == "-h") {
            printUsage(stdout);
            return kExitOk;
        }
        bool counted = false;
        for (const auto& [name, field] :
             {std::pair<std::string_view, std::uint64_t*>{"--max-zero-delay", &o.maxZeroDelay},
              {"--max-slot-events", &o.maxSlotEvents},
              {"--max-steps", &o.maxSteps},
              {"--max-wall-time", &o.maxWallTime},
              {"--max-procs", &o.maxProcs},
              {"--max-scc-iter", &o.maxSccIter},
              {"--seed", &o.seed}}) {
            if (!arg.starts_with(name) || arg.size() <= name.size() || arg[name.size()] != '=')
                continue;
            if (!parseCount(arg, name, *field)) {
                report.error("%s needs a whole number", argv[i]);
                return kExitInputError;
            }
            counted = true;
        }
        if (counted) continue;
        if (arg.starts_with("--sim-threads=")) {
            std::uint64_t n = 0;
            if (o.simThreads || !parseCount(arg, "--sim-threads", n) || !n || n > UINT32_MAX) {
                report.error("--sim-threads needs one integer in 1..4294967295");
                return kExitInputError;
            }
            o.simThreads = static_cast<std::uint32_t>(n);
        } else if (arg.starts_with("--max-call-depth=")) {
            if (!parseCallDepth(arg, o.maxCallDepth, report)) return kExitInputError;
        } else if (arg.starts_with("--code-coverage=")) {
            auto kinds = arg.substr(std::string_view("--code-coverage=").size());
            constexpr std::array<std::string_view, 6> names{"line",       "branch", "toggle",
                                                            "expression", "fsm",    "assertion"};
            std::array<bool, names.size()> selected{};
            for (;;) {
                const auto comma = kinds.find(',');
                const auto it = std::ranges::find(names, kinds.substr(0, comma));
                if (!o.codeKinds.empty() || it == names.end() || selected[it - names.begin()]) {
                    report.error("--code-coverage needs one list of distinct kinds from line, "
                                 "branch, toggle, expression, fsm and assertion");
                    return kExitInputError;
                }
                selected[it - names.begin()] = true;
                if (comma == std::string_view::npos) break;
                kinds.remove_prefix(comma + 1);
            }
            for (std::size_t k = 0; k < names.size(); ++k)
                if (selected[k]) o.codeKinds.emplace_back(names[k]);
        } else if (arg.starts_with("--coverage-scope=")) {
            const auto path = arg.substr(std::string_view("--coverage-scope=").size());
            if (path.empty()) {
                report.error("--coverage-scope needs an instance path");
                return kExitInputError;
            }
            o.codeScopes.emplace_back(path);
        } else if (arg.starts_with("--coverage-root=")) {
            const auto dir = arg.substr(std::string_view("--coverage-root=").size());
            std::error_code ec;
            if (dir.empty() || !o.coveragePaths.root.empty() ||
                !std::filesystem::is_directory(dir, ec)) {
                report.error("--coverage-root needs one existing directory");
                return kExitInputError;
            }
            o.coveragePaths.root = std::filesystem::canonical(dir, ec);
            if (ec) {
                report.error("cannot resolve --coverage-root");
                return kExitInputError;
            }
        } else if (arg.starts_with("--coverage=")) {
            const auto path = arg.substr(11);
            if (path.empty() || !o.coverageFile.empty()) {
                report.error("--coverage needs one output path");
                return kExitInputError;
            }
            o.coverageFile = path;
        } else if (arg.starts_with("--result=")) {
            if (arg.size() == 9 || !report.path.empty()) {
                report.error("--result needs exactly one file");
                return kExitInputError;
            }
            report.path = arg.substr(9);
            if (!report.directoryWritable()) {
                report.error("cannot write result file %s", report.path.c_str());
                report.path.clear();
                return kExitInputError;
            }
        } else if (arg == "--no-concurrent-assertions") {
            o.omitConcurrentAssertions = true;
        } else if (arg == "--stats=json") {
            o.statsJson = true;
        } else if (arg == "--fail-on-error") {
            o.failOnError = true;
        } else if (arg == "--autoflush") {
            o.autoFlush = true;
        } else if (arg == "--allow-system") {
            o.allowSystem = true;
        } else if (arg == "--logfile" || arg.starts_with("--logfile=")) {
            std::string_view path;
            if (arg == "--logfile") {
                if (i + 1 < argc && argv[i + 1][0] != '-') path = argv[++i];
            } else {
                path = arg.substr(std::string_view("--logfile=").size());
            }
            if (path.empty() || !o.logFile.empty()) {
                report.error("--logfile needs one new file");
                return kExitInputError;
            }
            o.logFile = path;
        } else if (arg.starts_with("--stop=")) {
            const auto choice = arg.substr(std::string_view("--stop=").size());
            if (choice == "finish")
                o.stopAction = kirimasim::kernel::StopAction::Finish;
            else if (choice == "ignore")
                o.stopAction = kirimasim::kernel::StopAction::Ignore;
            else if (choice == "error")
                o.stopAction = kirimasim::kernel::StopAction::Error;
            else if (choice == "suspend")
                o.stopAction = kirimasim::kernel::StopAction::Suspend;
            else {
                report.error("%s needs finish, ignore or error, or suspend", argv[i]);
                return kExitInputError;
            }
        } else if (arg.starts_with("--max-time=")) {
            o.maxTime = arg.substr(std::string_view("--max-time=").size());
            // The precision is not known yet; check the form with the
            // coarsest one, which can only fail on the form.
            if (!kirimasim::sir::parseTimeTicks(o.maxTime, kirimasim::sir::kMaxTimeExponent)) {
                report.error("%s needs a time such as 10us or 1.5ns", argv[i]);
                return kExitInputError;
            }
        } else if (arg == "--max-time-ok") {
            o.maxTimeOk = true;
        } else if (arg == "--dump-sir" || arg == "--dump-sir=0") {
            o.dumpSir = DumpFormat::Legacy;
        } else if (arg == "--dump-sir=1") {
            o.dumpSir = DumpFormat::Canonical;
        } else if (arg.starts_with("--dump-sir=")) {
            report.error("--dump-sir needs format 0 or 1");
            return kExitInputError;
        } else if (arg.starts_with("--load-sir=")) {
            const auto path = arg.substr(std::string_view("--load-sir=").size());
            if (path.empty() || !o.sirFile.empty()) {
                report.error("--load-sir needs exactly one file");
                return kExitInputError;
            }
            o.sirFile = path;
        } else if (arg.starts_with("--race-check=") || arg.starts_with("--race-seed=")) {
            const bool count = arg.starts_with("--race-check=");
            auto& value = count ? o.raceCount : o.raceSeed;
            if (!parseCount(arg, count ? "--race-check" : "--race-seed", value) ||
                (count && !value)) {
                report.error("invalid race option %s", argv[i]);
                return kExitInputError;
            }
        } else if (arg == "--race-nba") {
            o.raceNba = true;
        } else if (arg == "--race-pipe=ended" || arg == "--race-pipe=prefix") {
            o.racePipe = arg == "--race-pipe=ended";
        } else if (arg.starts_with("--race-directory=")) {
            o.raceDirectory = arg.substr(17);
        } else if (arg.starts_with("--race-record-fd=")) {
            std::uint64_t fd = 0;
            if (!parseCount(arg, "--race-record-fd", fd) || fd < 3 || fd > INT_MAX)
                return kExitInputError;
            o.raceRecord = static_cast<int>(fd);
        } else if (arg.starts_with("--preserve=")) {
            const auto choice = arg.substr(11);
            if (choice == "none")
                o.preserve = Options::Preserve::None;
            else if (choice == "ports")
                o.preserve = Options::Preserve::Ports;
            else if (choice == "all")
                o.preserve = Options::Preserve::All;
            else {
                report.error("--preserve needs none, ports or all");
                return kExitInputError;
            }
        } else if (arg.starts_with("--public=")) {
            const auto pattern = arg.substr(9);
            if (pattern.empty()) {
                report.error("--public needs a name pattern");
                return kExitInputError;
            }
            o.publicNames.emplace_back(pattern);
        } else if (arg.starts_with("--state=")) {
            if (arg == "--state=2")
                o.native.approximateTwoState = true;
            else if (arg == "--state=4")
                o.native.approximateTwoState = false;
            else {
                report.error("--state needs 2 or 4");
                return kExitInputError;
            }
        } else if (arg.starts_with("--tier=")) {
            using kirimasim::driver::Tier;
            const auto tier = arg.substr(7);
            if (tier == "vm")
                o.native.tier = Tier::Vm;
            else if (tier == "auto")
                o.native.tier = Tier::Auto;
            else if (tier == "native")
                o.native.tier = Tier::Native;
            else {
                report.error("--tier needs vm, auto or native");
                return kExitInputError;
            }
        } else if (arg == "--tier-check") {
            o.native.check = true;
        } else if (arg.starts_with("--cxx=") || arg.starts_with("--cache-dir=")) {
            const auto choice = arg.substr(arg.find('=') + 1);
            if (choice.empty()) {
                report.error("option needs a value: %s", argv[i]);
                return kExitInputError;
            }
            if (arg.starts_with("--cxx="))
                o.native.compiler = choice;
            else
                o.native.cache = choice;
        } else if (arg.starts_with("--enable-pass=") || arg.starts_with("--disable-pass=")) {
            if (arg.substr(arg.find('=') + 1) != "islands") {
                report.error("unknown optimization pass in %s", argv[i]);
                return kExitInputError;
            }
            o.islandSwitch = arg.starts_with("--enable-pass=");
        } else if (arg.starts_with("--report-islands=")) {
            o.islandReport = arg.substr(std::string_view("--report-islands=").size());
            if (o.islandReport.empty()) {
                report.error("--report-islands needs a file");
                return kExitInputError;
            }
        } else if (arg.starts_with("--report-tier=")) {
            o.tierReport = arg.substr(std::string_view("--report-tier=").size());
            if (o.tierReport.empty()) {
                report.error("--report-tier needs a file");
                return kExitInputError;
            }
            o.native.reportEmissions = true;
        } else if (arg.starts_with("--report-fusion=")) {
            o.fusionReport = arg.substr(std::string_view("--report-fusion=").size());
            if (o.fusionReport.empty()) {
                report.error("--report-fusion needs a file");
                return kExitInputError;
            }
        } else if (arg == "--report-state-opt") {
            o.reportState = true;
        } else if (arg == "--report-pulses") {
            o.reportPulses = true;
        } else if (arg.starts_with("--collect=")) {
            const auto choice = arg.substr(std::string_view("--collect=").size());
            using Collection = kirimasim::kernel::Context::Collection;
            if (choice != "pressure" && choice != "every-safe-point") {
                report.error("%s needs pressure or every-safe-point", argv[i]);
                return kExitInputError;
            }
            o.collection = choice == "pressure" ? Collection::Pressure : Collection::EverySafePoint;
        } else if (arg.starts_with("--bounds-check=")) {
            const auto choice = arg.substr(std::string_view("--bounds-check=").size());
            if (choice != "off" && choice != "warn") {
                report.error("%s needs off or warn", argv[i]);
                return kExitInputError;
            }
            o.boundsCheck = choice == "warn";
        } else if (arg.starts_with("--assert-incomplete=")) {
            const auto choice = arg.substr(std::string_view("--assert-incomplete=").size());
            if (choice == "ignore")
                o.incomplete = IncompletePolicy::Ignore;
            else if (choice == "warn")
                o.incomplete = IncompletePolicy::Warn;
            else if (choice == "fail")
                o.incomplete = IncompletePolicy::Fail;
            else {
                report.error("%s needs ignore, warn or fail", argv[i]);
                return kExitInputError;
            }
        } else if (arg.starts_with("--timing-violations=")) {
            const auto choice = arg.substr(std::string_view("--timing-violations=").size());
            if (choice != "warn" && choice != "fail") {
                report.error("%s needs warn or fail", argv[i]);
                return kExitInputError;
            }
            o.timingViolationsFail = choice == "fail";
        } else if (arg.starts_with("--randomize-fail=")) {
            const auto choice = arg.substr(std::string_view("--randomize-fail=").size());
            if (choice != "warn" && choice != "error") {
                report.error("%s needs warn or error", argv[i]);
                return kExitInputError;
            }
            o.randomizeFailError = choice == "error";
        } else if (arg.starts_with("--cond-x=")) {
            const auto choice = arg.substr(std::string_view("--cond-x=").size());
            if (choice == "off")
                o.condX = kirimasim::vm::CondXMode::Off;
            else if (choice == "warn")
                o.condX = kirimasim::vm::CondXMode::Warn;
            else if (choice == "error")
                o.condX = kirimasim::vm::CondXMode::Error;
            else {
                report.error("%s needs off, warn or error", argv[i]);
                return kExitInputError;
            }
        } else if (arg.starts_with("--init-values=")) {
            const auto choice = arg.substr(std::string_view("--init-values=").size());
            if (choice == "x")
                o.initValues = kirimasim::vm::InitValuesMode::X;
            else if (choice == "zero")
                o.initValues = kirimasim::vm::InitValuesMode::Zero;
            else if (choice == "one")
                o.initValues = kirimasim::vm::InitValuesMode::One;
            else if (choice == "random")
                o.initValues = kirimasim::vm::InitValuesMode::Random;
            else {
                report.error("%s needs x, zero, one or random", argv[i]);
                return kExitInputError;
            }
        } else if (arg.starts_with("--mintypmax=")) {
            const auto choice = arg.substr(std::string_view("--mintypmax=").size());
            if (choice != "min" && choice != "typ" && choice != "max") {
                report.error("%s needs min, typ or max", argv[i]);
                return kExitInputError;
            }
            // Let slang select every min:typ:max expression consistently
            // during elaboration (CLI.md 2.2, SCHEDULER_SPEC.md 12).
            o.slangArgs.emplace_back("--timing=" + std::string(choice));
        } else if (arg.starts_with("--timing-checks=")) {
            const auto choice = arg.substr(std::string_view("--timing-checks=").size());
            if (choice != "on" && choice != "off") {
                report.error("%s needs on or off", argv[i]);
                return kExitInputError;
            }
            o.timingChecks = choice == "on";
        } else if (arg.starts_with("--negative-timing-checks=")) {
            const auto choice = arg.substr(std::string_view("--negative-timing-checks=").size());
            if (choice != "on" && choice != "off") {
                report.error("%s needs on or off", argv[i]);
                return kExitInputError;
            }
            o.negativeTimingChecks = choice == "on";
        } else if (arg.starts_with("--vpi-default=")) {
            if (o.vpiDefault) {
                report.error("--vpi-default may be specified only once");
                return kExitInputError;
            }
            o.vpiDefault = vpiEdition(arg.substr(std::string_view("--vpi-default=").size()));
            if (!o.vpiDefault) {
                report.error("--vpi-default needs a VPI edition, e.g. 1364v2001 or 1800v2023");
                return kExitInputError;
            }
        } else if (arg == "--vpi-delays") {
            o.vpiDelays = true;
        } else if (arg.starts_with("--pulse-reject=") || arg.starts_with("--pulse-error=")) {
            // 30.7.2: an integer percentage from 0 to 100.
            const bool reject = arg.starts_with("--pulse-reject=");
            std::uint64_t percent = 0;
            if (!parseCount(arg, reject ? "--pulse-reject" : "--pulse-error", percent) ||
                percent > 100) {
                report.error("%s needs a whole number from 0 to 100", argv[i]);
                return kExitInputError;
            }
            (reject ? o.pulses.reject : o.pulses.error) = static_cast<std::uint8_t>(percent);
        } else if (arg.starts_with("--pulse-style=")) {
            const auto choice = arg.substr(std::string_view("--pulse-style=").size());
            if (choice != "on-event" && choice != "on-detect") {
                report.error("%s needs on-event or on-detect", argv[i]);
                return kExitInputError;
            }
            o.pulses.onDetect = choice == "on-detect";
        } else if (arg.starts_with("--show-cancelled=")) {
            const auto choice = arg.substr(std::string_view("--show-cancelled=").size());
            if (choice != "on" && choice != "off") {
                report.error("%s needs on or off", argv[i]);
                return kExitInputError;
            }
            o.pulses.showCancelled = choice == "on";
        } else if (arg == "--wave-digest=sha256") {
            if (report.waveform) {
                report.error("--wave-digest may appear only once");
                return kExitInputError;
            }
            report.waveform.emplace();
        } else if (arg.starts_with("--wave=")) {
            // Explicit format selection (approved FST contract 1).
            o.waveFile = arg.substr(std::string_view("--wave=").size());
            const auto basename = o.waveFile.substr(o.waveFile.find_last_of('/') + 1);
            if ((!o.waveFile.ends_with(".vcd") && !o.waveFile.ends_with(".fst")) ||
                basename == ".vcd" || basename == ".fst") {
                report.error("%s needs a file ending in .vcd or .fst", argv[i]);
                return kExitInputError;
            }
        } else if (arg.starts_with("--wave-scope=")) {
            // Patterns separated by commas (WAVEFORM.md 5).
            std::string_view rest = arg.substr(std::string_view("--wave-scope=").size());
            for (;;) {
                const std::size_t comma = rest.find(',');
                const std::string_view p = rest.substr(0, comma);
                if (p.empty()) {
                    report.error("%s has an empty pattern", argv[i]);
                    return kExitInputError;
                }
                o.waveScopes.emplace_back(p);
                if (comma == std::string_view::npos) break;
                rest.remove_prefix(comma + 1);
            }
        } else if (arg == "--wave-glitches") {
            o.waveGlitches = true;
        } else if (arg.starts_with("-I") || arg.starts_with("-D") || arg.starts_with("-y") ||
                   arg.starts_with("-G") || arg.starts_with("-L") || arg.starts_with("--libdir=") ||
                   arg.starts_with("--libmap=") || arg == "--libmap" ||
                   arg.starts_with("--isystem=") || arg == "--isystem") {
            const bool longName = arg.starts_with("--");
            const auto name = longName ? arg.substr(0, arg.find('=')) : arg.substr(0, 2);
            const bool separate = arg == name;
            std::string_view value = separate ? "" : arg.substr(name.size() + (longName ? 1 : 0));
            if (separate) {
                if (i + 1 >= argc) {
                    report.error("%.*s needs a value", static_cast<int>(name.size()), name.data());
                    return kExitInputError;
                }
                value = argv[++i];
            }
            if (value.empty() || ((name == "-D" || name == "-G") && value.front() == '=')) {
                report.error("%.*s needs a nonempty %s", static_cast<int>(name.size()), name.data(),
                             name == "-D"         ? "macro name"
                             : name == "-G"       ? "<name>=<value>"
                             : name == "-L"       ? "library name"
                             : name == "--libmap" ? "file"
                                                  : "directory");
                return kExitInputError;
            }
            o.slangArgs.emplace_back(arg);
            if (separate) o.slangArgs.emplace_back(value);
        } else if (arg == "-f" || arg == "--top") {
            if (i + 1 >= argc) {
                report.error("%s needs a value", argv[i]);
                return kExitInputError;
            }
            o.slangArgs.emplace_back(arg);
            o.slangArgs.emplace_back(argv[++i]);
        } else if (arg == "-sv_lib" || arg == "-sv_root" || arg == "-sv_liblist") {
            if (i + 1 == argc || !*argv[i + 1]) {
                report.error("%s needs a nonempty path", argv[i]);
                return kExitInputError;
            }
            const char* value = argv[++i];
            if (arg == "-sv_root")
                dpiRoot = value;
            else
                o.dpiFiles.push_back({dpiRoot, value, arg == "-sv_liblist"});
        } else if (arg.starts_with("--vpi=")) {
            const auto path = arg.substr(6);
            if (path.empty()) {
                report.error("--vpi needs a nonempty path");
                return kExitInputError;
            }
            o.vpiFiles.emplace_back(path);
        } else if (arg == "-Wkirima-race-blocking" || arg == "-Wno-kirima-race-blocking") {
            o.blockingRaceWarning = arg == "-Wkirima-race-blocking";
        } else if (arg == "-Werror=kirima-race-blocking") {
            o.blockingRaceWarning = true;
            o.blockingRaceError = true;
        } else if (arg == "-Wno-error=kirima-race-blocking") {
            o.blockingRaceError = false;
        } else if (arg.starts_with("-W")) {
            if (arg.size() == 2) {
                report.error("-W needs a warning name");
                return kExitInputError;
            }
            if (arg == "-Werror" || arg == "-Wno-error") o.warningsAsErrors = arg == "-Werror";
            // Other names are handled by slang (CLI.md 2.1).
            o.slangArgs.emplace_back(arg);
        } else if (arg.starts_with("--compat=")) {
            // CLI.md 2.1 delegates compatibility modes to the pinned frontend.
            o.slangArgs.emplace_back(arg);
        } else if (arg.starts_with("--max-hierarchy-depth=") ||
                   arg.starts_with("--max-generate-steps=") ||
                   arg.starts_with("--max-constexpr-depth=") ||
                   arg.starts_with("--max-constexpr-steps=")) {
            // CLI.md 2.1: slang owns elaboration limits and their diagnostics.
            o.slangArgs.emplace_back(arg);
        } else if (arg.starts_with("--keywords=")) {
            // CLI.md 2.1: the keywords (22.14) of all files, or of those that
            // match a pattern.
            const auto choice = arg.substr(std::string_view("--keywords=").size());
            if (choice.empty() || choice.front() == '+' || choice.back() == '+' ||
                choice.back() == ',') {
                report.error("%s needs a version, and file patterns after a '+'", argv[i]);
                return kExitInputError;
            }
            o.slangArgs.emplace_back("--map-keyword-version=" +
                                     keywordFiles(choice, o.coveragePaths.workingDirectory));
        } else if (arg.starts_with("--error-limit=") || arg == "--single-unit") {
            // CLI.md 2.1: slang owns the number of errors it reports before
            // it stops, and how the files make compilation units (3.12.1).
            // With no number slang would take the next argument for it.
            if (arg == "--error-limit=") {
                report.error("--error-limit needs a number");
                return kExitInputError;
            }
            o.slangArgs.emplace_back(arg);
        } else if (arg.starts_with("--top=") || arg.starts_with("--timescale=")) {
            o.slangArgs.emplace_back(arg);
        } else if (arg.starts_with('+')) {
            if (isSlangPlusOption(arg))
                o.slangArgs.emplace_back(arg);
            else
                o.plusargs.emplace_back(arg);
        } else if (arg.starts_with('-')) {
            report.error("unknown option '%s'", argv[i]);
            printUsage(stderr);
            return kExitInputError;
        } else if (o.command.empty() && o.slangArgs.empty() && arg == "parse") {
            o.command = "parse";
        } else {
            o.slangArgs.emplace_back(arg);
        }
    }
    if (o.simThreads && (!o.command.empty() || o.dumpSir)) {
        report.error("--sim-threads applies only to simulation");
        return kExitInputError;
    }
    if (o.command == "lib-create") {
        if (o.libCreate.outDir.empty()) {
            report.error("lib-create needs --out-dir=<dir>");
            return kExitInputError;
        }
        o.libCreate.twoState = o.native.approximateTwoState;
        o.libCreate.seed = o.seed;
    }
    // 30.7.2: an error limit below the reject limit is an error.
    if (o.pulses.error < o.pulses.reject) {
        report.error("--pulse-error needs a percentage no smaller than --pulse-reject");
        return kExitInputError;
    }
    if (o.omitConcurrentAssertions && (!o.sirFile.empty() || !o.command.empty())) {
        report.error("--no-concurrent-assertions requires a source run or SIR dump");
        return kExitInputError;
    }
    if (!o.sirFile.empty() && (!o.slangArgs.empty() || !o.command.empty())) {
        report.error("--load-sir cannot take source files, frontend options or parse");
        return kExitInputError;
    }
    if (o.dumpSir == DumpFormat::Canonical && (o.statsJson || !o.command.empty())) {
        report.error("--dump-sir=1 cannot be combined with --stats=json or parse");
        return kExitInputError;
    }
    if (report.waveform && (report.path.empty() || !o.command.empty() || o.dumpSir || o.raceCount ||
                            o.raceRecord >= 0)) {
        report.error("--wave-digest=sha256 requires a single simulation with --result");
        return kExitInputError;
    }
    if (!o.logFile.empty()) {
        if (!o.command.empty() || o.dumpSir || o.raceCount || o.raceRecord >= 0) {
            report.error("--logfile requires a single simulation");
            return kExitInputError;
        }
        const auto overlaps = [&](const std::string& other) {
            if (other.empty()) return false;
            std::error_code ec;
            const auto log =
                std::filesystem::weakly_canonical(o.coveragePaths.workingDirectory / o.logFile, ec);
            if (ec) return true;
            const auto path =
                std::filesystem::weakly_canonical(o.coveragePaths.workingDirectory / other, ec);
            return ec || log == path;
        };
        if (overlaps(report.path)) {
            report.path.clear();
            report.error("--logfile and --result require different output files");
            return kExitInputError;
        }
        if (overlaps(o.coverageFile) || overlaps(o.waveFile)) {
            report.error("--logfile needs a path distinct from coverage and waveform output");
            return kExitInputError;
        }
    }
    if (!o.coverageFile.empty() && !report.path.empty()) {
        std::error_code ec;
        const auto coverage =
            std::filesystem::weakly_canonical(std::filesystem::absolute(o.coverageFile), ec);
        if (!ec &&
            coverage ==
                std::filesystem::weakly_canonical(std::filesystem::absolute(report.path), ec) &&
            !ec) {
            report.error("--coverage and --result require different output files");
            return kExitInputError;
        }
    }
    if (o.codeKinds.empty() && !o.codeScopes.empty()) {
        report.error("--coverage-scope requires --code-coverage");
        return kExitInputError;
    }
    if (!o.codeKinds.empty()) {
        if (!o.command.empty() || o.dumpSir == DumpFormat::Legacy) {
            report.error("--code-coverage requires simulation or --dump-sir=1");
            return kExitInputError;
        }
    }
    o.islands = o.islandSwitch.value_or(true);
    if (o.stopAction == kirimasim::kernel::StopAction::Suspend &&
        (o.raceCount || o.raceRecord >= 0)) {
        report.error("--stop=suspend requires a single simulation");
        return kExitInputError;
    }
    if (!o.tierReport.empty() &&
        (!o.command.empty() || o.dumpSir || o.raceCount || o.raceRecord >= 0)) {
        report.error("--report-tier requires a single simulation");
        return kExitInputError;
    }
    if (!o.fusionReport.empty() &&
        (!o.command.empty() || o.dumpSir || o.raceCount || o.raceRecord >= 0)) {
        report.error("--report-fusion requires a single simulation");
        return kExitInputError;
    }
    return -1;
}

/// Whether a name matches a pattern of --public; empty with no such option.
std::function<bool(std::string_view)> isPublic(const Options& o) {
    if (o.publicNames.empty()) return {};
    return [&patterns = o.publicNames](std::string_view name) {
        return std::ranges::any_of(patterns, [&](const auto& pattern) {
            return kirimasim::kernel::globMatch(pattern, name);
        });
    };
}

std::vector<kirimasim::front::ForeignRoutine>
foreignDeclarations(kirimasim::kernel::Context& context) {
    std::vector<kirimasim::front::ForeignRoutine> out;
    for (const auto& routine : context.vpi().routines()) {
        kirimasim::sir::Type type = kirimasim::sir::voidType();
        if (!routine.task)
            type = routine.result.real ? kirimasim::sir::Type{kirimasim::sir::TypeKind::Real, 0}
                   : routine.result.signedValue ? kirimasim::sir::s4(routine.result.width)
                                                : kirimasim::sir::u4(routine.result.width);
        out.push_back({routine.name, type});
    }
    return out;
}
void configureVpi(kirimasim::kernel::Context& context, const Options& o, int precision,
                  bool reflected = false) {
    if (o.vpiFiles.empty() && o.dpiFiles.empty() && !o.uvmDpi) return;
    std::vector<std::string> argv{"kirimasim"};
    argv.insert(argv.end(), o.original.begin(), o.original.end());
    context.vpi().configure(std::move(argv), versionText(), precision,
                            reflected || !o.vpiFiles.empty());
}
int runInspect(kirimasim::kernel::Context& context, const Options& o, RunResult& report) {
    if (o.slangArgs.empty()) {
        report.error("inspect needs at least one file");
        return kExitInputError;
    }
    if (o.inspectSchematic && !o.inspectJson) {
        report.error("--schematic needs --format=json (CLI.md 2.9)");
        return kExitInputError;
    }
    report.stage = "elaboration";
    kirimasim::introspect::Design design;
    const auto declarations = foreignDeclarations(context);
    if (o.inspectSchematic) {
        const auto compiled = kirimasim::front::compileWithStartup(
            o.slangArgs, {.foreignRoutines = declarations, .foreignEnabled = !o.vpiFiles.empty()},
            {},
            [&](auto& compilation) { design = kirimasim::introspect::build(compilation, true); });
        report.observe(compiled);
        std::fputs(compiled.diagnostics.c_str(), stderr);
        if (!compiled.verifyErrors.empty()) {
            std::fputs(compiled.verifyErrors.c_str(), stderr);
            return kExitInternalError;
        }
        if (!compiled.success) return kExitInputError;
        kirimasim::introspect::addSchematics(design, compiled.design());
    } else {
        const auto result =
            kirimasim::front::elaborate(o.slangArgs, declarations, [&](auto& compilation) {
                design = kirimasim::introspect::build(compilation);
            });
        report.observe(result);
        std::fputs(result.diagnostics.c_str(), stderr);
        if (!result.success) return kExitInputError;
    }
    const auto error = kirimasim::introspect::renderTo(
        design, o.inspection, o.inspectJson,
        {kirimasim::driver::kVersion, kirimasim::driver::kSlangPin}, [](std::string_view chunk) {
            return std::fwrite(chunk.data(), 1, chunk.size(), stdout) == chunk.size();
        });
    if (!error.empty()) {
        report.error("%s", error.c_str());
        return kExitInputError;
    }
    if (std::fflush(stdout) != 0) {
        report.error("cannot write inspection output");
        return kExitInputError;
    }
    return kExitOk;
}

int runParse(kirimasim::kernel::Context& context, const Options& o, RunResult& report) {
    if (!o.vpiFiles.empty()) {
        report.stage = "elaboration";
        const auto declarations = foreignDeclarations(context);
        const auto result = kirimasim::front::compile(
            o.slangArgs, {.foreignRoutines = declarations,
                          .foreignEnabled = true,
                          .unresolvedTasks = context.vpi().observesUnresolvedTasks(),
                          .timingChecks = o.timingChecks,
                          .negativeTimingChecks = o.negativeTimingChecks,
                          .vpiDelays = o.vpiDelays,
                          .pulses = o.pulses});
        report.observe(result);
        std::fputs(result.diagnostics.c_str(), stderr);
        if (!result.verifyErrors.empty()) {
            std::fputs(result.verifyErrors.c_str(), stderr);
            return kExitInternalError;
        }
        if (!result.success || !result.verified.has_value()) return kExitInputError;
        configureVpi(context, o, result.design().timePrecision);
        const auto prepared =
            kirimasim::vm::run(*result.verified, context, {.vpiCompileOnly = true});
        if (!prepared.error.empty()) {
            report.error("VPI: %s", prepared.error.c_str());
            return kExitInputError;
        }
        if (prepared.reason == kirimasim::kernel::EndReason::Quiescent) return kExitOk;
        report.remember("input", kirimasim::kernel::endReasonName(prepared.reason));
        return kExitInputError;
    }

    if (o.slangArgs.empty()) {
        report.error("parse needs at least one file");
        return kExitInputError;
    }
    report.stage = "elaboration";
    const auto result = kirimasim::front::parseAndElaborate(o.slangArgs);
    report.observe(result);
    std::fputs(result.diagnostics.c_str(), stderr);

    auto& counters = context.counters();
    counters.set(counters.add("front.files"), result.numFiles);
    counters.set(counters.add("front.syntax_trees"), result.numSyntaxTrees);
    counters.set(counters.add("front.errors"), result.numErrors);
    counters.set(counters.add("front.warnings"), result.numWarnings);

    return result.success ? kExitOk : kExitInputError;
}

/// The exit code of the reason a run ended for (CLI.md 5). The table is
/// the driver's: the kernel returns the reason only (RUNTIME_ABI.md 9.3.9).
int exitCode(kirimasim::kernel::EndReason r) {
    using kirimasim::kernel::EndReason;
    switch (r) {
        case EndReason::Finish:
        case EndReason::Quiescent:
        case EndReason::Stop: return 0;
        case EndReason::Fatal: return 1;
        case EndReason::Error: return 2;
        case EndReason::Internal: return 3;
        case EndReason::TimeLimit:
        case EndReason::WallTimeLimit: return 4;
        case EndReason::ZeroTimeLimit: return 5;
        case EndReason::ResourceLimit: return 6;
        case EndReason::Interrupted: return 130;
    }
    return 3;
}

int readDesign(const Options& o, std::optional<kirimasim::sir::VerifiedDesign>& verified,
               RunResult& report) {
    std::ifstream input(o.sirFile, std::ios::binary);
    if (!input) {
        report.error("cannot open SIR file '%s'", o.sirFile.c_str());
        return kExitInputError;
    }
    std::string text;
    std::array<char, 16384> chunk;
    do {
        input.read(chunk.data(), chunk.size());
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > kirimasim::sir::kMaxTextV1Bytes - text.size()) {
            report.error("SIR text size limit exceeded");
            return kExitInputError;
        }
        text.append(chunk.data(), count);
    } while (input);
    if (input.bad() || !input.eof()) {
        report.error("cannot read SIR file '%s'", o.sirFile.c_str());
        return kExitInputError;
    }
    auto parsed = kirimasim::sir::parse1(text);
    for (const auto& error : parsed.errors)
        report.error("%s: %s: %s", o.sirFile.c_str(), error.where.c_str(), error.message.c_str());
    if (!parsed.verified) return kExitInputError;
    const auto& design = parsed.verified->design();
    if (design.codeKinds != o.codeKinds) {
        report.error("--code-coverage does not match saved SIR");
        return kExitInputError;
    }
    if (!o.codeKinds.empty()) {
        const auto scopes = kirimasim::sir::selectCodeScopes(design, o.codeScopes);
        if (!scopes.error.empty() || scopes.roots != design.codeScopes) {
            report.error("--coverage-scope does not match saved SIR");
            return kExitInputError;
        }
    }
    for (const auto& [missing, option] :
         {std::pair{o.condX != kirimasim::vm::CondXMode::Off && !design.condXInstrumentation,
                    "--cond-x"},
          std::pair{o.initValues != kirimasim::vm::InitValuesMode::X &&
                        !design.initValuesInstrumentation,
                    "--init-values"},
          std::pair{!o.vpiFiles.empty() && !design.foreignReflection, "--vpi"}}) {
        if (missing) {
            report.error("saved SIR lacks instrumentation for %s", option);
            return kExitInputError;
        }
    }
    verified = std::move(parsed.verified);
    return kExitOk;
}

bool jointStartup(const Options& o) {
#ifdef KIRIMASIM_WITH_DPI
    return !o.vpiFiles.empty() && !o.dpiFiles.empty() && o.command.empty() && !o.dumpSir;
#else
    (void)o;
    return false;
#endif
}

int startVpi(kirimasim::kernel::Context& context, const Options& o, RunResult& report) {
    if (!o.vpiFiles.empty()) report.stage = "vpi_load";
    if (const auto error = kirimasim::driver::loadVpi(context, o.vpiFiles); !error.empty()) {
        report.error("VPI: %s", error.c_str());
        if (context.scheduler().reason() == kirimasim::kernel::EndReason::ResourceLimit) return 6;
        if (context.vpi().registrationFailed() && o.sirFile.empty() && !o.slangArgs.empty()) {
            // Collect source diagnostics using the accepted declarations.
            // Keep the registration failure as the primary error, and never
            // enter the compile callbacks or execute a partially loaded model.
            const auto declarations = foreignDeclarations(context);
            const auto parsed = kirimasim::front::elaborate(o.slangArgs, declarations, {});
            report.diagnostics.emplace(parsed.numErrors, parsed.numWarnings);
            std::fputs(parsed.diagnostics.c_str(), stderr);
        }
        return kExitInputError;
    }
    return kExitOk;
}

#ifdef KIRIMASIM_WITH_DPI
// dlopen resolves references even if only a later context import calls SV.
// Publish the exports before VPI startup, keeping immediate loader errors.
template <class Exports>
int startWithExports(kirimasim::kernel::Context& context, const Options& o, RunResult& report,
                     kirimasim::driver::DpiLibraries& dpi, const Exports& exports) {
    const auto stage = report.stage;
    report.stage = "dpi_load";
    if (const auto error = dpi.prepareExports(exports, o.native); !error.empty()) {
        report.error("DPI-C: %s", error.c_str());
        return kExitInputError;
    }
    const auto code = startVpi(context, o, report);
    if (code == kExitOk) report.stage = stage;
    return code;
}
#endif

int prepareDesign(kirimasim::kernel::Context& context, const Options& o,
                  [[maybe_unused]] kirimasim::driver::DpiLibraries& dpi,
                  std::optional<kirimasim::sir::VerifiedDesign>& verified, RunResult& report) {
    if (!o.sirFile.empty()) {
        report.stage = "sir_load";
        if (o.preserve == Options::Preserve::Ports) {
            report.error("use --preserve=ports when compiling source; saved SIR "
                         "retains those marks");
            return kExitInputError;
        }
        const int code = readDesign(o, verified, report);
#ifdef KIRIMASIM_WITH_DPI
        if (code == kExitOk && verified && jointStartup(o))
            return startWithExports(context, o, report, dpi, *verified);
#endif
        return code;
    }
    report.stage = "elaboration";
    auto declarations = foreignDeclarations(context);
    kirimasim::front::ForeignStartup startup;
    int status = kExitOk;
#ifdef KIRIMASIM_WITH_DPI
    if (jointStartup(o)) {
        startup = [&](const auto& exports, auto& options) {
            status = startWithExports(context, o, report, dpi, exports);
            if (status != kExitOk) return false;
            declarations = foreignDeclarations(context);
            options.foreignRoutines = declarations;
            options.unresolvedTasks = context.vpi().observesUnresolvedTasks();
            return true;
        };
    }
#endif
    auto compiled = kirimasim::front::compileWithStartup(
        o.slangArgs,
        {.foreignRoutines = declarations,
         .foreignEnabled = !o.vpiFiles.empty(),
         .dpiLibrary = !o.dpiFiles.empty(),
         .hdlAccess = o.uvmDpi,
         .unresolvedTasks = context.vpi().observesUnresolvedTasks(),
         .condX = o.condX != kirimasim::vm::CondXMode::Off,
         .codeKinds = o.codeKinds,
         .codeScopes = o.codeScopes,
         .initValues = o.initValues != kirimasim::vm::InitValuesMode::X,
         .preservePorts = o.preserve == Options::Preserve::Ports,
         .omitConcurrentAssertions = o.omitConcurrentAssertions,
         .timingChecks = o.timingChecks,
         .negativeTimingChecks = o.negativeTimingChecks,
         .vpiDelays = o.vpiDelays,
         .pulses = o.pulses,
         .isPublic = isPublic(o)},
        startup);
    if (status != kExitOk) return status;
    report.observe(compiled);
    std::fputs(compiled.diagnostics.c_str(), stderr);
    if (!compiled.verifyErrors.empty()) {
        std::fputs(compiled.verifyErrors.c_str(), stderr);
        return kExitInternalError;
    }
    verified = std::move(compiled.verified);
    return verified ? kExitOk : kExitInputError;
}

/// `kirimasim lib-create` (CLI.md 1): compiles the design as a direct run
/// does, keeping the top's ports, and makes the library.
int runLibCreate(kirimasim::kernel::Context& context, const Options& o, RunResult& report) {
    if (o.slangArgs.empty()) {
        report.error("lib-create needs at least one file");
        return kExitInputError;
    }
    report.stage = "elaboration";
    const auto declarations = foreignDeclarations(context);
    const auto compiled = kirimasim::front::compile(
        o.slangArgs, {.foreignRoutines = declarations,
                      .foreignEnabled = !o.vpiFiles.empty(),
                      .dpiLibrary = !o.dpiFiles.empty(),
                      .hdlAccess = o.uvmDpi,
                      .unresolvedTasks = context.vpi().observesUnresolvedTasks(),
                      .condX = o.condX != kirimasim::vm::CondXMode::Off,
                      .initValues = o.initValues != kirimasim::vm::InitValuesMode::X,
                      .preservePorts = true,
                      .timingChecks = o.timingChecks,
                      .negativeTimingChecks = o.negativeTimingChecks,
                      .vpiDelays = o.vpiDelays,
                      .pulses = o.pulses,
                      .isPublic = isPublic(o)});
    report.observe(compiled);
    std::fputs(compiled.diagnostics.c_str(), stderr);
    if (!compiled.verifyErrors.empty()) {
        std::fputs(compiled.verifyErrors.c_str(), stderr);
        return kExitInternalError;
    }
    if (!compiled.verified) return kExitInputError;
    report.stage = "lib_create";
    auto options = o.libCreate;
    options.native = o.native.tier == kirimasim::driver::Tier::Native;
    // lib-create takes none of the limits of a run (CLI.md 1): the library
    // keeps a direct run's defaults.
    options.limits = {.maxSteps = o.maxSteps,
                      .maxZeroDelay = o.maxZeroDelay,
                      .maxSlotEvents = o.maxSlotEvents,
                      .maxSccIter = o.maxSccIter,
                      .maxProcs = o.maxProcs};
    options.version = std::string("kirimasim ") + kirimasim::driver::kVersion;
    options.waveFile = o.waveFile;
    options.waveScopes = o.waveScopes;
    options.waveGlitches = o.waveGlitches;
    return kirimasim::driver::libCreate(compiled, options);
}

int runDesign(kirimasim::kernel::Context& context, const Options& o, RunResult& report,
              kirimasim::driver::DpiLibraries& dpi) {
    if (o.slangArgs.empty() && o.sirFile.empty()) {
        report.error("no input files");
        printUsage(stderr);
        return kExitInputError;
    }
    if (!o.dumpSir) {
        std::string line =
            "kirimasim: info: " + versionText() + " seed=" + std::to_string(o.seed) + " args:";
        for (const auto& a : o.original)
            line += " " + a;
        std::fprintf(stderr, "%s\n", line.c_str());
        if (o.initValues != kirimasim::vm::InitValuesMode::X) {
            const std::string_view choice =
                o.initValues == kirimasim::vm::InitValuesMode::Zero  ? "zero"
                : o.initValues == kirimasim::vm::InitValuesMode::One ? "one"
                                                                     : "random";
            std::fprintf(stderr,
                         "kirimasim: note: --init-values=%.*s: 4-state variables with no initial "
                         "value start as %.*s, not x (VALUE_SEMANTICS.md 1.4)\n",
                         static_cast<int>(choice.size()), choice.data(),
                         static_cast<int>(choice.size()), choice.data());
        }
    }

    std::optional<kirimasim::sir::VerifiedDesign> verified;
    if (const int code = prepareDesign(context, o, dpi, verified, report); code != kExitOk)
        return code;
    if (!verified) {
        report.remember("internal", "successful input preparation returned no design");
        std::fputs("kirimasim: internal error: successful input preparation returned no design\n",
                   stderr);
        return kExitInternalError;
    }
    // Counts that nobody asks for would be lost.
    if (!o.codeKinds.empty() && !o.dumpSir && o.coverageFile.empty() && o.vpiFiles.empty() &&
        verified->design().coverageDefinitions.empty()) {
        report.error("--code-coverage requires --coverage=<file> for simulation");
        return kExitInputError;
    }
    if (!o.publicNames.empty() || o.preserve == Options::Preserve::All) {
        auto marked = std::move(*verified).release();
        const auto named = isPublic(o);
        for (const auto& name : marked.names)
            if (o.preserve == Options::Preserve::All || (named && named(name.path))) {
                marked.slots[name.slot.index()].flags |= kirimasim::sir::kObservable;
                marked.slots[kirimasim::sir::physicalSlot(marked, name.slot).index()].flags |=
                    kirimasim::sir::kObservable;
            }
        auto checked = kirimasim::sir::verifyDesign(std::move(marked));
        verified = std::move(checked.verified);
        if (!verified) {
            report.remember("internal", checked.errors.empty() ? "marked design verification failed"
                                                               : checked.errors.front().message);
            return kExitInternalError;
        }
    }
    // The size of the SIR (PERFORMANCE.md 3.2).
    const kirimasim::sir::Design& d = verified->design();
    if (o.blockingRaceWarning) {
        const auto races = kirimasim::analysis::blockingRaces(*verified);
        const auto location = [&](kirimasim::sir::SourceLoc loc) {
            return (loc.file < d.sources.size() ? d.sources[loc.file] : std::string{"<unknown>"}) +
                   ":" + std::to_string(loc.line) + ":" + std::to_string(loc.column);
        };
        const bool error = o.blockingRaceError.value_or(o.warningsAsErrors);
        for (const auto& race : races)
            std::fprintf(stderr,
                         "%s: %s: blocking write to %s by %s and read by %s at %s on the same %s "
                         "of %s [-Wkirima-race-blocking]\n",
                         location(race.write).c_str(), error ? "error" : "warning",
                         d.slot(race.slot).name.c_str(), d.process(race.writer).name.c_str(),
                         d.process(race.reader).name.c_str(), location(race.read).c_str(),
                         race.edge == kirimasim::sir::Edge::Pos ? "posedge" : "negedge",
                         d.slot(race.clock).name.c_str());
        if (error && !races.empty()) {
            const auto& race = races.front();
            report.first = kirimasim::front::InputError{
                "blocking write to " + d.slot(race.slot).name + " and read on the same clock edge",
                race.write.file < d.sources.size() ? d.sources[race.write.file] : "",
                race.write.line, race.write.column};
            report.errorKind = "input";
            return kExitInputError;
        }
    }
    std::uint64_t blocks = 0;
    std::uint64_t instrs = 0;
    const auto count = [&](const std::vector<kirimasim::sir::BasicBlock>& bs) {
        blocks += bs.size();
        for (const auto& b : bs)
            instrs += b.instrs.size();
    };
    for (const auto& p : d.processes)
        count(p.blocks);
    for (const auto& s : d.subroutines)
        count(s.blocks);
    auto& counters = context.counters();
    counters.set(counters.add("sir.slots"), d.slots.size());
    counters.set(counters.add("sir.processes"), d.processes.size());
    counters.set(counters.add("sir.subroutines"), d.subroutines.size());
    counters.set(counters.add("sir.blocks"), blocks);
    counters.set(counters.add("sir.instrs"), instrs);
    if (o.omitConcurrentAssertions || d.omittedConcurrentAssertions != 0) {
        const auto count = d.omittedConcurrentAssertions;
        counters.set(counters.add("assertion.concurrent_omitted"), count);
        std::fprintf(stderr,
                     "kirimasim: note: --no-concurrent-assertions: omitted %llu "
                     "concurrent assertion sites\n",
                     static_cast<unsigned long long>(count));
    }

    configureVpi(context, o, d.timePrecision, d.foreignReflection);
    std::optional<kirimasim::analysis::TableData> table;
    std::vector<kirimasim::analysis::IterationRow> iterations;
    // Generated code checks the table against the design digest, computed once
    // for the run; tables that the VM alone makes and uses carry none
    // (CODEGEN_SPEC, P7 W3).
    const bool generates =
        !o.dumpSir && o.islands && (o.native.tier != kirimasim::driver::Tier::Vm || o.native.check);
    std::optional<kirimasim::analysis::Digest> digest;
    if (generates) digest = kirimasim::analysis::designDigest(*verified);
    if ((o.islands || !o.islandReport.empty() || !o.tierReport.empty()) && (!generates || digest))
        table = kirimasim::analysis::analyzeIslands(*verified, &iterations, digest);
    kirimasim::driver::IslandModules modules;
    if (generates && table) {
        report.stage = "native_build";
        const auto error = modules.prepare(*verified, *table, *digest, o.native, o.maxSteps,
                                           o.boundsCheck, context.vpi().enabled(), iterations);
        if (!error.empty()) {
            report.error("%s", error.c_str());
            return kExitInputError;
        }
    }
    if (!o.islandReport.empty()) {
        std::ofstream stream(o.islandReport);
        stream << kirimasim::analysis::islandReport(d, table ? &*table : nullptr,
                                                    modules.fallbackMembers(), iterations);
        stream.close();
        if (!stream) {
            report.error("cannot write island report %s", o.islandReport.c_str());
            return kExitInputError;
        }
    }
    if (o.dumpSir) {
        if (!o.vpiFiles.empty()) {
            const auto prepared = kirimasim::vm::run(*verified, context, {.vpiCompileOnly = true});
            if (!prepared.error.empty()) {
                report.error("VPI: %s", prepared.error.c_str());
                return kExitInputError;
            }
        }
        if (o.dumpSir == DumpFormat::Canonical) {
            std::string refusal;
            const auto text = kirimasim::sir::print1(*verified, &refusal);
            if (!text) {
                report.error("design cannot be represented in SIR format 1: %s", refusal.c_str());
                return kExitInputError;
            }
            if (std::fwrite(text->data(), 1, text->size(), stdout) != text->size() ||
                std::fflush(stdout) != 0) {
                report.error("cannot write SIR output");
                return kExitInputError;
            }
        } else {
            std::fputs(kirimasim::sir::toText(d).c_str(), stdout);
        }
        return kExitOk;
    }

    if (!o.dpiFiles.empty()) {
        const auto previousStage = report.stage;
        report.stage = "dpi_load";
#ifdef KIRIMASIM_WITH_DPI
        if (const auto error = dpi.prepareExports(*verified, o.native); !error.empty()) {
            report.error("DPI-C: %s", error.c_str());
            return kExitInputError;
        }
#endif
        if (const auto error = dpi.load(o.dpiFiles); !error.empty()) {
            report.error("DPI-C: %s", error.c_str());
            return kExitInputError;
        }
        report.stage = previousStage;
    }
    const int precision = verified->design().timePrecision;
    kirimasim::kernel::Limits limits;
    if (!o.maxTime.empty()) {
        const auto ticks = kirimasim::sir::parseTimeTicks(o.maxTime, precision);
        if (!ticks) {
            report.error("--max-time=%s is too large for the time precision %s", o.maxTime.c_str(),
                         kirimasim::sir::timeExponentText(precision).c_str());
            return kExitInputError;
        }
        limits.maxTime = *ticks;
    }
    limits.maxZeroDelay = o.maxZeroDelay;
    limits.maxSlotEvents = o.maxSlotEvents;
    limits.maxSccIter = o.maxSccIter;
    limits.maxProcs = o.maxProcs;
    context.scheduler().setLimits(limits);
    context.setCollection(o.collection);
    kirimasim::vm::RunOptions run;
#ifdef KIRIMASIM_WITH_DPI
    kirimasim::driver::DpiCalls imports(dpi, o.uvmDpi);
    run.dpi = &imports;
#endif
    std::vector<kirimasim::vm::ProcessTierCounts> tierCounts;
    if (!o.tierReport.empty()) {
        tierCounts.resize(d.processes.size());
        run.tierCounts = tierCounts;
    }
    if (o.islands && table) run.islands = kirimasim::driver::islandMembers(d, *table, iterations);
    run.tierCheck = o.native.check;
    if (o.simThreads && !o.raceCount && o.raceRecord < 0) run.simThreads = o.simThreads;
    run.approximateTwoState = o.native.approximateTwoState;
    modules.bind(run);
    run.maxSteps = o.maxSteps;
    run.maxCallDepth = o.maxCallDepth;
    for (const std::string& a : o.plusargs)
        run.plusargs.push_back(a.substr(1));
    // The waveform's date, read here as the time of day is an outside
    // input (RUNTIME_ABI.md 9.3.8; WAVEFORM.md 3).
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
    char date[32] = "";
    if (gmtime_r(&now, &utc) != nullptr)
        std::strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S UTC", &utc);
    run.date = date;
    run.version = std::string("kirimasim ") + kirimasim::driver::kVersion;
    run.waveFile = o.waveFile;
    run.waveScopes = o.waveScopes;
    run.waveGlitches = o.waveGlitches;
    run.boundsCheck = o.boundsCheck;
    run.randomizeFailError = o.randomizeFailError;
#if KIRIMASIM_WITH_Z3
    // The solver of this run (RANDOMIZE_SPEC.md, the two-stage boundary).
    const auto solver = kirimasim::solver_adapter::makeSolver({});
    run.solver = solver.get();
#endif
    run.condX = o.condX;
    run.initValues = o.initValues;
    run.reportPulses = o.reportPulses;
    run.timingViolationsFail = o.timingViolationsFail;
    run.seed = o.seed;
    // SIGINT stops the run from here on; before, while compiling, it ends
    // kirimasim as the system does by default (SCHEDULER_SPEC.md 16.2).
    context.scheduler().setInterruptFlag(&interruptRequested);
    std::signal(SIGINT, kirimasimOnInterrupt);
    if (o.maxWallTime != 0)
        context.scheduler().setWallTimeLimit(o.maxWallTime, std::chrono::steady_clock::now());
    if (o.reportState) context.scheduler().recordIslandStates();
    namespace k = kirimasim::kernel;
    using kirimasim::driver::RaceFile;
    RaceFile trace(nullptr, std::fclose), input(nullptr, std::fclose);
    std::optional<kirimasim::driver::RaceTrace> recorder;
    std::optional<kirimasim::driver::RaceFiles> raceFiles;
    if ((!o.raceDirectory.empty()) != (o.raceRecord >= 0) || (o.raceCount && o.raceRecord >= 0) ||
        (o.racePipe && o.raceRecord < 0)) {
        report.remember("command_line", "inconsistent race replay options");
        return kExitInputError;
    }
    kirimasim::driver::RaceInput inputState;
    if (o.raceCount || o.raceRecord >= 0) {
        trace.reset(o.raceRecord >= 0 ? fdopen(dup(o.raceRecord), "wb") : std::tmpfile());
        if (o.raceCount) input.reset(std::tmpfile());
        if (!trace || (o.raceCount && !input)) {
            report.error("cannot open race recording");
            return kExitInputError;
        }
        raceFiles.emplace(o.raceDirectory);
        if (!raceFiles->error().empty()) {
            report.error("%s", raceFiles->error().c_str());
            return kExitInputError;
        }
        context.files().setPathResolver(&kirimasim::driver::RaceFiles::resolve, &*raceFiles);
        recorder.emplace(trace.get());
        context.scheduler().setRaceHook(recorder->hook());
        context.output().setRaceScheduler(&context.scheduler());
        if (input && !kirimasim::driver::snapshotInput(stdin, input.get(), inputState)) {
            report.error("cannot snapshot standard input for race exploration");
            return kExitInputError;
        }
        if (inputState.offset < 0) context.files().recordInput(input.get());
        if (o.racePipe) context.files().replayPipe(*o.racePipe);
        if (o.raceRecord >= 0) context.scheduler().setRaceOrder(o.raceSeed, o.raceNba);
    }
    if (!o.fusionReport.empty()) context.scheduler().enableFusionReport();
    report.stage = "simulation";
    report.precision = precision;
    kirimasim::driver::CoverageReader coverageReader(*verified);
    context.setCoverageFiles(&coverageReader);
    const auto result = kirimasim::vm::run(*verified, context, run);
    report.reason = result.reason;
    if (result.reason == k::EndReason::Internal) report.remember("internal", result.error);
    // --coverage, or else the name the design gave with $set_coverage_db_name
    // (ASSERTION_COVERAGE_SPEC, "Results of P5.5").
    const auto coverageFile =
        o.coverageFile.empty() ? context.coverage().database() : o.coverageFile;
    if (!coverageFile.empty()) {
        const auto error = kirimasim::driver::writeCoverage(
            coverageFile, o.coveragePaths, *verified, context.coverage(),
            context.scheduler().coverResults(), report);
        if (!error.empty()) {
            report.error("%s", error.c_str());
            report.coverageWriteFailed = true;
        }
    }
    if (!o.fusionReport.empty()) {
        const auto& scheduler = context.scheduler();
        bool first = true;
        std::ofstream stream(o.fusionReport);
        stream << "{\"schema\":1,\"regions\":[";
        for (const auto& [island, mask, counts] : scheduler.fusionRegions()) {
            if (!first) stream << ',';
            first = false;
            stream << "{\"id\":" << island << ",\"fused_calls\":" << counts.calls
                   << ",\"fused_member_evals\":" << counts.members
                   << ",\"direct_writes\":" << counts.writes
                   << ",\"observer_fallbacks\":" << counts.observerFallbacks
                   << ",\"nba_runs\":" << counts.nbaRuns << ",\"heap_pushes\":" << counts.heapPushes
                   << ",\"heap_pops\":" << counts.heapPops;
            if (counts.clockDomain)
                stream << ",\"edge_slots\":" << counts.edgeSlots
                       << ",\"single_entry_slots\":" << counts.singleEntrySlots
                       << ",\"edge_evals\":" << counts.edgeEvals
                       << ",\"single_entry_evals\":" << counts.singleEntryEvals;
            stream << ",\"fallbacks\":{\"scheduling\":" << counts.schedulingFallbacks
                   << ",\"observation\":" << counts.observerFallbacks;
            if (counts.clockDomain)
                stream << ",\"unsupported\":" << counts.unsupportedFallbacks
                       << ",\"capacity\":" << counts.capacityFallbacks;
            stream << "}}";
        }
        stream << "]}\n";
        stream.close();
        if (!stream) {
            report.error("cannot write fusion report %s", o.fusionReport.c_str());
            return kExitInputError;
        }
    }
    if (!o.tierReport.empty()) {
        std::ofstream stream(o.tierReport);
        if (stream)
            kirimasim::driver::writeTierReport(stream, d, table ? &*table : nullptr, modules,
                                               tierCounts);
        stream.close();
        if (!stream) {
            report.error("cannot write tier report %s", o.tierReport.c_str());
            return kExitInputError;
        }
    }
    if (recorder) {
        context.scheduler().raceEvent(k::RaceKind::End, static_cast<std::uint32_t>(result.reason),
                                      static_cast<std::uint32_t>(context.scheduler().level()));
        context.scheduler().setRaceHook({});
        context.output().setRaceScheduler(nullptr);
        inputState.ended = context.files().inputEnded();
        context.files().recordInput(nullptr);
        if (context.files().missingReplayInput()) {
            report.error("replay requires more input than the recorded pipe supplied");
            return kExitInternalError;
        }
        context.files().setPathResolver(nullptr, nullptr);
        if (!raceFiles || !raceFiles->error().empty()) {
            report.error("%s", raceFiles ? raceFiles->error().c_str() : "missing race files");
            return kExitInternalError;
        }
        if (!recorder->flush() ||
            (input && (std::ferror(input.get()) || std::fflush(input.get())))) {
            report.error("race recording failed");
            return kExitInputError;
        }
        if (o.raceCount && !kirimasim::driver::exploreRaces(
                               o.executable, o.original, d, trace.get(), input.get(), o.raceCount,
                               o.raceSeed, raceFiles->baseline().string(), inputState)) {
            report.error("race replay did not produce a complete trace");
            return kExitInternalError;
        }
    }
    context.output().flush();
    if (o.reportState) {
        const auto storage =
            kirimasim::analysis::stateStorageReport(*verified, !o.waveFile.empty());
        std::fputs(storage.c_str(), stderr);
        const auto counts = context.scheduler().islandStates();
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const auto& c = counts[i];
            const auto total = c.two + c.four;
            const auto fraction =
                total ? std::to_string(c.two) + "/" + std::to_string(total) : "n/a";
            std::fprintf(stderr, "state island %zu two=%llu four=%llu fraction=%s\n", i,
                         static_cast<unsigned long long>(c.two),
                         static_cast<unsigned long long>(c.four), fraction.c_str());
        }
    }
    const auto reason = result.reason;
    if (reason == kirimasim::kernel::EndReason::Internal) {
        std::fprintf(stderr, "kirimasim: internal error: %s\n", result.error.c_str());
    } else {
        if ((reason == kirimasim::kernel::EndReason::WallTimeLimit ||
             reason == kirimasim::kernel::EndReason::ResourceLimit) &&
            !context.scheduler().endNote().empty())
            std::fprintf(stderr, "kirimasim: error: %s\n", context.scheduler().endNote().c_str());
        else if (reason == kirimasim::kernel::EndReason::ResourceLimit &&
                 context.scheduler().memoryRanOut())
            std::fputs("kirimasim: error: the memory for the run ran out\n", stderr);
        else if (!context.scheduler().endNote().empty())
            std::fprintf(stderr, "kirimasim: error: time did not advance: %s\n",
                         context.scheduler().endNote().c_str());
        const bool silent = (reason == kirimasim::kernel::EndReason::Finish ||
                             reason == kirimasim::kernel::EndReason::Stop) &&
                            context.scheduler().level() == 0;
        if (!silent) {
            std::fprintf(stderr, "kirimasim: info: %s at %s\n",
                         kirimasim::kernel::endReasonName(reason),
                         kirimasim::sir::timeText(context.scheduler().time(), precision).c_str());
        }
        // $finish(2) and $stop(2): the statistics, the values of
        // --stats=json once the run has ended, then the memory and CPU
        // time (SYSTEM_TASKS.md 10.2).
        if (((reason == kirimasim::kernel::EndReason::Finish ||
              reason == kirimasim::kernel::EndReason::Stop) &&
             context.scheduler().level() == 2) ||
            context.scheduler().ignoredStopStatistics()) {
            std::fprintf(stderr, "kirimasim: info: statistics %s",
                         context.counters().toJson().c_str());
            printResourceUsage();
        }
    }
    if (reason == kirimasim::kernel::EndReason::TimeLimit && o.maxTimeOk) return kExitOk;
    if (reason == kirimasim::kernel::EndReason::Stop &&
        o.stopAction == kirimasim::kernel::StopAction::Error)
        return 1;
    return exitCode(reason);
}

int run(kirimasim::kernel::Context& context, const Options& o, RunResult& report,
        kirimasim::driver::DpiLibraries& dpi) {
    if (o.vpiDefault) context.vpi().setDefaultEdition(*o.vpiDefault);
    if (!jointStartup(o)) {
        if (const int code = startVpi(context, o, report); code != kExitOk) return code;
    }
    if (o.command == "inspect") return runInspect(context, o, report);
    context.output().setAutoFlush(o.autoFlush);
    if (o.allowSystem) context.files().allowCommands();
    kirimasim::driver::StopDialogue dialogue(stdin);
    context.scheduler().setStopAction(o.stopAction, &dialogue);
    int code = o.command == "parse"        ? runParse(context, o, report)
               : o.command == "lib-create" ? runLibCreate(context, o, report)
                                           : runDesign(context, o, report, dpi);
    if (o.statsJson) {
        // The JSON is the last line of stdout (PERFORMANCE.md 3.1).
        if (!context.output().atLineStart()) std::fputc('\n', stdout);
        std::fputs(context.counters().toJson().c_str(), stdout);
    }
    if (code == kExitOk && o.failOnError && context.reports().error != 0) code = 1;
    if (code == kExitOk && report.coverageWriteFailed) code = kExitInputError;
    if (const auto pending = context.scheduler().pendingPropertyAttempts()) {
        const auto message = std::to_string(pending) +
                             (pending == 1 ? " property attempt" : " property attempts") +
                             " still pending at end of simulation";
        const char* level = o.incomplete == IncompletePolicy::Fail   ? "error"
                            : o.incomplete == IncompletePolicy::Warn ? "warning"
                                                                     : "info";
        std::fprintf(stderr, "kirimasim: %s: %s\n", level, message.c_str());
        if (code == kExitOk && o.incomplete == IncompletePolicy::Fail) {
            report.remember("runtime", message);
            code = 1;
        }
    }
    // The count of the timing violations, once at the end (CLI.md 2.2,
    // --timing-violations).
    if (const auto violations = context.scheduler().timingViolations(); violations != 0) {
        const auto message = std::to_string(violations) +
                             (violations == 1 ? " timing violation" : " timing violations");
        std::fprintf(stderr, "kirimasim: %s: %s\n", o.timingViolationsFail ? "error" : "warning",
                     message.c_str());
        if (code == kExitOk && o.timingViolationsFail) {
            report.remember("runtime", message);
            code = 1;
        }
    }
    return code;
}

/// The stack of the thread that compiles and runs the design: calls nested
/// as deep as tier 1 allows by default (SCHEDULER_SPEC.md 16.2) need more
/// than a main thread has (RUNTIME_ABI.md 5).
constexpr std::size_t kStackBytes = std::size_t{512} << 20;

/// The stack for calls nested `depth` deep: kStackBytes for the default
/// and less, as compiling runs on the thread too, and in the default's
/// ratio above it (RUNTIME_ABI.md 5). 0 when that does not fit a size_t.
std::size_t stackBytes(std::uint64_t depth) {
    if (depth <= kirimasim::vm::kDefaultCallDepth) return kStackBytes;
    if (depth > SIZE_MAX / kStackBytes) return 0;
    return kStackBytes * static_cast<std::size_t>(depth) / kirimasim::vm::kDefaultCallDepth;
}

struct Job {
    const Options& options;
    RunResult& report;
    kirimasim::driver::DpiLibraries dpi;
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> log{nullptr, std::fclose};
    kirimasim::driver::WaveCapture wave;
    std::optional<kirimasim::kernel::Context> context;
    int code = kExitInternalError;
};

void runJob(Job& job) {
    try {
        // The CLI destinations (CLI.md 3, SYSTEM_TASKS.md 6.3).
        if (!job.options.logFile.empty()) {
            job.log.reset(std::fopen(job.options.logFile.c_str(), "wbx"));
            if (!job.log) {
                job.report.error("cannot create new log file '%s'", job.options.logFile.c_str());
                job.code = kExitInputError;
                return;
            }
        }
        job.context.emplace(kirimasim::kernel::OutputDestinations{stdout, stderr, job.log.get()},
                            stdin);
        if (!job.report.path.empty()) job.context->collectErrorPlaces();
        if (job.report.waveform)
            job.wave.attach(job.context->dump(), job.report.path, job.options.coverageFile,
                            job.options.logFile);
        job.code = run(*job.context, job.options, job.report, job.dpi);
        if (job.report.waveform) {
            const auto& dump = job.context->dump();
            if (auto digest = job.wave.publish(dump)) {
                job.report.waveform->path = dump.writtenPath();
                job.report.waveform->sha256 = std::move(*digest);
            }
        }
        if (job.log && !job.context->output().flushChecked()) {
            job.report.error("cannot flush output to '%s'", job.options.logFile.c_str());
            if (job.code == kExitOk) job.code = kExitInputError;
        }
    } catch (const std::bad_alloc&) {
        std::fputs("kirimasim: error: the memory for the run ran out\n", stderr);
        job.code = kExitResourceLimit;
        job.report.reason = kirimasim::kernel::EndReason::ResourceLimit;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "kirimasim: internal error: %s\n", e.what());
        job.report.remember("internal", e.what());
        job.report.reason = kirimasim::kernel::EndReason::Internal;
    } catch (...) {
        std::fputs("kirimasim: internal error: unknown exception\n", stderr);
        job.report.remember("internal", "unknown exception");
        job.report.reason = kirimasim::kernel::EndReason::Internal;
    }
}

}  // namespace

int main(int argc, char** argv) try {
    Options options;
    RunResult report;
    if (const int code = parseArgs(argc, argv, options, report); code >= 0)
        return report.finish(code, options.original, options.seed);
    const auto depth = options.maxCallDepth;
    const auto stack = stackBytes(depth);
    Job job{options, report};
    pthread_attr_t attr;
    pthread_t thread;
    const bool initialized = stack != 0 && pthread_attr_init(&attr) == 0;
    const bool started = initialized && pthread_attr_setstacksize(&attr, stack) == 0 &&
                         pthread_create(
                             &thread, &attr,
                             [](void* j) -> void* {
                                 runJob(*static_cast<Job*>(j));
                                 return nullptr;
                             },
                             &job) == 0;
    if (initialized) pthread_attr_destroy(&attr);
    if (!started) {
        if (depth != kirimasim::vm::kDefaultCallDepth)
            report.error(
                "--max-call-depth=%llu needs a larger stack than the system gives a thread",
                static_cast<unsigned long long>(depth));
        else
            report.error("the system gives no thread a stack of %zu MiB for the run", stack >> 20);
        return report.finish(kExitInputError, options.original, options.seed);
    }
    pthread_join(thread, nullptr);
#if KIRIMASIM_WITH_Z3
    // The run's Solver and every problem ended with the thread.
    kirimasim::solver_adapter::releaseProcessMemory();
#endif
    return report.finish(job.code, options.original, options.seed,
                         job.context ? &*job.context : nullptr);
} catch (const std::bad_alloc&) {
    std::fputs("kirimasim: error: the memory for the run ran out\n", stderr);
    return kExitResourceLimit;
} catch (const std::exception& e) {
    std::fprintf(stderr, "kirimasim: internal error: %s\n", e.what());
    return kExitInternalError;
} catch (...) {
    std::fputs("kirimasim: internal error: unknown exception\n", stderr);
    return kExitInternalError;
}
