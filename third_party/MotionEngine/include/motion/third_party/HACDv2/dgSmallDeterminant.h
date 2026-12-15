#ifndef __dgSMALLDETERMINANT__
#define __dgSMALLDETERMINANT__

#include "dgTypes.h"

class dgGoogol;
hacd::HaF64 Determinant2x2 (const hacd::HaF64 matrix[2][2], hacd::HaF64* const error);
hacd::HaF64 Determinant3x3 (const hacd::HaF64 matrix[3][3], hacd::HaF64* const error);
hacd::HaF64 Determinant4x4 (const hacd::HaF64 matrix[4][4], hacd::HaF64* const error);


dgGoogol Determinant2x2 (const dgGoogol matrix[2][2]);
dgGoogol Determinant3x3 (const dgGoogol matrix[3][3]);
dgGoogol Determinant4x4 (const dgGoogol matrix[4][4]);

#endif
