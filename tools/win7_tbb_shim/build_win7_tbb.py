import ctypes
import os
import shutil
import struct
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parent.parent


def resolve_orig_tbb() -> Path:
    candidates: list[Path] = []
    if os.environ.get("MX_TBB_ROOT"):
        candidates.append(Path(os.environ["MX_TBB_ROOT"]) / "bin" / "tbb12.dll")
    if os.environ.get("MX_THIRDPARTY_ROOT"):
        candidates.append(Path(os.environ["MX_THIRDPARTY_ROOT"]) / "oneTBB" / "bin" / "tbb12.dll")
    candidates.extend([
        REPO_ROOT / ".local" / "sdk" / "oneTBB" / "bin" / "tbb12.dll",
        REPO_ROOT / "third_party" / "sdk" / "oneTBB" / "bin" / "tbb12.dll",
    ])
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError("未找到原始 oneTBB tbb12.dll；请先解压便携 SDK 至 .local/sdk 或设置 MX_TBB_ROOT。")


def find_vcvars64() -> Path | None:
    if os.environ.get("MX_VCVARS64"):
        p = Path(os.environ["MX_VCVARS64"])
        if p.exists():
            return p
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.exists():
        out = subprocess.check_output(
            [str(vswhere), "-all", "-products", "*", "-property", "installationPath"],
            text=True,
        )
        for line in out.splitlines():
            cand = Path(line.strip()) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
            if cand.exists():
                return cand
    for ed in ("Enterprise", "Professional", "Community", "BuildTools"):
        for yr in ("2022", "2019"):
            cand = Path(fr"C:\Program Files\Microsoft Visual Studio\{yr}\{ed}\VC\Auxiliary\Build\vcvars64.bat")
            if cand.exists():
                return cand
    return None


ORIG_TBB = resolve_orig_tbb()
OUT_DIR = HERE / "out"
OUT_DIR.mkdir(parents=True, exist_ok=True)


def parse_pe_k32_imports(buf: bytes):
    pe_off = struct.unpack_from("<I", buf, 0x3C)[0]
    _, nsec = struct.unpack_from("<HH", buf, pe_off + 4)
    opt_size = struct.unpack_from("<H", buf, pe_off + 20)[0]
    opt_off = pe_off + 24
    imp_rva, _ = struct.unpack_from("<II", buf, opt_off + 112 + 8)
    sec_off = opt_off + opt_size
    sections = [struct.unpack_from("<IIII", buf, sec_off + s * 40 + 8) for s in range(nsec)]

    def rva_to_off(rva):
        for vsize, va, raw_size, raw_ptr in sections:
            if va <= rva < va + max(vsize, raw_size):
                off = raw_ptr + (rva - va)
                if off < raw_ptr + raw_size:
                    return off
        return None

    def read_cstr(off):
        e = buf.find(b"\x00", off)
        return buf[off:e].decode("ascii")

    pos = rva_to_off(imp_rva)
    while pos is not None and pos + 20 <= len(buf):
        ilt, _, _, nrva, iat = struct.unpack_from("<IIIII", buf, pos)
        if ilt == 0 and nrva == 0 and iat == 0:
            break
        pos += 20
        noff = rva_to_off(nrva)
        dname = read_cstr(noff)
        if dname.lower() == "kernel32.dll":
            fns = []
            tpos = rva_to_off(ilt if ilt else iat)
            while tpos is not None and tpos + 8 <= len(buf):
                v = struct.unpack_from("<Q", buf, tpos)[0]
                if v == 0:
                    break
                tpos += 8
                assert not (v & (1 << 63)), "Unexpected ordinal import in tbb12.dll"
                ho = rva_to_off(v & 0x7FFFFFFF)
                fns.append(read_cstr(ho + 2))
            return pe_off, opt_off, noff, fns
    raise RuntimeError("KERNEL32.dll import descriptor not found in tbb12.dll")


def main():
    orig_bytes = ORIG_TBB.read_bytes()
    pe_off, opt_off, name_off, k32_fns = parse_pe_k32_imports(orig_bytes)
    print(f"Found {len(k32_fns)} KERNEL32 imports in original tbb12.dll (name offset 0x{name_off:x})")
    assert "GetCurrentThreadStackLimits" in k32_fns

    # 1. Generate tbb_k32.def
    def_lines = ["LIBRARY tbb_k32", "EXPORTS"]
    for fn in sorted(k32_fns):
        if fn == "GetCurrentThreadStackLimits":
            def_lines.append("    GetCurrentThreadStackLimits = Impl_GetCurrentThreadStackLimits")
        else:
            def_lines.append(f"    {fn} = KERNEL32.{fn}")
    def_lines.append("    QueryWin7StackLimitsFallback")
    def_path = HERE / "tbb_k32.def"
    def_path.write_text("\n".join(def_lines) + "\n", encoding="ascii")

    # 2. Compile tbb_k32.dll with MSVC (pure Win32, zero CRT dependencies via /NODEFAULTLIB + kernel32.lib)
    cpp_path = HERE / "tbb_k32.cpp"
    dll_out = OUT_DIR / "tbb_k32.dll"
    obj_out = OUT_DIR / "tbb_k32.obj"
    if shutil.which("cl") and shutil.which("link"):
        subprocess.run(["cl", "/nologo", "/O2", "/GS-", "/Zl", "/c", str(cpp_path), f"/Fo{obj_out}"], check=True)
        subprocess.run(
            ["link", "/nologo", "/DLL", "/NODEFAULTLIB", "/ENTRY:DllMain", "/SUBSYSTEM:WINDOWS,6.00",
             f"/DEF:{def_path}", str(obj_out), "kernel32.lib", f"/OUT:{dll_out}"],
            check=True,
        )
    else:
        vcvars = find_vcvars64()
        if vcvars is None:
            raise FileNotFoundError("未找到 cl.exe 或 vcvars64.bat；请在 VS 2022 开发环境运行或设置 MX_VCVARS64。")
        bat_out = OUT_DIR / "build_shim.cmd"
        bat_out.write_text(
            f'@echo off\r\n'
            f'call "{vcvars}" >nul || exit /b 1\r\n'
            f'cl /nologo /O2 /GS- /Zl /c "{cpp_path}" /Fo"{obj_out}" || exit /b 1\r\n'
            f'link /nologo /DLL /NODEFAULTLIB /ENTRY:DllMain /SUBSYSTEM:WINDOWS,6.00 '
            f'/DEF:"{def_path}" "{obj_out}" kernel32.lib /OUT:"{dll_out}" || exit /b 1\r\n',
            encoding="utf-8",
        )
        subprocess.run(["cmd.exe", "/c", str(bat_out)], check=True)
    print(f"Built {dll_out} ({dll_out.stat().st_size} bytes)")

    # 3. Patch tbb12.dll: redirect KERNEL32.dll -> tbb_k32.dll, clear Authenticode cert dir, recalculate PE checksum
    patched = bytearray(orig_bytes)
    assert patched[name_off : name_off + 13] == b"KERNEL32.dll\x00"
    patched[name_off : name_off + 13] = b"tbb_k32.dll\x00\x00"

    # Security directory is DataDirectory[4] at opt_off + 112 + 4*8 (file offset, size)
    sec_dir_pos = opt_off + 112 + 4 * 8
    cert_off, cert_size = struct.unpack_from("<II", patched, sec_dir_pos)
    if cert_off > 0 and cert_size > 0:
        if cert_off + cert_size == len(patched):
            del patched[cert_off:]
        struct.pack_into("<II", patched, sec_dir_pos, 0, 0)

    # Recalculate PE OptionalHeader.CheckSum (at opt_off + 64)
    old_sum = ctypes.c_ulong(0)
    new_sum = ctypes.c_ulong(0)
    buf_arr = (ctypes.c_ubyte * len(patched)).from_buffer(patched)
    res = ctypes.windll.imagehlp.CheckSumMappedFile(
        ctypes.byref(buf_arr), len(patched), ctypes.byref(old_sum), ctypes.byref(new_sum)
    )
    assert res != 0, "CheckSumMappedFile failed"
    struct.pack_into("<I", patched, opt_off + 64, new_sum.value)

    tbb_out = OUT_DIR / "tbb12.dll"
    tbb_out.write_bytes(bytes(patched))
    print(f"Patched {tbb_out} ({tbb_out.stat().st_size} bytes, checksum=0x{new_sum.value:08x})")

    # 4. Self-test: compare QueryWin7StackLimitsFallback against native KERNEL32!GetCurrentThreadStackLimits
    shim = ctypes.WinDLL(str(dll_out))
    k32 = ctypes.WinDLL("kernel32.dll")
    low_native, high_native = ctypes.c_size_t(0), ctypes.c_size_t(0)
    low_win7, high_win7 = ctypes.c_size_t(0), ctypes.c_size_t(0)
    k32.GetCurrentThreadStackLimits(ctypes.byref(low_native), ctypes.byref(high_native))
    shim.QueryWin7StackLimitsFallback(ctypes.byref(low_win7), ctypes.byref(high_win7))
    print(f"Native StackLimits: low=0x{low_native.value:016x}, high=0x{high_native.value:016x}")
    print(f"Win7   StackLimits: low=0x{low_win7.value:016x}, high=0x{high_win7.value:016x}")
    assert low_native.value == low_win7.value and high_native.value == high_win7.value, "StackLimits mismatch!"
    print("EXACT BYTE-FOR-BYTE MATCH on StackLimits!")


if __name__ == "__main__":
    main()
