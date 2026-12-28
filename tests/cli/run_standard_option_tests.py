#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""--isystem, the place of the files that `include <file> finds (IEEE 1800-2023 22.4), and
--keywords, the set of keywords that a file has without `begin_keywords (22.14). CLI.md 2.1."""
import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import tempfile

# A keyword that each version adds (Tables 22-1 to 22-8), and the versions in their order.
VERSIONS = ["1364-1995", "1364-2001-noconfig", "1364-2001", "1364-2005", "1800-2005", "1800-2009",
            "1800-2012", "1800-2017", "1800-2023"]
ADDED = {"generate": "1364-2001-noconfig", "config": "1364-2001", "uwire": "1364-2005",
         "logic": "1800-2005", "checker": "1800-2009", "nettype": "1800-2012"}
USE = 'module {top};\n  wire {word} = 1\'b1;\n  initial #1 $display("{word}=%b", {word});\nendmodule\n'


class Case:
    """A directory of files, a command line, and what it gives: the output, or (exit code, the
    texts that standard error has)."""

    def __init__(self, name, files, words, want):
        self.name, self.files, self.words, self.want = name, files, words, want

    def check(self, exe, root):
        work = root / self.name
        for name, text in self.files.items():
            path = work / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        words = [w.replace("@", str(work)) for w in self.words]
        p = subprocess.run([exe, *words], cwd=work, capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, timeout=120, check=False)
        if isinstance(self.want, str):
            good = p.returncode == 0 and p.stdout == self.want and "warning:" not in p.stderr
        else:
            code, texts = self.want
            good = p.returncode == code and p.stdout == "" and all(t in p.stderr for t in texts)
        return "" if good else f"{self.name}: {p.returncode}, expected {self.want!r}\n{p.stdout}{p.stderr}"


def includes():
    """The same relative name in the working directory, in a directory of -I and in two of
    --isystem: a quoted name never searches the last two, one in angle brackets only them."""
    top = ('`include "m/v.svh"\nmodule top;\n  int q = `V;\n`undef V\n`include <m/v.svh>\n'
           '  int s = `V;\n  initial $display("%0d %0d", q, s);\nendmodule\n')
    quoted = 'module top;\n`include "m/v.svh"\n  initial $display("%0d", `V);\nendmodule\n'
    angle = 'module top;\n`include <m/v.svh>\n  initial $display("%0d", `V);\nendmodule\n'
    files = {f"{d}m/v.svh": f"`define V {n}\n" for n, d in enumerate(("", "user/", "one/", "two/"), 1)}
    missing = (2, ["'m/v.svh'"])
    yield Case("both", {**files, "t.sv": top}, ["--isystem=one", "t.sv"], "1 3\n")
    yield Case("both_apart", {**files, "t.sv": top}, ["--isystem", "one", "t.sv"], "1 3\n")
    yield Case("absolute", {**files, "t.sv": top}, ["--isystem=@/two", "t.sv"], "1 4\n")
    yield Case("first_wins", {**files, "t.sv": top},
               ["--isystem=two", "--isystem=one", "-Iuser", "t.sv"], "1 4\n")
    yield Case("next_directory", {**files, "t.sv": angle, "empty/x": ""},
               ["--isystem=empty", "--isystem=one", "t.sv"], "3\n")
    yield Case("angle_leaves_out_others", {**files, "t.sv": angle}, ["-Iuser", "t.sv"], missing)
    without = {name: text for name, text in files.items() if name != "m/v.svh"}
    yield Case("quoted_searches_user", {**without, "t.sv": quoted},
               ["--isystem=one", "-Iuser", "t.sv"], "2\n")
    yield Case("quoted_leaves_out_standard", {**without, "t.sv": quoted}, ["--isystem=one", "t.sv"],
               missing)
    yield Case("parse", {**files, "t.sv": top}, ["parse", "--isystem=one", "t.sv"], "")
    for words in (["--isystem=", "t.sv"], ["t.sv", "--isystem"]):
        yield Case(f"no_value_{len(words[0])}", {"t.sv": top}, words, (2, ["--isystem needs a"]))


def quoted_places():
    """A quoted name is found in the working directory, then in those of +incdir+ and -I in their
    order, and last beside the file that includes it: every choice of the places that have it."""
    text = '`include "m/v.svh"\nmodule top;\n  initial $display("%0d", `V);\nendmodule\n'
    places = ("", "one/", "two/", "src/")
    words = ["+incdir+one", "-Itwo", "src/t.sv"]
    for chosen in range(1 << len(places)):
        having = [n for n in range(len(places)) if chosen >> n & 1]
        files = {f"{places[n]}m/v.svh": f"`define V {n}\n" for n in having}
        want = f"{having[0]}\n" if having else (2, ["src/t.sv:1:10: error: 'm/v.svh'"])
        yield Case(f"quoted_{chosen:04b}", {**files, "src/t.sv": text, "one/x": "", "two/x": ""},
                   words, want)
    # Beside the including file, itself an included one, and not beside the first.
    nested = {"src/t.sv": text, "one/m/v.svh": '`include "w.svh"\n', "src/w.svh": "`define V 7\n"}
    yield Case("quoted_beside", {**nested, "one/m/w.svh": "`define V 6\n"}, words[:1] + words[2:],
               "6\n")
    yield Case("quoted_beside_the_first", nested, words[:1] + words[2:],
               (2, ["one/m/v.svh:1:10: error: 'w.svh'"]))
    # An included file goes by its path from the working directory.
    yield Case("quoted_name", {"src/t.sv": text, "m/v.svh": "`define V none\n"}, ["src/t.sv"],
               (2, ["\nm/v.svh:1:11: note: expanded from macro 'V'"]))


def keyword_sets():
    """Each version by a word that a version adds: a name before that version."""
    for version in VERSIONS:
        for word, since in ADDED.items():
            name = f"{version}_{word}"
            text = USE.format(top="top", word=word)
            reserved = VERSIONS.index(version) >= VERSIONS.index(since)
            yield Case(name, {"t.sv": text}, [f"--keywords={version}", "t.sv"],
                       (2, ["t.sv:2:"]) if reserved else f"{word}=1\n")
    yield Case("default_set", {"t.sv": USE.format(top="top", word="bit")}, ["t.sv"], (2, ["t.sv:2:"]))


def keyword_files():
    """Some files only, by patterns."""
    old, new = USE.format(top="low", word="bit"), 'module top;\n  low u();\n  bit b;\nendmodule\n'
    files = {"rtl/low.v": old, "tb/top.sv": new}
    both, printed = ["rtl/low.v", "tb/top.sv", "--top=top"], "bit=1\n"
    refused = (2, ["rtl/low.v:2:"])
    for name, value, want in (
            ("name", "*.v", printed), ("path", "rtl/*.v", printed), ("whole_path", "rtl/low.v", printed),
            ("absolute_path", "@/rtl/*.v", printed), ("any_directory", "...*.v", printed),
            ("below", "rtl/...", printed), ("dots", "./tb/../rtl/*.v", printed),
            ("several", "x.sv,*.v", printed), ("other_name", "*.vh", refused),
            ("other_directory", "tb/*.v", refused), ("letter", "?ow.v", printed)):
        yield Case(f"files_{name}", files, [f"--keywords=1364-2005+{value}", *both], want)
    yield Case("files_all", files, ["--keywords=1364-2005", *both], (2, ["tb/top.sv:3:"]))
    yield Case("files_first_option_wins", files,
               ["--keywords=1800-2023+*.sv", "--keywords=1364-2005", *both], printed)
    yield Case("files_library", {"lib/low.v": old, "top.sv": new},
               ["--keywords=1364-2005+*.v", "-ylib", "+libext+.v", "top.sv"], printed)
    # An included file has the set of its own name, and the rest of the file that includes it
    # has its own again.
    yield Case("files_include", {"t.v": 'module top;\n  wire bit = 1;\n`include "b.svh"\n  wire logic = 0;\n'
                                 '  initial #1 $display("%b %b %b", bit, logic, l);\nendmodule\n',
                                 "b.svh": "  logic l = 1;\n"},
               ["--keywords=1364-2005+*.v", "t.v"], "1 0 1\n")
    # `begin_keywords goes before the option, up to its `end_keywords.
    text = ('`begin_keywords "1800-2023"\nmodule low;\n  logic l = 1;\n  initial #1 $display("%b", l);\n'
            'endmodule\n`end_keywords\nmodule top;\n  wire logic = 1;\n  low u();\nendmodule\n')
    yield Case("directive", {"t.v": text}, ["--keywords=1364-2005", "t.v"], "1\n")
    yield Case("keywords_parse", files, ["parse", "--keywords=1364-2005+*.v", *both], "")
    yield Case("unknown_version", files, ["--keywords=1364-2025", *both], (2, ["1364-2025"]))
    for number, value in enumerate(("", "+*.v", "1364-2005+", "1364-2005+*.v,")):
        yield Case(f"no_keywords_{number}", files, [f"--keywords={value}", *both],
                   (2, ["needs a version, and file patterns after a '+'"]))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", required=True)
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    cases = [*includes(), *quoted_places(), *keyword_sets(), *keyword_files()]
    names = [c.name for c in cases]
    assert len(set(names)) == len(names)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            failures = [w for w in pool.map(lambda c: c.check(exe, root), cases) if w]
    print(f"standard options: {len(cases)} cases, {len(failures)} failures")
    print("\n".join(failures[:20]))
    return bool(failures)


if __name__ == "__main__":
    raise SystemExit(main())
