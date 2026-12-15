#ifndef BT_CONVEX_POINT_CLOUD_SHAPE_H
#define BT_CONVEX_POINT_CLOUD_SHAPE_H

#include "cbtPolyhedralConvexShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"  // for the types
#include "LinearMath/cbtAlignedObjectArray.h"

///The cbtConvexPointCloudShape implements an implicit convex hull of an array of vertices.
ATTRIBUTE_ALIGNED16(class)
cbtConvexPointCloudShape : public cbtPolyhedralConvexAabbCachingShape
{
	cbtVector3* m_unscaledPoints;
	int m_numPoints;

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtConvexPointCloudShape()
	{
		m_localScaling.setValue(1.f, 1.f, 1.f);
		m_shapeType = CONVEX_POINT_CLOUD_SHAPE_PROXYTYPE;
		m_unscaledPoints = 0;
		m_numPoints = 0;
	}

	cbtConvexPointCloudShape(cbtVector3 * points, int numPoints, const cbtVector3& localScaling, bool computeAabb = true)
	{
		m_localScaling = localScaling;
		m_shapeType = CONVEX_POINT_CLOUD_SHAPE_PROXYTYPE;
		m_unscaledPoints = points;
		m_numPoints = numPoints;

		if (computeAabb)
			recalcLocalAabb();
	}

	void setPoints(cbtVector3 * points, int numPoints, bool computeAabb = true, const cbtVector3& localScaling = cbtVector3(1.f, 1.f, 1.f))
	{
		m_unscaledPoints = points;
		m_numPoints = numPoints;
		m_localScaling = localScaling;

		if (computeAabb)
			recalcLocalAabb();
	}

	SIMD_FORCE_INLINE cbtVector3* getUnscaledPoints()
	{
		return m_unscaledPoints;
	}

	SIMD_FORCE_INLINE const cbtVector3* getUnscaledPoints() const
	{
		return m_unscaledPoints;
	}

	SIMD_FORCE_INLINE int getNumPoints() const
	{
		return m_numPoints;
	}

	SIMD_FORCE_INLINE cbtVector3 getScaledPoint(int index) const
	{
		return m_unscaledPoints[index] * m_localScaling;
	}

#ifndef __SPU__
	virtual cbtVector3 localGetSupportingVertex(const cbtVector3& vec) const;
	virtual cbtVector3 localGetSupportingVertexWithoutMargin(const cbtVector3& vec) const;
	virtual void batchedUnitVectorGetSupportingVertexWithoutMargin(const cbtVector3* vectors, cbtVector3* supportVerticesOut, int numVectors) const;
#endif

	//debugging
	virtual const char* getName() const { return "ConvexPointCloud"; }

	virtual int getNumVertices() const;
	virtual int getNumEdges() const;
	virtual void getEdge(int i, cbtVector3& pa, cbtVector3& pb) const;
	virtual void getVertex(int i, cbtVector3& vtx) const;
	virtual int getNumPlanes() const;
	virtual void getPlane(cbtVector3 & planeNormal, cbtVector3 & planeSupport, int i) const;
	virtual bool isInside(const cbtVector3& pt, cbtScalar tolerance) const;

	///in case we receive negative scaling
	virtual void setLocalScaling(const cbtVector3& scaling);
};

#endif  //BT_CONVEX_POINT_CLOUD_SHAPE_H
