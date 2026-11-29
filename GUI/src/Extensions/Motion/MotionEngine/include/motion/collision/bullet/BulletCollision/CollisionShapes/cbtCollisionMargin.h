#ifndef BT_COLLISION_MARGIN_H
#define BT_COLLISION_MARGIN_H

///The CONVEX_DISTANCE_MARGIN is a default collision margin for convex 碰撞形状s derived from cbtConvexInternalShape.
///This collision margin is used by Gjk and some other algorithms
///Note that when creating small objects, you need to make sure to set a smaller collision margin, using the 'setMargin' API
#define CONVEX_DISTANCE_MARGIN cbtScalar(0.04)  // cbtScalar(0.1)//;//cbtScalar(0.01)

#endif  //BT_COLLISION_MARGIN_H
