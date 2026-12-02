# P5.1 proposal: semaphores and mailboxes

[日本語](p5-semaphore-mailbox-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `8bc96591`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. This is the P5.1 mechanism "Mailboxes with a type parameter, semaphores, and their wait queues" ([P5 plan](p5-plan.md#p5-1)), checkpoint B, with the bounded mailboxes and nonblocking methods of checkpoint C. It amends SIR_SPEC, SCHEDULER_SPEC 10.7 and UNSPECIFIED_BEHAVIOR as given in "Specification changes".

## Why

After the morning's P5.1 work, the 31 short-set tests reach 56 unsupported places: 24 semaphores and 18 mailboxes ([ledger](p5-uvm-bringup.md#everything-each-stage-meets)). UVM's sequences, sequencers and TLM FIFOs use `semaphore` (`new`, `get`, `put`, `try_get`) and `mailbox #(T)` (`new`, `num`, `put`, `try_put`, `get`, `try_get`, `peek`, `try_peek`).

## The rules

1. **Semaphores (15.3).** `new(keyCount)` makes a semaphore with that many keys. `put(n)` returns n keys. `get(n)` takes n keys, waiting until they are there; `try_get(n)` takes them and returns 1 when they are there, and otherwise returns 0 at once. The waiting queue is first in, first out (15.3.3): a waiting `get` is served only after every `get` that started waiting before it, and `try_get` succeeds only when no `get` is waiting (kirimasim's reading of the queue order: a nonblocking request does not pass a waiting one).
2. **Mailboxes with a type parameter (15.4).** `new(bound)` makes a mailbox, unbounded when the bound is 0. `num()` gives the number of messages. `put` appends a message, waiting while a bounded mailbox is full; `try_put` appends it and returns 1, or returns 0 when full. `get` removes the oldest message into its `ref` argument, waiting while the mailbox is empty; `peek` copies it without removing it; `try_get` and `try_peek` return 0 when the mailbox is empty, and 1 otherwise. Processes waiting to get or to put are served in the order they started to wait.
3. **Kill and disable (SCHEDULER_SPEC 10.7).** A process that ends while it waits on a semaphore or a mailbox leaves its queue; a semaphore then serves the next one.
4. **Not yet.** Mailboxes without a type parameter (`mailbox` alone, which checks types at run time, 15.4.9) stay unsupported.

## Where it is implemented

- `front`: `std::semaphore` and each specialization `std::mailbox #(T)` are class descriptors like `std::process` (built in, constructed through their `new`). A mailbox has one field, a queue of `T`, that holds its messages, so the collector traces them as it traces any object field. The methods are lowered where they are called: a semaphore's into the instructions below; a mailbox's into queue operations on that field (through `object.ref`), with `mailbox.wait` in a loop that tests the condition again after each wake-up and `mailbox.notify` after each change.
- `sir`: `semaphore.new <handle>, <keys>`, `semaphore.put <handle>, <n>`, `%r:s2<32> = semaphore.tryget <handle>, <n>`, `semaphore.get <handle>, <n>, bbNext` (a wait), `mailbox.new <handle>, <bound>`, `%r:s2<32> = mailbox.bound <handle>`, `mailbox.wait <handle>, bbNext` (a wait until the mailbox changes) and `mailbox.notify <handle>`, after the process instructions.
- `vm`: a table by object identity holds a semaphore's keys and its queue of waiting frames, each waiting on an event of its own that a grant triggers, and a mailbox's bound and the event its waiters wait on. `ended` removes a frame from a semaphore's queue and serves the next.
- `codegen`: nothing; these bodies stay on the VM.

## Specification changes

- SIR_SPEC 7.8 (new): the instructions above, added to format 1 by the rule of section 1.
- SCHEDULER_SPEC 10.7: the queues of semaphores and mailboxes are implemented as rule 3 says.
- UNSPECIFIED_BEHAVIOR I11: `try_get` of a semaphore does not pass a waiting `get`.

## Tests

A generated matrix (`tools/gen_sync_objects_matrix.py`) in `tests/suite/`: semaphores (keys at construction, `put` then `get`, `get` waiting for a later `put`, two waiters of different sizes served in order, `try_get` with and without keys and with a waiter, a killed waiter leaving the queue) and mailboxes of int, string and class handles (`put`/`get` order, `num`, `get` waiting for a later `put`, a bounded mailbox making `put` wait, `try_put` on a full one, `try_get` and `try_peek` on an empty one, `peek` keeping the message), each in a module and as a class property. Mutants: a semaphore serving a later waiter first, and `peek` removing the message.

## Recommendation

Implement as described; untyped mailboxes come later.
