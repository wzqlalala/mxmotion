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
// Definition of a 3D contact pair between two bodies, similar to UG/NX
// "3D Contact" and ADAMS "CONTACT".  The contact uses triangle mesh collision
// shapes and the existing collision engine for automatic detection and force
// computation.
//
// =============================================================================

#ifndef MOTION_CONTACT_3D_H
#define MOTION_CONTACT_3D_H

#include <memory>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/physics/ContactMeshBuilder.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/MaterialSurfaceSMC.h"

namespace motion {

class MotionBody;
class MotionSystem;

/// Definition of a 3D contact pair between two rigid bodies.
///
/// This class mirrors the semantics of UG/NX "3D Contact" and ADAMS CONTACT:
/// two bodies are equipped with triangle mesh collision shapes and the physics
/// engine automatically detects collisions and computes normal/tangential
/// contact forces.
///
/// Typical usage:
/// \code
/// auto contact = motion_types::make_shared<MotionContact3D>("contact_1");
/// contact->SetBodyA(bodyA);
/// contact->SetBodyB(bodyB);
/// contact->SetMeshA(verticesA, numVA, indicesA, numTA);
/// contact->SetMeshB(verticesB, numVB, indicesB, numTB);
/// contact->SetNormalStiffness(1.0e6f);
/// contact->SetFriction(0.3f);
/// contact->Activate(system);
/// \endcode
class MotionApi MotionContact3D {
  public:
    MotionContact3D(const std::string& name);

    /// Set the two bodies participating in the contact.
    void SetBodyA(std::shared_ptr<MotionBody> body) { m_bodyA = body; }
    void SetBodyB(std::shared_ptr<MotionBody> body) { m_bodyB = body; }

    /// Get the two bodies participating in the contact.
    std::shared_ptr<MotionBody> GetBodyA() const { return m_bodyA; }
    std::shared_ptr<MotionBody> GetBodyB() const { return m_bodyB; }

    /// Set the mesh collision shape for body A from raw arrays.
    bool SetMeshA(const double* vertices,
                  int num_vertices,
                  const int* indices,
                  int num_triangles,
                  bool is_convex = false,
                  bool is_static = false);

    /// Set the mesh collision shape for body B from raw arrays.
    bool SetMeshB(const double* vertices,
                  int num_vertices,
                  const int* indices,
                  int num_triangles,
                  bool is_convex = false,
                  bool is_static = false);

    /// Convenience overloads using std::vector.
    bool SetMeshA(const std::vector<double>& vertices,
                  const std::vector<int>& indices,
                  bool is_convex = false,
                  bool is_static = false);
    bool SetMeshB(const std::vector<double>& vertices,
                  const std::vector<int>& indices,
                  bool is_convex = false,
                  bool is_static = false);

    /// Set mesh collision shape from Wavefront OBJ files.
    bool SetMeshAFromFile(const std::string& obj_file, bool is_convex = false, bool is_static = false);
    bool SetMeshBFromFile(const std::string& obj_file, bool is_convex = false, bool is_static = false);

    // ---- SMC contact parameters ----

    /// Set the normal contact stiffness [N/m].
    void SetNormalStiffness(float kn);
    /// Set the normal contact damping [N*s/m].
    void SetNormalDamping(float gn);
    /// Opt into F=max(0,K*delta^exponent-C*step3(delta/dmax)*normal_speed).
    /// dmax is full damping depth, not a deadband or allowed penetration.
    /// C is physical damping (no effective-mass multiplier); explicit K/C
    /// override the system normal material-property calculation for this pair.
    /// Units: K=force/length^exponent, C=force*time/length, dmax=length.
    /// Only valid for an SMC contact; tangential/friction settings are retained.
    void SetImpactNormalLaw(double stiffness, double damping, double exponent, double dmax);
    /// Set the tangential contact stiffness [N/m].
    void SetTangentialStiffness(float kt);
    /// Set the tangential contact damping [N*s/m].
    void SetTangentialDamping(float gt);

    /// Set Young's modulus [Pa] (SMC method).
    void SetYoungModulus(float E);
    /// Set Poisson's ratio (SMC method).
    void SetPoissonRatio(float nu);

    // ---- Common contact parameters ----

    /// Set the static friction coefficient.
    void SetStaticFriction(float mu_s);
    /// Set the kinetic friction coefficient.
    void SetKineticFriction(float mu_k);
    /// Set both static and kinetic friction to the same value.
    void SetFriction(float mu);

    /// Set the coefficient of restitution [0,1].
    void SetRestitution(float e);

    /// Set the contact method.
    /// This determines whether the underlying material is SMC or NSC.
    void SetContactMethod(MotionContactMethod method);
    MotionContactMethod GetContactMethod() const { return m_method; }

    /// Register the contact in the given system.
    /// This binds the meshes to the bodies and makes the collision engine aware
    /// of the pair.  The method must be called after both bodies, both meshes,
    /// and the material parameters have been set.
    bool Activate(MotionSystem& system);

    /// Return true if Activate() has already been called.
    bool IsActivated() const { return m_activated; }

    /// Access the internal contact material for advanced customization.
    std::shared_ptr<MotionMaterialSurface> GetMaterial() const { return m_material; }

    /// Access the contact name.
    const std::string& GetName() const { return m_name; }

  private:
    std::string m_name;
    std::shared_ptr<MotionBody> m_bodyA;
    std::shared_ptr<MotionBody> m_bodyB;
    std::shared_ptr<MotionMaterialSurface> m_material;
    MotionContactMethod m_method;

    bool m_meshA_set = false;
    bool m_meshB_set = false;
    bool m_activated = false;

    void CreateDefaultMaterial();
    bool BindMesh(std::shared_ptr<MotionBody> body,
                  const double* vertices,
                  int num_vertices,
                  const int* indices,
                  int num_triangles,
                  bool is_convex,
                  bool is_static,
                  bool& mesh_set_flag);
};

}  // end namespace motion

#endif
