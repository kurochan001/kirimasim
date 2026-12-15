# Proposal: patching slang through a fork while fixes wait for upstream

[日本語](slang-fork-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `0444094d`. Status: **approved on 2026-12-02**, with the recommended choice of each decision ([approval](#approval)). The maintainer asked on 2026-12-02 whether kirimasim may fork slang so that frontend fixes come sooner, and asked that the proposal also say what happens to a patch that upstream does not take. The rules are in force from that date and are stated in CLAUDE.md, "Patches to slang"; no patch is applied yet ([ledger](slang-patches.md)).

## Summary

- **What changes.** kirimasim may build slang from a fork, `kurochan001/slang`, that carries a few patches on top of an upstream commit. Each patch is a bug fix that waits for upstream, is reported upstream when it enters the pin, and is dropped when upstream has the fix. With no patch left, the pin goes back to upstream.
- **What stays.** Strict diagnostics stay the default, no compatibility loosening goes into slang, slang's API is not changed, and kirimasim's code still builds against the unpatched base.
- **When upstream does not take a patch,** the reason decides: a fix merged or made another way drops the patch; a different reading of the standard is checked against the clause and decided by the maintainer; a request out of slang's scope moves to kirimasim's `front` or is dropped; no answer within 90 days is decided by the maintainer. At most 5 patches may stay past that point; a sixth reopens this policy.
- **Upstream's contribution rules** ask that a person read every AI-assisted change before it is sent as a pull request, and that the use of AI be disclosed. Claude Code prepares patches and pull-request texts, and the maintainer sends them.

<a id="today"></a>

## 1. Today

### 1.1 The rule and where it is written

"slang is used unmodified, as a library pinned to one commit. Fixes go upstream." The same rule is stated in CLAUDE.md ("Purpose of the project"), ARCHITECTURE.md ("Pipeline"), FAQ.md ("Is slang modified?"), the README (three places), GLOSSARY.md, DEVELOPMENT.md, P1_SUPPORT.md and REFERENCE_MANUAL.md, each with its Japanese version, and in the comments of `cmake/Dependencies.cmake`. None of these is under `docs/spec/`.

A local trial of a patch is already possible: `-DFETCHCONTENT_SOURCE_DIR_SLANG=<clone>` points the build at another source tree (`cmake/Dependencies.cmake`). The nightly job `slang-main` uses the same switch to test upstream's default branch.

### 1.2 How a fix reaches kirimasim now

A bug is reported upstream as an issue, upstream fixes it, and a pin update brings it in with a note in `docs/notes/slang-<sha>-update.md`. In November 2026 this brought in the fixes of slang #2093, #2104, #2116, #2117 and #2131, each reported from kirimasim. On 2026-11-28, 32 open kirimasim issues were related to slang; the update to `8970e0b1` turned 22 of their 150 source files from rejection to acceptance ([update record](slang-8970e0b1-update.md)).

### 1.3 Upstream's pace and pull requests

Read from slang's public history on 2026-12-02 (head `9e0307ea`, 2026-11-29): of the last 400 commits (2026-09-22 to 2026-11-29), 331 are by the upstream maintainer, 10 by a formatting bot, and 59 by 19 other people, each of them a merged pull request. Upstream moved 145 commits between the pins `e81bcd25` (checked 2026-11-19) and `8970e0b1` (checked 2026-11-28). How many pull requests were closed without merging, and how long merged ones waited, is not confirmed: the history does not show them.

### 1.4 Upstream's contribution rules

slang's `CONTRIBUTING.md` (at `9e0307ea`) asks for these, summarized here:

- A discussion before a large change, and unit tests with a change.
- An AI policy that follows LLVM's: the use of generative AI is disclosed in the pull request; a person reads and reviews all generated code before asking for review; the contributor is the author, is accountable, and answers questions in review.
- Contributions are licensed under slang's licence.

So a pull request goes upstream only after the maintainer has read the patch, under the maintainer's name, with the use of Claude Code stated. A patch in the fork does not need upstream's review: it is kirimasim's own dependency choice, under kirimasim's own rules.

<a id="proposal"></a>

## 2. The proposal

### 2.1 Where the patches live

- **The fork.** `kurochan001/slang`, public, created by the maintainer on GitHub (this session cannot create it).
- **One branch per pin.** `kirimasim/<base>`, where `<base>` is the first 8 characters of the upstream commit: that commit, then one commit per patch. The pinned head gets a tag `kirimasim-<base>-<n>`. Tags are never moved or deleted, so every earlier pin can still be fetched.
- **The pin.** `cmake/Dependencies.cmake` names the fork's URL and the full SHA of the tagged head, and records the upstream base in a second variable. When no patch is left, the pin goes back to upstream's URL and an upstream SHA.
- **Pull requests.** Each one comes from its own branch of the fork, based on upstream's default branch.
- **The ledger.** `docs/notes/slang-patches.md` and its Japanese version, one row per patch: the fork commit, the rule it restores (clause of IEEE 1800-2023, or a crash), the kirimasim issue and test, the upstream issue and pull request, the date it entered, its state, and its deadline.

### 2.2 What a patch may be

1. **A bug fix only,** with its ground: the clause of the standard, or a crash or hang of slang. It comes with a kirimasim test that fails without it, made under CLAUDE.md's rules (a matrix of the mechanism, expected values from the standard).
2. **Acceptance only of legal input.** A patch may make slang accept input that it rejects only when the standard makes that input legal, and it may make slang reject illegal input it accepts. It never makes slang accept illegal input; loosening for compatibility stays in kirimasim's options listed in CLI.md, as now.
3. **No API change.** A patch changes behaviour, not slang's API. kirimasim's code builds against the unpatched base, so removing a patch never needs a change in `src/`; only test results may differ.
4. **Reported when it enters, unless held.** A patch enters the pin with an upstream issue, as reports are made now, or with its report held when the maintainer decides to hold it (amended 2026-12-15): the ledger then marks it held, and its 90 days start when the issue is posted. Each pin update lists the held reports for the maintainer. A pull request follows when the maintainer has read the patch ([1.4](#today)). A patch is never kept for kirimasim alone.
5. **Its commit.** In English, with `Assisted-by:`, an `Upstream:` line naming the issue or pull request (`Upstream: held` while the report is held), and `Reviewed-by:` once the maintainer has read it. slang's licence and notices in the fork are not changed.

### 2.3 When upstream does not take a patch

| Upstream's answer | What kirimasim does |
| --- | --- |
| Merged | At the next pin update, the base moves to an upstream commit with the fix; the patch is dropped; its kirimasim test still passes. |
| Fixed another way | The same. If the behaviour differs from the patch, it is checked against the clause, and a difference goes to the maintainer. |
| Declined: the reading of the standard differs | The clause is checked again. If upstream's reading holds, the patch is dropped, and kirimasim tests that relied on it change in a commit of their own with approval (the rule for expected values). If kirimasim's reading holds, the maintainer decides whether the patch stays, recorded in the ledger with both readings. |
| Declined: out of slang's scope | The patch is dropped. The need is met in kirimasim's `front` from slang's syntax tree and semantic model, or not at all. |
| No answer within 90 days of its report | The maintainer decides whether it stays or is dropped. |

**Limit.** At most 5 patches may stay after one of the last three rows. A sixth reopens this policy before it enters, including whether to keep the fork.

### 2.4 Pin updates and checks

- A pin update works as now, and its note also lists the base, each patch with its upstream state, and the patches dropped.
- The nightly job `slang-main` keeps building upstream's default branch without patches: a test that needed a patch and now passes there shows that the patch can go.
- Proposed with the first patch, not now: a nightly step that applies the ledger's patches to upstream's default branch, so that a patch that no longer applies is seen early; and a check that the pinned commit's patches match the ledger and each has an `Upstream:` line.

<a id="texts"></a>

## 3. Texts that change once approved

The commit that applies the policy carries `Approved-by`, as a change of the project's rules.

| File | Change |
| --- | --- |
| CLAUDE.md, CLAUDE.ja.md | "uses slang unmodified at a pinned version" becomes "uses slang at a pinned version: upstream, or upstream with the patches of the ledger while they wait for upstream", and a short section states 2.2 to 2.4. |
| ARCHITECTURE.md and .ja | "Fixes go upstream" keeps; the sentence names the ledger. |
| FAQ.md and .ja, "Is slang modified?" | "Only by the patches in the ledger, each waiting for upstream; with none, it is unmodified." |
| README.md and .ja (three places), GLOSSARY, DEVELOPMENT, P1_SUPPORT, REFERENCE_MANUAL and their Japanese versions | "unmodified" becomes "pinned", with a link to the ledger. |
| `cmake/Dependencies.cmake` | The comments, and the second variable for the upstream base. The URL changes only when the first patch enters. |
| THIRD_PARTY_NOTICES | The slang row names the fork and the upstream base when patches are applied; the licence is unchanged. |
| `docs/notes/slang-patches.md` and .ja | New, empty until the first patch. |

Records of the past (`docs/history/`, the update notes, the CHANGELOG entries already written) stay as they are.

<a id="decisions"></a>

## 4. Decisions for the maintainer

| # | Decision | Recommended |
| --- | --- | --- |
| 1 | Adopt the policy of [section 2](#proposal) | Approve |
| 2 | The wait before deciding about a patch without an answer | 90 days from entering |
| 3 | The number of patches that may stay past that point | 5 |
| 4 | Pull requests: send one for each patch after reading it, or report by issue only | Issue always; a pull request when the maintainer has read the patch. The fork removes the hurry, so reading can wait for a good time. |
| 5 | Creating `kurochan001/slang` on GitHub | The maintainer creates it when the first patch is ready |
| 6 | The nightly patch step and the ledger check | With the first patch |

<a id="approval"></a>

## Approval

The maintainer approved the proposal on 2026-12-02 by answering "おすすめで" (the recommended choices) to section 4:

1. The policy of section 2 is adopted.
2. A patch without an answer is decided 90 days after it entered.
3. At most 5 patches may stay after a decline or past their deadline.
4. Each patch is reported by an issue; a pull request follows when the maintainer has read the patch.
5. The maintainer creates `kurochan001/slang` when the first patch is ready.
6. The nightly patch step and the ledger check come with the first patch.

Applied the same day: the texts of section 3, except THIRD_PARTY_NOTICES and the URL in `cmake/Dependencies.cmake`, which change with the first patch; `cmake/Dependencies.cmake` got its comments and the variables `KIRIMASIM_SLANG_REPOSITORY` and `KIRIMASIM_SLANG_UPSTREAM_BASE`; the ledger was created empty.

## 5. What does not change

- Nothing under `docs/spec/`.
- Strict diagnostics as the default, and loosening only through kirimasim's listed options.
- slang may be read, as before (MIT); the clean-room rule for GPL and LGPL sources is unchanged.
- `front` works only on slang's syntax tree and semantic model, and never rewrites the user's source as strings.
