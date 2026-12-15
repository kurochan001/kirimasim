#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate string literals with an x or z digit after a numeric escape (5.9.1, #82).

5.9.1 (Table 5-1) gives the escapes \\ddd, one to three octal digits, and
\\xdd, one or two hexadecimal digits, and says that a short escape shall not
be followed by a character that could be one of its digits. The octal and
hexadecimal digits include x, X, z, Z and ? (Syntax 5-2), so "\\x4z" and
"\\12?" are illegal. slang ee345d42 accepted them, ending the escape before
the x or z digit; the pinned slang patch for #82 rejects them.

Axes: the escape (one hexadecimal digit; one and two octal digits); the
digit after it (x, X, z, Z, ?); the place of the literal (an assignment, a
$display format, a localparam, a variable initializer of an automatic task,
the return of a function, of a class method and of a package function, a
triple-quoted literal, the initializer of a packed vector). The legal
neighbours run in the same places and print the bytes they produce: a full
escape followed by x, z or ?, a short escape followed by a character that is
no digit, and an escaped backslash before x. The expected values below
follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "syntax"
PREFIX = "numeric_escape_logic_digit"
GENERATOR = "gen_numeric_escape_logic_digit_matrix.py"
VERSION = 1
MESSAGE = ("an x or z digit cannot follow an octal escape of fewer than three digits or a"
           " hexadecimal escape of one digit")
DUMP = ["  function automatic void dump(string s);",
        "    for (int i = 0; i < s.len(); i++) $write(\"%h \", s[i]);",
        "    $display(\"| %0d\", s.len());",
        "  endfunction"]


def design(place, literal):
    """The design that uses the literal in the given place."""
    if place == "assignment":
        return ["module top;"] + DUMP + ["  string s;", "  initial begin",
                                         f"    s = {literal};", "    dump(s);", "  end",
                                         "endmodule"]
    if place == "display":
        return ["module top;", f"  initial $display({literal});", "endmodule"]
    if place == "localparam":
        return ["module top;"] + DUMP + [f"  localparam string P = {literal};",
                                         "  initial dump(P);", "endmodule"]
    if place == "task":
        return ["module top;"] + DUMP + ["  task automatic run();", f"    string s = {literal};",
                                         "    dump(s);", "  endtask", "  initial run();",
                                         "endmodule"]
    if place == "function":
        return ["module top;"] + DUMP + ["  function automatic string text();",
                                         f"    return {literal};", "  endfunction",
                                         "  initial dump(text());", "endmodule"]
    if place == "class_method":
        return ["class texts;", "  function string get();", f"    return {literal};",
                "  endfunction", "endclass", "module top;"] + DUMP + [
                "  texts t;", "  initial begin", "    t = new;", "    dump(t.get());", "  end",
                "endmodule"]
    if place == "package_function":
        return ["package texts_p;", "  function automatic string get();",
                f"    return {literal};", "  endfunction", "endpackage", "module top;"] + DUMP + [
                "  initial dump(texts_p::get());", "endmodule"]
    if place == "packed":
        return ["module top;", f"  bit [15:0] v = {literal};", '  initial $display("%h", v);',
                "endmodule"]
    raise ValueError(place)


# tag: (description, place, literal, the escape that ends at the x or z digit)
ERRORS = {
    "hex_z_assignment": ("one hexadecimal digit and z in an assignment",
                         "assignment", r'"\x4z"', r"\x4z"),
    "hex_upper_x_display": ("one hexadecimal digit and X in a $display format",
                            "display", r'"<\xaX>"', r"\xaX"),
    "octal_z_localparam": ("one octal digit and z in a localparam",
                           "localparam", r'"\1z"', r"\1z"),
    "octal_two_question_task": ("two octal digits and ? in a variable of an automatic task",
                                "task", r'"\12?"', r"\12?"),
    "octal_upper_z_function": ("one octal digit and Z returned by a function",
                               "function", r'"\7Z"', r"\7Z"),
    "octal_two_x_class_method": ("two octal digits and x returned by a class method",
                                 "class_method", r'"\04x"', r"\04x"),
    "hex_x_package_function": ("one hexadecimal digit and x returned by a package function",
                               "package_function", r'"\x5x"', r"\x5x"),
    "octal_question_triple_quoted": ("one octal digit and ? in a triple-quoted literal",
                                     "assignment", r'"""a\3?b"""', r"\3?"),
    "hex_upper_z_packed": ("one hexadecimal digit and Z in the initializer of a packed vector",
                           "packed", r'"\xfZ"', r"\xfZ"),
}

# tag: (description, place, literal, printed bytes)
LEGAL = {
    "hex_two_then_z": ("two hexadecimal digits and then z", "assignment", r'"\x41z"',
                       "41 7a | 2"),
    "octal_three_then_x": ("three octal digits and then x", "function", r'"\101x"',
                           "41 78 | 2"),
    "hex_one_then_g": ("one hexadecimal digit and then g, which is no digit", "task",
                       r'"\x4g"', "04 67 | 2"),
    "octal_one_then_eight": ("one octal digit and then 8, which is no octal digit",
                             "class_method", r'"\18"', "01 38 | 2"),
    "octal_one_then_space": ("one octal digit, a space and z", "package_function", r'"\7 z"',
                             "07 20 7a | 3"),
    "hex_two_then_question": ("two hexadecimal digits and then ?", "localparam", r'"\xAB?"',
                              "ab 3f | 2"),
    "escaped_backslash_then_x": ("an escaped backslash and then x4z", "assignment",
                                 r'"\\x4z"', "5c 78 34 7a | 4"),
    "triple_quoted_octal_three": ("three octal digits and then Z in a triple-quoted literal",
                                  "assignment", r'"""\061Z"""', "31 5a | 2"),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (5.9.1)",
             ":tags: syntax string", f":type: {kind}", ":lrm: 1800-2023 5.9.1",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 82", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, place, literal, escape) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        lines = design(place, literal)
        marked = next(line for line in lines if literal in line)
        # The error is at the x or z digit, the last character of the escape.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + lines.index(marked) + 1
        column = marked.index(escape) + len(escape)
        reason = f"the escape {escape[:-1]} is followed by {escape[-1]}, which is one of its digits"
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + lines) + "\n"
    for tag, (description, place, literal, printed) in LEGAL.items():
        name = f"{PREFIX}_{tag}"
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        out[name + ".sv"] = "\n".join(header(name, description, "simulation", extra)
                                      + design(place, literal)) + "\n"
        out[name + ".expected"] = printed + "\n"
        out[name + ".stderr"] = ""
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/{GENERATOR}", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
