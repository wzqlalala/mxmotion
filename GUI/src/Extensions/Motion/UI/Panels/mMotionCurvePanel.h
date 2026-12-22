#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "FlexStressRecovery.h"
#include "MotionPostSignalAnalyzer.h"
#include "mPanelBase.h"
#include "mMotionCurveRequest.h"
#include "mCalcLineEdit.h"

#include <QComboBox>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QListWidget>
#include <QTableWidget>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMetaType>

Q_DECLARE_METATYPE(MechMotionData::CurveVariable)
Q_DECLARE_METATYPE(MechMotionData::CurveComponent)

namespace MxMotionExt { struct CableHistory; }

namespace MxMotionUi
{
    class MotionCurveSelector;
}

namespace MechMotionData
{
    class mMotionScenario;
}

namespace MechMainWindow
{
    class mPointPickerWidget;

    /**
     * @brief 运动曲线面板
     * @details 求解后配置曲线请求并加入列表，多曲线叠加显示；
     *          支持曲线颜色与显隐管理、时间范围过滤、柔性体虚拟应变片（动应力测点）时程测试与峰值跳帧。
     *          动画↔曲线联动（帧标记、点击跳帧）由动画面板负责。
     */
    class MX_EXT_MOTION_EXPORT mMotionCurvePanel : public mPanelBase
    {
        Q_OBJECT

    public:
        static constexpr int kVirtualGaugeSourceUiCode = -100;

        /**
         * @brief 按物理域聚合的多体结果曲线源大类
         * @details 按物理域聚合对象类型，并按当前模型/方案结果动态过滤空大类；
         *          各对象条目仍保留精确的底层 CurveSourceType，100% 兼容已有 JSON/MXMRES。
         */
        enum class CurveSourceGroup {
            Body = 0,          ///< 运动体
            Marker = 1,        ///< 标记点
            FlexBody = 2,      ///< 柔性体（模态 + 动应力/应变测点）
            Joint = 3,         ///< 运动副与约束（运动副、耦合副）
            Drive = 4,         ///< 驱动（关节驱动、运动体驱动）
            Force = 5,         ///< 力元（弹簧、止挡、绳索、矢量/标量/三点力矩）
            Contact = 6,       ///< 接触（解析接触与 3D 网格接触）
            SensorControl = 7, ///< 传感与控制（传感器、控制器）
            Mechatronics = 8   ///< 机电液系统（液压与电驱作动）
        };

        explicit mMotionCurvePanel(QWidget* parent = nullptr);
        ~mMotionCurvePanel();

        void newMotionCurvePanel();
        void editMotionCurvePanel(int scenarioId);
        void uneditMotionCurvePanel();

        bool addVirtualStrainGaugeCurve(
            int bodyId,
            int nodeIdxOrAutoPeak,
            MxMotionExt::FlexDynamicQuantity quantity,
            const QString& customTitle = {});
        MxMotionExt::FlexVirtualGaugeSummary currentVirtualGaugeSummary() const { return m_lastGaugeSummary; }
        bool jumpToVirtualGaugePeakFrame();

        /**
         * @brief 设置曲线横轴变量（requestId < 0 表示默认时间轴 s；>= 0 表示以指定结果曲线通道作为 X 轴绘制 X-Y 关系图）
         */
        bool setXAxisCurveRequestId(int requestId);
        int xAxisCurveRequestId() const;
        bool exportVisibleSeriesToCsv(const QString& fileName) const;
        bool exportVisibleSeriesToImage(
            const QString& fileName,
            QSize pixelSize = QSize(1800, 1080),
            QString* outError = nullptr) const;
        void onExportCurveImage();

        QVector<MxMotionExt::CurveStatisticalSummary> currentVisibleStatistics() const;
        bool plotActiveCurveFftSpectrum(
            int visibleCurveIndex = -1,
            MxMotionExt::FftVibroAcousticResult* outResult = nullptr,
            QString* outError = nullptr);
        bool importTestCsvAndOverlay(
            const QString& csvFilePath,
            int visibleCurveIndex = -1,
            int valueColumnIndex = 1,
            MxMotionExt::TestDataComparisonResult* outResult = nullptr,
            QString* outError = nullptr);
        bool buildAnalysisReportPayload(
            MxMotionExt::AnalysisReportPayload& outPayload,
            QString* outError = nullptr);
        bool exportScenarioAnalysisReport(
            const QString& reportFilePath,
            QString* outError = nullptr);

        void onPlotFftSpectrum();
        void onImportTestCsvInteractive();
        void onExportAnalysisReportInteractive();

        /**
         * @brief 把方案配置的曲线显示到曲线窗（全时间范围，无时间窗过滤）
         * @return 是否成功显示了至少一条曲线
         * @details 供动画面板等外部调用：曲线面板负责配置画哪些曲线，
         *          调用方负责在合适时机让曲线显示出来
         */
        static bool displayScenarioCurves(int scenarioId);
        static bool displayCableHistory(const MxMotionExt::CableHistory& lines);

    private slots:
        void onSourceTypeChanged(int index);
        void onAddCurve();
        void onClearCurves();
        void onExportCurve();
        void onUIChanged();
        void onTimeRangeChanged();

    private:
        struct VarCompItem {
            MechMotionData::CurveVariable variable;
            MechMotionData::CurveComponent component;
            QString label;
            QJsonObject nativeChannel;
            QString axis;
            QString unit;
            bool available = true;
        };

        void setupUI();
        void updateUIFromData();

        struct SourceObjectEntry {
            int sourceTypeCode = static_cast<int>(MechMotionData::CurveSourceType::Body);
            int objectId = -1;
            QString rawName;
            QString subTypeTag;
        };

        void populateSourceTypeCombo();
        void populateObjectCombo(CurveSourceGroup group);
        void populateVarCompCombo(int sourceTypeCode, const MechMotionData::mMotionCurveRequest* request = nullptr);
        void buildVarCompItems(int sourceTypeCode);
        void refreshCurveSelection();

        QVector<SourceObjectEntry> collectGroupEntries(CurveSourceGroup group) const;
        int getSelectedSourceTypeCode() const;
        int getSelectedObjectId() const;
        VarCompItem getSelectedVarComp() const;
        QString getSelectedObjectName() const;
        int findObjectIndex(int sourceTypeCode, int objectId) const;

        MechMotionData::mMotionCurveRequest collectRequestFromUI() const;
        void applyRequestToUI(const MechMotionData::mMotionCurveRequest& req);

        MechMotionData::mMotionScenario* getScenario() const;
        void rebuildCurveList();
        void refreshXAxisCombo();
        QWidget* createCurveRowWidget(const MechMotionData::mMotionCurveRequest& req, int rowIndex);

        // 可见曲线的成批提取结果（显示与导出共用）
        struct VisibleSeries {
            QVector<QVector<double>> xs;
            QVector<QVector<double>> ys;
            QStringList titles;
            QVector<QColor> colors;
            QVector<int> requestIds;
            QString xAxisTitle = QStringLiteral("时间(s)");
            bool isXYMode = false;
            bool isValid() const { return !xs.isEmpty() && xs.size() == ys.size() && xs.size() == titles.size(); }
        };

        static VisibleSeries collectSeries(const MechMotionData::mMotionScenario* scenario);
        VisibleSeries collectVisibleSeries(bool useSampleTimes = false) const;
        VisibleSeries seriesForExport() const;
        VisibleSeries m_analysisSource, m_analysisPlot;
        double recordedStep() const;
        MxMotionExt::FftVibroAcousticResult spectrumFor(const VisibleSeries& series,int index,
            const QString& unit,QString* error) const;
        static QVector<MxMotionExt::CurveStatisticalSummary> statisticsFor(const VisibleSeries& series);
        void refreshPlotCurves();
        void restoreCurvePlot();
        static QColor autoColorFor(int index);
        static QString requestTitle(const MechMotionData::mMotionCurveRequest& req);
        QString uniqueCurveTitle(const QString& base) const;
        bool timeWindow(double& start, double& end, QString* error = nullptr) const;
        bool isVirtualGaugeUiSelected() const;
        int selectedVirtualGaugeNodeParam() const;
        MxMotionExt::FlexDynamicQuantity selectedVirtualGaugeQuantity() const;
        void refreshVirtualGaugeSection();
        void updateVirtualGauge3dProbe(int bodyId, int nodeIdx, double time);
        void clearVirtualGauge3dProbe();
        void refreshSignalAnalysisTable();
        void refreshTargetStatistics();
        void locateStatistic(int row);
        void updateTarget(int requestId);
        void labelSeries(VisibleSeries& visible) const;
        void validateTestComparison(const VisibleSeries& history);
        void clearSignalDiagnostics();

        int m_scenarioId = -1;
        bool m_restoringRequest = false;
        MxMotionExt::FlexVirtualGaugeSummary m_lastGaugeSummary;
        // 仅保留被对比通道的时程。Qt 容器共享数据，颜色与列表顺序不影响对比。
        struct TestComparison {
            MxMotionExt::TestDataComparisonResult result;
            int modelId = -1, scenarioId = -1;
            MechMotionData::mMotionCurveRequest request;
            bool hasWindow = false;
            double start = 0, end = 0;
            QVector<double> times, values;
        } m_lastTestCompare;

        // UI
        QVBoxLayout* m_mainLayout = nullptr;
        QComboBox* m_comboSourceType = nullptr;
        QComboBox* m_comboObject = nullptr;
        MxMotionUi::MotionCurveSelector* m_selector = nullptr;
        QVector<VarCompItem> m_varCompItems;
        QString m_restoredCurveTitle;
        QPushButton* m_btnAddCurve = nullptr;
        QPushButton* m_btnClearCurves = nullptr;
        FoldSection* m_foldVirtualGauge = nullptr;
        QComboBox* m_comboGaugeBody = nullptr;
        QComboBox* m_comboGaugeQty = nullptr;
        QComboBox* m_comboGaugeMode = nullptr;
        QSpinBox* m_spinGaugeNode = nullptr;
        mPointPickerWidget* m_gaugePicker = nullptr;
        QLabel* m_lblGaugeSummary = nullptr;
        QPushButton* m_btnJumpGaugePeak = nullptr;
        QPushButton* m_btnAddGaugeCurve = nullptr;
        QListWidget* m_listCurves = nullptr;
        QComboBox* m_comboXAxis = nullptr;
        MxFunctions::mCalcLineEdit* m_editTimeStart = nullptr;
        MxFunctions::mCalcLineEdit* m_editTimeEnd = nullptr;
        QPushButton* m_btnExport = nullptr;
        QPushButton* m_btnExportImage = nullptr;
        QSpinBox* m_spinExportInterval = nullptr;
        FoldSection* m_foldSignalAnalysis = nullptr;
        QVector<MxMotionExt::CurveStatisticalSummary> m_curveStatistics;
        QLabel* m_timeRangeIssue = nullptr;
        QTableWidget* m_tableCurveStats = nullptr;
        QComboBox* m_comboSignalTarget = nullptr;
        QComboBox* m_fftWindow = nullptr;
        QCheckBox* m_regularOnly = nullptr;
        QCheckBox* m_estimateSound = nullptr;
        QWidget* m_soundFields = nullptr;
        QDoubleSpinBox* m_radiatingArea = nullptr;
        QDoubleSpinBox* m_radiationEfficiency = nullptr;
        QPushButton* m_btnFftSpectrum = nullptr;
        QPushButton* m_btnRestoreTimePlot = nullptr;
        QPushButton* m_btnImportTestCsv = nullptr;
        QPushButton* m_btnAnalysisReport = nullptr;
        QLabel* m_lblSignalDiagnostics = nullptr;
    };

}
