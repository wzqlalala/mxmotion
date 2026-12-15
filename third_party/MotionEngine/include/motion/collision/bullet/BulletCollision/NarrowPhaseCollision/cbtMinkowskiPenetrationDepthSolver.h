#ifndef BT_MINKOWSKI_PENETRATION_DEPTH_SOLVER_H
#define BT_MINKOWSKI_PENETRATION_DEPTH_SOLVER_H

#include "cbtConvexPenetrationDepthSolver.h"

///MinkowskiPenetrationDepthSolver implements bruteforce penetration depth estimation.
///Implementation is based on sampling the depth using support mapping, and using GJK step to get the witness points.
class cbtMinkowskiPenetrationDepthSolver : public cbtConvexPenetrationDepthSolver
{
protected:
	static cbtVector3* getPenetrationDirections();

public:
	virtual bool calcPenDepth(cbtSimplexSolverInterface& simplexSolver,
							  const cbtConvexShape* convexA, const cbtConvexShape* convexB,
							  const cbtTransform& transA, const cbtTransform& transB,
							  cbtVector3& v, cbtVector3& pa, cbtVector3& pb,
							  class cbtIDebugDraw* debugDraw);
};

#endif  //BT_MINKOWSKI_PENETRATION_DEPTH_SOLVER_H
