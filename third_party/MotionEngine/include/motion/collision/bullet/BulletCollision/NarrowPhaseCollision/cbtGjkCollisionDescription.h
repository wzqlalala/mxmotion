#ifndef GJK_COLLISION_DESCRIPTION_H
#define GJK_COLLISION_DESCRIPTION_H

#include "LinearMath/cbtVector3.h"

struct cbtGjkCollisionDescription
{
	cbtVector3 m_firstDir;
	int m_maxGjkIterations;
	cbtScalar m_maximumDistanceSquared;
	cbtScalar m_gjkRelError2;
	cbtGjkCollisionDescription()
		: m_firstDir(0, 1, 0),
		  m_maxGjkIterations(1000),
		  m_maximumDistanceSquared(1e30f),
		  m_gjkRelError2(1.0e-6)
	{
	}
	virtual ~cbtGjkCollisionDescription()
	{
	}
};

#endif  //GJK_COLLISION_DESCRIPTION_H
