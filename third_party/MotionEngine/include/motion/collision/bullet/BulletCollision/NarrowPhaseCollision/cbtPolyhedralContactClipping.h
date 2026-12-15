#ifndef BT_POLYHEDRAL_CONTACT_CLIPPING_H
#define BT_POLYHEDRAL_CONTACT_CLIPPING_H

#include "LinearMath/cbtAlignedObjectArray.h"
#include "LinearMath/cbtTransform.h"
#include "cbtDiscreteCollisionDetectorInterface.h"

class cbtConvexPolyhedron;

typedef cbtAlignedObjectArray<cbtVector3> cbtVertexArray;

// Clips a face to the back of a plane
struct cbtPolyhedralContactClipping
{
	static void clipHullAgainstHull(const cbtVector3& separatingNormal1, const cbtConvexPolyhedron& hullA, const cbtConvexPolyhedron& hullB, const cbtTransform& transA, const cbtTransform& transB, const cbtScalar minDist, cbtScalar maxDist, cbtVertexArray& worldVertsB1, cbtVertexArray& worldVertsB2, cbtDiscreteCollisionDetectorInterface::Result& resultOut);

	static void clipFaceAgainstHull(const cbtVector3& separatingNormal, const cbtConvexPolyhedron& hullA, const cbtTransform& transA, cbtVertexArray& worldVertsB1, cbtVertexArray& worldVertsB2, const cbtScalar minDist, cbtScalar maxDist, cbtDiscreteCollisionDetectorInterface::Result& resultOut);

	static bool findSeparatingAxis(const cbtConvexPolyhedron& hullA, const cbtConvexPolyhedron& hullB, const cbtTransform& transA, const cbtTransform& transB, cbtVector3& sep, cbtDiscreteCollisionDetectorInterface::Result& resultOut);

	///the clipFace method is used internally
	static void clipFace(const cbtVertexArray& pVtxIn, cbtVertexArray& ppVtxOut, const cbtVector3& planeNormalWS, cbtScalar planeEqWS);
};

#endif  // BT_POLYHEDRAL_CONTACT_CLIPPING_H
