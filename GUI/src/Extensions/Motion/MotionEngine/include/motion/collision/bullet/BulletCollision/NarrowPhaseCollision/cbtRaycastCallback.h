#ifndef BT_RAYCAST_TRI_CALLBACK_H
#define BT_RAYCAST_TRI_CALLBACK_H

#include "BulletCollision/CollisionShapes/cbtTriangleCallback.h"
#include "LinearMath/cbtTransform.h"
struct cbtBroadphaseProxy;
class cbtConvexShape;

class cbtTriangleRaycastCallback : public cbtTriangleCallback
{
public:
	//input
	cbtVector3 m_from;
	cbtVector3 m_to;

	//@BP Mod - allow backface filtering and unflipped normals
	enum EFlags
	{
		kF_None = 0,
		kF_FilterBackfaces = 1 << 0,
		kF_KeepUnflippedNormal = 1 << 1,             // Prevents returned face normal getting flipped when a ray hits a back-facing triangle
													 ///SubSimplexConvexCastRaytest is the default, even if kF_None is set.
		kF_UseSubSimplexConvexCastRaytest = 1 << 2,  // Uses an approximate but faster ray versus convex intersection algorithm
		kF_UseGjkConvexCastRaytest = 1 << 3,
		kF_Terminator = 0xFFFFFFFF
	};
	unsigned int m_flags;

	cbtScalar m_hitFraction;

	cbtTriangleRaycastCallback(const cbtVector3& from, const cbtVector3& to, unsigned int flags = 0);

	virtual void processTriangle(cbtVector3* triangle, int partId, int triangleIndex);

	virtual cbtScalar reportHit(const cbtVector3& hitNormalLocal, cbtScalar hitFraction, int partId, int triangleIndex) = 0;
};

class cbtTriangleConvexcastCallback : public cbtTriangleCallback
{
public:
	const cbtConvexShape* m_convexShape;
	cbtTransform m_convexShapeFrom;
	cbtTransform m_convexShapeTo;
	cbtTransform m_triangleToWorld;
	cbtScalar m_hitFraction;
	cbtScalar m_triangleCollisionMargin;
	cbtScalar m_allowedPenetration;

	cbtTriangleConvexcastCallback(const cbtConvexShape* convexShape, const cbtTransform& convexShapeFrom, const cbtTransform& convexShapeTo, const cbtTransform& triangleToWorld, const cbtScalar triangleCollisionMargin);

	virtual void processTriangle(cbtVector3* triangle, int partId, int triangleIndex);

	virtual cbtScalar reportHit(const cbtVector3& hitNormalLocal, const cbtVector3& hitPointLocal, cbtScalar hitFraction, int partId, int triangleIndex) = 0;
};

#endif  //BT_RAYCAST_TRI_CALLBACK_H
