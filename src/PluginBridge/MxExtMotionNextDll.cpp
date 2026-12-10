#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// 外部动态扩展插件桥接库 (MxExt_MotionNext.dll)
// 由宿主启动期通过 MechCommon::loadWorkbenchExtensions() 自动扫描加载并调用 mxRegisterWorkbenchExtension()，
// 通过主程序导出的 C-ABI 宿主回调完成零重复静态单例握手注册。
extern "C" __declspec(dllexport) void mxRegisterWorkbenchExtension()
{
#ifdef _WIN32
    using HostNotifyFn = void (*)(const char* pluginId, const char* version);
    if (HMODULE hostExe = ::GetModuleHandleW(nullptr))
    {
        if (auto notifyFn = reinterpret_cast<HostNotifyFn>(
                ::GetProcAddress(hostExe, "mxHostNotifyDynamicExtensionLoaded")))
        {
            notifyFn("MxExt_MotionNext", "2.0.0-occ-bgfx");
        }
    }
#endif
}
