#ifndef BT_TRIANGLE_BUFFER_H
#define BT_TRIANGLE_BUFFER_H

#include "cbtTriangleCallback.h"
#include "LinearMath/cbtAlignedObjectArray.h"

struct cbtTriangle
{
	cbtVector3 m_vertex0;
	cbtVector3 m_vertex1;
	cbtVector3 m_vertex2;
	int m_partId;
	int m_triangleIndex;
};

///The cbtTriangleBuffer callback can be useful to collect and store overlapping triangles between AABB and concave objects that support 'processAllTriangles'
///Example usage of this class:
///			cbtTriangleBuffer	triBuf;
///			concaveShape->processAllTriangles(&triBuf,aabbMin, aabbMax);
///			for (int i=0;i<triBuf.getNumTriangles();i++)
///			{
///				const cbtTriangle& tri = triBuf.getTriangle(i);
///				//do something useful here with the triangle
///			}
class cbtTriangleBuffer : public cbtTriangleCallback
{
	cbtAlignedObjectArray<cbtTriangle> m_triangleBuffer;

public:
	virtual void processTriangle(cbtVector3* triangle, int partId, int triangleIndex);

	int getNumTriangles() const
	{
		return int(m_triangleBuffer.size());
	}

	const cbtTriangle& getTriangle(int index) const
	{
		return m_triangleBuffer[index];
	}

	void clearBuffer()
	{
		m_triangleBuffer.clear();
	}
};

#endif  //BT_TRIANGLE_BUFFER_H
