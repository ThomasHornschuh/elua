#ifndef ELUA_REENT_COMPAT_H
#define ELUA_REENT_COMPAT_H

#if defined( ELUA_PICOLIBC ) || defined( ELUA_SIMULATOR )
#include <errno.h>

#ifdef ELUA_SIMULATOR
#include <sys/types.h>
typedef ssize_t _ssize_t;
typedef off_t _off_t;
#endif

// Keep the callback ABI on platforms without Newlib. Both glibc and
// Picolibc report errors through the C library's own errno.
struct _reent {
  int _errno;
};

extern struct _reent elua_reent;

#define _REENT (&elua_reent)
#define DM_ERRNO(r) errno

#else
#include_next <reent.h>
#define DM_ERRNO(r) ((r)->_errno)
#endif

#endif
