# D3: a setup action for released archives — proposal

[日本語](setup-action-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-08. Base `9c2a624a`. Status: **approved on 2026-12-12**, all four items as recommended. Item D3 of the [handoff of 2026-12-07](claude-code-handoff-2026-12-07.md): an action that installs a release of [D1](d1-release-binaries-proposal.md) on a runner, so that CI elsewhere can test a release without building it.

## At proposal time (2026-12-08)

- `.github/workflows/release.yml` (D1) builds `kirimasim-<version>-linux-x86_64.tar.gz` on `ubuntu-24.04` and `kirimasim-<version>-macos-arm64.tar.gz` on `macos-26`, attaches them to the release with `kirimasim-<version>-SHA256SUMS`, and runs the counter example from the published archives. An archive holds `bin/kirimasim`, `include/svdpi.h`, `share/kirimasim/examples/user_manual`, `LICENSE` and `THIRD_PARTY_NOTICES.md`.
- The Linux executable asks for glibc 2.38; the macOS one declares macOS 14 on Apple silicon (D1, proposal 3).
- No release has archives yet: release.yml came after 0.6.1, so the first archives come with the next release.
- `.github/actions/` already holds three composite actions that this repository's own workflows use (`cocotb`, `fst-dependencies`, `install-llvm`).

## What GitHub's documentation says

Read on 2026-12-08:

- [Publishing actions in GitHub Marketplace](https://docs.github.com/en/actions/how-tos/create-and-publish-actions/publish-in-github-marketplace): the action must be in a public repository, and "each repository must contain a single action metadata file (`action.yml` or `action.yaml`) at the root". Metadata files in sub-folders "will not be automatically listed in the marketplace". Publishing needs two-factor authentication and the owner's acceptance of the GitHub Marketplace Developer Agreement.
- [Managing custom actions](https://docs.github.com/en/actions/how-tos/create-and-publish-actions/manage-custom-actions): release with semantic version tags and move a major version tag (`v1`) to the current release; users should not reference the default branch, and a full commit SHA is the immutable reference.

## Proposal 1: where the action lives

- **(a) A composite action in this repository**, in a top-level directory `setup/`, used as `kurochan001/kirimasim/setup@v0.7.0`. It is versioned with kirimasim itself: the tag that names the release also names the action that installs it. It needs no new repository, and this repository's CI tests it. It cannot be listed in Marketplace, since its metadata file is not at the root.
- **(b) A repository of its own**, such as `kurochan001/setup-kirimasim`, with `action.yml` at the root and tags `v1`, `v1.0.0` and so on. It can be listed in Marketplace. The maintainer makes the repository, accepts the agreement and keeps its own CI and tags, and the action's version is separate from kirimasim's.

Recommended: **(a) now.** The action is small, and keeping it with the archives it reads keeps the two in step. If a listing in Marketplace is wanted later, the same `action.yml` moves to a repository of its own unchanged.

## Proposal 2: what the action does

Inputs:

| Input | Default | Meaning |
| --- | --- | --- |
| `version` | `latest` | A release such as `0.6.2` or `v0.6.2`, or `latest` for the newest release |
| `token` | `${{ github.token }}` | Used only to read the release through GitHub's API |

Outputs: `version` (the version installed, without `v`) and `path` (the directory of the unpacked archive).

Steps, as a composite action of shell steps, with no other action and no new tool:

1. Choose the archive from `runner.os` and `runner.arch`: Linux and X64 give `linux-x86_64`, macOS and ARM64 give `macos-arm64`. Any other runner fails with a message that names the two supported ones.
2. Resolve `latest` with `gh release view --repo kurochan001/kirimasim --json tagName`, and download the archive and the sums with `gh release download`. GitHub-hosted runners carry `gh`.
3. Check the sum (`sha256sum -c --ignore-missing` on Linux, `shasum -a 256 -c --ignore-missing` on macOS) before unpacking; a mismatch fails the step.
4. Unpack into `$RUNNER_TOOL_CACHE/kirimasim/<version>/<platform>`, add its `bin` to `$GITHUB_PATH`, and set the outputs.
5. Run `kirimasim --version` and fail unless it prints `kirimasim <version> `. On Linux a system older than glibc 2.38 fails here, so the step prints the floor when the executable does not start.

The action installs no compiler. `--tier=native` needs a C++20 compiler on the runner, which GitHub-hosted runners have; the user manual says so.

## Proposal 3: its test

A job `setup-action` in `release.yml`, after `attach`, on `ubuntu-24.04` and `macos-26`: it uses the action from the tag being released (`uses: ./setup`) with that version, and runs the counter example on both tiers, as `accept` does from the downloaded archives. It runs when the release is published and when the workflow is dispatched with `upload`; with `upload` off there are no assets to download, so it is skipped. Its permissions stay `contents: read`.

The first live run required a release with binary archives. See the implementation record below.

## Proposal 4: documents and the other repositories

- The user manual gains a section "Using a release in CI" with a three-line example, and the README's "Building" points to it. The changelog gains a line.
- The repositories that might use it (kirimasim-tests, kirimasim-ams, lsi-verification-handbook) decide for themselves. This note prepares one short text for each, saying what the action does and how to use it, and posts nothing: anything posted to another project waits for the maintainer.

## Open questions at proposal time

- That `gh release download` and `gh release view` work in a composite action with only `GH_TOKEN` set from the input. No run here has shown it.
- The glibc of the runner images: `ubuntu-24.04` is expected to carry glibc 2.39 and `ubuntu-22.04` glibc 2.35, so the archive would run on the first and not on the second. Not checked by a run.
- Self-hosted runners: they may lack `gh`, `sha256sum` or `shasum`. The action names what it needs and fails clearly; it does not install them.
- Whether a listing in Marketplace is wanted at all.

## What it changes

- New: `setup/action.yml`.
- Changed: `release.yml` (one job), the user manual and the README in both languages, the changelog.
- No change to kirimasim's code, its tests or its expectations.

## Implementation

Implemented on 2026-12-12 as proposed: `setup/action.yml`, the job `setup-action` of `release.yml`, the section "Use a release in CI" of the user manual, a sentence in the README's "Building" and a changelog line, in both languages. Beyond the proposal, the action refuses a `version` that is neither `latest` nor a release version before it calls `gh`, and every failure ends with an error annotation that says what is missing: the platform, the release or its assets, a matching sum, a starting executable or the expected version. Checked by running the action's script on macOS with a stand-in `gh` and a stand-in archive: the three spellings of a version install it, and an unsupported runner, a malformed version, a missing release, a wrong sum, a sum file without the archive, an executable that does not start and one that reports another version each fail. `actionlint` accepts `release.yml` with the local action.

On December 17 JST, both [setup jobs](https://github.com/kurochan001/kirimasim/actions/runs/49833020767) installed the published 0.6.2 archives and ran the counter on the VM and native tier on `ubuntu-24.04` and `macos-26`. The workflow specified the tag explicitly. This run did not test `latest`.

## Approvals this note needs

1. Proposal 1: a composite action in `setup/` of this repository (recommended).
2. Proposal 2: the inputs, outputs and steps (recommended).
3. Proposal 3: the job in `release.yml`, a change of a workflow (recommended).
4. Proposal 4: the documents, and the prepared texts kept unsent (recommended).
