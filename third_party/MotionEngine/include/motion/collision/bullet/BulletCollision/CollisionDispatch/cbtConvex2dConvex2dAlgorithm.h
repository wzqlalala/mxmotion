#ifndef BT_CONVEX_2D_CONVEX_2D_ALGORITHM_H
#define BT_CONVEX_2D_CONVEX_2D_ALGORITHM_H

#include "BulletCollision/CollisionDispatch/cbtActivatingCollisionAlgorithm.h"
#include "BulletCollision/NarrowPhaseCollision/cbtGjkPairDetector.h"
#include "BulletCollision/NarrowPhaseCollision/cbtPersistentManifold.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"
#include "BulletCollision/NarrowPhaseCollision/cbtVoronoiSimplexSolver.h"
#include "BulletCollision/CollisionDispatch/cbtCollisionCreateFunc.h"
#include "BulletCollision/CollisionDispatch/cbtCollisionDispatcher.h"
#include "LinearMath/cbtTransformUtil.h"  //for cbtConvexSeparatingDistanceUtil

class cbtConvexPenetrationDepthSolver;

///The convex2dConvex2dAlgorithm collision algorithm support 2d 碰撞检测 for cbtConvex2dShape
///Currently it requires the cbtMinkowskiPenetrationDepthSolver, it has support for 2d penetration depth computation
class cbtConvex2dConvex2dAlgorithm : public cbtActivatingCollisionAlgorithm
{
	cbtSimplexSolverInterface* m_simplexSolver;
	cbtConvexPenetrationDepthSolver* m_pdSolver;

	bool m_ownManifold;
	cbtPersistentManifold* m_manifoldPtr;
	bool m_lowLevelOfDetail;

public:
	cbtConvex2dConvex2dAlgorithm(cbtPersistentManifold* mf, const cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, cbtSimplexSolverInterface* simplexSolver, cbtConvexPenetrationDepthSolver* pdSolver, int numPerturbationIterations, int minimumPointsPerturbationThreshold);

	virtual ~cbtConvex2dConvex2dAlgorithm();

	virtual void processCollision(const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	virtual cbtScalar calculateTimeOfImpact(cbtCollisionObject* body0, cbtCollisionObject* body1, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	virtual void getAllContactManifolds(cbtManifoldArray& manifoldArray)
	{
		///should we use m_ownManifold to avoid adding duplicates?
		if (m_manifoldPtr && m_ownManifold)
			manifoldArray.push_back(m_manifoldPtr);
	}

	void setLowLevelOfDetail(bool useLowLevel);

	const cbtPersistentManifold* getManifold()
	{
		return m_manifoldPtr;
	}

	struct CreateFunc : public cbtCollisionAlgorithmCreateFunc
	{
		cbtConvexPenetrationDepthSolver* m_pdSolver;
		cbtSimplexSolverInterface* m_simplexSolver;
		int m_numPerturbationIterations;
		int m_minimumPointsPerturbationThreshold;

		CreateFunc(cbtSimplexSolverInterface* simplexSolver, cbtConvexPenetrationDepthSolver* pdSolver);

		virtual ~CreateFunc();

		virtual cbtCollisionAlgorithm* CreateCollisionAlgorithm(cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap)
		{
			void* mem = ci.m_dispatcher1->allocateCollisionAlgorithm(sizeof(cbtConvex2dConvex2dAlgorithm));
			return new (mem) cbtConvex2dConvex2dAlgorithm(ci.m_manifold, ci, body0Wrap, body1Wrap, m_simplexSolver, m_pdSolver, m_numPerturbationIterations, m_minimumPointsPerturbationThreshold);
		}
	};
};

#endif  //BT_CONVEX_2D_CONVEX_2D_ALGORITHM_H
