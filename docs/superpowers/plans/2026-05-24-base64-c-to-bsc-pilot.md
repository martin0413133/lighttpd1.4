# base64.c → BiSheng C Pilot (Phase 3) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (or executing-plans). Steps use `- [ ]`. Load `c-to-bsc`, `bsc-safe-zone`, `bsc-borrowing`, `bsc-compile` first, and read the buffer/array pilot plans — this reuses their conventions verbatim.

**Goal:** Translate `src/base64.c` + `src/base64.h` to BiSheng C (Approach A): `_Safe` interfaces over the raw-cursor codecs and the buffer-appending wrappers, keeping all includers + the four build systems untouched.

**Architecture:** base64 is a pure leaf — two raw-cursor codecs (`li_base64_dec`/`li_base64_enc`, no heap) + two wrappers that append into a borrowed `buffer`. No `_Owned` is introduced; `_Borrow` on the wrappers' `out` param; the buffer-API re-borrow cascade applies in the wrappers. Annotations are macro-guarded by `src/bsc_compat.h`.

**Tech Stack:** BiSheng C clang 15.0.4, the annotated `buffer.h`, libcbs, cmake-generated `config.h`.

**Spec:** `docs/superpowers/specs/2026-05-24-base64-c-to-bsc-pilot-design.md`. **Roadmap:** module #2, `docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md`.

---

## Conventions (every task)

**THE VERIFY COMMAND** (exit 0 = clean; run after every edit):
```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs -Wno-nullability-completeness \
  -fsyntax-only src/base64.c
```
- **Compiler-driven `_Unsafe`:** write `_Safe` first, run verify, add `_Unsafe` only for the exact statement a diagnostic rejects. `_Unsafe { … }`/`_Unsafe(expr)` inside a `_Safe` function keeps it `_Safe`.
- **`.h`/`.c` must match** (`_Safe` + `_Borrow` on both).
- **Inherited facts:** `memcmp`/`__builtin_expect` are `_Unsafe` externs (wrap in `_Safe` bodies); raw subscript/cast forbidden in safe zone → `_Unsafe`; `_Borrow` can't be forwarded as another `_Borrow` arg (re-borrow `&_Mut *out`); a `_Safe` function's null return must be `nullptr` (not `NULL`); `force_assert` stays as-is. Preserve `switch` emit branches + `default:`/fallthrough exactly.
- **Dual-valid:** base64.c must also compile under `gcc -fsyntax-only` (it uses no non-shimmed builtin).

---

## Task 1: Scaffold & baseline

**Files:** `src/base64.h` (add include), `src/bsc_compat.h` (re-apply the `nullptr` shim guard).

- [ ] **Step 1: Confirm config.h** — `ls build-cmake/build/config.h` (regenerate via the cmake command in CLAUDE.md if missing).

- [ ] **Step 2: Add the `nullptr` shim guard to `bsc_compat.h`** (this branch is off `master`, which lacks it). Inside the existing `#ifndef __bishengc` block (after the `_Nonnull` define, before the closing `#endif`), add:
```c
/* BSC's typed null literal. In safe zones BSC requires nullptr (not the
 * void*-typed NULL macro). Under plain C (GCC builds) map it to NULL so
 * dual-valid .c files still compile. In C23 `nullptr` is a language keyword
 * (not a macro), so the __STDC_VERSION__ guard leaves it untouched there. */
#if !defined(nullptr) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#define nullptr NULL
#endif
```
(This is the same general shim improvement already on the array branch; it merges identically. Needed because Task 2 makes `buffer_append_base64_decode` `return nullptr`.)

- [ ] **Step 3: Add the shim include to `base64.h`** — immediately after `#include "first.h"`:
```c
#include "bsc_compat.h"
```

- [ ] **Step 4: Characterize the `-x bsc` baseline (NOT green yet — expected).** Run THE VERIFY COMMAND. Expected: it FAILS only with the buffer-API cascade in the two wrappers (`buffer_string_prepare_append(out, …)` / `buffer_commit(out, …)` — raw `buffer *` → `buffer *_Borrow`), NOT header-parse errors. If you see a `ck.h`/missing-header parse error instead, STOP (BLOCKED). Otherwise proceed (Task 2 fixes the cascade).

- [ ] **Step 5: Confirm gcc dual-validity.**
```sh
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/base64.c;  echo "gcc base64 $?"
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/burl.c;    echo "gcc burl (includer) $?"
```
Expected: both exit 0.

- [ ] **Step 6: Note the parity-runner form.** `src/t/test_base64.c` does `#include "base64.c"` and calls only public API (`li_to_base64_no_padding`, `buffer_append_base64_decode`, …) → the `#include "base64.c"`→`"base64.h"` swap works (confirm with `grep -n 'base64' src/t/test_base64.c`). The parity runner can't run until Task 2 (base64.c must compile under `-x bsc` first).

- [ ] **Step 7: Commit.**
```sh
git add src/bsc_compat.h src/base64.h
git commit -m "bsc(base64): scaffold — shim include + nullptr guard; dual-valid under gcc"
```

---

## Task 2: Translate the 4 functions → `_Safe`

**Files:** `src/base64.c` (all 4 functions), `src/base64.h` (the 3 non-macro declarations).

- [ ] **Step 1: `li_base64_dec` → `_Safe`.** Mark `_Safe`. The body subscripts `base64_reverse_table[*un]`, writes `result[out_pos…]`, casts `(const unsigned char *)in`, walks `un`, and uses `__builtin_expect`. Write it `_Safe`, run THE VERIFY COMMAND, and wrap ONLY the rejected statements in `_Unsafe` (expected: the `(const unsigned char *)in` cast + `end` init, the `base64_reverse_table[*un]` read, the `result[...]` writes, the `__builtin_expect`, and the `*un` reads in the trailing `switch` condition). `force_assert` stays as-is. Preserve the `switch` cases (`3`/`2`/`0`/`1`/`default`) and the `__attribute_fallthrough__` markers exactly. Run THE VERIFY COMMAND.

- [ ] **Step 2: `li_base64_enc` → `_Safe`.** Same approach: mark `_Safe`, wrap the rejected raw subscripts (`in[i…]`, `out[out_pos…]`, `base64_table[…]`) in minimal `_Unsafe`; keep `force_assert` and the `switch` (`0`/`default`/`1`/`2`) emit branches + padding logic exactly. `restrict` on the params stays in the signature (drop only on local cursors if a diagnostic demands). Run THE VERIFY COMMAND.

- [ ] **Step 3: `buffer_append_base64_enc` → `_Safe`** — `out` becomes `buffer *_Borrow`. Re-borrow `out` into the buffer API; `result` is the raw cursor returned by `buffer_string_prepare_append`:
```c
_Safe char* buffer_append_base64_enc(buffer *_Borrow out, const unsigned char* in, size_t in_length, base64_charset charset, int pad) {
    const size_t reserve = (in_length+2)/3*4;
    char * const result = buffer_string_prepare_append(&_Mut *out, reserve);
    const size_t out_pos = li_base64_enc(result, reserve, in, in_length, charset, pad);
    buffer_commit(&_Mut *out, out_pos);
    return result;
}
```
(`li_base64_enc` is now `_Safe`; `result`/`in` are raw cursors passed straight through. Drop top-level `const` on `result` only if a diagnostic demands.) Run THE VERIFY COMMAND.

- [ ] **Step 4: `buffer_append_base64_decode` → `_Safe`** — `out` → `buffer *_Borrow`; `NULL` → `nullptr`:
```c
_Safe unsigned char* buffer_append_base64_decode(buffer *_Borrow out, const char* in, size_t in_length, base64_charset charset) {
    const size_t reserve = 3*(in_length/4) + 3;
    unsigned char * const result = (unsigned char *)buffer_string_prepare_append(&_Mut *out, reserve);
    const size_t out_pos = li_base64_dec(result, reserve, in, in_length, charset);
    buffer_commit(&_Mut *out, out_pos);
    return (out_pos || !in_length) ? result : nullptr;
}
```
(The `(unsigned char *)` cast of the raw `char*` cursor may need wrapping in `_Unsafe(...)` if the safe zone rejects the pointer-type cast — apply per the diagnostic.) Run THE VERIFY COMMAND.

- [ ] **Step 5: Annotate `base64.h` declarations to match.** Add `_Safe` to `li_base64_dec`, `li_base64_enc`, `buffer_append_base64_enc`, `buffer_append_base64_decode`, and change the two wrappers' `buffer *out` → `buffer *_Borrow out`. (The `li_*` keep raw cursor params.) Keep all `__attribute_*` macros.

- [ ] **Step 6: First green (BSC + gcc) + first parity + commit.**
```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs -Wno-nullability-completeness \
  -fsyntax-only src/base64.c && echo "BSC 0"
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/base64.c && echo "gcc 0"
BSC=~/bsc/llvm-project/install/bin/clang; LIBCBS=/home/zly/bsc/llvm-project/install/include/libcbs
LIBDIR=/home/zly/bsc/llvm-project/install/lib; W=/tmp/bsc_test_base64; mkdir -p $W
$BSC -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -I$LIBCBS -Wno-nullability-completeness -c src/base64.c -o $W/base64.o
$BSC -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -I$LIBCBS -Wno-nullability-completeness -c src/buffer.c -o $W/buffer.o
sed 's|#include "base64.c"|#include "base64.h"|' src/t/test_base64.c > $W/tb.c
printf 'void test_base64(void);\nint main(void){test_base64();return 0;}\n' > $W/m.c
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c $W/tb.c -o $W/tb.o
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c src/ck.c -o $W/ck.o
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c $W/m.c -o $W/m.o
$BSC $W/tb.o $W/base64.o $W/buffer.o $W/ck.o $W/m.o -L$LIBDIR -lstdcbs -o $W/run && $W/run; echo "parity $?"
```
Expected: `BSC 0`, `gcc 0`, `parity 0` (the test_base64 harness checks encode/decode round-trips). If the include-swap form is wrong, fall back to white-box per Task 1 Step 6.
```sh
git add src/base64.c src/base64.h
git commit -m "bsc(base64): translate li_base64_dec/enc + buffer_append wrappers to _Safe"
```

---

## Task 3: Verify & document

- [ ] **Step 1: A — borrow-check.** THE VERIFY COMMAND → exit 0.
- [ ] **Step 2: B — includer dual-valid sweep.**
```sh
for f in src/*.c; do case "$f" in src/base64.c|src/buffer.c|src/array.c) continue;; esac; \
  gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only "$f" 2>&1; done | grep -iE 'base64\.h|buffer\.h|bsc_compat'
```
Expected: no output. Spot-check stock-clang + BSC-plain-C on `src/burl.c`.
- [ ] **Step 3: C — parity.** Re-run the Task 2 Step 6 parity runner → exit 0.
- [ ] **Step 4: D — audit.** `for t in _Owned _Borrow _Safe _Unsafe; do echo "$t: $(grep -o $t src/base64.c src/base64.h | wc -l)"; done`. Confirm `_Borrow` > 0 (`_Owned` = 0 expected); re-read each `_Unsafe` and delete any the file compiles without.
- [ ] **Step 5: Document.** Append a "## 8. Outcome" section to the spec (A–D results, counts, `_Unsafe` taxonomy, whether base64.c stayed dual-valid). Tick `base64` ✅ in the roadmap (§4 Tier 0, row 2). Add a NEWS line under `1.4.83`:
```
  * [pilot] base64.c/base64.h translated to BiSheng C (Phase 3; _Safe codec +
    append wrappers; plain-C builds unaffected)
```
- [ ] **Step 6: Commit.**
```sh
git add docs/superpowers/specs/2026-05-24-base64-c-to-bsc-pilot-design.md \
        docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md NEWS
git commit -m "bsc(base64): document Phase 3 outcome; tick roadmap; NEWS"
```

---

## Self-review notes
- The `li_*` codecs are `_Safe` bodies with raw-subscript `_Unsafe` seams (the buffer `li_tohex_lc` pattern) — that is the intended shape, not a defect.
- No `_Owned`, no `data`/struct/array changes — base64 owns nothing. Approach A is the complete translation for this leaf.
- Keep behavior identical: the `switch` emit branches, padding (`pad`) logic, and the decode success/`nullptr` condition must match the originals exactly.
