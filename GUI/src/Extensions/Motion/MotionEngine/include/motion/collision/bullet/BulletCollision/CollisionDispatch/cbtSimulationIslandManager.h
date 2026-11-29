#ifndef BT_SIMULATION_ISLAND_MANAGER_H
#define BT_SIMULATION_ISLAND_MANAGER_H

#include "BulletCollision/CollisionDispatch/cbtUnionFind.h"
#include "cbtCollisionCreateFunc.h"
#include "LinearMath/cbtAlignedObjectArray.h"
#include "cbtCollisionObject.h"

class cbtCollisionObject;
class cbtCollisionWorld;
class cbtDispatcher;
class cbtPersistentManifold;

///SimulationIslandManager creates and handles simulation islands, using cbtUnionFind
class cbtSimulationIslandManager
{
	cbtUnionFind m_unionFind;

	cbtAlignedObjectArray<cbtPersistentManifold*> m_islandmanifold;
	cbtAlignedObjectArray<cbtCollisionObject*> m_islandBodies;

	bool m_splitIslands;

public:
	cbtSimulationIslandManager();
	virtual ~cbtSimulationIslandManager();

	void initUnionFind(int n);

	cbtUnionFind& getUnionFind() { return m_unionFind; }

	virtual void updateActivationState(cbtCollisionWorld* colWorld, cbtDispatcher* dispatcher);
	virtual void storeIslandActivationState(cbtCollisionWorld* world);

	void findUnions(cbtDispatcher* dispatcher, cbtCollisionWorld* colWorld);

	struct IslandCallback
	{
		virtual ~IslandCallback(){};

		virtual void processIsland(cbtCollisionObject** bodies, int numBodies, class cbtPersistentManifold** manifolds, int numManifolds, int islandId) = 0;
	};

	void buildAndProcessIslands(cbtDispatcher* dispatcher, cbtCollisionWorld* collisionWorld, IslandCallback* callback);

	void buildIslands(cbtDispatcher* dispatcher, cbtCollisionWorld* colWorld);

	bool getSplitIslands()
	{
		return m_splitIslands;
	}
	void setSplitIslands(bool doSplitIslands)
	{
		m_splitIslands = doSplitIslands;
	}
};

#endif  //BT_SIMULATION_ISLAND_MANAGER_H
