#pragma once
#pragma execution_character_set("utf-8")

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace MxMotionExt
{
    // 扩展插件内部专用事件总线：完全替代原本侵入底座 mMechGlobalSignals 的多体信号
    class MotionWorkbenchSignals final : public QObject
    {
        Q_OBJECT
    public:
        static MotionWorkbenchSignals* instance();

    signals:
        void createUpdateMotionBodySig(bool isCreate, int id);
        void createUpdateMotionBodyBatchSig(const QVector<int>& ids);
        void createUpdateMotionJointSig(bool isCreate, int id);
        void createUpdateMotionCouplingSig(bool isCreate, int id);
        void createUpdateMotionDriveSig(bool isCreate, int id);
        void createUpdateMotionMarkerSig(bool isCreate, int id);
        void createUpdateMotionVectorForceSig(bool isCreate, int id);
        void createUpdateMotionContactSig(bool isCreate, int id);
        void createUpdateMotionSpringSig(bool isCreate, int id);
        void createUpdateMotionControlInputSig(bool isCreate, int id);
        void createUpdateMotionSensorSig(bool isCreate, int id);
        void createUpdateMotionControllerSig(bool isCreate, int id);
        void createUpdateMotionAutoFlexSig(bool isCreate, int id);
        void createUpdateMotionScenarioSig(bool isCreate, int id);
        void createUpdateMotionElectroImportSig(bool isCreate, int id);
        void createUpdateMotionElectroExportSig(bool isCreate, int id);
        void createUpdateMotionHydraulicSig(bool isCreate, int id);
        void createUpdateMotionRLSig(bool isCreate, int id);

        // 扩展集合（体驱动、只拉绳索、止挡、液压/电气/EHA/EMA、导入 MNF、液压油属性等）变更通知
        void createUpdateExtendedEntitySig(const QString& collection, int id, bool isCreate);
        void extendedDocumentChangedSig(int modelId);
        void selectEntityInTreeRequestedSig(const QString& collection, int id);

        // 求解生命周期与帧回放联动（原理图实时油压/电流跟随）
        void solveStartedSig(int scenarioId);
        void solveProgressSig(int scenarioId, int percent);
        void solveFinishedSig(int scenarioId, bool success);
        void animationFrameChangedSig(int scenarioId, int frameIndex, double timeSec);

        void mpcommSolverStatusChanged(const QString& status, const QVariantMap& outputs);
        void mpcommLoadCaseExported(const QString& filePath);

    private:
        MotionWorkbenchSignals() = default;
    };
}
