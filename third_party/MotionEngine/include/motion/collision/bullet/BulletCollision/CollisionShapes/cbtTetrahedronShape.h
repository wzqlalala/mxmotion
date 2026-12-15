#ifndef BT_SIMPLEX_1TO4_SHAPE
#define BT_SIMPLEX_1TO4_SHAPE

#include "cbtPolyhedralConvexShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"

///The cbtBU_Simplex1to4 implements tetrahedron, triangle, line, vertex 碰撞形状s. In most cases it is better to use cbtConvexHullShape instead.
ATTRIBUTE_ALIGNED16(class)
cbtBU_Simplex1to4 : public cbtPolyhedralConvexAabbCachingShape
{
protected:
	int m_numVertices;
	cbtVector3 m_vertices[4];

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtBU_Simplex1to4();

	cbtBU_Simplex1to4(const cbtVector3& pt0);
	cbtBU_Simplex1to4(const cbtVector3& pt0, const cbtVector3& pt1);
	cbtBU_Simplex1to4(const cbtVector3& pt0, const cbtVector3& pt1, const cbtVector3& pt2);
	cbtBU_Simplex1to4(const cbtVector3& pt0, const cbtVector3& pt1, const cbtVector3& pt2, const cbtVector3& pt3);

	void reset()
	{
		m_numVertices = 0;
	}

	virtual void getAabb(const cbtTransform& t, cbtVector3& aabbMin, cbtVector3& aabbMax) const;

	void addVertex(const cbtVector3& pt);

	//PolyhedralConvexShape interface

	virtual int getNumVertices() const;

	virtual int getNumEdges() const;

	virtual void getEdge(int i, cbtVector3& pa, cbtVector3& pb) const;

	virtual void getVertex(int i, cbtVector3& vtx) const;

	virtual int getNumPlanes() const;

	virtual void getPlane(cbtVector3 & planeNormal, cbtVector3 & planeSupport, int i) const;

	virtual int getIndex(int i) const;

	virtual bool isInside(const cbtVector3& pt, cbtScalar tolerance) const;

	///getName is for debugging
	virtual const char* getName() const { return "cbtBU_Simplex1to4"; }
};

#endif  //BT_SIMPLEX_1TO4_SHAPE
