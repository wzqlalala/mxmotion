#ifndef MOTION_GLYPHS_H
#define MOTION_GLYPHS_H

#include "motion/assets/Color.h"
#include "motion/assets/VisualShape.h"
#include "motion/core/Matrix.h"

namespace motion {

/// 类： referencing a set of 'glyphs', that are simple symbols
/// such as arrows or points to be drawn for showing vector directions etc.
/// Remember that depending on the type of 可视化 system
/// (POVray, Irrlicht,etc.) this asset might not be supported.
class MotionApi MotionGlyphs : public MotionVisualShape {
  public:
    enum eCh_GlyphType { GLYPH_POINT = 0, GLYPH_VECTOR, GLYPH_COORDSYS };

    MotionGlyphs();
    ~MotionGlyphs() {}

    /// 获取 way that glyphs must be rendered
    eCh_GlyphType GetDrawMode() const { return draw_mode; }

    /// 设置 way that glyphs must be rendered
    void SetDrawMode(eCh_GlyphType mmode) { draw_mode = mmode; }

    /// Resize the vectors of data so that memory management is faster
    /// than calling SetGlyphPoint() etc. by starting with zero size vectors
    /// that will be inflated when needed..
    void Reserve(unsigned int n_glyphs);

    /// 获取 number of glyphs
    size_t GetNumberOfGlyphs() const { return points.size(); }

    /// 获取 'size' (thickness of symbol, depending on the rendering
    /// system) of the glyph symbols
    double GetGlyphsSize() const { return size; }

    /// 设置 'size' (thickness of symbol, depending on the rendering
    /// system) of the glyph symbols
    void SetGlyphsSize(double msize) { size = msize; }

    // 设置 Z buffer enable/disable (for those rendering systems that can do this)
    // If hide= false, symbols will appear even if hidden by other geometries. Default true.
    void SetZbufferHide(bool mhide) { this->zbuffer_hide = mhide; }
    bool GetZbufferHide() const { return this->zbuffer_hide; }

    /// Fast method to set a glyph for GLYPH_POINT draw mode.
    /// If the id is more than the reserved amount of glyphs (see Reserve() ) the vectors are inflated.
    void SetGlyphPoint(unsigned int id, MotionVector<> mpoint, MotionColor mcolor = MotionColor(1, 0, 0));

    /// Fast method to set a glyph for GLYPH_VECTOR draw mode.
    /// If the id is more than the reserved amount of glyphs (see Reserve() ) the vectors are inflated.
    void SetGlyphVector(unsigned int id, MotionVector<> mpoint, MotionVector<> mvector, MotionColor mcolor = MotionColor(1, 0, 0));

    /// Fast method to set a glyph for GLYPH_COORDSYS draw mode.
    /// If the id is more than the reserved amount of glyphs (see Reserve() ) the csys are inflated.
    void SetGlyphCoordsys(unsigned int id, MotionCoordsys<> mcoord);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    /// @cond
    MOTION_ENUM_MAPPER_BEGIN(eCh_GlyphType);
    MOTION_ENUM_VAL(GLYPH_POINT);
    MOTION_ENUM_VAL(GLYPH_VECTOR);
    MOTION_ENUM_VAL(GLYPH_COORDSYS);
    MOTION_ENUM_MAPPER_END(eCh_GlyphType);
    /// @endcond

    std::vector<MotionVector<double> > points;
    std::vector<MotionColor> colors;

    // optional attrs
    std::vector<MotionVector<double> > vectors;
    std::vector<MotionQuaternion<double> > rotations;

  private:
    eCh_GlyphType draw_mode;
    double size;
    bool zbuffer_hide;
};

MOTION_CLASS_VERSION(MotionGlyphs, 0)

}  // end namespace motion

#endif
