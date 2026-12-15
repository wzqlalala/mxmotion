#ifndef BT_TRIANGLE_CALLBACK_H
#define BT_TRIANGLE_CALLBACK_H

#include "LinearMath/cbtVector3.h"

///The cbtTriangleCallback provides a callback for each overlapping triangle when calling processAllTriangles.
///This callback is called by processAllTriangles for all cbtConcaveShape derived class, such as  cbtBvhTriangleMeshShape, cbtStaticPlaneShape and cbtHeightfieldTerrainShape.
class cbtTriangleCallback
{
public:
	virtual ~cbtTriangleCallback();
	virtual void processTriangle(cbtVector3* triangle, int partId, int triangleIndex) = 0;
};

class cbtInternalTriangleIndexCallback
{
public:
	virtual ~cbtInternalTriangleIndexCallback();
	virtual void internalProcessTriangleIndex(cbtVector3* triangle, int partId, int triangleIndex) = 0;
};

#endif  //BT_TRIANGLE_CALLBACK_H
