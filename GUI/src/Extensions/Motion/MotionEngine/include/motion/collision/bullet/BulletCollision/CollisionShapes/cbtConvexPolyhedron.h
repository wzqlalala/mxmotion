#ifndef _BT_POLYHEDRAL_FEATURES_H
#define _BT_POLYHEDRAL_FEATURES_H

#include "LinearMath/cbtTransform.h"
#include "LinearMath/cbtAlignedObjectArray.h"

#define TEST_INTERNAL_OBJECTS 1

struct cbtFace
{
	cbtAlignedObjectArray<int> m_indices;
	//	cbtAlignedObjectArray<int>	m_connectedFaces;
	cbtScalar m_plane[4];
};

ATTRIBUTE_ALIGNED16(class)
cbtConvexPolyhedron
{
public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	cbtConvexPolyhedron();
	virtual ~cbtConvexPolyhedron();

	cbtAlignedObjectArray<cbtVector3> m_vertices;
	cbtAlignedObjectArray<cbtFace> m_faces;
	cbtAlignedObjectArray<cbtVector3> m_uniqueEdges;

	cbtVector3 m_localCenter;
	cbtVector3 m_extents;
	cbtScalar m_radius;
	cbtVector3 mC;
	cbtVector3 mE;

	void initialize();
	void initialize2();
	bool testContainment() const;

	void project(const cbtTransform& trans, const cbtVector3& dir, cbtScalar& minProj, cbtScalar& maxProj, cbtVector3& witnesPtMin, cbtVector3& witnesPtMax) const;
};

#endif  //_BT_POLYHEDRAL_FEATURES_H
