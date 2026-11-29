#ifndef MOTION_FRAMEMOVING_H
#define MOTION_FRAMEMOVING_H

#include "motion/core/Frame.h"

namespace motion {

/// MotionFrameMoving: a class for coordinate systems in 3D space.
///
///  A 'frame' coordinate system has a translation and
/// a rotation respect to a 'parent' coordinate system,
/// usually the absolute (world) coordinates.
///
/// Differently from a simple MotionCoordsys() object, however,
/// the MotionFrame implements some optimizations because
/// each MotionFrame stores also a 3x3 rotation matrix, which
/// can speed up coordinate transformations when a large
/// amount of vectors must be transformed by the same
/// coordinate frame.
///
/// Further info at the @ref coordinate_transformations manual page.

template <class Real = double>
class MotionFrameMoving : public MotionFrame<Real> {
  public:
    MotionCoordsys<Real> coord_dt;    ///< Rotation and position speed, as vector+quaternion
    MotionCoordsys<Real> coord_dtdt;  ///< Rotation and position acceleration, as vector+quaternion

    /// Construct from pos and rot (as a quaternion)
    explicit MotionFrameMoving(const MotionVector<Real>& mv = MotionVector<Real>(0, 0, 0),
                           const MotionQuaternion<Real>& mq = MotionQuaternion<Real>(1, 0, 0, 0))
        : MotionFrame<Real>(mv, mq) {
        coord_dt.rot = coord_dtdt.rot = MotionQuaternion<Real>(0, 0, 0, 0);
    }

    /// Construct from pos and rotation (as a 3x3 matrix)
    MotionFrameMoving(const MotionVector<Real>& mv, const MotionMatrix33<Real>& ma) : MotionFrame<Real>(mv, ma) {
        coord_dt.rot = coord_dtdt.rot = MotionQuaternion<Real>(0, 0, 0, 0);
    }

    /// Construct from a coordsys
    explicit MotionFrameMoving(const MotionCoordsys<Real>& mc) : MotionFrame<Real>(mc) {
        coord_dt.rot = coord_dtdt.rot = MotionQuaternion<Real>(0, 0, 0, 0);
    }

    /// Construct from a frame
    explicit MotionFrameMoving(const MotionFrame<Real>& mc) : MotionFrame<Real>(mc) {
        coord_dt.rot = coord_dtdt.rot = MotionQuaternion<Real>(0, 0, 0, 0);
    }

    /// ¿½±´¹¹Ôìº¯Êý, build from another moving frame
    MotionFrameMoving(const MotionFrameMoving<Real>& other)
        : MotionFrame<Real>(other), coord_dt(other.coord_dt), coord_dtdt(other.coord_dtdt) {}

    /// Destructor
    virtual ~MotionFrameMoving() {}

    //
    // OPERATORS OVERLOADING
    //

    /// Assignment operator: copy from another moving frame
    MotionFrameMoving<Real>& operator=(const MotionFrameMoving<Real>& other) {
        if (&other == this)
            return *this;
        MotionFrame<Real>::operator=(other);
        coord_dt = other.coord_dt;
        coord_dtdt = other.coord_dtdt;
        return *this;
    }

    /// Assignment operator: copy from another frame
    MotionFrameMoving<Real>& operator=(const MotionFrame<Real>& other) {
        if (&other == this)
            return *this;
        MotionFrame<Real>::operator=(other);
        coord_dt.rot = coord_dtdt.rot = QNULL;
        return *this;
    }

    /// Returns true for identical frames.
    bool operator==(const MotionFrameMoving<Real>& other) const { return Equals(other); }

    /// Returns true for different frames.
    bool operator!=(const MotionFrameMoving<Real>& other) const { return !Equals(other); }

    /// The '>>' operator transforms a coordinate system, so
    /// transformations can be represented with this syntax:
    ///  new_frame = old_frame >> tr_frame;
    /// For a sequence of transformations, i.e. a chain of coordinate
    /// systems, you can also write this (like you would do with
    /// a sequence of Denavitt-Hartemberg matrix multiplications,
    /// but in the _opposite_ order...)
    ///  new_frame = old_frame >> frame3to2 >> frame2to1 >> frame1to0;
    /// This operation is not commutative.
    /// Also speeds and accelerations are transformed.
    MotionFrameMoving<Real> operator>>(const MotionFrameMoving<Real>& Fb) const {
        MotionFrameMoving<Real> res;
        Fb.TransformLocalToParent(*this, res);
        return res;
    }

    /// The '*' operator transforms a coordinate system, so
    /// transformations can be represented with this syntax:
    ///  new_frame = tr_frame * old_frame;
    /// For a sequence of transformations, i.e. a chain of coordinate
    /// systems, you can also write this (just like you would do with
    /// a sequence of Denavitt-Hartemberg matrix multiplications!)
    ///  new_frame = frame1to0 * frame2to1 * frame3to2 * old_frame;
    /// This operation is not commutative.
    /// Also speeds and accelerations are transformed.
    MotionFrameMoving<Real> operator*(const MotionFrameMoving<Real>& Fb) const {
        MotionFrameMoving<Real> res;
        TransformLocalToParent(Fb, res);
        return res;
    }

    /// Performs pre-multiplication of this frame by another
    /// frame, for example: A>>=T means  A'=T*A ; or A'=A >> T
    MotionFrameMoving<Real>& operator>>=(const MotionFrameMoving<Real>& T) {
        ConcatenatePreTransformation(T);
        return *this;
    }

    /// Performs pre-multiplication of this frame by another
    /// frame, for example: A%=T means  A'=T*A ; or A'=A >> T
    /// Note: DEPRECATED, use >>= instead.
    MotionFrameMoving<Real>& operator%=(const MotionFrameMoving<Real>& T) {
        ConcatenatePreTransformation(T);
        return *this;
    }

    /// Performs post-multiplication of this frame by another
    /// frame, for example: A*=T means  A'=A*T ; or A'=T >> A
    MotionFrameMoving<Real>& operator*=(const MotionFrameMoving<Real>& T) {
        ConcatenatePostTransformation(T);
        return *this;
    }

    // Mixed type operators:

    /// Performs pre-multiplication of this frame by a vector D, to 'move' by a displacement D:
    MotionFrameMoving<Real>& operator>>=(const MotionVector<Real>& D) {
        this->coord.pos += D;
        return *this;
    }
    /// Performs pre-multiplication of this frame by a quaternion R, to 'rotate' it by R:
    MotionFrameMoving<Real>& operator>>=(const MotionQuaternion<Real>& R) {
        MotionFrameMoving<Real> Fm(VNULL, R);
        ConcatenatePreTransformation(Fm);
        return *this;
    }
    /// Performs pre-multiplication of this frame by a MotionCoordsys F:
    MotionFrameMoving<Real>& operator>>=(const MotionCoordsys<Real>& F) {
        MotionFrameMoving<Real> Fm(F);
        ConcatenatePreTransformation(Fm);
        return *this;
    }
    /// Performs pre-multiplication of this frame by a MotionFrame F:
    MotionFrameMoving<Real>& operator>>=(const MotionFrame<Real>& F) {
        MotionFrameMoving<Real> Fm(F);
        ConcatenatePreTransformation(Fm);
        return *this;
    }

    //
    // FUNCTIONS
    //

    // GET-FUNCTIONS

    /// Return both current rotation and translation speeds as
    /// a coordsystem object, with vector and quaternion
    MotionCoordsys<Real>& GetCoord_dt() { return coord_dt; }
    const MotionCoordsys<Real>& GetCoord_dt() const { return coord_dt; }

    /// Return both current rotation and translation accelerations as
    /// a coordsystem object, with vector and quaternion
    MotionCoordsys<Real>& GetCoord_dtdt() { return coord_dtdt; }
    const MotionCoordsys<Real>& GetCoord_dtdt() const { return coord_dtdt; }

    /// ·µ»Ø current speed as a 3d vector
    MotionVector<Real>& GetPos_dt() { return coord_dt.pos; }
    const MotionVector<Real>& GetPos_dt() const { return coord_dt.pos; }

    /// ·µ»Ø current acceleration as a 3d vector
    MotionVector<Real>& GetPos_dtdt() { return coord_dtdt.pos; }
    const MotionVector<Real>& GetPos_dtdt() const { return coord_dtdt.pos; }

    /// ·µ»Ø current rotation speed as a quaternion
    MotionQuaternion<Real>& GetRot_dt() { return coord_dt.rot; }
    const MotionQuaternion<Real>& GetRot_dt() const { return coord_dt.rot; }

    /// ·µ»Ø current rotation acceleration as a quaternion
    MotionQuaternion<Real>& GetRot_dtdt() { return coord_dtdt.rot; }
    const MotionQuaternion<Real>& GetRot_dtdt() const { return coord_dtdt.rot; }

    /// Computes the actual angular speed (expressed in local coords)
    MotionVector<Real> GetWvel_loc() const {
        MotionGlMatrix34<> Gl(this->coord.rot);
        return Gl * coord_dt.rot;
    }

    /// Computes the actual angular speed (expressed in parent coords)
    MotionVector<Real> GetWvel_par() const {
        MotionGwMatrix34<> Gw(this->coord.rot);
        return Gw * coord_dt.rot;
    }

    /// Computes the actual angular acceleration (expressed in local coords)
    MotionVector<Real> GetWacc_loc() const {
        MotionGlMatrix34<> Gl(this->coord.rot);
        return Gl * coord_dtdt.rot;
    }

    /// Computes the actual angular acceleration (expressed in parent coords)
    MotionVector<Real> GetWacc_par() const {
        MotionGwMatrix34<> Gw(this->coord.rot);
        return Gw * coord_dtdt.rot;
    }

    // SET-FUNCTIONS

    /// Set both linear speed and rotation speed as a
    /// single MotionCoordsys derivative.
    virtual void SetCoord_dt(const MotionCoordsys<Real>& mcoord_dt) { coord_dt = mcoord_dt; }

    /// Set the linear speed
    virtual void SetPos_dt(const MotionVector<Real>& mvel) { coord_dt.pos = mvel; }

    /// Set the rotation speed as a quaternion.
    /// Note: the quaternion must already satisfy  dot(q,q_dt)=0
    virtual void SetRot_dt(const MotionQuaternion<Real>& mrot_dt) { coord_dt.rot = mrot_dt; }

    /// Set the rotation speed from given angular speed
    /// (expressed in local csys)
    virtual void SetWvel_loc(const MotionVector<Real>& wl) {
        coord_dt.rot.Cross(this->coord.rot, MotionQuaternion<Real>(0, wl));
        coord_dt.rot *= (Real)0.5;  // q_dt = 1/2 * q * (0,wl)
    }

    /// Set the rotation speed from given angular speed
    /// (expressed in parent csys)
    virtual void SetWvel_par(const MotionVector<Real>& wp) {
        coord_dt.rot.Cross(MotionQuaternion<Real>(0, wp), this->coord.rot);
        coord_dt.rot *= (Real)0.5;  // q_dt = 1/2 * (0,wp) * q
    }

    /// Set both linear acceleration and rotation acceleration as a
    /// single MotionCoordsys derivative.
    virtual void SetCoord_dtdt(const MotionCoordsys<Real>& mcoord_dtdt) { coord_dtdt = mcoord_dtdt; }

    /// Set the linear acceleration
    virtual void SetPos_dtdt(const MotionVector<Real>& macc) { coord_dtdt.pos = macc; }

    /// Set the rotation acceleration as a quaternion derivative.
    /// Note: the quaternion must already satisfy  dot(q,q_dt)=0
    virtual void SetRot_dtdt(const MotionQuaternion<Real>& mrot_dtdt) { coord_dtdt.rot = mrot_dtdt; }

    /// Set the rotation acceleration from given angular acceleration
    /// (expressed in local csys)
    /// Note: even when the local angular acceleration is zero, you are still encouraged to
    /// call this method bacause q_dtdt might be nonzero due to nonzero q_dt in case of rotational motion.
    virtual void SetWacc_loc(const MotionVector<Real>& al) {
        // q_dtdt = q_dt * q' * q_dt + 1/2 * q * (0,al)
        coord_dtdt.rot = (coord_dt.rot % this->coord.rot.GetConjugate() % coord_dt.rot) +
                         (this->coord.rot % MotionQuaternion<Real>(0, al) * (Real)0.5);
    }

    /// Set the rotation speed from given angular speed
    /// (expressed in parent csys)
    virtual void SetWacc_par(const MotionVector<Real>& ap) {
        // q_dtdt = q_dt * q' * q_dt + 1/2 * (0,ap) * q
        coord_dtdt.rot = (coord_dt.rot % this->coord.rot.GetConjugate() % coord_dt.rot) +
                         (MotionQuaternion<Real>(0, ap) % this->coord.rot * (Real)0.5);
    }

    /// Computes the time derivative of rotation matrix, mAdt.
    void Compute_Adt(MotionMatrix33<Real>& mA_dt) const {
        //  [A_dt]=2[dFp/dt][Fm]'=2[Fp(q_dt)][Fm(q)]'
        MotionFpMatrix34<Real> Fpdt(coord_dt.rot);
        MotionFmMatrix34<Real> Fm(this->coord.rot);
        mA_dt = 2 * Fpdt * Fm.transpose();
    }

    /// Computes the 2nd time derivative of rotation matrix, mAdtdt.
    void Compute_Adtdt(MotionMatrix33<Real>& mA_dtdt) {
        //  [A_dtdt]=2[Fp(q_dtdt)][Fm(q)]'+2[Fp(q_dt)][Fm(q_dt)]'
        MotionFpMatrix34<> Fpdtdt(coord_dtdt.rot);
        MotionFmMatrix34<> Fm(this->coord.rot);
        MotionFpMatrix34<> Fpdt(coord_dt.rot);
        MotionFmMatrix34<> Fmdt(coord_dt.rot);
        mA_dtdt = 2 * (Fpdtdt * Fm.transpose() + Fpdt * Fmdt.transpose());
    }

    /// Computes and returns an Adt matrix (-note: prefer using
    /// Compute_Adt() directly for better performance)
    MotionMatrix33<Real> GetA_dt() {
        MotionMatrix33<Real> res;
        Compute_Adt(res);
        return res;
    }

    /// Computes and returns an Adt matrix (-note: prefer using
    /// Compute_Adtdt() directly for better performance)
    MotionMatrix33<Real> GetA_dtdt() {
        MotionMatrix33<Real> res;
        Compute_Adtdt(res);
        return res;
    }

    // FUNCTIONS TO TRANSFORM THE FRAME ITSELF

    /// Apply a transformation (rotation and translation) represented by
    /// another MotionFrameMoving T. This is equivalent to pre-multiply this frame
    /// by the other frame T:   this'= T * this;  or this' = this >> T
    void ConcatenatePreTransformation(const MotionFrameMoving<Real>& T) {
        MotionFrameMoving<Real> res;
        T.TransformLocalToParent(*this, res);
        *this = res;
    }

    /// Apply a transformation (rotation and translation) represented by
    /// another MotionFrameMoving T in local coordinate. This is equivalent to
    /// post-multiply this frame by the other frame T:   this'= this * T; or this' = T >> this
    void ConcatenatePostTransformation(const MotionFrameMoving<Real>& T) {
        MotionFrameMoving<Real> res;
        this->TransformLocalToParent(T, res);
        *this = res;
    }

    // FUNCTIONS FOR COORDINATE TRANSFORMATIONS

    /// Given the position of a point in local frame coords, and
    /// assuming it is sticky to frame, return the speed in parent coords.
    MotionVector<Real> PointSpeedLocalToParent(const MotionVector<Real>& localpos) const {
        return coord_dt.pos +
               ((coord_dt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2);
    }

    /// Given the position localpos of a point in the local reference frame, assuming
    /// that the point moves in the local reference frame with localspeed,
    /// return the speed in the parent reference frame.
    MotionVector<Real> PointSpeedLocalToParent(const MotionVector<Real>& localpos, const MotionVector<Real>& localspeed) const {
        return coord_dt.pos + this->Amatrix * localspeed +
               ((coord_dt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2);
    }

    /// Given the position of a point in local frame coords, and
    /// assuming it is sticky to frame, return the acceleration in parent coords.
    /// Note: please ensure all the first and second derivatives of pos and rot are assigned as the precondition.
    /// A special occasion: when the local angular acceleration is zero, it's still necessary to call SetWacc_loc(VNULL)
    /// bacause the q_dtdt may be nonzero due to nonzero q_dt in case of rotational motion.
    MotionVector<Real> PointAccelerationLocalToParent(const MotionVector<Real>& localpos) const {
        return coord_dtdt.pos +
               ((coord_dtdt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2) +
               ((coord_dt.rot % MotionQuaternion<Real>(0, localpos) % coord_dt.rot.GetConjugate()).GetVector() * 2);
    }

    /// Given the position of a point in local frame coords, and
    /// assuming it has a frame-relative speed localspeed and frame-relative
    /// acceleration localacc, return the acceleration in parent coords.
    MotionVector<Real> PointAccelerationLocalToParent(const MotionVector<Real>& localpos,
                                                  const MotionVector<Real>& localspeed,
                                                  const MotionVector<Real>& localacc) const {
        return coord_dtdt.pos + this->Amatrix * localacc +
               ((coord_dtdt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2) +
               ((coord_dt.rot % MotionQuaternion<Real>(0, localpos) % coord_dt.rot.GetConjugate()).GetVector() * 2) +
               ((coord_dt.rot % MotionQuaternion<Real>(0, localspeed) % this->coord.rot.GetConjugate()).GetVector() * 4);
    }

    /// Given the position of a point in parent frame coords, and
    /// assuming it has an absolute speed parentspeed,
    /// return the speed in local coords.
    MotionVector<Real> PointSpeedParentToLocal(const MotionVector<Real>& parentpos, const MotionVector<Real>& parentspeed) const {
        MotionVector<Real> localpos = MotionFrame<Real>::TransformParentToLocal(parentpos);
        return this->Amatrix.transpose() *
               (parentspeed - coord_dt.pos -
                ((coord_dt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2));
    }

    /// Given the position of a point in parent frame coords, and
    /// assuming it has an absolute speed parentspeed and absolute
    /// acceleration parentacc, return the acceleration in local coords.
    MotionVector<Real> PointAccelerationParentToLocal(const MotionVector<Real>& parentpos,
                                                  const MotionVector<Real>& parentspeed,
                                                  const MotionVector<Real>& parentacc) const {
        MotionVector<Real> localpos = MotionFrame<Real>::TransformParentToLocal(parentpos);
        MotionVector<Real> localspeed = PointSpeedParentToLocal(parentpos, parentspeed);
        return this->Amatrix.transpose() *
               (parentacc - coord_dtdt.pos -
                (coord_dtdt.rot % MotionQuaternion<Real>(0, localpos) % this->coord.rot.GetConjugate()).GetVector() * 2 -
                (coord_dt.rot % MotionQuaternion<Real>(0, localpos) % coord_dt.rot.GetConjugate()).GetVector() * 2 -
                (coord_dt.rot % MotionQuaternion<Real>(0, localspeed) % this->coord.rot.GetConjugate()).GetVector() * 4);
    }

    /// This function transforms a frame from 'this' local coordinate
    /// system to parent frame coordinate system, and also transforms the speed
    /// and acceleration of the frame.
    void TransformLocalToParent(
        const MotionFrameMoving<Real>& local,  ///< frame to transform, given in local frame coordinates
        MotionFrameMoving<Real>& parent        ///< transformed frame, in parent coordinates, will be stored here
    ) const {
        // pos & rot
        //local.coord.pos  
        //local.coord.rot 
        //parent.coord.pos  
        //parent.coord.rot  
        MotionFrame<Real>::TransformLocalToParent(local, parent);

        // pos_dt
        parent.coord_dt.pos = PointSpeedLocalToParent(local.coord.pos, local.coord_dt.pos);

        // pos_dtdt
        parent.coord_dtdt.pos =
            PointAccelerationLocalToParent(local.coord.pos, local.coord_dt.pos, local.coord_dtdt.pos);

        // rot_dt
        parent.coord_dt.rot = coord_dt.rot % local.coord.rot + this->coord.rot % local.coord_dt.rot;

        // rot_dtdt
        parent.coord_dtdt.rot = coord_dtdt.rot % local.coord.rot + (coord_dt.rot % local.coord_dt.rot) * 2 +
                                this->coord.rot % local.coord_dtdt.rot;
    }

    /// This function transforms a frame from the parent coordinate
    /// system to 'this' local frame coordinate system.
    void TransformParentToLocal(
        const MotionFrameMoving<Real>& parent,  ///< frame to transform, given in parent coordinates
        MotionFrameMoving<Real>& local          ///< transformed frame, in local coordinates, will be stored here
    ) const {
        // pos & rot
        MotionFrame<Real>::TransformParentToLocal(parent, local);

        // pos_dt
        local.coord_dt.pos = PointSpeedParentToLocal(parent.coord.pos, parent.coord_dt.pos);

        // pos_dtdt
        local.coord_dtdt.pos =
            PointAccelerationParentToLocal(parent.coord.pos, parent.coord_dt.pos, parent.coord_dtdt.pos);

        // rot_dt
        local.coord_dt.rot = this->coord.rot.GetConjugate() % (parent.coord_dt.rot - coord_dt.rot % local.coord.rot);

        // rot_dtdt
        local.coord_dtdt.rot =
            this->coord.rot.GetConjugate() %
            (parent.coord_dtdt.rot - coord_dtdt.rot % local.coord.rot - (coord_dt.rot % local.coord_dt.rot) * 2);
    }

    // OTHER FUNCTIONS

    /// Returns true if coordsys is identical to other coordsys
    bool Equals(const MotionFrameMoving<Real>& other) const {
        return this->coord.Equals(other.coord) && coord_dt.Equals(other.coord_dt) &&
               coord_dtdt.Equals(other.coord_dtdt);
    }

    /// Returns true if coordsys is equal to other coordsys, within a tolerance 'tol'
    bool Equals(const MotionFrameMoving<Real>& other, Real tol) const {
        return this->coord.Equals(other.coord, tol) && coord_dt.Equals(other.coord_dt, tol) &&
               coord_dtdt.Equals(other.coord_dtdt, tol);
    }

    /// The transformation (also for speeds, accelerations) is
    /// inverted in place.
    /// That is if w=A*v, then A.Invert();v=A*w;
    virtual void Invert() override {
        MotionFrameMoving<Real> tmp;
        MotionFrameMoving<Real> unit;
        tmp = *this;
        tmp.TransformParentToLocal(unit, *this);
    }

    MotionFrameMoving<Real> GetInverse() const {
        MotionFrameMoving<Real> tmp(*this);
        tmp.Invert();
        return tmp;
    }

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override {
        // version number
        marchive.VersionWrite<MotionFrameMoving>();

        // serialize parent class
        MotionFrame<Real>::ArchiveOUT(marchive);

        // serialize all member data
        marchive << MOTION_NVP(coord_dt);
        marchive << MOTION_NVP(coord_dtdt);
    }

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override {
        // version number
        /*int version =*/marchive.VersionRead<MotionFrameMoving>();

        // deserialize parent class
        MotionFrame<Real>::ArchiveIN(marchive);

        // stream in all member data
        marchive >> MOTION_NVP(coord_dt);
        marchive >> MOTION_NVP(coord_dtdt);
    }
};

MOTION_CLASS_VERSION(MotionFrameMoving<double>, 0)
MOTION_CLASS_VERSION(MotionFrameMoving<float>, 0)

//
// MIXED ARGUMENT OPERATORS
//

// Mixing with MotionFrame :

/// The '*' operator that transforms a coordinate system of 'mixed' type:
///  frame_C = frame_A * frame_B;
/// where frame_A is  a MotionFrameMoving
///       frame_B is  a MotionFrame
/// ·µ»ØÒ»¸ö MotionFrame.
/// The effect is like applying the transformation frame_A to frame_B and get frame_C.
/// Also speeds and accelerations are transformed.
template <class Real>
MotionFrame<Real> operator*(const MotionFrameMoving<Real>& Fa, const MotionFrame<Real>& Fb) {
    // note: it should be not needed: falling back to MotionFrame = MotionFrame * MotionFrame
    // could be enough, but the compiler still needs this operator.. why?
    MotionFrame<Real> res;
    Fa.MotionFrame<Real>::TransformLocalToParent(Fb, res);
    return res;
}

/// The '*' operator that transforms a coordinate system of 'mixed' type:
///  frame_C = frame_A * frame_B;
/// where frame_A is  a MotionFrame
///       frame_B is  a MotionFrameMoving
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the transformation frame_A to frame_B and get frame_C.
/// Also speeds and accelerations are transformed.
/// Performance warning: this operator promotes frame_A to a temporary MotionFrameMoving.
template <class Real>
MotionFrameMoving<Real> operator*(const MotionFrame<Real>& Fa, const MotionFrameMoving<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fam(Fa);
    Fam.TransformLocalToParent(Fb, res);
    return res;
}

/// The '>>' operator that transforms a coordinate system of 'mixed' type:
///  frame_C = frame_A >> frame_B;
/// where frame_A is  a MotionFrameMoving
///       frame_B is  a MotionFrame
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the transformation frame_B to frame_A and get frame_C.
/// Also speeds and accelerations are transformed.
/// Performance warning: this operator promotes frame_B to a temporary MotionFrameMoving.
template <class Real>
MotionFrameMoving<Real> operator>>(const MotionFrameMoving<Real>& Fa, const MotionFrame<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fbm(Fb);
    Fbm.TransformLocalToParent(Fa, res);
    return res;
}

// Note: the missing
//   MotionFrame = MotionFrame >> MotionFrameMoving
// is not necessary, just falls back to MotionFrame = MotionFrame >> MotionFrame , see Frame.h

// Mixing with MotionCoordsys :

/// The '*' operator that transforms a coordinate system of 'mixed' type:
///  frame_C = frame_A * frame_B;
/// where frame_A is  a MotionCoordsys
///       frame_B is  a MotionFrameMoving
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the transformation frame_A to frame_B and get frame_C.
/// Also speeds and accelerations are transformed.
/// Performance warning: this operator promotes frame_A to a temporary MotionFrameMoving.
template <class Real>
MotionFrameMoving<Real> operator*(const MotionCoordsys<Real>& Fa, const MotionFrameMoving<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fam(Fa);
    Fam.TransformLocalToParent(Fb, res);
    return res;
}

/// The '>>' operator that transforms a coordinate system of 'mixed' type:
///  frame_C = frame_A >> frame_B;
/// where frame_A is  a MotionFrameMoving
///       frame_B is  a MotionCoordsys
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the transformation frame_B to frame_A and get frame_C.
/// Also speeds and accelerations are transformed.
/// Performance warning: this operator promotes frame_B to a temporary MotionFrameMoving.
template <class Real>
MotionFrameMoving<Real> operator>>(const MotionFrameMoving<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fbm(Fb);
    Fbm.TransformLocalToParent(Fa, res);
    return res;
}

// Note: the missing
//   MotionCoordsys = MotionCoordsys >> MotionFrameMoving
// is not necessary, just falls back to MotionCoordsys = MotionCoordsys >> MotionFrame , see Frame.h

// Note: the missing
//   MotionCoordsys = MotionFrameMoving * MotionCoordsys
// is not necessary, just falls back to MotionCoordsys = MotionFrame * MotionCoordsys  , see Frame.h

// Mixing with MotionVector :

/// The '*' operator that transforms 'mixed' types:
///  frame_C = vector_A * frame_B;
/// where vector_A is  a MotionVector
///       frame_B  is  a MotionFrame
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the translation vector_A to frame_B and get frame_C.
template <class Real>
MotionFrameMoving<Real> operator*(const MotionVector<Real>& Fa, const MotionFrameMoving<Real>& Fb) {
    MotionFrameMoving<Real> res(Fb);
    res.coord.pos += Fa;
    return res;
}

/// The '>>' operator that transforms 'mixed' types:
///  frame_C = frame_A >> vector_B;
/// where frame_A is  a MotionFrame
///       frame_B is  a MotionVector
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the translation vector_B to frame_A and get frame_C.
template <class Real>
MotionFrameMoving<Real> operator>>(const MotionFrameMoving<Real>& Fa, const MotionVector<Real>& Fb) {
    MotionFrameMoving<Real> res(Fa);
    res.coord.pos += Fb;
    return res;
}

// Note: the missing
//   MotionVector = MotionVector >> MotionFrameMoving
// is not necessary, just falls back to MotionVector = MotionVector >> MotionFrame , see Frame.h

// Note: the missing
//   MotionVector = MotionFrameMoving * MotionVector
// is not necessary, just falls back to MotionVector = MotionFrame * MotionVector  , see Frame.h

// Mixing with MotionQuaternion :

/// The '*' operator that transforms 'mixed' types:
///  frame_C = quat_A * frame_B;
/// where quat_A   is  a MotionQuaternion
///       frame_B  is  a MotionFrameMoving
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the rotation quat_A to frame_B and get frame_C.
/// Also speeds and accelerations are rotated.
/// Performance warning: this operator promotes quat_A to a temporary MotionFrameMoving.
template <class Real>
MotionFrameMoving<Real> operator*(const MotionQuaternion<Real>& Fa, const MotionFrameMoving<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fam(VNULL, Fa);
    Fam.TransformLocalToParent(Fb, res);
    return res;
}

/// The '>>' operator that transforms 'mixed' types:
///  frame_C = frame_A >> quat_B;
/// where frame_A is  a MotionFrameMoving
///       frame_B is  a MotionQuaternion
/// ·µ»ØÒ»¸ö MotionFrameMoving.
/// The effect is like applying the rotation quat_B to frame_A and get frame_C.
/// Also speeds and accelerations are rotated.
/// Performance warning: this operator promotes quat_A to a temporary MotionFrameMoving
template <class Real>
MotionFrameMoving<Real> operator>>(const MotionFrameMoving<Real>& Fa, const MotionQuaternion<Real>& Fb) {
    MotionFrameMoving<Real> res;
    MotionFrameMoving<Real> Fbm(VNULL, Fb);
    Fbm.TransformLocalToParent(Fa, res);
    return res;
}

// Note: the missing
//   MotionQuaternion = MotionQuaternion >> MotionFrameMoving
// is not necessary, just falls back to MotionQuaternion = MotionQuaternion >> MotionFrame , see Frame.h

// Note: the missing
//   MotionQuaternion = MotionFrameMoving * MotionQuaternion
// is not necessary, just falls back to MotionQuaternion = MotionFrame * MotionQuaternion  , see Frame.h

}  // end namespace motion

#endif
