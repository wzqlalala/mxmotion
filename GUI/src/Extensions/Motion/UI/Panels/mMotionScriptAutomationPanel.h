#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mPanelBase.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MechMainWindow
{
    /**
     * @brief 专业定制开发模块：全局参数表与自动化批处理脚本控制台面板（适配 <= 250 px 窄侧栏）
     */
    class MX_EXT_MOTION_EXPORT mMotionScriptAutomationPanel final : public mPanelBase
    {
        Q_OBJECT
    public:
        explicit mMotionScriptAutomationPanel(QWidget* parent = nullptr);
        ~mMotionScriptAutomationPanel() override;

        // focusSection: 0 = 脚本控制台, 1 = 全局参数表
        void openAutomationPanel(int focusSection = 0);
        void uneditAutomationPanel();

        void refreshParameterTable();

        // 修改全局参数并同步到多体模型与宏录制缓冲区
        bool setEntityNumericParameter(
            const QString& collection,
            int entityId,
            const QString& fieldKey,
            double newValue,
            QString* outError = nullptr);

        // 执行批处理自动化脚本（支持 set / clone_scenario / solve / export_loads / export_report）
        bool executeAutomationScript(
            const QString& scriptText,
            QStringList* outExecutionLogs = nullptr,
            QString* outError = nullptr);

        // 导出工程定制 Python 批处理与参数扫描脚本 (*.py)
        bool exportPythonBatchScript(
            const QString& pyFilePath,
            QString* outError = nullptr) const;

        QString currentScriptText() const;
        void setScriptText(const QString& scriptText);

    private:
        void setupUI();
        void appendRecordedMacroLine(const QString& cmdLine);

        bool m_rebuildingTable = false;
        QStringList m_recordedMacroLines;

        QVBoxLayout* m_mainLayout = nullptr;
        FoldSection* m_foldParamTable = nullptr;
        QTableWidget* m_tableParams = nullptr;
        QPushButton* m_btnRefreshParams = nullptr;
        QPushButton* m_btnMacroFromParams = nullptr;

        FoldSection* m_foldScriptConsole = nullptr;
        QPlainTextEdit* m_editScript = nullptr;
        QPushButton* m_btnRunScript = nullptr;
        QPushButton* m_btnExportPython = nullptr;
        QLabel* m_lblConsoleOutput = nullptr;
    };
} // namespace MechMainWindow
