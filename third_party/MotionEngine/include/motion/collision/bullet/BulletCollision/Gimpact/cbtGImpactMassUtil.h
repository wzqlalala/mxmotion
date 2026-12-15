#ifndef GIMPACT_MASS_UTIL_H
#define GIMPACT_MASS_UTIL_H

#include "LinearMath/cbtTransform.h"

SIMD_FORCE_INLINE cbtVector3 gim_inertia_add_transformed(
	const cbtVector3& source_inertia, const cbtVector3& added_inertia, const cbtTransform& transform)
{
	cbtMatrix3x3 rotatedTensor = transform.getBasis().scaled(added_inertia) * transform.getBasis().transpose();

	cbtScalar x2 = transform.getOrigin()[0];
	x2 *= x2;
	cbtScalar y2 = transform.getOrigin()[1];
	y2 *= y2;
	cbtScalar z2 = transform.getOrigin()[2];
	z2 *= z2;

	cbtScalar ix = rotatedTensor[0][0] * (y2 + z2);
	cbtScalar iy = rotatedTensor[1][1] * (x2 + z2);
	cbtScalar iz = rotatedTensor[2][2] * (x2 + y2);

	return cbtVector3(source_inertia[0] + ix, source_inertia[1] + iy, source_inertia[2] + iz);
}

SIMD_FORCE_INLINE cbtVector3 gim_get_point_inertia(const cbtVector3& point, cbtScalar mass)
{
	cbtScalar x2 = point[0] * point[0];
	cbtScalar y2 = point[1] * point[1];
	cbtScalar z2 = point[2] * point[2];
	return cbtVector3(mass * (y2 + z2), mass * (x2 + z2), mass * (x2 + y2));
}

#endif  //GIMPACT_MESH_SHAPE_H
