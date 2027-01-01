#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Native VPI execution using an original C plugin and independent source cases."""
import argparse
from itertools import combinations
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
import bounded_run
from vpi_feature_probe import CASES
from gen_vpi_matrix import programs


def build_plugin(compiler,source,output,extra=()):
    flags=['-bundle','-undefined','dynamic_lookup'] if sys.platform=='darwin' else ['-shared']
    cmd=[compiler,'-std=c11','-fPIC','-Wall','-Wextra','-Werror','-I'+str(ROOT/'src/kernel/include'),*extra,str(source),*flags,'-o',str(output)]
    built=bounded_run.run(cmd,timeout=60)
    if built.returncode:raise AssertionError(f'original plugin build: {built.stdout}\n{built.stderr}')


def method_scopes():
    """A method calls a task of an application (37.41): kind of method x what
    declares its class."""
    kinds = {'function': ('class c;', 'function void', 'c h=new;initial h.f();'),
             'task': ('class c;', 'task', 'c h=new;initial h.f();'),
             'static': ('class c;', 'static function void', 'initial c::f();'),
             'virtual': ('class c;', 'virtual function void', 'c h=new;initial h.f();'),
             'parameterized': ('class c#(int W=1);', 'function void', 'c#(2) h=new;initial h.f();')}
    places = {'module': 'module top;{0} {1} endmodule',
              'interface': 'interface i;{0} {1} endinterface module top;i u();endmodule',
              'program': 'program i;{0} {1} endprogram module top;i u();endmodule',
              'generate': 'module top;if(1) begin:g {0} {1} end endmodule',
              'package': 'package p;{0} endpackage module top;import p::*;{1} endmodule',
              'unit': '{0} module top;{1} endmodule'}
    for kind, (head, method, use) in kinds.items():
        body = f'{head}{method} f();$edge_scope();end{method.split()[-1].replace("void", "function")} endclass'
        for place, design in places.items():
            yield f'{kind}_method_of_{place}', design.format(body, use), 'scope ok\n'


def string_arguments():
    """A string argument (37.42): what holds it x what selects it."""
    declared = ('package p;string g="pack";endpackage interface bus;endinterface '
                'module top;string s="static";localparam string P="param";typedef struct{string m;int n;}rec;rec r;'
                'string a[2]=\'{"e0","e1"};string d[];string q[$]=\'{"q0","q1"};string t[string];int i=1;'
                'class c#(string D="def");string m="member";static string z="shared";'
                'function void own();$edge_args(m,this.m,z,D);endfunction endclass c h=new;'
                'function string f(string x);return {x,"!"};endfunction '
                'task automatic run(input string x);string l;l={x,"l"};$edge_args(x,l);endtask ')
    text = lambda kind, value, name='': (f'{kind}{" " + name if name else ""} \'{value}\' \'{value}\' -\n')
    cases = {
        'static': ('$edge_args(s);', text('vpiStringVar', 'static', 'top.s')),
        'package': ('$edge_args(p::g);', text('vpiStringVar', 'pack', 'p::g')),
        'parameter': ('$edge_args(P);', text('vpiParameter', 'param', 'top.P')),
        'automatic': ('run("in");', text('vpiStringVar', 'in', 'x') + text('vpiStringVar', 'inl', 'l')),
        'member_of_structure': ('r.m="field";$edge_args(r.m);', text('vpiStringVar', 'field', 'top.r.m')),
        'member_of_object': ('$edge_args(h.m);', text('vpiStringVar', 'member')),
        'method': ('h.own();', text('vpiStringVar', 'member', 'm') + text('vpiStringVar', 'member', 'm')
                   + text('vpiStringVar', 'shared', 'top.c#("def")::z')
                   + text('vpiParameter', 'def', 'top.c#("def")::D')),
        'element_of_array': ('$edge_args(a[1]);', text('vpiVarSelect', 'e1', 'top.a[1]')),
        'element_at_index': ('$edge_args(a[i]);', text('vpiVarSelect', 'e1', 'top.a[1]')),
        'element_of_dynamic_array': ('d=new[2];d[1]="d1";$edge_args(d[1]);', text('vpiVarSelect', 'd1', 'top.d[1]')),
        'element_of_queue': ('$edge_args(q[$]);', text('vpiVarSelect', 'q1', 'top.q[1]')),
        'element_of_associative_array': ('t["k"]="v";$edge_args(t["k"]);', text('vpiVarSelect', 'v', 'top.t["k"]')),
        'function': ('$edge_args(f("x"));', text('vpiFuncCall', 'x!', 'f')),
        'method_of_string': ('$edge_args(s.toupper());', text('vpiMethodFuncCall', 'STATIC', 'toupper')),
        'concatenation': ('$edge_args({s,"-",P});', text('vpiOperation', 'static-param')),
        'condition': ('$edge_args(i?s:P);', text('vpiOperation', 'static')),
        'empty_text': ('s="";$edge_args(s);', text('vpiStringVar', '', 'top.s'))}
    for name, (body, expected) in cases.items():
        yield f'string_{name}', f'{declared}initial begin {body}end endmodule', expected


EDGE_CASES = [
    # 37.42, detail 8, and arguments without a value.
    ('empty_arguments', 'module top;int v=3;initial begin $edge_args(v,"",,null,);$edge_args(,);$edge_args();$edge_args;end endmodule',
     "vpiIntVar top.v 3 '\x03' 3\nvpiConstant '' '' 0\nvpiOperation empty - - -\nvpiConstant null - - -\nvpiOperation empty - - -\n"
     'vpiOperation empty - - -\nvpiOperation empty - - -\n'),
    # The object model has no row for a call in a method.
    ('empty_arguments_in_method', 'module top;class c;function void f();$edge_args(,null);endfunction endclass c h=new;initial h.f();endmodule',
     'vpiOperation empty - - -\nvpiConstant null - - -\n'),
    # 37.17, detail 7, and 37.58: a select tells which it is, and has the name
    # of what it selects from with the index that it has now.
    ('select_arguments', 'module top;logic[7:0] v=8\'h5a;wire[7:0] w=v;int i=1;logic[7:0] m[2]=\'{1,2};initial #1 $edge_args(v[1],v[i],v[3:0],v[i+:3],w[1],w[3:0],m[1],m[i]);endmodule',
     "vpiBitSelect top.v[1] f5 '\x01' 1\nvpiBitSelect top.v[1] f5 '\x01' 1\nvpiPartSelect top.v f9 '\n' 10\nvpiIndexedPartSelect top.v f9 '\x05' 5\n"
     "vpiBitSelect top.w[1] f5 '\x01' 1\nvpiPartSelect top.w f9 '\n' 10\nvpiVarSelect top.m[1] f9 '\x02' 2\nvpiVarSelect top.m[1] f9 '\x02' 2\n"),
    # 14.13: an input of a clocking block has its sample, which nothing else writes.
    ('clocking_argument', 'module top;logic k=0;logic[7:0] v=8\'h5a;int n=3;clocking cb@(posedge k);input v,n;endclocking interface_of_it u();initial begin #1 k=1;#1 v=0;$edge_args(cb.v,cb.v[1],cb.v[3:0],u.cb.w);$edge_errors(cb.n);end endmodule interface interface_of_it;int w=7;clocking cb@(top.k);input w;endclocking endinterface',
     "vpiReg top.cb.v f9 'Z' 90\nvpiBitSelect top.cb.v[1] f5 '\x01' 1\nvpiPartSelect top.cb.v f9 '\n' 10\nvpiIntVar top.u.cb.w 7 '\x07' 7\nerrors ok\n"),
    # 38.36.1: the value of a class variable cannot be obtained.
    ('class_callbacks', 'module top;class c;endclass c h,a=new;initial begin $edge_class(h);#1 h=a;#1 h=a;#1 h=null;end endmodule',
     'own value NULL\nnone value NULL\nint value NULL\nunasked value NULL\n' * 2),
    ('object_arguments', 'interface bus;endinterface module top;class c;endclass c h=new;event e;virtual interface bus b;bus u();initial $edge_args(h,e,b);endmodule',
     'vpiClassVar top.h - - -\nvpiNamedEvent top.e - - -\nvpiVirtualInterfaceVar top.b - - -\n'),
    ('storage_without_object', 'module top;class c;int n=4;real x=2.5;byte b=5;bit[7:0] v=8\'h5a;function void own();$edge_args(n,this.n,b,v,x);endfunction endclass c h=new;int q[$]=\'{7,8};int m[string];initial begin m["k"]=9;h.own();$edge_args(h.n,h.v,h.v[3:0],q[1],m["k"]);end endmodule',
     "vpiIntVar n 4 '\x04' 4\nvpiIntVar n 4 '\x04' 4\nvpiByteVar b f9 '\x05' 5\nvpiBitVar v f9 'Z' 90\nvpiRealVar x f7 '2.5' 3\n"
     "vpiIntVar 4 '\x04' 4\nvpiBitVar f9 'Z' 90\nvpiPartSelect f9 '\n' 10\nvpiVarSelect top.q[1] 8 '\x08' 8\nvpiVarSelect top.m[\"k\"] 9 '\t' 9\n"),
    ('real_function', 'module top;initial $display("%.2f",$edge_real());endmodule', '2.25\n'),
    ('automatic_scope', 'module top;task automatic run();$edge_scope();endtask initial run();endmodule', 'scope ok\n'),
    ('unit_function_scope', 'function automatic void inner();$edge_scope();endfunction module top;initial inner();endmodule', 'scope ok\n'),
    ('unit_block_scope', 'task run();begin:b $edge_scope();end endtask module top;initial run();endmodule', 'scope ok\n'),
    ('package_names', 'package p;int g=1;localparam int P=5;function automatic void f(ref int r);static int s=3;$edge_names(g,P,s,r);endfunction class c;static int n=9;function void show();$edge_names(n);endfunction endclass endpackage module top;import p::*;c h=new;initial begin p::f(g);h.show();end endmodule',
     'p::f of p::: p::g=1 p::P=5 p::f.s=3 p::f.r->p::g=1\np::c::show of p::: p::c::n=9\n'),
    ('unit_names', 'int g=1;localparam int P=5;function automatic void f(ref int r);static int s=3;begin:b $edge_names(g,P,s,r);end endfunction class c;static int n=9;function void show();$edge_names(n);endfunction endclass module top;c h=new;initial begin f(g);h.show();end endmodule',
     '$unit::f.b of $unit::: $unit::g=1 $unit::P=5 $unit::f.s=3 $unit::f.r->$unit::g=1\n$unit::c::show of $unit::: $unit::c::n=9\n'),
    ('nested_function_scope', 'module top;function automatic void inner();$edge_scope();endfunction function automatic void outer();inner();endfunction initial outer();endmodule', 'scope ok\n'),
    ('readonly_expression', 'module top;initial $edge_errors(1+2);endmodule', 'errors ok\n'),
    ('descriptor_copy', 'module top;int a=3;initial begin $edge_later(a);a=9;end endmodule', 'later 9\n'),
    ('expired_activation', 'module top;task automatic run();int a=3;$edge_expire(a);endtask initial run();endmodule', 'expired ok\n'),
    ('finish_final_end', 'module top;initial begin $edge_lifecycle();$edge_finish();$display("BAD");end final begin $edge_echo(7);$display("final done");end endmodule', 'echo 7\nfinal done\nend\n'),
    ('nba_sync_regions', 'module top;int a=1;initial begin a<=2;$edge_sync(a);#1 $display("hdl %0d",a);end endmodule', 'rw 2\nro 7\nhdl 7\n'),
]

# 36.12.2.1 and Annex L.2. Compile the application and its callback
# separately. Conflicting selectors include pairs sharing a linkage name.
VERSIONS = ('1364v1995', '1364v2001', '1364v2005', '1800v2005', '1800v2009',
            '1800v2012', '1800v2017', '1800v2023')


def selector(edition):
    return '-DVPI_COMPATIBILITY_VERSION_' + edition + '=1'


def version_cases(args, root, results):
    probes = ROOT / 'tests/probes/vpi'
    for first, second in combinations(VERSIONS, 2):
        name = f'conflict_{first}_{second}'
        if args.case and name not in args.case:
            continue
        ran = bounded_run.run([args.cc, '-std=c11', '-fsyntax-only',
                               '-I' + str(ROOT / 'src/kernel/include'),
                               selector(first), selector(second), str(probes / 'versions.c')],
                              timeout=30)
        passed = ran.returncode != 0 and 'VPI_COMPATIBILITY_VERSION' in ran.stderr
        results.append(dict(name=name, passed=passed, exit=ran.returncode,
                            stdout=ran.stdout, diagnostics=ran.stderr))
        print(name, 'passed' if passed else 'FAILED', flush=True)
    for edition in ('', *VERSIONS):
        name = 'version_' + (edition or 'default')
        if args.case and name not in args.case:
            continue
        plugin = root / (name + '.vpi')
        flags = [selector(edition)] if edition else []
        build_plugin(args.cc, probes / 'versions.c', plugin,
                     [*flags, str(probes / 'version_callback.c')])
        bound = '1800v2012' if edition in ('1800v2017', '1800v2023') else edition
        suffix = '_' + bound if bound else ''
        expected = (f'start vpi_get{suffix} vpi_register_cb{suffix}\n'
                    f'callback vpi_get{suffix} vpi_handle_by_name{suffix} 1\n')
        yield name, 'module top; endmodule\n', expected, plugin, ()


def default_edition_cases(args, root, mode_source):
    # 36.12.2.2. Exercise the same binary with each host default.
    unbound = root / 'mode_default.vpi'
    for edition, mode in zip(VERSIONS, (1, 2, 3, 4, 5, 0, 0, 0), strict=True):
        kind = 36 if edition.startswith('1364') else 533
        for tier in ('vm', 'native'):
            yield (f'default_{edition}_{tier}', mode_source,
                   f'mode {mode} module 1 net {kind} again {mode}\n', unbound,
                   ('--tier=' + tier, '--vpi-default=' + edition))

    # One memory seen by two clients. A compile-time binding wins even
    # when it uses the same mode number as the implicit default (zero).
    source = """module top;
  reg [7:0] bank [0:3];
  initial begin $open_view; $fixed_view; $open_view; end
endmodule
"""
    probe = ROOT / 'tests/probes/vpi/default_edition.c'
    floating = root / 'open.vpi'
    build_plugin(args.cc, probe, floating, ['-DCLIENT="$open_view"'])
    for host, fixed, first, second in [('1364v2001', '1800v2023', 2, 0),
                                       ('1800v2017', '1364v1995', 0, 1)]:
        bound = root / ('fixed_' + fixed + '.vpi')
        build_plugin(args.cc, probe, bound, ['-DCLIENT="$fixed_view"', selector(fixed)])
        starts = [f'start $open_view {first}\n', f'start $fixed_view {second}\n']
        # 36.12.1. In 1364-1995 and 1364-2001 this memory is outside
        # the reg array relation. Check both spellings of the type.
        views = {0: '116 vpiRegArray 1', 1: '29 vpiMemory 0', 2: '29 vpiMemory 0'}
        open_line = f'$open_view {first} {views[first]}\n'
        fixed_line = f'$fixed_view {second} {views[second]}\n'
        for index, (a, b) in enumerate(((floating, bound), (bound, floating))):
            for tier in ('vm', 'native'):
                yield (f'precedence_{host}_{index}_{tier}', source,
                       starts[index] + starts[1-index] + open_line + fixed_line + open_line,
                       b, ('--tier=' + tier, '--vpi=' + str(a), '--vpi-default=' + host))


def interface_cases(args, root):
    # 36.12.1, Table 36-10, items 8 and 9. One declaration, its
    # specialization and a module use the same iteration selector.
    source = """interface channel; logic ready; endinterface
module top;
  channel bus();
  virtual channel link;
  class reader_t;
    int other;
    virtual channel port;
    virtual channel pair[1:0];
  endclass
  reader_t reader;
  initial begin
    reader = new;
    reader.port = bus;
    link = bus;
    $fields;
  end
endmodule
"""
    clients = {}
    for edition in ('', *VERSIONS):
        name = 'interfaces_' + (edition or 'default')
        plugin = root / (name + '.vpi')
        flags = [selector(edition)] if edition else []
        if edition == '1800v2009':
            flags.append('-DFIELD_TASK="$old_fields"')
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/interface_iteration.c', plugin, flags)
        legacy = edition in ('1800v2005', '1800v2009')
        expected = ('class 1 3 3 0 3\ntype 1 3 3 0 3\nmodule 1 1 1 0 1\n' if legacy else
                    'class 1 0 0 0 0\ntype 1 3 0 3 3\nmodule 1 1 0 1 1\n')
        clients[edition] = plugin, expected
        design = source.replace('$fields', '$old_fields') if edition == '1800v2009' else source
        for tier in ('vm', 'native'):
            yield name + '_' + tier, design, expected, plugin, ('--tier=' + tier,)
    # Viewing a member from an earlier edition must leave it intact for a
    # second application in the very same simulation.
    current, modern = clients['']
    older, previous = clients['1800v2009']
    both = source.replace('$fields;', '$old_fields; $fields; $old_fields;')
    for tier in ('vm', 'native'):
        yield ('mixed_interfaces_' + tier, both, previous + modern + previous,
               current, ('--tier=' + tier, '--vpi=' + str(older)))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim',type=Path,required=True)
    parser.add_argument('--cc',default='cc')
    parser.add_argument('--case',action='append')
    parser.add_argument('--report',type=Path)
    args=parser.parse_args();exe=str(args.kirimasim.resolve());results=[]
    with tempfile.TemporaryDirectory(prefix='kirimasim vpi tests ') as tmp:
        root=Path(tmp);plugin=root/'original plugin.vpi'
        build_plugin(args.cc,ROOT/'tests/probes/vpi/inventory.c',plugin)
        edge=root/'edge plugin.vpi';build_plugin(args.cc,ROOT/'tests/probes/vpi/native_edges.c',edge)
        cases=[(name,source,expected,plugin,()) for name,source,expected,_ in CASES]+[(name,source,expected,plugin,()) for name,source,expected in programs()]+[(name,source,expected,edge,()) for name,source,expected in [*EDGE_CASES,*method_scopes(),*string_arguments()]]
        cases.extend([('parse_compile_only','module top;initial $edge_compile(7);endmodule','compile\n',edge,('parse',)),('dump_compile_only','module top;initial $edge_compile(7);endmodule','compile\n',edge,('--dump-sir',))])
        channels = root / 'channels.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/channels.c', channels)
        channel_source = """module top;
  integer a, fd;
  initial begin
    a = $fopen("first.log");
    fd = $fopen("stream.log", "w");
    $fwrite(a, "prefix");
    $channels(a, fd);
  end
endmodule
"""
        registration = root / 'registration.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/registration.c', registration)
        registration_source = """module top;
  int signal;
  initial begin
    repeat (2) $ticket();
    $ticket();
    signal = 19;
  end
endmodule
"""
        sections = root / 'sections.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/array_sections.c', sections)
        section_source = """module top;
  logic [68:0] palette [1:0][-2:0];
  time clocks [2:1];
  shortreal samples [4:5];
  byte pair [0:1];
  longint counts [0:1];
  real levels [0:1];
  wire [5:0] wires [0:1];
  assign wires[0] = 6'bxz1001;
  assign wires[1] = 33;
  initial begin
    palette[1][-2] = 7;
    palette[0][0] = 8;
    clocks[2] = 4;
    clocks[1] = 5;
    #1 $sections();
    $display("%0d %b %b %0d", palette[1][-2], palette[1][-1][7:0],
             palette[0][-1][7:0], palette[0][0]);
    $display("%0d %0d %.2f %.2f", clocks[2], clocks[1], samples[4], samples[5]);
    $display("%0d %0d %0d %.2f", pair[0], counts[0], counts[1], levels[0]);
  end
endmodule
"""
        time_source = """module top;
  logic [64:0] wide;
  initial begin
    wide = $stamp(0);
    $display("%h", wide);
    $display("%b", $stamp(1) === {62'h2000000000000000, 2'bxz});
  end
endmodule
"""
        for tier in ('vm', 'native'):
            cases.append(('array_sections_' + tier, section_source,
                          'sections ok\n7 001000xz 001011xz 8\n4294967305 4294967305 -1.25 0.50\n'
                          '-12 -1 4294967297 1.25\n',
                          sections, ('--tier=' + tier,)))
            cases.append(('time_function_' + tier, time_source, '08000000200000014\n1\n',
                          registration, ('--tier=' + tier,)))
            cases.append(('registration_' + tier, registration_source,
                          'ticket 1\nticket 2\nclear\nticket 1\nchange 19\n',
                          registration, ('--tier=' + tier,)))
            cases.append(('channels_' + tier, channel_source, '/end\nn=42\ncomplete\n',
                          channels, ('--tier=' + tier, '--logfile', 'current.log')))
        # Bind the same calls through each public entry point (36.12.2.1).
        mode_source = """module drive(output wire p);
  assign p = 1'b1;
endmodule
module top;
  interconnect n;
  drive u(n);
  initial $mode;
endmodule
"""
        for edition, mode in [('1364v1995', 1), ('1364v2001', 2), ('1364v2005', 3),
                              ('1800v2005', 4), ('1800v2009', 5), ('1800v2012', 0), ('', 0)]:
            label = 'mode_' + (edition or 'default')
            selected = root / (label + '.vpi')
            flags = ['-DVPI_COMPATIBILITY_VERSION_' + edition + '=1'] if edition else []
            build_plugin(args.cc, ROOT / 'tests/probes/vpi/compatibility.c', selected, flags)
            # An interconnect appears as a net to a 1364 application (37.16).
            kind = 36 if edition.startswith('1364') else 533
            for tier in ('vm', 'native'):
                cases.append((label + '_' + tier, mode_source,
                              f'mode {mode} module 1 net {kind} again {mode}\n',
                              selected, ('--tier=' + tier,)))
        cases.extend(default_edition_cases(args, root, mode_source))
        cases.extend(version_cases(args, root, results))
        cases.extend(interface_cases(args, root))
        for name,source,expected,selected,options in cases:
            if args.case and name not in args.case:continue
            path=root/(name+'.sv');path.write_text(source)
            ran=bounded_run.run([exe,*options,'--vpi='+str(selected),str(path),'+vpi_probe=42'],cwd=root,timeout=30)
            diagnostics='\n'.join(line for line in ran.stderr.splitlines() if not line.startswith('kirimasim: info:'))
            output_ok=ran.stdout.startswith(expected) and 'echo ' not in ran.stdout and 'foreign.object ' in ran.stdout if name=='dump_compile_only' else ran.stdout==expected
            passed=ran.returncode==0 and output_ok and not diagnostics
            if selected == channels:
                log = root / options[-1]
                passed = passed and log.read_text() == expected
                log.unlink(missing_ok=True)
            results.append({'name':name,'passed':passed,'exit':ran.returncode,'stdout':ran.stdout,'diagnostics':diagnostics.replace(tmp,'<probe>')})
            print(f'{name}: {"passed" if passed else "FAILED"}',flush=True)
            if not passed:print(f'expected={expected!r}\nactual={ran.stdout!r}\n{diagnostics}',flush=True)
        # Loader failures must remain input errors; ordered startup is observable.
        loader_source=root/'loader.c'
        loader_plugins=[]
        for label in ('A','B'):
            loader_source.write_text('#include <vpi_user.h>\nstatic void start(void){vpi_printf("'+label+'\\n");}\nvoid (*vlog_startup_routines[])(void)={start,0};\n')
            output=root/(label+'.vpi');build_plugin(args.cc,loader_source,output);loader_plugins.append(output)
        empty=root/'empty.vpi';loader_source.write_text('int ordinary_symbol(void){return 0;}\n');build_plugin(args.cc,loader_source,empty)
        collision=root/'collision.vpi'
        loader_source.write_text('#include <vpi_user.h>\nstatic PLI_INT32 call(PLI_BYTE8*p){(void)p;return 0;}\nstatic void start(void){s_vpi_systf_data d={0};d.type=vpiSysTask;d.tfname="$display";d.calltf=call;vpi_register_systf(&d);}\nvoid (*vlog_startup_routines[])(void)={start,0};\n')
        build_plugin(args.cc,loader_source,collision)
        design=root/'loader.sv';design.write_text('module top;endmodule\n')
        loader_cases=[
            ('empty_edition', ['--vpi-default='], 2, '', 'needs a VPI edition'),
            ('unknown_edition', ['--vpi-default=1364v2023'], 2, '', 'needs a VPI edition'),
            ('repeated_edition', ['--vpi-default=1800v2023', '--vpi-default=1364v1995'],
             2, '', 'only once'),
            ('startup_order',[*("--vpi="+str(p) for p in loader_plugins)],0,'A\nB\n',''),
            ('missing_plugin',['--vpi='+str(root/'missing.vpi')],2,'','cannot load VPI plugin'),
            ('empty_path',['--vpi='],2,'','nonempty path'),
            ('missing_startup',['--vpi='+str(empty)],2,'','no vlog_startup_routines'),
            ('duplicate_registration',['--vpi='+str(plugin),'--vpi='+str(plugin)],2,'','duplicate VPI system routine'),
            ('builtin_collision',['--vpi='+str(collision)],0,'',''),
        ]
        for name,options,status,expected,message in loader_cases:
            if args.case and name not in args.case:continue
            ran=bounded_run.run([exe,*options,str(design)],cwd=root,timeout=30)
            diagnostics='\n'.join(line for line in ran.stderr.splitlines() if not line.startswith('kirimasim: info:'))
            passed=ran.returncode==status and ran.stdout==expected and (message in diagnostics if message else not diagnostics)
            results.append({'name':name,'passed':passed,'exit':ran.returncode,'stdout':ran.stdout,'diagnostics':ran.stderr.replace(tmp,'<probe>')})
            print(f'{name}: {"passed" if passed else "FAILED"}',flush=True)
            if not passed:print(f'{ran.stdout!r}\n{ran.stderr}',flush=True)
        if args.report:
            args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(results,indent=2)+'\n')
    failures=[row['name'] for row in results if not row['passed']]
    print(f'native VPI: {len(results)-len(failures)}/{len(results)} passed')
    return 1 if failures else 0


if __name__=='__main__':raise SystemExit(main())
