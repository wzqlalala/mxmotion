#ifndef BT_GEN_MINMAX_H
#define BT_GEN_MINMAX_H

#include "cbtScalar.h"

template <class T>
SIMD_FORCE_INLINE const T& cbtMin(const T& a, const T& b)
{
	return a < b ? a : b;
}

template <class T>
SIMD_FORCE_INLINE const T& cbtMax(const T& a, const T& b)
{
	return a > b ? a : b;
}

template <class T>
SIMD_FORCE_INLINE const T& cbtClamped(const T& a, const T& lb, const T& ub)
{
	return a < lb ? lb : (ub < a ? ub : a);
}

template <class T>
SIMD_FORCE_INLINE void cbtSetMin(T& a, const T& b)
{
	if (b < a)
	{
		a = b;
	}
}

template <class T>
SIMD_FORCE_INLINE void cbtSetMax(T& a, const T& b)
{
	if (a < b)
	{
		a = b;
	}
}

template <class T>
SIMD_FORCE_INLINE void cbtClamp(T& a, const T& lb, const T& ub)
{
	if (a < lb)
	{
		a = lb;
	}
	else if (ub < a)
	{
		a = ub;
	}
}

// ***MOTION***
template <class T>
SIMD_FORCE_INLINE int cbtSign(const T& a) {
    return (T(0) < a) - (a < T(0));
}

#endif  //BT_GEN_MINMAX_H
