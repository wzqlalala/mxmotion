#ifndef BT_CE_TRIANGLE_SHAPE_H
#define BT_CE_TRIANGLE_SHAPE_H

#include "cbtConvexInternalShape.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h" // for the types
#include "LinearMath/cbtVector3.h"
#include "motion/core/Vector.h"

/// cbtCEtriangleShape represents a triangle that is part of a collision mesh. 
/// This because the default Bullet or GImpact triangle mesh system is not flexible enough to
/// handle FEM problems where each triangle may have its 碰撞模型, and because
/// of other limitations related to robustness etc.
/// The idea is to use 'representative triangles' with additional infos on neighbours as in
/// "Fast Collision Detection for Deformable Models using Representative-Triangles"
/// S.Rasmus Tamstorf, D.Manocha1

class cbtCEtriangleShape : public cbtConvexInternalShape
{
private:
    motion::MotionVector<>* p1;
    motion::MotionVector<>* p2;
    motion::MotionVector<>* p3;
    motion::MotionVector<>* e1;
    motion::MotionVector<>* e2;
    motion::MotionVector<>* e3;
	bool owns_vertex_1;
    bool owns_vertex_2;
    bool owns_vertex_3;
    bool owns_edge_1;
    bool owns_edge_2;
    bool owns_edge_3;
    double sphereswept_rad;
public:
	cbtCEtriangleShape(motion::MotionVector<>* mp1,
                    motion::MotionVector<>* mp2,
                    motion::MotionVector<>* mp3,
                    motion::MotionVector<>* me1,
                    motion::MotionVector<>* me2,
                    motion::MotionVector<>* me3,
	                bool mowns_vertex_1,
                    bool mowns_vertex_2,
                    bool mowns_vertex_3,
                    bool mowns_edge_1,
                    bool mowns_edge_2,
                    bool mowns_edge_3,
                    double msphereswept_rad =0);

	///CollisionShape Interface
	virtual void	calculateLocalInertia(cbtScalar mass,cbtVector3& inertia) const;

	/// cbtConvexShape Interface
	virtual cbtVector3	localGetSupportingVertexWithoutMargin(const cbtVector3& vec)const;

	virtual void	batchedUnitVectorGetSupportingVertexWithoutMargin(const cbtVector3* vectors,cbtVector3* supportVerticesOut,int numVectors) const;

	virtual const char*	getName()const 
	{
		return "CEtriangleShape";
	}

	virtual void getAabb(const cbtTransform& t,cbtVector3& aabbMin,cbtVector3& aabbMax) const;

    /// access vertex points  of triangle
	motion::MotionVector<>*	get_p1() const {return p1;}
    motion::MotionVector<>*	get_p2() const {return p2;}
    motion::MotionVector<>*	get_p3() const {return p3;}

    /// access points of neighbouring triangles at edges, if any (if no neighbour, is null ptr)
    motion::MotionVector<>*	get_e1() const {return e1;}
    motion::MotionVector<>*	get_e2() const {return e2;}
    motion::MotionVector<>*	get_e3() const {return e3;}

    /// tell if the representative triangle owns the vertex
    bool	owns_v1() const {return owns_vertex_1;}
    bool	owns_v2() const {return owns_vertex_2;}
    bool	owns_v3() const {return owns_vertex_3;}

    /// tell if the representative triangle owns the edge
    bool	owns_e1() const {return owns_edge_1;}
    bool	owns_e2() const {return owns_edge_2;}
    bool	owns_e3() const {return owns_edge_3;}

    /// thickness, for sphere-swept triangles.
    double	sphereswept_r() const {return sphereswept_rad;}
};




#endif 
