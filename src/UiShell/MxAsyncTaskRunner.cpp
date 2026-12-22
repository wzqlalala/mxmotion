#include "UiShell/MxAsyncTaskRunner.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessDialog.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <mutex>

namespace MxUi
{
    namespace
    {
        struct SharedTaskState
        {
            std::atomic<bool> cancelRequested{false};
            std::atomic<int>  progressPct{0};
            std::atomic<bool> indeterminate{false};
            std::atomic<bool> finished{false};
            std::atomic<bool> resultOk{false};
            std::atomic<Qt::HANDLE> workerTid{nullptr};

            std::mutex mtx;
            QString stageText;
            QStringList pendingLogs;
        };

        MxAsyncTaskRunner::StatusProgressSink& globalStatusSinkSlot()
        {
            static MxAsyncTaskRunner::StatusProgressSink s_sink;
            return s_sink;
        }

        QPointer<QWidget>& globalParentSlot()
        {
            static QPointer<QWidget> s_parent;
            return s_parent;
        }

        std::function<void(const QString&)>& globalLogSinkSlot()
        {
            static std::function<void(const QString&)> s_logSink;
            return s_logSink;
        }

        std::atomic<int>& activeDepthAtom()
        {
            static std::atomic<int> s_depth{0};
            return s_depth;
        }

        std::atomic<Qt::HANDLE>& lastWorkerTidAtom()
        {
            static std::atomic<Qt::HANDLE> s_tid{nullptr};
            return s_tid;
        }

        std::atomic<uint64_t>& completedCountAtom()
        {
            static std::atomic<uint64_t> s_cnt{0};
            return s_cnt;
        }

        thread_local AsyncTaskContext* tl_currentWorkerCtx = nullptr;

        QString progressBarStyleSheet()
        {
            return QStringLiteral(
                "QProgressBar {"
                "  background-color:%1; color:%2; border:1px solid %3; border-radius:%4px;"
                "  text-align:center; font-weight:600; font-size:%5px;"
                "}"
                "QProgressBar::chunk {"
                "  background-color:%6;"
                "  border-radius:%7px;"
                "}")
                .arg(MxFunctions::UiPalette::panelHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex())
                .arg(MxFunctions::UiMetrics::zoneRadius())
                .arg(MxFunctions::UiMetrics::bodyFontSize())
                .arg(MxFunctions::UiPalette::primaryHex())
                .arg(std::max(1, MxFunctions::UiMetrics::zoneRadius() - 1));
        }

        QString cancelButtonStyleSheet()
        {
            const int h = MxFunctions::UiMetrics::controlHeight();
            const int r = MxFunctions::UiMetrics::zoneRadius();
            return QStringLiteral(
                "QPushButton {"
                "  width:auto; min-width:68px; min-height:%1px; max-height:%1px; padding:0 12px;"
                "  background-color:%2; color:%3; border:1px solid %4; border-radius:%5px;"
                "}"
                "QPushButton:hover { background-color:%6; border-color:%7; }"
                "QPushButton:disabled { color:%8; border-color:%4; }")
                .arg(h)
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex())
                .arg(r)
                .arg(MxFunctions::UiPalette::hoverHex(),
                     MxFunctions::UiPalette::focusHex(),
                     MxFunctions::UiPalette::disabledHex());
        }
    } // namespace

    void MxAsyncTaskRunner::setGlobalStatusProgressSink(StatusProgressSink sink)
    {
        globalStatusSinkSlot() = std::move(sink);
    }

    void MxAsyncTaskRunner::setGlobalDefaultParent(QWidget* parent)
    {
        globalParentSlot() = parent;
    }

    void MxAsyncTaskRunner::setGlobalLogSink(std::function<void(const QString&)> logSink)
    {
        globalLogSinkSlot() = std::move(logSink);
    }

    void MxAsyncTaskRunner::reportStatusProgress(bool visible,
                                                 int percent,
                                                 bool indeterminate,
                                                 const QString& stageText)
    {
        if (auto& sink = globalStatusSinkSlot())
            sink(visible, percent, indeterminate, stageText);
    }

    bool MxAsyncTaskRunner::isBusy() noexcept
    {
        return activeDepthAtom().load(std::memory_order_relaxed) > 0;
    }

    Qt::HANDLE MxAsyncTaskRunner::lastExecutedWorkerThreadId() noexcept
    {
        return lastWorkerTidAtom().load(std::memory_order_relaxed);
    }

    uint64_t MxAsyncTaskRunner::completedAsyncTaskCount() noexcept
    {
        return completedCountAtom().load(std::memory_order_relaxed);
    }

    bool runAsyncWithProgress(const AsyncTaskOptions& opts,
                              const std::function<bool(AsyncTaskContext& ctx)>& workerFn,
                              bool* outWasCancelled)
    {
        if (outWasCancelled)
            *outWasCancelled = false;
        if (!workerFn)
            return false;

        // 1. 若当前已在后台工作线程内（例如批量优化/导入任务内部嵌套调用求解或剖分），直接内联执行并透传父级进度/取消状态，绝不跨线程触碰任何 QWidget
        if (!qApp || QThread::currentThread() != qApp->thread())
        {
            if (tl_currentWorkerCtx)
            {
                const bool ok = workerFn(*tl_currentWorkerCtx);
                if (outWasCancelled)
                    *outWasCancelled = tl_currentWorkerCtx->isCancelRequested();
                return ok;
            }
            std::atomic<bool> localCancel{false};
            AsyncTaskContext localCtx;
            localCtx.cancelFlag  = &localCancel;
            localCtx.setProgress = [](int) {};
            localCtx.setStage    = [](const QString&) {};
            localCtx.appendLog   = [](const QString&) {};
            return workerFn(localCtx);
        }

        auto state = std::make_shared<SharedTaskState>();
        state->indeterminate.store(opts.indeterminate, std::memory_order_relaxed);
        state->progressPct.store(opts.indeterminate ? -1 : 0, std::memory_order_relaxed);
        state->stageText = opts.initialStage;

        const bool isTopLevel = (activeDepthAtom().fetch_add(1, std::memory_order_acq_rel) == 0);
        struct DepthGuard
        {
            bool top;
            ~DepthGuard()
            {
                activeDepthAtom().fetch_sub(1, std::memory_order_acq_rel);
                if (top)
                    MxAsyncTaskRunner::reportStatusProgress(false, 0, false, QString());
            }
        } depthGuard{isTopLevel};

        const auto logReceiver = opts.logSink ? opts.logSink : globalLogSinkSlot();
        auto drainLogsOnMainThread = [&]() {
            QStringList batch;
            {
                std::lock_guard<std::mutex> lk(state->mtx);
                if (!state->pendingLogs.isEmpty())
                    batch.swap(state->pendingLogs);
            }
            if (logReceiver)
            {
                for (const QString& ln : batch)
                    logReceiver(ln);
            }
        };

        MxAsyncTaskRunner::reportStatusProgress(true,
                                                opts.indeterminate ? 0 : 0,
                                                opts.indeterminate,
                                                opts.initialStage);

        // 2. 构建无边框主题化进度弹窗（仅在顶层且非静默属性时按延迟阈值平滑展示）
        const bool silentUi = qApp->property("mxmotion_silent_ui").toBool();
        QWidget* hostParent = opts.parent ? opts.parent : globalParentSlot().data();
        QPointer<MechMainWindow::mFramelessDialog> dlg;
        QLabel* lblStage   = nullptr;
        QLabel* lblElapsed = nullptr;
        QProgressBar* bar  = nullptr;
        QPushButton* btnCancel = nullptr;

        if (isTopLevel && (!silentUi || opts.forceShowDialog))
        {
            auto* rawDlg = new MechMainWindow::mFramelessDialog(hostParent);
            rawDlg->setObjectName(QStringLiteral("mxAsyncProgressDialog"));
            rawDlg->setProperty("mxAsyncProgressDialog", true);
            rawDlg->setWindowTitle(opts.title);
            rawDlg->setTitleBarCloseOnly(true);
            rawDlg->setWindowModality(Qt::WindowModal);
            rawDlg->setFixedSize(420, opts.cancellable ? 156 : 128);

            auto* body = new QWidget(rawDlg);
            body->setStyleSheet(QStringLiteral("background-color:%1;").arg(MxFunctions::UiPalette::surfaceHex()));
            auto* vLay = new QVBoxLayout(body);
            const int insetX = MxFunctions::UiMetrics::windowInset() * 2;
            const int insetY = MxFunctions::UiMetrics::rowGap() * 2;
            vLay->setContentsMargins(insetX, insetY, insetX, insetY);
            vLay->setSpacing(MxFunctions::UiMetrics::rowGap() + 2);

            auto* topRow = new QHBoxLayout();
            topRow->setContentsMargins(0, 0, 0, 0);
            topRow->setSpacing(8);

            lblStage = new QLabel(opts.initialStage, body);
            lblStage->setWordWrap(true);
            lblStage->setStyleSheet(QStringLiteral("color:%1; font-size:%2px; background:transparent;")
                .arg(MxFunctions::UiPalette::textHex())
                .arg(MxFunctions::UiMetrics::bodyFontSize()));

            lblElapsed = new QLabel(QStringLiteral("0.0 s"), body);
            lblElapsed->setAlignment(Qt::AlignRight | Qt::AlignTop);
            lblElapsed->setMinimumWidth(52);
            lblElapsed->setStyleSheet(QStringLiteral("color:%1; font-size:%2px; background:transparent;")
                .arg(MxFunctions::UiPalette::labelHex())
                .arg(MxFunctions::UiMetrics::bodyFontSize()));

            topRow->addWidget(lblStage, 1);
            topRow->addWidget(lblElapsed, 0);
            vLay->addLayout(topRow);

            bar = new QProgressBar(body);
            bar->setFixedHeight(MxFunctions::UiMetrics::controlHeight() - 2);
            bar->setStyleSheet(progressBarStyleSheet());
            if (opts.indeterminate)
            {
                bar->setRange(0, 0);
            }
            else
            {
                bar->setRange(0, 100);
                bar->setValue(0);
            }
            vLay->addWidget(bar);
            if (opts.createDetailWidget) {
                if (auto* detail=opts.createDetailWidget(body)) {
                    vLay->addWidget(detail);
                    rawDlg->setFixedSize(554,rawDlg->height()+detail->sizeHint().height()+vLay->spacing());
                }
            }

            if (opts.cancellable)
            {
                auto* btnRow = new QHBoxLayout();
                btnRow->setContentsMargins(0, 2, 0, 0);
                btnRow->addStretch(1);
                btnCancel = new QPushButton(QStringLiteral("中止"), body);
                btnCancel->setObjectName(QStringLiteral("mxAsyncCancelBtn"));
                btnCancel->setToolTip(QStringLiteral("中止当前正在后台执行的计算任务"));
                btnCancel->setProperty("mxBtnNoTheme", true);
                btnCancel->setProperty("mxBtnNoMinCap", true);
                btnCancel->setStyleSheet(cancelButtonStyleSheet());
                btnRow->addWidget(btnCancel);
                vLay->addLayout(btnRow);
            }

            rawDlg->setContentWidget(body);
            dlg = rawDlg;

            auto requestSafeCancel = [state, &lblStage, &btnCancel]() {
                if (!state->finished.load(std::memory_order_acquire))
                {
                    state->cancelRequested.store(true, std::memory_order_relaxed);
                    {
                        std::lock_guard<std::mutex> lk(state->mtx);
                        state->stageText = QStringLiteral("正在安全中止后台任务，请稍候...");
                    }
                    if (lblStage)
                        lblStage->setText(QStringLiteral("正在安全中止后台任务，请稍候..."));
                    if (btnCancel)
                        btnCancel->setEnabled(false);
                }
            };

            if (btnCancel)
                QObject::connect(btnCancel, &QPushButton::clicked, rawDlg, requestSafeCancel);
            QObject::connect(rawDlg, &QDialog::rejected, rawDlg, [state, requestSafeCancel]() {
                if (state && !state->finished.load(std::memory_order_acquire))
                    requestSafeCancel();
            });
        }

        // 3. 启动真实后台工作线程执行纯计算 / IO
        QEventLoop waitLoop;
        QElapsedTimer wallClock;
        wallClock.start();

        QThread* workerThread = QThread::create([state, workerFn]() {
            const Qt::HANDLE tid = QThread::currentThreadId();
            state->workerTid.store(tid, std::memory_order_relaxed);
            lastWorkerTidAtom().store(tid, std::memory_order_relaxed);

            AsyncTaskContext ctx;
            ctx.cancelFlag = &state->cancelRequested;
            ctx.setProgress = [state](int pct) {
                if (pct < 0)
                {
                    state->indeterminate.store(true, std::memory_order_relaxed);
                    state->progressPct.store(-1, std::memory_order_relaxed);
                }
                else
                {
                    state->indeterminate.store(false, std::memory_order_relaxed);
                    state->progressPct.store(std::clamp(pct, 0, 100), std::memory_order_relaxed);
                }
            };
            ctx.setStage = [state](const QString& st) {
                std::lock_guard<std::mutex> lk(state->mtx);
                state->stageText = st;
            };
            ctx.appendLog = [state](const QString& lg) {
                std::lock_guard<std::mutex> lk(state->mtx);
                state->pendingLogs.push_back(lg);
            };

            AsyncTaskContext* prevCtx = tl_currentWorkerCtx;
            tl_currentWorkerCtx = &ctx;
            bool ok = false;
            try
            {
                ok = workerFn(ctx);
            }
            catch (...)
            {
                ok = false;
            }
            tl_currentWorkerCtx = prevCtx;

            if (state->cancelRequested.load(std::memory_order_relaxed))
                ok = false;
            state->resultOk.store(ok, std::memory_order_release);
            state->finished.store(true, std::memory_order_release);
            completedCountAtom().fetch_add(1, std::memory_order_relaxed);
        });

        QObject::connect(workerThread, &QThread::finished, &waitLoop, &QEventLoop::quit, Qt::QueuedConnection);

        bool dialogShown = false;
        auto syncUiTick = [&]() {
            drainLogsOnMainThread();
            if (state->finished.load(std::memory_order_acquire))
            {
                waitLoop.quit();
                return;
            }

            const qint64 elapsedMs = wallClock.elapsed();
            if (!dialogShown && !dlg.isNull() && !state->finished.load(std::memory_order_acquire) &&
                elapsedMs >= std::max(0, opts.showDialogDelayMs))
            {
                dialogShown = true;
                dlg->show();
                dlg->raise();
            }

            const bool indet = state->indeterminate.load(std::memory_order_relaxed);
            const int pct = state->progressPct.load(std::memory_order_relaxed);
            QString curStage;
            {
                std::lock_guard<std::mutex> lk(state->mtx);
                curStage = state->stageText;
            }

            MxAsyncTaskRunner::reportStatusProgress(true, std::max(0, pct), indet, curStage);

            if (!dlg.isNull())
            {
                if (lblStage && lblStage->text() != curStage)
                    lblStage->setText(curStage);
                if (lblElapsed)
                    lblElapsed->setText(QStringLiteral("%1 s").arg(static_cast<double>(elapsedMs) / 1000.0, 0, 'f', 1));
                if (bar)
                {
                    if (indet)
                    {
                        if (bar->maximum() != 0)
                            bar->setRange(0, 0);
                    }
                    else
                    {
                        if (bar->maximum() != 100)
                            bar->setRange(0, 100);
                        bar->setValue(std::clamp(pct, 0, 100));
                    }
                }
            }
        };

        QTimer uiPollTimer;
        uiPollTimer.setInterval(35);
        QObject::connect(&uiPollTimer, &QTimer::timeout, &waitLoop, syncUiTick);

        if (opts.showDialogDelayMs <= 0 && !dlg.isNull())
        {
            dialogShown = true;
            dlg->show();
            dlg->raise();
        }

        uiPollTimer.start();
        workerThread->start();
        if (!state->finished.load(std::memory_order_acquire))
            waitLoop.exec();
        uiPollTimer.stop();

        workerThread->wait();
        delete workerThread;
        drainLogsOnMainThread();

        if (!dlg.isNull())
        {
            dlg->blockSignals(true);
            dlg->hide();
            dlg->close();
            dlg->deleteLater();
        }

        const bool wasCancelled = state->cancelRequested.load(std::memory_order_relaxed);
        if (outWasCancelled)
            *outWasCancelled = wasCancelled;
        return state->resultOk.load(std::memory_order_acquire) && !wasCancelled;
    }
} // namespace MxUi
