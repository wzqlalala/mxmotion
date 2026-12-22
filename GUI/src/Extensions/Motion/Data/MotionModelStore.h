#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionRelationMap.h"
#include "mModelData.h"
#include "mWorkbenchExtensionProvider.h"

#include "mMotionBodyManager.h"
#include "mMotionBody.h"
#include "mMotionJointManager.h"
#include "mMotionJointBase.h"
#include "mMotionCouplingManager.h"
#include "mMotionCouplingBase.h"
#include "mMotionDriveManager.h"
#include "mMotionDriveBase.h"
#include "mMotionScenarioManager.h"
#include "mMotionScenario.h"
#include "mMotionMarkerManager.h"
#include "mMotionMarker.h"
#include "mMotionForceElementManager.h"
#include "mMotionForceElement.h"
#include "mMotionContactManager.h"
#include "mMotionContact.h"
#include "mMotionSpringManager.h"
#include "mMotionSpringBase.h"
#include "mMotionSensorManager.h"
#include "mMotionSensorBase.h"
#include "mMotionControllerManager.h"
#include "mMotionControllerBase.h"
#include "mMotionAutoFlexManager.h"
#include "mMotionAutoFlex.h"
#include "mMotionControlInputManager.h"
#include "mMotionControlInput.h"
#include "mMotionElectroImportManager.h"
#include "mMotionElectroImport.h"
#include "mMotionElectroExportManager.h"
#include "mMotionElectroExport.h"
#include "mMotionHydraulicManager.h"
#include "mMotionHydraulic.h"
#include "mMotionRLManager.h"
#include "mMotionRL.h"

#include "NativeMotionDocument.h"
#include "RigidMotion.h"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>
#include <map>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace MxMotionExt
{
    struct MotionModelRecord
    {
        MotionModelRecord() = default;
        MotionModelRecord(const MotionModelRecord&) = delete;
        MotionModelRecord& operator=(const MotionModelRecord&) = delete;
        MechMotionData::mMotionBodyManager bodies;
        MechMotionData::mMotionJointManager joints;
        MechMotionData::mMotionCouplingManager couplings;
        MechMotionData::mMotionDriveManager drives;
        MechMotionData::mMotionScenarioManager scenarios;
        MechMotionData::mMotionMarkerManager markers;
        MechMotionData::mMotionForceElementManager forceElements;
        MechMotionData::mMotionContactManager contacts;
        MechMotionData::mMotionSpringManager springs;
        MechMotionData::mMotionSensorManager sensors;
        MechMotionData::mMotionControllerManager controllers;
        MechMotionData::mMotionAutoFlexManager autoFlexes;
        MechMotionData::mMotionControlInputManager controlInputs;
        MechMotionData::mMotionElectroImportManager electroImports;
        MechMotionData::mMotionElectroExportManager electroExports;
        MechMotionData::mMotionHydraulicManager hydraulics;
        MechMotionData::mMotionRLManager rls;

        MotionRelationMap relationMap;
        mutable MotionHybridMapRelation hybridRelationMap{nullptr, &relationMap};
        MotionOcc::NativeMotionDocument extDoc;
        QJsonObject jsonBaseline;
        std::map<int, std::shared_ptr<MotionOcc::RigidResult>> solvedResults;
        std::map<int, std::shared_ptr<MotionOcc::NativeMotionInput>> solvedInputs;
        std::map<int, MotionOcc::RigidFlexResult> inspectedModes;
        struct Run {
            std::shared_ptr<MotionOcc::RigidResult> result;
            std::shared_ptr<MotionOcc::NativeMotionInput> input;
        };
        struct Edit {
            MotionOcc::NativeMotionDocument before, after;
            QString label;
        };
        std::vector<Run> history;
        std::vector<Edit> undoEdits, redoEdits;
        QMap<QString, QByteArray> embeddedAssets;
        struct CachedPartBBoxSig
        {
            QString name;
            QVector3D center;
            QVector3D span;
            bool valid = false;
        };
        QMap<int, CachedPartBBoxSig> partBBoxSigCache;
        QString sourceCadFilePath;
        QString lastProjectOrJsonPath;
        bool pendingCompanionMount = false;

        MX_EXT_MOTION_EXPORT void clearAll();
        MX_EXT_MOTION_EXPORT bool hasAnyData() const;

        MX_EXT_MOTION_EXPORT bool isExistMotionName(MxFunctions::PhysicalFieldType type, const QString& name) const;
        MX_EXT_MOTION_EXPORT QString createMotionName(MxFunctions::PhysicalFieldType type, const QString& prefix) const;
        MX_EXT_MOTION_EXPORT QStringList getAllMotionNames(MxFunctions::PhysicalFieldType type) const;
        MX_EXT_MOTION_EXPORT std::vector<int> getAllMotionIDs(MxFunctions::PhysicalFieldType type) const;
        MX_EXT_MOTION_EXPORT QString getMotionNameByID(MxFunctions::PhysicalFieldType type, int id) const;
        MX_EXT_MOTION_EXPORT int getMotionIDByName(MxFunctions::PhysicalFieldType type, const QString& name) const;
        MX_EXT_MOTION_EXPORT void resetMotionName(MxFunctions::PhysicalFieldType type, const QString& oldName, const QString& newName);
        MX_EXT_MOTION_EXPORT int copyMotionField(MxFunctions::PhysicalFieldType type, int id);
        MX_EXT_MOTION_EXPORT void deleteMotionByID(MxFunctions::PhysicalFieldType type, int id);
        MX_EXT_MOTION_EXPORT void deleteAllMotionByType(MxFunctions::PhysicalFieldType type);

        template<typename T>
        T& getMotionManager()
        {
            if constexpr (std::is_same_v<T, MechMotionData::mMotionBodyManager>) return bodies;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionJointManager>) return joints;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionCouplingManager>) return couplings;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionDriveManager>) return drives;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionScenarioManager>) return scenarios;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionMarkerManager>) return markers;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionForceElementManager>) return forceElements;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionContactManager>) return contacts;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionSpringManager>) return springs;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionSensorManager>) return sensors;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionControllerManager>) return controllers;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionAutoFlexManager>) return autoFlexes;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionControlInputManager>) return controlInputs;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionElectroImportManager>) return electroImports;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionElectroExportManager>) return electroExports;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionHydraulicManager>) return hydraulics;
            else if constexpr (std::is_same_v<T, MechMotionData::mMotionRLManager>) return rls;
            else static_assert(sizeof(T) == 0, "Not a MechMotionData manager");
        }
    };

    class MotionModelStore
    {
    public:
        MotionModelStore(const MotionModelStore&) = delete;
        MotionModelStore& operator=(const MotionModelStore&) = delete;

        MX_EXT_MOTION_EXPORT static MotionModelStore& instance();

        MX_EXT_MOTION_EXPORT MotionModelRecord& record(int modelID);
        MotionModelRecord& ensure(int modelID) { return record(modelID); }
        MotionModelRecord& ensure(ModelData::mModelData* model) { return record(model ? model->getModelDataID() : 0); }
        MX_EXT_MOTION_EXPORT MotionModelRecord* findRecord(int modelID);
        MX_EXT_MOTION_EXPORT const MotionModelRecord* findRecord(int modelID) const;

        MX_EXT_MOTION_EXPORT void clearModel(int modelID);
        MX_EXT_MOTION_EXPORT void removeModel(int modelID);
        MX_EXT_MOTION_EXPORT void rebindClearedModel(int oldModelID, int newModelID);

        MX_EXT_MOTION_EXPORT QByteArray serializeModel(int modelID) const;
        MX_EXT_MOTION_EXPORT void deserializeModel(int modelID, const QByteArray& payload);

        // 校验/重绑装配树升级后的部件 ID，并自动挂载同目录伴生结果文件 (*.mxmres)
        MX_EXT_MOTION_EXPORT bool mountCompanionResultsAndRebind(int modelID,
                                                                 const QString& projectOrJsonPath = {},
                                                                 QVector<int>* outLoadedScenarioIds = nullptr);

        MX_EXT_MOTION_EXPORT static QString resolveSourceCadPath(const MotionModelRecord& rec);
        MX_EXT_MOTION_EXPORT static bool exportModelStepSync(ModelData::mModelData* md,
                                                             const QString& dstStepPath,
                                                             int maxFaces = -1,
                                                             int timeoutMs = 15000);
        static bool exportPartStepSync(ModelData::mModelData* md, const QString& dstStepPath,
                                       int partId, int maxFaces, int timeoutMs);
        MX_EXT_MOTION_EXPORT static void prepareCompanionCadReference(ModelData::mModelData* md,
                                                                      MotionModelRecord& rec,
                                                                      const QString& targetJsonOrMxcaePath,
                                                                      bool portableCopyOrExport);
        MX_EXT_MOTION_EXPORT static QString resolveRealPath(const QString& rawPath);
        MX_EXT_MOTION_EXPORT static void normalizeApplicationWorkingDirectories();

    private:
        MotionModelStore() = default;
        std::map<int, std::unique_ptr<MotionModelRecord>> m_records;
    };

    namespace detail
    {
        template<typename T>
        struct IsMotionManager : std::bool_constant<
            std::is_same_v<T, MechMotionData::mMotionBodyManager> ||
            std::is_same_v<T, MechMotionData::mMotionJointManager> ||
            std::is_same_v<T, MechMotionData::mMotionCouplingManager> ||
            std::is_same_v<T, MechMotionData::mMotionDriveManager> ||
            std::is_same_v<T, MechMotionData::mMotionScenarioManager> ||
            std::is_same_v<T, MechMotionData::mMotionMarkerManager> ||
            std::is_same_v<T, MechMotionData::mMotionForceElementManager> ||
            std::is_same_v<T, MechMotionData::mMotionContactManager> ||
            std::is_same_v<T, MechMotionData::mMotionSpringManager> ||
            std::is_same_v<T, MechMotionData::mMotionSensorManager> ||
            std::is_same_v<T, MechMotionData::mMotionControllerManager> ||
            std::is_same_v<T, MechMotionData::mMotionAutoFlexManager> ||
            std::is_same_v<T, MechMotionData::mMotionControlInputManager> ||
            std::is_same_v<T, MechMotionData::mMotionElectroImportManager> ||
            std::is_same_v<T, MechMotionData::mMotionElectroExportManager> ||
            std::is_same_v<T, MechMotionData::mMotionHydraulicManager> ||
            std::is_same_v<T, MechMotionData::mMotionRLManager>> {};
    }

    // 统一模型访问视图：无缝路由多体管理器与底座公共管理器（材料/部件/网格/几何引擎/坐标系/集合等）
    class MotionModelProxy
    {
    public:
        MotionModelProxy(ModelData::mModelData* model = nullptr)
            : m_model(model),
              m_record(model ? &MotionModelStore::instance().record(model->getModelDataID()) : nullptr)
        {}

        MotionModelProxy(ModelData::mModelData* model, MotionModelRecord* record)
            : m_model(model), m_record(record)
        {}

        operator ModelData::mModelData*() const { return m_model; }
        MotionModelProxy* operator->() { return this; }
        const MotionModelProxy* operator->() const { return this; }

        ModelData::mModelData* rawModel() const { return m_model; }
        MotionModelRecord* record() const { return m_record; }

        int getModelDataID() const { return m_model ? m_model->getModelDataID() : -1; }
        QString getModelDataName() const { return m_model ? m_model->getModelDataName() : QString(); }
        mMeshData* getMeshData() const { return m_model ? m_model->getMeshData() : nullptr; }
        ElementData::mDataElement* getElementData() const { return m_model ? m_model->getElementData() : nullptr; }
        MGeoData::GeoDataBase* getGeoData() const { return m_model ? m_model->getGeoData() : nullptr; }
        MGeoManager::GeoManager* getGeoManager() const { return m_model ? m_model->getGeoManager() : nullptr; }
        GeoEngineConfig::GeoEngineData* getGeoEngineDataMgr() const { return m_model ? m_model->getGeoEngineDataMgr() : nullptr; }
        CommonData::mUnitSystemManager* getUnitSystemManager() const { return m_model ? m_model->getUnitSystemManager() : nullptr; }
        AssemblyData::mAssemblyManager& getAssemblyManager() const { return m_model->getAssemblyManager(); }

        MotionHybridMapRelation& getMapRelationManager() const
        {
            if (!m_record)
            {
                static MotionModelRecord s_emptyRecord;
                s_emptyRecord.clearAll();
                s_emptyRecord.hybridRelationMap.setBase(nullptr);
                s_emptyRecord.hybridRelationMap.setMotion(&s_emptyRecord.relationMap);
                return s_emptyRecord.hybridRelationMap;
            }
            m_record->hybridRelationMap.setBase(m_model ? &m_model->getMapRelationManager() : nullptr);
            m_record->hybridRelationMap.setMotion(&m_record->relationMap);
            return m_record->hybridRelationMap;
        }

        template<typename PtrT>
        void addPhysicalFieldP(PtrT&& ptr) const
        {
            if (m_model)
                m_model->addPhysicalFieldP(std::forward<PtrT>(ptr));
        }
        template<typename PtrT>
        void addPhysicalFieldP(PtrT&& ptr, int caseID) const
        {
            if (m_model)
                m_model->addPhysicalFieldP(std::forward<PtrT>(ptr), caseID);
        }

        template<typename T>
        T& getManager(MxFunctions::PhysicalFieldType type) const
        {
            if constexpr (detail::IsMotionManager<T>::value) {
                if (!m_record)
                {
                    static MotionModelRecord s_emptyRecord;
                    s_emptyRecord.clearAll();
                    return s_emptyRecord.getMotionManager<T>();
                }
                return m_record->getMotionManager<T>();
            } else {
                if (!m_model)
                    throw std::runtime_error("mModelData is null");
                return m_model->getManager<T>(type);
            }
        }

        template<typename T>
        void addPhysicalField(T* ptr) const
        {
            if (!ptr || !m_record)
                return;
            if constexpr (std::is_base_of_v<MechMotionData::mMotionBody, T>) m_record->bodies.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionJointBase, T>) m_record->joints.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionCouplingBase, T>) m_record->couplings.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionDriveBase, T>) m_record->drives.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionScenario, T>) m_record->scenarios.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionMarker, T>) m_record->markers.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionForceElement, T>) m_record->forceElements.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionContact, T>) m_record->contacts.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionSpringBase, T>) m_record->springs.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionSensorBase, T>) m_record->sensors.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionControllerBase, T>) m_record->controllers.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionAutoFlex, T>) m_record->autoFlexes.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionControlInput, T>) m_record->controlInputs.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionElectroImport, T>) m_record->electroImports.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionElectroExport, T>) m_record->electroExports.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionHydraulic, T>) m_record->hydraulics.addData(ptr);
            else if constexpr (std::is_base_of_v<MechMotionData::mMotionRL, T>) m_record->rls.addData(ptr);
            else if (m_model) m_model->addPhysicalField<T>(ptr);
        }

        QString createNameByType(MxFunctions::PhysicalFieldType type, const QString& text) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->createMotionName(type, text) : text + "_1";
            return m_model ? m_model->createNameByType(type, text) : text + "_1";
        }

        bool isExistName(MxFunctions::PhysicalFieldType type, const QString& name) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->isExistMotionName(type, name) : false;
            return m_model ? m_model->isExistName(type, name) : false;
        }

        QStringList getAllNames(MxFunctions::PhysicalFieldType type, int caseID = -1) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->getAllMotionNames(type) : QStringList{};
            return m_model ? m_model->getAllNames(type, caseID) : QStringList{};
        }

        std::vector<int> getAllPhyID(MxFunctions::PhysicalFieldType type, int caseID = -1) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->getAllMotionIDs(type) : std::vector<int>{};
            return m_model ? m_model->getAllPhyID(type, caseID) : std::vector<int>{};
        }

        QString getNameByPhyID(MxFunctions::PhysicalFieldType type, int id, int caseID = -1) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->getMotionNameByID(type, id) : QString{};
            return m_model ? m_model->getNameByPhyID(type, id, caseID) : QString{};
        }

        int getPhyIDByName(MxFunctions::PhysicalFieldType type, const QString& name, int caseID = -1) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->getMotionIDByName(type, name) : -1;
            return m_model ? m_model->getPhyIDByName(type, name, caseID) : -1;
        }

        void resetName(MxFunctions::PhysicalFieldType type, const QString& oldName, const QString& newName, int caseID = -1) const
        {
            if (isMotionPhysicalType(type)) {
                if (m_record)
                    m_record->resetMotionName(type, oldName, newName);
            } else if (m_model) {
                m_model->resetName(type, oldName, newName, caseID);
            }
        }

        int copyPhysicalField(MxFunctions::PhysicalFieldType type, int id, int caseID = -1) const
        {
            if (isMotionPhysicalType(type))
                return m_record ? m_record->copyMotionField(type, id) : -1;
            return m_model ? m_model->copyPhysicalField(type, id, caseID) : -1;
        }

        void deleteByPhysicalType(MxFunctions::PhysicalFieldType type, int id, int caseID = -1) const
        {
            if (isMotionPhysicalType(type)) {
                if (m_record)
                    m_record->deleteMotionByID(type, id);
            } else if (m_model) {
                m_model->deleteByPhysicalType(type, id, caseID);
            }
        }

        void deleteAllByPhysicalType(MxFunctions::PhysicalFieldType type, int caseID = -1) const
        {
            if (isMotionPhysicalType(type)) {
                if (m_record)
                    m_record->deleteAllMotionByType(type);
            } else if (m_model) {
                m_model->deleteAllByPhysicalType(type, caseID);
            }
        }

    private:
        ModelData::mModelData* m_model = nullptr;
        MotionModelRecord* m_record = nullptr;
    };

    inline MotionModelProxy mxMotionModel(ModelData::mModelData* model)
    {
        return MotionModelProxy(model);
    }

    inline MotionModelProxy mxMotionModel(const MotionModelProxy& proxy)
    {
        return proxy;
    }

    inline MotionModelRecord& mxMotionRecord(ModelData::mModelData* model)
    {
        return MotionModelStore::instance().record(model->getModelDataID());
    }

    class MotionStreamParticipant final : public MechCommon::IModelStreamParticipant
    {
    public:
        QString participantId() const override { return QStringLiteral("MxMotion"); }
        QByteArray serializeModel(int modelID) const override;
        void deserializeModel(int modelID, const QByteArray& payload) override;
        void clearModel(int modelID) override;
    };
}
