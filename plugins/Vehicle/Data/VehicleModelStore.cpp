#include "Physics/TireDynamics.h"
#include "Data/VehicleModelStore.h"

#include <QJsonArray>

namespace MxVehiclePlugin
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

        QJsonObject entityToJson(const VehicleEntity& e)
        {
            return QJsonObject{
                {QStringLiteral("id"),               e.id},
                {QStringLiteral("kind"),             static_cast<int>(e.kind)},
                {QStringLiteral("subType"),          e.subType},
                {QStringLiteral("name"),             e.name},
                {QStringLiteral("enabled"),          e.enabled},
                {QStringLiteral("primaryBodyId"),    e.primaryBodyId},
                {QStringLiteral("secondaryBodyId"),  e.secondaryBodyId},
                {QStringLiteral("auxBodyId"),        e.auxBodyId},
                {QStringLiteral("hardpointOrigin"),  vec3ToJson(e.hardpointOrigin)},
                {QStringLiteral("axisDir"),          vec3ToJson(e.axisDir)},
                {QStringLiteral("externalFilePath"), e.externalFilePath},
                {QStringLiteral("params"),           e.params}
            };
        }

        VehicleEntity entityFromJson(const QJsonObject& o)
        {
            VehicleEntity e;
            e.id = o.value(QStringLiteral("id")).toInt(-1);
            const int kRaw = o.value(QStringLiteral("kind")).toInt(0);
            if (kRaw == 1)      e.kind = VehicleEntityKind::TireModel;
            else if (kRaw == 2) e.kind = VehicleEntityKind::RoadProfile;
            else if (kRaw == 3) e.kind = VehicleEntityKind::ManeuverCase;
            else                e.kind = VehicleEntityKind::Suspension;

            e.subType          = o.value(QStringLiteral("subType")).toString();
            e.name             = o.value(QStringLiteral("name")).toString();
            e.enabled          = o.value(QStringLiteral("enabled")).toBool(true);
            e.primaryBodyId    = o.value(QStringLiteral("primaryBodyId")).toInt(-1);
            e.secondaryBodyId  = o.value(QStringLiteral("secondaryBodyId")).toInt(-1);
            e.auxBodyId        = o.value(QStringLiteral("auxBodyId")).toInt(-1);
            e.hardpointOrigin  = vec3FromJson(o.value(QStringLiteral("hardpointOrigin")), QVector3D(0, 0, 0));
            e.axisDir          = vec3FromJson(o.value(QStringLiteral("axisDir")), QVector3D(0, 1, 0));
            e.externalFilePath = o.value(QStringLiteral("externalFilePath")).toString();
            e.params           = o.value(QStringLiteral("params")).toObject();
            return e;
        }
    } // namespace

    bool VehicleModelStore::hasModelData(int modelId) const
    {
        auto it = m_buckets.constFind(modelId);
        return it != m_buckets.cend() && !it->entities.isEmpty();
    }

    QJsonObject VehicleModelStore::exportModelJson(int modelId) const
    {
        auto it = m_buckets.constFind(modelId);
        if (it == m_buckets.cend() || it->entities.isEmpty())
            return QJsonObject();

        QJsonArray arr;
        QJsonObject display;
        bool active=false;
        for (const auto& e : it->entities) {
            if (e.hasViewportSymbol() && !e.visible)
                display.insert(QString::number(e.id), false);
            if (e.kind==VehicleEntityKind::TireModel && e.enabled && e.params.value("attachToBody").toBool()) active=true;
            arr.append(entityToJson(e));
        }

        QJsonObject section{
            {QStringLiteral("schemaVersion"), 2},
            {QStringLiteral("requiresBodyLoads"), active},
            {QStringLiteral("nextId"),        it->nextId},
            {QStringLiteral("entities"),      arr}
        };
        // 显示状态独立于实体物理输入，默认可见的工程沿用原格式。
        if (!display.isEmpty()) section.insert(QStringLiteral("display"), display);
        return section;
    }

    void VehicleModelStore::importModelJson(int modelId, const QJsonObject& json)
    {
        ModelBucket bucket;
        bucket.nextId = std::max(1, json.value(QStringLiteral("nextId")).toInt(1));
        const QJsonArray arr = json.value(QStringLiteral("entities")).toArray();
        const auto display = json.value(QStringLiteral("display")).toObject();
        for (const auto& v : arr)
        {
            if (!v.isObject())
                continue;
            VehicleEntity e = entityFromJson(v.toObject());
            if (e.id <= 0)
                e.id = bucket.nextId++;
            else
                bucket.nextId = std::max(bucket.nextId, e.id + 1);
            e.visible = display.value(QString::number(e.id)).toBool(true);
            bucket.entities.push_back(std::move(e));
        }
        if (bucket.entities.isEmpty())
            m_buckets.remove(modelId);
        else
            m_buckets.insert(modelId, std::move(bucket));
        if (refreshDisplay) refreshDisplay(modelId);
    }

    void VehicleModelStore::clearModel(int modelId)
    {
        m_buckets.remove(modelId);
        if (refreshDisplay) refreshDisplay(modelId);
    }

    VehicleEntity VehicleModelStore::buildDefaultEntity(
        int modelId,
        VehicleEntityKind kind,
        const QString& subType,
        const QVector<MxPluginSdk::MotionBodySummary>& hostBodies) const
    {
        VehicleEntity e;
        e.kind = kind;

        int firstMov = -1;
        int secondBody = -1;
        for (const auto& b : hostBodies)
        {
            if (!b.isFixed && firstMov < 0)
                firstMov = b.bodyId;
            else if (secondBody < 0)
                secondBody = b.bodyId;
        }
        e.primaryBodyId   = firstMov;
        e.secondaryBodyId = secondBody;

        if (kind == VehicleEntityKind::Suspension)
        {
            e.subType = subType.isEmpty() ? QStringLiteral("DoubleWishbone") : subType;
            const QString prefix = (e.subType == QLatin1String("RackPinionSteering"))
                ? QStringLiteral("齿轮齿条转向系")
                : QStringLiteral("悬架子系统");
            e.name = makeUniqueName(modelId, prefix);
            e.params = QJsonObject{
                {QStringLiteral("trackWidthMm"),       1580.0},
                {QStringLiteral("springStiffnessNmm"), 38.0},
                {QStringLiteral("damperRateNsmm"),     2.6},
                {QStringLiteral("antiRollStiffNmDeg"), 820.0},
                {QStringLiteral("staticToeDeg"),       0.15},
                {QStringLiteral("staticCamberDeg"),    -0.8}
            };
        }
        else if (kind == VehicleEntityKind::TireModel)
        {
            e.subType=subType=="Combined"?"Combined":"Linear";
            e.name=makeUniqueName(modelId,"轮胎模型");
            e.axisDir=QVector3D(0,1,0);
            e.hardpointOrigin=QVector3D(0,0,315);
            e.secondaryBodyId=-1;
            e.params=defaultTireParameters(e.subType=="Combined");
            e.params["attachToBody"]=false;
            e.params["roadId"]=0;
            e.params["steeringAxis"]=QJsonArray{0.,0.,1.};
        }
        else if (kind == VehicleEntityKind::RoadProfile)
        {
            e.subType=subType.isEmpty()?"Plane":subType;
            e.name=makeUniqueName(modelId,"道面");
            e.axisDir=QVector3D(0,0,1);
            e.primaryBodyId=e.secondaryBodyId=-1;
            e.params=defaultRoadParameters();
        }
        else
        {
            e.subType = subType.isEmpty() ? QStringLiteral("KnCTestRig") : subType;
            const QString prefix = (e.subType == QLatin1String("KnCTestRig"))
                ? QStringLiteral("悬架台架试验")
                : QStringLiteral("整车操稳工况");
            e.name   = makeUniqueName(modelId, prefix);
            e.params = QJsonObject{
                {QStringLiteral("vehicleSpeedKmh"),   80.0},
                {QStringLiteral("wheelTravelAmpMm"),  60.0},
                {QStringLiteral("steerWheelAmpDeg"),  90.0},
                {QStringLiteral("durationSec"),       6.0},
                {QStringLiteral("sampleFreqHz"),      100.0}
            };
        }
        return e;
    }

    const QVector<VehicleEntity>& VehicleModelStore::entities(int modelId) const
    {
        static const QVector<VehicleEntity> kEmpty;
        auto it = m_buckets.constFind(modelId);
        return (it != m_buckets.cend()) ? it->entities : kEmpty;
    }

    const VehicleEntity* VehicleModelStore::findEntity(int modelId, int entityId) const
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

    int VehicleModelStore::upsertEntity(int modelId, VehicleEntity entity)
    {
        auto& bucket = m_buckets[modelId];
        if (entity.id <= 0)
            entity.id = bucket.nextId++;
        else
            bucket.nextId = std::max(bucket.nextId, entity.id + 1);

        if (entity.name.trimmed().isEmpty())
            entity.name = makeUniqueName(modelId, QStringLiteral("车辆单元"), entity.id);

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

    bool VehicleModelStore::removeEntity(int modelId, int entityId)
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

    int VehicleModelStore::cloneEntity(int modelId, int entityId)
    {
        const VehicleEntity* src = findEntity(modelId, entityId);
        if (!src)
            return -1;
        VehicleEntity copy = *src;
        copy.visible = true;
        copy.id   = -1;
        if (copy.kind==VehicleEntityKind::TireModel) copy.params["attachToBody"]=false;
        copy.name = makeUniqueName(modelId, src->name + QStringLiteral("_副本"));
        return upsertEntity(modelId, std::move(copy));
    }

    bool VehicleModelStore::renameEntity(int modelId, int entityId, const QString& newName, QString* outError)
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
                if (outError) *outError = QStringLiteral("已存在同名车辆对象：%1").arg(clean);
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

    bool VehicleModelStore::setEntityEnabled(int modelId, int entityId, bool enabled)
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

    QString VehicleModelStore::makeUniqueName(int modelId, const QString& baseName, int ignoreEntityId) const
    {
        const QString stem = baseName.trimmed().isEmpty() ? QStringLiteral("车辆单元") : baseName.trimmed();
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

    QString VehicleModelStore::computeValidationWarning(
        const VehicleEntity& entity,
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

        if (entity.kind==VehicleEntityKind::TireModel) {
            if (entity.subType!="Linear" && entity.subType!="Combined") return "旧轮胎参数尚未映射，未参与计算";
            if (!entity.params.value("attachToBody").toBool()) return {};
        }
        if (entity.kind == VehicleEntityKind::Suspension || entity.kind == VehicleEntityKind::TireModel)
        {
            if (!hasBody(entity.primaryBodyId))
                return QStringLiteral("尚未关联轮毂或转向节运动体");
            if (entity.primaryBodyId >= 0 && entity.primaryBodyId == entity.secondaryBodyId)
                return QStringLiteral("轮端刚体与车架支承端不能相同");
        }
        return QString();
    }

    QString VehicleModelStore::formatTreeBadge(const VehicleEntity& entity) const
    {
        if (entity.kind == VehicleEntityKind::Suspension)
        {
            const double k = entity.params.value(QStringLiteral("springStiffnessNmm")).toDouble(38.0);
            return QStringLiteral("K=%1").arg(k, 0, 'g', 3);
        }
        if (entity.kind == VehicleEntityKind::TireModel)
        {
            const double r = entity.params.value(QStringLiteral("unloadedRadiusMm")).toDouble(325.0);
            return QString("%1 · R%2").arg(entity.params.value("attachToBody").toBool()?"整机":"台架").arg(r,0,'f',0);
        }
        if (entity.kind == VehicleEntityKind::RoadProfile)
        {
            const double mu = entity.params.value(QStringLiteral("frictionMu")).toDouble(0.85);
            return QStringLiteral("μ=%1").arg(mu, 0, 'f', 2);
        }
        const double v = entity.params.value(QStringLiteral("vehicleSpeedKmh")).toDouble(80.0);
        return QStringLiteral("%1km/h").arg(v, 0, 'f', 0);
    }

    QString VehicleModelStore::iconPathForEntity(const VehicleEntity& entity)
    {
        switch (entity.kind)
        {
        case VehicleEntityKind::Suspension:
            return (entity.subType == QLatin1String("RackPinionSteering"))
                ? QStringLiteral("Motion/coupling_gearRack.svg")
                : QStringLiteral("Motion/suspension.png");
        case VehicleEntityKind::TireModel:
            return QStringLiteral("Motion/tyre.png");
        case VehicleEntityKind::RoadProfile:
            return QStringLiteral("Motion/pavement.png");
        case VehicleEntityKind::ManeuverCase:
            return QStringLiteral("Motion/solve.png");
        }
        return QStringLiteral("Motion/suspension.png");
    }

    VehicleModelSnapshot VehicleModelStore::captureSnapshot(int modelId) const
    {
        VehicleModelSnapshot snap;
        auto it = m_buckets.constFind(modelId);
        if (it != m_buckets.cend())
        {
            snap.nextId   = it->nextId;
            snap.entities = it->entities;
        }
        return snap;
    }

    void VehicleModelStore::restoreSnapshot(int modelId, const VehicleModelSnapshot& snapshot)
    {
        if (snapshot.entities.isEmpty())
        {
            clearModel(modelId);
            return;
        }
        ModelBucket b;
        b.nextId   = std::max(1, snapshot.nextId);
        b.entities = snapshot.entities;
        m_buckets.insert(modelId, std::move(b));
        if (refreshDisplay) refreshDisplay(modelId);
    }
} // namespace MxVehiclePlugin
