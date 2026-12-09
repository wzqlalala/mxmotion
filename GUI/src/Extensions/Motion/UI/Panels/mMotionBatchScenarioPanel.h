#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionMediaExporter.h"
#include "mPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSize>
#include <QString>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>

#include <atomic>
#include <map>

namespace MechMainWindow
{
    /**
     * @brief 多工况库管理、批量排队求解与跨工况结果曲线同屏对比面板
     */
    class MX_EXT_MOTION_EXPORT mMotionBatchScenarioPanel : public mPanelBase
    {
        Q_OBJECT
    public:
        explicit mMotionBatchScenarioPanel(QWidget* parent = nullptr);
        ~mMotionBatchScenarioPanel() override = default;

        /// 打开面板（modePage: 0 = 聚焦工况库与批量求解；1 = 聚焦多工况曲线对比）
        void openBatchPanel(int modePage = 0);
        void refreshFromActiveModel();

        /// 基于现有方案一键派生新工况（可覆盖 analysisType / endTime / stepSize）
        int cloneScenarioWithOverrides(int baseScenarioId,
                                       const QString& newName,
                                       const QString& analysisType,
                                       double endTimeSec = -1.0,
                                       double stepSizeSec = -1.0);

        /// 批量排队求解勾选的（或显式指定的）多个工况方案
        bool runBatchSolve(const QVector<int>& explicitScenarioIds = {},
                           int* outSolvedCount = nullptr,
                           QString* outError = nullptr);

        /// 将指定结果通道键（如 "sensors:1:SensorValue:0" 或首条可用通道）在多个已解工况间同屏叠加绘制
        bool compareChannelAcrossScenarios(const QString& channelKey = {},
                                           const QVector<int>& explicitScenarioIds = {},
                                           int* outPlottedCount = nullptr,
                                           QString* outError = nullptr);

        /// 导出最近一次多工况对比曲线为高清 PNG / 矢量 SVG / 矢量 PDF
        bool exportComparisonImage(const QString& filePath,
                                   QSize pixelSize = QSize(1600, 960),
                                   QString* outError = nullptr) const;

        /// 导出多工况批处理与极值统计汇总 CSV
        bool exportComparisonSummaryCsv(const QString& filePath, QString* outError = nullptr) const;

    private slots:
        void slot_selectAllScenarios();
        void slot_cloneQuickVariant();
        void slot_runBatchSolveClicked();
        void slot_overlayComparisonClicked();
        void slot_exportComparisonChartClicked();
        void slot_exportSummaryCsvClicked();

    private:
        QVector<int> checkedScenarioIds() const;
        void rebuildChannelCandidates();

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 工况库与批量队列
        QPushButton* m_btnSelectAll = nullptr;
        QPushButton* m_btnCloneKinematic = nullptr;
        QComboBox* m_cmbCloneMode = nullptr;
        QTableWidget* m_tblScenarios = nullptr;
        QPushButton* m_btnRunBatch = nullptr;
        QProgressBar* m_barBatch = nullptr;
        QLabel* m_lblBatchStatus = nullptr;

        // 2. 多工况结果对比与统计
        FoldSection* m_foldCompare = nullptr;
        QComboBox* m_cmbCompareChannel = nullptr;
        QPushButton* m_btnPlotOverlay = nullptr;
        QTableWidget* m_tblCompareStats = nullptr;
        QPushButton* m_btnExportChart = nullptr;
        QPushButton* m_btnExportCsv = nullptr;

        std::map<int, qint64> m_lastSolveMs;
        MxMotionExt::PublicationCurveSeries m_lastOverlaySeries;
        std::atomic<bool> m_busy{false};
    };
} // namespace MechMainWindow
