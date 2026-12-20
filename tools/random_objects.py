# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Class, container and string programs for random_programs.py."""

import random


class Bag:
    """Reference state for one object. All numbers fit int, all text is ASCII."""

    def __init__(self, rng):
        self.tag = ''.join(rng.choice('ABCD') for _ in range(4))
        self.queue = [rng.randrange(256) for _ in range(rng.randint(1, 4))]
        self.data = [rng.randrange(256) for _ in range(rng.randint(1, 4))]
        self.totals = {"left": 0, "right": 0}

    def init(self, path):
        def values(items):
            return "'{" + ", ".join(map(str, items)) + "}"

        return [f"    {path} = new;",
                f'    {path}.tag = "{self.tag}";',
                f'    {path}.q = {values(self.queue)};',
                f'    {path}.data = {values(self.data)};',
                f'    {path}.totals["left"] = 0;',
                f'    {path}.totals["right"] = 0;']

    def snapshot(self):
        return " ".join(map(str, [self.tag, self.totals["left"], self.totals["right"],
                                  len(self.queue), *self.queue, len(self.data), *self.data]))


def object_program(seed):
    """Seeded transactions on two objects (6.16, 7.5, 7.8, 7.10, 8.5, 13.5.2).

    Keep this random stream separate so every RTL seed retains its program.
    After each transaction observe both objects, including the one that
    should be unchanged. The timed task captures references before the
    caller switches handles. The writes are at different times.
    """
    rng = random.Random(seed)
    bags = [Bag(rng), Bag(rng)]
    lines = ['''class bag;
  string tag;
  int q[$], data[], totals[string];
  function void add(input string key, input int pos);
    totals[key] += data[pos] + tag.getc(pos % tag.len());
    q.push_back(totals[key]);
  endfunction
  function void show();
    $write("%s %0d %0d %0d", tag, totals["left"], totals["right"], q.size());
    foreach (q[i]) $write(" %0d", q[i]);
    $write(" %0d", data.size());
    foreach (data[i]) $write(" %0d", data[i]);
    $display("");
  endfunction
endclass
module top;
  bag b[2], p;
  task automatic change(ref string s, ref int q[$], input int i, input byte c);
    #2;
    q.push_front(s.getc(i));
    s.putc(i, c);
  endtask
  initial begin''', *bags[0].init('b[0]'), *bags[1].init('b[1]')]
    expected = []

    def observe():
        lines.append("    b[0].show(); b[1].show();")
        expected.extend(b.snapshot() for b in bags)

    observe()
    for _ in range(2):
        actions = ["add", "wait", "resize", "copy", "pop", "write", "rotate"]
        rng.shuffle(actions)
        for action in actions:
            n = rng.randrange(2)
            # The two queues together gain one item per round, but
            # either one may be empty when it is time to pop.
            if action == "pop" and not bags[n].queue:
                n = 1 - n
            b = bags[n]
            target = rng.choice(["p", f"b[{n}]"])
            lines.append(f"    p = b[{n}];")
            i = rng.randrange(len(b.data))
            if action == "add":
                key = rng.choice(["left", "right"])
                lines.append(f'    {target}.add("{key}", {i});')
                b.totals[key] += b.data[i] + ord(b.tag[i % len(b.tag)])
                b.queue.append(b.totals[key])
            elif action == "wait":
                j, c = rng.randrange(len(b.tag)), rng.randrange(65, 91)
                lines += ["    fork", f"      change(p.tag, p.q, {j}, {c});",
                          f"      begin #1; p = b[{1 - n}]; end", "    join"]
                b.queue.insert(0, ord(b.tag[j]))
                b.tag = b.tag[:j] + chr(c) + b.tag[j + 1:]
            elif action == "resize":
                size = rng.randint(1, 6)
                lines.append(f"    {target}.data = new[{size}]({target}.data);")
                b.data = (b.data + [0] * size)[:size]
            elif action == "copy":
                lines.append(f"    {target}.data = b[{1 - n}].data;")
                b.data = bags[1 - n].data.copy()
            elif action == "rotate":
                c = rng.choice("WXYZ")
                lines.append(f'    {target}.tag = {{p.tag.substr(1, 3), "{c}"}};')
                b.tag = b.tag[1:] + c
            elif action == "pop":
                end = rng.choice(["front", "back"])
                lines.append(f"    {target}.data[{i}] = p.q.pop_{end}();")
                b.data[i] = b.queue.pop(0 if end == "front" else -1)
            else:
                j, x = rng.randrange(len(b.tag)), rng.randrange(256)
                lines.append(f"    {target}.data[{i}] ^= {x} + p.tag.getc({j});")
                b.data[i] ^= x + ord(b.tag[j])
            observe()
    return "\n".join([*lines, "  end", "endmodule", ""]), "\n".join(expected) + "\n"
