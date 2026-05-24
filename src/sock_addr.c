/*
 * sock_addr - sockaddr manipulation
 *
 * Copyright(c) 2017 Glenn Strauss gstrauss()gluelogic.com  All rights reserved
 * License: BSD 3-clause (same as lighttpd)
 */
#include "first.h"

#include "sock_addr.h"

#include "sys-socket.h"
#include <sys/types.h>
#include <errno.h>
#include <string.h>
#ifndef _WIN32
#include <netdb.h>
#include <arpa/inet.h>
#endif

#include "log.h"

/* BSC init-analysis hint for output buffers filled by syscalls (inet_ntop,
 * getnameinfo). Zero codegen effect under BSC; neutralized for plain C so this
 * TU stays dual-valid (bsc_compat.h covers the keywords, not this intrinsic). */
#ifndef __bishengc
#define __assume_initialized(p) ((void)(p))
#endif


_Safe unsigned short sock_addr_get_port (const sock_addr *_Borrow saddr)
{
    switch (_Unsafe(saddr->plain.sa_family)) {
      case AF_INET:
        return _Unsafe(ntohs(saddr->ipv4.sin_port));
     #ifdef HAVE_IPV6
      case AF_INET6:
        return _Unsafe(ntohs(saddr->ipv6.sin6_port));
     #endif
     #ifdef HAVE_SYS_UN_H
     /*case AF_UNIX:*/
     #endif
      default:
        return 0;
    }
}


_Safe int sock_addr_is_addr_wildcard (const sock_addr *_Borrow saddr)
{
    switch (_Unsafe(saddr->plain.sa_family)) {
      case AF_INET:
        return _Unsafe(saddr->ipv4.sin_addr.s_addr == INADDR_ANY); /*(htonl(0x0))*/
     #ifdef HAVE_IPV6
      case AF_INET6:
        return _Unsafe(!memcmp(&saddr->ipv6.sin6_addr,&in6addr_any,sizeof(in6addr_any)));
     #endif
     #ifdef HAVE_SYS_UN_H
     /*case AF_UNIX:*/
     #endif
      default:
        return 0;
    }
}


_Safe int sock_addr_is_family_eq (const sock_addr *_Borrow saddr1, const sock_addr *_Borrow saddr2)
{
    return _Unsafe(saddr1->plain.sa_family == saddr2->plain.sa_family);
}


_Safe int sock_addr_is_port_eq (const sock_addr *_Borrow saddr1, const sock_addr *_Borrow saddr2)
{
    if (!sock_addr_is_family_eq(saddr1, saddr2)) return 0;
    switch (_Unsafe(saddr1->plain.sa_family)) {
      case AF_INET:
        return _Unsafe(saddr1->ipv4.sin_port == saddr2->ipv4.sin_port);
     #ifdef HAVE_IPV6
      case AF_INET6:
        return _Unsafe(saddr1->ipv6.sin6_port == saddr2->ipv6.sin6_port);
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        return 1;
     #endif
      default:
        return 0;
    }
}


_Safe int sock_addr_is_addr_eq (const sock_addr *_Borrow saddr1, const sock_addr *_Borrow saddr2)
{
    if (!sock_addr_is_family_eq(saddr1, saddr2)) return 0;
    switch (_Unsafe(saddr1->plain.sa_family)) {
      case AF_INET:
        return _Unsafe(saddr1->ipv4.sin_addr.s_addr == saddr2->ipv4.sin_addr.s_addr);
     #ifdef HAVE_IPV6
      case AF_INET6:
        return _Unsafe(0 == memcmp(&saddr1->ipv6.sin6_addr, &saddr2->ipv6.sin6_addr,
                           sizeof(struct in6_addr)));
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        return _Unsafe(0 == strcmp(saddr1->un.sun_path, saddr2->un.sun_path));
     #endif
      default:
        return 0;
    }
}


#if 0
int sock_addr_is_addr_port_eq (const sock_addr *saddr1, const sock_addr *saddr2)
{
    if (!sock_addr_is_family_eq(saddr1, saddr2)) return 0;
    switch (saddr1->plain.sa_family) {
      case AF_INET:
        return saddr1->ipv4.sin_port == saddr2->ipv4.sin_port
            && saddr1->ipv4.sin_addr.s_addr == saddr2->ipv4.sin_addr.s_addr;
     #ifdef HAVE_IPV6
      case AF_INET6:
        return saddr1->ipv6.sin6_port == saddr2->ipv6.sin6_port
            && 0 == memcmp(&saddr1->ipv6.sin6_addr, &saddr2->ipv6.sin6_addr,
                           sizeof(struct in6_addr));
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        return 0 == strcmp(saddr1->un.sun_path, saddr2->un.sun_path);
     #endif
      default:
        return 0;
    }
}
#endif


_Safe int sock_addr_is_addr_eq_bits(const sock_addr *_Borrow restrict a, const sock_addr *_Borrow restrict b, int bits) {
    switch (_Unsafe(a->plain.sa_family)) {
      case AF_INET:
      {
        uint32_t nm; /* build netmask */
        if (bits > 32) bits = 32;
        nm = _Unsafe(htonl(~((1u << (32 - (0 != bits ? bits : 32))) - 1)));
        if (_Unsafe(b->plain.sa_family) == AF_INET) {
            return _Unsafe(
              (a->ipv4.sin_addr.s_addr & nm) == (b->ipv4.sin_addr.s_addr & nm));
        }
       #ifdef HAVE_IPV6
        else if (_Unsafe(b->plain.sa_family == AF_INET6
                 && IN6_IS_ADDR_V4MAPPED(&b->ipv6.sin6_addr))) {
          #ifdef s6_addr32
            in_addr_t x = _Unsafe(b->ipv6.sin6_addr.s6_addr32[3]);
          #else
            in_addr_t x;
            _Unsafe { memcpy(&x, b->ipv6.sin6_addr.s6_addr+12, sizeof(in_addr_t)); }
          #endif
            return _Unsafe((a->ipv4.sin_addr.s_addr & nm) == (x & nm));
        }
       #endif
        return 0;
      }
     #ifdef HAVE_IPV6
      case AF_INET6:
        if (bits > 128) bits = 128;
        if (_Unsafe(b->plain.sa_family) == AF_INET6) {
            uint8_t *c = _Unsafe((uint8_t *)&a->ipv6.sin6_addr.s6_addr[0]);
            uint8_t *d = _Unsafe((uint8_t *)&b->ipv6.sin6_addr.s6_addr[0]);
            int match;
            do {
                match = (bits >= 8)
                  ? _Unsafe(*c++ == *d++)
                  : _Unsafe((*c >> (8 - bits)) == (*d >> (8 - bits)));
            } while (match && (bits -= 8) > 0);
            return match;
        }
        else if (_Unsafe(b->plain.sa_family == AF_INET
                 && IN6_IS_ADDR_V4MAPPED(&a->ipv6.sin6_addr))) {
            uint32_t nm = bits < 128
              ? _Unsafe(htonl(~(~0u >> (bits > 96 ? bits - 96 : 0))))
              : ~0u;
          #ifdef s6_addr32
            in_addr_t x = _Unsafe(a->ipv6.sin6_addr.s6_addr32[3]);
          #else
            in_addr_t x;
            _Unsafe { memcpy(&x, a->ipv6.sin6_addr.s6_addr+12, sizeof(in_addr_t)); }
          #endif
            return _Unsafe((x & nm) == (b->ipv4.sin_addr.s_addr & nm));
        }
        return 0;
     #endif
     #ifdef HAVE_SYS_UN_H
     /*case AF_UNIX:*/
     #endif
      default:
        return 0;
    }
}


_Safe void sock_addr_set_port (sock_addr * const _Borrow restrict saddr, const unsigned short port)
{
    switch (_Unsafe(saddr->plain.sa_family)) {
      case AF_INET:
        _Unsafe { saddr->ipv4.sin_port = htons(port); }
        break;
     #ifdef HAVE_IPV6
      case AF_INET6:
        _Unsafe { saddr->ipv6.sin6_port = htons(port); }
        break;
     #endif
     #ifdef HAVE_SYS_UN_H
     /*case AF_UNIX:*/
     #endif
      default:
        break;
    }
}


_Safe int sock_addr_assign (sock_addr * const _Borrow restrict saddr, int family, unsigned short nport, const void * const restrict naddr)
{
    switch (family) {
      case AF_INET:
        _Unsafe {
        memset(&saddr->ipv4, 0, sizeof(struct sockaddr_in));
        saddr->ipv4.sin_family = AF_INET;
        saddr->ipv4.sin_port = nport;
        memcpy(&saddr->ipv4.sin_addr, naddr, 4);
        }
        return 0;
     #ifdef HAVE_IPV6
      case AF_INET6:
        _Unsafe {
        memset(&saddr->ipv6, 0, sizeof(struct sockaddr_in6));
        saddr->ipv6.sin6_family = AF_INET6;
        saddr->ipv6.sin6_port = nport;
        memcpy(&saddr->ipv6.sin6_addr, naddr, 16);
        }
        return 0;
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
      {
        size_t len = _Unsafe(strlen((char *)naddr)) + 1;
        if (len > _Unsafe(sizeof(saddr->un.sun_path))) {
            _Unsafe { errno = ENAMETOOLONG; }
            return -1;
        }
        _Unsafe {
        memset(&saddr->un, 0, sizeof(struct sockaddr_un));
        saddr->un.sun_family = AF_UNIX;
        memcpy(saddr->un.sun_path, naddr, len);
        }
        return 0;
      }
     #endif
      default:
        _Unsafe { errno = EAFNOSUPPORT; }
        return -1;
    }
}


_Safe int sock_addr_inet_pton(sock_addr * const _Borrow restrict saddr,
                        const char * const restrict str,
                        int family, unsigned short port)
{
    switch (family) {
      case AF_INET:
        _Unsafe {
        memset(&saddr->ipv4, 0, sizeof(struct sockaddr_in));
        saddr->ipv4.sin_family  = AF_INET;
        saddr->ipv4.sin_port    = htons(port);
        }
     #ifdef HAVE_IPV6
        return _Unsafe(inet_pton(AF_INET, str, &saddr->ipv4.sin_addr));
     #else
      #if defined(HAVE_INET_ATON) /*(Windows does not provide inet_aton())*/
        return _Unsafe(0 != inet_aton(str, &saddr->ipv4.sin_addr));
      #else
        return _Unsafe((saddr->ipv4.sin_addr.s_addr = inet_addr(str)) != INADDR_NONE);
      #endif
     #endif
     #ifdef HAVE_IPV6
      case AF_INET6:
        _Unsafe {
        memset(&saddr->ipv6, 0, sizeof(struct sockaddr_in6));
        saddr->ipv6.sin6_family = AF_INET6;
        saddr->ipv6.sin6_port   = htons(port);
        }
        return _Unsafe(inet_pton(AF_INET6, str, &saddr->ipv6.sin6_addr));
     #endif
      default:
        _Unsafe { errno = EAFNOSUPPORT; }
        return -1;
    }
}


_Safe const char * sock_addr_inet_ntop(const sock_addr * const _Borrow restrict saddr, char * const restrict buf, socklen_t sz)
{
    switch (_Unsafe(saddr->plain.sa_family)) {
      case AF_INET:
       #if defined(HAVE_INET_PTON) /*(expect inet_ntop if inet_pton)*/
        return _Unsafe(inet_ntop(AF_INET,(const void *)&saddr->ipv4.sin_addr,buf,sz));
       #else /*(inet_ntoa() not thread-safe)*/
        UNUSED(buf);
        UNUSED(sz);
        return _Unsafe(inet_ntoa(saddr->ipv4.sin_addr));
       #endif
     #ifdef HAVE_IPV6
      case AF_INET6:
        return _Unsafe(inet_ntop(AF_INET6,(const void *)&saddr->ipv6.sin6_addr,buf,sz));
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        return _Unsafe(saddr->un.sun_path);
     #endif
      default:
        _Unsafe { errno = EAFNOSUPPORT; }
        return nullptr;
    }
}


_Safe int sock_addr_inet_ntop_copy_buffer(buffer * const _Borrow restrict b, const sock_addr * const _Borrow restrict saddr)
{
    /*(incur cost of extra copy to avoid potential extra memory allocation)*/
    char buf[UNIX_PATH_MAX];
    _Unsafe { __assume_initialized(&buf); } /*(written by sock_addr_inet_ntop)*/
    const char *s = sock_addr_inet_ntop(&_Const *saddr, buf, sizeof(buf));
    if (nullptr == s) return -1; /*(buffer not modified if any error occurs)*/
    buffer_copy_string(&_Mut *b, _Unsafe((const char *_Borrow _Nonnull)&_Const *s));
    return 0;
}


_Safe int sock_addr_inet_ntop_append_buffer(buffer * const _Borrow restrict b, const sock_addr * const _Borrow restrict saddr)
{
    /*(incur cost of extra copy to avoid potential extra memory allocation)*/
    char buf[UNIX_PATH_MAX];
    _Unsafe { __assume_initialized(&buf); } /*(written by sock_addr_inet_ntop)*/
    const char *s = sock_addr_inet_ntop(&_Const *saddr, buf, sizeof(buf));
    if (nullptr == s) return -1; /*(buffer not modified if any error occurs)*/
    buffer_append_string(&_Mut *b, _Unsafe((const char *_Borrow _Nonnull)&_Const *s));
    return 0;
}

_Safe int sock_addr_stringify_append_buffer(buffer * const _Borrow restrict b, const sock_addr * const _Borrow restrict saddr)
{
    switch (_Unsafe(saddr->plain.sa_family)) {
      case AF_INET:
        if (0 != sock_addr_inet_ntop_append_buffer(&_Mut *b, &_Const *saddr)) return -1;
        buffer_append_char(&_Mut *b, ':');
        buffer_append_int(&_Mut *b, _Unsafe(ntohs(saddr->ipv4.sin_port)));
        return 0;
     #ifdef HAVE_IPV6
      case AF_INET6:
        buffer_append_char(&_Mut *b, '[');
        if (0 != sock_addr_inet_ntop_append_buffer(&_Mut *b, &_Const *saddr)) {
          #ifdef __COVERITY__
            force_assert(buffer_clen(&_Const *b) > 0); /*(appended "[")*/
          #endif
            /* coverity[overflow_sink : FALSE] */
            const uint32_t blen = buffer_clen(&_Const *b);
            buffer_truncate(&_Mut *b, blen-1);
            return -1;
        }
        buffer_append_string_len(&_Mut *b, CONST_STR_LEN("]:"));
        buffer_append_int(&_Mut *b, _Unsafe(ntohs(saddr->ipv6.sin6_port)));
        return 0;
     #endif
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        buffer_append_string(&_Mut *b, _Unsafe(saddr->un.sun_path));
        return 0;
     #endif
      default:
        return 0;
    }
}


_Safe int sock_addr_nameinfo_append_buffer(buffer * const _Borrow restrict b, const sock_addr * const _Borrow restrict saddr, log_error_st * const restrict errh)
{
    /*(this routine originates from
     * http-header-glue.c:http_response_redirect_to_directory())*/
    /*(note: name resolution here is *blocking*)*/
    switch (_Unsafe(saddr->plain.sa_family)) {
     #ifndef HAVE_IPV6
      case AF_INET:
      {
        struct hostent *he = _Unsafe(gethostbyaddr((char *)&saddr->ipv4.sin_addr,
                                           sizeof(struct in_addr), AF_INET));
        if (nullptr == he) {
            _Unsafe { log_error(errh, __FILE__, __LINE__,
              "NOTICE: gethostbyaddr failed: %d, using ip-address instead",
              h_errno); }

            sock_addr_inet_ntop_append_buffer(&_Mut *b, &_Const *saddr);
        } else {
            buffer_append_string(&_Mut *b, _Unsafe((const char *_Borrow _Nonnull)&_Const *he->h_name));
        }
        return 0;
      }
     #else /* HAVE_IPV6 */
      case AF_INET:
      {
        char hbuf[256];
        int rc = _Unsafe(getnameinfo((const struct sockaddr *)(&saddr->ipv4),
                             sizeof(saddr->ipv4),
                             hbuf, sizeof(hbuf), NULL, 0, 0));
        _Unsafe { __assume_initialized(&hbuf); } /*(written by getnameinfo)*/
        if (0 != rc) {
            _Unsafe { log_error(errh, __FILE__, __LINE__,
              "NOTICE: getnameinfo failed; using ip-address instead: %s",
              gai_strerror(rc)); }

            sock_addr_inet_ntop_append_buffer(&_Mut *b, &_Const *saddr);
        } else {
            buffer_append_string(&_Mut *b, &_Const hbuf[0]);
        }
        return 0;
      }
      case AF_INET6:
      {
        char hbuf[256];
        int rc = _Unsafe(getnameinfo((const struct sockaddr *)(&saddr->ipv6),
                             sizeof(saddr->ipv6),
                             hbuf, sizeof(hbuf), NULL, 0, 0));
        _Unsafe { __assume_initialized(&hbuf); } /*(written by getnameinfo)*/
        if (0 != rc) {
            _Unsafe { log_error(errh, __FILE__, __LINE__,
              "NOTICE: getnameinfo failed; using ip-address instead: %s",
              gai_strerror(rc)); }

            buffer_append_char(&_Mut *b, '[');
            sock_addr_inet_ntop_append_buffer(&_Mut *b, &_Const *saddr);
            buffer_append_char(&_Mut *b, ']');
        } else {
            buffer_append_string(&_Mut *b, &_Const hbuf[0]);
        }
        return 0;
      }
     #endif
      default:
        _Unsafe { log_error(errh, __FILE__, __LINE__, "ERROR: unsupported address-type"); }
        return -1;
    }
}


_Safe int sock_addr_from_str_hints(sock_addr * const _Borrow restrict saddr, socklen_t * const restrict len, const char * const restrict str, int family, unsigned short port, log_error_st * const restrict errh)
{
    /*(note: name resolution here is *blocking*)*/
    switch(family) {
      case AF_UNSPEC:
        if (0 == _Unsafe(strcmp(str, "localhost"))) {
            /*(special-case "localhost" to IPv4 127.0.0.1)*/
            _Unsafe {
            memset((void *)&saddr->plain, 0, sizeof(struct sockaddr_in));
            saddr->ipv4.sin_family = AF_INET;
            saddr->ipv4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            saddr->ipv4.sin_port = htons(port);
            *len = sizeof(struct sockaddr_in);
            }
            return 1;
        }
       #ifdef HAVE_IPV6
        else {
            struct addrinfo hints, *res;
            int rc;
            _Unsafe {
            memset(&hints, 0, sizeof(hints));
            hints.ai_family   = AF_UNSPEC;
            hints.ai_socktype = SOCK_STREAM;
            hints.ai_protocol = IPPROTO_TCP;
            }

            if (0 != (rc = _Unsafe(getaddrinfo(str, NULL, &hints, &res)))) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "getaddrinfo failed: %s '%s'", gai_strerror(rc), str); }
                return 0;
            }

            _Unsafe {
            memcpy((void *)&saddr->plain, res->ai_addr, res->ai_addrlen);
            freeaddrinfo(res);
            }
            if (AF_INET6 == _Unsafe(saddr->plain.sa_family)) {
                _Unsafe {
                saddr->ipv6.sin6_port = htons(port);
                *len = sizeof(struct sockaddr_in6);
                }
            }
            else { /* AF_INET */
                _Unsafe {
                saddr->ipv4.sin_port = htons(port);
                *len = sizeof(struct sockaddr_in);
                }
            }
            return 1;
        }
       #else
        __attribute_fallthrough__
       #endif
     #ifdef HAVE_IPV6
      case AF_INET6:
        _Unsafe {
        memset((void *)&saddr->plain, 0, sizeof(struct sockaddr_in6));
        saddr->ipv6.sin6_family = AF_INET6;
        }
        if (0 == _Unsafe(strcmp(str, "::"))) {
            _Unsafe { saddr->ipv6.sin6_addr = in6addr_any; }
        }
        else if (0 == _Unsafe(strcmp(str, "::1"))) {
            _Unsafe { saddr->ipv6.sin6_addr = in6addr_loopback; }
        }
        else {
            struct addrinfo hints, *res;
            int rc;

            _Unsafe {
            memset(&hints, 0, sizeof(hints));

            hints.ai_family   = AF_INET6;
            hints.ai_socktype = SOCK_STREAM;
            hints.ai_protocol = IPPROTO_TCP;
            }

            if (0 != (rc = _Unsafe(getaddrinfo(str, NULL, &hints, &res)))) {
                _Unsafe { hints.ai_family = AF_INET; }
                if (
                  #if defined(__GLIBC__) && defined(EAI_ADDRFAMILY)
                    EAI_ADDRFAMILY == rc &&
                  #endif
                    0 == _Unsafe(getaddrinfo(str, NULL, &hints, &res))) {
                    _Unsafe {
                    memcpy((void *)&saddr->plain, res->ai_addr, res->ai_addrlen);
                    saddr->ipv4.sin_family = AF_INET;
                    saddr->ipv4.sin_port = htons(port);
                    *len = sizeof(struct sockaddr_in);
                    /*assert(*len == res->ai_addrlen);*/
                    freeaddrinfo(res);
                    }
                    return 1;
                }

                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "getaddrinfo failed: %s '%s'", gai_strerror(rc), str); }

                return 0;
            }

            _Unsafe {
            memcpy((void *)&saddr->plain, res->ai_addr, res->ai_addrlen);
            freeaddrinfo(res);
            }
        }
        _Unsafe {
        saddr->ipv6.sin6_port = htons(port);
        *len = sizeof(struct sockaddr_in6);
        }
        return 1;
     #endif
      case AF_INET:
        _Unsafe {
        memset((void *)&saddr->plain, 0, sizeof(struct sockaddr_in));
        saddr->ipv4.sin_family = AF_INET;
        }
        if (0 == _Unsafe(strcmp(str, "0.0.0.0"))) {
            _Unsafe { saddr->ipv4.sin_addr.s_addr = htonl(INADDR_ANY); }
        }
        else if (0 == _Unsafe(strcmp(str, "127.0.0.1"))) {
            _Unsafe { saddr->ipv4.sin_addr.s_addr = htonl(INADDR_LOOPBACK); }
        }
        else {
          #ifdef HAVE_INET_PTON
            /*(reuse HAVE_INET_PTON for presence of getaddrinfo())*/
            struct addrinfo hints, *res;
            int rc;
            _Unsafe {
            memset(&hints, 0, sizeof(hints));
            hints.ai_family   = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            hints.ai_protocol = IPPROTO_TCP;
            }

            if (0 != (rc = _Unsafe(getaddrinfo(str, NULL, &hints, &res)))) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "getaddrinfo failed: %s '%s'", gai_strerror(rc), str); }
                return 0;
            }

            _Unsafe {
            memcpy((void *)&saddr->plain, res->ai_addr, res->ai_addrlen);
            freeaddrinfo(res);
            }
          #else
            struct hostent *he = _Unsafe(gethostbyname(str));
            if (nullptr == he) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "gethostbyname failed: %d %s", h_errno, str); }
                return 0;
            }

            if (_Unsafe(he->h_addrtype) != AF_INET) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "addr-type != AF_INET: %d", he->h_addrtype); }
                return 0;
            }

            if (_Unsafe(he->h_length != sizeof(struct in_addr))) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "addr-length != sizeof(in_addr): %d", he->h_length); }
                return 0;
            }

            _Unsafe {
            memcpy(&saddr->ipv4.sin_addr.s_addr,
                   he->h_addr_list[0], he->h_length);
            }
          #endif
        }
        _Unsafe {
        saddr->ipv4.sin_port = htons(port);
        *len = sizeof(struct sockaddr_in);
        }
        return 1;
     #ifdef HAVE_SYS_UN_H
      case AF_UNIX:
        _Unsafe {
        memset((void *)&saddr->plain, 0, sizeof(struct sockaddr_un));
        saddr->un.sun_family = AF_UNIX;
        }
        {
            size_t hostlen = _Unsafe(strlen(str)) + 1;
            if (hostlen > _Unsafe(sizeof(saddr->un.sun_path))) {
                _Unsafe { log_error(errh, __FILE__, __LINE__,
                  "unix socket filename too long: %s", str); }
                /*errno = ENAMETOOLONG;*/
                return 0;
            }
            _Unsafe {
            memcpy(saddr->un.sun_path, str, hostlen);
          #if defined(SUN_LEN)
            *len = SUN_LEN(&saddr->un)+1;
          #else
            *len = offsetof(struct sockaddr_un, sun_path) + hostlen;
          #endif
            }
        }
        return 1;
     #else
      case AF_UNIX:
        _Unsafe { log_error(errh, __FILE__, __LINE__,
          "unix domain sockets are not supported."); }
        return 0;
     #endif
      default:
        _Unsafe { log_error(errh, __FILE__, __LINE__,
          "address family unsupported: %d", family); }
        /*errno = EAFNOSUPPORT;*/
        return 0;
    }
}


_Safe int sock_addr_from_str_numeric(sock_addr * const _Borrow restrict saddr, const char * const restrict str, log_error_st * const restrict errh)
{
    /*(note: does not handle port if getaddrinfo() is not available)*/
    /*(note: getaddrinfo() is stricter than inet_aton() in what is accepted)*/
    /*(this routine originates from mod_extforward.c:ipstr_to_sockaddr()*/
  #ifdef HAVE_IPV6
    struct addrinfo hints, *addrlist = nullptr;
    int result;

    /**
      * quoting $ man getaddrinfo
      *
      * NOTES
      *  AI_ADDRCONFIG, AI_ALL, and AI_V4MAPPED are available since glibc 2.3.3.
      *  AI_NUMERICSERV is available since glibc 2.3.4.
      */
   #ifndef AI_NUMERICSERV
   #define AI_NUMERICSERV 0
   #endif
    _Unsafe {
    memset(&hints, 0, sizeof(hints));
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;

    errno = 0;
    result = getaddrinfo(str, NULL, &hints, &addrlist);
    }

    if (result != 0) {
        _Unsafe { log_perror(errh, __FILE__, __LINE__,
          "could not parse ip address %s because %s",
          str, gai_strerror(result)); }
        return result;
    } else if (_Unsafe(addrlist == NULL)) {
        _Unsafe { log_error(errh, __FILE__, __LINE__,
          "Problem in parsing ip address %s:"
          "succeeded, but no information returned", str); }
        return -1;
    } else switch (_Unsafe(addrlist->ai_family)) {
    case AF_INET:
        _Unsafe { memcpy(&saddr->ipv4, addrlist->ai_addr, sizeof(saddr->ipv4)); }
        break;
    case AF_INET6:
        _Unsafe { memcpy(&saddr->ipv6, addrlist->ai_addr, sizeof(saddr->ipv6)); }
        break;
    default:
        _Unsafe { log_error(errh, __FILE__, __LINE__,
          "Problem in parsing ip address %s:"
          "succeeded, but unknown family", str); }
        result = -1;
        break;
    }

    _Unsafe { freeaddrinfo(addrlist); }
    return (0 == result);
  #else
    UNUSED(errh);
    _Unsafe { saddr->ipv4.sin_addr.s_addr = inet_addr(str); }
    _Unsafe { saddr->plain.sa_family = AF_INET; }
    return _Unsafe(saddr->ipv4.sin_addr.s_addr != 0xFFFFFFFF);
  #endif
}


#if 0 /* unused */
int sock_addr_from_buffer_hints_numeric(sock_addr * const restrict saddr, socklen_t * const restrict len, const buffer * const restrict b, int family, unsigned short port, log_error_st * const restrict errh)
{
    /*(this routine originates from mod_fastcgi.c and mod_scgi.c)*/
    if (!b || buffer_is_blank(b)) {
        /*(preserve existing behavior (for now))*/
        /*(would be better if initialized default when reading config)*/
        memset(&saddr->ipv4, 0, sizeof(struct sockaddr_in));
        saddr->ipv4.sin_family = AF_INET;
        saddr->ipv4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        saddr->ipv4.sin_port = htons(port);
        *len = sizeof(struct sockaddr_in);
        return 1;
    }
    else if (1 == sock_addr_inet_pton(saddr, b->ptr, family, port)) {
        *len = (family == AF_INET)
          ? sizeof(struct sockaddr_in)   /* family == AF_INET */
         #ifdef HAVE_IPV6
          : sizeof(struct sockaddr_in6); /* family == AF_INET6 */
         #else
          : 0; /*(should not happen; sock_addr_inet_pton() would not succeed)*/
         #endif
        return 1;
    }
  #if defined(HAVE_IPV6) && defined(HAVE_INET_PTON)
    else if (family == AF_INET6) {
        log_error(errh, __FILE__, __LINE__,
          "invalid IPv6 address literal: %s", b->ptr);
        return 0;
    }
  #endif
  #ifndef HAVE_INET_PTON /*(preserve existing behavior (for now))*/
    else {
        struct hostent *he = gethostbyname(b->ptr);
        if (NULL == he) {
            log_error(errh, __FILE__, __LINE__,
              "gethostbyname failed: %d %s", h_errno, b->ptr);
            return 0;
        }

        if (he->h_addrtype != AF_INET) {
            log_error(errh, __FILE__, __LINE__,
              "addr-type != AF_INET: %d", he->h_addrtype);
            return 0;
        }

        if (he->h_length != sizeof(struct in_addr)) {
            log_error(errh, __FILE__, __LINE__,
              "addr-length != sizeof(in_addr): %d", he->h_length);
            return 0;
        }

        memset(&saddr->ipv4, 0, sizeof(struct sockaddr_in));
        memcpy(&saddr->ipv4.sin_addr.s_addr, he->h_addr_list[0], he->h_length);
        saddr->ipv4.sin_family = AF_INET;
        saddr->ipv4.sin_port = htons(port);
        *len = sizeof(struct sockaddr_in);
    }
  #else
    UNUSED(errh);
  #endif

    return 0;
}
#endif
