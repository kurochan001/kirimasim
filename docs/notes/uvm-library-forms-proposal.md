# Forms that stop UVM tests — proposal

[日本語](uvm-library-forms-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `6b29ebac3`. Status: **approved on 2026-12-24**, all four [questions](#questions) as recommended. It is the first step of the [order approved on 2026-12-24](feature-gaps.md#order-of-work).

## Summary

The [comparison of features](feature-gaps.md#uvm) found 57 tests of [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) that stop at two missing forms. Looking further changed the picture:

| Part | What is missing | Tests | After it |
| --- | --- | ---: | --- |
| **A** | A call of `pre_randomize` or `post_randomize` that no base class defines | 24 | **All 24 pass** in the prototype |
| **B** | Four forms that `uvm_sequence_library` uses | 33 | None passes until all four are in |

- **Part A is small** and can go in alone.
- **Part B is larger than the comparison said.** The default of the associative array is only the first of its four forms.

## A. Calls of the randomize hooks

Every class has `pre_randomize` and `post_randomize`, and the ones that a class does not define call those of its base class (18.6.2). `randomize()` already follows this. An explicit call does not:

```systemverilog
class item; rand int x; endclass
class traced extends item;
  function void pre_randomize();
    super.pre_randomize();   // unsupported today: item defines none
  endfunction
endclass
```

**Rule.** An explicit call runs the nearest definition from the named class upward. When there is none, it does nothing. A null handle is the same error as for any other method. The calls are not virtual.

**One place.** `randomize()` and explicit calls look the definition up with the same function in `front`.

**Amendment of RANDOMIZE_SPEC.md:** "An explicit call of `pre_randomize` or `post_randomize` on a class that does not define it runs the nearest definition in its base classes, or nothing when there is none (18.6.2). The call is not virtual, and a null handle is a run-time error (J2)."

## B. The four forms of the sequence library

Copies of UVM 2020.3.2 in which these forms were rewritten one after another showed what lies behind each. With all four rewritten, the library compiles for all 33 tests, and 25 pass. The other 8 need what the rewriting took away: a constraint on the selection (4), the cycle of `randc` (3), and `randomize(v)` in the test itself (1).

| Form | In the library | Standard | Tests of kirimasim-tests that stop at it |
| --- | --- | --- | ---: |
| B1. Pattern of an associative array | `int seqs_distrib[string] = '{default:0};` | 7.9.11 | 10 |
| B2. `randomize` with arguments | `randomize(select_rand)` | 18.11 | 8 |
| B3. `randc` wider than 8 bits | `randc bit [15:0] select_randc;` | 18.4.2 | 2, at other forms too |
| B4. `%p` of an associative array | `$sformatf("%p", seqs_distrib)` | 21.2.1.6 | 0 |

### B1. Patterns and defaults of associative arrays

`'{"a":1, "b":2, default:7}` replaces all entries and sets the value that a missing key reads. The default is not an entry: `size()` and `foreach` do not see it.

**The default belongs to the array, not to its type.** Today only arrays of structures can have one, fixed in the type row. An assignment can change it, and a `ref` argument must see it, so the array itself holds it. The declared default of an array of structures becomes the first value of the same field, and reads look in one place.

| Action | Default afterwards | Ground |
| --- | --- | --- |
| Assign a pattern with `default` | The new value | 7.9.11 |
| Assign a pattern without `default` | The value of Table 7-1 | 7.9.11; Verilator 5.054 does the same |
| Assign another array | **The target keeps its own** | 7.9.9 copies entries; the rule approved on 2026-12-12 for structures. Verilator 5.054 copies the default too |
| `delete()` | Unchanged | It removes entries (7.9.2) |
| Pass by `ref` | The same array, so the same default | 13.5.2 |

**Amendment of SIR_SPEC.md 4.3:** the default moves from the row to the array as above, and a new instruction sets it. Saved SIR of format 1 keeps its meaning.

### B2. `randomize` with arguments

- `o.randomize(a, b)`: only `a` and `b` are random in this call. Everything else, also other `rand` properties, keeps its value and is read by the constraints.
- A named property is random even when its `rand_mode` is 0 or when it is not declared `rand`. Its mode is the same after the call.
- `o.randomize(null)` changes nothing and returns whether the constraints hold (18.11.1).
- `pre_randomize` runs as usual, and `post_randomize` when the result is 1.

**Amendment of RANDOMIZE_SPEC.md:** a section with these four rules. **SIR_SPEC.md 5.11:** `randomize` gets the list of named variables.

### B3. `randc` up to 16 bits

The standard lets an implementation limit `randc`, but not below 8 bits. The limit becomes **16 bits**. kirimasim already enumerates the values of a group of up to 16 random bits, so the choice stays exact. The history of a 16-bit variable takes 8 KiB, so it is made at the first draw and not with the object.

**Amendment of RANDOMIZE_SPEC.md,** "Cyclic instance properties": "up to eight" becomes "up to sixteen".

### B4. `%p` of associative arrays

[SYSTEM_TASKS.md 3.9](../spec/SYSTEM_TASKS.md) already gives the form, `'{key:value, ...}` in the order of the keys. Only the implementation is missing. The default is not printed.

## Order and tests

1. **A**, then **B4** and **B1**, then **B2** and **B3**. Each is a commit of its own, with its amendment before it.
2. **Matrix tests** by generators:
   - A: place of the definition (class, base, two levels up, none) × call (`super`, handle, `this`) × hook × null handle.
   - B1: place of the array (module, class, automatic, `ref`) × action of the table above × key type × element type.
   - B2: named variables (`rand`, `randc`, not `rand`, mode 0, a handle, `null`) × inline constraints × result.
   - B3: width (8, 9, 16) × constraint changes × copies of the object.
3. **The 57 UVM tests** on the VM and on native, and the full suites as before every push.

## Not confirmed

- Whether all 33 tests of part B pass in the end. The rewritten library shows that no fifth form stops the 25 that pass. The other 8 can still meet one.
- The time of one draw of a 16-bit `randc` with constraints. It is measured before B3 is committed.
- How B2 names a property that is not `rand` in the constraint sets of SIR. It was not tried.

## Questions

1. **Put part A in with the amendment above?** *Recommended:* yes.
2. **Do all four forms of part B, in the order above?** *Recommended:* yes.
3. **B1: does the target keep its own default when another array is assigned?** *Recommended:* yes, as the standard copies only entries and structures already work so, although Verilator differs.
4. **B3: is 16 bits the new limit?** *Recommended:* yes.
