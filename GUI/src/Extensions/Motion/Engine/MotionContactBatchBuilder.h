#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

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
     * @brief 批量接触工程材料配对预设
     */
    enum class ContactMaterialPresetId : int
    {
        SteelDry = 0,        ///< 钢-钢干摩擦
        SteelLubricated = 1, ///< 钢-钢润滑
        AluminumAlloy = 2,   ///< 铝合金
        RubberBuffer = 3,    ///< 橡胶缓冲
        Custom = 4           ///< 自定义
    };

    /**
     * @brief 一键批量多体接触统一物理参数（单位：N/mm, N·s/mm, mm）
     */
    struct MX_EXT_MOTION_EXPORT ContactBatchParams
    {
        ContactMaterialPresetId presetId = ContactMaterialPresetId::SteelDry;
        double stiffness = 100000.0;     ///< 接触法向刚度 (N/mm)
        double materialDamping = 5.0;    ///< 接触阻尼系数 (N·s/mm)
        double restitution = 0.55;       ///< 恢复系数 [0, 1]
        double forceExponent = 1.5;      ///< 非线性接触力指数
        double penetrationDepth = 0.1;   ///< 阻尼过渡穿透深度 (mm)
        bool frictionEnabled = true;     ///< 启用库仑摩擦
        double staticFriction = 0.30;    ///< 静摩擦系数
        double dynamicFriction = 0.22;   ///< 动摩擦系数
        bool useConvexHull = false;      ///< false=精确三角网格（兼容凹槽/孔面/平板），true=凸包
    };

    /**
     * @brief 自动近邻搜寻得到的候选接触体对
     */
    struct MX_EXT_MOTION_EXPORT ContactBatchCandidatePair
    {
        int actionBodyId = -1;
        int baseBodyId = -1;
        QString actionBodyName;
        QString baseBodyName;
        double minGapMm = 0.0;
        double aabbGapMm = 0.0;
        QVector3D witnessActionWorld{0.0f, 0.0f, 0.0f};
        QVector3D witnessBaseWorld{0.0f, 0.0f, 0.0f};
        bool actionIsFixed = false;
        bool baseIsFixed = false;
        bool directlyJointed = false;
        bool alreadyExists = false;
        bool checked = true;
    };

    /**
     * @brief 批量多体接触近邻搜寻配置
     */
    struct MX_EXT_MOTION_EXPORT ContactBatchSearchOptions
    {
        std::vector<int> selectedBodyIds; ///< 为空时搜寻全部运动体；非空时按所选运动体过滤
        bool selectedAgainstAll = false;  ///< true: 所选体与其余所有体配对；false: 仅在所选体内部配对
        double gapThresholdMm = 5.0;      ///< 候选接触表面间隙阈值 (mm)
        bool skipFixedFixedPairs = true;  ///< 自动跳过两个均为固定体的无效配对
        bool skipJointConnectedPairs = false; ///< 是否跳过已直接建立运动副的两体
        bool excludeExistingPairs = false;    ///< true: 从列表剔除已存在接触对；false: 保留但默认不勾选
    };

    /**
     * @brief 一键批量多体接触搜寻与构建引擎（纯中性几何接口，零外部 CAD 内核头文件依赖）
     */
    class MX_EXT_MOTION_EXPORT MotionContactBatchBuilder
    {
    public:
        static QString presetDisplayName(ContactMaterialPresetId preset);
        static ContactBatchParams presetParameters(ContactMaterialPresetId preset);
        static double dampingFromRestitution(double stiffnessNPerMm, double effectiveMassKg, double restitution);

        /**
         * @brief 基于中性几何包围盒粗筛 + 曲面网格/曲面投影精确窄相搜索间隙阈值内的全部候选接触对
         */
        static bool discoverCandidatePairs(ModelData::mModelData* model,
                                           const ContactBatchSearchOptions& options,
                                           std::vector<ContactBatchCandidatePair>& outPairs,
                                           QString* outError = nullptr);

        /**
         * @brief 将所有勾选的候选接触对一键批量写入多体接触管理器与扩展文档，并触发界面树刷新
         */
        static int createBatchContacts(ModelData::mModelData* model,
                                       const std::vector<ContactBatchCandidatePair>& pairs,
                                       const ContactBatchParams& params,
                                       std::vector<int>* outCreatedIds = nullptr,
                                       QString* outError = nullptr);
    };
} // namespace MxMotionExt
