# Pilot Phase 2: C → BiSheng C translation of `array.c` + `array.h`

> Builds directly on the completed buffer pilot
> (`docs/superpowers/specs/2026-05-23-buffer-c-to-bsc-pilot-design.md`, §9 Outcome).
> Read that spec first — the toolchain, the `src/bsc_compat.h` macro shim, the dual-build
> model, and the verify/parity recipes all carry over unchanged here.

## 1. Goal & scope

Translate lighttpd's ordered associative array (`src/array.c` + `src/array.h`) to BiSheng C,
adding ownership/borrow annotations so the BSC borrow checker hardens the module. `array`
is the natural second domino: it depends only on `buffer` (already translated) and embeds
`buffer` **by value** in `data_string`/`data_integer`/`data_array`, so this phase also proves
the translated `buffer` composes when embedded.

**Hard constraint (unchanged from Phase 1):** the includers of `array.h` (19 standalone
`src/*.c` TUs) must keep building unchanged, and none of the four build systems may be
modified. The pilot adds BSC annotations to exactly two files (`array.c`, `array.h`); the
compatibility header `src/bsc_compat.h` already exists.

**Ambition level — Approach A ("leaf + readers").** Chosen deliberately over two more
ambitious alternatives (§4). This phase models the ownership BSC can track *without changing
any public type*, and marks a `_Safe` interface surface; it does **not** attempt to put the
polymorphic element array under ownership tracking.

## 2. Toolchain (carries over from Phase 1)

Identical compiler, libcbs, and `config.h` setup as the buffer pilot. The only change is the
target file.

**THE VERIFY COMMAND** (borrow-checks `array.c` in isolation; exit 0 = clean):
```sh
~/bsc/llvm-project/install/bin/clang -x bsc -DHAVE_CONFIG_H \
  -Ibuild-cmake/build -Isrc \
  -I/home/zly/bsc/llvm-project/install/include/libcbs \
  -Wno-nullability-completeness -fsyntax-only src/array.c
```
`array.c` includes `array.h` → `buffer.h` (the annotated, dual-valid header) plus `ck.h`,
`<string.h>`, `<stdlib.h>`, `<limits.h>`. Baseline (un-annotated `array.c`) must parse clean
under `-x bsc` before any annotation, exactly as buffer's baseline did.

## 3. The array data model (what we are translating)

```c
#define DATA_UNSET \
    buffer key;                          /* embeds buffer (now owns key.ptr) */ \
    const struct data_methods *fn;       /* vtable: copy / free / insert_dup  */ \
    data_type_t type

typedef struct data_unset { DATA_UNSET; } data_unset;        /* polymorphic base */
typedef struct { DATA_UNSET; int ext; buffer value; } data_string;
typedef struct { DATA_UNSET; array value; } data_array;
typedef struct { DATA_UNSET; int value; } data_integer;

typedef struct {
    data_unset **data;     /* OWNING heap array of owned data_unset* (insertion order) */
    data_unset **sorted;   /* NON-owning sorted index aliasing the same objects        */
    uint32_t used, size;
} array;
```

Three properties drive every design decision:

1. **C-OO polymorphism.** `data_unset` is a base "class"; `data_string`/`data_integer`/
   `data_array` (and, out of tree, `data_config` in `data_config.{c,h}`) extend it via the
   `DATA_UNSET` macro. Code reaches concrete types by **downcast** (`(data_string *)du`) and
   dispatches via a **raw function-pointer vtable** (`du->fn->free(du)`).
2. **`data` owns, `sorted` aliases.** `array_free_data` frees each element through
   `data[i]->fn->free`; `sorted` is never element-freed. `array_extract_element_klen`
   transfers an element's ownership *out* to the caller.
3. **Embedded buffers now own.** After Phase 1, `key.ptr`/`value.ptr` are `char *_Owned`.
   So `free(ds->key.ptr)` is now an illegal raw free of an `_Owned` pointer, and every
   `key->ptr` read is an `_Owned`-field access requiring a borrow-cast.

## 4. Why Approach A (and what is deferred)

Making C-OO polymorphism *safe* in BSC means converting the `data_methods` vtable to a
`_Trait`. That changes the `data_unset`/`data_string` **types and layout**, which are used
directly by 19 includers and the out-of-tree `data_config` subtype — a breaking change that
violates the no-includer-change constraint, exactly as promoting `buffer` to an `_Owned
struct` was ruled out in Phase 1. So the realistic question is *how much ownership to model
within the constraint*.

| | Approach A (this spec) | Approach B (deferred) | Approach C (deferred) |
|---|---|---|---|
| Embedded-buffer cleanup via `buffer_free_ptr` | ✅ | ✅ | ✅ |
| `_Safe` reader/match/predicate interfaces | ✅ | ✅ | ✅ |
| `array.data` modeled as owned array of owned ptrs | ❌ raw | ✅ | ✅ |
| `data_methods` vtable → `_Trait` | ❌ | ❌ | ✅ |
| Changes public types / breaks includers | no | no | **yes** |
| Risk | low | high | n/a (out of scope) |

**Approach A** is the right-sized increment for a pilot: it delivers genuine hardening
(correct release of the now-`_Owned` embedded buffers) plus a `_Safe` interface surface,
and proves buffer composition — without sinking effort into the vtable-free-through-raw-
function-pointer seam, which in Approach B forces `__move_to_raw` at every dispatch and leaves
most of the insert/extract/free path `_Unsafe` anyway. **Approach B** ("own the data array")
and **Approach C** ("trait-ify `data_unset`", which requires relaxing the no-includer-change
constraint) are recorded as future phases, not done now.

## 5. Ownership model (Approach A)

- **Embedded `buffer key` / `value`** already own their `ptr`. The concrete win:
  `array_data_string_free` / `_integer_free` / `_array_free` and `array_reset_data_strings`
  release the buffer fields through the real buffer API — `buffer_free_ptr(&_Mut x->key)` —
  instead of `free(x->key.ptr)`.
- **`array.data` / `array.sorted` stay raw `data_unset **`**; `data_unset*` element pointers
  stay raw. The element array is **not** ownership-tracked this phase (that is Approach B).
- **`data_methods` vtable stays a raw function-pointer table** (`void (*free)(data_unset *)`,
  etc.). The registered impls keep raw signatures so the table type is unchanged.
- **Interior-pointer returns stay raw** (`buffer *` from `array_get_buf_ptr*`, `int *` from
  `array_get_int_ptr`, `data_unset *`/`const buffer *` from `get`/`match`): these are borrows
  into the array's owned data handed to plain-C callers, exactly the Category-C cursor pattern
  buffer used for its `char*` returns.

## 6. The `_Safe` / `_Unsafe` boundary (Approach A)

**Atomic owned-correctness pivot (one commit, mirrors buffer Task 2).** The moment `array.c`
is an `-x bsc` TU, every `->ptr` access and `free(x.ptr)` is an `_Owned` error *regardless of
`_Safe` marking* (ownership errors fire outside `_Safe` too). The pivot fixes all 20 `->ptr`
sites at once so the file compiles green:
- 4 `free(x.key.ptr)` / `free(x.value.ptr)` in the `data_*_free` methods → `buffer_free_ptr`.
- 16 read sites (`b->ptr`, `key->ptr`, `value->ptr` passed to `memcmp`/`array_keycmp`/
  `buffer_eq_icase_ssn`) → borrow-cast `(const char *)&_Const *x->ptr` (most land inside the
  `_Unsafe` element-walk seams of §6 anyway).

**Cleanly `_Safe`** (minimal/no `_Unsafe`): `array_caseless_compare`, `array_keycmp`,
`array_keycmpb`.

**`_Safe` interface with localized `_Unsafe` element-walk seams:** `array_get_index{,_ext}`,
`array_get_element_klen{,_ext}`, `array_get_data_unset`, the eight `array_match_*` functions,
`array_is_{vlist,kvany,kvarray,kvstring}`, `array_get_buf_ptr{,_ext}`, `array_get_int_ptr`,
`array_set_key_value`, `array_insert_value`. Buffer comparisons inside route through the
`_Safe` buffer API; the raw `a->data[i]`/`a->sorted[i]` subscript + `(data_string *)` downcast
+ `memcmp` stay wrapped in minimal `_Unsafe`.

**Kept `_Unsafe` seams:** the `data_*` vtable methods' downcasts, the `fn->free/copy/
insert_dup` dispatch, and `ck_calloc`/`ck_realloc_u32`/`memset`/`memmove`/`free` array
management (`array_init`, `array_extend`, `array_free{,_data}`, `array_copy_array`,
`array_insert_data_at_pos`, `array_find_or_insert`, `array_replace`, `array_insert_unique`,
`array_extract_element_klen`, `array_get_unused_element`).

**Honest caveat.** Unlike buffer (large cleanly-safe bodies), array.c's element-walkers are
`_Safe` *interfaces* over substantially `_Unsafe` bodies. The real ownership hardening is the
embedded-buffer cleanup; the `_Safe` interfaces are a caller-contract win, not deep body-level
safety. This is inherent to translating a C-OO/manual-memory module under the no-includer-
change constraint, and is the honest boundary of what Phase A can achieve.

## 7. Verification & success criteria

A. **`array.c` borrow-checks clean** — THE VERIFY COMMAND (§2) exits 0, no diagnostics.

B. **`array.h` stays dual-valid** — sweep every standalone `src/*.c` except `array.c` (and
   `buffer.c`, the existing BSC-only TU) under gcc; confirm **zero** `array.h`/`buffer.h`
   failures (pre-existing failures are only missing optional-dep headers / Windows / lemon
   templates). Spot-check stock-clang + BSC-plain-C on one includer.
   ```sh
   for f in src/*.c; do case "$f" in src/array.c|src/buffer.c) continue;; esac; \
     gcc -DHAVE_CONFIG_H -Ibuild-cmake/build -Isrc -fsyntax-only "$f" 2>&1; \
   done | grep -iE 'array\.h|buffer\.h'
   ```

C. **`test_array` passes** — behavioral parity. `test_array.c` uses only `array_*` public API
   + `buffer.h` (confirm: it currently `#include`s `array.c` white-box; the parity harness
   swaps that to `array.h`). Build `array.o` **and** `buffer.o` under `-x bsc` (array.c calls
   non-inline buffer functions), gcc-compile the harness + `ck.c`, link `-lstdcbs`, run → exit 0:
   ```sh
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
   ```
   (The repo `src/t/test_array.c` is **not** modified; the include swap lives only in the
   throwaway harness copy, as in Phase 1.)

D. **Real ownership, minimal escapes** — `_Owned`/`_Borrow` present (the `buffer_free_ptr`
   cleanup + borrow-casts), and every `_Unsafe` traces to a specific compiler diagnostic.

## 8. Explicitly out of scope

- **Approach B** — modeling `array.data` as an owned array of owned `data_unset` pointers
  (`data_unset *_Owned _ArrayElem *_Owned`) with ownership-correct init/insert/extract/free.
  The natural next phase.
- **Approach C** — replacing the `data_methods` vtable with a `_Trait`. Requires relaxing the
  no-includer-change constraint (changes `data_unset`'s public type).
- **Translating `data_config.{c,h}`** (the out-of-tree fourth `data_unset` subtype) or any of
  the 19 includers.
- **Wiring the BSC compiler into the four build systems.** The pilot verifies `array.c`
  standalone, identical to Phase 1.

## 9. Risks & open questions

- **`test_array.c` white-box assumption.** It currently `#include`s `array.c`. The parity
  harness swaps to `array.h`, which only works if the test references public API exclusively
  (spot check: `array_get_int_ptr`, `array_insert_value`, `array_set_key_value` — all public).
  Confirm during T1; if a static internal function is referenced, keep the `#include "array.c"`
  white-box form and instead compile that throwaway TU under `-x bsc` directly.
- **`ck.h` under `-x bsc`.** `array.c` includes `ck.h` (`ck_calloc`/`ck_realloc_u32`). Phase 1
  already linked `ck.c` (gcc) into the parity runner, but the baseline step must confirm `ck.h`
  *parses* under `-x bsc` (it should; it is a small header). Establish this in T1's baseline.
- **`&_Mut x->key` on a raw `data_string *` inside non-`_Safe` methods.** The `data_*_free`
  methods are non-`_Safe` (raw fn-pointer impls). Taking `&_Mut ds->key` to call
  `buffer_free_ptr` must be the re-borrow form (mirrors buffer.h's `&_Const *b` fix in the
  non-`_Safe` `buffer_is_empty`). Validate the exact form against the compiler in T2.
- **`array_keycmpb` / `array_get_index` read `b->used-1` and `b->ptr` together.** Preserve the
  existing `b->used` empty-state guards; do not strip them when borrow-casting `b->ptr`.

## 10. Validated facts inherited from Phase 1 (apply directly)

- Un-annotated `array.c` is expected to parse clean under `-x bsc` once `config.h` is supplied;
  functions without `_Safe`/`_Unsafe` are not safety-checked, **but** `_Owned` ownership errors
  fire everywhere — so the field accesses are an atomic pivot (T2).
- `memcpy`/`memcmp`/`memmove`/`memset` and friends are `_Unsafe` externs, **and** their
  borrow→raw argument conversion is rejected in the safe zone → wrap call + arg cast in one
  minimal `_Unsafe`.
- A `_Borrow` value cannot be forwarded as another `_Borrow` argument — re-borrow at the call
  site (`f(&_Mut *b)`, `g(&_Const *s)`). Cascades into non-`_Safe` callers as mechanical fixes.
- Marking a function `_Safe` requires `_Safe` on **both** its `array.h` declaration and its
  `array.c` definition.
- Narrowing is forbidden in the safe zone — add explicit `(uint32_t)`/`(size_t)` casts. Drop
  top-level `const` on a char-pointer param if it is forwarded as an argument (keep pointed-to
  `const`); the `.h` prototype may keep it (top-level param `const` is not part of the type).
- `force_assert`/`ck_assert_failed` stay as-is (plain calls, not pointer ops).

## 11. Implementation phases (input to the writing-plans step)

1. **Scaffold & baseline** — add `#include "bsc_compat.h"` to `array.h`; confirm un-annotated
   `array.c` parses clean under `-x bsc` and that the 19 includers + project still build; run
   the parity runner once on the un-annotated file to establish the green baseline.
2. **Atomic owned-correctness pivot** — fix all 20 `->ptr` sites; route the 4 `free(x.ptr)`
   through `buffer_free_ptr`; file compiles green under `-x bsc`. No `_Safe` yet.
3. **Leaf comparators → `_Safe`** — `array_caseless_compare`, `array_keycmp`, `array_keycmpb`.
4. **Readers / match / predicates → `_Safe`** — the `get_index`/`get_element`/`match_*`/`is_*`
   family, with localized `_Unsafe` element-walk seams.
5. **Mutators that return interior pointers → `_Safe`** — `array_get_buf_ptr{,_ext}`,
   `array_get_int_ptr`, `array_set_key_value`, `array_insert_value`.
6. **Verify & document** — success criteria A–D; append an Outcome section (counts +
   `_Unsafe` taxonomy + escalations) and a NEWS entry.

## 12. Outcome (completed 2026-05-23)

All four success criteria pass on the final tree (Tasks 1–6, branch `bsc-pilot-array`):

- **A — borrow-check clean:** `clang -x bsc -fsyntax-only src/array.c` → exit 0.
- **B — `array.h` dual-valid:** sweeping every standalone `src/*.c` except `array.c`/`buffer.c`
  under gcc produced **zero** `array.h`/`buffer.h`/`bsc_compat.h` failures; stock-clang and
  BSC-plain-C parse `http_header.c` clean. The 19 includers and the four build systems are
  untouched.
- **C — behavioral parity:** the direct parity runner (BSC `array.o`+`buffer.o`, gcc
  `test_array`+`ck` harness with the `#include "array.c"`→`"array.h"` swap, linked `-lstdcbs`)
  runs `test_array()` → exit 0. The repo `src/t/test_array.c` is unmodified. (Coverage note:
  `test_array` exercises the getters / `insert_value` / `set_key_value` / `get_index` paths but
  **not** the `array_match_*` / `array_is_*` families — those borrow-check clean and follow the
  validated Phase-1 patterns but are not behaviorally exercised by the unit test.)
- **D — real annotations, minimal escapes:** `_Borrow` is pervasive; every `_Unsafe` traces to a
  specific raw-pointer / downcast / extern operation.

**Annotation surface** (occurrence counts, `array.c` + `array.h`):

| keyword   | array.c | array.h | total |
|-----------|--------:|--------:|------:|
| `_Owned`  |       0 |       0 |     0 |
| `_Borrow` |      54 |      36 |    90 |
| `_Safe`   |      31 |      24 |    55 |
| `_Unsafe` |      74 |       2 |    76 |

**`_Owned` = 0 is correct for Approach A.** `array` introduces no new owned heap pointer: the
`data`/`sorted` arrays and the polymorphic `data_unset*` element pointers stay raw (Approach B,
deferred), and the embedded buffers' `_Owned ptr` lives in `buffer.h`. Array's ownership
hardening is delivered through (a) routing the three `data_*_free` functions + cleanup paths
through the `_Safe` `buffer_free_ptr` (which frees the now-`_Owned` `buffer.ptr` correctly) and
(b) the `_Borrow` discipline on every reader/getter.

**`array.c` stayed dual-valid (gcc-compilable)** — unlike `buffer.c`, which became a BSC-only TU.
Approach A used no non-shimmed BSC builtin (it calls `buffer_free_ptr`, never `__move_to_raw`),
so `gcc -fsyntax-only src/array.c` is still exit 0. This is a desirable property: the normal
build's failure point remains `buffer.c` alone.

**Functions translated `_Safe` (28):** the 3 leaf comparators (`array_caseless_compare`,
`array_keycmp`, `array_keycmpb`); the 2 static index probes (`array_get_index{,_ext}`); the 3
getters (`array_get_element_klen{,_ext}`, `array_get_data_unset`); the 11 `array_match_*`; the 4
`array_is_*`; and the 5 interior-pointer mutators (`array_get_buf_ptr{,_ext}`,
`array_get_int_ptr`, `array_insert_value`, the `array_set_key_value` inline).

**Left non-`_Safe` by design (Approach A):** the `data_*` vtable methods (`*_copy`/`*_free`/
`*_insert_dup`/`*_init`), the element-array machinery (`array_init`, `array_extend`,
`array_free{,_data}`, `array_copy_array`, `array_reset_data_strings`, `array_get_unused_element`,
`array_insert_data_at_pos`, `array_insert_string_at_pos`, `array_insert_integer_at_pos`,
`array_find_or_insert`, `array_replace`, `array_insert_unique`, `array_extract_element_klen`).
These are the C-OO downcast + raw-fn-pointer-vtable + manual-realloc core; making them safe needs
Approach B/C (out of scope, §4/§8). They were only made owned-correct (Task 2), not `_Safe`.

**`_Unsafe` taxonomy** — every escape is one of:
1. **raw element walk** — `a->data[i]` / `a->sorted[probe]` subscript + `(data_string *)` /
   `(data_integer *)` downcast (the `data`/`sorted` arrays are raw `data_unset **`).
2. **owned-field read cursors** — `(const char *)&_Const *x->ptr` borrow-casts feeding
   `memcmp` / `array_keycmp` / pointer arithmetic (`end`, `kp`/`bp`).
3. **libc externs** — `memcmp` calls in the `_Safe` match bodies.
4. **interior-pointer returns** — `_Unsafe(&((data_string *)…)->value)` / `&ds->value` /
   `&di->value`: a `_Safe` getter handing a raw `buffer *`/`int *` cursor into owned data.
5. **calling the non-`_Safe` insert machinery from a `_Safe` body** — `array *araw =
   _Unsafe((array *)a);` then `_Unsafe(array_insert_*_at_pos(araw, …))`, plus the borrow-locals
   (`dskey`/`dsval`/`kb`/`vb`) and scalar writes (`ds->ext = ext`, `di->value = 0`).
6. **`__builtin_expect`** (inherited) and the `((unsigned char *)a)[i]` cast+subscript in
   `array_caseless_compare`.

**Escalations / lessons (deviations the compiler forced beyond the original plan):**
- **The re-borrow cascade is larger than `->ptr` sites.** Once `buffer.h` is annotated, *every*
  `&field` passed to a `_Borrow` buffer function and every raw `buffer *` passed to `buffer_clen`
  is rejected under `-x bsc` — even in un-annotated `array.c`. Task 1's "green baseline" was
  therefore impossible; the cascade was absorbed into Task 2 (the plan was corrected mid-flight).
- **The cascade reaches `static inline` bodies in the header.** `array_set_key_value` in
  `array.h` had to be re-borrowed in Task 2 (its body is typechecked when `array.c` includes it),
  not deferred to Task 5.
- **Making a function `_Borrow` cascades to its callers.** `array_keycmpb` → `_Borrow` forced a
  re-borrow at its `array_get_index_ext` call site (Task 3); the index functions → `_Borrow`
  forced `&_Const *a` re-borrows in five non-`_Safe` callers (Task 4).
- **`nullptr` for dual-valid `_Safe` returns.** A `_Safe` function's `return nullptr;` is required
  (safe zones reject `NULL`/`(void*)0`), but plain-C (gcc) builds need `nullptr` defined. Added a
  guarded `#ifndef nullptr / #define nullptr NULL` under `!__bishengc` to `src/bsc_compat.h` — a
  general shim improvement that every future dual-valid module reuses; verified not to affect the
  BSC-only `buffer.c` or any plain-C includer.
- **Pointer-local init rule:** a pointer local read out of the raw element array must be
  *initialized* from an `_Unsafe(expr)`, never declared then assigned in a separate `_Unsafe { }`
  (the init checker rejects the uninitialized declaration).
- **`array *_Borrow` → raw `array *` is forbidden even inside `_Unsafe(expr)` as an argument** —
  extract `array *araw = _Unsafe((array *)a);` first, then pass `araw` to the raw insert machinery.
- **`__attribute_returns_nonnull__` is not inferred by BSC** — `array_set_key_value`'s
  re-borrow of `array_get_buf_ptr`'s return needs an explicit `(buffer *_Borrow _Nonnull)` cast.

**Known minor polish (non-blocking, from code review):** the four `array_match_value_*` functions
re-derive the return pointer instead of reusing the in-scope `value` cursor; top-level `const` was
dropped on `_Unsafe(expr)`-initialized cursors/params (compiler-constrained); `array_get_int_ptr`
uses `v` rather than a `di`-prefixed name. None affects correctness or behavior.

**Honest ceiling:** array.c is now a `_Safe` *interface* (28 functions) over substantially
`_Unsafe` bodies. The genuine memory-safety hardening is the embedded-buffer cleanup via
`buffer_free_ptr` and the `_Borrow` reader discipline; the polymorphic element array remains
unguarded until Approach B (own `data[]`) / Approach C (trait-ify `data_unset`).
