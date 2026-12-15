#ifndef MOTION_INERTIAUTILS_H
#define MOTION_INERTIAUTILS_H

#include <cstdlib>

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"

namespace motion {

/// Class with some static functions that can be used to make
/// computations with inertia tensors

class MotionInertiaUtils {
  public:
    /// Given a cluster of bodies, each with local inertia tensor, and position and rotation respect
    /// to absolute coordinates, 计算 total mass, the barycenter and
    /// the inertia tensor of the cluster.
    /// Note: the resulting total inertia tensor is expressed in absolute coordinates
    /// Note: we assume that body masses are not overlapping
    /// Note: we assume that all local inertias are expressed in body local coords
    /// Note: we assume that all local inertias are expressed relative to body barycenter
    static void InertiaFromCluster(const std::vector<MotionVector<> >& positions,
                                   const std::vector<MotionMatrix33<> >& rotations,
                                   const std::vector<MotionMatrix33<> >& Jlocal,
                                   const std::vector<double>& masses,
                                   MotionMatrix33<>& totJ,
                                   double& totmass,
                                   MotionVector<>& baricenter) {
        assert(positions.size() == Jlocal.size());
        assert(positions.size() == masses.size());

        totmass = 0;
        totJ.setZero();
        baricenter = VNULL;

        // compute tot mass and baricenter position
        for (unsigned int i = 0; i < positions.size(); ++i) {
            baricenter = (baricenter * totmass + positions[i] * masses[i]) / (totmass + masses[i]);
            totmass += masses[i];
        }

        // compute inertia
        for (unsigned int i = 0; i < positions.size(); ++i) {
            // rotate ith tensor in absolute space
            MotionMatrix33<> R = rotations[i];
            MotionMatrix33<> Rt = rotations[i];
            Rt.transposeInPlace();
            MotionMatrix33<> absJ = R * Jlocal[i] * Rt;

            // Huygens-Steiner parallel axis theorem:

            MotionVector<> dist = positions[i] - baricenter;

            MotionMatrix33<> absJtranslated;
            absJtranslated = absJ;
            absJtranslated(0, 0) += masses[i] * (dist.Length2() - dist.x() * dist.x());
            absJtranslated(1, 1) += masses[i] * (dist.Length2() - dist.y() * dist.y());
            absJtranslated(2, 2) += masses[i] * (dist.Length2() - dist.z() * dist.z());
            absJtranslated(0, 1) += masses[i] * (-dist.x() * dist.y());
            absJtranslated(0, 2) += masses[i] * (-dist.x() * dist.z());
            absJtranslated(1, 2) += masses[i] * (-dist.y() * dist.z());
            // symmetric part
            absJtranslated(1, 0) = absJtranslated(0, 1);
            absJtranslated(2, 0) = absJtranslated(0, 2);
            absJtranslated(2, 1) = absJtranslated(1, 2);

            totJ += absJtranslated;
        }
    }

    /// Rotate an inertia tensor, given a rotation matrix R
    static void RotateInertia(const MotionMatrix33<> inertiaIn, const MotionMatrix33<> R, MotionMatrix33<>& inertiaOut) {
        MotionMatrix33<> Rt = R;
        Rt.transposeInPlace();
        inertiaOut = R * inertiaIn * Rt;
    }

    /// Translate an inertia tensor to a non-barycentric reference,
    /// given a displacement 'dist', using the Huygens-Steiner
    /// parallel axis theorem.
    static void TranslateInertia(const MotionMatrix33<> inertiaIn,
                                 const MotionVector<> dist,
                                 const double mass,
                                 MotionMatrix33<>& inertiaOut) {
        // Huygens-Steiner parallel axis theorem:
        inertiaOut = inertiaIn;
        inertiaOut(0, 0) += mass * (dist.Length2() - dist.x() * dist.x());
        inertiaOut(1, 1) += mass * (dist.Length2() - dist.y() * dist.y());
        inertiaOut(2, 2) += mass * (dist.Length2() - dist.z() * dist.z());
        inertiaOut(0, 1) += mass * (-dist.x() * dist.y());
        inertiaOut(0, 2) += mass * (-dist.x() * dist.z());
        inertiaOut(1, 2) += mass * (-dist.y() * dist.z());
        // symmetric part
        inertiaOut(1, 0) = inertiaOut(0, 1);
        inertiaOut(2, 0) = inertiaOut(0, 2);
        inertiaOut(2, 1) = inertiaOut(1, 2);
    }

    /// Compute principal moments of inertia and the principal axes.
    /// The principal moments of inertia are sorted in ascending order.
    /// The principal axes are returned as the columns of a 3x3 rotation matrix.
    static void PrincipalInertia(const MotionMatrix33<>& inertia,
                                 MotionVector<>& principal_inertia,
                                 MotionMatrix33<>& principal_axes) {
        MotionVectorN<double, 3> principal_I;
        inertia.SelfAdjointEigenSolve(principal_axes, principal_I);

        // Ensure the principal_axes represent a proper rotation matrix.
        // If the determinant is -1, flip the sign of one of the eigenvectors to obtain a proper rotation
        // (i.e. a transformation representing a right-handed rotation)
        if (principal_axes.determinant() < 0) {
            principal_axes.col(0) *= -1;
        }

        // 返回 principal moments of inertia in a MotionVector
        principal_inertia = principal_I;

        // Tests
        ////std::cout << "Input inertia matrix: J\n" << inertia << std::endl;
        ////std::cout << "Principal moments of inertia: I\n" << principal_I << std::endl;
        ////std::cout << "Principal axes: R\n" << principal_axes << std::endl;
        ////std::cout << "det(R) = " << principal_axes.determinant() << std::endl;
        ////std::cout << "Transform back: R * diag(I) * R'\n"
        ////          << principal_axes * MotionMatrix33<>(principal_inertia) * principal_axes.transpose() << std::endl;
    }
};

}  // end namespace motion

#endif
