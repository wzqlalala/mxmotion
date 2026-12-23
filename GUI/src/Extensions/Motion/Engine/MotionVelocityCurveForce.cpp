#pragma execution_character_set("utf-8")

#include "MotionVelocityCurveForce.h"
#include "NativeFlexContact.h"

#include "../UI/MotionUiHelpers.h"
#include "../UI/MotionCurveTable.h"
#include "NativeMotionRuntime.h"
#include "NativeMotionSolver.h"

#include "motion/collision/CollisionModel.h"
#include "motion/functions/Function.h"
#include "motion/functions/Function_Expr.h"
#include "motion/physics/Body.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/ContactSMC.h"
#include "motion/physics/Force.h"
#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/LoadsBody.h"
#include "motion/physics/MaterialSurfaceSMC.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace MxMotionExt
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kDegToRad = kPi / 180.0;
        constexpr double kRadToDeg = 180.0 / kPi;

        double smoothSign(double v, double vEps = 1e-3)
        {
            if (vEps <= 0.0)
                return (v > 0.0) ? 1.0 : ((v < 0.0) ? -1.0 : 0.0);
            if (v >= vEps)
                return 1.0;
            if (v <= -vEps)
                return -1.0;
            const double u = v / vEps;
            return 0.5 * u * (3.0 - u * u);
        }

        double evalCubicStep5(double x, double x0, double h0, double x1, double h1)
        {
            if (std::abs(x1 - x0) <= 1e-15)
                return (x < x0) ? h0 : h1;
            if (x1 > x0)
            {
                if (x <= x0)
                    return h0;
                if (x >= x1)
                    return h1;
                const double u = (x - x0) / (x1 - x0);
                return h0 + (h1 - h0) * u * u * (3.0 - 2.0 * u);
            }
            else
            {
                if (x >= x0)
                    return h0;
                if (x <= x1)
                    return h1;
                const double u = (x0 - x) / (x0 - x1);
                return h0 + (h1 - h0) * u * u * (3.0 - 2.0 * u);
            }
        }

        double evalPiecewiseLinearSorted(const std::vector<double>& xs,
                                         const std::vector<double>& ys,
                                         double x,
                                         PiecewiseCurve1D::Extrapolation extrap)
        {
            if (xs.empty() || ys.empty())
                return 0.0;
            const std::size_t n = std::min(xs.size(), ys.size());
            if (n == 1)
                return ys[0];

            if (x <= xs.front())
            {
                if (extrap == PiecewiseCurve1D::Extrapolation::Linear)
                {
                    const double dx = xs[1] - xs[0];
                    if (std::abs(dx) > 1e-15)
                        return ys[0] + (ys[1] - ys[0]) * ((x - xs[0]) / dx);
                }
                return ys.front();
            }
            if (x >= xs[n - 1])
            {
                if (extrap == PiecewiseCurve1D::Extrapolation::Linear)
                {
                    const double dx = xs[n - 1] - xs[n - 2];
                    if (std::abs(dx) > 1e-15)
                        return ys[n - 1] + (ys[n - 1] - ys[n - 2]) * ((x - xs[n - 1]) / dx);
                }
                return ys[n - 1];
            }

            auto it = std::upper_bound(xs.begin(), xs.begin() + static_cast<std::ptrdiff_t>(n), x);
            std::size_t hi = static_cast<std::size_t>(std::distance(xs.begin(), it));
            if (hi == 0)
                hi = 1;
            if (hi >= n)
                hi = n - 1;
            const std::size_t lo = hi - 1;
            const double dx = xs[hi] - xs[lo];
            if (std::abs(dx) <= 1e-15)
                return ys[lo];
            const double u = (x - xs[lo]) / dx;
            return ys[lo] + u * (ys[hi] - ys[lo]);
        }

        enum class VarId : int
        {
            Time = 0,
            Distance,
            InitDistance,
            Stroke,
            RawRate,
            RelVel,
            CompVel,
            ExtVel,
            XI, YI, ZI,
            DxI, DyI, DzI, DispI,
            VxI, VyI, VzI, SpeedI,
            AxI, AyI, AzI, AccI, GI,
            XJ, YJ, ZJ,
            DxJ, DyJ, DzJ, DispJ,
            VxJ, VyJ, VzJ, SpeedJ,
            AxJ, AyJ, AzJ, AccJ, GJ
        };

        enum class FuncId : int
        {
            Negate = 0,
            Add,
            Sub,
            Mul,
            Div,
            PowOp,
            Abs,
            Sgn,
            Sqrt,
            Sin,
            Cos,
            Tan,
            Asin,
            Acos,
            Atan,
            Atan2,
            Sinh,
            Cosh,
            Tanh,
            Exp,
            Log,
            Log10,
            PowFn,
            Min,
            Max,
            Hypot,
            Pos,
            Neg,
            Heaviside,
            Clamp,
            Lerp,
            IfPos,
            Step5,
            CurveV,
            CurveD
        };

        int expectedFuncArity(FuncId fn)
        {
            switch (fn)
            {
            case FuncId::Negate:
            case FuncId::Abs:
            case FuncId::Sgn:
            case FuncId::Sqrt:
            case FuncId::Sin:
            case FuncId::Cos:
            case FuncId::Tan:
            case FuncId::Asin:
            case FuncId::Acos:
            case FuncId::Atan:
            case FuncId::Sinh:
            case FuncId::Cosh:
            case FuncId::Tanh:
            case FuncId::Exp:
            case FuncId::Log:
            case FuncId::Log10:
            case FuncId::Pos:
            case FuncId::Neg:
            case FuncId::Heaviside:
            case FuncId::CurveV:
            case FuncId::CurveD:
                return 1;
            case FuncId::Add:
            case FuncId::Sub:
            case FuncId::Mul:
            case FuncId::Div:
            case FuncId::PowOp:
            case FuncId::Atan2:
            case FuncId::PowFn:
            case FuncId::Min:
            case FuncId::Max:
            case FuncId::Hypot:
                return 2;
            case FuncId::Clamp:
            case FuncId::Lerp:
            case FuncId::IfPos:
                return 3;
            case FuncId::Step5:
                return 5;
            }
            return 1;
        }

        constexpr double kStdGravityMmS2 = 9806.65;

        bool lookupVar(const QString& ident, VarId& outVar, double& outConst, bool& isConst)
        {
            isConst = false;
            const QString k = ident.toLower();
            if (k == QStringLiteral("pi")) { isConst = true; outConst = kPi; return true; }
            if (k == QStringLiteral("deg")) { isConst = true; outConst = kDegToRad; return true; }
            if (k == QStringLiteral("rad")) { isConst = true; outConst = kRadToDeg; return true; }
            if (k == QStringLiteral("g0")) { isConst = true; outConst = kStdGravityMmS2; return true; }

            if (k == QStringLiteral("t") || k == QStringLiteral("time")) { outVar = VarId::Time; return true; }
            if (k == QStringLiteral("x") || k == QStringLiteral("d") || k == QStringLiteral("s") || k == QStringLiteral("gap"))
            {
                outVar = VarId::Distance;
                return true;
            }
            if (k == QStringLiteral("d0")) { outVar = VarId::InitDistance; return true; }
            if (k == QStringLiteral("stroke")) { outVar = VarId::Stroke; return true; }
            if (k == QStringLiteral("s_dt")) { outVar = VarId::RawRate; return true; }
            if (k == QStringLiteral("v") || k == QStringLiteral("v_rel") || k == QStringLiteral("vr"))
            {
                outVar = VarId::RelVel;
                return true;
            }
            if (k == QStringLiteral("v_comp") || k == QStringLiteral("vc")) { outVar = VarId::CompVel; return true; }
            if (k == QStringLiteral("v_ext") || k == QStringLiteral("ve")) { outVar = VarId::ExtVel; return true; }

            if (k == QStringLiteral("x_i")) { outVar = VarId::XI; return true; }
            if (k == QStringLiteral("y_i")) { outVar = VarId::YI; return true; }
            if (k == QStringLiteral("z_i")) { outVar = VarId::ZI; return true; }
            if (k == QStringLiteral("dx_i")) { outVar = VarId::DxI; return true; }
            if (k == QStringLiteral("dy_i")) { outVar = VarId::DyI; return true; }
            if (k == QStringLiteral("dz_i")) { outVar = VarId::DzI; return true; }
            if (k == QStringLiteral("disp_i")) { outVar = VarId::DispI; return true; }
            if (k == QStringLiteral("vx_i")) { outVar = VarId::VxI; return true; }
            if (k == QStringLiteral("vy_i")) { outVar = VarId::VyI; return true; }
            if (k == QStringLiteral("vz_i")) { outVar = VarId::VzI; return true; }
            if (k == QStringLiteral("speed_i")) { outVar = VarId::SpeedI; return true; }
            if (k == QStringLiteral("ax_i")) { outVar = VarId::AxI; return true; }
            if (k == QStringLiteral("ay_i")) { outVar = VarId::AyI; return true; }
            if (k == QStringLiteral("az_i")) { outVar = VarId::AzI; return true; }
            if (k == QStringLiteral("acc_i")) { outVar = VarId::AccI; return true; }
            if (k == QStringLiteral("g_i")) { outVar = VarId::GI; return true; }

            if (k == QStringLiteral("x_j")) { outVar = VarId::XJ; return true; }
            if (k == QStringLiteral("y_j")) { outVar = VarId::YJ; return true; }
            if (k == QStringLiteral("z_j")) { outVar = VarId::ZJ; return true; }
            if (k == QStringLiteral("dx_j")) { outVar = VarId::DxJ; return true; }
            if (k == QStringLiteral("dy_j")) { outVar = VarId::DyJ; return true; }
            if (k == QStringLiteral("dz_j")) { outVar = VarId::DzJ; return true; }
            if (k == QStringLiteral("disp_j")) { outVar = VarId::DispJ; return true; }
            if (k == QStringLiteral("vx_j")) { outVar = VarId::VxJ; return true; }
            if (k == QStringLiteral("vy_j")) { outVar = VarId::VyJ; return true; }
            if (k == QStringLiteral("vz_j")) { outVar = VarId::VzJ; return true; }
            if (k == QStringLiteral("speed_j")) { outVar = VarId::SpeedJ; return true; }
            if (k == QStringLiteral("ax_j")) { outVar = VarId::AxJ; return true; }
            if (k == QStringLiteral("ay_j")) { outVar = VarId::AyJ; return true; }
            if (k == QStringLiteral("az_j")) { outVar = VarId::AzJ; return true; }
            if (k == QStringLiteral("acc_j")) { outVar = VarId::AccJ; return true; }
            if (k == QStringLiteral("g_j")) { outVar = VarId::GJ; return true; }

            return false;
        }

        bool lookupFunc(const QString& ident, FuncId& outFn)
        {
            const QString k = ident.toLower();
            if (k == QStringLiteral("abs") || k == QStringLiteral("fabs")) { outFn = FuncId::Abs; return true; }
            if (k == QStringLiteral("sgn") || k == QStringLiteral("sign")) { outFn = FuncId::Sgn; return true; }
            if (k == QStringLiteral("sqrt")) { outFn = FuncId::Sqrt; return true; }
            if (k == QStringLiteral("sin")) { outFn = FuncId::Sin; return true; }
            if (k == QStringLiteral("cos")) { outFn = FuncId::Cos; return true; }
            if (k == QStringLiteral("tan")) { outFn = FuncId::Tan; return true; }
            if (k == QStringLiteral("asin")) { outFn = FuncId::Asin; return true; }
            if (k == QStringLiteral("acos")) { outFn = FuncId::Acos; return true; }
            if (k == QStringLiteral("atan")) { outFn = FuncId::Atan; return true; }
            if (k == QStringLiteral("atan2")) { outFn = FuncId::Atan2; return true; }
            if (k == QStringLiteral("sinh")) { outFn = FuncId::Sinh; return true; }
            if (k == QStringLiteral("cosh")) { outFn = FuncId::Cosh; return true; }
            if (k == QStringLiteral("tanh")) { outFn = FuncId::Tanh; return true; }
            if (k == QStringLiteral("exp")) { outFn = FuncId::Exp; return true; }
            if (k == QStringLiteral("log") || k == QStringLiteral("ln")) { outFn = FuncId::Log; return true; }
            if (k == QStringLiteral("log10")) { outFn = FuncId::Log10; return true; }
            if (k == QStringLiteral("pow")) { outFn = FuncId::PowFn; return true; }
            if (k == QStringLiteral("min")) { outFn = FuncId::Min; return true; }
            if (k == QStringLiteral("max")) { outFn = FuncId::Max; return true; }
            if (k == QStringLiteral("hypot")) { outFn = FuncId::Hypot; return true; }
            if (k == QStringLiteral("pos")) { outFn = FuncId::Pos; return true; }
            if (k == QStringLiteral("neg")) { outFn = FuncId::Neg; return true; }
            if (k == QStringLiteral("heaviside")) { outFn = FuncId::Heaviside; return true; }
            if (k == QStringLiteral("clamp")) { outFn = FuncId::Clamp; return true; }
            if (k == QStringLiteral("lerp")) { outFn = FuncId::Lerp; return true; }
            if (k == QStringLiteral("if_pos")) { outFn = FuncId::IfPos; return true; }
            if (k == QStringLiteral("step")) { outFn = FuncId::Step5; return true; }
            if (k == QStringLiteral("curve_v") || k == QStringLiteral("fv")) { outFn = FuncId::CurveV; return true; }
            if (k == QStringLiteral("curve_d") || k == QStringLiteral("fd")) { outFn = FuncId::CurveD; return true; }
            return false;
        }

        double readVarFromContext(VarId id, const BodyForceEvalContext& ctx)
        {
            switch (id)
            {
            case VarId::Time: return ctx.timeSec;
            case VarId::Distance: return ctx.distance;
            case VarId::InitDistance: return ctx.initialDistance;
            case VarId::Stroke: return ctx.compressionStroke;
            case VarId::RawRate: return ctx.rawCoordRate;
            case VarId::RelVel: return ctx.relVelocity;
            case VarId::CompVel: return ctx.compressionVelocity;
            case VarId::ExtVel: return ctx.extensionVelocity;
            case VarId::XI: return ctx.xI;
            case VarId::YI: return ctx.yI;
            case VarId::ZI: return ctx.zI;
            case VarId::DxI: return ctx.dxI;
            case VarId::DyI: return ctx.dyI;
            case VarId::DzI: return ctx.dzI;
            case VarId::DispI: return ctx.dispI;
            case VarId::VxI: return ctx.vxI;
            case VarId::VyI: return ctx.vyI;
            case VarId::VzI: return ctx.vzI;
            case VarId::SpeedI: return ctx.speedI;
            case VarId::AxI: return ctx.axI;
            case VarId::AyI: return ctx.ayI;
            case VarId::AzI: return ctx.azI;
            case VarId::AccI: return ctx.accI;
            case VarId::GI: return ctx.accI / kStdGravityMmS2;
            case VarId::XJ: return ctx.xJ;
            case VarId::YJ: return ctx.yJ;
            case VarId::ZJ: return ctx.zJ;
            case VarId::DxJ: return ctx.dxJ;
            case VarId::DyJ: return ctx.dyJ;
            case VarId::DzJ: return ctx.dzJ;
            case VarId::DispJ: return ctx.dispJ;
            case VarId::VxJ: return ctx.vxJ;
            case VarId::VyJ: return ctx.vyJ;
            case VarId::VzJ: return ctx.vzJ;
            case VarId::SpeedJ: return ctx.speedJ;
            case VarId::AxJ: return ctx.axJ;
            case VarId::AyJ: return ctx.ayJ;
            case VarId::AzJ: return ctx.azJ;
            case VarId::AccJ: return ctx.accJ;
            case VarId::GJ: return ctx.accJ / kStdGravityMmS2;
            }
            return 0.0;
        }
    } // namespace

    struct VelocityStateExpr::TokenItem
    {
        enum Kind
        {
            Number,
            Variable,
            OpOrFunc
        };
        Kind kind = Number;
        double number = 0.0;
        VarId var = VarId::RelVel;
        FuncId fn = FuncId::Add;
    };

    VelocityStateExpr::VelocityStateExpr(const QString& exprText)
    {
        compile(exprText, nullptr);
    }

    bool VelocityStateExpr::compile(const QString& exprText, QString* outError)
    {
        m_source = exprText.trimmed();
        m_error.clear();
        m_valid = false;
        m_rpn.reset();

        auto fail = [&](const QString& msg) -> bool {
            m_error = msg;
            if (outError)
                *outError = msg;
            return false;
        };

        if (m_source.isEmpty())
            return fail(QStringLiteral("表达式为空"));

        struct StackEntry
        {
            bool isLeftParen = false;
            bool isFunctionCall = false;
            FuncId fn = FuncId::Add;
            int precedence = 0;
            bool rightAssoc = false;
            int argCount = 1;
        };

        auto rpn = std::make_shared<std::vector<TokenItem>>();
        std::vector<StackEntry> opStack;

        const QByteArray utf8 = m_source.toUtf8();
        const char* s = utf8.constData();
        const int len = utf8.size();
        int pos = 0;
        bool expectOperand = true;

        auto pushOp = [&](FuncId op, int prec, bool rightAssoc) -> bool {
            while (!opStack.empty() && !opStack.back().isLeftParen)
            {
                const auto& top = opStack.back();
                if ((rightAssoc && prec < top.precedence) || (!rightAssoc && prec <= top.precedence))
                {
                    TokenItem item;
                    item.kind = TokenItem::OpOrFunc;
                    item.fn = top.fn;
                    rpn->push_back(item);
                    opStack.pop_back();
                }
                else
                {
                    break;
                }
            }
            StackEntry e;
            e.fn = op;
            e.precedence = prec;
            e.rightAssoc = rightAssoc;
            opStack.push_back(e);
            return true;
        };

        while (pos < len)
        {
            const unsigned char ch = static_cast<unsigned char>(s[pos]);
            if (std::isspace(ch))
            {
                ++pos;
                continue;
            }

            if (expectOperand && (ch == '+' || ch == '-'))
            {
                if (ch == '-')
                    pushOp(FuncId::Negate, 4, true);
                ++pos;
                continue;
            }

            if (std::isdigit(ch) || ch == '.')
            {
                if (!expectOperand)
                    return fail(QStringLiteral("数值前缺少运算符"));
                char* endPtr = nullptr;
                const double val = std::strtod(s + pos, &endPtr);
                if (endPtr == s + pos || !std::isfinite(val))
                    return fail(QStringLiteral("无法解析常数项"));
                TokenItem item;
                item.kind = TokenItem::Number;
                item.number = val;
                rpn->push_back(item);
                pos = static_cast<int>(endPtr - s);
                expectOperand = false;
                continue;
            }

            if (std::isalpha(ch) || ch == '_')
            {
                if (!expectOperand)
                    return fail(QStringLiteral("标识符前缺少运算符"));
                const int start = pos;
                while (pos < len)
                {
                    const unsigned char c2 = static_cast<unsigned char>(s[pos]);
                    if (std::isalnum(c2) || c2 == '_')
                        ++pos;
                    else
                        break;
                }
                const QString ident = QString::fromUtf8(s + start, pos - start);
                int lookahead = pos;
                while (lookahead < len && std::isspace(static_cast<unsigned char>(s[lookahead])))
                    ++lookahead;
                if (lookahead < len && s[lookahead] == '(')
                {
                    FuncId fn = FuncId::Abs;
                    if (!lookupFunc(ident, fn))
                        return fail(QStringLiteral("未知函数名：%1").arg(ident));
                    StackEntry call;
                    call.isLeftParen = true;
                    call.isFunctionCall = true;
                    call.fn = fn;
                    call.argCount = 1;
                    opStack.push_back(call);
                    pos = lookahead + 1;
                    expectOperand = true;
                    continue;
                }
                else
                {
                    VarId var = VarId::RelVel;
                    double cval = 0.0;
                    bool isConst = false;
                    if (!lookupVar(ident, var, cval, isConst))
                        return fail(QStringLiteral("未知变量：%1").arg(ident));
                    TokenItem item;
                    if (isConst)
                    {
                        item.kind = TokenItem::Number;
                        item.number = cval;
                    }
                    else
                    {
                        item.kind = TokenItem::Variable;
                        item.var = var;
                    }
                    rpn->push_back(item);
                    expectOperand = false;
                    continue;
                }
            }

            if (ch == '(')
            {
                if (!expectOperand)
                    return fail(QStringLiteral("左括号前缺少运算符"));
                StackEntry lp;
                lp.isLeftParen = true;
                opStack.push_back(lp);
                ++pos;
                expectOperand = true;
                continue;
            }

            if (ch == ',')
            {
                if (expectOperand)
                    return fail(QStringLiteral("逗号前缺少参数表达式"));
                while (!opStack.empty() && !opStack.back().isLeftParen)
                {
                    TokenItem item;
                    item.kind = TokenItem::OpOrFunc;
                    item.fn = opStack.back().fn;
                    rpn->push_back(item);
                    opStack.pop_back();
                }
                if (opStack.empty() || !opStack.back().isFunctionCall)
                    return fail(QStringLiteral("逗号只能用于多参数函数调用中"));
                opStack.back().argCount += 1;
                ++pos;
                expectOperand = true;
                continue;
            }

            if (ch == ')')
            {
                if (expectOperand)
                    return fail(QStringLiteral("右括号前缺少参数或操作数"));
                while (!opStack.empty() && !opStack.back().isLeftParen)
                {
                    TokenItem item;
                    item.kind = TokenItem::OpOrFunc;
                    item.fn = opStack.back().fn;
                    rpn->push_back(item);
                    opStack.pop_back();
                }
                if (opStack.empty())
                    return fail(QStringLiteral("括号不匹配：多余的右括号"));
                const StackEntry open = opStack.back();
                opStack.pop_back();
                if (open.isFunctionCall)
                {
                    const int expected = expectedFuncArity(open.fn);
                    if (open.argCount != expected)
                        return fail(QStringLiteral("函数参数个数不匹配（期望 %1 个，实际 %2 个）").arg(expected).arg(open.argCount));
                    TokenItem item;
                    item.kind = TokenItem::OpOrFunc;
                    item.fn = open.fn;
                    rpn->push_back(item);
                }
                ++pos;
                expectOperand = false;
                continue;
            }

            if (expectOperand)
                return fail(QStringLiteral("运算符 '%1' 前缺少操作数").arg(QLatin1Char(static_cast<char>(ch))));

            if (ch == '+')
                pushOp(FuncId::Add, 1, false);
            else if (ch == '-')
                pushOp(FuncId::Sub, 1, false);
            else if (ch == '*')
                pushOp(FuncId::Mul, 2, false);
            else if (ch == '/')
                pushOp(FuncId::Div, 2, false);
            else if (ch == '^')
                pushOp(FuncId::PowOp, 3, true);
            else
                return fail(QStringLiteral("不支持的字符：%1").arg(QLatin1Char(static_cast<char>(ch))));

            ++pos;
            expectOperand = true;
        }

        if (expectOperand)
            return fail(QStringLiteral("表达式末尾缺少操作数"));

        while (!opStack.empty())
        {
            if (opStack.back().isLeftParen)
                return fail(QStringLiteral("括号未闭合"));
            TokenItem item;
            item.kind = TokenItem::OpOrFunc;
            item.fn = opStack.back().fn;
            rpn->push_back(item);
            opStack.pop_back();
        }

        int depth = 0;
        for (const auto& t : *rpn)
        {
            if (t.kind == TokenItem::Number || t.kind == TokenItem::Variable)
            {
                ++depth;
            }
            else
            {
                const int arity = expectedFuncArity(t.fn);
                if (depth < arity)
                    return fail(QStringLiteral("表达式语法栈不平衡"));
                depth = depth - arity + 1;
            }
        }
        if (depth != 1)
            return fail(QStringLiteral("表达式结果不唯一"));

        m_rpn = rpn;
        m_valid = true;
        return true;
    }

    double VelocityStateExpr::evaluate(const BodyForceEvalContext& ctx) const
    {
        if (!m_valid || !m_rpn)
            return 0.0;

        double stackBuf[64];
        int sp = 0;
        auto push = [&](double v) {
            if (sp < 64)
                stackBuf[sp++] = std::isfinite(v) ? v : 0.0;
        };
        auto pop = [&]() -> double {
            return (sp > 0) ? stackBuf[--sp] : 0.0;
        };

        for (const auto& tok : *m_rpn)
        {
            if (tok.kind == TokenItem::Number)
            {
                push(tok.number);
                continue;
            }
            if (tok.kind == TokenItem::Variable)
            {
                push(readVarFromContext(tok.var, ctx));
                continue;
            }

            switch (tok.fn)
            {
            case FuncId::Negate:
                push(-pop());
                break;
            case FuncId::Add: {
                const double b = pop(), a = pop();
                push(a + b);
                break;
            }
            case FuncId::Sub: {
                const double b = pop(), a = pop();
                push(a - b);
                break;
            }
            case FuncId::Mul: {
                const double b = pop(), a = pop();
                push(a * b);
                break;
            }
            case FuncId::Div: {
                const double b = pop(), a = pop();
                push(std::abs(b) > 1e-15 ? (a / b) : 0.0);
                break;
            }
            case FuncId::PowOp:
            case FuncId::PowFn: {
                const double b = pop(), a = pop();
                push(std::pow(a, b));
                break;
            }
            case FuncId::Abs:
                push(std::abs(pop()));
                break;
            case FuncId::Sgn:
                push(smoothSign(pop(), 1e-4));
                break;
            case FuncId::Sqrt:
                push(std::sqrt(std::max(0.0, pop())));
                break;
            case FuncId::Sin:
                push(std::sin(pop()));
                break;
            case FuncId::Cos:
                push(std::cos(pop()));
                break;
            case FuncId::Tan:
                push(std::tan(pop()));
                break;
            case FuncId::Asin:
                push(std::asin(std::max(-1.0, std::min(1.0, pop()))));
                break;
            case FuncId::Acos:
                push(std::acos(std::max(-1.0, std::min(1.0, pop()))));
                break;
            case FuncId::Atan:
                push(std::atan(pop()));
                break;
            case FuncId::Atan2: {
                const double x = pop(), y = pop();
                push(std::atan2(y, x));
                break;
            }
            case FuncId::Sinh:
                push(std::sinh(pop()));
                break;
            case FuncId::Cosh:
                push(std::cosh(pop()));
                break;
            case FuncId::Tanh:
                push(std::tanh(pop()));
                break;
            case FuncId::Exp:
                push(std::exp(std::min(80.0, pop())));
                break;
            case FuncId::Log:
                push(std::log(std::max(1e-15, pop())));
                break;
            case FuncId::Log10:
                push(std::log10(std::max(1e-15, pop())));
                break;
            case FuncId::Min: {
                const double b = pop(), a = pop();
                push(std::min(a, b));
                break;
            }
            case FuncId::Max: {
                const double b = pop(), a = pop();
                push(std::max(a, b));
                break;
            }
            case FuncId::Hypot: {
                const double b = pop(), a = pop();
                push(std::hypot(a, b));
                break;
            }
            case FuncId::Pos:
                push(std::max(0.0, pop()));
                break;
            case FuncId::Neg:
                push(std::max(0.0, -pop()));
                break;
            case FuncId::Heaviside:
                push(pop() >= 0.0 ? 1.0 : 0.0);
                break;
            case FuncId::Clamp: {
                const double hi = pop(), lo = pop(), val = pop();
                push(std::max(lo, std::min(hi, val)));
                break;
            }
            case FuncId::Lerp: {
                const double u = pop(), b = pop(), a = pop();
                push(a + (b - a) * u);
                break;
            }
            case FuncId::IfPos: {
                const double negVal = pop(), posVal = pop(), cond = pop();
                push(cond >= 0.0 ? posVal : negVal);
                break;
            }
            case FuncId::Step5: {
                const double h1 = pop(), x1 = pop(), h0 = pop(), x0 = pop(), x = pop();
                push(evalCubicStep5(x, x0, h0, x1, h1));
                break;
            }
            case FuncId::CurveV: {
                const double arg = pop();
                push((ctx.curveV && ctx.curveV->isActive()) ? ctx.curveV->evaluate(arg, ctx.timeSec, ctx.distance) : 0.0);
                break;
            }
            case FuncId::CurveD: {
                const double arg = pop();
                push((ctx.curveD && ctx.curveD->isActive()) ? ctx.curveD->evaluate(arg, ctx.timeSec, ctx.relVelocity) : 0.0);
                break;
            }
            }
        }
        return (sp > 0 && std::isfinite(stackBuf[0])) ? stackBuf[0] : 0.0;
    }

    bool VelocityStateExpr::referencesCurveV() const
    {
        if (!m_valid || !m_rpn)
            return false;
        for (const auto& tok : *m_rpn)
        {
            if (tok.kind == TokenItem::OpOrFunc && tok.fn == FuncId::CurveV)
                return true;
        }
        return false;
    }

    bool VelocityStateExpr::referencesCurveD() const
    {
        if (!m_valid || !m_rpn)
            return false;
        for (const auto& tok : *m_rpn)
        {
            if (tok.kind == TokenItem::OpOrFunc && tok.fn == FuncId::CurveD)
                return true;
        }
        return false;
    }

    double VelocityStateExpr::evaluate1D(double primaryVar, double timeSec, double auxDistance) const
    {
        BodyForceEvalContext ctx;
        ctx.timeSec = timeSec;
        ctx.relVelocity = primaryVar;
        ctx.rawCoordRate = primaryVar;
        ctx.compressionVelocity = -primaryVar;
        ctx.extensionVelocity = primaryVar;
        ctx.distance = (std::abs(auxDistance) > 0.0) ? auxDistance : primaryVar;
        ctx.compressionStroke = primaryVar;
        return evaluate(ctx);
    }

    // =========================================================================
    // PiecewiseCurve1D
    // =========================================================================

    bool PiecewiseCurve1D::isActive() const
    {
        if (mode == Mode::Table)
            return xs.size() >= 2 && xs.size() == ys.size();
        if (mode == Mode::Expression)
            return !expression.trimmed().isEmpty();
        return false;
    }

    bool PiecewiseCurve1D::validate(QString* outError) const
    {
        if (mode == Mode::None)
            return true;
        if (mode == Mode::Table)
        {
            if (xs.size() < 2 || xs.size() != ys.size())
            {
                if (outError)
                    *outError = QStringLiteral("分段线性曲线至少需要 2 组配对节点数据。");
                return false;
            }
            for (std::size_t i = 0; i < xs.size(); ++i)
            {
                if (!std::isfinite(xs[i]) || !std::isfinite(ys[i]))
                {
                    if (outError)
                        *outError = QStringLiteral("曲线节点包含非有限数值。");
                    return false;
                }
                if (i > 0 && xs[i] <= xs[i - 1])
                {
                    if (outError)
                        *outError = QStringLiteral("曲线自变量节点必须严格递增（第 %1 行 <= 第 %2 行）。").arg(i + 1).arg(i);
                    return false;
                }
            }
            return true;
        }
        if (mode == Mode::Expression)
        {
            VelocityStateExpr expr;
            return expr.compile(expression, outError);
        }
        return true;
    }

    void PiecewiseCurve1D::setSortedPoints(const std::vector<double>& inX, const std::vector<double>& inY)
    {
        const std::size_t n = std::min(inX.size(), inY.size());
        std::vector<std::pair<double, double>> pts;
        pts.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            if (std::isfinite(inX[i]) && std::isfinite(inY[i]))
                pts.emplace_back(inX[i], inY[i]);
        }
        std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        xs.clear();
        ys.clear();
        for (const auto& p : pts)
        {
            if (!xs.empty() && std::abs(p.first - xs.back()) <= 1e-12)
            {
                ys.back() = p.second;
            }
            else
            {
                xs.push_back(p.first);
                ys.push_back(p.second);
            }
        }
    }

    bool PiecewiseCurve1D::parsePointsFromText(const QString& csvOrTsvText,
                                               std::vector<double>& outX,
                                               std::vector<double>& outY,
                                               QString* outError)
    {
        outX.clear();
        outY.clear();
        const QStringList lines = csvOrTsvText.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
        std::vector<std::pair<double, double>> pts;
        for (const QString& rawLine : lines)
        {
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('$')))
                continue;
            const QStringList cols = line.split(QRegularExpression(QStringLiteral("[\t,;\\s]+")), QString::SkipEmptyParts);
            if (cols.size() < 2)
                continue;
            double x = 0.0, y = 0.0;
            if (!evalMotionCalcText(cols[0], x) || !evalMotionCalcText(cols[1], y))
                continue;
            pts.emplace_back(x, y);
        }
        if (pts.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("至少需要 2 行有效的两列数值。");
            return false;
        }
        std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& p : pts)
        {
            if (!outX.empty() && std::abs(p.first - outX.back()) <= 1e-12)
                outY.back() = p.second;
            else
            {
                outX.push_back(p.first);
                outY.push_back(p.second);
            }
        }
        if (outX.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("去重后不足 2 个不同横坐标节点。");
            return false;
        }
        return true;
    }

    double PiecewiseCurve1D::evaluate(double rawInput, double timeSec, double auxDistance) const
    {
        const double input = useAbsInput ? std::abs(rawInput) : rawInput;
        if (mode == Mode::Table)
            return evalPiecewiseLinearSorted(xs, ys, input, extrapolation);
        if (mode == Mode::Expression)
        {
            const QString trimmed = expression.trimmed();
            if (trimmed.isEmpty())
                return 0.0;
            if (m_cachedExprSource != trimmed)
            {
                m_cachedExprSource = trimmed;
                m_cachedExpr.compile(trimmed, nullptr);
            }
            return m_cachedExpr.evaluate1D(input, timeSec, auxDistance);
        }
        return 0.0;
    }

    QJsonObject PiecewiseCurve1D::toJson() const
    {
        QJsonObject obj;
        QString modeStr = QStringLiteral("None");
        if (mode == Mode::Table)
            modeStr = QStringLiteral("Table");
        else if (mode == Mode::Expression)
            modeStr = QStringLiteral("Expression");
        obj.insert(QStringLiteral("mode"), modeStr);
        obj.insert(QStringLiteral("useAbsInput"), useAbsInput);
        obj.insert(QStringLiteral("extrapolation"),
                   extrapolation == Extrapolation::Linear ? QStringLiteral("Linear") : QStringLiteral("Clamp"));
        QJsonArray arrX, arrY;
        for (double v : xs)
            arrX.append(v);
        for (double v : ys)
            arrY.append(v);
        obj.insert(QStringLiteral("xs"), arrX);
        obj.insert(QStringLiteral("ys"), arrY);
        obj.insert(QStringLiteral("expression"), expression.trimmed());
        return obj;
    }

    PiecewiseCurve1D PiecewiseCurve1D::fromJson(const QJsonObject& obj)
    {
        PiecewiseCurve1D c;
        const QString modeStr = obj.value(QStringLiteral("mode")).toString(QStringLiteral("None"));
        if (modeStr.compare(QStringLiteral("Table"), Qt::CaseInsensitive) == 0)
            c.mode = Mode::Table;
        else if (modeStr.compare(QStringLiteral("Expression"), Qt::CaseInsensitive) == 0)
            c.mode = Mode::Expression;
        else
            c.mode = Mode::None;

        c.useAbsInput = obj.value(QStringLiteral("useAbsInput")).toBool(false);
        const QString extStr = obj.value(QStringLiteral("extrapolation")).toString(QStringLiteral("Clamp"));
        c.extrapolation = (extStr.compare(QStringLiteral("Linear"), Qt::CaseInsensitive) == 0)
                              ? Extrapolation::Linear
                              : Extrapolation::Clamp;

        std::vector<double> rx, ry;
        for (const auto& v : obj.value(QStringLiteral("xs")).toArray())
            rx.push_back(v.toDouble());
        for (const auto& v : obj.value(QStringLiteral("ys")).toArray())
            ry.push_back(v.toDouble());
        c.setSortedPoints(rx, ry);
        c.expression = obj.value(QStringLiteral("expression")).toString().trimmed();
        return c;
    }

    // =========================================================================
    // SpringVelocityCurveLaw
    // =========================================================================

    bool SpringVelocityCurveLaw::hasActiveCurve() const
    {
        return enabled && (stiffnessCurve.isActive() || dampingCurve.isActive() || unilateralCompressionOnly);
    }

    bool SpringVelocityCurveLaw::validate(QString* outError) const
    {
        if (!enabled)
            return true;
        QString err;
        if (!stiffnessCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("速度—刚度曲线无效：%1").arg(err);
            return false;
        }
        if (!dampingCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("速度—阻尼曲线无效：%1").arg(err);
            return false;
        }
        return true;
    }

    double SpringVelocityCurveLaw::evaluateForceUi(double timeSec,
                                                   double freeValueUi,
                                                   double currentValueUi,
                                                   double velUi,
                                                   double baseStiffnessUi,
                                                   double baseDampingUi,
                                                   bool baseDampingEnabled,
                                                   double preloadUi) const
    {
        const double deformation = currentValueUi - freeValueUi; // > 0 伸长, < 0 受压缩短
        if (enabled && unilateralCompressionOnly && deformation >= 0.0)
            return 0.0;

        const double kEff = (enabled && stiffnessCurve.isActive())
                                ? stiffnessCurve.evaluate(velUi, timeSec, deformation)
                                : baseStiffnessUi;
        const double fElastic = preloadUi - kEff * deformation;

        double fDamp = 0.0;
        if (enabled && dampingCurve.isActive())
        {
            if (!dampingCurveIsForce)
            {
                const double cEff = dampingCurve.evaluate(velUi, timeSec, deformation);
                fDamp = -cEff * velUi;
            }
            else
            {
                if (dampingCurve.useAbsInput)
                {
                    const double fMag = dampingCurve.evaluate(std::abs(velUi), timeSec, deformation);
                    fDamp = -smoothSign(velUi, 1e-2) * fMag;
                }
                else
                {
                    // 带符号阻尼力曲线：横轴为 velUi（伸长>0，压缩<0），正值表示阻抗对应方向运动
                    fDamp = -dampingCurve.evaluate(velUi, timeSec, deformation);
                }
            }
        }
        else if (baseDampingEnabled)
        {
            fDamp = -baseDampingUi * velUi;
        }

        double fTotal = fElastic + fDamp;
        if (enabled && unilateralCompressionOnly)
        {
            // 单向受压支承：回弹脱离瞬间做平滑非负截断，防止负向黏滞吸力拉拽冲击体
            fTotal = std::max(0.0, fTotal);
        }
        return std::isfinite(fTotal) ? fTotal : 0.0;
    }

    QJsonObject SpringVelocityCurveLaw::toJson() const
    {
        QJsonObject obj;
        obj.insert(QStringLiteral("enabled"), enabled);
        obj.insert(QStringLiteral("unilateralCompressionOnly"), unilateralCompressionOnly);
        obj.insert(QStringLiteral("dampingCurveIsForce"), dampingCurveIsForce);
        obj.insert(QStringLiteral("stiffnessCurve"), stiffnessCurve.toJson());
        obj.insert(QStringLiteral("dampingCurve"), dampingCurve.toJson());
        return obj;
    }

    SpringVelocityCurveLaw SpringVelocityCurveLaw::fromJson(const QJsonObject& obj)
    {
        SpringVelocityCurveLaw law;
        if (obj.isEmpty())
            return law;
        law.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
        law.unilateralCompressionOnly = obj.value(QStringLiteral("unilateralCompressionOnly")).toBool(false);
        law.dampingCurveIsForce = obj.value(QStringLiteral("dampingCurveIsForce")).toBool(false);
        law.stiffnessCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("stiffnessCurve")).toObject());
        law.dampingCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("dampingCurve")).toObject());
        return law;
    }

    // =========================================================================
    // ForceVelocityCurveLaw
    // =========================================================================

    bool ForceVelocityCurveLaw::hasActiveTerm() const
    {
        return enabled && (loadVsRelVelCurve.isActive() || loadVsGapCurve.isActive() || !stateFormula.trimmed().isEmpty());
    }

    bool ForceVelocityCurveLaw::validate(QString* outError) const
    {
        if (!enabled)
            return true;
        QString err;
        if (!loadVsRelVelCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("载荷—相对速度曲线 F(v_rel) 无效：%1").arg(err);
            return false;
        }
        if (!loadVsGapCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("载荷—间隙/行程曲线 F(d) 无效：%1").arg(err);
            return false;
        }
        if (!stateFormula.trimmed().isEmpty())
        {
            VelocityStateExpr expr;
            if (!expr.compile(stateFormula, &err))
            {
                if (outError)
                    *outError = QStringLiteral("状态载荷公式无效：%1").arg(err);
                return false;
            }
        }
        return true;
    }

    double ForceVelocityCurveLaw::evaluateUserLoadN(const BodyForceEvalContext& ctx, double baseMagnitudeN) const
    {
        if (!enabled)
            return baseMagnitudeN;

        const QString formulaTrimmed = stateFormula.trimmed();
        bool hasFormula = false;
        bool formulaUsesCurveV = false;
        bool formulaUsesCurveD = false;
        if (!formulaTrimmed.isEmpty())
        {
            if (m_cachedFormulaSource != formulaTrimmed)
            {
                m_cachedFormulaSource = formulaTrimmed;
                m_cachedFormula.compile(formulaTrimmed, nullptr);
            }
            hasFormula = m_cachedFormula.isValid();
            formulaUsesCurveV = hasFormula && m_cachedFormula.referencesCurveV();
            formulaUsesCurveD = hasFormula && m_cachedFormula.referencesCurveD();
        }

        double totalN = includeBaseMagnitude ? baseMagnitudeN : 0.0;
        if (loadVsRelVelCurve.isActive() && !formulaUsesCurveV)
        {
            totalN += loadVsRelVelCurve.evaluate(ctx.relVelocity, ctx.timeSec, ctx.distance);
        }
        if (loadVsGapCurve.isActive() && !formulaUsesCurveD)
        {
            const double gapArg = gapCurveUsesStroke ? ctx.compressionStroke : ctx.distance;
            totalN += loadVsGapCurve.evaluate(gapArg, ctx.timeSec, ctx.relVelocity);
        }
        if (hasFormula)
        {
            BodyForceEvalContext formulaCtx = ctx;
            formulaCtx.curveV = &loadVsRelVelCurve;
            formulaCtx.curveD = &loadVsGapCurve;
            totalN += m_cachedFormula.evaluate(formulaCtx);
        }
        return std::isfinite(totalN) ? totalN : 0.0;
    }

    QJsonObject ForceVelocityCurveLaw::toJson() const
    {
        QJsonObject obj;
        obj.insert(QStringLiteral("enabled"), enabled);
        obj.insert(QStringLiteral("polarity"),
                   polarity == Polarity::TensionPositive ? QStringLiteral("TensionPositive")
                                                         : QStringLiteral("RepulsionPositive"));
        obj.insert(QStringLiteral("includeBaseMagnitude"), includeBaseMagnitude);
        obj.insert(QStringLiteral("gapCurveUsesStroke"), gapCurveUsesStroke);
        obj.insert(QStringLiteral("refBodyId"), refBodyId);
        obj.insert(QStringLiteral("loadVsRelVelCurve"), loadVsRelVelCurve.toJson());
        obj.insert(QStringLiteral("loadVsGapCurve"), loadVsGapCurve.toJson());
        obj.insert(QStringLiteral("stateFormula"), stateFormula.trimmed());
        return obj;
    }

    ForceVelocityCurveLaw ForceVelocityCurveLaw::fromJson(const QJsonObject& obj)
    {
        ForceVelocityCurveLaw law;
        if (obj.isEmpty())
            return law;
        law.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
        const QString pol = obj.value(QStringLiteral("polarity")).toString(QStringLiteral("RepulsionPositive"));
        law.polarity = (pol.compare(QStringLiteral("TensionPositive"), Qt::CaseInsensitive) == 0)
                           ? Polarity::TensionPositive
                           : Polarity::RepulsionPositive;
        law.includeBaseMagnitude = obj.value(QStringLiteral("includeBaseMagnitude")).toBool(false);
        law.gapCurveUsesStroke = obj.value(QStringLiteral("gapCurveUsesStroke")).toBool(false);
        law.refBodyId = obj.value(QStringLiteral("refBodyId")).toInt(-1);
        law.loadVsRelVelCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("loadVsRelVelCurve")).toObject());
        law.loadVsGapCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("loadVsGapCurve")).toObject());
        law.stateFormula = obj.value(QStringLiteral("stateFormula")).toString().trimmed();
        return law;
    }

    // =========================================================================
    // ContactVelocityCurveLaw
    // =========================================================================

    bool ContactVelocityCurveLaw::hasActiveCurve() const
    {
        if (!enabled)
            return false;
        const bool stiffActive = (stiffnessMode != StiffnessMode::BaseConstant) && stiffnessCurve.isActive();
        const bool dampActive = (dampingMode != DampingMode::BaseConstant) && dampingCurve.isActive();
        return stiffActive || dampActive;
    }

    bool ContactVelocityCurveLaw::validate(QString* outError) const
    {
        if (!enabled)
            return true;
        QString err;
        if (stiffnessMode != StiffnessMode::BaseConstant && !stiffnessCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("接触支撑刚度曲线无效：%1").arg(err);
            return false;
        }
        if (dampingMode != DampingMode::BaseConstant && !dampingCurve.validate(&err))
        {
            if (outError)
                *outError = QStringLiteral("接触阻尼/恢复系数曲线无效：%1").arg(err);
            return false;
        }
        return true;
    }

    QJsonObject ContactVelocityCurveLaw::toJson() const
    {
        QJsonObject obj;
        obj.insert(QStringLiteral("enabled"), enabled);
        obj.insert(QStringLiteral("latchImpactSpeedPerBounce"), latchImpactSpeedPerBounce);

        QString stiffStr = QStringLiteral("StiffnessVsImpactSpeed");
        if (stiffnessMode == StiffnessMode::BaseConstant)
            stiffStr = QStringLiteral("BaseConstant");
        else if (stiffnessMode == StiffnessMode::ForceVsPenetration)
            stiffStr = QStringLiteral("ForceVsPenetration");
        obj.insert(QStringLiteral("stiffnessMode"), stiffStr);

        QString dampStr = QStringLiteral("DampingCoeffVsSpeed");
        if (dampingMode == DampingMode::BaseConstant)
            dampStr = QStringLiteral("BaseConstant");
        else if (dampingMode == DampingMode::DampingForceVsSpeed)
            dampStr = QStringLiteral("DampingForceVsSpeed");
        else if (dampingMode == DampingMode::RestitutionVsSpeed)
            dampStr = QStringLiteral("RestitutionVsSpeed");
        obj.insert(QStringLiteral("dampingMode"), dampStr);

        obj.insert(QStringLiteral("stiffnessCurve"), stiffnessCurve.toJson());
        obj.insert(QStringLiteral("dampingCurve"), dampingCurve.toJson());
        return obj;
    }

    ContactVelocityCurveLaw ContactVelocityCurveLaw::fromJson(const QJsonObject& obj)
    {
        ContactVelocityCurveLaw law;
        if (obj.isEmpty())
            return law;
        law.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
        law.latchImpactSpeedPerBounce = obj.value(QStringLiteral("latchImpactSpeedPerBounce")).toBool(true);

        const QString stiffStr = obj.value(QStringLiteral("stiffnessMode")).toString(QStringLiteral("StiffnessVsImpactSpeed"));
        if (stiffStr.compare(QStringLiteral("BaseConstant"), Qt::CaseInsensitive) == 0)
            law.stiffnessMode = StiffnessMode::BaseConstant;
        else if (stiffStr.compare(QStringLiteral("ForceVsPenetration"), Qt::CaseInsensitive) == 0)
            law.stiffnessMode = StiffnessMode::ForceVsPenetration;
        else
            law.stiffnessMode = StiffnessMode::StiffnessVsImpactSpeed;

        const QString dampStr = obj.value(QStringLiteral("dampingMode")).toString(QStringLiteral("DampingCoeffVsSpeed"));
        if (dampStr.compare(QStringLiteral("BaseConstant"), Qt::CaseInsensitive) == 0)
            law.dampingMode = DampingMode::BaseConstant;
        else if (dampStr.compare(QStringLiteral("DampingForceVsSpeed"), Qt::CaseInsensitive) == 0)
            law.dampingMode = DampingMode::DampingForceVsSpeed;
        else if (dampStr.compare(QStringLiteral("RestitutionVsSpeed"), Qt::CaseInsensitive) == 0)
            law.dampingMode = DampingMode::RestitutionVsSpeed;
        else
            law.dampingMode = DampingMode::DampingCoeffVsSpeed;

        law.stiffnessCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("stiffnessCurve")).toObject());
        law.dampingCurve = PiecewiseCurve1D::fromJson(obj.value(QStringLiteral("dampingCurve")).toObject());
        return law;
    }

    // =========================================================================
    // Mini Curve Preview Canvas + VelocityCurveMiniEditorWidget
    // =========================================================================

    namespace
    {
        class MiniCurvePreviewCanvas final : public QWidget
        {
        public:
            explicit MiniCurvePreviewCanvas(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumHeight(86);
                setMaximumHeight(96);
                setMinimumWidth(80);
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            }

            void setData(const PiecewiseCurve1D& curve, const QString& xLabel, const QString& yLabel)
            {
                m_curve = curve;
                m_xLabel = xLabel;
                m_yLabel = yLabel;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);

                const QRectF full = rect().adjusted(0.5, 0.5, -0.5, -0.5);
                const QColor bgCol(MxFunctions::UiPalette::surfaceHex());
                const QColor borderCol(MxFunctions::UiPalette::borderHex());
                const QColor textSubCol(MxFunctions::UiPalette::mutedHex());
                const QColor accentCol(MxFunctions::UiPalette::actionHex());

                p.setPen(QPen(borderCol, 1.0));
                p.setBrush(bgCol);
                p.drawRoundedRect(full, 4.0, 4.0);

                QFont f = font();
                f.setPixelSize(10);
                p.setFont(f);

                if (!m_curve.isActive())
                {
                    p.setPen(textSubCol);
                    p.drawText(full, Qt::AlignCenter, QStringLiteral("未启用曲线（使用基础参数）"));
                    return;
                }

                QString err;
                if (!m_curve.validate(&err))
                {
                    p.setPen(QColor(QStringLiteral("#C62828")));
                    p.drawText(full.adjusted(6, 4, -6, -4), Qt::AlignCenter | Qt::TextWordWrap, err);
                    return;
                }

                double xMin = 0.0, xMax = 1000.0;
                if (m_curve.mode == PiecewiseCurve1D::Mode::Table && m_curve.xs.size() >= 2)
                {
                    xMin = m_curve.xs.front();
                    xMax = m_curve.xs.back();
                    const double span = std::max(1e-6, xMax - xMin);
                    xMin -= 0.05 * span;
                    if (m_curve.useAbsInput && xMin < 0.0)
                        xMin = 0.0;
                    xMax += 0.05 * span;
                }
                else
                {
                    xMin = m_curve.useAbsInput ? 0.0 : -1500.0;
                    xMax = 1500.0;
                }
                if (xMax <= xMin + 1e-9)
                    xMax = xMin + 1.0;

                constexpr int kSamples = 72;
                std::vector<double> sx(kSamples), sy(kSamples);
                double yMin = 1e300, yMax = -1e300;
                for (int i = 0; i < kSamples; ++i)
                {
                    const double u = static_cast<double>(i) / static_cast<double>(kSamples - 1);
                    const double xv = xMin + u * (xMax - xMin);
                    const double yv = m_curve.evaluate(xv);
                    sx[i] = xv;
                    sy[i] = yv;
                    yMin = std::min(yMin, yv);
                    yMax = std::max(yMax, yv);
                }
                if (!std::isfinite(yMin) || !std::isfinite(yMax))
                {
                    yMin = 0.0;
                    yMax = 1.0;
                }
                if (std::abs(yMax - yMin) < 1e-9)
                {
                    const double pad = std::max(1.0, 0.2 * std::abs(yMax));
                    yMin -= pad;
                    yMax += pad;
                }
                else
                {
                    const double pad = 0.12 * (yMax - yMin);
                    yMin -= pad;
                    yMax += pad;
                }

                const QRectF plot = full.adjusted(8.0, 16.0, -8.0, -15.0);
                if (plot.width() < 20.0 || plot.height() < 16.0)
                    return;

                auto mapPt = [&](double xv, double yv) -> QPointF {
                    const double ux = (xv - xMin) / (xMax - xMin);
                    const double uy = (yv - yMin) / (yMax - yMin);
                    return QPointF(plot.left() + ux * plot.width(),
                                   plot.bottom() - uy * plot.height());
                };

                // 网格与零轴线
                QColor gridCol = borderCol;
                gridCol.setAlpha(95);
                p.setPen(QPen(gridCol, 1.0, Qt::DotLine));
                p.drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));
                p.drawLine(QPointF(plot.center().x(), plot.top()), QPointF(plot.center().x(), plot.bottom()));

                if (yMin <= 0.0 && yMax >= 0.0)
                {
                    const double y0 = mapPt(xMin, 0.0).y();
                    QColor zeroCol = textSubCol;
                    zeroCol.setAlpha(120);
                    p.setPen(QPen(zeroCol, 1.0, Qt::DashLine));
                    p.drawLine(QPointF(plot.left(), y0), QPointF(plot.right(), y0));
                }
                if (xMin <= 0.0 && xMax >= 0.0)
                {
                    const double x0 = mapPt(0.0, yMin).x();
                    QColor zeroCol = textSubCol;
                    zeroCol.setAlpha(120);
                    p.setPen(QPen(zeroCol, 1.0, Qt::DashLine));
                    p.drawLine(QPointF(x0, plot.top()), QPointF(x0, plot.bottom()));
                }

                QPainterPath path;
                for (int i = 0; i < kSamples; ++i)
                {
                    const QPointF pt = mapPt(sx[i], sy[i]);
                    if (i == 0)
                        path.moveTo(pt);
                    else
                        path.lineTo(pt);
                }
                p.setPen(QPen(accentCol, 1.7));
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);

                if (m_curve.mode == PiecewiseCurve1D::Mode::Table)
                {
                    p.setPen(QPen(bgCol, 1.0));
                    p.setBrush(accentCol);
                    const std::size_t n = std::min(m_curve.xs.size(), m_curve.ys.size());
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        const QPointF kp = mapPt(m_curve.xs[i], m_curve.ys[i]);
                        if (plot.adjusted(-3, -3, 3, 3).contains(kp))
                            p.drawEllipse(kp, 2.6, 2.6);
                    }
                }

                // 顶部纵轴量程、底部横轴量程紧凑标注
                p.setPen(textSubCol);
                const QString topText = QStringLiteral("%1: [%2, %3]")
                                            .arg(m_yLabel,
                                                 QString::number(yMin, 'g', 4),
                                                 QString::number(yMax, 'g', 4));
                const QString botText = QStringLiteral("%1: [%2, %3]")
                                            .arg(m_xLabel,
                                                 QString::number(xMin, 'g', 4),
                                                 QString::number(xMax, 'g', 4));
                p.drawText(QRectF(full.left() + 6, full.top() + 1, full.width() - 12, 14),
                           Qt::AlignLeft | Qt::AlignVCenter, topText);
                p.drawText(QRectF(full.left() + 6, full.bottom() - 14, full.width() - 12, 13),
                           Qt::AlignRight | Qt::AlignVCenter, botText);
            }

        private:
            PiecewiseCurve1D m_curve;
            QString m_xLabel;
            QString m_yLabel;
        };
    } // namespace

    VelocityCurveMiniEditorWidget::VelocityCurveMiniEditorWidget(const QString& titleText,
                                                                 const QString& xHeaderUnit,
                                                                 const QString& yHeaderUnit,
                                                                 PresetDomain domain,
                                                                 QWidget* parent)
        : QWidget(parent),
          m_xHeader(xHeaderUnit),
          m_yHeader(yHeaderUnit),
          m_domain(domain)
    {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 2, 0, 4);
        root->setSpacing(std::max(4, MxFunctions::UiMetrics::rowGap() - 2));

        // 标题 + 模式选择紧凑行
        auto* headRow = new QHBoxLayout();
        headRow->setContentsMargins(0, 0, 0, 0);
        headRow->setSpacing(4);
        m_lblTitle = new QLabel(titleText, this);
        m_lblTitle->setStyleSheet(QStringLiteral("font-weight: 600; color: %1;").arg(MxFunctions::UiPalette::textHex()));
        m_cmbMode = new QComboBox(this);
        m_cmbMode->addItem(QStringLiteral("未启用"), static_cast<int>(PiecewiseCurve1D::Mode::None));
        m_cmbMode->addItem(QStringLiteral("分段查表"), static_cast<int>(PiecewiseCurve1D::Mode::Table));
        m_cmbMode->addItem(QStringLiteral("函数表达式"), static_cast<int>(PiecewiseCurve1D::Mode::Expression));
        makeComboCompactShrinkable(m_cmbMode, 4);
        headRow->addWidget(m_lblTitle, 1);
        headRow->addWidget(m_cmbMode, 0);
        root->addLayout(headRow);

        // 绝对值开关 + 典型工程模板快速填入
        m_presetRow = new QWidget(this);
        auto* presetLay = new QHBoxLayout(m_presetRow);
        presetLay->setContentsMargins(0, 0, 0, 0);
        presetLay->setSpacing(4);
        m_chkAbs = new QCheckBox(QStringLiteral("取 |v|"), m_presetRow);
        m_chkAbs->setChecked(true);
        m_chkAbs->setToolTip(QStringLiteral("勾选后按速度绝对值 |v| 查表或代入表达式；取消勾选后区分正负运动方向"));
        m_cmbPreset = new QComboBox(m_presetRow);
        makeComboCompactShrinkable(m_cmbPreset, 4);
        m_cmbPreset->setToolTip(QStringLiteral("一键填入典型冲击/缓冲工程特性曲线模板"));
        presetLay->addWidget(m_chkAbs, 0);
        presetLay->addWidget(m_cmbPreset, 1);
        root->addWidget(m_presetRow);

        // 两列查表区（含粘贴、增删行、导入导出 CSV）
        m_tableWrap = new QWidget(this);
        auto* tblLay = new QVBoxLayout(m_tableWrap);
        tblLay->setContentsMargins(0, 0, 0, 0);
        tblLay->setSpacing(4);
        m_table = new QTableWidget(0, 2, m_tableWrap);
        m_table->setHorizontalHeaderLabels({m_xHeader, m_yHeader});
        m_table->verticalHeader()->setVisible(false);
        m_table->verticalHeader()->setDefaultSectionSize(24);
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_table->setAlternatingRowColors(true);
        m_table->setMinimumHeight(112);
        m_table->setMaximumHeight(140);
        tblLay->addWidget(m_table);
        auto* problem=new QLabel(m_tableWrap);
        problem->setObjectName("mxVelocityTableIssue");
        problem->setTextFormat(Qt::PlainText);
        problem->setMinimumHeight(problem->fontMetrics().lineSpacing()*3+3);
        problem->setWordWrap(true);
        problem->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        problem->setStyleSheet("color:"+MxFunctions::UiPalette::errorHex());
        problem->hide();
        tblLay->addWidget(problem);
        if (auto* tools = attachMotionTwoColumnTableTools(
                m_table, m_tableWrap,
                [this]() {
                    if (!m_updating)
                    {
                        refreshPreview();
                        emit curveChanged();
                    }
                },
                m_xHeader, m_yHeader, true))
        {
            tblLay->addLayout(tools);
        }
        root->addWidget(m_tableWrap);

        // 函数表达式区
        m_exprWrap = new QWidget(this);
        auto* exprLay = new QVBoxLayout(m_exprWrap);
        exprLay->setContentsMargins(0, 0, 0, 0);
        exprLay->setSpacing(2);
        m_edtExpr = new QLineEdit(m_exprWrap);
        m_edtExpr->setMinimumWidth(60);
        m_edtExpr->setPlaceholderText(QStringLiteral("例如: 0.08*v + 1.2e-4*v*abs(v)"));
        m_lblExprStatus = new QLabel(m_exprWrap);
        m_lblExprStatus->setWordWrap(false);
        m_lblExprStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblExprStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
        exprLay->addWidget(m_edtExpr);
        exprLay->addWidget(m_lblExprStatus);
        root->addWidget(m_exprWrap);

        // 迷你实时曲线预览画布
        m_previewWidget = new MiniCurvePreviewCanvas(this);
        root->addWidget(m_previewWidget);

        rebuildPresets();
        syncUiVisibility();
        refreshPreview();

        connect(m_cmbMode, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this](int) {
            if (m_updating)
                return;
            if (m_cmbMode->currentData().toInt() == static_cast<int>(PiecewiseCurve1D::Mode::Table) && m_table->rowCount() == 0)
            {
                applyPresetByIndex(1);
            }
            syncUiVisibility();
            refreshPreview();
            emit curveChanged();
        });

        connect(m_chkAbs, &QCheckBox::toggled, this, [this](bool) {
            if (m_updating)
                return;
            refreshPreview();
            emit curveChanged();
        });

        connect(m_cmbPreset, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (m_updating || idx <= 0)
                return;
            applyPresetByIndex(idx);
            const QSignalBlocker b(m_cmbPreset);
            m_cmbPreset->setCurrentIndex(0);
            refreshPreview();
            emit curveChanged();
        });

        connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem*) {
            if (m_updating)
                return;
            refreshPreview();
            emit curveChanged();
        });

        connect(m_edtExpr, &QLineEdit::textChanged, this, [this](const QString&) {
            if (m_updating)
                return;
            refreshPreview();
            emit curveChanged();
        });
    }

    void VelocityCurveMiniEditorWidget::setTitle(const QString& titleText)
    {
        if (m_lblTitle)
            m_lblTitle->setText(titleText);
    }

    void VelocityCurveMiniEditorWidget::setAxisLabels(const QString& xHeaderUnit, const QString& yHeaderUnit)
    {
        m_xHeader = xHeaderUnit;
        m_yHeader = yHeaderUnit;
        if (m_table)
            setCurveHeaders(m_table,m_xHeader,m_yHeader);
        refreshPreview();
    }

    void VelocityCurveMiniEditorWidget::setPresetDomain(PresetDomain domain)
    {
        m_domain = domain;
        rebuildPresets();
        refreshPreview();
    }

    void VelocityCurveMiniEditorWidget::setAllowAbsToggle(bool allow)
    {
        if (m_chkAbs)
        {
            m_chkAbs->setVisible(allow);
            if (!allow)
                m_chkAbs->setChecked(false);
        }
    }

    void VelocityCurveMiniEditorWidget::rebuildPresets()
    {
        if (!m_cmbPreset)
            return;
        const QSignalBlocker b(m_cmbPreset);
        m_cmbPreset->clear();
        m_cmbPreset->addItem(QStringLiteral("选择模板填入…"));
        switch (m_domain)
        {
        case PresetDomain::SpringStiffness:
            m_cmbPreset->addItem(QStringLiteral("落球冲击率相关硬化刚度"));
            m_cmbPreset->addItem(QStringLiteral("双斜率冲击支承刚度"));
            m_cmbPreset->addItem(QStringLiteral("表达式硬化刚度 k0*(1+α*|v|)"));
            break;
        case PresetDomain::SpringDampingCoeff:
            m_cmbPreset->addItem(QStringLiteral("冲击高耗能速率递增阻尼"));
            m_cmbPreset->addItem(QStringLiteral("压缩/回弹非对称阻尼系数"));
            m_cmbPreset->addItem(QStringLiteral("表达式线性速率阻尼系数"));
            break;
        case PresetDomain::SpringDampingForce:
            m_cmbPreset->addItem(QStringLiteral("液压油孔二次方阻尼力查表"));
            m_cmbPreset->addItem(QStringLiteral("限压卸荷阀双段阻尼力"));
            m_cmbPreset->addItem(QStringLiteral("油孔公式 0.008*v*abs(v)"));
            break;
        case PresetDomain::LoadVsRelVelocity:
            m_cmbPreset->addItem(QStringLiteral("起落架油孔缓冲阻尼 F(v_rel)"));
            m_cmbPreset->addItem(QStringLiteral("液压缓冲器限力卸荷曲线"));
            m_cmbPreset->addItem(QStringLiteral("二次方油孔阻尼 0.012*v*abs(v)"));
            break;
        case PresetDomain::LoadVsGapOrStroke:
            m_cmbPreset->addItem(QStringLiteral("油气弹簧多变压缩空气力"));
            m_cmbPreset->addItem(QStringLiteral("近场接触间隙非线性排斥力"));
            m_cmbPreset->addItem(QStringLiteral("多变气体弹簧表达式"));
            break;
        case PresetDomain::ContactForceVsPenetration:
            m_cmbPreset->addItem(QStringLiteral("双斜率垫层穿透刚度曲线 Fs(δ)"));
            m_cmbPreset->addItem(QStringLiteral("渐进硬化非线性缓冲支承 Fs(δ)"));
            m_cmbPreset->addItem(QStringLiteral("Hertz 幂律表达式 50000*pow(pos(v),1.5)"));
            break;
        case PresetDomain::ContactStiffnessVsSpeed:
            m_cmbPreset->addItem(QStringLiteral("落球冲击率相关硬化刚度 K(v)"));
            m_cmbPreset->addItem(QStringLiteral("高速冲击双平台支承刚度 K(v)"));
            m_cmbPreset->addItem(QStringLiteral("表达式硬化刚度 40000*(1+0.0005*v)"));
            break;
        case PresetDomain::ContactDampingCoeffVsSpeed:
            m_cmbPreset->addItem(QStringLiteral("落球冲击速率递增阻尼系数 C(v)"));
            m_cmbPreset->addItem(QStringLiteral("高速冲击饱和限幅阻尼系数 C(v)"));
            m_cmbPreset->addItem(QStringLiteral("表达式线性速率阻尼 0.05+0.00015*v"));
            break;
        case PresetDomain::ContactRestitutionVsSpeed:
            m_cmbPreset->addItem(QStringLiteral("金属落球冲击速度—恢复系数 e(v)"));
            m_cmbPreset->addItem(QStringLiteral("缓冲垫高耗能速度—恢复系数 e(v)"));
            m_cmbPreset->addItem(QStringLiteral("表达式恢复系数 clamp(0.9-0.0001*v,0.3,0.9)"));
            break;
        }
    }

    void VelocityCurveMiniEditorWidget::applyPresetByIndex(int presetIdx)
    {
        const bool prev = m_updating;
        m_updating = true;

        auto fillTable = [&](const std::vector<std::pair<double, double>>& rows, bool absFlag) {
            m_cmbMode->setCurrentIndex(m_cmbMode->findData(static_cast<int>(PiecewiseCurve1D::Mode::Table)));
            if (m_chkAbs->isVisible())
                m_chkAbs->setChecked(absFlag);
            m_table->setRowCount(static_cast<int>(rows.size()));
            for (int r = 0; r < static_cast<int>(rows.size()); ++r)
            {
                m_table->setItem(r, 0, new QTableWidgetItem(QString::number(rows[r].first, 'g', 10)));
                m_table->setItem(r, 1, new QTableWidgetItem(QString::number(rows[r].second, 'g', 10)));
            }
        };
        auto fillExpr = [&](const QString& expr, bool absFlag) {
            m_cmbMode->setCurrentIndex(m_cmbMode->findData(static_cast<int>(PiecewiseCurve1D::Mode::Expression)));
            if (m_chkAbs->isVisible())
                m_chkAbs->setChecked(absFlag);
            m_edtExpr->setText(expr);
        };

        switch (m_domain)
        {
        case PresetDomain::SpringStiffness:
            if (presetIdx == 1)
                fillTable({{0.0, 120.0}, {500.0, 180.0}, {1500.0, 320.0}, {3000.0, 520.0}, {5000.0, 680.0}}, true);
            else if (presetIdx == 2)
                fillTable({{0.0, 150.0}, {1000.0, 220.0}, {2500.0, 480.0}}, true);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("120.0 * (1.0 + 0.0008 * v)"), true);
            break;
        case PresetDomain::SpringDampingCoeff:
            if (presetIdx == 1)
                fillTable({{0.0, 0.08}, {500.0, 0.18}, {1500.0, 0.42}, {3500.0, 0.85}}, true);
            else if (presetIdx == 2)
                fillTable({{-3000.0, 0.90}, {-500.0, 0.45}, {0.0, 0.25}, {500.0, 0.12}, {3000.0, 0.10}}, false);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("0.08 + 0.0002 * v"), true);
            break;
        case PresetDomain::SpringDampingForce:
            if (presetIdx == 1)
                fillTable({{0.0, 0.0}, {500.0, 1200.0}, {1000.0, 4800.0}, {2000.0, 19200.0}, {3000.0, 43200.0}}, true);
            else if (presetIdx == 2)
                fillTable({{0.0, 0.0}, {800.0, 6400.0}, {1600.0, 22000.0}, {3200.0, 28000.0}}, true);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("0.008 * v * abs(v)"), false);
            break;
        case PresetDomain::LoadVsRelVelocity:
            if (presetIdx == 1)
                fillTable({{-2000.0, -3600.0}, {-500.0, -600.0}, {0.0, 0.0}, {500.0, 3200.0}, {1500.0, 24000.0}, {3000.0, 68000.0}}, false);
            else if (presetIdx == 2)
                fillTable({{-1500.0, -2500.0}, {0.0, 0.0}, {800.0, 12000.0}, {1800.0, 42000.0}, {3500.0, 50000.0}}, false);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("if_pos(v, 0.012*v*v, -0.0025*v*v)"), false);
            break;
        case PresetDomain::LoadVsGapOrStroke:
            if (presetIdx == 1)
                fillTable({{0.0, 8000.0}, {80.0, 12500.0}, {160.0, 22000.0}, {240.0, 46000.0}, {300.0, 95000.0}}, false);
            else if (presetIdx == 2)
                fillTable({{0.0, 60000.0}, {5.0, 18000.0}, {15.0, 2500.0}, {25.0, 0.0}}, false);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("8000.0 * pow(360.0 / max(40.0, 360.0 - max(0.0, d)), 1.35)"), false);
            break;
        case PresetDomain::ContactForceVsPenetration:
            if (presetIdx == 1)
                fillTable({{0.0, 0.0}, {0.1, 1500.0}, {0.3, 8000.0}, {0.6, 26000.0}, {1.0, 65000.0}}, false);
            else if (presetIdx == 2)
                fillTable({{0.0, 0.0}, {0.2, 1200.0}, {0.5, 6000.0}, {1.0, 24000.0}, {2.0, 90000.0}}, false);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("50000.0 * pow(pos(v), 1.5)"), false);
            break;
        case PresetDomain::ContactStiffnessVsSpeed:
            if (presetIdx == 1)
                fillTable({{0.0, 35000.0}, {500.0, 50000.0}, {1500.0, 85000.0}, {3000.0, 140000.0}, {5000.0, 190000.0}}, true);
            else if (presetIdx == 2)
                fillTable({{0.0, 40000.0}, {1000.0, 60000.0}, {2500.0, 130000.0}}, true);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("40000.0 * (1.0 + 0.0005 * v)"), true);
            break;
        case PresetDomain::ContactDampingCoeffVsSpeed:
            if (presetIdx == 1)
                fillTable({{0.0, 0.03}, {500.0, 0.10}, {1500.0, 0.28}, {3500.0, 0.65}}, true);
            else if (presetIdx == 2)
                fillTable({{0.0, 0.05}, {1000.0, 0.25}, {2500.0, 0.45}, {5000.0, 0.50}}, true);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("0.05 + 0.00015 * v"), true);
            break;
        case PresetDomain::ContactRestitutionVsSpeed:
            if (presetIdx == 1)
                fillTable({{0.0, 0.90}, {500.0, 0.84}, {1500.0, 0.72}, {3000.0, 0.58}, {5000.0, 0.45}}, true);
            else if (presetIdx == 2)
                fillTable({{0.0, 0.75}, {500.0, 0.55}, {1500.0, 0.35}, {3000.0, 0.22}}, true);
            else if (presetIdx == 3)
                fillExpr(QStringLiteral("clamp(0.90 - 0.0001 * v, 0.30, 0.90)"), true);
            break;
        }

        m_updating = prev;
        syncUiVisibility();
    }

    bool VelocityCurveMiniEditorWidget::tableValid() const
    {
        if(!m_table || m_cmbMode->currentData().toInt()!=static_cast<int>(PiecewiseCurve1D::Mode::Table))
            return true;
        QString error;
        QVector<double> x,y;
        return readCurveCells(m_table,x,y,error);
    }

    PiecewiseCurve1D VelocityCurveMiniEditorWidget::curve() const
    {
        PiecewiseCurve1D c;
        c.mode = static_cast<PiecewiseCurve1D::Mode>(m_cmbMode->currentData().toInt());
        c.useAbsInput = (m_chkAbs && m_chkAbs->isVisible()) ? m_chkAbs->isChecked() : false;
        c.extrapolation = m_extrapolation;
        c.expression = m_edtExpr ? m_edtExpr->text().trimmed() : QString();

        if (m_table)
        {
            QVector<double> x,y;
            QString error;
            if(readCurveCells(m_table,x,y,error)) {
                c.xs.assign(x.cbegin(),x.cend());
                c.ys.assign(y.cbegin(),y.cend());
            }
        }
        return c;
    }

    void VelocityCurveMiniEditorWidget::setCurve(const PiecewiseCurve1D& c)
    {
        const bool prev = m_updating;
        m_updating = true;

        m_extrapolation = c.extrapolation;
        const int idx = m_cmbMode->findData(static_cast<int>(c.mode));
        m_cmbMode->setCurrentIndex(idx >= 0 ? idx : 0);
        if (m_chkAbs)
            m_chkAbs->setChecked(c.useAbsInput);
        if (m_edtExpr)
            m_edtExpr->setText(c.expression);

        if (m_table)
        {
            const std::size_t n = std::min(c.xs.size(), c.ys.size());
            m_table->setRowCount(static_cast<int>(n));
            for (std::size_t i = 0; i < n; ++i)
            {
                m_table->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::number(c.xs[i], 'g', QLocale::FloatingPointShortest)));
                m_table->setItem(static_cast<int>(i), 1, new QTableWidgetItem(QString::number(c.ys[i], 'g', QLocale::FloatingPointShortest)));
            }
        }

        m_updating = prev;
        syncUiVisibility();
        refreshPreview();
    }

    void VelocityCurveMiniEditorWidget::syncUiVisibility()
    {
        const auto m = static_cast<PiecewiseCurve1D::Mode>(m_cmbMode->currentData().toInt());
        const bool active = (m != PiecewiseCurve1D::Mode::None);
        if (m_presetRow)
            m_presetRow->setVisible(active);
        if (m_tableWrap)
            m_tableWrap->setVisible(m == PiecewiseCurve1D::Mode::Table);
        if (m_exprWrap)
            m_exprWrap->setVisible(m == PiecewiseCurve1D::Mode::Expression);
        if (m_previewWidget)
            m_previewWidget->setVisible(active);
    }

    void VelocityCurveMiniEditorWidget::refreshPreview()
    {
        const PiecewiseCurve1D c = curve();
        if(m_tableWrap) if(auto* issue=m_tableWrap->findChild<QLabel*>("mxVelocityTableIssue")) {
            QString error;
            QVector<double> x,y;
            const bool valid=c.mode!=PiecewiseCurve1D::Mode::Table || readCurveCells(m_table,x,y,error);
            issue->setVisible(!valid);
            issue->setText(valid?QString():error+" 当前修改未写入。");
        }
        if (m_lblExprStatus && c.mode == PiecewiseCurve1D::Mode::Expression)
        {
            QString err;
            if (c.validate(&err))
            {
                m_lblExprStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(MxFunctions::UiPalette::mutedHex()));
                m_lblExprStatus->setText(QStringLiteral("支持变量 v(横轴), d(距离/形变), t(时间) 及 step/clamp/abs"));
            }
            else
            {
                m_lblExprStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: #C62828;"));
                m_lblExprStatus->setText(err);
            }
        }
        if (auto* canvas = static_cast<MiniCurvePreviewCanvas*>(m_previewWidget))
        {
            canvas->setData(c, m_xHeader, m_yHeader);
        }
    }

    // =========================================================================
    // Solver Integration Hooks (Before Parse & Post Parse)
    // =========================================================================

    namespace
    {
        bool isEntityEnabled(const QJsonObject& o)
        {
            return o.value(QStringLiteral("enabled")).toBool(true) && !o.value(QStringLiteral("suppressed")).toBool(false);
        }

        std::vector<double> readDoubleArray(const QJsonValue& val, double scale = 1.0)
        {
            std::vector<double> out;
            for (const auto& item : val.toArray())
                out.push_back(item.toDouble() * scale);
            return out;
        }

        motion::MotionVector<> readVec3(const QJsonValue& val, const motion::MotionVector<>& fallback = motion::MotionVector<>(0, 0, 1))
        {
            if (val.isObject())
            {
                const auto obj = val.toObject();
                if (obj.contains(QStringLiteral("x")) || obj.contains(QStringLiteral("y")) || obj.contains(QStringLiteral("z")))
                    return motion::MotionVector<>(obj.value(QStringLiteral("x")).toDouble(),
                                                  obj.value(QStringLiteral("y")).toDouble(),
                                                  obj.value(QStringLiteral("z")).toDouble());
            }
            const auto arr = val.toArray();
            if (arr.size() < 3)
                return fallback;
            return motion::MotionVector<>(arr[0].toDouble(), arr[1].toDouble(), arr[2].toDouble());
        }

        std::shared_ptr<motion::MotionBody> resolveSolverBody(MotionOcc::NativeMotionSystem& sys, int bodyId)
        {
            if (bodyId < 0)
                return std::dynamic_pointer_cast<motion::MotionBody>(sys.SearchBody("ground"));
            auto it = sys.nativeBodies.find(bodyId);
            if (it != sys.nativeBodies.end() && it->second)
                return it->second;
            const std::string key = std::to_string(bodyId);
            if (auto b = sys.SearchBody(key.c_str()))
                return b;
            return std::dynamic_pointer_cast<motion::MotionBody>(sys.SearchFlex(key.c_str()));
        }

        void fillBodyKinematicsInContext(const std::shared_ptr<motion::MotionBody>& body,
                                         bool isBodyI,
                                         BodyForceEvalContext& ctx)
        {
            if (!body || body->GetBodyFixed())
                return;
            const auto pos = body->GetPos();
            const auto dpos = pos - body->GetOriginPos();
            const auto vel = body->GetPos_dt();
            const auto acc = body->GetPos_dtdt();
            const double ax = std::isfinite(acc.x()) ? acc.x() : 0.0;
            const double ay = std::isfinite(acc.y()) ? acc.y() : 0.0;
            const double az = std::isfinite(acc.z()) ? acc.z() : 0.0;
            const double aMag = std::sqrt(ax * ax + ay * ay + az * az);
            if (isBodyI)
            {
                ctx.xI = pos.x(); ctx.yI = pos.y(); ctx.zI = pos.z();
                ctx.dxI = dpos.x(); ctx.dyI = dpos.y(); ctx.dzI = dpos.z();
                ctx.dispI = dpos.Length();
                ctx.vxI = vel.x(); ctx.vyI = vel.y(); ctx.vzI = vel.z();
                ctx.speedI = vel.Length();
                ctx.axI = ax; ctx.ayI = ay; ctx.azI = az;
                ctx.accI = std::isfinite(aMag) ? aMag : 0.0;
            }
            else
            {
                ctx.xJ = pos.x(); ctx.yJ = pos.y(); ctx.zJ = pos.z();
                ctx.dxJ = dpos.x(); ctx.dyJ = dpos.y(); ctx.dzJ = dpos.z();
                ctx.dispJ = dpos.Length();
                ctx.vxJ = vel.x(); ctx.vyJ = vel.y(); ctx.vzJ = vel.z();
                ctx.speedJ = vel.Length();
                ctx.axJ = ax; ctx.ayJ = ay; ctx.azJ = az;
                ctx.accJ = std::isfinite(aMag) ? aMag : 0.0;
            }
        }

        class NativeSpringVelocityTSDAFunctor final : public motion::MotionLinkTSDA::ForceFunctor
        {
        public:
            SpringVelocityCurveLaw law;
            double freeLengthMm = 0.0;
            double baseStiffnessNPerMm = 0.0;
            double baseDampingNsPerMm = 0.0;
            bool baseDampingEnabled = true;
            double preloadN = 0.0;
            std::vector<double> dispTableX;
            std::vector<double> dispTableY;

            double evaluate(double time,
                            double /*rest_length*/,
                            double length,
                            double vel,
                            const motion::MotionLinkTSDA& /*link*/) override
            {
                const double deformation = length - freeLengthMm;
                if (law.enabled && law.unilateralCompressionOnly && deformation >= 0.0)
                    return 0.0;

                double fElasticN = 0.0;
                if (law.enabled && law.stiffnessCurve.isActive())
                {
                    const double kEff = law.stiffnessCurve.evaluate(vel, time, deformation);
                    fElasticN = preloadN - kEff * deformation;
                }
                else if (dispTableX.size() >= 2 && dispTableX.size() == dispTableY.size())
                {
                    // 与底层 TSDATableForceFunctor 同号约定：正表值表示推开两端点，超界钳位
                    fElasticN = preloadN + evalPiecewiseLinearSorted(dispTableX, dispTableY, deformation, PiecewiseCurve1D::Extrapolation::Clamp);
                }
                else
                {
                    fElasticN = preloadN - baseStiffnessNPerMm * deformation;
                }

                SpringVelocityCurveLaw dampHelper = law;
                dampHelper.stiffnessCurve.mode = PiecewiseCurve1D::Mode::None;
                const double fDampOnlyN = dampHelper.evaluateForceUi(
                    time, freeLengthMm, length, vel, 0.0, baseDampingNsPerMm, baseDampingEnabled, 0.0);

                double fTotalN = fElasticN + fDampOnlyN;
                if (law.enabled && law.unilateralCompressionOnly)
                    fTotalN = std::max(0.0, fTotalN);
                return std::isfinite(fTotalN) ? (fTotalN * 1000.0) : 0.0;
            }
        };

        class NativeSpringVelocityRSDAFunctor final : public motion::MotionLinkRSDA::TorqueFunctor
        {
        public:
            SpringVelocityCurveLaw law;
            double freeAngleDeg = 0.0;
            double baseStiffnessNmmPerDeg = 0.0;
            double baseDampingNmmSPerDeg = 0.0;
            bool baseDampingEnabled = true;
            double preloadNmm = 0.0;
            std::vector<double> angleTableDeg;
            std::vector<double> torqueTableNmm;

            double evaluate(double time,
                            double angle,
                            double vel,
                            const motion::MotionLinkRSDA& /*link*/) override
            {
                const double angleDeg = angle * kRadToDeg;
                const double velDegS = vel * kRadToDeg;
                const double defDeg = angleDeg - freeAngleDeg;
                if (law.enabled && law.unilateralCompressionOnly && defDeg >= 0.0)
                    return 0.0;

                double tElasticNmm = 0.0;
                if (law.enabled && law.stiffnessCurve.isActive())
                {
                    const double kEff = law.stiffnessCurve.evaluate(velDegS, time, defDeg);
                    tElasticNmm = preloadNmm - kEff * defDeg;
                }
                else if (angleTableDeg.size() >= 2 && angleTableDeg.size() == torqueTableNmm.size())
                {
                    // 与底层 RSDATableTorqueFunctor 同号约定，超界钳位
                    tElasticNmm = preloadNmm + evalPiecewiseLinearSorted(angleTableDeg, torqueTableNmm, defDeg, PiecewiseCurve1D::Extrapolation::Clamp);
                }
                else
                {
                    tElasticNmm = preloadNmm - baseStiffnessNmmPerDeg * defDeg;
                }

                SpringVelocityCurveLaw dampHelper = law;
                dampHelper.stiffnessCurve.mode = PiecewiseCurve1D::Mode::None;
                const double tDampNmm = dampHelper.evaluateForceUi(
                    time, freeAngleDeg, angleDeg, velDegS, 0.0, baseDampingNmmSPerDeg, baseDampingEnabled, 0.0);

                double tTotalNmm = tElasticNmm + tDampNmm;
                if (law.enabled && law.unilateralCompressionOnly)
                    tTotalNmm = std::max(0.0, tTotalNmm);
                return std::isfinite(tTotalNmm) ? (tTotalNmm * 1000.0) : 0.0;
            }
        };

        class NativeScalarVelocityForceFunctor final : public motion::MotionLoadBodyBodyScalarForce::ForceFunctor
        {
        public:
            ForceVelocityCurveLaw law;
            double baseMagnitudeN = 0.0;
            double initialDistanceMm = 0.0;
            bool isThreePointForce = false;
            std::shared_ptr<motion::MotionBody> bodyI;
            std::shared_ptr<motion::MotionBody> bodyJ;

            double evaluate(double time, double s, double s_dt) override
            {
                BodyForceEvalContext ctx;
                ctx.timeSec = time;
                ctx.distance = s;
                ctx.initialDistance = initialDistanceMm;
                ctx.compressionStroke = initialDistanceMm - s;
                ctx.rawCoordRate = s_dt;
                ctx.compressionVelocity = -s_dt;
                ctx.extensionVelocity = s_dt;

                if (law.polarity == ForceVelocityCurveLaw::Polarity::RepulsionPositive)
                    ctx.relVelocity = -s_dt; // 靠近压缩为正
                else
                    ctx.relVelocity = s_dt;  // 分离拉远为正

                fillBodyKinematicsInContext(bodyI, true, ctx);
                fillBodyKinematicsInContext(bodyJ, false, ctx);

                const double fUserN = law.evaluateUserLoadN(ctx, baseMagnitudeN);
                if (isThreePointForce)
                {
                    // 三点力直接沿参考连线施加在应用体上
                    const double sign = (law.polarity == ForceVelocityCurveLaw::Polarity::RepulsionPositive) ? 1.0 : -1.0;
                    return sign * fUserN * 1000.0;
                }
                // 两体标量力底层约定：m_scalar_force > 0 拉近两体，m_scalar_force < 0 推开两体
                if (law.polarity == ForceVelocityCurveLaw::Polarity::RepulsionPositive)
                    return -fUserN * 1000.0;
                return fUserN * 1000.0;
            }
        };

        class NativeVectorForceStateModulation final : public motion::MotionFunction
        {
        public:
            ForceVelocityCurveLaw law;
            double baseMagnitudeN = 0.0;
            std::shared_ptr<motion::MotionBody> bodyI;
            std::shared_ptr<motion::MotionBody> bodyJ;
            motion::MotionVector<> localPointI{0, 0, 0};
            motion::MotionVector<> refWorldOrigin{0, 0, 0};
            motion::MotionVector<> localPointJ{0, 0, 0};
            motion::MotionVector<> dirInput{0, 0, 1};
            bool dirFollowsBody = false;
            double initialProjectionMm = 0.0;

            NativeVectorForceStateModulation* Clone() const override
            {
                return new NativeVectorForceStateModulation(*this);
            }

            double Get_y(double xTime) const override
            {
                BodyForceEvalContext ctx;
                ctx.timeSec = xTime;

                motion::MotionVector<> posI = refWorldOrigin;
                motion::MotionVector<> velI(0, 0, 0);
                motion::MotionVector<> activeWorldDir = dirInput;
                if (bodyI)
                {
                    posI = bodyI->TransformPointLocalToParent(localPointI);
                    velI = bodyI->PointSpeedLocalToParent(localPointI);
                    if (dirFollowsBody)
                        activeWorldDir = bodyI->TransformDirectionLocalToParent(dirInput);
                }
                if (activeWorldDir.Length() > 1e-12)
                    activeWorldDir.Normalize();
                else
                    activeWorldDir = motion::MotionVector<>(0, 0, 1);

                motion::MotionVector<> posJ = refWorldOrigin;
                motion::MotionVector<> velJ(0, 0, 0);
                if (bodyJ && !bodyJ->GetBodyFixed())
                {
                    posJ = bodyJ->TransformPointLocalToParent(localPointJ);
                    velJ = bodyJ->PointSpeedLocalToParent(localPointJ);
                }

                const motion::MotionVector<> relPos = posI - posJ;
                const motion::MotionVector<> relVelVec = velI - velJ;
                const double s = relPos.Dot(activeWorldDir);
                const double s_dt = relVelVec.Dot(activeWorldDir);

                ctx.distance = s;
                ctx.initialDistance = initialProjectionMm;
                ctx.compressionStroke = initialProjectionMm - s;
                ctx.rawCoordRate = s_dt;
                ctx.compressionVelocity = -s_dt;
                ctx.extensionVelocity = s_dt;
                ctx.relVelocity = (law.polarity == ForceVelocityCurveLaw::Polarity::RepulsionPositive) ? (-s_dt) : s_dt;

                fillBodyKinematicsInContext(bodyI, true, ctx);
                fillBodyKinematicsInContext(bodyJ, false, ctx);

                const double fUserN = law.evaluateUserLoadN(ctx, baseMagnitudeN);
                const double sign = (law.polarity == ForceVelocityCurveLaw::Polarity::RepulsionPositive) ? 1.0 : -1.0;
                return sign * fUserN * 1000.0;
            }
        };
    } // namespace

    void prepareVelocityCurveSystemBeforeParse(MotionOcc::NativeMotionSystem& system,
                                               const MotionOcc::NativeMotionInput& input)
    {
        // 1. 弹簧/缓冲器：清理启用了速度曲线的弹簧表项与函数串，避免解析校验拒绝“表+阻尼曲线”组合
        for (const auto& val : input.document.collection(QStringLiteral("springs")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const SpringVelocityCurveLaw law = SpringVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveCurve())
                continue;
            QString err;
            if (!law.validate(&err))
                throw std::runtime_error(QStringLiteral("弹簧 '%1' %2").arg(o.value(QStringLiteral("name")).toString(), err).toStdString());

            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto it = system.springs_map.find(key);
            if (it != system.springs_map.end())
            {
                it->second.model_type = "LINEAR";
                it->second.has_table = false;
                it->second.has_function = false;
                it->second.x_table.clear();
                it->second.f_table.clear();
                it->second.force_function.clear();
                it->second.damping_function.clear();
            }
        }

        // 2. 标量力 / 三点力 / 矢量集中力：清理旧表达式字段，交由原生状态算子接管
        for (const auto& val : input.document.collection(QStringLiteral("scalarForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;
            QString err;
            if (!law.validate(&err))
                throw std::runtime_error(QStringLiteral("标量力 '%1' %2").arg(o.value(QStringLiteral("name")).toString(), err).toStdString());
            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto it = system.scalar_forces_map.find(key);
            if (it != system.scalar_forces_map.end())
                it->second.force_function.clear();
        }

        for (const auto& val : input.document.collection(QStringLiteral("threePointForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;
            QString err;
            if (!law.validate(&err))
                throw std::runtime_error(QStringLiteral("三点力 '%1' %2").arg(o.value(QStringLiteral("name")).toString(), err).toStdString());
            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto it = system.three_point_forces_map.find(key);
            if (it != system.three_point_forces_map.end())
                it->second.force_function.clear();
        }

        for (const auto& val : input.document.collection(QStringLiteral("vectorForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o) || o.value(QStringLiteral("loadType")).toString(QStringLiteral("Force")) != QStringLiteral("Force"))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;
            QString err;
            if (!law.validate(&err))
                throw std::runtime_error(QStringLiteral("集中力 '%1' %2").arg(o.value(QStringLiteral("name")).toString(), err).toStdString());
            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto it = system.forces_map.find(key);
            if (it != system.forces_map.end())
                it->second.force_function.clear();
        }
    }

    void installNativeVelocityCurveForces(MotionOcc::NativeMotionSystem& system,
                                          const MotionOcc::NativeMotionInput& input)
    {
        // 1. 挂载弹簧/缓冲器速度—刚度 k(v) 与速度—阻尼 c(v) 算子
        for (const auto& val : input.document.collection(QStringLiteral("springs")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const SpringVelocityCurveLaw law = SpringVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveCurve())
                continue;

            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            const bool torsion = o.value(QStringLiteral("springType")).toString().startsWith(QStringLiteral("Torsion"));

            for (const auto& link : system.Get_linklist())
            {
                if (!link || link->GetNameString() != key)
                    continue;
                if (!torsion)
                {
                    if (auto tsda = std::dynamic_pointer_cast<motion::MotionLinkTSDA>(link))
                    {
                        auto fun = std::make_shared<NativeSpringVelocityTSDAFunctor>();
                        fun->law = law;
                        fun->freeLengthMm = o.value(QStringLiteral("freeValue")).toDouble(0.0);
                        fun->baseStiffnessNPerMm = o.value(QStringLiteral("stiffness")).toDouble(0.0);
                        fun->baseDampingNsPerMm = o.value(QStringLiteral("damping")).toDouble(0.0);
                        fun->baseDampingEnabled = o.value(QStringLiteral("dampingEnabled")).toBool(true);
                        fun->preloadN = o.value(QStringLiteral("preload")).toDouble(0.0);
                        fun->dispTableX = readDoubleArray(o.value(QStringLiteral("tableX")), 1.0);
                        fun->dispTableY = readDoubleArray(o.value(QStringLiteral("tableY")), 1.0);

                        tsda->SetRestLength(fun->freeLengthMm);
                        tsda->SetSpringCoefficient(0.0);
                        tsda->SetDampingCoefficient(0.0);
                        tsda->SetActuatorForce(0.0);
                        tsda->RegisterForceFunctor(fun);
                        tsda->IsStiff(true);
                        break;
                    }
                }
                else
                {
                    if (auto rsda = std::dynamic_pointer_cast<motion::MotionLinkRSDA>(link))
                    {
                        auto fun = std::make_shared<NativeSpringVelocityRSDAFunctor>();
                        fun->law = law;
                        fun->freeAngleDeg = o.value(QStringLiteral("freeValue")).toDouble(0.0);
                        fun->baseStiffnessNmmPerDeg = o.value(QStringLiteral("stiffness")).toDouble(0.0);
                        fun->baseDampingNmmSPerDeg = o.value(QStringLiteral("damping")).toDouble(0.0);
                        fun->baseDampingEnabled = o.value(QStringLiteral("dampingEnabled")).toBool(true);
                        fun->preloadNmm = o.value(QStringLiteral("preload")).toDouble(0.0);
                        fun->angleTableDeg = readDoubleArray(o.value(QStringLiteral("tableX")), 1.0);
                        fun->torqueTableNmm = readDoubleArray(o.value(QStringLiteral("tableY")), 1.0);

                        rsda->SetRestAngle(fun->freeAngleDeg * kDegToRad);
                        rsda->SetSpringCoefficient(0.0);
                        rsda->SetDampingCoefficient(0.0);
                        rsda->SetActuatorTorque(0.0);
                        rsda->RegisterTorqueFunctor(fun);
                        rsda->IsStiff(true);
                        break;
                    }
                }
            }
        }

        // 辅助查找标量力对象
        auto findScalarLoad = [&](const std::string& key) -> std::shared_ptr<motion::MotionLoadBodyBodyScalarForce> {
            for (const auto& item : system.Get_otherphysicslist())
            {
                auto container = std::dynamic_pointer_cast<motion::MotionLoadContainer>(item);
                if (!container)
                    continue;
                for (const auto& ld : container->GetLoadList())
                {
                    if (ld && ld->GetNameString() == key)
                        return std::dynamic_pointer_cast<motion::MotionLoadBodyBodyScalarForce>(ld);
                }
            }
            return nullptr;
        };

        // 2. 挂载两体标量力 F(v_rel) + F(d) + 状态公式算子
        for (const auto& val : input.document.collection(QStringLiteral("scalarForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;

            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto sf = findScalarLoad(key);
            if (!sf)
                continue;

            auto fun = std::make_shared<NativeScalarVelocityForceFunctor>();
            fun->law = law;
            fun->baseMagnitudeN = o.value(QStringLiteral("magnitude")).toDouble(0.0);
            fun->isThreePointForce = false;
            const int bodyIId = o.contains(QStringLiteral("actionBodyId"))
                                    ? o.value(QStringLiteral("actionBodyId")).toInt(-1)
                                    : o.value(QStringLiteral("bodyIId")).toInt(-1);
            const int bodyJId = o.contains(QStringLiteral("baseBodyId"))
                                    ? o.value(QStringLiteral("baseBodyId")).toInt(-1)
                                    : o.value(QStringLiteral("bodyJId")).toInt(-1);
            fun->bodyI = resolveSolverBody(system, bodyIId);
            fun->bodyJ = resolveSolverBody(system, bodyJId);

            const auto posA = sf->GetBodyA() ? sf->GetBodyA()->TransformPointLocalToParent(sf->GetApplicationFrameA().GetPos())
                                             : motion::MotionVector<>(0, 0, 0);
            const auto posB = sf->GetBodyB() ? sf->GetBodyB()->TransformPointLocalToParent(sf->GetApplicationFrameB().GetPos())
                                             : motion::MotionVector<>(0, 0, 0);
            fun->initialDistanceMm = (posA - posB).Length();

            sf->RegisterForceFunctor(fun);
        }

        // 3. 挂载三点力 F(v_rel) + F(d) + 状态公式算子
        for (const auto& val : input.document.collection(QStringLiteral("threePointForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;

            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            auto sf = findScalarLoad(key);
            if (!sf)
                continue;

            auto fun = std::make_shared<NativeScalarVelocityForceFunctor>();
            fun->law = law;
            fun->baseMagnitudeN = o.value(QStringLiteral("magnitude")).toDouble(0.0);
            fun->isThreePointForce = true;
            fun->bodyI = resolveSolverBody(system, o.value(QStringLiteral("bodyIId")).toInt(-1));
            fun->bodyJ = resolveSolverBody(system, o.value(QStringLiteral("originBodyId")).toInt(-1));
            {
                const auto locApp = readVec3(o.value(QStringLiteral("localI")),
                                             readVec3(o.value(QStringLiteral("localApplication")),
                                                      readVec3(o.value(QStringLiteral("actionPoint")), motion::MotionVector<>(0, 0, 0))));
                const auto locOrg = readVec3(o.value(QStringLiteral("localOrigin")),
                                             readVec3(o.value(QStringLiteral("originPoint")), motion::MotionVector<>(0, 0, 0)));
                const auto wApp = (fun->bodyI && !fun->bodyI->GetBodyFixed())
                                      ? fun->bodyI->TransformPointLocalToParent(locApp)
                                      : locApp;
                const auto wOrg = (fun->bodyJ && !fun->bodyJ->GetBodyFixed())
                                      ? fun->bodyJ->TransformPointLocalToParent(locOrg)
                                      : locOrg;
                fun->initialDistanceMm = (wApp - wOrg).Length();
            }
            sf->RegisterForceFunctor(fun);
        }

        // 4. 挂载单体矢量集中力状态调制算子
        for (const auto& val : input.document.collection(QStringLiteral("vectorForces")))
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o) || o.value(QStringLiteral("loadType")).toString(QStringLiteral("Force")) != QStringLiteral("Force"))
                continue;
            const ForceVelocityCurveLaw law = ForceVelocityCurveLaw::fromJson(o.value(QStringLiteral("velocityCurve")).toObject());
            if (!law.hasActiveTerm())
                continue;

            const std::string key = std::to_string(o.value(QStringLiteral("id")).toInt());
            const int bodyId = o.value(QStringLiteral("bodyId")).toInt(-1);
            auto bodyI = resolveSolverBody(system, bodyId);
            if (!bodyI)
                continue;

            std::shared_ptr<motion::MotionForce> targetForce;
            for (const auto& mf : bodyI->GetForceList())
            {
                if (mf && mf->GetNameString() == key)
                {
                    targetForce = mf;
                    break;
                }
            }
            if (!targetForce)
                continue;

            auto mod = std::make_shared<NativeVectorForceStateModulation>();
            mod->law = law;
            mod->baseMagnitudeN = o.value(QStringLiteral("magnitude")).toDouble(0.0);
            mod->bodyI = bodyI;
            mod->bodyJ = resolveSolverBody(system, law.refBodyId);
            mod->localPointI = targetForce->GetVrelpoint();
            const motion::MotionVector<> worldPt = bodyI->TransformPointLocalToParent(mod->localPointI);
            motion::MotionVector<> refOriginWorld(0, 0, 0);
            if (mod->bodyJ && !mod->bodyJ->GetBodyFixed())
            {
                mod->localPointJ = motion::MotionVector<>(0, 0, 0);
                refOriginWorld = mod->bodyJ->GetPos();
            }
            mod->refWorldOrigin = refOriginWorld;

            const QString dirModeStr = o.value(QStringLiteral("directionMode")).toString();
            const bool followBody = (dirModeStr.compare(QStringLiteral("BodyFixed"), Qt::CaseInsensitive) == 0)
                                 || (dirModeStr.compare(QStringLiteral("FollowBody"), Qt::CaseInsensitive) == 0)
                                 || (o.value(QStringLiteral("directionMode")).toInt(0) == 1)
                                 || (targetForce->GetAlign() == motion::MotionForce::BODY_DIR);
            motion::MotionVector<> dir = readVec3(o.value(QStringLiteral("direction")), motion::MotionVector<>(0, 0, 1));
            if (dir.Length() > 1e-12)
                dir.Normalize();
            else
                dir = motion::MotionVector<>(0, 0, 1);
            mod->dirFollowsBody = followBody;
            mod->dirInput = followBody ? bodyI->TransformDirectionParentToLocal(dir) : dir;
            const motion::MotionVector<> initWorldDir = followBody
                                                            ? bodyI->TransformDirectionLocalToParent(mod->dirInput)
                                                            : mod->dirInput;
            mod->initialProjectionMm = (worldPt - refOriginWorld).Dot(initWorldDir);

            targetForce->SetMforce(1.0);
            targetForce->SetModulation(mod);
        }
    }

    // =========================================================================
    // 3D Contact Pre-Processing Stiffness / Damping / Restitution Curve Laws
    // =========================================================================

    namespace
    {
        constexpr double kContactTagSum = 10000.0;

        /**
         * @brief 求解滞回恢复系数精确无量纲阻尼根 z*(e)，满足 ln((1+z)/(1-e*z)) = (1+e)*z
         *
         * 数学性质：对任意正弹性恢复力曲线 Fs(δ) 与任意恢复系数 e ∈ [0.05, 1]，
         * 法向力 Fn = max(0, Fs(δ) * (1 + (z*(e)/v_imp) * δ_dot)) 在接触初 δ=0 与脱离 δ=0 处均连续归零，
         * 且无重力脉冲下回弹速度比精确等于 v_rebound / v_imp = e。
         */
        double solveExactHystereticRestitutionFactor(double e)
        {
            const double ec = std::clamp(e, 0.05, 1.0);
            if (ec >= 0.999999)
                return 0.0;

            const double zMaxAsym = 1.0 / ec;
            double lo = (1.0 - ec) / ec; // g'(z) > 0 严格单调凸区间起点，此处 g(lo) < 0
            double hi = lo + 0.5 * (zMaxAsym - lo);
            auto evalG = [ec](double z) -> double {
                return std::log((1.0 + z) / (1.0 - ec * z)) - (1.0 + ec) * z;
            };
            int guard = 0;
            while (evalG(hi) <= 0.0 && guard++ < 48)
            {
                lo = hi;
                hi = 0.5 * (hi + zMaxAsym);
            }
            for (int iter = 0; iter < 36; ++iter)
            {
                const double mid = 0.5 * (lo + hi);
                if (evalG(mid) <= 0.0)
                    lo = mid;
                else
                    hi = mid;
            }
            return 0.5 * (lo + hi);
        }

        int extractContactCurveSlot(const motion::MotionMaterialCompositeSMC& mat)
        {
            const long long lo = std::llround(static_cast<double>(mat.adhesionSPerko_eff));
            if (lo <= 0 || lo >= 9999)
                return 0;
            const long long hi = std::llround(kContactTagSum - static_cast<double>(mat.adhesionMultDMT_eff));
            return (lo == hi) ? static_cast<int>(lo) : 0;
        }

        class NativeCurveContactForceSMC final : public motion::MotionDefaultContactForceSMC
        {
        public:
            struct BounceLatchState
            {
                bool acceptedInContact = false;
                double acceptedImpactSpeed = 0.0;
                bool trialLatched = false;
                double trialImpactSpeed = 0.0;
                double trialTime = -1.0;
            };

            struct ContactSlotEntry
            {
                int contactId = -1;
                ContactVelocityCurveLaw law;
                double baseStiffnessNPerMm = 100000.0;
                double baseDampingNsPerMm = 0.05;
                double baseExponent = 1.5;
                double baseDmaxMm = 0.1;
                double effectiveMassKg = 1.0;
                const motion::MotionBody* rawBodyA = nullptr;
                const motion::MotionBody* rawBodyB = nullptr;
                bool smoothCoulomb = false;
                double staticMu = 0., kineticMu = 0.;
                double peakSlipMmS = 0., dynamicSlipMmS = 0.;
                mutable BounceLatchState state;
            };

            std::vector<ContactSlotEntry> slotEntries; // index 0 reserved for non-curve fallback

            NativeCurveContactForceSMC()
            {
                slotEntries.emplace_back();
            }

            motion::MotionVector<> CalculateForce(
                const motion::MotionSystemSMC& sys,
                const motion::MotionVector<>& normal_dir,
                const motion::MotionVector<>& p1,
                const motion::MotionVector<>& p2,
                const motion::MotionVector<>& vel1,
                const motion::MotionVector<>& vel2,
                const motion::MotionMaterialCompositeSMC& mat,
                double delta,
                double eff_radius,
                double mass1,
                double mass2) const override
            {
                if (delta <= 0.0)
                    return motion::MotionVector<>(0, 0, 0);

                const int slot = extractContactCurveSlot(mat);
                if (slot <= 0 || slot >= static_cast<int>(slotEntries.size()))
                {
                    return motion::MotionDefaultContactForceSMC::CalculateForce(
                        sys, normal_dir, p1, p2, vel1, vel2, mat, delta, eff_radius, mass1, mass2);
                }

                const ContactSlotEntry& entry = slotEntries[static_cast<std::size_t>(slot)];
                const double timeSec = sys.GetMotionTime();

                // relvel_n_mag < 0 表示闭合冲击压缩，> 0 表示回弹分离；penSpeed = -relvel_n_mag > 0 为法向穿透速度
                const motion::MotionVector<> relvel = vel2 - vel1;
                const double relvel_n_mag = relvel.Dot(normal_dir);
                const double penSpeed = -relvel_n_mag;

                double vImp = 1.0;
                if (!entry.law.latchImpactSpeedPerBounce)
                {
                    vImp = std::max(1.0, std::abs(penSpeed));
                }
                else if (entry.state.acceptedInContact)
                {
                    vImp = std::max(1.0, entry.state.acceptedImpactSpeed);
                }
                else
                {
                    if (!entry.state.trialLatched || timeSec < entry.state.trialTime - 1e-12)
                    {
                        entry.state.trialLatched = true;
                        entry.state.trialTime = timeSec;
                        entry.state.trialImpactSpeed = std::max(1.0, penSpeed);
                    }
                    else if (penSpeed > entry.state.trialImpactSpeed)
                    {
                        // 多触点同帧接触时取最大法向闭合速度，避免首触点边缘轻擦锁存极小 v_imp
                        entry.state.trialImpactSpeed = penSpeed;
                    }
                    vImp = entry.state.trialImpactSpeed;
                }

                // 1. 法向弹性恢复力项（内部单位 mN = kg·mm/s²）
                double fElasticMn = 0.0;
                if (entry.law.stiffnessMode == ContactVelocityCurveLaw::StiffnessMode::ForceVsPenetration
                    && entry.law.stiffnessCurve.isActive())
                {
                    const double fsN = std::max(0.0, entry.law.stiffnessCurve.evaluate(delta, timeSec, penSpeed));
                    fElasticMn = fsN * 1000.0;
                }
                else if (entry.law.stiffnessMode == ContactVelocityCurveLaw::StiffnessMode::StiffnessVsImpactSpeed
                         && entry.law.stiffnessCurve.isActive())
                {
                    const double kUi = std::max(0.0, entry.law.stiffnessCurve.evaluate(vImp, timeSec, delta));
                    fElasticMn = (kUi * 1000.0) * std::pow(delta, entry.baseExponent);
                }
                else
                {
                    fElasticMn = (entry.baseStiffnessNPerMm * 1000.0) * std::pow(delta, entry.baseExponent);
                }

                // 2. 法向耗能阻尼项与单边非负合成
                const double uDepth = std::min(1.0, delta / std::max(1e-9, entry.baseDmaxMm));
                const double ramp = uDepth * uDepth * (3.0 - 2.0 * uDepth);

                double forceN = 0.0;
                if (entry.law.dampingMode == ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed
                    && entry.law.dampingCurve.isActive())
                {
                    // Hunt-Crossley 滞回阻尼定义要求有效碰撞初速不小于当前闭合速度，
                    // 正常单点撞击中 penSpeed <= vImp 保持精确恢复系数；多触点/首帧轻擦后主撞击到来时避免 penSpeed/vImp 异常放大。
                    const double vEffImp = std::max(vImp, std::max(1.0, penSpeed));
                    const double eVal = entry.law.dampingCurve.evaluate(vEffImp, timeSec, delta);
                    const double zStar = solveExactHystereticRestitutionFactor(eVal);
                    const double beta = zStar / vEffImp;
                    forceN = fElasticMn * (1.0 + beta * penSpeed);
                }
                else if (entry.law.dampingMode == ContactVelocityCurveLaw::DampingMode::DampingCoeffVsSpeed
                         && entry.law.dampingCurve.isActive())
                {
                    const double vQuery = entry.law.latchImpactSpeedPerBounce ? vImp : penSpeed;
                    const double cUi = std::max(0.0, entry.law.dampingCurve.evaluate(vQuery, timeSec, delta));
                    forceN = fElasticMn + (cUi * 1000.0) * ramp * penSpeed;
                }
                else if (entry.law.dampingMode == ContactVelocityCurveLaw::DampingMode::DampingForceVsSpeed
                         && entry.law.dampingCurve.isActive())
                {
                    double fdN = 0.0;
                    if (entry.law.dampingCurve.useAbsInput)
                        fdN = smoothSign(penSpeed, 1e-2) * entry.law.dampingCurve.evaluate(std::abs(penSpeed), timeSec, delta);
                    else
                        fdN = entry.law.dampingCurve.evaluate(penSpeed, timeSec, delta);
                    forceN = fElasticMn + (fdN * 1000.0) * ramp;
                }
                else
                {
                    forceN = fElasticMn + (entry.baseDampingNsPerMm * 1000.0) * ramp * penSpeed;
                }

                if (!std::isfinite(forceN) || forceN < 0.0)
                    forceN = 0.0;

                // 3. 切向库仑静/动摩擦项（与默认 SMC 切向模型一致）
                const motion::MotionVector<> relvel_n = relvel_n_mag * normal_dir;
                const motion::MotionVector<> relvel_t = relvel - relvel_n;
                const double relvel_t_mag = relvel_t.Length();

                motion::MotionVector<> force = forceN * normal_dir;
                if (entry.smoothCoulomb) {
                    // 以两个速度为分界。低速区为过零的奇三次函数，随后平滑过渡到动摩擦平台。
                    if (relvel_t_mag<=1.e-15 || forceN<=0.) return force;
                    double mu=entry.kineticMu;
                    if (relvel_t_mag<entry.peakSlipMmS) {
                        const double q=relvel_t_mag/entry.peakSlipMmS;
                        mu=entry.staticMu*q*(1.5-.5*q*q);
                    } else if (relvel_t_mag<entry.dynamicSlipMmS) {
                        const double q=(relvel_t_mag-entry.peakSlipMmS)/(entry.dynamicSlipMmS-entry.peakSlipMmS);
                        mu=entry.staticMu+(entry.kineticMu-entry.staticMu)*q*q*(3.-2.*q);
                    }
                    return force-(mu*forceN/relvel_t_mag)*relvel_t;
                }
                if (forceN > 0.0 && (mat.mu_eff > 0.0f || mat.mu_k_eff > 0.0f)
                    && relvel_t_mag >= sys.GetSlipVelocityThreshold() && relvel_t_mag > 1e-15)
                {
                    const double kt = (mat.kt > 0.0f) ? static_cast<double>(mat.kt) : (0.25 * entry.baseStiffnessNPerMm * 1000.0);
                    const double gt = entry.effectiveMassKg * static_cast<double>(mat.gt);
                    const double delta_t = relvel_t_mag * sys.GetStep();
                    double forceT = kt * delta_t + gt * relvel_t_mag;
                    const double mu_v = static_cast<double>(mat.mu_k_eff)
                                      + static_cast<double>(mat.mu_eff - mat.mu_k_eff) * (1.0 - std::tanh(5.0 * relvel_t_mag));
                    forceT = std::min(forceT, std::max(0.0, mu_v) * forceN);
                    force -= (forceT / relvel_t_mag) * relvel_t;
                }
                return force;
            }

            void onAcceptedStep(MotionOcc::NativeMotionSystem& system) const
            {
                if (slotEntries.size() <= 1 || !system.GetContactContainer())
                    return;

                struct ActiveContactScanner final : public motion::MotionContactContainer::ReportContactCallback
                {
                    const std::vector<ContactSlotEntry>& entries;
                    std::vector<bool> activeFlags;
                    std::vector<double> maxClosingSpeed;

                    explicit ActiveContactScanner(const std::vector<ContactSlotEntry>& s)
                        : entries(s), activeFlags(s.size(), false), maxClosingSpeed(s.size(), 0.0)
                    {
                    }

                    bool OnReportContact(const motion::MotionVector<>& pA,
                                         const motion::MotionVector<>& pB,
                                         const motion::MotionMatrix33<>& plane_coord,
                                         const double& distance,
                                         const double& /*eff_radius*/,
                                         const motion::MotionVector<>& /*react_forces*/,
                                         const motion::MotionVector<>& /*react_torques*/,
                                         motion::MotionContactable* contactobjA,
                                         motion::MotionContactable* contactobjB) override
                    {
                        if (distance >= 0.0)
                            return true;
                        const auto* bA = dynamic_cast<const motion::MotionBody*>(contactobjA);
                        const auto* bB = dynamic_cast<const motion::MotionBody*>(contactobjB);
                        if (!bA || !bB)
                            return true;

                        const motion::MotionVector<> normal = plane_coord.Get_A_Xaxis();
                        const motion::MotionVector<> vA = bA->PointSpeedLocalToParent(bA->TransformPointParentToLocal(pA));
                        const motion::MotionVector<> vB = bB->PointSpeedLocalToParent(bB->TransformPointParentToLocal(pB));
                        const double closing = -(vB - vA).Dot(normal);

                        for (std::size_t idx = 1; idx < entries.size(); ++idx)
                        {
                            const auto& e = entries[idx];
                            const bool matchDirect = (e.rawBodyA == bA && e.rawBodyB == bB);
                            const bool matchSwapped = (e.rawBodyA == bB && e.rawBodyB == bA);
                            if (matchDirect || matchSwapped)
                            {
                                activeFlags[idx] = true;
                                maxClosingSpeed[idx] = std::max(maxClosingSpeed[idx], std::abs(closing));
                            }
                        }
                        return true;
                    }
                };

                auto scanner = std::make_shared<ActiveContactScanner>(slotEntries);
                system.GetContactContainer()->ReportAllContacts(scanner);

                for (std::size_t idx = 1; idx < slotEntries.size(); ++idx)
                {
                    auto& st = slotEntries[idx].state;
                    if (scanner->activeFlags[idx])
                    {
                        if (!st.acceptedInContact)
                        {
                            st.acceptedInContact = true;
                            st.acceptedImpactSpeed = st.trialLatched
                                                         ? std::max(1.0, std::max(st.trialImpactSpeed, scanner->maxClosingSpeed[idx]))
                                                         : std::max(1.0, scanner->maxClosingSpeed[idx]);
                        }
                        else if (scanner->maxClosingSpeed[idx] > st.acceptedImpactSpeed)
                        {
                            st.acceptedImpactSpeed = scanner->maxClosingSpeed[idx];
                        }
                        st.trialLatched = false;
                    }
                    else
                    {
                        st.acceptedInContact = false;
                        st.acceptedImpactSpeed = 0.0;
                        st.trialLatched = false;
                        st.trialImpactSpeed = 0.0;
                        st.trialTime = -1.0;
                    }
                }
            }
        };

        bool tagSharedContactMaterial(MotionOcc::NativeMotionSystem& system,
                                      const std::shared_ptr<motion::MotionBody>& bodyA,
                                      const std::shared_ptr<motion::MotionBody>& bodyB,
                                      int slot)
        {
            if (!bodyA || !bodyB || !bodyA->GetCollisionModel() || !bodyB->GetCollisionModel())
                return false;

            if (system.GetContactContainer())
            {
                auto pairMat = std::dynamic_pointer_cast<motion::MotionMaterialSurfaceSMC>(
                    system.GetContactContainer()->GetPairMaterialOverride(bodyA.get(), bodyB.get()));
                if (pairMat && pairMat->GetAdhesionSPerko() <= 0.0f)
                {
                    pairMat->SetAdhesionSPerko(static_cast<float>(slot));
                    pairMat->SetAdhesionMultDMT(static_cast<float>(kContactTagSum - static_cast<double>(slot)));
                    return true;
                }
            }

            const auto& shapesA = bodyA->GetCollisionModel()->GetShapes();
            const auto& shapesB = bodyB->GetCollisionModel()->GetShapes();

            // 优先匹配两个碰撞模型共享同一指针且尚未打标的 SMC 材质对象
            for (const auto& sa : shapesA)
            {
                if (!sa || !sa->GetMaterial())
                    continue;
                auto matA = std::dynamic_pointer_cast<motion::MotionMaterialSurfaceSMC>(sa->GetMaterial());
                if (!matA || matA->GetAdhesionSPerko() > 0.0f)
                    continue;
                for (const auto& sb : shapesB)
                {
                    if (sb && sb->GetMaterial().get() == matA.get())
                    {
                        matA->SetAdhesionSPerko(static_cast<float>(slot));
                        matA->SetAdhesionMultDMT(static_cast<float>(kContactTagSum - static_cast<double>(slot)));
                        return true;
                    }
                }
            }

            // 兜底：若两侧各自仅有唯一未打标形状，成对打标
            std::shared_ptr<motion::MotionMaterialSurfaceSMC> singleA, singleB;
            int countA = 0, countB = 0;
            for (const auto& sa : shapesA)
            {
                auto m = sa ? std::dynamic_pointer_cast<motion::MotionMaterialSurfaceSMC>(sa->GetMaterial()) : nullptr;
                if (m && m->GetAdhesionSPerko() <= 0.0f) { singleA = m; ++countA; }
            }
            for (const auto& sb : shapesB)
            {
                auto m = sb ? std::dynamic_pointer_cast<motion::MotionMaterialSurfaceSMC>(sb->GetMaterial()) : nullptr;
                if (m && m->GetAdhesionSPerko() <= 0.0f) { singleB = m; ++countB; }
            }
            if (countA == 1 && countB == 1 && singleA && singleB)
            {
                singleA->SetAdhesionSPerko(static_cast<float>(slot));
                singleA->SetAdhesionMultDMT(static_cast<float>(kContactTagSum - static_cast<double>(slot)));
                singleB->SetAdhesionSPerko(static_cast<float>(slot));
                singleB->SetAdhesionMultDMT(static_cast<float>(kContactTagSum - static_cast<double>(slot)));
                return true;
            }
            return false;
        }
    } // namespace

    bool installNativeContactCurveLaws(MotionOcc::NativeMotionSystem& system,
                                       const MotionOcc::NativeMotionInput& input)
    {
        // 严格零回归守卫：若没有任何启用接触配置了活动曲线，直接返回 false，不触碰底层默认算法或延迟雅可比路径
        bool anyActive = false;
        const auto contacts = input.document.collection(QStringLiteral("contacts"));
        for (const auto& val : contacts)
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o) || MotionOcc::isFlexContact(input.document,o))
                continue;
            const ContactVelocityCurveLaw law = ContactVelocityCurveLaw::fromJson(o.value(QStringLiteral("contactCurve")).toObject());
            if (law.hasActiveCurve() || o.value("normalLaw")=="PowerStep")
            {
                anyActive = true;
                break;
            }
        }
        if (!anyActive)
            return false;

        auto algo = std::make_unique<NativeCurveContactForceSMC>();
        for (const auto& val : contacts)
        {
            const QJsonObject o = val.toObject();
            if (!isEntityEnabled(o) || MotionOcc::isFlexContact(input.document,o))
                continue;
            const ContactVelocityCurveLaw law = ContactVelocityCurveLaw::fromJson(o.value(QStringLiteral("contactCurve")).toObject());
            const bool powerStep=o.value("normalLaw")=="PowerStep";
            if (!law.hasActiveCurve() && !powerStep)
                continue;

            QString err;
            if (!law.validate(&err))
            {
                throw std::runtime_error(
                    QStringLiteral("接触 '%1' %2").arg(o.value(QStringLiteral("name")).toString(), err).toStdString());
            }

            const int cid = o.value(QStringLiteral("id")).toInt(-1);
            const int bodyAId = o.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int bodyBId = o.value(QStringLiteral("baseBodyId")).toInt(-1);
            auto bodyA = resolveSolverBody(system, bodyAId);
            auto bodyB = resolveSolverBody(system, bodyBId);
            if (!bodyA || !bodyB)
                continue;

            const int slot = static_cast<int>(algo->slotEntries.size());
            if (slot >= 9998 || !tagSharedContactMaterial(system, bodyA, bodyB, slot)) {
                if (powerStep)
                    throw std::runtime_error("接触材料没有绑定到指定的运动体对，请核对形体和配对关系。");
                if (slot>=9998) break;
                continue;
            }

            const double kRaw = o.value(QStringLiteral("stiffness")).toDouble(100000.0);
            const double eRaw = o.value(QStringLiteral("forceExponent")).toDouble(1.5);
            const double dRaw = o.value(QStringLiteral("penetrationDepth")).toDouble(0.1);

            const bool fixA = bodyA->GetBodyFixed();
            const bool fixB = bodyB->GetBodyFixed();
            const double mA = (!fixA && bodyA->GetMass() > 0.0) ? bodyA->GetMass() : 0.0;
            const double mB = (!fixB && bodyB->GetMass() > 0.0) ? bodyB->GetMass() : 0.0;
            double effMass = (!fixA && !fixB && (mA + mB) > 0.0) ? ((mA * mB) / (mA + mB)) : std::max(mA, mB);
            if (effMass <= 0.0)
                effMass = 1.0;

            NativeCurveContactForceSMC::ContactSlotEntry entry;
            entry.contactId = cid;
            entry.law = law;
            if (powerStep && !law.hasActiveCurve()) {
                entry.law.stiffnessMode=ContactVelocityCurveLaw::StiffnessMode::BaseConstant;
                entry.law.dampingMode=ContactVelocityCurveLaw::DampingMode::BaseConstant;
                entry.law.latchImpactSpeedPerBounce=false;
            }
            if (o.value("frictionEnabled").toBool() && o.value("frictionLaw")=="SmoothCoulomb") {
                entry.staticMu=o.value("staticFriction").toDouble(-1.);
                entry.kineticMu=o.value("dynamicFriction").toDouble(-1.);
                entry.peakSlipMmS=o.value("stictionVelocity").toDouble();
                entry.dynamicSlipMmS=o.value("frictionVelocity").toDouble();
                if (!(entry.staticMu>=0. && entry.kineticMu>=0. && entry.peakSlipMmS>0. &&
                    entry.dynamicSlipMmS>entry.peakSlipMmS && std::isfinite(entry.staticMu+entry.kineticMu+entry.dynamicSlipMmS)))
                    throw std::runtime_error("接触的动静摩擦系数或过渡速度无效。");
                entry.smoothCoulomb=true;
            }
            entry.baseStiffnessNPerMm = (kRaw > 0.0) ? kRaw : 100000.0;
            entry.baseDampingNsPerMm = std::max(0.0, o.value(QStringLiteral("materialDamping")).toDouble(0.05));
            entry.baseExponent = (eRaw > 0.0) ? eRaw : 1.5;
            entry.baseDmaxMm = (dRaw > 0.0) ? dRaw : 0.1;
            entry.effectiveMassKg = effMass;
            entry.rawBodyA = bodyA.get();
            entry.rawBodyB = bodyB.get();
            algo->slotEntries.push_back(std::move(entry));
        }

        if (algo->slotEntries.size() <= 1)
            return false;

        system.SetContactForceAlgorithm(std::move(algo));
        return true;
    }

    void notifyAcceptedStepForContactCurves(MotionOcc::NativeMotionSystem& system)
    {
        if (const auto* algo = dynamic_cast<const NativeCurveContactForceSMC*>(&system.GetContactForceAlgorithm()))
        {
            algo->onAcceptedStep(system);
        }
    }
} // namespace MxMotionExt
