#ifndef BT_COLLISION_CONFIGURATION
#define BT_COLLISION_CONFIGURATION

struct cbtCollisionAlgorithmCreateFunc;

class cbtPoolAllocator;

///cbtCollisionConfiguration allows to configure Bullet 碰撞检测
///stack allocator size, default collision algorithms and persistent manifold pool size
///@todo: describe the meaning
class cbtCollisionConfiguration
{
public:
	virtual ~cbtCollisionConfiguration()
	{
	}

	///memory pools
	virtual cbtPoolAllocator* getPersistentManifoldPool() = 0;

	virtual cbtPoolAllocator* getCollisionAlgorithmPool() = 0;

	virtual cbtCollisionAlgorithmCreateFunc* getCollisionAlgorithmCreateFunc(int proxyType0, int proxyType1) = 0;

	virtual cbtCollisionAlgorithmCreateFunc* getClosestPointsAlgorithmCreateFunc(int proxyType0, int proxyType1) = 0;
};

#endif  //BT_COLLISION_CONFIGURATION
