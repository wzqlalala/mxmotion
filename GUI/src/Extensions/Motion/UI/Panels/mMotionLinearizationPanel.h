#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionLinearizationEngine.h"
#include "mPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

namespace MxFunctions
{
    class mCalcLineEdit;
}

namespace MechMainWindow
{
    // 任意工作点线性化 / 系统复模态特征分析与状态空间导出面板
    // 同时服务两个入口：
    //   1) 求解 -> 线性化 (EntryMode::Linearization)
    //   2) 振动耐久 -> 系统模态 (EntryMode::SystemModal)
    class MX_EXT_MOTION_EXPORT mMotionLinearizationPanel : public mPanelBase
    {
        Q_OBJECT
    public:
        enum class EntryMode
        {
            Linearization = 0,
            SystemModal = 1
        };

        explicit mMotionLinearizationPanel(QWidget* parent = nullptr);
        ~mMotionLinearizationPanel() override;

        void openLinearizationPanel(int scenarioId = -1);
        void openSystemModalPanel(int scenarioId = -1);
        void openWithMode(EntryMode mode, int scenarioId = -1);
        void uneditLinearizationPanel();
        void onScenarioDataAboutToBeDestroyed(int scenarioId = -1);

        EntryMode entryMode() const { return m_entryMode; }
        int currentScenarioId() const;

        void setOperatingPointMode(MotionOcc::LinearizationOperatingPointMode mode);
        MotionOcc::LinearizationOperatingPointMode operatingPointMode() const;

        void setOperatingTimeSec(double timeSec);
        double operatingTimeSec() const;

        bool runLinearization(bool showModalWarning = false);
        void showInspectorDialog();

        bool exportCsv(const QString& filePath) const;
        bool exportMatlab(const QString& filePath) const;
        bool exportJson(const QString& filePath) const;
        bool exportFrfCsv(const QString& filePath) const;

        void addCurrentFrfToMultiStateComparison();
        void clearMultiStateComparison();

        const MotionOcc::LinearizedStateSpaceResult& lastResult() const { return m_lastResult; }
        const MotionOcc::FrequencyResponseResult& lastFrequencyResponse() const { return m_lastFrfResult; }
        const QVector<MotionOcc::FrequencyResponseResult>& savedOperatingFrfs() const { return m_savedOperatingFrfs; }

    private slots:
        void onScenarioChanged(int index);
        void onOperatingModeChanged(int index);
        void onSolvedFrameChanged(int index);
        void onComputeClicked();
        void onInspectClicked();
        void onExportCsvClicked();
        void onExportMatlabClicked();
        void onExportJsonClicked();
        void onExportFrfCsvClicked();

    private:
        void applyEntryModeLayout();
        void refreshScenarioCombo(int preferredScenarioId = -1);
        void refreshSolvedFramesCombo();
        void refreshChannelLists();
        void populateResultSummary();
        MotionOcc::LinearizationConfig collectConfig() const;
        MotionOcc::FrequencyResponseConfig collectFrfConfig() const;

        EntryMode m_entryMode = EntryMode::Linearization;
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 工作点设置
        FoldSection* m_foldOperatingPoint = nullptr;
        QComboBox* m_cmbScenario = nullptr;
        QComboBox* m_cmbOpMode = nullptr;
        PanelLabel* m_lblOpTime = nullptr;
        MxFunctions::mCalcLineEdit* m_spbOpTime = nullptr;
        PanelLabel* m_lblSolvedFrame = nullptr;
        QComboBox* m_cmbSolvedFrame = nullptr;
        QLabel* m_lblOpHint = nullptr;

        // 2. 输入与输出通道选择
        FoldSection* m_foldChannels = nullptr;
        QLabel* m_lblInputCount = nullptr;
        QListWidget* m_listInputs = nullptr;
        QLabel* m_lblOutputCount = nullptr;
        QListWidget* m_listOutputs = nullptr;
        QVector<MotionOcc::LinearizationChannelSpec> m_discoveredInputs;
        QVector<MotionOcc::LinearizationChannelSpec> m_discoveredOutputs;

        // 3. 频域强迫振动与多工况频响对比
        FoldSection* m_foldFreqResponse = nullptr;
        MxFunctions::mCalcLineEdit* m_spbFreqMin = nullptr;
        MxFunctions::mCalcLineEdit* m_spbFreqMax = nullptr;
        QSpinBox* m_spbFreqPoints = nullptr;
        MxFunctions::mCalcLineEdit* m_spbExcitationAmp = nullptr;
        QCheckBox* m_chkLogSweep = nullptr;
        QLabel* m_lblFrfSummary = nullptr;
        QPushButton* m_btnPinOperatingFrf = nullptr;
        QPushButton* m_btnClearOperatingFrfs = nullptr;
        QPushButton* m_btnExportFrfCsv = nullptr;

        // 4. 系统复模态摘要
        FoldSection* m_foldModes = nullptr;
        QLabel* m_lblDimensionSummary = nullptr;
        QLabel* m_lblStabilitySummary = nullptr;
        QTableWidget* m_tblModesCompact = nullptr;

        // 5. 状态矩阵与模态导出
        FoldSection* m_foldExport = nullptr;
        QPushButton* m_btnExportCsv = nullptr;
        QPushButton* m_btnExportMatlab = nullptr;
        QPushButton* m_btnExportJson = nullptr;

        // 底部主次操作栏
        QPushButton* m_btnInspect = nullptr;
        QPushButton* m_btnCompute = nullptr;

        MotionOcc::LinearizedStateSpaceResult m_lastResult;
        MotionOcc::FrequencyResponseResult m_lastFrfResult;
        QVector<MotionOcc::FrequencyResponseResult> m_savedOperatingFrfs;
    };
} // namespace MechMainWindow
