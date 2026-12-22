#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QJsonObject>
#include <QString>
#include <QWidget>

#include <memory>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

namespace MotionOcc
{
    struct NativeMotionInput;
    class NativeMotionSystem;
}

namespace MxMotionExt
{
    struct PiecewiseCurve1D;

    /**
     * @brief 运动体状态变量求值上下文（单位：s, mm, mm/s, mm/s²）
     */
    struct MX_EXT_MOTION_EXPORT BodyForceEvalContext
    {
        double timeSec = 0.0;

        // 两作用点实时距离/形变（mm 或 °）与初始距离 d0
        double distance = 0.0;
        double initialDistance = 0.0;
        double compressionStroke = 0.0; // d0 - d（受压缩短为正）

        // 沿力轴坐标变化率 s_dt（分离拉远为正，压缩靠近为负）与按约定方向相对速度 v_rel
        double rawCoordRate = 0.0;
        double relVelocity = 0.0;
        double compressionVelocity = 0.0; // -s_dt
        double extensionVelocity = 0.0;   // +s_dt

        // I 端刚体质心世界坐标、相对初始位姿位移（mm）、线速度（mm/s）与线加速度（mm/s²）
        double xI = 0.0, yI = 0.0, zI = 0.0;
        double dxI = 0.0, dyI = 0.0, dzI = 0.0, dispI = 0.0;
        double vxI = 0.0, vyI = 0.0, vzI = 0.0, speedI = 0.0;
        double axI = 0.0, ayI = 0.0, azI = 0.0, accI = 0.0;

        // J 端（基体/参考体）质心世界坐标、相对初始位姿位移（mm）、线速度（mm/s）与线加速度（mm/s²）
        double xJ = 0.0, yJ = 0.0, zJ = 0.0;
        double dxJ = 0.0, dyJ = 0.0, dzJ = 0.0, dispJ = 0.0;
        double vxJ = 0.0, vyJ = 0.0, vzJ = 0.0, speedJ = 0.0;
        double axJ = 0.0, ayJ = 0.0, azJ = 0.0, accJ = 0.0;

        // 可选绑定的同面板前处理速度曲线与间隙/行程曲线（供公式内 curve_v / curve_d 耦合调用）
        const PiecewiseCurve1D* curveV = nullptr;
        const PiecewiseCurve1D* curveD = nullptr;
    };

    /**
     * @brief 支持前处理速度/间隙/运动体位移速度加速度状态变量的轻量编译表达式求值器
     *
     * 支持变量：
     *   t, time, x, d, s, gap, d0, stroke, v, s_dt, v_rel, v_comp, v_ext,
     *   x_i, y_i, z_i, dx_i, dy_i, dz_i, disp_i, vx_i, vy_i, vz_i, speed_i, ax_i, ay_i, az_i, acc_i, g_i,
     *   x_j, y_j, z_j, dx_j, dy_j, dz_j, disp_j, vx_j, vy_j, vz_j, speed_j, ax_j, ay_j, az_j, acc_j, g_j
     * 支持函数：
     *   abs, sgn, sign, sqrt, sin, cos, tan, asin, acos, atan, atan2,
     *   sinh, cosh, tanh, exp, log, ln, log10, pow, min, max, hypot,
     *   pos, neg, heaviside, clamp(x,lo,hi), lerp(a,b,u), if_pos(cond,a,b),
     *   step(x, x0, h0, x1, h1), curve_v(x), fv(x), curve_d(x), fd(x)
     */
    class MX_EXT_MOTION_EXPORT VelocityStateExpr
    {
    public:
        VelocityStateExpr() = default;
        explicit VelocityStateExpr(const QString& exprText);

        bool compile(const QString& exprText, QString* outError = nullptr);
        bool isValid() const { return m_valid; }
        const QString& source() const { return m_source; }
        const QString& errorMessage() const { return m_error; }
        bool referencesCurveV() const;
        bool referencesCurveD() const;

        double evaluate(const BodyForceEvalContext& ctx) const;
        double evaluate1D(double primaryVar, double timeSec = 0.0, double auxDistance = 0.0) const;

    private:
        struct TokenItem;
        QString m_source;
        QString m_error;
        bool m_valid = false;
        std::shared_ptr<const std::vector<TokenItem>> m_rpn;
    };

    /**
     * @brief 一维分段线性查表 / 表达式关系曲线（用于 k(v)、c(v)、F(v_rel)、F(d)）
     */
    struct MX_EXT_MOTION_EXPORT PiecewiseCurve1D
    {
        enum class Mode
        {
            None = 0,
            Table = 1,
            Expression = 2
        };

        enum class Extrapolation
        {
            Clamp = 0,
            Linear = 1
        };

        Mode mode = Mode::None;
        bool useAbsInput = false;
        Extrapolation extrapolation = Extrapolation::Clamp;
        std::vector<double> xs;
        std::vector<double> ys;
        QString expression;

        bool isActive() const;
        bool validate(QString* outError = nullptr) const;
        double evaluate(double rawInput, double timeSec = 0.0, double auxDistance = 0.0) const;

        void setSortedPoints(const std::vector<double>& inX, const std::vector<double>& inY);
        static bool parsePointsFromText(const QString& csvOrTsvText,
                                        std::vector<double>& outX,
                                        std::vector<double>& outY,
                                        QString* outError = nullptr);

        QJsonObject toJson() const;
        static PiecewiseCurve1D fromJson(const QJsonObject& obj);

    private:
        mutable QString m_cachedExprSource;
        mutable VelocityStateExpr m_cachedExpr;
    };

    /**
     * @brief 弹簧/缓冲器前处理速度相关刚度 k(v) 与速度相关阻尼 c(v) 本构律
     */
    struct MX_EXT_MOTION_EXPORT SpringVelocityCurveLaw
    {
        bool enabled = false;
        bool unilateralCompressionOnly = false; // 单向受压缓冲支承（仅受压缩短 x < 0 时产生推斥缓冲力）
        bool dampingCurveIsForce = false;       // false: 阻尼系数曲线 c(v) [N·s/mm]; true: 阻尼力曲线 Fd(v) [N]
        PiecewiseCurve1D stiffnessCurve;        // 速度—刚度曲线 k(v) 或 k(|v|)
        PiecewiseCurve1D dampingCurve;          // 速度—阻尼曲线 c(v) 或 Fd(v)

        bool hasActiveCurve() const;
        bool validate(QString* outError = nullptr) const;

        /**
         * @brief 计算弹簧/缓冲器沿轴恢复力（UI 物理单位：N 或 N·mm；正值表示推开两端点/受压排斥）
         * @param timeSec 当前时间 (s)
         * @param freeValueUi 自由长度/自由角 (mm 或 °)
         * @param currentValueUi 当前长度/当前角 (mm 或 °)
         * @param velUi 长度/角度变化率 (mm/s 或 °/s，伸长为正，受压缩短为负)
         */
        double evaluateForceUi(double timeSec,
                               double freeValueUi,
                               double currentValueUi,
                               double velUi,
                               double baseStiffnessUi,
                               double baseDampingUi,
                               bool baseDampingEnabled,
                               double preloadUi) const;

        QJsonObject toJson() const;
        static SpringVelocityCurveLaw fromJson(const QJsonObject& obj);
    };

    /**
     * @brief 两体标量力 / 集中力 / 三点力前处理载荷—相对速度 F(v_rel)、载荷—间隙 F(d) 与状态公式本构律
     */
    struct MX_EXT_MOTION_EXPORT ForceVelocityCurveLaw
    {
        enum class Polarity
        {
            RepulsionPositive = 0, // 推斥缓冲为正（两体靠近受压 v_rel > 0，正值推开两体）
            TensionPositive = 1    // 拉合吸引为正（两体分离拉远 v_rel > 0，正值拉近两体）
        };

        bool enabled = false;
        Polarity polarity = Polarity::RepulsionPositive;
        bool includeBaseMagnitude = false; // 是否叠加基础常值幅值
        bool gapCurveUsesStroke = false;   // false: 横轴为当前间距 d (mm); true: 横轴为压缩行程 stroke = d0 - d (mm)
        int refBodyId = -1;                // 单体集中力可选参考体 ID（< 0 表示相对大地）
        PiecewiseCurve1D loadVsRelVelCurve;
        PiecewiseCurve1D loadVsGapCurve;
        QString stateFormula;

        bool hasActiveTerm() const;
        bool validate(QString* outError = nullptr) const;

        /**
         * @brief 按当前极性约定求值载荷（单位：N；在 RepulsionPositive 下正值表示推斥缓冲力）
         */
        double evaluateUserLoadN(const BodyForceEvalContext& ctx, double baseMagnitudeN = 0.0) const;

        QJsonObject toJson() const;
        static ForceVelocityCurveLaw fromJson(const QJsonObject& obj);

    private:
        mutable QString m_cachedFormulaSource;
        mutable VelocityStateExpr m_cachedFormula;
    };

    /**
     * @brief 3D 接触对前处理非线性支撑刚度 / 速度相关刚度 / 阻尼 / 恢复系数关系曲线本构律
     *
     * 兼容保证：enabled = false（默认）时完全不挂载自定义接触力算法，底层默认接触求解与延迟雅可比路径 100% 保持原样。
     */
    struct MX_EXT_MOTION_EXPORT ContactVelocityCurveLaw
    {
        enum class StiffnessMode
        {
            BaseConstant = 0,          // 使用基本参数中的常值刚度 K·δ^n
            ForceVsPenetration = 1,    // 弹力—穿透深度曲线 Fs(δ) [mm -> N]
            StiffnessVsImpactSpeed = 2 // 冲击速度—支撑刚度曲线 K(v_imp) [mm/s -> N/mm^n]
        };

        enum class DampingMode
        {
            BaseConstant = 0,          // 使用基本参数中的常值材料阻尼
            DampingCoeffVsSpeed = 1,   // 冲击速度—阻尼系数曲线 C(v) [mm/s -> N·s/mm]
            DampingForceVsSpeed = 2,   // 阻尼力—穿透速度曲线 Fd(v_pen) [mm/s -> N]
            RestitutionVsSpeed = 3     // 恢复系数—冲击速度曲线 e(v_imp) [mm/s -> -]
        };

        bool enabled = false;
        bool latchImpactSpeedPerBounce = true; // 单次碰撞过程锁存接触初速度 v_imp，保证最大压缩点(v=0)刚度连续守恒
        StiffnessMode stiffnessMode = StiffnessMode::StiffnessVsImpactSpeed;
        DampingMode dampingMode = DampingMode::DampingCoeffVsSpeed;
        PiecewiseCurve1D stiffnessCurve;
        PiecewiseCurve1D dampingCurve;

        bool hasActiveCurve() const;
        bool validate(QString* outError = nullptr) const;

        QJsonObject toJson() const;
        static ContactVelocityCurveLaw fromJson(const QJsonObject& obj);
    };

    /**
     * @brief 紧凑型前处理速度/间隙曲线编辑控件（适配 <= 250 px 窄停靠面板：查表 + 粘贴/CSV + 表达式 + 实时迷你曲线预览）
     */
    class MX_EXT_MOTION_EXPORT VelocityCurveMiniEditorWidget : public QWidget
    {
        Q_OBJECT
    public:
        enum class PresetDomain
        {
            SpringStiffness = 0,
            SpringDampingCoeff = 1,
            SpringDampingForce = 2,
            LoadVsRelVelocity = 3,
            LoadVsGapOrStroke = 4,
            ContactForceVsPenetration = 5,
            ContactStiffnessVsSpeed = 6,
            ContactDampingCoeffVsSpeed = 7,
            ContactRestitutionVsSpeed = 8
        };

        explicit VelocityCurveMiniEditorWidget(const QString& titleText,
                                               const QString& xHeaderUnit,
                                               const QString& yHeaderUnit,
                                               PresetDomain domain,
                                               QWidget* parent = nullptr);

        void setTitle(const QString& titleText);
        void setAxisLabels(const QString& xHeaderUnit, const QString& yHeaderUnit);
        void setPresetDomain(PresetDomain domain);
        void setAllowAbsToggle(bool allow);

        PiecewiseCurve1D curve() const;
        bool tableValid() const;
        void setCurve(const PiecewiseCurve1D& c);

    signals:
        void curveChanged();

    private:
        void rebuildPresets();
        void applyPresetByIndex(int presetIdx);
        void syncUiVisibility();
        void refreshPreview();

    private:
        QLabel* m_lblTitle = nullptr;
        QComboBox* m_cmbMode = nullptr;
        QCheckBox* m_chkAbs = nullptr;
        QWidget* m_presetRow = nullptr;
        QComboBox* m_cmbPreset = nullptr;
        QWidget* m_tableWrap = nullptr;
        QTableWidget* m_table = nullptr;
        QWidget* m_exprWrap = nullptr;
        QLineEdit* m_edtExpr = nullptr;
        QLabel* m_lblExprStatus = nullptr;
        QWidget* m_previewWidget = nullptr;

        QString m_xHeader;
        QString m_yHeader;
        PresetDomain m_domain = PresetDomain::LoadVsRelVelocity;
        PiecewiseCurve1D::Extrapolation m_extrapolation = PiecewiseCurve1D::Extrapolation::Clamp;
        bool m_updating = false;
    };

    /**
     * @brief 在解析器校验弹簧/载荷输入前清理启用了前处理速度曲线的实体表项，防止表+阻尼函数组合冲突
     */
    MX_EXT_MOTION_EXPORT void prepareVelocityCurveSystemBeforeParse(MotionOcc::NativeMotionSystem& system,
                                                                    const MotionOcc::NativeMotionInput& input);

    /**
     * @brief 在解析器生成底层力元后，为启用了前处理速度曲线的弹簧与载荷挂载原生状态回调算子（含刚性切线雅可比支持）
     */
    MX_EXT_MOTION_EXPORT void installNativeVelocityCurveForces(MotionOcc::NativeMotionSystem& system,
                                                               const MotionOcc::NativeMotionInput& input);

    /**
     * @brief 为启用了前处理刚度/阻尼/恢复系数曲线的 3D 接触对挂载自定义接触本构算子；
     *        若当前模型无任何接触启用曲线，立即返回 false 且不改动底层默认接触算法与延迟雅可比路径。
     */
    MX_EXT_MOTION_EXPORT bool installNativeContactCurveLaws(MotionOcc::NativeMotionSystem& system,
                                                            const MotionOcc::NativeMotionInput& input);

    /**
     * @brief 在每个已接受积分步/子步结束时更新接触对碰撞锁存状态（脱离接触时自动复位，为下一次弹跳捕获新初速度）
     */
    MX_EXT_MOTION_EXPORT void notifyAcceptedStepForContactCurves(MotionOcc::NativeMotionSystem& system);
} // namespace MxMotionExt
