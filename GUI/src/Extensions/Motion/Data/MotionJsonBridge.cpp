#include "MotionJsonBridge.h"
#include "mIMotionJsonFile.h"
#include "mOMotionJsonFile.h"
#include "mMeshData.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"

#include "mMotionVectorForce.h"
#include "mMotionScalarForce.h"
#include "mMotionScalarTorque.h"
#include "mMotionThreePointForce.h"
#include "mMotionThreePointTorque.h"

#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace MxFunctions;
using namespace MechMotionData;

namespace MxMotionExt
{
    namespace
    {
        const QStringList kCoSimNames{"Mechatronics", "Simulink", "FMU", "Custom"};
        const QStringList kExportNames{"PortList", "Signal"};
        const QStringList kHydraulicNames{"ValveControl", "PumpControl", "Custom"};
        const QStringList kAlgorithmNames{"PPO", "SAC", "DDPG", "TD3", "A3C"};
        const QStringList kEnvironmentNames{"Motion", "Trajectory", "Force", "Hybrid"};

        int namedIndex(const QJsonValue& value, const QStringList& names)
        {
            if (value.isUndefined())
                return 0;
            const int i = names.indexOf(value.toString());
            return i >= 0 ? i : 0;
        }

        QVector<QPair<QString, QString>> readPortPairs(const QJsonValue& value)
        {
            QVector<QPair<QString, QString>> out;
            for (const auto& item : value.toArray()) {
                const auto p = item.toObject();
                out.append({p.value("portName").toString(), p.value("motionPort").toString()});
            }
            return out;
        }

        QJsonArray writePortPairs(const QVector<QPair<QString, QString>>& ports)
        {
            QJsonArray out;
            for (const auto& port : ports)
                out.append(QJsonObject{{"portName", port.first}, {"motionPort", port.second}});
            return out;
        }

        QVector<mMotionElectroExport::PortConfig> readExportPorts(const QJsonValue& value)
        {
            QVector<mMotionElectroExport::PortConfig> out;
            for (const auto& item : value.toArray()) {
                const auto p = item.toObject();
                out.append({p.value("portName").toString(), p.value("order").toInt(),
                            p.value("scale").toDouble(1.0), p.value("offset").toDouble(),
                            p.value("unit").toString()});
            }
            return out;
        }

        QJsonArray writeExportPorts(const QVector<mMotionElectroExport::PortConfig>& ports)
        {
            QJsonArray out;
            for (const auto& p : ports) {
                out.append(QJsonObject{{"portName", p.portName}, {"order", p.order},
                                       {"scale", p.scale}, {"offset", p.offset}, {"unit", p.unit}});
            }
            return out;
        }

        template<class T>
        QVector<T> readValues(const QJsonValue& value)
        {
            QVector<T> out;
            for (const auto& item : value.toArray()) {
                if constexpr (std::is_same_v<T, QString>)
                    out.append(item.toString());
                else
                    out.append(item.toInt());
            }
            return out;
        }

        template<class T>
        QJsonArray writeValues(const QVector<T>& value)
        {
            QJsonArray out;
            for (const auto& item : value)
                out.append(item);
            return out;
        }

        void loadExtraManagers(const QJsonObject& data, MotionModelRecord& rec)
        {
            for (const auto& item : data.value("electroImports").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionElectroImport>(id, row.value("name").toString());
                p->setCoSimType(CoSimType(namedIndex(row.value("coSimType"), kCoSimNames)));
                p->setPlatform(row.value("platform").toString());
                p->setModelFile(row.value("modelFile").toString());
                p->setHeaderFile(row.value("headerFile").toString());
                p->setInputPorts(readPortPairs(row.value("inputPorts")));
                p->setOutputPorts(readPortPairs(row.value("outputPorts")));
                rec.electroImports.addData(p.release());
            }
            for (const auto& item : data.value("electroExports").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionElectroExport>(id, row.value("name").toString());
                p->setExportType(ExportType(namedIndex(row.value("exportType"), kExportNames)));
                p->setPortListFile(row.value("portListFile").toString());
                p->setInputPorts(readExportPorts(row.value("inputPorts")));
                p->setOutputPorts(readExportPorts(row.value("outputPorts")));
                rec.electroExports.addData(p.release());
            }
            for (const auto& item : data.value("hydraulics").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionHydraulic>(id, row.value("name").toString());
                p->setHydraulicType(HydraulicType(namedIndex(row.value("hydraulicType"), kHydraulicNames)));
                p->setModelFile(row.value("modelFile").toString());
                p->setFluidDensity(row.value("fluidDensity").toDouble(p->getFluidDensity()));
                p->setFluidViscosity(row.value("fluidViscosity").toDouble(p->getFluidViscosity()));
                p->setBulkModulus(row.value("bulkModulus").toDouble(p->getBulkModulus()));
                QVector<mMotionHydraulic::PortInfo> ports;
                for (const auto& v : row.value("ports").toArray()) {
                    const auto r = v.toObject();
                    ports.append({r.value("portName").toString(), r.value("diameter").toDouble(10.0), r.value("length").toDouble(100.0)});
                }
                QVector<mMotionHydraulic::PipeInfo> pipes;
                for (const auto& v : row.value("pipes").toArray()) {
                    const auto r = v.toObject();
                    pipes.append({r.value("pipeName").toString(), r.value("diameter").toDouble(10.0), r.value("length").toDouble(100.0)});
                }
                p->setPorts(ports);
                p->setPipes(pipes);
                rec.hydraulics.addData(p.release());
            }
            for (const auto& item : data.value("rlTasks").toArray()) {
                const auto row = item.toObject();
                const int id = row.value("id").toInt(-1);
                if (id < 0) continue;
                auto p = std::make_unique<mMotionRL>(id, row.value("name").toString());
                p->setAlgorithm(RLAlgorithm(namedIndex(row.value("algorithm"), kAlgorithmNames)));
                p->setEnvType(RLEnvType(namedIndex(row.value("environmentType"), kEnvironmentNames)));
                p->setStateSpace(readValues<QString>(row.value("stateSpace")));
                p->setActionSpace(readValues<QString>(row.value("actionSpace")));
                p->setHiddenLayers(readValues<int>(row.value("hiddenLayers")));
                p->setLearningRate(row.value("learningRate").toDouble(p->getLearningRate()));
                p->setDiscountFactor(row.value("discountFactor").toDouble(p->getDiscountFactor()));
                p->setMaxEpisodes(row.value("maxEpisodes").toInt(p->getMaxEpisodes()));
                p->setMaxSteps(row.value("maxSteps").toInt(p->getMaxSteps()));
                p->setDatasetPath(row.value("datasetPath").toString());
                p->setModelSavePath(row.value("modelSavePath").toString());
                rec.rls.addData(p.release());
            }
        }

        void saveExtraManagers(QJsonObject& data, MotionModelRecord& rec)
        {
            QJsonArray imports, exports, hydraulics, tasks;
            for (int id : rec.electroImports.getAllIDs()) {
                const auto* p = rec.electroImports.getData(id);
                if (!p) continue;
                imports.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"coSimType", kCoSimNames.value(int(p->getCoSimType()))},
                    {"platform", p->getPlatform()}, {"modelFile", p->getModelFile()},
                    {"headerFile", p->getHeaderFile()},
                    {"inputPorts", writePortPairs(p->getInputPorts())},
                    {"outputPorts", writePortPairs(p->getOutputPorts())}});
            }
            for (int id : rec.electroExports.getAllIDs()) {
                const auto* p = rec.electroExports.getData(id);
                if (!p) continue;
                exports.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"exportType", kExportNames.value(int(p->getExportType()))},
                    {"portListFile", p->getPortListFile()},
                    {"inputPorts", writeExportPorts(p->getInputPorts())},
                    {"outputPorts", writeExportPorts(p->getOutputPorts())}});
            }
            for (int id : rec.hydraulics.getAllIDs()) {
                const auto* p = rec.hydraulics.getData(id);
                if (!p) continue;
                QJsonArray ports, pipes;
                for (const auto& r : p->getPorts())
                    ports.append(QJsonObject{{"portName", r.portName}, {"diameter", r.diameter}, {"length", r.length}});
                for (const auto& r : p->getPipes())
                    pipes.append(QJsonObject{{"pipeName", r.pipeName}, {"diameter", r.diameter}, {"length", r.length}});
                hydraulics.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"hydraulicType", kHydraulicNames.value(int(p->getHydraulicType()))},
                    {"modelFile", p->getModelFile()},
                    {"fluidDensity", p->getFluidDensity()},
                    {"fluidViscosity", p->getFluidViscosity()},
                    {"bulkModulus", p->getBulkModulus()},
                    {"ports", ports}, {"pipes", pipes}});
            }
            for (int id : rec.rls.getAllIDs()) {
                const auto* p = rec.rls.getData(id);
                if (!p) continue;
                tasks.append(QJsonObject{
                    {"id", id}, {"name", p->getName()},
                    {"algorithm", kAlgorithmNames.value(int(p->getAlgorithm()))},
                    {"environmentType", kEnvironmentNames.value(int(p->getEnvType()))},
                    {"stateSpace", writeValues(p->getStateSpace())},
                    {"actionSpace", writeValues(p->getActionSpace())},
                    {"hiddenLayers", writeValues(p->getHiddenLayers())},
                    {"learningRate", p->getLearningRate()},
                    {"discountFactor", p->getDiscountFactor()},
                    {"maxEpisodes", p->getMaxEpisodes()},
                    {"maxSteps", p->getMaxSteps()},
                    {"datasetPath", p->getDatasetPath()},
                    {"modelSavePath", p->getModelSavePath()}});
            }
            data.insert("electroImports", imports);
            data.insert("electroExports", exports);
            data.insert("hydraulics", hydraulics);
            data.insert("rlTasks", tasks);
        }

        QJsonObject byId(const QJsonArray& rows, int id)
        {
            for (const auto& value : rows)
                if (value.toObject().value("id").toInt(-1) == id)
                    return value.toObject();
            return {};
        }

        QJsonObject exportTypedManagersToJson(ModelData::mModelData* model, MotionModelRecord& rec)
        {
            MechIOFile::mOMotionJsonFile codec({}, model);
            QJsonObject data;
            if (model) {
                QJsonArray rows;
                auto& matMgr = model->getManager<MaterialData::mMaterialManager>(Physical_Material);
                for (int id : matMgr.getAllMatID()) {
                    if (auto mat = matMgr.getMaterialData(id))
                        rows.append(writeBaseMaterial(*mat));
                }
                data.insert("materials", rows);
            }
            saveExtraManagers(data, rec);
            {
                QJsonArray rows;
                for (int id : rec.bodies.getAllIDs())
                    if (auto* p = rec.bodies.getData(id)) rows.append(codec.bodyToJson(p));
                data.insert("bodies", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.joints.getAllIDs())
                    if (auto* p = rec.joints.getData(id)) rows.append(codec.jointToJson(p));
                data.insert("joints", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.couplings.getAllIDs())
                    if (auto* p = rec.couplings.getData(id)) rows.append(codec.couplingToJson(p));
                data.insert("couplings", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.springs.getAllIDs())
                    if (auto* p = rec.springs.getData(id)) rows.append(codec.springToJson(p));
                data.insert("springs", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.drives.getAllIDs())
                    if (auto* p = rec.drives.getData(id)) rows.append(codec.driveToJson(p));
                data.insert("drives", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.markers.getAllIDs())
                    if (auto* p = rec.markers.getData(id)) rows.append(codec.markerToJson(p));
                data.insert("markers", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.contacts.getAllIDs())
                    if (auto* p = rec.contacts.getData(id)) rows.append(codec.contactToJson(p));
                data.insert("contacts", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.sensors.getAllIDs())
                    if (auto* p = rec.sensors.getData(id)) rows.append(codec.sensorToJson(p));
                data.insert("sensors", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.controllers.getAllIDs())
                    if (auto* p = rec.controllers.getData(id)) rows.append(codec.controllerToJson(p));
                data.insert("controllers", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.controlInputs.getAllIDs())
                    if (auto* p = rec.controlInputs.getData(id)) rows.append(codec.controlInputToJson(p));
                data.insert("controlInputs", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.autoFlexes.getAllIDs()) {
                    auto* p = rec.autoFlexes.getData(id);
                    if (!p) continue;
                    auto row = codec.autoFlexToJson(p);
                    if (model) {
                        if (auto mat = model->getManager<MaterialData::mMaterialManager>(Physical_Material).getMaterialData(p->getMaterialId()))
                            row.insert("material", writeBaseMaterial(*mat));
                    }
                    rows.append(row);
                }
                data.insert("autoFlexBodies", rows);
            }
            {
                QJsonArray rows;
                for (int id : rec.scenarios.getAllIDs())
                    if (auto* p = rec.scenarios.getData(id)) rows.append(codec.scenarioToJson(p));
                data.insert("scenarios", rows);
            }
            {
                QJsonArray vectors, scalars, torques, threeForces, threeTorques;
                for (int id : rec.forceElements.getAllIDs()) {
                    auto* value = rec.forceElements.getData(id);
                    if (auto* item = dynamic_cast<mMotionVectorForce*>(value)) vectors.append(codec.vectorForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionScalarForce*>(value)) scalars.append(codec.scalarForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionScalarTorque*>(value)) torques.append(codec.scalarTorqueToJson(item));
                    else if (auto* item = dynamic_cast<mMotionThreePointForce*>(value)) threeForces.append(codec.threePointForceToJson(item));
                    else if (auto* item = dynamic_cast<mMotionThreePointTorque*>(value)) threeTorques.append(codec.threePointTorqueToJson(item));
                }
                data.insert("vectorForces", vectors);
                data.insert("scalarForces", scalars);
                data.insert("scalarTorques", torques);
                data.insert("threePointForces", threeForces);
                data.insert("threePointTorques", threeTorques);
            }
            return data;
        }
    }

    std::shared_ptr<MaterialData::mMaterialBase> readBaseMaterial(const QJsonObject& object, int id)
    {
        const QString name = object.value("name").toString().isEmpty()
            ? QStringLiteral("材料_%1").arg(id)
            : object.value("name").toString();
        auto material = std::make_shared<MaterialData::mMaterialBase>(id, LinearElastic_Isotropic, name);
        for (const auto& value : object.value("legacyProperties").toArray()) {
            const auto prop = value.toObject();
            material->addProperty(static_cast<MaterialType>(prop.value("category").toInt(int(LinearElastic_Isotropic))),
                                  static_cast<MaterialPropType>(prop.value("property").toInt()),
                                  prop.value("value").toVariant());
        }
        const std::pair<const char*, MaterialPropType> fields[] = {
            {"youngModulus", MatProp_YoungsModulus},
            {"poissonRatio", MatProp_Botson},
            {"density", MatProp_Density}
        };
        for (const auto& field : fields) {
            if (object.contains(field.first))
                material->addProperty(LinearElastic_Isotropic, field.second, object.value(field.first).toVariant());
        }
        return material;
    }

    QJsonObject writeBaseMaterial(MaterialData::mMaterialBase& material)
    {
        QJsonObject result;
        result.insert("id", material.getMaterialId());
        result.insert("name", material.getMaterialName());
        const auto all = material.getAllProps();
        QList<MaterialType> categories = all.keys();
        std::sort(categories.begin(), categories.end());
        const std::pair<const char*, MaterialPropType> fields[] = {
            {"youngModulus", MatProp_YoungsModulus},
            {"poissonRatio", MatProp_Botson},
            {"density", MatProp_Density}
        };
        for (const auto& field : fields) {
            QVariant value = all.value(LinearElastic_Isotropic).value(field.second);
            if (!value.isValid()) {
                for (auto category : categories) {
                    if (all.value(category).contains(field.second)) {
                        value = all.value(category).value(field.second);
                        break;
                    }
                }
            }
            if (value.isValid())
                result.insert(field.first, QJsonValue::fromVariant(value));
        }
        return result;
    }

    QJsonValue applyJsonFieldChanges(const QJsonValue& before, const QJsonValue& after, const QJsonValue& original)
    {
        if (before == after)
            return original.isUndefined() ? after : original;
        if (before.isObject() && after.isObject()) {
            auto result = original.isObject() ? original.toObject() : before.toObject();
            const auto a = before.toObject(), b = after.toObject();
            for (auto it = a.begin(); it != a.end(); ++it)
                if (!b.contains(it.key()))
                    result.remove(it.key());
            for (auto it = b.begin(); it != b.end(); ++it)
                if (a.value(it.key()) != it.value())
                    result.insert(it.key(), applyJsonFieldChanges(a.value(it.key()), it.value(), result.value(it.key())));
            return result;
        }
        if (before.isArray() && after.isArray()) {
            const auto a = before.toArray(), b = after.toArray(), source = original.toArray();
            for (const auto* key : {"id", "requestId"}) {
                const auto keyed = [key](const QJsonArray& rows) {
                    QSet<int> ids;
                    for (const auto& value : rows) {
                        const auto row = value.toObject();
                        const auto id = row.value(key);
                        if (!value.isObject() || !id.isDouble() || ids.contains(id.toInt()))
                            return false;
                        ids.insert(id.toInt());
                    }
                    return true;
                };
                if (a.isEmpty() || !keyed(a) || !keyed(b) || !keyed(source))
                    continue;
                const auto find = [key](const QJsonArray& rows, int id) -> QJsonValue {
                    for (const auto& value : rows)
                        if (value.toObject().value(key).toInt() == id)
                            return value;
                    return QJsonValue(QJsonValue::Undefined);
                };
                QJsonArray result;
                for (const auto& value : b) {
                    const int id = value.toObject().value(key).toInt();
                    result.append(applyJsonFieldChanges(find(a, id), value, find(source, id)));
                }
                return result;
            }
        }
        return after;
    }

    void syncRecordToDocument(ModelData::mModelData* model, MotionModelRecord& rec)
    {
        if (!model)
            return;
        const QJsonObject current = exportTypedManagersToJson(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);
        rec.extDoc.root.insert("exportTime", QDateTime::currentDateTime().toString(Qt::ISODate));

        QJsonObject data = rec.extDoc.root.value("motionData").toObject();
        for (auto collection = current.begin(); collection != current.end(); ++collection) {
            const QString key = collection.key();
            const auto before = rec.jsonBaseline.value(key).toArray();
            const auto after = collection.value().toArray();
            if (!rec.jsonBaseline.isEmpty() && before == after && data.contains(key))
                continue;

            const auto originals = data.value(key).toArray();
            QJsonArray mergedRows;
            QSet<int> written;
            for (const auto& value : originals) {
                const auto original = value.toObject();
                const int id = original.value("id").toInt(-1);
                const auto oldRow = byId(before, id);
                const auto newRow = byId(after, id);
                if (newRow.isEmpty()) {
                    if (oldRow.isEmpty())
                        mergedRows.append(original); // 保留扩展侧独有条目
                    else if (key == "bodies")
                        rec.extDoc.bodyPartBindings.remove(id);
                    continue;
                }
                auto merged = applyJsonFieldChanges(oldRow, newRow, original).toObject();
                if (key == "bodies" && !newRow.value("isCustomMassProps").toBool()
                    && !oldRow.isEmpty()
                    && (oldRow.value("inertia") != newRow.value("inertia") || oldRow.value("mass") != newRow.value("mass"))) {
                    merged.insert("inertiaConvention", "tensor");
                }
                mergedRows.append(merged);
                written.insert(id);
            }
            for (const auto& value : after) {
                auto row = value.toObject();
                const int id = row.value("id").toInt(-1);
                if (written.contains(id))
                    continue;
                if (key == "bodies" && !row.value("isCustomMassProps").toBool() && !row.contains("inertiaConvention"))
                    row.insert("inertiaConvention", "auto");
                mergedRows.append(row);
            }
            data.insert(key, mergedRows);
        }

        // 同步 bodyPartBindings 及面向未来装配树升级的多锚点几何指纹（名称 + 叶节点名 + 体积 + 质心）
        rec.extDoc.bodyPartBindings.clear();
        QSet<int> allBoundPartIds;
        for (int bodyId : rec.bodies.getAllIDs()) {
            QVector<int> parts;
            for (int pid : rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None)) {
                parts.append(pid);
                if (pid > 0)
                    allBoundPartIds.insert(pid);
            }
            if (!parts.isEmpty())
                rec.extDoc.bodyPartBindings.insert(bodyId, parts);
        }

        if (model && !allBoundPartIds.isEmpty() && allBoundPartIds.size() <= 256) {
            GeoServer::mGeoEngineHandle* geoEngine =
                model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;
            const QJsonObject prevSigMap = data.value(QStringLiteral("assemblyBindingSignatures")).toObject();
            const auto extractLeaf = [](const QString& raw) -> QString {
                QString s = raw.trimmed();
                static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
                const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
                return segs.isEmpty() ? s : segs.back().trimmed();
            };
            mMeshData* meshData = model->getMeshData();
            QMap<int, QJsonObject> partBaseSigCache;
            for (int pid : allBoundPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                QJsonObject sig;
                sig.insert(QStringLiteral("partId"), pid);
                sig.insert(QStringLiteral("name"), pname);
                sig.insert(QStringLiteral("leafName"), extractLeaf(pname));
                sig.insert(QStringLiteral("sigCached"), true);

                // 优先按整数 partId 查询几何引擎缓存三角化包围盒（亚毫秒级 O(1)、免疫同名部件冲突与柔体掩码隐藏，且不触发高开销 B-Rep 体积积分）
                bool gotBox = false;
                if (geoEngine) {
                    try {
                        const auto gbb = geoEngine->geoCalculate().getBoundingBox(pid);
                        const QVector3D gSpan = gbb.second - gbb.first;
                        if (gSpan.lengthSquared() > 1e-10f
                            && std::isfinite(gSpan.x()) && std::isfinite(gSpan.y()) && std::isfinite(gSpan.z())) {
                            const QVector3D gCenter = 0.5f * (gbb.first + gbb.second);
                            sig.insert(QStringLiteral("bboxCx"), double(gCenter.x()));
                            sig.insert(QStringLiteral("bboxCy"), double(gCenter.y()));
                            sig.insert(QStringLiteral("bboxCz"), double(gCenter.z()));
                            sig.insert(QStringLiteral("bboxDx"), double(std::abs(gSpan.x())));
                            sig.insert(QStringLiteral("bboxDy"), double(std::abs(gSpan.y())));
                            sig.insert(QStringLiteral("bboxDz"), double(std::abs(gSpan.z())));
                            gotBox = true;
                        }
                    } catch (...) {
                    }
                }
                if (!gotBox && meshData && !pname.isEmpty()) {
                    const auto bb = meshData->getBoundBoxSamePart(pname);
                    const QVector3D bSpan = bb.second - bb.first;
                    if (bSpan.lengthSquared() > 1e-10f
                        && std::isfinite(bSpan.x()) && std::isfinite(bSpan.y()) && std::isfinite(bSpan.z())) {
                        const QVector3D bCenter = 0.5f * (bb.first + bb.second);
                        sig.insert(QStringLiteral("bboxCx"), double(bCenter.x()));
                        sig.insert(QStringLiteral("bboxCy"), double(bCenter.y()));
                        sig.insert(QStringLiteral("bboxCz"), double(bCenter.z()));
                        sig.insert(QStringLiteral("bboxDx"), double(std::abs(bSpan.x())));
                        sig.insert(QStringLiteral("bboxDy"), double(std::abs(bSpan.y())));
                        sig.insert(QStringLiteral("bboxDz"), double(std::abs(bSpan.z())));
                    }
                }
                partBaseSigCache.insert(pid, sig);
            }

            QJsonObject bodySigsObj;
            for (auto it = rec.extDoc.bodyPartBindings.constBegin(); it != rec.extDoc.bodyPartBindings.constEnd(); ++it) {
                const QString bodyKey = QString::number(it.key());
                const QJsonArray prevArr = prevSigMap.value(bodyKey).toArray();
                QJsonArray arr;
                const QVector<int>& pids = it.value();
                for (int slotIdx = 0; slotIdx < pids.size(); ++slotIdx) {
                    const int pid = pids[slotIdx];
                    if (!partBaseSigCache.contains(pid))
                        continue;
                    QJsonObject sig = partBaseSigCache.value(pid);
                    // 仅在同一 (bodyId, slotIdx) 槽位内继承历史体积/质心锚点，严禁跨运动体按旧 partId 混用
                    if (slotIdx < prevArr.size()) {
                        const QJsonObject prevSlot = prevArr[slotIdx].toObject();
                        if (prevSlot.contains(QStringLiteral("volumeMm3"))) {
                            bool sameGeom = (prevSlot.value(QStringLiteral("partId")).toInt(-1) == pid
                                             && prevSlot.value(QStringLiteral("name")).toString().trimmed() == sig.value(QStringLiteral("name")).toString());
                            if (!sameGeom && prevSlot.contains(QStringLiteral("bboxCx")) && sig.contains(QStringLiteral("bboxCx"))) {
                                const QVector3D pBc(float(prevSlot.value(QStringLiteral("bboxCx")).toDouble()),
                                                    float(prevSlot.value(QStringLiteral("bboxCy")).toDouble()),
                                                    float(prevSlot.value(QStringLiteral("bboxCz")).toDouble()));
                                const QVector3D nBc(float(sig.value(QStringLiteral("bboxCx")).toDouble()),
                                                    float(sig.value(QStringLiteral("bboxCy")).toDouble()),
                                                    float(sig.value(QStringLiteral("bboxCz")).toDouble()));
                                sameGeom = ((pBc - nBc).length() <= 1.0f);
                            }
                            if (sameGeom) {
                                sig.insert(QStringLiteral("volumeMm3"), prevSlot.value(QStringLiteral("volumeMm3")));
                                sig.insert(QStringLiteral("cx"), prevSlot.value(QStringLiteral("cx")));
                                sig.insert(QStringLiteral("cy"), prevSlot.value(QStringLiteral("cy")));
                                sig.insert(QStringLiteral("cz"), prevSlot.value(QStringLiteral("cz")));
                            }
                        }
                    }
                    arr.append(sig);
                }
                if (!arr.isEmpty())
                    bodySigsObj.insert(bodyKey, arr);
            }
            if (!bodySigsObj.isEmpty())
                data.insert(QStringLiteral("assemblyBindingSignatures"), bodySigsObj);
        }

        rec.extDoc.root.insert("motionData", data);
        rec.jsonBaseline = current;
    }

    bool loadDocumentIntoRecord(const MotionOcc::NativeMotionDocument& doc,
                                ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                QString* outWarning)
    {
        if (!model)
            return false;

        // 先按值拷贝输入文档，防止调用方直接传入 rec.extDoc 引用时被下方 rec.clearAll() 先行清空
        const MotionOcc::NativeMotionDocument safeDoc = doc;
        rec.clearAll();
        rec.extDoc = safeDoc;

        QJsonObject data = safeDoc.root.value("motionData").toObject();
        auto& matMgr = model->getManager<MaterialData::mMaterialManager>(Physical_Material);
        for (const auto& value : data.value("materials").toArray()) {
            const auto obj = value.toObject();
            const int id = obj.value("id").toInt(-1);
            if (id < 0) continue;
            if (!matMgr.getMaterialData(id))
                matMgr.AddMaterialData(readBaseMaterial(obj, id));
        }

        // 智能解析外部 JSON 中的部件绑定（兼容 geoEntityNames、geometryExchange、.mxmotion 内嵌部件表、
        // 空 STEP 装配父节点过滤、多模型全局 PartID 偏移以及单部件几何质心校验）
        mMeshData* meshData = model->getMeshData();
        if (meshData) {
            const auto allPartIds = meshData->getAllPartIds();
            GeoServer::mGeoEngineHandle* geoEngine =
                model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;

            // 1. 优先以几何引擎实体/拓扑面筛选有效叶部件（自动剔除空装配根与 .mxcae 重载遗留的无体积网格空壳）；
            //    仅当全模型均为纯有限元网格部件（无任何 CAD 拓扑面/实体）时才退回按网格包围盒筛选。
            QVector<int> leafPartIds;
            leafPartIds.reserve(static_cast<int>(allPartIds.size()));
            if (geoEngine) {
                for (int pid : allPartIds) {
                    const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                    const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                    if (!faces.empty() || !solids.empty())
                        leafPartIds.append(pid);
                }
            }
            if (leafPartIds.isEmpty()) {
                for (int pid : allPartIds) {
                    const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                    if (!pname.isEmpty()) {
                        const auto bb = meshData->getBoundBoxSamePart(pname);
                        if ((bb.second - bb.first).lengthSquared() > 1e-10f)
                            leafPartIds.append(pid);
                    }
                }
            }
            if (leafPartIds.isEmpty()) {
                for (int pid : allPartIds)
                    leafPartIds.append(pid);
            }

            QSet<int> leafPartSet;
            for (int pid : leafPartIds)
                leafPartSet.insert(pid);

            const auto normalizePartName = [](const QString& raw) -> QString {
                QString s = raw.trimmed();
                static const QRegularExpression parenSuffix(QStringLiteral("\\s*\\((\\d+)\\)$"));
                s.replace(parenSuffix, QStringLiteral("_\\1"));
                return s.toLower();
            };

            const auto extractLeafPartName = [](const QString& raw) -> QString {
                const QString s = raw.trimmed();
                static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
                const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
                return segs.isEmpty() ? s : segs.back().trimmed();
            };

            QMap<QString, QList<int>> leafByExactName;
            QMap<QString, QList<int>> leafByNormName;
            QMap<QString, QList<int>> leafByShortLeafName;
            for (int pid : leafPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                if (!pname.isEmpty()) {
                    leafByExactName[pname].append(pid);
                    leafByNormName[normalizePartName(pname)].append(pid);
                    const QString shortLeaf = normalizePartName(extractLeafPartName(pname));
                    if (!shortLeaf.isEmpty())
                        leafByShortLeafName[shortLeaf].append(pid);
                }
            }

            // 2. 汇总交换部件名表（occurrence 优先于显示名，防止旧交换表中文重命名错位）及 .mxmotion 部件表
            QMap<int, QStringList> exchangePartNames;
            const QJsonObject gx = safeDoc.root.value(QStringLiteral("geometryExchange")).toObject();
            const bool hasGeometryExchange = !gx.isEmpty();
            for (const auto& pv : gx.value(QStringLiteral("parts")).toArray()) {
                const auto pObj = pv.toObject();
                const int pid = pObj.value(QStringLiteral("partId")).toInt(-1);
                QStringList cands;
                const QString pocc = pObj.value(QStringLiteral("occurrence")).toString().trimmed();
                const QString pname = pObj.value(QStringLiteral("name")).toString().trimmed();
                if (!pocc.isEmpty())
                    cands.append(pocc);
                if (!pname.isEmpty() && !cands.contains(pname))
                    cands.append(pname);
                if (pid > 0 && !cands.isEmpty())
                    exchangePartNames.insert(pid, cands);
            }
            const QJsonArray mxPartMeta = safeDoc.root.value(QStringLiteral("_mxmotionPartMeta")).toArray();
            const bool hasMxPartMeta = !mxPartMeta.isEmpty();
            for (const auto& mv : mxPartMeta) {
                const auto mObj = mv.toObject();
                const int pid = mObj.value(QStringLiteral("id")).toInt(-1);
                if (pid <= 0)
                    continue;
                QStringList cands = exchangePartNames.value(pid);
                for (const QString& key : {QStringLiteral("name"), QStringLiteral("sourceName")}) {
                    const QString val = mObj.value(key).toString().trimmed();
                    if (!val.isEmpty() && !cands.contains(val))
                        cands.append(val);
                }
                if (!cands.isEmpty())
                    exchangePartNames.insert(pid, cands);
            }

            QSet<int> claimedLeafParts;
            const auto matchPartByNames = [&](const QStringList& cands) -> int {
                for (const QString& cand : cands) {
                    const QString trimmed = cand.trimmed();
                    if (trimmed.isEmpty())
                        continue;
                    const auto exactList = leafByExactName.value(trimmed);
                    for (int pid : exactList)
                        if (!claimedLeafParts.contains(pid))
                            return pid;
                    if (!exactList.isEmpty())
                        return exactList.front();

                    const auto normList = leafByNormName.value(normalizePartName(trimmed));
                    for (int pid : normList)
                        if (!claimedLeafParts.contains(pid))
                            return pid;
                    if (!normList.isEmpty())
                        return normList.front();

                    const QString shortLeaf = normalizePartName(extractLeafPartName(trimmed));
                    if (!shortLeaf.isEmpty()) {
                        const auto leafList = leafByShortLeafName.value(shortLeaf);
                        for (int pid : leafList)
                            if (!claimedLeafParts.contains(pid))
                                return pid;
                        if (!leafList.isEmpty())
                            return leafList.front();
                    }
                }
                return -1;
            };

            // 3. 按需惰性缓存中小型装配体（<=128 个实体部件）的几何质心，用于单部件运动体的质心精校与兜底匹配
            bool centroidsComputed = false;
            QMap<int, QVector3D> leafCentroids;
            const auto ensureLeafCentroids = [&]() {
                if (centroidsComputed)
                    return;
                centroidsComputed = true;
                if (leafPartIds.size() > 128)
                    return;
                for (int pid : leafPartIds) {
                    const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                    bool hasBb = false;
                    QVector3D bbC, bbS;
                    if (!pname.isEmpty()) {
                        const auto bb = meshData->getBoundBoxSamePart(pname);
                        bbS = bb.second - bb.first;
                        if (bbS.lengthSquared() > 1e-10f
                            && std::isfinite(bbS.x()) && std::isfinite(bbS.y()) && std::isfinite(bbS.z())) {
                            hasBb = true;
                            bbC = 0.5f * (bb.first + bb.second);
                        }
                    }
                    bool inserted = false;
                    if (geoEngine) {
                        const auto gm = geoEngine->calcCalculatePartMass({pid}, 7.85e-6);
                        if (gm.mass > 1e-12 && std::isfinite(gm.centroid.x())
                            && std::isfinite(gm.centroid.y()) && std::isfinite(gm.centroid.z())) {
                            const QVector3D gmC(float(gm.centroid.x()), float(gm.centroid.y()), float(gm.centroid.z()));
                            if (!hasBb || (gmC - bbC).length() <= 0.55f * bbS.length() + 1.0f) {
                                leafCentroids.insert(pid, gmC);
                                inserted = true;
                            }
                        }
                    }
                    if (!inserted && hasBb)
                        leafCentroids.insert(pid, bbC);
                }
            };

            QJsonArray bodies = data.value("bodies").toArray();
            QStringList unboundNames;
            for (int i = 0; i < bodies.size(); ++i) {
                auto bodyObj = bodies[i].toObject();
                const int bodyId = bodyObj.value("id").toInt(-1);
                const auto idsArr = bodyObj.value("geoEntityIds").toArray();
                const auto namesArr = bodyObj.value("geoEntityNames").toArray();
                QVector<int> resolvedParts;

                // 优先级 1：显式 geoEntityNames（精确部件名匹配，天然免疫旧 XCAF 节点号与多模型 PartID 偏移）
                if (!namesArr.isEmpty()) {
                    for (int k = 0; k < namesArr.size(); ++k) {
                        const QString expName = namesArr[k].toString().trimmed();
                        if (expName.isEmpty())
                            continue;
                        const int matched = matchPartByNames({expName});
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                // 优先级 2：geometryExchange.bindings / .mxmotion nativeMotion.bindings
                if (resolvedParts.isEmpty() && safeDoc.bodyPartBindings.contains(bodyId)) {
                    for (int bindId : safeDoc.bodyPartBindings.value(bodyId)) {
                        int matched = -1;
                        if (exchangePartNames.contains(bindId)) {
                            matched = matchPartByNames(exchangePartNames.value(bindId));
                            // 若交换表记录的是 STEP NAUO 实例号而 OCC 导入以 PRODUCT 命名（部件总数严格一致），按 1-based 顺序槽位兜底绑定
                            if (matched < 0 && bindId >= 1 && bindId <= leafPartIds.size()
                                && exchangePartNames.size() == leafPartIds.size()
                                && !claimedLeafParts.contains(leafPartIds[bindId - 1])) {
                                matched = leafPartIds[bindId - 1];
                            }
                        } else if (!hasGeometryExchange && !hasMxPartMeta && leafPartSet.contains(bindId)) {
                            matched = bindId;
                        }
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                // 优先级 3：针对单部件非自定义质心运动体，用几何真实质心校验/兜底（消除部件重命名或交换表名称错位）
                const int expectedCount = safeDoc.bodyPartBindings.contains(bodyId)
                    ? safeDoc.bodyPartBindings.value(bodyId).size()
                    : std::max(idsArr.size(), namesArr.size());
                const bool customMass = bodyObj.value("isCustomMassProps").toBool(false);
                if (expectedCount == 1 && !customMass && bodyObj.value("centerOfMass").isObject()) {
                    ensureLeafCentroids();
                    if (!leafCentroids.isEmpty()) {
                        const QJsonObject comObj = bodyObj.value("centerOfMass").toObject();
                        const QVector3D targetCom(
                            float(comObj.value("x").toDouble()),
                            float(comObj.value("y").toDouble()),
                            float(comObj.value("z").toDouble()));
                        const bool currentMismatch = resolvedParts.isEmpty()
                            || (leafCentroids.contains(resolvedParts.front())
                                && (leafCentroids.value(resolvedParts.front()) - targetCom).length() > 1.0f);
                        if (currentMismatch) {
                            int bestPid = -1;
                            float bestDist = 0.5f; // 0.5 mm 容差内精确锁定实测几何质心
                            for (auto it = leafCentroids.constBegin(); it != leafCentroids.constEnd(); ++it) {
                                if (claimedLeafParts.contains(it.key())
                                    && (resolvedParts.isEmpty() || it.key() != resolvedParts.front()))
                                    continue;
                                const float d = (it.value() - targetCom).length();
                                if (d < bestDist) {
                                    bestDist = d;
                                    bestPid = it.key();
                                }
                            }
                            if (bestPid >= 0) {
                                if (!resolvedParts.isEmpty())
                                    claimedLeafParts.remove(resolvedParts.front());
                                resolvedParts = {bestPid};
                                claimedLeafParts.insert(bestPid);
                            }
                        }
                    }
                }

                // 优先级 4：无名称且无交换表时的原始 ID 兜底
                if (resolvedParts.isEmpty() && namesArr.isEmpty() && !hasGeometryExchange && !hasMxPartMeta) {
                    for (int k = 0; k < idsArr.size(); ++k) {
                        const int rawId = idsArr[k].toInt(-1);
                        int matched = -1;
                        if (leafPartSet.contains(rawId)) {
                            matched = rawId;
                        } else if (rawId >= 1 && rawId <= leafPartIds.size()) {
                            matched = leafPartIds[rawId - 1];
                        }
                        if (matched >= 0 && !resolvedParts.contains(matched)) {
                            resolvedParts.append(matched);
                            claimedLeafParts.insert(matched);
                        }
                    }
                }

                if (resolvedParts.isEmpty() && (!idsArr.isEmpty() || !namesArr.isEmpty() || safeDoc.bodyPartBindings.contains(bodyId)))
                    unboundNames.append(bodyObj.value("name").toString());

                QJsonArray outIds, outNames;
                for (int pid : resolvedParts) {
                    outIds.append(pid);
                    outNames.append(model->getNameByPhyID(Physical_Part, pid));
                }
                bodyObj.insert("geoEntityIds", outIds);
                bodyObj.insert("geoEntityNames", outNames);
                bodies[i] = bodyObj;
                if (!resolvedParts.isEmpty())
                    rec.extDoc.bodyPartBindings.insert(bodyId, resolvedParts);
            }
            data.insert("bodies", bodies);
            rec.extDoc.root.remove(QStringLiteral("_mxmotionPartMeta"));
            rec.extDoc.root.insert("motionData", data);
            if (outWarning && !unboundNames.isEmpty()) {
                *outWarning = QStringLiteral("以下运动体在当前模型中未找到匹配的几何部件，请在运动体面板重新指定部件：%1")
                                  .arg(unboundNames.join(QStringLiteral("、")));
            }
        }

        loadExtraManagers(data, rec);
        MechIOFile::mIMotionJsonFile codec({}, model);

        for (const auto& v : data.value("bodies").toArray())
            if (auto* p = codec.jsonToBody(v.toObject())) rec.bodies.addData(p);
        for (const auto& v : data.value("joints").toArray())
            if (auto* p = codec.jsonToJoint(v.toObject())) rec.joints.addData(p);
        for (const auto& v : data.value("couplings").toArray()) {
            const auto obj = v.toObject();
            if (obj.value("couplingType").toString() == QLatin1String("Cam"))
                continue;
            if (auto* p = codec.jsonToCoupling(obj)) rec.couplings.addData(p);
        }
        for (const auto& v : data.value("springs").toArray())
            if (auto* p = codec.jsonToSpring(v.toObject())) rec.springs.addData(p);
        for (const auto& v : data.value("drives").toArray())
            if (auto* p = codec.jsonToDrive(v.toObject())) rec.drives.addData(p);
        for (const auto& v : data.value("markers").toArray())
            if (auto* p = codec.jsonToMarker(v.toObject())) rec.markers.addData(p);
        for (const auto& v : data.value("contacts").toArray())
            if (auto* p = codec.jsonToContact(v.toObject())) rec.contacts.addData(p);
        for (const auto& v : data.value("sensors").toArray())
            if (auto* p = codec.jsonToSensor(v.toObject())) rec.sensors.addData(p);
        for (const auto& v : data.value("controllers").toArray())
            if (auto* p = codec.jsonToController(v.toObject())) rec.controllers.addData(p);
        for (const auto& v : data.value("controlInputs").toArray())
            if (auto* p = codec.jsonToControlInput(v.toObject())) rec.controlInputs.addData(p);

        for (const auto& v : data.value("autoFlexBodies").toArray()) {
            auto obj = v.toObject();
            const auto embedded = obj.value("material").toObject();
            if (!embedded.isEmpty()) {
                int matId = obj.value("materialId").toInt(-1);
                if (matId < 0) matId = matMgr.createID();
                if (auto existing = matMgr.getMaterialData(matId)) {
                    const auto prev = writeBaseMaterial(*existing);
                    for (const auto* key : {"youngModulus", "poissonRatio", "density"}) {
                        if (embedded.contains(key) && prev.value(key) != embedded.value(key)) {
                            matId = matMgr.createID();
                            break;
                        }
                    }
                }
                if (!matMgr.getMaterialData(matId))
                    matMgr.AddMaterialData(readBaseMaterial(embedded, matId));
                obj.insert("materialId", matId);
            }
            if (auto* p = codec.jsonToAutoFlex(obj)) rec.autoFlexes.addData(p);
        }

        for (const auto& v : data.value("scenarios").toArray())
            if (auto* p = codec.jsonToScenario(v.toObject())) rec.scenarios.addData(p);

        // 5类集中力/力矩在 JSON 中分属独立数组，但内存统一共享 rec.forceElements 与 Physical_MotionVectorForce 映射键；
        // 若不同数组间存在相同 ID（如 vectorForces[1] 与 scalarTorques[1] 同为 id=1），自动重分配无冲突正整数 ID 并回写文档。
        {
            QSet<int> usedForceIds;
            int maxForceId = 0;
            const char* forceCols[] = {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques"};
            for (const char* col : forceCols) {
                for (const auto& v : data.value(QLatin1String(col)).toArray())
                    maxForceId = std::max(maxForceId, v.toObject().value("id").toInt(0));
            }
            bool anyForceIdReassigned = false;
            for (const char* col : forceCols) {
                const QString colKey = QString::fromLatin1(col);
                QJsonArray arr = data.value(colKey).toArray();
                bool colChanged = false;
                for (int i = 0; i < arr.size(); ++i) {
                    QJsonObject fObj = arr[i].toObject();
                    int fid = fObj.value("id").toInt(-1);
                    if (fid < 0) continue;
                    if (usedForceIds.contains(fid)) {
                        fid = ++maxForceId;
                        fObj.insert("id", fid);
                        arr[i] = fObj;
                        colChanged = true;
                        anyForceIdReassigned = true;
                    }
                    usedForceIds.insert(fid);
                }
                if (colChanged)
                    data.insert(colKey, arr);
            }
            if (anyForceIdReassigned)
                rec.extDoc.root.insert("motionData", data);
        }

        for (const auto& v : data.value("vectorForces").toArray())
            if (auto* p = codec.jsonToVectorForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("scalarForces").toArray())
            if (auto* p = codec.jsonToScalarForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("scalarTorques").toArray())
            if (auto* p = codec.jsonToScalarTorque(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("threePointForces").toArray())
            if (auto* p = codec.jsonToThreePointForce(v.toObject())) rec.forceElements.addData(p);
        for (const auto& v : data.value("threePointTorques").toArray())
            if (auto* p = codec.jsonToThreePointTorque(v.toObject())) rec.forceElements.addData(p);

        rec.jsonBaseline = exportTypedManagersToJson(model, rec);
        reconcileAssemblyPartBindings(model, rec);
        syncRecordToDocument(model, rec);
        return true;
    }

    void setRecordExtensionFields(ModelData::mModelData* model,
                                  MotionModelRecord& rec,
                                  const QString& collection,
                                  int id,
                                  const QJsonObject& fields)
    {
        syncRecordToDocument(model, rec);
        auto data = rec.extDoc.root.value("motionData").toObject();
        auto rows = data.value(collection).toArray();
        for (int i = 0; i < rows.size(); ++i) {
            auto row = rows[i].toObject();
            if (row.value("id").toInt(-1) != id)
                continue;
            for (auto it = fields.begin(); it != fields.end(); ++it) {
                if (it.value().isNull() || it.value().isUndefined())
                    row.remove(it.key());
                else
                    row.insert(it.key(), it.value());
            }
            rows[i] = row;
            data.insert(collection, rows);
            rec.extDoc.root.insert("motionData", data);
            return;
        }
    }

    int nextExtendedEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        int maxId = 0;
        for (const auto& v : doc.collection(collection))
            maxId = std::max(maxId, v.toObject().value("id").toInt(0));
        return maxId + 1;
    }

    void upsertExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              const QJsonObject& row)
    {
        syncRecordToDocument(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);
        auto data = rec.extDoc.root.value("motionData").toObject();
        auto rows = data.value(collection).toArray();
        const int id = row.value("id").toInt(-1);
        bool replaced = false;
        for (int i = 0; i < rows.size(); ++i) {
            const QJsonObject existing = rows[i].toObject();
            if (existing.value("id").toInt(-1) == id) {
                QJsonObject merged = row;
                if (!merged.contains(QStringLiteral("schemX")) && existing.contains(QStringLiteral("schemX")))
                    merged.insert(QStringLiteral("schemX"), existing.value(QStringLiteral("schemX")));
                if (!merged.contains(QStringLiteral("schemY")) && existing.contains(QStringLiteral("schemY")))
                    merged.insert(QStringLiteral("schemY"), existing.value(QStringLiteral("schemY")));
                rows[i] = merged;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            rows.append(row);
        data.insert(collection, rows);
        rec.extDoc.root.insert("motionData", data);
    }

    void removeExtendedEntity(ModelData::mModelData* model,
                              MotionModelRecord& rec,
                              const QString& collection,
                              int id)
    {
        syncRecordToDocument(model, rec);
        auto data = rec.extDoc.root.value("motionData").toObject();
        const auto rows = data.value(collection).toArray();
        QJsonArray kept;
        for (const auto& v : rows) {
            if (v.toObject().value("id").toInt(-1) != id)
                kept.append(v);
        }
        data.insert(collection, kept);
        rec.extDoc.root.insert("motionData", data);
    }

    void setDocumentObjectField(ModelData::mModelData* model,
                                MotionModelRecord& rec,
                                const QString& topKey,
                                const QJsonObject& value)
    {
        syncRecordToDocument(model, rec);
        if (!rec.extDoc.root.contains("formatVersion"))
            rec.extDoc.root.insert("formatVersion", 1);
        auto data = rec.extDoc.root.value("motionData").toObject();
        if (value.isEmpty())
            data.remove(topKey);
        else
            data.insert(topKey, value);
        rec.extDoc.root.insert("motionData", data);
    }

    bool reconcileAssemblyPartBindings(ModelData::mModelData* model, MotionModelRecord& rec)
    {
        if (!model)
            return false;
        if (rec.jsonBaseline.isEmpty() && !rec.extDoc.root.value(QStringLiteral("motionData")).toObject().isEmpty())
            rec.jsonBaseline = exportTypedManagersToJson(model, rec);
        mMeshData* meshData = model->getMeshData();
        if (!meshData)
            return false;

        const auto allPartIds = meshData->getAllPartIds();
        if (allPartIds.empty())
            return false;

        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;

        QVector<int> leafPartIds;
        leafPartIds.reserve(static_cast<int>(allPartIds.size()));
        bool hasCadLeaves = false;
        if (geoEngine) {
            for (int pid : allPartIds) {
                const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                if (!faces.empty() || !solids.empty())
                    leafPartIds.append(pid);
            }
            hasCadLeaves = !leafPartIds.isEmpty();
        }
        if (leafPartIds.isEmpty()) {
            for (int pid : allPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                if (!pname.isEmpty()) {
                    const auto bb = meshData->getBoundBoxSamePart(pname);
                    if ((bb.second - bb.first).lengthSquared() > 1e-10f)
                        leafPartIds.append(pid);
                }
            }
        }
        if (leafPartIds.isEmpty()) {
            for (int pid : allPartIds)
                leafPartIds.append(pid);
        }

        QSet<int> leafPartSet;
        for (int pid : leafPartIds)
            leafPartSet.insert(pid);

        const auto normalizeName = [](const QString& raw) -> QString {
            QString s = raw.trimmed();
            static const QRegularExpression parenSuffix(QStringLiteral("\\s*\\((\\d+)\\)$"));
            s.replace(parenSuffix, QStringLiteral("_\\1"));
            return s.toLower();
        };
        const auto extractLeaf = [](const QString& raw) -> QString {
            const QString s = raw.trimmed();
            static const QRegularExpression sepRe(QStringLiteral("(?:->|::|[/\\\\|])"));
            const QStringList segs = s.split(sepRe, QString::SkipEmptyParts);
            return segs.isEmpty() ? s : segs.back().trimmed();
        };

        struct LivePartGeom
        {
            QString exactName;
            QString normName;
            QString leafNormName;
            bool hasGeom = false;
            double volumeMm3 = 0.0;
            QVector3D centroid;
            bool hasBbox = false;
            QVector3D bboxCenter;
            QVector3D bboxSpan;
        };

        QJsonObject data = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
        const QJsonObject sigMap = data.value(QStringLiteral("assemblyBindingSignatures")).toObject();
        bool anySigHasVolume = false;
        for (auto sit = sigMap.constBegin(); sit != sigMap.constEnd() && !anySigHasVolume; ++sit) {
            for (const auto& sv : sit.value().toArray()) {
                if (sv.toObject().contains(QStringLiteral("volumeMm3"))) {
                    anySigHasVolume = true;
                    break;
                }
            }
        }

        QMap<int, LivePartGeom> liveParts;
        bool geomComputed = false;
        const auto ensureLiveGeom = [&]() {
            if (geomComputed)
                return;
            geomComputed = true;
            for (int pid : leafPartIds) {
                LivePartGeom g;
                g.exactName = model->getNameByPhyID(Physical_Part, pid).trimmed();
                g.normName = normalizeName(g.exactName);
                g.leafNormName = normalizeName(extractLeaf(g.exactName));
                if (geoEngine && leafPartIds.size() <= 512) {
                    try {
                        const auto gbb = geoEngine->geoCalculate().getBoundingBox(pid);
                        const QVector3D gSpan = gbb.second - gbb.first;
                        if (gSpan.lengthSquared() > 1e-10f
                            && std::isfinite(gSpan.x()) && std::isfinite(gSpan.y()) && std::isfinite(gSpan.z())) {
                            g.hasBbox = true;
                            g.bboxCenter = 0.5f * (gbb.first + gbb.second);
                            g.bboxSpan = QVector3D(std::abs(gSpan.x()), std::abs(gSpan.y()), std::abs(gSpan.z()));
                        }
                    } catch (...) {
                    }
                }
                if (!hasCadLeaves && !g.hasBbox && !g.exactName.isEmpty() && leafPartIds.size() <= 512) {
                    const auto bb = meshData->getBoundBoxSamePart(g.exactName);
                    const QVector3D span = bb.second - bb.first;
                    if (span.lengthSquared() > 1e-10f
                        && std::isfinite(span.x()) && std::isfinite(span.y()) && std::isfinite(span.z())) {
                        g.hasBbox = true;
                        g.bboxCenter = 0.5f * (bb.first + bb.second);
                        g.bboxSpan = QVector3D(std::abs(span.x()), std::abs(span.y()), std::abs(span.z()));
                    }
                }
                if (geoEngine && leafPartIds.size() <= 64 && (anySigHasVolume || !g.hasBbox)) {
                    try {
                        const auto gm = geoEngine->calcCalculatePartMass({pid}, 1.0);
                        if (gm.mass > 1e-9 && std::isfinite(gm.mass)
                            && std::isfinite(gm.centroid.x())
                            && std::isfinite(gm.centroid.y())
                            && std::isfinite(gm.centroid.z())) {
                            const QVector3D gmC(float(gm.centroid.x()), float(gm.centroid.y()), float(gm.centroid.z()));
                            g.hasGeom = true;
                            g.volumeMm3 = gm.mass;
                            g.centroid = gmC;
                        }
                    } catch (...) {
                    }
                }
                liveParts.insert(pid, g);
            }
        };

        QJsonArray bodiesArr = data.value(QStringLiteral("bodies")).toArray();
        QMap<int, QJsonObject> bodyJsonById;
        for (const auto& bv : bodiesArr) {
            const auto bo = bv.toObject();
            bodyJsonById.insert(bo.value(QStringLiteral("id")).toInt(-1), bo);
        }

        // 快速检测是否存在失效 PartID 或与记录几何指纹不一致的错位绑定
        bool needsRebind = false;
        for (int bodyId : rec.bodies.getAllIDs()) {
            const auto curSet = rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);
            const QJsonArray sigArr = sigMap.value(QString::number(bodyId)).toArray();
            if (curSet.empty() && (!sigArr.isEmpty() || !bodyJsonById.value(bodyId).value(QStringLiteral("geoEntityNames")).toArray().isEmpty())) {
                needsRebind = true;
                break;
            }
            for (int pid : curSet) {
                if (!leafPartSet.contains(pid)) {
                    needsRebind = true;
                    break;
                }
            }
            if (needsRebind)
                break;
            if (!sigArr.isEmpty()) {
                ensureLiveGeom();
                for (const auto& sv : sigArr) {
                    const auto so = sv.toObject();
                    const int origPid = so.value(QStringLiteral("partId")).toInt(-1);
                    if (curSet.count(origPid)) {
                        const auto& lp = liveParts.value(origPid);
                        if (so.contains(QStringLiteral("cx")) && lp.hasGeom) {
                            const QVector3D expC(float(so.value(QStringLiteral("cx")).toDouble()),
                                                 float(so.value(QStringLiteral("cy")).toDouble()),
                                                 float(so.value(QStringLiteral("cz")).toDouble()));
                            if ((lp.centroid - expC).length() > 1.0f) {
                                needsRebind = true;
                                break;
                            }
                        } else if (so.contains(QStringLiteral("bboxCx")) && lp.hasBbox) {
                            const QVector3D expBc(float(so.value(QStringLiteral("bboxCx")).toDouble()),
                                                  float(so.value(QStringLiteral("bboxCy")).toDouble()),
                                                  float(so.value(QStringLiteral("bboxCz")).toDouble()));
                            if ((lp.bboxCenter - expBc).length() > 1.0f) {
                                needsRebind = true;
                                break;
                            }
                        }
                    }
                }
            }
            if (needsRebind)
                break;
        }

        if (!needsRebind)
            return false;

        ensureLiveGeom();
        QSet<int> claimed;
        bool anyChanged = false;

        for (int bodyId : rec.bodies.getAllIDs()) {
            const QJsonObject bJson = bodyJsonById.value(bodyId);
            const QJsonArray sigArr = sigMap.value(QString::number(bodyId)).toArray();
            const QJsonArray namesArr = bJson.value(QStringLiteral("geoEntityNames")).toArray();
            const auto curSet = rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);

            const int slotCount = !sigArr.isEmpty()
                ? sigArr.size()
                : (!namesArr.isEmpty() ? namesArr.size() : static_cast<int>(curSet.size()));
            if (slotCount <= 0)
                continue;

            QVector<int> curVec;
            for (int pid : curSet) curVec.append(pid);

            QVector<int> resolved;
            for (int idx = 0; idx < slotCount; ++idx) {
                const QJsonObject sig = (idx < sigArr.size()) ? sigArr[idx].toObject() : QJsonObject{};
                const QString targetName = !sig.value(QStringLiteral("name")).toString().trimmed().isEmpty()
                    ? sig.value(QStringLiteral("name")).toString().trimmed()
                    : ((idx < namesArr.size()) ? namesArr[idx].toString().trimmed() : QString());
                const QString targetNorm = normalizeName(targetName);
                const QString targetLeaf = normalizeName(!sig.value(QStringLiteral("leafName")).toString().trimmed().isEmpty()
                    ? sig.value(QStringLiteral("leafName")).toString().trimmed()
                    : extractLeaf(targetName));
                const bool hasSigGeom = sig.contains(QStringLiteral("cx")) && sig.contains(QStringLiteral("volumeMm3"));
                const QVector3D expC(float(sig.value(QStringLiteral("cx")).toDouble()),
                                     float(sig.value(QStringLiteral("cy")).toDouble()),
                                     float(sig.value(QStringLiteral("cz")).toDouble()));
                const double expVol = sig.value(QStringLiteral("volumeMm3")).toDouble(0.0);

                const bool hasSigBbox = sig.contains(QStringLiteral("bboxCx")) && sig.contains(QStringLiteral("bboxDx"));
                const QVector3D expBc(float(sig.value(QStringLiteral("bboxCx")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxCy")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxCz")).toDouble()));
                const QVector3D expBs(float(sig.value(QStringLiteral("bboxDx")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxDy")).toDouble()),
                                      float(sig.value(QStringLiteral("bboxDz")).toDouble()));

                auto geomMatches = [&](int pid, float tolMm) -> bool {
                    const auto& lp = liveParts.value(pid);
                    if (hasSigBbox) {
                        if (!lp.hasBbox) return false;
                        if ((lp.bboxCenter - expBc).length() > tolMm) return false;
                        if ((lp.bboxSpan - expBs).length() > std::max(1.0f, 0.05f * expBs.length())) return false;
                        return true;
                    }
                    if (hasSigGeom) {
                        if (!lp.hasGeom) return false;
                        if ((lp.centroid - expC).length() > tolMm) return false;
                        if (expVol > 1e-9 && std::abs(lp.volumeMm3 - expVol) > 0.05 * expVol) return false;
                        return true;
                    }
                    if (slotCount == 1) {
                        if (auto* mb = rec.bodies.getData(bodyId)) {
                            if (!mb->getIsCustomMassProps()) {
                                const QVector3D bCom = mb->getCenterOfMass();
                                if (lp.hasGeom)
                                    return (lp.centroid - bCom).length() <= tolMm;
                                if (lp.hasBbox)
                                    return (lp.bboxCenter - bCom).length() <= std::max(tolMm, 0.35f * lp.bboxSpan.length());
                            }
                        }
                    }
                    return true;
                };

                int bestPid = -1;
                // 1) 原 ID 仍有效且几何指纹吻合
                const int origId = sig.contains(QStringLiteral("partId"))
                    ? sig.value(QStringLiteral("partId")).toInt(-1)
                    : ((idx < curVec.size()) ? curVec[idx] : -1);
                if (origId > 0 && leafPartSet.contains(origId) && !claimed.contains(origId) && geomMatches(origId, 0.8f)) {
                    if (targetNorm.isEmpty() || liveParts.value(origId).leafNormName == targetLeaf || hasSigGeom || hasSigBbox)
                        bestPid = origId;
                }
                // 2) 精确名 -> 规范名 -> 装配树叶节点名匹配（带几何指纹校验；仅当任一方缺少几何指纹且名称唯一命中时才允许免几何采纳）
                if (bestPid < 0 && !targetNorm.isEmpty()) {
                    for (int pass = 0; pass < 3 && bestPid < 0; ++pass) {
                        QVector<int> noGeomNameCands;
                        for (int pid : leafPartIds) {
                            if (claimed.contains(pid)) continue;
                            const auto& lp = liveParts.value(pid);
                            const bool nameOk = (pass == 0) ? (lp.exactName == targetName)
                                              : (pass == 1) ? (lp.normName == targetNorm)
                                                            : (!targetLeaf.isEmpty() && lp.leafNormName == targetLeaf);
                            if (!nameOk)
                                continue;
                            if (geomMatches(pid, 1.5f)) {
                                bestPid = pid;
                                break;
                            }
                            if (!(hasSigGeom && lp.hasGeom) && !(hasSigBbox && lp.hasBbox))
                                noGeomNameCands.append(pid);
                        }
                        if (bestPid < 0 && noGeomNameCands.size() == 1)
                            bestPid = noGeomNameCands.front();
                    }
                }
                // 3) 纯几何不变量（B-Rep 体积+质心，或网格包围盒中心+三轴跨度）指纹兜底
                if (bestPid < 0 && hasSigGeom) {
                    float minDist = 0.8f;
                    for (int pid : leafPartIds) {
                        if (claimed.contains(pid)) continue;
                        const auto& lp = liveParts.value(pid);
                        if (!lp.hasGeom) continue;
                        if (expVol > 1e-9 && std::abs(lp.volumeMm3 - expVol) > 0.03 * expVol)
                            continue;
                        const float d = (lp.centroid - expC).length();
                        if (d < minDist) {
                            minDist = d;
                            bestPid = pid;
                        }
                    }
                }
                if (bestPid < 0 && hasSigBbox) {
                    float minDist = 0.8f;
                    for (int pid : leafPartIds) {
                        if (claimed.contains(pid)) continue;
                        const auto& lp = liveParts.value(pid);
                        if (!lp.hasBbox) continue;
                        if ((lp.bboxSpan - expBs).length() > std::max(0.8f, 0.04f * expBs.length()))
                            continue;
                        const float d = (lp.bboxCenter - expBc).length();
                        if (d < minDist) {
                            minDist = d;
                            bestPid = pid;
                        }
                    }
                }
                // 4) 单部件刚体质心兜底
                if (bestPid < 0 && slotCount == 1) {
                    if (auto* mb = rec.bodies.getData(bodyId)) {
                        if (!mb->getIsCustomMassProps()) {
                            const QVector3D bCom = mb->getCenterOfMass();
                            float minDist = 0.5f;
                            for (int pid : leafPartIds) {
                                if (claimed.contains(pid)) continue;
                                const auto& lp = liveParts.value(pid);
                                if (!lp.hasGeom) continue;
                                const float d = (lp.centroid - bCom).length();
                                if (d < minDist) {
                                    minDist = d;
                                    bestPid = pid;
                                }
                            }
                        }
                    }
                }

                if (bestPid > 0 && !resolved.contains(bestPid)) {
                    resolved.append(bestPid);
                    claimed.insert(bestPid);
                }
            }

            if (!resolved.isEmpty() && (resolved != curVec || rec.extDoc.bodyPartBindings.value(bodyId) != resolved)) {
                rec.relationMap.clearMotionRole(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None);
                for (int pid : resolved)
                    rec.relationMap.appendMapRelation({Physical_MotionBody, bodyId}, {Physical_Part, pid}, MapRelation_None);
                rec.extDoc.bodyPartBindings.insert(bodyId, resolved);
                anyChanged = true;
            }
        }

        if (anyChanged) {
            if (rec.jsonBaseline.isEmpty())
                rec.jsonBaseline = exportTypedManagersToJson(model, rec);
            syncRecordToDocument(model, rec);
        }
        return anyChanged;
    }
}
