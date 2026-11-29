#ifndef BT_OPTIMIZED_BVH_H
#define BT_OPTIMIZED_BVH_H

#include "BulletCollision/BroadphaseCollision/cbtQuantizedBvh.h"

class cbtStridingMeshInterface;

///The cbtOptimizedBvh extends the cbtQuantizedBvh to create AABB tree for triangle meshes, through the cbtStridingMeshInterface.
ATTRIBUTE_ALIGNED16(class)
cbtOptimizedBvh : public cbtQuantizedBvh
{
public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

protected:
public:
	cbtOptimizedBvh();

	virtual ~cbtOptimizedBvh();

	void build(cbtStridingMeshInterface * triangles, bool useQuantizedAabbCompression, const cbtVector3& bvhAabbMin, const cbtVector3& bvhAabbMax);

	void refit(cbtStridingMeshInterface * triangles, const cbtVector3& aabbMin, const cbtVector3& aabbMax);

	void refitPartial(cbtStridingMeshInterface * triangles, const cbtVector3& aabbMin, const cbtVector3& aabbMax);

	void updateBvhNodes(cbtStridingMeshInterface * meshInterface, int firstNode, int endNode, int index);

	/// Data buffer MUST be 16 byte aligned
	virtual bool serializeInPlace(void* o_alignedDataBuffer, unsigned i_dataBufferSize, bool i_swapEndian) const
	{
		return cbtQuantizedBvh::serialize(o_alignedDataBuffer, i_dataBufferSize, i_swapEndian);
	}

	///deSerializeInPlace loads and initializes a BVH from a buffer in memory 'in place'
	static cbtOptimizedBvh* deSerializeInPlace(void* i_alignedDataBuffer, unsigned int i_dataBufferSize, bool i_swapEndian);
};

#endif  //BT_OPTIMIZED_BVH_H
