#ifndef BT_GEOMETRY_UTIL_H
#define BT_GEOMETRY_UTIL_H

#include "cbtVector3.h"
#include "cbtAlignedObjectArray.h"

///The cbtGeometryUtil helper class provides a few methods to convert between plane equations and vertices.
class cbtGeometryUtil
{
public:
	static void getPlaneEquationsFromVertices(cbtAlignedObjectArray<cbtVector3>& vertices, cbtAlignedObjectArray<cbtVector3>& planeEquationsOut);

	static void getVerticesFromPlaneEquations(const cbtAlignedObjectArray<cbtVector3>& planeEquations, cbtAlignedObjectArray<cbtVector3>& verticesOut);

	static bool isInside(const cbtAlignedObjectArray<cbtVector3>& vertices, const cbtVector3& planeNormal, cbtScalar margin);

	static bool isPointInsidePlanes(const cbtAlignedObjectArray<cbtVector3>& planeEquations, const cbtVector3& point, cbtScalar margin);

	static bool areVerticesBehindPlane(const cbtVector3& planeNormal, const cbtAlignedObjectArray<cbtVector3>& vertices, cbtScalar margin);
};

#endif  //BT_GEOMETRY_UTIL_H
