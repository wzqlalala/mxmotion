#ifndef MOTION_FUNCT_TABLE_H
#define MOTION_FUNCT_TABLE_H

#include <vector>

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Table lookup function: piecewise-linear interpolation of (x, y) samples.
/// `y = f(x)` where x usually is the time. Outside the table range the value
/// holds the first/last sample (zero-order hold). The first derivative is the
/// exact segment slope; the second derivative falls back to the numerical
/// differentiation of the base class.
class MotionApi MotionFunction_Table : public MotionFunction {
  private:
    std::vector<double> m_x;  ///< 自变量序列（严格递增）
    std::vector<double> m_y;  ///< 函数值序列

  public:
    MotionFunction_Table() {}
    /// 表格数据须按 x 严格递增排列（由调用方保证）
    MotionFunction_Table(const std::vector<double>& xs, const std::vector<double>& ys)
        : m_x(xs), m_y(ys) {}
    MotionFunction_Table(const MotionFunction_Table& other) = default;
    ~MotionFunction_Table() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Table* Clone() const override { return new MotionFunction_Table(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_CUSTOM; }

    /// 表格是否可用（至少两个点且坐标合法）
    bool IsValid() const;

    /// 设置表格数据（须按 x 严格递增）
    void SetTable(const std::vector<double>& xs, const std::vector<double>& ys) {
        m_x = xs;
        m_y = ys;
    }

    virtual double Get_y(double x) const override;

    /// 分段线性插值的精确导数（段内斜率；表外为 0）
    virtual double Get_y_dx(double x) const override;
};

/// @} motion_functions

}  // end namespace motion

#endif
