# lz4-nano

[![nanolized by nanolize](https://img.shields.io/badge/nanolized_by-nanolize-76B900?style=flat&labelColor=050607)](https://nvlabs.github.io/nanolize/)
[![Upstream](https://img.shields.io/badge/upstream-lz4%2Flz4%4078e6fdcf-050607?style=flat&labelColor=16181B)](https://github.com/lz4/lz4/tree/78e6fdcf6376829e9c83217ae8db38335a270aa3)
[![Source Tokens](https://img.shields.io/badge/source_tokens-%E2%88%9260.7%25-76B900?style=flat&labelColor=050607)](#2-size--scope-breakdown)
[![Behavior Checks](https://img.shields.io/badge/behavior_checks-31%2F31_pass-76B900?style=flat&labelColor=050607)](#3-verification--benchmarks)
[![License](https://img.shields.io/badge/license-BSD--2--Clause_%2F_GPL--2.0%2B-4C7614?style=flat&labelColor=050607)](LICENSE)
[![Verification Demo](https://img.shields.io/badge/demo-verification_report-76B900?style=flat&labelColor=050607)](https://nvlabs.github.io/nanolize/results/lz4/)

A [*nanolize*](https://nvlabs.github.io/nanolize/) rewrite of [`lz4/lz4`](https://github.com/lz4/lz4/tree/78e6fdcf6376829e9c83217ae8db38335a270aa3) at commit `78e6fdcf` — keeping the core C compression library (`lib/`: block, HC, frame, file, xxhash; **7 / 11 capabilities**, `scope=core`): **−46.0% in-scope tokens** (`196,997 → 106,483`) and **−60.7% source tokens** excluding kept verbatim files (`269,600 → 105,925`), passing all **31 / 31 frozen behavior checks** and **1 / 1 installation check**.

> The original upstream README is preserved in [`README.md`](README.md). To inspect the exact rewrite diff against the upstream snapshot, run `git diff b7afc4c9 d4478bf5` (the upstream snapshot and the rewrite, the first two commits of this repository).

---

## 1. Nanolization Summary

| Field | Value |
|---|---|
| **Upstream Repository** | [`lz4/lz4`](https://github.com/lz4/lz4) |
| **Base Commit** | [`78e6fdcf6376829e9c83217ae8db38335a270aa3`](https://github.com/lz4/lz4/tree/78e6fdcf6376829e9c83217ae8db38335a270aa3) (`78e6fdcf`) |
| **License** | BSD 2-Clause (`lib/`) / GPL-2.0-or-later (other files) ([`LICENSE`](LICENSE)) |
| **Domain / Language** | Extremely fast lossless compression library · C |
| **Scope** | `Selected` (`scope=core`) — **7 / 11** capabilities retained (`6` verified, `1` `program-support` kept verbatim; `4` dropped: `cli`, `examples`, `gen-manual`, `ossfuzz`) |
| **In-Scope Size (source & config, excl. kept)** | `196,997 → 106,483` tokens (**−46.0%**, 54.05% retained) |
| **Source-Only Size (excl. kept, incl. unselected)** | `269,600 → 105,925` tokens (**−60.7%**, 39.29% retained) · `24,823 → 8,940` lines (**−64.0%**) · `52 → 11` rewritten/dropped code files |
| **Kept Verbatim** | `11` files · `23,781` tokens (byte-identical to upstream, incl. `program-support` test helpers) |
| **Behavior Checks** | **31 / 31 passed** (`630` test cases; `19` designed test files + `4` scenario files = `23` files under `tests/nanolize_contracts/`) |
| **Installation Checks** | **1 / 1 passed** (C library build & link) |
| **Performance Criteria** | Not measured (`performance=off`) |
| **Run Status** | `succeeded` (no gaps; see [Section 4](#4-verification-scope--known-gaps)) |
| **Run Cost & Wall Time** | `$118.42` · `1h 34min` |
| **Harness & Agent** | *nanolize* (`main@e79de5dd`, v0.8.0) · Claude Fable 5.2 (`effort=high`, `scope=core`, `unattended=on`, `pair=on`, `parallel=on`, `untested=rewrite`) · `2026-12-02` |
| **Interactive Demo** | [nvlabs.github.io/nanolize/results/lz4/](https://nvlabs.github.io/nanolize/results/lz4/) |

---

## 2. Size & Scope Breakdown

Measured across source and configuration files (excluding tests; tiktoken `cl100k_base`):

| Category | Files (Orig → Nano) | Lines (Orig → Nano) | Tokens (Orig → Nano) | Token Change |
|---|---:|---:|---:|---:|
| **In-scope source & config (excl. kept & dropped)** | — | — | 196,997 → 106,483 | **−46.0%** |
| **Source-only excl. kept (incl. unselected features)** | 52 → 11 | 24,823 → 8,940 | 269,600 → 105,925 | **−60.7%** |
| **Job-reported (incl. 44 dropped-only files `112,666` tokens)** | — | — | 309,663 → 106,483 | **−65.6%** |
| **Kept verbatim** (unchanged bytes) | 11 → 11 | — | 23,781 → 23,781 | 0.0% |

**What was kept verbatim (`11` files, `23,781` tokens):**
- `program-support` helper files required by `tests/Makefile` (`programs/lorem.c`, `programs/lorem.h`, `programs/platform.h`, `programs/timefn.c`, `programs/timefn.h`, `programs/util.h`), `build/meson/GetLz4LibraryVersion.py`, and supporting build/license files.

**What was omitted (`scope=core`, `44` dropped-only files, `112,666` tokens):**
- `cli` (standalone `lz4` CLI front-end), `examples/`, `gen-manual` (`contrib/gen_manual/`), and `ossfuzz/`.

---

## 3. Verification & Benchmarks

### 3.1 Run Verification Summary

| Verification Track | Result | Notes |
|---|---|---|
| **Frozen behavior checks** | **31 / 31 pass** | `630` test cases (`19` designed test files + `4` scenario files with `63` cases under `tests/nanolize_contracts/`, covering block, HC, frame, file, and xxhash APIs) |
| **Installation checks** | **1 / 1 pass** | `liblz4` compiles cleanly with CMake/Make |
| **Performance criteria** | Not measured | `performance=off` for the 2026-12-02 benchmark batch |
| **Run cost & wall time** | `$118.42` · `1h 34min` | End-to-end *nanolize* rewrite run |

### 3.2 Project-Page Demo Reference

- The interactive project-page demo at [nvlabs.github.io/nanolize/results/lz4/](https://nvlabs.github.io/nanolize/results/lz4/) showcases equivalence (**6 / 6 byte-identical** block/dictionary/error cases) and C speed benchmarks (`0.96×`–`1.02×` via `gcc 11.4.0 -O3`) on the code of this repository: the `2026-12-02` `scope=core` run on commit `78e6fdcf` (`31 / 31` checks across block, HC, frame, file, and xxhash).

---

## 4. Verification Scope & Known Gaps

*nanolize* reports verification outcomes and boundaries explicitly rather than claiming complete equivalence:

- **Run status**: `succeeded` (`0` recorded gaps; all `6` rewritten core capabilities verified, `1` `program-support` capability kept verbatim).
- **Scope (`core`)**: `cli`, `examples`, `gen-manual`, and `ossfuzz` were excluded by `scope=core`.
- **Static join check**: `carried_joins` was `not_checked` for C (no C static reader active).
- **No performance checks**: Run executed with `performance=off`.
- **Advisory size target**: Job-reported whole-baseline ratio met 50% (`34.39%`); on strictly in-scope files alone, retained size is `54.05%` (`−46.0%`).

---

## 5. Quick Start

### Building the Library

Requires a C compiler (`gcc` or `clang`) and `make` (or `cmake`).

```bash
git clone https://github.com/nanolize/lz4-nano.git
cd lz4-nano

# Build liblz4 static and shared libraries
make -C lib

# Or build via CMake
cmake -S build/cmake -B build_out -DLZ4_BUILD_CLI=OFF -DLZ4_BUILD_LEGACY_LZ4C=OFF
cmake --build build_out
```

### Basic Usage (C API)

```c
#include "lz4.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    const char * src = "nanolize compresses code while preserving behavior!";
    int src_size = (int) strlen(src) + 1;
    int max_dst = LZ4_compressBound(src_size);
    char compressed[256], restored[256];
    int csize = LZ4_compress_default(src, compressed, src_size, max_dst);
    int dsize = LZ4_decompress_safe(compressed, restored, csize, sizeof(restored));
    printf("orig=%d compressed=%d restored=%d text=%s\n", src_size, csize, dsize, restored);
    return 0;
}
```

### Running Tests

```bash
# Build and run library unit tests
make -C tests fullbench frametest fuzzer

# Frozen nanolize contract & scenario tests live under tests/nanolize_contracts/
ls tests/nanolize_contracts/
```

---

## 6. Repository Layout & Differences from Upstream

### Layout

- `lib/` — Rewritten core C library (`lz4.c`, `lz4.h`, `lz4hc.c`, `lz4hc.h`, `lz4frame.c`, `lz4frame.h`, `lz4file.c`, `lz4file.h`, `xxhash.c`, `xxhash.h`, `Makefile`)
- `programs/` — Preserved `program-support` test helpers (`lorem.{c,h}`, `platform.h`, `timefn.{c,h}`, `util.h`)
- `build/` — CMake, Meson, and platform build definitions
- `tests/` — Upstream test harnesses plus `23` frozen contract & scenario test files under `tests/nanolize_contracts/`

### Key Differences from Upstream (`78e6fdcf`)

- **Core library rewritten**: `lib/` sources (`lz4`, `lz4hc`, `lz4frame`, `lz4file`, `xxhash`) rewritten from scratch while preserving the public C API (`−46.0%` in-scope tokens, `−64.0%` code lines across rewritten/dropped files).
- **Scoped to core**: Standalone CLI (`programs/lz4cli.c` etc.), `examples/`, `contrib/gen_manual/`, and `ossfuzz/` omitted under `scope=core`.
- **Non-functional repo files trimmed**: `.github/`, `doc/`, `Makefile` (root), `NEWS`, `INSTALL`, `SECURITY.md`, and `CODING_STYLE` were removed during nanolization.
- **Preserved documentation**: Upstream [`README.md`](README.md) is kept at the repository root with a top notice linking here (with links to removed docs/examples/manpages redirected to commit `78e6fdcf`), and [`LICENSE`](LICENSE) is preserved verbatim.
- **Inspecting exact changes**: Commit 1 (`b7afc4c9`) is the unmodified upstream snapshot at `78e6fdcf`; Commit 2 (`d4478bf5`) applies the nanolized rewrite and documentation. Later commits change this document only.

---

## 7. About *nanolize*, License & Citation

[*nanolize*](https://nvlabs.github.io/nanolize/) rewrites a repository from scratch into a nano one — cutting code tokens while preserving selected behaviors under frozen verification.

- **Project Page**: [nvlabs.github.io/nanolize/](https://nvlabs.github.io/nanolize/)
- **Documentation**: [ggeeyyi.github.io/nanolize-docs/](https://ggeeyyi.github.io/nanolize-docs/)
- **Organization**: [github.com/nanolize](https://github.com/nanolize)

### License & Attribution

This repository is a derivative work of [LZ4](https://github.com/lz4/lz4) and remains licensed under **BSD 2-Clause** (for `lib/`) and **GPL-2.0-or-later** (for other files; see [`LICENSE`](LICENSE)). All original copyrights belong to Yann Collet and LZ4 contributors.

### Citation

```bibtex
@misc{lz4,
  title        = {LZ4 - Extremely fast compression},
  author       = {Yann Collet and LZ4 contributors},
  howpublished = {\url{https://github.com/lz4/lz4}},
  year         = {2011}
}

@techreport{nanolize2026,
  title  = {nanolize Code with Agents},
  author = {{nanolize Contributors}},
  year   = {2026}
}
```
