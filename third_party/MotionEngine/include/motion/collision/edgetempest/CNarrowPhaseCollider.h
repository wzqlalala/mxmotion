#ifndef MOTION_C_NARROWPHASECOLLIDER_H
#define MOTION_C_NARROWPHASECOLLIDER_H

#include "motion/collision/edgetempest/CCompile.h"
#include "motion/collision/edgetempest/CCollisionTree.h"
#include "motion/collision/CollisionPair.h"

namespace motion {
/// Namespace for classes devoted to
/// 碰撞检测.
namespace collision {

///
/// 基类 for the narrow-phase 碰撞检测 algorithm (collision
/// between a single couple of models).
/// It just implements algorithms to handle the list of the contact
/// pairs, but child classes must implement the most important function,
/// that is the ComputeCollisions() function, which should find the
/// contact pairs between two 碰撞模型s. \see MotionCollisionTree
///

class MotionNarrowPhaseCollider {
  public:
    /// Constructor
    MotionNarrowPhaseCollider();
    /// Destructor
    virtual ~MotionNarrowPhaseCollider();

    /// Child classes must use this function to insert a new CollisionPair
    /// into  the vector of contacts. (The pair is automatically copied and allocated).
    void AddCollisionPair(MotionCollisionPair* mcollision);

    /// Free the vector of contact pairs.
    void ClearPairsList();

    /// Returns 1 if colliding, return 0 if not colliding (after calling ComputeCollisions())
    int IsColliding() { return (num_collision_pairs > 0); }

    /// Returns number of collision pairs (after calling ComputeCollisions())
    int GetNumPairs() { return num_collision_pairs; }

    /// Returns reference to vector of collision pairs (after calling ComputeCollisions())
    std::vector<MotionCollisionPair>& GetPairs() { return pairs; }

    /// 返回 number of bounding volume tests, for statistics
    int GetNumBVTests() { return num_bv_tests; }
    /// 返回 number of intersection between geometric primitives, for statistics
    int NumGeoTests() { return num_geo_tests; }
    /// Time of execution of last call to ComputeCollisions()
    double QueryTimeSecs() { return query_time_secs; }

    // PERFORM THE COLLISION DETECTION

    enum eCollMode {
        MotionC_ALL_CONTACTS = 1,   ///< find all possible contact pairs
        MotionC_FIRST_CONTACT = 2,  ///< report first intersecting entity and shortcircuit search
    };
    enum eCollSuccess {
        MotionC_RESULT_OK = 1,              ///< ComputeCollisions() performed ok
        MotionC_RESULT_MODELSNOTBUILT = 2,  ///< No collision query was possible: models not correctly built!
        MotionC_RESULT_GENERICERROR = 100,  ///< ComputeCollisions() generic failure to performs
    };
    /// Perform 碰撞检测 between two
    /// 碰撞模型s (each belonging to a different rigid
    /// body, for example), given the absolute orientations and
    /// translations of the two models.
    /// The identified contacts will be inserted in the Contacts vector.
    /// All child classes must implement this.
    ///
    virtual eCollSuccess ComputeCollisions(MotionMatrix33<>& R1,     ///< abs.rotation of first model
                                           Vector T1,            ///< abs.position of first model
                                           MotionCollisionTree* o1,  ///< reference to first model
                                           MotionMatrix33<>& R2,     ///< abs.rotation of second model
                                           Vector T2,            ///< abs position of second model
                                           MotionCollisionTree* o2,  ///< reference to second model
                                           eCollMode flag        ///< mode of collision \see eCollMode
                                           );

  protected:
    // DATA

    int num_collision_pairs;             ///< number of collision pairs (contact points) detected
    std::vector<MotionCollisionPair> pairs;  ///< vector of collision pairs (contact points)

    int num_bv_tests;        ///< number of bounding volume tests, for statistics
    int num_geo_tests;       ///< number of test of intersection between primitive pairs
    double query_time_secs;  ///< time of execution of last call to 碰撞检测

    // Used internally, initialized after call to base function ComputeCollisions()
    // and then they can be used by children classes which inherit specific ComputeCollisions() features
    MotionMatrix33<> R;   // relative rotation of model 2 respect to model 1
    Vector T;         // relative position of model 2 respect to model 1
    MotionMatrix33<> R1;  // abs.rotation of model1
    Vector T1;        // abs.position of model1
    MotionMatrix33<> R2;  // abs.rotation of model2
    Vector T2;        // abs.position of model2
};

}  // end namespace collision
}  // end namespace motion

#endif
