#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include <QString>

class QWidget;

namespace MxMotionExt
{
    /**
     * @brief 定位随软件分发的 JSON 模板与 Schema 源目录
     * @details 按发行包（<appDir>/../docs/examples/json_templates）与开发仓库路径顺序查找。
     */
    MX_EXT_MOTION_EXPORT QString locateBundledJsonTemplatesDir();

    /**
     * @brief 交互式导出完整运动数据 JSON 模板套组、JSON Schema 与离线校验脚本到用户指定目录
     * @param parent 父窗口（为空时自动查找主窗口）
     * @param targetDir 若非空则静默导出到该目录（供自动化测试调用），否则弹出目录选择对话框
     * @return 成功导出的文件数量；取消或失败返回 0
     */
    MX_EXT_MOTION_EXPORT int exportMotionJsonTemplatesInteractive(QWidget* parent = nullptr,
                                                                  const QString& targetDir = {});
}
