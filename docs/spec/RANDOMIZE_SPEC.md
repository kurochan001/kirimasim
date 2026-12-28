# RANDOMIZE_SPEC: constrained randomization

[日本語](RANDOMIZE_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Pseudorandom system functions and constraint-based object
randomization are separate capabilities; check the [implemented query and random
functions](../REFERENCE_MANUAL.md#queries-mathematics-and-random-values) before using
this plan.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

**Revision (2026-11-26):** P3–P7 roadmap update; constrained randomization moves to P5 ([roadmap revision](../notes/p3-p7-roadmap-revision.md)).

Priority: P5. The four sections below were written on 2026-12-02 for the first slice of P5.3; the execution of the first slice and the second slice were added on 2026-12-03.

## The constraints supported

Approved 2026-12-02 for the first slice ([proposal](../notes/p5-randomization-proposal.md)); later slices add to it.

- **Random variables (18.4).** `rand` class properties of integral types (packed vectors, enumerations, packed structures), and `rand` handles of class type, whose objects are randomized with the one that holds them (18.4.1). `rand_mode` of one variable and of all of an object's (18.8); `constraint_mode` (18.9); `pre_randomize` and `post_randomize`, called around the solve through the object's class (18.6.2).
- **Interface classes (8.26.9; approved 2026-12-27).** `randomize()`, with or without inline constraints, may be called through a handle of an interface class, and a `rand` handle may be of one. The variables, the constraints and the hooks are those of the class of the object, also when the class that implements the interface has none of them. An interface class has no members to name, so the inline constraints can only read values of the state. `rand_mode` and `constraint_mode` through such a handle are errors.
- **Explicit calls of the hooks (18.6.2; approved 2026-12-24, [proposal](../notes/uvm-library-forms-proposal.md)).** An explicit call of `pre_randomize` or `post_randomize` on a class that does not define it runs the nearest definition in its base classes, or nothing when there is none. The call is not virtual, and a null handle is a run-time error (J2).
- **Calls.** `randomize()`, which is virtual: it randomizes the object's own class with the constraints of every class in its chain (18.5, 18.6); `randomize() with {...}` (18.7); `std::randomize(v...) with {...}` of variables (18.12).
- **Names in a with block (18.7; approved 2026-12-08).** A property reached through a handle that holds the randomized object, or an object of one of its `rand` handles (18.4.1), when the call starts, is that property of the object: a random variable when the property is `rand`, and a field of the object otherwise. A property through any other handle is a value taken when the call starts (18.5.11).
- **Constraints (18.5).** Expressions of integral operands with SystemVerilog's widths and signedness (11.6, 11.8); `inside` of values and ranges; `dist` with `:=` and `:/`; `$countones` of an integral expression (20.9); implication `->` and `if`/`else`; `solve ... before`; `soft`. State variables, and any expression that reads no random variable, are values taken when the call starts.
- **More forms (approved 2026-12-25):** array reductions, `disable soft`, `default` and tolerance ranges in `dist`, static blocks, sizes in `solve ... before` and prototypes without a block run as "More forms of constraints" below says.
- **Functions of the design (approved 2026-12-27)** run as "Functions in constraints" below says.
- **Arrays of any shape, associative arrays and structures (approved 2026-12-27)** can be random as "Random arrays of any shape and structures" below says.
- **Values of more than 64 bits (approved 2026-12-28)** can be random and stand in constraints as "Random values of more than 64 bits" below says.
- **Not yet:** other bit system functions in constraints, the broader `randcase` (`randc`, random arrays and queues with their sizes, `foreach` and `unique` run as the sections below say). Such a construct is a compile-time error at its place, `kirima-constraint-unsupported` (UNSPECIFIED_BEHAVIOR K4), once the randomization of its class is reached (a `randomize()` whose class chain or `rand` handles may include the class, or `v.rand_mode()` of such a variable), as kirimasim reports other constructs where it reaches them (CLI.md 5; approved 2026-12-03): a design never runs with a constraint dropped, and a class that is never randomized stops nothing.
- **Value choice (UNSPECIFIED_BEHAVIOR K7).** Without `solve ... before` and `dist`, 18.5.9 gives every legal combination of the random variables the same probability. Variables linked transitively by constraint items are chosen together. Independent groups are chosen separately: a `solve ... before` pair between two groups changes no value (18.5.9), and within a group a pair counts with the pairs it implies through other groups, so `solve a before b` and `solve b before c` order `a` before `c` when only `a` and `c` share a constraint (amended 2026-12-15, #214). When a group has at most 16 random bits (or, in the size phase only, at most 2^17 candidate combinations), kirimasim enumerates the combinations with its own evaluation of the constraints and chooses one of the legal ones uniformly, with the object's generator. Beyond that bound, the solver first narrows each variable of the group to the least and greatest values that some legal combination has, in the variable's own order (signed for a signed variable), by a binary search of one check per bit; after the least value, one check asks whether the range would pass the bound, and the narrowing stops there if it does. When the product of the narrowed ranges is within the same bound (2^16, or 2^17 in the size phase), the exact choice runs over them, each variable from its least value (amended 2026-12-15, #215). Beyond that it chooses variable by variable, `solve ... before`'s levels in order and declaration order within a level, each by a random descent over its range (halves that hold a completable value kept, one random bit between two such, until one value is left; a range of a `dist` naming the variable chosen first by its whole weight, `:=` the weight times the range's size and `:/` the weight), with the solver asked only whether choices can be completed: an approximation, not uniform over the combinations nor over a variable's values. Either way the choice depends on the constraints and the seed only.
- **Failure (18.6.3; K5).** A contradiction makes the call return 0 and leave every variable unchanged; soft constraints are dropped, lowest priority first (18.5.13), before a contradiction is reported; a warning names the constraint blocks, or an error under `--randomize-fail=error` (CLI.md 2.3).

## The execution of the first slice

Approved 2026-12-03 ([proposal](../notes/p5-randomization-execution-proposal.md)).

- **Enumerations (18.3).** A random variable of an enumeration type takes its named values only, while it is active; a value of the state of such a type may hold any value.
- **Two-state values (18.3).** The constraints take two-state values; a value of the state with an x or z bit, taken when a call starts, is a run-time error, `kirima-constraint-unknown`, at the call. A four-state random variable gets a two-state value. Division and remainder by zero follow UNSPECIFIED_BEHAVIOR K8.
- **Uniform draws.** A uniform choice among `n` items takes 64-bit draws of the generator and rejects those at or above the largest multiple of `n`. `randomize()` draws from the object's generator, `std::randomize` from the process's.
- **The exact choice (K7).** Within the bound, each legal combination is weighted by the product of its `dist` items' weights. A single value's item gives the value its weight. A range's item has the weight times the range's full size for `:=` and the weight for `:/`, shared alike among the range's values that some legal combination has (18.5.3; amended 2026-12-15, #216). A value's weights add over the items that hold it; weights are interpreted as unsigned at their expression width; a value is legal if at least one matching item has nonzero weight, including where ranges overlap. `solve ... before` places the group's variables in levels: a variable that must precede no other on the last level, any other on the level just before the earliest level of those it must precede, so a list's variables are not ordered among themselves and a partially ordered variable joins the latest set (18.5.9; amended 2026-12-15, #214). The levels are chosen in order: a level's variables together, every tuple of their values that some legal combination left has alike but for their own `dist` items (so 18.5.9's example gives 1/2), and the last level among the combinations with the values chosen.
- **Soft constraints (18.5.13).** The hard constraints first; then each soft item, from the highest priority down, is kept if it can be met with those kept so far. A contradiction is reported only when the hard constraints alone cannot be met. The priorities (18.5.13.1; amended 2026-12-15, #213): the inline set's items rank highest; then the object randomized, each object above all it holds through rand handles; of the handles an object holds, the object of a later one (of a later element of an array of handles) above an earlier one's, each with all it holds in turn, and an object held by several handles in the place of the latest (K9); within an object, a derived class's items above its base classes', a later block (an extern block by its prototype) above an earlier one, a later item above an earlier one, and a later foreach iteration above an earlier one.
- **Variables no constraint reads** are independent of the rest and are drawn uniformly over their ranges after the others; K7's bound counts the bits of the other variables only.
- **Without Z3.** A call within K7's bound needs no solver and runs in every build. A call beyond it runs too, with the values that a build with the solver gives, when kirimasim can answer all of its questions itself ("Questions answered without the solver"); at a question that needs the solver, a build without it ends with the run-time error `kirima-randomize-no-solver` (amended 2026-12-27). Z3 is enabled by default. Configure with `-DKIRIMASIM_WITH_Z3=OFF` to build without it.
- **`--randomize-fail=error` (CLI.md 2.3).** A failure ends the run as a run-time error of the design (exit code 2), as `--cond-x=error` does.

### Constraint guards (18.5.12)

Evaluate a guard of an implication or an `if` for each active constraint item after `pre_randomize`. A leaf is true, false, an evaluation error (for example a missing receiver or an invalid index), or dependent on an active random variable. Apply Figure 18-3 recursively. A false operand decides a conjunction, and a true operand decides a disjunction, on either side. Otherwise an error takes precedence over a random operand. Negation exchanges true and false and preserves the other two results.

A false guard omits its body, a true guard binds it and a random guard keeps the residual condition for the solver. A surviving error fails the call: kirimasim reports it in one line as `$error` is reported, the call returns 0 and preserves the random variables, and the run goes on (SCHEDULER_SPEC.md 16.2); under `--randomize-fail=error` the failure ends the run, as any other does (approved 2026-12-15, #212). Inactive blocks and omitted bodies do not report invalid accesses. The rule covers class blocks, inline blocks, `std::randomize` and each iteration of a `foreach`. Ordinary procedural reads retain their existing diagnostics.

### Names through a handle (18.7, approved 2026-12-08)

The front end compares the handle with the object when the call starts, after `pre_randomize`, and constrains the property of the object when they are equal; otherwise the name is the field's value taken then. `req.randomize() with { req.cs[0] == 0 }` therefore constrains `req`'s `cs` whether `req` is a local variable, a class property or an alias of the object ([proposal](../notes/randomize-handle-proposal.md)).

From a handle that holds the randomized object, the names go on through the `rand` handles of the object, also those in arrays: `o.randomize() with { o.next.v == 5; }` constrains the variable `v` of the object that `next` holds (amended 2026-12-27; before, this was the value of `v` at the start of the call, so that the call failed). Every handle on the way is compared, the first one first. A handle that is neither the object nor reached from it in this way, such as a local variable that holds the same object as `o.next`, gives values taken when the call starts.

### Calls that name their variables (18.11, approved 2026-12-24)

`o.randomize(a, b)` and `o.randomize(null)`, with or without `with`, follow four rules ([proposal](../notes/uvm-library-forms-proposal.md)):

1. Only the named properties are random in the call. Every other property of the object, also a `rand` one, keeps its value, and the constraints read that value. An object that a handle holds takes part when the handle is named (18.4.1), with its own modes.
2. A named property is random even when its `rand_mode` is 0 or when it is not declared `rand`. Its mode is the same after the call. The types are those of the random variables above.
3. `randomize(null)` names nothing: it changes nothing and gives whether the constraints hold (18.11.1).
4. `pre_randomize` runs before the solve, and `post_randomize` after it when the result is 1: those of the object, and those of the objects that take part.

A constraint block reads a property that some call names as a random variable, so the limits of random variables apply to it there (K4). In a call that does not name it, the property has its value.

### `$countones` in a constraint (20.9)

The front end expands `$countones(x)` into the sum of the bits of the integral expression `x` using existing constraint rows. The operand keeps its own width. X and Z bits are not ones. A four-state random variable takes the two-state value the solver assigns. An expression that reads no random variable uses the value captured when the call starts.

### Ordering pairs (18.5.9, approved 2026-12-04)

Ordering pairs in a named constraint block apply while that block is active and visible on the object's dynamic class. An inline ordering applies only to its call. Combine the active pairs after binding their random variable identities. A circular ordering, including a variable ordered before itself, is an error. Declarations whose cycle is known at elaboration can be diagnosed there. A cycle first exposed by the active object and inline constraints is a design error at the call, before committing a value or RNG draw. IEEE 1800-2023 18.5.2, 18.5.9 and 18.9.

### Checks of a class's constraint blocks (18.5.9, 18.5.13.1; added 2026-12-15, #183, #184, approved)

Each constraint block that a class declares is checked when the class is elaborated, whether or not an object of it is randomized. slang checks that each item of a `solve ... before` list is a random variable, and that no soft constraint reads a `randc` variable; kirimasim adds three checks of the same rules:

- An item of a `solve ... before` list written in parentheses, such as `solve (x) before y`, is an error: the list holds constraint primaries, names of random variables, not expressions (18.5.9; A.1.10). slang sees through the parentheses.
- A soft constraint that reads no random variable is an error: soft constraints can only be specified on random variables (18.5.13.1). A random variable here is a `rand` or `randc` property of the class that is not a class handle, of any type, read directly or through `rand` handles only, as declared: `rand_mode` at run time does not change it. A soft constraint of an inline `with` block is not checked so, as its random variables are those of the call.
- The orderings of all the blocks that an object of the class has, those of its base classes that it does not hide included, must be free of circles, of variables and of the sizes of arrays alike (18.5.9). The error is at the `solve` that closes the circle, in the class that declares it. A block that `constraint_mode` could turn off counts. slang reports the circles of variables (added 2026-12-27, #404, approved).

## The second slice: random arrays and foreach

Approved 2026-12-03 ([proposal](../notes/p5-randomization-arrays-proposal.md)); implemented in 0.4.1 ([changelog](../../CHANGELOG.md)).

- **Random arrays (18.4).** `rand` dynamic arrays, queues and fixed-size unpacked arrays of the first slice's element types or of class handles. Every element of an integral array is a random variable; the objects of a handle array's non-null elements are randomized with the one that holds them, and the handles are never changed.
- **Sizes (18.4).** When an active constraint reads a dynamic array's or queue's `size()`, the size is a random variable and the array is resized as 18.4 says (a dynamic array keeps its first elements, a queue grows or shrinks at its back with default values, new handles are null), then every element is randomized; otherwise the size is unchanged.
- **Sizes first (18.5.7.1).** A call chooses in two phases: the sizes, with the constraints that read no element of a random array, each uniformly among its values those constraints allow; then, with the sizes fixed and the arrays resized, every `foreach` unrolled and the other variables chosen with all the constraints. A failure in the second phase is a failure of the call (K5).
- **A bound on sizes.** A size whose legal values in the first phase are not bounded by at most 65536 is a run-time error, `kirima-randomize-size`, naming the array.
- **foreach (18.5.7.1).** Over a random array or an array of the state, with loop variables in index expressions and predicates; a predicate of loop variables, sizes, constants and state values is a guard (18.5.12); an index out of range, or a read through a null handle, in a constraint that no guard removes is an evaluation error that fails the call as a surviving guard error does (18.5.7.1, 18.5.12; approved 2026-12-15, #211).
- **Not in it:** `unique`, `randc` (both in sections of their own below), and what the next section adds.

## Random arrays of any shape and structures (18.4, 18.5.7; approved 2026-12-27)

- **Variables (18.4).** A `rand` property can also be a fixed-size array of any number of dimensions, an associative array whose key is a string or an integral value of at most 64 bits, an unpacked structure or an array of structures. The elements are integral values or class handles. Each element is a variable of its own: one of an enumeration takes its named values (18.3), and one that is `randc` goes through its values by itself (18.4.2). The number of elements and the keys of an associative array never change (18.4); constraints read them as the state.
- **Structures (18.4).** The members that are declared `rand` or `randc` are random, and in turn those of a structure in it that is. The others keep their values. Each random member has its own mode: `o.s.m.rand_mode(0)` turns one off, and `o.s.rand_mode(0)` all of the structure. The mode of a whole structure cannot be read, and a member without a random variable has none: both are errors of the source (18.8).
- **Names (18.5.7.1).** A constraint names an element with an index for each dimension, and goes on through members of structures and of the objects that arrays of `rand` handles hold, as `u[i].part.v[j]`. An index is a constant, a loop variable or any expression of the state, and so is the position of a select in a packed value. An index outside its array, a key that the array does not have and a null handle are evaluation errors where the constraint is not guarded (18.5.12). An index that random variables decide has its own rules ("Random indexes" below).
- **foreach (18.5.7.1).** The loops can go over several dimensions at once, leave one out as `foreach (a[, j])`, go on over packed dimensions, stand in each other, and go over an array of the state, whose sizes can depend on the loops around, or over the characters of a string. The first index varies slowest. The variable over an associative array has the type of its key, and the keys come in their order (7.9). A later iteration has the higher priority for soft constraints, as before.
- **The other forms.** `unique` takes whole arrays of any number of dimensions, associative arrays and slices, whose positions the state can give. The reductions take an array of one dimension wherever it stands, as `a[1].sum()`, an associative array and an array of handles with a `with` clause. `dist`, `disable soft` and functions take an element as they take a variable, and `solve ... before` an element at constant indices.
- **Modes of elements (18.4, 18.8; added 2026-12-28 under the maintainer's standing approval).** Each element of a random array has a mode of its own, which its index names: `o.a[2].rand_mode(0)`, `o.s.v[i].rand_mode()`, `o.q[$].rand_mode(1)`. Fewer indices than the array has dimensions name all elements under them, and `o.a.rand_mode(0)` and `o.rand_mode(0)` set the mode of every element. An element that is not active keeps its value and is a value of the state in constraints; a handle that is not active leaves its object as it is. The size of a dynamic array or queue is random as long as the array itself is active, whatever the modes of its elements are. When `randomize()` or `d = new[n](d)` gives the array another size, the elements that stay keep their modes and the new ones are active; `d = new[n]` makes only new ones. Other statements that change an array change no mode: the modes belong to the positions, and an element that such a statement adds has the mode of the array unless its position has one of its own (UNSPECIFIED_BEHAVIOR.md K15). An index outside the array gives a warning; the call then changes nothing, or gives 0.
- **Not in it:** containers of structures or of other containers, `real` variables, `rand_mode` of one element of an associative array, and a `foreach` over an associative array that is no property of the randomized object. They are reported as unsupported (K4).

## Random indexes (18.3, 18.5.12; approved 2026-12-28)

The index of an array in a constraint, and the position of a select in a packed value, can depend on random variables, as in `row == open_row[bank]` ([proposal](../notes/random-index-proposal.md)). The array can be any whose elements a constraint can name, random or of the state, in the object, in another one or in the caller.

- **The choice.** For each value of the index, the select has the value of the element that the index names. The index and what the constraint compares with the element are chosen together (K7), and in one group with them the random elements that the index can name.
- **An index outside the array** is no error, and neither is a key that the array does not have or a null handle on the way to the element: a constraint that needs such an element is not met (UNSPECIFIED_BEHAVIOR K14). So the index stays in the array without a constraint of its own, and a call that has no other index left returns 0 (K5).
- **What a constraint needs** follows 18.5.12, for each choice of the values: not what stands behind an implication or an `if` whose condition is false, not the arm that `?:` leaves out, and not an operand of `&&` or `||` when the other one decides. A negation needs what its operand needs.
- **Soft constraints** that need an element that is not there are not met, and give way as others do.
- **Known indexes.** An index without an active random variable keeps the rule of "Names" above. So does an index in an argument of a function when the array is of the state, as the arguments are chosen first (18.5.11).
- **x and z.** An element of the state with such bits is the run-time error `kirima-constraint-unknown`, also when another element could be chosen.
- **Limits.** The random indexes of a call select from 1,048,576 elements at most, all together: every select counts the elements of its array, and once more in each iteration of a loop around it. The size of an array that a random index selects, a loop or a reduction over one, and one in the list of an `inside` are not supported, and `solve ... before` and `disable soft` take no element at such an index. All of these are reported as unsupported (K4), some of them only when the call meets them, as `rand_mode(0)` makes a random variable a value of the state.

## `std::randomize` of arrays, structures and handles (18.12; approved 2026-12-28 under the maintainer's standing approval)

- **The variables.** An argument of `std::randomize` can be a variable of any type that a `rand` property can have here ("Random arrays of any shape and structures" and the sections before it): fixed-size, dynamic and associative arrays, queues, unpacked structures, and class handles, beside the integral types. Its constraints can say what those of `randomize() with` can: `foreach`, sizes, reductions, `unique`, `inside`, `solve ... before`, `soft` and random indexes.
- **The same rules (18.12).** The function behaves as the `randomize` method of a class, on the variables of the scope. So a container that no constraint gives a size keeps it, the keys of an associative array stay, of a structure only the members declared `rand` are random, and a handle's object is randomized with its own constraints and its hooks (18.4, 18.6.2). When the call returns 0, no variable changes.
- **How.** When a variable of a call is not of an integral type, `front` makes a class with one `rand` property for each variable. The call makes an object of it, copies the variables in, randomizes the object as `randomize() with` does, and copies the properties back after a success and before the hooks `post_randomize`. The values then come from the generator of that object, which the generator of the process seeds as it does at any `new` (18.14); those of a call with integral variables alone come from the generator of the process.
- **Names.** In the constraints, a name of such a variable is the random one and every other name is of the state (18.12.1). A variable named twice is one random variable (#453).
- **Not supported.** A structure with a `randc` member: its cycle would have to outlive the call.

## More forms of constraints (approved 2026-12-25)

The [proposal](../notes/constraint-forms-proposal.md) has the grounds and the choices.

- **Array reductions (18.5.7.2).** `sum`, `product`, `and`, `or` and `xor` of a one-dimensional array of integral elements, random or of the state, with or without a `with` clause. The result has the type of the element, or of the `with` expression (7.12.3), and wraps at its width. The `with` expression can read `item`, `item.index`, random variables, loop variables and the state, and another reduction. A reduction reads every element: a size it depends on is chosen before (18.5.7.1), and the constraint then takes part with the elements. Of no elements, it is the operator's identity, as in an ordinary expression (VALUE_SEMANTICS 7.9). Over an array that is not reached through the randomized object, such as a local variable, the `with` clause cannot read a random variable yet.
- **`disable soft` (18.5.13.2).** `disable soft x;` drops every soft item of a lower priority (18.5.13.1; "Soft constraints" above) that names `x`: a variable, an element, a size, or one of them through `rand` handles. An item names what its own expression reads: the conditions of the implications, `if`s and `foreach`es around it do not count (UNSPECIFIED_BEHAVIOR K12), and a reduction names every element. The items above it stay, also in the same block. A `disable soft` in a block that is off, or under a guard that is false, does nothing. A guard that a random variable decides is a constraint kirimasim does not take: `kirima-constraint-unsupported`.
- **`default` in `dist` (18.5.3).** `default :/ w` gives the weight `w` to all the values of the expression's type that no other item names, shared as in a range's `:/`. The bounds of the other items count, not their weights: a value with the weight 0 is named. Without a value left, the item gives nothing. A `dist` inside another expression, as in `(x dist {…}) && y`, is an error (A.1.10).
- **Tolerance ranges (11.4.13).** `[a +/- b]` and `[a +%- b]` in `inside` and `dist` have the bounds of an ordinary expression (VALUE_SEMANTICS 3.10): in the type of `a`, swapped if needed, a percentage truncated. A percentage whose product with `a` can take more than 64 bits is reported as unsupported.
- **Arrays in `inside` (11.4.13, 18.5.4; approved 2026-12-27).** An item of `inside` can be an unpacked array of integral values, of any kind and any number of dimensions, random or of the state. Its values are items as if the list had them one by one, so an empty array adds none, and a value that is there twice is no more likely than the others (18.5.3). An associative array adds its values; it has to be a property of the randomized object, as in a `foreach`. `dist` takes no array (18.5.3).
- **Loops in `std::randomize() with` (18.12; approved 2026-12-27).** `foreach` and `inside` over arrays of the state work there as in `randomize() with`, with the same priorities of `soft` in later iterations.
- **Static blocks (18.5.10).** A static block has one mode for all the objects of its class and of the classes derived from it. `constraint_mode` through any object reads and changes it, and so does `constraint_mode` of a whole object. A block of the same name in a derived class hides it and has the same mode, as other blocks do.
- **Sizes in `solve ... before` (18.5.9).** A list can name the size of an array, as `q.size` or `q.size()`. The sizes are chosen before all other variables whatever the lists say (18.5.7.1), so only a pair of two sizes changes the choice. Every pair counts in the check for a circular ordering, which is an error of the class ("Checks of a class's constraint blocks"). When the pairs of a call close the circle, it is an error of the call, where only the sizes that the call chooses count (amended 2026-12-27, #404; before, every circle through a size was an error of the call). To name a size is not to constrain it: a size that only orderings, `disable soft` and dropped soft items name stays as it is (18.4). A whole array in a list is an error, as only integral and real variables have an order.
- **Prototypes without a block (18.5.1).** An implicit prototype that no block completes is an empty constraint, after slang's warning. It can be overridden and has a mode. An explicit one (`extern`) without a block stays an error.

## Random values of more than 64 bits (18.4, 18.5; approved 2026-12-28)

A random variable can have any width, at every place where a narrower one can stand, and so can the other values of a constraint ([proposal](../notes/wide-random-proposal.md)). A constraint on them holds exactly when the same expression is true outside a constraint.

- **Words.** In the constraints, a value of W bits is ⌈W / 64⌉ words: word 0 has the lowest 64 bits, and the last one the bits that are left. The last word is signed when the value is, and the others are unsigned. The operators work on the words, so that nothing in a constraint has more than 64 bits.
- **The choice (K7).** Each word of a random variable is chosen as a variable of its own, the highest one first. A word that no constraint reads is drawn uniformly and apart from the rest: a constraint on 8 bits of a line of 512 bits leaves the other words free. A group's random bits are those of its words.
- **The whole variable** is what `solve ... before`, `disable soft`, `rand_mode`, the arguments of `randomize` and a uniqueness constraint name.
- **Not in it:** `*`, `/`, `%` and `**` of more than 64 bits, `dist` over such a value, a set or a reduction whose elements have more than 64 bits, functions of a constraint that take or give such random values, and a percentage of a tolerance range. Such a construct is reported as unsupported (K4). A cyclic variable has 16 bits at most, as before.

## Functions in constraints (18.5.11; approved 2026-12-27)

A constraint can call functions of the design: methods, static or virtual, of the object, of another object or of the caller, and functions of modules, interfaces, packages and `$unit`. The expression around the calls gives an integral value of at most 64 bits. What a function takes and gives inside it can have any type, as in `int'(half(x))` of a function with a real result.

- **What is an argument.** A random variable that a call reads in its arguments, directly or in an expression, is an argument: a variable, an element of a random array, a size or a reduction. `const ref` takes a variable as such. What the function reads by itself, a field of the object for example, is a value of the state: of a random variable, the one from before the randomization.
- **The order.** The arguments of the calls of a constraint are chosen before the other variables that it reads, and these before the variables of the constraints in which they are arguments in their turn. So the variables fall into sets, counted from the last: a variable that is no argument, directly or through others, is in the last. A constraint belongs to the last set that it reads a variable of. One that reads arguments only belongs to the set after theirs: `f(x) == 3` checks the `x` that was chosen without it. Each set is chosen as a whole randomization is (K7), with the values of the earlier ones as values of the state, and without a look at the constraints of the later ones. So the call can fail though a solution exists.
- **`solve ... before`** within a set changes its choice, and between sets it can only move a variable to an earlier one. Orderings and arguments that make a circle are an error of the call, also when `constraint_mode` or `rand_mode` made it: a constraint that is off orders nothing, and a variable that is off is a value of the state.
- **Soft constraints** are kept or dropped within their set.
- **Cyclic variables (18.4.2)** are the first of their set. What the functions return is not a part of the constraints: a permutation goes on when it changes, and starts anew only when none of its values is left that the constraints allow.
- **Sizes.** A size that depends on a call is chosen in the size phase with the sets before it, whose variables keep these values.
- **The calls.** A function runs once for the same arguments in one randomization, after `pre_randomize`; one whose arguments are all values of the state runs when the constraint is taken. What a guard leaves out (18.5.12) is not called, nor the right side of `&&`, `||` and `->`, or an arm of the conditional, that values known by then leave out. How often and in which order functions run is unspecified (18.5.11; UNSPECIFIED_BEHAVIOR K13).
- **Errors.** A null handle or an index out of range on the way to a function or to its arguments is an error of the constraint, as for other state (18.5.12): the call returns 0. A result with x or z bits is the run-time error `kirima-constraint-unknown`, and what goes wrong inside the function is an error there. Functions with `output`, `inout` or `ref` arguments, and those that change a mode or write a variable outside, are rejected at compile time.
- **Local arrays and structures of the caller (approved 2026-12-27).** A function in `randomize() with` or `std::randomize() with` can take them, whole or in part: the call to `randomize` takes a copy of all their values, as an `input` argument does (13.5.1).
- **Not in it:** a whole random array as an argument, values wider than 64 bits.

## Uniqueness constraints on integral values (18.5.4)

For `unique { ... };`, all participating values must be pairwise different. A scalar integral variable may be an active random property, a disabled random property or an ordinary state variable. A one-dimensional fixed array, dynamic array or queue of integral elements contributes its elements. A simple constant slice contributes only the elements in its inclusive bounds. Members have equivalent types. A cyclic random variable is illegal in this clause. Real operands, multidimensional unpacked arrays and other slice forms retain a positioned unsupported diagnostic. The pinned slang front end also rejects ordinary state variable operands during elaboration. A random property disabled with `rand_mode(0)` is accepted and contributes its current value.

A group containing zero or one value after expanding arrays and slices succeeds. Overlapping operands include every occurrence, so a repeated variable makes the constraint unsatisfiable when active. `if`, implication and constraint modes apply to the whole item. Dynamic lengths are chosen in the existing size phase, with element comparisons applied in the value phase. Failure follows K5. Tests compare each member pair, retained values after failure and fixed-seed traces across tiers and platforms.

## Cyclic instance properties (18.4.2)

An integral or enumerated instance property declared `randc` may occupy up to sixteen packed bits (approved 2026-12-24, [proposal](../notes/uvm-library-forms-proposal.md); up to eight before). Draw two-state values, using only the named values of an enumeration. For each active cyclic property, choose uniformly among unused values that can complete the current solve. If none can complete it, begin a new permutation. Choose cyclic properties in declaration order within the connected group before choosing ordinary properties. Instance arrays, static random properties and wider cyclic fields retain their positioned diagnostics in this slice.

After binding state operands and guards, a change to the constraint expressions connected to the property starts a new permutation even if the set of feasible values of that property stays the same. Track the bound expressions, participating variable types and ordering within that group. A change confined to another group preserves the cycle. Disabling a cyclic variable keeps its history until its next active solve. On a failed solve, retain its value and history. A shallow copy of the object gets its own copy of the current permutation state (8.12).

## The two-stage boundary of the solver

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- **In SIR.** Each class with random variables or constraints has a constraint set: its random variables and its constraint blocks, each a list of expressions in a typed table of constants, random variables, state operands and operators at fixed widths. `front` makes every width and sign explicit, so the table has no implicit conversion and names no solver. A derived class's set lists its base's. An instruction `randomize` takes the set, the object (or references to the variables for `std::randomize`) and the state values, and gives 1 or 0. SIR_SPEC gives the encoding.
- **In the kernel.** The kernel declares a C++ interface for solving a set; `solver_adapter` implements it, with Z3 behind a bit-vector problem that answers whether an assignment of some variables can be completed. The VM gathers the set of the object's dynamic class and calls the interface. Bodies with `randomize` stay on the VM. As built (approved 2026-12-03): the interface, which names no solver, is a header-only library built in every configuration, and the driver of a build with Z3 gives the VM a solver in its run options; the Context is left alone, as the driver fingerprints the kernel's public headers for generated code.
- **Repeatability (K4).** The solver is asked only whether partial choices can be completed, and the values come from kirimasim's generators, so the same seed gives the same values on every OS and tier and with any version of the solver. The solver runs with one thread and a limit on its own steps, never on time.

### Questions answered without the solver

Approved 2026-12-27. Beyond K7's bound, a choice is made of questions of one form: with the values chosen so far, can the constraints hold when this variable lies in this range? Most constraints of test benches leave these questions easy, and a solver takes long for each. kirimasim therefore looks for the answer in this order, and asks the solver only when nothing else gives it:

1. **Known combinations.** Some legal combinations found earlier in the call are kept. One that has the chosen values and lies in the range answers yes.
2. **Ranges.** Each variable and each row of the constraints has a range of the values that it can still have. When a constraint cannot hold for any value of its ranges, the answer is no.
3. **One changed variable.** A known combination with another value of this variable, checked by evaluating the constraints that read it.
4. **Narrower ranges.** The range of each variable shrinks as far as the constraints on it alone show; when nothing is left of one, the answer is no.
5. **All combinations left,** when they are few.
6. **Several changed variables.** A known combination moved into the range, each other variable changed as little as its range asks.

- **The values do not change.** An answer found this way is the one that the solver gives, because a yes comes with a legal combination and a no follows from ranges that hold all legal values. The random bits are drawn by the same rule. A call can only end otherwise where the solver would have reached its step limit, or where the build has none.
- **Each way has a limit on its work,** counted in rows and combinations and never in time, so that all machines ask the solver the same questions.
- **The ranges** go around the end of the number circle (from 250 up to 5 in 8 bits), so that one range serves signed and unsigned comparisons. This idea is from Gange, Navas, Schachte, Søndergaard and Stuckey, "Interval Analysis and Machine Arithmetic: Why Signedness Ignorance Is Bliss" (ACM TOPLAS 37(1), [doi:10.1145/2651360](https://doi.org/10.1145/2651360)); the full text was not read, and the rules for each operator are kirimasim's own.
- **The exact choice** (K7) runs over the ranges too. Combinations that they rule out are not counted one by one; the order of the others and the number drawn stay as they were.
- **The tests** compare each answer with a list of all combinations of small random problems, and the values of each choice with those of the rule in K7 applied to that list.

## The format of the random state

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- Every process and every object has a SplitMix64 generator (SYSTEM_TASKS 13.1). An object's starts, when the object is made, as the next seed of the generator of the process that runs `new`, or of the instance's or package's initialization generator outside a process (18.14.3; SYSTEM_TASKS 13.2). A shallow copy (`new obj`) gets a copy of the original's state.
- `srandom(seed)` gives the generator the state of the seed's low 32 bits as an unsigned number; `get_randstate()` gives the state as 16 lowercase hexadecimal digits, and `set_randstate()` takes such a string, warning and changing nothing for any other (UNSPECIFIED_BEHAVIOR I10), for processes and objects alike.

## Tests of the distributions

Approved 2026-12-02 ([proposal](../notes/p5-randomization-proposal.md)).

- **Mechanism matrices** in `tests/suite/`: the variable × the constraint form × where the call is (a method, through a handle, through a base handle, `with`, `std::randomize`) × `rand_mode` and `constraint_mode`; each checks that every value meets the constraints and that a contradiction returns 0 and leaves the values.
- **Distributions.** Fixed seeds and a fixed number of calls; the counts are checked against bounds computed from the standard's rule (binomial bounds at a fixed false-failure probability), never from kirimasim's outputs. The first case is a 1-bit `a`, a 2-bit `b` and `a -> (b == 0)`: `a == 1` with probability 1/5, and 1/2 with `solve a before b` (18.5.9).
- **Repeatability.** The same seed gives the same values on Linux and macOS and on both tiers.

## Approved P1 execution amendments (2026-10-25)

The following operative contracts are normative amendments to the sections
identified in each contract. They supersede earlier incomplete or excluded
forms only as explicitly specified. Evidence sections retain their original
provenance and do not claim implementation. The
[approval record](../notes/p1-execution-contracts-2026-10-25.md) fixes scope and
preserves existing expectations and external ABI versions.

- [Class identity, initialization, ownership and execution, sections 1–10](../notes/class-runtime-proposal.md).
