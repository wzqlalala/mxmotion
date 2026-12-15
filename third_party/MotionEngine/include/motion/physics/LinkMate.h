#ifndef MOTION_LINKMATE_H
#define MOTION_LINKMATE_H

#include "motion/physics/Link.h"
#include "motion/physics/LinkMask.h"

namespace motion {

class MotionMarker;

/// 基类 for all 'simple' constraints between
/// two frames attached to two bodies. These constraints
/// can correspond to the typical 'mating' conditions that
/// are created in assemblies of 3D CAD tools (parallel
/// axis, or face-to-face, etc.).
/// Note that most of the MotionLinkMate constraints can be
/// done also with the constraints inherited from MotionLinkLock...
/// but in case of links of the MotionLinkLock class they
/// reference two MotionMarker objects, tht can also move, but
/// this is could be an unnecessary complication in most cases.

class MotionApi MotionLinkMate : public MotionLink {
  public:
    MotionLinkMate() {}
    MotionLinkMate(const MotionLinkMate& other) : MotionLink(other) {}
    virtual ~MotionLinkMate() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMate* Clone() const override { return new MotionLinkMate(*this); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMate, 0)

// -----------------------------------------------------------------------------

/// Generic mate constraint, where one can select which DOFs must be constrained
/// between two frames attached to the two bodies.

class MotionApi MotionLinkMateGeneric : public MotionLinkMate {
  public:
    using MotionConstraintVectorX = Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor, 6, 1>;

    MotionLinkMateGeneric(bool mc_x = true,
                      bool mc_y = true,
                      bool mc_z = true,
                      bool mc_rx = true,
                      bool mc_ry = true,
                      bool mc_rz = true);
    MotionLinkMateGeneric(const MotionLinkMateGeneric& other);
    virtual ~MotionLinkMateGeneric();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateGeneric* Clone() const override { return new MotionLinkMateGeneric(*this); }

    /// 获取 link coordinate system, expressed relative to Body2 (the 'master'
    /// body). This represents the 'main' reference of the link: reaction forces
    /// are expressed in this coordinate system.
    /// (It is the coordinate system of the contact plane relative to Body2)
    virtual MotionCoordsys<> GetLinkRelativeCoords() override { return frame2.GetCoord(); }

    /// 获取 reference frame (expressed in and relative to the absolute frame) of the visual model.
    /// For a MotionLinkMate, this returns the absolute coordinate system of the second body.
    virtual MotionFrame<> GetVisualModelFrame(unsigned int nclone = 0) override { return frame2 >> *GetBody2(); }

    /// Access the coordinate system considered attached to body1.
    /// Its position is expressed in the coordinate system of body1.
    MotionFrame<>& GetFrame1() { return frame1; }
    // MotionFrame<>& GetFrame1Abs() { return frame1 >> *Body1; }

    /// Access the coordinate system considered attached to body2.
    /// Its position is expressed in the coordinate system of body2.
    MotionFrame<>& GetFrame2() { return frame2; }

    // 显式绑定安装 marker，保留当前约束坐标架相对 marker 的安装变换。
    virtual void SetMarkers(const std::shared_ptr<MotionMarker>& marker1,
                            const std::shared_ptr<MotionMarker>& marker2);

    bool IsConstrainedX() const { return c_x; }
    bool IsConstrainedY() const { return c_y; }
    bool IsConstrainedZ() const { return c_z; }
    bool IsConstrainedRx() const { return c_rx; }
    bool IsConstrainedRy() const { return c_ry; }
    bool IsConstrainedRz() const { return c_rz; }

    /// Sets which movements (of frame 1 respect to frame 2) are constrained
    void SetConstrainedCoords(bool mc_x, bool mc_y, bool mc_z, bool mc_rx, bool mc_ry, bool mc_rz);

    /// Initialize the generic mate, given the two bodies to be connected, and the absolute position of
    /// the mate (the two frames to connect on the bodies will be initially coincindent to that frame).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            MotionFrame<> mabsframe                   ///< mate frame, in abs. coordinate
    );

    /// Initialize the generic mate, given the two bodies to be connected, the positions of the two frames
    /// to connect on the bodies (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionFrame<> mframe1,                    ///< slave frame 1 (rel. or abs.)
                            MotionFrame<> mframe2                     ///< master frame 2 (rel. or abs.)
    );

    /// Initialization based on passing two vectors (point + dir) on the two bodies, which will represent the X axes of
    /// the two frames (Y and Z will be built from the X vector via Gram Schmidt orthonormalization).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< origin of slave frame 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< origin of master frame 2 (rel. or abs.)
                            MotionVector<> mnorm1,                    ///< X axis of slave plane 1 (rel. or abs.)
                            MotionVector<> mnorm2                     ///< X axis of master plane 2 (rel. or abs.)
    );

    //
    // UPDATING FUNCTIONS
    //

    /// Override _all_ time, jacobian etc. updating.
    virtual void Update(double mtime, bool update_assets = true) override;

    /// If some constraint is redundant, return to normal state
    virtual int RestoreRedundant() override;

    /// User can use this to enable/disable all the constraint of
    /// the link as desired.
    virtual void SetDisabled(bool mdis) override;

    /// Ex:3rd party software can set the 'broken' status via this method
    virtual void SetBroken(bool mon) override;

    virtual int GetDOC() override { return ndoc; }
    virtual int GetDOC_c() override { return ndoc_c; }
    virtual int GetDOC_d() override { return ndoc_d; }

	// LINK VIOLATIONS
    // 获取 constraint violations, i.e. the residual of the constraint equations and their time derivatives (TODO)

    /// Link violation (residuals of the link constraint equations).
    virtual MotionVectorDynamic<> GetConstraintViolation() const override { return C; }

    //
    // STATE FUNCTIONS
    //

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;
    virtual void IntToDescriptor(const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const MotionVectorDynamic<>& R,
                                 const unsigned int off_L,
                                 const MotionVectorDynamic<>& L,
                                 const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,
                                   MotionStateDelta& v,
                                   const unsigned int off_L,
                                   MotionVectorDynamic<>& L) override;

    //
    // SOLVER INTERFACE
    //

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsBiLoad_Qc(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    void UpdateMarkerJacobians(const MotionConstraintVectorX& velocity,
                               const MotionConstraintVectorX& acceleration);
    std::shared_ptr<MotionMarker> bound_marker1;
    std::shared_ptr<MotionMarker> bound_marker2;
    MotionFrame<> frame_in_marker1;
    MotionFrame<> frame_in_marker2;
    MotionConstraintVectorX Ct;
    MotionConstraintVectorX Qc;

    void SetupLinkMask();
    void ChangedLinkMask();

    MotionFrame<> frame1; // marker��1�ھֲ�����ϵ�µ�λ�ã�����1������Ϊԭ�㣩
    MotionFrame<> frame2; // marker��2�ھֲ�����ϵ�µ�λ�ã�����2������Ϊԭ�㣩

    // ��¼��ʼλ�ã�����������϶�Ĳ���
    MotionFrame<> frame_ref;

    bool c_x;
    bool c_y;
    bool c_z;
    bool c_rx;
    bool c_ry;
    bool c_rz;

    int ndoc;    ///< number of DOC, degrees of constraint
    int ndoc_c;  ///< number of DOC, degrees of constraint (only bilaterals)
    int ndoc_d;  ///< number of DOC, degrees of constraint (only unilaterals)

    MotionLinkMask mask;

    MotionConstraintVectorX C;  ///< residuals
};

MOTION_CLASS_VERSION(MotionLinkMateGeneric, 0)

// -----------------------------------------------------------------------------

/// Mate constraint of plane-to-plane type. This correspond to the
/// typical planar face vs planar face mating used in 3D CAD assemblies.
/// The planes are defined by the Y and Z axes of the two frames.

class MotionApi MotionLinkMatePlane : public MotionLinkMateGeneric {
  protected:
    bool flipped;
    double separation;

  public:
    MotionLinkMatePlane() : MotionLinkMateGeneric(true, false, false, false, true, true), flipped(false), separation(0) {}
    MotionLinkMatePlane(const MotionLinkMatePlane& other);
    ~MotionLinkMatePlane() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMatePlane* Clone() const override { return new MotionLinkMatePlane(*this); }

    /// Tell if the two normals must be opposed (flipped=false) or must have the same verse (flipped=true)
    void SetFlipped(bool doflip);
    bool IsFlipped() const { return flipped; }

    /// 设置 distance between the two planes, in normal direction
    void SetSeparation(double msep) { separation = msep; }
    /// 获取 requested distance between the two planes, in normal direction
    double GetSeparation() const { return separation; }

    /// Specialized initialization for plane-plane mate, given the two bodies to be connected, two points on the two
    /// faces, two normals on the faces (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< point on slave plane 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< point on master plane 2 (rel. or abs.)
                            MotionVector<> mnorm1,                    ///< normal of slave plane 1 (rel. or abs.)
                            MotionVector<> mnorm2                     ///< normal of master plane 2 (rel. or abs.)
                            ) override;

    /// Override _all_ time, jacobian etc. updating, inheriting parent but also adding the effect of separation
    virtual void Update(double mtime, bool update_assets = true) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMatePlane, 0)

// -----------------------------------------------------------------------------

/// Mate constraint of coaxial type. This correspond to the
/// typical cylinder-vs-cylinder mating used in 3D CAD assemblies.
/// The two coaxial axes are the X axes of the two frames.

class MotionApi MotionLinkMateCoaxial : public MotionLinkMateGeneric {
  protected:
    bool flipped;

  public:
    MotionLinkMateCoaxial() : MotionLinkMateGeneric(false, true, true, false, true, true), flipped(false) {}
    MotionLinkMateCoaxial(const MotionLinkMateCoaxial& other);
    virtual ~MotionLinkMateCoaxial() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateCoaxial* Clone() const override { return new MotionLinkMateCoaxial(*this); }

    /// Tell if the two axes must be opposed (flipped=false) or must have the same verse (flipped=true)
    void SetFlipped(bool doflip);
    bool IsFlipped() const { return flipped; }

    /// Specialized initialization for coaxial mate, given the two bodies to be connected, two points, two directions
    /// (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< point on slave axis 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< point on master axis 2 (rel. or abs.)
                            MotionVector<> mdir1,                     ///< direction of slave axis 1 (rel. or abs.)
                            MotionVector<> mdir2                      ///< direction of master axis 2 (rel. or abs.)
                            ) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMateCoaxial, 0)

// -----------------------------------------------------------------------------

/// Mate constraint of spherical type. This correspond to the
/// typical point-on-point or spherical joint mating used in 3D CAD assemblies.

class MotionApi MotionLinkMateSpherical : public MotionLinkMateGeneric {
  public:
    MotionLinkMateSpherical() : MotionLinkMateGeneric(true, true, true, false, false, false) {}
    MotionLinkMateSpherical(const MotionLinkMateSpherical& other);
    virtual ~MotionLinkMateSpherical() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateSpherical* Clone() const override { return new MotionLinkMateSpherical(*this); }

    using MotionLinkMateGeneric::Initialize;

    /// Specialized initialization for coincident mate, given the two bodies to be connected, and two points
    /// (each expressed in body or abs. coordinates). 
    void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                    std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                    bool pos_are_relative,                ///< true: following pos. are relative to bodies.
                    MotionVector<> mpt1,                      ///< point slave 1 (rel. or abs.)
                    MotionVector<> mpt2                       ///< point master 2 (rel. or abs.)
    );
};

MOTION_CLASS_VERSION(MotionLinkMateSpherical, 0)

// -----------------------------------------------------------------------------

/// Mate constraining distance of origin of frame B respect to X axis of frame A.

class MotionApi MotionLinkMateXdistance : public MotionLinkMateGeneric {
  protected:
    double distance;

  public:
    MotionLinkMateXdistance() : MotionLinkMateGeneric(true, false, false, false, false, false), distance(0) {}
    MotionLinkMateXdistance(const MotionLinkMateXdistance& other);
    virtual ~MotionLinkMateXdistance() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateXdistance* Clone() const override { return new MotionLinkMateXdistance(*this); }

    /// 设置 distance on X of frame 2
    void SetDistance(double msep) { distance = msep; }
    /// 获取 requested distance on X of frame 2
    double GetDistance() const { return distance; }

    using MotionLinkMateGeneric::Initialize;

    /// Specialized initialization for X distance mate, given the two bodies to be connected, and two points
    /// (each expressed in body or abs. coordinates).
    void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                    std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                    bool pos_are_relative,                ///< true: following pos. are relative to bodies
                    MotionVector<> mpt1,                      ///< point slave 1 (rel. or abs.)
                    MotionVector<> mpt2,                      ///< point master 2 (rel. or abs.)
                    MotionVector<> mdir2                      ///< direction of master axis 2 (rel. or abs.)
    );

    /// Override _all_ time, jacobian etc. updating, inheriting parent but also adding the effect of separation
    virtual void Update(double mtime, bool update_assets = true) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMateXdistance, 0)

// -----------------------------------------------------------------------------

/// Mate constraint of parallel type. This correspond to the
/// typical axis-is-parallel-to-axis (or edge to edge, etc.) mating
/// used in 3D CAD assemblies. The axes to be kept parallel are
/// the two X axes of the two frames.

class MotionApi MotionLinkMateParallel : public MotionLinkMateGeneric {
  protected:
    bool flipped;

  public:
    MotionLinkMateParallel() : MotionLinkMateGeneric(false, false, false, false, true, true), flipped(false) {}
    MotionLinkMateParallel(const MotionLinkMateParallel& other);
    virtual ~MotionLinkMateParallel() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateParallel* Clone() const override { return new MotionLinkMateParallel(*this); }

    /// Tell if the two axes must be opposed (flipped=false) or must have the same verse (flipped=true)
    void SetFlipped(bool doflip);
    bool IsFlipped() const { return flipped; }

    /// Specialized initialization for parallel mate, given the two bodies to be connected, two points and two
    /// directions (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< point on slave axis 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< point on master axis 2 (rel. or abs.)
                            MotionVector<> mdir1,                     ///< direction of slave axis 1 (rel. or abs.)
                            MotionVector<> mdir2                      ///< direction of master axis 2 (rel. or abs.)
                            ) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMateParallel, 0)

// -----------------------------------------------------------------------------

/// Mate constraint of orthogonal type. This correspond to the
/// typical axis-is-orthogonal-to-axis (or edge to edge, etc.) mating
/// used in 3D CAD assemblies. The the two X axes of the two frames
/// are aligned to the cross product of the two directions.

class MotionApi MotionLinkMateOrthogonal : public MotionLinkMateGeneric {
  protected:
    MotionVector<> reldir1;
    MotionVector<> reldir2;
    MotionVector<> marker_dir1;
    MotionVector<> marker_dir2;

  public:
    MotionLinkMateOrthogonal()
        : MotionLinkMateGeneric(false, false, false, true, false, false), reldir1(VECT_X), reldir2(VECT_Y) {}
    MotionLinkMateOrthogonal(const MotionLinkMateOrthogonal& other);
    virtual ~MotionLinkMateOrthogonal() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateOrthogonal* Clone() const override { return new MotionLinkMateOrthogonal(*this); }

    void SetMarkers(const std::shared_ptr<MotionMarker>& marker1,
                    const std::shared_ptr<MotionMarker>& marker2) override;

    /// Specialized initialization for orthogonal mate, given the two bodies to be connected, two points and two
    /// directions (each expressed in body or abs. coordinates).
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                            std::shared_ptr<MotionBodyFrame> mbody2,  ///< second body to link
                            bool pos_are_relative,                ///< true: following pos. are relative to bodies
                            MotionVector<> mpt1,                      ///< point on slave axis 1 (rel. or abs.)
                            MotionVector<> mpt2,                      ///< point on master axis 2 (rel. or abs.)
                            MotionVector<> mdir1,                     ///< direction of slave axis 1 (rel. or abs.)
                            MotionVector<> mdir2                      ///< direction of master axis 2 (rel. or abs.)
                            ) override;

    /// Override _all_ time, jacobian etc. updating, inheriting parent but also adding the effect of separation
    virtual void Update(double mtime, bool update_assets = true) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMateOrthogonal, 0)

// -----------------------------------------------------------------------------

/// Mate constraint that completely fix one frame's rotation and translation
/// respect to the other frame.

class MotionApi MotionLinkMateFix : public MotionLinkMateGeneric {
  public:
    MotionLinkMateFix() : MotionLinkMateGeneric(true, true, true, true, true, true) {}
    MotionLinkMateFix(const MotionLinkMateFix& other);
    virtual ~MotionLinkMateFix() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMateFix* Clone() const override { return new MotionLinkMateFix(*this); }

    using MotionLinkMateGeneric::Initialize;

    /// Specialized initialization for "fix" mate, given the two bodies to be connected, the positions of the two
    /// auxiliary frames where the two bodies are connected are both automatically initialized as the current absolute
    /// position of mbody1. 
    void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first body to link
                    std::shared_ptr<MotionBodyFrame> mbody2   ///< second body to link
    );
};

MOTION_CLASS_VERSION(MotionLinkMateFix, 0)

}  // end namespace motion

#endif
