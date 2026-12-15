#ifndef GIMPACT_TRIANGLE_SHAPE_EX_H
#define GIMPACT_TRIANGLE_SHAPE_EX_H

#include "BulletCollision/CollisionShapes/cbtCollisionShape.h"
#include "BulletCollision/CollisionShapes/cbtTriangleShape.h"
#include "cbtBoxCollision.h"
#include "cbtClipPolygon.h"
#include "cbtGeometryOperations.h"

#define MAX_TRI_CLIPPING 16

//! Structure for collision
struct GIM_TRIANGLE_CONTACT
{
	cbtScalar m_penetration_depth;
	int m_point_count;
	cbtVector4 m_separating_normal;
	cbtVector3 m_points[MAX_TRI_CLIPPING];

	SIMD_FORCE_INLINE void copy_from(const GIM_TRIANGLE_CONTACT& other)
	{
		m_penetration_depth = other.m_penetration_depth;
		m_separating_normal = other.m_separating_normal;
		m_point_count = other.m_point_count;
		int i = m_point_count;
		while (i--)
		{
			m_points[i] = other.m_points[i];
		}
	}

	GIM_TRIANGLE_CONTACT()
	{
	}

	GIM_TRIANGLE_CONTACT(const GIM_TRIANGLE_CONTACT& other)
	{
		copy_from(other);
	}

	//! classify points that are closer
	void merge_points(const cbtVector4& plane,
					  cbtScalar margin, const cbtVector3* points, int point_count);
};

class cbtPrimitiveTriangle
{
public:
	cbtVector3 m_vertices[3];
	cbtVector4 m_plane;
	cbtScalar m_margin;
	cbtScalar m_dummy;
	cbtPrimitiveTriangle() : m_margin(0.01f)
	{
	}

	SIMD_FORCE_INLINE void buildTriPlane()
	{
		cbtVector3 normal = (m_vertices[1] - m_vertices[0]).cross(m_vertices[2] - m_vertices[0]);
		normal.normalize();
		m_plane.setValue(normal[0], normal[1], normal[2], m_vertices[0].dot(normal));
	}

	//! Test if triangles could collide
	bool overlap_test_conservative(const cbtPrimitiveTriangle& other);

	//! Calcs the plane which is paralele to the edge and perpendicular to the triangle plane
	/*!
	\pre this triangle must have its plane calculated.
	*/
	SIMD_FORCE_INLINE void get_edge_plane(int edge_index, cbtVector4& plane) const
	{
		const cbtVector3& e0 = m_vertices[edge_index];
		const cbtVector3& e1 = m_vertices[(edge_index + 1) % 3];
		bt_edge_plane(e0, e1, m_plane, plane);
	}

	void applyTransform(const cbtTransform& t)
	{
		m_vertices[0] = t(m_vertices[0]);
		m_vertices[1] = t(m_vertices[1]);
		m_vertices[2] = t(m_vertices[2]);
	}

	//! Clips the triangle against this
	/*!
	\pre clipped_points must have MAX_TRI_CLIPPING size, and this triangle must have its plane calculated.
	\return the number of clipped points
	*/
	int clip_triangle(cbtPrimitiveTriangle& other, cbtVector3* clipped_points);

	//! Find collision using the clipping method
	/*!
	\pre this triangle and other must have their triangles calculated
	*/
	bool find_triangle_collision_clip_method(cbtPrimitiveTriangle& other, GIM_TRIANGLE_CONTACT& contacts);
};

//! Helper class for colliding Bullet Triangle Shapes
/*!
This class implements a better getAabb method than the previous cbtTriangleShape class
*/
class cbtTriangleShapeEx : public cbtTriangleShape
{
public:
	cbtTriangleShapeEx() : cbtTriangleShape(cbtVector3(0, 0, 0), cbtVector3(0, 0, 0), cbtVector3(0, 0, 0))
	{
	}

	cbtTriangleShapeEx(const cbtVector3& p0, const cbtVector3& p1, const cbtVector3& p2) : cbtTriangleShape(p0, p1, p2)
	{
	}

	cbtTriangleShapeEx(const cbtTriangleShapeEx& other) : cbtTriangleShape(other.m_vertices1[0], other.m_vertices1[1], other.m_vertices1[2])
	{
	}

	virtual void getAabb(const cbtTransform& t, cbtVector3& aabbMin, cbtVector3& aabbMax) const
	{
		cbtVector3 tv0 = t(m_vertices1[0]);
		cbtVector3 tv1 = t(m_vertices1[1]);
		cbtVector3 tv2 = t(m_vertices1[2]);

		cbtAABB trianglebox(tv0, tv1, tv2, m_collisionMargin);
		aabbMin = trianglebox.m_min;
		aabbMax = trianglebox.m_max;
	}

	void applyTransform(const cbtTransform& t)
	{
		m_vertices1[0] = t(m_vertices1[0]);
		m_vertices1[1] = t(m_vertices1[1]);
		m_vertices1[2] = t(m_vertices1[2]);
	}

	SIMD_FORCE_INLINE void buildTriPlane(cbtVector4& plane) const
	{
		cbtVector3 normal = (m_vertices1[1] - m_vertices1[0]).cross(m_vertices1[2] - m_vertices1[0]);
		normal.normalize();
		plane.setValue(normal[0], normal[1], normal[2], m_vertices1[0].dot(normal));
	}

	bool overlap_test_conservative(const cbtTriangleShapeEx& other);
};

#endif  //GIMPACT_TRIANGLE_MESH_SHAPE_H
