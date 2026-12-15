# ==============================================================================
# PatchBgfxWin7Compat.cmake — Idempotent Windows 7 SP1 compatibility guards for
# cloned .local/bgfx_sdk (bx + bgfx Direct3D 11 + DXGI 1.0/1.1 + WARP fallback)
# ==============================================================================

function(mx_ensure_bgfx_win7_compat BX_ROOT BGFX_ROOT)
    set(_os_cpp "${BX_ROOT}/src/os.cpp")
    if(EXISTS "${_os_cpp}")
        file(READ "${_os_cpp}" _os_txt)
        string(FIND "${_os_txt}" "ERROR_INVALID_PARAMETER == ::GetLastError()" _has_dlopen_guard)
        if(_has_dlopen_guard EQUAL -1)
            string(REPLACE
                "HMODULE handle = ::LoadLibraryExW(filePath, NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);"
                "HMODULE handle = ::LoadLibraryExW(filePath, NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);\n\t\tif (NULL == handle && ERROR_INVALID_PARAMETER == ::GetLastError() )\n\t\t{\n\t\t\thandle = ::LoadLibraryW(filePath);\n\t\t}"
                _os_txt "${_os_txt}")
            file(WRITE "${_os_cpp}" "${_os_txt}")
            message(STATUS "[Win7Compat] Patched bx/src/os.cpp LoadLibraryW fallback for Win7 SP1 RTM")
        endif()
    endif()

    set(_dxgi_cpp "${BGFX_ROOT}/src/dxgi.cpp")
    if(EXISTS "${_dxgi_cpp}")
        file(READ "${_dxgi_cpp}" _dxgi_txt)
        string(FIND "${_dxgi_txt}" "legacyScd" _has_dxgi11_guard)
        if(_has_dxgi11_guard EQUAL -1)
            message(WARNING "[Win7Compat] bgfx/src/dxgi.cpp missing Win7 DXGI 1.1 CreateSwapChain fallback; re-apply Win7 patch!")
        endif()
    endif()

    set(_d3d11_cpp "${BGFX_ROOT}/src/renderer_d3d11.cpp")
    if(EXISTS "${_d3d11_cpp}")
        file(READ "${_d3d11_cpp}" _d3d11_txt)
        string(FIND "${_d3d11_txt}" "reqAdapter" _has_warp_guard)
        if(_has_warp_guard EQUAL -1)
            message(WARNING "[Win7Compat] bgfx/src/renderer_d3d11.cpp missing Win7 WARP & Flip->Discard fallback; re-apply Win7 patch!")
        endif()
    endif()
endfunction()
