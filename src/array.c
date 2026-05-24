#include "first.h"

#include "array.h"
#include "buffer.h"
#include "ck.h"

#include <string.h>
#include <stdlib.h>
#include <limits.h>


__attribute_cold__
static data_unset *array_data_string_copy(const data_unset *s) {
    data_string *src = (data_string *)s;
    data_string *ds = array_data_string_init();
    if (!buffer_is_unset(&_Const src->key)) buffer_copy_buffer(&_Mut ds->key, &_Const src->key);
    buffer_copy_buffer(&_Mut ds->value, &_Const src->value);
    return (data_unset *)ds;
}

__attribute_cold__
static void array_data_string_insert_dup(data_unset *dst, data_unset *src) {
    data_string *ds_dst = (data_string *)dst;
    data_string *ds_src = (data_string *)src;
    if (!buffer_is_blank(&_Const ds_dst->value))
        /* args 3-4 are BUF_PTR_LEN(&ds_src->value), hand-expanded as borrows */
        buffer_append_str2(&_Mut ds_dst->value, CONST_STR_LEN(", "),
                                           &_Const *ds_src->value.ptr,
                                           buffer_clen(&_Const ds_src->value));
    else
        buffer_copy_buffer(&_Mut ds_dst->value, &_Const ds_src->value);
}

static void array_data_string_free(data_unset *du) {
    data_string *ds = (data_string *)du;
    buffer_free_ptr(&_Mut ds->key);
    buffer_free_ptr(&_Mut ds->value);
    free(ds);
}

__attribute_noinline__
data_string *array_data_string_init(void) {
    static const struct data_methods string_fn = {
        array_data_string_copy,
        array_data_string_free,
        array_data_string_insert_dup,
    };
    data_string *ds = ck_calloc(1, sizeof(*ds));
    ds->type = TYPE_STRING;
    ds->fn = &string_fn;
    return ds;
}


__attribute_cold__
static data_unset *array_data_integer_copy(const data_unset *s) {
    data_integer *src = (data_integer *)s;
    data_integer *di = array_data_integer_init();
    if (!buffer_is_unset(&_Const src->key)) buffer_copy_buffer(&_Mut di->key, &_Const src->key);
    di->value = src->value;
    return (data_unset *)di;
}

static void array_data_integer_free(data_unset *du) {
    data_integer *di = (data_integer *)du;
    buffer_free_ptr(&_Mut di->key);
    free(di);
}

__attribute_noinline__
data_integer *array_data_integer_init(void) {
    static const struct data_methods integer_fn = {
        array_data_integer_copy,
        array_data_integer_free,
        NULL
    };
    data_integer *di = ck_calloc(1, sizeof(*di));
    di->type = TYPE_INTEGER;
    di->fn = &integer_fn;
    return di;
}


__attribute_cold__
static data_unset *array_data_array_copy(const data_unset *s) {
    data_array *src = (data_array *)s;
    data_array *da = array_data_array_init();
    if (!buffer_is_unset(&_Const src->key)) buffer_copy_buffer(&_Mut da->key, &_Const src->key);
    array_copy_array(&da->value, &src->value);
    return (data_unset *)da;
}

static void array_data_array_free(data_unset *du) {
    data_array *da = (data_array *)du;
    buffer_free_ptr(&_Mut da->key);
    array_free_data(&da->value);
    free(da);
}

__attribute_noinline__
data_array *array_data_array_init(void) {
    static const struct data_methods array_fn = {
        array_data_array_copy,
        array_data_array_free,
        NULL
    };
    data_array *da = ck_calloc(1, sizeof(*da));
    da->type = TYPE_ARRAY;
    da->fn = &array_fn;
    return da;
}


__attribute_cold__
static void array_extend(array * const a, uint32_t n) {
    /* This data structure should not be used for nearly so many entries */
    force_assert(a->size <= INT32_MAX-n);
    a->size  += n;
    a->data   = ck_realloc_u32((void**)&a->data,  a->size,0,sizeof(*a->data));
    a->sorted = ck_realloc_u32((void**)&a->sorted,a->size,0,sizeof(*a->sorted));
    memset(a->data+a->used, 0, (a->size-a->used)*sizeof(*a->data));
}

array *array_init(uint32_t n) {
	array *a = ck_calloc(1, sizeof(*a));
	if (n) array_extend(a, n);
	return a;
}

void array_free_data(array * const a) {
	if (a->sorted) free(a->sorted);
	data_unset ** const data = a->data;
	const uint32_t sz = a->size;
	for (uint32_t i = 0; i < sz; ++i) {
		if (data[i]) data[i]->fn->free(data[i]);
	}
	free(data);
	a->data = NULL;
	a->sorted = NULL;
	a->used = 0;
	a->size = 0;
}

void array_copy_array(array * const dst, const array * const src) {
	array_free_data(dst);
	if (0 == src->size) return;

	array_extend(dst, src->size);
	for (uint32_t i = 0; i < src->used; ++i) {
		array_insert_unique(dst, src->data[i]->fn->copy(src->data[i]));
	}
}

void array_free(array * const a) {
	if (!a) return;
	array_free_data(a);
	free(a);
}

void array_reset_data_strings(array * const a) {
	if (!a) return;

	data_string ** const data = (data_string **)a->data;
	const uint32_t used = a->used;
	a->used = 0;
	for (uint32_t i = 0; i < used; ++i) {
		data_string * const ds = data[i];
		/*force_assert(ds->type == TYPE_STRING);*/
		buffer_reset(&_Mut ds->key);
		buffer_reset(&_Mut ds->value);
	}
}

#if 0 /*(unused; see array_extract_element_klen())*/
data_unset *array_pop(array * const a) {
	data_unset *du;

	force_assert(a->used != 0);

	a->used --;
	du = a->data[a->used];
	force_assert(a->sorted[a->used] == du); /* only works on "simple" lists */
	a->data[a->used] = NULL;

	return du;
}
#endif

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

__attribute_pure__
_Safe static int array_keycmp(const char *a, const uint32_t alen, const char *b, const uint32_t blen) {
    return alen < blen ? -1 : alen > blen ? 1 : array_caseless_compare(a, b, blen);
}

__attribute_cold__
__attribute_pure__
_Safe static int array_keycmpb(const char *k, const uint32_t klen, const buffer *_Borrow b) {
    /* key is non-empty (0==b->used), though possibly blank (1==b->used)
     * if inserted into key-value array */
    /*force_assert(b && b->used);*/
    return array_keycmp(k, klen, _Unsafe((const char *)&_Const *b->ptr), b->used-1);
    /*return array_keycmp(k, klen, BUF_PTR_LEN(b));*/
}

/* returns pos into a->sorted[] which contains copy of data (ptr) in a->data[]
 * if pos >= 0, or returns -pos-1 if that is the position-1 in a->sorted[]
 * where the key needs to be inserted (-1 to avoid -0)
 */
__attribute_hot__
__attribute_pure__
_Safe static int32_t array_get_index_ext(const array *_Borrow a, const int ext, const char * const k, const uint32_t klen) {
    /* invariant: [lower-1] < probe < [upper]
     * invariant: 0 <= lower <= upper <= a->used
     */
    uint_fast32_t lower = 0, upper = a->used;
    while (lower != upper) {
        const uint_fast32_t probe = (lower + upper) / 2;
        int e, x;
        _Unsafe {
            x = ((data_string *)a->sorted[probe])->ext;
            /* (compare strings only if ext is 0 for both)*/
            e = (ext|x)
              ? ext
              : array_keycmpb(k, klen, &_Const a->sorted[probe]->key);
        }
        if (e < x)             /* e < [probe] */
            upper = probe;     /* still: lower <= upper */
        else if (e > x)        /* e > [probe] */
            lower = probe + 1; /* still: lower <= upper */
        else  /*(e == x)*/     /* found */
            return (int32_t)probe;
    }
    /* not found: [lower-1] < key < [upper] = [lower] ==> insert at [lower] */
    return -(int)lower - 1;
}

_Safe data_unset *array_get_element_klen_ext(const array *_Borrow a, const int ext, const char *key, const uint32_t klen) {
    const int32_t ipos = array_get_index_ext(&_Const *a, ext, key, klen);
    data_unset *du = _Unsafe(ipos >= 0 ? a->sorted[ipos] : nullptr);
    return du;
}

/* returns pos into a->sorted[] which contains copy of data (ptr) in a->data[]
 * if pos >= 0, or returns -pos-1 if that is the position-1 in a->sorted[]
 * where the key needs to be inserted (-1 to avoid -0)
 */
__attribute_hot__
__attribute_pure__
_Safe static int32_t array_get_index(const array *_Borrow a, const char * const k, const uint32_t klen) {
    /* invariant: [lower-1] < probe < [upper]
     * invariant: 0 <= lower <= upper <= a->used
     */
    uint_fast32_t lower = 0, upper = a->used;
    while (lower != upper) {
        uint_fast32_t probe = (lower + upper) / 2;
        int cmp;
        _Unsafe {
            const buffer * const b = &a->sorted[probe]->key;
            /* key is non-empty (0==b->used), though possibly blank (1==b->used),
             * if inserted into key-value array */
            /*force_assert(b && b->used);*/
            cmp = array_keycmp(k, klen, (const char *)&_Const *b->ptr, b->used-1);
            /*int cmp = array_keycmp(k, klen, BUF_PTR_LEN(b));*/
        }
        if (cmp < 0)           /* key < [probe] */
            upper = probe;     /* still: lower <= upper */
        else if (cmp > 0)      /* key > [probe] */
            lower = probe + 1; /* still: lower <= upper */
        else  /*(cmp == 0)*/   /* found */
            return (int32_t)probe;
    }
    /* not found: [lower-1] < key < [upper] = [lower] ==> insert at [lower] */
    return -(int)lower - 1;
}

__attribute_hot__
_Safe const data_unset *array_get_element_klen(const array *_Borrow a, const char *key, const uint32_t klen) {
    const int32_t ipos = array_get_index(&_Const *a, key, klen);
    const data_unset *du = _Unsafe(ipos >= 0 ? (const data_unset *)a->sorted[ipos] : nullptr);
    return du;
}

/* non-const (data_config *) for configparser.y (not array_get_element_klen())*/
_Safe data_unset *array_get_data_unset(const array *_Borrow a, const char *key, const uint32_t klen) {
    const int32_t ipos = array_get_index(&_Const *a, key, klen);
    data_unset *du = _Unsafe(ipos >= 0 ? a->sorted[ipos] : nullptr);
    return du;
}

data_unset *array_extract_element_klen(array * const a, const char *key, const uint32_t klen) {
    const int32_t ipos = array_get_index(&_Const *a, key, klen);
    if (ipos < 0) return NULL;

    /* remove entry from a->sorted: move everything after pos one step left */
    data_unset * const entry = a->sorted[ipos];
    const uint32_t last_ndx = --a->used;
    if (last_ndx != (uint32_t)ipos) {
        data_unset ** const d = a->sorted + ipos;
        memmove(d, d+1, (last_ndx - (uint32_t)ipos) * sizeof(*d));
    }

    if (entry != a->data[last_ndx]) {
        /* walk a->data[] to find data ptr */
        /* (not checking (ndx <= last_ndx) since entry must be in a->data[]) */
        uint32_t ndx = 0;
        while (entry != a->data[ndx]) ++ndx;
        a->data[ndx] = a->data[last_ndx]; /* swap with last element */
    }
    a->data[last_ndx] = NULL;
    return entry;
}

static data_unset *array_get_unused_element(array * const a, const data_type_t t) {
    /* After initial startup and config, most array usage is of homogeneous types
     * and arrays are cleared once per request, so check only the first unused
     * element to see if it can be reused */
  #if 1
    data_unset * const du = (a->used < a->size) ? a->data[a->used] : NULL;
    if (NULL != du && du->type == t) {
        a->data[a->used] = NULL;/* make empty slot at a->used for next insert */
        return du;
    }
    return NULL;
  #else
	data_unset ** const data = a->data;
	for (uint32_t i = a->used, sz = a->size; i < sz; ++i) {
		if (data[i] && data[i]->type == t) {
			data_unset * const ds = data[i];

			/* make empty slot at a->used for next insert */
			data[i] = data[a->used];
			data[a->used] = NULL;

			return ds;
		}
	}

	return NULL;
  #endif
}

__attribute_hot__
static data_unset * array_insert_data_at_pos(array * const a, data_unset * const entry, const uint_fast32_t pos) {
    if (a->used < a->size) {
        data_unset * const prev = a->data[a->used];
        if (__builtin_expect( (prev != NULL), 0))
            prev->fn->free(prev); /* free prior data, if any, from slot */
    }
    else {
        array_extend(a, 16);
    }

    uint_fast32_t ndx = a->used++;
    a->data[ndx] = entry;

    /* move everything one step to the right */
    ndx -= pos;
    data_unset ** const d = a->sorted + pos;
    if (__builtin_expect( (ndx), 1))
        memmove(d+1, d, ndx * sizeof(*a->sorted));
    *d = entry;
    return entry;
}

static data_integer * array_insert_integer_at_pos(array * const a, const uint_fast32_t pos) {
  #if 0 /*(not currently used by lighttpd in way that reuse would occur)*/
    data_integer *di = (data_integer *)array_get_unused_element(a,TYPE_INTEGER);
    if (NULL == di) di = array_data_integer_init();
  #else
    data_integer * const di = array_data_integer_init();
  #endif
    return (data_integer *)array_insert_data_at_pos(a, (data_unset *)di, pos);
}

__attribute_hot__
static data_string * array_insert_string_at_pos(array * const a, const uint_fast32_t pos) {
    data_string *ds = (data_string *)array_get_unused_element(a, TYPE_STRING);
    if (NULL == ds) ds = array_data_string_init();
    return (data_string *)array_insert_data_at_pos(a, (data_unset *)ds, pos);
}

__attribute_hot__
_Safe buffer * array_get_buf_ptr_ext(array *_Borrow a, const int ext, const char *k, const uint32_t klen) {
    int32_t ipos = array_get_index_ext(&_Const *a, ext, k, klen);
    if (ipos >= 0)
        return _Unsafe(&((data_string *)a->sorted[ipos])->value);

    /* insert_*_at_pos() are not _Safe; strip the borrow to a raw array * */
    array *araw = _Unsafe((array *)a);
    data_string *ds = _Unsafe(array_insert_string_at_pos(araw, (uint32_t)(-ipos-1)));
    buffer *_Borrow dskey = _Unsafe(&_Mut ds->key);
    buffer *_Borrow dsval = _Unsafe(&_Mut ds->value);
    const char *_Borrow _Nullable kb = _Unsafe(&_Const *k);
    _Unsafe { ds->ext = ext; }
    buffer_copy_string_len(dskey, kb, klen);
    buffer_clear(dsval);
    return _Unsafe(&ds->value);
}

_Safe int * array_get_int_ptr(array *_Borrow a, const char *k, const uint32_t klen) {
    int32_t ipos = array_get_index(&_Const *a, k, klen);
    if (ipos >= 0)
        return _Unsafe(&((data_integer *)a->sorted[ipos])->value);

    /* insert_*_at_pos() are not _Safe; strip the borrow to a raw array * */
    array *araw = _Unsafe((array *)a);
    data_integer *di = _Unsafe(array_insert_integer_at_pos(araw, (uint32_t)(-ipos-1)));
    buffer *_Borrow dikey = _Unsafe(&_Mut di->key);
    const char *_Borrow _Nullable kb = _Unsafe(&_Const *k);
    buffer_copy_string_len(dikey, kb, klen);
    int *v = _Unsafe(&di->value);
    _Unsafe { *v = 0; }
    return v;
}

_Safe buffer * array_get_buf_ptr(array *_Borrow a, const char *k, const uint32_t klen) {
    int32_t ipos = array_get_index(&_Const *a, k, klen);
    if (ipos >= 0)
        return _Unsafe(&((data_string *)a->sorted[ipos])->value);

    /* insert_*_at_pos() are not _Safe; strip the borrow to a raw array * */
    array *araw = _Unsafe((array *)a);
    data_string *ds = _Unsafe(array_insert_string_at_pos(araw, (uint32_t)(-ipos-1)));
    buffer *_Borrow dskey = _Unsafe(&_Mut ds->key);
    buffer *_Borrow dsval = _Unsafe(&_Mut ds->value);
    const char *_Borrow _Nullable kb = _Unsafe(&_Const *k);
    buffer_copy_string_len(dskey, kb, klen);
    buffer_clear(dsval);
    return _Unsafe(&ds->value);
}

_Safe void array_insert_value(array *_Borrow a, const char *v, const uint32_t vlen) {
    /* insert_*_at_pos() are not _Safe; strip the borrow to a raw array * */
    array *araw = _Unsafe((array *)a);
    data_string *ds = _Unsafe(array_insert_string_at_pos(araw, a->used));
    buffer *_Borrow dskey = _Unsafe(&_Mut ds->key);
    buffer *_Borrow dsval = _Unsafe(&_Mut ds->value);
    const char *_Borrow _Nullable vb = _Unsafe(&_Const *v);
    buffer_clear(dskey);
    buffer_copy_string_len(dsval, vb, vlen);
}

/* if entry already exists return pointer to existing entry, otherwise insert entry and return NULL */
__attribute_cold__
__attribute_nonnull__()
static data_unset **array_find_or_insert(array * const a, data_unset * const entry) {
    /* push value onto end of array if there is no key */
    if (buffer_is_unset(&_Const entry->key)) {
        array_insert_data_at_pos(a, entry, a->used);
        return NULL;
    }

    /* try to find the entry */
    const int32_t ipos = array_get_index(&_Const *a, (const char *)&_Const *entry->key.ptr,
                                            buffer_clen(&_Const entry->key));
    if (ipos >= 0) return &a->sorted[ipos];

    array_insert_data_at_pos(a, entry, (uint32_t)(-ipos - 1));
    return NULL;
}

/* replace or insert data (free existing entry) */
void array_replace(array * const a, data_unset * const entry) {
    data_unset ** const oldp = array_find_or_insert(a, entry);
    if (NULL == oldp) return;

    data_unset * const old = *oldp;
    *oldp = entry;

    for (uint32_t i = 0; i < a->used; ++i) {
        if (a->data[i] == old) {
            a->data[i] = entry;
            break;
        }
    }

    force_assert(old != entry);
    old->fn->free(old);
}

void array_insert_unique(array * const a, data_unset * const entry) {
	data_unset **old;

	if (NULL != (old = array_find_or_insert(a, entry))) {
		if (entry->fn->insert_dup) {
			force_assert((*old)->type == entry->type);
			entry->fn->insert_dup(*old, entry);
		}
		entry->fn->free(entry);
	}
}

_Safe int array_is_vlist(const array *_Borrow a) {
	for (uint32_t i = 0; i < a->used; ++i) {
		_Unsafe {
			data_unset *du = a->data[i];
			if (!buffer_is_unset(&_Const du->key) || du->type != TYPE_STRING) return 0;
		}
	}
	return 1;
}

_Safe int array_is_kvany(const array *_Borrow a) {
	for (uint32_t i = 0; i < a->used; ++i) {
		_Unsafe {
			data_unset *du = a->data[i];
			if (buffer_is_unset(&_Const du->key)) return 0;
		}
	}
	return 1;
}

_Safe int array_is_kvarray(const array *_Borrow a) {
	for (uint32_t i = 0; i < a->used; ++i) {
		_Unsafe {
			data_unset *du = a->data[i];
			if (buffer_is_unset(&_Const du->key) || du->type != TYPE_ARRAY) return 0;
		}
	}
	return 1;
}

_Safe int array_is_kvstring(const array *_Borrow a) {
	for (uint32_t i = 0; i < a->used; ++i) {
		_Unsafe {
			data_unset *du = a->data[i];
			if (buffer_is_unset(&_Const du->key) || du->type != TYPE_STRING) return 0;
		}
	}
	return 1;
}

/* array_match_*() routines follow very similar pattern, but operate on slightly
 * different data: array key/value, prefix/suffix match, case-insensitive or not
 * While these could be combined into fewer routines with flags to modify the
 * behavior, the interface distinctions are useful to add clarity to the code,
 * and the specialized routines run slightly faster */

_Safe data_unset *
array_match_key_prefix_klen (const array *_Borrow a, const char * const s, const uint32_t slen)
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

_Safe data_unset *
array_match_key_prefix_nc_klen (const array *_Borrow a, const char * const s, const uint32_t slen)
{
    for (uint32_t i = 0; i < a->used; ++i) {
        data_unset *du = _Unsafe(a->data[i]);
        const buffer *_Borrow key = _Unsafe(&_Const du->key);
        const uint32_t klen = buffer_clen(&_Const *key);
        if (klen <= slen && _Unsafe(buffer_eq_icase_ssn(s, (const char *)&_Const *key->ptr, klen)))
            return du;
    }
    return nullptr;
}

_Safe data_unset *
array_match_key_prefix (const array *_Borrow a, const buffer *_Borrow b)
{
  #ifdef __clang_analyzer__
    force_assert(b);
  #endif
    return array_match_key_prefix_klen(&_Const *a, _Unsafe((const char *)&_Const *b->ptr),
                                          buffer_clen(&_Const *b));
}

_Safe data_unset *
array_match_key_prefix_nc (const array *_Borrow a, const buffer *_Borrow b)
{
    return array_match_key_prefix_nc_klen(&_Const *a, _Unsafe((const char *)&_Const *b->ptr),
                                             buffer_clen(&_Const *b));
}

_Safe const buffer *
array_match_value_prefix (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);

    for (uint32_t i = 0; i < a->used; ++i) {
        const buffer *_Borrow value = _Unsafe(&_Const ((data_string *)a->data[i])->value);
        const uint32_t vlen = buffer_clen(&_Const *value);
        if (vlen <= blen && 0 == _Unsafe(memcmp((const char *)&_Const *b->ptr,
                                        (const char *)&_Const *value->ptr, vlen)))
            return _Unsafe((const buffer *)&((data_string *)a->data[i])->value);
    }
    return nullptr;
}

_Safe const buffer *
array_match_value_prefix_nc (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);

    for (uint32_t i = 0; i < a->used; ++i) {
        const buffer *_Borrow value = _Unsafe(&_Const ((data_string *)a->data[i])->value);
        const uint32_t vlen = buffer_clen(&_Const *value);
        if (vlen <= blen && _Unsafe(buffer_eq_icase_ssn((const char *)&_Const *b->ptr,
                                                (const char *)&_Const *value->ptr, vlen)))
            return _Unsafe((const buffer *)&((data_string *)a->data[i])->value);
    }
    return nullptr;
}

_Safe data_unset *
array_match_key_suffix (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);
    const char * end = _Unsafe((const char *)&_Const *b->ptr + blen);

    for (uint32_t i = 0; i < a->used; ++i) {
        data_unset *du = _Unsafe(a->data[i]);
        const buffer *_Borrow key = _Unsafe(&_Const du->key);
        const uint32_t klen = buffer_clen(&_Const *key);
        if (klen <= blen && 0 == _Unsafe(memcmp(end - klen, (const char *)&_Const *key->ptr, klen)))
            return du;
    }
    return nullptr;
}

_Safe data_unset *
array_match_key_suffix_nc (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);
    const char * end = _Unsafe((const char *)&_Const *b->ptr + blen);

    for (uint32_t i = 0; i < a->used; ++i) {
        data_unset *du = _Unsafe(a->data[i]);
        const buffer *_Borrow key = _Unsafe(&_Const du->key);
        const uint32_t klen = buffer_clen(&_Const *key);
        if (klen <= blen && _Unsafe(buffer_eq_icase_ssn(end - klen, (const char *)&_Const *key->ptr, klen)))
            return du;
    }
    return nullptr;
}

_Safe const buffer *
array_match_value_suffix (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);
    const char * end = _Unsafe((const char *)&_Const *b->ptr + blen);

    for (uint32_t i = 0; i < a->used; ++i) {
        const buffer *_Borrow value = _Unsafe(&_Const ((data_string *)a->data[i])->value);
        const uint32_t vlen = buffer_clen(&_Const *value);
        if (vlen <= blen && 0 == _Unsafe(memcmp(end - vlen, (const char *)&_Const *value->ptr, vlen)))
            return _Unsafe((const buffer *)&((data_string *)a->data[i])->value);
    }
    return nullptr;
}

_Safe const buffer *
array_match_value_suffix_nc (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);
    const char * end = _Unsafe((const char *)&_Const *b->ptr + blen);

    for (uint32_t i = 0; i < a->used; ++i) {
        const buffer *_Borrow value = _Unsafe(&_Const ((data_string *)a->data[i])->value);
        const uint32_t vlen = buffer_clen(&_Const *value);
        if (vlen <= blen && _Unsafe(buffer_eq_icase_ssn(end - vlen, (const char *)&_Const *value->ptr, vlen)))
            return _Unsafe((const buffer *)&((data_string *)a->data[i])->value);
    }
    return nullptr;
}

_Safe data_unset *
array_match_path_or_ext (const array *_Borrow a, const buffer *_Borrow b)
{
    const uint32_t blen = buffer_clen(&_Const *b);

    for (uint32_t i = 0; i < a->used; ++i) {
        /* check extension in the form "^/path" or ".ext$" */
        data_unset *du = _Unsafe(a->data[i]);
        const buffer *_Borrow key = _Unsafe(&_Const du->key);
        const uint32_t klen = buffer_clen(&_Const *key);
        const char * kp = _Unsafe((const char *)&_Const *key->ptr);
        const char * bp = _Unsafe((const char *)&_Const *b->ptr);
        if (klen <= blen
            && 0 == _Unsafe(memcmp((*kp == '/' ? bp : bp + blen - klen), kp, klen)))
            return du;
    }
    return nullptr;
}
