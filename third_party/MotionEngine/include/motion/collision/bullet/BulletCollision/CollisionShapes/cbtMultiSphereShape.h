#ifndef BT_MULTI_SPHERE_MINKOWSKI_H
#define BT_MULTI_SPHERE_MINKOWSKI_H

#include "cbtConvexInternalShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"  // for the types
#include "LinearMath/cbtAlignedObjectArray.h"
#include "LinearMath/cbtAabbUtil2.h"

///The cbtMultiSphereShape represents the convex hull of a collection of spheres. You can create special capsules or other smooth volumes.
///It is possible to animate the spheres for deformation, but call 'recalcLocalAabb' after changing any sphere position/radius
ATTRIBUTE_ALIGNED16(class)
cbtMultiSphereShape : public cbtConvexInternalAabbCachingShape
{
	cbtAlignedObjectArray<cbtVector3> m_localPositionArray;
	cbtAlignedObjectArray<cbtScalar> m_radiArray;

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtMultiSphereShape(const cbtVector3* positions, const cbtScalar* radi, int numSpheres);

	///CollisionShape Interface
	virtual void calculateLocalInertia(cbtScalar mass, cbtVector3 & inertia) const;

	/// cbtConvexShape Interface
	virtual cbtVector3 localGetSupportingVertexWithoutMargin(const cbtVector3& vec) const;

	virtual void batchedUnitVectorGetSupportingVertexWithoutMargin(const cbtVector3* vectors, cbtVector3* supportVerticesOut, int numVectors) const;

	int getSphereCount() const
	{
		return m_localPositionArray.size();
	}

	const cbtVector3& getSpherePosition(int index) const
	{
		return m_localPositionArray[index];
	}

	cbtScalar getSphereRadius(int index) const
	{
		return m_radiArray[index];
	}

	virtual const char* getName() const
	{
		return "MultiSphere";
	}

	virtual int calculateSerializeBufferSize() const;

	///fills the dataBuffer and returns the struct name (and 0 on failure)
	virtual const char* serialize(void* dataBuffer, cbtSerializer* serializer) const;
};

struct cbtPositionAndRadius
{
	cbtVector3FloatData m_pos;
	float m_radius;
};

// clang-format off

struct	cbtMultiSphereShapeData
{
	cbtConvexInternalShapeData	m_convexInternalShapeData;

	cbtPositionAndRadius	*m_localPositionArrayPtr;
	int				m_localPositionArraySize;
	char	m_padding[4];
};

// clang-format on

SIMD_FORCE_INLINE int cbtMultiSphereShape::calculateSerializeBufferSize() const
{
	return sizeof(cbtMultiSphereShapeData);
}

#endif  //BT_MULTI_SPHERE_MINKOWSKI_H
