#ifndef MOTION_PLATFORM_H
#define MOTION_PLATFORM_H

// Functionality for API import/export symbols, in a platform independent way.
// When building the DLL, use the MotionApiEXPORT macro. When using the DLL, use the MotionApiIMPORT macro.

#if ((defined _WIN32) || (defined(__MINGW32__) || defined(__CYGWIN__))) && defined(_DLL)
#if !defined(MOTION_DLL) && !defined(CH_STATIC)
#define MOTION_DLL
#endif
#endif

#if ((defined _WIN32) || (defined(__MINGW32__) || defined(__CYGWIN__))) && defined(MOTION_DLL)
#define MotionApiEXPORT __declspec(dllexport)
#define MotionApiIMPORT __declspec(dllimport)
#else
#define MotionApiEXPORT
#define MotionApiIMPORT
#endif

// Define a MOTION_DEPRECATED macro which generates a warning at compile time.
// Usage:
//   For typedef:         typedef MOTION_DEPRECATED int test1;
//   For classes/structs: class MOTION_DEPRECATED test2 { ... };
//   For methods:         class test3 { MOTION_DEPRECATED virtual void foo() {} };
//   For functions:       template<class T> MOTION_DEPRECATED void test4() {}
//
// When building the Motion libraries, define MOTION_IGNORE_DEPRECATED to stop issuing these warnings.

#if defined(MOTION_IGNORE_DEPRECATED)
#define MOTION_DEPRECATED(msg)
#else
#if __cplusplus >= 201402L
#define MOTION_DEPRECATED(msg) [[deprecated(msg)]]
#elif defined(__GNUC__)
#define MOTION_DEPRECATED(msg) __attribute__((deprecated(msg)))
#elif defined(_MSC_VER)
#define MOTION_DEPRECATED(msg) __declspec(deprecated(msg))
#else
#define MOTION_DEPRECATED(msg)
#endif
#endif

#endif
