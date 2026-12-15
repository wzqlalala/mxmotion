#ifndef OVERLAPPING_PAIR_CALLBACK_H
#define OVERLAPPING_PAIR_CALLBACK_H

class cbtDispatcher;
struct cbtBroadphasePair;

///The cbtOverlappingPairCallback class is an additional optional broadphase user callback for adding/removing overlapping pairs, similar interface to cbtOverlappingPairCache.
class cbtOverlappingPairCallback
{
protected:
	cbtOverlappingPairCallback() {}

public:
	virtual ~cbtOverlappingPairCallback()
	{
	}

	virtual cbtBroadphasePair* addOverlappingPair(cbtBroadphaseProxy* proxy0, cbtBroadphaseProxy* proxy1) = 0;

	virtual void* removeOverlappingPair(cbtBroadphaseProxy* proxy0, cbtBroadphaseProxy* proxy1, cbtDispatcher* dispatcher) = 0;

	virtual void removeOverlappingPairsContainingProxy(cbtBroadphaseProxy* proxy0, cbtDispatcher* dispatcher) = 0;
};

#endif  //OVERLAPPING_PAIR_CALLBACK_H
