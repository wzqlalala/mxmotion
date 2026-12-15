#ifndef MOTION_VISUAL_SHAPE_FEA_H
#define MOTION_VISUAL_SHAPE_FEA_H

#include "motion/assets/Color.h"
#include "motion/assets/Glyphs.h"
#include "motion/assets/TriangleMeshShape.h"

namespace motion {

// Forward declarations
namespace fea {
class MotionMesh;
class MotionNodeFEAxyz;
class MotionNodeFEAxyzP;
class MotionElementBase;
}  // namespace fea

/// FEA mesh 可视化.
/// Adds to the containing visual model a trimesh and a glyphs visual shapes.
class MotionApi MotionVisualShapeFEA {
  public:
    enum class DataType {
        NONE,
        SURFACE,
        CONTACTSURFACES,
        LOADSURFACES,
        NODE_DISP_NORM,
        NODE_DISP_X,
        NODE_DISP_Y,
        NODE_DISP_Z,
        NODE_SPEED_NORM,
        NODE_SPEED_X,
        NODE_SPEED_Y,
        NODE_SPEED_Z,
        NODE_ACCEL_NORM,
        NODE_ACCEL_X,
        NODE_ACCEL_Y,
        NODE_ACCEL_Z,
        ELEM_STRAIN_VONMISES,
        ELEM_STRESS_VONMISES,
        ELEM_STRAIN_HYDROSTATIC,
        ELEM_STRESS_HYDROSTATIC,
        ELEM_BEAM_MX,
        ELEM_BEAM_MY,
        ELEM_BEAM_MZ,
        ELEM_BEAM_TX,
        ELEM_BEAM_TY,
        ELEM_BEAM_TZ,
        NODE_P,
        ANCF_BEAM_AX,
        ANCF_BEAM_BD,
    };

    enum class GlyphType {
        NONE,
        NODE_DOT_POS,
        NODE_CSYS,
        NODE_VECT_SPEED,
        NODE_VECT_ACCEL,
        ELEM_TENS_STRAIN,
        ELEM_TENS_STRESS,
        ELEM_VECT_DP,  // gradient field for Poisson problems (ex. heat flow if thermal FEM)
    };

  public:
    MotionVisualShapeFEA(std::shared_ptr<fea::MotionMesh> fea_mesh);

    ~MotionVisualShapeFEA() {}

    /// Access the referenced FEM mesh.
    fea::MotionMesh& GetMesh() { return *FEMmesh; }

    /// 返回 current data type to be plotted (speeds, forces, etc.).
    DataType GetFEMdataType() { return fem_data_type; }

    /// 设置 current data type to be plotted (speeds, forces, etc.).
    void SetFEMdataType(DataType mdata) { fem_data_type = mdata; }

    /// 返回 current data type to be drawn with glyphs.
    GlyphType GetFEMglyphType() { return fem_glyph; }

    /// 设置 current data type to be drawn with glyphs.
    void SetFEMglyphType(GlyphType mdata) { fem_glyph = mdata; }

    /// Set upper and lower values of the plotted variable for the colorscale plots.
    void SetColorscaleMinMax(double mmin, double mmax) {
        colorscale_min = mmin;
        colorscale_max = mmax;
    }

    /// 设置 scale for drawing the symbols for vectors, tensors, etc.
    void SetSymbolsScale(double mscale) { this->symbols_scale = mscale; }
    double GetSymbolsScale() { return this->symbols_scale; }

    /// 设置 thickness of symbols used for drawing the vectors, tensors, etc.
    void SetSymbolsThickness(double mthick) { this->symbols_thickness = mthick; }
    double GetSymbolsThickness() { return this->symbols_thickness; }

    /// 设置 resolution of beam triangulated drawing, along direction of beam.
    void SetBeamResolution(int mres) { this->beam_resolution = mres; }
    int GetBeamResolution() { return this->beam_resolution; }

    /// 设置 resolution of beam triangulated drawing, along the section
    /// (i.e. for circular section = number of points along the circle)
    void SetBeamResolutionSection(int mres) { this->beam_resolution_section = mres; }
    int GetBeamResolutionSection() { return this->beam_resolution_section; }

    /// 设置 resolution of shell triangulated drawing.
    void SetShellResolution(int mres) { this->shell_resolution = mres; }
    int GetShellResolution() { return this->shell_resolution; }

    /// Set shrinkage of elements during drawing.
    void SetShrinkElements(bool mshrink, double mfact) {
        this->shrink_elements = mshrink;
        shrink_factor = mfact;
    }

    /// 设置一个s wireframe 可视化.
    void SetWireframe(bool mwireframe) { this->wireframe = mwireframe; }

    /// Set backface cull speedup (default false).
    /// Must be set true for shells and in general where already double-sided twin triangles are used.
    void SetBackfaceCull(bool mbc) { this->backface_cull = mbc; }

    /// Set the Z buffer enable/disable, for 可视化 systems that support it (default: true).
    /// If hide = false, symbols will appear even if hidden by meshes/geometries.
    void SetZbufferHide(bool mhide) { this->zbuffer_hide = mhide; }

    /// Set color for SURFACE mode (also for wireframe lines).
    void SetDefaultMeshColor(MotionColor mcolor) { this->meshcolor = mcolor; }

    /// Set color for GlyphType::NONE mode or for wireframe lines.
    void SetDefaultSymbolsColor(MotionColor mcolor) { this->symbolscolor = mcolor; }

    /// Activate Gourad or Phong smoothing for faces of non-straight elements.
    /// Note: experimental feature.
    void SetSmoothFaces(bool msmooth) { this->smooth_faces = msmooth; }

    /// Draw the mesh in its underformed (reference) configuration.
    void SetDrawInUndeformedReference(bool mdu) { this->undeformed_reference = mdu; }

    /// Update the triangle 可视化 mesh so that it matches with the FEM mesh.
    void Update(MotionPhysicsItem* updater, const MotionFrame<>& frame);

  private:
    double ComputeScalarOutput(std::shared_ptr<fea::MotionNodeFEAxyz> mnode,
                               int nodeID,
                               std::shared_ptr<fea::MotionElementBase> melement);
    double ComputeScalarOutput(std::shared_ptr<fea::MotionNodeFEAxyzP> mnode,
                               int nodeID,
                               std::shared_ptr<fea::MotionElementBase> melement);
    MotionColor ComputeFalseColor(double in);
    void UpdateBuffers_Hex(std::shared_ptr<fea::MotionElementBase> element,
                           geometry::MotionTriangleMeshConnected& trianglemesh,
                           unsigned int& i_verts,
                           unsigned int& i_vnorms,
                           unsigned int& i_vcols,
                           unsigned int& i_triindex);

    std::shared_ptr<fea::MotionMesh> FEMmesh;

    DataType fem_data_type;
    GlyphType fem_glyph;

    double colorscale_min;
    double colorscale_max;

    double symbols_scale;
    double symbols_thickness;

    bool shrink_elements;
    double shrink_factor;

    bool wireframe;
    bool backface_cull;

    bool zbuffer_hide;

    bool smooth_faces;

    bool undeformed_reference;

    int beam_resolution;
    int beam_resolution_section;
    int shell_resolution;

    MotionColor meshcolor;
    MotionColor symbolscolor;

    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
    std::shared_ptr<MotionGlyphs> m_glyphs_shape;

    std::vector<int> normal_accumulators;

    friend class MotionVisualModel;
};

/// @} motion_fea

}  // end namespace motion

#endif
