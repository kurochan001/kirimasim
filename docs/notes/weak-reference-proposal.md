# `std::weak_reference`

[日本語](weak-reference-proposal.ja.md)

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is the second part of group 2 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results: 20 tests.

## What was missing

IEEE 1800-2023 8.30 adds a class to the package `std` whose objects refer to another object without keeping it. The heap has had such references since P5, with instructions in SIR and their execution in the VM, but `front` reported every use of the class.

```systemverilog
weak_reference #(node) cache[int];   // finds a node again, does not keep it

function node find(int id);
    if (cache.exists(id) && cache[id].get() != null) return cache[id].get();
    return null;
endfunction
```

## Rules

| Question | Rule | Ground |
| --- | --- | --- |
| When does `get` give null? | After `clear`, for a referent that was null, and once a collection has found that nothing else holds the referent. Until then it gives the object, also when no handle refers to it any more | 8.30.3; UNSPECIFIED_BEHAVIOR J6. The standard leaves the time open |
| When does a collection run? | When the heap has grown enough, or at each safe point with `--collect=every-safe-point`, the same way in every run of the same input. `--collect` can so show a design that wrongly counts on `get` | RUNTIME_ABI 6 |
| What is `get_id`? | A number for the object that stays the same for its life, is not given to another object, and does not depend on the class of the handle. Null has 0 | 8.30.5 |
| Does a wait on `get` wake? | Yes: `wait (r.get() == null)` and `@(r.get())` hear of `clear` and of a collection, at the safe point at which it ran | 9.4.2, 9.4.3 |
| What is an event of `@(handle)`? | A change to another object or to null. A change of the object's properties is none | 9.4.2: the expression's value is the handle |
| May a class be derived from it? | Not yet: it is reported | The object of such a class would have fields and a referent |

## Where the meaning is

- `Lowerer::lowerWeakMethod` gives the four methods as one instruction each (SIR_SPEC 7.9).
- `Lowerer::watchedType` says what an event control watches, for statements and for nonblocking assignments.
- `Heap::collect` clears the references and notes which ones. `Heap::announceCleared` tells the waits when the collection is over, so that no user code runs during it.

The runtime ABI does not change.

## Result, 2026-12-25

- `cli/weak_references` checks 122 designs: nine places that hold the reference, thirteen uses, with collections at every safe point and under memory pressure, on the VM and in native execution, the two errors for a null handle, and a class whose static method is its only use.
- Of the 20 tests, 14 pass. One needs the constraint solver, two need `ref` arguments that refer to a class property, two need the type operator as an operand, and one looks for the letters "warn" in the output, where its own file name has them.
