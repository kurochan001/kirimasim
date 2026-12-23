# D1: binaries in releases — proposal

[日本語](d1-release-binaries-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Base `8ad9ec92`. Status: **approved on 2026-12-07**, all five items as recommended; the workflow and the documents follow this note. **Amended on 2026-12-16** (approved): the Linux build shows its warnings without making them errors, as the first run of the workflow, for 0.6.2, stopped at warnings of GCC 13 at `-O3` about bounds that a check before the access keeps. Item D1 of the [handoff of 2026-12-07](claude-code-handoff-2026-12-07.md). The thirteen releases to 0.6.1 carry no assets; every user and every repository of the series builds kirimasim from source, which takes a C++23 compiler and the pinned dependencies. This note proposes the archives, the workflow that makes them, and the promise of each.

## Implementation in 0.6.2

The [December 17 release run (JST)](https://github.com/kurochan001/kirimasim/actions/runs/49833020767) built both archives from the original tag, replaced the assets and verified the downloads. The acceptance job sets `GH_REPO` so it can download outside a checkout. The macOS build sets and checks a deployment target of 14.0. The Linux executable references glibc through 2.38. [Tested platforms](../VALIDATION.md#p7-checks)


## What the code shows

Read on `8ad9ec92`, and built in the `release` preset here:

1. **The driver alone runs both tiers.** The kernel headers that generated code includes are embedded in the executable when it is configured (`native_headers.h.in`); a native module is a shared object that the driver writes to its cache and loads, and it reaches the kernel through the API the executable exports. An archive with the driver alone therefore runs the VM and the native tier. `--tier=native` runs `c++`, or the compiler of `--cxx=`: without a C++20 compiler that run stops with `cannot query C++ compiler`, and the VM still runs. The VM needs no compiler.
2. **`lib-create` is bound to its build tree.** It links kirimasim's own archives, and runs the compilers, whose paths are fixed when kirimasim is configured (`src/driver/lib_toolchain.h.in`). In a binary built on a runner those paths name the runner's work directory, so `lib-create` fails on a user's machine. An archive that promises `lib-create` would carry the five archives and would need a way for the driver to find them; that is a change of the driver, not of the packaging.
3. **The dependencies are linked in.** slang, Z3, libfst, libffi and mimalloc are static in the executable. Its dynamic needs are libz.so.1, libbz2.so.1.0, libstdc++.so.6, libm.so.6, libgcc_s.so.1 and libc.so.6; there is no libz3, libfst or libffi to install.
4. **The Linux executable asks for glibc 2.38 and GLIBCXX 3.4.32**, and, stripped, is 45.1 MB (53.9 MB with symbols). The versions follow the environment that builds it, so the workflow measures them rather than trusting this note.
5. **`--version` names the commit** that `git` reports when kirimasim is configured. An archive must therefore be built from the tag's checkout, not from an exported tree.

## Proposal 1: what an archive holds

Three assets per release:

```
kirimasim-<version>-linux-x86_64.tar.gz
kirimasim-<version>-macos-arm64.tar.gz
kirimasim-<version>-SHA256SUMS
```

Each archive expands to one directory, `kirimasim-<version>-<platform>/`, which holds:

| Path | Why it is there |
| --- | --- |
| `bin/kirimasim` | the driver, stripped; the symbols of a release build are not what users read. On macOS `strip -x` takes the local symbols alone, since DPI-C libraries and VPI plugins call the functions that the driver exports (corrected 2026-12-19, [#289](https://github.com/kurochan001/kirimasim/issues/289)) |
| `bin/unr-targets` | the target tables of kirimasim-unr, which must follow the simulator beside it (added 2026-12-23, approved; [note](unr-targets-proposal.md)) |
| `include/svdpi.h` | users compile DPI-C code against the types of 1800-2023 H.7 |
| `share/kirimasim/examples/user_manual/` | the counter example, which the acceptance runs and the user manual describes |
| `LICENSE` | Apache-2.0 with LLVM exceptions |
| `THIRD_PARTY_NOTICES.md` | the notices the MIT components ask to travel with the executable |

The English text of every document, as in the repository. No kernel headers and no archives: the driver carries the first, and the second belongs to proposal 2.

**Alternative:** ship the kernel headers too, for readers of generated C++. Not recommended: they would be a second copy of what the driver embeds, and they would drift.

## Proposal 2: `lib-create` is not promised by the archive

The archive's promise is the driver of D1: the VM, the native tier and the command line. `lib-create` stays a feature of a build tree, and [README](../../README.md) and [USER_MANUAL](../USER_MANUAL.md) say so where they describe it.

**Alternative:** ship the five archives beside the executable and let `lib-create` find them (an environment variable or a directory beside the executable). The archives are 9.7 MB in this release build, and the compiler paths that it uses are ordinary ones, so this is smaller than it sounds; it is still a change of the driver, and a separate item. Recommended: not now.

## Proposal 3: how the pieces are linked, and the oldest systems

- **Linux:** build on `ubuntu-24.04` with the image's GCC 13, the oldest GCC that CI accepts; its warnings are shown, not made errors (amended 2026-12-16: at `-O3` GCC 13 warns of bounds in `FrameValue::write` and in comparing byte vectors that a check before the access keeps, and CI's GCC 13 job builds the `dev` preset, where they do not appear); the dependencies stay static and the C++ runtime the system's. The archive runs on glibc 2.38 or later with GLIBCXX 3.4.32: Ubuntu 24.04, Debian 13, Fedora 40 and later. Debian 12 and RHEL 9 (glibc 2.36 and 2.34) are not covered. Covering them needs a build in an older container, for example manylinux_2_28 with glibc 2.28, and a C++23 compiler installed there; that adds a toolchain and is a later item, not this one.
- **macOS:** build on `macos-26` (arm64) with the image's AppleClang and `-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0`, so the archive declares macOS 14 or later on Apple silicon. macOS 13 and Intel Macs are not covered; a second architecture needs a second runner and a second archive.
- **Signing:** the linker gives the arm64 executable an ad-hoc signature, and the archive keeps it. The archive is not notarized: notarization needs an Apple Developer account and its ID, team and password in secrets, and the maintainer's confirmation that the account exists. Until then the release notes give the two ways to open an unsigned download (a right click and Open, or `xattr -d com.apple.quarantine`). If the account exists, notarization is a later item.
- **The C++ runtime on Linux** stays the system's: every system that meets the glibc floor carries a new enough libstdc++. Linking it statically would remove the GLIBCXX floor but put a second C++ runtime beside the one a native module links, which the acceptance would have to check. Not recommended.

## Proposal 4: the workflow and the acceptance

A new `.github/workflows/release.yml`:

- **When:** `release: types: [published]`, and `workflow_dispatch` with a tag and an `upload` choice that defaults to off. The handoff words it as a tag push; publishing a release creates its tag, and it is the moment the notes and the page exist. A tag pushed by hand runs before the release is published, and the job that attaches the assets would have no release to attach them to.
- **`linux` and `macos` jobs:** check out the tag, run the existing `fst-dependencies` action, configure the `release` preset, with `-DKIRIMASIM_WERROR=ON` on macOS (amended 2026-12-16, proposal 3), build, run `tools/check_release_flags.py`, assemble the directory of proposal 1, strip the executable, make the archive, and upload it as a workflow artifact.
- **`attach` job:** download the two artifacts, write `kirimasim-<version>-SHA256SUMS`, and run `gh release upload "$GITHUB_REF_NAME" ... --clobber`. It needs `permissions: contents: write`; the other jobs keep `contents: read`. That permission is the change of CI policy that the handoff says waits for the maintainer, and this proposal asks for it.
- **`accept` jobs** on `ubuntu-24.04` and `macos-26`: download the assets of the release, or of the workflow's artifacts when `upload` is off, check the sums, unpack, run `bin/kirimasim --version`, run the counter example of the user manual and compare its output, and run the same example with `--tier=native`. Both runners carry a compiler, so this checks the promise of proposal 1 and whether a native module built by another compiler runs. It checks what a user downloads, not the build tree.
- Actions are pinned by full commit SHA as the other workflows do; no new action and no new secret; `gh` and `sha256sum` are on the runners, and macOS uses `shasum -a 256`.
- One run per tag. The release page carries no assets while the two builds run.

## Proposal 5: the documents

- `THIRD_PARTY_NOTICES.md` and its Japanese version: "No built kirimasim has been released yet." becomes false. Replace it with what an archive holds and where the file sits in it.
- `README.md` and `USER_MANUAL.md`: the build section gains the download of an archive, and says what the archive does not cover, the `lib-create` of proposal 2 and the systems of proposal 3. The Japanese versions follow.
- `CHANGELOG.md` and its Japanese version: one line under Unreleased.
- The release notes stay the maintainer's, written from the CHANGELOG; they name the archives, the sums, the compiler of the native tier, and the systems not covered.

## Not confirmed

- Whether `macos-26`'s SDK and slang build with a 14.0 deployment target, and whether the result runs. The acceptance checks the runner's own macOS only.
- Whether the Linux floor stays glibc 2.38 when the workflow builds with GCC 13; this note measured a Clang 23 build. The workflow reads `objdump -T` and the release notes record the floor.
- Whether an Apple Developer account exists for notarization.
- Whether a native module compiled by another compiler, the acceptance runner's `c++`, runs against a driver built with GCC 13. The acceptance tries it; a failure would make `--tier=native` a promise only for the compiler that built the driver, which is worth knowing before the first archive ships.
- The size and the time of an archive. This note measured 45.1 MB stripped on this machine; a CI runner may differ.

## Approvals this note needs

1. Proposal 1: the three assets and the contents of the directory (recommended).
2. Proposal 2: `lib-create` stays a feature of a build tree (recommended), or the archives and the driver change come with this item.
3. Proposal 3: Linux on `ubuntu-24.04` with glibc 2.38, macOS 14 or later on arm64, and unsigned archives (recommended).
4. Proposal 4: the workflow, its trigger and `contents: write` (recommended).
5. Proposal 5: the documents (recommended).
