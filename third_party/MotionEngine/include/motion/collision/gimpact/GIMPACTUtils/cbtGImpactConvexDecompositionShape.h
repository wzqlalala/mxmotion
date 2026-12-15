#ifndef GIMPACT_CONVEX_DECOMPOSITION_SHAPE_H
#define GIMPACT_CONVEX_DECOMPOSITION_SHAPE_H


#include "motion/collision/gimpact/GIMPACT/Bullet/cbtGImpactShape.h" // box tree class



//! This class creates a decomposition from a trimesh.
/*!

*/
class cbtGImpactConvexDecompositionShape	: public cbtGImpactCompoundShape
{
protected:
	cbtAlignedObjectArray<cbtGImpactMeshShapePart::TrimeshPrimitiveManager> m_trimeshInterfaces;

	class GIM_ConvexDecomposition*	m_decomposition;

	void buildConvexDecomposition(bool transformSubShapes);
public:

	cbtGImpactConvexDecompositionShape(
			cbtStridingMeshInterface * meshInterface,
			const cbtVector3 & mesh_scale,
			cbtScalar margin = cbtScalar(0.01),bool children_has_transform = true)
			:cbtGImpactCompoundShape(children_has_transform)
	{

		m_collisionMargin = margin;

		cbtGImpactMeshShapePart::TrimeshPrimitiveManager triInterface;
		triInterface.m_meshInterface = meshInterface;
		triInterface.m_scale = mesh_scale;
		triInterface.m_margin = cbtScalar(1.0);

		//add parts
		int part_count = meshInterface->getNumSubParts();
		for (int i=0;i< part_count;i++ )
		{
			triInterface.m_part = i;
			m_trimeshInterfaces.push_back(triInterface);
		}

		m_decomposition = 0;

		buildConvexDecomposition(children_has_transform);
	}

	virtual ~cbtGImpactConvexDecompositionShape();

	SIMD_FORCE_INLINE cbtGImpactMeshShapePart::TrimeshPrimitiveManager * getTrimeshInterface(int part)
	{
		return &m_trimeshInterfaces[part];
	}

	virtual void processAllTriangles(cbtTriangleCallback* callback,const cbtVector3& aabbMin,const cbtVector3& aabbMax) const;

};




#endif //GIMPACT_MESH_SHAPE_H
