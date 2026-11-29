#ifndef BT_GJP_EPA_PENETRATION_DEPTH_H
#define BT_GJP_EPA_PENETRATION_DEPTH_H

#include "cbtConvexPenetrationDepthSolver.h"

///EpaPenetrationDepthSolver uses the Expanding Polytope Algorithm to
///calculate the penetration depth between two convex shapes.
class cbtGjkEpaPenetrationDepthSolver : public cbtConvexPenetrationDepthSolver
{
public:
	cbtGjkEpaPenetrationDepthSolver()
	{
	}

	bool calcPenDepth(cbtSimplexSolverInterface& simplexSolver,
					  const cbtConvexShape* pConvexA, const cbtConvexShape* pConvexB,
					  const cbtTransform& transformA, const cbtTransform& transformB,
					  cbtVector3& v, cbtVector3& wWitnessOnA, cbtVector3& wWitnessOnB,
					  class cbtIDebugDraw* debugDraw);

private:
};

#endif  // BT_GJP_EPA_PENETRATION_DEPTH_H
