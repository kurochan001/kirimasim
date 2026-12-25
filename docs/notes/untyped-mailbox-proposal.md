# Proposal: mailboxes without a type parameter

[日本語](untyped-mailbox-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Approved 2026-12-25, under the maintainer's standing approval of the recommended choices. This is part of group 2 of step 5 of the [plan](stream-ranges-proposal.md#the-order) for Unsupported results: 15 tests.

## The gap

`mailbox mb = new;` declares a mailbox that takes messages of any type (IEEE 1800-2023 15.4.9). kirimasim ran mailboxes with a type parameter only, and reported "type 'std::mailbox#(untyped)'" for the others.

## What the standard asks

| Clause | Rule |
| --- | --- |
| 15.4.3, 15.4.4 | A message is any singular expression or an object handle. |
| 15.4.5, 15.4.7 | `get` and `peek` need a variable whose type is equivalent to that of the message. Anything else is a run-time error. |
| 15.4.6, 15.4.8 | `try_get` and `try_peek` return a negative number in that case, 0 for an empty mailbox and a positive number for a message. |
| 6.22.2 | Which types are equivalent: a packed type goes by its width, sign and states, a class or an unpacked structure only by its own declaration. |

## The design

The order of messages of different types needs one queue, and the values need a queue of their own type. The mailbox has both.

| Field | Holds |
| --- | --- |
| `kinds` | for each message, in order, the number of its type, or −1 for `null` |
| `messages.<k>` | the messages of type *k*, in order |

The first message of the mailbox is the first message of its type, so its value is at the front of that type's queue. `front` gives equivalent types one number, when a method first names them, and knows at each call which number it needs. A `get` compares it with the first number, and then takes the message as a typed mailbox does. The mailbox needs no instruction of its own and nothing new from the kernel.

Boxes, one object for each message, were the other choice. They add classes that the source does not have to the design, to the collector's work and to what VPI sees.

## Readings

- **A mismatch changes nothing.** The standard does not say what becomes of the message and the variable after the error. The message stays, the variable keeps its value, and the run ends as with any run-time error (UNSPECIFIED_BEHAVIOR J14).
- **`null` as a message.** `mb.put(null)` names no type. Each variable that holds a handle, of a class or a virtual interface, takes it. A variable that happens to hold null gives its message the type of the variable.
- **A handle has the type of the variable.** An object of a derived class that a variable of the base class puts is a message of the base class (6.22.2).
- **A string literal** is a packed array of bits (5.9), so it goes to a variable of that many bits and not to a `string`.

## Limits

- VPI does not list the messages of such a mailbox (`vpiMessages`), whose elements have no common type (37.33).
- Messages that are events or chandles stay reported, as in a typed mailbox.

## Tests

`tests/cli/run_untyped_mailbox_tests.py` makes sequences of sixty calls with messages of fifteen types, in bounded and unbounded mailboxes, and compares every answer with a list of types and values in the script. Designs of their own look at the two errors, derived classes, `null`, processes that wait, a class that extends the mailbox, arguments, and an argument that has a side effect.
