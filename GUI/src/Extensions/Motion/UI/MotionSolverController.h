#pragma once
#pragma execution_character_set("utf-8")

#include "MotionModelStore.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMotionSolver.h"

#include <QObject>
#include <QPointer>
#include <QThread>
#include <atomic>

class QWidget;
class QDialog;
class QProgressBar;

namespace MxMotionExt
{
    class MX_EXT_MOTION_EXPORT MotionSolverController final : public QObject
    {
        Q_OBJECT
    public:
        static MotionSolverController* instance();

        bool isBusy() const { return m_busy.load(); }
        void startSolve(int scenarioId = -1, QWidget* parent = nullptr);
        void stopSolve();

        MotionOcc::MotionDiagnosticReport buildDiagnostics(ModelData::mModelData* model, int scenarioId = -1) const;
        void showDiagnosticsDialog(QWidget* parent = nullptr, int scenarioId = -1, const QString& focusCategory = {});

    private:
        MotionSolverController() = default;
        std::atomic<bool> m_busy{false};
        std::atomic<bool> m_cancelRequested{false};
        std::atomic<int> m_progress{0};
        QPointer<QThread> m_workerThread;
        QPointer<QDialog> m_progressDialog;
        QPointer<QProgressBar> m_progressBar;
    };
}
