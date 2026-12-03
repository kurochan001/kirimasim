#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Check normal process exit after constrained randomization (IEEE 1800-2023 18.6.1)."""

import itertools
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run


def main(binary):
    with tempfile.TemporaryDirectory() as work:
        design = Path(work) / "top.sv"
        # The 3-bit problem is enumerated exactly. The 32-bit problem calls Z3.
        # A failed solve returns zero and preserves the previous value.
        for width, satisfiable, finish in itertools.product((3, 32), (False, True), (False, True)):
            design.write_text(f"""\
class packet;
    rand bit [{width - 1}:0] value;
    constraint fixed_value {{ value == 5; {"value == 4;" if not satisfiable else ""} }}
endclass
module top;
    packet item;
    int success;
    initial begin
        item = new;
        item.value = 2;
        success = item.randomize();
        $display("%0d %0d", success, item.value);
        {"$finish;" if finish else ""}
    end
endmodule
""")
            expected = "1 5\n" if satisfiable else "0 2\n"
            result = bounded_run.run([binary, "--seed=73", design.name], cwd=work, timeout=30)
            if result.returncode or result.stdout != expected:
                print(f"width={width}, satisfiable={satisfiable}, finish={finish}: "
                      f"exit {result.returncode}, stdout {result.stdout!r}\n{result.stderr}",
                      file=sys.stderr)
                return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(str(Path(sys.argv[1]).resolve())))
