#ifndef BT_COLLISION_WORLD_H
#define BT_COLLISION_WORLD_H

class cbtCollisionShape;
class cbtConvexShape;
class cbtBroadphaseInterface;
class cbtSerializer;

#include "LinearMath/cbtVector3.h"
#include "LinearMath/cbtTransform.h"
#include "cbtCollisionObject.h"
#include "cbtCollisionDispatcher.h"
#include "BulletCollision/BroadphaseCollision/cbtOverlappingPairCache.h"
#include "LinearMath/cbtAlignedObjectArray.h"

#include "motion/core/Timer.h"      // ***MOTION***
#include "motion/utils/Profiler.h"  // ***MOTION***

///CollisionWorld is interface and container for the 碰撞检测
class cbtCollisionWorld
{
protected:
	cbtAlignedObjectArray<cbtCollisionObject*> m_collisionObjects;

	cbtDispatcher* m_dispatcher1;

	cbtDispatcherInfo m_dispatchInfo;

	cbtBroadphaseInterface* m_broadphasePairCache;

	cbtIDebugDraw* m_debugDrawer;

	///m_forceUpdateAllAabbs can be set to false as an optimization to only update active object AABBs
	///it is true by default, because it is error-prone (setting the position of static objects wouldn't update their AABB)
	bool m_forceUpdateAllAabbs;

	void serializeCollisionObjects(cbtSerializer* serializer);

	void serializeContactManifolds(cbtSerializer* serializer);

public:
	//this constructor doesn't own the dispatcher and paircache/broadphase
	cbtCollisionWorld(cbtDispatcher* dispatcher, cbtBroadphaseInterface* broadphasePairCache, cbtCollisionConfiguration* collisionConfiguration);

	virtual ~cbtCollisionWorld();

	void setBroadphase(cbtBroadphaseInterface* pairCache)
	{
		m_broadphasePairCache = pairCache;
	}

	const cbtBroadphaseInterface* getBroadphase() const
	{
		return m_broadphasePairCache;
	}

	cbtBroadphaseInterface* getBroadphase()
	{
		return m_broadphasePairCache;
	}

	cbtOverlappingPairCache* getPairCache()
	{
		return m_broadphasePairCache->getOverlappingPairCache();
	}

	cbtDispatcher* getDispatcher()
	{
		return m_dispatcher1;
	}

	const cbtDispatcher* getDispatcher() const
	{
		return m_dispatcher1;
	}

	void updateSingleAabb(cbtCollisionObject* colObj);

	virtual void updateAabbs();

	///the computeOverlappingPairs is usually already called by performDiscreteCollisionDetection (or stepSimulation)
	///it can be useful to use if you perform ray tests without 碰撞检测/simulation
	virtual void computeOverlappingPairs();

	virtual void setDebugDrawer(cbtIDebugDraw* debugDrawer)
	{
		m_debugDrawer = debugDrawer;
	}

	virtual cbtIDebugDraw* getDebugDrawer()
	{
		return m_debugDrawer;
	}

	virtual void debugDrawWorld();

	virtual void debugDrawObject(const cbtTransform& worldTransform, const cbtCollisionShape* shape, const cbtVector3& color);

	///LocalShapeInfo gives extra information for complex shapes
	///Currently, only cbtTriangleMeshShape is available, so it just contains triangleIndex and subpart
	struct LocalShapeInfo
	{
		int m_shapePart;
		int m_triangleIndex;

		//const cbtCollisionShape*	m_shapeTemp;
		//const cbtTransform*	m_shapeLocalTransform;
	};

	struct LocalRayResult
	{
		LocalRayResult(const cbtCollisionObject* collisionObject,
					   LocalShapeInfo* localShapeInfo,
					   const cbtVector3& hitNormalLocal,
					   cbtScalar hitFraction)
			: m_collisionObject(collisionObject),
			  m_localShapeInfo(localShapeInfo),
			  m_hitNormalLocal(hitNormalLocal),
			  m_hitFraction(hitFraction)
		{
		}

		const cbtCollisionObject* m_collisionObject;
		LocalShapeInfo* m_localShapeInfo;
		cbtVector3 m_hitNormalLocal;
		cbtScalar m_hitFraction;
	};

	///RayResultCallback is used to report new raycast results
	struct RayResultCallback
	{
		cbtScalar m_closestHitFraction;
		const cbtCollisionObject* m_collisionObject;
		int m_collisionFilterGroup;
		int m_collisionFilterMask;
		//@BP Mod - Custom flags, currently used to enable backface culling on tri-meshes, see cbtRaycastCallback.h. Apply any of the EFlags defined there on m_flags here to invoke.
		unsigned int m_flags;

		virtual ~RayResultCallback()
		{
		}
		bool hasHit() const
		{
			return (m_collisionObject != 0);
		}

		RayResultCallback()
			: m_closestHitFraction(cbtScalar(1.)),
			  m_collisionObject(0),
			  m_collisionFilterGroup(cbtBroadphaseProxy::DefaultFilter),
			  m_collisionFilterMask(cbtBroadphaseProxy::AllFilter),
			  //@BP Mod
			  m_flags(0)
		{
		}

		virtual bool needsCollision(cbtBroadphaseProxy* proxy0) const
		{
			bool collides = (proxy0->m_collisionFilterGroup & m_collisionFilterMask) != 0;
			collides = collides && (m_collisionFilterGroup & proxy0->m_collisionFilterMask);
			return collides;
		}

		virtual cbtScalar addSingleResult(LocalRayResult& rayResult, bool normalInWorldSpace) = 0;
	};

	struct ClosestRayResultCallback : public RayResultCallback
	{
		ClosestRayResultCallback(const cbtVector3& rayFromWorld, const cbtVector3& rayToWorld)
			: m_rayFromWorld(rayFromWorld),
			  m_rayToWorld(rayToWorld)
		{
		}

		cbtVector3 m_rayFromWorld;  //used to calculate hitPointWorld from hitFraction
		cbtVector3 m_rayToWorld;

		cbtVector3 m_hitNormalWorld;
		cbtVector3 m_hitPointWorld;

		virtual cbtScalar addSingleResult(LocalRayResult& rayResult, bool normalInWorldSpace)
		{
			//caller already does the filter on the m_closestHitFraction
			cbtAssert(rayResult.m_hitFraction <= m_closestHitFraction);

			m_closestHitFraction = rayResult.m_hitFraction;
			m_collisionObject = rayResult.m_collisionObject;
			if (normalInWorldSpace)
			{
				m_hitNormalWorld = rayResult.m_hitNormalLocal;
			}
			else
			{
				///need to transform normal into worldspace
				m_hitNormalWorld = m_collisionObject->getWorldTransform().getBasis() * rayResult.m_hitNormalLocal;
			}
			m_hitPointWorld.setInterpolate3(m_rayFromWorld, m_rayToWorld, rayResult.m_hitFraction);
			return rayResult.m_hitFraction;
		}
	};

	struct AllHitsRayResultCallback : public RayResultCallback
	{
		AllHitsRayResultCallback(const cbtVector3& rayFromWorld, const cbtVector3& rayToWorld)
			: m_rayFromWorld(rayFromWorld),
			  m_rayToWorld(rayToWorld)
		{
		}

		cbtAlignedObjectArray<const cbtCollisionObject*> m_collisionObjects;

		cbtVector3 m_rayFromWorld;  //used to calculate hitPointWorld from hitFraction
		cbtVector3 m_rayToWorld;

		cbtAlignedObjectArray<cbtVector3> m_hitNormalWorld;
		cbtAlignedObjectArray<cbtVector3> m_hitPointWorld;
		cbtAlignedObjectArray<cbtScalar> m_hitFractions;

		virtual cbtScalar addSingleResult(LocalRayResult& rayResult, bool normalInWorldSpace)
		{
			m_collisionObject = rayResult.m_collisionObject;
			m_collisionObjects.push_back(rayResult.m_collisionObject);
			cbtVector3 hitNormalWorld;
			if (normalInWorldSpace)
			{
				hitNormalWorld = rayResult.m_hitNormalLocal;
			}
			else
			{
				///need to transform normal into worldspace
				hitNormalWorld = m_collisionObject->getWorldTransform().getBasis() * rayResult.m_hitNormalLocal;
			}
			m_hitNormalWorld.push_back(hitNormalWorld);
			cbtVector3 hitPointWorld;
			hitPointWorld.setInterpolate3(m_rayFromWorld, m_rayToWorld, rayResult.m_hitFraction);
			m_hitPointWorld.push_back(hitPointWorld);
			m_hitFractions.push_back(rayResult.m_hitFraction);
			return m_closestHitFraction;
		}
	};

	struct LocalConvexResult
	{
		LocalConvexResult(const cbtCollisionObject* hitCollisionObject,
						  LocalShapeInfo* localShapeInfo,
						  const cbtVector3& hitNormalLocal,
						  const cbtVector3& hitPointLocal,
						  cbtScalar hitFraction)
			: m_hitCollisionObject(hitCollisionObject),
			  m_localShapeInfo(localShapeInfo),
			  m_hitNormalLocal(hitNormalLocal),
			  m_hitPointLocal(hitPointLocal),
			  m_hitFraction(hitFraction)
		{
		}

		const cbtCollisionObject* m_hitCollisionObject;
		LocalShapeInfo* m_localShapeInfo;
		cbtVector3 m_hitNormalLocal;
		cbtVector3 m_hitPointLocal;
		cbtScalar m_hitFraction;
	};

	///RayResultCallback is used to report new raycast results
	struct ConvexResultCallback
	{
		cbtScalar m_closestHitFraction;
		int m_collisionFilterGroup;
		int m_collisionFilterMask;

		ConvexResultCallback()
			: m_closestHitFraction(cbtScalar(1.)),
			  m_collisionFilterGroup(cbtBroadphaseProxy::DefaultFilter),
			  m_collisionFilterMask(cbtBroadphaseProxy::AllFilter)
		{
		}

		virtual ~ConvexResultCallback()
		{
		}

		bool hasHit() const
		{
			return (m_closestHitFraction < cbtScalar(1.));
		}

		virtual bool needsCollision(cbtBroadphaseProxy* proxy0) const
		{
			bool collides = (proxy0->m_collisionFilterGroup & m_collisionFilterMask) != 0;
			collides = collides && (m_collisionFilterGroup & proxy0->m_collisionFilterMask);
			return collides;
		}

		virtual cbtScalar addSingleResult(LocalConvexResult& convexResult, bool normalInWorldSpace) = 0;
	};

	struct ClosestConvexResultCallback : public ConvexResultCallback
	{
		ClosestConvexResultCallback(const cbtVector3& convexFromWorld, const cbtVector3& convexToWorld)
			: m_convexFromWorld(convexFromWorld),
			  m_convexToWorld(convexToWorld),
			  m_hitCollisionObject(0)
		{
		}

		cbtVector3 m_convexFromWorld;  //used to calculate hitPointWorld from hitFraction
		cbtVector3 m_convexToWorld;

		cbtVector3 m_hitNormalWorld;
		cbtVector3 m_hitPointWorld;
		const cbtCollisionObject* m_hitCollisionObject;

		virtual cbtScalar addSingleResult(LocalConvexResult& convexResult, bool normalInWorldSpace)
		{
			//caller already does the filter on the m_closestHitFraction
			cbtAssert(convexResult.m_hitFraction <= m_closestHitFraction);

			m_closestHitFraction = convexResult.m_hitFraction;
			m_hitCollisionObject = convexResult.m_hitCollisionObject;
			if (normalInWorldSpace)
			{
				m_hitNormalWorld = convexResult.m_hitNormalLocal;
			}
			else
			{
				///need to transform normal into worldspace
				m_hitNormalWorld = m_hitCollisionObject->getWorldTransform().getBasis() * convexResult.m_hitNormalLocal;
			}
			m_hitPointWorld = convexResult.m_hitPointLocal;
			return convexResult.m_hitFraction;
		}
	};

	///ContactResultCallback is used to report contact points
	struct ContactResultCallback
	{
		int m_collisionFilterGroup;
		int m_collisionFilterMask;
		cbtScalar m_closestDistanceThreshold;

		ContactResultCallback()
			: m_collisionFilterGroup(cbtBroadphaseProxy::DefaultFilter),
			  m_collisionFilterMask(cbtBroadphaseProxy::AllFilter),
			  m_closestDistanceThreshold(0)
		{
		}

		virtual ~ContactResultCallback()
		{
		}

		virtual bool needsCollision(cbtBroadphaseProxy* proxy0) const
		{
			bool collides = (proxy0->m_collisionFilterGroup & m_collisionFilterMask) != 0;
			collides = collides && (m_collisionFilterGroup & proxy0->m_collisionFilterMask);
			return collides;
		}

		virtual cbtScalar addSingleResult(cbtManifoldPoint& cp, const cbtCollisionObjectWrapper* colObj0Wrap, int partId0, int index0, const cbtCollisionObjectWrapper* colObj1Wrap, int partId1, int index1) = 0;
	};

	int getNumCollisionObjects() const
	{
		return int(m_collisionObjects.size());
	}

	/// rayTest performs a raycast on all objects in the cbtCollisionWorld, and calls the resultCallback
	/// This allows for several queries: first hit, all hits, any hit, dependent on the value returned by the callback.
	virtual void rayTest(const cbtVector3& rayFromWorld, const cbtVector3& rayToWorld, RayResultCallback& resultCallback) const;

	/// convexTest performs a swept convex cast on all objects in the cbtCollisionWorld, and calls the resultCallback
	/// This allows for several queries: first hit, all hits, any hit, dependent on the value return by the callback.
	void convexSweepTest(const cbtConvexShape* castShape, const cbtTransform& from, const cbtTransform& to, ConvexResultCallback& resultCallback, cbtScalar allowedCcdPenetration = cbtScalar(0.)) const;

	///contactTest performs a discrete collision test between colObj against all objects in the cbtCollisionWorld, and calls the resultCallback.
	///it reports one or more contact points for every overlapping object (including the one with deepest penetration)
	void contactTest(cbtCollisionObject* colObj, ContactResultCallback& resultCallback);

	///contactTest performs a discrete collision test between two collision objects and calls the resultCallback if overlap if detected.
	///it reports one or more contact points (including the one with deepest penetration)
	void contactPairTest(cbtCollisionObject* colObjA, cbtCollisionObject* colObjB, ContactResultCallback& resultCallback);

	/// rayTestSingle performs a raycast call and calls the resultCallback. It is used internally by rayTest.
	/// In a future implementation, we consider moving the ray test as a 虚方法 in cbtCollisionShape.
	/// This allows more customization.
	static void rayTestSingle(const cbtTransform& rayFromTrans, const cbtTransform& rayToTrans,
							  cbtCollisionObject* collisionObject,
							  const cbtCollisionShape* collisionShape,
							  const cbtTransform& colObjWorldTransform,
							  RayResultCallback& resultCallback);

	static void rayTestSingleInternal(const cbtTransform& rayFromTrans, const cbtTransform& rayToTrans,
									  const cbtCollisionObjectWrapper* collisionObjectWrap,
									  RayResultCallback& resultCallback);

	/// objectQuerySingle performs a 碰撞检测 query and calls the resultCallback. It is used internally by rayTest.
	static void objectQuerySingle(const cbtConvexShape* castShape, const cbtTransform& rayFromTrans, const cbtTransform& rayToTrans,
								  cbtCollisionObject* collisionObject,
								  const cbtCollisionShape* collisionShape,
								  const cbtTransform& colObjWorldTransform,
								  ConvexResultCallback& resultCallback, cbtScalar allowedPenetration);

	static void objectQuerySingleInternal(const cbtConvexShape* castShape, const cbtTransform& convexFromTrans, const cbtTransform& convexToTrans,
										  const cbtCollisionObjectWrapper* colObjWrap,
										  ConvexResultCallback& resultCallback, cbtScalar allowedPenetration);

	virtual void addCollisionObject(cbtCollisionObject* collisionObject, int collisionFilterGroup = cbtBroadphaseProxy::DefaultFilter, int collisionFilterMask = cbtBroadphaseProxy::AllFilter);

	virtual void refreshBroadphaseProxy(cbtCollisionObject* collisionObject);

	cbtCollisionObjectArray& getCollisionObjectArray()
	{
		return m_collisionObjects;
	}

	const cbtCollisionObjectArray& getCollisionObjectArray() const
	{
		return m_collisionObjects;
	}

	virtual void removeCollisionObject(cbtCollisionObject* collisionObject);

	virtual void performDiscreteCollisionDetection();

	cbtDispatcherInfo& getDispatchInfo()
	{
		return m_dispatchInfo;
	}

	const cbtDispatcherInfo& getDispatchInfo() const
	{
		return m_dispatchInfo;
	}

	bool getForceUpdateAllAabbs() const
	{
		return m_forceUpdateAllAabbs;
	}
	void setForceUpdateAllAabbs(bool forceUpdateAllAabbs)
	{
		m_forceUpdateAllAabbs = forceUpdateAllAabbs;
	}

	///Preliminary serialization test for Bullet 2.76. Loading those files requires a separate parser (Bullet/Demos/SerializeDemo)
	virtual void serialize(cbtSerializer* serializer);

	// ***MOTION***
    motion::MotionTimer<double> timer_collision_broad;
    motion::MotionTimer<double> timer_collision_narrow;
};

#endif  //BT_COLLISION_WORLD_H
