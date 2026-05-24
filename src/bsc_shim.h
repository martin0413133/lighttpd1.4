/* bsc_shim.h — BiSheng C ownership-annotation shim (#include everywhere).
 *
 * Self-activates per compiler, keyed off __bishengc (predefined only by BiSheng C):
 *   - under BSC:      pulls in bishengc_safety.hbs (safe_malloc/safe_free), keeps the
 *                     ownership qualifiers as real keywords, and provides SAFE_* macros
 *                     mapping to safe_malloc<T>/safe_calloc<T>/safe_free (all _Safe).
 *   - under plain C:  pulls in <stdlib.h>, erases the qualifiers, and maps SAFE_* to
 *                     raw malloc/calloc/free — so the SAME source compiles as ordinary C.
 *
 * Prefer SAFE_MALLOC/SAFE_CALLOC/SAFE_FREE (pure _Safe, no _Unsafe, no __take/__move_to_raw)
 * over raw malloc + __take_from_raw. The __take_from_raw/__move_to_raw fallbacks remain only
 * for variable-size/array allocs and genuine raw-container bridges.
 *
 * Guarded by __bishengc — do NOT force-define the qualifiers under BSC or checking is lost.
 */
#ifndef BSC_SHIM_H
#define BSC_SHIM_H

#ifdef __bishengc
#  include "bishengc_safety.hbs"                  /* safe_malloc / safe_free — BSC only */
   /* libcbs ships no safe_calloc; provide it (mirrors safe_malloc, byte-zeroes any T) */
   _Safe T *_Owned safe_calloc<T>(void) {
       _Unsafe {
           T *addr = (T *)calloc(1, sizeof(T));
           if (!addr) { bsc_bad_alloc_handler(sizeof(T)); }
           return __take_from_raw(addr);
       }
   }
#  define SAFE_MALLOC(T, init) safe_malloc<T>(init)    /* alloc + init -> T *_Owned (_Safe) */
#  define SAFE_CALLOC(T)       safe_calloc<T>()        /* zeroed T *_Owned (_Safe) */
#  define SAFE_FREE(p)         safe_free((void *_Owned)(p))
#else
#  include <stdlib.h>                             /* malloc / calloc / free — C only */
#  define _Safe
#  define _Unsafe
#  define _Owned
#  define _Borrow
#  define _Nonnull
#  define _Nullable
#  define _Const
#  define _Mut
#  define nullptr ((void*)0)
#  define __take_from_raw(p) (p)
#  define __move_to_raw(p)   (p)
   /* abort on OOM to match BSC-side safe_malloc/safe_calloc (and lighttpd ck_* / force_assert) */
#  define SAFE_MALLOC(T, init) ({ T *_s = (T *)malloc(sizeof(T)); if (!_s) abort(); *_s = (init); _s; })
#  define SAFE_CALLOC(T)       ({ T *_s = (T *)calloc(1, sizeof(T)); if (!_s) abort(); _s; })
#  define SAFE_FREE(p)         free(p)
#endif

#endif
