#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check reflected scope links and independently owned VPI iterators."""

import argparse
from pathlib import Path
import subprocess
import tempfile

from run_vpi_tests import ROOT, build_plugin


def design(depth, children):
    leaf = "module leaf; logic flag; real gain; integer count; wire bus; endmodule"
    lines = [leaf, "module top;", "  logic flag; integer count; real gain;",
             "  reg [3:0] mem[2:3]; wire bus; wire [1:0] lanes[0:1];"]
    for i in range(children):
        lines.append(f"  leaf child{i}();")
    for i in range(depth):
        lines.append(f"  if (1) begin : g{i}")
        lines.append("    leaf member(); logic local_flag;")
    lines.extend(["  end"] * depth)
    return "\n".join([*lines, "endmodule", ""])


def expected(depth, children):
    # Compare a multiset. The traversal order within one design is separately
    # checked across source and saved SIR and the two execution tiers.
    # The compilation unit is an instance too, here with nothing declared (3.12.1).
    lines = ["module top", "net top.bus", "module $unit::"]
    for var in ("flag", "count", "gain", "mem"):
        lines.extend(["variable top." + var, "owner top"])
    modules = ["top.child" + str(i) for i in range(children)]
    path = "top"
    for i in range(depth):
        path += ".g" + str(i)
        lines.extend(["generate " + path, "variable " + path + ".local_flag", "owner top"])
        modules.append(path + ".member")
    for name in modules:
        lines.extend(["module " + name, "net " + name + ".bus"])
        for var in ("flag", "gain", "count"):
            lines.extend(["variable " + name + "." + var, "owner " + name])
    return sorted(lines)


def header_probe(cc, cxx, root):
    for name, compiler, standard, suffix in (("C", cc, "c11", ".c"), ("C++", cxx, "c++20", ".cpp")):
        for reverse in (False, True):
            headers = ["vpi_user.h", "sv_vpi_user.h", "kirimasim_vpi_user.h"]
            if reverse:
                headers.reverse()
            check = "_Static_assert" if name == "C" else "static_assert"
            path = root / ("headers" + suffix)
            path.write_text("".join(f"#include <{h}>\n" for h in headers) +
                            f'{check}(vpiLogicVar == vpiReg && vpiLogicNet == vpiNet, "aliases");\n' +
                            f'{check}(vpiInstance == 745 && vpiVariables == 100, "relations");\n' +
                            f'{check}(cbKirimasimAssertionAntecedent == 100001, "extension");\n' +
                            "PLI_INT32 (*release_probe)(vpiHandle) = vpi_release_handle;\n")
            subprocess.run([compiler, "-std=" + standard, "-Wall", "-Wextra", "-Werror",
                            "-fsyntax-only", "-I" + str(ROOT / "src/kernel/include"), path], check=True)


def linkage_probe(cc, cxx):
    """K.2. Check that each qualifier reaches its declaration in either header order."""
    # Each sentinel must be declared by expanding a macro inside the header.
    qualifiers = """
#define CUSTOM_QUALIFIERS
#define PLI_EXTERN extern int api_storage;
#define PLI_DLLISPEC extern int api_import;
#define PLI_VEXTERN extern int startup_storage; extern
#define PLI_DLLESPEC int startup_export; extern
"""
    prototypes = """
#define PLI_PROTOTYPES
#define XXTERN extern int prefix;
#define EETERN extern
#define PROTO_PARAMS(args) args; extern int suffix
"""
    checks = """
#if defined(PLI_EXTERN) || defined(PLI_VEXTERN) || defined(PLI_PROTOTYPES) || defined(PROTO_PARAMS)
#error leaked prototype helpers
#endif
#if defined(XXTERN) || defined(EETERN)
#error leaked linkage helpers
#endif
#if !defined(CUSTOM_QUALIFIERS) && (defined(_MSC_VER) || defined(__MINGW32__) || defined(__CYGWIN__))
#if defined(PLI_DLLISPEC) || defined(PLI_DLLESPEC)
#error leaked platform defaults
#endif
#elif !defined(PLI_DLLISPEC) || !defined(PLI_DLLESPEC)
#error missing DLL qualifiers
#endif
void (**startup_array)(void) = vlog_startup_routines;
void (*vlog_startup_routines[])(void) = {0};
PLI_INT32 (*get_property)(PLI_INT32, vpiHandle) = vpi_get;
"""
    cases = [
        ("", ()),
        (qualifiers, ("api_storage", "api_import", "startup_storage", "startup_export")),
        (prototypes, ("prefix", "suffix")),
        (qualifiers + prototypes, ("prefix", "suffix", "startup_storage", "startup_export")),
    ]
    for compiler, lang, std in ((cc, "c", "c11"), (cxx, "c++", "c++20")):
        command = [compiler, "-x", lang, "-std=" + std, "-Wall", "-Wextra", "-Werror",
                   "-fsyntax-only", "-I", ROOT / "src/kernel/include", "-"]
        # The host looks up the symbol in each plugin. Its own namespace
        # must not declare a process-wide array with that name.
        host = """#include <kirimasim/kernel/vpi_host.h>
#ifdef KIRIMASIM_VPI_HOST
#error leaked host selection
#endif
typedef void (*vlog_startup_routines)(void);
PLI_INT32 (*get_property)(PLI_INT32, vpiHandle) = vpi_get;
"""
        subprocess.run(command, input=host, text=True, check=True)
        for first, second in (("vpi_user", "sv_vpi_user"), ("sv_vpi_user", "vpi_user")):
            headers = f"#include <{first}.h>\n#include <{second}.h>\n"
            for prefix, sentinels in cases:
                source = prefix + headers + checks
                source += "".join(f"int *seen_{s} = &{s};\n" for s in sentinels)
                subprocess.run(command, input=source, text=True, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--cxx", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim vpi scopes ") as tmp:
        root = Path(tmp)
        exe = args.kirimasim.resolve()
        lib = root / "scopes.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/scope_traversal.c", lib)
        header_probe(args.cc, args.cxx, root)
        linkage_probe(args.cc, args.cxx)
        hidden = root / "hidden.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/scope_traversal.c", hidden,
                     ("-fvisibility=hidden", '-DPLI_DLLESPEC=__attribute__((visibility("default")))'))

        def run(*command, plugin=lib):
            r = subprocess.run([exe, "--vpi=" + str(plugin), "--cache-dir=" + str(root / "cache"),
                                *map(str, command)], cwd=root, capture_output=True, text=True, timeout=40)
            assert r.returncode == 0, (command, r.stdout, r.stderr)
            return r.stdout

        for depth, children in ((0, 0), (0, 3), (1, 1), (2, 0), (3, 3)):
            sv = root / "top.sv"
            sv.write_text(design(depth, children))
            sir = root / "top.sir"
            sir.write_text(run("--dump-sir=1", "--top=top", sv))
            saved = "--load-sir=" + str(sir)
            assert run("--dump-sir=1", saved) == sir.read_text()
            baseline = run("--tier=vm", "--top=top", sv)
            assert sorted(baseline.splitlines()) == expected(depth, children), (depth, children, baseline)
            assert run("--tier=vm", "--top=top", sv, plugin=hidden) == baseline
            for tier in ("vm", "native"):
                assert run("--tier=" + tier, "--top=top", sv) == baseline
                assert run("--tier=" + tier, saved) == baseline
    print("VPI scope traversal passed for five hierarchies")


if __name__ == "__main__":
    main()
