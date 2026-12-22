#include "Data/DrivetrainModelStore.h"

#include <QJsonArray>
#include <cmath>

namespace MxDrivetrainPlugin
{
    namespace
    {
        QJsonObject vec3ToJson(const QVector3D& v)
        {
            return QJsonObject{
                {QStringLiteral("x"), static_cast<double>(v.x())},
                {QStringLiteral("y"), static_cast<double>(v.y())},
                {QStringLiteral("z"), static_cast<double>(v.z())}
            };
        }

        QVector3D vec3FromJson(const QJsonValue& val, const QVector3D& fallback)
        {
            if (!val.isObject())
                return fallback;
            const QJsonObject o = val.toObject();
            return QVector3D(
                static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
        }

        QJsonObject entityToJson(const DrivetrainEntity& e)
        {
            return QJsonObject{
                {QStringLiteral("id"),            e.id},
                {QStringLiteral("kind"),          static_cast<int>(e.kind)},
                {QStringLiteral("subType"),       e.subType},
                {QStringLiteral("name"),          e.name},
                {QStringLiteral("enabled"),       e.enabled},
                {QStringLiteral("actionBodyId"),  e.actionBodyId},
                {QStringLiteral("baseBodyId"),    e.baseBodyId},
                {QStringLiteral("carrierBodyId"), e.carrierBodyId},
                {QStringLiteral("mountOrigin"),   vec3ToJson(e.mountOrigin)},
                {QStringLiteral("axisDir"),       vec3ToJson(e.axisDir)},
                {QStringLiteral("params"),        e.params}
            };
        }

        DrivetrainEntity entityFromJson(const QJsonObject& o)
        {
            DrivetrainEntity e;
            e.id            = o.value(QStringLiteral("id")).toInt(-1);
            const int kRaw  = o.value(QStringLiteral("kind")).toInt(0);
            e.kind          = (kRaw == 1) ? DrivetrainEntityKind::BeltChain
                            : (kRaw == 2) ? DrivetrainEntityKind::Bearing
                                          : DrivetrainEntityKind::GearSet;
            e.subType       = o.value(QStringLiteral("subType")).toString();
            e.name          = o.value(QStringLiteral("name")).toString();
            e.enabled       = o.value(QStringLiteral("enabled")).toBool(true);
            e.actionBodyId  = o.value(QStringLiteral("actionBodyId")).toInt(-1);
            e.baseBodyId    = o.value(QStringLiteral("baseBodyId")).toInt(-1);
            e.carrierBodyId = o.value(QStringLiteral("carrierBodyId")).toInt(-1);
            e.mountOrigin   = vec3FromJson(o.value(QStringLiteral("mountOrigin")), QVector3D(0, 0, 0));
            e.axisDir       = vec3FromJson(o.value(QStringLiteral("axisDir")), QVector3D(0, 0, 1));
            e.params        = o.value(QStringLiteral("params")).toObject();
            return e;
        }
    } // namespace

    bool DrivetrainModelStore::hasModelData(int modelId) const
    {
        auto it = m_buckets.constFind(modelId);
        return it != m_buckets.cend() && !it->entities.isEmpty();
    }

    QJsonObject DrivetrainModelStore::exportModelJson(int modelId) const
    {
        auto it = m_buckets.constFind(modelId);
        if (it == m_buckets.cend() || it->entities.isEmpty())
            return QJsonObject();

        QJsonArray arr;
        for (const auto& e : it->entities)
            arr.append(entityToJson(e));

        return QJsonObject{
            {QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("nextId"),        it->nextId},
            {QStringLiteral("entities"),      arr}
        };
    }

    void DrivetrainModelStore::importModelJson(int modelId, const QJsonObject& json)
    {
        ModelBucket bucket;
        bucket.nextId = std::max(1, json.value(QStringLiteral("nextId")).toInt(1));
        const QJsonArray arr = json.value(QStringLiteral("entities")).toArray();
        for (const auto& v : arr)
        {
            if (!v.isObject())
                continue;
            DrivetrainEntity e = entityFromJson(v.toObject());
            if (e.id <= 0)
                e.id = bucket.nextId++;
            else
                bucket.nextId = std::max(bucket.nextId, e.id + 1);
            bucket.entities.push_back(std::move(e));
        }
        if (bucket.entities.isEmpty())
            m_buckets.remove(modelId);
        else
            m_buckets.insert(modelId, std::move(bucket));
    }

    void DrivetrainModelStore::clearModel(int modelId)
    {
        m_buckets.remove(modelId);
    }

    DrivetrainEntity DrivetrainModelStore::buildDefaultEntity(
        int modelId,
        DrivetrainEntityKind kind,
        const QString& subType,
        const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const
    {
        DrivetrainEntity e;
        e.kind = kind;

        int firstMov = -1;
        int secondBody = -1;
        int fixedOrThird = -1;
        for (const auto& b : hostBodies)
        {
            if (!b.isFixed && firstMov < 0)
                firstMov = b.bodyId;
            else if (!b.isFixed && secondBody < 0)
                secondBody = b.bodyId;
            else if (fixedOrThird < 0)
                fixedOrThird = b.bodyId;
        }
        if (secondBody < 0)
            secondBody = fixedOrThird;

        e.actionBodyId  = firstMov;
        e.baseBodyId    = secondBody;
        e.carrierBodyId = fixedOrThird;

        if (kind == DrivetrainEntityKind::GearSet)
        {
            e.subType = subType.isEmpty() ? QStringLiteral("ParallelExternal") : subType;
            const QString prefix = (e.subType == QLatin1String("GearRack"))
                ? QStringLiteral("齿轮齿条副")
                : (e.subType == QLatin1String("Planetary")
                    ? QStringLiteral("行星轮系")
                    : QStringLiteral("齿轮传动副"));
            e.name = makeUniqueName(modelId, prefix);
            e.params = QJsonObject{
                {QStringLiteral("normalModuleMm"),    2.0},
                {QStringLiteral("pinionTeeth"),       20},
                {QStringLiteral("wheelTeeth"),        50},
                {QStringLiteral("ringTeeth"),         72},
                {QStringLiteral("pressureAngleDeg"),  20.0},
                {QStringLiteral("helixAngleDeg"),     (e.subType == QLatin1String("Helical")) ? 15.0 : 0.0},
                {QStringLiteral("faceWidthMm"),       18.0},
                {QStringLiteral("meshStiffnessNmm"),  185000.0},
                {QStringLiteral("meshDampingNsmm"),   12.0},
                {QStringLiteral("backlashMm"),        0.04}
            };
        }
        else if (kind == DrivetrainEntityKind::BeltChain)
        {
            e.subType = subType.isEmpty() ? QStringLiteral("TimingBelt") : subType;
            const QString prefix = (e.subType == QLatin1String("RollerChain"))
                ? QStringLiteral("滚子链传动")
                : QStringLiteral("同步带传动");
            e.name = makeUniqueName(modelId, prefix);
            e.params = QJsonObject{
                {QStringLiteral("pitchMm"),           8.0},
                {QStringLiteral("driverTeeth"),       24},
                {QStringLiteral("drivenTeeth"),       48},
                {QStringLiteral("spanStiffnessNmm"),  4200.0},
                {QStringLiteral("spanDampingNsmm"),   3.5},
                {QStringLiteral("preloadForceN"),     180.0}
            };
        }
        else
        {
            e.subType = subType.isEmpty() ? QStringLiteral("DeepGrooveBall") : subType;
            e.name = makeUniqueName(modelId, QStringLiteral("滚动轴承支承"));
            e.params = QJsonObject{
                {QStringLiteral("radialStiffnessNmm"),  240000.0},
                {QStringLiteral("axialStiffnessNmm"),   85000.0},
                {QStringLiteral("tiltStiffnessNmDeg"),  16000.0},
                {QStringLiteral("radialClearanceMm"),   0.015},
                {QStringLiteral("axialPreloadMm"),      0.0},
                {QStringLiteral("viscousDampingNsmm"),  8.0}
            };
        }
        return e;
    }

    const QVector<DrivetrainEntity>& DrivetrainModelStore::entities(int modelId) const
    {
        static const QVector<DrivetrainEntity> kEmpty;
        auto it = m_buckets.constFind(modelId);
        return (it != m_buckets.cend()) ? it->entities : kEmpty;
    }

    const DrivetrainEntity* DrivetrainModelStore::findEntity(int modelId, int entityId) const
    {
        auto it = m_buckets.constFind(modelId);
        if (it == m_buckets.cend())
            return nullptr;
        for (const auto& e : it->entities)
        {
            if (e.id == entityId)
                return &e;
        }
        return nullptr;
    }

    int DrivetrainModelStore::upsertEntity(int modelId, DrivetrainEntity entity)
    {
        auto& bucket = m_buckets[modelId];
        if (entity.id <= 0)
            entity.id = bucket.nextId++;
        else
            bucket.nextId = std::max(bucket.nextId, entity.id + 1);

        if (entity.name.trimmed().isEmpty())
            entity.name = makeUniqueName(modelId, QStringLiteral("传动单元"), entity.id);

        for (int i = 0; i < bucket.entities.size(); ++i)
        {
            if (bucket.entities[i].id == entity.id)
            {
                bucket.entities[i] = std::move(entity);
                return bucket.entities[i].id;
            }
        }
        const int assignedId = entity.id;
        bucket.entities.push_back(std::move(entity));
        return assignedId;
    }

    bool DrivetrainModelStore::removeEntity(int modelId, int entityId)
    {
        auto it = m_buckets.find(modelId);
        if (it == m_buckets.end())
            return false;
        for (int i = 0; i < it->entities.size(); ++i)
        {
            if (it->entities[i].id == entityId)
            {
                it->entities.removeAt(i);
                if (it->entities.isEmpty())
                    m_buckets.erase(it);
                return true;
            }
        }
        return false;
    }

    int DrivetrainModelStore::cloneEntity(int modelId, int entityId)
    {
        const DrivetrainEntity* src = findEntity(modelId, entityId);
        if (!src)
            return -1;
        DrivetrainEntity copy = *src;
        copy.id   = -1;
        copy.name = makeUniqueName(modelId, src->name + QStringLiteral("_副本"));
        return upsertEntity(modelId, std::move(copy));
    }

    bool DrivetrainModelStore::renameEntity(int modelId, int entityId, const QString& newName, QString* outError)
    {
        const QString clean = newName.trimmed();
        if (clean.isEmpty())
        {
            if (outError) *outError = QStringLiteral("名称不能为空");
            return false;
        }
        auto it = m_buckets.find(modelId);
        if (it == m_buckets.end())
            return false;
        for (const auto& existing : it->entities)
        {
            if (existing.id != entityId && existing.name.compare(clean, Qt::CaseInsensitive) == 0)
            {
                if (outError) *outError = QStringLiteral("已存在同名传动对象：%1").arg(clean);
                return false;
            }
        }
        for (auto& target : it->entities)
        {
            if (target.id == entityId)
            {
                target.name = clean;
                return true;
            }
        }
        return false;
    }

    bool DrivetrainModelStore::setEntityEnabled(int modelId, int entityId, bool enabled)
    {
        auto it = m_buckets.find(modelId);
        if (it == m_buckets.end())
            return false;
        for (auto& target : it->entities)
        {
            if (target.id == entityId)
            {
                target.enabled = enabled;
                return true;
            }
        }
        return false;
    }

    QString DrivetrainModelStore::makeUniqueName(int modelId, const QString& baseName, int ignoreEntityId) const
    {
        const QString stem = baseName.trimmed().isEmpty() ? QStringLiteral("传动单元") : baseName.trimmed();
        auto exists = [&](const QString& cand) -> bool {
            for (const auto& e : entities(modelId))
            {
                if (e.id != ignoreEntityId && e.name.compare(cand, Qt::CaseInsensitive) == 0)
                    return true;
            }
            return false;
        };
        int seq = 1;
        QString cand = QStringLiteral("%1_%2").arg(stem).arg(seq);
        if (!exists(stem) && stem.contains(QLatin1Char('_')))
            return stem;
        while (exists(cand))
            cand = QStringLiteral("%1_%2").arg(stem).arg(++seq);
        return cand;
    }

    QString DrivetrainModelStore::computeValidationWarning(
        const DrivetrainEntity& entity,
        const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const
    {
        if (!entity.enabled)
            return QString();

        auto hasBody = [&](int bid) -> bool {
            if (bid < 0) return false;
            for (const auto& b : hostBodies)
                if (b.bodyId == bid) return true;
            return false;
        };

        if (!hasBody(entity.actionBodyId))
            return QStringLiteral("尚未关联有效的主动端运动体");
        if (entity.baseBodyId >= 0 && !hasBody(entity.baseBodyId))
            return QStringLiteral("关联的从动或支承运动体不存在");
        if (entity.actionBodyId >= 0 && entity.actionBodyId == entity.baseBodyId)
            return QStringLiteral("主动端与从动端不能指向同一运动体");
        return QString();
    }

    QString DrivetrainModelStore::formatTreeBadge(const DrivetrainEntity& entity) const
    {
        if (entity.kind == DrivetrainEntityKind::GearSet)
        {
            const int z1 = std::max(1, entity.params.value(QStringLiteral("pinionTeeth")).toInt(20));
            const int z2 = std::max(1, entity.params.value(QStringLiteral("wheelTeeth")).toInt(50));
            if (entity.subType == QLatin1String("Planetary"))
            {
                const int zr = std::max(z1 + 2, entity.params.value(QStringLiteral("ringTeeth")).toInt(72));
                const double ratio = 1.0 + static_cast<double>(zr) / static_cast<double>(z1);
                return QStringLiteral("i=%1").arg(ratio, 0, 'f', 2);
            }
            if (entity.subType == QLatin1String("GearRack"))
            {
                const double m = std::max(0.1, entity.params.value(QStringLiteral("normalModuleMm")).toDouble(2.0));
                return QStringLiteral("m=%1").arg(m, 0, 'g', 3);
            }
            const double ratio = static_cast<double>(z2) / static_cast<double>(z1);
            return QStringLiteral("i=%1").arg(ratio, 0, 'f', 2);
        }
        if (entity.kind == DrivetrainEntityKind::BeltChain)
        {
            const int z1 = std::max(1, entity.params.value(QStringLiteral("driverTeeth")).toInt(24));
            const int z2 = std::max(1, entity.params.value(QStringLiteral("drivenTeeth")).toInt(48));
            const double ratio = static_cast<double>(z2) / static_cast<double>(z1);
            return QStringLiteral("i=%1").arg(ratio, 0, 'f', 2);
        }
        const double kr = entity.params.value(QStringLiteral("radialStiffnessNmm")).toDouble(240000.0);
        return QStringLiteral("Kr=%1").arg(kr, 0, 'g', 3);
    }

    QString DrivetrainModelStore::iconPathForEntity(const DrivetrainEntity& entity)
    {
        if (entity.kind == DrivetrainEntityKind::GearSet)
        {
            if (entity.subType == QLatin1String("GearRack"))
                return QStringLiteral("Motion/coupling_gearRack.svg");
            if (entity.subType == QLatin1String("Planetary"))
                return QStringLiteral("Motion/GearPair.png");
            return QStringLiteral("Motion/coupling_gear.svg");
        }
        if (entity.kind == DrivetrainEntityKind::BeltChain)
        {
            return (entity.subType == QLatin1String("RollerChain"))
                ? QStringLiteral("Motion/concurrent.png")
                : QStringLiteral("Motion/coupling_cable.svg");
        }
        return QStringLiteral("Motion/axletree.png");
    }

    DrivetrainModelSnapshot DrivetrainModelStore::captureSnapshot(int modelId) const
    {
        DrivetrainModelSnapshot snap;
        auto it = m_buckets.constFind(modelId);
        if (it != m_buckets.cend())
        {
            snap.nextId   = it->nextId;
            snap.entities = it->entities;
        }
        return snap;
    }

    void DrivetrainModelStore::restoreSnapshot(int modelId, const DrivetrainModelSnapshot& snapshot)
    {
        if (snapshot.entities.isEmpty())
        {
            m_buckets.remove(modelId);
            return;
        }
        ModelBucket b;
        b.nextId   = std::max(1, snapshot.nextId);
        b.entities = snapshot.entities;
        m_buckets.insert(modelId, std::move(b));
    }
} // namespace MxDrivetrainPlugin
