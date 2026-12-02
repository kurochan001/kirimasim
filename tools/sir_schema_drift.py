#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Reports where SIR's structures and opcodes have moved away from the drafted v1 schema.

docs/notes/sir-v1-proposal.md (D1) drafts a record per structure of design.h with its fields
in order, and lists every opcode in Appendix A. P1 keeps adding fields and opcodes, so the
draft falls behind (P2 review H1a). This tool compares, without changing anything:

* each schema record with its struct fields in design.h, types.h or timescale.h;
* the Op enum of design.h with the names opName gives in types.cpp;
* the Op enum with the opcodes of Appendix A, in both language versions;
* text spellings, row order and duplicate rows of that inventory;
* record tags, fields, and complete per-kind coverage of Operand and TypeEntry.

It prints every difference. It exits 0 unless --strict is given, so that it can run on every
CI run before the schema is made machine-readable (H1b) and the differences are settled. The
struct fields are read lexically: a member is a line `type name;` or `type name = value;` at
the top level of the struct body. Fields the schema leaves out on purpose are listed in
DERIVED with the reason, and reported apart.
"""
import argparse
import re
import sys
from pathlib import Path

from sir_op_inventory import read_ops

ROOT = Path(__file__).resolve().parent.parent
DESIGN = "src/sir/include/kirimasim/sir/design.h"
TYPES = "src/sir/types.cpp"
OPS = "src/sir/include/kirimasim/sir/ops.def"
RECORDS = "src/sir/include/kirimasim/sir/records.def"
PROPOSAL = "docs/notes/sir-v1-proposal.md"
# Records whose struct has another name in design.h.
STRUCTS = {"block": "BasicBlock"}
# Fields the schema leaves out on purpose: struct.field -> reason.
DERIVED = {
    "Slot.offset": "derived when the slots are laid out, not part of the text",
}


def struct_fields(source: str, name: str):
    """The members of `struct name { ... };`, in order, or None when there is no such struct."""
    match = re.search(r"\nstruct " + re.escape(name) + r"\s*(?:final\s*)?\{(.*?)\n\};", source, re.S)
    if not match:
        return None
    fields, depth = [], 0
    for line in match.group(1).splitlines():
        text = re.sub(r"//.*", "", line).strip()
        skip = ("struct", "enum", "using", "static", "[[", "friend", "}", "template", "public:", "private:")
        declaration = text.partition("=")[0]
        if (depth == 0 and text and not text.startswith(skip) and "(" not in declaration
                and not re.search(r"\boperator\b", declaration)):
            member = re.match(r".*?([A-Za-z_]\w*)\s*(=[^;]*|\{[^;]*\})?;$", text)
            if member:
                fields.append(member.group(1))
        depth += text.count("{") - text.count("}")
    return fields


def schema_records(proposal: str) -> dict:
    """The D1 table: record name -> fields. A row may hold several records split by ' / '."""
    section = proposal[proposal.index("### D1."):proposal.index("### D2.")]
    records, fenced = {}, False
    for line in section.splitlines():
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) != 2 or cells[0] in ("Record", "---"):
            continue
        names = [n.strip() for n in cells[0].split(" / ")]
        groups = [g.strip() for g in cells[1].split(" / ")]
        if len(names) != len(groups):
            continue
        for name, group in zip(names, groups):
            records[name] = [f.strip() for f in group.split(",") if f.strip()]
    return records


def op_enum(source: str) -> list:
    match = re.search(r"enum class Op\b[^{]*\{(.*?)\};", source, re.S)
    body = re.sub(r"//[^\n]*", "", match.group(1)) if match else ""
    return [e.strip().split("=")[0].strip() for e in body.split(",") if e.strip()]


def op_names(types: str) -> dict:
    return dict(re.findall(r'case Op::(\w+):\s*return\s*"([^"]+)"', types))


def appendix_entries(proposal: str, heading: str = "## Appendix A.") -> list:
    at = proposal.index(heading)
    end = proposal.find("\n## ", at + 1)
    section = proposal[at:end if end >= 0 else len(proposal)]
    return re.findall(r"^\| `(\w+)` / `([^`]+)` \|", section, re.M)


def appendix_ops(proposal: str) -> list:
    return [name for name, _ in appendix_entries(proposal)]


def inventory_differences(entries: list, enum: list, names: dict, label: str) -> list:
    listed = [name for name, _ in entries]
    lines = []
    for title, items in ((f"Op in the enum not in {label}", [o for o in enum if o not in listed]),
                         (f"{label} opcode not in the enum", [o for o in listed if o not in enum])):
        if items:
            lines.append(f"{title} ({len(items)}): {', '.join(items)}")
    duplicates = list(dict.fromkeys(name for name in listed if listed.count(name) > 1))
    if duplicates:
        lines.append(f"{label} duplicate opcodes: {', '.join(duplicates)}")
    for name, spelling in entries:
        if name in names and spelling != names[name]:
            lines.append(f"{label} text name for {name}: {spelling}; expected {names[name]}")
    if len(listed) == len(enum) and set(listed) == set(enum) and listed != enum:
        lines.append(f"{label} opcode order differs from the enum")
    return lines


# Wire tags are scoped by the containing record. For example, a `type` operand
# can coexist with a top-level `type` record. Each variant tag carries its kind.
ROW_PATTERNS = {
    "RECORD": re.compile(r'(\w+),\s*"([^"\s]+)"'),
    "FIELD": re.compile(r"(\w+),\s*(\w+),\s*(value|derived|optional)"),
    "KIND": re.compile(r'(\w+),\s*(\w+(?:::\w+)+),\s*"([^"\s]+)"'),
    "KIND_FIELD": re.compile(r"(\w+),\s*(\w+(?:::\w+)+),\s*(\w+)"),
}


def file_records(text: str, design: str) -> tuple:
    """Read declared records and check each variant against its fields and C++ enum."""
    records, derived, variants = {}, {}, {}
    tags, kind_tags = set(), set()
    errors = []
    for number, line in enumerate(text.splitlines(), 1):
        code = line.partition("//")[0].strip()
        if not code:
            continue
        row = re.fullmatch(r"KIRIMASIM_SIR_(RECORD|FIELD|KIND|KIND_FIELD)\((.*)\)", code)
        args = ROW_PATTERNS[row[1]].fullmatch(row[2]) if row else None
        if not args:
            errors.append(f"records.def:{number}: malformed schema row: {code}")
            continue
        struct, name = args[1], args[2]
        if row[1] == "RECORD":
            if struct in records or name in tags:
                errors.append(f"duplicate record or tag: {struct} / {name}")
            tags.add(name)
            records.setdefault(struct, [])
        elif struct not in records:
            errors.append(f"schema row for undeclared record {struct}")
        elif row[1] == "FIELD":
            field = f"{struct}.{name}"
            if name in records[struct] or field in derived:
                errors.append(f"duplicate field: {field}")
            if args[3] == "derived":
                derived[field] = "derived (records.def), not written"
            else:
                records[struct].append(name)
        elif row[1] == "KIND":
            if "kind" not in records[struct]:
                errors.append(f"{struct}: variant record has no kind field")
            tag = (struct, args[3])
            if (struct, name) in variants or tag in kind_tags:
                errors.append(f"duplicate kind or tag in {struct}: {name} / {args[3]}")
            kind_tags.add(tag)
            variants.setdefault((struct, name), [])
        else:
            fields = variants.get((struct, name))
            member = args[3]
            if fields is None:
                errors.append(f"field {member} of undeclared kind {name} in {struct}")
            elif member in fields or member == "kind" or member not in records[struct]:
                errors.append(f"invalid or duplicate kind field: {name}.{member}")
            else:
                fields.append(member)
    if not records:
        errors.append("records.def contains no records")

    errors.extend(variant_differences(design, records, variants))
    return records, derived, errors


def variant_differences(design: str, records: dict, variants: dict) -> list:
    """Each C++ kind has one encoding and every stored member is encoded somewhere."""
    design = re.sub(r"//[^\n]*", "", design)
    errors = []
    for struct, enum in (("Operand", "Operand::Kind"), ("TypeEntry", "TypeEntryKind")):
        if struct not in records:
            if struct_fields(design, struct) is not None:
                errors.append(f"missing variant record: {struct}")
            continue
        source = design
        if struct == "Operand":
            body = re.search(r"\bstruct Operand\s*\{(.*?)\n\};", design, re.S)
            source = body[1] if body else ""
        enum_name = enum.split("::")[-1]
        decl = re.search(r"\benum class " + enum_name + r"\b[^{;]*\{([^}]*)\}", source, re.S)
        if not decl:
            errors.append(f"no C++ enum {enum} for {struct}")
            continue
        members = decl[1].split(",")
        expected = {f"{enum}::{name.partition('=')[0].strip()}" for name in members if name.strip()}
        listed = {name for owner, name in variants if owner == struct}
        for name in sorted(expected - listed):
            errors.append(f"{struct}: missing kind {name}")
        for name in sorted(listed - expected):
            errors.append(f"{struct}: unknown kind {name}")
        written = {f for (owner, _), fields in variants.items() if owner == struct for f in fields}
        for field in records[struct]:
            if field != "kind" and field not in written:
                errors.append(f"{struct}.{field}: written by no kind")
    return errors


def report(root: Path) -> list:
    design = (root / DESIGN).read_text(encoding="utf-8")
    declarations = design
    for name in ("types.h", "timescale.h"):
        header = (root / DESIGN).with_name(name)
        if header.is_file():
            declarations += "\n" + header.read_text(encoding="utf-8")
    types = (root / TYPES).read_text(encoding="utf-8")
    proposal = (root / PROPOSAL).read_text(encoding="utf-8")
    lines = []
    records_file = root / RECORDS
    if records_file.exists():
        # One line per field, checked against the SIR headers at compile time.
        records, derived_fields, errors = file_records(records_file.read_text(encoding="utf-8"), design)
        lines.extend(errors)
        by_struct = {struct: (struct, fields) for struct, fields in records.items()}
    else:
        derived_fields = DERIVED
        by_struct = {record: (STRUCTS.get(record, record[0].upper() + record[1:]), fields)
                     for record, fields in schema_records(proposal).items()}
    for record, (struct, fields) in by_struct.items():
        have = struct_fields(declarations, struct)
        if have is None:
            lines.append(f"record {record}: no struct {struct} in the SIR headers")
            continue
        missing = [f for f in have if f not in fields and f"{struct}.{f}" not in derived_fields]
        derived = [f for f in have if f not in fields and f"{struct}.{f}" in derived_fields]
        extra = [f for f in fields if f not in have]
        if missing:
            lines.append(f"{struct}: fields not in the schema: {', '.join(missing)}")
        if extra:
            lines.append(f"{struct}: schema fields not in the struct: {', '.join(extra)}")
        for field in derived:
            lines.append(f"{struct}: {field} left out on purpose: {derived_fields[f'{struct}.{field}']}")
    ops = root / OPS
    if ops.exists():
        # One line per opcode makes both the enum and opName (H1b).
        try:
            listed_ops = read_ops(ops.read_text(encoding="utf-8"))
        except ValueError as error:
            return lines + [f"ops.def: {error}"]
        enum, names = [n for n, _ in listed_ops], dict(listed_ops)
    else:
        enum, names = op_enum(design), op_names(types)
    listed = appendix_ops(proposal)
    lines.append(f"Op: {len(enum)} in the enum, {len(names)} named in opName, {len(listed)} in Appendix A")
    for label, items in (("Op in the enum without an opName case", [o for o in enum if o not in names]),
                         ("opName case not in the enum", [o for o in names if o not in enum])):
        if items:
            lines.append(f"{label} ({len(items)}): {', '.join(items)}")
    lines.extend(inventory_differences(appendix_entries(proposal), enum, names, "Appendix A"))
    japanese = root / "docs/notes/sir-v1-proposal.ja.md"
    if japanese.exists():
        try:
            entries = appendix_entries(japanese.read_text(encoding="utf-8"), "## 付録A.")
        except ValueError:
            lines.append("Appendix A (Japanese): missing heading")
        else:
            lines.extend(inventory_differences(entries, enum, names, "Appendix A (Japanese)"))
    return lines


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--strict", action="store_true", help="exit 1 when anything differs")
    args = parser.parse_args()
    lines = report(args.root)
    for line in lines:
        print(line)
    differs = [l for l in lines if not l.startswith("Op: ") and "left out on purpose" not in l]
    print(f"sir schema drift: {len(differs)} difference(s)")
    return int(args.strict and bool(differs))


if __name__ == "__main__":
    sys.exit(main())
