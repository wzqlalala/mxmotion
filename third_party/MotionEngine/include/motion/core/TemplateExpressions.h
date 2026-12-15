#ifndef MOTION_TEMPLATEEXPRESSION_H
#define MOTION_TEMPLATEEXPRESSION_H


#include "motion/core/ApiCE.h"


namespace motion {


/// Macro to exploit SFINAE in templates. This builds a compile-time function detector.
/// The detector can be used to conditionally use specialized templates, depending on the
/// fact that the T class has amember function or not. Use ::value to check the result, 0 or 1.
/// Works also if T is not a class, ex. double, int, float; if so, obviously evaluates to 0.
/// When using MOTION_CREATE_MEMBER_DETECTOR(foo) a detector MotionDetect_foo is generated.
/// Example:
///
///       MOTION_CREATE_MEMBER_DETECTOR(DoSomething)
///
///       // this is used if T has a 'DoSomething()' member function...
///       template<class T, typename enable_if< MotionDetect_DoSomething<T>::value, T>::type* = nullptr >
///       void myfunct     (T val) {
///          val.DoSomething();
///       }
///       // this is used otherwise:
///       template<class T, typename enable_if< !MotionDetect_DoSomething<T>::value, T>::type* = nullptr >
///       void myfunct     (T val) {
///          ...
///       }
///
/// then call as myfunct(myvalue);


#define MOTION_CREATE_MEMBER_DETECTOR(X)                                                \
template <typename T, typename Enable = void>                                       \
class MotionDetect_##X;                                                                 \
template<typename T>                                                                \
class MotionDetect_##X <T, typename std::enable_if<std::is_class<T>::value>::type> {    \
    struct Fallback { int X; };                                                     \
    struct Derived : T, Fallback { };                                               \
                                                                                    \
    template<typename U, U> struct Check;                                           \
                                                                                    \
    typedef char ArrayOfOne[1];                                                     \
    typedef char ArrayOfTwo[2];                                                     \
                                                                                    \
    template<typename U> static ArrayOfOne & func(Check<int Fallback::*, &U::X> *); \
    template<typename U> static ArrayOfTwo & func(...);                             \
  public:                                                                           \
    typedef MotionDetect_##X type;                                                      \
    enum { value = sizeof(func<Derived>(0)) == 2 };                                 \
};                                                                                  \
template<typename T>                                                                \
class MotionDetect_##X <T, typename std::enable_if<!std::is_class<T>::value>::type> {   \
  public:                                                                           \
    typedef MotionDetect_##X type;                                                      \
    enum { value = 0 };                                                             \
}; 


template<bool B, class T = void>
struct enable_if {};
 
template<class T>
struct enable_if<true, T> { typedef T type; };

}  // end namespace motion

#endif
