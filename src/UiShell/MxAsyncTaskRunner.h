#pragma once

#include <QString>
#include <QtGlobal>

#include <atomic>
#include <functional>

class QWidget;

namespace MxUi
{
    struct AsyncTaskContext
    {
        std::atomic<bool>* cancelFlag = nullptr;
        std::function<void(int percent)> setProgress;       // 0..100；传入 <0 切换为无确定比例滚动进度条
        std::function<void(const QString& stage)> setStage; // 线程安全更新当前阶段提示文本
        std::function<void(const QString& log)> appendLog;  // 线程安全追加日志（由主线程定时器排空至日志窗）

        bool isCancelRequested() const noexcept
        {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        }
    };

    struct AsyncTaskOptions
    {
        QString title = QStringLiteral("正在执行任务");
        QString initialStage = QStringLiteral("正在后台多线程计算，请稍候...");
        bool cancellable = true;
        bool indeterminate = false;
        bool forceShowDialog = false; // 即使在 mxmotion_silent_ui 无人值守测试态下也强制弹出真实进度窗（供自检验证）
        int showDialogDelayMs = 25; // >0 时对瞬时微操作防闪烁，超过阈值立即弹出无边框进度窗；状态栏进度条 0ms 即时响应
        QWidget* parent = nullptr;
        std::function<void(const QString&)> logSink;
        // 可选的进度详情。只在主线程创建，生命周期由进度窗管理。
        std::function<QWidget*(QWidget*)> createDetailWidget;
    };

    class MxAsyncTaskRunner
    {
    public:
        using StatusProgressSink = std::function<void(bool visible,
                                                      int percent,
                                                      bool indeterminate,
                                                      const QString& stageText)>;

        static void setGlobalStatusProgressSink(StatusProgressSink sink);
        static void setGlobalDefaultParent(QWidget* parent);
        static void setGlobalLogSink(std::function<void(const QString&)> logSink);

        static void reportStatusProgress(bool visible,
                                         int percent = 0,
                                         bool indeterminate = false,
                                         const QString& stageText = QString());

        static bool isBusy() noexcept;
        static Qt::HANDLE lastExecutedWorkerThreadId() noexcept;
        static uint64_t completedAsyncTaskCount() noexcept;
    };

    // 将耗时纯计算 / IO 任务投入独立后台 QThread 执行；
    // 主线程通过局部 QEventLoop + 40ms QTimer 持续刷新无边框进度弹窗、底部状态栏进度条、已用时与“中止”按钮，彻底杜绝主线程卡死。
    // 若当前调用本身已处于后台工作线程中，则自动在当前工作线程内联执行并透传父级进度与取消令牌。
    bool runAsyncWithProgress(const AsyncTaskOptions& opts,
                              const std::function<bool(AsyncTaskContext& ctx)>& workerFn,
                              bool* outWasCancelled = nullptr);
} // namespace MxUi
