# P5.1 proposal: streaming dynamically sized data

[日本語](p5-dynamic-streaming-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `74a50b17`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends VALUE_SEMANTICS 8 and SIR_SPEC 5 as given in "Specification changes".

## Why

The streaming operators take only operands and targets of fixed size. Four of the 14 places that UVM's short sets still reach need dynamically sized ones, among them the first blocker of stages 0 to 5: `{>>{i}}` joining a queue of strings into a string (`m_uvm_string_queue_join`), the packing and unpacking macros of wide fields (`{<< bit {__array}} = VAR` and `VAR = {<< bit {__array}}` with a dynamic array of bits), and `{<< 8 {bit_q_t'({<< {p}})}}`, a stream cast to a queue type.

## The rules

1800-2023 11.4.14 to 11.4.14.4 and 6.24.3:

- **Packing.** Each operand becomes bits from left to right. A queue or dynamic array contributes its elements in index order, element 0 in the most significant bits; a string counts as a dynamic array of bytes (6.24.3). The stream is 4-state if any operand is. `<<` then reorders it by blocks as for fixed streams.
- **Into a fixed-size target.** A stream wider than the target is an error; a narrower one is left-aligned and filled with zeros on the right (11.4.14).
- **Into a dynamically sized target** (a queue or a dynamic array, and a string as an array of bytes): the target is resized to the smallest number of elements that hold the stream, and the stream is filled with zeros on the right to that width (11.4.14). A bit-stream cast to such a type gives the value such a target gets.
- **Unpacking.** Bits are consumed from the left. The first dynamically sized target takes all the bits that the fixed-size targets after it do not need, and any later dynamically sized target is left empty (11.4.14.4). More bits than needed are left unconsumed; fewer is an error (11.4.14.3).

kirimasim's choices where the standard leaves a gap (VALUE_SEMANTICS 8, rule of that document):

- The share of the first dynamically sized target, when it is not a whole number of elements, is rounded down to whole elements; the bits left over are not consumed by it, and the targets after it take the bits that follow its elements.
- A string target keeps its bytes in order except bytes of value zero, which it leaves out, as the conversion of an integral value to a string does (VALUE_SEMANTICS 7.6); the standard says only that a string counts as an array of bytes.
- The errors that depend on sizes known only at run time end the run with a design error at the operator, as a null handle access does: "stream is wider than its target" and "stream has fewer bits than its targets need".

What stays unsupported: associative arrays, containers whose elements are unpacked types, class handles, `with [...]` ranges (11.4.14.4), and dynamically sized items inside structures.

## Where it is implemented

- `front`: the streaming lowering (`lower_stream.cpp`) builds a stream that holds a dynamically sized operand, or that goes into or comes out of a dynamically sized target, as a run-time queue of 1-bit values: operands append their bits, `<<` reorders the queue by blocks, and targets are filled from it. Streams of fixed size keep their present lowering.
- `sir`: a new instruction `design.error "<text>"` with no result, added to format 1 by the rule of section 1, that ends the run with a design error at its position; the verifier checks that its one operand is a string.
- `vm`: `design.error` reports through the same path as other design errors. `kernel`: nothing. `codegen`: bodies with the instruction stay on the VM.

## Specification changes

- VALUE_SEMANTICS 8, the streaming bullet "Those involving dynamic arrays, queues, associative arrays and classes, and `with`, are P5" becomes the rules above for queues, dynamic arrays and strings (approved 2026-12-02), with what stays unsupported.
- SIR_SPEC: a new section 5.10, "Design errors decided by front", for `design.error`.

## Tests

A generated matrix (`tools/gen_dynamic_stream_matrix.py`, in `tests/suite/values/`) with the expected values computed by a model of the rules: packing (the operands: a byte queue, a dynamic array of bits, a 4-state queue of 3-bit values, a string, a queue of strings, a fixed value beside a queue, an empty queue × `>>`, `<<`, `<< 8`, `<< 3` × the target: a wider and an equal fixed value, a string, a byte queue, a dynamic array of bits, a cast to a queue type), unpacking (the source: a fixed value, a byte queue, a string × the targets: one queue, a fixed value and then a queue, a queue and then a fixed value, two queues × `>>`, `<<`), and the two errors as tests that expect a run-time error. Mutants: the first dynamic target not greedy; zero bytes kept in a string; no check of a stream wider than its target.

## Recommendation

Implement as described.
