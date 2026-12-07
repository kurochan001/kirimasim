# Proposal: a check of COMPATIBILITY.md (D5)

[日本語](compatibility-check-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Item D5 of the [handoff of 2026-12-07](claude-code-handoff-2026-12-07.md). Proposed, not approved: nothing is implemented until the maintainer chooses.

## What can drift

The first table of [COMPATIBILITY.md](../COMPATIBILITY.md) repeats three pins that are set elsewhere:

| Row | Set in | The value there |
| --- | --- | --- |
| slang | `cmake/Dependencies.cmake` | `KIRIMASIM_SLANG_PIN` (the fork's commit), `KIRIMASIM_SLANG_UPSTREAM_BASE`, and the tag in the comment beside `GIT_TAG` |
| kirimasim-tests | `tests/gates/p1_population.txt` | The commit in its first line, which `nightly.yml` reads |
| sv-tests | `.github/workflows/nightly.yml` | The commit that each `git fetch` of chipsalliance/sv-tests names |

A pin update that forgets the page leaves it wrong, and nothing notices. The second table, of the other repositories, is read from their own files and changes with them.

## Choices

1. **A check of the first table (recommended).** `tools/check_compatibility.py` reads the three files above and both languages of the page, and fails when a row disagrees: the slang row must name the tag of the comment and the leading digits of the pin and of the upstream base; the kirimasim-tests row the leading digits of the population's commit; the sv-tests row the leading digits of the commit that every sv-tests fetch in `nightly.yml` names, which must also agree with each other. It needs no network and runs in a second, so the lint job of `ci.yml` runs it beside `check_spdx.py`, and `tools/local_ci.py` too. A test in `tests/tools/` runs it on the repository and on copies with one value changed.
2. **Generate the first table.** A generator writes the table from the three files and checks it with `--check`, as `readme_counts.py` does. It cannot drift at all, but the table's prose (the patch count, "read by `nightly.yml`") would move into the generator, and the page would gain a generated part in both languages.
3. **Also check the second table.** A Nightly step reads the named workflow files of the other repositories over the network and compares the revisions they pin. Most rows say "the latest `main`", so there is little to compare, and a network failure would make Nightly red for no fault of kirimasim. Recommended: not now; reconsider when another repository pins a release.

## What it changes

- A new script and its test, one step in the lint job and one in `tools/local_ci.py`; no new dependency, no change of permissions.
- COMPATIBILITY.md's last section says what the check covers, in both languages, and the line "Nothing checks this page automatically yet" goes.

## Not confirmed

- Whether a step added to the lint job counts as a change of CI policy that the maintainer wants to approve separately; this proposal asks for it with item 1.
- The exact form in which future slang pins name their tag: the check reads it from the comment as written today (`# kirimasim-<base>-<n>`), and a pin that returns to upstream has no tag, which the check would accept when the row says so.
