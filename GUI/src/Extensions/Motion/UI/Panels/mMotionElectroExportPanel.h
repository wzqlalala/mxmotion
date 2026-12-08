#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionSimulinkCosimEngine.h"
#include "mMotionElectroExport.h"
#include "mPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QThread>
#include <QToolButton>
#include <QWidget>

#include <atomic>

namespace MechMainWindow
{
    class MX_EXT_MOTION_EXPORT mMotionElectroExportPanel : public mPanelBase
    {
        Q_OBJECT
    public:
        explicit mMotionElectroExportPanel(QWidget* parent = nullptr);
        ~mMotionElectroExportPanel() override;

        void newElectroExportPanel();
        void editElectroExportPanel(int id = 0);
        void uneditElectroExportPanel();
        void onMotionElectroExportDataAboutToBeDestroyed(int id = -1);

        // 编程式 API（供功能区、树菜单与实机自动化回归直接调用）
        MxMotionExt::CosimSessionConfig currentCosimConfig() const;
        void applyCosimConfigToUi(const MxMotionExt::CosimSessionConfig& cfg);
        void autoDiscoverPorts();

        bool exportPackageToDirectory(const QString& targetDir,
                                      MxMotionExt::SimulinkPackageExportResult* outFiles = nullptr,
                                      QString* outError = nullptr);

        bool runLoopbackCosimVerification(MxMotionExt::CosimControllerLaw customLaw = {},
                                          int* outCommSteps = nullptr,
                                          QString* outError = nullptr);

        bool isListeningOrRunning() const { return m_sessionBusy.load(); }
        void stopActiveCosimSession();

    private:
        void connectSig();
        void disconnectSig();
        void setupPortTable(QTableWidget* table, bool isInput);
        void rebuildCandidateCaches();
        void refreshScenarioCombo(int preferredScenarioId = -1);
        void populatePortTableRows(QTableWidget* table,
                                   const QVector<MxMotionExt::CosimPortSpec>& ports,
                                   bool isInput);
        QVector<MxMotionExt::CosimPortSpec> readPortTableRows(const QTableWidget* table, bool isInput) const;
        void updatePortSummaryLabel();
        void commitUiToRecord();
        void applyLiveFrameToViewport(const MotionOcc::RigidFrame& frame);
        void resetViewportBodyTransforms();

    private slots:
        void slot_autoDiscoverPorts();
        void slot_addInputPort();
        void slot_addOutputPort();
        void slot_removeSelectedPort();
        void slot_exportSimulinkPackage();
        void slot_toggleLiveTcpListen();
        void slot_runBuiltinLoopbackCheck();

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 联合仿真基础与通信配置
        QLineEdit* m_edtName = nullptr;
        QComboBox* m_cmbExportType = nullptr;
        QComboBox* m_cmbScenario = nullptr;
        QSpinBox* m_spbTcpPort = nullptr;
        QDoubleSpinBox* m_spbCommStep = nullptr;
        QCheckBox* m_chkAutoLaunch = nullptr;

        // 2. 输入 / 输出端口表
        QPushButton* m_btnAutoDiscover = nullptr;
        QPushButton* m_btnAddIn = nullptr;
        QPushButton* m_btnAddOut = nullptr;
        QPushButton* m_btnRemovePort = nullptr;
        QTabWidget* m_tabPorts = nullptr;
        QTableWidget* m_tableInputPorts = nullptr;
        QTableWidget* m_tableOutputPorts = nullptr;
        QLabel* m_lblPortSummary = nullptr;

        // 3. Simulink 工程包导出与实时三维协同控制
        QPushButton* m_btnExportPkg = nullptr;
        QPushButton* m_btnListenLive = nullptr;
        QPushButton* m_btnLoopbackCheck = nullptr;
        QProgressBar* m_barProgress = nullptr;
        QLabel* m_lblLiveStatus = nullptr;

        // 数据与会话运行态
        MechMotionData::mMotionElectroExport* m_data = nullptr;
        int m_currentId = -1;
        bool m_loadingUi = false;
        QVector<MxMotionExt::CosimChannelCandidate> m_inputCandidates;
        QVector<MxMotionExt::CosimChannelCandidate> m_outputCandidates;

        std::atomic<bool> m_sessionBusy{false};
        std::atomic<bool> m_cancelRequested{false};
        QPointer<QThread> m_workerThread;
    };
} // namespace MechMainWindow
