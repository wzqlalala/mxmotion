#ifndef BT_BOX_BOX_DETECTOR_H
#define BT_BOX_BOX_DETECTOR_H

class cbtBoxShape;
#include "BulletCollision/NarrowPhaseCollision/cbtDiscreteCollisionDetectorInterface.h"

/// cbtBoxBoxDetector wraps the ODE box-box collision detector
/// re-distributed under the Zlib license with permission from Russell L. Smith
struct cbtBoxBoxDetector : public cbtDiscreteCollisionDetectorInterface
{
	const cbtBoxShape* m_box1;
	const cbtBoxShape* m_box2;

public:
	cbtBoxBoxDetector(const cbtBoxShape* box1, const cbtBoxShape* box2);

	virtual ~cbtBoxBoxDetector(){};

	virtual void getClosestPoints(const ClosestPointInput& input, Result& output, class cbtIDebugDraw* debugDraw, bool swapResults = false);
};

#endif  //BT_BOX_BOX_DETECTOR_H
