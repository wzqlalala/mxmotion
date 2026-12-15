#ifndef BT_UNIFORM_SCALING_SHAPE_H
#define BT_UNIFORM_SCALING_SHAPE_H

#include "cbtConvexShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"  // for the types

///The cbtUniformScalingShape allows to re-use uniform scaled instances of cbtConvexShape in a memory efficient way.
///Istead of using cbtUniformScalingShape, it is better to use the non-uniform setLocalScaling method on convex shapes that implement it.
ATTRIBUTE_ALIGNED16(class)
cbtUniformScalingShape : public cbtConvexShape
{
	cbtConvexShape* m_childConvexShape;

	cbtScalar m_uniformScalingFactor;

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtUniformScalingShape(cbtConvexShape * convexChildShape, cbtScalar uniformScalingFactor);

	virtual ~cbtUniformScalingShape();

	virtual cbtVector3 localGetSupportingVertexWithoutMargin(const cbtVector3& vec) const;

	virtual cbtVector3 localGetSupportingVertex(const cbtVector3& vec) const;

	virtual void batchedUnitVectorGetSupportingVertexWithoutMargin(const cbtVector3* vectors, cbtVector3* supportVerticesOut, int numVectors) const;

	virtual void calculateLocalInertia(cbtScalar mass, cbtVector3 & inertia) const;

	cbtScalar getUniformScalingFactor() const
	{
		return m_uniformScalingFactor;
	}

	cbtConvexShape* getChildShape()
	{
		return m_childConvexShape;
	}

	const cbtConvexShape* getChildShape() const
	{
		return m_childConvexShape;
	}

	virtual const char* getName() const
	{
		return "UniformScalingShape";
	}

	///////////////////////////

	///getAabb's default implementation is brute force, expected derived classes to implement a fast dedicated version
	void getAabb(const cbtTransform& t, cbtVector3& aabbMin, cbtVector3& aabbMax) const;

	virtual void getAabbSlow(const cbtTransform& t, cbtVector3& aabbMin, cbtVector3& aabbMax) const;

	virtual void setLocalScaling(const cbtVector3& scaling);
	virtual const cbtVector3& getLocalScaling() const;

	virtual void setMargin(cbtScalar margin);
	virtual cbtScalar getMargin() const;

	virtual int getNumPreferredPenetrationDirections() const;

	virtual void getPreferredPenetrationDirection(int index, cbtVector3& penetrationVector) const;
};

#endif  //BT_UNIFORM_SCALING_SHAPE_H
