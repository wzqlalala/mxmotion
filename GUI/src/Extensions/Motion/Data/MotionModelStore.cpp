#include "MotionModelStore.h"
#include "MotionJsonBridge.h"
#include "mMotionDataOutStream.h"
#include "mMotionDataInStream.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>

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
        inspectedModes.clear();
        embeddedAssets.clear();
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
        const auto* rec = findRecord(modelID);
        if (!rec || !rec->hasAnyData())
            return {};

        auto* mutableRec = const_cast<MotionModelRecord*>(rec);
        if (auto* vmm = MechPreData::mViewportModelManager::getInstance()) {
            if (auto* vm = vmm->getViewportModel(modelID)) {
                if (auto* md = vm->getModelData())
                    syncRecordToDocument(md, *mutableRec);
            }
        }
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
        return bytes;
    }

    void MotionModelStore::deserializeModel(int modelID, const QByteArray& payload)
    {
        auto& rec = record(modelID);
        rec.clearAll();
        if (payload.isEmpty())
            return;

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
