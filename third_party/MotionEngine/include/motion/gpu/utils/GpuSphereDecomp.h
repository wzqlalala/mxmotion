#pragma once

#include <string>
#include <vector>
#include <map>

#include "motion/core/Vector.h"
#include "motion/core/Matrix33.h"
#include "motion/geometry/Triangle.h"
#include "motion/geometry/TriangleMeshConnected.h"

namespace motion {
namespace gpu {

/// @addtogroup gpu_utils
/// @{

/// Decompose a given triangle mesh surface into a minimally-overlapping collection of spheres.
/// The mesh must be stored in OBJ format and must consist of only triangles.
/// 返回 number of spheres added as a result of the decomposition.
template <typename Real>
std::vector<MotionVector<Real>> MeshSphericalDecomposition(
    std::string objfilename,  ///< OBJ mesh file path
    MotionVector<Real> scaling,   ///< Scaling vector to apply to the mesh before decomposition
    MotionVector<Real> offset,    ///< Displacement to apply to the mesh before decomposition
    Real sphere_radius        ///< Radius to use for all spheres in the decomposition
) {
    std::vector<MotionVector<Real>> sphere_points;
    std::string mesh_filename = objfilename;
    geometry::MotionTriangleMeshConnected mesh;
    mesh.LoadWavefrontMesh(mesh_filename, true, false);
    mesh.Transform(offset, MotionMatrix33<>(MotionVector<>(scaling.x(), scaling.y(), scaling.z())));

    // For each triangle in the mesh, label the vertices as A,B,C
    // Fill in successive parallel lines starting at BC and advancing toward A
    int n_triangles_mesh = mesh.getNumTriangles();
    for (int i = 0; i < n_triangles_mesh; i++) {
        geometry::MotionTriangle tri = mesh.getTriangle(i);
        MotionVector<Real> A = tri.p1;
        MotionVector<Real> B = tri.p2;
        MotionVector<Real> C = tri.p3;

        // Order so that A has the smallest angle
        MotionVector<Real> ab = B - A;
        MotionVector<Real> ac = C - A;
        MotionVector<Real> bc = C - B;
        Real theta_A = std::abs(std::acos(ab.Dot(ac) / (ab.Length() * ac.Length())));
        Real theta_B = std::abs(std::acos(bc.Dot(-ab) / (bc.Length() * ab.Length())));
        Real theta_C = (Real)MOTION_PI - (theta_A + theta_B);

        int small_i = (theta_A <= theta_C) ? ((theta_A <= theta_B) ? 0 : 1) : ((theta_C <= theta_B) ? 2 : 1);

        std::map<int, MotionVector<float>> i_to_vertex;
        i_to_vertex[0] = A;
        i_to_vertex[1] = B;
        i_to_vertex[2] = C;

        A = i_to_vertex[small_i];
        B = i_to_vertex[(small_i + 1) % 3];
        C = i_to_vertex[(small_i + 2) % 3];

        MotionVector<Real> BC = C - B;
        BC.Normalize();

        MotionVector<Real> BA = A - B;
        BA.Normalize();

        MotionVector<Real> CA = A - C;
        CA.Normalize();

        MotionVector<Real> n_tilde = (-BA).Cross(BC);  // Right hand normal to the triangle plane
        MotionVector<Real> n = BC.Cross(n_tilde);      // normal to the triangle edge in the plane
        n.Normalize();

        const MotionVector<Real> B_star = B + (BC + BA) * sphere_radius;
        const MotionVector<Real> C_star = C + (CA - BC) * sphere_radius;

        // Endpoints of current working line
        MotionVector<Real> start = B_star;
        MotionVector<Real> end = C_star;

        // Fill parallel lines until the width is too small
        while ((start - end).Length() > 1.5 * sphere_radius) {
            Real L = (start - end).Length();
            int n_spheres_across = (int)std::ceil(L / (2.0 * sphere_radius));
            Real increment = L / n_spheres_across;

            for (Real j = 0; j <= n_spheres_across; j += 1.0) {
                sphere_points.push_back(start + j * increment * BC);
            }

            // Set next line to be 2r farther and project the endpoints
            // onto the sides of the triangle
            start = start + (-2 * sphere_radius / BA.Dot(n)) * BA;
            end = end + (-2 * sphere_radius / CA.Dot(n)) * CA;
        }

        // Fill remaining space as a single line to the last vertex
        MotionVector<Real> A_star = (start + end) * 0.5;
        MotionVector<Real> A_starA = (A - A_star);
        A_starA.Normalize();

        start = A_star;
        Real end_product = n.Dot(A);  // Defines the end condition plane at A
        while (start.Dot(n) > end_product) {
            sphere_points.push_back(start);
            start = start + A_starA * 2.0 * sphere_radius;
        }
    }

    return sphere_points;
}

/// @} gpu_utils

}  // namespace gpu
}  // namespace motion
