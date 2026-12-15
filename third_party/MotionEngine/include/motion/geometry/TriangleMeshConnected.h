#ifndef MOTION_C_TRIANGLEMESHCONNECTED_H
#define MOTION_C_TRIANGLEMESHCONNECTED_H

#include <array>
#include <cmath>
#include <map>

#include "motion/assets/Color.h"
#include "motion/core/Vector2.h"
#include "motion/geometry/TriangleMesh.h"

namespace motion {
namespace geometry {

/// A triangle mesh with connectivity info: vertices can be shared between faces.
class MotionApi MotionTriangleMeshConnected : public MotionTriangleMesh {
  public:
    std::vector<MotionVector<double>> m_vertices;
    std::vector<MotionVector<double>> m_normals;
    std::vector<MotionVector2<double>> m_UV;
    std::vector<MotionColor> m_colors;

    std::vector<MotionVector<int>> m_face_v_indices;
    std::vector<MotionVector<int>> m_face_n_indices;
    std::vector<MotionVector<int>> m_face_uv_indices;
    std::vector<MotionVector<int>> m_face_col_indices;
    std::vector<int> m_face_mat_indices;

    std::string m_filename;  ///< file string if loading an obj file

  public:
    MotionTriangleMeshConnected() {}
    MotionTriangleMeshConnected(const MotionTriangleMeshConnected& source);
    ~MotionTriangleMeshConnected() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionTriangleMeshConnected* Clone() const override { return new MotionTriangleMeshConnected(*this); }

    std::vector<MotionVector<double>>& getCoordsVertices() { return m_vertices; }
    std::vector<MotionVector<double>>& getCoordsNormals() { return m_normals; }
    std::vector<MotionVector2<double>>& getCoordsUV() { return m_UV; }
    std::vector<MotionColor>& getCoordsColors() { return m_colors; }

    std::vector<MotionVector<int>>& getIndicesVertexes() { return m_face_v_indices; }
    std::vector<MotionVector<int>>& getIndicesNormals() { return m_face_n_indices; }
    std::vector<MotionVector<int>>& getIndicesUV() { return m_face_uv_indices; }
    std::vector<MotionVector<int>>& getIndicesColors() { return m_face_col_indices; }
    std::vector<int>& getIndicesMaterials() { return m_face_mat_indices; }

    /// Create and return a MotionTriangleMeshConnected from a Wavefront OBJ file.
    /// If an error occurrs during loading, an empty shared pointer is returned.
    static std::shared_ptr<MotionTriangleMeshConnected> CreateFromWavefrontFile(const std::string& filename,
                                                                            bool load_normals = true,
                                                                            bool load_uv = false);

    /// Load a Wavefront OBJ file into this triangle mesh.
    bool LoadWavefrontMesh(const std::string& filename, bool load_normals = true, bool load_uv = false);

    /// Write the specified meshes in a Wavefront .obj file
    static void WriteWavefront(const std::string& filename, const std::vector<MotionTriangleMeshConnected>& meshes);

    /// 工具函数 function for merging multiple meshes.
    static MotionTriangleMeshConnected Merge(std::vector<MotionTriangleMeshConnected>& meshes);

    /// Add a triangle to this triangle mesh, by specifying the three coordinates.
    /// This is disconnected - no vertex sharing is used even if it could be.
    virtual void addTriangle(const MotionVector<>& vertex0, const MotionVector<>& vertex1, const MotionVector<>& vertex2) override;

    /// Add a triangle to this triangle mesh, by specifying a MotionTriangle.
    virtual void addTriangle(const MotionTriangle& atriangle) override;

    /// 获取 number of vertices in this mesh.
    int getNumVertices() const { return (int)m_vertices.size(); }

    /// 获取 number of normals in this mesh.
    int getNumNormals() const { return (int)m_normals.size(); }

    /// 获取 number of triangles already added to this mesh.
    virtual int getNumTriangles() const override { return (int)m_face_v_indices.size(); }

    /// Access the n-th triangle in mesh
    virtual MotionTriangle getTriangle(int index) const override {
        return MotionTriangle(m_vertices[m_face_v_indices[index].x()], m_vertices[m_face_v_indices[index].y()],
                          m_vertices[m_face_v_indices[index].z()]);
    }

    /// Clear all data.
    virtual void Clear() override;

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    /// Compute barycenter, mass, inertia tensor.
    void ComputeMassProperties(bool bodyCoords, double& mass, MotionVector<>& center, MotionMatrix33<>& inertia);

    /// 获取 filename of the triangle mesh.
    const std::string& GetFileName() const { return m_filename; }

    /// Transform all vertexes, by displacing and rotating (rotation  via matrix, so also scaling if needed).
    virtual void Transform(const MotionVector<> displ, const MotionMatrix33<> rotscale) override;

    /// Create a map of neighboring triangles, vector [Ti TieA TieB TieC]
    /// (the free sides have triangle id = -1).
    /// Return false if some edge has more than 2 neighboring triangles
    bool ComputeNeighbouringTriangleMap(std::vector<std::array<int, 4>>& tri_map) const;

    /// Create a winged edge structure, map of {key, value} as {{edgevertexA, edgevertexB}, {triangleA, triangleB}}.
    /// If allow_single_wing = false, only edges with at least 2 triangles are returned.
    /// Else, also boundary edges with 1 triangle (the free side has triangle id = -1).
    /// Return false if some edge has more than 2 neighboring triangles.
    bool ComputeWingedEdges(std::map<std::pair<int, int>, std::pair<int, int>>& winged_edges,
                            bool allow_single_wing = true) const;

    /// Connect overlapping vertexes.
    /// This can beused to attempt to repair a mesh with 'open edges' to transform it into a watertight mesh.
    /// Say, if a cube is modeled with 6 faces with 4 distinct vertexes each, it might display properly, but for
    /// some algorithms, ex. collision detection, topological information might be needed, hence adjacent faces must
    /// be connected.
    /// 返回 number of merged vertexes.
    int RepairDuplicateVertexes(
        const double tolerance = 1e-18  ///< when vertexes are closer than this value, they are merged
    );

    /// Offset the mesh, by a specified value, orthogonally to the faces.
    /// The offset can be inward or outward.
    /// Note: self-collisions and inverted faces resulting from excessive offsets are NOT trimmed;
    ///       so this is mostly meant to be a fast tool for making small offsets.
    bool MakeOffset(const double offset);

    /// 返回 indexes of the two vertexes of the i-th edge of the triangle.
    /// If unique=true, swap the pair so that 1st < 2nd, to permit test sharing with other triangle.
    std::pair<int, int> GetTriangleEdgeIndexes(const MotionVector<int>& face_indices,  ///< indices of a triangular face
                                               int nedge,                          ///< number of edge: 0, 1, 2
                                               bool unique                         ///< swap?
    );

    /// Split a given edge by inserting a vertex in the middle: from two triangles one gets four triangles.
    /// It also interpolate normals, colors, uv. It also used and modifies the triangle neighboring map.
    /// If the two triangles do not share an edge, returns false.
    /// The auxiliary buffers are used for interpolation and assumed to be indexed like the vertex buffer.
    bool SplitEdge(int itA,                                   ///< triangle A index,
                   int itB,                                   ///< triangle B index, -1 if not present (free edge on A)
                   int neA,                                   ///< n.edge on tri A: 0,1,2
                   int neB,                                   ///< n.edge on tri B: 0,1,2
                   int& itA_1,                                ///< returns the index of split triangle A, part1
                   int& itA_2,                                ///< returns the index of split triangle A, part2
                   int& itB_1,                                ///< returns the index of split triangle B, part1
                   int& itB_2,                                ///< returns the index of split triangle B, part2
                   std::vector<std::array<int, 4>>& tri_map,  ///< triangle neighbouring map
                   std::vector<std::vector<double>*>& aux_data_double,   ///< auxiliary buffers
                   std::vector<std::vector<int>*>& aux_data_int,         ///< auxiliary buffers
                   std::vector<std::vector<bool>*>& aux_data_bool,       ///< auxiliary buffers
                   std::vector<std::vector<MotionVector<>>*>& aux_data_vect  ///< auxiliary buffers
    );

    /// 类：用于 be used optionally in RefineMeshEdges().
    class MotionRefineEdgeCriterion {
      public:
        virtual ~MotionRefineEdgeCriterion() {}

        // Compute length of an edge or more in general a
        // merit function - the higher, the more likely the edge must be cut
        virtual double ComputeLength(const int vert_a, const int vert_b, MotionTriangleMeshConnected* mmesh) = 0;
    };

    /// Performs mesh refinement using Rivara LEPP long-edge bisection algorithm.
    /// Given a conforming, non-degenerate triangulation, it construct a locally refined
    /// triangulation with a prescribed resolution. This algorithm, for increasing resolution,
    /// tends to produce triangles with bounded angles even if starting from skewed/skinny
    /// triangles in the coarse mesh.
    /// Based on "Multithread parallelization of Lepp-bisection algorithms"
    ///    M.-C. Rivara et al., Applied Numerical Mathematics 62 (2012) 473?88
    /// The auxiliary buffers are used for refinement and assumed to be indexed like the vertex buffer.
    void RefineMeshEdges(
        std::vector<int>& marked_tris,     ///< indexes of triangles to refine (also surrounding triangles might be
                                           ///< affected by refinements)
        double edge_maxlen,                ///< maximum length of edge (small values give higher resolution)
        MotionRefineEdgeCriterion* criterion,  ///< criterion for computing lenght (or other merit function) of edge, if null
                                           ///< uses default (euclidean length)
        std::vector<std::array<int, 4>>* atri_map,            ///< optional triangle connectivity map
        std::vector<std::vector<double>*>& aux_data_double,   ///< auxiliary buffer
        std::vector<std::vector<int>*>& aux_data_int,         ///< auxiliary buffer
        std::vector<std::vector<bool>*>& aux_data_bool,       ///< auxiliary buffer
        std::vector<std::vector<MotionVector<>>*>& aux_data_vect  ///< auxiliary buffer
    );

    virtual GeometryType GetClassType() const override { return TRIANGLEMESH_CONNECTED; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionTriangleMeshConnected, 0)

}  // end namespace motion

#endif
