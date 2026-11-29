#ifndef BT_AXIS_SWEEP_3_H
#define BT_AXIS_SWEEP_3_H

#include "LinearMath/cbtVector3.h"
#include "cbtOverlappingPairCache.h"
#include "cbtBroadphaseInterface.h"
#include "cbtBroadphaseProxy.h"
#include "cbtOverlappingPairCallback.h"
#include "cbtDbvtBroadphase.h"
#include "cbtAxisSweep3Internal.h"

/// The cbtAxisSweep3 is an efficient implementation of the 3d axis sweep and prune broadphase.
/// It uses arrays rather then lists for storage of the 3 axis. Also it operates using 16 bit integer coordinates instead of floats.
/// For large worlds and many objects, use bt32BitAxisSweep3 or cbtDbvtBroadphase instead. bt32BitAxisSweep3 has higher precision and allows more then 16384 objects at the cost of more memory and bit of performance.
class cbtAxisSweep3 : public cbtAxisSweep3Internal<unsigned short int>
{
public:
	cbtAxisSweep3(const cbtVector3& worldAabbMin, const cbtVector3& worldAabbMax, unsigned short int maxHandles = 16384, cbtOverlappingPairCache* pairCache = 0, bool disableRaycastAccelerator = false);
};

/// The bt32BitAxisSweep3 allows higher precision quantization and more objects compared to the cbtAxisSweep3 sweep and prune.
/// This comes at the cost of more memory per handle, and a bit slower performance.
/// It uses arrays rather then lists for storage of the 3 axis.
class bt32BitAxisSweep3 : public cbtAxisSweep3Internal<unsigned int>
{
public:
	bt32BitAxisSweep3(const cbtVector3& worldAabbMin, const cbtVector3& worldAabbMax, unsigned int maxHandles = 1500000, cbtOverlappingPairCache* pairCache = 0, bool disableRaycastAccelerator = false);
};

#endif
