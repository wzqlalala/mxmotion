#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionModelStore.h"

#include <QString>
#include <QVector>

namespace ModelData { class mModelData; }

namespace MxMotionExt
{
    /**
     * @brief 独立多体结果数据库（*.mxmres）读写归档器
     * @details
     *  对标主流多体商软（.res / .rplt / .sbr / .mres）与迈曦 .mxdb 的“前处理模型与后处理结果物理分离”架构：
     *  1. 容器层采用 Magic("MXMR") + Version + 按求解方案分段的 TLV（Tag-Version-Length-Value）命名长度块 + zlib 压缩；
     *  2. 任意子块自带独立字节长度头与子版本号，未来新增物理量或升级单块结构时，旧/新读取端均可按精确字节长度安全跳过未知子块，从根本上杜绝二进制流错位；
     *  3. 完整持久化刚体位姿与运动学、运动副/驱动支反力、三维接触、弹簧/力元速度曲线、PID 历史、机电液全通道、自动柔性体与外部 MNF 网格/振型/17 分量模态动应力恢复基及干涉检查网格快照。
     */
    class MX_EXT_MOTION_EXPORT MotionResultArchive
    {
    public:
        // 由工程路径（.mxcae / .motion.json / .json / .mxmres）推导同目录伴生结果文件路径（*.mxmres）
        static QString companionResultPath(const QString& projectOrJsonPath);

        // 由工程路径（.mxcae）推导同目录伴生自描述运动模型备份路径（*.motion.json）
        static QString companionMotionJsonPath(const QString& mxcaePath);

        // 判断当前模型记录中是否存在至少一个已完成求解的有效结果方案
        static bool hasSolvedResults(const MotionModelRecord& rec);

        // 将当前模型全部（或指定单个 scenarioId >= 0）已求解方案写入 .mxmres（QSaveFile 原子落盘）
        static bool saveToFile(const QString& filePath,
                               ModelData::mModelData* model,
                               const MotionModelRecord& rec,
                               QString* outError = nullptr,
                               int onlyScenarioId = -1);

        // 从 .mxmres 加载结果并挂载至当前模型匹配方案（优先按 scenarioId+名称匹配，支持按方案名跨工程重绑）
        static bool loadFromFile(const QString& filePath,
                                 ModelData::mModelData* model,
                                 MotionModelRecord& rec,
                                 QVector<int>* outLoadedScenarioIds = nullptr,
                                 QString* outError = nullptr);
    };
}
