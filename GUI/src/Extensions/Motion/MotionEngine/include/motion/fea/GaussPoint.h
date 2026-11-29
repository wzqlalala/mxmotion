#ifndef MOTION_GAUSSPOINT
#define MOTION_GAUSSPOINT

#include "motion/core/Math.h"
#include "motion/core/Tensors.h"
#include "motion/solver/SystemDescriptor.h"

namespace motion {
namespace fea {

/// @addtogroup fea_math
/// @{

/// 类： a Gauss point, that has a position (1D-3D) and a weight.
/// It also contains the strain and the stress tensor.
class MotionGaussPoint {
  public:
    MotionMatrixDynamic<>* MatrB;  ///< Matrix of partial derivatives: to obtain strain & stress
    MotionStrainTensor<> Strain;   ///< Strain tensor
    MotionStressTensor<> Stress;   ///< Stress tensor

    /// Create a Gauss point with given number, coordinates and weight.
    MotionGaussPoint(int number, MotionVector<>* coord, double weight);

    ~MotionGaussPoint();

    /// Return local coordinates
    MotionVector<> GetLocalCoordinates() const { return m_local_coordinates; }
    void SetLocalCoordinates(const MotionVector<>& c) { m_local_coordinates = c; }

    /// 返回一个bsolute coordinates
    MotionVector<> GetCoordinates() const;

    /// 设置一个bsolute coordinates
    void SetCoordinates(const MotionVector<>& c);

    /// Return 积分 weight of receiver
    double GetWeight() const { return m_weight; }
    void SetWeight(double w) { m_weight = w; }

    /// Return number of the point
    int GetNumber() const { return m_number; }

  private:
    int m_number;                    ///< number of this point
    MotionVector<> m_local_coordinates;  ///< local (natural) coordinates of the point
    MotionVector<>* m_coordinates;       ///< absolute point coordinates
    double m_weight;                 ///< 积分 weight
};

/// @} fea_math

}  //  end namespace fea
}  //  end namespace motion

#endif
