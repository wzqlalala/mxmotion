#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mPhysicalFieldEnum.h"

#include <QString>
#include <QVector3D>

#include <vector>

namespace ModelData
{
    class mModelData;
}

namespace MxMotionExt
{
    /**
     * @brief 同轴回转面（无轴向止推端面时）的默认运动副映射策略
     */
    enum class CoaxialDefaultMode : int
    {
        AutoShoulderOrLength = 0, ///< 智能判别：带止推端面/锥面/对孔耳片为旋转副，长行程滑套为柱面副，等长销孔为旋转副
        PreferRevolute = 1,       ///< 同轴优先生成旋转副
        PreferCylindrical = 2     ///< 同轴优先生成柱面副（释放轴向过约束）
    };

    /**
     * @brief 基于三维 CAD 装配几何配合关系识别出的候选运动副
     */
    struct MX_EXT_MOTION_EXPORT AssemblyJointCandidate
    {
        int actionBodyId = -1;
        int baseBodyId = -1;
        QString actionBodyName;
        QString baseBodyName;

        MxFunctions::JointType jointType = MxFunctions::JointType::Revolute;
        MxFunctions::JointType suggestedType = MxFunctions::JointType::Revolute;

        QVector3D origin{0.0f, 0.0f, 0.0f}; ///< 世界坐标系运动副原点 (mm)
        QVector3D axis{0.0f, 0.0f, 1.0f};   ///< 世界坐标系运动副单位主轴

        double detectedRadiusMm = 0.0;      ///< 识别到的销轴/孔/球头等效半径 (mm)，自动预填摩擦圆半径
        double axialOverlapMm = 0.0;        ///< 同轴配合有效轴向重叠或跨距 (mm)
        double clearanceMm = 0.0;           ///< 实测径向或法向配合间隙 (mm)
        double coaxialErrorMm = 0.0;        ///< 轴线偏心或球心偏差 (mm)
        double angleErrorDeg = 0.0;         ///< 轴线平行或端面正交角度偏差 (deg)
        double confidenceScore = 0.0;       ///< 综合几何配合置信度评分 [0, 100]

        QString matePattern;                ///< 简短配合特征描述（如“同轴销孔+端面”“同心球窝”“双平面导槽”）
        QString detailReason;               ///< 完整诊断说明（用于悬浮提示与日志追溯）

        std::vector<int> actionFaceIds;     ///< 动作体参与配合的几何面 ID（供三维视口精准高亮）
        std::vector<int> baseFaceIds;       ///< 基本体参与配合的几何面 ID（供三维视口精准高亮）

        bool actionIsFixed = false;
        bool baseIsFixed = false;
        bool downgradedForRedundancy = false; ///< 是否因同轴多支点轴承防过约束自动降阶为游动柱面副
        bool alreadyExists = false;           ///< 该体对在同一位置/轴线上是否已存在运动副
        bool checked = true;                  ///< 是否勾选待创建
    };

    /**
     * @brief 装配几何配合智能识别参数配置
     */
    struct MX_EXT_MOTION_EXPORT AssemblyJointSearchOptions
    {
        std::vector<int> selectedBodyIds;   ///< 为空时扫描全部运动体；非空时按所选体过滤
        bool selectedAgainstAll = false;    ///< true: 所选体与其余所有体配对；false: 仅在所选体内部配对

        double radialClearanceTolMm = 1.5;  ///< 孔轴/球窝最大半径配合公差 (mm)
        double coaxialOffsetTolMm = 0.5;    ///< 同轴线/同球心最大偏心容差 (mm)
        double angleTolDeg = 2.0;           ///< 轴向平行/正交角度容差 (deg)
        double faceGapTolMm = 0.8;          ///< 止推端面与导轨平面贴合间隙容差 (mm)
        double minCylinderArcDeg = 105.0;   ///< 聚类后圆柱面最小有效包角 (deg)，用于自动剔除小倒圆角

        CoaxialDefaultMode coaxialMode = CoaxialDefaultMode::AutoShoulderOrLength;

        bool floatSecondaryCoaxialBearing = true; ///< 同一转轴多支点轴承自动“一端定位旋转副、一端游动柱面副”防过约束
        bool lockIdleMediatorPin = false;         ///< 显式独立销钉同时穿两件时，是否自动将销钉一端设为固定副消除销钉空转自由度
        bool detectSinglePlaneAsPlanar = false;   ///< 单平面大面积贴合是否生成平面副（可分离接触面建议保持 false，遵守 MBD-KIN-05）
        bool detectMultiPlaneAsFixed = false;     ///< 三向正交平面贴合是否生成固定副
        bool autoCreateBodiesIfMissing = true;    ///< 若当前运动体不足 2 个且存在多个 CAD 部件，自动先按零件继承生成运动体
        bool autoFixBaseWhenCreatingBodies = true;///< 自动补建运动体时若无固定体，自动识别机架/基座或最大静置基体设为固定
    };

    /**
     * @brief 智能建副创建附加选项
     */
    struct MX_EXT_MOTION_EXPORT AssemblyJointCreateParams
    {
        bool prefillFrictionRadius = true;  ///< 将识别到的销孔半径自动预填入运动副摩擦圆等效半径（默认不开启摩擦开关）
        bool enableJointFriction = false;   ///< 是否默认直接开启运动副库仑摩擦
        double staticFriction = 0.15;       ///< 默认静摩擦系数
        double dynamicFriction = 0.10;      ///< 默认动摩擦系数
    };

    /**
     * @brief 基于三维 B-Rep 装配拓扑与解析曲面配合关系的智能运动副识别与构建引擎
     *
     * 纯中性几何引擎接口实现（零外部 CAD 内核头文件耦合），同时支持桌面交互视口与无界面 Python 批处理。
     */
    class MX_EXT_MOTION_EXPORT MotionAssemblyJointBuilder
    {
    public:
        /**
         * @brief 扫描当前模型各运动体之间的解析几何曲面（圆柱/圆锥/圆环/球面/平面）配合关系，推导候选运动副列表
         */
        static bool discoverAssemblyJoints(ModelData::mModelData* model,
                                           const AssemblyJointSearchOptions& options,
                                           std::vector<AssemblyJointCandidate>& outCandidates,
                                           QString* outSummary = nullptr,
                                           QString* outError = nullptr);

        /**
         * @brief 按勾选的候选列表批量创建运动副、写入模型树与扩展文档，并刷新三维视口运动副符号
         */
        static int createAssemblyJoints(ModelData::mModelData* model,
                                        const std::vector<AssemblyJointCandidate>& candidates,
                                        const AssemblyJointCreateParams& params = {},
                                        std::vector<int>* outCreatedIds = nullptr,
                                        QString* outError = nullptr);

        /**
         * @brief 一键撤销指定批次自动生成的运动副（满足 CAE-UI-08 批量写回可撤销要求）
         */
        static int undoCreatedJoints(ModelData::mModelData* model,
                                     const std::vector<int>& createdJointIds);

        /**
         * @brief 获取运动副类型简短中文显示名
         */
        static QString jointTypeDisplayName(MxFunctions::JointType type);
    };
} // namespace MxMotionExt
