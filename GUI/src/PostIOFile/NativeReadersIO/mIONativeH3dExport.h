// mIONativeH3dExport.h —— H3D 导出适配层（导出报告面板"动画格式 = H3D"的数据导出链）。
//
// 角色（02 §4.2"导出适配"）：经结果库的只读查询面与模型口取数，组装导出数据，调用
// MxNativeReaders 的流式写出口落盘，把库侧错误码与本层自有拒绝回传面板。本层不含
// 任何界面：不弹窗、不建目录、不写输出窗口；帧集合由面板按既有工况分组规则算好传入
// （本层只校验，不镜像分组规则——04 S-6）。
//
// 两阶段无界面接口：
//   h3dExportPreflight —— 预检：结果类检查、帧集合校验、单元可写性归类、位移行数核对、
//                         派生分量数值自洽核对（ST-4e）；拒绝/取消时无任何文件副作用；
//   h3dExportWrite     —— 取数组装 + 库流式写出（校验 → 编码 → 原子落盘）。
// 两阶段的拒绝一律以 H3dExportCode 回传（02 §3.3 每个失败分支一码），文案由
// h3dExportFailureText 按码查表得到——面板只查表，不按消息文句判断（NFR-05）。
//
// 能力与清单的唯一事实来源是库：可写单元类型经 h3d_classify，可再生白名单与矢量标签
// 映射经 h3d_field_plan，本层与界面侧均不另抄清单（02 §4.2、R-5）。
//
// 线程：全程 GUI 线程同步调用（结果库要求 GUI 线程构造与访问）。进度与取消经
// H3dExportTick 在检查点回传（FR-14）：预检的首个 stage=0 检查点在任何读文件动作之前
// 恒调一次（面板在此创建并显示进度窗口——复审 V-3）；写出阶段库的流式口每帧调用一次
// 取数回调，该回调是天然的帧间检查点。
#pragma once
#pragma execution_character_set("utf-8")

#include "miofile_global.h"

#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace MIOFile
{
    // ===== 失败分支码（02 §3.3 每个失败分支一码；ST-xx 为 02 的步骤编号） =====
    enum class H3dExportCode
    {
        Ok = 0,
        Cancelled,                    // ST-6b / ST-11a 用户取消（等级 0，不是失败）
        Busy,                         // ST-0   H3D 导出在途（等级 1，防御性拦截）
        NoResult,                     // ST-1   视口无结果 / 查询面无效
        DerivedCase,                  // ST-3a  派生工况
        CornerData,                   // ST-3b  角点数据
        GlobalLocation,               // ST-3c  整体/部件位结果
        UnrecognizedComponents,       // ST-3d  规范分量识别不出
        UnregenerableComponents,      // ST-3e  含不可再生的独立分量
        LayerNotSelected,             // ST-3f  层变量未选定层（mxdb 源）
        ComplexDerived,               // ST-3g  复数结果显示派生分量
        NoFrames,                     // ST-4a  无帧
        NoResultField,                // ST-4b  未开云图且无位移
        DisplacementFrameEmpty,       // ST-4c  位移整帧无值
        MeshMismatch,                 // ST-4d  帧间网格模型不一致
        InvariantMismatch,            // ST-4e  派生分量与规范分量数值不自洽（02 N-31 v0.7）
        AllElementsUnsupported,       // ST-6a  全部单元不支持
        DirCreateFailed,              // ST-7a  目录创建失败（面板侧判定）
        MissingValueNotExpressible,   // ST-9a  缺值不可表达
        CannotCreateOutput,           // ST-10a 无法创建输出
        DiskFull,                     // ST-10b 磁盘满
        TargetLocked,                 // ST-10c 目标被占用
        SourceAlias,                  // ST-10d 源文件保护
        OutOfMemory,                  // ST-10e 内存不足
        IdentifierOverflow,           // ST-10f 编号无效（由库拒收并带回中文原因，复审 V-6）
        LibraryError,                 // ST-10g 其他库侧 / 适配层错误
        TempCleanupFailed,            // ST-11b 取消后临时文件清理失败
        Unexpected                    // ST-12  兜底
    };

    // 不支持单元的四类归属（02 N-5；类别顺序即枚举顺序）
    enum class H3dSkipCategory { Quadratic, ZeroD, Rigid, Other };

    // 确认框"一行一个具体类型"：显示名由本层按本产品既有显示名填好（04 S-7——面板
    // 看不到库类型，PostIOFile 对 MxNativeReaders 是 PRIVATE 链接）
    struct H3dSkipTypeRow
    {
        QString displayName;
        H3dSkipCategory category = H3dSkipCategory::Other;
        int count = 0;
    };

    // 一次拒绝/取消的全部事实；文案由 h3dExportFailureText 按码渲染（02 §3.3 逐字）
    struct H3dExportFailure
    {
        H3dExportCode code = H3dExportCode::Ok;
        QString variable;                    // 变量名
        QString displayComponent;            // 显示量名（ST-3g）
        QStringList components;              // 该变量在数据源中的分量名（ST-3d / ST-3e）
        QStringList rejectedComponents;      // 被拒的分量名（ST-3e，不含已省略的白名单内分量）
        QString path;                        // 路径（ST-7a / ST-10a / ST-10c / ST-11b / ST-12 残留）
        QString libraryCode;                 // 库侧错误码名（ST-10g，如 H3D_WRITE_WRITE_FAILED）
        QString libraryReason;               // 库侧/适配层中文原因（ST-10g / ST-10f，复审 V-6）
        QStringList mismatchedComponents;    // 不自洽的派生分量名（ST-4e，只列不自洽的）
        bool nodeAverageConfirmed = false;   // 能确认节点平均类（ST-4e 形态 (a)）
        QString elementVariable;             // 形态 (a) 的改法指向的单元变量名
        int count = 0;                       // 数量：帧数（ST-4c / ST-9a）或单元数（ST-6a）
        int missingEntities = 0;             // 缺值实体数（ST-9a）
        bool frameDomainSpecified = false;   // 浮层动画是否指定了帧域（ST-4a 两种文案）
        int frameDomainFirst = 0;            // 浮层帧域边界（已指定帧域时有效）
        int frameDomainLast = 0;
        std::vector<H3dSkipTypeRow> skipped;         // 跳过明细（ST-6a 的"类别: 数量"）
    };

    // 导出请求：点击时刻的快照（纯数据，不持 QObject）
    struct H3dExportRequest
    {
        QString postName;                 // 视口绑定的结果库名（空=登记表首条）
        int currentFrame = 0;             // 当前帧：定当前工况、取该帧登记的云图选择
        std::vector<int> frameIds;        // 面板按既有工况分组规则算好的导出帧集合（升序）
        std::vector<int> caseFrameIds;    // 当前工况的全部分组帧（升序；N-15 判"范围是否从工况首帧起"、
                                          // N-35 静力/瞬态帧名取工况内序号）
        bool frameDomainSpecified = false;// 浮层动画是否指定了帧域（ST-4a 两种文案）
        int frameDomainFirst = 0;         // 浮层帧域边界（frameDomainSpecified 时有效）
        int frameDomainLast = 0;
        bool includeCloud = false;        // 视口已开启云图
        bool useCornerData = false;       // 界面"使用角点数据"开关（N-7）
        QString targetPath;               // 目标文件完整路径（已避开同名文件，不覆盖）
        QString modelName;                // 模型名（可空=不写模型定义块）
        qint64 cacheBudgetBytes = 268435456;   // 预检缓存预算（02 N-37 缺省 256 MiB；测试置 0 强制重读）
    };

    // —— 预检缓存（02 N-37 / 复审 V-4）——预检读过的位移与首帧云图规范分量在预算内
    // 留给写出阶段复用（写出命中缓存不再查值源）；预算放不下时不缓存，写出阶段按原
    // 路径重读——行为与产物不变，只多耗时。经 H3dExportPreflight 带回写出阶段。
    struct H3dDisplacementCacheFrame
    {
        std::vector<std::uint32_t> nodes;   // 三分量齐全节点的连续号
        std::vector<float> values;          // 行主序（节点 × 3 分量，float32）
    };
    struct H3dValueCacheBlock
    {
        int frame = 0;
        std::string variable;               // 变量名（取数用）
        std::string component;              // 分量名（取数用，与取数分量名逐字一致）
        std::vector<long long> entityIds;   // 值源返回行原样
        std::vector<int> continuousIds;     // 值源映射的连续号（-1 = 未映射行）
        std::vector<double> values;
    };
    struct H3dPreflightCache
    {
        std::vector<H3dDisplacementCacheFrame> displacement;   // 与 preflight.frames 对齐；未缓存帧为空
        std::vector<H3dValueCacheBlock> cloud;                 // 首帧云图规范分量的值块（未缓存为空）
        qint64 bytes = 0;                                      // 当前占用（NFR-04 基线记录用）
    };

    struct H3dExportPreflight
    {
        H3dExportCode code = H3dExportCode::Ok;
        H3dExportFailure failure;               // code != Ok 时有效
        QString caseName;                       // 工况名（当前帧元数据的工况名）
        std::vector<int> frames;                // 实际导出帧（升序）
        qint64 nodeCount = 0;                   // 节点数（=源全部节点，N-4）
        qint64 elementCount = 0;                // 结果库内单元总数（可写 + 不支持）
        qint64 writableCount = 0;               // 可写单元数
        std::vector<H3dSkipTypeRow> skipped;    // 结果库内的不支持单元（四类顺序、同类数量降序）
        qint64 lineElementCount = 0;            // 将写出的一维单元数（N-19 提示，为 0 不提示）
        bool hasDisplacement = false;           // 范围内存在位移变量（文件将含位移场）
        bool hasCloud = false;                  // 文件将含云图场
        int dispMissingFrames = 0;              // 位移存在缺值节点的帧数（N-18 提示的事实）
        qint64 dispMissingNodes = 0;            // 这些帧上缺值节点的去重个数
        QStringList ignoredTypeNames;           // 导入时已忽略的单元类型名（能取到时，N-20）
        std::shared_ptr<H3dPreflightCache> cache;   // 预算内的预检缓存（null/空 = 未缓存）
        QStringList sourceAnomalies;            // 预检期值源异常诊断全文（N-38，诊断与测试断言用）
        bool engineeringShear = false;          // ST-4e 自洽核对记录的约定为工程剪切（N-31/N-36；写出阶段复用预检判定，不重算）
        QString cloudSelectionKey;              // 云图登记选择指纹（深度审查 LA-05/SB-2 加固：写出阶段重建计划后
                                                // 与其比对，不一致 = 预检与写出的取数口径漂移，按适配层失败拒绝——
                                                // 否则新变量未经 ST-4e 即导出）
    };

    struct H3dExportResult
    {
        H3dExportCode code = H3dExportCode::Ok;
        H3dExportFailure failure;               // code != Ok 时有效（含 Cancelled）
        QString caseName;
        int frameFirst = 0, frameLast = 0;      // 导出帧域
        int frameCount = 0;
        qint64 nodeCount = 0;                   // 写出节点数
        qint64 elementCount = 0;                // 写出单元数
        qint64 skippedCount = 0;                // 被跳过的单元数
        std::vector<H3dSkipTypeRow> skipped;    // 被跳过的单元
        bool hasDisplacement = false;           // 文件含位移场
        bool hasCloud = false;                  // 文件含云图场
        QStringList resultItems;                // 结果项（02 §3.5 取值规则已拼好，如"位移（矢量 3 分量，节点位）"）
        qint64 unexportedElementRows = 0;       // 属于未导出单元的单元位结果行累计（N-23）
        // —— 提示类事实（等级 1，由 h3dExportHintTexts 渲染；见 02 §3.5）——
        int cloudMissingFrames = 0;             // 云图存在缺值的帧数
        qint64 cloudMissingEntities = 0;        // 云图缺值实体累计
        int dispMissingFrames = 0;              // 位移存在缺值节点的帧数
        qint64 dispMissingNodes = 0;            // 这些帧上缺值节点的去重个数
        QString cloudVariable;                  // 云图变量名（源变量）
        QStringList omittedMagnitudes;          // 省略的矢量合量名
        QStringList omittedVonMises;            // 省略的 von Mises 类派生量名（数据源里的实际名字，含别名，R6）
        QStringList omittedInvariants;          // 省略的其他张量不变量
        bool engineeringShear = false;          // 自洽核对记录的约定为工程剪切（N-36：提示改用变体）
        QString otherDerivedDisplay;            // 白名单外、非记录内分量的显示量（空=无）
        int cloudComponentCount = 0;            // 云图规范分量数（1/3/6）
        bool layerUnselected = false;           // 层变量未选层、按显示值写出无层场
        bool modalOrderHint = false;            // 模态阶号为文件内序号（N-15）
        bool userCoordHint = false;             // 用户坐标系/跟踪坐标激活（N-12）
        qint64 lineElementCount = 0;            // 一维单元数（N-19）
        QStringList ignoredTypeNames;           // 导入时已忽略的单元类型名（N-20）
        QStringList sourceAnomalies;            // 值源查询未预期异常诊断全文（N-38，去重后）
        qint64 outputBytes = 0;                 // 成品体积（字节）
        double elapsedMs = 0;                   // 写出阶段耗时（毫秒；N-11 由面板并入预检耗时后渲染）
        QStringList libraryNotes;               // 库侧说明回调原文（诊断用，不进输出窗口）
    };

    // 进度与取消回调（FR-14）。本层在检查点调用：预检的首个 stage=0 检查点在任何读文件
    // 动作之前恒调一次（面板在此创建进度窗口——复审 V-3）；此后每核对完一帧位移行数、
    // 每个轴分量查询之后、ST-4e 每次查询之后各一次（stage=0，frameDone=已完成的预检帧数）；
    // 写出阶段库每帧取数前、及帧内每个分量取数后各一次（stage=1，frameDone=已完成帧数，
    // 只增不减）。返回 false = 用户取消。newAnomalies 为自上次检查点以来新发生的值源
    // 异常诊断（N-38：行为仍是按"取不到值"处理、不补零，本条只是即时诊断）。
    struct H3dExportProgress
    {
        int stage = 0;          // 0=预检（确定态，frameDone=已完成预检帧数） 1=取数与写出（按帧）
        int frameDone = 0;      // 已完成帧数
        int frameCount = 0;
        QStringList newAnomalies;   // 新发生的值源异常诊断（全文，N-38）
    };
    typedef std::function<bool(const H3dExportProgress&)> H3dExportTick;

    // —— ST-4e 数值自洽核对纯函数（02 N-31 v0.7 / 复审 V-1；审计模式 --invariants 调同一实现）——
    // 一个实体的 6 个规范分量与某派生分量的存储值（只比较都有值的实体，由调用方保证）。
    struct H3dInvariantRow
    {
        double canonical[6];    // H3D 顺序 XX YY ZZ XY YZ ZX
        double stored = 0;      // 派生分量的存储值
    };
    struct H3dInvariantVerdict
    {
        int compared = 0;       // 可比较实体数
        int mismatched = 0;     // 超容差的实体数
    };
    // invariant 为库可再生白名单内的不变量名（去首尾空白、ASCII 大小写无关；不认识的名字
    // 返回 false）。H0（张量剪切）与 H1（工程剪切，剪切分量减半后重算）两约定各算一遍；
    // von Mises 另把平面应力（壳）公式并入候选——该约定下任一公式自洽即自洽。容差：
    // |存储 − 重算| ≤ 1e-4 × max(该实体 6 个规范分量绝对值的最大者, 1e-300)；6 个规范分量
    // 全为 0 的实体按绝对容差 1e-12（02 N-31 ⑤ 缺省值）。
    MIOFILE_EXPORT bool h3dCheckInvariant(const char *invariant, const std::vector<H3dInvariantRow> &rows,
                                          H3dInvariantVerdict &tensorShear, H3dInvariantVerdict &engineeringShear);

    // 预检（02 ST-3 / ST-4 / ST-6 的适配层部分）。不建目录、不写文件。
    MIOFILE_EXPORT H3dExportPreflight h3dExportPreflight(const H3dExportRequest& request,
                                                         const H3dExportTick& tick = H3dExportTick());

    // 取数组装 + 库写出（02 ST-9 / ST-10）。预检可写的内容库侧不会再拒收；进入写出
    // 阶段后的任何失败/取消由库的原子落盘保证：目标不变、无临时文件残留。
    MIOFILE_EXPORT H3dExportResult h3dExportWrite(const H3dExportRequest& request,
                                                  const H3dExportPreflight& preflight,
                                                  const H3dExportTick& tick = H3dExportTick());

    // 02 §3.3 失败/取消文案（按码查表；面板不得自行拼接失败文案）
    MIOFILE_EXPORT QString h3dExportFailureText(const H3dExportFailure& failure);

    // 02 §3.5：开始提示（等级 0）
    MIOFILE_EXPORT QString h3dExportStartText(const H3dExportRequest& request,
                                              const H3dExportPreflight& preflight);

    // 02 §3.5：成功第 2 条"导出详情"（等级 0）
    MIOFILE_EXPORT QString h3dExportDetailText(const H3dExportResult& result);

    // 02 §3.5：提示类文案（等级 1；每类最多一条，按 02 表序；无提示=空表）
    MIOFILE_EXPORT QStringList h3dExportHintTexts(const H3dExportResult& result);

    // "类别: 数量"汇总串（"二次单元: 96、0D 单元: 24"），ST-6a 与导出详情共用
    MIOFILE_EXPORT QString h3dExportSkipSummary(const std::vector<H3dSkipTypeRow>& rows);

    // 类别显示名（02 N-5 四类固定名）
    MIOFILE_EXPORT QString h3dExportCategoryName(H3dSkipCategory category);
}
