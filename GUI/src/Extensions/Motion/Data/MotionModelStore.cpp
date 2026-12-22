#include "MotionModelStore.h"
#include "MotionJsonBridge.h"
#include "MotionResultArchive.h"
#include "mAppConfiguration.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "mIOFileManager.h"
#include "mMeshData.h"
#include "mMotionDataOutStream.h"
#include "mMotionDataInStream.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#ifndef MX_MOTION_OCC_COMPAT
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#endif

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef interface
#undef interface
#endif
#ifdef GetObject
#undef GetObject
#endif
#endif

namespace MxMotionExt
{
    namespace
    {
        constexpr quint32 kMotionPayloadMagic = 0x4D584D4Fu; // "MXMO"
        constexpr quint32 kMotionPayloadVersion = 1u;
    }

    void MotionModelRecord::clearAll()
    {
        bodies.deleteAll();
        joints.deleteAll();
        couplings.deleteAll();
        drives.deleteAll();
        scenarios.deleteAll();
        markers.deleteAll();
        forceElements.deleteAll();
        contacts.deleteAll();
        springs.deleteAll();
        sensors.deleteAll();
        controllers.deleteAll();
        autoFlexes.deleteAll();
        controlInputs.deleteAll();
        electroImports.deleteAll();
        electroExports.deleteAll();
        hydraulics.deleteAll();
        rls.deleteAll();
        relationMap.clear();
        extDoc = MotionOcc::NativeMotionDocument{};
        jsonBaseline = QJsonObject{};
        solvedResults.clear();
        solvedInputs.clear();
        history.clear();
        undoEdits.clear();
        redoEdits.clear();
        inspectedModes.clear();
        embeddedAssets.clear();
        partBBoxSigCache.clear();
        sourceCadFilePath.clear();
        lastProjectOrJsonPath.clear();
        pendingCompanionMount = false;
    }

    bool MotionModelRecord::hasAnyData() const
    {
        if (!bodies.getAllIDs().empty() ||
            !joints.getAllIDs().empty() ||
            !couplings.getAllIDs().empty() ||
            !drives.getAllIDs().empty() ||
            !scenarios.getAllIDs().empty() ||
            !markers.getAllIDs().empty() ||
            !forceElements.getAllIDs().empty() ||
            !contacts.getAllIDs().empty() ||
            !springs.getAllIDs().empty() ||
            !sensors.getAllIDs().empty() ||
            !controllers.getAllIDs().empty() ||
            !autoFlexes.getAllIDs().empty() ||
            !controlInputs.getAllIDs().empty() ||
            !electroImports.getAllIDs().empty() ||
            !electroExports.getAllIDs().empty() ||
            !hydraulics.getAllIDs().empty() ||
            !rls.getAllIDs().empty()) {
            return true;
        }
        if (!relationMap.isEmpty() || !embeddedAssets.isEmpty())
            return true;
        // 专项试验不要求先创建通用运动体。
        if (!extDoc.root.value(QStringLiteral("aircraft")).toObject().isEmpty() ||
            !extDoc.root.value(QStringLiteral("aircraftSystem")).toObject().isEmpty() ||
            !extDoc.root.value(QStringLiteral("aircraftStruts")).toArray().isEmpty())
            return true;
        // 未创建运动体时，装配定义和源零件表也需要随工程保存。
        for (const auto* key : {"assemblyOffsets","assemblyPositions","assemblyDatums","motionReferenceGeometry"})
            if (!extDoc.root.value(QLatin1String(key)).toArray().isEmpty())return true;
        const auto exchange=extDoc.root.value("geometryExchange").toObject();
        if (exchange.value("instanceOrder")=="step" && !exchange.value("parts").toArray().isEmpty())
            return true;
        const QJsonObject mdObj = extDoc.root.value(QStringLiteral("motionData")).toObject();
        for (auto it = mdObj.begin(); it != mdObj.end(); ++it)
        {
            if (it.value().isArray() && !it.value().toArray().isEmpty())
                return true;
            if (it.value().isObject() && !it.value().toObject().isEmpty())
                return true;
        }
        return false;
    }

    bool MotionModelRecord::isExistMotionName(MxFunctions::PhysicalFieldType type, const QString& name) const
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: return bodies.existName(name);
        case Physical_MotionJoint: return joints.existName(name);
        case Physical_MotionCoupling: return couplings.existName(name);
        case Physical_MotionDrive: return drives.existName(name);
        case Physical_MotionScenario: return scenarios.existName(name);
        case Physical_MotionMarker: return markers.existName(name);
        case Physical_MotionVectorForce: return forceElements.existName(name);
        case Physical_MotionContact: return contacts.existName(name);
        case Physical_MotionSpring: return springs.existName(name);
        case Physical_MotionSensor: return sensors.existName(name);
        case Physical_MotionController: return controllers.existName(name);
        case Physical_MotionAutoFlex: return autoFlexes.existName(name);
        case Physical_MotionControlInput: return controlInputs.existName(name);
        case Physical_MotionElectroImport: return electroImports.existName(name);
        case Physical_MotionElectroExport: return electroExports.existName(name);
        case Physical_MotionHydraulic: return hydraulics.existName(name);
        case Physical_MotionRL: return rls.existName(name);
        default: return false;
        }
    }

    QString MotionModelRecord::createMotionName(MxFunctions::PhysicalFieldType type, const QString& prefix) const
    {
        int cnt = 1;
        QString candidate = prefix + "_" + QString::number(cnt++);
        while (isExistMotionName(type, candidate)) {
            candidate = prefix + "_" + QString::number(cnt++);
        }
        return candidate;
    }

    QStringList MotionModelRecord::getAllMotionNames(MxFunctions::PhysicalFieldType type) const
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: return bodies.getAllNames();
        case Physical_MotionJoint: return joints.getAllNames();
        case Physical_MotionCoupling: return couplings.getAllNames();
        case Physical_MotionDrive: return drives.getAllNames();
        case Physical_MotionScenario: return scenarios.getAllNames();
        case Physical_MotionMarker: return markers.getAllNames();
        case Physical_MotionVectorForce: return forceElements.getAllNames();
        case Physical_MotionContact: return contacts.getAllNames();
        case Physical_MotionSpring: return springs.getAllNames();
        case Physical_MotionSensor: return sensors.getAllNames();
        case Physical_MotionController: return controllers.getAllNames();
        case Physical_MotionAutoFlex: return autoFlexes.getAllNames();
        case Physical_MotionControlInput: return controlInputs.getAllNames();
        case Physical_MotionElectroImport: return electroImports.getAllNames();
        case Physical_MotionElectroExport: return electroExports.getAllNames();
        case Physical_MotionHydraulic: return hydraulics.getAllNames();
        case Physical_MotionRL: return rls.getAllNames();
        default: return {};
        }
    }

    std::vector<int> MotionModelRecord::getAllMotionIDs(MxFunctions::PhysicalFieldType type) const
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: return bodies.getAllIDs();
        case Physical_MotionJoint: return joints.getAllIDs();
        case Physical_MotionCoupling: return couplings.getAllIDs();
        case Physical_MotionDrive: return drives.getAllIDs();
        case Physical_MotionScenario: return scenarios.getAllIDs();
        case Physical_MotionMarker: return markers.getAllIDs();
        case Physical_MotionVectorForce: return forceElements.getAllIDs();
        case Physical_MotionContact: return contacts.getAllIDs();
        case Physical_MotionSpring: return springs.getAllIDs();
        case Physical_MotionSensor: return sensors.getAllIDs();
        case Physical_MotionController: return controllers.getAllIDs();
        case Physical_MotionAutoFlex: return autoFlexes.getAllIDs();
        case Physical_MotionControlInput: return controlInputs.getAllIDs();
        case Physical_MotionElectroImport: return electroImports.getAllIDs();
        case Physical_MotionElectroExport: return electroExports.getAllIDs();
        case Physical_MotionHydraulic: return hydraulics.getAllIDs();
        case Physical_MotionRL: return rls.getAllIDs();
        default: return {};
        }
    }

    QString MotionModelRecord::getMotionNameByID(MxFunctions::PhysicalFieldType type, int id) const
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: return bodies.getNameByID(id);
        case Physical_MotionJoint: return joints.getNameByID(id);
        case Physical_MotionCoupling: return couplings.getNameByID(id);
        case Physical_MotionDrive: return drives.getNameByID(id);
        case Physical_MotionScenario: return scenarios.getNameByID(id);
        case Physical_MotionMarker: return markers.getNameByID(id);
        case Physical_MotionVectorForce: return forceElements.getNameByID(id);
        case Physical_MotionContact: return contacts.getNameByID(id);
        case Physical_MotionSpring: return springs.getNameByID(id);
        case Physical_MotionSensor: return sensors.getNameByID(id);
        case Physical_MotionController: return controllers.getNameByID(id);
        case Physical_MotionAutoFlex: return autoFlexes.getNameByID(id);
        case Physical_MotionControlInput: return controlInputs.getNameByID(id);
        case Physical_MotionElectroImport: return electroImports.getNameByID(id);
        case Physical_MotionElectroExport: return electroExports.getNameByID(id);
        case Physical_MotionHydraulic: return hydraulics.getNameByID(id);
        case Physical_MotionRL: return rls.getNameByID(id);
        default: return {};
        }
    }

    int MotionModelRecord::getMotionIDByName(MxFunctions::PhysicalFieldType type, const QString& name) const
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: return bodies.getIDByName(name);
        case Physical_MotionJoint: return joints.getIDByName(name);
        case Physical_MotionCoupling: return couplings.getIDByName(name);
        case Physical_MotionDrive: return drives.getIDByName(name);
        case Physical_MotionScenario: return scenarios.getIDByName(name);
        case Physical_MotionMarker: return markers.getIDByName(name);
        case Physical_MotionVectorForce: return forceElements.getIDByName(name);
        case Physical_MotionContact: return contacts.getIDByName(name);
        case Physical_MotionSpring: return springs.getIDByName(name);
        case Physical_MotionSensor: return sensors.getIDByName(name);
        case Physical_MotionController: return controllers.getIDByName(name);
        case Physical_MotionAutoFlex: return autoFlexes.getIDByName(name);
        case Physical_MotionControlInput: return controlInputs.getIDByName(name);
        case Physical_MotionElectroImport: return electroImports.getIDByName(name);
        case Physical_MotionElectroExport: return electroExports.getIDByName(name);
        case Physical_MotionHydraulic: return hydraulics.getIDByName(name);
        case Physical_MotionRL: return rls.getIDByName(name);
        default: return -1;
        }
    }

    void MotionModelRecord::resetMotionName(MxFunctions::PhysicalFieldType type, const QString& oldName, const QString& newName)
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: bodies.resetName(oldName, newName); break;
        case Physical_MotionJoint: joints.resetName(oldName, newName); break;
        case Physical_MotionCoupling: couplings.resetName(oldName, newName); break;
        case Physical_MotionDrive: drives.resetName(oldName, newName); break;
        case Physical_MotionScenario: scenarios.resetName(oldName, newName); break;
        case Physical_MotionMarker: markers.resetName(oldName, newName); break;
        case Physical_MotionVectorForce: forceElements.resetName(oldName, newName); break;
        case Physical_MotionContact: contacts.resetName(oldName, newName); break;
        case Physical_MotionSpring: springs.resetName(oldName, newName); break;
        case Physical_MotionSensor: sensors.resetName(oldName, newName); break;
        case Physical_MotionController: controllers.resetName(oldName, newName); break;
        case Physical_MotionAutoFlex: autoFlexes.resetName(oldName, newName); break;
        case Physical_MotionControlInput: controlInputs.resetName(oldName, newName); break;
        case Physical_MotionElectroImport: electroImports.resetName(oldName, newName); break;
        case Physical_MotionElectroExport: electroExports.resetName(oldName, newName); break;
        case Physical_MotionHydraulic: hydraulics.resetName(oldName, newName); break;
        case Physical_MotionRL: rls.resetName(oldName, newName); break;
        default: break;
        }
    }

    int MotionModelRecord::copyMotionField(MxFunctions::PhysicalFieldType type, int id)
    {
        using namespace MxFunctions;
        int newId = -1;
        switch (type) {
        case Physical_MotionBody: newId = bodies.copyData(id); break;
        case Physical_MotionJoint: newId = joints.copyData(id); break;
        case Physical_MotionCoupling: newId = couplings.copyData(id); break;
        case Physical_MotionDrive: newId = drives.copyData(id); break;
        case Physical_MotionScenario: newId = scenarios.copyData(id); break;
        case Physical_MotionMarker: newId = markers.copyData(id); break;
        case Physical_MotionVectorForce: newId = forceElements.copyData(id); break;
        case Physical_MotionContact: newId = contacts.copyData(id); break;
        case Physical_MotionSpring: newId = springs.copyData(id); break;
        case Physical_MotionSensor: newId = sensors.copyData(id); break;
        case Physical_MotionController: newId = controllers.copyData(id); break;
        case Physical_MotionAutoFlex: newId = autoFlexes.copyData(id); break;
        case Physical_MotionControlInput: newId = controlInputs.copyData(id); break;
        case Physical_MotionElectroImport: newId = electroImports.copyData(id); break;
        case Physical_MotionElectroExport: newId = electroExports.copyData(id); break;
        case Physical_MotionHydraulic: newId = hydraulics.copyData(id); break;
        case Physical_MotionRL: newId = rls.copyData(id); break;
        default: break;
        }
        if (newId >= 0) {
            relationMap.copyMapRelation(type, id, newId);
        }
        return newId;
    }

    void MotionModelRecord::deleteMotionByID(MxFunctions::PhysicalFieldType type, int id)
    {
        using namespace MxFunctions;
        relationMap.deleteMapRelation({type, id});
        switch (type) {
        case Physical_MotionBody: bodies.deleteData(id); break;
        case Physical_MotionJoint: joints.deleteData(id); break;
        case Physical_MotionCoupling: couplings.deleteData(id); break;
        case Physical_MotionDrive: drives.deleteData(id); break;
        case Physical_MotionScenario:
            scenarios.deleteData(id);
            solvedResults.erase(id);
            break;
        case Physical_MotionMarker: markers.deleteData(id); break;
        case Physical_MotionVectorForce: forceElements.deleteData(id); break;
        case Physical_MotionContact: contacts.deleteData(id); break;
        case Physical_MotionSpring: springs.deleteData(id); break;
        case Physical_MotionSensor: sensors.deleteData(id); break;
        case Physical_MotionController: controllers.deleteData(id); break;
        case Physical_MotionAutoFlex:
            autoFlexes.deleteData(id);
            inspectedModes.erase(id);
            break;
        case Physical_MotionControlInput: controlInputs.deleteData(id); break;
        case Physical_MotionElectroImport: electroImports.deleteData(id); break;
        case Physical_MotionElectroExport: electroExports.deleteData(id); break;
        case Physical_MotionHydraulic: hydraulics.deleteData(id); break;
        case Physical_MotionRL: rls.deleteData(id); break;
        default: break;
        }
    }

    void MotionModelRecord::deleteAllMotionByType(MxFunctions::PhysicalFieldType type)
    {
        for (int id : getAllMotionIDs(type))
            relationMap.deleteMapRelation({type, id});
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody: bodies.deleteAll(); break;
        case Physical_MotionJoint: joints.deleteAll(); break;
        case Physical_MotionCoupling: couplings.deleteAll(); break;
        case Physical_MotionDrive: drives.deleteAll(); break;
        case Physical_MotionScenario:
            scenarios.deleteAll();
            solvedResults.clear();
            break;
        case Physical_MotionMarker: markers.deleteAll(); break;
        case Physical_MotionVectorForce: forceElements.deleteAll(); break;
        case Physical_MotionContact: contacts.deleteAll(); break;
        case Physical_MotionSpring: springs.deleteAll(); break;
        case Physical_MotionSensor: sensors.deleteAll(); break;
        case Physical_MotionController: controllers.deleteAll(); break;
        case Physical_MotionAutoFlex:
            autoFlexes.deleteAll();
            inspectedModes.clear();
            break;
        case Physical_MotionControlInput: controlInputs.deleteAll(); break;
        case Physical_MotionElectroImport: electroImports.deleteAll(); break;
        case Physical_MotionElectroExport: electroExports.deleteAll(); break;
        case Physical_MotionHydraulic: hydraulics.deleteAll(); break;
        case Physical_MotionRL: rls.deleteAll(); break;
        default: break;
        }
    }

    MotionModelStore& MotionModelStore::instance()
    {
        static MotionModelStore s_store;
        return s_store;
    }

    MotionModelRecord& MotionModelStore::record(int modelID)
    {
        auto& ptr = m_records[modelID];
        if (!ptr)
            ptr = std::make_unique<MotionModelRecord>();
        return *ptr;
    }

    MotionModelRecord* MotionModelStore::findRecord(int modelID)
    {
        const auto it = m_records.find(modelID);
        return it != m_records.end() ? it->second.get() : nullptr;
    }

    const MotionModelRecord* MotionModelStore::findRecord(int modelID) const
    {
        const auto it = m_records.find(modelID);
        return it != m_records.end() ? it->second.get() : nullptr;
    }

    void MotionModelStore::clearModel(int modelID)
    {
        if (auto* rec = findRecord(modelID))
            rec->clearAll();
    }

    void MotionModelStore::removeModel(int modelID)
    {
        m_records.erase(modelID);
    }

    void MotionModelStore::rebindClearedModel(int oldModelID, int newModelID)
    {
        m_records.erase(oldModelID);
        if (newModelID >= 0)
            m_records.erase(newModelID);
    }

    QByteArray MotionModelStore::serializeModel(int modelID) const
    {
        const bool onMainThread = (!qApp || QThread::currentThread() == qApp->thread());
        ModelData::mModelData* modelDataPtr = nullptr;
        if (auto* vmm = MechPreData::mViewportModelManager::getInstance()) {
            if (auto* vm = vmm->getViewportModel(modelID))
                modelDataPtr = vm->getModelData();
        }

        const auto* rec = findRecord(modelID);
        const bool hasMotionEntities = (rec && rec->hasAnyData());
        bool hasCadTransforms = rec
            && !rec->extDoc.root.value(QStringLiteral("motionData")).toObject()
                    .value(QStringLiteral("cadPartWorldTransforms")).toArray().isEmpty();
        if (!hasMotionEntities && !hasCadTransforms && onMainThread && modelDataPtr) {
            auto& ensuredRec = const_cast<MotionModelStore*>(this)->record(modelID);
            if (captureCadAssemblyTransforms(modelDataPtr, ensuredRec)) {
                rec = &ensuredRec;
                hasCadTransforms = true;
            }
        }
        if (!rec || (!hasMotionEntities && !hasCadTransforms))
            return {};

        auto* mutableRec = const_cast<MotionModelRecord*>(rec);
        QString mxcaeWritePath;
        if (auto* ioMgr = MechIOFile::mIOFileManager::getInstance())
            mxcaeWritePath = ioMgr->getWriteMxcaeFileName().trimmed();

        // 注意：mOMxCaeFile 在后台写线程执行，仅在主线程才调用 GeoEngine 刷新几何签名，后台写线程直接使用主线程已维护好的 extDoc
        if (modelDataPtr && onMainThread) {
            if (hasMotionEntities)
                syncRecordToDocument(modelDataPtr, *mutableRec);
            else
                captureCadAssemblyTransforms(modelDataPtr, *mutableRec);
        }

        const bool writingMxcaeToDisk = !mxcaeWritePath.isEmpty();
        if (writingMxcaeToDisk && hasMotionEntities)
        {
            mutableRec->lastProjectOrJsonPath = mxcaeWritePath;
            const QString companionJsonPath = MotionResultArchive::companionMotionJsonPath(mxcaeWritePath);
            if (!companionJsonPath.isEmpty())
            {
                prepareCompanionCadReference(onMainThread ? modelDataPtr : nullptr,
                                             *mutableRec,
                                             companionJsonPath,
                                             /*portableCopyOrExport=*/false);
            }
        }

        // 保存 .mxcae 时将大体积结果剥离至同目录独立 *.mxmres，保持 .mxcae 轻量秒存与跨版本零错位
        MechMotionData::ScopedOmitInlineScenarioResult omitGuard(writingMxcaeToDisk);

        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        QDataStream out(&buf);
        out.setVersion(QDataStream::Qt_5_13);

        out << kMotionPayloadMagic << kMotionPayloadVersion;
        out << mutableRec->bodies;
        out << mutableRec->joints;
        out << mutableRec->couplings;
        out << mutableRec->drives;
        out << mutableRec->scenarios;
        out << mutableRec->markers;
        out << mutableRec->forceElements;
        out << mutableRec->contacts;
        out << mutableRec->springs;
        out << mutableRec->sensors;
        out << mutableRec->controllers;
        out << mutableRec->autoFlexes;
        out << mutableRec->controlInputs;
        out << mutableRec->electroImports;
        out << mutableRec->electroExports;
        out << mutableRec->hydraulics;
        out << mutableRec->rls;
        out << mutableRec->relationMap;

        const QByteArray jsonBytes = QJsonDocument(rec->extDoc.root).toJson(QJsonDocument::Compact);
        out << jsonBytes;
        out << rec->extDoc.bodyPartBindings;
        out << rec->extDoc.baseDirectory;
        out << rec->embeddedAssets;

        if (writingMxcaeToDisk && hasMotionEntities)
        {
            // 1) 自动同步同目录自描述伴生运动模型备份 (*.motion.json)，抵御未来底座几何/装配树升级导致 .mxcae 二进制不兼容
            const QString companionJson = MotionResultArchive::companionMotionJsonPath(mxcaeWritePath);
            if (!companionJson.isEmpty())
            {
                QString ignoreErr;
                if (!MotionOcc::writeNativeMotionDocument(companionJson, mutableRec->extDoc, ignoreErr, false))
                {
                    // 半成品草稿工程（如尚未选全两端运动副时按 Ctrl+S）同样使用原子写盘保留完整 JSON 备份
                    QSaveFile rawBackup(companionJson);
                    if (rawBackup.open(QIODevice::WriteOnly))
                    {
                        rawBackup.write(QJsonDocument(mutableRec->extDoc.root).toJson(QJsonDocument::Indented));
                        rawBackup.commit();
                    }
                }
            }
            // 2) 若当前模型已有求解结果，同步写出同目录独立 TLV 分块结果库 (*.mxmres)
            if (MotionResultArchive::hasSolvedResults(*mutableRec))
            {
                const QString companionRes = MotionResultArchive::companionResultPath(mxcaeWritePath);
                if (!companionRes.isEmpty())
                    MotionResultArchive::saveToFile(companionRes, onMainThread ? modelDataPtr : nullptr, *mutableRec);
            }
        }
        return bytes;
    }

    void MotionModelStore::deserializeModel(int modelID, const QByteArray& payload)
    {
        auto& rec = record(modelID);
        rec.clearAll();
        if (payload.isEmpty())
            return;

        QString mxcaeReadPath;
        if (auto* ioMgr = MechIOFile::mIOFileManager::getInstance())
            mxcaeReadPath = ioMgr->getReadMxcaeFileName().trimmed();
        if (!mxcaeReadPath.isEmpty())
        {
            rec.lastProjectOrJsonPath = mxcaeReadPath;
            rec.pendingCompanionMount = true;
        }

        QDataStream in(payload);
        in.setVersion(QDataStream::Qt_5_13);

        quint32 magic = 0, version = 0;
        in >> magic >> version;
        if (in.status() != QDataStream::Ok || magic != kMotionPayloadMagic || version == 0 || version > kMotionPayloadVersion)
            return;

        in >> rec.bodies;
        in >> rec.joints;
        in >> rec.couplings;
        in >> rec.drives;
        in >> rec.scenarios;
        in >> rec.markers;
        in >> rec.forceElements;
        in >> rec.contacts;
        in >> rec.springs;
        in >> rec.sensors;
        in >> rec.controllers;
        in >> rec.autoFlexes;
        in >> rec.controlInputs;
        in >> rec.electroImports;
        in >> rec.electroExports;
        in >> rec.hydraulics;
        in >> rec.rls;
        in >> rec.relationMap;

        QByteArray jsonBytes;
        in >> jsonBytes;
        if (!jsonBytes.isEmpty()) {
            QJsonParseError err;
            const auto doc = QJsonDocument::fromJson(jsonBytes, &err);
            if (err.error == QJsonParseError::NoError && doc.isObject())
                rec.extDoc.root = doc.object();
        }
        in >> rec.extDoc.bodyPartBindings;
        in >> rec.extDoc.baseDirectory;
        in >> rec.embeddedAssets;
        rec.sourceCadFilePath = resolveSourceCadPath(rec);

        if (!rec.embeddedAssets.isEmpty()) {
            rec.extDoc.projectAssetDirectory = std::make_shared<QTemporaryDir>();
            if (rec.extDoc.projectAssetDirectory->isValid()) {
                for (auto it = rec.embeddedAssets.cbegin(); it != rec.embeddedAssets.cend(); ++it) {
                    const QString targetPath = QDir(rec.extDoc.projectAssetDirectory->path()).filePath(it.key());
                    QFile f(targetPath);
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write(it.value());
                        f.close();
                        rec.extDoc.projectAssetNames.insert(it.key());
                    }
                }
            }
        }
    }

    bool MotionModelStore::mountCompanionResultsAndRebind(int modelID,
                                                          const QString& projectOrJsonPath,
                                                          QVector<int>* outLoadedScenarioIds)
    {
        auto* rec = findRecord(modelID);
        if (!rec)
            return false;

        ModelData::mModelData* md = nullptr;
        MechPreData::mViewportModel* vm = nullptr;
        if (auto* vmm = MechPreData::mViewportModelManager::getInstance()) {
            vm = vmm->getViewportModel(modelID);
            if (vm)
                md = vm->getModelData();
        }

        QString path = projectOrJsonPath.trimmed();
        if (path.isEmpty())
            path = rec->lastProjectOrJsonPath.trimmed();
        if (path.isEmpty() && vm)
            path = vm->getMxcaePath().trimmed();
        if (!path.isEmpty())
            rec->lastProjectOrJsonPath = path;

        if (vm && path.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive) && vm->getMxcaePath().trimmed().isEmpty())
            vm->setMxcaePath(path);

        if (md)
        {
            bool partTableChanged = false;
            const bool restoredPose = restoreCadAssemblyTransforms(md, *rec, &partTableChanged);
            reconcileAssemblyPartBindings(md, *rec);
#ifndef MX_MOTION_OCC_COMPAT
            if (vm && vm->getPreRenderWidget() && vm->getPreRenderWidget()->getPreRender())
            {
                auto preRender = vm->getPreRenderWidget()->getPreRender();
                if (auto* meshData = md->getMeshData())
                {
                    for (int pid : meshData->getAllPartIds())
                        preRender->setModelMat(pid, glm::mat4(1.0f));
                    preRender->updateModelMatrix();
                }
                if (restoredPose || partTableChanged)
                    vm->updateAllModelOperate();
            }
#else
            Q_UNUSED(restoredPose);
            Q_UNUSED(partTableChanged);
#endif
        }

        if (path.isEmpty())
            return false;

        const QString resPath = MotionResultArchive::companionResultPath(path);
        if (resPath.isEmpty() || !QFileInfo::exists(resPath))
            return false;

        return MotionResultArchive::loadFromFile(resPath, md, *rec, outLoadedScenarioIds);
    }

    namespace
    {
        QString formatPathForTargetDir(const QDir& targetDir, const QString& absFilePath)
        {
            const QString cleanTarget = QDir::fromNativeSeparators(targetDir.absolutePath());
            const QString cleanFile = QDir::fromNativeSeparators(QFileInfo(absFilePath).absoluteFilePath());
            if (cleanTarget.size() >= 2 && cleanFile.size() >= 2
                && cleanTarget[1] == QLatin1Char(':') && cleanFile[1] == QLatin1Char(':')
                && cleanTarget[0].toLower() != cleanFile[0].toLower())
            {
                return cleanFile; // 跨盘符写规范绝对路径
            }
            return QDir::fromNativeSeparators(targetDir.relativeFilePath(cleanFile));
        }

        QString companionFileStem(const QString& targetJsonOrMxcaePath)
        {
            QString fn = QFileInfo(targetJsonOrMxcaePath).fileName();
            if (fn.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                fn.chop(12);
            else if (fn.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
                fn.chop(9);
            else if (fn.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
                fn.chop(6);
            else if (fn.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                fn.chop(5);
            return fn.trimmed().isEmpty() ? QStringLiteral("motion_model") : fn.trimmed();
        }
    }

    QString MotionModelStore::resolveSourceCadPath(const MotionModelRecord& rec)
    {
        const auto checkRef = [&](const QString& rawRef) -> QString {
            const QString trimmed = rawRef.trimmed();
            if (trimmed.isEmpty())
                return {};
            if (QFileInfo(trimmed).isAbsolute() && QFileInfo::exists(trimmed))
                return QFileInfo(trimmed).absoluteFilePath();
            if (!rec.extDoc.baseDirectory.trimmed().isEmpty())
            {
                const QString direct = rec.extDoc.assetPath(trimmed);
                if (QFileInfo::exists(direct))
                    return QFileInfo(direct).absoluteFilePath();
                const QString parentCand = QDir(rec.extDoc.baseDirectory).filePath(QStringLiteral("../") + trimmed);
                if (QFileInfo::exists(parentCand))
                    return QFileInfo(parentCand).absoluteFilePath();
            }
            if (!rec.lastProjectOrJsonPath.trimmed().isEmpty())
            {
                const QDir projDir = QFileInfo(rec.lastProjectOrJsonPath).absoluteDir();
                const QString projCand = projDir.filePath(trimmed);
                if (QFileInfo::exists(projCand))
                    return QFileInfo(projCand).absoluteFilePath();
            }
            return {};
        };

        if (const QString p = checkRef(rec.sourceCadFilePath); !p.isEmpty())
            return p;
        const QJsonObject gx = rec.extDoc.root.value(QStringLiteral("geometryExchange")).toObject();
        if (const QString p = checkRef(gx.value(QStringLiteral("sourceCadHint")).toString()); !p.isEmpty())
            return p;
        if (const QString p = checkRef(gx.value(QStringLiteral("stepFile")).toString()); !p.isEmpty())
            return p;
        const QJsonObject gn = rec.extDoc.root.value(QStringLiteral("generatorNotes")).toObject();
        if (const QString p = checkRef(gn.value(QStringLiteral("geometryBinding")).toObject()
                                         .value(QStringLiteral("stepFile")).toString()); !p.isEmpty())
            return p;
        if (const QString p = checkRef(gn.value(QStringLiteral("requiredCadFile")).toString()); !p.isEmpty())
            return p;
        return {};
    }

    bool MotionModelStore::exportModelStepSync(ModelData::mModelData* md,
                                               const QString& dstStepPath,
                                               int maxFaces,
                                               int timeoutMs)
    {
        return exportPartStepSync(md, dstStepPath, -1, maxFaces, timeoutMs);
    }

    bool MotionModelStore::exportPartStepSync(ModelData::mModelData* md, const QString& dstStepPath,
                                              int partId, int maxFaces, int timeoutMs)
    {
        if (!md || !md->getGeoEngineDataMgr() || dstStepPath.trimmed().isEmpty())
            return false;
        auto& eng = md->getGeoEngineDataMgr()->engine();
        try
        {
            const auto allFaces = eng.geoCalculate().getAllGeoID(2);
            const auto allSolids = eng.geoCalculate().getAllGeoID(3);
            if (allFaces.empty() && allSolids.empty())
                return false;
            if (maxFaces > 0 && static_cast<int>(allFaces.size()) > maxFaces)
                return false;

            const QFileInfo outFi(dstStepPath);
            QDir().mkpath(outFi.absolutePath());
            if (outFi.exists())
                QFile::remove(dstStepPath);

            EventDispatcher::mGeoExportRequest req;
            req.filePath = QDir::toNativeSeparators(outFi.absoluteFilePath()).toUtf8().constData();
            req.format = EventDispatcher::mGeoFileFormat::Step;
            req.targetUnit = EventDispatcher::mGeoLengthUnit::Millimeter;
            if (partId >= 0)
                req.partIds.push_back(partId);

            const auto handle = eng.dataExchange().exportGeometryAsync(req);
            if (!handle.isValid())
                return false;

            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < timeoutMs)
            {
                const auto info = eng.dataExchange().queryOperation(handle.operationId);
                if (info.found)
                {
                    if (info.state == EventDispatcher::mGeoDataExchangeTaskState::Succeeded)
                        return QFileInfo::exists(dstStepPath) && QFileInfo(dstStepPath).size() > 64;
                    if (info.state == EventDispatcher::mGeoDataExchangeTaskState::Failed
                        || info.state == EventDispatcher::mGeoDataExchangeTaskState::Cancelled)
                        return false;
                }
                QThread::msleep(15);
            }
            return false;
        }
        catch (...)
        {
            return false;
        }
    }

    void MotionModelStore::prepareCompanionCadReference(ModelData::mModelData* md,
                                                        MotionModelRecord& rec,
                                                        const QString& targetJsonOrMxcaePath,
                                                        bool portableCopyOrExport)
    {
        if (targetJsonOrMxcaePath.trimmed().isEmpty())
            return;

        const QFileInfo targetFi(targetJsonOrMxcaePath);
        const QDir targetDir = targetFi.absoluteDir();
        QDir().mkpath(targetDir.absolutePath());

        QString srcCad = resolveSourceCadPath(rec);
        if (!srcCad.isEmpty())
            rec.sourceCadFilePath = srcCad;

        // 先把非内嵌的外部 MNF / 网格文件路径改写为相对于新目标目录的路径（仅日常保存模式；显式导出模式交由 copyExchangeAssets 打包）
        if (!portableCopyOrExport && !rec.extDoc.baseDirectory.trimmed().isEmpty())
        {
            QJsonObject motion = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            bool motionChanged = false;
            const auto rewriteRelAsset = [&](const QString& col, const QString& field) {
                if (!motion.value(col).isArray())
                    return;
                QJsonArray arr = motion.value(col).toArray();
                bool colChanged = false;
                for (int i = 0; i < arr.size(); ++i)
                {
                    QJsonObject obj = arr[i].toObject();
                    const QString ref = obj.value(field).toString().trimmed();
                    if (ref.isEmpty() || (col == QLatin1String("importedMnfBodies") && rec.extDoc.projectAssetNames.contains(ref)))
                        continue;
                    const QString resolved = rec.extDoc.assetPath(ref);
                    if (QFileInfo::exists(resolved))
                    {
                        const QString newRef = formatPathForTargetDir(targetDir, resolved);
                        if (newRef != ref)
                        {
                            obj.insert(field, newRef);
                            arr[i] = obj;
                            colChanged = true;
                        }
                    }
                }
                if (colChanged)
                {
                    motion.insert(col, arr);
                    motionChanged = true;
                }
            };
            rewriteRelAsset(QStringLiteral("importedMnfBodies"), QStringLiteral("mnfFile"));
            rewriteRelAsset(QStringLiteral("autoFlexBodies"), QStringLiteral("meshFile"));
            if (motionChanged)
                rec.extDoc.root.insert(QStringLiteral("motionData"), motion);
        }

        QJsonObject gx = rec.extDoc.root.value(QStringLiteral("geometryExchange")).toObject();
        const QString stem = companionFileStem(targetJsonOrMxcaePath);

        // 未保存的自建装配以配合前的实体为准。普通保存也要将源几何带到工程目录。
        const bool nativeAssembly=QFileInfo(srcCad).dir().dirName().startsWith("MxMotion-assembly-");
        if (portableCopyOrExport || nativeAssembly)
        {
            const QString srcSuffix = QFileInfo(srcCad).suffix().toLower();
            const bool srcIsStep = !srcCad.isEmpty() && QFileInfo::exists(srcCad)
                && (srcSuffix == QLatin1String("step") || srcSuffix == QLatin1String("stp"));
            if (srcIsStep)
            {
                const auto source=QFileInfo(srcCad);
                const QString base=nativeAssembly?stem:source.completeBaseName();
                QString localName=base+"."+source.suffix();
                // 保存到含同名 STEP 的目录时绝不复用不同的模型，也不覆盖用户原件。
                auto sameFile=[&](const QString& destination) {
                    const auto other=QFileInfo(destination);
                    if(source.canonicalFilePath()==other.canonicalFilePath())return true;
                    if(source.size()!=other.size() || !other.isFile())return false;
                    QFile a(srcCad),b(destination);
                    if(!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly))return false;
                    while(!a.atEnd()) {
                        auto block=a.read(1024*1024);
                        if(block.isEmpty() || b.read(block.size())!=block)return false;
                    }
                    return b.atEnd() && a.error()==QFileDevice::NoError && b.error()==QFileDevice::NoError;
                };
                for(int serial=2;QFileInfo::exists(targetDir.filePath(localName)) && !sameFile(targetDir.filePath(localName));++serial)
                    localName=base+"-"+QString::number(serial)+"."+source.suffix();
                const auto dstStep=targetDir.filePath(localName);
                if(!QFileInfo::exists(dstStep) && !QFile::copy(srcCad,dstStep)) {
                    gx.remove("stepFile");
                    gx.remove("sourceCadHint");
                    rec.extDoc.root["geometryExchange"]=gx;
                    return;
                }
                gx.insert(QStringLiteral("stepFile"),localName);
                gx.remove("sourceCadHint");
                if(nativeAssembly)rec.sourceCadFilePath=QFileInfo(dstStep).absoluteFilePath();
            }
            else if (md)
            {
                const QString localName = stem + QStringLiteral(".step");
                const QString dstStep = targetDir.filePath(localName);
                if (exportModelStepSync(md, dstStep, /*maxFaces=*/-1, /*timeoutMs=*/30000))
                {
                    gx.insert(QStringLiteral("stepFile"), localName);
                    gx.insert(QStringLiteral("sourceCadHint"), QDir::fromNativeSeparators(dstStep));
                    rec.sourceCadFilePath = QFileInfo(dstStep).absoluteFilePath();
                }
            }
        }
        else
        {
            if (!srcCad.isEmpty() && QFileInfo::exists(srcCad))
            {
                // 日常保存 .mxcae：不重复复制大体积 STEP，直接写入相对新目录的路径（跨盘符写绝对路径）
                gx.insert(QStringLiteral("stepFile"), formatPathForTargetDir(targetDir, srcCad));
                gx.insert(QStringLiteral("sourceCadHint"), QDir::fromNativeSeparators(srcCad));
            }
            else if (md)
            {
                // 软件内纯自建几何（无外部源 STEP）：中小型几何（<=2500拓扑面）静默导出同目录 <工程名>.step 以便伴生 JSON 可独立恢复
                const QString localName = stem + QStringLiteral(".step");
                const QString dstStep = targetDir.filePath(localName);
                if (exportModelStepSync(md, dstStep, /*maxFaces=*/2500, /*timeoutMs=*/5000))
                {
                    gx.insert(QStringLiteral("stepFile"), localName);
                    gx.insert(QStringLiteral("sourceCadHint"), QDir::fromNativeSeparators(dstStep));
                    rec.sourceCadFilePath = QFileInfo(dstStep).absoluteFilePath();
                }
            }
        }

        // 同步刷新 geometryExchange.parts / bindings，确保对运动体绑定进行增删改后导出 JSON 不残留过期映射
        if (md && (!rec.extDoc.bodyPartBindings.isEmpty() || gx.value("instanceOrder")=="step"))
        {
            QJsonArray bindingsArr;
            QSet<int> usedPids;
            for (auto bit = rec.extDoc.bodyPartBindings.cbegin(); bit != rec.extDoc.bodyPartBindings.cend(); ++bit)
            {
                QJsonArray pidArr;
                for (int pid : bit.value())
                {
                    if (pid > 0)
                    {
                        pidArr.append(pid);
                        usedPids.insert(pid);
                    }
                }
                if (!pidArr.isEmpty())
                {
                    QJsonObject bObj;
                    bObj.insert(QStringLiteral("bodyId"), bit.key());
                    bObj.insert(QStringLiteral("partIds"), pidArr);
                    bindingsArr.append(bObj);
                }
            }
            // 含装配配合的交换模型保留完整实例顺序和源坐标。同名件不可按名称合并，未绑定的参考件也需要保留。
            const auto originalParts=gx.value(QStringLiteral("parts")).toArray();
            const bool preserveInstances=!originalParts.isEmpty() && (gx.value("instanceOrder")=="step" || rec.extDoc.root.contains("assemblyOffsets")
                || rec.extDoc.root.contains("assemblyPositions") || rec.extDoc.root.contains("assemblyDatums") || originalParts.first().toObject().contains("sourcePose"));
            QMap<QString, QJsonValue> prevColorsByName;
            for (const auto& oldPv : gx.value(QStringLiteral("parts")).toArray())
            {
                const auto oldPo = oldPv.toObject();
                if (!oldPo.contains(QStringLiteral("color")))
                    continue;
                for (const char* k : {"occurrence", "name"})
                {
                    const QString nm = oldPo.value(QLatin1String(k)).toString().trimmed();
                    if (!nm.isEmpty())
                        prevColorsByName.insert(nm, oldPo.value(QStringLiteral("color")));
                }
            }
            QJsonArray partsArr;
            QList<int> sortedPids = usedPids.values();
            std::sort(sortedPids.begin(), sortedPids.end());
            for (int pid : sortedPids)
            {
                const QString pname = md->getNameByPhyID(MxFunctions::Physical_Part, pid).trimmed();
                QJsonObject pObj;
                pObj.insert(QStringLiteral("partId"), pid);
                pObj.insert(QStringLiteral("name"), pname);
                pObj.insert(QStringLiteral("occurrence"), pname);
                if (prevColorsByName.contains(pname))
                {
                    pObj.insert(QStringLiteral("color"), prevColorsByName.value(pname));
                }
                else if (md->getMeshData())
                {
                    if (mPartData* part = md->getMeshData()->getPartData(pid))
                    {
                        const QColor col = part->getPartColor();
                        if (col.isValid())
                        {
                            pObj.insert(QStringLiteral("color"), QJsonArray{
                                std::round((col.redF()) * 10000.0) / 10000.0,
                                std::round((col.greenF()) * 10000.0) / 10000.0,
                                std::round((col.blueF()) * 10000.0) / 10000.0
                            });
                        }
                    }
                }
                partsArr.append(pObj);
            }
            if (!bindingsArr.isEmpty())
                gx.insert(QStringLiteral("bindings"), bindingsArr);
            if (preserveInstances && md->getMeshData() && md->getGeoEngineDataMgr())
            {
                auto instances=originalParts;
                QMap<int,int> order;
                auto& geometry=md->getGeoEngineDataMgr()->engine().geoCalculate();
                for(int id:md->getMeshData()->getAllPartIds()) {
                    if(geometry.getAllGeoIDByPart(id,3).empty() && geometry.getAllGeoIDByPart(id,2).empty()) continue;
                    const int slot=order.size()+1;
                    order.insert(id,slot);
                }
                if(order.size()==instances.size()) {
                    for(int i=0;i<instances.size();++i) {
                        auto instance=instances.at(i).toObject();
                        instance["partId"]=i+1;
                        instances[i]=instance;
                    }
                    QJsonArray mapped;
                    for(auto it=rec.extDoc.bodyPartBindings.cbegin();it!=rec.extDoc.bodyPartBindings.cend();++it) {
                        QJsonArray slotsInFile;
                        for(int pid:it.value()) if(order.contains(pid)) slotsInFile.append(order.value(pid));
                        if(!slotsInFile.isEmpty())mapped.append(QJsonObject{{"bodyId",it.key()},{"partIds",slotsInFile}});
                    }
                    gx.insert("bindings",mapped);gx.insert("parts",instances);
                    gx.insert("instanceOrder","step");
                }
            }
            else if (!partsArr.isEmpty())
                gx.insert(QStringLiteral("parts"), partsArr);
        }

        if(portableCopyOrExport)gx.remove("sourceCadHint");
        if (!gx.isEmpty())
        {
            if (!gx.contains(QStringLiteral("version")))
                gx.insert(QStringLiteral("version"), 1);
            rec.extDoc.root.insert(QStringLiteral("geometryExchange"), gx);
        }
        if (!portableCopyOrExport)
            rec.extDoc.baseDirectory = targetDir.absolutePath();
    }

    QString MotionModelStore::resolveRealPath(const QString& rawPath)
    {
        QString cleaned = QDir::fromNativeSeparators(rawPath.trimmed());
        if (cleaned.isEmpty())
            return {};

        // 1) 处理启动器 subst 虚拟盘符兜底环境变量（MXSIM_ASCII_ALIAS -> MXSIM_ALIAS_TARGET）
        const QString substAlias = QDir::fromNativeSeparators(qEnvironmentVariable("MXSIM_ASCII_ALIAS").trimmed());
        const QString substTarget = QDir::fromNativeSeparators(qEnvironmentVariable("MXSIM_ALIAS_TARGET").trimmed());
        if (!substAlias.isEmpty() && !substTarget.isEmpty()
            && cleaned.startsWith(substAlias, Qt::CaseInsensitive))
        {
            QString base = substTarget;
            if (!base.endsWith(QLatin1Char('/')))
                base += QLatin1Char('/');
            cleaned = base + cleaned.mid(substAlias.size());
        }

#ifdef _WIN32
        // 2) 解析 NTFS Junction 重解析点（例如中文安装目录启动器生成的 D:/.mxsim_junction_xxxx/WorkingDir -> D:/file/.../WorkingDir）
        const QString absClean = QDir::cleanPath(QFileInfo(cleaned).absoluteFilePath());
        QString probe = absClean;
        QStringList tailSegments;
        while (!probe.isEmpty() && !QFileInfo::exists(probe))
        {
            const QFileInfo fi(probe);
            const QString parent = QDir::cleanPath(fi.absolutePath());
            if (parent == probe || fi.fileName().isEmpty())
                break;
            tailSegments.prepend(fi.fileName());
            probe = parent;
        }
        if (!probe.isEmpty() && QFileInfo::exists(probe))
        {
            const std::wstring wProbe = QDir::toNativeSeparators(probe).toStdWString();
            HANDLE h = CreateFileW(
                wProbe.c_str(),
                0,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS,
                nullptr);
            if (h != INVALID_HANDLE_VALUE)
            {
                wchar_t buf[4096] = {};
                const DWORD len = GetFinalPathNameByHandleW(h, buf, 4096, FILE_NAME_NORMALIZED);
                CloseHandle(h);
                if (len > 0 && len < 4096)
                {
                    QString finalPath = QString::fromWCharArray(buf, static_cast<int>(len));
                    if (finalPath.startsWith(QStringLiteral("\\\\?\\UNC\\"), Qt::CaseInsensitive))
                        finalPath = QStringLiteral("\\\\") + finalPath.mid(8);
                    else if (finalPath.startsWith(QStringLiteral("\\\\?\\")))
                        finalPath = finalPath.mid(4);
                    finalPath = QDir::fromNativeSeparators(finalPath);
                    for (const QString& seg : tailSegments)
                        finalPath = QDir(finalPath).filePath(seg);
                    return QDir::cleanPath(finalPath);
                }
            }
        }
        return absClean;
#else
        const QString canon = QFileInfo(cleaned).canonicalFilePath();
        return canon.isEmpty() ? QDir::cleanPath(QFileInfo(cleaned).absoluteFilePath()) : QDir::fromNativeSeparators(canon);
#endif
    }

    void MotionModelStore::normalizeApplicationWorkingDirectories()
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        if (appDir.isEmpty())
            return;

        const QString realInstallRoot = resolveRealPath(QDir(appDir + QStringLiteral("/..")).absolutePath());
        const QString defaultRealWorkDir = resolveRealPath(QDir(appDir + QStringLiteral("/../WorkingDir")).absolutePath());
        const QString defaultRealLogDir = resolveRealPath(QDir(appDir + QStringLiteral("/../LogFiles")).absolutePath());
        if (!defaultRealWorkDir.isEmpty())
            QDir().mkpath(defaultRealWorkDir);
        if (!defaultRealLogDir.isEmpty())
            QDir().mkpath(defaultRealLogDir);

        // 判断某个历史默认目录是否属于“另一份软件拷贝残留的默认 WorkingDir”（例如从 E:/codex/.../dist 拷到 D:/.../MxMotion 后原 E: 目录仍存在）
        auto isStaleForeignDefaultWorkDir = [&](const QString& candidateReal) -> bool {
            if (candidateReal.isEmpty() || realInstallRoot.isEmpty())
                return false;
            const QFileInfo fi(candidateReal);
            if (fi.fileName().compare(QStringLiteral("WorkingDir"), Qt::CaseInsensitive) != 0)
                return false;
            const QString candParent = QDir::cleanPath(fi.absolutePath());
            if (candParent.compare(QDir::cleanPath(realInstallRoot), Qt::CaseInsensitive) == 0)
                return false;
            // 若该上级目录下同时存在 bin 或 ConfigFiles，说明它是另一处软件发布包根目录残留过来的默认 WorkingDir
            return QFileInfo::exists(candParent + QStringLiteral("/bin"))
                || QFileInfo::exists(candParent + QStringLiteral("/ConfigFiles"));
        };

        auto normalizeWorkPath = [&](const QString& rawVal) -> QString {
            const QString trimmed = rawVal.trimmed();
            if (trimmed.isEmpty())
                return defaultRealWorkDir;
            if (QDir::isRelativePath(trimmed))
            {
                const QString cand = resolveRealPath(QDir(appDir).filePath(trimmed));
                return (!cand.isEmpty() && QFileInfo::exists(cand)) ? cand : defaultRealWorkDir;
            }
            if (!QFileInfo::exists(trimmed))
                return defaultRealWorkDir;
            const QString realP = resolveRealPath(trimmed);
            if (realP.isEmpty() || isStaleForeignDefaultWorkDir(realP))
                return defaultRealWorkDir;
            return realP;
        };

        const QString iniPath = QDir(appDir + QStringLiteral("/../Setting")).filePath(QStringLiteral("Settings.ini"));
        QSettings settings(iniPath, QSettings::IniFormat);
        const QString rawIniWd = settings.value(QStringLiteral("WorkingDir/WorkingDir")).toString().trimmed();
        auto* cfg = MAppConfiguration::mAppConfiguration::getInstance();

        // 若用户在“工作目录”面板改过自定义路径，优先采纳 Settings.ini；否则统一归口到真实安装根下的 WorkingDir
        QString targetWorkDir = !rawIniWd.isEmpty()
            ? normalizeWorkPath(rawIniWd)
            : (cfg ? normalizeWorkPath(cfg->_workingDir) : defaultRealWorkDir);
        if (targetWorkDir.isEmpty())
            targetWorkDir = defaultRealWorkDir;
        if (!targetWorkDir.isEmpty())
            QDir().mkpath(targetWorkDir);

        const bool silentTest = qApp && qApp->property("mxmotion_silent_ui").toBool();
        if (!silentTest && !targetWorkDir.isEmpty())
        {
            if (rawIniWd != targetWorkDir)
                settings.setValue(QStringLiteral("WorkingDir/WorkingDir"), targetWorkDir);
        }

        // 同步清理 Settings.ini [recent] 中曾由 .mxsim_junction_ 别名写入的历史路径
        settings.beginGroup(QStringLiteral("recent"));
        const QStringList recentKeys = settings.childKeys();
        for (const QString& rk : recentKeys)
        {
            const QString rv = settings.value(rk).toString().trimmed();
            if (rv.contains(QStringLiteral(".mxsim_junction_"), Qt::CaseInsensitive) && QFileInfo::exists(rv))
            {
                const QString realRv = resolveRealPath(rv);
                if (!realRv.isEmpty())
                    settings.setValue(rk, realRv);
            }
        }
        settings.endGroup();
        settings.sync();

        if (cfg)
        {
            if (!targetWorkDir.isEmpty())
                cfg->_workingDir = targetWorkDir;
            if (!defaultRealLogDir.isEmpty()
                && (cfg->_logFileDir.trimmed().isEmpty()
                    || !QFileInfo::exists(cfg->_logFileDir)
                    || cfg->_logFileDir.contains(QStringLiteral(".mxsim_junction_"), Qt::CaseInsensitive)
                    || QDir::cleanPath(resolveRealPath(cfg->_logFileDir)).compare(QDir::cleanPath(defaultRealLogDir), Qt::CaseInsensitive) != 0))
            {
                cfg->_logFileDir = defaultRealLogDir;
            }

            const QString curRecent = cfg->_recentDir.trimmed();
            if (curRecent.isEmpty() || !QFileInfo::exists(curRecent))
            {
                cfg->_recentDir = targetWorkDir;
            }
            else
            {
                const QString realRecent = resolveRealPath(curRecent);
                cfg->_recentDir = isStaleForeignDefaultWorkDir(realRecent) ? targetWorkDir : realRecent;
            }
        }

        // 同步修正 ConfigFiles/mxcaefile.config 中的 *MXWORKINGDIR / *MXRECENTDIR / *MXLOGFILEDIR，确保两套配置文件完全一致
        if (!silentTest && !targetWorkDir.isEmpty())
        {
            const QString mxConfigPath = QDir(appDir + QStringLiteral("/../ConfigFiles")).filePath(QStringLiteral("mxcaefile.config"));
            QFile cf(mxConfigPath);
            if (cf.exists() && cf.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                const QString content = QString::fromUtf8(cf.readAll());
                cf.close();
                QStringList lines = content.split(QRegularExpression(QStringLiteral("[\r\n]+")), QString::SkipEmptyParts);
                bool changed = false;
                for (QString& line : lines)
                {
                    const QString simp = line.trimmed();
                    if (simp.startsWith(QStringLiteral("*MXWORKINGDIR")))
                    {
                        const QString newLine = QStringLiteral("*MXWORKINGDIR = %1").arg(targetWorkDir);
                        if (simp != newLine) { line = newLine; changed = true; }
                    }
                    else if (simp.startsWith(QStringLiteral("*MXRECENTDIR")))
                    {
                        const QString desiredRecent = (cfg && !cfg->_recentDir.isEmpty()) ? cfg->_recentDir : targetWorkDir;
                        const QString newLine = QStringLiteral("*MXRECENTDIR = %1").arg(desiredRecent);
                        if (simp != newLine) { line = newLine; changed = true; }
                    }
                    else if (simp.startsWith(QStringLiteral("*MXLOGFILEDIR")) && !defaultRealLogDir.isEmpty())
                    {
                        const QString newLine = QStringLiteral("*MXLOGFILEDIR = %1").arg(defaultRealLogDir);
                        if (simp != newLine) { line = newLine; changed = true; }
                    }
                }
                if (changed)
                {
                    QSaveFile outCf(mxConfigPath);
                    if (outCf.open(QIODevice::WriteOnly))
                    {
                        outCf.write((lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8());
                        outCf.commit();
                    }
                }
            }
        }
    }

    QByteArray MotionStreamParticipant::serializeModel(int modelID) const
    {
        return MotionModelStore::instance().serializeModel(modelID);
    }

    void MotionStreamParticipant::deserializeModel(int modelID, const QByteArray& payload)
    {
        MotionModelStore::instance().deserializeModel(modelID, payload);
    }

    void MotionStreamParticipant::clearModel(int modelID)
    {
        MotionModelStore::instance().clearModel(modelID);
    }
}
