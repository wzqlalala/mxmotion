#ifndef MOTION_C_OBBTREE
#define MOTION_C_OBBTREE

#include "motion/collision/edgetempest/CCollisionTree.h"
#include "motion/collision/edgetempest/COBB.h"

namespace motion {
namespace collision {

///
/// Class containing a tree of Object oriented boxes OOB,
/// ready for 碰撞检测.
///

class CHOBBTree : public MotionCollisionTree {
  public:
    CHOBBTree();
    ~CHOBBTree();

    /// Deletes all inserted geometries and resets 包围盒 hierarchies
    int ResetModel();

    /// Rebuilds the OBB BV hierarchy
    /// (boxes may be inflated by an 'envelope' amount).
    int BuildModel(double envelope = 0.);

    /// This function can be used if you want to easily scan the hierarchy
    /// of 包围盒es. You must provide a callback to a function which
    /// will be automatically called per each 包围盒 in this tree.
    /// Note that the callback will get info about the rotation Rot of the
    /// box, its position Pos, its size d, its level. Also you can pass generic
    /// user data via a pointer.  \return the number of scanned boxes.
    int TraverseBoundingBoxes(void callback(MotionMatrix33<>& Rot, Vector& Pos, Vector& d, int level, void* userdata),
                              void* userdata);

    /// 返回 n-th child of the tree.
    CHOBB* child(int n) { return &b[n]; }

  public:
    /// Vector of AABB 包围盒es.
    std::vector<CHOBB> b;

    /// Used by internal algorithms
    int current_box;

    /// From geometric objects, builds the hierarchy of BV bounding volumes
    int build_model(double envelope);
};

}  // end namespace collision
}  // end namespace motion

#endif
