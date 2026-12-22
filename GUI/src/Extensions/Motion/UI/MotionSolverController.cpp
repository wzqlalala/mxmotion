#include "MotionSolverController.h"
#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mGlobalSignals.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace MxMotionExt
{
    QWidget* trialLiveTable(const MotionOcc::NativeMotionInput&,QWidget*,MotionOcc::SolverCallbacks&);
    namespace
    {
        class NativeSolveThread final : public QThread
        {
        public:
            NativeSolveThread(MotionOcc::NativeMotionInput&& in,
                              std::atomic<bool>& cancelFlag,
                              std::atomic<int>& progressValue,
                              QObject* parent = nullptr)
                : QThread(parent),
                  input(std::move(in)),
                  m_cancel(cancelFlag),
                  m_progress(progressValue)
            {}

            MotionOcc::NativeMotionInput input;
            MotionOcc::RigidResult result;
            MotionOcc::SolverCallbacks cb;
            MotionOcc::SolveStatus status = MotionOcc::SolveStatus::Failed;
            QString error;

        protected:
            void run() override
            {
                cb.stopRequested = [this]() { return m_cancel.load(std::memory_order_relaxed); };
                cb.progress = [this](double fraction) {
                    const int pct = std::clamp(static_cast<int>(fraction * 100.0), 0, 100);
                    m_progress.store(pct, std::memory_order_relaxed);
                };
                status = MotionOcc::solveNativeMotion(input, result, error, cb);
            }

        private:
            std::atomic<bool>& m_cancel;
            std::atomic<int>& m_progress;
        };

        void logOutput(const QString& text, bool isError = false)
        {
            emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(text, isError);
        }
    }

    MotionSolverController* MotionSolverController::instance()
    {
        static MotionSolverController s_ctrl;
        return &s_ctrl;
    }

    void MotionSolverController::stopSolve()
    {
        m_cancelRequested.store(true, std::memory_order_relaxed);
    }

    void MotionSolverController::startSolve(int scenarioId, QWidget* parent)
    {
        if (m_busy.load()) {
            logOutput(QStringLiteral("当前已有求解任务正在运行，请等待完成或先停止求解。"), true);
            return;
        }
        if (!getCVM || !getCVM->getModelData()) {
            logOutput(QStringLiteral("求解失败：当前没有活动视口模型。"), true);
            return;
        }

        ModelData::mModelData* model = getCVM->getModelData();
        auto& rec = mxMotionRecord(model);
        if (scenarioId < 0) {
            const auto ids = rec.scenarios.getAllIDs();
            if (ids.empty()) {
                // 若用户尚未创建求解方案，自动创建一个默认 1.0s 动力学方案以便一键求解
                const int newId = rec.scenarios.createID();
                auto* sc = new MechMotionData::mMotionScenario(newId, rec.createMotionName(MxFunctions::Physical_MotionScenario, QStringLiteral("求解方案")));
                sc->setEndTime(1.0);
                sc->setStepSize(0.01);
                sc->setGravity(QVector3D(0.0f, 0.0f, -9810.0f));
                rec.scenarios.addData(sc);
                scenarioId = newId;
                emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, scenarioId);
            } else {
                const int activeScenId = MotionPanelHub::instance()->defaultScenarioId();
                scenarioId = (activeScenId >= 0 && rec.scenarios.getData(activeScenId)) ? activeScenId : *ids.begin();
            }
        }

        const bool fromMpcomm = (qApp && qApp->property("mpcomm_solve_requested").toBool())
                             || (qApp && qApp->property("mxmotion_silent_ui").toBool());
        if (qApp)
            qApp->setProperty("mpcomm_solve_requested", false);

        QWidget* hostWin = motionDialogParent(parent);

        logOutput(QStringLiteral("开始准备求解输入（方案 ID=%1）...").arg(scenarioId));
        MotionOcc::NativeMotionInput prepared;
        QString prepError;
        if (!prepareBaseNativeMotion(model, rec, scenarioId, prepared, prepError,
                                     [](const QString& msg) { logOutput(msg, false); })) {
            logOutput(QStringLiteral("求解前处理校验未通过：%1").arg(prepError), true);
            if (!fromMpcomm)
                MechMainWindow::mFramelessMessageBox::warning(hostWin, QStringLiteral("求解前处理检查"), prepError);
            return;
        }

        // 自动备份当前求解快照到 WorkingDir
        {
            const QString workDir = QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir");
            QDir().mkpath(workDir);
            QString ignoreErr;
            MotionOcc::writeNativeMotionDocument(
                QStringLiteral("%1/motion_setup_scenario%2.motion.json").arg(workDir).arg(scenarioId),
                prepared.document, ignoreErr, false);
        }

        m_busy.store(true);
        m_cancelRequested.store(false);
        m_progress.store(0);

        emit MotionWorkbenchSignals::instance()->solveStartedSig(scenarioId);
        emit MotionWorkbenchSignals::instance()->mpcommSolverStatusChanged(QStringLiteral("started"), {});

        MechMainWindow::mFramelessDialog* progressDlg = nullptr;
        QLabel* progressLbl = nullptr;
        QPushButton* cancelBtn = nullptr;
        m_progressBar = nullptr;
        if (!fromMpcomm) {
            progressDlg = new MechMainWindow::mFramelessDialog(hostWin);
            progressDlg->setTitleBarCloseOnly(true);
            progressDlg->setWindowTitle(QStringLiteral("求解计算"));
            progressDlg->setWindowModality(Qt::WindowModal);
            auto* pLay = new QVBoxLayout();
            const int inset = MxFunctions::UiMetrics::windowInset() * 2;
            pLay->setContentsMargins(inset, MxFunctions::UiMetrics::rowGap() * 2, inset, MxFunctions::UiMetrics::rowGap() * 2);
            pLay->setSpacing(MxFunctions::UiMetrics::rowGap() + 2);

            progressLbl = new QLabel(QStringLiteral("正在求解计算..."));
            pLay->addWidget(progressLbl);

            auto* bar = new QProgressBar();
            bar->setRange(0, 100);
            bar->setValue(0);
            bar->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
            pLay->addWidget(bar);
            m_progressBar = bar;

            auto* bRow = new QHBoxLayout();
            bRow->addStretch();
            cancelBtn = new QPushButton(QStringLiteral("中止"));
            styleMotionSecondaryButton(cancelBtn);
            bRow->addWidget(cancelBtn);
            pLay->addLayout(bRow);

            progressDlg->setExternalLayout(pLay, true);
            progressDlg->resize(420, 160);
            progressDlg->show();
            m_progressDialog = progressDlg;
        }

        const int modelId = model->getModelDataID();
        auto* worker = new NativeSolveThread(std::move(prepared), m_cancelRequested, m_progress, this);
        if (progressDlg) {
            if (auto* readings=trialLiveTable(worker->input,progressDlg,worker->cb)) {
                auto* pane=m_progressBar->parentWidget();
                if(auto* v=qobject_cast<QVBoxLayout*>(pane->layout())) v->insertWidget(2,readings);
                progressDlg->resize(560,370);
                if(worker->input.document.root["measurementView"].toObject()["viewportLabels"].toBool() && hostWin &&
                    hostWin->width()>1250 && hostWin->height()>650)
                    progressDlg->move(hostWin->mapToGlobal(QPoint(hostWin->width()-585,194)));
            }
        }
        m_workerThread = worker;

        auto* pollTimer = new QTimer(this);
        connect(pollTimer, &QTimer::timeout, this, [this, scenarioId]() {
            const int pct = m_progress.load(std::memory_order_relaxed);
            if (m_progressBar)
                m_progressBar->setValue(pct);
            emit MotionWorkbenchSignals::instance()->solveProgressSig(scenarioId, pct);
        });
        pollTimer->start(80);

        if (progressDlg && cancelBtn && progressLbl) {
            auto requestCancel = [this, progressLbl, cancelBtn]() {
                if (progressLbl)
                    progressLbl->setText(QStringLiteral("正在安全中止求解..."));
                if (cancelBtn)
                    cancelBtn->setEnabled(false);
                stopSolve();
            };
            connect(cancelBtn, &QPushButton::clicked, progressDlg, requestCancel);
            connect(progressDlg, &QDialog::rejected, this, requestCancel);
        }

        connect(worker, &QThread::finished, this, [=]() {
            pollTimer->stop();
            pollTimer->deleteLater();
            if (m_progressDialog) {
                m_progressDialog->blockSignals(true);
                m_progressDialog->close();
                m_progressDialog->deleteLater();
            }
            m_progressBar = nullptr;
            m_busy.store(false);

            const bool ok = (worker->status == MotionOcc::SolveStatus::Completed);
            ModelData::mModelData* targetModel = nullptr;
            if (auto* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                targetModel = targetVm->getModelData();
            if (!targetModel && getCVM && getCVM->getModelData() && getCVM->getModelData()->getModelDataID() == modelId)
                targetModel = getCVM->getModelData();

            const bool retained = !worker->result.frames.empty();
            if (retained && targetModel) {
                auto& targetRec = mxMotionRecord(targetModel);
                for (const auto& d : worker->result.diagnostics)
                    logOutput(QStringLiteral("  [求解诊断] %1").arg(d), false);
                const QStringList unavailable = syncSolvedResultToScenario(
                    targetModel, targetRec, scenarioId, worker->input, worker->result);
                if (!unavailable.isEmpty()) {
                    logOutput(QStringLiteral("提示：部分结果通道不可用：%1").arg(unavailable.join(QStringLiteral(", "))), false);
                }
                if (!worker->result.complete()) {
                    const double lastT = worker->result.frames.empty() ? 0.0 : worker->result.frames.back().seconds;
                    logOutput((MotionOcc::terminationText(worker->result.termination)+QStringLiteral("，已保留截至 t=%1 s 的 %2 帧有效结果。"))
                                  .arg(lastT, 0, 'g', 8)
                                  .arg(worker->result.frames.size()), true);
                } else {
                    logOutput(QStringLiteral("求解完成：共生成 %1 帧结果。")
                                  .arg(worker->result.frames.size()));
                }
            } else if (worker->status == MotionOcc::SolveStatus::Stopped) {
                logOutput(QStringLiteral("用户已中止求解。"), true);
            } else {
                logOutput(QStringLiteral("求解失败：%1").arg(worker->error), true);
            }

            emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenarioId);
            emit MotionWorkbenchSignals::instance()->solveFinishedSig(scenarioId, retained);
            emit MotionWorkbenchSignals::instance()->mpcommSolverStatusChanged(
                retained ? (worker->result.complete()?QStringLiteral("finished"):QStringLiteral("partial")) : QStringLiteral("failed"), {});

            if (!fromMpcomm) {
                if (retained) {
                    if (!worker->result.complete()) {
                        const double lastT = worker->result.frames.empty() ? 0.0 : worker->result.frames.back().seconds;
                        const QString lastDiag = worker->result.diagnostics.isEmpty()
                            ? QStringLiteral("请在信息输出窗口查看详细诊断。")
                            : worker->result.diagnostics.last();
                        MechMainWindow::mFramelessMessageBox::warning(
                            hostWin,
                            MotionOcc::terminationText(worker->result.termination),
                            QStringLiteral("已保留截至 %1 s 的 %2 帧有效结果。可在求解记录中查看事件及中止对象。\n\n%3")
                                .arg(lastT, 0, 'g', 8)
                                .arg(worker->result.frames.size())
                                .arg(lastDiag));
                    } else {
                        MechMainWindow::mFramelessMessageBox::information(
                            hostWin, QStringLiteral("求解完成"), QStringLiteral("计算完成。"));
                    }
                } else if (worker->status != MotionOcc::SolveStatus::Stopped) {
                    MechMainWindow::mFramelessMessageBox::warning(hostWin, QStringLiteral("求解未完成"), worker->error);
                }
            }
            worker->deleteLater();
        });

        worker->start();
    }

    MotionOcc::MotionDiagnosticReport MotionSolverController::buildDiagnostics(ModelData::mModelData* model, int scenarioId) const
    {
        if (!model)
            return {};
        auto& rec = mxMotionRecord(model);
        syncRecordToDocument(model, rec);
        return MotionOcc::diagnoseNativeMotion(
            rec.extDoc, scenarioId,
            [model, &rec](int scId, MotionOcc::NativeMotionInput& outInput, QString& outErr) {
                return prepareBaseNativeMotion(model, rec, scId, outInput, outErr);
            });
    }

    void MotionSolverController::showDiagnosticsDialog(QWidget* parent, int scenarioId, const QString& focusCategory)
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        const auto report = buildDiagnostics(getCVM->getModelData(), scenarioId);

        MechMainWindow::mFramelessDialog dlg(motionDialogParent(parent));
        dlg.setWindowTitle(focusCategory.isEmpty()
            ? QStringLiteral("多体机构约束与模型完整性诊断")
            : QStringLiteral("诊断检查 · %1").arg(focusCategory));
        auto* layout = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset();
        layout->setContentsMargins(inset, inset, inset, inset);
        layout->setSpacing(MxFunctions::UiMetrics::rowGap());

        QString summary = QStringLiteral("运动体: %1（活动 %2 / 固定 %3 / 柔性体 %4） | 运动副: %5 | 驱动: %6 | 力元/执行器: %7")
                              .arg(report.totalBodies).arg(report.movingBodies).arg(report.fixedBodies).arg(report.flexBodies)
                              .arg(report.activeJoints).arg(report.activeDrives).arg(report.activeForces);
        if (report.hasJacobianAnalysis) {
            summary += QStringLiteral("\n速度自由度: %1 | 约束方程数: %2 | 雅可比秩: %3 | 真实有效自由度: %4 | 冗余约束: %5 | 最大初始装配残差: %6")
                           .arg(report.velocityDofs).arg(report.constraintEquations).arg(report.jacobianRank)
                           .arg(report.effectiveDofs).arg(report.redundantEquations)
                           .arg(report.maxInitialViolation, 0, 'g', 5);
        }
        auto* summaryLbl = new QLabel(summary);
        summaryLbl->setWordWrap(true);
        summaryLbl->setStyleSheet(QStringLiteral("padding: 8px; background-color: %1; color: %2; border: 1px solid %3; border-radius: %4px;")
                                      .arg(MxFunctions::UiPalette::panelHex(),
                                           MxFunctions::UiPalette::textHex(),
                                           MxFunctions::UiPalette::borderHex())
                                      .arg(MxFunctions::UiMetrics::zoneRadius()));
        layout->addWidget(summaryLbl);

        auto* table = new QTableWidget(0, 4);
        table->setHorizontalHeaderLabels({QStringLiteral("级别"), QStringLiteral("类别"), QStringLiteral("对象"), QStringLiteral("诊断说明")});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);

        for (const auto& item : report.items) {
            if (!focusCategory.isEmpty() && item.category != focusCategory && item.severity == MotionOcc::MotionDiagnosticItem::Severity::Pass)
                continue;
            const int r = table->rowCount();
            table->insertRow(r);
            const QString sevText = item.severity == MotionOcc::MotionDiagnosticItem::Severity::Error
                ? QStringLiteral("错误")
                : (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Warning ? QStringLiteral("警告") : QStringLiteral("通过"));
            auto* sItem = new QTableWidgetItem(sevText);
            sItem->setForeground(item.severity == MotionOcc::MotionDiagnosticItem::Severity::Error
                ? MxFunctions::UiPalette::error()
                : (item.severity == MotionOcc::MotionDiagnosticItem::Severity::Warning
                       ? MxFunctions::UiPalette::warning()
                       : MxFunctions::UiPalette::success()));
            table->setItem(r, 0, sItem);
            table->setItem(r, 1, new QTableWidgetItem(item.category));
            table->setItem(r, 2, new QTableWidgetItem(item.entityName));
            table->setItem(r, 3, new QTableWidgetItem(item.message));
        }
        layout->addWidget(table, 1);

        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch();
        auto* closeBtn = new QPushButton(QStringLiteral("关闭"));
        styleMotionSecondaryButton(closeBtn);
        connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
        btnRow->addWidget(closeBtn);
        layout->addLayout(btnRow);

        dlg.setExternalLayout(layout, true);
        dlg.resize(820, 520);
        dlg.exec();
    }
}
