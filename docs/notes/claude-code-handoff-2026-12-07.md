# Handoff for Claude Code, 2026-12-07: distribution and the series

[日本語](claude-code-handoff-2026-12-07.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Written on 2026-12-07 at the maintainer's request, at commit `511d3692`, by a Claude Opus 5.5 session in a cloud workspace that built nothing. It follows a review of the public repositories of the kirimasim series. The maintainer chose the recommended direction for each item below ("おすすめで") and asked that the implementation be handed to Claude Code. This note does not change the work order in [HANDOFF.md](../../HANDOFF.md), and the rules of [CLAUDE.md](../../CLAUDE.md) and [AI_POLICY](../spec/AI_POLICY.md) hold over it.

## What the review session did on 2026-12-07

- Added [COMPATIBILITY.md](../COMPATIBILITY.md): the revisions that each repository of the series last ran with, and how to keep the page current.
- In the other repositories of the series: a "kirimasim series" table in each README; a code of conduct and a security policy where they were missing; a handoff note like this one for what is left there; in kirimasim-regress, the new name of lsi-verification-handbook.
- Not done, as the session could not change the settings of a repository: turning on private vulnerability reporting in kirimasim-tests, kirimasim-uvm-tests, kirimasim-regress and lsi-verification-handbook, whose new security policies ask for it, and adding topics to kirimasim-regress and kirimasim-fmi. The maintainer does these in each repository's settings.

## Rules for every item

- Each item starts with a proposal, `docs/notes/<name>-proposal.md` and its Japanese version: the choices, a recommended one, what is not confirmed, and what it changes. Stop after the proposal and wait for the maintainer.
- A new dependency, a tool to install, a change of CI policy or of a workflow's permissions, and anything posted to another project wait for the maintainer, as CLAUDE.md says.
- A report says what ran and what printed, what did not run, and what is not confirmed.

## D1: binaries in releases

The twelve releases from v0.1.0 to v0.6.0 have no assets: every user and every sibling repository builds kirimasim from source, which takes a C++23 compiler and the pinned dependencies.

- Goal: each new release carries archives for Linux x86-64 and macOS arm64, and a file of SHA-256 sums, made by a workflow on GitHub's standard runners when a tag is pushed.
- The proposal settles: what an archive holds (the driver, the kernel headers and libraries that native mode compiles against, THIRD_PARTY_NOTICES); how slang, Z3, libfst and libffi are linked; the oldest glibc and macOS that the archives run on; and whether macOS archives need signing or notarization (not confirmed).
- Native mode compiles generated C++ when it runs, so an archive still needs a C++ compiler on the user's machine for `--tier=native`. The proposal says which compilers, and what the default four-state VM needs without one.
- Old releases keep no assets unless the maintainer asks.
- Acceptance: on a clean runner, download the archive, check its sum, and run `kirimasim --version` and the counter example of the [user manual](../USER_MANUAL.md).

## D2: a container image

- Goal: `ghcr.io/kurochan001/kirimasim:<version>` for Linux x86-64, made by the release workflow of D1, on the Ubuntu version of CI, with a C++ compiler so that native mode works.
- Publishing to GitHub Container Registry needs `packages: write` in that workflow: a change of permissions, so it waits for the maintainer.

## D3: a setup action

- Goal: an action that installs a release of D1 on a runner (choose the archive for the runner, check the sum, add it to `PATH`, print the version), so that CI elsewhere can test a release without building it.
- Choices for the proposal: a composite action in this repository, used as `kurochan001/kirimasim/<directory>@<tag>`, or a repository of its own such as `setup-kirimasim`, which listing in GitHub Marketplace needs (not confirmed; check GitHub's documentation on publishing actions). A new repository is made by the maintainer.
- kirimasim-tests, kirimasim-ams and lsi-verification-handbook decide for themselves whether to use it; propose it to them, do not change their workflows from here.
- D3 needs D1.

## D4: a kirimasim runner for sv-tests

kirimasim is not on the [sv-tests dashboard](https://chipsalliance.github.io/sv-tests-results/): chipsalliance/sv-tests had no runner for it at its commit `d8906a6` of 2026-12-05.

- Goal: a runner for sv-tests, so that its own CI runs kirimasim and the dashboard shows the results.
- sv-tests is under a permissive licence (its `LICENSE`), so its runners may be read; read `tools/runners/Icarus.py` and how the repository builds the tools it runs. kirimasim's own `tools/svtests.py` already maps the results.
- The proposal holds the runner, how sv-tests would build or install kirimasim (D1 may make this simpler), and the text of the pull request.
- As for slang, the pull request goes upstream only after the maintainer has read it, under the maintainer's name, with the use of AI stated. Claude Code prepares it and does not send it.

## D5: a check of COMPATIBILITY.md

- Goal: a small script that compares the first table of [COMPATIBILITY.md](../COMPATIBILITY.md) with `cmake/Dependencies.cmake`, `tests/gates/p1_population.txt` and `nightly.yml`, run in the lint job. Reading the other repositories needs the network, so that part, if any, belongs in Nightly.

## D6: kirimasim-bench in the figure

kirimasim-bench was made after this note, on the same day. The README's table of related repositories and COMPATIBILITY.md have its row; the figure `docs/diagrams/related-repositories.svg`, its Japanese version and the alt text do not yet. Add it there, as a repository that runs kirimasim to compare it with other simulators.

## Order

D1, then D3, then D2. D4 and D5 may start at any time. The maintainer may choose another order.
