#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <map>
#include <filesystem>
#include <optional>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <ctime>

#ifdef _WIN32
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

std::wstring utf8ToWide(const std::string& text) {
	if (text.empty()) {
		return std::wstring();
	}
	int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		text.data(), static_cast<int>(text.size()), NULL, 0);
	if (size == 0) {
		size = MultiByteToWideChar(CP_ACP, 0,
			text.data(), static_cast<int>(text.size()), NULL, 0);
		if (size == 0) {
			return std::wstring();
		}
		std::wstring result(static_cast<size_t>(size), L'\0');
		MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
			&result[0], size);
		return result;
	}
	std::wstring result(static_cast<size_t>(size), L'\0');
	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		text.data(), static_cast<int>(text.size()), &result[0], size);
	return result;
}

std::string wideToUtf8(const std::wstring& text) {
	if (text.empty()) {
		return std::string();
	}
	int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
		static_cast<int>(text.size()), NULL, 0, NULL, NULL);
	if (size == 0) {
		return std::string();
	}
	std::string result(static_cast<size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
		&result[0], size, NULL, NULL);
	return result;
}

std::string lastErrorMessage(DWORD errorCode) {
	LPWSTR errorMsg = NULL;
	DWORD length = FormatMessageW(
		FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
		FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL, errorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
		reinterpret_cast<LPWSTR>(&errorMsg), 0, NULL);
	std::string message = length ? wideToUtf8(std::wstring(errorMsg, length)) : "Unknown error";
	if (errorMsg) {
		LocalFree(errorMsg);
	}
	return message;
}

// 配置、路径和参数统一按 Unicode 处理，避免中文 exe 经 ANSI 转换后无法启动。
std::filesystem::path nativePath(const std::string& path) {
	return std::filesystem::path(utf8ToWide(path));
}

std::string pathUtf8(const std::filesystem::path& path) {
	return wideToUtf8(path.wstring());
}

FILE* openFileUtf8(const char* filename, const wchar_t* mode) {
	FILE* fp = NULL;
	std::wstring widePath = utf8ToWide(filename);
	return _wfopen_s(&fp, widePath.c_str(), mode) == 0 ? fp : NULL;
}
#endif

static std::ofstream g_logFile;

void logMessage(const std::string& msg) {
	auto now = std::chrono::system_clock::now();
	auto time = std::chrono::system_clock::to_time_t(now);
	std::tm tmBuf = {};
#ifdef _WIN32
	localtime_s(&tmBuf, &time);
#else
	localtime_r(&time, &tmBuf);
#endif
	std::stringstream ss;
	ss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S") << " [Launcher] " << msg;
	if (g_logFile.is_open()) {
		g_logFile << ss.str() << std::endl;
		g_logFile.flush();
	}
}

void logError(const std::string& msg) {
	auto now = std::chrono::system_clock::now();
	auto time = std::chrono::system_clock::to_time_t(now);
	std::tm tmBuf = {};
#ifdef _WIN32
	localtime_s(&tmBuf, &time);
#else
	localtime_r(&time, &tmBuf);
#endif
	std::stringstream ss;
	ss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S") << " [ERROR] " << msg;
	if (g_logFile.is_open()) {
		g_logFile << ss.str() << std::endl;
		g_logFile.flush();
	}
}

#ifdef _WIN32
// junction 重解析数据布局（对应 WDK REPARSE_DATA_BUFFER 的 MountPoint 分支；
// ntifs.h 仅内核侧提供，此处按文档布局自定义。注意 ReparseDataLength 是
// USHORT（2 字节），声明成 DWORD 会整体错位导致 ERROR_INVALID_REPARSE_DATA）
struct MountPointReparseData {
	DWORD ReparseTag;
	WORD ReparseDataLength;
	WORD Reserved;
	WORD SubstituteNameOffset;  // 相对 PathBuffer 的字节偏移
	WORD SubstituteNameLength;  // 字节长度（不含终止符）
	WORD PrintNameOffset;
	WORD PrintNameLength;
	WCHAR PathBuffer[1024];
};

// 安装根路径的稳定短哈希（FNV-1a 64，十六进制 16 位）。junction 名内嵌该
// 哈希：同一安装目标跨启动得到同一别名（复用），不同目标天然不冲突。
std::wstring junctionNameHash(const std::wstring& target) {
	unsigned long long hash = 14695981039346656037ULL;
	for (const wchar_t ch : target) {
		hash ^= static_cast<unsigned long long>(
			static_cast<unsigned short>(ch));
		hash *= 1099511628211ULL;
	}
	wchar_t digits[17];
	for (int i = 15; i >= 0; --i) {
		digits[i] = L"0123456789abcdef"[hash & 0xF];
		hash >>= 4;
	}
	digits[16] = L'\0';
	return std::wstring(digits);
}

// 把 junctionDir（已存在的空目录）设为指向 target（形如 "E:\中文\pkg"，
// 反斜杠、无尾斜杠）的 NTFS 装载点。等价 mklink /J，但无需落 shell。
bool setJunctionTarget(const std::wstring& junctionDir,
                       const std::wstring& target) {
	HANDLE dir = CreateFileW(junctionDir.c_str(), GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (dir == INVALID_HANDLE_VALUE) {
		return false;
	}

	const std::wstring substitute = L"\\??\\" + target;
	const std::wstring printName = target;
	if (substitute.size() >= 1024 || printName.size() >= 1024) {
		CloseHandle(dir);
		return false;
	}
	MountPointReparseData buffer = {};
	buffer.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
	// 数据区镜像 mklink /J：[substitute][L'\0'][print][L'\0']。
	// 名称长度不含终止符；ReparseDataLength 含终止符。
	buffer.SubstituteNameOffset = 0;
	buffer.SubstituteNameLength =
		static_cast<WORD>(substitute.size() * sizeof(WCHAR));
	buffer.PrintNameOffset = static_cast<WORD>(
		substitute.size() * sizeof(WCHAR) + sizeof(WCHAR));
	buffer.PrintNameLength =
		static_cast<WORD>(printName.size() * sizeof(WCHAR));
	memcpy(buffer.PathBuffer, substitute.c_str(), buffer.SubstituteNameLength);
	memcpy(reinterpret_cast<BYTE*>(buffer.PathBuffer) + buffer.PrintNameOffset,
		printName.c_str(), buffer.PrintNameLength);
	buffer.ReparseDataLength = static_cast<WORD>(
		8 + buffer.SubstituteNameLength + sizeof(WCHAR)
		+ buffer.PrintNameLength + sizeof(WCHAR));

	DWORD bytes = 0;
	const BOOL ok = DeviceIoControl(dir, FSCTL_SET_REPARSE_POINT,
		&buffer, 8 + buffer.ReparseDataLength, NULL, 0, &bytes, NULL);
	CloseHandle(dir);
	return ok != FALSE;
}

// 读 junction 当前指向的目标路径；非 junction 或读取失败返回空串。
std::wstring readJunctionTarget(const std::wstring& junctionDir) {
	HANDLE dir = CreateFileW(junctionDir.c_str(), GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (dir == INVALID_HANDLE_VALUE) {
		return L"";
	}
	MountPointReparseData buffer = {};
	DWORD bytes = 0;
	const BOOL ok = DeviceIoControl(dir, FSCTL_GET_REPARSE_POINT, NULL, 0,
		&buffer, sizeof(buffer), &bytes, NULL);
	CloseHandle(dir);
	if (!ok || buffer.ReparseTag != IO_REPARSE_TAG_MOUNT_POINT) {
		return L"";
	}
	const WORD subLen = buffer.SubstituteNameLength;
	if (subLen == 0 || subLen > sizeof(buffer.PathBuffer)) {
		return L"";
	}
	std::wstring substitute(
		buffer.PathBuffer + buffer.SubstituteNameOffset / sizeof(WCHAR),
		subLen / sizeof(WCHAR));
	if (substitute.rfind(L"\\??\\UNC\\", 0) == 0) {
		return L"\\\\" + substitute.substr(8);
	}
	if (substitute.rfind(L"\\??\\", 0) == 0) {
		return substitute.substr(4);
	}
	return substitute;
}

// 在安装盘根创建/复用指向安装根的隐藏 junction，返回别名根（形如
// "E:\.mxsim_junction_xxxx\"）；失败返回空串（调用方回退 subst 盘符）。
// 仅处理本地盘路径；UNC 无盘根可挂。
std::wstring mapInstallRootToJunction(const std::wstring& realPath) {
	if (realPath.size() < 3 || realPath[1] != L':' || realPath[2] != L'\\') {
		return L"";
	}
	const std::wstring alias =
		realPath.substr(0, 3) + L".mxsim_junction_" + junctionNameHash(realPath);
	const std::wstring aliasWithSlash = alias + L"\\";

	const DWORD attr = GetFileAttributesW(alias.c_str());
	if (attr == INVALID_FILE_ATTRIBUTES) {
		if (!CreateDirectoryW(alias.c_str(), NULL)) {
			logError("盘根创建 junction 目录失败: " + wideToUtf8(alias));
			return L"";
		}
		if (!setJunctionTarget(alias, realPath)) {
			RemoveDirectoryW(alias.c_str());
			logError("junction 重解析点设置失败: " + wideToUtf8(alias));
			return L"";
		}
	}
	else if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
		const std::wstring existing = readJunctionTarget(alias);
		if (existing.empty()
			|| _wcsicmp(existing.c_str(), realPath.c_str()) != 0) {
			// 名字内嵌目标哈希，正常不会走到；出现即重建。RemoveDirectory
			// 作用于 junction 时只删除重解析点本身，不动目标内容。
			if (!RemoveDirectoryW(alias.c_str())
				|| !CreateDirectoryW(alias.c_str(), NULL)
				|| !setJunctionTarget(alias, realPath)) {
				logError("junction 重建失败: " + wideToUtf8(alias));
				return L"";
			}
		}
	}
	else {
		// 同名位置是真实目录/文件：非本机制产物，不碰，回退
		logError("junction 别名路径被占用: " + wideToUtf8(alias));
		return L"";
	}

	// 隐藏属性：资源管理器默认视图不可见；路径解析不受影响
	SetFileAttributesW(alias.c_str(), FILE_ATTRIBUTE_HIDDEN);

	// 校验别名确实解析到安装根（防静默失败）
	if (GetFileAttributesW(aliasWithSlash.c_str()) == INVALID_FILE_ATTRIBUTES) {
		logError("junction 别名校验失败: " + wideToUtf8(alias));
		return L"";
	}
	return aliasWithSlash;
}

// 把安装根（UTF-8、正斜杠、含尾斜杠）映射到一个空闲盘符（等价 subst X: <安装根>），
// 返回 "X:/" 形式根路径；失败返回空串。作为 junction 失败/UNC 时的回退手段。
// 映射与本登录会话同生命周期（注销时清理）；重复启动优先复用已指向同一目标
// 的既有映射，避免盘符泄漏。已指向其他目标的盘符一律不碰。
std::string mapInstallRootToSubstDrive(const std::string& installRootUtf8) {
	std::wstring realPath = utf8ToWide(installRootUtf8);
	std::replace(realPath.begin(), realPath.end(), L'/', L'\\');
	while (realPath.size() > 3 && realPath.back() == L'\\') {
		realPath.pop_back();
	}
	if (realPath.size() < 3) {
		return std::string();
	}

	// UNC 路径需要 "\??\UNC" 前缀；本地盘路径直接使用。
	// queryTarget 为 QueryDosDeviceW 返回形式（"\??\" + 目标），用于复用比对。
	std::wstring defineTarget;
	if (realPath.compare(0, 2, L"\\\\") == 0) {
		defineTarget = L"\\??\\UNC" + realPath.substr(1);
	}
	else {
		defineTarget = realPath;
	}
	const std::wstring queryTarget =
		defineTarget.rfind(L"\\??\\", 0) == 0 ? defineTarget
		                                      : L"\\??\\" + defineTarget;

	const DWORD driveMask = GetLogicalDrives();
	std::wstring reuseLetter;  // 形如 "Z:"（盘符 API 要求带冒号）
	std::wstring freeLetter;
	for (wchar_t letter = L'Z'; letter >= L'D'; --letter) {
		std::wstring drive(1, letter);
		drive += L':';
		const DWORD bit = 1u << (letter - L'A');
		if (driveMask & bit) {
			wchar_t target[1024] = {};
			if (QueryDosDeviceW(drive.c_str(), target, 1024) > 0
				&& _wcsicmp(target, queryTarget.c_str()) == 0) {
				reuseLetter = drive;
				break;
			}
			continue;
		}
		if (freeLetter.empty()) {
			freeLetter = drive;
		}
	}

	std::wstring letter = !reuseLetter.empty() ? reuseLetter : freeLetter;
	if (letter.empty()) {
		logError("无可用空闲盘符，无法映射非 ASCII 安装路径");
		return std::string();
	}
	if (reuseLetter.empty()
		&& !DefineDosDeviceW(0, letter.c_str(), defineTarget.c_str())) {
		logError("DefineDosDeviceW 失败: " + std::to_string(GetLastError()));
		return std::string();
	}

	// 校验映射确实可访问，防止静默失败
	const std::wstring rootDir = letter + L"\\";
	if (GetFileAttributesW(rootDir.c_str()) == INVALID_FILE_ATTRIBUTES) {
		if (reuseLetter.empty()) {
			DefineDosDeviceW(DDD_REMOVE_DEFINITION, letter.c_str(), NULL);
		}
		logError("盘符映射校验失败: " + wideToUtf8(rootDir));
		return std::string();
	}
	return wideToUtf8(letter) + "/";
}

// 为非 ASCII 安装根建立 ASCII 访问别名（背景：CGM（Spatial/DS 商业几何内核）
// 的 license guard 检查 CGM DLL 装载路径，安装路径含非 ASCII 字符（如中文）即
// 拒绝初始化，CAD 导入导出整体不可用）。
// 优先 junction：安装盘根下的隐藏目录别名（资源管理器不出现新盘符，跨重启
// 持久，启动器幂等复用/重建）；本地盘 junction 失败或 UNC 路径时回退 subst
// 盘符。返回 "E:/.mxsim_junction_xxxx/" 或 "Z:/"（UTF-8、正斜杠、含尾
// 斜杠）；失败返回空串，由调用方按原路径继续。
// usedSubstDrive 出参：本次是否走了 subst 兜底。调用方据此把映射信息经环境
// 变量传给目标程序（MXSIM_ASCII_ALIAS/MXSIM_ALIAS_TARGET），供其退出时校验
// 关闭——subst 是会话级映射，应随产品退出回收；junction 是文件系统对象，
// 按设计持久幂等复用，无需清理。
std::string mapInstallRootToAsciiPath(const std::string& installRootUtf8,
                                      bool* usedSubstDrive = nullptr) {
	std::wstring realPath = utf8ToWide(installRootUtf8);
	std::replace(realPath.begin(), realPath.end(), L'/', L'\\');
	while (realPath.size() > 3 && realPath.back() == L'\\') {
		realPath.pop_back();
	}
	if (realPath.size() < 3) {
		return std::string();
	}

	const std::wstring junctionRoot = mapInstallRootToJunction(realPath);
	if (!junctionRoot.empty()) {
		if (usedSubstDrive != nullptr) {
			*usedSubstDrive = false;
		}
		std::string result = wideToUtf8(junctionRoot);
		std::replace(result.begin(), result.end(), '\\', '/');
		return result;
	}
	if (usedSubstDrive != nullptr) {
		*usedSubstDrive = true;
	}
	return mapInstallRootToSubstDrive(installRootUtf8);
}
#endif

#include "rapidjson/document.h"
#include "rapidjson/filereadstream.h"
#include "rapidjson/encodedstream.h"

#ifndef _WIN32
#include <unistd.h>
#include <sys/wait.h>
#include <cerrno>
#include <cstring>
#include <limits.h>
#endif

std::string getExecutablePathWithForwardSlash() {
	std::string path;

#ifdef _WIN32
	std::vector<wchar_t> buffer(32768);
	DWORD length = GetModuleFileNameW(NULL, buffer.data(),
		static_cast<DWORD>(buffer.size()));
	if (length == 0 || length == buffer.size()) {
		logError("无法获取启动器路径");
		return path;
	}
	path = pathUtf8(std::filesystem::path(std::wstring(buffer.data(), length)).parent_path());
	// 替换反斜杠为正斜杠
	std::replace(path.begin(), path.end(), '\\', '/');
#else
	char buffer[PATH_MAX];
	ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
	if (len != -1) {
		buffer[len] = '\0';
		std::filesystem::path exePath = std::filesystem::path(buffer).parent_path();
		path = exePath.string();
	}
	else {
		// 回退到当前工作目录
		path = std::filesystem::current_path().string();
	}
#endif

	return path;
}

std::string getCurrentWorkingDirWithForwardSlash() {
	// 获取当前工作目录并统一使用正斜杠
#ifdef _WIN32
	std::string path = pathUtf8(std::filesystem::current_path());
#else
	std::string path = std::filesystem::current_path().string();
#endif

#ifdef _WIN32
	// Windows平台需要替换反斜杠
	std::replace(path.begin(), path.end(), '\\', '/');
#endif

	return path;
}

using namespace rapidjson;
using namespace std;

// 读取 JSON 文件并解析
Document readJSONFile(const char* filename) {
#ifdef _WIN32
	FILE* fp = openFileUtf8(filename, L"rb");
#else
	FILE* fp = fopen(filename, "rb");
#endif
	if (!fp) {
		logError(std::string("无法打开文件: ") + filename);
		return Document();
	}

	// 创建文件读取流
	char readBuffer[65536];
	FileReadStream bis(fp, readBuffer, sizeof(readBuffer));

	// 创建编码流（处理UTF-8）
	AutoUTFInputStream<unsigned, FileReadStream> eis(bis);

	// 解析 JSON
	Document document;
	document.ParseStream<0, AutoUTF<unsigned>>(eis);
	fclose(fp);

	if (document.HasParseError()) {
		logError(std::string("解析错误: ") + std::to_string(document.GetParseError()));
		logError(std::string("错误位置: ") + std::to_string(document.GetErrorOffset()));
		return Document();
	}

	return document;
}

// 处理字符串数组
std::vector<std::string> processStringArray(const Value& array) {
	std::vector<std::string> string_array;
	for (SizeType i = 0; i < array.Size(); i++) {
		if (array[i].IsString()) {
			string_array.push_back(array[i].GetString());
		}
	}
	return string_array;
}

// 求解器部署目录（部署约定固定名 mxlibi，不含其他名称）：其中的 so/exe 一旦被注入
// PATH/LD_LIBRARY_PATH，会用包内自带的 glibc/libstdc++/MPI 库遮蔽系统库，
// GUI 子进程在 main 之前崩溃（现象：无窗口、无报错）。命中即整棵子树剪枝，不再递归。
static bool isExcludedDirName(const std::string& name)
{
	static const std::vector<std::string> kExcluded = { "mxlibi" };
	std::string lower = name;
	std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
	return std::find(kExcluded.begin(), kExcluded.end(), lower) != kExcluded.end();
}

// glibc 核心组件（ld-linux*/libc.so*）：外来 glibc 与系统 ld.so 不配套，含它的目录
// 无论如何都不允许注入。这是目录名规则之外的兜底——正常模块目录不含这类文件名，
// 只有自带运行时的包（如求解器被解压到 mxlibi 以外的位置）才会命中
static bool isGlibcCoreFile(const std::string& filename)
{
	std::string lower = filename;
	std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
	return lower.rfind("ld-linux", 0) == 0 || lower.rfind("libc.so", 0) == 0;
}

// 递归遍历目录，收集包含动态库或可执行文件的子目录
std::vector<std::string> collectDirsWithBinaries(const std::filesystem::path& root) {
	std::vector<std::string> result;
	std::vector<std::string> forbidden;  // 含 glibc 核心组件的目录，最后统一剔除
	std::error_code ec;
	if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) {
		return result;
	}

	std::filesystem::recursive_directory_iterator it(root,
		std::filesystem::directory_options::skip_permission_denied, ec);
	if (ec) {
		logError("遍历目录失败: " + root.string() + ", " + ec.message());
		return result;
	}
	std::filesystem::recursive_directory_iterator end;
	while (it != end) {
		const std::filesystem::path entryPath = it->path();
		std::error_code entryEc;
		if (it->is_directory(entryEc) && !entryEc) {
#ifdef _WIN32
			const std::string dirName = pathUtf8(entryPath.filename());
#else
			const std::string dirName = entryPath.filename().string();
#endif
			if (isExcludedDirName(dirName)) {
				it.disable_recursion_pending();
			}
		}
		else if (!entryEc && it->is_regular_file(entryEc) && !entryEc) {
#ifdef _WIN32
			const std::string filename = pathUtf8(entryPath.filename());
			std::string dir = pathUtf8(entryPath.parent_path());
#else
			const std::string filename = entryPath.filename().string();
			std::string dir = entryPath.parent_path().string();
#endif
			std::replace(dir.begin(), dir.end(), '\\', '/');

			if (isGlibcCoreFile(filename)) {
				if (std::find(forbidden.begin(), forbidden.end(), dir) == forbidden.end()) {
					forbidden.push_back(dir);
					logMessage("跳过含 glibc 核心组件的目录: " + dir);
				}
			}

			bool isBinary = false;
#ifdef _WIN32
			auto ext = entryPath.extension().wstring();
			std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
			if (ext == L".dll" || ext == L".exe") {
				isBinary = true;
			}
#else
			// Linux/macOS: 包含 .so 的动态库，或具有可执行权限的文件
			std::string lowerName = filename;
			std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
			if (lowerName.find(".so") != std::string::npos || access(entryPath.c_str(), X_OK) == 0) {
				isBinary = true;
			}
#endif
			if (isBinary
				&& std::find(forbidden.begin(), forbidden.end(), dir) == forbidden.end()
				&& std::find(result.begin(), result.end(), dir) == result.end()) {
				result.push_back(dir);
			}
		}
		it.increment(entryEc);
		if (entryEc) {
			// 单条目失败只中断遍历并留痕，不让异常直接杀死 Launcher（扫描在
			// main 的 try 块之外，此前抛异常即整体无响应退出）
			logError("遍历目录中断: " + root.string() + ", " + entryEc.message());
			break;
		}
	}

	// forbidden 目录可能在同目录其他 .so 已收集之后才被发现，统一剔除
	result.erase(std::remove_if(result.begin(), result.end(),
		[&forbidden](const std::string& dir) {
			return std::find(forbidden.begin(), forbidden.end(), dir) != forbidden.end();
		}), result.end());

	return result;
}

class ScopedEnvironment {
private:
	std::string varName_;
	std::string originalValue_;
	bool wasSet_;

public:
	// 构造函数：设置环境变量
	ScopedEnvironment(const std::string& varName, const std::string& value)
		: varName_(varName), wasSet_(false) {

		// 保存原始值
		const char* original = std::getenv(varName.c_str());
		if (original) {
			originalValue_ = original;
			wasSet_ = true;
		}

		// 设置新值
#ifdef _WIN32
		_putenv_s(varName.c_str(), value.c_str());
#else
		setenv(varName.c_str(), value.c_str(), 1);
#endif
	}

	// 析构函数：自动恢复原始值
	~ScopedEnvironment() {
		if (wasSet_) {
#ifdef _WIN32
			_putenv_s(varName_.c_str(), originalValue_.c_str());
#else
			setenv(varName_.c_str(), originalValue_.c_str(), 1);
#endif
		}
		else {
#ifdef _WIN32
			_putenv_s(varName_.c_str(), "");
#else
			unsetenv(varName_.c_str());
#endif
		}
	}

	// 禁止拷贝
	ScopedEnvironment(const ScopedEnvironment&) = delete;
	ScopedEnvironment& operator=(const ScopedEnvironment&) = delete;
};

#ifdef _WIN32
class WindowsHiddenLauncher {
public:
	static bool launch(const std::string& exePath,
		const std::vector<std::pair<std::string, std::string>>& envVars,
		const std::vector<std::string>& args = {},
		bool wait = false,
		int* outExitCode = nullptr) {

		// 设置环境变量（名称和值均使用 UTF-16，避免中文路径被 ANSI 截断）
		for (const auto& envVar : envVars) {
			if (!SetEnvironmentVariableW(utf8ToWide(envVar.first).c_str(),
				utf8ToWide(envVar.second).c_str())) {
				logError("设置环境变量失败: " + envVar.first);
				return false;
			}
		}

		STARTUPINFOW si = { sizeof(si) };
		PROCESS_INFORMATION pi = {};

		// 注意：子进程为 GUI 程序 (SUBSYSTEM:WINDOWS)，严禁传入 SW_HIDE！
		// Windows + Qt 5.15 下子进程的首个常规顶层窗口（如无许可证时的启动告警弹窗）会调用
		// ShowWindow(hwnd, SW_SHOWDEFAULT)，若 wShowWindow=SW_HIDE 会导致弹窗句柄处于
		// WS_VISIBLE=0 的不可见状态并阻塞在模态事件循环中；CREATE_NO_WINDOW 已负责屏蔽控制台黑框。
		si.dwFlags = STARTF_USESHOWWINDOW;
		si.wShowWindow = SW_SHOWNORMAL;

		// 同时指定 Unicode 程序路径和命令行，中文 exe 不依赖 PATH 查找。
		std::wstring wideExePath = utf8ToWide(exePath);
		std::wstring wideExeDir = std::filesystem::path(wideExePath).parent_path().wstring();
		// 无命令行参数（双击启动）时将子进程工作目录切到主程序所在目录（如 bin/），避免 recent.db 等文件散落包根；
		// 带参数调用时保留当前工作目录，确保命令行传入的相对路径正常解析。
		LPCWSTR launchWorkDir = (args.empty() && !wideExeDir.empty()) ? wideExeDir.c_str() : NULL;
		std::wstring commandLine = L"\"" + wideExePath + L"\"";
		for (const auto& arg : args) {
			commandLine += L" \"";
			std::wstring wideArg = utf8ToWide(arg);
			size_t backslashes = 0;
			for (wchar_t c : wideArg) {
				if (c == L'\\') {
					++backslashes;
					continue;
				}
				if (c == L'\"') {
					commandLine.append(backslashes * 2 + 1, L'\\');
					commandLine += L'\"';
				}
				else {
					commandLine.append(backslashes, L'\\');
					commandLine += c;
				}
				backslashes = 0;
			}
			// 引号前的反斜杠必须翻倍，否则结尾 \ 会吞掉命令行引号。
			commandLine.append(backslashes * 2, L'\\');
			commandLine += L"\"";
		}

		std::vector<wchar_t> cmdLineBuffer(commandLine.begin(), commandLine.end());
		cmdLineBuffer.push_back(L'\0');

		BOOL success = CreateProcessW(
			wideExePath.c_str(),
			cmdLineBuffer.data(),
			NULL,
			NULL,
			FALSE,
			CREATE_NO_WINDOW,
			NULL,
			launchWorkDir,
			&si,
			&pi
		);

		if (success) {
			logMessage("已启动子进程 PID=" + std::to_string(pi.dwProcessId));
			if (wait) {
				WaitForSingleObject(pi.hProcess, INFINITE);
				DWORD exitCode = 0;
				if (GetExitCodeProcess(pi.hProcess, &exitCode)) {
					if (outExitCode) {
						*outExitCode = static_cast<int>(exitCode);
					}
					std::stringstream hexSs;
					hexSs << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << exitCode;
					logMessage("子进程退出码: " + std::to_string(exitCode) + " (" + hexSs.str() + ")");
				}
			} else {
				// 后台静默观察前 3.5 秒：不影响主程序启动页即时显示，但若主程序在启动初期异常退出可记录退出码
				DWORD waitRes = WaitForSingleObject(pi.hProcess, 3500);
				if (waitRes == WAIT_OBJECT_0) {
					DWORD exitCode = 0;
					if (GetExitCodeProcess(pi.hProcess, &exitCode)) {
						std::stringstream hexSs;
						hexSs << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << exitCode;
						logError("目标进程在启动 3.5s 内提前退出，exitCode=" + std::to_string(exitCode) + " (" + hexSs.str() + ")");
					}
				} else {
					logMessage("目标进程运行正常（>3.5s），启动器退出");
				}
			}
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
			return true;
		}
		else
		{
			DWORD errorCode = GetLastError();
			logError("启动失败: " + exePath + "，错误代码: " + std::to_string(errorCode) +
				"，" + lastErrorMessage(errorCode));
		}
		return false;
	}

};
#else
// Linux版本（注意：Linux没有"隐藏控制台"的概念，但可以后台运行）
class LinuxBackgroundLauncher {
public:
	static bool launch(const std::string& exePath,
		const std::vector<std::pair<std::string, std::string>>& envVars,
		const std::vector<std::string>& args = {},
		bool wait = false,
		int* outExitCode = nullptr) {

		// 设置环境变量（在银河麒麟 / 统信 UOS Wayland 会话下默认回退 xcb，保证 bgfx X11 子窗口原生句柄渲染稳定）
		if (!getenv("QT_QPA_PLATFORM")) {
			setenv("QT_QPA_PLATFORM", "xcb", 0);
		}
		for (const auto& envVar : envVars) {
			setenv(envVar.first.c_str(), envVar.second.c_str(), 1);
		}

		logMessage(std::string("尝试启动: ") + exePath);

		// 在Linux中，使用fork和exec在后台运行
		pid_t pid = fork();
		if (pid == 0) {
			// 子进程
			setsid();  // 创建新会话，脱离终端
			if (args.empty()) {
				std::error_code ec;
				const auto exeDir = std::filesystem::path(exePath).parent_path();
				if (!exeDir.empty())
					(void)chdir(exeDir.c_str());
			}

			// 关闭标准输入，保留标准输出/错误以便观察启动错误
			close(STDIN_FILENO);
			//close(STDOUT_FILENO);
			//close(STDERR_FILENO);
			// 构建参数列表
			std::vector<char*> argv;
			argv.push_back(const_cast<char*>(exePath.c_str()));
			for (const auto& arg : args) {
				argv.push_back(const_cast<char*>(arg.c_str()));
			}
			argv.push_back(nullptr);

			// 执行程序
			execv(exePath.c_str(), argv.data());
			logError(std::string("execv 失败: ") + exePath + ", errno=" + std::to_string(errno) + ", " + strerror(errno));
			_exit(127);  // 如果exec失败
		}
		else if (pid > 0) {
			// 父进程
			logMessage(std::string("fork 成功，子进程 PID=") + std::to_string(pid));
			// 需要等待则阻塞
			if (wait) {
				int status = 0;
				waitpid(pid, &status, 0);
				if (outExitCode) {
					*outExitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
				}
			}
			return true;
		}
		logError(std::string("fork 失败, errno=") + std::to_string(errno) + ", " + strerror(errno));
		return false;
	}
};
#endif

// 统一的启动接口
bool launchHidden(const std::string& exePath,
	const std::vector<std::pair<std::string, std::string>>& envVars = {},
	const std::vector<std::string>& args = {},
	bool waitExit = false,
	int* outExitCode = nullptr) {

#ifdef _WIN32
	return WindowsHiddenLauncher::launch(exePath, envVars, args, waitExit, outExitCode);
#else
	return LinuxBackgroundLauncher::launch(exePath, envVars, args, waitExit, outExitCode);
#endif
}

//void launchFunc(std::string execPath, std::string envPath)
//{
//    // 使用RAII类管理环境变量（超出作用域自动恢复）
//    {
//        // 验证环境变量已设置
//
//        std::cout << "first PATH: " << std::string(std::getenv("PATH")) << std::endl;
//
//        ScopedEnvironment tempVar("PATH", envPath);
//
//        std::cout << "second PATH: " << std::string(std::getenv("PATH")) << std::endl;
//
//        // 启动目标程序
//        std::filesystem::path targetExe = execPath;
//
//        if (std::filesystem::exists(targetExe)) {
//            std::cout << "启动程序: " << targetExe.string() << std::endl;
//
//            // 使用system执行（简单跨平台）
//            int result = std::system(targetExe.string().c_str());
//
//            if (result != 0) {
//                std::cerr << "程序返回错误码: " << result << std::endl;
//            }
//        }
//        std::cout << "环境变量已自动恢复" << std::endl;
// 
//    } // 环境变量在这里自动恢复
//}


struct TypeValue
{
	std::string type;
	std::vector<std::string> rpath; //相对路径
	std::vector<std::string> apath; //绝对路径

	// 嵌套对象反序列化
	bool deserializeAddress(const Value& json) {
		if (!json.IsObject()) return false;

		bool success = true;
		if (json.HasMember("type") && json["type"].IsString()) {
			this->type = json["type"].GetString();
		}
		if (json.HasMember("rpath") && json["rpath"].IsArray()) {
			this->rpath = processStringArray(json["rpath"]);
		}
		if (json.HasMember("apath") && json["apath"].IsArray()) {
			this->apath = processStringArray(json["apath"]);
		}
		return success;
	}
};


// Windows 路径必须以宽字符构造；Linux 继续使用 UTF-8 窄字符。
static std::filesystem::path pathFromUtf8(const std::string& path) {
#ifdef _WIN32
	return nativePath(path);
#else
	return std::filesystem::path(path);
#endif
}

static std::string pathToUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
	return pathUtf8(path);
#else
	return path.string();
#endif
}

static bool pathExists(const std::string& path) {
	std::error_code ec;
	return std::filesystem::exists(pathFromUtf8(path), ec);
}

// 清理历史发行版误随包分发的 CGM 开发材料（头文件、导入库与配套工具）：
// 旧版安装包把 conan cgminterop 整树带出，下列目录是纯编译期产物，运行时
// 无任何引用（已实测几何建模与 InterOp CAD 导入导出均不依赖）：
//   tools/cgminterop/include          1700+ SDK 头文件（含明文 SPATIAL_LICENSE）
//   tools/cgminterop/win_b64/code/lib 24 个导入库
//   tools/cgminterop/win_b64/tools    3DScript 工具目录
// 老安装升到新版后残留这些目录，等于继续对外提供"拿 key + SDK 开发"的
// 完整材料。每次启动都查找这三个目录，存在即删除（幂等，不存在即跳过）；
// 删除失败静默跳过、不阻断启动也不记日志（下次启动会再试）。
static void removeLegacyCgmDevKit(const std::filesystem::path& installRoot) {
	const std::vector<std::filesystem::path> legacyDirs = {
		installRoot / "tools" / "cgminterop" / "include",
		installRoot / "tools" / "cgminterop" / "win_b64" / "tools",
		installRoot / "tools" / "cgminterop" / "win_b64" / "code" / "lib",
	};
	for (const auto& dir : legacyDirs) {
		std::error_code ec;
		if (!std::filesystem::exists(dir, ec) || ec) {
			continue;
		}
		std::filesystem::remove_all(dir, ec);
	}
}

static std::string currentEnvironmentUtf8(const std::string& name) {
#ifdef _WIN32
	DWORD length = GetEnvironmentVariableW(utf8ToWide(name).c_str(), NULL, 0);
	if (length == 0) {
		return std::string();
	}
	std::vector<wchar_t> value(length);
	DWORD written = GetEnvironmentVariableW(utf8ToWide(name).c_str(),
		value.data(), length);
	return written ? wideToUtf8(std::wstring(value.data(), written)) : std::string();
#else
	const char* value = std::getenv(name.c_str());
	return value ? std::string(value) : std::string();
#endif
}

#ifdef _WIN32
// 自动剥离从聊天软件/浏览器下载解压时附带的 NTFS ":Zone.Identifier" 外网标记（MotW），
// 避免未签名 DLL 在 Windows 11 智能应用控制下触发 0xc0e90002 拦截弹窗。
static void unblockZoneIdentifiers(const std::filesystem::path& installRoot) {
	std::error_code ec;
	if (!std::filesystem::exists(installRoot, ec) || !std::filesystem::is_directory(installRoot, ec)) {
		return;
	}
	for (const char* subName : { "bin", "Application", "tools" }) {
		const std::filesystem::path subRoot = installRoot / subName;
		if (!std::filesystem::exists(subRoot, ec) || !std::filesystem::is_directory(subRoot, ec)) {
			continue;
		}
		std::filesystem::recursive_directory_iterator it(
			subRoot, std::filesystem::directory_options::skip_permission_denied, ec);
		if (ec) {
			continue;
		}
		std::filesystem::recursive_directory_iterator end;
		while (it != end) {
			std::error_code itemEc;
			if (it->is_regular_file(itemEc) && !itemEc) {
				std::wstring ext = it->path().extension().wstring();
				std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
				if (ext == L".dll" || ext == L".exe" || ext == L".pyd") {
					const std::wstring ads = it->path().wstring() + L":Zone.Identifier";
					DeleteFileW(ads.c_str());
				}
			}
			it.increment(itemEc);
			if (itemEc) {
				break;
			}
		}
	}
}

static void notifyFatalIfInteractive(const std::wstring& message, bool hasCliArgs) {
	if (hasCliArgs) {
		return;
	}
	wchar_t silentBuf[8] = {};
	if (GetEnvironmentVariableW(L"MXMOTION_SILENT_UI", silentBuf, 8) > 0) {
		return;
	}
	MessageBoxW(NULL, message.c_str(), L"MxSim.Motion 启动器", MB_OK | MB_ICONERROR);
}
#endif

static void ensureRuntimeDirectories(const std::filesystem::path& installRoot) {
	std::error_code ec;
	if (!std::filesystem::exists(installRoot, ec) || !std::filesystem::is_directory(installRoot, ec)) {
		return;
	}
	for (const char* dirName : { "LogFiles", "ConfigFiles", "Setting", "WorkingDir" }) {
		std::error_code mkdirEc;
		std::filesystem::create_directories(installRoot / dirName, mkdirEc);
	}
}

int main(int argc, char* argv[]) {
	std::string currentDir = getExecutablePathWithForwardSlash();
	if (!currentDir.empty()) {
		const std::filesystem::path rootPath = pathFromUtf8(currentDir);
		ensureRuntimeDirectories(rootPath);
		const std::filesystem::path logPath = rootPath / "LogFiles" / "launcher.log";
		g_logFile.open(logPath, std::ios::out | std::ios::trunc);
	}
	logMessage("启动器开始运行");
	logMessage("当前目录: " + currentDir);

	currentDir += "/";

#ifdef _WIN32
	unblockZoneIdentifiers(pathFromUtf8(currentDir));
#endif

	// 安装路径含非 ASCII 字符（如中文目录）时，建立 ASCII 访问别名并改以
	// 该别名为基址（见 mapInstallRootToAsciiPath 注释）：exe 路径、PATH、
	// CGM DLL 装载路径全部变为 ASCII，规避 CGM license guard 的路径检查。
	// 别名建立失败按原路径继续，由主程序启动时的自检提示兜底。
	bool installPathRemapped = false;
#ifdef _WIN32
	// 原始（可能含中文）安装根与本次 subst 盘符：走 subst 兜底时经环境变量
	// 传给目标程序，供其退出时校验关闭映射（junction 路径两值保持为空）
	std::string originalInstallRoot;
	std::string substAliasDrive;
	const bool installPathIsAscii = std::all_of(
		currentDir.begin(), currentDir.end(),
		[](unsigned char ch) { return ch < 0x80; });
	if (!installPathIsAscii) {
		originalInstallRoot = currentDir;
		bool usedSubstDrive = false;
		const std::string asciiRoot = mapInstallRootToAsciiPath(currentDir, &usedSubstDrive);
		if (!asciiRoot.empty()) {
			logMessage("安装路径含非 ASCII 字符，已建立 ASCII 别名 " + asciiRoot + " -> " + currentDir);
			// 目标进程经 lpCurrentDirectory=NULL 继承本进程工作目录；
			// 切到别名根，使其拿到 ASCII 工作目录。
			SetCurrentDirectoryW(utf8ToWide(asciiRoot).c_str());
			currentDir = asciiRoot;
			installPathRemapped = true;
			if (usedSubstDrive) {
				substAliasDrive = asciiRoot.substr(0, 2);  // "X:"
			}
		}
		else {
			logError("安装路径含非 ASCII 字符且 ASCII 别名建立失败，按原路径继续运行");
		}
	}
#endif

	// 清理历史版本残留的 CGM 开发材料（见 removeLegacyCgmDevKit 注释）。
	// 经 ASCII 别名删除与经原路径删除效果相同（同一目标）；必须在
	// collectDirsWithBinaries 扫描 tools/ 之前执行，使本次 PATH 也不再
	// 收纳被清理目录里的 .lib 等无关产物。
	removeLegacyCgmDevKit(pathFromUtf8(currentDir));

	// 读取 JSON 文件（若构建目录或解压目录缺失 Config/launcher.config 但同级存在 bin/MxMotion.exe 或 bin/MxMotion，自动自愈补建标准配置）
	std::string configPath = currentDir + "Config/launcher.config";
	const bool hasWinBin = pathExists(currentDir + "bin/MxMotion.exe");
	const bool hasLinuxBin = pathExists(currentDir + "bin/MxMotion");
	if (!pathExists(configPath) && (hasWinBin || hasLinuxBin)) {
		const char* relExe = hasWinBin ? "./bin/MxMotion.exe" : "./bin/MxMotion";
		std::error_code mkdirEc;
		std::filesystem::create_directories(pathFromUtf8(currentDir) / "Config", mkdirEc);
		std::ofstream autoCfg(pathFromUtf8(configPath), std::ios::out | std::ios::trunc);
		if (autoCfg.is_open()) {
			autoCfg << "{\n"
			        << "  \"PATH\": {\n"
			        << "    \"type\": \"env\",\n"
			        << "    \"rpath\": [\n"
			        << "      \"./bin\"\n"
			        << "    ],\n"
			        << "    \"apath\": []\n"
			        << "  },\n"
			        << "  \"MXR_FILE_PATH\": {\n"
			        << "    \"type\": \"env\",\n"
			        << "    \"rpath\": [\n"
			        << "      \"./bin\"\n"
			        << "    ]\n"
			        << "  },\n"
			        << "  \"THIRD_PARTY_DIR\": {\n"
			        << "    \"type\": \"env\",\n"
			        << "    \"rpath\": [\n"
			        << "      \"tools\"\n"
			        << "    ]\n"
			        << "  },\n"
			        << "  \"exePath\": {\n"
			        << "    \"type\": \"exe\",\n"
			        << "    \"rpath\": [\n"
			        << "      \"" << relExe << "\"\n"
			        << "    ]\n"
			        << "  }\n"
			        << "}\n";
			autoCfg.close();
			logMessage(std::string("未检测到 Config/launcher.config，已针对 ") + relExe + " 自动补建标准启动配置");
		}
	}
	logMessage("读取配置文件: " + configPath);
	Document document = readJSONFile(configPath.c_str());
	if (document.IsNull()) {
		logError("读取配置文件失败: " + configPath);
#ifdef _WIN32
		notifyFatalIfInteractive(L"未找到或无法解析启动配置文件：\n" + utf8ToWide(configPath), argc > 1);
#endif
		return -1;
	}
	logMessage("配置文件读取成功");

	//读取所有的key对象
	std::map<std::string, TypeValue> key_map;
	for (Value::ConstMemberIterator itr = document.MemberBegin();
		itr != document.MemberEnd(); ++itr)
	{
		const char* key = itr->name.GetString();
		TypeValue tv;
		tv.deserializeAddress(itr->value);
		key_map.insert({ key,tv });
	}

	std::vector<std::pair<std::string, std::string>> envVars;
	std::optional<TypeValue> exePathValue;

	// 先查找 THIRD_PARTY_DIR 配置
	std::string thirdPartyDir = "tools"; // 默认值为 tools
	auto thirdPartyIt = key_map.find("THIRD_PARTY_DIR");
	if (thirdPartyIt != key_map.end() && thirdPartyIt->second.type == "env") {
		if (!thirdPartyIt->second.rpath.empty()) {
			std::string thirdPartyPath = thirdPartyIt->second.rpath[0];
			std::replace(thirdPartyPath.begin(), thirdPartyPath.end(), '\\', '/');
			thirdPartyDir = thirdPartyPath;
		}
		else if (!thirdPartyIt->second.apath.empty()) {
			thirdPartyDir = thirdPartyIt->second.apath[0];
		}
	}

	// 预收集第三方库目录下的所有含二进制文件的子目录
	// 注意：重映射路径不能走 weakly_canonical——MSVC 经 GetFinalPathNameByHandle
	// 解析会把盘符映射还原成真实（非 ASCII）路径，PATH/DLL 装载路径随之失效。
	std::filesystem::path thirdPartyRoot = installPathRemapped
		? (pathFromUtf8(currentDir) / pathFromUtf8(thirdPartyDir))
		: std::filesystem::weakly_canonical(
			pathFromUtf8(currentDir) / pathFromUtf8(thirdPartyDir));
	logMessage("第三方库根目录: " + pathToUtf8(thirdPartyRoot));
	std::vector<std::string> thirdPartyBinaryDirs = collectDirsWithBinaries(thirdPartyRoot);
	logMessage("收集到 " + std::to_string(thirdPartyBinaryDirs.size()) + " 个二进制目录");
	for (const auto& dir : thirdPartyBinaryDirs) {
		logMessage("  二进制目录: " + dir);
	}

	// 与 tools 相同：自动搜索 Application（目标 exe 所在目录）下含 exe/dll 的子目录，
	// 运行时自动写入 PATH，替代手工维护的 rpath 清单
	std::vector<std::string> appBinaryDirs;
	{
		std::string appRootStr;
		for (const auto& key_value : key_map) {
			if (key_value.second.type == "exe" && !key_value.second.rpath.empty()) {
				std::filesystem::path exeFull = pathFromUtf8(currentDir) / pathFromUtf8(key_value.second.rpath[0]);
				appRootStr = pathToUtf8(exeFull.parent_path());
				std::replace(appRootStr.begin(), appRootStr.end(), '\\', '/');
				break;
			}
		}
		if (!appRootStr.empty()) {
			// 重映射路径不走 weakly_canonical，理由同 thirdPartyRoot
			std::filesystem::path appRoot = installPathRemapped
				? pathFromUtf8(appRootStr)
				: std::filesystem::weakly_canonical(pathFromUtf8(appRootStr));
			logMessage("Application 根目录: " + pathToUtf8(appRoot));
			appBinaryDirs = collectDirsWithBinaries(appRoot);
			logMessage("Application 自动收集到 " + std::to_string(appBinaryDirs.size()) + " 个二进制目录");
			for (const auto& dir : appBinaryDirs) {
				logMessage("  Application 二进制目录: " + dir);
			}
		}
	}

	for (const auto& key_value : key_map)
	{
		if (key_value.second.type == "exe")
			exePathValue = key_value.second;

		if (key_value.second.type != "env")
			continue;

		// 跳过 THIRD_PARTY_DIR，它不作为普通环境变量设置
		if (key_value.first == "THIRD_PARTY_DIR")
			continue;

		//计算环境变量（已有 PATH 可能含中文目录，Windows 下按 Unicode 读取）
		std::string srcPath = currentEnvironmentUtf8(key_value.first);

		std::string targetPath;

#ifdef _WIN32
		const char* pathSeparator = ";";
#else
		const char* pathSeparator = ":";
#endif

		//相对路径
		for (const auto& path : key_value.second.rpath)
		{
			targetPath += currentDir + path;
			targetPath += pathSeparator;
		}

		// 将第三方库目录下的二进制子目录添加到 PATH 环境变量
		if (key_value.first == "PATH") {
			for (const auto& dir : thirdPartyBinaryDirs) {
				targetPath += dir;
				targetPath += pathSeparator;
			}
			// 将 Application 下自动收集的二进制子目录添加到 PATH
			for (const auto& dir : appBinaryDirs) {
				targetPath += dir;
				targetPath += pathSeparator;
			}
		}

		//绝对路径
		for (const auto& path : key_value.second.apath)
		{
			targetPath += path;
			targetPath += pathSeparator;
		}
		targetPath += srcPath;
		envVars.push_back({ key_value.first, targetPath });
	}

#ifdef _WIN32
	// subst 兜底映射信息传给目标程序：其退出时校验映射目标未变后关闭，
	// 避免会话内残留幽灵盘符（见 mapInstallRootToAsciiPath 注释；junction
	// 主路径为文件系统对象，持久幂等复用，不传不清理）
	if (!substAliasDrive.empty()) {
		envVars.push_back({ "MXSIM_ASCII_ALIAS", substAliasDrive });
		envVars.push_back({ "MXSIM_ALIAS_TARGET", originalInstallRoot });
	}
#endif

#ifndef _WIN32
	// Linux/macOS: 设置 LD_LIBRARY_PATH 以加载第三方动态库和项目内部模块
	std::string ldLibraryPath;

	// 1. 加入目标程序所在目录（Application 根目录），Qt 等库通常放在这里
	if (exePathValue.has_value() && !exePathValue.value().rpath.empty()) {
		std::string exeFullPath = (std::filesystem::path(currentDir) / exePathValue.value().rpath[0]).string();
		std::replace(exeFullPath.begin(), exeFullPath.end(), '\\', '/');
		std::filesystem::path exeDir = std::filesystem::path(exeFullPath).parent_path();
		ldLibraryPath += exeDir.string();
		ldLibraryPath += ":";
	}

	// 2. 把 PATH 配置中的 Application 子目录也加入 LD_LIBRARY_PATH
	auto pathIt = key_map.find("PATH");
	if (pathIt != key_map.end()) {
		for (const auto& path : pathIt->second.rpath) {
			std::string fullPath = (std::filesystem::path(currentDir) / path).string();
			std::replace(fullPath.begin(), fullPath.end(), '\\', '/');
			ldLibraryPath += fullPath;
			ldLibraryPath += ":";
		}
	}

	// 3. 加入 tools 下收集的第三方库目录
	for (const auto& dir : thirdPartyBinaryDirs) {
		ldLibraryPath += dir;
		ldLibraryPath += ":";
	}

	// 4. 加入 Application 下自动收集的二进制子目录
	for (const auto& dir : appBinaryDirs) {
		ldLibraryPath += dir;
		ldLibraryPath += ":";
	}

	// 3. 保留原始 LD_LIBRARY_PATH
	const char* existingLd = std::getenv("LD_LIBRARY_PATH");
	if (existingLd) {
		ldLibraryPath += existingLd;
	}
	envVars.push_back({ "LD_LIBRARY_PATH", ldLibraryPath });
	logMessage("LD_LIBRARY_PATH=" + ldLibraryPath);
#endif

	// 收集命令行参数（排除 argv[0]）
	std::vector<std::string> args;
#ifdef _WIN32
	int wideArgc = 0;
	LPWSTR* wideArgv = CommandLineToArgvW(GetCommandLineW(), &wideArgc);
	if (!wideArgv) {
		logError("无法读取命令行参数");
		return 1;
	}
	for (int i = 1; i < wideArgc; ++i) {
		args.emplace_back(wideToUtf8(wideArgv[i]));
	}
	LocalFree(wideArgv);
#else
	for (int i = 1; i < argc; ++i) {
		args.emplace_back(argv[i]);
	}
#endif

	if (exePathValue.has_value() && !exePathValue.value().rpath.empty())
	{
		try {
			std::string exePath = currentDir + exePathValue.value().rpath[0];

#ifndef _WIN32
			// Linux/macOS: 如果配置以 .exe 结尾，尝试去掉 .exe
			if (exePath.size() > 4 && exePath.substr(exePath.size() - 4) == ".exe") {
				std::string exePathWithoutExt = exePath.substr(0, exePath.size() - 4);
				if (pathExists(exePathWithoutExt)) {
					exePath = exePathWithoutExt;
				}
			}
#endif
			logMessage("目标程序路径: " + exePath);
			if (!pathExists(exePath)) {
				logError("目标程序不存在: " + exePath);
#ifdef _WIN32
				notifyFatalIfInteractive(L"未找到主程序文件：\n" + utf8ToWide(exePath), argc > 1);
#endif
				return 1;
			}

			logMessage("环境变量数量: " + std::to_string(envVars.size()));
			for (const auto& envVar : envVars) {
				logMessage("  " + envVar.first + "=" + envVar.second);
			}

			int childExitCode = 0;
			bool launched = launchHidden(exePath, envVars, args, argc > 1, &childExitCode);
			if (!launched) {
				logError("启动目标程序失败: " + exePath);
#ifdef _WIN32
				notifyFatalIfInteractive(L"启动主程序失败：\n" + utf8ToWide(exePath), argc > 1);
#endif
				return 1;
			}
			logMessage("启动目标程序成功: " + exePath);
			if (argc > 1 && childExitCode != 0) {
				logMessage("透传子进程非零退出码: " + std::to_string(childExitCode));
				return childExitCode;
			}
		}
		catch (const std::exception& e) {
			logError(std::string("发生异常: ") + e.what());
			return 1;
		}
	}
	else {
		logError("未找到有效的 exe 配置或 rpath 为空");
		return 1;
	}

	logMessage("启动器退出");
	return 0;
}
