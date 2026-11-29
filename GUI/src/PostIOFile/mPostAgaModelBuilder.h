#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// 后处理结果 → Altair Generic ASCII 数据模型 适配器（H3D 导出链）。
// X1 件2 起后处理 db 库族退役：db→AGA 取数链断供坍缩早退（见 .cpp），
// "corpus 到导出器独立桥"另立任务在案；AGA 协议见 AltairResultIO/doc。

#include "miofile_global.h"

#include <QString>
#include <QStringList>

namespace altairresultio
{
    struct AgaModel;    // 完整定义见 AltairResultIO/aga_data.h
}

namespace MxPost
{
    // H3D 导出断供登记（X1 件2 裁定）：现恒 false。db→AGA 取数链随 db 库族
    // 退役，corpus 到导出器的独立桥另立任务在案；下方旧取数协议留作恢复时
    // 的行为基准：网格取首帧、位移数据集名固定 Displacement、标量数据集名
    // 取帧内首个变量名（自动区分节点/单元位置）。
    bool MIOFILE_EXPORT buildAgaModelFromPost(const QString& postName);

    // 查找本机 hvtrans.exe：依次检查 %ALTAIR_HOME%、Program Files 下 Altair 版本目录。
    // 找不到返回空串。
    QString MIOFILE_EXPORT findHvTransExe();
}
