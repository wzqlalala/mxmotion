#ifndef BT_GJK_EPA2_H
#define BT_GJK_EPA2_H

#include "BulletCollision/CollisionShapes/cbtConvexShape.h"

///cbtGjkEpaSolver contributed under zlib by Nathanael Presson
struct cbtGjkEpaSolver2
{
	struct sResults
	{
		enum eStatus
		{
			Separated,   /* Shapes doesnt penetrate												*/
			Penetrating, /* Shapes are penetrating												*/
			GJK_Failed,  /* GJK phase fail, no big issue, shapes are probably just 'touching'	*/
			EPA_Failed   /* EPA phase fail, bigger problem, need to save parameters, and debug	*/
		} status;
		cbtVector3 witnesses[2];
		cbtVector3 normal;
		cbtScalar distance;
	};

	static int StackSizeRequirement();

	static bool Distance(const cbtConvexShape* shape0, const cbtTransform& wtrs0,
						 const cbtConvexShape* shape1, const cbtTransform& wtrs1,
						 const cbtVector3& guess,
						 sResults& results);

	static bool Penetration(const cbtConvexShape* shape0, const cbtTransform& wtrs0,
							const cbtConvexShape* shape1, const cbtTransform& wtrs1,
							const cbtVector3& guess,
							sResults& results,
							bool usemargins = true);
#ifndef __SPU__
	static cbtScalar SignedDistance(const cbtVector3& position,
								   cbtScalar margin,
								   const cbtConvexShape* shape,
								   const cbtTransform& wtrs,
								   sResults& results);

	static bool SignedDistance(const cbtConvexShape* shape0, const cbtTransform& wtrs0,
							   const cbtConvexShape* shape1, const cbtTransform& wtrs1,
							   const cbtVector3& guess,
							   sResults& results);
#endif  //__SPU__
};

#endif  //BT_GJK_EPA2_H
