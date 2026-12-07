#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

extern "C" void WINAPI QueryWin7StackLimitsFallback(PULONG_PTR lowLimit, PULONG_PTR highLimit)
{
    // Windows x64 TEB layout (NT 5.2 through NT 10.0, including Windows 7 SP1 x64):
    //   gs:[0x08]   = NT_TIB.StackBase        (high address / top of stack)
    //   gs:[0x1478] = TEB.DeallocationStack   (low address / base of reserved stack allocation)
    // VirtualQuery on a stack address returns AllocationBase == TEB.DeallocationStack.
    if (highLimit)
    {
        *highLimit = static_cast<ULONG_PTR>(__readgsqword(0x08));
    }
    if (lowLimit)
    {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(&mbi, &mbi, sizeof(mbi)) != 0 && mbi.AllocationBase != nullptr)
        {
            *lowLimit = reinterpret_cast<ULONG_PTR>(mbi.AllocationBase);
        }
        else
        {
            *lowLimit = static_cast<ULONG_PTR>(__readgsqword(0x1478));
        }
    }
}

extern "C" void WINAPI Impl_GetCurrentThreadStackLimits(PULONG_PTR lowLimit, PULONG_PTR highLimit)
{
    using Fn = void(WINAPI*)(PULONG_PTR, PULONG_PTR);
    static Fn s_native = nullptr;
    static volatile LONG s_init = 0;
    if (InterlockedCompareExchange(&s_init, 0, 0) == 0)
    {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        Fn fn = hK32 ? reinterpret_cast<Fn>(GetProcAddress(hK32, "GetCurrentThreadStackLimits")) : nullptr;
        s_native = fn;
        InterlockedExchange(&s_init, 1);
    }
    if (s_native)
    {
        s_native(lowLimit, highLimit);
        return;
    }
    QueryWin7StackLimitsFallback(lowLimit, highLimit);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
