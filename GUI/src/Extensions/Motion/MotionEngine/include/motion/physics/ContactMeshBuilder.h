// =============================================================================
// PROJECT CHRONO - http://projectchrono.org
//
// Copyright (c) 2014 projectchrono.org
// All rights reserved.
//
// Use of this source code is governed by a BSD-style license that can be found
// in the LICENSE file at the top level of the distribution and at
// http://projectchrono.org/license-chrono.txt.
//
// =============================================================================
// Authors: Motion
// =============================================================================
//
// Utility class for binding external triangle mesh data (vertices + indices)
// to a rigid body for 3D contact.  The mesh is assumed to be defined in the
// body's reference frame and remains undeformed during the simulation.
//
// =============================================================================

#ifndef MOTION_CONTACT_MESH_BUILDER_H
#define MOTION_CONTACT_MESH_BUILDER_H

#include <memory>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix33.h"
#include "motion/core/Vector.h"
#include "motion/physics/MaterialSurface.h"

namespace motion {

class MotionBody;

/// Utility class for creating contact collision shapes from raw mesh data.
/// The external data is copied into an internal triangle mesh structure and
/// bound to the specified body.  During simulation the mesh follows the rigid
/// body motion and is used by the collision engine for automatic 3D contact
/// detection and force computation.
class MotionApi MotionContactMeshBuilder {
  public:
    /// Build a triangle mesh collision shape from raw vertex/index arrays and
    /// add it to the collision model of the given body.
    ///
    /// @param body            Target body (must already belong to a MotionSystem).
    /// @param material        Surface contact material (SMC or NSC).
    /// @param vertices        Vertex coordinate array, layout: xyzxyz..., size 3*num_vertices.
    /// @param num_vertices    Number of vertices.
    /// @param indices         Triangle index array, layout: i0,i1,i2,..., size 3*num_triangles.
    /// @param num_triangles   Number of triangles.
    /// @param is_static       If true, the body is assumed non-moving (can improve performance).
    /// @param is_convex       If true, a convex hull approximation is used (more robust for convex shapes).
    /// @param pos_offset      Position offset of the mesh origin in body reference frame.
    /// @param rot_offset      Rotation of the mesh in body reference frame.
    /// @return true on success.
    static bool AddMeshContact(
        std::shared_ptr<MotionBody> body,
        std::shared_ptr<MotionMaterialSurface> material,
        const double* vertices,
        int num_vertices,
        const int* indices,
        int num_triangles,
        bool is_static = false,
        bool is_convex = false,
        const MotionVector<double>& pos_offset = MotionVector<double>(),
        const MotionMatrix33<>& rot_offset = MotionMatrix33<double>(1));

    /// Convenience overload using std::vector.
    static bool AddMeshContact(
        std::shared_ptr<MotionBody> body,
        std::shared_ptr<MotionMaterialSurface> material,
        const std::vector<double>& vertices,
        const std::vector<int>& indices,
        bool is_static = false,
        bool is_convex = false,
        const MotionVector<double>& pos_offset = MotionVector<double>(),
        const MotionMatrix33<>& rot_offset = MotionMatrix33<double>(1));

    /// Build a triangle mesh collision shape from a Wavefront OBJ file.
    static bool AddMeshContactFromFile(
        std::shared_ptr<MotionBody> body,
        std::shared_ptr<MotionMaterialSurface> material,
        const std::string& obj_filename,
        bool is_static = false,
        bool is_convex = false,
        const MotionVector<double>& pos_offset = MotionVector<double>(),
        const MotionMatrix33<>& rot_offset = MotionMatrix33<double>(1));
};

}  // end namespace motion

#endif
