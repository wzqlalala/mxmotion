"""
Builds a zero-CRT Windows 7/10/11 OpenGL 3.3 hybrid router DLL (opengl32.dll).

Why this exists:
- MxRenderLib.dll and osg*.dll statically import OPENGL32.dll, while Qt5 loads either
  OPENGL32.dll (QT_OPENGL=desktop) or opengl32sw.dll (QT_OPENGL=software).
- On Windows 7 (or VMs / RDP / older GPUs) where System32\\opengl32.dll only provides
  Microsoft "GDI Generic" OpenGL 1.1 or lacks OpenGL 3.3 CoreProfile, Qt's software
  fallback loads opengl32sw.dll (Mesa 12.0 llvmpipe OpenGL 3.3 CoreProfile), leaving
  OSG's OPENGL32.dll imports without a current WGL context unless OPENGL32.dll routes
  to the same opengl32sw.dll instance.
- In addition, opengl32sw.dll (and some older Win7 GPU drivers) returns 0 matching
  pixel formats when WGL_SAMPLES_ARB=4 (4x MSAA) is requested via wglChoosePixelFormatARB.
  This router wraps wglChoosePixelFormatARB to automatically retry with samples=0
  whenever a multisampled query yields 0 formats.
- On machines with native hardware OpenGL 3.3+, all 368 exports jump directly to
  System32\\opengl32.dll via a single indirect JMP with zero CRT dependency.
"""
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SYS_GL = r"C:\Windows\System32\opengl32.dll"


def find_vcvars64():
    if os.environ.get("MX_VCVARS64") and os.path.exists(os.environ["MX_VCVARS64"]):
        return os.environ["MX_VCVARS64"]
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if os.path.exists(vswhere):
        out = subprocess.check_output([vswhere, "-all", "-products", "*", "-property", "installationPath"], text=True)
        for line in out.splitlines():
            cand = os.path.join(line.strip(), "VC", "Auxiliary", "Build", "vcvars64.bat")
            if os.path.exists(cand):
                return cand
    for ed in ("Enterprise", "Professional", "Community", "BuildTools"):
        for yr in ("2022", "2019"):
            cand = fr"C:\Program Files\Microsoft Visual Studio\{yr}\{ed}\VC\Auxiliary\Build\vcvars64.bat"
            if os.path.exists(cand):
                return cand
    return None


def parse_exports(pe_path):
    data = open(pe_path, "rb").read()
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    num_sec = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    opt_off = pe_off + 24
    dd_off = opt_off + 112
    exp_rva, _ = struct.unpack_from("<II", data, dd_off)
    sec_off = opt_off + opt_size
    sections = [struct.unpack_from("<IIII", data, sec_off + i * 40 + 8) for i in range(num_sec)]

    def rva2off(rva):
        for vs, vr, rs, rp in sections:
            if vr <= rva < vr + max(vs, rs):
                return rp + (rva - vr)
        return None

    off = rva2off(exp_rva)
    _, _, _, _, base_ord, num_funcs, num_names, addr_funcs, addr_names, addr_ords = struct.unpack_from(
        "<IIIIIIIIII", data, off
    )
    foff = rva2off(addr_funcs)
    noff = rva2off(addr_names)
    ooff = rva2off(addr_ords)
    ord_to_name = {}
    for i in range(num_names):
        nrva = struct.unpack_from("<I", data, noff + i * 4)[0]
        ord_idx = struct.unpack_from("<H", data, ooff + i * 2)[0]
        s_off = rva2off(nrva)
        name = data[s_off : data.find(b"\x00", s_off)].decode("latin1")
        ord_to_name[base_ord + ord_idx] = name

    exports = []
    for idx in range(num_funcs):
        frva = struct.unpack_from("<I", data, foff + idx * 4)[0]
        ordinal = base_ord + idx
        name = ord_to_name.get(ordinal)
        assert frva != 0 and name, f"Unexpected unnamed/empty slot at ordinal {ordinal}"
        exports.append((idx, ordinal, name))
    return exports


def generate_sources(exports):
    n = len(exports)
    wgl_gpa_idx = next(idx for idx, _, name in exports if name == "wglGetProcAddress")
    wgl_gcc_idx = next(idx for idx, _, name in exports if name == "wglGetCurrentContext")

    # 1. Generate opengl32_thunks.asm
    asm_lines = [
        "OPTION CASEMAP:NONE",
        "EXTERN g_gl_procs:QWORD",
        "EXTERN EnsureGlRouterInitialized:PROC",
        ".CODE",
        "",
        "GlSlowInitAndDispatch PROC FRAME",
        "    sub rsp, 98h",
        "    .allocstack 98h",
        "    .endprolog",
        "    mov [rsp + 20h], rcx",
        "    mov [rsp + 28h], rdx",
        "    mov [rsp + 30h], r8",
        "    mov [rsp + 38h], r9",
        "    mov [rsp + 40h], rax",
        "    movaps [rsp + 50h], xmm0",
        "    movaps [rsp + 60h], xmm1",
        "    movaps [rsp + 70h], xmm2",
        "    movaps [rsp + 80h], xmm3",
        "    call EnsureGlRouterInitialized",
        "    mov rax, [rsp + 40h]",
        "    movaps xmm0, [rsp + 50h]",
        "    movaps xmm1, [rsp + 60h]",
        "    movaps xmm2, [rsp + 70h]",
        "    movaps xmm3, [rsp + 80h]",
        "    mov rcx, [rsp + 20h]",
        "    mov rdx, [rsp + 28h]",
        "    mov r8,  [rsp + 30h]",
        "    mov r9,  [rsp + 38h]",
        "    add rsp, 98h",
        "    lea r10, g_gl_procs",
        "    mov rax, QWORD PTR [r10 + rax*8]",
        "    jmp rax",
        "GlSlowInitAndDispatch ENDP",
        "",
    ]

    for idx, ordinal, name in exports:
        if name in ("wglGetProcAddress", "wglGetCurrentContext"):
            continue
        asm_lines.extend([
            f"PUBLIC exp_{idx}",
            f"exp_{idx} PROC",
            f"    mov rax, QWORD PTR [g_gl_procs + {idx * 8}]",
            f"    test rax, rax",
            f"    jz slow_{idx}",
            f"    jmp rax",
            f"slow_{idx}:",
            f"    mov eax, {idx}",
            f"    jmp GlSlowInitAndDispatch",
            f"exp_{idx} ENDP",
            "",
        ])
    asm_lines.append("END\n")
    open(os.path.join(HERE, "opengl32_thunks.asm"), "w", encoding="utf-8").write("\n".join(asm_lines))

    # 2. Generate opengl32.def
    def_lines = ["LIBRARY opengl32", "EXPORTS"]
    for idx, ordinal, name in exports:
        if name == "wglGetProcAddress":
            def_lines.append(f"    {name} = WrappedWglGetProcAddress @{ordinal}")
        elif name == "wglGetCurrentContext":
            def_lines.append(f"    {name} = WrappedWglGetCurrentContext @{ordinal}")
        else:
            def_lines.append(f"    {name} = exp_{idx} @{ordinal}")
    open(os.path.join(HERE, "opengl32.def"), "w", encoding="utf-8").write("\n".join(def_lines) + "\n")

    # 3. Generate gl_router.c
    names_init = ",\n".join(f'    "{name}"' for _, _, name in exports)
    c_code = f"""#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define GL_EXPORT_COUNT {n}
#define WGL_GPA_INDEX {wgl_gpa_idx}
#define WGL_GCC_INDEX {wgl_gcc_idx}

static HMODULE g_hSelf = NULL;
static HMODULE g_hSysGl = NULL;
static volatile LONG g_boundToSoftware = 0;
static INIT_ONCE g_initOnce = INIT_ONCE_STATIC_INIT;
FARPROC g_gl_procs[GL_EXPORT_COUNT];

static const char* const kExportNames[GL_EXPORT_COUNT] = {{
{names_init}
}};

static INT_PTR WINAPI DummyZeroStub(void) {{
    return 0;
}}

static int IsSoftwareToken(const wchar_t* s) {{
    if (!s) return 0;
    while (*s == L' ' || *s == L'\\t') ++s;
    return (s[0] == L's' || s[0] == L'S') &&
           (s[1] == L'o' || s[1] == L'O') &&
           (s[2] == L'f' || s[2] == L'F') &&
           (s[3] == L't' || s[3] == L'T');
}}

static int AsciiStrEq(const char* a, const char* b) {{
    if (!a || !b) return 0;
    while (*a && *b) {{
        if (*a != *b) return 0;
        ++a;
        ++b;
    }}
    return *a == 0 && *b == 0;
}}

typedef PROC (WINAPI *PFN_wglGetProcAddress)(LPCSTR);
typedef HGLRC (WINAPI *PFN_wglGetCurrentContext)(void);
typedef BOOL (WINAPI *PFN_wglChoosePixelFormatARB)(
    HDC hdc,
    const int* piAttribIList,
    const FLOAT* pfAttribFList,
    UINT nMaxFormats,
    int* piFormats,
    UINT* nNumFormats);

static PFN_wglGetProcAddress g_realWglGetProcAddress = NULL;
static PFN_wglGetCurrentContext g_realWglGetCurrentContext = NULL;
static PFN_wglChoosePixelFormatARB g_realWglChoosePixelFormatARB = NULL;

static BOOL WINAPI WrappedWglChoosePixelFormatARB(
    HDC hdc,
    const int* piAttribIList,
    const FLOAT* pfAttribFList,
    UINT nMaxFormats,
    int* piFormats,
    UINT* nNumFormats)
{{
    PFN_wglChoosePixelFormatARB fn = g_realWglChoosePixelFormatARB;
    if (!fn) return FALSE;

    UINT num = 0;
    BOOL ok = fn(hdc, piAttribIList, pfAttribFList, nMaxFormats, piFormats, &num);
    if (nNumFormats) *nNumFormats = num;
    if (ok && num > 0) {{
        return ok;
    }}

    /* If multisampling (WGL_SAMPLE_BUFFERS_ARB=0x2041 / WGL_SAMPLES_ARB=0x2042) caused 0 formats,
       strip multisample attributes and retry once so software Mesa / older Win7 GPUs succeed. */
    if (piAttribIList) {{
        int stripped[128];
        int outIdx = 0;
        int hadMsaa = 0;
        for (int i = 0; piAttribIList[i] != 0 && i < 120; i += 2) {{
            int k = piAttribIList[i];
            int v = piAttribIList[i + 1];
            if (k == 0x2041 || k == 0x2042) {{
                if (v > 0) hadMsaa = 1;
                continue;
            }}
            if (outIdx + 2 < 127) {{
                stripped[outIdx++] = k;
                stripped[outIdx++] = v;
            }}
        }}
        stripped[outIdx] = 0;
        if (hadMsaa) {{
            num = 0;
            ok = fn(hdc, stripped, pfAttribFList, nMaxFormats, piFormats, &num);
            if (nNumFormats) *nNumFormats = num;
            return ok;
        }}
    }}
    return ok;
}}

static void BindExportsFromPrimary(HMODULE hPrimary, HMODULE hFallback) {{
    for (int i = 0; i < GL_EXPORT_COUNT; ++i) {{
        FARPROC fn = hPrimary ? GetProcAddress(hPrimary, kExportNames[i]) : NULL;
        if (!fn && hFallback && hPrimary != hFallback) {{
            fn = GetProcAddress(hFallback, kExportNames[i]);
        }}
        if (!fn) {{
            fn = (FARPROC)&DummyZeroStub;
        }}
        g_gl_procs[i] = fn;
    }}
    g_realWglGetProcAddress = (PFN_wglGetProcAddress)g_gl_procs[WGL_GPA_INDEX];
    g_realWglGetCurrentContext = (PFN_wglGetCurrentContext)g_gl_procs[WGL_GCC_INDEX];
}}

static void MaybeSyncSoftwareRebind(void) {{
    if (g_boundToSoftware) return;
    HMODULE hSw = GetModuleHandleW(L"opengl32sw.dll");
    if (!hSw) {{
        wchar_t envBuf[64];
        if (GetEnvironmentVariableW(L"MX_OPENGL_BACKEND", envBuf, 64) > 0 && IsSoftwareToken(envBuf)) {{
            if (g_hSelf) {{
                wchar_t selfPath[MAX_PATH + 32];
                DWORD len = GetModuleFileNameW(g_hSelf, selfPath, MAX_PATH);
                if (len > 0 && len < MAX_PATH) {{
                    int slash = -1;
                    for (DWORD i = 0; i < len; ++i) {{
                        if (selfPath[i] == L'\\\\' || selfPath[i] == L'/') slash = (int)i;
                    }}
                    if (slash >= 0) {{
                        const wchar_t swName[] = L"opengl32sw.dll";
                        int pos = slash + 1;
                        for (int j = 0; ; ++j) {{
                            selfPath[pos + j] = swName[j];
                            if (!swName[j]) break;
                        }}
                        hSw = LoadLibraryW(selfPath);
                    }}
                }}
            }}
        }}
    }}
    if (hSw) {{
        if (InterlockedCompareExchange(&g_boundToSoftware, 1, 0) == 0) {{
            BindExportsFromPrimary(hSw, g_hSysGl);
        }}
    }}
}}

static BOOL CALLBACK InitRouterCallback(PINIT_ONCE InitOnce, PVOID Parameter, PVOID* Context) {{
    (void)InitOnce;
    (void)Parameter;
    (void)Context;

    wchar_t sysPath[MAX_PATH + 32];
    for (int z = 0; z < MAX_PATH + 32; ++z) sysPath[z] = 0;
    UINT sysLen = GetSystemDirectoryW(sysPath, MAX_PATH);
    HMODULE hSysGl = NULL;
    if (sysLen > 0 && sysLen < MAX_PATH) {{
        const wchar_t suffix[] = L"\\\\opengl32.dll";
        int i = 0;
        while (suffix[i]) {{
            sysPath[sysLen + i] = suffix[i];
            ++i;
        }}
        sysPath[sysLen + i] = L'\\0';
        hSysGl = LoadLibraryW(sysPath);
    }}
    g_hSysGl = hSysGl;

    int wantSoftware = 0;
    wchar_t envBuf[64];
    if (GetEnvironmentVariableW(L"MX_OPENGL_BACKEND", envBuf, 64) > 0 && IsSoftwareToken(envBuf)) {{
        wantSoftware = 1;
    }} else if (GetEnvironmentVariableW(L"QT_OPENGL", envBuf, 64) > 0 && IsSoftwareToken(envBuf)) {{
        wantSoftware = 1;
    }} else if (GetModuleHandleW(L"opengl32sw.dll") != NULL) {{
        wantSoftware = 1;
    }}

    HMODULE hPrimary = hSysGl;
    if (wantSoftware) {{
        HMODULE hSw = GetModuleHandleW(L"opengl32sw.dll");
        if (!hSw && g_hSelf) {{
            wchar_t selfPath[MAX_PATH + 32];
            DWORD len = GetModuleFileNameW(g_hSelf, selfPath, MAX_PATH);
            if (len > 0 && len < MAX_PATH) {{
                int slash = -1;
                for (DWORD i = 0; i < len; ++i) {{
                    if (selfPath[i] == L'\\\\' || selfPath[i] == L'/') slash = (int)i;
                }}
                if (slash >= 0) {{
                    const wchar_t swName[] = L"opengl32sw.dll";
                    int pos = slash + 1;
                    for (int j = 0; ; ++j) {{
                        selfPath[pos + j] = swName[j];
                        if (!swName[j]) break;
                    }}
                    hSw = LoadLibraryW(selfPath);
                }}
            }}
        }}
        if (hSw) {{
            hPrimary = hSw;
            g_boundToSoftware = 1;
        }}
    }}

    BindExportsFromPrimary(hPrimary, hSysGl);
    return TRUE;
}}

void EnsureGlRouterInitialized(void) {{
    InitOnceExecuteOnce(&g_initOnce, InitRouterCallback, NULL, NULL);
}}

HGLRC WINAPI WrappedWglGetCurrentContext(void) {{
    EnsureGlRouterInitialized();
    MaybeSyncSoftwareRebind();
    return g_realWglGetCurrentContext ? g_realWglGetCurrentContext() : NULL;
}}

PROC WINAPI WrappedWglGetProcAddress(LPCSTR lpszProc) {{
    EnsureGlRouterInitialized();
    MaybeSyncSoftwareRebind();
    if (!g_realWglGetProcAddress) return NULL;
    PROC p = g_realWglGetProcAddress(lpszProc);
    if (p && AsciiStrEq(lpszProc, "wglChoosePixelFormatARB")) {{
        g_realWglChoosePixelFormatARB = (PFN_wglChoosePixelFormatARB)p;
        return (PROC)&WrappedWglChoosePixelFormatARB;
    }}
    return p;
}}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {{
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {{
        g_hSelf = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
    }}
    return TRUE;
}}
"""
    open(os.path.join(HERE, "gl_router.c"), "w", encoding="utf-8").write(c_code)


def build():
    exports = parse_exports(SYS_GL)
    print(f"Parsed {len(exports)} exports from {SYS_GL}")
    generate_sources(exports)

    if shutil.which("cl") and shutil.which("ml64") and shutil.which("link"):
        res = subprocess.run(
            ["cmd.exe", "/c",
             f'cd /d "{HERE}" && ml64 /nologo /c /Fo"opengl32_thunks.obj" "opengl32_thunks.asm" '
             f'&& cl /nologo /O1 /GS- /Zl /c /Fo"gl_router.obj" "gl_router.c" '
             f'&& link /nologo /DLL /NODEFAULTLIB /ENTRY:DllMain /DEF:"opengl32.def" '
             f'/SUBSYSTEM:WINDOWS,6.00 /OSVERSION:6.00 /OUT:"opengl32.dll" "gl_router.obj" "opengl32_thunks.obj" kernel32.lib'],
            capture_output=True, text=True,
        )
    else:
        vcvars = find_vcvars64()
        if not vcvars:
            raise FileNotFoundError("未找到 cl.exe/ml64.exe 或 vcvars64.bat")
        bat_path = os.path.join(HERE, "_compile.bat")
        open(bat_path, "w", encoding="utf-8").write(
            f'@echo off\n'
            f'call "{vcvars}" >nul || exit /b 1\n'
            f'cd /d "{HERE}" || exit /b 1\n'
            f'ml64 /nologo /c /Fo"opengl32_thunks.obj" "opengl32_thunks.asm" || exit /b 1\n'
            f'cl /nologo /O1 /GS- /Zl /c /Fo"gl_router.obj" "gl_router.c" || exit /b 1\n'
            f'link /nologo /DLL /NODEFAULTLIB /ENTRY:DllMain /DEF:"opengl32.def" '
            f'/SUBSYSTEM:WINDOWS,6.00 /OSVERSION:6.00 '
            f'/OUT:"opengl32.dll" "gl_router.obj" "opengl32_thunks.obj" kernel32.lib || exit /b 1\n'
        )
        res = subprocess.run(["cmd.exe", "/c", bat_path], capture_output=True, text=True)
        if os.path.exists(bat_path):
            os.remove(bat_path)
    print(res.stdout)
    if res.returncode != 0:
        print(res.stderr, file=sys.stderr)
        sys.exit(res.returncode)
    out_dll = os.path.join(HERE, "opengl32.dll")
    print(f"Built {out_dll} ({os.path.getsize(out_dll)} bytes)")


if __name__ == "__main__":
    build()
