#include "Foundation/MxLicenseManager.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxLicenseDialog.h"
#include "UiShell/MxMainWindow.h"
#include "TaskbarRelaunch.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "mFramelessMessageBox.h"
#include "M0SmokeRunner.h"
#include "M1M2SmokeRunner.h"
#include "M3MeshSmokeRunner.h"
#include "M4MotionSmokeRunner.h"
#include "M5MotionParitySmokeRunner.h"
#include "MeasurementSmokeRunner.h"
#include "CableNextSmokeRunner.h"
#include "XiaoMaiV2SmokeRunner.h"
#include "LegacyExamplesSmokeRunner.h"
#include "FpsBenchmarkRunner.h"

#include <QApplication>
#include <QColorDialog>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontDialog>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QLibraryInfo>
#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QResource>
#include <QScreen>
#include <QShowEvent>
#include <QSplashScreen>
#include <QStyleFactory>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Dbghelp.h>
#include <cstdio>
#include <cwchar>

#ifndef SW_SHOWNORMAL
#define SW_SHOWNORMAL 1
#endif
#ifndef SW_SHOWMAXIMIZED
#define SW_SHOWMAXIMIZED 3
#endif
extern "C"
{
    __declspec(dllimport) BOOL WINAPI IsWindowVisible(HWND hWnd);
    __declspec(dllimport) BOOL WINAPI ShowWindow(HWND hWnd, int nCmdShow);
    __declspec(dllimport) BOOL WINAPI SetForegroundWindow(HWND hWnd);
}

namespace
{
    bool ensureParentSubDirForExe(const wchar_t* subDirName, wchar_t* outDir, std::size_t outCap)
    {
        wchar_t exePath[MAX_PATH] = {};
        const DWORD len = ::GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len == 0 || len >= MAX_PATH)
            return false;
        wchar_t* lastSlash = std::wcsrchr(exePath, L'\\');
        if (!lastSlash)
            lastSlash = std::wcsrchr(exePath, L'/');
        if (!lastSlash)
            return false;
        *lastSlash = L'\0'; // bin 目录
        wchar_t* parentSlash = std::wcsrchr(exePath, L'\\');
        if (!parentSlash)
            parentSlash = std::wcsrchr(exePath, L'/');
        if (parentSlash)
            *parentSlash = L'\0'; // 发布包根目录

        swprintf_s(outDir, outCap, L"%s\\%s", exePath, subDirName);
        ::CreateDirectoryW(outDir, nullptr);
        const DWORD attr = ::GetFileAttributesW(outDir);
        return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
    }

    void writeStartupDiagLog(const char* msg, bool truncate = false)
    {
        if (!msg)
            return;
        wchar_t logDir[MAX_PATH] = {};
        if (!ensureParentSubDirForExe(L"LogFiles", logDir, MAX_PATH))
            return;
        wchar_t logFile[MAX_PATH] = {};
        swprintf_s(logFile, MAX_PATH, L"%s\\startup.log", logDir);
        HANDLE hFile = ::CreateFileW(
            logFile,
            truncate ? GENERIC_WRITE : FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            truncate ? CREATE_ALWAYS : OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (hFile == INVALID_HANDLE_VALUE)
            return;
        SYSTEMTIME st = {};
        ::GetLocalTime(&st);
        char line[1024] = {};
        const int n = std::snprintf(
            line,
            sizeof(line),
            "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [PID=%lu] %s\r\n",
            st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
            static_cast<unsigned long>(::GetCurrentProcessId()),
            msg);
        if (n > 0)
        {
            const DWORD toWrite = static_cast<DWORD>(n < static_cast<int>(sizeof(line)) ? n : (sizeof(line) - 1));
            DWORD written = 0;
            ::WriteFile(hFile, line, toWrite, &written, nullptr);
        }
        ::CloseHandle(hFile);
    }

    LONG WINAPI mxUnhandledSehCrashHandler(EXCEPTION_POINTERS* pException)
    {
        SYSTEMTIME st = {};
        ::GetLocalTime(&st);
        wchar_t dumpPath[MAX_PATH] = L"crash.dmp";
        wchar_t logDir[MAX_PATH] = {};
        if (ensureParentSubDirForExe(L"LogFiles", logDir, MAX_PATH))
        {
            swprintf_s(
                dumpPath,
                MAX_PATH,
                L"%s\\%04u%02u%02u%02u%02u%02u.dmp",
                logDir,
                st.wYear, st.wMonth, st.wDay,
                st.wHour, st.wMinute, st.wSecond);
        }
        const DWORD excCode = (pException && pException->ExceptionRecord) ? pException->ExceptionRecord->ExceptionCode : 0;
        const void* excAddr = (pException && pException->ExceptionRecord) ? pException->ExceptionRecord->ExceptionAddress : nullptr;
        char crashMsg[256] = {};
        std::snprintf(crashMsg, sizeof(crashMsg), "Unhandled SEH exception code=0x%08lX address=%p",
                      static_cast<unsigned long>(excCode), excAddr);
        writeStartupDiagLog(crashMsg, false);

        HANDLE hDump = ::CreateFileW(dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hDump != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION dumpInfo = {};
            dumpInfo.ThreadId = ::GetCurrentThreadId();
            dumpInfo.ExceptionPointers = pException;
            dumpInfo.ClientPointers = FALSE;
            ::MiniDumpWriteDump(::GetCurrentProcess(), ::GetCurrentProcessId(), hDump, MiniDumpNormal,
                                pException ? &dumpInfo : nullptr, nullptr, nullptr);
            ::CloseHandle(hDump);
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    struct ScopedSubstAliasCleanup
    {
        ~ScopedSubstAliasCleanup()
        {
            wchar_t drive[16] = {};
            if (::GetEnvironmentVariableW(L"MXSIM_ASCII_ALIAS", drive, 16) >= 2)
                ::DefineDosDeviceW(DDD_REMOVE_DEFINITION, drive, nullptr);
        }
    };

    // 防御性 Win32 首窗可见性守护：仅针对进程首个已实际创建原生句柄的 Qt 自绘顶层窗体修复外部 SW_HIDE 启动隐藏。
    // 严禁拦截 QFileDialog / QColorDialog / QFontDialog 等委托给 Windows COM 原生对话框的代理 QDialog，
    // 且严禁调用 w->winId()（否则会强制为隐藏的原生文件对话框代理外壳实例化出空白的 [图标 ? ×] 幽灵小窗）。
    class MxWin32TopWindowVisibilityGuard final : public QObject
    {
    public:
        explicit MxWin32TopWindowVisibilityGuard(QObject* parent = nullptr)
            : QObject(parent)
        {
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (m_firstNativeShowRecovered)
                return QObject::eventFilter(watched, event);

            if (event && event->type() == QEvent::Show && qApp &&
                !qApp->property("mxmotion_automated_smoke").toBool() &&
                !qApp->property("mxmotion_silent_ui").toBool())
            {
                auto* w = qobject_cast<QWidget*>(watched);
                if (w && w->isWindow() &&
                    !w->testAttribute(Qt::WA_DontShowOnScreen) &&
                    w->testAttribute(Qt::WA_WState_Created) &&
                    !qobject_cast<QFileDialog*>(w) &&
                    !qobject_cast<QColorDialog*>(w) &&
                    !qobject_cast<QFontDialog*>(w) &&
                    (qobject_cast<QDialog*>(w) || qobject_cast<QMainWindow*>(w)))
                {
                    if (w->internalWinId() != 0)
                    {
                        QPointer<QWidget> safeW(w);
                        QTimer::singleShot(0, w, [this, safeW]() {
                            if (!safeW || !safeW->isVisible() ||
                                !safeW->testAttribute(Qt::WA_WState_Created) ||
                                safeW->testAttribute(Qt::WA_DontShowOnScreen))
                            {
                                return;
                            }
                            const WId rawWid = safeW->internalWinId();
                            if (rawWid == 0)
                                return;
                            const HWND hwnd = reinterpret_cast<HWND>(rawWid);
                            if (!::IsWindowVisible(hwnd))
                            {
                                ::ShowWindow(hwnd, safeW->isMaximized() ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
                                ::SetForegroundWindow(hwnd);
                            }
                            if (::IsWindowVisible(hwnd))
                                m_firstNativeShowRecovered = true;
                        });
                    }
                }
            }
            return QObject::eventFilter(watched, event);
        }

    private:
        bool m_firstNativeShowRecovered = false;
    };
} // namespace
#endif

int main(int argc, char* argv[])
{
#ifdef _WIN32
    ::SetUnhandledExceptionFilter(mxUnhandledSehCrashHandler);
    ScopedSubstAliasCleanup substGuard;
    writeStartupDiagLog("MxMotion.exe process starting", true);
#endif

    // 在创建任何原生窗口前注入稳定 AppUserModelID，确保 Windows 7/10/11 任务栏分组与固定图标指向 MotionLauncher.exe
    TaskbarRelaunch::SetProcessAppUserModelId();

#if defined(Q_OS_LINUX)
    // 银河麒麟 Kylin V10 / 统信 UOS V20 / 中科方德 / openEuler 默认优先使用 X11/XWayland xcb 原生窗口句柄供 bgfx OpenGL 绑定
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("xcb"));
#endif

    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps, true);

    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("MxSim"));
    app.setApplicationName(QStringLiteral("MxMotion"));

    // 动态挂载编译为二进制的 mMainWidgets.rcc 大型图标/QSS 资源包（避免巨型 qrc 拖慢 C++ 编译）
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString rccPath = QDir(appDir).filePath(QStringLiteral("mMainWidgets.rcc"));
    if (QFileInfo::exists(rccPath))
        QResource::registerResource(rccPath);

    // 1:1 对齐原版 GUI/src/MxMech/main.cpp：安装内置中文翻译器（ADS 停靠菜单、颜色拾取框、编辑框右键菜单全中文）
    {
        class MxBuiltinChineseTranslator final : public QTranslator
        {
        public:
            QString translate(const char* /*context*/,
                              const char* sourceText,
                              const char* /*disambiguation*/ = nullptr,
                              int /*n*/ = -1) const override
            {
                static const QHash<QByteArray, QString> kDict = {
                    {"&Basic colors",         QStringLiteral("基本颜色")},
                    {"&Custom colors",        QStringLiteral("自定义颜色")},
                    {"&Add to Custom Colors", QStringLiteral("添加到自定义颜色")},
                    {"&Pick Screen Color",    QStringLiteral("拾取屏幕颜色")},
                    {"OK",                    QStringLiteral("确定")},
                    {"Cancel",                QStringLiteral("取消")},
                    {"&Red:",                 QStringLiteral("红:")},
                    {"&Green:",               QStringLiteral("绿:")},
                    {"Bl&ue:",                QStringLiteral("蓝:")},
                    {"A&lpha channel:",       QStringLiteral("透明度:")},
                    {"&HTML:",                QStringLiteral("HTML:")},
                    {"Select Color",          QStringLiteral("选择颜色")},
                    {"&Sat:",                 QStringLiteral("饱和度:")},
                    {"&Val:",                 QStringLiteral("明度:")},
                    {"Hu&e:",                 QStringLiteral("色调:")},
                    {"&Undo",                 QStringLiteral("撤销")},
                    {"&Redo",                 QStringLiteral("恢复")},
                    {"Cu&t",                  QStringLiteral("剪切")},
                    {"&Copy",                 QStringLiteral("复制")},
                    {"&Paste",                QStringLiteral("粘贴")},
                    {"Delete",                QStringLiteral("删除")},
                    {"Select All",            QStringLiteral("全选")},
                    {"Look in:",              QStringLiteral("查找范围")},
                    {"Look &in:",             QStringLiteral("查找范围")},
                    {"File &name:",           QStringLiteral("文件名")},
                    {"File name:",            QStringLiteral("文件名")},
                    {"Files of &type:",       QStringLiteral("文件类型")},
                    {"Files of type:",        QStringLiteral("文件类型")},
                    {"&Save",                 QStringLiteral("保存")},
                    {"Save",                  QStringLiteral("保存")},
                    {"&Open",                 QStringLiteral("打开")},
                    {"Open",                  QStringLiteral("打开")},
                    {"My Computer",           QStringLiteral("此电脑")},
                    {"Computer",              QStringLiteral("此电脑")},
                    {"Name",                  QStringLiteral("名称")},
                    {"Size",                  QStringLiteral("大小")},
                    {"Type",                  QStringLiteral("类型")},
                    {"Date Modified",         QStringLiteral("修改日期")},
                    {"File Folder",           QStringLiteral("文件夹")},
                };
                const auto it = kDict.find(QByteArray(sourceText));
                return (it != kDict.end()) ? it.value() : QString();
            }
        };
        app.installTranslator(new MxBuiltinChineseTranslator());

        auto* adsTr = new QTranslator(&app);
        if (adsTr->load(QStringLiteral(":/mMainWidgets/Translations/ads_zh_CN.qm")))
            app.installTranslator(adsTr);
        else
            delete adsTr;

        auto* qtTr = new QTranslator(&app);
        if (qtTr->load(QStringLiteral("qt_zh_CN.qm"), QLibraryInfo::location(QLibraryInfo::TranslationsPath)))
            app.installTranslator(qtTr);
        else
            delete qtTr;
    }

    // 1:1 对齐原版：启用 Fusion 样式、注册随包思源黑体（Normal + Regular）并下发全局默认应用字体，彻底杜绝任何控件回退 9pt 宋体点阵字体
    app.setStyle(QStringLiteral("Fusion"));
    for (const QString& otfName : {QStringLiteral("SourceHanSansSC-Normal.otf"),
                                   QStringLiteral("SourceHanSansSC-Regular.otf")})
    {
        QString otfPath = QDir(appDir).filePath(otfName);
        if (!QFileInfo::exists(otfPath))
            otfPath = QDir(appDir).filePath(QStringLiteral("../../resources/fonts/") + otfName);
        if (QFileInfo::exists(otfPath))
            QFontDatabase::addApplicationFont(otfPath);
    }
    MxFunctions::UiMetrics::resetFontCache();
    {
        QFont appFont(MxFunctions::UiMetrics::uiFontFamily());
        appFont.setPixelSize(MxFunctions::UiMetrics::bodyFontSize());
        appFont.setWeight(QFont::Normal);
        appFont.setStyleStrategy(QFont::PreferAntialias);
        app.setFont(appFont);
    }
    // 提前加载持久化主题档位与全局令牌 QSS，确保早于主窗口弹出的许可证警告框与激活窗口首帧样式完整一致
    MechMainWindow::ThemeManager::instance()->applyGlobalQss();
#ifdef _WIN32
    app.installEventFilter(new MxWin32TopWindowVisibilityGuard(&app));
#endif

    QIcon mxAppIcon;
    {
        const QPixmap pmHi(QStringLiteral(":/mMainWidgets/Icon/logo1.png"));
        const QPixmap pmLo(QStringLiteral(":/mMainWidgets/Icon/logo.png"));
        if (!pmHi.isNull()) mxAppIcon.addPixmap(pmHi);
        if (!pmLo.isNull()) mxAppIcon.addPixmap(pmLo);
        if (!mxAppIcon.isNull())
            app.setWindowIcon(mxAppIcon);
    }

    QString m0SmokeOutDir;
    QString m1m2SmokeOutDir;
    QString m3SmokeOutDir;
    QString m4SmokeOutDir;
    QString m5ParityOutDir;
    QString measurementOutDir;
    QString cableNextOutDir;
    QString xiaoMaiV2OutDir;
    QString legacyExamplesOutDir;
    QString fpsBenchOutDir;
    QString verifyLicensePopupOutDir;
    QString startupOpenFilePath;
    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i)
    {
        if (args[i] == QStringLiteral("--verify-license-popup"))
        {
            verifyLicensePopupOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m5_motion_parity_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m0-smoke"))
        {
            m0SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m0_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m1-m2-smoke"))
        {
            m1m2SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m1_m2_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m3-mesh-smoke"))
        {
            m3SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m3_mesh_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m4-motion-smoke"))
        {
            m4SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m4_motion_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m5-motion-parity-smoke"))
        {
            m5ParityOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m5_motion_parity_out"));
            break;
        }
        if (args[i] == QStringLiteral("--measurement-smoke"))
        {
            measurementOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("measurement_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--cable-next-smoke"))
        {
            cableNextOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("cable_next_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--xiaomai-v2-smoke"))
        {
            xiaoMaiV2OutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("xiaomai_v2_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--legacy-examples-smoke"))
        {
            legacyExamplesOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("legacy_examples_out"));
            break;
        }
        if (args[i] == QStringLiteral("--fps-bench"))
        {
            fpsBenchOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("fps_bench_out"));
            break;
        }
        if (!args[i].startsWith(QLatin1Char('-')) && startupOpenFilePath.isEmpty() && QFileInfo::exists(args[i]))
        {
            startupOpenFilePath = QFileInfo(args[i]).absoluteFilePath();
        }
    }

    const bool isAutomatedSmokeOrBench =
        !m0SmokeOutDir.isEmpty() || !m1m2SmokeOutDir.isEmpty() || !m3SmokeOutDir.isEmpty() ||
        !m4SmokeOutDir.isEmpty() || !m5ParityOutDir.isEmpty() || !measurementOutDir.isEmpty() || !cableNextOutDir.isEmpty() ||
        !xiaoMaiV2OutDir.isEmpty() || !legacyExamplesOutDir.isEmpty() || !fpsBenchOutDir.isEmpty();
    app.setProperty("mxmotion_automated_smoke", isAutomatedSmokeOrBench);

    // 启动期许可证强校验：严禁自动伪造本地许可证文件；子进程门禁测试模式可直接返回状态码 77 验证无许可拦截
    const QString overrideLicRoot = qEnvironmentVariable("MX_LICENSE_ROOT_OVERRIDE").trimmed();
    MxFoundation::MxLicenseManager::instance().initializeStartupLicense(overrideLicRoot, false);
    if (qEnvironmentVariableIntValue("MX_FORCE_LICENSE_GATE_CHECK") == 1)
    {
        return MxFoundation::MxLicenseManager::instance().isLicensed() ? 0 : 77;
    }

    // 1:1 对齐原版 mxmotion (GUI/src/MxMech/main.cpp)：在显示启动画面 (mStartPage) 之前执行许可证校验与主动弹窗。
    // 未授权/已过期/不匹配时立即弹出原版「警告」弹窗，点击「确定」后打开原版「许可证」激活窗口；未完成有效激活严禁进入主界面。
    if (!isAutomatedSmokeOrBench &&
        !(qApp && qApp->property("mxmotion_silent_ui").toBool()) &&
        !MxFoundation::MxLicenseManager::instance().isLicensed())
    {
        const auto licState = MxFoundation::MxLicenseManager::instance().currentState();
        QString warnText;
        switch (licState.status)
        {
        case MxFoundation::LicenseStatus::MissingFile:
            warnText = QStringLiteral("许可证文件不存在，请联系软件管理员！");
            break;
        case MxFoundation::LicenseStatus::Expired:
            warnText = QStringLiteral("许可证已过期，请联系软件管理员！");
            break;
        case MxFoundation::LicenseStatus::NotYetValid:
            warnText = QStringLiteral("未到许可开始时间，请联系软件管理员！");
            break;
        case MxFoundation::LicenseStatus::ProductMismatch:
            warnText = QStringLiteral("许可证文件不支持此产品，请联系软件管理员！");
            break;
        case MxFoundation::LicenseStatus::FloatingConnectFailed:
            warnText = QStringLiteral("未连接浮动许可服务器，请联系管理员！");
            break;
        case MxFoundation::LicenseStatus::FloatingSeatExhausted:
            warnText = QStringLiteral("局域网已达最大数量，请先关闭其他客户端！");
            break;
        case MxFoundation::LicenseStatus::MachineMismatch:
        case MxFoundation::LicenseStatus::CorruptedFormat:
        default:
            warnText = QStringLiteral("许可证文件不正确，请联系软件管理员！");
            break;
        }

#ifdef _WIN32
        writeStartupDiagLog("License check failed: showing proactive startup warning dialog", false);
#endif
        bool warnQtVis = false;
        bool warnNativeVis = false;
        bool warnShotOk = false;
        bool licQtVis = false;
        bool licNativeVis = false;
        bool licShotOk = false;

        if (!verifyLicensePopupOutDir.isEmpty())
        {
            QDir().mkpath(verifyLicensePopupOutDir);
            QTimer::singleShot(180, &app, [&]() {
                for (QWidget* top : QApplication::topLevelWidgets())
                {
                    auto* dlg = qobject_cast<QDialog*>(top);
                    if (!dlg || dlg->windowTitle() != QStringLiteral("警告"))
                        continue;
                    warnQtVis = dlg->isVisible();
#ifdef _WIN32
                    const HWND hwnd = reinterpret_cast<HWND>(dlg->winId());
                    warnNativeVis = (hwnd != nullptr) && (::IsWindowVisible(hwnd) != FALSE);
#else
                    warnNativeVis = warnQtVis;
#endif
                    const QPixmap pm = dlg->grab();
                    warnShotOk = !pm.isNull() &&
                        pm.save(QDir(verifyLicensePopupOutDir).filePath(QStringLiteral("m5_startup_license_warning_popup.png")));
                    if (auto* btn = dlg->findChild<QPushButton*>())
                        btn->click();
                    else
                        dlg->accept();
                    break;
                }
            });
        }

        QWidget popupAnchor;
        if (!mxAppIcon.isNull())
            popupAnchor.setWindowIcon(mxAppIcon);
        const int warnRet = MechMainWindow::mFramelessMessageBox::warning(
            &popupAnchor,
            QStringLiteral("警告"),
            warnText,
            QStringLiteral("确定"));

        if (warnRet == 0)
        {
            MxUi::MxLicenseDialog licDlg(nullptr);
            if (!mxAppIcon.isNull())
                licDlg.setWindowIcon(mxAppIcon);
            if (!verifyLicensePopupOutDir.isEmpty())
            {
                QTimer::singleShot(180, &licDlg, [&]() {
                    licQtVis = licDlg.isVisible();
#ifdef _WIN32
                    const HWND hwnd = reinterpret_cast<HWND>(licDlg.winId());
                    licNativeVis = (hwnd != nullptr) && (::IsWindowVisible(hwnd) != FALSE);
#else
                    licNativeVis = licQtVis;
#endif
                    const QPixmap pm = licDlg.grab();
                    licShotOk = !pm.isNull() &&
                        pm.save(QDir(verifyLicensePopupOutDir).filePath(QStringLiteral("m5_startup_license_dialog_popup.png")));
                    licDlg.reject();
                });
            }
            licDlg.exec();
        }

        if (!verifyLicensePopupOutDir.isEmpty())
        {
            // 同步校验 Windows 原生 QFileDialog 代理外壳收到 QShowEvent 时绝不实例化幽灵 HWND
            QFileDialog nativeFileDlgProbe;
            QShowEvent fakeShowEv;
            QCoreApplication::sendEvent(&nativeFileDlgProbe, &fakeShowEv);
            QCoreApplication::processEvents();
            const bool noFileDlgGhostHwnd = (nativeFileDlgProbe.internalWinId() == 0);

            QFile rep(QDir(verifyLicensePopupOutDir).filePath(QStringLiteral("startup_popup_verify.txt")));
            if (rep.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&rep);
                ts << "warn_qt_vis=" << (warnQtVis ? 1 : 0) << "\n"
                   << "warn_native_vis=" << (warnNativeVis ? 1 : 0) << "\n"
                   << "warn_shot_ok=" << (warnShotOk ? 1 : 0) << "\n"
                   << "lic_qt_vis=" << (licQtVis ? 1 : 0) << "\n"
                   << "lic_native_vis=" << (licNativeVis ? 1 : 0) << "\n"
                   << "lic_shot_ok=" << (licShotOk ? 1 : 0) << "\n"
                   << "no_file_dlg_ghost_hwnd=" << (noFileDlgGhostHwnd ? 1 : 0) << "\n";
                rep.close();
            }
            const bool allPopupChecksOk = warnQtVis && warnNativeVis && warnShotOk &&
                                          licQtVis && licNativeVis && licShotOk &&
                                          noFileDlgGhostHwnd;
            return allPopupChecksOk ? 0 : 79;
        }

        MxFoundation::MxLicenseManager::instance().revalidateCurrentLicense();
        if (!MxFoundation::MxLicenseManager::instance().isLicensed())
        {
#ifdef _WIN32
            writeStartupDiagLog("License remains unactivated after startup dialog; exiting cleanly", false);
#endif
            return 0;
        }
    }

    // 1:1 原版 mStartPage 启动画面：仅在许可证校验通过后展示，优先支持运行目录 splash.png 覆盖，默认使用多体专属 start_Motion.png
    const QString captureSplashTo = qEnvironmentVariable("MX_CAPTURE_SPLASH_TO").trimmed();
    std::unique_ptr<QSplashScreen> splash;
    QElapsedTimer splashTimer;
    if (!isAutomatedSmokeOrBench || !captureSplashTo.isEmpty())
    {
        QPixmap rawSplash;
        const QString localSplash = QDir(appDir).filePath(QStringLiteral("splash.png"));
        if (QFileInfo::exists(localSplash))
            rawSplash.load(localSplash);
        if (rawSplash.isNull())
            rawSplash.load(QStringLiteral(":/mMainWidgets/Icon/start_Motion.png"));
        if (rawSplash.isNull())
            rawSplash.load(QStringLiteral(":/mMainWidgets/Icon/start.png"));

        if (!rawSplash.isNull())
        {
            QRect screenRect(0, 0, 1920, 1080);
            if (const QScreen* scr = QGuiApplication::primaryScreen())
                screenRect = scr->geometry();
            const QPixmap scaledSplash = rawSplash.scaled(
                screenRect.width() * 7 / 24,
                screenRect.height() * 5 / 12,
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation);

            splash = std::make_unique<QSplashScreen>(scaledSplash);
            splash->setWindowFlag(Qt::WindowDoesNotAcceptFocus, true);
            splash->setAttribute(Qt::WA_ShowWithoutActivating, true);
            splash->show();
            app.processEvents();
            splashTimer.start();
#ifdef _WIN32
            writeStartupDiagLog("Startup splash screen shown (start_Motion.png)", false);
#endif
            if (!captureSplashTo.isEmpty())
            {
                QFileInfo(captureSplashTo).dir().mkpath(QStringLiteral("."));
                splash->grab().save(captureSplashTo);
            }
        }
    }

    MxUi::MxMainWindow mainWin;
    if (!mxAppIcon.isNull())
        mainWin.setWindowIcon(mxAppIcon);

    // 交互式常规启动：保持与原版 mStartPage 一致的 ~1s 启动画面展示体验，主窗默认最大化展开并平滑收起启动画面
    if (splash && !isAutomatedSmokeOrBench)
    {
        while (splashTimer.isValid() && splashTimer.elapsed() < 950)
        {
            app.processEvents();
            QThread::msleep(15);
        }
    }

    if (isAutomatedSmokeOrBench)
        mainWin.show();
    else
        mainWin.showMaximized();

    TaskbarRelaunch::ApplyForMainWindow(&mainWin);
    if (splash)
    {
        splash->finish(&mainWin);
#ifdef _WIN32
        writeStartupDiagLog("Startup splash screen finished, main window visible", false);
#endif
    }
#ifdef _WIN32
    {
        const QByteArray adapterInfo = QStringLiteral("Renderer initialized: %1")
            .arg(MxRender::MxBgfxContext::instance().adapterSummary()).toUtf8();
        writeStartupDiagLog(adapterInfo.constData(), false);
    }
#endif

    int exitCode = 0;
    if (!m0SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m0SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM0SmokeSuite(mainWin, m0SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m1m2SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m1m2SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM1M2SmokeSuite(mainWin, m1m2SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m3SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m3SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM3MeshSmokeSuite(mainWin, m3SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m4SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m4SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM4MotionSmokeSuite(mainWin, m4SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m5ParityOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m5ParityOutDir, &exitCode] {
            exitCode = MxTests::runM5MotionParitySmokeSuite(mainWin, m5ParityOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!measurementOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, measurementOutDir, &exitCode] {
            exitCode = MxTests::runMeasurementSmokeSuite(mainWin, measurementOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }
    if (!cableNextOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, cableNextOutDir, &exitCode] {
            exitCode = MxTests::runCableNextSmokeSuite(mainWin, cableNextOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!xiaoMaiV2OutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, xiaoMaiV2OutDir, &exitCode] {
            exitCode = MxTests::runXiaoMaiV2SmokeSuite(mainWin, xiaoMaiV2OutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!legacyExamplesOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, legacyExamplesOutDir, &exitCode] {
            exitCode = MxTests::runLegacyExamplesSmokeSuite(mainWin, legacyExamplesOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!fpsBenchOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, fpsBenchOutDir, &exitCode] {
            exitCode = MxTests::runFpsBenchmarkSuite(mainWin, fpsBenchOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!isAutomatedSmokeOrBench && !startupOpenFilePath.isEmpty())
    {
        QTimer::singleShot(60, &mainWin, [&mainWin, startupOpenFilePath] {
            mainWin.openProjectOrCadFile(startupOpenFilePath);
        });
    }

    const int rc = app.exec();
    MxRender::MxBgfxContext::instance().shutdown();
    return rc;
}
