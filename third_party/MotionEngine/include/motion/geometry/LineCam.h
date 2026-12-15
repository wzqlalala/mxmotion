#ifndef MOTION_C_LINECAM_H
#define MOTION_C_LINECAM_H

#include <cmath>

#include "motion/geometry/Line.h"
#include "motion/functions/Function.h"

namespace motion {
namespace geometry {

/// For MotionLineCam: types of cams
enum eChCamType {
    CAM_TYPE_SLIDEFOLLOWER = 0,
    CAM_TYPE_ROTATEFOLLOWER,
    CAM_TYPE_ECCENTRICFOLLOWER,
    CAM_TYPE_FLAT,
    CAM_TYPE_FLATOSCILLATE,
};

/// @cond
MOTION_ENUM_MAPPER_BEGIN(eChCamType);
MOTION_ENUM_VAL(CAM_TYPE_SLIDEFOLLOWER);
MOTION_ENUM_VAL(CAM_TYPE_ROTATEFOLLOWER);
MOTION_ENUM_VAL(CAM_TYPE_ECCENTRICFOLLOWER);
MOTION_ENUM_VAL(CAM_TYPE_FLAT);
MOTION_ENUM_VAL(CAM_TYPE_FLATOSCILLATE);
MOTION_ENUM_MAPPER_END(eChCamType);
/// @endcond

/// Geometric object describing the profile of a cam.
/// The shape of a cam is specified through a MotionFunction which defines the motion law of the follower.
class MotionApi MotionLineCam : public MotionLine {
  private:
    eChCamType type;                  ///< type of cam
    std::shared_ptr<MotionFunction> law;  ///< follower motion law
    double phase;                     ///< 0..2PI  phase (rotation). Def=0, neutral position

    double Rb;  ///< base radius
    double Rr;  ///< radius of contact wheel

    double p;   ///< length of rotating mover
    double d;   ///< distance center of cam - center of rotation of mover
    double b0;  ///< initial rotation for mover

    double e;  ///< eccentricity of sliding follower
    double s;  ///< distance of sliding follower

    bool negative;  ///< negative cam: for desmodromic stuff, (cam is also Y or X mirrored, depend.on type )
    bool internal;  ///< follower roller is inside the cam

    MotionVector<> center;  ///< center of cam in space (def.alignment on xy plane)

  public:
    MotionLineCam();
    MotionLineCam(const MotionLineCam& source);
    ~MotionLineCam() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLineCam* Clone() const override { return new MotionLineCam(*this); }

    /// Get the class type as unique 数值 ID.
    /// Each inherited class must return an unique ID.
    virtual GeometryType GetClassType() const override { return LINE_CAM; }

    virtual bool Get_closed() const override { return true; }
    virtual void Set_closed(bool mc) override {}

    void Set_Phase(double mf) { phase = mf; }
    double Get_Phase() const { return phase; }

    /// Base radius of cam
    void Set_Rb(double mrb);
    double Get_Rb() const { return Rb; }

    /// Radius of contact wheel
    void Set_Rr(double mrr) { Rr = mrr; }
    double Get_Rr() const { return Rr; }

    /// The motion law, as a MotionFunction.
    void Set_motion_law(std::shared_ptr<MotionFunction> mlaw) { law = mlaw; }

    std::shared_ptr<MotionFunction> Get_motion_law() const { return law; }

    /// Type of cam (see the eChCamType enum values below).
    void Set_type(eChCamType mt) { type = mt; }
    eChCamType Get_type() const { return type; }

    /// position of center of cam in 3d space.
    void Set_center(MotionVector<> mc) { center = mc; }
    MotionVector<> Get_center() const { return center; }

    /// If true, creates a negative cam.
    void Set_Negative(bool val) { negative = val; }
    bool Get_Negative() const { return negative; }

    /// If true, creates an internal cam.
    void Set_Internal(bool val) { internal = val; }
    bool Get_Internal() const { return internal; }

    /// 设置 data for the rotating follower (length, distance from cam center, initial phase mb0)
    void Set_rotating_follower(double mp, double md, double mb0);
    double Get_p() const { return p; }
    double Get_d() const { return d; }
    double Get_b0() const { return b0; }

    /// 设置 data for the sliding follower (if eccentric, with me eccentricity)
    void Set_sliding_eccentrical(double me) { e = me; };
    double Get_e() const { return e; }
    double Get_s() const { return sqrt(Rb * Rb - e * e); }

    /// 设置 data for the flat rotating follower (length, distance from cam center, initial phase mb0)
    void Set_flat_oscillate(double me, double md, double mb0);

    /// Evaluate at once all important properties of cam,
    /// function of rotation 'par'
    /// (par in range 0..1, since 1 means 360?):
    /// Gets point res, pressure angle g, curvature radius q.
    void EvaluateCamPoint(double par, MotionVector<>& res, double& g, double& q) const;

    /// Curve evaluation.
    /// Given a parameter "u", finds position on line of the
    /// kind p=p(u); note that u is in the range 0...1, to make a complete cycle along the cam
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// Weight evaluation.
    /// Given that the shape is defined by a Ch_function, the
    /// returned weight is the weight of the function (Ch_function_sequence can
    /// have different 'weight' values depending on the function segment)
    double Get_weight(double par) const { return law->Get_weight(par * 2 * MOTION_PI); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLineCam, 0)

}  // end namespace motion

#endif
