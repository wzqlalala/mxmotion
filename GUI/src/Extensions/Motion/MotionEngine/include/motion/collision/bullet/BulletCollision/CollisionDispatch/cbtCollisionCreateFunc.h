#ifndef BT_COLLISION_CREATE_FUNC
#define BT_COLLISION_CREATE_FUNC

#include "LinearMath/cbtAlignedObjectArray.h"
class cbtCollisionAlgorithm;
class cbtCollisionObject;
struct cbtCollisionObjectWrapper;
struct cbtCollisionAlgorithmConstructionInfo;

///Used by the cbtCollisionDispatcher to register and create instances for cbtCollisionAlgorithm
struct cbtCollisionAlgorithmCreateFunc
{
	bool m_swapped;

	cbtCollisionAlgorithmCreateFunc()
		: m_swapped(false)
	{
	}
	virtual ~cbtCollisionAlgorithmCreateFunc(){};

	virtual cbtCollisionAlgorithm* CreateCollisionAlgorithm(cbtCollisionAlgorithmConstructionInfo&, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap)
	{
		(void)body0Wrap;
		(void)body1Wrap;
		return 0;
	}
};
#endif  //BT_COLLISION_CREATE_FUNC
