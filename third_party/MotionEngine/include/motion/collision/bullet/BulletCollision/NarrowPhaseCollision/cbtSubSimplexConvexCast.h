#ifndef BT_SUBSIMPLEX_CONVEX_CAST_H
#define BT_SUBSIMPLEX_CONVEX_CAST_H

#include "cbtConvexCast.h"
#include "cbtSimplexSolverInterface.h"
class cbtConvexShape;

/// cbtSubsimplexConvexCast implements Gino van den Bergens' paper
///"Ray Casting against bteral Convex Objects with Application to Continuous Collision Detection"
/// GJK based Ray Cast, optimized version
/// Objects should not start in overlap, otherwise results are not defined.
class cbtSubsimplexConvexCast : public cbtConvexCast
{
	cbtSimplexSolverInterface* m_simplexSolver;
	const cbtConvexShape* m_convexA;
	const cbtConvexShape* m_convexB;

public:
	cbtSubsimplexConvexCast(const cbtConvexShape* shapeA, const cbtConvexShape* shapeB, cbtSimplexSolverInterface* simplexSolver);

	//virtual ~cbtSubsimplexConvexCast();
	///SimsimplexConvexCast calculateTimeOfImpact calculates the time of impact+normal for the linear cast (sweep) between two moving objects.
	///Precondition is that objects should not penetration/overlap at the start from the interval. Overlap can be tested using cbtGjkPairDetector.
	virtual bool calcTimeOfImpact(
		const cbtTransform& fromA,
		const cbtTransform& toA,
		const cbtTransform& fromB,
		const cbtTransform& toB,
		CastResult& result);
};

#endif  //BT_SUBSIMPLEX_CONVEX_CAST_H
