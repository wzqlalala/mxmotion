#pragma once
#pragma execution_character_set("utf-8")

#include "MxPluginSdk/MxWorkbenchPluginSdk.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QVector3D>

namespace MxDrivetrainPlugin
{
    // 传动专用模块树节点类型号段（严格限定在 31000 .. 31999 区间）
    inline constexpr int kTreeFolderDrivetrain = 31000;
    inline constexpr int kTreeItemGearSet      = 31101;
    inline constexpr int kTreeItemBeltChain    = 31201;
    inline constexpr int kTreeItemBearing      = 31301;

    enum class DrivetrainEntityKind : int
    {
        GearSet   = 0, // 齿轮传动副与行星轮系
        BeltChain = 1, // 同步带与滚子链柔性传动
        Bearing   = 2  // 滚动轴承五自由度支承
    };

    struct DrivetrainEntity
    {
        int id = -1;
        DrivetrainEntityKind kind = DrivetrainEntityKind::GearSet;
        QString subType; // ParallelExternal / Helical / GearRack / Planetary / TimingBelt / RollerChain / DeepGrooveBall / TaperedRoller
        QString name;
        bool enabled = true;

        int actionBodyId  = -1;
        int baseBodyId    = -1;
        int carrierBodyId = -1;

        QVector3D mountOrigin{0.0f, 0.0f, 0.0f};
        QVector3D axisDir{0.0f, 0.0f, 1.0f};

        // 专项物理参数字典（后续传动组扩展修形、时变啮合刚度谱或轴承滚道几何时直接在此追加键值即可向后兼容）
        QJsonObject params;

        int treeType() const noexcept
        {
            switch (kind)
            {
            case DrivetrainEntityKind::GearSet:   return kTreeItemGearSet;
            case DrivetrainEntityKind::BeltChain: return kTreeItemBeltChain;
            case DrivetrainEntityKind::Bearing:   return kTreeItemBearing;
            }
            return kTreeItemGearSet;
        }
    };

    struct DrivetrainModelSnapshot
    {
        int nextId = 1;
        QVector<DrivetrainEntity> entities;
    };

    // =========================================================================
    // 传动模块按模型隔离的数据仓库与持久化参与者（.motion.json + .mxcae 双通道）
    // =========================================================================
    class DrivetrainModelStore final : public MxPluginSdk::IMxPluginModelPersistence
    {
    public:
        DrivetrainModelStore() = default;
        ~DrivetrainModelStore() override = default;

        // --- IMxPluginModelPersistence ---
        QString participantId() const override { return QStringLiteral("MxExt.Drivetrain.Store.v1"); }
        QString jsonSectionKey() const override { return QStringLiteral("drivetrain"); }
        bool hasModelData(int modelId) const override;
        QJsonObject exportModelJson(int modelId) const override;
        void importModelJson(int modelId, const QJsonObject& json) override;
        void clearModel(int modelId) override;

        // --- 业务实体增删改查与快照 ---
        DrivetrainEntity buildDefaultEntity(int modelId,
                                            DrivetrainEntityKind kind,
                                            const QString& subType,
                                            const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const;

        const QVector<DrivetrainEntity>& entities(int modelId) const;
        const DrivetrainEntity* findEntity(int modelId, int entityId) const;
        int upsertEntity(int modelId, DrivetrainEntity entity);
        bool removeEntity(int modelId, int entityId);
        int cloneEntity(int modelId, int entityId);
        bool renameEntity(int modelId, int entityId, const QString& newName, QString* outError = nullptr);
        bool setEntityEnabled(int modelId, int entityId, bool enabled);

        QString makeUniqueName(int modelId, const QString& baseName, int ignoreEntityId = -1) const;
        QString computeValidationWarning(const DrivetrainEntity& entity,
                                         const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const;
        QString formatTreeBadge(const DrivetrainEntity& entity) const;
        static QString iconPathForEntity(const DrivetrainEntity& entity);

        DrivetrainModelSnapshot captureSnapshot(int modelId) const;
        void restoreSnapshot(int modelId, const DrivetrainModelSnapshot& snapshot);

    private:
        struct ModelBucket
        {
            int nextId = 1;
            QVector<DrivetrainEntity> entities;
        };
        QHash<int, ModelBucket> m_buckets;
    };
} // namespace MxDrivetrainPlugin
