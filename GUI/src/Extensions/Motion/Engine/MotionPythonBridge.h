#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <atomic>

class QMainWindow;

namespace MxMotionExt
{
    /**
     * @brief 多体动力学 Python 3.7+ 命令流桥接与无界面批算引擎
     *
     * 设计特点：
     * 1. 通过 extern "C" 导出 mxMotionPyInvoke / mxMotionPyFree，供进程内嵌 Python 3.7
     *    以 ctypes 方式零 ABI 耦合调用，不依赖任何 CPython 头文件或 python37.lib；
     * 2. 同时支持软件内「自动化 → 脚本控制台」、底部 Python 命令行，以及
     *    MxMotion.exe --motion-solve / --motion-run-py 无界面批处理模式；
     * 3. 兼容 Windows 7 SP1 x64 / Windows 10 / Windows 11。
     */
    class MX_EXT_MOTION_EXPORT MotionPythonBridge
    {
    public:
        /// 确保内嵌 Python 3.7 解释器已加载 mxmotion 模块
        static bool ensureEmbeddedModuleInstalled(QString* outError = nullptr);

        /// 在内嵌 Python 3.7 解释器中同步执行多行 Python 命令流并捕获标准输出与异常堆栈
        static bool executeEmbeddedPython(const QString& pythonCode,
                                          QString* outStdout = nullptr,
                                          QString* outError = nullptr,
                                          const QString& scriptFilename = QStringLiteral("<mxmotion_script>"));

        /// 执行单条 JSON-RPC 请求并返回结果对象（同时被 extern "C" mxMotionPyInvoke 调用）
        static QJsonObject dispatchJsonCommand(const QJsonObject& request);

        /// 处理命令行 --motion-solve 与 --motion-run-py；若命中则返回 true（内部异步调度并退出进程）
        static bool tryScheduleCliMode(QMainWindow* mainWindow, const QStringList& args);

        /// 判断一段脚本文本是否更适合按 Python 3.7 脚本执行（而非旧版 DSL 逐行指令）
        static bool looksLikePythonScript(const QString& scriptText);

        /// 绑定/清除小迈等交互式调用期间的中断原子标志（供长耗时求解与 Python 参数扫描实时检测中断）
        static void setActiveCancelFlag(std::atomic<bool>* flag);
        static std::atomic<bool>* activeCancelFlag();
    };
} // namespace MxMotionExt

extern "C"
{
    /// 供内嵌 Python ctypes 调用的统一 JSON-RPC 入口（返回堆分配 UTF-8 字符串，需由 mxMotionPyFree 释放）
    MX_EXT_MOTION_EXPORT const char* mxMotionPyInvoke(const char* requestJsonUtf8);

    /// 释放 mxMotionPyInvoke 返回的 UTF-8 缓冲区
    MX_EXT_MOTION_EXPORT void mxMotionPyFree(const char* responseUtf8);
}
