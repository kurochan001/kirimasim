#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Fails if src/ uses something banned (CLAUDE.md).

Banned in src/kernel/ and src/vm/: std::shared_ptr, dynamic_cast,
std::function, typeid. Shared ownership is banned in every spelling:
shared_ptr, weak_ptr, make_shared, allocate_shared,
enable_shared_from_this and the pointer casts, with or without std::
(after a using declaration); so is function<...> without std::.

Banned in all of src/ but src/driver/ (RUNTIME_ABI.md 9.3): outside inputs
(9.3.8: environment variables, the locale, the time of day, random seeds
from outside, the process ID), ending the process (9.3.9: exit, _Exit,
quick_exit, atexit), and writing to the process's standard output or
standard error (9.3.10: stdout, stderr, std::cout, printf and the like).
Banned in all of src/ (9.3.9): abort, std::terminate, assert and
__builtin_trap. So is x.reserve(x.size() + n), which moves the whole list
each time that it is called (#396): the kernel and the VM have
reserveMore(x, n), and a plain push_back needs nothing.

Banned in all of src/ (the simulator must know nothing of test suites):
pass/fail strings such as "TEST PASSED", the names of test metadata
(should_fail, expected_stdout and the like), and string literals that pick
out files or libraries by name: "-fail.sv", "/uvm/", "/testbenches/", or a
UVM class or package name ("uvm_...").

A line may carry
    // kirimasim: banned-ok <reason>
(or have it on the line just above) where something of the two lists above
is needed for another purpose; reviews look at every waiver.

In all of src/, std::unordered_map and std::unordered_set (and the
multimap and multiset) are allowed only when the same line or the line
just above carries a comment of the form
    // kirimasim: unordered-ok <reason>
(their iteration order is unspecified, so they must not affect results:
not the kernel's, and not the SIR that front makes).

Banned in every C++ file of src/, tests/ and tools/ (README.md, "Building"):
the parts of C++23's library that the oldest supported compilers do not
have, as only CI builds with those: libstdc++ 13 has no append_range and
the like, std::from_range, ranges::to, flat_map, <print>, <generator>,
<mdspan>, out_ptr or start_lifetime_as, and libc++ 18 no
move_only_function, <stacktrace>, <spanstream>, most of the views of C++23
or ranges::find_last, fold_left and iota (the status pages of both
libraries, read on 2026-12-25). banned-ok waives this too.

Banned in every C file of tests/ and examples/, which tests compile as C11
(-std=c11): a call of a function of the C library without its header, and one
of a function that C11 does not have, such as strdup, without a feature macro
(#define _POSIX_C_SOURCE ... or _GNU_SOURCE). The headers of macOS declare
more than those of Linux.

Violations are printed as file:line. Comments are not ignored: write the
names differently in prose (for example, "shared pointer").
"""

import argparse
import re
import sys
from pathlib import Path

DIRS = ("src/kernel", "src/vm")
# .def: the X-macro tables (ops.def, records.def, systasks.def) are compiled into
# every library that includes them.
SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx", ".inc", ".ipp", ".def"}

BANNED = [
    (re.compile(r"\b(?:shared_ptr|weak_ptr|make_shared|allocate_shared|enable_shared_from_this"
                r"|(?:static|dynamic|const|reinterpret)_pointer_cast)\b"),
     "shared ownership (std::shared_ptr and its family)"),
    (re.compile(r"\bdynamic_cast\b"), "dynamic_cast"),
    (re.compile(r"\bstd\s*::\s*function\b|(?<![\w:])function\s*<"), "std::function"),
    (re.compile(r"\btypeid\b"), "typeid"),
]
# RUNTIME_ABI.md 9.3, checked in all of src/ but src/driver/.
OUTSIDE_DRIVER = [
    (re.compile(r"\b(?:secure_)?getenv\b|\b(?:setenv|putenv|unsetenv|clearenv)\b|\benviron\b"),
     "an environment variable (RUNTIME_ABI.md 9.3.8)"),
    (re.compile(r"\bsetlocale\b|\bstd\s*::\s*locale\b|\blocaleconv\b|\bimbue\s*\("),
     "the locale (RUNTIME_ABI.md 9.3.8)"),
    (re.compile(r"\b(?:system|high_resolution|utc|tai|gps|file)_clock\b"
                r"|\b(?:gettimeofday|clock_gettime|timespec_get|localtime(?:_r)?|gmtime(?:_r)?"
                r"|asctime|ctime|strftime)\b|\bstd\s*::\s*time\s*\(|(?<![\w.>]):\s*:\s*time\s*\("),
     "the time of day (RUNTIME_ABI.md 9.3.8)"),
    (re.compile(r"\brandom_device\b|\bgetrandom\b|\barc4random\w*|\b[dlm]rand48\b|\bsrand\w*\s*\("
                r"|(?<![\w.>])(?:std\s*::\s*)?rand\s*\(|\bgetpid\b"),
     "a random seed from outside (RUNTIME_ABI.md 9.3.8, 9.5)"),
    (re.compile(r"(?<![\w.>])(?:std\s*::\s*)?(?:exit|_Exit|quick_exit|atexit|at_quick_exit)\s*\("),
     "ending the process (RUNTIME_ABI.md 9.3.9)"),
    (re.compile(r"\bstd(?:out|err)\b|\bstd\s*::\s*w?c(?:out|err|log)\b"
                r"|(?<!\w)(?:std\s*::\s*)?(?:v?printf|puts|putchar|perror)\s*\("
                r"|\bstd\s*::\s*print(?:ln)?\s*\("),
     "the process's standard output or standard error (RUNTIME_ABI.md 9.3.10)"),
]
# RUNTIME_ABI.md 9.3.9, checked in all of src/.
EVERYWHERE = [
    (re.compile(r"(?<![\w.>])(?:std\s*::\s*)?abort\s*\(|\bstd\s*::\s*terminate\b|\bassert\s*\("
                r"|<c?assert(?:\.h)?>|\b__builtin_trap\b"),
     "abort, std::terminate or assert (RUNTIME_ABI.md 9.3.9)"),
    (re.compile(r"([\w.\->\[\]]*\w[\])]*)(?:\.|->)reserve\(\s*\1(?:\.|->)size\(\)\s*\+(?!\s*std::max)"),
     "room for just the entries that come next (kernel/entry_list.h, reserveMore)"),
]
# Test-suite knowledge, checked in all of src/.
SUITE_KNOWLEDGE = [
    (re.compile(r"TEST[ _](?:PASS|FAIL)", re.IGNORECASE), "a pass/fail string"),
    (re.compile(r"\bshould_fail|\bexpected_(?:stdout|stderr|exit|error)\b"),
     "test metadata"),
    (re.compile(r'"[^"\n]*(?:-fail\.sv|/uvm/|/testbenches/)[^"\n]*"'),
     "a file name or path test"),
    (re.compile(r'"uvm_[A-Za-z0-9_]*'), "a UVM name"),
]
# The provider of --uvm-dpi (CLI.md 2.2, approved 2026-12-04) implements the C
# entry points that UVM's own DPI-C imports name, so these files may spell
# those names; no other file may.
UVM_PROVIDER = {"src/driver/uvm_dpi.cpp", "src/driver/uvm_hdl.cpp"}
# What the oldest supported compilers lack, checked in all C++ files.
NEW_LIBRARY = [
    (re.compile(r"(?:\.|->)\s*(?:append|prepend|insert|assign|push|replace_with)_range"
                r"(?:_after)?\s*\("
                r"|\bfrom_range\b|\branges\s*::\s*(?:to\s*[<(]|(?:starts|ends)_with\b)"
                r"|\bflat_(?:multi)?(?:map|set)\b|\bstd\s*::\s*(?:print(?:ln)?\s*\(|generator\b"
                r"|mdspan\b|(?:in)?out_ptr\b|start_lifetime_as)"
                r"|<(?:print|generator|mdspan|flat_map|flat_set)>"),
     "libstdc++ 13"),
    # Its argument has no type to be deduced from before P2505's default.
    (re.compile(r"(?:\.|->)\s*value_or\s*\(\s*\{"), "libstdc++ 14"),
    (re.compile(r"\bmove_only_function\b|<(?:stacktrace|spanstream)>"
                r"|\bviews\s*::\s*(?:zip|zip_transform|adjacent|adjacent_transform|pairwise"
                r"|pairwise_transform|enumerate|slide|chunk|stride|join_with|cartesian_product"
                r"|as_const)\b"
                r"|\branges\s*::\s*(?:find_last(?:_if(?:_not)?)?|fold_\w+|iota"
                r"|shift_(?:left|right))\b"),
     "libc++ 18"),
]
LIBRARY_DIRS = ("src", "tests", "tools")
# The headers that declare the functions of C11 that tests use.
C_HEADERS = {
    "stdio.h": "fclose fflush fgets fopen fprintf fputs fread fscanf fseek ftell fwrite printf "
               "putchar puts remove rename snprintf sprintf sscanf tmpfile vfprintf vprintf "
               "vsnprintf vsprintf",
    "stdlib.h": "_Exit abort abs atexit atof atoi atol atoll bsearch calloc div exit free getenv "
                "labs llabs malloc qsort rand realloc srand strtod strtof strtol strtoll strtoul "
                "strtoull system",
    "string.h": "memchr memcmp memcpy memmove memset strcat strchr strcmp strcpy strcspn strerror "
                "strlen strncat strncmp strncpy strpbrk strrchr strspn strstr strtok",
    "ctype.h": "isalnum isalpha isdigit isprint isspace isupper islower isxdigit tolower toupper",
    "math.h": "ceil cos exp fabs floor fmod isinf isnan ldexp log nextafter pow round signbit sin "
              "sqrt trunc",
    "assert.h": "assert",
}
C_HEADER_OF = {name: header for header, names in C_HEADERS.items() for name in names.split()}
C_CALL = re.compile(r"(?<![\w.>])([A-Za-z_]\w*)\s*\(")
POSIX_CALLS = set("asprintf fdopen fileno fmemopen getline gmtime_r lrand48 localtime_r mkstemp "
                  "nanosleep open_memstream pclose popen random setenv sleep srandom stpcpy "
                  "strcasecmp strdup strncasecmp strndup strnlen strsep strtok_r unsetenv usleep "
                  "vasprintf".split())
C_FEATURES = re.compile(r"^\s*#\s*define\s+_(?:POSIX_C|XOPEN|GNU|DEFAULT|DARWIN_C)_SOURCE\b",
                        re.MULTILINE)
C_IGNORED = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"", re.DOTALL)
C_INCLUDE = re.compile(r"^\s*#\s*include\s*(?:<([^>\n]+)>|\"([^\"\n]+)\")", re.MULTILINE)
C_DIRS = ("tests", "examples")
SUITE_WAIVER = re.compile(r"//\s*kirimasim:\s*banned-ok\s+\S")
# Spelled with std::, through another name of the namespace or after a
# using-directive: the name of the container is enough.
UNORDERED = re.compile(r"\bunordered_(?:multi)?(?:map|set)\b")
WAIVER = re.compile(r"//\s*kirimasim:\s*unordered-ok\s+\S")
INCLUDE = re.compile(r"\s*#\s*include\b")


def check_all_src(path: Path, display: str) -> list[str]:
    """Test-suite knowledge and RUNTIME_ABI.md 9.3, which have the waiver."""
    patterns = SUITE_KNOWLEDGE + EVERYWHERE
    if display in UVM_PROVIDER:
        patterns = [p for p in patterns if p[1] != "a UVM name"]
    if not display.startswith("src/driver/"):
        patterns = patterns + OUTSIDE_DRIVER
    errors = []
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    for i, line in enumerate(lines):
        prev = lines[i - 1] if i > 0 else ""
        # banned-ok waives the patterns only; an unordered container has
        # its own waiver.
        if not (SUITE_WAIVER.search(line) or SUITE_WAIVER.search(prev)):
            for pattern, what in patterns:
                if pattern.search(line):
                    errors.append(f"{display}:{i + 1}: banned in src/: {what}")
        if UNORDERED.search(line) and not INCLUDE.match(line):
            if not (WAIVER.search(line) or WAIVER.search(prev)):
                errors.append(
                    f"{display}:{i + 1}: unordered container without "
                    "'// kirimasim: unordered-ok <reason>'")
    return errors


def check_file(path: Path, display: str) -> list[str]:
    errors = []
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    for i, line in enumerate(lines):
        for pattern, what in BANNED:
            if pattern.search(line):
                errors.append(f"{display}:{i + 1}: banned: {what}")
    return errors


# A class with its body, up to the brace in the column where it begins.
CLASS_BODY = re.compile(r"^( *)(?:struct|class) (\w+)[^;{\n]*\{\n(.*?)^\1\};", re.M | re.S)


def check_library(path: Path, display: str) -> list[str]:
    """The library features that the oldest supported compilers lack."""
    errors = []
    text = path.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()
    # libc++ 18 looks into the element type of a span to declare the copy
    # constructor of the class around it, so that one must be defined later.
    for found in CLASS_BODY.finditer(text):
        name, body = found[2], found[3]
        if (re.search(rf"\bspan<(?:const )?{name}>\s+\w+\s*(?:=[^;]*)?;", body)
                and not re.search(rf"\b{name}\(const {name}&\)", body)):
            errors.append(f"{display}:{text.count(chr(10), 0, found.start()) + 1}: {name} holds a "
                          "span of itself: define its copy and move operations after the class, "
                          "as libc++ 18 needs, which kirimasim supports")
    for i, line in enumerate(lines):
        if SUITE_WAIVER.search(line) or (i > 0 and SUITE_WAIVER.search(lines[i - 1])):
            continue
        for pattern, library in NEW_LIBRARY:
            if found := pattern.search(line):
                errors.append(f"{display}:{i + 1}: {found[0].strip(' .->(<')} is not in {library}, "
                              "which kirimasim supports")
    return errors


def included(path: Path, seen: set[Path]) -> set[str]:
    """The headers of the C library that a C file includes, itself or through
    the headers beside it."""
    found = set()
    seen.add(path)
    for system, own in C_INCLUDE.findall(path.read_text(encoding="utf-8", errors="replace")):
        beside = path.parent / own if own else None
        if system:
            found.add(system)
        elif beside and beside.is_file() and beside not in seen:
            found |= included(beside, seen)
    return found


def check_c(path: Path, display: str) -> list[str]:
    """Functions of the C library that strict headers would not declare."""
    source = path.read_text(encoding="utf-8", errors="replace")
    headers = included(path, set())
    features = C_FEATURES.search(source)
    # Comments and strings keep their lines.
    code = C_IGNORED.sub(lambda found: "\n" * found[0].count("\n"), source)
    errors = []
    for i, line in enumerate(code.splitlines()):
        for name in C_CALL.findall(line):
            header = C_HEADER_OF.get(name)
            if header and header not in headers:
                errors.append(f"{display}:{i + 1}: {name} without #include <{header}>")
            elif name in POSIX_CALLS and not features:
                errors.append(f"{display}:{i + 1}: {name} is not in C11")
    return errors


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent,
                    help="repository root (default: parent of tools/)")
    args = ap.parse_args()

    errors = []
    checked = 0
    for d in DIRS:
        base = args.root / d
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.is_file() and path.suffix in SUFFIXES:
                checked += 1
                errors += check_file(path, path.relative_to(args.root).as_posix())

    src = args.root / "src"
    if src.is_dir():
        for path in sorted(src.rglob("*")):
            if path.is_file() and path.suffix in SUFFIXES:
                errors += check_all_src(path, path.relative_to(args.root).as_posix())

    for d in LIBRARY_DIRS:
        for path in sorted((args.root / d).rglob("*")):
            if path.suffix in SUFFIXES and path.is_file():
                errors += check_library(path, path.relative_to(args.root).as_posix())

    for d in C_DIRS:
        for path in sorted((args.root / d).rglob("*.c")):
            errors += check_c(path, path.relative_to(args.root).as_posix())

    for e in errors:
        print(e, file=sys.stderr)
    if errors:
        print(f"check_banned: {len(errors)} violation(s)", file=sys.stderr)
        return 1
    print(f"check_banned: {checked} file(s) clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())
