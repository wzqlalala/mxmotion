#ifndef BT_CONVEX_PENETRATION_DEPTH_H
#define BT_CONVEX_PENETRATION_DEPTH_H

class cbtVector3;
#include "cbtSimplexSolverInterface.h"
class cbtConvexShape;
class cbtTransform;

///ConvexPenetrationDepthSolver provides an interface for penetration depth calculation.
class cbtConvexPenetrationDepthSolver
{
public:
	virtual ~cbtConvexPenetrationDepthSolver(){};
	virtual bool calcPenDepth(cbtSimplexSolverInterface& simplexSolver,
							  const cbtConvexShape* convexA, const cbtConvexShape* convexB,
							  const cbtTransform& transA, const cbtTransform& transB,
							  cbtVector3& v, cbtVector3& pa, cbtVector3& pb,
							  class cbtIDebugDraw* debugDraw) = 0;
};
#endif  //BT_CONVEX_PENETRATION_DEPTH_H
