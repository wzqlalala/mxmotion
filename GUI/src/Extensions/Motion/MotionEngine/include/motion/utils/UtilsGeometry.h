#ifndef MOTION_UTILS_GEOMETRY_H
#define MOTION_UTILS_GEOMETRY_H

#include <cmath>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"
#include "motion/core/Quaternion.h"
#include "motion/core/Mathematics.h"

#include "motion/collision/CollisionModel.h"

namespace motion {
namespace utils {

// -----------------------------------------------------------------------------
// These utility functions return the bounding radius of the corresponding
// shape. A sphere with this radius and centered at the origin of the frame
// defining the shape is a bounding sphere for that shape.
// -----------------------------------------------------------------------------
inline double CalcSphereBradius(double radius) {
    return radius;
}

inline double CalcEllipsoidBradius(const MotionVector<>& hdims) {
    return hdims.LengthInf();
}

inline double CalcBoxBradius(const MotionVector<>& hdims) {
    return hdims.Length();
}

inline double CalcCapsuleBradius(double radius, double hlen) {
    return hlen + radius;
}

inline double CalcCylinderBradius(double radius, double hlen) {
    return sqrt(hlen * hlen + radius * radius);
}

inline double CalcConeBradius(double radius, double hlen) {
    return sqrt(hlen * hlen + radius * radius);
}

inline double CalcRoundedCylinderBradius(double radius, double hlen, double srad) {
    return sqrt(hlen * hlen + radius * radius) + srad;
}

inline double CalcRoundedBoxBradius(const MotionVector<>& hdims, double srad) {
    return hdims.Length() + srad;
}

inline double CalcTorusBradius(double radius, double thickness) {
    return radius + thickness;
}

// -----------------------------------------------------------------------------
// These utility functions calculate the volume of the corresponding shape.
// -----------------------------------------------------------------------------
inline double CalcSphereVolume(double radius) {
    return (4.0 / 3.0) * MOTION_PI * radius * radius * radius;
}

inline double CalcEllipsoidVolume(const MotionVector<>& hdims) {
    return (4.0 / 3.0) * MOTION_PI * hdims.x() * hdims.y() * hdims.z();
}

inline double CalcBoxVolume(const MotionVector<>& hdims) {
    return 8.0 * hdims.x() * hdims.y() * hdims.z();
}

inline double CalcBiSphereVolume(double radius, double cDist) {
    double delta = 2 * radius - cDist;
    double cos_theta = (radius - 0.5 * delta) / radius;
    return (4.0 / 3.0) * MOTION_PI * radius * radius * radius * (1 + cos_theta);
}

inline double CalcCapsuleVolume(double radius, double hlen) {
    double tmp = radius * radius * hlen + (2.0 / 3.0) * radius * radius * radius;
    return 2.0 * MOTION_PI * tmp;
}

inline double CalcCylinderVolume(double radius, double hlen) {
    return 2.0 * MOTION_PI * radius * radius * hlen;
}

inline double CalcConeVolume(double radius, double len) {
    return MOTION_PI * radius * radius * len / 3.0;
}

inline double CalcRoundedCylinderVolume(double radius, double hlen, double srad) {
    double tmp = (radius + srad) * (radius + srad) * hlen + srad * (radius * radius + (2.0 / 3.0) * srad * srad) +
                 (MOTION_PI / 2.0 - 1.0) * radius * srad * srad;
    return 2.0 * MOTION_PI * tmp;
}

inline double CalcRoundedBoxVolume(const MotionVector<>& hdims, double srad) {
    return 8 * hdims.x() * hdims.y() * hdims.z() +
           2 * srad * (hdims.x() * hdims.y() + hdims.y() * hdims.z() + hdims.z() * hdims.x()) +
           (4.0 * MOTION_PI / 3.0) * srad * srad * srad;
}

inline double CalcTorusVolume(double radius, double thickness) {
    return 2 * MOTION_PI * MOTION_PI * thickness * thickness * radius;
}

// -----------------------------------------------------------------------------
// This utility function transforms the specified gyration tensor, assumed to
// be specified in a centroidal reference frame, to the 'parent' frame defined
// by the translation vector 'pos' and orientation 'rot' of the local frame.
// -----------------------------------------------------------------------------
inline void TransformGyration(MotionMatrix33<>& J, const MotionVector<>& pos, const MotionQuaternion<>& rot) {
    ////
    ////  TODO
    ////
}

// -----------------------------------------------------------------------------
// These utility functions calculate the gyration tensor of the corresponding
// shape, given its position and orientation.
// -----------------------------------------------------------------------------
inline MotionMatrix33<> CalcSphereGyration(double radius,
                                       const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                       const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    double Jxx = (2.0 / 5.0) * radius * radius;

    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = Jxx;
    J(1, 1) = Jxx;
    J(2, 2) = Jxx;

    TransformGyration(J, pos, rot);

    return J;
}

inline MotionMatrix33<> CalcEllipsoidGyration(const MotionVector<>& hdims,
                                          const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                          const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = (1.0 / 5.0) * (hdims.y() * hdims.y() + hdims.z() * hdims.z());
    J(1, 1) = (1.0 / 5.0) * (hdims.z() * hdims.z() + hdims.x() * hdims.x());
    J(2, 2) = (1.0 / 5.0) * (hdims.x() * hdims.x() + hdims.y() * hdims.y());

    TransformGyration(J, pos, rot);

    return J;
}

// Calculate the gyration tensor of a box. hdims is a vector of half dimensions of the box.
inline MotionMatrix33<> CalcBoxGyration(const MotionVector<>& hdims,
                                    const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                    const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = (1.0 / 3.0) * (hdims.y() * hdims.y() + hdims.z() * hdims.z());
    J(1, 1) = (1.0 / 3.0) * (hdims.z() * hdims.z() + hdims.x() * hdims.x());
    J(2, 2) = (1.0 / 3.0) * (hdims.x() * hdims.x() + hdims.y() * hdims.y());

    TransformGyration(J, pos, rot);

    return J;
}

// Calculate the gyration tensor of a bisphere, which is two identical spheres attached to
// each other. delta is the overlap length and radius is the radius of each sphere
inline MotionMatrix33<> CalcBiSphereGyration(double radius,
                                         double cDist,
                                         const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                         const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    // TODO: simple implementation for now

    double delta = 2 * radius - cDist;
    double cos_theta = (radius - 0.5 * delta) / radius;
    double z_prim = radius - 0.5 * delta;

    double comp1 = 0.4 * radius * radius * (1 + cos_theta);
    double comp2 = -0.2 * radius * radius * (1. / 3. * (-cos_theta * cos_theta * cos_theta - 1) + (1 + cos_theta));
    double comp3 = 2. / 3. * z_prim * z_prim * (1 + cos_theta);
    double comp4 = 0.5 * radius * z_prim * sqrt(1 - cos_theta * cos_theta);
    double numerator = 2 * (comp1 + comp2 + comp3 + comp4);
    double denominator = 4. / 3. * (1 + cos_theta);
    double Jxx = numerator / denominator;
    double Jyy = 0.6 * radius * radius * (1. / 3. * (-cos_theta * cos_theta * cos_theta - 1) + (1 + cos_theta)) /
                 (1 + cos_theta);

    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = Jxx;
    J(1, 1) = Jyy;
    J(2, 2) = Jxx;

    TransformGyration(J, pos, rot);

    return J;
}

// Calculate the gyration tensor of a capsule. hlen is the half length of the cylindrical part and radius
// is the radius of the spherical part
inline MotionMatrix33<> CalcCapsuleGyration(double radius,
                                        double hlen,
                                        const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                        const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    double massRatio = 1.5 * hlen / radius;
    double cmDist = hlen + 3.0 / 8 * radius;
    double Ixx = massRatio / (1 + massRatio) * (1.0 / 12.0) * (3 * radius * radius + 4 * hlen * hlen) +
                 1 / (1 + massRatio) * (0.259 * radius * radius + cmDist * cmDist);
    double Iyy = massRatio / (1 + massRatio) * (1.0 / 2.0) * (radius * radius) +
                 1 / (1 + massRatio) * (2.0 / 5.0) * (radius * radius);

    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = Ixx;
    J(1, 1) = Iyy;
    J(2, 2) = Ixx;

    TransformGyration(J, pos, rot);

    return J;
}

// Calculate the gyration tensor of a cylinder. hlen is the half length of the cylindrical part and radius
// is the base radius
inline MotionMatrix33<> CalcCylinderGyration(double radius,
                                         double hlen,
                                         const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                         const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = (1.0 / 12.0) * (3 * radius * radius + 4 * hlen * hlen);
    J(1, 1) = (1.0 / 2.0) * (radius * radius);
    J(2, 2) = (1.0 / 12.0) * (3 * radius * radius + 4 * hlen * hlen);

    TransformGyration(J, pos, rot);

    return J;
}

// Calculate the gyration tensor of a cone. len is the length of the cone axis and radius
// is the base radius
inline MotionMatrix33<> CalcConeGyration(double radius,
                                     double len,
                                     const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                     const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    double Ixx = (3.0 / 80.0) * (len * len) + (3.0 / 20.0) * (radius * radius);

    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = Ixx;
    J(1, 1) = (3.0 / 10.0) * (radius * radius);
    J(2, 2) = Ixx;

    TransformGyration(J, pos, rot);

    return J;
}

inline MotionMatrix33<> CalcRoundedCylinderGyration(double radius,
                                                double hlen,
                                                double srad,
                                                const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                                const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    double modifiedRadius = radius + srad;
    double modifiedHlen = hlen + srad;

    MotionMatrix33<> J;
    J.setZero();
    //// TODO: for now, use the gyration of the offset cylinder
    J(0, 0) = (1.0 / 12.0) * (3 * modifiedRadius * modifiedRadius + 4 * modifiedHlen * modifiedHlen);
    J(1, 1) = (1.0 / 2.0) * (modifiedRadius * modifiedRadius);
    J(2, 2) = (1.0 / 12.0) * (3 * modifiedRadius * modifiedRadius + 4 * modifiedHlen * modifiedHlen);

    TransformGyration(J, pos, rot);

    return J;
}

inline MotionMatrix33<> CalcRoundedBoxGyration(const MotionVector<>& hdims,
                                           double srad,
                                           const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                           const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    MotionVector<> modifiedHdims = hdims + MotionVector<>(srad, srad, srad);

    MotionMatrix33<> J;
    J.setZero();
    //// TODO: for now, use the gyration of the offset box
    J(0, 0) = (1.0 / 3.0) * (modifiedHdims.y() * modifiedHdims.y() + modifiedHdims.z() * modifiedHdims.z());
    J(1, 1) = (1.0 / 3.0) * (modifiedHdims.z() * modifiedHdims.z() + modifiedHdims.x() * modifiedHdims.x());
    J(2, 2) = (1.0 / 3.0) * (modifiedHdims.x() * modifiedHdims.x() + modifiedHdims.y() * modifiedHdims.y());

    TransformGyration(J, pos, rot);

    return J;
}

inline MotionMatrix33<> CalcTorusGyration(double radius,
                                      double thickness,
                                      const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                      const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0)) {
    MotionMatrix33<> J;
    J.setZero();
    J(0, 0) = (5.0 / 8.0) * (thickness * thickness) + (1.0 / 2.0) * (radius * radius);
    J(1, 1) = (3.0 / 4.0) * (thickness * thickness) + (radius * radius);
    J(2, 2) = (5.0 / 8.0) * (thickness * thickness) + (1.0 / 2.0) * (radius * radius);

    TransformGyration(J, pos, rot);

    return J;
}

}  // end namespace utils
}  // end namespace motion

#endif
