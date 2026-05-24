# Roadmap: BiSheng C translation of the lighttpd main flow (Tiers 0–4)

> A **program of sub-projects**, not a single plan. Each module listed here gets its own
> `spec → writing-plans → execute → verify → merge` cycle, following the methodology proven by
> the buffer pilot. This document is the living index that sequences them and tracks status.
>
> Precedent: `docs/superpowers/specs/2026-05-23-buffer-c-to-bsc-pilot-design.md` (+ §9 Outcome)
> and `docs/superpowers/plans/2026-05-23-buffer-c-to-bsc-pilot.md`. Phase 2 spec already written:
> `docs/superpowers/specs/2026-05-23-array-c-to-bsc-pilot-design.md`.

## 1. Goal & committed scope

Translate the entire **non-plugin main process** of lighttpd to BiSheng C with ownership/borrow
annotations, hardening it against use-after-free / double-free / leaks — without modifying any
includer outside the file being translated, and without changing any of the four build systems.

**In scope (Tiers 0–4, ~33 files, ~40K LOC):** the core data structures, event/IO layer,
request/response/protocol layer, connection & server lifecycle, and configuration loader.

**Out of scope:** `mod_*` plugins; TLS backends (`mod_openssl`/`boringssl`/`mbedtls`/`wolfssl`/
`gnutls`/`nss`); `lemon.c` + `lempar.c` and the generated `configparser.c` (parser-generator
tooling — the grammar is not hand-translated); `*_win32.c` and other platform-only TUs;
`algo_*` (crypto helpers used mainly by modules); `src/t/test_*`.

## 2. Methodology (inherited from the buffer pilot — applies to every phase)

- **In-place annotation, dual-valid headers.** Annotate `<mod>.c` + `<mod>.h` only. The
  `src/bsc_compat.h` macro shim makes every BSC keyword vanish under plain C, so the not-yet-
  translated includers keep compiling unchanged. Each translated `.c` becomes a BSC-only TU.
- **Bottom-up dependency order.** Translate leaves first. A translated module's annotated header
  gives ownership info to consumers translated later, while staying dual-valid for those not yet
  translated. This is why the order in §4 matters.
- **`_Safe`-first, compiler-driven `_Unsafe`.** Write each function `_Safe` with a plain body;
  add `_Unsafe` only for the exact statement a diagnostic rejects. Never pre-wrap. An
  `_Unsafe { … }` block inside a `_Safe` function keeps the function `_Safe`.
- **Atomic ownership pivot per module.** When a module's central heap field is promoted to
  `_Owned`, every raw access to it across the whole file must be fixed in one commit (ownership
  errors fire even outside `_Safe`), exactly as buffer's Task 2 did.
- **No public-type changes.** Do not promote a value-embedded struct to `_Owned struct`, and do
  not convert a C-OO vtable to a `_Trait`, when the type is embedded/used by includers — that
  breaks the dual-valid constraint. (This caps the achievable depth on C-OO modules; see §5.)
- **★ Encapsulate unsafe at boundaries; keep the main flow `_Safe` (user directive, 2026-05-24).**
  Do NOT scatter `_Unsafe` through business logic. Confine raw operations (union access, raw
  cursors, syscalls, libc calls) to small, dedicated **boundary helpers / accessor functions**
  that expose a clean `_Safe` API. Higher-tier main-flow modules (request, response, connections,
  server, h1, h2, configfile) must read as clean `_Safe` logic that calls those safe APIs and
  contains little-to-no `_Unsafe`. When a consumer needs a raw operation, **add a safe accessor to
  the owning low-level module** (or use a libcbs safe view such as `Slice`/`SliceMut`) rather than
  inline an `_Unsafe` in the consumer. `_Unsafe` density is acceptable only inside the lowest
  boundary layer (the data-structure/codec internals), and even there it should be minimized.
  Retro-fit already-translated leaf modules toward this only if cheap; the directive binds most
  strongly as the tiers climb toward the actual request path.
- **Per-module success criteria (A–D), every phase:**
  - **A** `<mod>.c` borrow-checks clean under `-x bsc -fsyntax-only` (exit 0).
  - **B** `<mod>.h` stays dual-valid: every includer parses under gcc with zero
    `<mod>.h`-related failures (+ spot-check stock-clang & BSC-plain-C).
  - **C** behavioral parity: build the module's `test_<mod>` via the direct BSC parity runner
    (BSC-compile the module + its translated deps, gcc-compile the harness using the headers,
    link `-lstdcbs`) → exit 0. The repo `src/t/test_*.c` is never modified.
  - **D** real `_Owned`/`_Borrow` present; every `_Unsafe` traces to a named diagnostic.
- **Per-module documentation:** append an Outcome section to that module's spec (annotation
  counts + `_Unsafe` taxonomy + escalations) and a NEWS line; merge to `master` only when A–D pass.

## 3. Execution protocol

```
for each module in dependency order (§4):
    1. spec      — short design doc in docs/superpowers/specs/ (reuse this roadmap's
                   per-module notes; brainstorm only where the ownership model is non-obvious)
    2. plan      — writing-plans → docs/superpowers/plans/<date>-<mod>-...md (task-by-task)
    3. execute   — executing-plans / subagent-driven-development, verify after every edit
    4. verify    — success criteria A–D
    5. finish    — finishing-a-development-branch (merge when green)
    6. update    — tick this roadmap's status table (§4); record outcome in the module spec
at each TIER BOUNDARY: re-evaluate — did the tier hit BSC limits? adjust scope/order before
    starting the next tier (the upper tiers are where translation may stop being worthwhile).
```

One module per branch/cycle. Never batch multiple modules into one translation commit — it is
neither safely verifiable nor reviewable.

## 4. The dependency-ordered phase list (status tracker)

> **⛔ FOUNDATIONAL LIMITATION discovered during Phase 3 (2026-05-24).** BSC forbids a
> global/static (or array) of any type that *contains* an `_Owned` member, and forbids
> initializing an `_Owned` pointer from a string literal. Phase 1 made `buffer.ptr` an
> `_Owned` pointer, so **`static const buffer = {literal}` globals — a pervasive lighttpd
> idiom (method/version/status tables, default values, well-known strings) — cannot exist in
> an `-x bsc` TU.** Modules that define such globals are **blocked** from `-x bsc` translation
> under the current buffer design (verified: a lone `static const buffer x = {CONST_STR_LEN("h")+1,0}`
> fails with "type of global variable cannot be qualified by '_Owned'" + "cannot cast 'char[]'
> to 'char *_Owned _Nullable'"). The rule is broader than `const buffer` — ANY global/static of a
> buffer-embedding struct is banned — but an empirical `-x bsc` sweep (2026-05-24) found only
> **3 in-scope modules** actually hit it: **`http_kv`** (`const buffer` array), **`server`**
> (`const buffer` global), **`log`** (`fdlog_st` global embeds buffer). `chunk`,
> `http-header-glue`, `gw_backend` do NOT hit the wall (earlier grep guesses were false positives —
> they only use `const buffer *` pointers). Resolving the 3 requires a buffer-design decision, not
> a per-module fix.

Legend: ✅ done · 📝 spec written · ⬜ not started · ⛔ blocked (const-buffer-global limitation) · ⚠ high risk

### Tier 0 — Foundation: data structures + low-level utilities
| # | Module | LOC | Depends on (project headers) | Key challenge | Status |
|---|--------|----:|------------------------------|---------------|--------|
| 1 | `buffer` | 1100 | — | central growable byte buffer; `_Owned ptr` | ✅ done (merged) |
| 2 | `base64` | 175 | — (leaf) | encode/decode tables (raw cursor) | ✅ done (Approach A; 4 fns `_Safe`, dual-valid) |
| 3 | `array` | 654 | buffer, ck | C-OO `data_unset` vtable + downcasts; owning `data[]` vs aliasing `sorted[]` | ✅ done (Approach A; 28 fns `_Safe`, dual-valid) |
| 4 | `http_kv` | 110 | buffer | well-known method/status string tables | ⛔ const-buffer globals |
| 5 | `burl` | 536 | base64, buffer | URL encode/decode (raw cursor work like buffer encode) | ✅ done (19 fns `_Safe`, dual-valid) |
| 6 | `log` | 507 | ck, fdlog | logging; `fdlog_st` global embeds buffer | ⛔ global embeds buffer |
| 7 | `sock_addr` | 739 | log | socket-address **union** handling (union access care) | ✅ done (16 fns `_Safe`; union/syscall `_Unsafe` confined; no test→A+B) |
| 8 | `http_date` | 294 | buffer, log | date formatting (raw cursor + `strftime`) | ⬜ |
| 9 | `http_header` | 422 | array, buffer (request.h fwd-only) | header storage over array; embeds buffers | ⬜ |
| 10 | `keyvalue` | 582 | burl, log | small tables + helpers | ⬜ |
| 11 | `chunk` | 1945 | buffer (fdevent/log hdrs) | ⚠ chunkqueue: memory **and** file chunks, mmap/sendfile, tempfile + fd lifecycle | ⬜ ⚠ |

### Tier 1 — Event / IO
| # | Module | LOC | Depends on | Key challenge | Status |
|---|--------|----:|------------|---------------|--------|
| 12 | `fdevent_fdnode` | 179 | fdevent | fd-node table | ⬜ |
| 13 | `fdevent` | 988 | ck, log | ⚠ poller abstraction; raw fd ops, callback fn-pointers | ⬜ ⚠ |
| 14 | `fdevent_impl` | 1021 | fdevent | ⚠ platform pollers (epoll/kqueue/poll/select) behind `#ifdef` | ⬜ ⚠ |
| 15 | `rand` | 612 | ck, fdevent | RNG; mostly `_Unsafe` syscall/crypto seam | ⬜ |
| 16 | `network_write` | 713 | chunk, fdevent | sendfile/writev seams (raw I/O) | ⬜ |
| 17 | `network` | 1032 | connections, fdevent, sock_addr | ⚠ socket setup/accept | ⬜ ⚠ |
| 18 | `stat_cache` | 1522 | algo_splaytree, fdevent | ⚠ splaytree of pointers + FAM/inotify; aliasing | ⬜ ⚠ |

### Tier 2 — Request / Response / Protocol
| # | Module | LOC | Depends on | Key challenge | Status |
|---|--------|----:|------------|---------------|--------|
| 19 | `reqpool` | 343 | request | `request_st` pool lifecycle | ⬜ |
| 20 | `request` | 1644 | http_header, http_kv, sock_addr | ⚠ request parsing; large `request_st` struct (many buffers) | ⬜ ⚠ |
| 21 | `http_status` | 152 | request | status-line tables | ⬜ |
| 22 | `response` | 1001 | chunk, http_header, request, stat_cache | response assembly | ⬜ |
| 23 | `http_range` | 495 | chunk, http_header, request | range parsing | ⬜ |
| 24 | `http_chunk` | 556 | chunk, http_header, request, stat_cache | chunked-encoding helpers | ⬜ |
| 25 | `h1` | 996 | chunk, http_header, request, response | HTTP/1 framing | ⬜ |
| 26 | `h2` | 3882 | chunk, http_header, request, response | ⚠⚠ HTTP/2: multiplexed streams (`hxcon` r[8]), HPACK, async I/O — largest/highest risk | ⬜ ⚠ |
| 27 | `http-header-glue` | 1558 | many | shared header glue | ⬜ |
| 28 | `http_cgi` | 370 | http_header, request | CGI env assembly | ⬜ |

### Tier 3 — Connection & Server
| # | Module | LOC | Depends on | Key challenge | Status |
|---|--------|----:|------------|---------------|--------|
| 29 | `connections` | 948 | h1, request, response, sock_addr_cache | ⚠ connection state machine; ties together everything | ⬜ ⚠ |
| 30 | `server` | 2415 | connections, network, h1, response, … | ⚠⚠ `main()`, fork, signals, event loop, global state | ⬜ ⚠ |

### Tier 4 — Configuration
| # | Module | LOC | Depends on | Key challenge | Status |
|---|--------|----:|------------|---------------|--------|
| 31 | `data_config` | 183 | array, buffer | 4th `data_unset` subtype (C-OO again) + config nodes | ⬜ |
| 32 | `configfile-glue` | 742 | data_config, request, … | config evaluation glue | ⬜ |
| 33 | `configfile` | 2822 | configparser (gen.), keyvalue, … | ⚠ config loader; interfaces with generated `configparser.c`; `data_config` OO | ⬜ ⚠ |

> `ck.c` (459) is the **allocator/assert boundary** (`ck_calloc`/`ck_realloc_u32`/`ck_assert`).
> It is the inherent `_Unsafe` seam other modules wrap, not a `_Safe` translation target. Action:
> ensure `ck.h` parses under `-x bsc` (done implicitly by buffer); leave `ck.c` raw, or migrate
> callers to libcbs `safe_malloc`/`__take_from_raw` per-module as buffer did. Decide per consuming
> module; not a standalone phase.

## 5. Cross-cutting concerns

- **Recurring C-OO `data_unset` pattern** (array, data_config): downcasts + raw fn-pointer
  vtable. Under the no-includer-change constraint these stay `_Safe`-interface-with-`_Unsafe`-
  seams; the `_Trait` conversion that would make them fully safe is a separate, type-breaking
  effort gated behind relaxing the constraint (tracked as the eventual "Tier 5: deepen" work).
- **Large request/connection structs** (`request_st`, `connection`, `hxcon`) embed many buffers
  and raw pointers. Promoting their fields to `_Owned` is an atomic per-struct pivot that ripples
  to every accessor across multiple files — sequence so the struct's owning module is translated
  before its heavy consumers.
- **Platform `#ifdef` thickets** (fdevent_impl, network, server): only the actively-compiled
  branch is checked under `-x bsc`; document which platform branch the verify covers.
- **Generated `configparser.c`**: never hand-edit. `configfile.c` must keep calling into it via
  a dual-valid interface; the parser stays plain C.
- **`_Unsafe` honesty:** the deeper the tier, the more a module is "`_Safe` interface over
  `_Unsafe` body." Each module spec states its realistic safety ceiling up front (as the array
  spec does), so reviewers know what the translation does and does not guarantee.

## 6. Risk register & re-evaluation gates

High-risk modules (⚠) concentrate in Tiers 1–4. The realistic outcome for some (`fdevent_impl`,
`network`, `h2`, `server`, `stat_cache`, `configfile`) is a thin `_Safe` interface over largely
`_Unsafe` bodies — the syscall/async/global-state seams are where BSC's single-owner model has
the least to offer. **Gate decisions** at each tier boundary:

- After **Tier 0**: foundation is the high-value core; confirm chunk.c's file-chunk ownership was
  tractable before committing to Tier 1.
- After **Tier 1**: if fdevent/network were ~all-`_Unsafe`, reconsider whether Tiers 2–4 are worth
  full translation vs. selective hardening of the data-structure-heavy parts only.
- After **Tier 2**: h2.c is the bellwether; if it resists, scope Tier 3–4 down to interfaces.

Stopping early at a gate is a valid outcome — the foundation tier alone delivers most of the
memory-safety value, since every upper layer flows data through those structures.

## 7. Immediate next action

**`array` (#3) is complete** (Approach A; spec §12 Outcome; A–D green; dual-valid). Next:
continue Tier 0 with the pure-leaf utilities — **`base64` (#2)** and **`http_kv` (#4)** are the
smallest, lowest-risk next targets — then `burl`/`log`/`sock_addr`/`http_date`/`http_header`/
`keyvalue`, leaving the heavier `chunk` (#11) for last in the tier. Each follows the same
spec → writing-plans → subagent-driven execute → verify A–D → merge → tick cycle.
Key lesson banked from `array` for every later module: the re-borrow cascade from an
already-annotated dependency header is larger than the `->ptr` sites — it hits every `&field`
buffer-API arg and every `static inline` body in the consuming header, so budget the
owned-correctness pivot accordingly.
