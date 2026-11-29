#ifndef BT_SPHERE_TRIANGLE_DETECTOR_H
#define BT_SPHERE_TRIANGLE_DETECTOR_H

#include "BulletCollision/NarrowPhaseCollision/cbtDiscreteCollisionDetectorInterface.h"

class cbtSphereShape;
class cbtTriangleShape;

/// sphere-triangle to match the cbtDiscreteCollisionDetectorInterface
struct SphereTriangleDetector : public cbtDiscreteCollisionDetectorInterface
{
	virtual void getClosestPoints(const ClosestPointInput& input, Result& output, class cbtIDebugDraw* debugDraw, bool swapResults = false);

	SphereTriangleDetector(cbtSphereShape* sphere, cbtTriangleShape* triangle, cbtScalar contactBreakingThreshold);

	virtual ~SphereTriangleDetector(){};

	bool collide(const cbtVector3& sphereCenter, cbtVector3& point, cbtVector3& resultNormal, cbtScalar& depth, cbtScalar& timeOfImpact, cbtScalar contactBreakingThreshold);

private:
	bool pointInTriangle(const cbtVector3 vertices[], const cbtVector3& normal, cbtVector3* p);
	bool facecontains(const cbtVector3& p, const cbtVector3* vertices, cbtVector3& normal);

	cbtSphereShape* m_sphere;
	cbtTriangleShape* m_triangle;
	cbtScalar m_contactBreakingThreshold;
};
#endif  //BT_SPHERE_TRIANGLE_DETECTOR_H
