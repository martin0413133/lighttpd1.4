# array.c → BiSheng C Pilot (Phase 2) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking. Also load the `c-to-bsc`, `bsc-ownership`, `bsc-safe-zone`, and `bsc-compile` Skills before starting, and read the buffer pilot plan (`docs/superpowers/plans/2026-05-23-buffer-c-to-bsc-pilot.md`) — this plan reuses its conventions verbatim.

**Goal:** Translate lighttpd's ordered associative array (`src/array.c` + `src/array.h`) to BiSheng C (Approach A: leaf cleanup + `_Safe` reader/match surface), hardening the embedded-buffer ownership while keeping the 19 includers and all four build systems untouched.

**Architecture:** `array` embeds `buffer` by value, so its `key`/`value` fields now transitively own (`buffer.ptr` is `_Owned` after Phase 1). The structs stay **plain** (not `_Owned struct`, not `_Trait`) so the `DATA_UNSET` vtable layout is byte-identical for includers and the out-of-tree `data_config` subtype. The element array (`data`/`sorted`) and the polymorphic vtable dispatch stay raw inside minimal `_Unsafe` seams; the read/compare/match surface gets a `_Safe` interface. Annotations are macro-guarded by the existing `src/bsc_compat.h`.

**Tech Stack:** BiSheng C clang 15.0.4 (`~/bsc/llvm-project/install/bin/clang`), the annotated `buffer.h` from Phase 1, libcbs, cmake-generated `config.h`.

**Spec:** `docs/superpowers/specs/2026-05-23-array-c-to-bsc-pilot-design.md` (read it first). **Roadmap context:** `docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md` (this is module #3).

---

## Conventions used in every task

**THE VERIFY COMMAND** (borrow-checks `array.c` in isolation; exit 0 = clean). Run after every edit:
```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H \
  -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs \
  -Wno-nullability-completeness -fsyntax-only src/array.c
```

**Compiler-driven `_Unsafe` rule (non-negotiable):** write each function `_Safe` with a plain body first, run the verify command, and add `_Unsafe` ONLY for the exact statement a diagnostic rejects. Never pre-wrap. An `_Unsafe { ... }` block inside a `_Safe` function keeps the function `_Safe`.

**`.h`/`.c` signatures must match** — annotate the `array.h` declaration and the `array.c` definition together (`_Safe` required on both), or `_Safe` callers won't resolve.

**Validated facts inherited from Phase 1 (apply directly; the compiler confirmed these):**
- `_Owned` ownership errors fire **even in non-`_Safe` functions** — you cannot take the value of, subscript, or `free` an `_Owned` pointer raw anywhere. So promoting the embedded buffers' effect (their `ptr` is already `_Owned`) means every `x->ptr` read and every `free(x->ptr)` in the whole file must be made owned-correct in one atomic commit (Task 2), regardless of `_Safe` marking.
- `memcpy`/`memcmp`/`memmove`/`memset` and `__builtin_expect` are `_Unsafe` externs; from a `_Safe` body each call (and its borrow→raw arg conversion) must be wrapped in a minimal `_Unsafe`. In a **non-`_Safe`** body they need no wrap.
- A `_Borrow` value cannot be forwarded as another `_Borrow` argument — re-borrow at the call site (`f(&_Mut *b)`, `g(&_Const *s)`).
- Borrow-then-cast for a raw read cursor from an owned field: `(const char *)&_Const *x->ptr`; for a mutable cursor: `(char *)&_Mut *x->ptr`. This works in both `_Safe` and non-`_Safe` context (it is how Phase 1 fixed every `b->ptr` site).
- Narrowing is forbidden in the safe zone — add explicit `(uint32_t)`/`(size_t)` casts.
- Top-level `const` on a char-pointer **param** that gets forwarded as an argument must be dropped in the `.c` definition (keep pointed-to `const`); the `.h` prototype may keep it.
- `force_assert`/`ck_assert_failed` stay as-is (plain calls).

**Dual-validity note (Approach A specific):** unlike `buffer.c`, the translated `array.c` uses **no** non-shimmed BSC builtin (it calls `buffer_free_ptr`, not `__move_to_raw`). So `array.c` should remain valid plain C under gcc as well. Each commit's verify therefore includes a *bonus* gcc-compile of `array.c` itself; if a diagnostic ever forces a non-shimmed builtin (e.g. `__move_to_raw`), `array.c` becomes a BSC-only TU like `buffer.c` and that bonus check is dropped (note it in the Outcome).

---

## Task 1: Scaffold & baseline

**Files:**
- Modify: `src/array.h` (one include near the top)

- [ ] **Step 1: Confirm `config.h` exists**

```sh
ls build-cmake/build/config.h
```
Expected: the file exists (generated during Phase 1). If missing, regenerate:
`cmake -S . -B build-cmake -Wno-dev -DWITH_PCRE2=OFF -DWITH_PCRE=OFF`.

- [ ] **Step 2: Characterize the baseline `-x bsc` state (it is NOT green yet — that is expected)**

Run THE VERIFY COMMAND.
Expected: it **FAILS** (exit 1) with **buffer-API cascade errors only** — "incompatible `_Borrow` types, cannot cast `buffer *` to `… *_Borrow`" on `&field` arguments, and "incompatible `_Owned` types" on `free(x.ptr)`. This is correct and expected: `buffer.h` is already annotated (Phase 1), so under `-x bsc` every plain `&field` passed to a now-`_Borrow` buffer function and every `free(x->ptr)` is rejected — *even though `array.c` itself is un-annotated*. Task 2 fixes this cascade; the first `-x bsc`-green state is the **output of Task 2**, not Task 1.

**The only thing to confirm here:** the errors are the buffer-API cascade (`_Borrow`/`_Owned` mismatches at call sites), **not** header-parse errors. If instead you see a parse error mentioning `ck.h` or a missing/unparseable header, STOP and report BLOCKED — that is a real prerequisite gap. Otherwise the transitive headers parse fine and you may proceed.

- [ ] **Step 3: Add the shim include to `array.h`**

In `src/array.h`, immediately after `#include "first.h"` (line 3), add:
```c
#include "bsc_compat.h"
```
(`array.h` also includes `buffer.h` which includes the shim, but adding it explicitly keeps `array.h`'s own annotations valid regardless of include order.)

- [ ] **Step 4: Confirm `array.c` and the includers stay dual-valid under gcc**

The `-x bsc` state is intentionally not green until Task 2. What MUST hold at Task 1 is plain-C dual-validity (the shim is a no-op under gcc; nothing is annotated yet):
```sh
# array.c still valid plain C
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/array.c
echo "gcc array.c exit $?"
# one includer unaffected by the new array.h include
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/http_header.c
echo "gcc http_header.c exit $?"
```
Expected: both exit 0.

- [ ] **Step 5: Note the parity-runner form for Task 2 (do not run it yet)**

The behavioral-parity runner cannot run until `array.c` compiles under `-x bsc` (first achieved at the end of Task 2). For Task 2's benefit, just **check** which form `test_array.c` needs: if `grep -n 'array_' src/t/test_array.c` shows only public API (`array_get_int_ptr`, `array_insert_value`, `array_set_key_value`, `array_init`, `array_free`, …), the `#include "array.c"`→`"array.h"` swap will work; if it references a `static` function, the white-box `#include "array.c"` form is required. Record which applies. (The full parity recipe lives in Task 2 Step 9 and Task 6 Step 3.)

- [ ] **Step 6: Commit**

```sh
git add src/array.h
git commit -m "bsc(array): add shim include to array.h (scaffold; dual-valid under gcc)"
```

---

## Task 2: Atomic owned-correctness pivot (embedded-buffer cleanup + every `->ptr` site)

This is the atomic change: it makes the **whole file** owned-correct so it compiles under `-x bsc`, without marking anything `_Safe` yet. It has **three** kinds of fix, all forced by the already-annotated `buffer.h`: (a) the `&field` → `&_Mut`/`&_Const` **re-borrow cascade** at every buffer-API call site; (b) `free(x.ptr)` → `buffer_free_ptr`; (c) `x->ptr` value-reads → borrow-cast. Functions stay non-`_Safe`; `memcmp` calls stay bare (no `_Unsafe` wrap needed in non-`_Safe` bodies). Run THE VERIFY COMMAND after each step; the file need only be fully green at the final step (Step 9), which is also the **first** `-x bsc`-green state and the first time the parity runner can execute.

**Why the cascade (read first):** under `-x bsc`, `buffer.h`'s functions are `_Safe` with `_Borrow` params and `buffer.ptr` is `_Owned`. A raw `&field` (plain address-of) is **not** a `_Borrow`, and a raw `buffer *` pointer is not either — so `buffer_is_unset(&src->key)`, `buffer_clen(key)`, `buffer_copy_buffer(&ds->key, …)`, etc. all fail with "incompatible `_Borrow` types" until rewritten. These re-borrows are mechanical and behavior-neutral (they erase at codegen), and they are valid in non-`_Safe` context (Phase 1 did the same in non-`_Safe` `buffer_is_empty`).

**Files:**
- Modify: `src/array.c` (every buffer-API call site; the 3 `data_*_free` functions; the 16 `->ptr` read sites)
- Modify: `src/array.h` (the `array_set_key_value` `static inline` *body* only — re-borrow its buffer call; do NOT mark it `_Safe` yet, that is Task 5). The BSC compiler typechecks `static inline` bodies in included headers, so `array.c` cannot reach `-x bsc` green while this inline still passes raw args to the now-`_Borrow` `buffer_copy_string_len`.

- [ ] **Step 1: The `&` → `&_Mut`/`&_Const` re-borrow cascade (do this first)**

Rewrite every buffer-API argument that is currently a plain `&field` or a raw `buffer *` pointer into an explicit borrow. Mutating buffer ops take `&_Mut`; read-only ops take `&_Const`. The sites (by the buffer function called):
- **`buffer_is_unset(&X.key)` / `buffer_is_blank(&X.value)`** → `buffer_is_unset(&_Const X.key)` etc. (read-only). Sites: lines 16, 25, 57, 86, 430, 477, 485, 493, 501.
- **`buffer_copy_buffer(&dst, &src)`** → `buffer_copy_buffer(&_Mut dst, &_Const src)` (dst mutated, src read). Sites: 16, 17, 29, 57, 86.
- **`buffer_reset(&X)` / `buffer_clear(&X)`** → `&_Mut X` (mutating). Sites: 167, 168, 395, 415, 421.
- **`buffer_copy_string_len(&X.key/value, …)`** → `&_Mut X.key` (mutating). Sites: 394, 404, 414, 422.
- **`buffer_append_str2(&dst, …, src…)`** → `&_Mut dst`; the `BUF_PTR_LEN(&src)` macro expands to `(&src)->ptr, buffer_clen(&src)` — handle its `->ptr`/`buffer_clen` as in Steps 4 & below. Site: 26.
- **`buffer_clen(P)`** where `P` is a raw `buffer *` (e.g. the `key`/`value`/`b` locals): → `buffer_clen(&_Const *P)`. There are 16 such calls (the `array_match_*` family, lines ~517–647). If `P` is a `&field`, use `buffer_clen(&_Const field)`.
- **`array.h` inline `array_set_key_value`** (its body is typechecked when `array.c` includes the header): `buffer_copy_string_len(array_get_buf_ptr(a, k, klen), v, vlen)` → `buffer_copy_string_len(&_Mut *array_get_buf_ptr(a, k, klen), &_Const *v, vlen)`. Re-borrow only — leave the inline non-`_Safe` (Task 5 adds `_Safe`). Under gcc the shim erases `&_Mut *`/`&_Const *` to the original, so it stays dual-valid.
- **`BUF_PTR_LEN(&X)` macro uses** expand to `(&X)->ptr, buffer_clen(&X)` — a raw `->ptr` value-take + a raw-`&` `buffer_clen`. Hand-expand each use to `(const char *)&_Const *X.ptr, buffer_clen(&_Const X)` (or the `*P` form if `X` is already a pointer).

After this step the "incompatible `_Borrow`" errors are gone; the remaining errors are the `_Owned` ones (Steps 2–7). Run THE VERIFY COMMAND.

- [ ] **Step 2: Route `data_string` cleanup through the buffer API**

`array_data_string_free` (lines 32–37) currently raw-frees the owned buffer ptrs. Replace:
```c
static void array_data_string_free(data_unset *du) {
    data_string *ds = (data_string *)du;
    free(ds->key.ptr);
    free(ds->value.ptr);
    free(ds);
}
```
with:
```c
static void array_data_string_free(data_unset *du) {
    data_string *ds = (data_string *)du;
    buffer_free_ptr(&_Mut ds->key);    /* safe_free of the now-_Owned key.ptr   */
    buffer_free_ptr(&_Mut ds->value);  /* safe_free of the now-_Owned value.ptr */
    free(ds);                          /* ds itself is a raw (non-_Owned) pointer */
}
```
(`du`→`ds` is a raw downcast — fine in this non-`_Safe` function. `&_Mut ds->key` is a mutable borrow of the embedded buffer; `buffer_free_ptr` frees its `ptr` and zeroes the field. `free(ds)` frees the plain struct.)

- [ ] **Step 3: Same for `data_integer` and `data_array` cleanup**

`array_data_integer_free` (62–66):
```c
static void array_data_integer_free(data_unset *du) {
    data_integer *di = (data_integer *)du;
    buffer_free_ptr(&_Mut di->key);
    free(di);
}
```
`array_data_array_free` (91–96):
```c
static void array_data_array_free(data_unset *du) {
    data_array *da = (data_array *)du;
    buffer_free_ptr(&_Mut da->key);
    array_free_data(&da->value);   /* recursive; unchanged */
    free(da);
}
```
Run THE VERIFY COMMAND. The `free(x.ptr)` ownership errors at these sites disappear; remaining errors are the `->ptr` *read* sites (next steps) and possibly the `ck_calloc` assignments (Step 8).

- [ ] **Step 4: Fix the two `array_keycmp(... b->ptr ...)` read sites**

`array_keycmpb` (line 215) and `array_get_index` (line 270) both pass `b->ptr` by value to `array_keycmp`'s raw `const char *` param — an illegal value-take of an `_Owned` pointer. Borrow-cast each:
- Line 215: `return array_keycmp(k, klen, b->ptr, b->used-1);`
  → `return array_keycmp(k, klen, (const char *)&_Const *b->ptr, b->used-1);`
- Line 270: `int cmp = array_keycmp(k, klen, b->ptr, b->used-1);`
  → `int cmp = array_keycmp(k, klen, (const char *)&_Const *b->ptr, b->used-1);`

Keep the existing `b->used` empty-state semantics; only the `ptr` value-take changes. Run THE VERIFY COMMAND.

- [ ] **Step 5: Fix the prefix/suffix `match_*` read sites (key)**

In each of these functions replace the `key->ptr` value-take with `(const char *)&_Const *key->ptr`, and replace any `const char * const end = b->ptr + blen;` with `const char * const end = (const char *)&_Const *b->ptr + blen;`:
- `array_match_key_prefix_klen` (518): `memcmp(s, key->ptr, klen)` → `memcmp(s, (const char *)&_Const *key->ptr, klen)`
- `array_match_key_prefix_nc_klen` (530): `buffer_eq_icase_ssn(s, key->ptr, klen)` → `buffer_eq_icase_ssn(s, (const char *)&_Const *key->ptr, klen)`
- `array_match_key_suffix` (583, 588): fix the `end` init and `memcmp(end - klen, key->ptr, klen)`
- `array_match_key_suffix_nc` (598, 603): fix `end` init and `buffer_eq_icase_ssn(end - klen, key->ptr, klen)`

Run THE VERIFY COMMAND after the group.

- [ ] **Step 6: Fix the prefix/suffix `match_*` read sites (value, via downcast)**

These read `((data_string *)a->data[i])->value.ptr`. The downcast and `a->data[i]` subscript are raw (fine in non-`_Safe`); only the `.ptr` value-take needs the borrow-cast. In each, replace `value->ptr` with `(const char *)&_Const *value->ptr` and fix the `end`/`b->ptr` init as in Step 5:
- `array_match_value_prefix` (559) and `_nc` (573)
- `array_match_value_suffix` (613, 618) and `_nc` (628, 633)

Run THE VERIFY COMMAND.

- [ ] **Step 7: Fix `array_match_path_or_ext` (the multi-`ptr` site)**

`array_match_path_or_ext` (639–654) reads `*(key->ptr)`, `b->ptr`, and `key->ptr` in one expression. Take cursors first to keep it readable. Replace the loop body's `if` (lines 648–651):
```c
        if (klen <= blen
            && 0 == memcmp((*(key->ptr) == '/' ? b->ptr : b->ptr + blen - klen),
                           key->ptr, klen))
            return a->data[i];
```
with:
```c
        const char * const kp = (const char *)&_Const *key->ptr;
        const char * const bp = (const char *)&_Const *b->ptr;
        if (klen <= blen
            && 0 == memcmp((*kp == '/' ? bp : bp + blen - klen), kp, klen))
            return a->data[i];
```
Run THE VERIFY COMMAND.

- [ ] **Step 8: Resolve any remaining owned-correctness diagnostics**

The only `->ptr` sites left should be none. If the verify command still reports errors, they will be `ck_calloc`/`ck_realloc_u32` assignments to a `data_*`/`array` pointer whose struct contains the embedded `_Owned` buffer fields (zero-initialized by `ck_calloc`). If a diagnostic rejects assigning a raw `ck_calloc` result to such a pointer, wrap the assignment in `_Unsafe { ... }` (minimal — just the assignment). Read each `note:` and apply the exact fix it asks for; do not pre-wrap. Re-run until exit 0.

- [ ] **Step 9: First green (BSC + gcc) + first parity run + commit**

This is the first `-x bsc`-green state and the first time the parity runner can execute.
```sh
# (A) borrow-check green
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs -Wno-nullability-completeness \
  -fsyntax-only src/array.c && echo "BSC exit 0"
# (dual-valid) still valid plain C
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/array.c && echo "gcc exit 0"
# (C) behavioral parity (first run; the re-borrow cascade is behavior-neutral, so this must pass)
BSC=~/bsc/llvm-project/install/bin/clang
LIBCBS=/home/zly/bsc/llvm-project/install/include/libcbs
LIBDIR=/home/zly/bsc/llvm-project/install/lib; W=/tmp/bsc_test_array; mkdir -p $W
$BSC -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -I$LIBCBS \
  -Wno-nullability-completeness -c src/array.c  -o $W/array.o
$BSC -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -I$LIBCBS \
  -Wno-nullability-completeness -c src/buffer.c -o $W/buffer.o
sed 's|#include "array.c"|#include "array.h"|' src/t/test_array.c > $W/ta.c
printf 'void test_array(void);\nint main(void){test_array();return 0;}\n' > $W/m.c
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c $W/ta.c -o $W/ta.o
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c src/ck.c -o $W/ck.o
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -c $W/m.c  -o $W/m.o
$BSC $W/ta.o $W/array.o $W/buffer.o $W/ck.o $W/m.o -L$LIBDIR -lstdcbs -o $W/run && $W/run
echo "parity exit $?"
```
Expected: `BSC exit 0`, `gcc exit 0`, `parity exit 0`. If `test_array.c` needs the white-box form (per Task 1 Step 5's note), keep `#include "array.c"`, compile that throwaway TU under `-x bsc`, and link it directly instead of compiling `array.o` separately.
```sh
git add src/array.c
git commit -m "bsc(array): owned-correctness pivot — re-borrow cascade + buffer_free_ptr + ->ptr borrow-casts (first -x bsc green)"
```

---

## Task 3: Leaf comparators → `_Safe`

**Files:**
- Modify: `src/array.c` (`array_caseless_compare`, `array_keycmp`, `array_keycmpb`)
- (`array.h`: these three are `static` — no header declarations to touch.)

- [ ] **Step 1: `array_caseless_compare` → `_Safe`**

It is `static` (file-local). Mark `_Safe`; the raw `((unsigned char *)a)[i]` cast+subscript needs `_Unsafe` (exactly like buffer's `buffer_eq_icase_ssn`). `light_isupper` is a macro, not a call. Replace (lines 187–202):
```c
__attribute_pure__
_Safe static int array_caseless_compare(const char *a, const char *b, const uint32_t len) {
    for (uint32_t i = 0; i < len; ++i) {
        unsigned int ca = _Unsafe(((unsigned char *)a)[i]);
        unsigned int cb = _Unsafe(((unsigned char *)b)[i]);
        if (ca == cb) continue;
        if (light_isupper(ca)) ca |= 0x20;
        if (light_isupper(cb)) cb |= 0x20;
        if (ca == cb) continue;
        return (int)(ca - cb);
    }
    return 0;
}
```
(Top-level `const` dropped on `a`/`b` because `array_keycmp` forwards them as arguments — the safe zone rejects the `const char *const → const char *` conversion, per the inherited fact.) Run THE VERIFY COMMAND.

- [ ] **Step 2: `array_keycmp` → `_Safe`**

```c
__attribute_pure__
_Safe static int array_keycmp(const char *a, const uint32_t alen, const char *b, const uint32_t blen) {
    return alen < blen ? -1 : alen > blen ? 1 : array_caseless_compare(a, b, blen);
}
```
(Drops top-level `const` on `a`/`b`; forwards to the now-`_Safe` `array_caseless_compare`.) Run THE VERIFY COMMAND.

- [ ] **Step 3: `array_keycmpb` → `_Safe`**

`b` is dereferenced, so it must become a `_Borrow`:
```c
__attribute_cold__
__attribute_pure__
_Safe static int array_keycmpb(const char *k, const uint32_t klen, const buffer *_Borrow b) {
    /* key is non-empty (0==b->used), though possibly blank (1==b->used) */
    return array_keycmp(k, klen, (const char *)&_Const *b->ptr, b->used-1);
}
```
The borrow-cast from Task 2 stays; `b` is now `_Borrow` so `b->ptr`/`b->used` are borrow member accesses. Run THE VERIFY COMMAND.

**Caller cascade (handle now):** `array_keycmpb`'s only caller is `array_get_index_ext`, which passes a raw `&a->sorted[probe]->key`. Making the param `_Borrow` breaks that call — re-borrow it: `array_keycmpb(k, klen, &_Const a->sorted[probe]->key)`. `array_get_index_ext` stays **non-`_Safe`** here (it becomes `_Safe` in Task 4); the re-borrow is valid in its non-`_Safe` body (raw deref + `&_Const`). Run THE VERIFY COMMAND again after fixing the caller.

- [ ] **Step 4: Commit**

```sh
git add src/array.c
git commit -m "bsc(array): translate leaf comparators (caseless_compare/keycmp/keycmpb) to _Safe"
```

---

## Task 4: Readers / match / predicates → `_Safe`

These walk the raw `a->data[i]`/`a->sorted[i]` arrays, downcast, and call `memcmp`. Each becomes a `_Safe` *interface* with localized `_Unsafe` element-walk seams. `a` becomes `const array *_Borrow` (it is read-only here).

**Files:**
- Modify: `src/array.h` (declarations of the non-static functions below)
- Modify: `src/array.c` (definitions; the `static` `array_get_index*` have no header)

- [ ] **Step 1: `array_get_index_ext` and `array_get_index` (`static`) → `_Safe`**

Mark both `_Safe` and change `a` to `const array *_Borrow`. The `a->sorted[probe]` subscript, the `(data_string *)` downcast (for `->ext`), and the `->key` access are raw. Keep only `int` locals outside the seam (basic types may be left uninitialized in the safe zone; pointer locals may not), and wrap the whole per-probe element access + the now-`_Safe` comparator call in one `_Unsafe` block — do not hold a `_Borrow` across the block boundary. For `array_get_index_ext` (225):
```c
__attribute_hot__
__attribute_pure__
_Safe static int32_t array_get_index_ext(const array *_Borrow a, const int ext, const char *k, const uint32_t klen) {
    uint_fast32_t lower = 0, upper = a->used;
    while (lower != upper) {
        const uint_fast32_t probe = (lower + upper) / 2;
        int e, x;
        _Unsafe {
            x = ((data_string *)a->sorted[probe])->ext;
            e = (ext|x) ? ext : array_keycmpb(k, klen, &_Const a->sorted[probe]->key);
        }
        if (e < x)             upper = probe;
        else if (e > x)        lower = probe + 1;
        else                   return (int32_t)probe;
    }
    return -(int)lower - 1;
}
```
For `array_get_index` (259), it calls `array_keycmp` directly on `&a->sorted[probe]->key`:
```c
__attribute_hot__
__attribute_pure__
_Safe static int32_t array_get_index(const array *_Borrow a, const char *k, const uint32_t klen) {
    uint_fast32_t lower = 0, upper = a->used;
    while (lower != upper) {
        uint_fast32_t probe = (lower + upper) / 2;
        int cmp;
        _Unsafe {
            const buffer * const b = &a->sorted[probe]->key;
            cmp = array_keycmp(k, klen, (const char *)&_Const *b->ptr, b->used-1);
        }
        if (cmp < 0)           upper = probe;
        else if (cmp > 0)      lower = probe + 1;
        else                   return (int32_t)probe;
    }
    return -(int)lower - 1;
}
```
(`array_keycmpb`/`array_keycmp` are the now-`_Safe` callees; calling a `_Safe` function from inside an `_Unsafe` block is fine. `e`/`x`/`cmp` are `int`, so they can be declared uninitialized outside the seam and assigned within it.) Run THE VERIFY COMMAND.

- [ ] **Step 2: `array_get_element_klen_ext`, `array_get_element_klen`, `array_get_data_unset` → `_Safe`**

These call `array_get_index*` then index `a->sorted[ipos]` (raw) and return a raw `data_unset *`. Header decls (array.h 97–105) and defs: change `const array *` → `const array *_Borrow`, mark `_Safe`, wrap the `a->sorted[ipos]` read in `_Unsafe`. Example for `array_get_element_klen` (.h line 100–101 and .c 283–287):

`.h`:
```c
__attribute_pure__
_Safe const data_unset *array_get_element_klen(const array *_Borrow a, const char *key, uint32_t klen);
```
`.c`:
```c
__attribute_hot__
_Safe const data_unset *array_get_element_klen(const array *_Borrow a, const char *key, const uint32_t klen) {
    const int32_t ipos = array_get_index(&_Const *a, key, klen);
    const data_unset *du = _Unsafe(ipos >= 0 ? a->sorted[ipos] : nullptr);
    return du;
}
```
Apply the same shape to `array_get_element_klen_ext` (.h 97–98, .c 248–251; calls `array_get_index_ext`) and `array_get_data_unset` (.h 103–105, .c 290–293; returns non-const `data_unset *`). Re-borrow `a` as `&_Const *a` when forwarding to `array_get_index*`. Use `nullptr` (not `NULL`) inside `_Unsafe` compiled under `-x bsc`. **Pointer-local init rule (applies in Steps 2–5):** a pointer local read out of the raw element array must be *initialized* from an `_Unsafe(expr)` (as above), never declared then assigned inside a separate `_Unsafe { }` (the init checker rejects the uninitialized declaration). Run THE VERIFY COMMAND after each.

- [ ] **Step 3: The eight `array_match_*` functions → `_Safe`**

Header decls (array.h 131–162) and defs (array.c 512–654): change every `const array *` and `const buffer *` param to `… *_Borrow`, mark `_Safe`. The borrow-casts from Task 2 stay; now add `_Unsafe` for (a) the raw `a->data[i]` subscript + `(data_string *)` downcast and (b) the `memcmp` call. `buffer_clen`/`buffer_eq_icase_ssn` are already `_Safe`. Pattern, e.g. `array_match_key_prefix_klen` (.c 512–522):
```c
_Safe data_unset *
array_match_key_prefix_klen (const array *_Borrow a, const char *s, const uint32_t slen)
{
    for (uint32_t i = 0; i < a->used; ++i) {
        data_unset *du = _Unsafe(a->data[i]);
        const buffer *_Borrow key = _Unsafe(&_Const du->key);
        const uint32_t klen = buffer_clen(&_Const *key);
        if (klen <= slen && 0 == _Unsafe(memcmp(s, (const char *)&_Const *key->ptr, klen)))
            return du;
    }
    return nullptr;
}
```
For the `_nc` variants, swap `memcmp(...)` for `buffer_eq_icase_ssn(s, (const char *)&_Const *key->ptr, klen)` (a `_Safe` call — no `_Unsafe` needed around it, only around the raw element read). For the `value_*` variants, the element borrow is `((data_string *)a->data[i])->value` — take it inside the same `_Unsafe`. For `array_match_path_or_ext`, keep the `kp`/`bp` cursors from Task 2 and wrap the `memcmp` + element read in `_Unsafe`. Update the `.h` declarations (131–162) to match. Run THE VERIFY COMMAND after each function.

- [ ] **Step 4: The four `array_is_*` predicates → `_Safe`**

Header decls (array.h 81–95) and defs (array.c 474–504): `const array *` → `const array *_Borrow`, mark `_Safe`, wrap the `a->data[i]` element read in `_Unsafe`; `buffer_is_unset(&_Const *du_key)` is `_Safe`. Example `array_is_vlist` (.c 474–480):
```c
_Safe int array_is_vlist(const array *_Borrow a) {
    for (uint32_t i = 0; i < a->used; ++i) {
        _Unsafe {
            data_unset *du = a->data[i];
            if (!buffer_is_unset(&_Const du->key) || du->type != TYPE_STRING) return 0;
        }
    }
    return 1;
}
```
(The whole per-element check is raw-dependent — `du` is a raw pointer, `&_Const du->key` derefs it to borrow the embedded buffer, `du->type` is a raw scalar read — so wrap the body in one `_Unsafe` block and `return` from inside it, exactly as buffer's `buffer_is_valid_UTF8` does. `buffer_is_unset` is a `_Safe` callee, fine inside `_Unsafe`.) Apply to `array_is_kvany`/`array_is_kvarray`/`array_is_kvstring` identically (differing only in the type/condition). Run THE VERIFY COMMAND.

- [ ] **Step 5: Commit**

```sh
git add src/array.h src/array.c
git commit -m "bsc(array): translate readers/match/predicates to _Safe (element-walk _Unsafe seams)"
```

---

## Task 5: Mutators that return interior pointers → `_Safe`

`array_get_buf_ptr{,_ext}`, `array_get_int_ptr`, `array_insert_value`, and the `array_set_key_value` header inline. These call into the (still non-`_Safe`) insert machinery and return a raw interior pointer (`buffer *` / `int *`) into the array's owned data — the Category-C cursor pattern.

**Files:**
- Modify: `src/array.h` (declarations of `array_get_buf_ptr{,_ext}`, `array_get_int_ptr`, `array_insert_value`, and the `array_set_key_value` inline)
- Modify: `src/array.c` (definitions)

- [ ] **Step 1: `array_get_buf_ptr_ext` and `array_get_buf_ptr` → `_Safe`**

`a` becomes `array *_Borrow` (mut — they insert). They downcast `a->sorted[ipos]` and return `&((data_string *)…)->value` (raw `buffer *`); the lookup-hit path and the insert-then-return path both produce a raw interior `buffer *`. Mark `_Safe`, wrap the raw element/downcast in `_Unsafe`, re-borrow `a` into the `_Safe` `array_get_index*` and into the non-`_Safe` `array_insert_string_at_pos` (which stays raw). `.c` for `array_get_buf_ptr` (409–417):
```c
_Safe buffer * array_get_buf_ptr(array *_Borrow a, const char *k, const uint32_t klen) {
    int32_t ipos = array_get_index(&_Const *a, k, klen);
    if (ipos >= 0) { buffer *v; _Unsafe { v = &((data_string *)a->sorted[ipos])->value; } return v; }

    data_string *ds; _Unsafe { ds = array_insert_string_at_pos(&_Mut *a, (uint32_t)(-ipos-1)); }
    buffer_copy_string_len(&_Mut ds->key, k, klen);
    buffer_clear(&_Mut ds->value);
    buffer *v; _Unsafe { v = &ds->value; }
    return v;
}
```
(`array_insert_string_at_pos` takes a raw `array *`; calling it needs the raw `a` — pass `&_Mut *a` and wrap in `_Unsafe` since it is a non-`_Safe` callee with a raw pointer arg. `buffer_copy_string_len`/`buffer_clear` are `_Safe`; `&_Mut ds->key` re-borrows the embedded buffer of the raw `ds`.) Apply the same shape to `array_get_buf_ptr_ext` (388–397), which also sets `ds->ext = ext;` (scalar write through raw `ds` → fold into an `_Unsafe` if rejected). Update `.h` (113–117). Run THE VERIFY COMMAND.

- [ ] **Step 2: `array_get_int_ptr` → `_Safe`**

Returns `int *` (raw interior). `.c` (399–407):
```c
_Safe int * array_get_int_ptr(array *_Borrow a, const char *k, const uint32_t klen) {
    int32_t ipos = array_get_index(&_Const *a, k, klen);
    if (ipos >= 0) { int *v; _Unsafe { v = &((data_integer *)a->sorted[ipos])->value; } return v; }

    data_integer *di; _Unsafe { di = array_insert_integer_at_pos(&_Mut *a, (uint32_t)(-ipos-1)); }
    buffer_copy_string_len(&_Mut di->key, k, klen);
    int *v; _Unsafe { di->value = 0; v = &di->value; }
    return v;
}
```
Update `.h` (110–111). Run THE VERIFY COMMAND.

- [ ] **Step 3: `array_insert_value` → `_Safe`**

`.c` (419–423):
```c
_Safe void array_insert_value(array *_Borrow a, const char *v, const uint32_t vlen) {
    data_string *ds; _Unsafe { ds = array_insert_string_at_pos(&_Mut *a, a->used); }
    buffer_clear(&_Mut ds->key);
    buffer_copy_string_len(&_Mut ds->value, v, vlen);
}
```
Update `.h` (119). Run THE VERIFY COMMAND.

- [ ] **Step 4: `array_set_key_value` header inline → `_Safe`**

In `array.h` (121–125) this inline calls `array_get_buf_ptr` (now `_Safe`) + `buffer_copy_string_len` (`_Safe`):
```c
_Safe static inline void array_set_key_value(array *_Borrow a, const char *k, const uint32_t klen, const char *v, const uint32_t vlen);
_Safe static inline void array_set_key_value(array *_Borrow a, const char *k, const uint32_t klen, const char *v, const uint32_t vlen) {
    buffer_copy_string_len(array_get_buf_ptr(&_Mut *a, k, klen), v, vlen);
}
```
(`array_get_buf_ptr(&_Mut *a, …)` returns a raw `buffer *`; `buffer_copy_string_len` takes `buffer *_Borrow restrict` — if the checker rejects passing the raw return directly to a `_Borrow` param, re-borrow: `buffer_copy_string_len(&_Mut *array_get_buf_ptr(&_Mut *a,k,klen), v, vlen)`. Apply whichever the diagnostic requires.) Run THE VERIFY COMMAND.

- [ ] **Step 5: Verify (BSC + gcc bonus) and commit**

```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs -Wno-nullability-completeness \
  -fsyntax-only src/array.c && echo "BSC exit 0"
gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/array.c && echo "gcc exit 0"
git add src/array.h src/array.c
git commit -m "bsc(array): translate buf/int-ptr getters, insert_value, set_key_value to _Safe"
```

---

## Task 6: Final verification & documentation

- [ ] **Step 1: Borrow-check clean (criterion A)**

Run THE VERIFY COMMAND. Expected: exit 0, no output.

- [ ] **Step 2: `array.h` dual-valid — includers unaffected (criterion B)**

```sh
for f in src/*.c; do case "$f" in src/array.c|src/buffer.c) continue;; esac; \
  gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only "$f" 2>&1; \
done | grep -iE 'array\.h|buffer\.h'
```
Expected: no output (pre-existing failures are only missing optional-dep headers / Windows / lemon templates, none mentioning `array.h`/`buffer.h`). Spot-check stock-clang + BSC-plain-C on one includer:
```sh
clang -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/http_header.c && echo "stock-clang OK"
~/bsc/llvm-project/install/bin/clang -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only src/http_header.c && echo "bsc-plain-c OK"
```

- [ ] **Step 3: Behavioral parity via `test_array` (criterion C)**

Run the parity runner from Task 1 Step 5 (same form you established there). Expected: `exit 0`.

- [ ] **Step 4: Audit the annotation surface (criterion D)**

```sh
echo "_Owned:";  grep -c '_Owned'  src/array.c src/array.h
echo "_Borrow:"; grep -c '_Borrow' src/array.c src/array.h
echo "_Safe:";   grep -c '_Safe'   src/array.c src/array.h
echo "_Unsafe:"; grep -c '_Unsafe' src/array.c src/array.h
```
Confirm `_Borrow` count > 0 and re-read every `_Unsafe` block: delete any the file compiles without (re-run THE VERIFY COMMAND after any deletion). Each remaining `_Unsafe` must trace to a specific diagnostic (raw element subscript, downcast, `memcmp`/`memmove`/`memset`/`ck_*` extern, or `nullptr`/scalar read through a raw pointer).

- [ ] **Step 5: Record the outcome and changelog**

Append a "## 9. Outcome" section to `docs/superpowers/specs/2026-05-23-array-c-to-bsc-pilot-design.md` with: the A–D results, the annotation counts from Step 4, the `_Unsafe` taxonomy (which functions kept seams and why), whether `array.c` stayed dual-valid (gcc-compilable) or became BSC-only, and any cases escalated to `_Unsafe`. Tick `array` to ✅ in the roadmap status table (`docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md`, §4 Tier 0, row 3). Add a NEWS line under the `1.4.83` development section:
```
  * [pilot] array.c/array.h translated to BiSheng C (Phase 2; embedded-buffer
    ownership + _Safe reader surface; plain-C builds unaffected)
```

- [ ] **Step 6: Commit**

```sh
git add docs/superpowers/specs/2026-05-23-array-c-to-bsc-pilot-design.md \
        docs/superpowers/plans/2026-05-23-main-flow-bsc-translation-roadmap.md NEWS
git commit -m "bsc(array): document Phase 2 outcome; tick roadmap; NEWS entry"
```

---

## Self-review notes (for the executor)

- **Mid-Task-2 the verify command will report errors in functions you haven't reached** — expected; the file must be green only at Task 2's final commit (Step 8), exactly as buffer Phase 1 Task 2 worked.
- **`array.data`/`array.sorted` and the `data_*` vtable are intentionally NOT ownership-tracked** in this phase (Approach A). Do not promote them to `_Owned`, do not convert `data_methods` to a `_Trait`, do not touch the 19 includers or `data_config` — those are deferred phases (spec §4, §8).
- **If `array.c` is forced BSC-only** (a diagnostic requires `__move_to_raw`/`safe_free`/`bishengc_safety.hbs`): that is acceptable (it matches buffer.c), but first confirm the diagnostic genuinely cannot be satisfied with `buffer_free_ptr` + borrow-casts. Drop the gcc bonus check and note it in the Outcome.
- **The element-walk `_Unsafe` seams are the honest ceiling of Approach A** — do not contort the code to eliminate them; a `_Safe` interface over an `_Unsafe` raw-array walk is the intended result (spec §6 caveat).
- **`nullptr` vs `NULL`:** inside `_Safe` zones and `_Unsafe` blocks compiled under `-x bsc`, use `nullptr`. In code paths that must stay plain C, the shim does not remap `NULL` — keep `NULL` only where it is never inside a `_Safe`/borrow context.
