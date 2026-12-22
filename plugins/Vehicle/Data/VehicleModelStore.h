#pragma once
#pragma execution_character_set("utf-8")

#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "MxPluginSdk/MxModelSurfaceSdk.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QVector3D>

namespace MxVehiclePlugin
{
    // 车辆动力学专用模块树节点类型号段（严格限定在 32000 .. 32999 区间）
    inline constexpr int kTreeFolderVehicle    = 32000;
    inline constexpr int kTreeItemSuspension   = 32101;
    inline constexpr int kTreeItemTireModel    = 32201;
    inline constexpr int kTreeItemRoadProfile  = 32301;
    inline constexpr int kTreeItemManeuverCase = 32401;

    enum class VehicleEntityKind : int
    {
        Suspension   = 0, // 悬架与转向子系统
        TireModel    = 1, // 简化或联合滑移轮胎，参数与实测曲线内嵌
        RoadProfile  = 2, // 解析道面、纵向路谱或矩形高程网格
        ManeuverCase = 3  // 悬架台架 K 与 C 及整车操稳平顺工况
    };

    struct VehicleEntity
    {
        int id = -1;
        VehicleEntityKind kind = VehicleEntityKind::Suspension;
        QString subType;
        QString name;
        bool enabled = true;
        bool visible = true;

        bool hasViewportSymbol() const noexcept
        {
            return kind == VehicleEntityKind::TireModel || kind == VehicleEntityKind::RoadProfile;
        }

        int primaryBodyId   = -1; // 转向节 / 轮毂刚体 / 车身主刚体
        int secondaryBodyId = -1; // 副车架 / 车身端支承刚体
        int auxBodyId       = -1; // 转向横拉杆或对侧轮毂刚体

        QVector3D hardpointOrigin{0.0f, 0.0f, 0.0f};
        QVector3D axisDir{0.0f, 1.0f, 0.0f};
        QString externalFilePath; // 外部文件来源，旧记录兼容保留

        // 车辆团队后续扩展悬架硬点表、轮胎魔术公式系数或路面功率谱参数时直接在此追加键值
        QJsonObject params;

        int treeType() const noexcept
        {
            switch (kind)
            {
            case VehicleEntityKind::Suspension:   return kTreeItemSuspension;
            case VehicleEntityKind::TireModel:    return kTreeItemTireModel;
            case VehicleEntityKind::RoadProfile:  return kTreeItemRoadProfile;
            case VehicleEntityKind::ManeuverCase: return kTreeItemManeuverCase;
            }
            return kTreeItemSuspension;
        }
    };

    struct VehicleModelSnapshot
    {
        int nextId = 1;
        QVector<VehicleEntity> entities;
    };

    // =========================================================================
    // 车辆模块按模型隔离的数据仓库与持久化参与者（.motion.json + .mxcae 双通道）
    // =========================================================================
    class VehicleModelStore final : public MxPluginSdk::IMxPluginModelPersistence,
                                    public MxPluginSdk::IMxModelDisplayPersistence
    {
    public:
        VehicleModelStore() = default;
        ~VehicleModelStore() override = default;

        // --- IMxPluginModelPersistence ---
        QString participantId() const override { return QStringLiteral("MxExt.Vehicle.Store.v1"); }
        QString jsonSectionKey() const override { return QStringLiteral("vehicle"); }
        QString displayRootKey() const override { return QStringLiteral("motionVehicleDisplay"); }
        bool hasModelData(int modelId) const override;
        QJsonObject exportModelJson(int modelId) const override;
        void importModelJson(int modelId, const QJsonObject& json) override;
        void clearModel(int modelId) override;
        std::function<void(int)> refreshDisplay;

        // --- 业务实体增删改查与快照 ---
        VehicleEntity buildDefaultEntity(int modelId,
                                         VehicleEntityKind kind,
                                         const QString& subType,
                                         const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const;

        const QVector<VehicleEntity>& entities(int modelId) const;
        const VehicleEntity* findEntity(int modelId, int entityId) const;
        int upsertEntity(int modelId, VehicleEntity entity);
        bool removeEntity(int modelId, int entityId);
        int cloneEntity(int modelId, int entityId);
        bool renameEntity(int modelId, int entityId, const QString& newName, QString* outError = nullptr);
        bool setEntityEnabled(int modelId, int entityId, bool enabled);

        QString makeUniqueName(int modelId, const QString& baseName, int ignoreEntityId = -1) const;
        QString computeValidationWarning(const VehicleEntity& entity,
                                         const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const;
        QString formatTreeBadge(const VehicleEntity& entity) const;
        static QString iconPathForEntity(const VehicleEntity& entity);

        VehicleModelSnapshot captureSnapshot(int modelId) const;
        void restoreSnapshot(int modelId, const VehicleModelSnapshot& snapshot);

    private:
        struct ModelBucket
        {
            int nextId = 1;
            QVector<VehicleEntity> entities;
        };
        QHash<int, ModelBucket> m_buckets;
    };
} // namespace MxVehiclePlugin
