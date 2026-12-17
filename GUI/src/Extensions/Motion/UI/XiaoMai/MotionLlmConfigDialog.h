#pragma once
#pragma execution_character_set("utf-8")
#include "MotionBaseCompat.h"


#include "MotionLlmClient.h"
#include <QDialog>
#include <QFutureWatcher>
#include <QStringList>
#include <atomic>
#include <memory>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace MxMotionExt {

class MX_EXT_MOTION_EXPORT LlmConfigDialog final : public QDialog {
    Q_OBJECT
public:
    explicit LlmConfigDialog(QWidget* parent = nullptr);
    ~LlmConfigDialog() override;

    LlmProviderConfig currentConfig() const;

private:
    struct FetchModelsOutcome {
        bool ok = false;
        QStringList models;
        QString endpoint;
        int latencyMs = 0;
        QString error;
    };
    struct TestConnOutcome {
        bool ok = false;
        QString reply;
        QString endpoint;
        int latencyMs = 0;
        QString error;
    };

    void runFetchModels();
    void runConnectivityTest();
    void saveAndAccept();

    QLineEdit* providerEdit_ = nullptr;
    QLineEdit* baseUrlEdit_ = nullptr;
    QLineEdit* apiKeyEdit_ = nullptr;
    QComboBox* modelCombo_ = nullptr;
    QPushButton* fetchModelsBtn_ = nullptr;
    QComboBox* modeCombo_ = nullptr;
    QDoubleSpinBox* tempSpin_ = nullptr;
    QSpinBox* maxTokensSpin_ = nullptr;
    QPlainTextEdit* systemPromptEdit_ = nullptr;
    QLabel* testStatusLabel_ = nullptr;
    QPushButton* testBtn_ = nullptr;

    QFutureWatcher<FetchModelsOutcome>* fetchWatcher_ = nullptr;
    QFutureWatcher<TestConnOutcome>* testWatcher_ = nullptr;
    std::shared_ptr<std::atomic<bool>> cancelFlag_;
};

} // namespace MxMotionExt
