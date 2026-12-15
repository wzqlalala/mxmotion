#pragma once

#include <cstdint>

namespace MxUi
{
    class MxMainWindow;

    // =========================================================================
    // 独立工程材料管理与标准材料库面板模块（解耦自 MxMainWindow）
    // 支持：工程材料新建 / 编辑 / 复制 / 删除 / 标准材料库检索载入 / JSON 材料库导入导出 / 三维部件批量拾取指派
    // =========================================================================
    void openMaterialManagerPanel(MxMainWindow* hostWindow, uint32_t focusMaterialId = 0);
    uint32_t openStandardMaterialLibraryDialog(MxMainWindow* hostWindow);
} // namespace MxUi
