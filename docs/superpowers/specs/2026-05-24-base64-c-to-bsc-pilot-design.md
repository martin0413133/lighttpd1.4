# Pilot Phase 3: C → BiSheng C translation of `base64.c` + `base64.h`

> Tier-0 module #2 of the main-flow roadmap
> (`docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md`). Inherits the
> buffer (Phase 1) + array (Phase 2) methodology verbatim: in-place annotation, dual-valid
> header via `src/bsc_compat.h`, `_Safe`-first, compiler-driven `_Unsafe`, no build-system
> changes. This is a **short spec** — base64's ownership model is trivial (obvious), so no
> brainstorming was needed (roadmap §3 execution protocol).

## 1. Goal & scope

Translate lighttpd's base64 codec (`src/base64.c` + `src/base64.h`) to BiSheng C. base64 is a
pure-leaf utility: it depends only on `buffer` (already translated) and owns no heap of its own.
The hard constraint is unchanged — the includers of `base64.h` keep building under gcc, and no
build system is modified. Annotations live in exactly two files.

## 2. Module structure (4 functions)

- **`li_base64_dec` / `li_base64_enc`** — pure raw-cursor codecs (like buffer's `li_tohex_*`).
  They walk `in[]`, write `result[]`/`out[]`, index static `base64_*_table[]` lookup arrays,
  and use `__builtin_expect` + `force_assert` + a `switch`. No `buffer`, no heap, no `_Owned`.
- **`buffer_append_base64_enc` / `buffer_append_base64_decode`** — thin wrappers: call
  `buffer_string_prepare_append(out, reserve)` for a raw cursor, run the `li_*` codec into it,
  `buffer_commit(out, out_pos)`, and return the raw interior cursor. `_decode` returns
  `NULL`/cursor depending on success.

## 3. Ownership model (trivial)

- **No `_Owned` is introduced.** base64 owns nothing on the heap. (`_Owned` count will be 0,
  as with array Approach A — correct and expected.)
- **`out` becomes `buffer *_Borrow`** in the two wrappers; the wrappers append into a buffer
  the caller owns. The Phase-1/2 **re-borrow cascade** applies: `buffer_string_prepare_append`
  and `buffer_commit` are `_Safe`/`_Borrow`, so call sites re-borrow `&_Mut *out`.
- **Raw cursors stay raw** (Category C): `result`/`out`/`in` in the `li_*` codecs are
  caller-supplied arithmetic cursors; the wrappers return a raw `char*`/`unsigned char*`
  interior pointer into the buffer's data, exactly like buffer's `char*` returns.

## 4. The `_Safe` / `_Unsafe` boundary

All four functions become `_Safe` interfaces:

- **`li_base64_dec` / `li_base64_enc` → `_Safe`** with localized `_Unsafe` for: the raw
  subscripts (`base64_reverse_table[*un]`, `result[out_pos]`, `in[i]`, `out[out_pos]`,
  `base64_table[...]`), the `__builtin_expect` extern, and the `(const unsigned char *)in`
  pointer-type cast. `force_assert` stays as-is. The `switch` emit branches and the
  `default:`/fallthrough paths are preserved exactly (port hazard from the c-to-bsc skill).
- **`buffer_append_base64_enc` / `_decode` → `_Safe`**: re-borrow `out` into
  `buffer_string_prepare_append(&_Mut *out, reserve)` and `buffer_commit(&_Mut *out, out_pos)`;
  the returned cursor is the raw `buffer_string_prepare_append` result (no owned-field access);
  `_decode`'s `return … ? result : NULL` becomes `nullptr` (safe zone forbids `NULL`).
- **No new `_Unsafe` functions**; the `li_*` codecs are `_Safe` bodies with minimal `_Unsafe`
  statement/expression seams (mirrors buffer's `li_tohex_lc`).

**Dual-validity:** like array (and unlike buffer.c), base64.c uses no non-shimmed BSC builtin,
so it should stay gcc-compilable as well. Confirmed per-commit.

## 5. Verification & success criteria (mirror Phase 1/2)

- **A** `clang -x bsc -fsyntax-only src/base64.c` → exit 0.
- **B** `base64.h` dual-valid: every includer parses under gcc with zero `base64.h`/`buffer.h`
  failures (+ stock-clang/BSC-plain-C spot-check).
- **C** `test_base64` parity: BSC `base64.o`+`buffer.o`, gcc harness (`#include "base64.c"`→
  `"base64.h"` swap if white-box) + `ck.c`, linked `-lstdcbs`, run → exit 0.
- **D** `_Borrow` present; every `_Unsafe` traces to a raw subscript / cast / `__builtin_expect`
  / buffer-API re-borrow. (`_Owned` = 0 expected.)

## 6. Out of scope

Same as Phase 1/2: no `_Owned struct`/`_Trait` changes, no includer edits, no build-system
wiring. base64 has no deeper "Approach B" — it owns nothing, so Approach A is the complete
translation for this module.

## 7. Implementation phases (input to writing-plans)

1. **Scaffold** — add `#include "bsc_compat.h"` to `base64.h`; confirm headers parse under
   `-x bsc` (the un-annotated `-x bsc` baseline will fail only on the buffer-API cascade in the
   two wrappers — expected); confirm gcc dual-validity; note the `test_base64` parity form.
2. **Translate** — `li_base64_dec`/`li_base64_enc` → `_Safe` (raw-subscript `_Unsafe` seams);
   `buffer_append_base64_enc`/`_decode` → `_Safe` (buffer-API re-borrow + `nullptr`); annotate
   the four `base64.h` declarations to match. First `-x bsc` green + first `test_base64` parity.
3. **Verify & document** — criteria A–D; append an Outcome section (counts + `_Unsafe` taxonomy)
   to this spec; tick `base64` ✅ in the roadmap; NEWS line.

## 8. Outcome (completed 2026-05-24)

All four success criteria pass (Tasks 1–3, branch `bsc-pilot-base64`):

- **A — borrow-check:** `clang -x bsc -fsyntax-only src/base64.c` → exit 0.
- **B — dual-valid:** includer sweep under gcc → zero `base64.h`/`buffer.h`/`bsc_compat.h`
  failures; stock-clang + BSC-plain-C parse `burl.c` clean. `base64.c` itself also compiles
  under gcc (dual-valid, like array; no non-shimmed builtin used).
- **C — parity:** `test_base64` (BSC `base64.o`+`buffer.o`, gcc harness with the
  `#include "base64.c"`→`"base64.h"` swap, `-lstdcbs`) → exit 0. Exercises encode/decode
  round-trips across BASE64_STANDARD and BASE64_URL, padded and unpadded.

**Annotation surface** (occurrence counts, `base64.c` + `base64.h`):

| keyword   | base64.c | base64.h | total |
|-----------|---------:|---------:|------:|
| `_Owned`  |        0 |        0 |     0 |
| `_Borrow` |        2 |        2 |     4 |
| `_Safe`   |        4 |        4 |     8 |
| `_Unsafe` |       21 |        0 |    21 |

`_Owned` = 0 (correct — base64 owns no heap). `_Borrow` is the `out` param of the two wrappers.
All four functions are `_Safe`.

**`_Unsafe` taxonomy** (21, all in the codecs/wrappers, all minimal):
1. raw subscripts — `result[…]`, `out[…]`, `in[…]`, `base64_table[…]`, `base64_reverse_table[*un]`.
2. pointer-type casts — `(const unsigned char *)in`, `(unsigned char *)buffer_string_prepare_append(…)`.
3. raw pointer arithmetic/iteration — `un + in_length`, `++un`, `*un != '\0'`.
4. static-array decay to pointer — `base64_reverse_table = …`, `base64_table = …` (forbidden in safe zone).
5. `__builtin_expect` (extern) and `force_assert` calls.

**Compiler-forced deviations (behavior-neutral):**
- Dropped top-level `const` on local raw cursors (`result`, `un`, `end`, the table pointers,
  `padchar`) so they can be declared then assigned inside `_Unsafe` (the established buffer.c
  raw-cursor idiom).
- Split `if ((++i & 3) == 0)` into `++i; if ((i & 3) == 0)` because `++`/`--` yield `void` in
  the safe zone — pre-increment then test, behaviorally identical.
- `for`-loop increment written `_Unsafe((void)++un)`.

**Honest note:** the two `li_*` codecs are `_Safe` bodies with raw-subscript `_Unsafe` seams
(the buffer `li_tohex_lc` pattern); the wrappers are thin `_Safe` borrow-forwarders over the
buffer API. base64 owns nothing, so Approach A is the complete translation for this leaf — there
is no deferred Approach B/C. `base64.c` stayed gcc-dual-valid.

**Shim note:** this branch (off `master`) re-applied the C23-correct `nullptr` guard to
`src/bsc_compat.h` — the same general improvement on the array branch; it merges identically.
