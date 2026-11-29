#ifndef BT_GJK_CONVEX_CAST_H
#define BT_GJK_CONVEX_CAST_H

#include "BulletCollision/CollisionShapes/cbtCollisionMargin.h"

#include "LinearMath/cbtVector3.h"
#include "cbtConvexCast.h"
class cbtConvexShape;
class cbtMinkowskiSumShape;
#include "cbtSimplexSolverInterface.h"

///GjkConvexCast performs a raycast on a convex object using support mapping.
class cbtGjkConvexCast : public cbtConvexCast
{
	cbtSimplexSolverInterface* m_simplexSolver;
	const cbtConvexShape* m_convexA;
	const cbtConvexShape* m_convexB;

public:
	cbtGjkConvexCast(const cbtConvexShape* convexA, const cbtConvexShape* convexB, cbtSimplexSolverInterface* simplexSolver);

	/// cast a convex against another convex object
	virtual bool calcTimeOfImpact(
		const cbtTransform& fromA,
		const cbtTransform& toA,
		const cbtTransform& fromB,
		const cbtTransform& toB,
		CastResult& result);
};

#endif  //BT_GJK_CONVEX_CAST_H
