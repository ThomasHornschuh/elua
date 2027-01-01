// Newlib stubs implementation

#ifdef ELUA_SIMULATOR
#define _GNU_SOURCE
#endif

#include <reent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include "devman.h"
#include "ioctl.h"
#include "platform.h"
#include "platform_conf.h"
#include "genstd.h"
#include "utils.h"
#include "salloc.h"
#include "shell.h"
#include "elua_stdio.h"

// Picolibc has no Newlib _reent ABI.  The compatibility header supplies the
// small context used by eLua's device-manager callbacks.
#if defined( ELUA_PICOLIBC ) || defined( ELUA_SIMULATOR )
struct _reent elua_reent;
#endif

#ifdef ELUA_PICOLIBC
/* Picolibc leaves the three standard stream objects to the platform. */
FILE *elua_picolibc_stdin __asm__( "stdin" );
FILE *elua_picolibc_stdout __asm__( "stdout" );
FILE *elua_picolibc_stderr __asm__( "stderr" );

void elua_picolibc_stdio_init( void )
{
  elua_picolibc_stdin = fdopen( DM_STDIN_NUM, "r" );
  elua_picolibc_stdout = fdopen( DM_STDOUT_NUM, "w" );
  elua_picolibc_stderr = fdopen( DM_STDERR_NUM, "w" );
  if( elua_picolibc_stderr )
    setbuf( elua_picolibc_stderr, NULL );
}
#endif

#ifdef USE_MULTIPLE_ALLOCATOR
#include "dlmalloc.h"
#else
#include <malloc.h>
#endif

int open( const char *name, int flags, ... );
int _kill( int pid, int sig );
pid_t _getpid( void );

// Utility function: look in the device manager table and find the index
// for the given name. Returns an index into the device structure, -1 if error.
// Also returns a pointer to the actual file name (without the device part)
static int find_dm_entry( const char* name, char **pactname )
{
  int i;
  const DM_INSTANCE_DATA* pinst;
  const char* preal;
  char tempname[ DM_MAX_DEV_NAME + 1 ];
  
  // Sanity check for name
  if( name == NULL || *name == '\0' || *name != '/' )
    return -1;
    
  // Find device name
  preal = strchr( name + 1, '/' );
  if( preal == NULL )
  {
    // This shortcut allows to register the "/" filesystem and use it like "/file.ext"
    strcpy( tempname, "/" );
    preal = name;
  }
  else
  {
    if( ( preal - name > DM_MAX_DEV_NAME ) || ( preal - name == 1 ) ) // name too short/too long
      return -1;
    memcpy( tempname, name, preal - name );
    tempname[ preal - name ] = '\0';
  }
    
  // Find device
  for( i = 0; i < dm_get_num_devices(); i ++ )
  {
    pinst = dm_get_instance_at( i );
    if( !strcasecmp( tempname, pinst->name ) )
      break;
  }
  if( i == dm_get_num_devices() )
    return -1;
    
  // Find the actual first char of the name
  preal ++;
  if( *preal == '\0' )
    return -1;
  *pactname = ( char * )preal;
  return i;  
}

// *****************************************************************************
// _open_r
int _open_r( struct _reent *r, const char *name, int flags, int mode )
{
  char* actname;
  int res, devid;
  const DM_INSTANCE_DATA *pinst;
 
  // Look for device, return error if not found or if function not implemented
  if( ( devid = find_dm_entry( name, &actname ) ) == -1 )
  {
    DM_ERRNO(r) = ENODEV;
    return -1; 
  }
  pinst = dm_get_instance_at( devid );
  if( pinst->pdev->p_open_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1;   
  }
  
  // Device found, call its function
  if( ( res = pinst->pdev->p_open_r( r, actname, flags, mode, pinst->pdata ) ) < 0 )
    return res;
  return DM_MAKE_DESC( devid, res );
}

int open( const char *name, int flags, ... )
{
  return _open_r( _REENT, name, flags, 0 );
}

// *****************************************************************************
// _close_r
int _close_r( struct _reent *r, int file )
{
  const DM_INSTANCE_DATA* pinst;
  
  // Find device, check close function
  pinst = dm_get_instance_at( DM_GET_DEVID( file ) );
  if( pinst->pdev->p_close_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1; 
  }
  
  // And call the close function
  return pinst->pdev->p_close_r( r, DM_GET_FD( file ), pinst->pdata );
}

int close( int file )
{
  return _close_r( _REENT, file );
}

// *****************************************************************************
// _fstat_r (not implemented)
int _fstat_r( struct _reent *r, int file, struct stat *st )
{
  if( ( file >= DM_STDIN_NUM ) && ( file <= DM_STDERR_NUM ) )
  {
    st->st_mode = S_IFCHR;
    return 0;
  }
  DM_ERRNO(r) = ENOSYS;
  return -1;
}

// *****************************************************************************
// _lseek_r
off_t _lseek_r( struct _reent *r, int file, off_t off, int whence )
{
  const DM_INSTANCE_DATA* pinst;
  
  // Find device, check close function
  pinst = dm_get_instance_at( DM_GET_DEVID( file ) );
  if( pinst->pdev->p_lseek_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1; 
  }
  
  // And call the close function
  return pinst->pdev->p_lseek_r( r, DM_GET_FD( file ), off, whence, pinst->pdata );
}

#ifdef ELUA_PICOLIBC
off_t lseek( int file, off_t off, int whence )
{
  return _lseek_r( _REENT, file, off, whence );
}
#endif

// *****************************************************************************
// _read_r 
_ssize_t _read_r( struct _reent *r, int file, void *ptr, size_t len )
{
  const DM_INSTANCE_DATA* pinst;
  
  // Find device, check read function
  pinst = dm_get_instance_at( DM_GET_DEVID( file ) );
  if( pinst->pdev->p_read_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1; 
  }
  
  // And call the read function
  return pinst->pdev->p_read_r( r, DM_GET_FD( file ), ptr, len, pinst->pdata );
}

_ssize_t read( int file, void *ptr, size_t len )
{
  return _read_r( _REENT, file, ptr, len );
}

// *****************************************************************************
// _write_r 
_ssize_t _write_r( struct _reent *r, int file, const void *ptr, size_t len )
{
  const DM_INSTANCE_DATA *pinst;
  
  // Find device, check write function
  pinst = dm_get_instance_at( DM_GET_DEVID( file ) );
  if( pinst->pdev->p_write_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1; 
  }
  
  // And call the write function
  return pinst->pdev->p_write_r( r, DM_GET_FD( file ), ptr, len, pinst->pdata );
}

_ssize_t write( int file, const void *ptr, size_t len )
{
  return _write_r( _REENT, file, ptr, len );
}

// ****************************************************************************
// _mkdir_r
int _mkdir_r( struct _reent *r, const char *path, mkdir_mode_t mode )
{
  char* actname;
  int devid;
  const DM_INSTANCE_DATA *pinst;

  // Look for device, return error if not found or if function not implemented
  if( ( devid = find_dm_entry( path, &actname ) ) == -1 )
  {
    DM_ERRNO(r) = ENODEV;
    return -1;
  }
  pinst = dm_get_instance_at( devid );
  if( pinst->pdev->p_mkdir_r == NULL )
  {
    DM_ERRNO(r) = EPERM;
    return -1;
  }

  // Device found, call its function
  return pinst->pdev->p_mkdir_r( r, actname - 1, mode, pinst->pdata );
}

int mkdir( const char *path, mode_t mode )
{
  return _mkdir_r( _REENT, path, mode );
}

// ****************************************************************************
// _unlink_r
int _unlink_r( struct _reent *r, const char *fname )
{
  char* actname;
  int devid;
  const DM_INSTANCE_DATA *pinst;

  // Look for device, return error if not found or if function not implemented
  if( ( devid = find_dm_entry( fname, &actname ) ) == -1 )
  {
    DM_ERRNO(r) = ENODEV;
    return -1;
  }
  pinst = dm_get_instance_at( devid );
  if( pinst->pdev->p_unlink_r == NULL )
  {
    DM_ERRNO(r) = ENOSYS;
    return -1;
  }

  // Device found, call its function
  return pinst->pdev->p_unlink_r( r, actname, pinst->pdata );
}

int unlink( const char *path )
{
  return _unlink_r( _REENT, path );
}

// ****************************************************************************
// rmdir

int rmdir( const char *path )
{  
  char* actname;
  int devid;
  const DM_INSTANCE_DATA *pinst;

  // Look for device, return error if not found or if function not implemented
  if( ( devid = find_dm_entry( path, &actname ) ) == -1 )
  {
    DM_ERRNO(_REENT) = ENODEV;
    return -1;
  }
  pinst = dm_get_instance_at( devid );
  if( pinst->pdev->p_rmdir_r == NULL )
  {
    DM_ERRNO(_REENT) = ENOSYS;
    return -1;
  }

  // Device found, call its function
  return pinst->pdev->p_rmdir_r( _REENT, actname, pinst->pdata );
}

// ****************************************************************************
// rename

int _rename_r( struct _reent *r, const char *oldname, const char *newname )
{  
  char *actname_old, *actname_new;
  int devid_old, devid_new;
  const DM_INSTANCE_DATA *pinst;

  // Look for device, return error if not found or if function not implemented
  if( ( devid_old = find_dm_entry( oldname, &actname_old ) ) == -1 )
  {
    DM_ERRNO(r) = ENODEV;
    return -1;
  }
  if( ( devid_new = find_dm_entry( newname, &actname_new ) ) == -1 )
  {
    DM_ERRNO(r) = ENODEV;
    return -1;
  }
  if( devid_old == devid_new )
  {
    pinst = dm_get_instance_at( devid_old );
    if( pinst->pdev->p_rename_r == NULL )
    {
      DM_ERRNO(r) = EPERM;
      return -1;
    }

    // Device found, call its function
    return pinst->pdev->p_rename_r( r, actname_old, actname_new, pinst->pdata );
  }
  // Cannot rename between different devices (EXDEV)
  DM_ERRNO(r) = EXDEV;
  return -1;
}

// ****************************************************************************
// Miscellaneous functions

int _isatty_r( struct _reent* r, int fd )
{
  return 1;
}

#ifndef WIN32

int isatty( int fd )
{
  return 1;
}
#include <sys/types.h>
#include <unistd.h>

pid_t _getpid( void )
{
  return 0;
}

// For some very strange reason, the next function is required by the i386 platform...
pid_t getpid( void )
{
  return 0;
}

#include <sys/times.h>
clock_t _times_r( struct _reent* r, struct tms *buf )
{
  return 0;
}

int _link_r( struct _reent *r, const char *c1, const char *c2 )
{
  DM_ERRNO(r) = ENOSYS;
  return -1;
}

#include <sys/time.h>
int _gettimeofday_r( struct _reent *r, struct timeval *tv, void *tz )
{
  DM_ERRNO(r) = ENOSYS;
  return -1;  
}

#ifdef ELUA_PICOLIBC
clock_t times( struct tms *buf )
{
  return _times_r( _REENT, buf );
}

int gettimeofday( struct timeval *tv, void *tz )
{
  return _gettimeofday_r( _REENT, tv, tz );
}

int rename( const char *oldname, const char *newname )
{
  return _rename_r( _REENT, oldname, newname );
}
#endif

#include <stdlib.h>
void _exit( int status )
{
  while( 1 );
}

int _kill( int pid, int sig )
{
  return -1;
}
int kill( int pid, int sig )
{
  return -1;
}

#endif

// If LUA_NUMBER_INTEGRAL is defined, "redirect" printf/scanf calls to their 
// integer counterparts
#ifdef LUA_NUMBER_INTEGRAL
int _vfprintf_r( struct _reent *r, FILE *stream, const char *format, va_list ap )
{
  return _vfiprintf_r( r, stream, format, ap );
}

extern int _svfiprintf_r( struct _reent *r, FILE *stream, const char *format, va_list ap );
int _svfprintf_r( struct _reent *r, FILE *stream, const char *format, va_list ap )
{
  return _svfiprintf_r( r, stream, format, ap );
}

extern int __svfiscanf_r(struct _reent *,FILE *, const char *,va_list);
int __svfscanf_r( struct _reent *r, FILE *stream, const char *format, va_list ap )
{
  return __svfiscanf_r( r, stream, format, ap );
}

extern int __ssvfiscanf_r(struct _reent *,FILE *, const char *,va_list);
int __ssvfscanf_r( struct _reent *r, FILE *stream, const char *format, va_list ap )
{
  return __ssvfiscanf_r( r, stream, format, ap );
}

#endif // #ifdef LUA_NUMBER_INTEGRAL

// ****************************************************************************
// Allocator support

// _sbrk_r (newlib) / elua_sbrk (multiple)
static char *heap_ptr; 
static int mem_index;

#ifdef USE_MULTIPLE_ALLOCATOR
void* elua_sbrk( ptrdiff_t incr )
#else
void* _sbrk_r( struct _reent* r, ptrdiff_t incr )
#endif
{
  void* ptr;
      
  // If increment is negative, return -1
  if( incr < 0 )
    return ( void* )-1;
    
  // Otherwise ask the platform about our memory space (if needed)
  // We do this for all our memory spaces
  while( 1 )
  {
    if( heap_ptr == NULL )  
    {
      if( ( heap_ptr = ( char* )platform_get_first_free_ram( mem_index ) ) == NULL )
      {
        ptr = ( void* )-1;
        break;
      }
    }
      
    // Do we have space in the current memory space?
    if( heap_ptr + incr > ( char* )platform_get_last_free_ram( mem_index )  ) 
    {
      // We don't, so try the next memory space
      heap_ptr = NULL;
      mem_index ++;
    }
    else
    {
      // Memory found in the current space
      ptr = heap_ptr;
      heap_ptr += incr;
      break;
    }
  }  

  return ptr;
} 

#ifdef ELUA_PICOLIBC
// Picolibc requests the non-reentrant syscall entry point.  Keep the memory
// allocation policy in one place and delegate to eLua's existing allocator.
void* _sbrk( ptrdiff_t incr )
{
  return _sbrk_r( _REENT, incr );
}
#endif

// mallinfo()
struct mallinfo mallinfo( void )
{
#ifdef USE_MULTIPLE_ALLOCATOR
  return dlmallinfo();
#elif defined( ELUA_PICOLIBC ) || defined( ELUA_SIMULATOR )
  // Picolibc and the host libc have no Newlib _mallinfo_r(). eLua only uses
  // this as optional diagnostic information, so report an empty value.
  struct mallinfo info = { 0 };
  return info;
#else
  return _mallinfo_r( _REENT );
#endif
} 

#if defined( USE_MULTIPLE_ALLOCATOR ) || defined( USE_SIMPLE_ALLOCATOR )
// Redirect all allocator calls to our dlmalloc/salloc 

#ifdef USE_MULTIPLE_ALLOCATOR
#define CNAME( func ) dl##func
#else
#define CNAME( func ) s##func
#endif

void* _malloc_r( struct _reent* r, size_t size )
{
  void *res = CNAME( malloc )( size );
#ifdef MEM_ERROR_CALLBACK
  if ( res == NULL )
    MEM_ERROR_CALLBACK( size );
#endif
  return res;
}

void* _calloc_r( struct _reent* r, size_t nelem, size_t elem_size )
{
  void *res = CNAME( calloc )( nelem, elem_size );
#ifdef MEM_ERROR_CALLBACK
  if ( res == NULL )
    MEM_ERROR_CALLBACK( nelem * elem_size );
#endif
  return res;
}

void _free_r( struct _reent* r, void* ptr )
{
  CNAME( free )( ptr );
}

void* _realloc_r( struct _reent* r, void* ptr, size_t size )
{
  void *res = CNAME( realloc )( ptr, size );
#ifdef MEM_ERROR_CALLBACK
  if ( res == NULL && size > 0 )
    MEM_ERROR_CALLBACK( size );
#endif
  return res;
}

#endif // #ifdef USE_MULTIPLE_ALLOCATOR

// *****************************************************************************
// eLua stubs (not Newlib specific)

#if !defined( BUILD_CON_GENERIC ) && !defined( BUILD_CON_TCP )

// Set send/recv functions
void std_set_send_func( p_std_send_char pfunc )
{
}

void std_set_get_func( p_std_get_char pfunc )
{
}

const DM_DEVICE* std_get_desc( void )
{
  return NULL;
}

#endif // #if !defined( BUILD_CON_GENERIC ) && !defined( BUILD_CON_TCP )

#ifdef ELUA_SIMULATOR
typedef struct
{
  int fd;
} ELUA_STDIO_COOKIE;

// Match elua_fopen's routing for Lua file operations. A rename must
// stay on the same filesystem, including at the host/device boundary.
int elua_remove( const char* name )
{
  char* path;
  if( find_dm_entry( name, &path ) < 0 )
    return remove( name );
  return _unlink_r( _REENT, name );
}

int elua_rename( const char* from, const char* to )
{
  char* path;
  int source = find_dm_entry( from, &path );
  int destination = find_dm_entry( to, &path );

  if( source != destination )
  {
    errno = EXDEV;
    return -1;
  }
  if( source < 0 )
    return rename( from, to );
  return _rename_r( _REENT, from, to );
}

static int elua_stdio_mode_flags( const char* mode )
{
  int flags;

  switch( mode[ 0 ] )
  {
    case 'r': flags = O_RDONLY; break;
    case 'w': flags = O_WRONLY | O_CREAT | O_TRUNC; break;
    case 'a': flags = O_WRONLY | O_CREAT | O_APPEND; break;
    default: return -1;
  }
  if( strchr( mode, '+' ) )
    flags = ( flags & ~O_ACCMODE ) | O_RDWR;
  return flags;
}

static ssize_t elua_stdio_read( void* data, char* buffer, size_t size )
{
  ELUA_STDIO_COOKIE* cookie = ( ELUA_STDIO_COOKIE* )data;
  return _read_r( _REENT, cookie->fd, buffer, size );
}

static ssize_t elua_stdio_write( void* data, const char* buffer, size_t size )
{
  ELUA_STDIO_COOKIE* cookie = ( ELUA_STDIO_COOKIE* )data;
  return _write_r( _REENT, cookie->fd, buffer, size );
}

static int elua_stdio_seek( void* data, off64_t* offset, int whence )
{
  ELUA_STDIO_COOKIE* cookie = ( ELUA_STDIO_COOKIE* )data;
  off_t result = _lseek_r( _REENT, cookie->fd, *offset, whence );

  if( result == -1 )
    return -1;
  *offset = result;
  return 0;
}

static int elua_stdio_close( void* data )
{
  ELUA_STDIO_COOKIE* cookie = ( ELUA_STDIO_COOKIE* )data;
  int result = _close_r( _REENT, cookie->fd );

  free( cookie );
  return result;
}

FILE* elua_fopen( const char* name, const char* mode )
{
  char* actname;
  int flags, fd;
  FILE* stream;
  ELUA_STDIO_COOKIE* cookie;
  cookie_io_functions_t io =
  {
    elua_stdio_read,
    elua_stdio_write,
    elua_stdio_seek,
    elua_stdio_close
  };

  if( find_dm_entry( name, &actname ) < 0 )
    return fopen( name, mode );
  if( ( flags = elua_stdio_mode_flags( mode ) ) < 0 )
  {
    errno = EINVAL;
    return NULL;
  }
  if( ( fd = _open_r( _REENT, name, flags, 0 ) ) < 0 )
    return NULL;
  if( ( cookie = malloc( sizeof( ELUA_STDIO_COOKIE ) ) ) == NULL )
  {
    _close_r( _REENT, fd );
    errno = ENOMEM;
    return NULL;
  }
  cookie->fd = fd;
  stream = fopencookie( cookie, mode, io );
  if( stream == NULL )
  {
    int error = errno;
    elua_stdio_close( cookie );
    errno = error;
    return NULL;
  }
  return stream;
}

FILE* elua_freopen( const char* name, const char* mode, FILE* stream )
{
  char* actname;

  if( find_dm_entry( name, &actname ) < 0 )
    return freopen( name, mode, stream );
  fclose( stream );
  return elua_fopen( name, mode );
}
#else
FILE* elua_fopen( const char* name, const char* mode )
{
  return fopen( name, mode );
}

FILE* elua_freopen( const char* name, const char* mode, FILE* stream )
{
  return freopen( name, mode, stream );
}
#endif // ELUA_SIMULATOR

// ****************************************************************************
// memcpy is broken on AVR32's Newlib, so implement a simple version here
// same goes for strcmp apparently
#ifdef FORAVR32
void* memcpy( void *dst, const void* src, size_t len )
{
  char *pdest = ( char* )dst;
  const char* psrc = ( const char* )src;
  
  while( len )
  {
    *pdest ++ = *psrc ++;
    len --;
  }
  return dst;
}

int strcmp(const char *s1, const char *s2)
{
  while( *s1 == *s2++ ) 
  {
    if( *s1++ == '\0' )
      return 0;
  }
  if( *s1 == '\0' ) 
    return -1;
  if( *--s2 == '\0' ) 
    return 1;
  return ( unsigned char )*s1 - ( unsigned char )*s2;
}

#endif // #ifdef FORAVR32
