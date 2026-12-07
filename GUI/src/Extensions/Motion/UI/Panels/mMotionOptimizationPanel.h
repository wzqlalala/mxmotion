#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionDesignOptimizer.h"
#include "mPanelBase.h"

#include <QPointer>
#include <QVector>
#include <QVector3D>
#include <atomic>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

namespace MechMainWindow
{
    class ParameterPageLayout;
    class MotionTornadoChartWidget;
    class MotionConvergenceChartWidget;

    class MX_EXT_MOTION_EXPORT mMotionOptimizationPanel final : public mPanelBase
    {
        Q_OBJECT
    public:
        enum class Page : int
        {
            Variables = 0,             // 设计变量
            ObjectivesConstraints = 1, // 目标与约束
            DoeStudy = 2,              // 试验设计
            Sensitivity = 3,           // 灵敏度分析
            Optimization = 4           // 设计优化
        };

        explicit mMotionOptimizationPanel(QWidget* parent = nullptr);
        ~mMotionOptimizationPanel() override;

        void openOptimizationPanel(Page page = Page::Variables);
        void openOptimizationPanelByIndex(int pageIndex);
        void uneditOptimizationPanel();

        Page currentPage() const { return m_currentPage; }
        void switchPage(Page page);

        // 供界面交互与自动化回归直接调用的执行接口
        void runDoeInteractive();
        void runSensitivityInteractive();
        void runOptimizationInteractive();
        bool writeOptimalBackInteractive();
        bool restoreSnapshotInteractive();
        void syncTrajectoryOverlayToViewport();
        void clearTrajectoryOverlayFromViewport();
        void openPopoutViewer(int initialTab = 0);

        const std::vector<MxMotionExt::MotionDesignVariable>& designVariables() const { return m_vars; }
        const MxMotionExt::MotionPerformanceConfig& performanceConfig() const { return m_config; }
        const MxMotionExt::MotionOptimizationResult& lastResult() const { return m_result; }

    private:
        void buildUi();
        QWidget* buildVariablesPage();
        QWidget* buildObjectivesPage();
        QWidget* buildDoePage();
        QWidget* buildSensitivityPage();
        QWidget* buildOptimizationPage();

        void loadFromActiveModel();
        void persistToActiveModel();
        void refreshModelEntityCombos();
        void refreshVariableTable();
        void selectVariableRow(int row);
        void commitSelectedVariableEdits();
        void populateEntityComboForKind(MxMotionExt::DesignVariableKind kind);
        void populateFieldComboForKind(MxMotionExt::DesignVariableKind kind);
        void refreshObjectivesUiFromConfig();
        void syncConfigFromObjectivesUi();
        void refreshDoeTable();
        void refreshSensitivityViews();
        void refreshOptimizationComparisonTable();
        void exportResultCsvInteractive();
        void importTrajectoryCsvInteractive();

    private:
        Page m_currentPage = Page::Variables;
        bool m_syncingUi = false;
        std::atomic<bool> m_stopRequested{false};
        bool m_isRunningTask = false;
        int m_selectedVarIndex = -1;

        std::vector<MxMotionExt::MotionDesignVariable> m_vars;
        MxMotionExt::MotionPerformanceConfig m_config;
        MxMotionExt::MotionOptimizationResult m_result;
        MxMotionExt::MotionOptimizationSnapshot m_undoSnapshot;

        int m_renderedTargetSegCount = 0;
        int m_renderedSimSegCount = 0;
        bool m_overlayEnabled = true;

        QVBoxLayout* m_rootLayout = nullptr;
        QComboBox* m_cmbScenario = nullptr;
        QButtonGroup* m_pageBtnGroup = nullptr;
        QVector<QPushButton*> m_pageBtns;
        ParameterPageLayout* m_pageStack = nullptr;

        // Page 0: 设计变量
        QTableWidget* m_tblVars = nullptr;
        QPushButton* m_btnAddVar = nullptr;
        QPushButton* m_btnDelVar = nullptr;
        QPushButton* m_btnDiscoverVars = nullptr;
        QLineEdit* m_edtVarName = nullptr;
        QComboBox* m_cmbVarKind = nullptr;
        QComboBox* m_cmbVarEntity = nullptr;
        QComboBox* m_cmbVarField = nullptr;
        QComboBox* m_cmbVarLinkedEntity = nullptr;
        QDoubleSpinBox* m_spbVarMin = nullptr;
        QDoubleSpinBox* m_spbVarInit = nullptr;
        QPushButton* m_btnReadModelVal = nullptr;
        QDoubleSpinBox* m_spbVarMax = nullptr;

        // Page 1: 目标与约束
        FoldSection* m_foldTrans = nullptr;
        QComboBox* m_cmbJointA = nullptr;
        QComboBox* m_cmbJointB = nullptr;
        QComboBox* m_cmbJointO4 = nullptr;
        QDoubleSpinBox* m_spbMinGamma = nullptr;
        QDoubleSpinBox* m_spbMinSigma = nullptr;
        QDoubleSpinBox* m_spbWeightTrans = nullptr;

        FoldSection* m_foldTraj = nullptr;
        QComboBox* m_cmbTargetMarker = nullptr;
        QComboBox* m_cmbTrajMode = nullptr;
        QDoubleSpinBox* m_spbMaxPosErr = nullptr;
        QDoubleSpinBox* m_spbWeightTraj = nullptr;
        QLabel* m_lblTrajCount = nullptr;
        QPushButton* m_btnImportTrajCsv = nullptr;
        QPushButton* m_btnToggleOverlay = nullptr;

        FoldSection* m_foldActuator = nullptr;
        QComboBox* m_cmbActuatorType = nullptr;
        QComboBox* m_cmbPrimaryActuator = nullptr;
        QComboBox* m_cmbSecondaryActuator = nullptr;
        QCheckBox* m_chkDegradedCheck = nullptr;
        QDoubleSpinBox* m_spbJamLoad = nullptr;
        QDoubleSpinBox* m_spbRatedEffort = nullptr;
        QDoubleSpinBox* m_spbRatedPower = nullptr;
        QDoubleSpinBox* m_spbMaxStroke = nullptr;
        QDoubleSpinBox* m_spbMinEffortMargin = nullptr;

        FoldSection* m_foldVibration = nullptr;
        QComboBox* m_cmbVibOpMode = nullptr;
        QComboBox* m_cmbVibInput = nullptr;
        QComboBox* m_cmbVibOutput = nullptr;
        QDoubleSpinBox* m_spbVibFreqMin = nullptr;
        QDoubleSpinBox* m_spbVibFreqMax = nullptr;
        QDoubleSpinBox* m_spbMaxPeakDb = nullptr;
        QDoubleSpinBox* m_spbTargetExcFreq = nullptr;
        QDoubleSpinBox* m_spbMinFreqSep = nullptr;
        QDoubleSpinBox* m_spbWeightVib = nullptr;

        // Page 2: 试验设计 (DOE)
        QComboBox* m_cmbDoeMethod = nullptr;
        QSpinBox* m_spbDoeSamples = nullptr;
        QSpinBox* m_spbDoeSeed = nullptr;
        QPushButton* m_btnRunDoe = nullptr;
        QTableWidget* m_tblDoe = nullptr;
        QPushButton* m_btnPopDoe = nullptr;
        QPushButton* m_btnExportDoeCsv = nullptr;

        // Page 3: 灵敏度分析
        QDoubleSpinBox* m_spbSensPerturb = nullptr;
        QComboBox* m_cmbSensMetric = nullptr;
        QPushButton* m_btnRunSens = nullptr;
        MotionTornadoChartWidget* m_tornadoChart = nullptr;
        QPushButton* m_btnPopSens = nullptr;
        QPushButton* m_btnExportSensCsv = nullptr;

        // Page 4: 设计优化
        QComboBox* m_cmbOptAlgo = nullptr;
        QSpinBox* m_spbMaxIters = nullptr;
        QDoubleSpinBox* m_spbFuncTol = nullptr;
        QCheckBox* m_chkWarmDoe = nullptr;
        QPushButton* m_btnStopOpt = nullptr;
        QPushButton* m_btnRunOpt = nullptr;
        QProgressBar* m_progressBar = nullptr;
        QLabel* m_lblRunStatus = nullptr;
        MotionConvergenceChartWidget* m_convChart = nullptr;
        QTableWidget* m_tblCompare = nullptr;
        QPushButton* m_btnRestoreSnapshot = nullptr;
        QPushButton* m_btnWriteBack = nullptr;
        QPushButton* m_btnPopReport = nullptr;
        QPushButton* m_btnExportOptCsv = nullptr;

        QPointer<QDialog> m_popoutDialog;
    };
} // namespace MechMainWindow

namespace MxMotionExt
{
    using mMotionOptimizationPanel = MechMainWindow::mMotionOptimizationPanel;
}
