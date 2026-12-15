#ifndef MOTION_C_COLLISIONTREE_H
#define MOTION_C_COLLISIONTREE_H

#include <vector>

#include "motion/geometry/Geometry.h"
#include "motion/collision/edgetempest/CAbsoluteAABB.h"

#define MOTION_COLL_ENVELOPE 0.0022

namespace motion {

// forward references
class MotionBody;

namespace collision {

///
/// Class defining a hierarchical tree of geometric trees, for
/// fast collision-detection purposes. To be specialized and
/// implemented by child classes such as CHOBBTree() or CHAABBTree()
///

class MotionCollisionTree {
  public:
    MotionCollisionTree();
    virtual ~MotionCollisionTree();

    /// Deletes all inserted geometries
    /// MUST be inherited by child classes! (ex for resetting also BV hierarchies)
    virtual int ResetModel();

    /// Add a MotionGeometry in this model.
    /// All the added geometries will be automatically deleted when this
    /// model is deleted.
    virtual int AddGeometry(geometry::MotionGeometry* mgeo);

    /// Builds the BV hierarchy
    /// MUST be inherited by child classes! (ex for building BV hierarchies)
    /// The 'out_layer' parameter can be used if contacts have to be detected
    /// even at a distance='envelope' from the surface (shortly, the effect
    /// is that 包围盒es are 'inflated' by this parameter).
    virtual int BuildModel(double envelope = 0.);

    /// This function can be used if you want to easily scan the hierarchy
    /// of 包围盒es. You must provide a callback to a function which
    /// will be automatically called per each 包围盒 in this tree.
    /// Note that the callback will get info about the rotation Rot of the
    /// box, its position Pos, its size d, its level. Also you can pass generic
    /// user data via a pointer.
    /// This is not implemented here, since there are no boxes in the base class,
    /// but all children classes implementing some type of 包围盒 should implement this.
    ///  \return the number of scanned boxes.
    virtual int TraverseBoundingBoxes(
        void callback(MotionMatrix33<>& Rot, Vector& Pos, Vector& d, int level, void* userdata),
        void* userdata) {
        return 0;
    };

    /// Compute 包围盒 (in model reference frame).
    virtual void GetBoundingBox(MotionVector<>& cmin,
                                MotionVector<>& cmax,
                                const MotionMatrix33<>& rot);

    /// 获取 pointer to the owner rigid body
    MotionBody* GetBody() { return m_body; }
    /// 设置 pointer to the owner rigid body
    void SetBody(MotionBody* mbo) { m_body = mbo; }

    /// Given pos&rot of body, this function recomputes the absolute-axis-aligned
    /// 包围盒 in order to enclose all the geometries of the model.
    /// Also initializes the MotionAbsoluteAABB pointers, useful for sweep&prune.
    void UpdateAbsoluteAABB(double envelope);

  public:
    enum eChBuildState {
        MotionC_BUILD_STATE_MODIFIED,  ///< someone added/modified geometry, so it requires tree rebuilding
        MotionC_BUILD_STATE_PROCESSED  ///< after tree has been built, ready to use
    };

    /// Build state.  \see eChBuildState
    eChBuildState build_state;

    /// Vector of pointers to geometric objects.
    std::vector<geometry::MotionGeometry*> geometries;

    /// Total number of geometric objects added
    int num_geometries;

    /// Used by internal algorithms, contains the last accessed geometry.
    geometry::MotionGeometry* last_geometry;

  private:
    MotionBody* m_body;

  public:
    MotionAbsoluteAABB<MotionCollisionTree> m_absoluteAABB;
};

//
// ERROR CODES
//

const int MotionC_OK = 0;
// Used by all API routines upon successful completion except
// constructors and destructors

const int MotionC_ERR_MODEL_OUT_OF_MEMORY = -1;
// Returned when an API function cannot obtain enough memory to
// store or process a MotionCollisionTree object.

const int MotionC_ERR_OUT_OF_MEMORY = -2;
// Returned when a query cannot allocate enough storage to
// compute or hold query information.  In this case, the returned
// data should not be trusted.

const int MotionC_ERR_UNPROCESSED_MODEL = -3;
// Returned when an unprocessed model is passed to a function which
// expects only processed models, such as PQP_Collide() or
// PQP_Distance().

const int MotionC_ERR_BUILD_EMPTY_MODEL = -5;
// Returned when EndModel() is called on a model to which no
// triangles have been added.  This is similar in spirit to the
// OUT_OF_SEQUENCE return code, except that the requested operation
// has FAILED -- the model remains "unprocessed", and the client may
// NOT use it in queries.

}  // end namespace collision
}  // end namespace motion

#endif
