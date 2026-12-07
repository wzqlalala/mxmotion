//解决中文乱码
#pragma execution_character_set("utf-8")
#if defined(_WIN32) || defined(_WIN64)
#include "winsock_config.h"
#include <QFile>
//【关闭挂起探针·临时】追加写关闭链路日志（定位完成后整体删除）
static void shutdownTrace(const QString& tag) {
    QFile file(QStringLiteral("E:/Mech_GUI/shutdown_trace.log"));
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        file.write(tag.toUtf8());
        file.write(QByteArray(1, 0x0A));
        file.close();
    }
}
#endif
//MxMech
#include "mAppInitializer.h"
#include "mOpenSoftWare.h"
#include "mLicense.h"
#include "mClient.h"
#include "mAppConfiguration.h"
#include "mWidgetOperation.h"
#include "mLanguageVarible.h"
#include "mLoginDialog.h"
#include "mMechMainWindow.h"
#include "TaskbarRelaunch.h"
//UI截图工具模式（--ui-shot，界面对照自动化，见 Auto_Postpage skill §1.2）
#include "mUiShotController.h"
//QT
#include <QApplication>
#include <QStyleFactory>
#include <QWidget>
#include <QProcess>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QStyleFactory>
#include "mFramelessMessageBox.h"
#include <QMessageBox>
#include <QIcon>
#include <qprocess.h>
#include <QDateTime>
#include <iostream>
#include <sstream>
#include <fstream>
#include <QDir>
#include <QTranslator>
#include <QLibraryInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QFontDatabase>
#include "UiMetrics.h"

#include <QWebEngineView>
#include <qprocess.h>
#ifdef _WIN32
#include <Windows.h>
#include <iostream>
#include <Dbghelp.h>
#include <process.h>
#else
#include <xcb/xcb.h>
#endif

#include "ip_utils.h"
#include "client.h"
#include "mLicenseNew.h"
#include <QtGlobal>
#include "LicenseShenSi.h"
#define AUTHENTICATE
//#include <unistd.h>

using namespace MxFunctions;
#ifdef _WIN32
#pragma comment(lib, "Gdi32.lib")
#pragma comment(lib, "User32.lib")

static bool EnsureParentSubDirForExe(const wchar_t* subDirName, wchar_t* outDir, size_t outCap) {
	wchar_t exePath[MAX_PATH] = {};
	DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (len == 0 || len >= MAX_PATH)
		return false;
	wchar_t* lastSlash = wcsrchr(exePath, L'\\');
	if (!lastSlash)
		lastSlash = wcsrchr(exePath, L'/');
	if (!lastSlash)
		return false;
	*lastSlash = L'\0'; // bin dir
	wchar_t* parentSlash = wcsrchr(exePath, L'\\');
	if (!parentSlash)
		parentSlash = wcsrchr(exePath, L'/');
	if (parentSlash)
		*parentSlash = L'\0'; // install root

	swprintf_s(outDir, outCap, L"%s\\%s", exePath, subDirName);
	CreateDirectoryW(outDir, nullptr);
	DWORD attr = GetFileAttributesW(outDir);
	return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

void StartupDiagLog(const char* msg, bool truncate = false) {
	if (!msg)
		return;
	wchar_t logDir[MAX_PATH] = {};
	if (!EnsureParentSubDirForExe(L"LogFiles", logDir, MAX_PATH))
		return;
	wchar_t logFile[MAX_PATH] = {};
	swprintf_s(logFile, MAX_PATH, L"%s\\startup.log", logDir);
	HANDLE hFile = CreateFileW(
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
	GetLocalTime(&st);
	char line[1024] = {};
	int n = snprintf(
		line,
		sizeof(line),
		"[%04u-%02u-%02u %02u:%02u:%02u.%03u] [PID=%lu] %s\r\n",
		st.wYear, st.wMonth, st.wDay,
		st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
		static_cast<unsigned long>(GetCurrentProcessId()),
		msg);
	if (n > 0) {
		DWORD toWrite = static_cast<DWORD>(n < static_cast<int>(sizeof(line)) ? n : (sizeof(line) - 1));
		DWORD written = 0;
		WriteFile(hFile, line, toWrite, &written, nullptr);
	}
	CloseHandle(hFile);
}

//程式异常捕获（纯 Win32 直写 LogFiles，不依赖外部预先存在 LogFiles 目录或存活的 Qt 堆）
LONG ApplicationCrashHandler(EXCEPTION_POINTERS *pException) {
	SYSTEMTIME st = {};
	GetLocalTime(&st);

	wchar_t dumpPath[MAX_PATH] = L"crash.dmp";
	wchar_t logDir[MAX_PATH] = {};
	if (EnsureParentSubDirForExe(L"LogFiles", logDir, MAX_PATH)) {
		swprintf_s(
			dumpPath,
			MAX_PATH,
			L"%s\\%04u%02u%02u%02u%02u%02u.dmp",
			logDir,
			st.wYear, st.wMonth, st.wDay,
			st.wHour, st.wMinute, st.wSecond);
	}

	DWORD excCode = (pException && pException->ExceptionRecord) ? pException->ExceptionRecord->ExceptionCode : 0;
	void* excAddr = (pException && pException->ExceptionRecord) ? pException->ExceptionRecord->ExceptionAddress : nullptr;
	char crashMsg[256] = {};
	snprintf(crashMsg, sizeof(crashMsg), "Unhandled SEH exception code=0x%08lX address=%p", static_cast<unsigned long>(excCode), excAddr);
	StartupDiagLog(crashMsg, false);

	HANDLE hDumpFile = CreateFileW(dumpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hDumpFile != INVALID_HANDLE_VALUE) {
		MINIDUMP_EXCEPTION_INFORMATION dumpInfo;
		dumpInfo.ExceptionPointers = pException;
		dumpInfo.ThreadId = GetCurrentThreadId();
		dumpInfo.ClientPointers = TRUE;

		MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDumpFile, MiniDumpNormal, &dumpInfo, NULL, NULL);
		CloseHandle(hDumpFile);
	}

	if (qApp) {
		//删除文件数据
		int pid = (int)getpid();
		QString exePath = QDir::toNativeSeparators(qApp->applicationDirPath().toLocal8Bit() + QString("/temp"));
		QDir dir(exePath);
		dir.setFilter(QDir::Files | QDir::Hidden | QDir::NoSymLinks);
		dir.setSorting(QDir::Name | QDir::Reversed);

		QStringList filters;
		filters << QString("*.dat");
		dir.setNameFilters(filters);

		QStringList listTmp = dir.entryList();
		for (QString item : listTmp) {
			QString basename = item;
			basename.remove(".dat");
			QStringList list = basename.split("_");
			if (list.size() >= 1 && list.last().toInt() == pid) {
				QFile fileTemp(QDir::toNativeSeparators(exePath + "/" + item));
				fileTemp.remove();
			}
		}

		QString errClient = QCoreApplication::applicationDirPath() + QStringLiteral("/ErrorBackClient.exe");
		if (QFile::exists(errClient)) {
			QStringList list;
			list.append("hnmx888");
			list.append("0");
			QProcess::startDetached(errClient, list);
		}
	}
	return EXCEPTION_EXECUTE_HANDLER;
}
#else
void StartupDiagLog(const char*, bool = false) {}
#endif

//获取当前屏幕分辨率
qreal GetScreenDpi() {
	qreal pix;
#if defined(_WIN32) || defined(_WIN64)
#include <Windows.h>
#pragma comment(lib,"User32.lib")
	pix = GetSystemMetrics(SM_CXSCREEN);
	return pix;
#else
	int i, screenNum;
	xcb_connection_t *connection = xcb_connect(NULL, &screenNum);

	const xcb_setup_t *setup = xcb_get_setup(connection);
	xcb_screen_iterator_t iter = xcb_setup_roots_iterator(setup);

	for (i = 0; i < screenNum; ++i) {
		xcb_screen_next(&iter);
	}

	xcb_screen_t *screen = iter.data;
	pix = screen->width_in_pixels;
	return pix;
#endif
}

enum class LicenseType {
	MxSim = 0x0001,
	GCLM = 0x0010
};



void getLicenseType(LicenseType& licenseType) {
	QString configFile = QCoreApplication::applicationDirPath() + QString("/../ConfigFiles/mxcaefile.config");
	QFile file(configFile);
	if (!file.exists()) {
		// 创建并且写入一行LicenseType
		if (file.open(QIODevice::WriteOnly)) {
			QTextStream out(&file);
			//QString licenseType = MAppConfiguration::mAppConfiguration::getInstance()->_licenseType;
			QString MxSim = QString("MxSim");
			MxSim = QString("*MXLICENSETYPE = %1\r\n").arg(MxSim);
			file.write(MxSim.toUtf8());//转为uft-8写文件即可
			file.close();
		}
		else {
		}
	}
	else
	{
		// 配置文件存在
		//QFile file(defaultDir);
		QString currentline;
		QStringList data;
		bool isRead{ false };
		if (file.open(QIODevice::ReadOnly | QIODevice::Text))//以读的方式打开文件
		{
			while (!file.atEnd()) {
				currentline = file.readLine().simplified();
				if (currentline.contains("*MXLICENSETYPE")) {
					data = currentline.split("=");
					if (data.size() == 2)
					{
						isRead = true;
						MAppConfiguration::mAppConfiguration::getInstance()->_licenseType = data.last().simplified();
						if (MAppConfiguration::mAppConfiguration::getInstance()->_licenseType == QString("MxSim")) {
							licenseType = LicenseType::MxSim;
						}
						else if (MAppConfiguration::mAppConfiguration::getInstance()->_licenseType == QString("GCLM")) {
							licenseType = LicenseType::GCLM;
						}
					}
				}
			}
			file.close();
		}
		// 如果没有写过*MXRECENTFILE  默认为MxSim
		if (!isRead) {
			if (file.open(QIODevice::Truncate | QIODevice::WriteOnly)) {
				QTextStream out(&file);
				//QString licenseType = MAppConfiguration::mAppConfiguration::getInstance()->_licenseType;
				QString MxSim = QString("MxSim");
				MxSim = QString("*MXLICENSETYPE = %1\r\n").arg(MxSim);
				file.write(MxSim.toUtf8());//转为uft-8写文件即可
				file.close();
			}
		}
	}
}

#ifdef _WIN32
bool IsWindows7()
{
    OSVERSIONINFOEX osvi = { sizeof(OSVERSIONINFOEX) };
    DWORDLONG dwlConditionMask = 0;
    // 修改：使用精确相等
    int op = VER_EQUAL;

    VER_SET_CONDITION(dwlConditionMask, VER_MAJORVERSION, op);
    VER_SET_CONDITION(dwlConditionMask, VER_MINORVERSION, op);

    osvi.dwMajorVersion = 6;
    osvi.dwMinorVersion = 1;

    return VerifyVersionInfo(&osvi, VER_MAJORVERSION | VER_MINORVERSION, dwlConditionMask) != FALSE;
}

static void setSystemDpiScaling()
{
	// 1. 取自己 exe 全路径
	wchar_t path[MAX_PATH];
	GetModuleFileNameW(nullptr, path, MAX_PATH);

	// 2. 注册表键
	const wchar_t* key =
		LR"(Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers)";

	// 3. 标志含义：
	//    ~ GDIDPISCALING  -> 强制 GDI 缩放（即“系统”选项）
	//    DPIUNAWARE       -> 让进程声明自己 DPI-unaware
	const wchar_t* flags = L"~ GDIDPISCALING DPIUNAWARE ";
	// 4. 写进去（HKCU 不需要管理员）
	RegSetKeyValueW(HKEY_CURRENT_USER, key, path,
		REG_SZ, flags, (wcslen(flags) + 1) * sizeof(wchar_t));
}
#endif

static void InitDirectory()
{
    // 使用QT路径创建相应的文件夹
    auto mk_dir = [](QString dir_str)
    {
        QDir dir;
        if (!dir.exists(dir_str))
        {
            bool res = dir.mkpath(dir_str);
        }
    };
    QString dir_str = qApp->applicationDirPath() + "/MeshResult";
    mk_dir(dir_str);
    mk_dir(dir_str + "/Logger");
}

// 自定义翻译，不依赖 .qm 文件
class ChineseTranslator : public QTranslator
{
public:
    QString translate(const char* context,
        const char* sourceText,
        const char* disambiguation = nullptr,
        int n = -1) const override
    {
        // QColorDialog 相关文字映射
        static const QHash<QByteArray, QString> dict = {
            {"&Basic colors",         "基本颜色"},
            {"&Custom colors",        "自定义颜色"},
            {"&Add to Custom Colors", "添加到自定义颜色"},
            {"&Pick Screen Color",    "拾取屏幕颜色"},
            {"OK",                   "确定"},
            {"Cancel",               "取消"},
            {"&Red:",                 "红(&R)"},
            {"&Green:",               "绿(&G)"},
            {"Bl&ue:",                "蓝(&U)"},
            {"A&lpha channel:",      "透明度(&L):"},
            {"&HTML:",               "HTML(&H):"},
            {"Cursor at %1, %2\n"
             "Press ESC to cancel",  "光标在 %1, %2\n按 ESC 取消"},
            {"Select Color",         "选择颜色"},
            {"&Sat:",                "饱和度(&S):"},
            {"&Val:",                "明度(&V):"},
            {"Hu&e:",                "色调(&E):"},
            // QLineEdit 右键菜单（表格编辑框等）
          {"&Undo",                "撤销(&U)"},
          {"&Redo",                "恢复(&R)"},
          {"Cu&t",                 "剪切(&T)"},
          {"&Copy",                "复制(&C)"},
          {"&Paste",               "粘贴(&P)"},
          {"Delete",               "删除"},
          {"Select All",           "全选"},
        };

        auto it = dict.find(QByteArray(sourceText));
        if (it != dict.end()) {
            return it.value();
        }
        return QString(); // 返回空表示使用原文
    }
};

// 如果默认没有打开则默认不开，但是要写入文件
int getfloat(const QString& str);

int new_license()
{
    //判断许可证
    LicenseNew* x = new LicenseNew(MAppConfiguration::mAppConfiguration::getInstance()->_workingDir);
    int state = x->Licensecheck();
    if (state == 1)
    {
        cout << "写入配置文件失败，请联系软件管理员！\n";
        return 0;
    }
    else if (state == 2)
    {
        //cout << "本机无激活码文件，请联系软件管理员！\n";
        return 0;
    }
    else if (state == 3)
    {
        cout << "激活码无效！\n";
        return 0;
    }
    else if (state == 4)
    {
        //cout << "激活码已过期！\n";
        return 0;
    }
    else if (state == 5)
    {
        cout << "许可证类型不正确，请申请单机许可！\n";
        return 0;
    }
    else if (state == 6)
    {
        cout << "许可证mac地址验证存在问题！\n";
        return 0;
    }
    //cout << "程序正常启动" << endl;
    //cout << "激活码剩余天数:" << lincese->getRemainDay() << endl;
    return 1;
}

#if defined(_WIN32) || defined(_WIN64)
// 子进程退出码约定（用于隔离式硬件 OpenGL 3.3 探测，避免同一进程内同时加载硬件 ICD 与 opengl32sw.dll）：
//   14 = 硬件支持 OpenGL 3.3 CoreProfile + 4x MSAA
//   10 = 硬件支持 OpenGL 3.3 CoreProfile（无 4x MSAA）
//   20 = 硬件不支持 OpenGL 3.3 CoreProfile（如 Win7 GDI Generic 1.1 / 老集显 / 虚拟机 / 远控）
static int RunRawHardwareOpenGLProbeInCurrentProcess(bool simulateFallback) {
	wchar_t sysDir[MAX_PATH] = {};
	UINT sysLen = GetSystemDirectoryW(sysDir, MAX_PATH);
	wchar_t sysGlPath[MAX_PATH + 32] = {};
	if (sysLen > 0 && sysLen < MAX_PATH) {
		swprintf_s(sysGlPath, MAX_PATH + 32, L"%s\\opengl32.dll", sysDir);
	}
	HMODULE hSysGl = sysGlPath[0] ? LoadLibraryW(sysGlPath) : nullptr;
	if (!hSysGl) {
		StartupDiagLog("Hardware WGL probe: failed to load System32\\opengl32.dll");
		return 20;
	}

	using PFN_wglCreateContext = HGLRC(WINAPI*)(HDC);
	using PFN_wglDeleteContext = BOOL(WINAPI*)(HGLRC);
	using PFN_wglMakeCurrent = BOOL(WINAPI*)(HDC, HGLRC);
	using PFN_wglGetProcAddress = PROC(WINAPI*)(LPCSTR);
	using PFN_glGetString = const unsigned char*(WINAPI*)(unsigned int);
	using PFN_wglCreateContextAttribsARB = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
	using PFN_wglChoosePixelFormatARB = BOOL(WINAPI*)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);

	auto fnCreate = reinterpret_cast<PFN_wglCreateContext>(GetProcAddress(hSysGl, "wglCreateContext"));
	auto fnDelete = reinterpret_cast<PFN_wglDeleteContext>(GetProcAddress(hSysGl, "wglDeleteContext"));
	auto fnMakeCurrent = reinterpret_cast<PFN_wglMakeCurrent>(GetProcAddress(hSysGl, "wglMakeCurrent"));
	auto fnGetProc = reinterpret_cast<PFN_wglGetProcAddress>(GetProcAddress(hSysGl, "wglGetProcAddress"));
	auto fnGetString = reinterpret_cast<PFN_glGetString>(GetProcAddress(hSysGl, "glGetString"));

	bool hwGl33Ok = false;
	bool hwMsaa4Ok = false;

	HINSTANCE hInst = GetModuleHandleW(nullptr);
	static const wchar_t* kProbeClassName = L"MxOpenGL33ProbeWndClass";
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.style = CS_OWNDC;
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = hInst;
	wc.lpszClassName = kProbeClassName;
	RegisterClassExW(&wc);

	HWND hwnd = CreateWindowExW(
		0, kProbeClassName, L"MxGlProbe", WS_POPUP,
		0, 0, 16, 16, nullptr, nullptr, hInst, nullptr);
	HDC hdc = hwnd ? GetDC(hwnd) : nullptr;
	if (hdc && fnCreate && fnDelete && fnMakeCurrent && fnGetString) {
		PIXELFORMATDESCRIPTOR pfd = {};
		pfd.nSize = sizeof(pfd);
		pfd.nVersion = 1;
		pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pfd.iPixelType = PFD_TYPE_RGBA;
		pfd.cColorBits = 32;
		pfd.cDepthBits = 24;
		pfd.cStencilBits = 8;
		pfd.iLayerType = PFD_MAIN_PLANE;

		int pf = ChoosePixelFormat(hdc, &pfd);
		BOOL pfOk = (pf > 0) && SetPixelFormat(hdc, pf, &pfd);
		if (pfOk) {
			HGLRC hglrc = fnCreate(hdc);
			if (hglrc && fnMakeCurrent(hdc, hglrc)) {
				const char* vendor = reinterpret_cast<const char*>(fnGetString(0x1F00));
				const char* renderer = reinterpret_cast<const char*>(fnGetString(0x1F01));
				const char* version = reinterpret_cast<const char*>(fnGetString(0x1F02));
				char probeLog[512] = {};
				snprintf(
					probeLog, sizeof(probeLog),
					"Hardware WGL probe: vendor='%s' renderer='%s' version='%s'",
					vendor ? vendor : "(null)",
					renderer ? renderer : "(null)",
					version ? version : "(null)");
				StartupDiagLog(probeLog);

				const QString qRenderer = QString::fromLatin1(renderer ? renderer : "");
				const bool isGdiGeneric = qRenderer.contains(QStringLiteral("GDI Generic"), Qt::CaseInsensitive)
					|| simulateFallback;
				if (!isGdiGeneric) {
					auto fnCreateAttribs = fnGetProc
						? reinterpret_cast<PFN_wglCreateContextAttribsARB>(fnGetProc("wglCreateContextAttribsARB"))
						: nullptr;
					auto fnChoosePfArb = fnGetProc
						? reinterpret_cast<PFN_wglChoosePixelFormatARB>(fnGetProc("wglChoosePixelFormatARB"))
						: nullptr;
					if (fnCreateAttribs) {
						const int attribs33Core[] = {
							0x2091, 3,      // WGL_CONTEXT_MAJOR_VERSION_ARB
							0x2092, 3,      // WGL_CONTEXT_MINOR_VERSION_ARB
							0x9126, 0x0001, // WGL_CONTEXT_PROFILE_MASK_ARB = CORE
							0
						};
						HGLRC ctx33 = fnCreateAttribs(hdc, nullptr, attribs33Core);
						if (ctx33) {
							hwGl33Ok = true;
							fnDelete(ctx33);
						}
					} else if (version) {
						int maj = 0, min = 0;
						if (sscanf(version, "%d.%d", &maj, &min) == 2) {
							hwGl33Ok = (maj > 3) || (maj == 3 && min >= 3);
						}
					}

					if (hwGl33Ok && fnChoosePfArb) {
						const int msaaAttribs[] = {
							0x2001, 1, // WGL_DRAW_TO_WINDOW_ARB
							0x2010, 1, // WGL_SUPPORT_OPENGL_ARB
							0x2011, 1, // WGL_DOUBLE_BUFFER_ARB
							0x2041, 1, // WGL_SAMPLE_BUFFERS_ARB
							0x2042, 4, // WGL_SAMPLES_ARB
							0
						};
						int outPf = 0;
						UINT outNum = 0;
						if (fnChoosePfArb(hdc, msaaAttribs, nullptr, 1, &outPf, &outNum) && outNum > 0) {
							hwMsaa4Ok = true;
						}
					}
				}
				fnMakeCurrent(nullptr, nullptr);
			}
			if (hglrc) {
				fnDelete(hglrc);
			}
		} else {
			char pfLog[160] = {};
			snprintf(pfLog, sizeof(pfLog), "Hardware WGL probe: pixel format setup failed (pf=%d err=%lu)", pf, static_cast<unsigned long>(GetLastError()));
			StartupDiagLog(pfLog);
		}
	}
	if (hdc && hwnd) ReleaseDC(hwnd, hdc);
	if (hwnd) DestroyWindow(hwnd);
	UnregisterClassW(kProbeClassName, hInst);

	if (!hwGl33Ok)
		return 20;
	return hwMsaa4Ok ? 14 : 10;
}

// 在干净子进程中执行硬件 WGL 探测，彻底隔离显卡驱动 ICD 与本进程软渲染 opengl32sw.dll，
// 且即使极端老旧驱动在探测期崩溃也不会影响主进程自动降级启动。
static int RunIsolatedHardwareOpenGLProbeSubprocess(bool simulateFallback) {
	wchar_t exePath[MAX_PATH] = {};
	DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (len == 0 || len >= MAX_PATH)
		return 20;

	std::wstring cmdLine = L"\"";
	cmdLine += exePath;
	cmdLine += simulateFallback ? L"\" --mx-gl-probe-sim" : L"\" --mx-gl-probe";
	std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
	cmdBuf.push_back(L'\0');

	STARTUPINFOW si = { sizeof(si) };
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION pi = {};

	if (!CreateProcessW(exePath, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		StartupDiagLog("Isolated GL probe: CreateProcessW failed, falling back to software");
		return 20;
	}

	DWORD waitRes = WaitForSingleObject(pi.hProcess, 4000);
	DWORD exitCode = 20;
	if (waitRes == WAIT_OBJECT_0) {
		GetExitCodeProcess(pi.hProcess, &exitCode);
	} else {
		TerminateProcess(pi.hProcess, 20);
		StartupDiagLog("Isolated GL probe: timed out after 4s, falling back to software");
	}
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	return (exitCode == 14 || exitCode == 10) ? static_cast<int>(exitCode) : 20;
}

static int ProbeAndConfigureOpenGLOnWindows() {
	const QByteArray forcedBackend = qgetenv("MX_OPENGL_BACKEND").trimmed().toLower();
	bool useSoftware = false;
	bool hwMsaa4Ok = false;

	if (forcedBackend == "software") {
		useSoftware = true;
		StartupDiagLog("OpenGL config: SOFTWARE via MX_OPENGL_BACKEND=software");
	} else if (forcedBackend == "hardware") {
		useSoftware = false;
		const QByteArray sampleEnv = qgetenv("MX_OPENGL_SAMPLES").trimmed();
		hwMsaa4Ok = sampleEnv.isEmpty() ? true : (sampleEnv.toInt() >= 4);
		StartupDiagLog("OpenGL config: HARDWARE via MX_OPENGL_BACKEND=hardware");
	} else {
		const bool simFallback = (forcedBackend == "simulate_fallback");
		const int probeCode = RunIsolatedHardwareOpenGLProbeSubprocess(simFallback);
		if (probeCode == 14 || probeCode == 10) {
			useSoftware = false;
			hwMsaa4Ok = (probeCode == 14);
		} else {
			useSoftware = true;
		}
	}

	if (IsWindows7() || useSoftware) {
		if (qEnvironmentVariableIsEmpty("QTWEBENGINE_DISABLE_SANDBOX"))
			qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
		if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS"))
			qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu --no-sandbox");
	}

	if (useSoftware) {
		qputenv("QT_OPENGL", "software");
		qputenv("MX_OPENGL_BACKEND", "software");
		if (qEnvironmentVariableIsEmpty("MESA_GL_VERSION_OVERRIDE"))
			qputenv("MESA_GL_VERSION_OVERRIDE", "3.3FC");
		if (qEnvironmentVariableIsEmpty("MESA_GLSL_VERSION_OVERRIDE"))
			qputenv("MESA_GLSL_VERSION_OVERRIDE", "330");
		StartupDiagLog("OpenGL selected: SOFTWARE (opengl32sw.dll Mesa 3.3FC CoreProfile, samples=0)");
		return 0;
	}

	qputenv("QT_OPENGL", "desktop");
	qputenv("MX_OPENGL_BACKEND", "hardware");
	const int samples = hwMsaa4Ok ? 4 : 0;
	char selLog[160] = {};
	snprintf(selLog, sizeof(selLog), "OpenGL selected: HARDWARE desktop 3.3 CoreProfile (samples=%d)", samples);
	StartupDiagLog(selLog);
	return samples;
}
#endif

int main(int argc, char* argv[]) {
#ifdef _WIN32
	if (argc >= 2 && (strcmp(argv[1], "--mx-gl-probe") == 0 || strcmp(argv[1], "--mx-gl-probe-sim") == 0)) {
		const bool sim = (strcmp(argv[1], "--mx-gl-probe-sim") == 0);
		return RunRawHardwareOpenGLProbeInCurrentProcess(sim);
	}
	SetUnhandledExceptionFilter((LPTOP_LEVEL_EXCEPTION_FILTER)ApplicationCrashHandler);
	StartupDiagLog("=== MxSim.Motion main() begin ===", true);
	if (IsWindows7()) {
		StartupDiagLog("OS check: Windows 7 detected");
	}
	const int glSamples = ProbeAndConfigureOpenGLOnWindows();
#else
	const int glSamples = 0;
#endif

	// 必须在 QApplication 构造前设置默认 QSurfaceFormat，确保 AA_ShareOpenGLContexts
	// 创建的全局共享上下文与三维视口同为 OpenGL 3.3 CoreProfile
	QSurfaceFormat format;
	format.setMajorVersion(3);
	format.setMinorVersion(3);
	format.setProfile(QSurfaceFormat::OpenGLContextProfile::CoreProfile);
	if (glSamples > 0) {
		format.setSamples(glSamples);
	}
	QSurfaceFormat::setDefaultFormat(format);

	//自动缩放
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);


	QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
	QApplication::setStyle(QStyleFactory::create("plastique"));
	QApplication::setApplicationName("MxSimV1.0-beta");
	QApplication::setApplicationVersion("1.0");
	// 进程级 AUMID：必须先于一切窗口创建（决定任务栏固定项的应用身份）
	TaskbarRelaunch::SetProcessAppUserModelId();
	QApplication app(argc, argv);
	StartupDiagLog("QApplication constructed");


    // 安装自定义翻译器（translator 必须堆分配：installTranslator 不接管所有权，
    // 栈对象会在进入事件循环前析构导致翻译失效——ADS 右键菜单仍英文即此原因）
    {
        ChineseTranslator* translator = new ChineseTranslator();
        app.installTranslator(translator);

        QTranslator* adsTranslator = new QTranslator();
        if (adsTranslator->load(":/mMainWidgets/Translations/ads_zh_CN.qm"))
        {
            app.installTranslator(adsTranslator);
            qDebug() << "ads translator installed";
        }
        else
        {
            qWarning() << "ads_zh_CN.qm load failed";
            delete adsTranslator;
        }

        QTranslator* translator_cn = new QTranslator();
        translator_cn->load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
        app.installTranslator(translator_cn);
    }

	app.setStyle("Fusion");
	//思源黑体（字体已移出 qrc——15.8MB 内嵌导致 qrc 源文件 185MB，编译器堆耗尽 C1060；
	//发布包由打包器拷贝到 Application/fonts，开发环境由 POST_BUILD 拷贝到 exe 目录）
	QString fontPath = QCoreApplication::applicationDirPath() + "/SourceHanSansSC-Normal.otf";
	int fontId = QFontDatabase::addApplicationFont(fontPath);
	if (fontId != -1) {
		QStringList families = QFontDatabase::applicationFontFamilies(fontId);
		qDebug() << "loaded families:" << families;   // 看看它到底叫啥
	}
	else {
		qWarning() << "load font failed!";
	}
	// 全局默认字体：按优先级探测 微软雅黑→黑体→微软正黑体→等线→内置思源黑体，
	// 覆盖无显式 font-family 的控件/消息框/提示（QSS 里的字体族由 ThemeManager
	// 下发前统一替换，取值同源）。uiFontFamily 首调即缓存探测结果，必须晚于
	// 上面的 addApplicationFont，保底思源黑体才可见
	QFont appFont(UiMetrics::uiFontFamily());
	qApp->setFont(appFont);
	qDebug() << "ui font family:" << UiMetrics::uiFontFamily();
	//MechMainWindow::mOpenMXSoftWare s;
	//s.run();s

	//if (s.getOpenSig() != 1)
	//{
	//  MechMainWindow::mFramelessMessageBox::warning(new QWidget(), 
	//		mLanguageVarible::FindLanguageValue("警告"), 
	//		mLanguageVarible::FindLanguageValue("访问网段失败！"),
	//		mLanguageVarible::FindLanguageValue("确定"));
	//	return 1;
	//}

    // 创建初始文件夹
    InitDirectory();

	//默认许可方式
	//默认许可方式
	LicenseType licensetype = LicenseType::MxSim;
	getLicenseType(licensetype);
	if (licensetype == LicenseType::MxSim) {
		MAppConfiguration::mAppConfiguration::getInstance()->_licenseType = QString("MxSim");
		//判断许可证
		Common::mLicense *license = new Common::mLicense(MAppConfiguration::mAppConfiguration::getInstance()->_workingDir);
		//0正确  1配置文件失败  2文件不存在 3不正确 4许可证过期
		int state = license->checkLicense();
		int Day=license->getRemainDay();

        //获取深思相关配置
#ifdef _WIN32
        virbox::Config config;
        virbox::LicenseManager manager;
        //获取深思单机许可
        config.type = virbox::LicenseTypeShensi::Standalone;
        virbox::Status started = manager.Start(config);
#else
        //Linux 暂不支持深思许可：视为未获取，走下方迈曦许可回退逻辑
        bool started = false;
#endif
        if (!started) {
            //深思单机许可获取不成功则尝试迈曦单机许可
            //内部人员开发时，可以自己设为0，跳过判断，外发需要许可证时需要将下一行注释掉
            //state = 0; 不要打开
            if (state == 0) {

                //浮动许可
                //Common::mClient::getInstance()->setIsUseFloatLicnese(true);
                //Common::mClient::getInstance()->start();


                //显示主窗口
                //ApplicationInit::mLoginDialog*LoginDialog = new ApplicationInit::mLoginDialog;

                //if (LoginDialog->exec() == QDialog::Accepted)
                //{
                int batchExitCode = MechMainWindow::mMechMainWindow::runBatchMeshIfRequested(app.arguments());
                if (batchExitCode != -1)
                    return batchExitCode;

                MxMech::mAppInitializer* ini = new MxMech::mAppInitializer(argc, argv, 1);
                QTranslator translator;
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    translator.load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
                    app.installTranslator(&translator);
                }
                //UI截图工具模式（--ui-shot）：主窗就绪后自动截图并退出；未请求时为空操作
                PostWindow::mUiShotController::scheduleIfRequested(app.arguments());
                int val = app.exec();

                //是否重启动
                if (val == -123456) {
                    QProcess::startDetached(qApp->applicationFilePath(), QStringList());
                    return 0;
                }
                delete ini;
                return val;
                //}
                //else
                //{
                //	app.exit(0);
                //	return 0;
                //}
            }
            else if (state == 1) {
                MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证文件配置失败，请联系软件管理员！"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                app.exit(0);
                return 0;
            }
            else if (state == 2) {
                //MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证文件不存在，请联系软件管理员！"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                //app.exit(0);

                //获取深思浮动许可
#ifdef _WIN32
                config.type = virbox::LicenseTypeShensi::Floating;
                virbox::Status started = manager.Start(config);
#else
                bool started = false;   //Linux 暂不支持深思许可
#endif
                if (!started) {
                    //深思浮动许可获取不成功则尝试迈曦浮动许可
                    int state1 = new_license();
                    if (state1 == 0) {
                        int requested_resources = 1;
                        auto client = initializeClient();
                        if (client->connectAndAuthenticate()) {
                            int batchExitCode = MechMainWindow::mMechMainWindow::runBatchMeshIfRequested(app.arguments());
                            if (batchExitCode != -1)
                                return batchExitCode;

                            MxMech::mAppInitializer* ini = new MxMech::mAppInitializer(argc, argv, 1);
                            QTranslator translator;
                            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                            {
                                translator.load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
                                app.installTranslator(&translator);
                            }

                            int val = app.exec();

                            //是否重启动
                            if (val == -123456) {
                                QProcess::startDetached(qApp->applicationFilePath(), QStringList());
                                return 0;
                            }
                        }
                        else
                        {
                            if (state1 == 3) {
                                MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证文件不支持此产品，请联系软件管理员！"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                            }
                            else if (state1 == 6) {
                                MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证文件验证存在问题"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                            }
                            app.exit(0);
                            return 0;
                        }
                    }
                    else
                    {
                        int batchExitCode = MechMainWindow::mMechMainWindow::runBatchMeshIfRequested(app.arguments());
                        if (batchExitCode != -1)
                            return batchExitCode;

                        MxMech::mAppInitializer* ini = new MxMech::mAppInitializer(argc, argv, 1);
                        QTranslator translator;
                        if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                        {
                            translator.load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
                            app.installTranslator(&translator);
                        }

                        int val = app.exec();

                        //是否重启动
                        if (val == -123456) {
                            QProcess::startDetached(qApp->applicationFilePath(), QStringList());
                            return 0;
                        }
                    }
                }
                else {
                    //深思浮动许可成功则启动界面
                    int batchExitCode = MechMainWindow::mMechMainWindow::runBatchMeshIfRequested(app.arguments());
                    if (batchExitCode != -1)
                        return batchExitCode;
                    MxMech::mAppInitializer* ini = new MxMech::mAppInitializer(argc, argv, 1);
                    QTranslator translator;
                    if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                    {
                        translator.load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
                        app.installTranslator(&translator);
                    }

                    int val = app.exec();

                    //是否重启动
                    if (val == -123456) {
                        QProcess::startDetached(qApp->applicationFilePath(), QStringList());
                        return 0;
                    }
                    delete ini;
                    return val;
                }
            }
            else if (state == 3) {
                MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证文件不正确，请联系软件管理员！"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                app.exit(0);
                return 0;
            }
            else if (state == 4) {
                MechMainWindow::mFramelessMessageBox::warning(new QWidget(), mWidgetOperation::FindLanguageValue(English, Chinese, "警告"), mWidgetOperation::FindLanguageValue(English, Chinese, "许可证已过期，请联系软件管理员！"), mWidgetOperation::FindLanguageValue(English, Chinese, "确定"));
                app.exit(0);
                return 0;
            }
        }
        else {
            //深思单机许可获取成功则启动界面
            int batchExitCode = MechMainWindow::mMechMainWindow::runBatchMeshIfRequested(app.arguments());
            if (batchExitCode != -1)
                return batchExitCode;

            MxMech::mAppInitializer* ini = new MxMech::mAppInitializer(argc, argv, 1);
            QTranslator translator;
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                translator.load("qt_zh_CN.qm", QLibraryInfo::location(QLibraryInfo::TranslationsPath));
                app.installTranslator(&translator);
            }

            int val = app.exec();

            //是否重启动
            if (val == -123456) {
                QProcess::startDetached(qApp->applicationFilePath(), QStringList());
                return 0;
            }
            delete ini;
            return val;
        }              
	}
	// TODO: raise error when no valid license type
}


int getfloat(const QString& str)
{
	int res;
	// 获取release目录的路径
#ifdef _WIN32
	QString releasePath = QCoreApplication::applicationDirPath();
#else
	QString releasePath = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
#endif

	// 构建ConfigFiles文件夹路径
	QString configFolderPath = releasePath + "/../FloatLicense/floatelicense.config";

	QString dirPath = QFileInfo(configFolderPath).absolutePath();
	QDir dir;

	QFileInfo checkFile(configFolderPath);
	if (checkFile.exists() && checkFile.isFile()) {
		// 构建mxcaefile.config文件路径
		QString configFilepath = configFolderPath;

		QFile configFile(configFilepath);

		if (!configFile.open(QIODevice::ReadOnly | QIODevice::Text))
		{
			return -1;
		}

		QTextStream in(&configFile);
		while (!in.atEnd())
		{
			QString line = in.readLine();
			if (line.contains(str))
			{
				if (str == QString("*MXFLOATLICENSE"))
				{
					int equalsIndex = line.indexOf('=');
					if (equalsIndex != -1)
					{
						QString valueStr = line.mid(equalsIndex + 1).trimmed();
						bool ok;
						int value = valueStr.toInt(&ok);
						res = value;
						if (ok) {}
						else {}
					}
				}
				else if (str == QString("*MXNETWORKCONTROL"))
				{
					int equalsIndex = line.indexOf('=');
					if (equalsIndex != -1)
					{
						QString valueStr = line.mid(equalsIndex + 1).trimmed();
						bool ok;
						int value = valueStr.toInt(&ok);
						res = value;
					}
				}
			}
		}
		configFile.close();
		return res;
	}
	else {
		if (!dir.exists(dirPath)) {
			if (!dir.mkpath(dirPath)) {
				return -1;
			}
			QFile file(configFolderPath);
			if (file.open(QIODevice::ReadWrite)) {
				file.close();
			}
			if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
				QTextStream out(&file);
				out << QString("*MXFLOATLICENSE = 1");
				file.close();
			}
			return 1;
		}
		return 0;
	}


}