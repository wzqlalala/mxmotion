#pragma once

#include "Foundation/MxDomesticCompliance.h"
#include "mFramelessDialog.h"

class QLabel;
class QTableWidget;

namespace MxUi
{
    // 国产操作系统适配与自主可控合规审查对话框
    class MxDomesticComplianceDialog final : public MechMainWindow::mFramelessDialog
    {
        Q_OBJECT
    public:
        explicit MxDomesticComplianceDialog(const QString& activeGraphicsBackend = QString(),
                                            QWidget* parent = nullptr);
        ~MxDomesticComplianceDialog() override = default;

        void runAuditNow();
        const MxFoundation::DomesticComplianceReport& lastReport() const { return m_report; }

    private:
        QString m_graphicsBackend;
        MxFoundation::DomesticComplianceReport m_report;
        QLabel* m_lblEnvSummary = nullptr;
        QLabel* m_lblVerdict    = nullptr;
        QTableWidget* m_checkTable = nullptr;
        QTableWidget* m_sbomTable  = nullptr;
        QLabel* m_lblExportStatus  = nullptr;
    };
} // namespace MxUi
