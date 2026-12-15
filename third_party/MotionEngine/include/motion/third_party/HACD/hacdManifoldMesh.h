#pragma once
#ifndef HACD_MANIFOLD_MESH_H
#define HACD_MANIFOLD_MESH_H
#include <iostream>
#include <fstream>
#include <hacdVersion.h>
#include <hacdCircularList.h>
#include <hacdVector.h>
#include <hacdSArray.h>
#include <set>
#include <hacdMicroAllocator.h>
namespace HACD
{
	class TMMTriangle;
	class TMMEdge;
    class TMMesh;
    class ICHUll;
	class HACD;

    class DPoint  
    {
    public:       
																DPoint(long name=0, Real dist=0, bool computed=false, bool distOnly=false)
																	:m_name(name),
																	 m_dist(dist),
																	 m_computed(computed),
                                                                     m_distOnly(distOnly){};
                                                				~DPoint(){};      
    private:
		long													m_name;
		Real                                                    m_dist;
		bool													m_computed;
        bool                                                    m_distOnly;
		friend class TMMTriangle;
	    friend class TMMesh;
		friend class GraphVertex;
        friend class GraphEdge;
        friend class Graph;
		friend class ICHUll;
		friend class HACD;
    };

	//!	Vertex data structure used in a triangular manifold mesh (TMM).
	class TMMVertex
	{
		public:
            void                                                Initialize();                                                    
																TMMVertex(void);
                                                                ~TMMVertex(void);
        
        private:
			Vec3<Real>											m_pos;
			long												m_name;
            size_t												m_id;
			CircularListElement<TMMEdge> *						m_duplicate;		// pointer to incident cone edge (or NULL)
			bool												m_onHull;
			bool												m_tag;
																TMMVertex(const TMMVertex & rhs);
            
			friend class HACD;            
			friend class ICHUll;
            friend class TMMesh;
            friend class TMMTriangle;
            friend class TMMEdge;
	};

	//!	Edge data structure used in a triangular manifold mesh (TMM).
	class TMMEdge
	{		
		public:
            void                                                Initialize(); 
																TMMEdge(void);
																~TMMEdge(void);
        private:
            size_t												m_id;
			CircularListElement<TMMTriangle> *					m_triangles[2];
			CircularListElement<TMMVertex> *					m_vertices[2];
			CircularListElement<TMMTriangle> *					m_newFace;


																TMMEdge(const TMMEdge & rhs);
                
		friend class HACD;
		friend class ICHUll;
        friend class TMMTriangle;
        friend class TMMVertex;
        friend class TMMesh;
	};

	//!	Triangle data structure used in a triangular manifold mesh (TMM).
	class TMMTriangle
	{
		public:
            void                                                Initialize(); 
																TMMTriangle(void);
																~TMMTriangle(void);
        private:
            size_t												m_id;
			CircularListElement<TMMEdge> *						m_edges[3];
			CircularListElement<TMMVertex> *					m_vertices[3];
			SArray<long, SARRAY_DEFAULT_MIN_SIZE>				m_incidentPoints;
			bool												m_visible;
																
																TMMTriangle(const TMMTriangle & rhs);
        
		friend class HACD;
        friend class ICHUll;
        friend class TMMesh;
        friend class TMMVertex;
        friend class TMMEdge;
	};
    
    class Material
    {
    public:    
                                                                Material(void);
                                                                ~Material(void){}        
//    private:
        Vec3<double>                                            m_diffuseColor;
        double                                                  m_ambientIntensity;
        Vec3<double>                                            m_specularColor;
        Vec3<double>                                            m_emissiveColor;
        double                                                  m_shininess;
        double                                                  m_transparency;
        
        friend class TMMesh;
		friend class HACD;
    };

	//!	triangular manifold mesh data structure.
	class TMMesh
	{
		public:
			//! 
            HeapManager * const     							GetHeapManager() const { return m_heapManager;}
			//!
			void												SetHeapManager(HeapManager * const heapManager)
                                                                { 
                                                                    m_heapManager = heapManager;
                                                                    m_vertices.SetHeapManager(m_heapManager);
                                                                    m_edges.SetHeapManager(m_heapManager);
                                                                    m_triangles.SetHeapManager(m_heapManager);
                                                                }
			//! 返回 number of vertices>
			inline size_t										GetNVertices() const { return m_vertices.GetSize();}
			//! 返回 number of edges
			inline size_t										GetNEdges() const { return m_edges.GetSize();}
			//! 返回 number of triangles
			inline size_t										GetNTriangles() const { return m_triangles.GetSize();}
            //! 返回 vertices circular list
            inline const CircularList<TMMVertex> &              GetVertices() const { return m_vertices;}
            //! 返回 edges circular list
            inline const CircularList<TMMEdge> &				GetEdges() const { return m_edges;}
            //! 返回 triangles circular list
            inline const CircularList<TMMTriangle> &			GetTriangles() const { return m_triangles;}
            //! 返回 vertices circular list
            inline CircularList<TMMVertex> &                    GetVertices() { return m_vertices;}
            //! 返回 edges circular list
            inline CircularList<TMMEdge> &                      GetEdges() { return m_edges;}
            //! 返回 triangles circular list
            inline CircularList<TMMTriangle> &                  GetTriangles() { return m_triangles;}               
			//! Add vertex to the mesh
			CircularListElement<TMMVertex> *					AddVertex() {return m_vertices.Add();}
			//! Add vertex to the mesh
			CircularListElement<TMMEdge> *						AddEdge() {return m_edges.Add();}
			//! Add vertex to the mesh
			CircularListElement<TMMTriangle> *					AddTriangle() {return m_triangles.Add();}
			//! Print mesh information 
			void												Print();
            //!
            void                                                GetIFS(Vec3<Real> * const points, Vec3<long> * const triangles);
            //! Save mesh 
            bool												Save(const char *fileName);        
            //! Save mesh to VRML 2.0 format 
            bool												SaveVRML2(std::ofstream &fout);             
            //! Save mesh to VRML 2.0 format 
            bool												SaveVRML2(std::ofstream &fout, const Material & material);  			
            //!  
            void												Clear();
            //!
            void                                                Copy(TMMesh & mesh);
			//!
			bool												CheckConsistancy();
			//!
			bool												Normalize();
			//!
			bool												Denormalize();
            //!	Constructor
																TMMesh(HeapManager * const heapManager);
			//! Destructor
			virtual												~TMMesh(void);

		private:
			CircularList<TMMVertex>								m_vertices;
			CircularList<TMMEdge>								m_edges;
			CircularList<TMMTriangle>							m_triangles;
			Real                                                m_diag;						//>! length of the BB diagonal
			Vec3<Real>                                          m_barycenter;				//>! barycenter of the mesh
            HeapManager *                                       m_heapManager;

			// not defined
																TMMesh(const TMMesh & rhs);
			friend class ICHUll;
			friend class HACD;
	};
	//! IntersectRayTriangle(): intersect a ray with a 3D triangle
	//!    Input:  a ray R, and a triangle T
	//!    Output: *I = intersection point (when it exists)
	//!             0 = disjoint (no intersect)
	//!             1 = intersect in unique point I1
	long														IntersectRayTriangle( const Vec3<double> & P0, const Vec3<double> & dir, 
																					  const Vec3<double> & V0, const Vec3<double> & V1, 
																					  const Vec3<double> & V2, double &t);

	// intersect_RayTriangle(): intersect a ray with a 3D triangle
	//    Input:  a ray R, and a triangle T
	//    Output: *I = intersection point (when it exists)
	//    Return: -1 = triangle is degenerate (a segment or point)
	//             0 = disjoint (no intersect)
	//             1 = intersect in unique point I1
	//             2 = are in the same plane
	long														IntersectRayTriangle2(const Vec3<double> & P0, const Vec3<double> & dir, 
																					   const Vec3<double> & V0, const Vec3<double> & V1, 
																					   const Vec3<double> & V2, double &r);

    /*
     Calculate the line segment PaPb that is the shortest route between
     two lines P1P2 and P3P4. Calculate also the values of mua and mub where
     Pa = P1 + mua (P2 - P1)
     Pb = P3 + mub (P4 - P3)
     Return FALSE if no solution exists.
     */
    bool                                                        IntersectLineLine(const Vec3<double> & p1, const Vec3<double> & p2, 
                                                                                  const Vec3<double> & p3, const Vec3<double> & p4,
                                                                                  Vec3<double> & pa, Vec3<double> & pb, 
                                                                                  double & mua, double &mub);
}
#endif
