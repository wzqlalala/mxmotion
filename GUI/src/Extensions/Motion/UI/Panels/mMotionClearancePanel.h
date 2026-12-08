#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionClearanceInspector.h"
#include "mPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <atomic>
#include <set>
#include <vector>

namespace MechPreData
{
    class mViewportModel;
}

namespace MechMainWindow
{
    class MotionClearanceChartWidget;

    // 运动结果 -> 干涉与间隙检查 参数面板
    class MX_EXT_MOTION_EXPORT mMotionClearancePanel : public mPanelBase
    {
        Q_OBJECT
    public:
        explicit mMotionClearancePanel(QWidget* parent = nullptr);
        ~mMotionClearancePanel() override;

        void openClearancePanel(int scenarioId = -1);
        void editClearancePanel(int scenarioId = -1);
        void uneditClearancePanel();
        void onScenarioDataAboutToBeDestroyed(int scenarioId);

        // 供自动化测试与外部联动的无头/编程控制接口
        void setSelectedBodies(const std::vector<int>& groupAIds, const std::vector<int>& groupBIds);
        std::vector<int> selectedGroupABodyIds() const;
        std::vector<int> selectedGroupBBodyIds() const;

        void setSafetyThresholdMm(double thresholdMm);
        double safetyThresholdMm() const;

        void setFrameStride(int stride);
        int frameStride() const;

        bool runCheck();
        bool jumpToSampleIndex(int sampleIndex);
        bool exportReportCsv(const QString& filePath) const;
        bool exportChartImage(const QString& filePath) const;

        const MxMotionExt::DynamicClearanceReport& lastReport() const { return m_report; }

    private slots:
        void onScenarioChanged(int index);
        void onFilterTextChanged(const QString& text);
        void onAutoPresetClicked();
        void onSwapGroupsClicked();
        void onRunCheckClicked();
        void onJumpWorstClicked();
        void onExportChartImageClicked();
        void onExportCsvClicked();
        void onWarningFilterToggled(bool checked);
        void onTranslucentToggled(bool checked);
        void onTableSelectionChanged();
        void onTableCellClicked(int row, int column);

    private:
        void refreshScenarioCombo(int preferredScenarioId = -1);
        void refreshBodyLists(bool applyDefaultPresetIfEmpty = true);
        void updateGroupCounters();
        void populateReportUi();
        void populateFrameTable();

        void applySampleToViewport(int sampleIndex);
        void clearViewportOverlays(bool resetBodyMatrices);
        void restoreTempHiddenParts();

        int currentScenarioId() const;

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 检查配置
        QComboBox* m_cmbScenario = nullptr;
        QDoubleSpinBox* m_spbThreshold = nullptr;
        QSpinBox* m_spbStride = nullptr;
        QCheckBox* m_chkExactProximity = nullptr;
        QPushButton* m_btnRunCheck = nullptr;

        // 构件组选择
        QLineEdit* m_edtBodyFilter = nullptr;
        QLabel* m_lblGroupACount = nullptr;
        QPushButton* m_btnAllA = nullptr;
        QPushButton* m_btnClearA = nullptr;
        QListWidget* m_listGroupA = nullptr;

        QLabel* m_lblGroupBCount = nullptr;
        QPushButton* m_btnAllB = nullptr;
        QPushButton* m_btnClearB = nullptr;
        QListWidget* m_listGroupB = nullptr;

        QPushButton* m_btnAutoPreset = nullptr;
        QPushButton* m_btnSwapGroups = nullptr;

        // 曲线与概览
        MotionClearanceChartWidget* m_chartWidget = nullptr;
        QLabel* m_lblSummaryMin = nullptr;
        QLabel* m_lblSummaryVol = nullptr;
        QPushButton* m_btnJumpWorst = nullptr;
        QPushButton* m_btnExportImg = nullptr;
        QPushButton* m_btnExportCsv = nullptr;

        // 预警与干涉帧表格
        QCheckBox* m_chkOnlyWarnings = nullptr;
        QCheckBox* m_chkTranslucentParts = nullptr;
        QTableWidget* m_tblFrames = nullptr;

        MxMotionExt::DynamicClearanceReport m_report;
        std::vector<int> m_tableRowToSampleIndex;
        int m_currentSampleIndex = -1;
        bool m_updatingLists = false;
        bool m_updatingTable = false;
        bool m_isRunningCheck = false;
        std::atomic<bool> m_cancelRequested{false};
        std::set<int> m_tempHiddenPartIds;
        QPointer<MechPreData::mViewportModel> m_boundViewport;
    };
} // namespace MechMainWindow
