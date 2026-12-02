# P5.1 proposal: containers of structures as subroutine arguments

[日本語](p5-struct-container-arguments-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `91df496c`. Status: **approved by the maintainer on 2026-12-02**, as recommended below. It amends SIR_SPEC 8 as given in "Specification changes".

## Why

A queue, dynamic array or associative array whose elements are unpacked structures can be a variable and a class property ([containers of structures](p5-struct-containers-proposal.md)), but not a subroutine argument: `function f(op_t q[$])` and `ref op_t q[$]` are reported as "type 'struct{...}'". Two of the four P5.1 places that UVM's short sets still reach are such arguments: the pure virtual `uvm_reg_adapter::order(ref uvm_reg_bus_op q[$])`, the first blocker of stage 6, and the task `uvm_reg_map::perform_accesses(ref uvm_reg_bus_op accesses[$], ...)` ([ledger](p5-uvm-bringup.md)).

## The rules

1800-2023 13.5: input arguments are copied in at the call, output arguments copied out on return, inout both, and `ref` arguments refer to the actual; 13.5.2 requires a `ref` actual of an equivalent type. Nothing in the standard depends on how kirimasim lays such a container out.

SIR already lays a container of structures out as one container per innermost member (SIR_SPEC 4.2), and already splits a structure argument into one argument per leaf, a `ref` structure into one reference per leaf (SIR_SPEC 8). The rule here applies the second to the first: an argument whose type is a dynamic container of unpacked structures becomes one argument per member container, named `<argument>.<member>` in the leaf order of 4.2, each with the formal's direction and the member container's type.

- **input:** each member container of the actual is copied at the call, as an input container argument is.
- **output, inout:** each member container is copied back on return, the target found when the copy back runs (SIR_SPEC 8); an inout first copies each in.
- **ref, const ref:** a reference to each member container of the actual, which is a variable, an automatic variable or a `ref` formal of the same type; a class property as such an actual stays unsupported, as for other `ref` actuals of a task.
- **Virtual methods:** a slot lists the member arguments as it lists the leaves of a structure argument, so every override has them.

Values of such types returned by functions, `%p` of them, and the locator methods on them stay unsupported, each a proposal of its own.

## Where it is implemented

- `front`: the parameters of a subroutine (`lower_sub.cpp`), the arguments of a call, the parameters of a virtual slot (`virtualSlotOf`) and the captures of a fork take one entry per member container, as they do for structure leaves; the body reaches the member containers through the same storage as for automatic containers of structures, through references for `ref` formals.
- `sir`, `kernel`, `vm`: nothing; the arguments are ordinary container and reference arguments.

## Specification changes

SIR_SPEC 8, after the bullet on `ref` structure arguments: "An argument whose type is a dynamic container of unpacked structures (4.2) is split the same way (approved 2026-12-02): one argument per member container, named `<argument>.<member>` in the leaf order of 4.2, with the formal's direction and the member container's type; a `ref` or `const ref` one is a reference to each member container of the actual. Function results of such types stay unsupported."

## Tests

A generated matrix (`tools/gen_struct_container_argument_matrix.py`, in `tests/suite/proc/`): the container (queue, dynamic array, associative array indexed by `int`) × the direction (input, output, inout, ref, const ref) × the callee (an automatic function, an automatic task that waits, a static function where the direction allows it, a class method, a virtual method called through a base handle) × what is checked (the callee reads sizes and members; writes by the callee are seen by the caller only as the direction says; for `ref`, a change the caller makes while a task waits is seen by the task). Mutants: the member arguments of a call in the wrong order; a `ref` member taken as a copy.

## Recommendation

Implement as described.
