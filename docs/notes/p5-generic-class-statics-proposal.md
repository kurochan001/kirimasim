# P5.1 proposal: static properties of parameterized classes

[日本語](p5-generic-class-statics-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `d21e6425`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It decides UNSPECIFIED_BEHAVIOR J5 and amends SIR_SPEC 4.2 and 7.1 as given in "Specification changes".

## Why

After the containers of unpacked structures, every short-set test of kirimasim-uvm-tests gets through lowering, and the first diagnostic of stages 0 to 5 is a static property of a parameterized class, at 35 of the 95 places ([ledger](p5-uvm-bringup.md)): the singletons and registries of UVM (`uvm_callbacks#(T, CB)::m_inst`, `uvm_component_registry#(T, Tname)::me`, `uvm_pool#(KEY, T)::m_global_pool`, `uvm_config_db` and `uvm_resource_db` storage, `uvm_queue#(T)::m_global_queue`). kirimasim gives storage to the static properties of classes without parameters (2026-10-27, [note](class-static-execution.md)) and reports those of parameterized classes, also when a specialization is only elaborated (`checkGenericClassStatics`), so that no initializer is dropped silently.

## The rules

What the standard says (1800-2023 8.25, 8.9, 6.21): each specialization of a parameterized class is a class of its own, with static properties of its own, shared by all objects of that specialization and by no other. Static variables get their initial values before any initial or always procedure starts; the standard does not order the initializers of different specializations.

kirimasim's rule, which decides J5 and extends J3:

- **Storage.** Each specialization that slang makes gets one slot (one per leaf for a structure) for each static property it declares, as a class without parameters does. A property is declared by the specialization itself; inherited names keep the storage of the class that declares them. The slot's name is that of the property with the specialization's name, `<scope>::<class>#(<parameter values>)::<property>`, as slang writes the specialization.
- **Initialization.** The initializers run in the `static-init` of the scope that declares the generic class (a package, a compilation unit or an instance), as J3 orders that scope's static variables:
  - the specializations that exist when that scope's declarations are lowered are initialized at the generic class's declaration, in the order of their names;
  - a specialization that lowering makes later (slang makes them when it binds a reference, also inside a method body) is initialized after the other static initializers of that scope, those found in one round in the order of their names, round after round until no new specialization appears.
- A design whose result depends on the order between the initializers of two specializations is not portable; kirimasim's order above is fixed for a given design and kirimasim version, and does not depend on hash order or addresses.

## Where it is implemented

`front` only: `Lowerer::newSlot` accepts a property of a specialization (the generic declaration itself still has none); `Lowerer::declareScope` reserves the `static-init` of the scope at a generic class with static storage and declares its known specializations there (`declareSpecializationStatics`); `Lowerer::declareLateSpecializationStatics`, after the instances are lowered, declares the later ones, and replaces `checkGenericClassStatics`. `sir`, `kernel`, `vm` and `codegen` are unchanged: a specialization's property is an ordinary slot, and its initializer ordinary `static-init` code.

## Specification changes

- UNSPECIFIED_BEHAVIOR J5: "Each specialization of a parameterized class has its own static properties (8.25). Their initializers run in the `static-init` of the scope that declares the generic class: those of the specializations that exist when the scope's declarations are lowered at the class's declaration, in the order of the specializations' names; those of later specializations after the scope's other initializers, in rounds, each in name order." Status: approved 2026-12-02.
- SIR_SPEC 4.2, classes: "A parameterized class becomes a separate class for each specialization slang made, with static properties of its own (J5)."
- SIR_SPEC 7.1, the `static-init` row: "static members of classes are P5" becomes "static properties of classes, also of each specialization of a parameterized class (UNSPECIFIED_BEHAVIOR J5)".

## Tests

A generated matrix (`tools/gen_generic_class_statics_matrix.py`, in `tests/suite/proc/`): where the generic class is declared (a package, the compilation unit, a module) × how the properties are reached (`C#(P)::x`, a typedef of the specialization, static methods of the specialization, a handle) × what tells two specializations apart (a value parameter, a type parameter, the default against another value). Each class has a property with no initializer, one whose initializer depends on the parameter, and a singleton that a static method makes on first use and that another property's initializer asks for; each design writes through one specialization and reads through the other. One more design names its specializations only inside a method body, and one, with the oracle `spec choice`, shows J5's order of the initializers of two specializations. Mutant: only the first specialization of a generic class is initialized.

Slang makes almost every specialization while class discovery binds the design, before the scopes are declared; a specialization that only lowering makes appears in UVM (the register layer's callbacks) but in no small design found, so the rounds after lowering are checked by the UVM short sets ([ledger](p5-uvm-bringup.md)).

## Recommendation

Implement as described.
