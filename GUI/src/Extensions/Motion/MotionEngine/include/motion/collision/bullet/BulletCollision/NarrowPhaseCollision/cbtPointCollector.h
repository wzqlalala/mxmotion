#ifndef BT_POINT_COLLECTOR_H
#define BT_POINT_COLLECTOR_H

#include "cbtDiscreteCollisionDetectorInterface.h"

struct cbtPointCollector : public cbtDiscreteCollisionDetectorInterface::Result
{
	cbtVector3 m_normalOnBInWorld;
	cbtVector3 m_pointInWorld;
	cbtScalar m_distance;  //negative means penetration

	bool m_hasResult;

	cbtPointCollector()
		: m_distance(cbtScalar(BT_LARGE_FLOAT)), m_hasResult(false)
	{
	}

	virtual void setShapeIdentifiersA(int partId0, int index0)
	{
		(void)partId0;
		(void)index0;
	}
	virtual void setShapeIdentifiersB(int partId1, int index1)
	{
		(void)partId1;
		(void)index1;
	}

	virtual void addContactPoint(const cbtVector3& normalOnBInWorld, const cbtVector3& pointInWorld, cbtScalar depth)
	{
		if (depth < m_distance)
		{
			m_hasResult = true;
			m_normalOnBInWorld = normalOnBInWorld;
			m_pointInWorld = pointInWorld;
			//negative means penetration
			m_distance = depth;
		}
	}
};

#endif  //BT_POINT_COLLECTOR_H
