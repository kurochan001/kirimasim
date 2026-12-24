#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the object model of VPI (VPI_SPEC.md, "The object model"):
places x statements, and kinds of structural objects x scopes.

Each statement and each structural item is written once, beside the tree that
the diagrams of IEEE 1800-2023 37 give it. A place puts its own objects around
all the statements, so the same statement has the same objects everywhere.
tests/probes/vpi/object_model.c writes the tree of a design."""

DECLARATIONS = '''\
  logic clk = 0, a = 1, b = 0, c;
  logic [7:0] v = 8'ha5, w = 8'h3c;
  logic [3:0] i = 2;
  int n = 2, arr[4] = '{7, 8, 9, 10}, q[$] = '{5}, m[2][3];
  logic [7:0] mem[4] = '{1, 2, 3, 4};
  wire [7:0] net;
  event ev;
  real r = 1.5;
  string text;
  parameter P = 3;
  typedef struct packed {logic [3:0] hi, lo;} pair_t;
  pair_t pair = 8'h9e;
  typedef union tagged {int Num; void Empty;} opt_t;
  opt_t opt = tagged Num 4;
  typedef struct {int x, y;} point_t;
  point_t point = '{1, 2};
  task tk(input int x);
    n = x;
  endtask
  function int fn(input int x);
    return x + 1;
  endfunction
'''.splitlines()


def assign(left, right, op='AssignmentOp', blocking=1):
    return f'Assignment op={op} blocking={blocking} lhs={left} rhs={right}'


def operation(text, op, *operands):
    return f'(Operation `{text}` {op}{" " if operands else ""}{",".join(operands)})'


# (name, needs time, source lines, [(line, depth, text)]). The names that a
# select shows after `=` are the values at the time of the walk.
STATEMENTS = []


def statement(name, source, *tree, timed=False):
    lines = source.split('\n')
    rows = [row if isinstance(row, tuple) else (0, 0, row) for row in tree]
    STATEMENTS.append((name, timed, lines, rows))


# Assignments (37.64) and the operators (37.59, Table 11-2).
statement('assign', 'w = v;', assign('Reg:w', 'Reg:v'))
statement('nonblocking', 'w <= v;', assign('Reg:w', 'Reg:v', blocking=0))
for sign, op in (('+', 'AddOp'), ('-', 'SubOp'), ('*', 'MultOp'), ('/', 'DivOp'), ('%', 'ModOp'),
                 ('&', 'BitAndOp'), ('|', 'BitOrOp'), ('^', 'BitXorOp'), ('<<', 'LShiftOp'),
                 ('>>', 'RShiftOp'), ('<<<', 'ArithLShiftOp'), ('>>>', 'ArithRShiftOp')):
    statement(f'compound_{op}', f'w {sign}= v;', assign('Reg:w', 'Reg:v', op))
    statement(f'binary_{op}', f'w = v {sign} i;',
              assign('Reg:w', operation(f'v {sign} i', op, 'Reg:v', 'Reg:i')))
for sign, op in (('==', 'EqOp'), ('!=', 'NeqOp'), ('===', 'CaseEqOp'), ('!==', 'CaseNeqOp'),
                 ('==?', 'WildEqOp'), ('!=?', 'WildNeqOp'), ('<', 'LtOp'), ('<=', 'LeOp'),
                 ('>', 'GtOp'), ('>=', 'GeOp'), ('&&', 'LogAndOp'), ('||', 'LogOrOp'),
                 ('->', 'ImplyOp'), ('<->', 'IffOp'), ('**', 'PowerOp'),
                 ('~^', 'BitXNorOp')):
    statement(f'binary_{op}', f'w = v {sign} i;' if sign != '->' else 'w = (v -> i);',
              assign('Reg:w', operation(f'v {sign} i', op, 'Reg:v', 'Reg:i')))
for sign, op in (('-', 'MinusOp'), ('+', 'PlusOp'), ('!', 'NotOp'), ('~', 'BitNegOp'),
                 ('&', 'UnaryAndOp'), ('~&', 'UnaryNandOp'), ('|', 'UnaryOrOp'),
                 ('~|', 'UnaryNorOp'), ('^', 'UnaryXorOp'), ('~^', 'UnaryXNorOp')):
    statement(f'unary_{op}', f'w = {sign}v;', assign('Reg:w', operation(sign + 'v', op, 'Reg:v')))
for source, op in (('n++;', 'PostIncOp'), ('n--;', 'PostDecOp'), ('++n;', 'PreIncOp'),
                   ('--n;', 'PreDecOp')):
    statement(op, source, f'Assignment op={op} blocking=1 lhs=IntVar:n')
statement('precedence', 'w = (v + i) * w - (v - i);',
          assign('Reg:w', operation('(v + i) * w - (v - i)', 'SubOp',
                                    operation('(v + i) * w', 'MultOp',
                                              operation('v + i', 'AddOp', 'Reg:v', 'Reg:i'),
                                              'Reg:w'),
                                    operation('v - i', 'SubOp', 'Reg:v', 'Reg:i'))))
statement('needless_parentheses', 'w = ((v) & (i & w));',
          assign('Reg:w', operation('v & (i & w)', 'BitAndOp', 'Reg:v',
                                    operation('i & w', 'BitAndOp', 'Reg:i', 'Reg:w'))))
statement('conditional', 'w = a ? v : i;',
          assign('Reg:w', operation('a ? v : i', 'ConditionOp', 'Reg:a', 'Reg:v', 'Reg:i')))
statement('concatenation', 'w = {i, a, b};',
          assign('Reg:w', operation('{i, a, b}', 'ConcatOp', 'Reg:i', 'Reg:a', 'Reg:b')))
statement('replication', 'w = {2{i}};',
          assign('Reg:w', operation('{2{i}}', 'MultiConcatOp', 'Constant:2', 'Reg:i')))
statement('concatenated_target', '{a, b} = i;',
          assign(operation('{a, b}', 'ConcatOp', 'Reg:a', 'Reg:b'), 'Reg:i'))
statement('inside', 'w = v inside {i, [1:3]};',
          assign('Reg:w', operation('v inside {i, [1:3]}', 'InsideOp', 'Reg:v', 'Reg:i',
                                    '(Range size=3 left=Constant:1 right=Constant:3)')))
statement('real_operand', 'r = r * 2.5;',
          assign('RealVar:r', operation('r * 2.5', 'MultOp', 'RealVar:r', 'Constant:2.5')))
statement('parameter_operand', 'n = P + 1;',
          assign('IntVar:n', operation('P + 1', 'AddOp', 'Parameter:P', 'Constant:1')))
statement('based_constants', "w = 8'hA5 ^ 4'b1x0z ^ 'o17 ^ '1;",
          assign('Reg:w', operation("8'hA5 ^ 4'b1x0z ^ 'o17 ^ '1", 'BitXorOp',
                                    operation("8'hA5 ^ 4'b1x0z ^ 'o17", 'BitXorOp',
                                              operation("8'hA5 ^ 4'b1x0z", 'BitXorOp',
                                                        "Constant:8'hA5", "Constant:4'b1x0z"),
                                              "Constant:'o17"), "Constant:'1")))

# Selects (37.17, 37.19, 37.58): a variable index is read when it is asked.
statement('bit_select', 'c = v[2];',
          assign('Reg:c', '(BitSelect:v[2]=1 of=Reg:v at=Constant:2 constant=1)'))
statement('bit_select_variable', 'c = v[i];',
          assign('Reg:c', '(BitSelect:v[i]=1 of=Reg:v at=Reg:i constant=0)'))
statement('bit_select_net', 'c = net[1];',
          assign('Reg:c', '(BitSelect:net[1]=z of=Net:net at=Constant:1 constant=1)'))
statement('element', 'n = arr[1];',
          assign('IntVar:n', '(VarSelect:arr[1]=00000008 of=RegArray:arr at=Constant:1 constant=1)'))
statement('element_variable', 'n = arr[n];',
          assign('IntVar:n', '(VarSelect:arr[n]=00000009 of=RegArray:arr at=IntVar:n constant=0)'))
statement('element_two_dimensions', 'm[1][n] = 0;',
          assign('(VarSelect:m[1][n]=00000000 of=RegArray:m at=IntVar:n,Constant:1 constant=0)',
                 'Constant:0'))
statement('bit_of_element', 'c = mem[i][0];',
          assign('Reg:c', '(BitSelect:mem[i][0]=1 of=(VarSelect:mem[i]=03 of=RegArray:mem at=Reg:i '
                 'constant=0) at=Constant:0 constant=0)'))
statement('element_of_queue', 'n = q[0];',
          assign('IntVar:n', '(VarSelect:q[0]=00000005 of=RegArray:q at=Constant:0 constant=0)'))
statement('part_select', 'w = v[5:2];',
          assign('Reg:w', '(PartSelect=9 of=Reg:v left=Constant:5 right=Constant:2 constant=1)'))
statement('part_select_up', 'w = v[i+:3];',
          assign('Reg:w', '(IndexedPartSelect=1 of=Reg:v base=Reg:i width=Constant:3 type=PosIndexed '
                 'constant=0)'))
statement('part_select_down', 'v[7-:4] = i;',
          assign('(IndexedPartSelect=a of=Reg:v base=Constant:7 width=Constant:4 type=NegIndexed '
                 'constant=1)', 'Reg:i'))

# Branches (37.71, 37.72).
statement('if', 'if (a) w = v;', 'If qualifier=0 if=Reg:a', (0, 1, assign('Reg:w', 'Reg:v')))
statement('if_else', 'if (a) w = v;\nelse w = i;', 'IfElse qualifier=0 if=Reg:a',
          (0, 1, assign('Reg:w', 'Reg:v')), (1, 1, 'else:' + assign('Reg:w', 'Reg:i')))
statement('if_unique', 'unique if (a) w = v;\nelse if (b) w = i;', 'IfElse qualifier=1 if=Reg:a',
          (0, 1, assign('Reg:w', 'Reg:v')), (1, 1, 'else:If qualifier=0 if=Reg:b'),
          (1, 2, assign('Reg:w', 'Reg:i')))
statement('if_empty', 'if (a)\n;', 'If qualifier=0 if=Reg:a', (1, 1, 'NullStmt'))
statement('case', 'case (i)\n1, 2: w = v;\ndefault: w = i;\nendcase',
          'Case type=CaseExact qualifier=0 of=Reg:i',
          (1, 1, 'CaseItem when=Constant:1,Constant:2'), (1, 2, assign('Reg:w', 'Reg:v')),
          (2, 1, 'CaseItem'), (2, 2, assign('Reg:w', 'Reg:i')))
statement('casez', "priority casez (i)\n4'b1?: w = v;\nendcase",
          'Case type=CaseZ qualifier=2 of=Reg:i', (1, 1, "CaseItem when=Constant:4'b1?"),
          (1, 2, assign('Reg:w', 'Reg:v')))
statement('casex', "casex (i)\n4'b1x: w = v;\nendcase",
          'Case type=CaseX qualifier=0 of=Reg:i', (1, 1, "CaseItem when=Constant:4'b1x"),
          (1, 2, assign('Reg:w', 'Reg:v')))
statement('case_inside', 'case (i) inside\n[1:2]: w = v;\nendcase',
          'Case type=CaseExact qualifier=16 of=Reg:i',
          (1, 1, 'CaseItem when=(Range size=2 left=Constant:1 right=Constant:2)'),
          (1, 2, assign('Reg:w', 'Reg:v')))
statement('case_matches', 'case (opt) matches\ntagged Num .k: n = k;\ntagged Empty: n = 0;\nendcase',
          'Case type=CaseExact qualifier=4 of=UnionVar:opt',
          (1, 1, 'CaseItem when=(TaggedPattern:Num of=AnyPattern:k)'),
          (1, 2, assign('IntVar:n', 'IntVar:k')),
          (2, 1, 'CaseItem when=(TaggedPattern:Empty)'), (2, 2, assign('IntVar:n', 'Constant:0')))

# Loops (37.67, 37.68, 37.73 to 37.75).
statement('for', 'for (n = 0; n < 3; n++) w = v;',
          'For local=0 while=' + operation('n < 3', 'LtOp', 'IntVar:n', 'Constant:3'),
          (0, 1, 'init:' + assign('IntVar:n', 'Constant:0')),
          (0, 1, 'step:Assignment op=PostIncOp blocking=1 lhs=IntVar:n'),
          (0, 1, assign('Reg:w', 'Reg:v')))
statement('for_local', 'for (int k = 0, l = 1; k < 3; k++, l += 2) w = l;',
          'For local=1 while=' + operation('k < 3', 'LtOp', 'IntVar:k', 'Constant:3'),
          (0, 1, 'init:' + assign('IntVar:k', 'Constant:0')),
          (0, 1, 'init:' + assign('IntVar:l', 'Constant:1')),
          (0, 1, 'step:Assignment op=PostIncOp blocking=1 lhs=IntVar:k'),
          (0, 1, 'step:' + assign('IntVar:l', 'Constant:2', 'AddOp')),
          (0, 1, assign('Reg:w', 'IntVar:l')))
statement('foreach', 'foreach (m[j, k]) n = j;',
          'ForeachStmt in=RegArray:m over=IntVar:j,IntVar:k',
          (0, 1, assign('IntVar:n', 'IntVar:j')))
statement('while', 'while (n > 0) n--;',
          'While while=' + operation('n > 0', 'GtOp', 'IntVar:n', 'Constant:0'),
          (0, 1, 'Assignment op=PostDecOp blocking=1 lhs=IntVar:n'))
statement('do_while', 'do n--; while (n > 0);',
          'DoWhile while=' + operation('n > 0', 'GtOp', 'IntVar:n', 'Constant:0'),
          (0, 1, 'Assignment op=PostDecOp blocking=1 lhs=IntVar:n'))
statement('repeat', 'repeat (3) begin\nif (a) continue;\nbreak;\nend',
          'Repeat times=Constant:3', (0, 1, 'Begin'), (1, 2, 'If qualifier=0 if=Reg:a'),
          (1, 3, 'Continue'), (2, 2, 'Break'))
statement('forever', 'forever break;', 'Forever', (0, 1, 'Break'))

# Blocks (37.12, 37.63).
statement('begin', 'begin\nw = v;\nw = i;\nend', 'Begin', (1, 1, assign('Reg:w', 'Reg:v')),
          (2, 1, assign('Reg:w', 'Reg:i')))
statement('begin_empty', 'begin end', 'Begin')
statement('begin_with_variable', 'begin\nautomatic int z = 1;\nn = z;\nend', 'Begin',
          (2, 1, assign('IntVar:n', 'IntVar:z')))
statement('begin_named', 'begin : inner\nw = v;\nend', 'NamedBegin:inner',
          (1, 1, assign('Reg:w', 'Reg:v')))
statement('begin_nested', 'begin : outer\nbegin\nautomatic int z = 1;\nbegin : deep\nn = z;\nend\nend\nend',
          'NamedBegin:outer', (1, 1, 'Begin'), (3, 2, 'NamedBegin:deep'),
          (4, 3, assign('IntVar:n', 'IntVar:z')))
statement('fork_none', 'fork\nw = v;\njoin_none', 'Fork type=JoinNone',
          (1, 1, assign('Reg:w', 'Reg:v')), timed=True)
statement('fork_join', 'fork : both\nw = v;\nw = i;\njoin', 'NamedFork:both type=Join',
          (1, 1, assign('Reg:w', 'Reg:v')), (2, 1, assign('Reg:w', 'Reg:i')), timed=True)
statement('fork_any', 'fork\nw = v;\njoin_any', 'Fork type=JoinAny',
          (1, 1, assign('Reg:w', 'Reg:v')), timed=True)

# Timing (37.61, 37.65, 37.66, 37.69).
statement('delay', '#2 w = v;', 'DelayControl by=Constant:2', (0, 1, assign('Reg:w', 'Reg:v')),
          timed=True)
statement('delay_alone', '#(n + 1);',
          'DelayControl by=' + operation('n + 1', 'AddOp', 'IntVar:n', 'Constant:1'),
          (0, 1, 'NullStmt'), timed=True)
statement('event', '@(posedge clk) w = v;',
          'EventControl at=' + operation('posedge clk', 'PosedgeOp', 'Reg:clk'),
          (0, 1, assign('Reg:w', 'Reg:v')), timed=True)
statement('event_list', '@(negedge clk or a);',
          'EventControl at=' + operation('negedge clk or a', 'EventOrOp',
                                         operation('negedge clk', 'NegedgeOp', 'Reg:clk'),
                                         'Reg:a'), (0, 1, 'NullStmt'), timed=True)
statement('event_named', '@ev;', 'EventControl at=NamedEvent:ev', (0, 1, 'NullStmt'),
          timed=True)
statement('delay_inside', 'w = #2 v;', assign('Reg:w', 'Reg:v'),
          (0, 1, 'delay:DelayControl by=Constant:2'), timed=True)
statement('event_inside', 'w <= @(posedge clk) v;', assign('Reg:w', 'Reg:v', blocking=0),
          (0, 1, 'event:EventControl at=' + operation('posedge clk', 'PosedgeOp', 'Reg:clk')),
          timed=True)
statement('repeat_inside', 'w = repeat (3) @(posedge clk) v;', assign('Reg:w', 'Reg:v'),
          (0, 1, 'repeat:RepeatControl times=Constant:3'),
          (0, 2, 'EventControl at=' + operation('posedge clk', 'PosedgeOp', 'Reg:clk')), timed=True)
statement('wait', 'wait (a) w = v;', 'Wait for=Reg:a', (0, 1, assign('Reg:w', 'Reg:v')), timed=True)
statement('wait_fork', 'wait fork;', 'WaitFork', timed=True)
statement('wait_order', 'wait_order (ev, ev) w = v;\nelse w = i;',
          'OrderedWait for=NamedEvent:ev,NamedEvent:ev', (0, 1, assign('Reg:w', 'Reg:v')),
          (1, 1, 'else:' + assign('Reg:w', 'Reg:i')), timed=True)
statement('trigger', '-> ev;', 'EventStmt blocking=1 event=NamedEvent:ev')
statement('trigger_nonblocking', '->> ev;', 'EventStmt blocking=0 event=NamedEvent:ev')

# The rest (37.60, 37.76 to 37.79) and calls (37.42).
statement('empty', ';', 'NullStmt')
statement('labelled', 'here: w = v;', assign('Reg:w', 'Reg:v').replace('Assignment', 'Assignment:here', 1))
statement('disable_fork', 'disable fork;', 'DisableFork', timed=True)
statement('disable', 'begin : self\ndisable self;\nend', 'NamedBegin:self',
          (1, 1, 'Disable scope=NamedBegin:self'))
statement('procedural_assign', 'assign w = v;', 'AssignStmt lhs=Reg:w rhs=Reg:v')
statement('deassign', 'deassign w;', 'Deassign lhs=Reg:w')
statement('force', 'force net = v;', 'Force lhs=Net:net rhs=Reg:v')
statement('release', 'release net;', 'Release lhs=Net:net')
statement('assert', 'assert (a) w = v;\nelse w = i;', 'ImmediateAssert of=Reg:a',
          (0, 1, assign('Reg:w', 'Reg:v')), (1, 1, 'else:' + assign('Reg:w', 'Reg:i')))
statement('assume', 'assume (a);', 'ImmediateAssume of=Reg:a')
statement('cover', 'cover (a) w = v;', 'ImmediateCover of=Reg:a', (0, 1, assign('Reg:w', 'Reg:v')))
statement('task_call', 'tk(v + 1);',
          'TaskCall task=Task:tk with=' + operation('v + 1', 'AddOp', 'Reg:v', 'Constant:1'),
          timed=True)
statement('function_call', 'n = fn(fn(n));',
          assign('IntVar:n', '(FuncCall function=Function:fn with=(FuncCall function=Function:fn '
                 'with=IntVar:n))'))
statement('void_call', "void'(fn(n));", 'FuncCall function=Function:fn with=IntVar:n')
statement('system_call', '$swrite(text, "%0d", n);',
          'SysTaskCall:$swrite with=StringVar:text,Constant:"%0d",IntVar:n')
statement('system_function', 'n = $clog2(v);', assign('IntVar:n', '(SysFuncCall:$clog2 with=Reg:v)'))

# Where the statements go: the source around them, the objects it puts around
# their trees, and whether they may take time. No statement runs before the
# walk, which is at time 1.
LATE = 'DelayControl by=Constant:9'
PLACES = (
    ('initial', ('  initial #9 begin',), ('  end',), ('Initial', LATE, 'Begin'), True),
    ('initial_named', ('  initial #9 begin : body',), ('  end',),
     ('Initial', LATE, 'NamedBegin:body'), True),
    ('initial_fork', ('  initial #9 fork',), ('  join',), ('Initial', LATE, 'Fork type=Join'), True),
    ('always', ('  always @(posedge clk) begin',), ('  end',),
     ('Always type=Always',
      'EventControl at=' + operation('posedge clk', 'PosedgeOp', 'Reg:clk'), 'Begin'), True),
    ('final', ('  final begin',), ('  end',), ('Final', 'Begin'), False),
    ('task', ('  task static place;',), ('  endtask',), ('Task:place', 'Begin'), True),
    ('task_automatic', ('  task automatic place;',), ('  endtask',), ('Task:place', 'Begin'), True),
    ('function', ('  function void place;',), ('  endfunction',), ('Function:place', 'Begin'), False),
    ('generate', ('  if (1) begin : g', '  initial #9 begin'), ('  end', '  end'),
     ('Initial', LATE, 'Begin'), True),
    ('generate_loop', ('  for (genvar gv = 0; gv < 1; gv++) begin : g', '  initial #9 begin'),
     ('  end', '  end'), ('Initial', LATE, 'Begin'), True),
)

# The items of a module (37.10, 37.11, 37.35, 37.36, 37.47).
ITEMS = []


def item(kind, name, source, *tree):
    ITEMS.append((kind, name, source, [row if isinstance(row, tuple) else (0, row) for row in tree]))


def continuous(left, right, strengths=('StrongDrive', 'StrongDrive'), declared=0, delay=None):
    return (f'ContAssign strength0={strengths[0]} strength1={strengths[1]} declared={declared} '
            + (f'delay={delay} ' if delay else '') + f'lhs={left} rhs={right}')


def terms(*directions_and_nets):
    return 'terms=' + ','.join(f'(PrimTerm index={i} direction={way} to={net})'
                               for i, (way, net) in enumerate(directions_and_nets))


def constants(*values):
    return '(Operation `(null)` ListOp ' + ','.join(f'Constant:{v}' for v in values) + ')'


item('assign', 'plain', 'wire [7:0] x1; assign x1 = v;', continuous('Net:x1', 'Reg:v'))
item('assign', 'strengths', 'wire [7:0] x2; assign (pull1, weak0) x2 = v;',
     continuous('Net:x2', 'Reg:v', ('WeakDrive', 'PullDrive')))
item('assign', 'delay', 'wire [7:0] x3; assign #3 x3 = v;',
     continuous('Net:x3', 'Reg:v', delay='Constant:3'))
item('assign', 'delays', 'wire [7:0] x4; assign #(1, 2, 3) x4 = v;',
     continuous('Net:x4', 'Reg:v', delay=constants(1, 2, 3)))
item('assign', 'part', 'wire [7:0] x5; assign x5[3:0] = i;',
     continuous('(PartSelect=2 of=Net:x5 left=Constant:3 right=Constant:0 constant=1)', 'Reg:i'))
item('assign', 'declaration', 'wire [7:0] x6 = v;', continuous('Net:x6', 'Reg:v', declared=1))
item('assign', 'variable', 'logic [7:0] x7; assign x7 = v;', continuous('Reg:x7', 'Reg:v'))
item('assign', 'concatenation', 'wire x8, x9; assign {x8, x9} = i;',
     continuous(operation('{x8, x9}', 'ConcatOp', 'Net:x8', 'Net:x9'), 'Reg:i'))
GATES = [(t, 'Gate', 'Output', 2) for t in ('and', 'nand', 'or', 'nor', 'xor', 'xnor')] + [
    (t, 'Gate', 'Output', 2) for t in ('bufif0', 'bufif1', 'notif0', 'notif1')] + [
    (t, 'Gate', 'Output', 1) for t in ('buf', 'not')] + [
    (t, 'Gate', 'Output', 0) for t in ('pullup', 'pulldown')] + [
    (t, 'Switch', 'Output', 2) for t in ('nmos', 'pmos', 'rnmos', 'rpmos')] + [
    (t, 'Switch', 'Output', 3) for t in ('cmos', 'rcmos')] + [
    (t, 'Switch', 'Inout', 1) for t in ('tranif0', 'tranif1', 'rtranif0', 'rtranif1')] + [
    (t, 'Switch', 'Inout', 0) for t in ('tran', 'rtran')]
for t, kind, first, inputs in GATES:
    outputs = 2 if first == 'Inout' else 1
    nets = [f'{t}_{k}' for k in range(outputs)]
    reads = ['a', 'b', 'c'][:inputs]
    item('primitive', t, f'wire {", ".join(nets)}; {t} g_{t}({", ".join(nets + reads)});',
         f'{kind}:g_{t} type={t.capitalize()}Prim inputs={inputs} ' +
         terms(*[(first, 'Net:' + n) for n in nets], *[('Input', 'Reg:' + n) for n in reads]))
item('primitive', 'delays', 'wire y1; and #(1, 2) d1(y1, a, b);',
     f'Gate:d1 type=AndPrim inputs=2 delay={constants(1, 2)} ' +
     terms(('Output', 'Net:y1'), ('Input', 'Reg:a'), ('Input', 'Reg:b')))
item('primitive', 'several_outputs', 'wire y2, y3; not d2(y2, y3, a);',
     'Gate:d2 type=NotPrim inputs=1 ' +
     terms(('Output', 'Net:y2'), ('Output', 'Net:y3'), ('Input', 'Reg:a')))
item('primitive', 'user_defined', 'wire y4; majority d3(y4, a, b, c);',
     'Udp:d3 type=CombPrim definition=majority inputs=3 ' +
     terms(('Output', 'Net:y4'), ('Input', 'Reg:a'), ('Input', 'Reg:b'), ('Input', 'Reg:c')))
item('primitive', 'user_defined_sequential', 'wire y5; holder #4 d4(y5, a, b);',
     'Udp:d4 type=SeqPrim definition=holder inputs=2 delay=Constant:4 ' +
     terms(('Output', 'Net:y5'), ('Input', 'Reg:a'), ('Input', 'Reg:b')))
# 28.3.4 and 29.8: without a name; two of them are two objects.
item('primitive', 'unnamed', 'wire y6, y7; nand (y6, a, b), (y7, b, c);',
     'Gate type=NandPrim inputs=2 ' +
     terms(('Output', 'Net:y6'), ('Input', 'Reg:a'), ('Input', 'Reg:b')),
     'Gate type=NandPrim inputs=2 ' +
     terms(('Output', 'Net:y7'), ('Input', 'Reg:b'), ('Input', 'Reg:c')))
item('primitive', 'user_defined_unnamed', 'wire y8, y9; holder (y8, a, b); majority (y9, a, b, c);',
     'Udp type=SeqPrim definition=holder inputs=2 ' +
     terms(('Output', 'Net:y8'), ('Input', 'Reg:a'), ('Input', 'Reg:b')),
     'Udp type=CombPrim definition=majority inputs=3 ' +
     terms(('Output', 'Net:y9'), ('Input', 'Reg:a'), ('Input', 'Reg:b'), ('Input', 'Reg:c')))
for left, right in ((1, 0), (0, 1), (-1, 1), (2, 2)):
    low = min(left, right)
    size = abs(left - right) + 1
    name = f'r{left}_{right}'.replace('-', 'm')
    step = 1 if left <= right else -1

    def connected(position, letter, kind='Net', size=size, name=name):
        return (f'(BitSelect:{letter}{name}[{size - 1 - position}]=1 of=Net:{letter}{name} '
                f'at=Constant:{size - 1 - position} constant=1)' if size > 1 else
                f'{kind}:{letter}{name}')

    if size == 1:
        continue
    item('array', name,
         f'wire [{size - 1}:0] o{name}; nand e{name}[{left}:{right}](o{name}, a, b);',
         f'GateArray:e{name} size={size} range=(Range size={size} left=Constant:{left} '
         f'right=Constant:{right})',
         *[(1, f'Gate:e{name}[{left + k * step}] type=NandPrim inputs=2 '
            f'index=Constant:{left + k * step} ' +
            terms(('Output', connected(k, 'o')), ('Input', 'Reg:a'), ('Input', 'Reg:b')))
           for k in range(size)])
item('modules', 'array', 'leaf la[2:1](a);',
     'ModuleArray:la size=2 range=(Range size=2 left=Constant:2 right=Constant:1) '
     'members=Module:{scope}.la[2],Module:{scope}.la[1]')
ITEM_PLACES = (('module', (), (), ''), ('generate', ('  if (1) begin : g',), ('  end',), 'g'),
               ('generate_loop', ('  for (genvar gv = 1; gv < 2; gv++) begin : g',), ('  end',),
                'g[1]'))

AROUND = '''\
primitive majority(output o, input a, b, c);
  table 11? : 1; 1?1 : 1; ?11 : 1; 00? : 0; 0?0 : 0; ?00 : 0; endtable
endprimitive
primitive holder(output reg o, input d, e);
  table 11 : ? : 1; 01 : ? : 0; ?0 : ? : -; endtable
endprimitive
module leaf(input x);
endmodule
module top;
  dut u();
  initial #1 begin
    $walk("top.u");
    $finish(0);
  end
endmodule
'''


# VPI_SPEC.md, "The object model": identity, selects, names and delays.
RULES = '''\
package pack;
  int shared = 7;
  function automatic int helper(int x); return x; endfunction
endpackage
module dut;
  import pack::*;
  logic [7:0] v, w, mem [0:3];
  int n = 1, q[];
  wire [7:0] y, z;
  assign #4 y = v;
  assign #(1, 2, 3) z = w;
  wire y1;
  and #5 g(y1, v[0], w[0]);
  initial begin
    v = w + 8'd1;
    w = w + 8'd1;
    mem[n] = 8'h11;
    v[3] = 1'b0;
    q[0] = 1;
    v[7:4] = 4'h3;
    if (v[0]) n = 1;
    begin static int twice = 5; static int single = 1; n = twice; end
    begin static int twice = 6; n = 1; end
    mem[2] = 8'h22;
  end
  function automatic int used(int x); return x + shared; endfunction
  function automatic int unused(int x); return x; endfunction
  initial n = used(helper(1)) - 7;
endmodule
module top;
  dut u();
  initial #1 $rules;
endmodule
'''
RULES_OUTPUT = '''\
instance top
instance pack
instance $unit
subroutine used
subroutine unused
subroutine of the package helper
argument by name: 1
argument outside a call: none
target is the variable: 1
target is itself again: 1
two places: 0
one place: 1
operation: none
no such relation: unsupported VPI iteration for this parent
no else: unsupported VPI handle relation
element: 11 constant 0
after the index changed: 22
write: no error
the array: 5a
outside: none
bit: 1 constant 1
the vector: 3X
dynamic: constant 0
part: 3 constant 1
single: 1
twice: 1
first top.u.twice = 00000005
second top.u.twice = 00000006
one delay: 4 4
three delays: 1 2 3
gate: 5 5
put delays: VPI delays need a module path or a timing check
'''


def design(opening, body, closing):
    """The source, and the line of the first line of `opening`."""
    lines = ['module dut;', *DECLARATIONS]
    first = len(lines) + 1
    return '\n'.join([*lines, *opening, *body, *closing, 'endmodule', AROUND]), first


def declared_subroutines():
    line = {name: n for n, text in enumerate(DECLARATIONS, 2) for name in ('tk', 'fn')
            if f' {name}(' in text}
    return [f'{line["tk"]} Task:tk', f'{line["tk"] + 1} .' + assign('IntVar:n', 'IntVar:x'),
            f'{line["fn"]} Function:fn', f'{line["fn"] + 1} .ReturnStmt value=' +
            operation('x + 1', 'AddOp', 'IntVar:x', 'Constant:1')]


def cases():
    """(name, source, the expected lines)."""
    yield 'rules', RULES, RULES_OUTPUT.splitlines()
    for name, opening, closing, around, timed in PLACES:
        body, rows = [], []
        for kind, needs_time, lines, tree in STATEMENTS:
            # A nonblocking assignment has no effect in a final procedure, and
            # slang leaves it out.
            if (needs_time and not timed) or (name, kind) == ('final', 'nonblocking'):
                continue
            rows += [(len(body) + at, depth, text) for at, depth, text in tree]
            body += lines
        source, first = design(opening, body, closing)
        head = first + len(opening) - 1
        own = [f'{head} ' + '.' * depth + text for depth, text in enumerate(around)]
        own += [f'{head + 1 + at} ' + '.' * (len(around) + depth) + text
                for at, depth, text in rows]
        given = declared_subroutines()
        if name.startswith('generate'):
            expected = given + ['g' if name == 'generate' else 'g[0]'] + own
        elif name.startswith(('task', 'function')):
            expected = given + own
        else:
            expected = own + given
        yield 'statements_' + name, source, expected
    for name, opening, closing, block in ITEM_PLACES:
        order = ('assign', 'primitive', 'array', 'modules')
        source, first = design(opening, ['  ' + row[2] for row in ITEMS], closing)
        scope = 'top.u' + ('.' + block if block else '')
        own = [f'{first + len(opening) + at} ' + '.' * depth + text.replace('{scope}', scope)
               for kind in order for at, row in enumerate(ITEMS) if row[0] == kind
               for depth, text in row[3]]
        # The net of the declarations has no assignment, so it adds no line.
        yield 'items_' + name, source, declared_subroutines() + ([block] if block else []) + own


if __name__ == '__main__':
    import sys
    wanted = sys.argv[1:]
    for case, text, tree in cases():
        if not wanted:
            print(case, len(tree))
        elif case in wanted:
            print(text, *('// ' + row for row in tree), sep='\n')
