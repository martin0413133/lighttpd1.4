#ifndef LI_BSC_COMPAT_H
#define LI_BSC_COMPAT_H
/* BiSheng C ownership/safety keywords. Under the BSC compiler (__bishengc
 * defined) these are real keywords driving the borrow checker. For every other
 * compiler (plain C) they must vanish so the annotated buffer.h still parses.
 *
 * _Nullable / _Nonnull are also neutralized: although Clang accepts them as
 * nullability keywords, GCC (the default compiler for the cmake/autotools
 * builds) does not, so leaving them live would break the ~69 plain-C includers
 * of buffer.h under GCC. Under BSC they stay live and feed the nullability
 * checker. */
#ifndef __bishengc
#define _Owned
#define _Borrow
/* array-element borrow/owned qualifier (e.g. `T *_Borrow _ArrayElem`): a
 * pointer-qualifier unit that re-enables [] / arithmetic under BSC; erases to
 * nothing for plain C, leaving a normal pointer. */
#define _ArrayElem
#define _Safe
#define _Unsafe
#define _Mut
#define _Const
#define _Nullable
#define _Nonnull
/* BSC's typed null literal. In safe zones BSC requires nullptr (not the
 * void*-typed NULL macro), so a bare `return nullptr;` converts to the
 * function's concrete pointer return type without a forbidden void*->T* cast.
 * Under plain C (GCC builds) map it to NULL so dual-valid .c files still
 * compile. In C23 `nullptr` is a language keyword (not a macro), so the
 * __STDC_VERSION__ guard leaves it untouched there; pre-C23 plain C gets
 * the alias. */
#if !defined(nullptr) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#define nullptr NULL
#endif
/* BSC init-analysis hint: tells the checker a buffer filled by an opaque call
 * (e.g. a syscall like getnameinfo/inet_ntop writing into a local) is now
 * initialized. Under plain C it must vanish to a no-op. */
#define __assume_initialized(p) ((void)(p))
#endif
#endif /* LI_BSC_COMPAT_H */
