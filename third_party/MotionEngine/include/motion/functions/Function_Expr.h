#ifndef MOTION_FUNCT_EXPR_H
#define MOTION_FUNCT_EXPR_H

#include <string>
#include <vector>

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Expression function: `y = f(x)`, where x usually is the time.
///
/// The expression is compiled once at construction (tokenizer -> shunting yard -> RPN)
/// and evaluated token by token in Get_y(). First/second derivatives fall back to
/// the numerical differentiation of the base class.
///
/// Supported basic math pack:
///  - operators: + - * / ^ (power), unary +/- , parentheses, comma (multi-arg functions)
///  - numbers: decimal and scientific notation (e.g. 2, 0.5, 1e-3)
///  - variables: t, time, TIME (time); x (deformation/displacement in spring & force
///    contexts); v (deformation rate). In drive (motor) contexts only t is meaningful
///    and Get_y(x) binds the argument to t.
///  - constants: pi, PI
///  - functions (case-insensitive): sin cos tan asin acos atan atan2
///    sqrt abs exp log log10 pow min max step
///    (step(x, x0, h0, x1, h1) is the ADAMS-style intermittent step:
///    h0 before x0, h1 after x1, cubic smooth transition (zero end slopes)
///    in between; x0==x1 degenerates to a hard jump at x0)
///
/// Compile problems do not throw; query IsValid()/GetCompileError() instead,
/// which allows GUI-side syntax checking with the very same implementation
/// that the solver evaluates.
/// Evaluation throws std::invalid_argument for an uncompiled/invalid expression
/// and std::domain_error for non-finite inputs/results or division by zero. The
/// error includes the expression and evaluation state; a failed law is never
/// silently replaced with zero force.
class MotionApi MotionFunction_Expr : public MotionFunction {
  private:
    enum class TokType { Number, Variable, Constant, Func, OpBinary, OpUnary, LParen, RParen, Comma };
    enum VarId { VAR_T = 0, VAR_X = 1, VAR_V = 2 };
    struct Token {
        TokType type;
        int fn = -1;        ///< function id (Func)
        int var = VAR_T;    ///< variable id (Variable)
        char op = 0;        ///< operator char (OpBinary/OpUnary)
        double value = 0.0; ///< Number value / Constant value
        size_t position = 0; ///< character offset used in evaluation diagnostics
    };

  public:
    MotionFunction_Expr() { Compile(); }
    explicit MotionFunction_Expr(const std::string& expr) : m_expr(expr) { Compile(); }
    MotionFunction_Expr(const MotionFunction_Expr& other) = default;
    ~MotionFunction_Expr() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Expr* Clone() const override { return new MotionFunction_Expr(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_CUSTOM; }

    virtual double Get_y(double x) const override;

    /// 三变量求值：t=时间，x=弹簧/力上下文的变形量或位移，v=变形速度。
    /// 驱动（马达）场景只用 t，等价于 Get_y(t)。
    /// Throws on invalid expressions, invalid input states and non-finite results.
    double Evaluate(double t, double x, double v) const;

    /// 返回 true if the expression compiled successfully.
    bool IsValid() const { return m_valid; }

    /// 返回 the original expression string.
    const std::string& GetExpression() const { return m_expr; }

    /// 返回 compile error description (with position); empty when valid.
    const std::string& GetCompileError() const { return m_error; }

  private:
    /// Tokenize + shunting yard + arity validation. Never throws.
    void Compile();
    void ReportError(size_t pos, const std::string& msg);

    std::string m_expr;
    std::string m_error;
    bool m_valid = false;
    std::vector<Token> m_rpn;
    int m_maxStack = 0;  ///< evaluated stack depth bound (small stacks use inline storage)
};

/// @} motion_functions

}  // end namespace motion

#endif
