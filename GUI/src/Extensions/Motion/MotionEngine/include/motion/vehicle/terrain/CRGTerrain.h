#ifndef CRGTERRAIN_H
#define CRGTERRAIN_H

#include "motion/assets/Color.h"
#include "motion/assets/TriangleMeshShape.h"

#include "motion/physics/Body.h"
#include "motion/physics/System.h"

#include "motion/core/BezierCurve.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// Concrete class for a (rigid) road loaded from an OpenCRG file.
/// This type of terrain can be used in conjunction with 轮胎模型s that perform their own collision detection
/// (e.g., MotionTMeasy MotionPac89, MotionPac02, MotionFiala).
class MOTION_VEHICLE_API CRGTerrain : public MotionTerrain {
  public:
    /// Construct a default CRGTerrain.
    /// The user should call optional Set methods and then Initialize.
    CRGTerrain(MotionSystem* system  ///< [in] pointer to the containing multibody system
    );

    /// Enable verbose messages from CRG (default : false).
    void EnableVerbose(bool val);

    /// 设置 road visualization mode (mesh or boundary lines).
    /// Default: mesh.
    void UseMeshVisualization(bool val) { m_use_vis_mesh = val; }

    /// Set coefficient of friction.
    /// The default value is 0.8
    void SetContactFrictionCoefficient(float friction_coefficient) { m_friction = friction_coefficient; }

    /// Initialize the CRGTerrain from the specified OpenCRG file.
    void Initialize(const std::string& crg_file  ///< [in] OpenCRG road specification file
    );

    ~CRGTerrain();

    /// 获取 terrain height below the specified location.
    virtual double GetHeight(const MotionVector<>& loc) const override;

    /// 获取 terrain normal at the point below the specified location.
    virtual MotionVector<> GetNormal(const MotionVector<>& loc) const override;

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// This coefficient of friction value may be used by certain 轮胎模型s to modify
    /// the tire characteristics, but it will have no effect on the interaction of the terrain
    /// with other objects (including 轮胎模型s that do not explicitly use it).
    /// For CRGTerrain, this function defers to the user-provided functor object
    /// of type MotionTerrain::FrictionFunctor, if one was specified.
    /// Otherwise, it returns the constant value specified at construction.
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const override;

    /// 获取 road center line as a Bezier curve.
    std::shared_ptr<MotionBezierCurve> GetRoadCenterLine();

    /// 获取 road left boundary as a Bezier curve.
    std::shared_ptr<MotionBezierCurve> GetRoadBoundaryLeft() const { return m_road_left; }

    /// 获取 road right boundary as a Bezier curve.
    std::shared_ptr<MotionBezierCurve> GetRoadBoundaryRight() const { return m_road_right; }

    /// 获取 road mesh.
    std::shared_ptr<geometry::MotionTriangleMeshConnected> GetMesh() const { return m_mesh; }

    /// Is the road a round course (closed loop)?
    bool IsPathClosed() { return m_isClosed; }

    /// Get length of the road.
    double GetLength() { return m_uend - m_ubeg; }

    /// Get width of the road.
    double GetWidth() { return m_vend - m_vbeg; }

    /// Get start heading (in radians), can be different from zero for georeferenced roads.
    double GetStartHeading();

    /// 获取 start position (location and orientation).
    /// This is the (x,y,z) road location at CRG parameters u=v=0.
    MotionCoordsys<> GetStartPosition();

    /// Get ground body (carries visualization assets).
    std::shared_ptr<MotionBody> GetGround() const { return m_ground; }

    /// Generate roadside posts left and right (optional)
    void SetRoadsidePostDistance(double dist) { m_post_distance = MotionClamp(dist, 0.0, 100.0); };

    /// Use a texture file, if mesh representation is desired (optional, should not be used with Irrlicht)
    void SetRoadTextureFile(std::string texFile);

    /// Export road mesh to Wavefront file.
    void ExportMeshWavefront(const std::string& out_dir);

    /// Export the patch mesh as a macro in a POV-Ray include file.
    void ExportMeshPovray(const std::string& out_dir);

    /// Export the road boundary curves as a macro in a POV-Ray include file.
    /// This function does nothing if using mesh visualization for the road.
    void ExportCurvesPovray(const std::string& out_dir);

  private:
    /// Build the graphical representation.
    void SetupLineGraphics();
    void SetupMeshGraphics();
    void GenerateMesh();
    void GenerateCurves();
    void SetRoadsidePosts();

    double m_post_distance; // 0 means no posts
    std::string m_texture_filename;
    bool m_use_texture; // if set, use a textured mesh

    std::shared_ptr<MotionBody> m_ground;  ///< ground body
    bool m_use_vis_mesh;               ///< mesh or boundary visual asset?
    float m_friction;                  ///< contact coefficient of friction

    std::string m_mesh_name;
    std::string m_curve_left_name;
    std::string m_curve_right_name;

    std::shared_ptr<geometry::MotionTriangleMeshConnected> m_mesh;  ///< mesh for visualization/export
    std::shared_ptr<MotionBezierCurve> m_road_left;                 ///< curve for left road boundary
    std::shared_ptr<MotionBezierCurve> m_road_right;                ///< curve for right road boundary

    bool m_isClosed;  ///< closed road profile?

    int m_dataSetId;
    int m_cpId;

    double m_uinc, m_ubeg, m_uend;  // increment, begin , end of longitudinal road coordinates
    double m_vinc, m_vbeg, m_vend;  // increment, begin , end of lateral road coordinates

    std::vector<double> m_v;  // vector with distinct v values, if m_vinc <= 0.01 m
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
