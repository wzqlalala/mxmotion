#pragma once

#include <QString>

namespace MxUi
{
    class MxMainWindow;
}

namespace MxTests
{
    // XiaoMai v2 Phase A~D 全栈自动化验收套件：
    // 1. 本地 127.0.0.1 MCP Server 发现文件、401 鉴权、34 工具列表与调用；
    // 2. 分层多步 Undo 栈（20 轻 / 5 重）内存控制与零残留回滚；
    // 3. 云端脱敏双向映射与语义特征查询 (coaxial_holes / mating_planes)；
    // 4. Gate A~D 四道确定性体检 100% 埋雷拦截、一键修复与求解故障诊断树；
    // 5. SOP 阶段动态工具裁剪、L0/L1/L2 风险分级、3D 提案高亮、脚本抽屉导出与三主题截图回归；
    // 6. BM-01 ~ BM-05 标杆机构闭环验收。
    int runXiaoMaiV2SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath);
} // namespace MxTests
