#ifndef BT_EMPTY_SHAPE_H
#define BT_EMPTY_SHAPE_H

#include "cbtConcaveShape.h"

#include "LinearMath/cbtVector3.h"
#include "LinearMath/cbtTransform.h"
#include "LinearMath/cbtMatrix3x3.h"
#include "cbtCollisionMargin.h"

/// The cbtEmptyShape is a 碰撞形状 without actual collision detection shape, so most users should ignore this class.
/// It can be replaced by another shape during runtime, but the inertia tensor should be recomputed.
ATTRIBUTE_ALIGNED16(class)
cbtEmptyShape : public cbtConcaveShape
{
public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtEmptyShape();

	virtual ~cbtEmptyShape();

	///getAabb's default implementation is brute force, expected derived classes to implement a fast dedicated version
	void getAabb(const cbtTransform& t, cbtVector3& aabbMin, cbtVector3& aabbMax) const;

	virtual void setLocalScaling(const cbtVector3& scaling)
	{
		m_localScaling = scaling;
	}
	virtual const cbtVector3& getLocalScaling() const
	{
		return m_localScaling;
	}

	virtual void calculateLocalInertia(cbtScalar mass, cbtVector3 & inertia) const;

	virtual const char* getName() const
	{
		return "Empty";
	}

	virtual void processAllTriangles(cbtTriangleCallback*, const cbtVector3&, const cbtVector3&) const
	{
	}

protected:
	cbtVector3 m_localScaling;
};

#endif  //BT_EMPTY_SHAPE_H
