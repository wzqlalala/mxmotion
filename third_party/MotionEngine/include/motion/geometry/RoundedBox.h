#ifndef MOTION_C_ROUNDEDBOX_H
#define MOTION_C_ROUNDEDBOX_H

#include <cmath>

#include "motion/geometry/Volume.h"

namespace motion {
namespace geometry {

/// A rounded box (sphere-swept box) geometric object for collisions and 可视化.
class MotionApi MotionRoundedBox : public MotionVolume {
  public:
  public:
    MotionRoundedBox() : Size(VNULL), radsphere(0) {}
    MotionRoundedBox(const MotionVector<>& lengths, double radsphere) : Size(0.5 * lengths), radsphere(radsphere) {}
    ////MotionRoundedBox(const MotionVector<>& mC0, const MotionVector<>& mC1, const MotionVector<>& mC2, const MotionVector<>& mC3);
    MotionRoundedBox(const MotionRoundedBox& source);
    ~MotionRoundedBox() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionRoundedBox* Clone() const override { return new MotionRoundedBox(*this); }

    virtual GeometryType GetClassType() const override { return ROUNDED_BOX; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    /// Computes the baricenter of the box
    virtual MotionVector<> Baricenter() const override { return MotionVector<>(0); }

    /// Evaluate position in cube volume
    virtual void Evaluate(MotionVector<>& pos, const double parU, const double parV, const double parW) const override;

    /// This is a solid
    virtual int GetManifoldDimension() const override { return 3; }

    /// Access the size of the box: a vector with the
    /// three hemi-lengths (lengths divided by two!)
    MotionVector<>& GetSize() { return Size; }

    /// 获取 x y z lengths of this box (that is, double
    /// the Size values)
    MotionVector<> GetLengths() { return 2.0 * Size; }

    /// 设置 x y z lengths of this box (that is, double
    /// the Size values)
    void SetLengths(MotionVector<>& mlen) { Size = 0.5 * mlen; }

    // 获取 8 corner points, translated and rotated
    MotionVector<> GetP1() const;
    MotionVector<> GetP2() const;
    MotionVector<> GetP3() const;
    MotionVector<> GetP4() const;
    MotionVector<> GetP5() const;
    MotionVector<> GetP6() const;
    MotionVector<> GetP7() const;
    MotionVector<> GetP8() const;

    /// 获取 n-th corner point, with ipoint = 1...8
    MotionVector<> GetPn(int ipoint) const;

    /// 获取 volume (assuming no scaling in Rot matrix)
    double GetVolume() { return Size.x() * Size.y() * Size.z() * 8.0; };

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    MotionVector<> Size;   /// box halflengths
    double radsphere;  ///< radius of sweeping sphere
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionRoundedBox, 0)

}  // end namespace motion

#endif
