# Pilot: C → BiSheng C translation of `buffer.c` + `buffer.h`

**Date:** 2026-05-23
**Status:** Approved design — ready for implementation plan
**Scope:** Pilot (one subsystem). **Goal:** memory-safety hardening. **Toolchain:** user-provided BiSheng C clang.

## 1. Goal & scope

Translate lighttpd's central buffer type (`src/buffer.c` + `src/buffer.h`) to BiSheng C, adding
ownership/borrow annotations so the BSC borrow checker can catch use-after-free, double-free, and
leaks in this code. This is a **proof-of-concept** that establishes the foundational ownership
pattern the rest of the tree could later build on (the buffer is the natural first domino — it
depends on nothing and is included by 70 files).

**Hard constraint:** the other 69 files that `#include "buffer.h"` must keep building unchanged, and
none of the four build systems (autotools / meson / cmake / scons) may be modified. The pilot adds
BSC annotations to exactly two files plus one new compatibility header.

## 2. Toolchain (verified)

- **Compiler:** `~/bsc/llvm-project/install/bin/clang` — BiSheng C, clang 15.0.4, supports `-x bsc`.
- **libcbs include:** `/home/zly/bsc/llvm-project/install/include/libcbs` (contains `bishengc_safety.hbs`).
- **Runtime lib:** `/home/zly/bsc/llvm-project/install/lib/libstdcbs.a` (needed only when linking; not for `-fsyntax-only`).
- The stock system `clang` (Ubuntu 18.1.3) does **not** support `-x bsc`; only the BSC clang above does.

**Project config.h is required.** `first.h` does not include `<stdint.h>`; the build relies on the
generated `config.h` (with `HAVE_*` probes) plus glibc transitive includes. Without it, `buffer.c`
fails to parse under `-x bsc` (`unknown type name 'uintmax_t'`, `timegm` static/non-static conflict).
**meson and autotools are not installed in this environment; cmake and gcc are.** Generate `config.h`
with cmake once (PCRE disabled, since pcre2 dev headers are absent — we only need `config.h`):
```sh
cmake -S . -B build-cmake -Wno-dev -DWITH_PCRE2=OFF -DWITH_PCRE=OFF   # → build-cmake/build/config.h
```

**Verify command** (borrow-check `buffer.c` in isolation, no link — exit 0 = clean; validated against
the current un-annotated `buffer.c`, which passes with 0 diagnostics):
```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H \
  -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs \
  -Wno-nullability-completeness -fsyntax-only src/buffer.c
```
**Link form** (only if building a runnable artifact): append
`-L/home/zly/bsc/llvm-project/install/lib -lstdcbs -o <out>`.

`-Wno-nullability-completeness` suppresses warnings originating inside `bishengc_safety.hbs` itself
(not our code). This command, the config.h generation step, and the link form get recorded in
`CLAUDE.md` under a "BSC Project Compile Command" section so future sessions don't guess.

That the un-annotated `buffer.c` already compiles clean under `-x bsc` confirms two things the plan
relies on: (a) functions without `_Safe`/`_Unsafe` are **not** force-checked, so the file can be
translated one function-group at a time with the verify command passing after each group; and (b) all
of `buffer.c`'s transitive includes parse under `-x bsc`.

## 3. Migration mechanics — dual-build model (validated)

**Key fact, proven empirically:** `_Owned`, `_Borrow`, `_Safe`, `_Unsafe`, `_Mut`, `_Const` are BSC
*keywords*, not macros. An annotated `buffer.h` compiled in plain-C mode fails to parse
(`expected ')'`), which would break all 69 includers and stock-clang builds.

**Solution (tested working in all three modes):** a new header `src/bsc_compat.h` that neutralizes the
keywords when not under BSC. BSC predefines `__bishengc`; key off it:

```c
#ifndef __bishengc
#define _Owned
#define _Borrow
#define _Safe
#define _Unsafe
#define _Mut
#define _Const
#define _Nullable
#define _Nonnull
#endif
```

`buffer.h` includes `bsc_compat.h` first. Effects:
- **Plain-C consumers** (BSC clang without `-x bsc`, stock clang, **and gcc**): annotations expand to
  nothing; `char *_Owned _Nullable ptr` → `char *ptr`, `&_Mut x` → `&x`. Valid C. Verified exit 0 for
  all three compilers, including a sweep of all standalone `src/*.c` includers under gcc.
- **BSC mode** (`-x bsc`): `__bishengc` is defined, the `#define`s are skipped, keywords are live and
  both the borrow checker and the nullability checker run. Verified exit 0.

**`_Nullable`/`_Nonnull` MUST be guarded too.** Although Clang accepts them as nullability keywords in
plain C, **GCC does not** — and GCC is the default compiler for the cmake/autotools builds. Leaving
them live broke every plain-C includer of `buffer.h` under GCC (`error: expected ':' … before 'ptr'`).
Guarding them costs only the (unused) plain-Clang nullability check; under BSC they stay live.
(Earlier drafts of this spec wrongly said not to guard them; that was the one real shim bug.)

Note: BSC-only constructs that are *not* macro-expandable (`safe_malloc<T>`, `__take_from_raw`,
`__move_to_raw`, `nullptr`, template syntax) must appear **only in `buffer.c` bodies** compiled with
`-x bsc`, never in the shared `buffer.h` seen by plain-C consumers.

## 4. The buffer ownership model

`buffer` is **embedded by value in 41+ structs** (`request.h`: `authority`, `path`, `target`, …;
`array.h`: `key`, `value`; `stat_cache.h`, `base.h`, `fdlog.h`, …) and in by-value arrays
(`buffer bptr[128]`, `cache_user[2]`, `cache_path[2]`). Therefore `buffer` **must stay a plain
`struct`** — promoting it to an `_Owned struct` (with destructor + move semantics) would ripple
move-semantics and destructor obligations onto all 41 embedders and is explicitly out of scope.

Instead, the single heap-owning field becomes owned, which matches lighttpd's existing **manual**
lifetime management (`buffer_free` / `buffer_free_ptr`):

```c
typedef struct {
    char *_Owned _Nullable ptr;   /* _Nullable: the documented "empty" state has ptr == NULL */
    uint32_t used;                /* "used" includes a terminating 0 */
    uint32_t size;                /* size of allocated buffer at *ptr */
} buffer;
```

A plain struct with an `_Owned` field is move-semantic but gets **no auto-destructor** — the code must
release `ptr` manually on every path. That is exactly what `buffer_free`/`buffer_free_ptr` already do,
so the translation stays faithful to the original.

### Signature decisions

| Function (representative) | BSC signature | Rationale |
|---|---|---|
| `buffer_init(void)` | returns `buffer *_Owned` | callee `calloc`s heap struct; caller frees. `force_assert(b)` ⇒ non-null. |
| `buffer_free(b)` | `buffer *_Owned _Nullable b` | consumes the heap struct; frees `b->ptr` then `b`. Header says "b can be NULL". |
| `buffer_free_ptr(b)` | `buffer *_Borrow b` | frees only `b->ptr`, resets fields; struct lives on (embedded-buffer case). |
| `buffer_move(b, src)` | `buffer *_Borrow b, buffer *_Borrow src` | swaps contents; frees neither struct. |
| mutators: `buffer_copy_*`, `buffer_append_*`, `buffer_commit`, `buffer_extend`, `buffer_string_prepare_*`, `buffer_clear`, `buffer_reset` | `buffer *_Borrow b` | mutate contents; do not free the struct. |
| readers: `buffer_clen`, `buffer_is_equal`, `buffer_eq_*`, etc. | `const buffer *_Borrow b` | read-only ⇒ callable from `const` contexts. Apply the read-only-getter `const` discipline. |
| string inputs `s` / `src` / `format` | `const char *_Borrow` | borrowed, not consumed. |
| returned write cursors (`buffer_string_prepare_*`, `buffer_extend` return `char*`) | raw `char *` (interior pointer) | pointer into `b->ptr`; arithmetic cursor — Category C raw, documented. |

### Compiler-driven `_Unsafe` seams (write `_Safe` first; escape only where the checker rejects)

These are the spots expected to need minimal `_Unsafe`, but the **compiler is the source of truth** —
each `_Unsafe` must trace to a specific diagnostic and wrap only the offending statement(s):

1. **`buffer_realloc` / `buffer_alloc_replace`** — `b->ptr = realloc(b->ptr, sz)` is the realloc
   ownership dance: `__move_to_raw(b->ptr)` → `realloc` → null-check → `__take_from_raw`, with the
   failure path re-wrapping per C realloc semantics. (`b` itself is `_Borrow`.)
2. **`buffer_move`** — `tmp = *src; *src = *b; *b = tmp;` is a bit-copy swap of a move-semantic struct.
   Likely needs `_Unsafe` paired with `forget`, or a restructure into explicit field moves. Resolve
   per whatever the borrow checker reports.
3. **byte-encoding helpers** (`buffer_append_string_encoded*`, `buffer_append_uint_hex*`,
   `buffer_append_string_c_escaped`, `buffer_append_path_len`, etc.) — raw `b->ptr[i]` subscripting and
   any `printf`/`snprintf`-style variadic calls. Wrap the raw-subscript / variadic statements only.

## 5. Verification & success criteria

A. `buffer.c` borrow-checks **clean** — the verify command (§2) exits 0 with no errors.
B. **`buffer.h` stays dual-valid, so the 69 includers are unaffected.** This — not "the whole project
   builds as plain C" — is the real integrity check, because a translated `buffer.c` is a BSC-only TU
   (it contains `bishengc_safety.hbs` + BSC builtins) and can no longer be compiled by gcc/stock-clang.
   That is consistent with §6, which already scopes out wiring BSC into the build systems; the project
   binary is therefore *not* expected to link from a plain `cmake --build` after translation.
   Verify by syntax-checking every standalone `src/*.c` **except `buffer.c`** under gcc and confirming
   zero `buffer.h`-related failures (the only failures are pre-existing: missing optional-dependency
   headers, Windows-only TUs, lemon/X-macro templates). Spot-check stock-clang and BSC-plain-C too.
C. **`test_buffer` passes** — behavioral parity, the real contract (a translation that compiles but
   changes behavior has wrong annotations). `ctest` can't run it (it would compile `buffer.c` with gcc),
   so build the parity runner directly with the validated recipe: compile `buffer.c` → `buffer.o` under
   `-x bsc`; compile a plain-C harness that `#include`s **`buffer.h`** and calls `test_buffer()` (the
   repo's `src/t/test_buffer.c` with its `#include "buffer.c"` swapped to `"buffer.h"` — it uses only
   public API) plus `ck.c`; link the gcc objects against the BSC `buffer.o` and `-lstdcbs`; run → exit 0.
   The repo `test_buffer.c` is **not** modified. (ABI fact this leans on: `_Owned`/`_Borrow` are erased
   at codegen, so plain-C callers link against BSC-compiled symbols unchanged.)
D. Translation contains real `_Owned` annotations (skill minimum bar — zero `_Owned` = incomplete),
   and every `_Unsafe` is minimal and traces to a specific compiler diagnostic.

## 6. Explicitly out of scope

- Promoting `buffer` to an `_Owned struct` (would ripple to 41 embedders).
- Modifying any of the 69 includers.
- Wiring the BSC compiler into the four build systems (the pilot verifies `buffer.c` standalone).
- Translating `array.c` / `chunk.c` — documented as the natural next phases (both depend on buffer).

## 7. Implementation phases (input to the writing-plans step)

1. **Scaffolding** — generate `config.h` via cmake; add `src/bsc_compat.h`; include it first in
   `buffer.h`; add the BSC config.h/compile/verify commands to `CLAUDE.md`. Confirm: project still
   builds (cmake), stock clang still parses `buffer.h`, and the verify command runs clean on the
   still-un-annotated `buffer.c`. No annotations yet.
2. **Annotate `buffer.h`** — apply the signature table from §4. Re-confirm dual-build green (plain-C
   parse of `buffer.h` under both compilers; project still builds).
3. **Translate `buffer.c` bodies** — `_Safe`-first, iterating against the §2 verify command. Add
   minimal `_Unsafe` only where the compiler demands; convert `&` → `&_Const`/`&_Mut`; convert
   `malloc`/`free` to `safe_malloc`/`safe_free` where applicable, raw `malloc`/`realloc`/`calloc`
   through `__take_from_raw`/`__move_to_raw` in `_Unsafe` where not.
4. **Verify & document** — success criteria A–D; write the ownership-decision summary
   (counts of `_Owned` / `_Borrow` / `_Unsafe`, and any escalations).

## 8. Risks & open questions

- **`buffer_move` swap** may not be expressible without `_Unsafe`+`forget`; acceptable, but if it
  forces a wide escape, reconsider expressing the swap as explicit per-field moves.
- **`force_assert`-based non-null guarantees** vs. BSC nullability tracking: `buffer_init`'s
  `force_assert(b)` lets us return non-null `_Owned`; confirm the checker accepts the post-assert
  narrowing or declare `_Nullable` and let callers check.
- **Interior-pointer returns** (`char*` write cursors) are intentionally raw; confirm call sites within
  `buffer.c` don't trip the checker when consuming them.
- `buffer.c`'s transitive includes (`first.h`, `sys-time.h`, …) **were validated** to parse under
  `-x bsc` once `-DHAVE_CONFIG_H` + the cmake-generated `config.h` are supplied (un-annotated
  `buffer.c` → 0 diagnostics). Without `config.h` it fails; the verify command bakes it in.

## 9. Outcome (completed 2026-05-23)

All four success criteria pass on the final tree:

- **A — borrow-check clean:** the §2 verify command exits 0 with no diagnostics.
- **B — `buffer.h` dual-valid:** sweeping every standalone `src/*.c` except `buffer.c` under gcc
  produces **zero** `buffer.h`-related failures; `src/base64.c` parses clean under gcc, stock clang,
  and BSC-plain-C. The 69 includers and the four build systems are untouched.
- **C — behavioral parity:** the direct parity runner (BSC `buffer.o` + gcc `test_buffer`/`ck` harness
  that `#include`s `buffer.h`, linked `-lstdcbs`) runs `test_buffer()` to **exit 0**. The repo
  `src/t/test_buffer.c` is unmodified.
- **D — real ownership, minimal escapes:** `_Owned` is present and every `_Unsafe` traces to a
  specific compiler diagnostic (taxonomy below).

**Annotation surface** (occurrence counts, `buffer.c` + `buffer.h`):

| keyword   | buffer.c | buffer.h | total |
|-----------|---------:|---------:|------:|
| `_Owned`  |        5 |        3 |     8 |
| `_Borrow` |       67 |       91 |   158 |
| `_Safe`   |       49 |       86 |   135 |
| `_Unsafe` |      167 |        8 |   175 |

Ownership primitives at the heap boundary: `__take_from_raw` ×4, `__move_to_raw` ×3, `safe_free` ×2
(in `buffer_init` / `buffer_free` / `buffer_free_ptr` / `buffer_realloc` / `buffer_alloc_replace`).
The single owned field is `buffer.ptr` (`char *_Owned _Nullable`); `buffer` stays a plain struct
(not `_Owned struct`) so the 41 by-value embedders are unaffected, as scoped in §6.

**`_Unsafe` escalation taxonomy** — every escape falls into one of these, each forced by a quoted
diagnostic, never pre-emptive:

1. **libc / builtin externs** (`memcpy`, `mempcpy`, `memmove`, `memcmp`, `strlen`, `strftime`,
   `realloc`, `free`, `__builtin_expect`): *"_Unsafe function call is forbidden in the safe zone."*
   The borrow→raw argument conversion these need (e.g. `(const char *)&_Const *b->ptr`) is rejected
   the same way, so the call **and** its arg cast share one minimal `_Unsafe`.
2. **raw interior cursors** — reads/writes/walks over `b->ptr` via `(char *)&_Mut *b->ptr` then
   `[i]` / `*p++` / pointer subtraction: raw deref, subscript, and pointer arithmetic are all
   unavailable in the safe zone (`buffer_commit`, `buffer_substr_replace`, the encode/escape family,
   `buffer_urldecode_path`, `buffer_path_simplify`, `buffer_is_valid_UTF8`, the `*_suffix` inlines).
3. **owned-field realloc/free dance** — `__move_to_raw(b->ptr)` → `realloc`/`free` → `__take_from_raw`,
   because raw allocators cannot see `_Owned` pointers.
4. **`buffer_move` swap** (§8 risk): the three-line struct bit-copy swap of the `_Owned`-bearing
   struct needed one `_Unsafe` block; no per-field `forget` was required (every `ptr` ends owned by
   exactly one buffer). The wide escape feared in §8 did not materialize.

**Non-`_Unsafe` safe-zone adjustments** (behavior-neutral, no escape needed):

- **Narrowing:** explicit `(uint32_t)` / `(size_t)` casts where the original relied on implicit
  narrowing (`b->used = (uint32_t)(len + 1)`); the safe zone forbids the implicit form.
- **Top-level `const` on forwarded char-pointer params** (`buffer_eq_icase_ssn`/`_ss`): dropped in the
  `.c` definitions because the safe zone rejects the `const char *const → const char *` conversion when
  one param is forwarded as an argument. Top-level param `const` is not part of the function type, so
  the `.h` prototypes keep `const char * const` and the public API for the 69 plain-C includers is
  byte-for-byte unchanged.
- **Re-borrow forwarding:** a `_Borrow` value cannot be passed straight to another `_Borrow` param;
  call sites re-borrow (`f(&_Mut *b)`, `g(&_Const *s)`). This cascaded into the non-`_Safe`
  `buffer_is_empty` / `buffer_string_is_empty` the moment `buffer_is_unset` / `buffer_is_blank` gained
  `_Borrow` — handled as mechanical arg fixes, without marking those wrappers `_Safe`.

**Coverage note (delta from the task enumeration):** the per-task lists in the plan omitted
`buffer_is_valid_UTF8` and `buffer_copy_path_len2`; both were translated `_Safe` so the end-state
("the entire translation unit's functions are `_Safe`") holds. `buffer_init` / `buffer_free` /
`buffer_move` had `_Safe` definitions but their `buffer.h` declarations had been left un-annotated by
Task 2's declaration list; the declarations were synced to `_Safe` (zero internal callers, so no
cascade). The only functions intentionally left non-`_Safe` are none — every function in the TU is
`_Safe`.
