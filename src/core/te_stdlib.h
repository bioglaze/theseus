#pragma once

// TODO: Replace includes with own implementation of memcpy and malloc.
#include <string.h>
#include <stdlib.h>

#if _WIN32
#define teAssert( c ) do { if (!(c)) __debugbreak(); } while ( 0 )
#else
#define teAssert( c ) do { if (!(c)) __builtin_trap(); } while ( 0 )
#endif

#if _DEBUG
#define VK_CHECK( x ) do { VkResult res = (x); teAssert( res == VK_SUCCESS ); } while( 0 )
#else
#define VK_CHECK( x ) x
#endif

#ifndef TE_ALLOCA
#if defined( __APPLE__ ) || defined( __GLIBC__ )
#include <alloca.h>
#elif defined( _WIN32 )
#include <malloc.h>
#ifndef alloca
#define alloca _alloca
#endif // alloca
#else
#include <stdlib.h>
#endif // _WIN32
#define TE_ALLOCA alloca
#endif // TE_ALLOCA

void tePrint( const char* format, ... );

static inline int teStrcmp( const char* s1, const char* s2 )
{
    while (*s1 && (*s1 == *s2))
    {
        s1++;
        s2++;
    }

    return *(const unsigned char*)s1 - *(const unsigned char*)s2;
}

static inline unsigned teStrlen( const char* str )
{
    unsigned len = 0;

    while (str[ len ] != 0)
    {
        ++len;
    }

    return len;
}

static inline const char* teStrstr( const char* s1, const char* s2 )
{
    if (!*s2)
    {
        return s1;
    }

    for (; *s1; ++s1)
    {
        const char* a = s1;
        const char* b = s2;

        while (*a && *a == *b)
        {
            ++a;
            ++b;
        }

        if (!*b)
        {
            return s1;
        }

        if (!*a)
        {
            break;
        }
    }

    return nullptr;
}

static inline void teMemcpy( void* dst, const void* src, size_t size )
{
    char* x = (char*)dst;
    const char* y = (const char*)src;
    teAssert( !((x <= y && x + size > y) || (y <= x && y + size > x)) ); // overlap test

    memcpy( dst, src, size );
}

static inline void teZero( char* dst, size_t size )
{
    for (size_t i = 0; i < size; ++i)
    {
        dst[ i ] = 0;
    }
}

static inline void* teMalloc( size_t bytes )
{
    teAssert( bytes > 0 );

    return malloc( bytes );
}

static inline void teFree( void* ptr )
{
    free( ptr );
}
