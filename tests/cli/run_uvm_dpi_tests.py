#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise the optional UVM foreign services without a UVM dependency."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def design(width, depth):
    suffix = ".dut" * depth
    lines = ["module leaf;", f"logic [{width-1}:0] cells[-3:-2];", "endmodule"]
    for i in range(depth):
        typ = "leaf" if i == 0 else f"layer{i - 1}"
        lines.append(f"module layer{i}; {typ} dut(); endmodule")
    lines += ["module top;", f"{'leaf' if depth == 0 else 'layer'+str(depth-1)} tree();",
              f"typedef logic [{width+32}:0] data_t;", "int status;", "data_t data;", "int count;", "bit [7:0] flags;", "int wakes;", "always @(count) wakes++;",
              'localparam string target = "$root.top.tree' + suffix + '.cells[-3]";',
              'import "DPI-C" function string uvm_dpi_get_next_arg_c(int init);',
              'import "DPI-C" function string uvm_dpi_get_tool_name_c();',
              'import "DPI-C" function string uvm_dpi_get_tool_version_c();',
              'import "DPI-C" function string uvm_re_deglobbed(string pattern, bit delimit);',
              'import "DPI-C" function string uvm_re_buffer();',
              'import "DPI-C" function chandle uvm_re_comp(string re, bit simplify);',
              'import "DPI-C" function int uvm_re_exec(chandle handle, string text);',
              'import "DPI-C" function void uvm_re_free(chandle handle);',
              'import "DPI-C" function chandle uvm_re_compexec(string re, string text, bit simplify, output int code);',
              'import "DPI-C" function bit uvm_re_compexecfree(string re, string text, bit simplify, output int code);',
              'import "DPI-C" context function int uvm_hdl_check_path(string path);',
              'import "DPI-C" context function int uvm_hdl_read(string path, output data_t result);',
              'import "DPI-C" context function int uvm_hdl_deposit(string path, data_t value);',
              'import "DPI-C" context function int uvm_hdl_force(string path, data_t value);',
              'import "DPI-C" context function int uvm_hdl_release(string path);',
              'import "DPI-C" context function int uvm_hdl_release_and_read(string path, inout data_t result);',
              "chandle h, g; string first, second, actual, err; bit ok, saw;",
              "initial begin",
              '  if (uvm_dpi_get_tool_name_c()!="kirimasim" || uvm_dpi_get_tool_version_c()=="") $fatal;',
              '  first=uvm_dpi_get_next_arg_c(1); second=uvm_dpi_get_next_arg_c(0);',
              '  if (first!="kirimasim" || second=="" || uvm_dpi_get_next_arg_c(1)!=first) $fatal;',
              '  actual=uvm_dpi_get_next_arg_c(0); while (actual!="") begin',
              '    if (actual=="-case-arg") saw=1; actual=uvm_dpi_get_next_arg_c(0); end',
              '  if (!saw || uvm_dpi_get_next_arg_c(0)!="") $fatal(1,"argv");',
              '  h=uvm_re_comp("^adc$",1); if (h==null || uvm_re_exec(h,"^adc$") || !uvm_re_exec(h,"adc")) $fatal;',
              '  g=uvm_re_compexec("/^c[0-9]+$/","c57",1,status); if (g==null || status) $fatal;',
              '  if (!uvm_re_exec(g,"ac57") || uvm_re_exec(h,"^adc$")) $fatal;',
              '  uvm_re_free(g); uvm_re_free(h);',
              '  ok=uvm_re_compexecfree("a.+?","a.xy",1,status); if (!ok || status) $fatal;',
              '  ok=uvm_re_compexecfree("a.+?","a.x",1,status); if (!ok || !status) $fatal;',
              '  h=uvm_re_comp("[",0); err=uvm_re_buffer(); if (h!=null || err=="") $fatal;',
              '  actual=uvm_re_deglobbed("pin*",1); h=uvm_re_comp(actual,0);',
              '  if (h==null || uvm_re_exec(h,"pin3") || !uvm_re_exec(h,"xpin3")) $fatal;',
              '  uvm_re_free(h);',
              '  if (!uvm_hdl_check_path(target) || uvm_hdl_check_path("top.absent")) $fatal;',
              # Variables of the two-state types (VPI_SPEC.md, "Objects and iteration").
              # A deposit wakes the processes that wait on the variable, as a
              # vpi_put_value with vpiNoDelay does (UNSPECIFIED_BEHAVIOR R4).
              '  #1 status=uvm_hdl_deposit("top.count",7); if (!status || count!=7) $fatal(1,"int");',
              '  #1 if (wakes!=1) $fatal(1,"deposit wakes %0d", wakes);',
              '  count=-3; status=uvm_hdl_read("top.count",data);',
              '  if (!status || data!==data_t\'(32\'hfffffffd)) $fatal(1,"int read");',
              '  status=uvm_hdl_deposit("top.flags",8\'h5a); if (!status || flags!=8\'h5a) $fatal(1,"bit");']
    path = "tree" + suffix + ".cells[-3]"
    a = str(width) + "'b" + "".join("zx10"[(i + i // 5) % 4] for i in range(width))
    b = str(width) + "'b" + "".join("01zx"[(i + i // 3) % 4] for i in range(width))
    lines += [f"  {path}={a}; status=uvm_hdl_read(target,data);",
              f'  if (!status || data !== data_t\'({a})) $fatal(1,"read");',
              f"  status=uvm_hdl_deposit(target,{b}); if (!status || {path} !== {b}) $fatal;",
              f"  status=uvm_hdl_force(target,{a}); {path}='0; if (!status || {path} !== {a}) $fatal;",
              f"  status=uvm_hdl_release_and_read(target,data); if (!status || data !== data_t'({a})) $fatal;",
              f"  {path}='1; if ({path} !== '1 || !uvm_hdl_release(target)) $fatal;",
              '  if (uvm_hdl_read("top.missing",data) || uvm_hdl_deposit("top.missing",data)) $fatal;',
              '  $display("passed"); end endmodule', ""]
    return "\n".join(lines)


def check(exe, library, root):
    def run(*args, code=0, error=None):
        result = subprocess.run([exe, "--cache-dir="+str(root/"cache"), *map(str, args)],
                                cwd=root, capture_output=True, text=True, timeout=60)
        assert result.returncode == code, (result.returncode, result.stdout, result.stderr)
        if error:
            assert error in result.stderr, result.stderr
        return result.stdout

    sv, sir = root/"uvm.sv", root/"uvm.sir"
    for width, depth in ((1, 0), (33, 1), (65, 2), (129, 3)):
        sv.write_text(design(width, depth))
        sir.write_text(run("--dump-sir=1", sv))
        load = "--load-sir="+str(sir)
        assert run("--dump-sir=1", load) == sir.read_text()
        for model in (sv, load):
            for tier in ("vm", "native"):
                assert run("--uvm-dpi", "--tier="+tier, model, "--run-args", "-case-arg") == "passed\n"
    sv.write_text('module top; logic [32:0] storage; logic [3:0] sample; '
                  'import "DPI-C" context function int uvm_hdl_read(string path, output logic [3:0] value); '
                  'initial begin if (uvm_hdl_read("top.storage", sample)) $fatal; $display("passed"); end endmodule\n')
    assert run("--uvm-dpi", sv) == "passed\n"
    sv.write_text('module top; import "DPI-C" function string uvm_dpi_get_tool_name_c(); '
                  'initial $display("%s",uvm_dpi_get_tool_name_c()); endmodule\n')
    run(sv, code=2, error="unresolved DPI-C function")
    assert run("--uvm-dpi", "-sv_lib", library, sv) == "external provider\n"
    sv.write_text('module top; import "DPI-C" function int uvm_dpi_get_tool_name_c(int bad); '
                  'initial $display("%d",uvm_dpi_get_tool_name_c(0)); endmodule\n')
    run("--uvm-dpi", sv, code=2, error="unresolved DPI-C function")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim uvm services ") as temp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(temp))
    print("UVM foreign services passed")
