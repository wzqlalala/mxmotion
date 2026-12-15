#ifndef MOTION_CONVEX_DECOMPOSITION_H
#define MOTION_CONVEX_DECOMPOSITION_H

#include "motion/core/ApiCE.h"
#include "motion/geometry/TriangleMeshSoup.h"

#include "motion/third_party/HACD/hacdHACD.h"
#include "motion/third_party/HACDv2/HACD.h"

namespace motion {
namespace collision {

/// @addtogroup motion_collision
/// @{

/// Base interface class for convex decomposition.
class MotionApi MotionConvexDecomposition {
  public:
    /// Basic constructor
    MotionConvexDecomposition();

    /// Destructor
    virtual ~MotionConvexDecomposition();

    /// Reset the input mesh data
    virtual void Reset(void) = 0;

    /// Add a triangle, by passing three points for vertexes.
    /// Note: the vertexes must be properly ordered (oriented triangle, normal pointing outside)
    virtual bool AddTriangle(const MotionVector<>& v1, const MotionVector<>& v2, const MotionVector<>& v3) = 0;

    /// Add a triangle, by passing a  MotionTriangle object (that will be copied, not referenced).
    /// Note: the vertexes must be properly ordered (oriented triangle, normal pointing outside)
    virtual bool AddTriangle(const geometry::MotionTriangle& t1);

    /// Add a triangle mesh, by passing an entire MotionTriangleMesh object.
    /// Note: the triangles must define closed volumes (holes, gaps in edges, etc. may trouble the decomposition)
    virtual bool AddTriangleMesh(const geometry::MotionTriangleMesh& tm);

    /// Perform the convex decomposition.
    virtual int ComputeConvexDecomposition() = 0;

    /// 获取 number of computed hulls after the convex decomposition
    virtual unsigned int GetHullCount() = 0;

    /// 获取 n-th computed convex hull, by filling a MotionTriangleMesh object
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, geometry::MotionTriangleMesh& convextrimesh) = 0;

    /// 获取 n-th computed convex hull, by filling a vector of points of the vertexes of the n-th hull
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, std::vector<MotionVector<double> >& convexhull) = 0;

    /// Write the convex decomposition to a ".chulls" file,
    /// where each hull is a sequence of x y z coords. Can throw exceptions.
    virtual bool WriteConvexHullsAsChullsFile(MotionStreamOutAscii& mstream);

    /// Save the computed convex hulls as a Wavefront file using the
    /// '.obj' fileformat, with each hull as a separate group.
    /// May throw exceptions if file locked etc.
    virtual void WriteConvexHullsAsWavefrontObj(MotionStreamOutAscii& mstream) = 0;
};

/// 类： wrapping the HACD convex decomposition code by Khaled Mamou.
class MotionApi MotionConvexDecompositionHACD : public MotionConvexDecomposition {
  public:
    /// Basic constructor
    MotionConvexDecompositionHACD();

    /// Destructor
    virtual ~MotionConvexDecompositionHACD();

    /// Reset the input mesh data
    virtual void Reset(void);

    /// Add a triangle, by passing three points for vertexes.
    /// Note: the vertexes must be properly ordered (oriented triangle, normal pointing outside)
    virtual bool AddTriangle(const MotionVector<>& v1, const MotionVector<>& v2, const MotionVector<>& v3);

    /// Add a triangle, by passing a  MotionTriangle object (that will be copied, not referenced).
    /// Note: the vertexes must be properly ordered (oriented triangle, normal pointing outside)
    // virtual bool AddTriangle(const MotionTriangle& t1);

    /// Add a triangle mesh soup, by passing an entire MotionTriangleMesh object.
    /// Note 1: the triangle mesh does not need connectivity information (a basic 'triangle soup' is enough)
    /// Note 2: all vertexes must be properly ordered (oriented triangles, normals pointing outside).
    /// Note 3: the triangles must define closed volumes (holes, gaps in edges, etc. may trouble the decomposition)
    virtual bool AddTriangleMesh(const geometry::MotionTriangleMesh& tm);

    /// 设置 parameters for this convex decomposition algorithm.
    /// Use this function before calling ComputeConvexDecomposition().
    void SetParameters(
        unsigned int nClusters = 2,           ///< Minimum number of clusters
        unsigned int targetDecimation = 0,    ///< If 0 no decimation, otherwise n.of vertexes in decimated mesh
        double smallClusterThreshold = 0.25,  ///< Threshold for small cluster grouping
        bool addFacesPoints = false,          ///< Add points in faces in concavity
        bool addExtraDistPoints = false,      ///< Add extra points in concavity
        double concavity = 100.0,             ///< Max allowed concavity
        double ccConnectDist = 30,            ///< Max allowed distance for cc to be connected
        double volumeWeight = 0.0,            ///< 'beta' parameter, ie. volume weight
        double compacityAlpha = 0.1,          ///< 'alpha' paramater
        unsigned int nVerticesPerCH = 50      ///< Max vertices for cc.
    );

    /// Perform the convex decomposition.
    /// This operation is time consuming, and it may take a while to complete.
    /// Quality of the results can depend a lot on the parameters. Also, meshes
    /// with triangles that are not well oriented (normals always pointing outside)
    /// or with gaps/holes, may give wrong results.
    virtual int ComputeConvexDecomposition();

    /// 获取 number of computed hulls after the convex decomposition
    virtual unsigned int GetHullCount();

    /// 获取 n-th computed convex hull, by filling a MotionTriangleMesh object
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, geometry::MotionTriangleMesh& convextrimesh);

    /// 获取 n-th computed convex hull, by filling a vector of points of the vertexes of the n-th hull
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, std::vector<MotionVector<double> >& convexhull);

    /// Save the computed convex hulls as a Wavefront file using the
    /// '.obj' fileformat, with each hull as a separate group.
    /// May throw exceptions if file locked etc.
    virtual void WriteConvexHullsAsWavefrontObj(MotionStreamOutAscii& mstream);

  private:
    HACD::HACD* myHACD;
    std::vector<HACD::Vec3<HACD::Real> > points;
    std::vector<HACD::Vec3<long> > triangles;
};

/// 类： wrapping the HACD convex decomposition code revisited by John Ratcliff.
class MotionApi MotionConvexDecompositionHACDv2 : public MotionConvexDecomposition {
  public:
    /// Basic constructor
    MotionConvexDecompositionHACDv2();

    /// Destructor
    virtual ~MotionConvexDecompositionHACDv2();

    /// Reset the input mesh data
    virtual void Reset(void);

    /// Add a triangle, by passing three points for vertexes.
    /// Note: the vertexes must be properly ordered (oriented triangle, normal pointing outside)
    virtual bool AddTriangle(const MotionVector<>& v1, const MotionVector<>& v2, const MotionVector<>& v3);

    /// Add a triangle mesh soup, by passing an entire MotionTriangleMesh object.
    /// Note 1: the triangle mesh does not need connectivity information (a basic 'triangle soup' is enough)
    /// Note 2: all vertexes must be properly ordered (oriented triangles, normals pointing outside).
    /// Note 3: the triangles must define closed volumes (holes, gaps in edges, etc. may trouble the decomposition)
    virtual bool AddTriangleMesh(const geometry::MotionTriangleMesh& tm);

    /// 设置 parameters for this convex decomposition algorithm.
    /// Use this function before calling ComputeConvexDecomposition().
    /// Repeated vertices will be fused with \a mFuseTolerance tolerance.
    void SetParameters(unsigned int mMaxHullCount = 256,
                       unsigned int mMaxMergeHullCount = 256,
                       unsigned int mMaxHullVertices = 64,
                       float mConcavity = 0.2f,
                       float mSmallClusterThreshold = 0.0f,
                       float mFuseTolerance = 1e-9);

    /// Perform the convex decomposition.
    /// This operation is time consuming, and it may take a while to complete.
    /// Quality of the results can depend a lot on the parameters. Also, meshes
    /// with triangles that are not well oriented (normals always pointing outside)
    /// or with gaps/holes, may give wrong results.
    virtual int ComputeConvexDecomposition();

    /// 获取 number of computed hulls after the convex decomposition
    virtual unsigned int GetHullCount();

    /// 获取 n-th computed convex hull, by filling a MotionTriangleMesh object
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, geometry::MotionTriangleMesh& convextrimesh);

    /// 获取 n-th computed convex hull, by filling a vector of points of the vertexes of the n-th hull
    /// that is passed as a parameter.
    virtual bool GetConvexHullResult(unsigned int hullIndex, std::vector<MotionVector<double> >& convexhull);

    /// Save the computed convex hulls as a Wavefront file using the
    /// '.obj' fileformat, with each hull as a separate group.
    /// May throw exceptions if file locked etc.
    virtual void WriteConvexHullsAsWavefrontObj(MotionStreamOutAscii& mstream);

  private:
    HACD::HACD_API::Desc descriptor;
    HACD::HACD_API* gHACD;
    std::vector<MotionVector<double> > points;
    std::vector<MotionVector<int> > triangles;
    double fuse_tol;
};

/// @} motion_collision

}  // end namespace collision
}  // end namespace motion

#endif
