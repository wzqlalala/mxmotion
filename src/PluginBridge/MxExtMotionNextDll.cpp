#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define MX_PLUGIN_API __declspec(dllexport)
#else
#include <dlfcn.h>
#define MX_PLUGIN_API __attribute__((visibility("default")))
#endif

// 外部动态扩展插件桥接库 (Windows: MxExt_MotionNext.dll / 国产 Linux: libMxExt_MotionNext.so)
// 由宿主启动期通过 MechCommon::loadWorkbenchExtensions() 自动扫描加载并调用 mxRegisterWorkbenchExtension()，
// 通过主程序导出的 C-ABI 宿主回调完成零重复静态单例握手注册。
extern "C" MX_PLUGIN_API void mxRegisterWorkbenchExtension()
{
    using HostNotifyFn = void (*)(const char* pluginId, const char* version);
#ifdef _WIN32
    if (HMODULE hostExe = ::GetModuleHandleW(nullptr))
    {
        if (auto notifyFn = reinterpret_cast<HostNotifyFn>(
                ::GetProcAddress(hostExe, "mxHostNotifyDynamicExtensionLoaded")))
        {
            notifyFn("MxExt_MotionNext", "2.0.0-occ-bgfx");
        }
    }
#else
    if (void* sym = ::dlsym(RTLD_DEFAULT, "mxHostNotifyDynamicExtensionLoaded"))
    {
        auto notifyFn = reinterpret_cast<HostNotifyFn>(sym);
        notifyFn("MxExt_MotionNext", "2.0.0-occ-bgfx");
    }
#endif
}
