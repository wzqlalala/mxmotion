#pragma once

#include "XiaoMai/MxXiaoMaiLlmClient.h"
#include "XiaoMai/MxXiaoMaiToolEngine.h"

#include <QDialog>
#include <QVector>

#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace MxXiaoMai
{
    class MxXiaoMaiConfigDialog final : public QDialog
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiConfigDialog(const QVector<ToolCatalogEntry>& toolCatalog,
                                       QWidget* parent = nullptr,
                                       const QString& mcpStatusText = QString());
        ~MxXiaoMaiConfigDialog() override;

        LlmProviderConfig currentConfig() const;
        const LlmProfileRegistry& editedRegistry() const noexcept { return m_registry; }

    private:
        void refreshProfileListWidget(const QString& selectProfileId = QString());
        void commitEditorToSelectedProfile();
        void loadProfileIntoEditor(const QString& profileId);
        void updateOfflineFieldStates();
        void createProfileFromPresetKind(const QString& presetKind);
        void duplicateSelectedProfile();
        void activateSelectedProfile();
        void deleteSelectedProfile();
        void runFetchModels();
        void runConnectivityTest();
        void saveAndAccept();

        std::shared_ptr<std::atomic<bool>> m_aliveFlag;
        bool m_fetching = false;
        bool m_testing  = false;
        bool m_loadingEditor = false;

        LlmProfileRegistry m_registry;
        QString m_editingProfileId;

        QListWidget*     m_profileList       = nullptr;
        QLabel*          m_profileCountLbl   = nullptr;
        QPushButton*     m_btnAddProfile     = nullptr;
        QPushButton*     m_btnDupProfile     = nullptr;
        QPushButton*     m_btnActivateProfile= nullptr;
        QPushButton*     m_btnDelProfile     = nullptr;

        QLineEdit*       m_profileNameEdit   = nullptr;
        QComboBox*       m_presetCombo       = nullptr;
        QCheckBox*       m_chkOfflineEngine  = nullptr;
        QLineEdit*       m_providerEdit      = nullptr;
        QLineEdit*       m_baseUrlEdit       = nullptr;
        QLineEdit*       m_apiKeyEdit        = nullptr;
        QCheckBox*       m_showKey           = nullptr;
        QComboBox*       m_modelCombo        = nullptr;
        QPushButton*     m_fetchModelsBtn    = nullptr;
        QComboBox*       m_modeCombo         = nullptr;
        QDoubleSpinBox*  m_tempSpin          = nullptr;
        QSpinBox*        m_maxTokensSpin     = nullptr;
        QCheckBox*       m_chkAnonymize      = nullptr;
        QCheckBox*       m_chkDynamicPrune   = nullptr;
        QCheckBox*       m_chkMcpAutoApprove = nullptr;
        QPlainTextEdit*  m_systemPromptEdit  = nullptr;
        QLabel*          m_statusLabel       = nullptr;
        QPushButton*     m_testBtn           = nullptr;
    };
} // namespace MxXiaoMai
