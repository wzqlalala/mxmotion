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
                    && (oldRow.isEmpty() || oldRow.value("inertia") != newRow.value("inertia") || oldRow.value("mass") != newRow.value("mass"))) {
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
                if (key == "bodies" && !row.value("isCustomMassProps").toBool())
                    row.insert("inertiaConvention", "tensor");
                mergedRows.append(row);
            }
            data.insert(key, mergedRows);
        }

        // 同步 bodyPartBindings
        rec.extDoc.bodyPartBindings.clear();
        for (int bodyId : rec.bodies.getAllIDs()) {
            QVector<int> parts;
            for (int pid : rec.relationMap.getSet(Physical_MotionBody, bodyId, Physical_Part, MapRelation_None))
                parts.append(pid);
            if (!parts.isEmpty())
                rec.extDoc.bodyPartBindings.insert(bodyId, parts);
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

            // 1. 过滤无几何拓扑面的 STEP 装配容器根节点（如 "MxMotion Assembly"）
            QVector<int> leafPartIds;
            leafPartIds.reserve(static_cast<int>(allPartIds.size()));
            for (int pid : allPartIds) {
                if (geoEngine) {
                    const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                    const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                    if (faces.empty() && solids.empty())
                        continue;
                }
                leafPartIds.append(pid);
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

            QMap<QString, QList<int>> leafByExactName;
            QMap<QString, QList<int>> leafByNormName;
            for (int pid : leafPartIds) {
                const QString pname = model->getNameByPhyID(Physical_Part, pid).trimmed();
                if (!pname.isEmpty()) {
                    leafByExactName[pname].append(pid);
                    leafByNormName[normalizePartName(pname)].append(pid);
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
                if (!geoEngine || leafPartIds.size() > 128)
                    return;
                for (int pid : leafPartIds) {
                    const auto gm = geoEngine->calcCalculatePartMass({pid}, 7.85e-6);
                    if (gm.mass > 1e-12 && std::isfinite(gm.centroid.x())
                        && std::isfinite(gm.centroid.y()) && std::isfinite(gm.centroid.z())) {
                        leafCentroids.insert(pid, QVector3D(float(gm.centroid.x()), float(gm.centroid.y()), float(gm.centroid.z())));
                    }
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
}
