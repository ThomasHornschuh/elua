/*
 * eLua's build-local diagnostic policy for the pinned PicoTCP-NG checkout.
 *
 * This file is force-included only by config/picotcp.lua's upstream Make
 * invocation. It must not be included by eLua sources or non-simulator builds.
 */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wcalloc-transposed-args"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wcast-align"
#endif
