#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""P8 M1, CLI 2.9 and INTROSPECTION_SPEC 1–4."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent / "inspect"
EXE = Path(sys.argv[1]).resolve()
ESCAPED = "escaped-paths.sv"
PORTS = "inspection-fixture.sv"


def run(*args, code=0, cwd=HERE):
    result = subprocess.run([EXE, "inspect", *args], cwd=cwd, capture_output=True, text=True,
                            timeout=30)
    assert result.returncode == code, (args, result.returncode, result.stderr)
    if code:
        assert not result.stdout and result.stderr, (args, result)
    return result


def rows(path, *options):
    result = run("--format=json", path, *options)
    doc = json.loads(result.stdout)
    assert doc["schema"] == "kirimasim.introspect/1"
    assert doc["tool"]["name"] == "kirimasim"
    assert doc["tool"]["version"] and doc["tool"]["slang"]
    return doc["instances"]


def paths(instances):
    return [item["path"] for item in instances]


def plan():
    # 23.2.2.3 and 23.3.2.2, 7.4.1 and 27.4.
    all_rows = rows("plan.sv", "--depth=all")
    assert paths(all_rows) == ["tb", "tb.u_core", "tb.u_def", "tb.u_dp", "tb.gen[0].u_g",
                               "tb.gen[1].u_g"]
    assert rows("plan.sv", "--depth=1") == all_rows
    assert rows("plan.sv", "--instance=tb.u_def") == [all_rows[2]]
    assert "parentPath" not in all_rows[0]
    assert all(row["parentPath"] == "tb" for row in all_rows[1:])
    for instance, (left, right) in zip(all_rows[1:], [(31, 16), (7, 0), (3, 0), (7, 0), (15, 8)]):
        ports = instance["ports"]
        assert [p["index"] for p in ports] == list(range(6))
        assert [p["name"] for p in ports] == ["din", "a_implicit", "pk", "pk_td", "asc", "s"]
        assert [p["direction"] for p in ports] == ["input", "input", "output", "output", "input", "input"]
        assert [p["lowConnKind"] for p in ports] == ["net", "net", "variable", "variable", "net", "net"]
        assert [p["size"] for p in ports] == [left - right + 1, 16, 32, 32, 8, 1]
        assert [p["vector"] for p in ports] == [True] * 5 + [False]
        assert ports[3]["type"]["typedef"] == "byte_t"
        packed = [[(left, right)], [(31, 16)], [(3, 0), (7, 0)], [(3, 0), (7, 0)], [(0, 7)], []]
        for port, ranges in zip(ports, packed):
            assert port["type"]["packed"] == [{"left": a, "right": b} for a, b in ranges]
            assert port["lowConn"] == instance["path"] + "." + port["name"]
    for p, name in zip(all_rows[1]["ports"], ("bus", "ai", "pk_o", "pk_td_o", "a8", "s1")):
        assert p["highConn"] == {"text": name, "object": "tb." + name}
    assert all("highConn" not in p for p in all_rows[2]["ports"])

    # 6.20.2–4, 23.10.1–2. A parameter can come from its declaration,
    # a defparam, or an instance parameter value assignment.
    for instance, origin, width, name, real, size in (
        (all_rows[1], "assignment", 16, "one", "2.25", 8),
        (all_rows[2], "none", 8, "x", "1.5", 4),
        (all_rows[3], "defparam", 4, "x", "1.5", 4),
    ):
        params = {p["name"]: p for p in instance["parameters"]}
        assert list(params) == ["WIDTH", "BASE", "NAME", "R", "T", "LP"]
        assert params["WIDTH"]["override"] == origin
        assert params["WIDTH"]["value"] == {"bin": f"{width:032b}", "dec": str(width)}
        assert params["LP"]["local"] and params["LP"]["value"]["dec"] == str(width * 2)
        assert params["NAME"]["value"] == name and params["R"]["value"] == real
        assert params["T"]["kind"] == "type" and params["T"]["type"]["size"] == size
        assert params["T"]["type"]["packed"] == [{"left": size - 1, "right": 0}]


def additional_cases():
    # 5.6.1, 23.2.2.1, 23.3, 25.5, 7.4, 6.20 and 23.11.
    assert paths(rows(ESCAPED)) == ["escaped_top"]
    assert paths(rows(ESCAPED, "--instance=escaped_top.branch", "--depth=0")) == [
        "escaped_top.branch"]
    overlap = rows(ESCAPED, "--instance=escaped_top.branch", "--instance=escaped_top.branch.dot",
                   "--instance=escaped_top.\\branch.dot ", "--depth=1")
    assert paths(overlap) == ["escaped_top.branch", "escaped_top.branch.dot",
                              "escaped_top.\\branch.dot "]
    # An explicit child selection supplies its own depth even if the
    # parent's selection ends at that child. Preserve tree order.
    extended = paths(rows(ESCAPED, "--instance=escaped_top.branch", "--instance=escaped_top",
                          "--instance=escaped_top.branch", "--depth=1"))
    assert extended[:3] == ["escaped_top", "escaped_top.branch", "escaped_top.branch.dot"]
    assert extended.count("escaped_top.branch") == 1
    all_escaped = rows(ESCAPED, "--depth=all")
    assert len(all_escaped) == 10
    names = paths(all_escaped)
    for row in all_escaped[1:]:
        # A nested dot and a dot in an escaped name have different parents.
        parent = "escaped_top.branch" if row["path"] == "escaped_top.branch.dot" else "escaped_top"
        assert row["parentPath"] == parent
    child = rows(ESCAPED, "--instance=escaped_top.branch.dot")
    assert child[0]["parentPath"] == "escaped_top.branch"
    for path in ("escaped_top.bank[1]", "escaped_top.\\bank[1] ",
                 'escaped_top.\\quoted"x ', "escaped_top.\\block.one [4].\\child[2] "):
        assert path in names
    nested = next(r for r in all_escaped if r["path"] == "escaped_top.\\branch.dot ")
    assert nested["ports"][0]["highConn"]["object"] == 'escaped_top.\\signal."word '

    # 23.3.2.3–4, 23.3.3 and 25.5. Array port and actual ranges differ.
    array = rows("array.sv", "--depth=all")
    assert paths(array) == ["top", "top.u", "top.links[0]", "top.links[1]", "top.s", "top.p",
                            "top.bank[-1][3]", "top.bank[-1][2]", "top.bank[0][3]", "top.bank[0][2]"]
    for port in array[1]["ports"][:3]:
        name = port["name"]
        assert port["highConn"] == {"text": name, "object": "top." + name}
    assert "highConn" not in array[1]["ports"][3]
    signed = array[1]["ports"][1]["type"]
    assert signed["size"] == 4 and signed["signed"] and signed["fourState"]
    assert signed["packed"] == [{"left": -1, "right": -2}]
    assert array[4]["ports"][0]["interface"] == {
        "path": "top.links", "ranges": [{"left": 3, "right": 2}], "modport": "reader"}
    assert array[5]["kind"] == "program" and array[2]["kind"] == "interface"
    assert array[5]["ports"][0]["highConn"] == {"text": "a", "object": "top.a"}

    all_ports = rows(PORTS, "--depth=all")
    assert len(all_ports) == 18 and sum(len(i["ports"]) for i in all_ports) == 35
    assert [p for p in paths(all_ports) if p.startswith("top.bank[")] == [
        "top.bank[4]", "top.bank[3]", "top.bank[2]"]
    assert [p for p in paths(all_ports) if p.startswith("top.ascending[")] == [
        "top.ascending[-1]", "top.ascending[0]", "top.ascending[1]"]
    split = next(r for r in all_ports if r["path"] == "top.split")
    assert split["ports"][2] == {"index": 2, "kind": "null"}
    assert split["ports"][0]["lowConn"] == "bus[3:2]"
    assert split["ports"][0]["vector"]
    assert split["ports"][1]["lowConn"] == "{right, left}"
    assert [p["lowConn"] for p in split["ports"][1]["parts"]] == [
        "top.split.right", "top.split.left"]
    assert split["ports"][1]["highConn"] == {"text": "pair", "object": "top.pair"}
    assert split["ports"][3]["highConn"] == {"text": "one", "object": "top.one"}
    assert not split["ports"][3]["vector"]
    watch = next(r for r in all_ports if r["path"] == "top.watch")
    assert watch["ports"][0]["interface"]["path"] == "top.ch"
    assert watch["ports"][0]["interface"]["modport"] == "reader"
    assert watch["ports"][1]["size"] == 6
    assert watch["ports"][1]["type"]["packed"] == [{"left": 1, "right": 0}]
    assert watch["ports"][1]["type"]["unpacked"] == [{"left": 3, "right": 1}]
    assert watch["ports"][2]["type"]["typedef"] == "payload_t"
    for name in ("first", "second"):
        key = f"top.shelf_{name}"
        child = rows(PORTS, f"--instance={key}", "--depth=1")[-1]
        assert child["path"] == f"{key}.inner"
        assert child["ports"][0]["highConn"]["object"] == f"{key}.signal_word"
    values = rows("parameter-values.sv", "--depth=all")
    direct = {p["name"]: p for p in values[1]["parameters"]}
    changed = {p["name"]: p for p in values[2]["parameters"]}
    assert direct["MIXED"]["value"] == {"bin": "00x0z0101010"}
    assert direct["SIGNED_VAL"]["value"] == {"bin": "111110111", "dec": "-9"}
    assert direct["VERY_WIDE"]["value"] == {
        "bin": "1" + 127 * "0" + "1", "dec": str(2 ** 128 + 1)}
    assert direct["FRACTION"]["value"] == "0.1"
    assert direct["LABEL"]["value"] == 'line\n"quoted"'
    assert direct["OVERRIDE"]["override"] == "assignment"
    assert direct["Word"]["override"] == "assignment"
    assert changed["OVERRIDE"]["override"] == "defparam"
    assert changed["OVERRIDE"]["value"]["dec"] == "9"
    assert changed["BODY"]["value"]["dec"] == "18" and changed["BODY"]["local"]
    bound = rows("bound-metadata.sv", "--depth=all")
    assert paths(bound) == ["metadata_top", "metadata_top.target",
                            "metadata_top.target.injected", "metadata_top.target.injected.inner"]
    assert bound[1]["definition"] == "tapped"
    assert Path(bound[1]["location"]["file"]).name == "bound-metadata.sv"
    assert bound[1]["location"]["line"] == 13
    assert bound[2]["bind"] == "direct" and bound[3]["bind"] == "ancestor"
    assert [item["parentPath"] for item in bound[1:]] == paths(bound[:-1])
    assert not bound[1]["ports"][0]["vector"] and bound[1]["ports"][1]["vector"]
    assert bound[1]["ports"][1]["highConn"] == {"text": "{signal_value}"}
    assert bound[1]["timescale"] == "10ns / 1ps"


def positions():
    # INTROSPECTION_SPEC 1, 2 and 4. 23.2.2.1–2, 23.3.2, 23.3.3.5, 23.11 and 25.3.
    # A position is checked against the text found there, so the design may move.
    source = "positions.sv"
    lines = (HERE / source).read_bytes().split(b"\n")
    design = {row["path"]: row for row in rows(source, "--depth=all")}

    def at(position, text, line):
        assert list(position) == ["file", "line", "column"]
        assert Path(position["file"]).name == source
        found = lines[position["line"] - 1]
        assert line in found and found[position["column"] - 1:].startswith(text), position

    top = design["positions"]
    assert "instanceLocation" not in top and top["location"]["line"] == 35
    for path, text, line in (
        ("l", b"l(", b"link l"), ("first", b"first(", b"ansi first"),
        ("second", b"second(", b"ansi first"), ("third", b"`CELL(third)", b"`CELL"),
        ("block.row[1]", b"row[1:0]", b"ansi row"), ("block.row[0]", b"row[1:0]", b"ansi row"),
        ("o", b"o(a", b"older o"), ("tabbed", b"tabbed(", b"ansi tabbed"),
        ("first.extra", b"extra(", b"bind ansi"), ("block.row[0].extra", b"extra(", b"bind ansi"),
    ):
        row = design["positions." + path]
        at(row["instanceLocation"], text, line)
        assert list(row["location"]) == ["file", "line"]

    header = b"module ansi"
    for path in ("first", "block.row[1]"):
        for port, (text, line) in zip(design["positions." + path]["ports"], (
                (b"a,", header), (b"b,", header), (b"`PORT(c)", b"`PORT(c)"), (b"q(y)", b".q(y)"))):
            at(port["location"], text, line)
    header = b"module older"
    older = design["positions.o"]["ports"]
    expected = ((b"a;", b"  input a;"), (b"renamed(", header), (b"same(same)", header),
                (b"bus[1:0]", header), (b"{left, right}", header), (b"pair(", header), None,
                (b"up,", b"link.user"), (b"side(", b".side(other)"))
    assert len(older) == len(expected)
    for port, place in zip(older, expected):
        if place:
            at(port["location"], *place)
        else:
            assert port == {"index": 6, "kind": "null"}
    for port in older[4:6]:
        for part, (text, line) in zip(port["parts"], ((b"left;", b"input left"),
                                                      (b"right;", b"        right;"))):
            at(part["location"], text, line)

    # Text in an included file stays there. Text output shows no position.
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "ports.svh").write_text("  input logic a\n")
        (root / "cell.svh").write_text("\n  child u(.a(1'b0));\n")
        (root / "top.sv").write_text("""module child(
`include "ports.svh"
);
endmodule
module top;
`include "cell.svh"
endmodule
""")
        child = json.loads(run("--format=json", "--depth=all", "-I.", "top.sv",
                               cwd=root).stdout)["instances"][1]
    place = child["ports"][0]["location"]
    assert (Path(place["file"]).name, place["line"], place["column"]) == ("ports.svh", 1, 15)
    place = child["instanceLocation"]
    assert (Path(place["file"]).name, place["line"], place["column"]) == ("cell.svh", 2, 9)
    listing = run("--depth=all", source).stdout.splitlines()
    assert len([line for line in listing if line.startswith("  port ")]) == 40
    assert all(source not in line for line in listing if line.startswith("  "))


def string_parameter_bytes():
    # 6.16 and 6.20. Check overrides and local copies across UTF-8 boundaries.
    cases = [
        b"", b'line\n"\\', b"\x7f", b"\xff", b"\xc3\xbf", "設計".encode(), b"\xf0\x90\x80\x80",
        b"\x80", b"\xc0\xaf", b"\xe0\x80\x80", b"\xed\xa0\x80", b"\xf0\x80\x80\x80",
        b"\xf4\x90\x80\x80", b"\xf5\x80\x80\x80", b"\xf0\x9f", b'A\xc3\xbf\xff"B', b"A\xc2B",
    ]
    lines = ['module child #(parameter string S="");', '  localparam string COPY = S;',
             'endmodule', 'module top;']
    for i, data in enumerate(cases):
        literal = "".join(f"\\{byte:03o}" for byte in data)
        lines.append(f'  child #(.S("{literal}")) entry_{i}();')
    lines.append("endmodule")
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "strings.sv"
        source.write_text("\n".join(lines) + "\n", encoding="ascii")
        children = rows(source, "--depth=all")[1:]
    assert len(children) == len(cases)
    display = {}
    for child, data in zip(children, cases):
        params = child["parameters"]
        assert [p["name"] for p in params] == ["S", "COPY"]
        display[data] = params[0]["value"]
        for p in params:
            try:
                value = data.decode("utf-8")
            except UnicodeDecodeError:
                assert p["valueHex"] == data.hex()
            else:
                assert "valueHex" not in p and p["value"] == value
    # A raw byte and its UTF-8 spelling share only the display value.
    assert display[b"\xff"] == display[b"\xc3\xbf"] == "ÿ"


def commands():
    default = run("plan.sv")
    assert default.stdout.startswith("module tb (tb)") and "u_core" not in default.stdout
    text = run("--format=text", "--instance=tb.u_core", "plan.sv")
    assert "parameter WIDTH = 16" in text.stdout and "port 0 input din" in text.stdout
    result = run("--format=json", "plan.sv")
    assert "warning:" in result.stderr and "warning:" not in result.stdout
    assert result.stdout == run("--format=json", "plan.sv").stdout
    for option in ("--instance=", "--depth=", "--depth=-1", "--depth=5x",
                   "--depth=18446744073709551616", "--format=xml", "--state=2", "--run-args",
                   "--tier=native", "--stats=json", "--dump-sir=1", "--result=result.json",
                   "+run", "-o"):
        run(ESCAPED, option, code=2)
    run(code=2)
    missing = run("--format=json", ESCAPED, "--instance=escaped_top",
                  "--instance=escaped_top.\\branch.dot", code=2)
    assert "escaped_top.\\branch.dot" in missing.stderr
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "bad.sv").write_text("module bad(;\n")
        run("--format=json", "bad.sv", cwd=root, code=2)
        (root / "size.svh").write_text("localparam W = `WIDTH;\n")
        (root / "top.sv").write_text("""module selected;
  `include "size.svh"
  initial $fatal(1, "simulation started");
  if (W == 0) begin : inactive selected missing(); end
endmodule
module ignored; endmodule
""")
        (root / "files.f").write_text("top.sv\n")
        got = run("--format=json", "--depth=all", "-f", "files.f", "-I.", "--top=selected",
                  "-DWIDTH=15", cwd=root)
        selected = json.loads(got.stdout)["instances"]
        assert paths(selected) == ["selected"]
        assert selected[0]["parameters"][0]["value"]["dec"] == "15"


if __name__ == "__main__":
    plan()
    additional_cases()
    positions()
    string_parameter_bytes()
    commands()
