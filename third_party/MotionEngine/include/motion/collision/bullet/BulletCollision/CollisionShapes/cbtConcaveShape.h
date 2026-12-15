#ifndef BT_CONCAVE_SHAPE_H
#define BT_CONCAVE_SHAPE_H

#include "cbtCollisionShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"  // for the types
#include "cbtTriangleCallback.h"

/// PHY_ScalarType enumerates possible scalar types.
/// See the cbtStridingMeshInterface or cbtHeightfieldTerrainShape for its use
typedef enum PHY_ScalarType
{
	PHY_FLOAT,
	PHY_DOUBLE,
	PHY_INTEGER,
	PHY_SHORT,
	PHY_FIXEDPOINT88,
	PHY_UCHAR
} PHY_ScalarType;

///The cbtConcaveShape class provides an interface for non-moving (static) concave shapes.
///It has been implemented by the cbtStaticPlaneShape, cbtBvhTriangleMeshShape and cbtHeightfieldTerrainShape.
ATTRIBUTE_ALIGNED16(class)
cbtConcaveShape : public cbtCollisionShape
{
protected:
	cbtScalar m_collisionMargin;

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtConcaveShape();

	virtual ~cbtConcaveShape();

	virtual void processAllTriangles(cbtTriangleCallback * callback, const cbtVector3& aabbMin, const cbtVector3& aabbMax) const = 0;

	virtual cbtScalar getMargin() const
	{
		return m_collisionMargin;
	}
	virtual void setMargin(cbtScalar collisionMargin)
	{
		m_collisionMargin = collisionMargin;
	}
};

#endif  //BT_CONCAVE_SHAPE_H
