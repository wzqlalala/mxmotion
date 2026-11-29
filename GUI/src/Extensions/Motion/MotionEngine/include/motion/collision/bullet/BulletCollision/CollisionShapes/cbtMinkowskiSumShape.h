#ifndef BT_MINKOWSKI_SUM_SHAPE_H
#define BT_MINKOWSKI_SUM_SHAPE_H

#include "cbtConvexInternalShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"  // for the types

/// The cbtMinkowskiSumShape is only for advanced users. This shape represents implicit based minkowski sum of two convex implicit shapes.
ATTRIBUTE_ALIGNED16(class)
cbtMinkowskiSumShape : public cbtConvexInternalShape
{
	cbtTransform m_transA;
	cbtTransform m_transB;
	const cbtConvexShape* m_shapeA;
	const cbtConvexShape* m_shapeB;

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtMinkowskiSumShape(const cbtConvexShape* shapeA, const cbtConvexShape* shapeB);

	virtual cbtVector3 localGetSupportingVertexWithoutMargin(const cbtVector3& vec) const;

	virtual void batchedUnitVectorGetSupportingVertexWithoutMargin(const cbtVector3* vectors, cbtVector3* supportVerticesOut, int numVectors) const;

	virtual void calculateLocalInertia(cbtScalar mass, cbtVector3 & inertia) const;

	void setTransformA(const cbtTransform& transA) { m_transA = transA; }
	void setTransformB(const cbtTransform& transB) { m_transB = transB; }

	const cbtTransform& getTransformA() const { return m_transA; }
	const cbtTransform& GetTransformB() const { return m_transB; }

	virtual cbtScalar getMargin() const;

	const cbtConvexShape* getShapeA() const { return m_shapeA; }
	const cbtConvexShape* getShapeB() const { return m_shapeB; }

	virtual const char* getName() const
	{
		return "MinkowskiSum";
	}
};

#endif  //BT_MINKOWSKI_SUM_SHAPE_H
