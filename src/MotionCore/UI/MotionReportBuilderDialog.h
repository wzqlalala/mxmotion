#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionPostSignalAnalyzer.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVector>

namespace MxMotionExt
{
    enum class MotionReportTemplateId
    {
        StandardMultibody = 0,
        InstituteSignoff,
        ExecutiveSummary,
        EnglishDelivery
    };

    struct MotionReportTemplatePreset
    {
        MotionReportTemplateId id = MotionReportTemplateId::StandardMultibody;
        QString name;
        QString subtitle;
        QString badge;
        QString description;
        bool english = false;
        bool incCoverSignoff = true;
        bool incKpiSummary = true;
        bool incTopology = true;
        bool incViewportImage = true;
        bool incCurveImage = true;
        bool incCurveStats = true;
        bool incFftNoise = true;
        bool incTestCompare = true;
        bool incFlexDiagnostics = true;
        bool incConclusion = true;
    };

    struct MotionReportBuildOptions
    {
        MotionReportTemplateId templateId = MotionReportTemplateId::StandardMultibody;
        QString reportTitle;
        QString projectNumber;
        QString assemblyTag;
        QString companyName;
        QString docRevision = QStringLiteral("Rev.0");
        QString author;
        QString checker;
        QString approver;
        QString conclusionNote;

        bool incCoverSignoff = true;
        bool incKpiSummary = true;
        bool incTopology = true;
        bool incViewportImage = true;
        bool incCurveImage = true;
        bool incCurveStats = true;
        bool incFftNoise = true;
        bool incTestCompare = true;
        bool incFlexDiagnostics = true;
        bool incConclusion = true;
    };

    /**
     * @brief 多体动力学可视化多模板签审报告生成器（支持原生 Word .docx / PDF / HTML）
     */
    class MX_EXT_MOTION_EXPORT MotionReportBuilderDialog final : public QDialog
    {
        Q_OBJECT
    public:
        explicit MotionReportBuilderDialog(const AnalysisReportPayload& payload,
                                           QWidget* parent = nullptr);

        static QVector<MotionReportTemplatePreset> builtinTemplates();
        static MotionReportTemplatePreset templatePreset(MotionReportTemplateId id);

        static QString buildTemplatedHtml(const AnalysisReportPayload& payload,
                                          const MotionReportBuildOptions& opts);

        static bool exportTemplatedDocx(const AnalysisReportPayload& payload,
                                        const MotionReportBuildOptions& opts,
                                        const QString& docxPath,
                                        QString* outError = nullptr);

        static bool exportTemplatedPdf(const QString& html,
                                       const QString& pdfPath,
                                       QString* outError = nullptr);

        static bool exportTemplatedHtml(const QString& html,
                                        const QString& htmlPath,
                                        QString* outError = nullptr);

    private:
        void applyTemplatePreset(MotionReportTemplateId id);
        MotionReportBuildOptions collectOptions() const;
        void refreshLivePreview();
        QString defaultFileStem() const;

        AnalysisReportPayload m_payload;
        MotionReportTemplateId m_activeTemplate = MotionReportTemplateId::StandardMultibody;

        QListWidget* m_templateNav = nullptr;
        QLabel* m_lblTitle = nullptr;
        QLabel* m_lblBadge = nullptr;
        QLabel* m_lblDesc = nullptr;
        QTabWidget* m_rightTabs = nullptr;

        QLineEdit* m_edtTitle = nullptr;
        QLineEdit* m_edtProjNo = nullptr;
        QLineEdit* m_edtAssemblyTag = nullptr;
        QLineEdit* m_edtCompany = nullptr;
        QLineEdit* m_edtRev = nullptr;
        QLineEdit* m_edtAuthor = nullptr;
        QLineEdit* m_edtChecker = nullptr;
        QLineEdit* m_edtApprover = nullptr;
        QPlainTextEdit* m_edtConclusion = nullptr;

        QCheckBox* m_chkCover = nullptr;
        QCheckBox* m_chkKpi = nullptr;
        QCheckBox* m_chkTopo = nullptr;
        QCheckBox* m_chkVp = nullptr;
        QCheckBox* m_chkCurve = nullptr;
        QCheckBox* m_chkStats = nullptr;
        QCheckBox* m_chkFft = nullptr;
        QCheckBox* m_chkTest = nullptr;
        QCheckBox* m_chkFlexDiag = nullptr;
        QCheckBox* m_chkConclusion = nullptr;

        QTextBrowser* m_previewBrowser = nullptr;
    };
} // namespace MxMotionExt
