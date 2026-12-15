#ifndef MOTION_GAUSSINTEGRATIONRULE
#define MOTION_GAUSSINTEGRATIONRULE

#include "motion/fea/GaussPoint.h"

namespace motion {
namespace fea {

/// @addtogroup fea_math
/// @{

/// 类： the management of the Gauss Quadrature in 1D, 2D or 3D space.
/// Integration is done over the canonical interval (-1,...,+1), so the position of
/// each gauss point is expressed in terms of natural coordinates.
/// Input: number of gauss points, pointer to the vector 'GpVector'.
/// The vector will be resized according to the number of points required.
class MotionGaussIntegrationRule {
  private:
  public:
    MotionGaussIntegrationRule();
    virtual ~MotionGaussIntegrationRule();

    virtual void SetIntOnLine(int nPoints, std::vector<MotionGaussPoint*>* GpVector) {}
    virtual void SetIntOnTriangle(int nPoints, std::vector<MotionGaussPoint*>* GpVector);
    virtual void SetIntOnSquare(int nPoints, std::vector<MotionGaussPoint*>* GpVector);
    virtual void SetIntOnCube(int nPoints, std::vector<MotionGaussPoint*>* GpVector);
};

/// @} fea_math

}  // end namespace fea
}  // end namespace motion

#endif
