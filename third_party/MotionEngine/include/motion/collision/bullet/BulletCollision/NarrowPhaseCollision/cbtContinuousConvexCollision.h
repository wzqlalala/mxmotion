#ifndef BT_CONTINUOUS_COLLISION_CONVEX_CAST_H
#define BT_CONTINUOUS_COLLISION_CONVEX_CAST_H

#include "cbtConvexCast.h"
#include "cbtSimplexSolverInterface.h"
class cbtConvexPenetrationDepthSolver;
class cbtConvexShape;
class cbtStaticPlaneShape;

/// cbtContinuousConvexCollision implements angular and linear time of impact for convex objects.
/// Based on Brian Mirtich's Conservative Advancement idea (PhD thesis).
/// Algorithm operates in worldspace, in order to keep in between motion globally consistent.
/// It uses GJK at the moment. Future improvement would use minkowski sum / supporting vertex, merging innerloops
class cbtContinuousConvexCollision : public cbtConvexCast
{
	cbtSimplexSolverInterface* m_simplexSolver;
	cbtConvexPenetrationDepthSolver* m_penetrationDepthSolver;
	const cbtConvexShape* m_convexA;
	//second object is either a convex or a plane (code sharing)
	const cbtConvexShape* m_convexB1;
	const cbtStaticPlaneShape* m_planeShape;

	void computeClosestPoints(const cbtTransform& transA, const cbtTransform& transB, struct cbtPointCollector& pointCollector);

public:
	cbtContinuousConvexCollision(const cbtConvexShape* shapeA, const cbtConvexShape* shapeB, cbtSimplexSolverInterface* simplexSolver, cbtConvexPenetrationDepthSolver* penetrationDepthSolver);

	cbtContinuousConvexCollision(const cbtConvexShape* shapeA, const cbtStaticPlaneShape* plane);

	virtual bool calcTimeOfImpact(
		const cbtTransform& fromA,
		const cbtTransform& toA,
		const cbtTransform& fromB,
		const cbtTransform& toB,
		CastResult& result);
};

#endif  //BT_CONTINUOUS_COLLISION_CONVEX_CAST_H
