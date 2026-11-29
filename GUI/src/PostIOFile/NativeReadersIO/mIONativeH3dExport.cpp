// mIONativeH3dExport.cpp —— H3D 导出适配层实现（角色与两阶段接口见同名头文件）。
//
// 取数口径（02 N-17 / 03 §1.3）：帧表与元数据、值表、登记选择经结果库的只读查询面；
// 源真实单元类型、未截断连接、0D 离散单元种类与部件归属经结果库的模型口
// （PostCorpus::modelFor）。查询面单元行给的是归一化类型（四组行形态取不到源真实
// 类型），不能作可写性判据。两者对不上（部件数量、部件名）即拒绝，不猜测。
//
// 文案：02 §3.3 失败分支与 §3.5 提示逐字照搬——模板被 【…】 占位符切开的静态片段
// 在本文件里保持连续，便于与 02 逐字核对。
#include "mIONativeH3dExport.h"

#include "mIMxdbFileNewChain.h"   // findPostBridgeSession / findPostFrameTable（会话与帧表领取）
#include "mElementFunction.h"     // getElementString：单元类型的本产品既有显示名

#include <PostBridge/NativeValueSource.h>
#include <PostBridge/PostCorpus.h>

#include <native_readers/h3d_writer.hpp>

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace MIOFile
{
namespace
{
    using H3dCellKind = native_readers::H3dCellKind;
    using H3dUnsupportedCategory = native_readers::H3dUnsupportedCategory;
    using H3dFieldShape = native_readers::H3dFieldShape;
    // 本层自有拒绝（ST-10g）在文案里顶替库侧错误码的位置
    const char *const kAdapterCode = "H3D_EXPORT_ADAPTER";
    const char *const kScalarComponent = "Scalar value";   // 读取端对标量分量的固定名

    QString U(const char *text) { return QString::fromUtf8(text); }

    // 取消信号。刻意不继承 std::exception：库的取数包装会把一切 std::exception 翻译成
    // 带错误码的 H3dWriteError，而取消不是失败，必须原样穿出写出核心；穿出途中库的
    // AtomicOutput 析构照常删除临时文件、不动目标文件（FR-14 / 02 ST-11a）。
    struct ExportCancelled
    {
    };

    // ---------------------------------------------------------------------------
    // 小件
    // ---------------------------------------------------------------------------
    H3dExportFailure makeFailure(H3dExportCode code)
    {
        H3dExportFailure failure;
        failure.code = code;
        return failure;
    }

    // 本层自有的"其他错误"（02 ST-10g）：码位固定 H3D_EXPORT_ADAPTER，原因写明事实
    H3dExportFailure adapterFailure(const QString &reason)
    {
        H3dExportFailure failure = makeFailure(H3dExportCode::LibraryError);
        failure.libraryCode = QString::fromLatin1(kAdapterCode);
        failure.libraryReason = reason;
        return failure;
    }

    QString frameAt(int frame)
    {
        return U("帧 ") + QString::number(frame);
    }

    QString n(qint64 value)
    {
        return QString::number(value);
    }

    // 右侧去空白（与值源 MxValueSource.cpp rtrimFieldName 同语义：变量名/分量名/层名
    // 在值源侧均按"双侧去尾随空白"比较）
    std::string rtrimmed(const std::string &text)
    {
        const auto last = text.find_last_not_of(" \t\r\n");
        return last == std::string::npos ? std::string() : text.substr(0, last + 1);
    }

    std::string upperAscii(std::string text)
    {
        for (char &c : text)
            if (c >= 'a' && c <= 'z')
                c = static_cast<char>(c - 'a' + 'A');
        return text;
    }

    QStringList toQStringList(const std::vector<std::string> &items)
    {
        QStringList list;
        list.reserve(static_cast<int>(items.size()));
        for (const auto &item : items)
            list.append(QString::fromStdString(item));
        return list;
    }

    // "、"连接（02 文案里引号内的多值并列分隔符）
    QString joined(const QStringList &items)
    {
        return items.join(U("、"));
    }

    // 元数据变量表按名查条目（先精确、后去尾随空白——同值源的查名口径）
    const postbridge::FrameVariableMetadata *findVariable(const postbridge::FrameMetadata *metadata,
                                                           const std::string &name)
    {
        if (metadata == nullptr)
            return nullptr;
        for (const auto &variable : metadata->variables)
            if (variable.name == name)
                return &variable;
        const std::string wanted = rtrimmed(name);
        for (const auto &variable : metadata->variables)
            if (rtrimmed(variable.name) == wanted)
                return &variable;
        return nullptr;
    }

    // 位移变量定位——镜像 PostCorpus::loadDisplacement（findDisplacementChunk 同口径）：
    // 节点域常规变量 + 名字含 Displacement/displacement，取首个。返回 null = 该帧无位移
    // 变量。两处规则须同步修改。（注释引函数名不引行号：PostCorpus.cpp 行号随并行开发
    // 漂移——复审 SB-6）
    const postbridge::FrameVariableMetadata *displacementVariableOf(const postbridge::FrameMetadata *metadata)
    {
        if (metadata == nullptr)
            return nullptr;
        for (const auto &variable : metadata->variables)
        {
            if (variable.resultType != 0 || variable.varType != 0)
                continue;
            if (variable.name.find("Displacement") != std::string::npos ||
                variable.name.find("displacement") != std::string::npos)
                return &variable;
        }
        return nullptr;
    }

    // 位移轴名——镜像 loadDisplacement 的轴名段：前 3 个非空分量名 = X/Y/Z；为空 = 该位移
    // 变量走位移块直读口（loadDisplacement 的位移块分支，分量名为空的语料）
    std::vector<std::string> displacementAxesOf(const postbridge::FrameVariableMetadata &variable)
    {
        std::vector<std::string> axes;
        for (const auto &component : variable.compoNames)
        {
            if (!component.empty())
                axes.push_back(component);
            if (axes.size() == 3)
                break;
        }
        return axes;
    }

    // 进度/取消检查点（复审 V-3）：返回 false = 用户取消。anomalyDelta 非空时随检查点
    // 带回新发生的值源异常诊断（N-38），面板即时输出。
    bool pump(const H3dExportTick &tick, int stage, int frameDone, int frameCount,
              const QStringList *anomalyDelta = nullptr)
    {
        if (!tick)
            return true;
        H3dExportProgress progress;
        progress.stage = stage;
        progress.frameDone = frameDone;
        progress.frameCount = frameCount;
        if (anomalyDelta != nullptr)
            progress.newAnomalies = *anomalyDelta;
        return tick(progress);
    }

    // SB-7 / N-38：值源查询的未预期异常诊断。行为不变（按"取不到值"处理、不补零），
    // 同一"变量 × 分量"每次导出只记首帧一次（避免大模型刷屏）。
    void noteAnomaly(QStringList &sink, std::set<std::string> &seen, int frame,
                     const std::string &variable, const std::string &component)
    {
        const std::string key = variable + "\x1f" + component;
        if (!seen.insert(key).second)
            return;
        sink.append(U("H3D 导出提示: 读取变量\"") + QString::fromStdString(variable) + U("\"的分量\"") +
                    QString::fromStdString(component) + U("\"在帧 ") + QString::number(frame) +
                    U(" 的数据时发生未预期异常，已按无值处理（未补零）；请核对导出结果，异常反复出现时请联系支持人员"));
    }

    // ---------------------------------------------------------------------------
    // 单元类型归类（04 条件 C-8：枚举映射全量、无缺省放行；能力表以库为唯一事实来源）
    // ---------------------------------------------------------------------------
    // MxPostStruct::CellType（15 个枚举）→ 库的中立类型。只做身份对应：可写性交给
    // h3d_classify，不按归一化后的代表型归类（查询面板 elementTypeOf 那张表只适用于
    // 归一化类型，不能套到这里——02 §3.4）。
    H3dCellKind cellKindOf(MxPostStruct::CellType type)
    {
        // 上游枚举扩项时让编译器（而非 T1 兜底）报错（复审 SB-6）
        static_assert(static_cast<int>(MxPostStruct::CellType::Line3) == 14,
                      "MxPostStruct::CellType 新增枚举值：cellKindOf 的全量 switch 须同步补齐");
        using CT = MxPostStruct::CellType;
        switch (type)
        {
        case CT::Tet4: return H3dCellKind::Tet4;
        case CT::Hex8: return H3dCellKind::Hex8;
        case CT::Tet10: return H3dCellKind::Tet10;
        case CT::Tri3: return H3dCellKind::Tri3;
        case CT::Tri6: return H3dCellKind::Tri6;
        case CT::Wedge6: return H3dCellKind::Wedge6;
        case CT::Wedge15: return H3dCellKind::Wedge15;
        case CT::Pyramid5: return H3dCellKind::Pyramid5;
        case CT::Pyramid13: return H3dCellKind::Pyramid13;
        case CT::Hex20: return H3dCellKind::Hex20;
        case CT::Quad4: return H3dCellKind::Quad4;
        case CT::Quad8: return H3dCellKind::Quad8;
        case CT::Quad9: return H3dCellKind::Quad9;
        case CT::Line2: return H3dCellKind::Line2;
        case CT::Line3: return H3dCellKind::Line3;
        }
        return H3dCellKind::Unsupported;   // 枚举外取值：不支持，不放行
    }

    // MxPostStruct::DiscreteKind（10 个枚举）→ 库的中立类型。0D 先看 kind、再看
    // source_type_code：mxdb 的 DP3D 与 Rigid 同为 DisplayOnly，靠源类型码区分
    // （MxPostTranslate.cpp discreteKindOf）；码缺失或不是这两者 = 不支持，不放行。
    H3dCellKind discreteKindOf(const MxPostStruct::DiscreteElement &element)
    {
        // 上游枚举扩项时让编译器（而非 T2 兜底）报错（复审 SB-6）
        static_assert(static_cast<int>(MxPostStruct::DiscreteKind::DisplayOnly) == 9,
                      "MxPostStruct::DiscreteKind 新增枚举值：discreteKindOf 的全量 switch 须同步补齐");
        using DK = MxPostStruct::DiscreteKind;
        switch (element.kind)
        {
        case DK::ConcentratedMass: return H3dCellKind::Mass;
        case DK::Spring: return H3dCellKind::Spring;
        case DK::Damper: return H3dCellKind::Damper;
        case DK::Bushing: return H3dCellKind::Bushing;
        case DK::Joint: return H3dCellKind::Joint;
        case DK::Gap: return H3dCellKind::Gap;
        case DK::Weld: return H3dCellKind::Weld;
        case DK::Fastener: return H3dCellKind::Fastener;
        case DK::DisplayOnly:
        {
            using E = MxdbReader::MxdbElementType;
            const auto code = element.identity.source_type_code;
            if (code && *code == static_cast<std::int64_t>(E::DP3D))
                return H3dCellKind::Particle;
            if (code && *code == static_cast<std::int64_t>(E::Rigid))
                return H3dCellKind::Rigid;
            return H3dCellKind::Unsupported;
        }
        case DK::Unknown:
            return H3dCellKind::Unsupported;
        }
        return H3dCellKind::Unsupported;
    }

    // 交给库的 Element.mxdb_type：与导入桥 routeNativeElement 的编码同表（230 TRIA3 /
    // 240 QUAD4 / 340 TETRA4 / 360 PENTA6 / 380 HEXA8 / 121 一维——一律按杆单元写出，N-19），
    // 保证"预检可写则库侧不拒收"（04 C-8⑤）
    int mxdbTypeOf(H3dCellKind kind)
    {
        switch (kind)
        {
        case H3dCellKind::Tri3: return 230;
        case H3dCellKind::Quad4: return 240;
        case H3dCellKind::Tet4: return 340;
        case H3dCellKind::Wedge6: return 360;
        case H3dCellKind::Hex8: return 380;
        case H3dCellKind::Line2: return 121;
        default: return 0;
        }
    }

    // 四类归属的界面侧枚举（库的 H3dUnsupportedCategory 不出 PostIOFile）
    H3dSkipCategory guiCategoryOf(H3dCellKind kind)
    {
        switch (native_readers::h3d_classify(kind, 1).category)
        {
        case H3dUnsupportedCategory::Quadratic: return H3dSkipCategory::Quadratic;
        case H3dUnsupportedCategory::ZeroD: return H3dSkipCategory::ZeroD;
        case H3dUnsupportedCategory::Rigid: return H3dSkipCategory::Rigid;
        default: return H3dSkipCategory::Other;
        }
    }

    // 跳过类型的显示名：有本产品既有显示名的取 getElementString（与查询面板
    // mPostQueryPanel.cpp elementTypeOf 同表——04 S-7）；其余为本层拟定的固定中文名
    // （清单在实施记录报产品经理确认）。arityOk=false：可写类型但节点数与其类型要求的
    // 不符，归"其他"类。
    QString cellDisplayName(H3dCellKind kind, bool arityOk)
    {
        using ET = MxFunctions::ElementType;
        QString name;
        switch (kind)
        {
        case H3dCellKind::Tri3: name = MxFunctions::mElementFunction::getElementString(ET::CTRIA3); break;
        case H3dCellKind::Quad4: name = MxFunctions::mElementFunction::getElementString(ET::CQUAD4); break;
        case H3dCellKind::Tet4: name = MxFunctions::mElementFunction::getElementString(ET::D3T4); break;
        case H3dCellKind::Wedge6: name = MxFunctions::mElementFunction::getElementString(ET::D3P6); break;
        case H3dCellKind::Hex8: name = MxFunctions::mElementFunction::getElementString(ET::D3H8); break;
        case H3dCellKind::Line2: name = MxFunctions::mElementFunction::getElementString(ET::D3B2); break;
        case H3dCellKind::Tri6: name = MxFunctions::mElementFunction::getElementString(ET::TRIA6); break;
        case H3dCellKind::Quad8: name = MxFunctions::mElementFunction::getElementString(ET::MBQ8); break;
        case H3dCellKind::Quad9: name = U("九节点四边形"); break;
        case H3dCellKind::Tet10: name = MxFunctions::mElementFunction::getElementString(ET::D3T10); break;
        case H3dCellKind::Wedge15: name = MxFunctions::mElementFunction::getElementString(ET::D3P15); break;
        case H3dCellKind::Pyramid5: name = MxFunctions::mElementFunction::getElementString(ET::D3P5); break;
        case H3dCellKind::Pyramid13: name = MxFunctions::mElementFunction::getElementString(ET::D3P13); break;
        case H3dCellKind::Hex20: name = MxFunctions::mElementFunction::getElementString(ET::D3H20); break;
        case H3dCellKind::Line3: name = MxFunctions::mElementFunction::getElementString(ET::D3B3); break;
        case H3dCellKind::Mass: name = MxFunctions::mElementFunction::getElementString(ET::Mass1); break;
        case H3dCellKind::Spring: name = U("弹簧单元"); break;
        case H3dCellKind::Damper: name = U("阻尼单元"); break;
        case H3dCellKind::Bushing: name = U("衬套单元"); break;
        case H3dCellKind::Gap: name = U("间隙单元"); break;
        case H3dCellKind::Weld: name = U("焊接单元"); break;
        case H3dCellKind::Fastener: name = U("紧固件单元"); break;
        case H3dCellKind::Particle: name = U("离散粒子"); break;
        case H3dCellKind::Rigid: name = U("刚性单元"); break;   // 02 v0.7 R10 / N-32：类别名是"刚性连接"，原名会显示成"刚性连接（刚性连接）"
        case H3dCellKind::Joint: name = U("连接单元"); break;
        case H3dCellKind::Placeholder: name = U("占位单元"); break;
        default: name = U("未知类型单元"); break;
        }
        return arityOk ? name : name + U("（节点数不符）");
    }

    // ---------------------------------------------------------------------------
    // 导出模型表（源真实类型；镜像 PostCorpus::buildDirectory 的部件含入规则）
    // ---------------------------------------------------------------------------
    struct ExportPart
    {
        std::string name;
    };
    struct ExportElement
    {
        long long rid = 0;                        // 真实单元号
        int part = 0;                             // 含入部件序（0 起；写出时 +1）
        H3dCellKind kind = H3dCellKind::Unsupported;
        std::vector<native_readers::Id> nodes;    // 真实节点号（未截断连接）
    };
    struct SkipCounts
    {
        std::map<H3dCellKind, int> byKind;     // 类型本身不支持
        std::map<H3dCellKind, int> arityBad;   // 可写类型但节点数不符
    };

    std::vector<H3dSkipTypeRow> skipRowsOf(const SkipCounts &counts)
    {
        std::vector<H3dSkipTypeRow> rows;
        for (const auto &item : counts.byKind)
            rows.push_back({cellDisplayName(item.first, true), guiCategoryOf(item.first), item.second});
        for (const auto &item : counts.arityBad)
            rows.push_back({cellDisplayName(item.first, false), H3dSkipCategory::Other, item.second});
        // 四类顺序（02 N-5）→ 同类按数量降序；持平保持类型枚举序（稳定排序）
        std::stable_sort(rows.begin(), rows.end(), [](const H3dSkipTypeRow &a, const H3dSkipTypeRow &b)
        {
            if (a.category != b.category)
                return a.category < b.category;
            return a.count > b.count;
        });
        return rows;
    }

    // 逐部件建单元表。含入规则与守卫条件复刻 PostCorpus::buildDirectory（注释引函数名
    // 不引行号——复审 SB-6）：有网格单元、或有 0D 离散、或有 CY_ 占位的部件从 0 起
    // 递增编号，空部件不占号。建完用结果库自己的目录做一致性自检（02 N-17 / 03 T-3）：
    // 部件数量或部件名对不上即拒绝——规则镜像一旦漂移，单元的部件归属就会错位。
    bool buildModelTable(const postbridge::MxPostModel &model, const postbridge::PostCorpus &corpus, int frame,
                         std::vector<ExportPart> &parts, std::vector<ExportElement> &writable, SkipCounts &skipped,
                         H3dExportFailure &failure)
    {
        if (!model.mesh || !model.engineering)
        {
            failure = adapterFailure(U("结果库模型缺少网格或工程目录，无法导出"));
            return false;
        }
        const auto &engineering = *model.engineering;
        const auto &mesh = *model.mesh;
        if (engineering.blocks.size() != engineering.parts.size())
        {
            failure = adapterFailure(U("结果库模型的部件与网格块数量不一致，无法导出"));
            return false;
        }
        const std::size_t pointCount = mesh.point_count();
        if (model.nodeSourceIds.size() != pointCount)
        {
            failure = adapterFailure(U("结果库模型的节点号表与网格点数不一致，无法导出"));
            return false;
        }

        // —— 0D 离散 / CY_ 占位按部件归桶（buildDirectory 同款守卫）——
        const std::size_t partCount = engineering.parts.size();
        std::vector<std::vector<const MxPostStruct::DiscreteElement *>> discretesByPart(partCount);
        std::vector<std::vector<const MxdbReader::MxdbElement *>> placeholdersByPart(partCount);
        if (model.engineeringObjects)
        {
            std::unordered_map<long long, std::size_t> partOf;
            for (const auto &owner : model.discretePartOwners)
                partOf.emplace(owner.first, owner.second);
            for (const auto &element : model.engineeringObjects->discrete_elements())
            {
                const auto it = partOf.find(static_cast<long long>(element.identity.source.source_id));
                if (it == partOf.end() || it->second >= partCount)
                    continue;   // 归属缺失/越界：目录面防御跳过（buildDirectory 同款）
                discretesByPart[it->second].push_back(&element);
            }
        }
        if (model.placeholderPartOwners.size() == model.placeholderElements.size())
        {
            for (std::size_t i = 0; i < model.placeholderElements.size(); ++i)
                if (model.placeholderPartOwners[i] < partCount)
                    placeholdersByPart[model.placeholderPartOwners[i]].push_back(
                        &model.placeholderElements[i].second);
        }

        // 连续号 → 真实节点号；越界即查询面与模型口不一致
        bool nodesConsistent = true;
        const auto realIdOf = [&](std::uint32_t cid, native_readers::Id &out) -> bool
        {
            if (cid >= pointCount)
            {
                nodesConsistent = false;
                return false;
            }
            out = model.nodeSourceIds[cid];
            return true;
        };
        // 归类一个单元：可写进单元表，否则按类型计数（查重只针对将写出的单元——04 C-8③）
        const auto add = [&](H3dCellKind kind, long long rid, std::vector<native_readers::Id> &nodes, int part)
        {
            const auto support = native_readers::h3d_classify(kind, nodes.size());
            if (support.writable)
                writable.push_back(ExportElement{rid, part, kind, std::move(nodes)});
            else if (support.config != 0)
                ++skipped.arityBad[kind];
            else
                ++skipped.byKind[kind];
        };

        for (std::size_t pi = 0; pi < partCount; ++pi)
        {
            const bool hasMesh = engineering.blocks[pi].cell_count > 0;
            const bool hasDiscrete = !discretesByPart[pi].empty();
            const bool hasPlaceholder = !placeholdersByPart[pi].empty();
            if (!hasMesh && !hasDiscrete && !hasPlaceholder)
                continue;   // 空部件不占号（buildDirectory 同款）

            const int partId = static_cast<int>(parts.size());
            parts.push_back(ExportPart{engineering.parts[pi].name});

            // 段 1：网格单元（块 cell_ids = 文件序；类型与连接均为截断前的源事实）
            for (const auto &entity : engineering.blocks[pi].cell_ids)
            {
                const std::uint32_t local = entity.local_index;
                if (local >= mesh.cell_count())
                    continue;   // 目录面防御（buildDirectory 同款下标校验）
                std::vector<native_readers::Id> nodes;
                const auto connectivity = mesh.cell_nodes(local);
                nodes.reserve(connectivity.size());
                for (std::size_t k = 0; k < connectivity.size(); ++k)
                {
                    native_readers::Id realId = 0;
                    if (realIdOf(connectivity[k], realId))
                        nodes.push_back(realId);
                }
                add(cellKindOf(mesh.cell_type(local)), static_cast<long long>(entity.source_id), nodes, partId);
            }
            // 段 1.5：部件内重复单元号（未进网格的原样旁路行；节点号即真实号）
            for (const auto &duplicate : model.duplicateCellParts)
            {
                if (duplicate.partIndex != pi)
                    continue;
                for (const auto &row : duplicate.rows)
                {
                    std::vector<native_readers::Id> nodes;
                    nodes.reserve(row.element.nodeIds.size());
                    for (int nodeId : row.element.nodeIds)
                        nodes.push_back(nodeId);
                    add(cellKindOf(row.cellType), static_cast<long long>(row.element.id), nodes, partId);
                }
            }
            // 段 2：0D 离散（不进网格，恒为不支持类型）
            for (const auto *element : discretesByPart[pi])
                add(discreteKindOf(*element), static_cast<long long>(element->identity.source.source_id),
                    std::vector<native_readers::Id>(), partId);
            // 段 3：CY_ 占位（语义未定，如实旁路，恒为不支持类型）
            for (const auto *placeholder : placeholdersByPart[pi])
                add(H3dCellKind::Placeholder, static_cast<long long>(placeholder->id),
                    std::vector<native_readers::Id>(), partId);
        }

        if (!nodesConsistent)
        {
            failure = adapterFailure(U("单元连接引用了节点表之外的节点，查询面与模型口不一致，已拒绝导出"));
            return false;
        }
        // 一致性自检：与结果库目录的部件表逐项比对
        const auto directory = corpus.directoryFor(frame);
        bool consistent = directory && directory->parts.size() == parts.size();
        for (std::size_t k = 0; consistent && k < parts.size(); ++k)
            consistent = directory->parts[k].name == parts[k].name &&
                         directory->parts[k].partId == static_cast<int>(k);
        if (!consistent)
        {
            failure = adapterFailure(U("导出预检的部件表与结果库目录不一致（预检 ") + n(static_cast<qint64>(parts.size())) +
                                      U(" 个部件，结果库 ") +
                                      n(static_cast<qint64>(directory ? directory->parts.size() : 0)) +
                                      U(" 个），查询面与模型口对不上，已拒绝导出"));
            return false;
        }
        return true;
    }

    // ---------------------------------------------------------------------------
    // 位移（04 条件 C-2 / 02 N-18：节点级缺值不补零）
    // ---------------------------------------------------------------------------
    struct DisplacementPlan
    {
        std::string variable;          // 位移变量名（文件内的结果名）
        std::vector<std::string> axes; // 前 3 个非空分量名 = X/Y/Z
        bool blockMode = false;        // 分量名为空：走位移块直读口
    };

    // 按位移装载的同款定位规则与两个读分支（loadDisplacement）统计各轴实际有值的节点，
    // 返回"三分量齐全"的节点数；completeMask（非空时）带回每节点齐全标记，values（非空时）
    // 带回齐全节点的三分量值。结果库的位移缓存在节点级是补零的，不能凭它非空即写——
    // 本函数是那处规则的镜像，两处须同步修改。
    // tick 非空时：每个轴分量查询之后各调一次取消检查点（复审 V-3 第 4 点——一帧三次查询
    // 之间不能有不可取消的空档）；取消以 ExportCancelled 穿出（两处调用方都在其出口处理）。
    // anomalies/anomalyKeys 非空时：查询被兜底接住的未预期异常按 N-38 记一条诊断（行为不变）。
    std::size_t readDisplacement(const postbridge::IValueSource &source, int frame, const DisplacementPlan &plan,
                                 std::size_t nodeCount, std::vector<char> *completeMask,
                                 std::vector<std::array<double, 3>> *values,
                                 const H3dExportTick *tick = nullptr, int frameDone = 0, int frameCount = 0,
                                 QStringList *anomalies = nullptr, std::set<std::string> *anomalyKeys = nullptr)
    {
        const auto checkpoint = [&](bool afterQuery)
        {
            if (tick != nullptr && afterQuery && !pump(*tick, 0, frameDone, frameCount))
                throw ExportCancelled();
        };
        if (completeMask)
            completeMask->assign(nodeCount, 0);
        std::vector<unsigned char> have(nodeCount, 0);   // 该节点已有值的前缀分量数（0..3）
        if (plan.blockMode)
        {
            // 位移块直读：一行即三分量齐全；映射不到连续号的行丢弃（loadDisplacement 同口径）
            std::vector<std::pair<int, MxPostStruct::Vec3>> rows;
            try
            {
                rows = source.readDisplacementBlock(frame);
            }
            catch (const ExportCancelled &)
            {
                throw;
            }
            catch (...)
            {
                rows.clear();
                if (anomalies != nullptr && anomalyKeys != nullptr)
                    noteAnomaly(*anomalies, *anomalyKeys, frame, plan.variable, std::string());
            }
            for (const auto &row : rows)
            {
                if (row.first < 0 || row.first >= static_cast<int>(nodeCount))
                    continue;
                const auto cid = static_cast<std::size_t>(row.first);
                if (have[cid] != 0)
                    continue;
                have[cid] = 3;
                if (values)
                    (*values)[cid] = {row.second.x, row.second.y, row.second.z};
            }
        }
        else
        {
            if (plan.axes.size() < 3)
                return 0;   // 分量不足 3 个：没有节点能三分量齐全
            for (std::size_t k = 0; k < 3; ++k)
            {
                postbridge::MxValueQuery query;
                query.frame = frame;
                query.variable = plan.variable;
                query.component = plan.axes[k];
                postbridge::MxValueBlock block;
                try
                {
                    block = source.query(query);
                }
                catch (const ExportCancelled &)
                {
                    throw;
                }
                catch (...)
                {
                    block = postbridge::MxValueBlock();
                    if (anomalies != nullptr && anomalyKeys != nullptr)
                        noteAnomaly(*anomalies, *anomalyKeys, frame, plan.variable, plan.axes[k]);
                }
                checkpoint(true);   // 每个轴分量查询之后一次检查点（复审 V-3 第 4 点）
                if (!block.ok)
                    continue;   // 该分量取不到：没有节点能三分量齐全
                const std::vector<int> cids = block.continuousIds();
                for (std::size_t i = 0; i < block.entityIds.size(); ++i)
                {
                    const int cid = i < cids.size() ? cids[i] : -1;
                    if (cid < 0 || cid >= static_cast<int>(nodeCount))
                        continue;   // 未映射行丢弃（loadDisplacement 同口径）
                    const auto c = static_cast<std::size_t>(cid);
                    if (have[c] != k)
                        continue;   // 前序分量不全，或同一分量的重复行：不计
                    have[c] = static_cast<unsigned char>(k + 1);
                    if (values)
                        (*values)[c][k] = block.values[i];
                }
            }
        }
        std::size_t complete = 0;
        for (std::size_t c = 0; c < nodeCount; ++c)
        {
            if (have[c] != 3)
                continue;
            ++complete;
            if (completeMask)
                (*completeMask)[c] = 1;
        }
        return complete;
    }

    // ---------------------------------------------------------------------------
    // 云图结果计划（02 ST-3b~3g、C-7 / N-22 三态提示）
    // ---------------------------------------------------------------------------
    struct CloudPlan
    {
        bool isDisplacement = false;          // 云图变量即位移变量：文件只写一次位移矢量（C-3）
        std::string variable;                 // 源变量名
        QString fieldName;                    // 文件内的结果名（复数结果带分量与复部标识，N-14）
        std::vector<std::string> components;  // 该变量在数据源中的分量名（记录原样）
        std::vector<std::string> written;     // 写出的分量：规范分量按 H3D 顺序 / 复数为 1 个
        std::vector<std::string> queries;     // 取数用的分量名（与 written 平行）：值源按登记的显示
                                               // 分量原样匹配（原生源精确、mxdb 源去尾随空白后比较），
                                               // 文件里的占位分量名不能拿来取数
        std::string displayComponent;         // 登记的显示分量（去尾随空白，用于比对）
        std::string displayRaw;               // 登记的显示分量原样（用于取数）
        std::string layer;                    // 登记的层
        std::string complexPart;              // 登记的复部
        bool complex = false;
        int varType = 0;                      // 0 节点位 / 1 单元位
        H3dFieldShape shape = H3dFieldShape::Scalar;
        int canonicalCount = 1;               // 规范分量数 1/3/6
        bool layerUnselected = false;
        bool userCoordHint = false;
        bool engineeringShear = false;       // ST-4e 自洽核对记录的约定（true = 工程剪切，N-36）
        QStringList omittedVonMises;         // von Mises 类派生量名（数据源实际名字，含别名——R6）
        QStringList omittedMagnitudes;
        QStringList omittedInvariants;
        QString otherDerivedDisplay;
    };

    bool isRecordComponent(const std::vector<std::string> &components, const std::string &name)
    {
        const std::string wanted = rtrimmed(name);
        for (const auto &component : components)
            if (rtrimmed(component) == wanted)
                return true;
        return false;
    }

    // 矢量合量的显示名：伪分量 "Mag"/"Mag cos(wt+phase)"（值源 MxValueSource 接受集）与
    // 记录内分量 "Magnitude"；声学三变量的合量伪分量名为 "Pressure"
    // （mPostCorpusUiHelpers.cpp qCompoNamesWithGuiRules 同规则）
    bool isMagnitudeAlias(const std::string &variable, const std::string &component)
    {
        const std::string name = upperAscii(rtrimmed(component));
        if (name == "MAG" || name == "MAGNITUDE" || name == "MAG COS(WT+PHASE)")
            return true;
        if (name == "PRESSURE")
            return variable == "AcousticPress" || variable == "AcousticPress_dB" || variable == "AcousticGPA";
        return false;
    }

    // 某名字是否属库的默认可再生白名单（不另抄清单：拿库的 h3d_field_plan 对"规范分量 +
    // 该名字"做一次判定）
    bool isRegenerableDerived(H3dFieldShape shape, const std::string &name)
    {
        std::vector<std::string> probe;
        if (shape == H3dFieldShape::Tensor)
            probe = {"XX", "YY", "ZZ", "XY", "YZ", "ZX"};
        else if (shape == H3dFieldShape::Vector)
            probe = {"X", "Y", "Z"};
        else
            return false;
        probe.push_back(name);
        const auto plan = native_readers::h3d_field_plan(probe);
        return plan.shape == shape &&
               std::find(plan.omitted.begin(), plan.omitted.end(), name) != plan.omitted.end();
    }

    // 复部取值 → N-14 的 ASCII 标识。本产品复部下拉串（mPost3DResult.cpp："实部/虚部/
    // 幅值/相位"）与值源接受集的英文别名（MxValueSource.cpp:390-405：Real/Img/Amplitude/
    // Phase、空=缺省实部）同表；不在接受集 = 取不到值。
    bool complexPartTag(const std::string &part, const char *&tag)
    {
        if (part.empty() || part == "实部" || part == "Real")
        {
            tag = "Real";
            return true;
        }
        if (part == "虚部" || part == "Img")
        {
            tag = "Imag";
            return true;
        }
        if (part == "幅值" || part == "Amplitude")
        {
            tag = "Magnitude";
            return true;
        }
        if (part == "相位" || part == "Phase")
        {
            tag = "Phase";
            return true;
        }
        return false;
    }

    // 某派生分量名是否属"von Mises"提示类（R6 / 复审 V-2 第 4 点：提示里的分量名写数据源
    // 里的实际名字——vonMises 与经证据纳入白名单的别名 Mises 同类；匹配规则同库白名单：
    // 去首尾空白、ASCII 大小写无关）
    bool isVonMisesName(const std::string &component)
    {
        const std::string name = upperAscii(rtrimmed(component));
        return name == "VONMISES" || name == "MISES";
    }

    // ST-3b~3g：云图变量可导出性。返回 false = 拒绝（failure 已填）。
    bool planCloud(const postbridge::PostCorpus &corpus, const H3dExportRequest &request,
                   const postbridge::FrameMetadata *metadata, const std::string *displacementVariable,
                   CloudPlan &cloud, H3dExportFailure &failure)
    {
        // 快照取当前帧登记的值选择（点击时刻屏幕所见的变量/分量/层/复部/数据位）
        const auto *selection = corpus.valueSelectionFor(request.currentFrame);
        if (!selection || selection->variable.empty())
        {
            failure = adapterFailure(U("视口已开启云图，但结果库未登记当前帧的云图变量，无法确定导出内容"));
            return false;
        }
        if (selection->useCornerData || request.useCornerData)
        {
            failure = makeFailure(H3dExportCode::CornerData);   // ST-3b（N-7：调用方仅在开云图时请求）
            return false;
        }
        const auto *entry = findVariable(metadata, selection->variable);
        if (!entry)
        {
            failure = adapterFailure(U("当前云图变量「") + QString::fromStdString(selection->variable) +
                                     U("」不在当前帧的结果元数据中，无法导出"));
            return false;
        }
        cloud.variable = entry->name;
        cloud.components = entry->compoNames;
        cloud.displayComponent = rtrimmed(selection->component);
        cloud.displayRaw = selection->component;
        cloud.layer = selection->layer;
        cloud.complexPart = selection->complexPart;
        cloud.varType = entry->varType;
        if ((entry->varType != 0 && entry->varType != 1) || (selection->varType != 0 && selection->varType != 1))
        {
            failure = makeFailure(H3dExportCode::GlobalLocation);   // ST-3c
            failure.variable = QString::fromStdString(cloud.variable);
            return false;
        }
        bool complex = !cloud.complexPart.empty();
        for (std::size_t i = 0; i < entry->compoNames.size() && i < entry->compoComplex.size(); ++i)
            complex = complex || entry->compoComplex[i] != 0;
        cloud.complex = complex;
        cloud.userCoordHint =
            selection->trackCoord ||
            (!selection->coordinateSystem.empty() && selection->coordinateSystem != "Global");

        // 层变量未选层：按数据源区分（02 N-16 / 04 S-5）——原生格式源的空层查询 = 跨层平均，
        // 即界面当前显示值，按无层场写出并提示；mxdb 值源对空层查询报错、取不到显示值，拒绝
        std::size_t layerTotal = 0;
        for (int count : entry->layerCounts)
            layerTotal += static_cast<std::size_t>(count > 0 ? count : 0);
        if ((layerTotal > 0 || !entry->layerNames.empty()) && rtrimmed(cloud.layer).empty())
        {
            const auto *source = corpus.valueSourceFor(request.currentFrame);
            if (dynamic_cast<const postbridge::NativeValueSource *>(source) != nullptr)
            {
                cloud.layerUnselected = true;
            }
            else
            {
                failure = makeFailure(H3dExportCode::LayerNotSelected);   // ST-3f
                failure.variable = QString::fromStdString(cloud.variable);
                return false;
            }
        }

        // 云图变量即位移变量：文件只写一次位移矢量（C-3）；合位移由位移矢量承载（C-7）
        if (displacementVariable != nullptr && *displacementVariable == cloud.variable)
        {
            cloud.isDisplacement = true;
            cloud.shape = H3dFieldShape::Vector;
            cloud.canonicalCount = 3;
            if (!cloud.displayComponent.empty() &&
                !isRecordComponent(cloud.components, cloud.displayComponent))
            {
                if (isMagnitudeAlias(cloud.variable, cloud.displayComponent))
                    cloud.omittedMagnitudes.append(QString::fromStdString(cloud.displayComponent));
                else
                    cloud.otherDerivedDisplay = QString::fromStdString(cloud.displayComponent);
            }
            return true;
        }

        if (cloud.complex)
        {
            // 复数结果只写当前显示的"分量 × 复部"标量场；显示的是派生量则拒绝（ST-3g）
            const std::string display = rtrimmed(cloud.displayComponent);
            const char *tag = nullptr;
            if (!display.empty() && !isRecordComponent(cloud.components, display))
            {
                failure = makeFailure(H3dExportCode::ComplexDerived);
                failure.variable = QString::fromStdString(cloud.variable);
                failure.displayComponent = QString::fromStdString(display);
                return false;
            }
            if (!complexPartTag(cloud.complexPart, tag))
            {
                failure = adapterFailure(U("复数结果「") + QString::fromStdString(cloud.variable) +
                                         U("」当前复部取值不在支持的范围（实部/虚部/幅值/相位），无法导出"));
                return false;
            }
            // N-14：【变量名】 - 【分量名】 (【复部标识】)；变量本身是标量时省略分量名
            std::string name = cloud.variable;
            cloud.written.push_back(kScalarComponent);
            cloud.queries.push_back(display.empty() ? std::string() : cloud.displayRaw);
            if (!display.empty())
            {
                cloud.written.back() = display;
                name += " - " + display;
            }
            name += std::string(" (") + tag + ")";
            cloud.fieldName = QString::fromStdString(name);
            cloud.shape = H3dFieldShape::Scalar;
            cloud.canonicalCount = 1;
            return true;
        }

        if (cloud.components.size() <= 1)
        {
            // 标量：文件以变量名承载，分量名不落盘；取数用登记的显示分量（界面就是用它取到
            // 显示值的），未登记分量名时用记录内的唯一分量名，记录内也没有则按无分量表的单
            // 标量查（值为空的分量名只对这种变量合法）
            const std::string display = rtrimmed(cloud.displayComponent);
            cloud.written.push_back(cloud.components.empty() || cloud.components.front().empty()
                                        ? std::string(kScalarComponent)
                                        : cloud.components.front());
            cloud.queries.push_back(!display.empty() ? cloud.displayRaw
                                                     : cloud.components.empty() ? std::string()
                                                                                 : cloud.components.front());
            cloud.shape = H3dFieldShape::Scalar;
            cloud.canonicalCount = 1;
            return true;
        }

        // 多分量：按名识别规范分量（三态判定与可再生白名单均由库持有）
        const auto plan = native_readers::h3d_field_plan(cloud.components);
        if (plan.shape == H3dFieldShape::Unsupported && plan.rejected.empty())
        {
            failure = makeFailure(H3dExportCode::UnrecognizedComponents);   // ST-3d
            failure.variable = QString::fromStdString(cloud.variable);
            failure.components = toQStringList(cloud.components);
            failure.count = static_cast<int>(cloud.components.size());
            return false;
        }
        if (!plan.rejected.empty())
        {
            failure = makeFailure(H3dExportCode::UnregenerableComponents);   // ST-3e
            failure.variable = QString::fromStdString(cloud.variable);
            failure.rejectedComponents = toQStringList(plan.rejected);
            return false;
        }
        cloud.shape = plan.shape;
        cloud.canonicalCount = static_cast<int>(plan.selected.size());
        for (std::size_t index : plan.selected)
        {
            cloud.written.push_back(cloud.components[index]);
            cloud.queries.push_back(cloud.components[index]);   // 记录内的原名
        }

        // 省略的可再生派生分量 → 三种如实表述的事实（02 §3.5）
        const bool tensor = plan.shape == H3dFieldShape::Tensor;
        for (const auto &omitted : plan.omitted)
        {
            if (tensor && isVonMisesName(omitted))
                cloud.omittedVonMises.append(QString::fromStdString(omitted));
            else if (tensor)
                cloud.omittedInvariants.append(QString::fromStdString(omitted));
            else
                cloud.omittedMagnitudes.append(QString::fromStdString(omitted));
        }
        // 显示量不是记录内分量（显示层由规范分量即时计算的量）
        const std::string display = rtrimmed(cloud.displayComponent);
        if (!display.empty() && !isRecordComponent(cloud.components, display))
        {
            if (!tensor && isMagnitudeAlias(cloud.variable, display))
                cloud.omittedMagnitudes.append(QString::fromStdString(display));
            else if (tensor && isVonMisesName(display))
                cloud.omittedVonMises.append(QString::fromStdString(display));
            else if (isRegenerableDerived(plan.shape, display))
            {
                if (tensor)
                    cloud.omittedInvariants.append(QString::fromStdString(display));
                else
                    cloud.omittedMagnitudes.append(QString::fromStdString(display));
            }
            else
            {
                cloud.otherDerivedDisplay = QString::fromStdString(display);
            }
        }
        return true;
    }

    // ---------------------------------------------------------------------------
    // 导出计划：预检与写出共用（写出阶段重建一次，不重做位移行数探测）
    // ---------------------------------------------------------------------------
    struct ExportPlan
    {
        std::shared_ptr<postbridge::PostCorpus> corpus;
        const postbridge::MxPostModel *model = nullptr;
        QString caseName;
        std::vector<int> frames;
        std::size_t nodeCount = 0;
        std::vector<ExportPart> parts;
        std::vector<ExportElement> writable;
        SkipCounts skipped;
        std::vector<H3dSkipTypeRow> skipRows;
        qint64 elementCount = 0;        // 结果库内单元总数（可写 + 不支持）
        qint64 lineElementCount = 0;
        QStringList ignoredTypeNames;
        bool hasDisplacement = false;
        DisplacementPlan displacement;
        bool hasCloud = false;
        CloudPlan cloud;
        std::shared_ptr<H3dPreflightCache> cache;   // 预检缓存（N-37 / 复审 V-4；预算内才建）
        // —— 仅预检阶段填充 ——
        int displacementEmptyFrames = 0;
        int dispMissingFrames = 0;
        qint64 dispMissingNodes = 0;
        // —— 值源异常诊断（N-38；预检与写出两个阶段共用一份"变量 × 分量"去重集）——
        QStringList anomalies;
        std::set<std::string> anomalyKeys;
        int anomalySent = 0;               // 已随检查点带回的诊断条数
    };

    // 检查点 + 异常诊断增量（进度带回自上次检查点以来新发生的诊断——N-38 即时输出）
    bool pumpPlan(ExportPlan &plan, const H3dExportTick &tick, int stage, int frameDone, int frameCount)
    {
        QStringList delta;
        while (plan.anomalySent < plan.anomalies.size())
            delta.append(plan.anomalies.at(plan.anomalySent++));
        return pump(tick, stage, frameDone, frameCount, delta.isEmpty() ? nullptr : &delta);
    }

    // ---------------------------------------------------------------------------
    // ST-4e：派生分量省略前的数值自洽核对（02 N-31 v0.7 / 复审 V-1）
    // ---------------------------------------------------------------------------
    // 云图一个分量的取数（值源即席读，坐标系维留空 = 文件坐标系原值——「暂定 7」/ N-12）。
    // anomalies 非空时：被兜底接住的未预期异常按 N-38 记一条诊断（行为仍是按"取不到值"
    // 处理、不补零——复审 SB-7）。
    bool queryCloudComponent(const postbridge::IValueSource &source, int frame, const CloudPlan &cloud,
                             const std::string &component, postbridge::MxValueBlock &block,
                             QStringList *anomalies = nullptr, std::set<std::string> *anomalyKeys = nullptr)
    {
        postbridge::MxValueQuery query;
        query.frame = frame;
        query.variable = cloud.variable;
        query.component = component;
        query.layer = cloud.layer;
        query.complexPart = cloud.complexPart;
        try
        {
            block = source.query(query);
        }
        catch (const ExportCancelled &)
        {
            throw;
        }
        catch (...)
        {
            block = postbridge::MxValueBlock();
            if (anomalies != nullptr && anomalyKeys != nullptr)
                noteAnomaly(*anomalies, *anomalyKeys, frame, cloud.variable, component);
        }
        return block.ok;
    }

    // 范围 = 导出范围首帧、全部将被省略的派生分量（只查首帧是采样口径——01 6.1 K-3/K-4）。
    // 剪切约定只能由数值判定（取数面没有约定字段）：对每个实体、每个被省略分量，分别在
    // 张量剪切（H0）与工程剪切（H1）约定下由 6 个规范分量重算（判定公式与容差在
    // h3dCheckInvariant 纯函数里，审计模式 --invariants 调同一实现）。某一约定下全部被
    // 省略分量在全部可比较实体上自洽即通过并记录该约定（两者都成立记 H0——剪切可忽略）；
    // 两种都不自洽 → 整变量拒绝（ST-4e），任一被省略分量不自洽即拒绝，不得只省略自洽分量。
    // 首帧 6 个规范分量的值块在预算内缓存给写出复用（复审 V-4，与位移缓存同一预算计量）。
    // 返回 false = 拒绝或取消（failure 已填）。
    bool checkDerivedConsistency(const H3dExportRequest &request, ExportPlan &plan, const H3dExportTick &tick,
                                 H3dExportFailure &failure)
    {
        const CloudPlan &cloud = plan.cloud;
        const int frame = plan.frames.front();
        const int total = static_cast<int>(plan.frames.size());
        const auto *metadata = plan.corpus->metadataFor(frame);
        const auto *source = plan.corpus->valueSourceFor(frame);
        const std::size_t ncomp = cloud.queries.size() >= 6 ? std::size_t{6} : cloud.queries.size();

        // 首帧规范分量的值块（实体号原样 + 连续号映射 + 值）
        std::vector<std::vector<long long>> blockIds(ncomp);
        std::vector<std::vector<int>> blockCids(ncomp);
        std::vector<std::vector<double>> blockValues(ncomp);
        std::unordered_map<long long, std::array<double, 6>> canonical;
        std::unordered_map<long long, unsigned char> haveMask;
        bool canonicalReadable = source != nullptr;
        for (std::size_t k = 0; k < ncomp && canonicalReadable; ++k)
        {
            postbridge::MxValueBlock block;
            const bool ok = queryCloudComponent(*source, frame, cloud, cloud.queries[k], block,
                                                &plan.anomalies, &plan.anomalyKeys);
            // ST-4e 每次查询之后各调一次取消检查点（复审 V-3 第 4 点）
            if (!pumpPlan(plan, tick, 0, 0, total))
            {
                failure = makeFailure(H3dExportCode::Cancelled);
                return false;
            }
            if (!ok)
            {
                canonicalReadable = false;   // 规范分量取不到：没有可比较实体，不做判定
                break;
            }
            blockIds[k] = block.entityIds;
            blockCids[k] = block.continuousIds();
            blockValues[k] = block.values;
        }
        if (canonicalReadable)
        {
            for (std::size_t i = 0; i < blockIds[0].size(); ++i)
                canonical[blockIds[0][i]] = {};
            for (std::size_t k = 0; k < ncomp; ++k)
            {
                for (std::size_t i = 0; i < blockIds[k].size(); ++i)
                {
                    const auto found = canonical.find(blockIds[k][i]);
                    if (found == canonical.end())
                        continue;   // 首分量没有该实体：分量不齐，不比较
                    found->second[k] = blockValues[k][i];
                    haveMask[blockIds[k][i]] |= static_cast<unsigned char>(1u << k);
                }
            }
        }

        // 预算内的首帧规范分量缓存（复审 V-4：与位移缓存同一预算计量；块字节 ≈ 实体数 ×
        // (实体号 8 + 连续号 4 + 值 8)）
        if (canonicalReadable && request.cacheBudgetBytes > 0)
        {
            if (!plan.cache)
                plan.cache = std::make_shared<H3dPreflightCache>();
            for (std::size_t k = 0; k < ncomp; ++k)
            {
                const qint64 bytes = static_cast<qint64>(blockIds[k].size()) * 20 + 64;
                if (plan.cache->bytes + bytes > request.cacheBudgetBytes)
                    continue;   // 超出预算的部分不缓存：写出按原路径重读，行为与产物不变
                H3dValueCacheBlock entry;
                entry.frame = frame;
                entry.variable = cloud.variable;
                entry.component = cloud.queries[k];
                entry.entityIds = blockIds[k];
                entry.continuousIds = blockCids[k];
                entry.values = blockValues[k];
                plan.cache->cloud.push_back(std::move(entry));
                plan.cache->bytes += bytes;
            }
        }

        // 逐被省略分量在两种约定下核对（纯函数 h3dCheckInvariant——审计模式调同一实现）
        bool h0AllOk = true;
        bool h1AllOk = true;
        QStringList mismatched;
        bool anyCompared = false;
        const QStringList checkComponents = cloud.omittedVonMises + cloud.omittedInvariants;
        for (const QString &name : checkComponents)
        {
            const std::string component = name.toStdString();
            H3dInvariantVerdict h0;
            H3dInvariantVerdict h1;
            if (source != nullptr)
            {
                postbridge::MxValueBlock block;
                const bool ok = queryCloudComponent(*source, frame, cloud, component, block,
                                                    &plan.anomalies, &plan.anomalyKeys);
                if (!pumpPlan(plan, tick, 0, 0, total))
                {
                    failure = makeFailure(H3dExportCode::Cancelled);
                    return false;
                }
                if (ok)
                {
                    std::vector<H3dInvariantRow> rows;
                    rows.reserve(block.entityIds.size());
                    for (std::size_t i = 0; i < block.entityIds.size(); ++i)
                    {
                        const auto found = canonical.find(block.entityIds[i]);
                        if (found == canonical.end() || haveMask[block.entityIds[i]] != 0x3F)
                            continue;   // 规范分量不齐的实体不比较（N-31 ⑤：只比较都有值的实体）
                        H3dInvariantRow row;
                        for (int c = 0; c < 6; ++c)
                            row.canonical[c] = found->second[static_cast<std::size_t>(c)];
                        row.stored = block.values[i];
                        rows.push_back(row);
                    }
                    if (h3dCheckInvariant(component.c_str(), rows, h0, h1))
                    {
                        anyCompared = anyCompared || h0.compared > 0 || h1.compared > 0;
                        if (h0.mismatched != 0)
                            h0AllOk = false;
                        if (h1.mismatched != 0)
                            h1AllOk = false;
                        if (h0.mismatched != 0 && h1.mismatched != 0)
                            mismatched.append(name);
                    }
                }
            }
        }
        // 没有可比较实体时不做判定（N-31 ⑤）——记 H0、放行
        if (anyCompared)
        {
            if (h0AllOk)
            {
                plan.cloud.engineeringShear = false;   // H0 成立（含 H0、H1 同时成立——剪切可忽略，记 H0）
                return true;
            }
            if (h1AllOk)
            {
                plan.cloud.engineeringShear = true;    // 仅 H1 成立：工程剪切（N-36）
                return true;
            }
        }
        else
        {
            plan.cloud.engineeringShear = false;
            return true;
        }

        // 两种约定都不自洽 → ST-4e 整变量拒绝。【派生量名】只列不自洽的分量
        failure = makeFailure(H3dExportCode::InvariantMismatch);
        failure.variable = QString::fromStdString(cloud.variable);
        failure.mismatchedComponents = mismatched;
        // "节点平均类"不按名字判定（N-31 ⑥）：同帧元数据里存在单元位张量变量、且其 6 个
        // 规范分量名集合与本变量相同 → 形态 (a)（写明该单元变量名）；找不到 → 形态 (b)
        QString elementVariable;
        if (metadata != nullptr)
        {
            std::set<std::string> wanted;
            for (const auto &name : cloud.written)
                wanted.insert(rtrimmed(name));
            for (const auto &variable : metadata->variables)
            {
                if (variable.varType != 1)
                    continue;
                const auto other = native_readers::h3d_field_plan(variable.compoNames);
                if (other.shape != H3dFieldShape::Tensor)
                    continue;
                std::set<std::string> names;
                for (std::size_t index : other.selected)
                    names.insert(rtrimmed(variable.compoNames[index]));
                if (names == wanted)
                {
                    elementVariable = QString::fromStdString(variable.name);
                    break;
                }
            }
        }
        failure.nodeAverageConfirmed = !elementVariable.isEmpty();
        failure.elementVariable = elementVariable;
        return false;
    }


    // 02 ST-1 / ST-3 / ST-4 / ST-6 / ST-10f（适配层部分）。probe=true 时核对范围内各帧位移
    // 的实际行数（ST-4c，需读文件，只在预检做一次）。返回 false = 拒绝或取消。
    bool buildPlan(const H3dExportRequest &request, bool probe, const H3dExportTick &tick, ExportPlan &plan,
                   H3dExportFailure &failure)
    {
        // ST-1：取视口绑定的结果库（登记表按名领取；空名=首条）
        plan.corpus = std::static_pointer_cast<postbridge::PostCorpus>(findPostBridgeSession(request.postName));
        if (!plan.corpus || plan.corpus->modelFor(1) == nullptr)
        {
            failure = makeFailure(H3dExportCode::NoResult);
            return false;
        }
        const auto &corpus = *plan.corpus;

        // ST-3a：派生工况（当前帧，或帧集合里任一帧）
        if (corpus.isDerivedFrame(request.currentFrame))
        {
            failure = makeFailure(H3dExportCode::DerivedCase);
            return false;
        }
        for (int frame : request.frameIds)
        {
            if (corpus.isDerivedFrame(frame))
            {
                failure = makeFailure(H3dExportCode::DerivedCase);
                return false;
            }
        }

        // ST-3b~3g：云图变量的结果类检查（先于确认框——02 C-5）
        const auto *currentMetadata = corpus.metadataFor(request.currentFrame);
        const auto *currentDisplacement = displacementVariableOf(currentMetadata);
        if (request.includeCloud)
        {
            plan.hasCloud = planCloud(corpus, request, currentMetadata,
                                      currentDisplacement ? &currentDisplacement->name : nullptr, plan.cloud,
                                      failure);
            if (!plan.hasCloud)
                return false;
        }

        // ST-4：帧集合校验（帧集合只由面板算，本层不重算工况分组）
        if (request.frameIds.empty())
        {
            failure = makeFailure(H3dExportCode::NoFrames);   // ST-4a
            failure.frameDomainSpecified = request.frameDomainSpecified;
            failure.frameDomainFirst = request.frameDomainFirst;
            failure.frameDomainLast = request.frameDomainLast;
            return false;
        }
        const int fileFrames = corpus.frameCount();
        const postbridge::MxPostModel *firstModel = nullptr;
        QString caseName;
        bool displacementPlanned = false;
        for (std::size_t i = 0; i < request.frameIds.size(); ++i)
        {
            const int frame = request.frameIds[i];
            if (i > 0 && frame <= request.frameIds[i - 1])
            {
                failure = adapterFailure(U("导出帧集合未按帧号严格升序排列，无法导出"));
                return false;
            }
            if (frame < 1 || frame > fileFrames)
            {
                failure = adapterFailure(U("导出帧集合含非文件帧（") + frameAt(frame) + U("），无法导出"));
                return false;
            }
            const auto *metadata = corpus.metadataFor(frame);
            const auto *model = corpus.modelFor(frame);
            if (!metadata || !model)
            {
                failure = adapterFailure(frameAt(frame) + U("缺少帧元数据或网格模型，无法导出"));
                return false;
            }
            const QString frameCase = QString::fromStdString(metadata->caseName);
            if (caseName.isEmpty())
                caseName = frameCase;
            else if (caseName != frameCase)
            {
                failure = adapterFailure(U("导出帧集合跨工况（") + caseName + U(" / ") + frameCase +
                                         U("），无法导出"));
                return false;
            }
            plan.frames.push_back(frame);
            // ST-4d：各帧治理模型须与首帧同一个（连续号到节点的映射才一致）
            if (!firstModel)
            {
                firstModel = model;
                plan.model = model;
            }
            else if (model != firstModel)
            {
                failure = makeFailure(H3dExportCode::MeshMismatch);
                return false;
            }
            // 位移：范围内各帧的位移变量须同名同轴（同一文件内一个位移场的形态须固定）
            const auto *variable = displacementVariableOf(metadata);
            if (!variable)
                continue;
            const auto axes = displacementAxesOf(*variable);
            if (!displacementPlanned)
            {
                displacementPlanned = true;
                plan.hasDisplacement = true;
                plan.displacement.variable = variable->name;
                plan.displacement.axes = axes;
                plan.displacement.blockMode = axes.empty();
            }
            if (variable->name != plan.displacement.variable || axes != plan.displacement.axes ||
                (currentDisplacement != nullptr && currentDisplacement->name != variable->name))
            {
                failure = adapterFailure(U("导出范围内的位移变量不一致（") +
                                         QString::fromStdString(variable->name) + U("），无法导出"));
                return false;
            }
        }
        plan.caseName = caseName;

        // ST-4b：导出件至少含一个结果场
        if (!request.includeCloud && !plan.hasDisplacement)
        {
            failure = makeFailure(H3dExportCode::NoResultField);
            return false;
        }

        // 预检首检查点（02 v0.7 / 复审 V-3 第 1 点）：ST-3 与 ST-4a/4b/4d（均为元数据级、
        // 瞬时）通过之后、任何读文件的动作之前恒调一次——面板在此创建并显示进度窗口
        //（时间戳与拟定文件名在此刻取定，预检与取消全程都在窗口与取消之下）
        if (!pumpPlan(plan, tick, 0, 0, static_cast<int>(plan.frames.size())))
        {
            failure = makeFailure(H3dExportCode::Cancelled);
            return false;
        }

        // ST-6：单元预检（按源真实类型）
        if (!buildModelTable(*plan.model, corpus, plan.frames.front(), plan.parts, plan.writable, plan.skipped,
                             failure))
            return false;
        plan.nodeCount = plan.model->mesh->point_count();
        for (const auto &item : plan.skipped.byKind)
            plan.elementCount += item.second;
        for (const auto &item : plan.skipped.arityBad)
            plan.elementCount += item.second;
        plan.elementCount += static_cast<qint64>(plan.writable.size());
        plan.skipRows = skipRowsOf(plan.skipped);
        for (const auto &element : plan.writable)
            if (element.kind == H3dCellKind::Line2)
                ++plan.lineElementCount;
        // 导入时已忽略的单元类型名（mxdb 桥旁路 unsupportedTypeNames；原生源不可达=空）
        for (const auto &name : plan.model->unsupportedTypeNames)
        {
            const QString typeName = QString::fromStdString(name).trimmed();
            if (!typeName.isEmpty() && !plan.ignoredTypeNames.contains(typeName))
                plan.ignoredTypeNames.append(typeName);
        }
        if (plan.writable.empty())
        {
            failure = makeFailure(H3dExportCode::AllElementsUnsupported);   // ST-6a
            failure.count = static_cast<int>(std::min<qint64>(plan.elementCount, 2147483647LL));
            failure.skipped = plan.skipRows;
            return false;
        }

        // ST-10f 的编号预判已删除（02 v0.7 复审 V-6 第 4 点 / R11）：超出 32 位、重复、非正
        // 由库在打开输出文件之前拒收，中文原因经 H3dWriteError::detail() 原样带回（适配层
        // 自己预判分不出是哪一种，且会把"重复"误报成"超出 32 位"）。代价是这类缺陷数据要
        // 先走完预检读取才被拒——库预检先于打开输出文件，不产生文件。

        // ST-4c：位移行数核对（预检一次；写出阶段按同一规则取数）。预检读到的位移保留为
        // 紧凑缓存（02 N-37 / 复审 V-4：每帧"齐全节点连续号 uint32 + 三分量 float32"，
        // 16 字节每节点每帧），预算内留给写出阶段复用——写出命中缓存不再查值源
        if (probe && plan.hasDisplacement)
        {
            auto cache = std::make_shared<H3dPreflightCache>();
            if (request.cacheBudgetBytes > 0)
            {
                const qint64 estimate = 16LL * static_cast<qint64>(plan.nodeCount) *
                                        static_cast<qint64>(plan.frames.size());
                if (estimate <= request.cacheBudgetBytes)
                {
                    cache->displacement.resize(plan.frames.size());
                    cache->bytes += estimate;
                }
            }
            std::vector<char> everMissing(plan.nodeCount, 0);
            std::vector<char> mask;
            std::vector<std::array<double, 3>> values(plan.nodeCount, {0.0, 0.0, 0.0});
            const int total = static_cast<int>(plan.frames.size());
            for (std::size_t i = 0; i < plan.frames.size(); ++i)
            {
                const int frame = plan.frames[i];
                const auto *source = corpus.valueSourceFor(frame);
                mask.clear();
                const bool collectValues = !cache->displacement.empty();
                const std::size_t complete =
                    source ? readDisplacement(*source, frame, plan.displacement, plan.nodeCount, &mask,
                                              collectValues ? &values : nullptr,
                                              &tick, static_cast<int>(i), total,
                                              &plan.anomalies, &plan.anomalyKeys)
                           : 0;
                if (complete == 0)
                {
                    ++plan.displacementEmptyFrames;   // 整帧取不到位移：不补零、不省略该帧
                }
                else
                {
                    if (complete < plan.nodeCount)
                    {
                        ++plan.dispMissingFrames;
                        for (std::size_t c = 0; c < plan.nodeCount; ++c)
                            if (!mask[c])
                                everMissing[c] = 1;   // 去重：跨帧并集
                    }
                    if (collectValues)
                    {
                        // 紧凑缓存：齐全节点连续号 + float32 三分量（写出按同一集合组装，
                        // float→double 精确还原，产物逐字节一致）
                        H3dDisplacementCacheFrame &entry = cache->displacement[i];
                        entry.nodes.reserve(complete);
                        entry.values.reserve(complete * 3);
                        for (std::size_t c = 0; c < plan.nodeCount; ++c)
                        {
                            if (!mask[c])
                                continue;
                            entry.nodes.push_back(static_cast<std::uint32_t>(c));
                            for (int axis = 0; axis < 3; ++axis)
                                entry.values.push_back(static_cast<float>(values[c][static_cast<std::size_t>(axis)]));
                        }
                    }
                }
                // 每完成一帧推进一格（02 v0.7 确定态预检进度；帧内的查询检查点已在
                // readDisplacement 逐轴调用过）
                if (!pumpPlan(plan, tick, 0, static_cast<int>(i) + 1, total))
                {
                    failure = makeFailure(H3dExportCode::Cancelled);
                    return false;
                }
            }
            if (plan.displacementEmptyFrames > 0)
            {
                failure = makeFailure(H3dExportCode::DisplacementFrameEmpty);
                failure.count = plan.displacementEmptyFrames;
                return false;
            }
            plan.dispMissingNodes = std::count(everMissing.begin(), everMissing.end(), 1);
            if (cache->bytes > 0)
                plan.cache = cache;   // 预算内才带回缓存；预算 0 / 超限 = 无缓存（写出按原路径重读）
        }

        // ST-4e：派生分量省略前的数值自洽核对（02 N-31 v0.7 / 复审 V-1）。在进度窗口之下、
        // 先于确认框（C-5 不变）；只查导出范围首帧、全部将被省略的派生分量
        if (probe && plan.hasCloud && !plan.cloud.isDisplacement && plan.cloud.shape == H3dFieldShape::Tensor &&
            (!plan.cloud.omittedVonMises.isEmpty() || !plan.cloud.omittedInvariants.isEmpty()))
        {
            if (!checkDerivedConsistency(request, plan, tick, failure))
                return false;
        }
        return true;
    }

    // ---------------------------------------------------------------------------
    // 取数组装与库写出（02 ST-9 / ST-10）
    // ---------------------------------------------------------------------------
    struct WriteContext
    {
        ExportPlan &plan;                            // 非 const：pumpPlan 带回诊断增量、记录异常
        const H3dExportTick &tick;
        std::shared_ptr<H3dPreflightCache> cache;    // 预检缓存（N-37 / 复审 V-4；null = 未缓存）
        std::vector<long long> writableIds;          // 升序；将写出的单元号（单元域结果行归属判定，
                                                     // 二分——深度审查 EA-3：替代哈希集，约 10× 内存差）
        H3dExportFailure failure;                    // 取数阶段本层检出的失败
        qint64 unexportedElementRows = 0;
        int cloudMissingFrames = 0;
        qint64 cloudMissingEntities = 0;
        // —— 每帧复用缓冲（深度审查 EA-2：assign/clear 只清值、容量保留，避免大模型
        //    逐帧的大块分配与缺页；作用域仅 fetchFrame）——
        std::vector<std::array<double, 3>> dispValues;      // 位移取数工作缓冲（缓存未命中路径）
        std::vector<char> dispCompleteMask;                 // 位移"三分量齐全"掩码
        std::vector<int> rowOfNode;                         // 节点域：连续号 → 结果行
        std::unordered_map<long long, int> rowOfElement;    // 单元域：真实单元号 → 结果行
        std::vector<long long> rowIds;                      // 结果行实体号
        std::vector<double> rowValues;                      // 结果行值（行主序：实体 × 分量）
        std::vector<unsigned char> rowFilled;               // 该行已有值的分量数
    };

    // 供给第 index 帧（0 起）。库对每帧恰调用一次；本函数即帧间检查点：帧首与每个分量
    // 取数后各泵一次，取消请求以 ExportCancelled 穿出库（见文件头注）。
    bool fetchFrame(WriteContext &context, std::size_t index, native_readers::Frame &out)
    {
        ExportPlan &plan = context.plan;
        const int total = static_cast<int>(plan.frames.size());
        const int done = static_cast<int>(index);
        if (!pumpPlan(plan, context.tick, 1, done, total))
            throw ExportCancelled();

        const int frame = plan.frames[index];
        const auto *metadata = plan.corpus->metadataFor(frame);
        const auto *source = plan.corpus->valueSourceFor(frame);
        if (!metadata || !source)
        {
            context.failure = adapterFailure(frameAt(frame) + U("的元数据或值源不可用，无法取数"));
            return false;
        }

        // —— 位移：三分量齐全的节点才写位移行（不补零，02 N-18）——
        if (plan.hasDisplacement && displacementVariableOf(metadata) != nullptr)
        {
            bool handled = false;
            if (context.cache && index < context.cache->displacement.size())
            {
                // 命中预检缓存（02 N-37 / 复审 V-4）：不再查值源；float→double 精确还原，
                // 库的数值校验与写出不变、产物逐字节一致。entry 空 = 该帧整帧无值（与
                // 预检判定一致，ST-4c 已拒，此处防御）
                handled = true;
                const H3dDisplacementCacheFrame &entry = context.cache->displacement[index];
                if (!entry.nodes.empty())
                {
                    native_readers::Field field;
                    field.name = plan.displacement.variable;
                    field.location = "nodal";
                    field.components = {"X", "Y", "Z"};   // 轴名按位对应（位移装载同款前三分量口径）
                    field.ids.reserve(entry.nodes.size());
                    field.values.reserve(entry.values.size());
                    for (std::size_t r = 0; r < entry.nodes.size(); ++r)
                    {
                        field.ids.push_back(plan.model->nodeSourceIds[entry.nodes[r]]);
                        for (int axis = 0; axis < 3; ++axis)
                            field.values.push_back(static_cast<double>(entry.values[r * 3 + static_cast<std::size_t>(axis)]));
                    }
                    out.fields.push_back(std::move(field));
                }
            }
            std::size_t complete = 0;
            if (!handled)
            {
                const double nan = std::numeric_limits<double>::quiet_NaN();
                context.dispValues.assign(plan.nodeCount, {nan, nan, nan});
                context.dispCompleteMask.assign(plan.nodeCount, 0);
                complete = readDisplacement(*source, frame, plan.displacement, plan.nodeCount,
                                            &context.dispCompleteMask, &context.dispValues,
                                            &context.tick, done, total,
                                            &plan.anomalies, &plan.anomalyKeys);
                if (!pumpPlan(plan, context.tick, 1, done, total))
                    throw ExportCancelled();
                if (complete > 0)
                {
                    native_readers::Field field;
                    field.name = plan.displacement.variable;
                    field.location = "nodal";
                    field.components = {"X", "Y", "Z"};   // 轴名按位对应（位移装载同款前三分量口径）
                    field.ids.reserve(complete);
                    field.values.reserve(complete * 3);
                    for (std::size_t c = 0; c < plan.nodeCount; ++c)
                    {
                        if (!context.dispCompleteMask[c])
                            continue;
                        field.ids.push_back(plan.model->nodeSourceIds[c]);
                        field.values.push_back(context.dispValues[c][0]);
                        field.values.push_back(context.dispValues[c][1]);
                        field.values.push_back(context.dispValues[c][2]);
                    }
                    out.fields.push_back(std::move(field));
                }
            }
        }

        // —— 云图：只写规范分量；单元域里属于未导出单元的行不写出并计数（N-23）——
        if (plan.hasCloud && !plan.cloud.isDisplacement)
        {
            const CloudPlan &cloud = plan.cloud;
            const auto *entry = findVariable(metadata, cloud.variable);
            const bool nodal = cloud.varType == 0;
            const std::size_t ncomp = cloud.written.size();
            const qint64 expected =
                nodal ? static_cast<qint64>(plan.nodeCount) : static_cast<qint64>(plan.writable.size());
            if (entry && (entry->compoNames != cloud.components || entry->varType != cloud.varType))
            {
                context.failure =
                    adapterFailure(frameAt(frame) + U("的云图变量分量表与预检时不一致，无法如实写出"));
                return false;
            }
            qint64 writtenRows = 0;
            if (entry)   // 该帧元数据没有该变量 = 不写该场，按缺值如实计数
            {
                // 行表与映射按帧复用（深度审查 EA-2）：assign/clear 保留容量，避免 81 万
                // 单元模型逐帧重建行表与映射的大块分配
                context.rowOfNode.assign(nodal ? plan.nodeCount : 0, -1);
                context.rowOfElement.clear();
                context.rowIds.clear();
                context.rowValues.clear();
                context.rowFilled.clear();
                for (std::size_t k = 0; k < ncomp; ++k)
                {
                    // 首帧规范分量命中预检缓存（02 N-37 / 复审 V-4）时不查值源
                    const H3dValueCacheBlock *cachedBlock = nullptr;
                    if (context.cache)
                    {
                        for (const auto &entry : context.cache->cloud)
                        {
                            if (entry.frame == frame && entry.variable == cloud.variable &&
                                entry.component == cloud.queries[k])
                            {
                                cachedBlock = &entry;
                                break;
                            }
                        }
                    }
                    // 深度审查 EA-4：命中缓存时零拷贝引用缓存块（原先整块拷贝）
                    const std::vector<long long> *entityIds = nullptr;
                    const std::vector<int> *cids = nullptr;
                    const std::vector<double> *componentValues = nullptr;
                    std::vector<long long> queriedIds;
                    std::vector<int> queriedCids;
                    std::vector<double> queriedValues;
                    if (cachedBlock != nullptr)
                    {
                        entityIds = &cachedBlock->entityIds;
                        cids = &cachedBlock->continuousIds;
                        componentValues = &cachedBlock->values;
                    }
                    else
                    {
                        postbridge::MxValueBlock block;
                        if (!queryCloudComponent(*source, frame, cloud, cloud.queries[k], block,
                                                 &plan.anomalies, &plan.anomalyKeys))
                        {
                            context.failure =
                                adapterFailure(U("读取云图变量「") + QString::fromStdString(cloud.variable) +
                                               U("」的分量「") + QString::fromStdString(cloud.queries[k]) +
                                               U("」失败（") + frameAt(frame) + U("），无法如实写出"));
                            return false;
                        }
                        // 顺序敏感：continuousIds() 从 entityIds 派生连续号（MxValueSource.cpp
                        // continuousIds 实现），必须在移动 entityIds 之前调用
                        queriedCids = block.continuousIds();
                        queriedIds = std::move(block.entityIds);
                        queriedValues = std::move(block.values);
                        entityIds = &queriedIds;
                        cids = &queriedCids;
                        componentValues = &queriedValues;
                    }
                    for (std::size_t i = 0; i < entityIds->size(); ++i)
                    {
                        long long realId = 0;
                        int cid = -1;
                        if (nodal)
                        {
                            cid = i < cids->size() ? (*cids)[i] : -1;
                            if (cid < 0 || cid >= static_cast<int>(plan.nodeCount))
                                continue;   // 未映射行
                            realId = plan.model->nodeSourceIds[static_cast<std::size_t>(cid)];
                        }
                        else
                        {
                            realId = (*entityIds)[i];
                            if (!std::binary_search(context.writableIds.begin(),
                                                    context.writableIds.end(), realId))
                            {
                                if (k == 0)
                                    ++context.unexportedElementRows;   // 属于未导出单元（被跳过的/导入期已忽略的）
                                continue;
                            }
                        }
                        // 已有行：首分量建的行；后续分量只往里填值
                        int row = -1;
                        if (nodal)
                            row = context.rowOfNode[static_cast<std::size_t>(cid)];
                        else
                        {
                            const auto found = context.rowOfElement.find(realId);
                            row = found == context.rowOfElement.end() ? -1 : found->second;
                        }
                        if (row < 0)
                        {
                            if (k > 0)
                                continue;   // 首分量无该实体：分量不齐，不写
                            row = static_cast<int>(context.rowIds.size());
                            if (nodal)
                                context.rowOfNode[static_cast<std::size_t>(cid)] = row;
                            else
                                context.rowOfElement.emplace(realId, row);
                            context.rowIds.push_back(realId);
                            context.rowValues.resize(context.rowValues.size() + ncomp);
                            context.rowFilled.push_back(0);
                        }
                        if (context.rowFilled[static_cast<std::size_t>(row)] != k)
                            continue;   // 该行前序分量不全，或同一分量的重复行
                        context.rowValues[static_cast<std::size_t>(row) * ncomp + k] = (*componentValues)[i];
                        context.rowFilled[static_cast<std::size_t>(row)] = static_cast<unsigned char>(k + 1);
                    }
                    if (!pumpPlan(plan, context.tick, 1, done, total))
                        throw ExportCancelled();
                }
                // 只留全部分量齐全的行（缺值的实体不写行、不补零）
                native_readers::Field field;
                field.name = cloud.fieldName.isEmpty() ? cloud.variable : cloud.fieldName.toStdString();
                field.location = nodal ? "nodal" : "element";
                field.components = cloud.written;
                if (!rtrimmed(cloud.layer).empty())
                    field.layers.push_back(cloud.layer);
                for (std::size_t row = 0; row < context.rowIds.size(); ++row)
                {
                    if (context.rowFilled[row] != ncomp)
                        continue;
                    field.ids.push_back(context.rowIds[row]);
                    field.values.insert(field.values.end(),
                                        context.rowValues.begin() + static_cast<std::ptrdiff_t>(row * ncomp),
                                        context.rowValues.begin() + static_cast<std::ptrdiff_t>((row + 1) * ncomp));
                    ++writtenRows;
                }
                if (writtenRows > 0)
                    out.fields.push_back(std::move(field));
            }
            if (writtenRows < expected)
            {
                ++context.cloudMissingFrames;
                context.cloudMissingEntities += expected - writtenRows;
            }
        }

        // 防御性保留（02 ST-9a）：该帧没有任何可写出的结果行
        if (out.fields.empty())
        {
            context.failure = makeFailure(H3dExportCode::MissingValueNotExpressible);
            context.failure.variable = QString::fromStdString(plan.cloud.variable);
            context.failure.count = context.cloudMissingFrames;
            context.failure.missingEntities =
                static_cast<int>(std::min<qint64>(context.cloudMissingEntities, 2147483647LL));
            return false;
        }
        return true;
    }

    // 深度审查 LA-05（SB-2 加固）：云图登记选择指纹——预检与写出各算一次，不一致即拒绝。
    // 覆盖取数与 ST-4e 的全部输入：变量、显示分量、层、复部、数据位、复数标记、取数分量名
    QString cloudSelectionKey(const CloudPlan &cloud)
    {
        QString key = QString::fromStdString(cloud.variable) + QChar(0x1f) +
                      QString::fromStdString(cloud.displayRaw) + QChar(0x1f) +
                      QString::fromStdString(cloud.layer) + QChar(0x1f) +
                      QString::fromStdString(cloud.complexPart) + QChar(0x1f) +
                      QString::number(cloud.varType) + QChar(0x1f) +
                      QString::number(cloud.complex ? 1 : 0) + QChar(0x1f) +
                      QString::number(cloud.isDisplacement ? 1 : 0);
        for (const auto &component : cloud.queries)
            key += QChar(0x1f) + QString::fromStdString(component);
        return key;
    }

    H3dExportResult runWrite(const H3dExportRequest &request, const H3dExportPreflight &preflight,
                             const H3dExportTick &tick)
    {
        H3dExportResult result;
        ExportPlan plan;
        H3dExportFailure failure;
        if (!buildPlan(request, false, tick, plan, failure))
        {
            result.code = failure.code;
            result.failure = failure;
            return result;
        }
        // ST-4e 的剪切约定判定只在预检阶段做（02 N-31 采样口径）；写出阶段重建计划不再重算，
        // 复用预检记录的约定供提示文案（N-36 工程剪切变体）取值
        if (preflight.code == H3dExportCode::Ok)
            plan.cloud.engineeringShear = preflight.engineeringShear;
        // 深度审查 LA-05（SB-2 加固）：预检与写出之间登记的云图选择若被改动，重建的计划与
        // 预检口径漂移，而 ST-4e 只在预检跑过——比对选择指纹，不一致即拒绝，不沿用旧判定
        if (preflight.code == H3dExportCode::Ok &&
            cloudSelectionKey(plan.cloud) != preflight.cloudSelectionKey)
        {
            result.failure = adapterFailure(U("云图登记选择在预检后发生变化（变量/分量/层/复部），"
                                              "为避免写出未经自洽核对的数据已拒绝导出，请重新导出"));
            result.code = result.failure.code;
            return result;
        }

        WriteContext context{plan, tick, preflight.code == H3dExportCode::Ok ? preflight.cache : nullptr};
        context.writableIds.reserve(plan.writable.size());
        for (const auto &element : plan.writable)
            context.writableIds.push_back(element.rid);
        std::sort(context.writableIds.begin(), context.writableIds.end());

        // —— 网格：全部节点（真实节点号 + 未变形坐标）与可写单元（真实单元号 + 连接 + 部件号）——
        native_readers::Dataset mesh;
        if (!request.modelName.isEmpty())
            mesh.name = request.modelName.toStdString();
        const auto points = plan.model->mesh->points();
        mesh.nodes.reserve(plan.nodeCount);
        for (std::size_t i = 0; i < plan.nodeCount; ++i)
            mesh.nodes.push_back(native_readers::Node{
                plan.model->nodeSourceIds[i], {points[i].x, points[i].y, points[i].z}});
        // 部件号 = 含入部件序 + 1（库要求为正）；全部单元被跳过的部件不写出（02 N-4）
        std::vector<native_readers::Id> partIds(plan.parts.size(), 0);
        for (std::size_t k = 0; k < plan.parts.size(); ++k)
        {
            const bool used = std::any_of(plan.writable.begin(), plan.writable.end(),
                                          [k](const ExportElement &element) { return element.part == static_cast<int>(k); });
            if (used)
            {
                partIds[k] = static_cast<native_readers::Id>(k + 1);
                mesh.parts.push_back(native_readers::Part{partIds[k], plan.parts[k].name});
            }
        }
        mesh.elements.reserve(plan.writable.size());
        for (auto &element : plan.writable)
        {
            native_readers::Element out;
            out.id = element.rid;
            out.part_id = partIds[static_cast<std::size_t>(element.part)];
            out.mxdb_type = mxdbTypeOf(element.kind);
            out.nodes = std::move(element.nodes);   // 深度审查 EA-5：连接移入网格，不再与计划表各持一份
            mesh.elements.push_back(std::move(out));
        }
        // 源文件保护（S-17）：帧表登记的文件路径是本层拿得到的全部路径；模型文件路径
        // 结果库不外露，不在保护范围内（界面路径的目标恒为新文件名，ST-10d 预期不可达）
        QVector<MxFrameEntryInfo> frameTable;
        if (findPostFrameTable(request.postName, frameTable))
        {
            for (const auto &entry : frameTable)
            {
                if (entry.file.isEmpty())
                    continue;
                const std::filesystem::path file(entry.file.toStdWString());
                if (std::find(mesh.source_files.begin(), mesh.source_files.end(), file) == mesh.source_files.end())
                    mesh.source_files.push_back(file);
            }
        }

        // —— 帧元数据与场形态表（先于任何取数交给库：仿真块须先于数据集块写出）——
        native_readers::H3dFrameSource stream;
        stream.frames.reserve(plan.frames.size());
        for (std::size_t k = 0; k < plan.frames.size(); ++k)
        {
            const auto *metadata = plan.corpus->metadataFor(plan.frames[k]);
            native_readers::H3dFrameMeta meta;
            meta.subcase = 1;
            meta.time = metadata->timeOrFreqValue;
            if (metadata->timeOrFreqType == 1)
            {
                meta.domain_type = 2;   // 模态：帧名由库合成 Mode N - F = 频率
            }
            else
            {
                // 帧名沿本产品帧显示名的"工况内序号:Time = "形态（mPostCorpusUiHelpers
                // qFrameDisplayName）；序号 = 工况内帧序号（02 v0.7 N-35 / 复审 SB-1：帧域
                // 不从工况首帧起时与界面显示名一致；文件内仿真序号仍为 1~k）
                int caseIndex = static_cast<int>(k) + 1;
                for (std::size_t g = 0; g < request.caseFrameIds.size(); ++g)
                {
                    if (request.caseFrameIds[g] == plan.frames[k])
                    {
                        caseIndex = static_cast<int>(g) + 1;
                        break;
                    }
                }
                meta.name = (QString::number(caseIndex) + U(":Time = ") +
                             QString::number(metadata->timeOrFreqValue, 'E', 3))
                                .toStdString();
            }
            stream.frames.push_back(std::move(meta));
        }
        if (plan.hasDisplacement)
            stream.schemas.push_back(native_readers::H3dFieldSchema{plan.displacement.variable, "nodal",
                                                                    {"X", "Y", "Z"}, {}});
        if (plan.hasCloud && !plan.cloud.isDisplacement)
        {
            std::vector<std::string> layers;
            if (!rtrimmed(plan.cloud.layer).empty())
                layers.push_back(plan.cloud.layer);
            stream.schemas.push_back(native_readers::H3dFieldSchema{
                plan.cloud.fieldName.isEmpty() ? plan.cloud.variable : plan.cloud.fieldName.toStdString(),
                plan.cloud.varType == 0 ? "nodal" : "element", plan.cloud.written, layers});
        }
        stream.fetch = [&context](std::size_t index, native_readers::Frame &out, std::string &)
        { return fetchFrame(context, index, out); };

        native_readers::H3dWriteOptions options;
        options.refuse_existing = true;   // 界面不覆盖已有文件（02 §2.2 取名已避开，防御）
        // 压缩级别 1（深度审查 EA-1）：库探针实测与缺省级别 6 体积几乎相同（89.2 vs
        // 89.3 MiB）而写出快约 20%（5.42 vs 6.74 s）；两参口（命令行）缺省不变——既有
        // 可写子集字节级不回退的护栏不受影响
        options.compression_level = 1;
        options.subcase_names.emplace(1, plan.caseName.toStdString());
        options.note_sink = [&result](const char *code, const std::string &message)
        { result.libraryNotes.append(QString::fromLatin1(code) + " " + QString::fromStdString(message)); };

        // —— 库写出：校验 → 编码 → 原子落盘（临时文件 → 替换）——
        const std::filesystem::path target(request.targetPath.toStdWString());
        // 写出前补检查点（复审 V-3 第 5 点）：网格已组装完、临时文件尚未创建——此刻取消
        // 最干净（库写坐标与单元块期间没有检查点，登记为已知限制 01 6.1 K-2）
        {
            const int total = static_cast<int>(plan.frames.size());
            if (!pumpPlan(plan, tick, 1, 0, total))
                throw ExportCancelled();
        }
        QElapsedTimer timer;
        timer.start();
        try
        {
            native_readers::write_h3d(mesh, stream, target, options);
        }
        catch (const ExportCancelled &)
        {
            result.elapsedMs = static_cast<double>(timer.elapsed());
            std::error_code ec;
            std::filesystem::path temp = target;
            temp += ".mx~tmp";   // 库的临时文件名（atomic_output.hpp temp_path_for）
            const bool leftover = std::filesystem::exists(temp, ec) || ec;
            result.code = leftover ? H3dExportCode::TempCleanupFailed : H3dExportCode::Cancelled;
            result.failure = makeFailure(result.code);
            result.failure.path = QString::fromStdWString(temp.wstring());
            return result;
        }
        catch (const native_readers::H3dWriteError &e)
        {
            result.elapsedMs = static_cast<double>(timer.elapsed());
            // 取数阶段本层已检出的失败优先（库侧统一落 FrameFetchFailed）
            if (e.code() == native_readers::H3dWriteCode::FrameFetchFailed && context.failure.code != H3dExportCode::Ok)
            {
                result.code = context.failure.code;
                result.failure = context.failure;
                return result;
            }
            H3dExportCode code = H3dExportCode::LibraryError;
            QString libraryReason;
            switch (e.code())
            {
            case native_readers::H3dWriteCode::CannotCreateOutput: code = H3dExportCode::CannotCreateOutput; break;
            case native_readers::H3dWriteCode::DiskFull: code = H3dExportCode::DiskFull; break;
            case native_readers::H3dWriteCode::TargetLocked: code = H3dExportCode::TargetLocked; break;
            case native_readers::H3dWriteCode::SourceAlias: code = H3dExportCode::SourceAlias; break;
            case native_readers::H3dWriteCode::InvalidIdentifier:
            case native_readers::H3dWriteCode::CountOverflow:
                // ST-10f（02 v0.7 R11 / 复审 V-6）：编号超出范围、重复、非正由库拒收，中文
                // 原因（写明是哪一种及涉及的编号）原样带入文案，不再丢失
                code = H3dExportCode::IdentifierOverflow;
                libraryReason = QString::fromUtf8(e.detail().c_str());
                break;
            default: break;
            }
            result.code = code;
            result.failure = makeFailure(code);
            result.failure.path = request.targetPath;
            if (!libraryReason.isEmpty())
                result.failure.libraryReason = libraryReason;
            if (code == H3dExportCode::LibraryError)
            {
                result.failure.libraryCode = QString::fromLatin1(native_readers::h3d_write_code_name(e.code()));
                result.failure.libraryReason = QString::fromUtf8(e.detail().c_str());
            }
            return result;
        }
        catch (const std::bad_alloc &)
        {
            result.code = H3dExportCode::OutOfMemory;   // ST-10e
            result.failure = makeFailure(result.code);
            return result;
        }
        catch (...)
        {
            result.code = H3dExportCode::Unexpected;   // ST-12
            result.failure = makeFailure(result.code);
            // SB-3 / N-38：宿主 /EHa 下库内硬件异常的库栈帧不展开，AtomicOutput 析构不执行——
            // 发现残留临时文件则如实告知路径；不尝试删除（文件句柄可能尚未释放）
            std::error_code ec;
            std::filesystem::path temp = target;
            temp += ".mx~tmp";   // 库的临时文件名（atomic_output.hpp temp_path_for）
            if (std::filesystem::exists(temp, ec))
                result.failure.path = QString::fromStdWString(temp.wstring());
            return result;
        }
        result.elapsedMs = static_cast<double>(timer.elapsed());

        // —— 成功：汇总事实，文案由 h3dExportDetailText / h3dExportHintTexts 渲染 ——
        result.code = H3dExportCode::Ok;
        result.caseName = plan.caseName;
        result.frameFirst = plan.frames.front();
        result.frameLast = plan.frames.back();
        result.frameCount = static_cast<int>(plan.frames.size());
        result.nodeCount = static_cast<qint64>(plan.nodeCount);
        result.elementCount = static_cast<qint64>(plan.writable.size());
        result.skipped = plan.skipRows;
        for (const auto &row : result.skipped)
            result.skippedCount += row.count;
        result.hasDisplacement = plan.hasDisplacement;
        result.hasCloud = plan.hasCloud;
        if (plan.hasDisplacement)
            result.resultItems.append(U("位移（矢量 3 分量，节点位）"));
        if (plan.hasCloud && !plan.cloud.isDisplacement)
        {
            const CloudPlan &cloud = plan.cloud;
            QString item = cloud.fieldName.isEmpty() ? QString::fromStdString(cloud.variable) : cloud.fieldName;
            item += U("（") + (cloud.shape == H3dFieldShape::Tensor ? U("张量 6")
                          : cloud.shape == H3dFieldShape::Vector ? U("矢量 3")
                                                                 : U("标量 1")) +
                    U(" 分量，") + (cloud.varType == 0 ? U("节点位") : U("单元位"));
            if (!rtrimmed(cloud.layer).empty() && !cloud.layerUnselected)
                item += U("，层 ") + QString::fromStdString(cloud.layer);
            item += U("）");
            result.resultItems.append(item);
        }
        result.unexportedElementRows = context.unexportedElementRows;
        result.cloudMissingFrames = context.cloudMissingFrames;
        result.cloudMissingEntities = context.cloudMissingEntities;
        result.dispMissingFrames = preflight.code == H3dExportCode::Ok ? preflight.dispMissingFrames : 0;
        result.dispMissingNodes = preflight.code == H3dExportCode::Ok ? preflight.dispMissingNodes : 0;
        result.cloudVariable = QString::fromStdString(plan.cloud.variable);
        result.omittedMagnitudes = plan.cloud.omittedMagnitudes;
        result.omittedVonMises = plan.cloud.omittedVonMises;
        result.omittedInvariants = plan.cloud.omittedInvariants;
        result.engineeringShear = plan.cloud.engineeringShear;
        result.otherDerivedDisplay = plan.cloud.otherDerivedDisplay;
        result.cloudComponentCount = plan.cloud.canonicalCount;
        result.layerUnselected = plan.cloud.layerUnselected;
        result.modalOrderHint = plan.frames.size() == 1 ||
                                (!request.caseFrameIds.empty() && plan.frames.front() != request.caseFrameIds.front());
        result.userCoordHint = plan.cloud.userCoordHint;
        result.lineElementCount = plan.lineElementCount;
        result.ignoredTypeNames = plan.ignoredTypeNames;
        result.sourceAnomalies = plan.anomalies;
        result.outputBytes = QFileInfo(request.targetPath).size();
        return result;
    }
}

    // ---------------------------------------------------------------------------
    // ST-4e 数值自洽核对纯函数（02 N-31 v0.7 / 复审 V-1 第 10 点：实现与 --invariants
    // 审计共用同一套公式，不养两套）
    // ---------------------------------------------------------------------------
    namespace
    {
        // 对称 3x3 张量（xx yy zz xy yz zx）的特征值，降序。engineering=true 时剪切分量
        // 先减半（工程剪切 γ → 张量剪切 γ/2，02 N-31 ③ H1 约定）。Cubic closed form。
        void h3dEigenValues(const double c[6], bool engineering, double out[3])
        {
            const double s = engineering ? 0.5 : 1.0;
            const double xx = c[0], yy = c[1], zz = c[2];
            const double xy = c[3] * s, yz = c[4] * s, zx = c[5] * s;
            const double p1 = xy * xy + yz * yz + zx * zx;
            const double q = (xx + yy + zz) / 3.0;
            double eig1 = xx, eig2 = yy, eig3 = zz;
            if (p1 > 0.0)
            {
                const double p2 = (xx - q) * (xx - q) + (yy - q) * (yy - q) + (zz - q) * (zz - q) + 2.0 * p1;
                const double p = std::sqrt(p2 / 6.0);
                const double bxx = (xx - q) / p, byy = (yy - q) / p, bzz = (zz - q) / p;
                const double bxy = xy / p, byz = yz / p, bzx = zx / p;
                // det(B)：对称 3x3 = bxx(byy·bzz − byz²) − bxy(bxy·bzz − byz·bzx) + bzx(bxy·byz − byy·bzx)
                const double detB = bxx * (byy * bzz - byz * byz) - bxy * (bxy * bzz - byz * bzx) +
                                    bzx * (bxy * byz - byy * bzx);
                double r = detB / 2.0;
                r = r < -1.0 ? -1.0 : r > 1.0 ? 1.0 : r;
                constexpr double kTwoPi = 6.283185307179586476925286766559;
                const double phi = std::acos(r) / 3.0;
                eig1 = q + 2.0 * p * std::cos(phi);
                eig3 = q + 2.0 * p * std::cos(phi + kTwoPi / 3.0);
                eig2 = 3.0 * q - eig1 - eig3;
            }
            out[0] = (std::max)(eig1, (std::max)(eig2, eig3));
            out[2] = (std::min)(eig1, (std::min)(eig2, eig3));
            out[1] = eig1 + eig2 + eig3 - out[0] - out[2];
        }
    } // namespace

    bool h3dCheckInvariant(const char *invariant, const std::vector<H3dInvariantRow> &rows,
                           H3dInvariantVerdict &tensorShear, H3dInvariantVerdict &engineeringShear)
    {
        // 识别用键：去首尾空白、ASCII 大小写无关、空格与点号归一——这是"同一物理量选同一
        // 公式"的识别（含 Mises、Max.Principal 等别名候选），不是库白名单的名字匹配
        //（后者仍按 h3d_field_plan 的严格规则）。审计模式对白名单外的别名同样按本函数核对。
        std::string key;
        for (char ch : upperAscii(rtrimmed(invariant == nullptr ? std::string() : std::string(invariant))))
            if (ch != ' ' && ch != '.')
                key += ch;
        const bool isVonMises = key == "VONMISES" || key == "MISES";
        const bool isPressure = key == "PRESSURE";
        const bool isTresca = key == "TRESCA";
        const bool isMaxP = key == "MAXPRINCIPAL";
        const bool isMidP = key == "MIDPRINCIPAL";
        const bool isMinP = key == "MINPRINCIPAL";
        const bool isMaxPAbs = key == "MAXPRINCIPAL(ABS)";
        const bool isMaxShear = key == "MAXSHEAR";
        if (!isVonMises && !isPressure && !isTresca && !isMaxP && !isMidP && !isMinP && !isMaxPAbs && !isMaxShear)
            return false;   // 不是已知不变量：调用方不会核对它
        for (int conv = 0; conv < 2; ++conv)
        {
            H3dInvariantVerdict &verdict = conv == 0 ? tensorShear : engineeringShear;
            const bool engineering = conv == 1;
            verdict.compared = static_cast<int>(rows.size());
            verdict.mismatched = 0;
            for (const auto &row : rows)
            {
                const double *c = row.canonical;
                double maxAbs = 0;
                for (int k = 0; k < 6; ++k)
                    maxAbs = (std::max)(maxAbs, std::fabs(c[k]));
                // 容差（02 N-31 ⑤ 缺省）：|存储 − 重算| ≤ 1e-4 × max(规范分量绝对值最大者,
                // 1e-300)；规范分量全零的实体按绝对容差 1e-12
                const double tol = maxAbs == 0.0 ? 1e-12 : 1e-4 * (std::max)(maxAbs, 1e-300);
                const double stored = row.stored;
                // 深度审查 LA-03：非有限值不做容差比较（Inf 会把容差撑成 Inf，任何存储值都
                // 判"自洽"、失去 ST-4e 拒绝路径）——非有限行一律计 mismatch，交由 ST-4e /
                // 写出阶段的非有限口径给出带指引的拒绝
                bool finite = std::isfinite(stored);
                for (int k = 0; finite && k < 6; ++k)
                    finite = std::isfinite(c[k]);
                bool ok = false;
                if (finite)
                {
                    if (isVonMises)
                    {
                        // 实体公式 + 平面应力（壳）公式并集候选（复审 V-1 第 3 点：本产品桥对
                        // 壳单元用平面应力公式，不并入会把壳结果误判为不自洽）
                        const double s = engineering ? 0.5 : 1.0;
                        const double full = std::sqrt(0.5 * ((c[0] - c[1]) * (c[0] - c[1]) +
                                                             (c[1] - c[2]) * (c[1] - c[2]) +
                                                             (c[2] - c[0]) * (c[2] - c[0])) +
                                                      3.0 * ((c[3] * s) * (c[3] * s) + (c[4] * s) * (c[4] * s) +
                                                             (c[5] * s) * (c[5] * s)));
                        const double plane = std::sqrt(c[0] * c[0] - c[0] * c[1] + c[1] * c[1] +
                                                       3.0 * (c[3] * s) * (c[3] * s));
                        ok = std::fabs(stored - full) <= tol || std::fabs(stored - plane) <= tol;
                    }
                    else if (isPressure)
                    {
                        // −(xx+yy+zz)/3，压缩为正（本产品定义，05 批次 A2）；剪切约定无关
                        ok = std::fabs(stored - (-(c[0] + c[1] + c[2]) / 3.0)) <= tol;
                    }
                    else
                    {
                        double eig[3];
                        h3dEigenValues(c, engineering, eig);   // 降序
                        double value = 0;
                        if (isTresca)
                            value = eig[0] - eig[2];
                        else if (isMaxP)
                            value = eig[0];
                        else if (isMidP)
                            value = eig[1];
                        else if (isMinP)
                            value = eig[2];
                        else if (isMaxPAbs)
                            value = std::fabs(eig[0]) >= std::fabs(eig[2]) ? eig[0] : eig[2];   // 绝对值最大者，保留符号
                        else if (isMaxShear)
                            value = 0.5 * (eig[0] - eig[2]);
                        ok = std::fabs(stored - value) <= tol;
                    }
                }
                if (!ok)
                    ++verdict.mismatched;
            }
        }
        return true;
    }

    // ---------------------------------------------------------------------------
    // 两阶段接口
    // ---------------------------------------------------------------------------
    H3dExportPreflight h3dExportPreflight(const H3dExportRequest &request, const H3dExportTick &tick)
    {
        H3dExportPreflight preflight;
        ExportPlan plan;
        H3dExportFailure failure;
        bool ok = false;
        try
        {
            ok = buildPlan(request, true, tick, plan, failure);
        }
        catch (const ExportCancelled &)
        {
            failure = makeFailure(H3dExportCode::Cancelled);
        }
        catch (const std::bad_alloc &)
        {
            failure = makeFailure(H3dExportCode::OutOfMemory);
        }
        catch (...)
        {
            failure = makeFailure(H3dExportCode::Unexpected);
        }
        preflight.code = failure.code;
        preflight.failure = failure;
        preflight.sourceAnomalies = plan.anomalies;
        if (!ok)
            return preflight;
        preflight.caseName = plan.caseName;
        preflight.frames = plan.frames;
        preflight.nodeCount = static_cast<qint64>(plan.nodeCount);
        preflight.elementCount = plan.elementCount;
        preflight.writableCount = static_cast<qint64>(plan.writable.size());
        preflight.skipped = plan.skipRows;
        preflight.lineElementCount = plan.lineElementCount;
        preflight.hasDisplacement = plan.hasDisplacement;
        preflight.hasCloud = plan.hasCloud;
        preflight.dispMissingFrames = plan.dispMissingFrames;
        preflight.dispMissingNodes = plan.dispMissingNodes;
        preflight.ignoredTypeNames = plan.ignoredTypeNames;
        preflight.cache = plan.cache;
        preflight.engineeringShear = plan.cloud.engineeringShear;   // ST-4e 判定只在预检做（写出阶段复用，N-31 采样口径）
        preflight.cloudSelectionKey = cloudSelectionKey(plan.cloud);   // 深度审查 LA-05：选择指纹（写出阶段比对）
        return preflight;
    }

    H3dExportResult h3dExportWrite(const H3dExportRequest &request, const H3dExportPreflight &preflight,
                                   const H3dExportTick &tick)
    {
        try
        {
            return runWrite(request, preflight, tick);
        }
        catch (const ExportCancelled &)
        {
            // 仅计划重建阶段的检查点可能到此（尚未打开输出文件）
            H3dExportResult result;
            result.code = H3dExportCode::Cancelled;
            result.failure = makeFailure(result.code);
            return result;
        }
        catch (const std::bad_alloc &)
        {
            H3dExportResult result;
            result.code = H3dExportCode::OutOfMemory;
            result.failure = makeFailure(result.code);
            return result;
        }
        catch (...)
        {
            H3dExportResult result;
            result.code = H3dExportCode::Unexpected;
            result.failure = makeFailure(result.code);
            // SB-3 / N-38：兜底分支同样检查残留临时文件（此路径尚未打开输出文件，预期无残留；
            // 防御同 runWrite 的 catch）
            if (!request.targetPath.isEmpty())
            {
                std::error_code ec;
                std::filesystem::path temp = std::filesystem::path(request.targetPath.toStdWString());
                temp += ".mx~tmp";
                if (std::filesystem::exists(temp, ec))
                    result.failure.path = QString::fromStdWString(temp.wstring());
            }
            return result;
        }
    }

    // ---------------------------------------------------------------------------
    // 文案（02 §3.3 / §3.5 逐字；占位符两侧的空格随 02 模板）
    // ---------------------------------------------------------------------------
    QString h3dExportCategoryName(H3dSkipCategory category)
    {
        switch (category)
        {
        case H3dSkipCategory::Quadratic: return U("二次单元");
        case H3dSkipCategory::ZeroD: return U("0D 单元");
        case H3dSkipCategory::Rigid: return U("刚性连接");
        default: return U("其他无已验证布局的单元");
        }
    }

    QString h3dExportSkipSummary(const std::vector<H3dSkipTypeRow> &rows)
    {
        QStringList items;
        for (const auto &row : rows)
            items.append(row.displayName + U(": ") + QString::number(row.count));
        return items.join(U("、"));
    }

    QString h3dExportFailureText(const H3dExportFailure &failure)
    {
        const QString fail = U("H3D 导出失败: ");
        const QString noFile = U("，未产生文件");
        const QString count = QString::number(failure.count);
        switch (failure.code)
        {
        case H3dExportCode::Ok:
            return QString();
        case H3dExportCode::Cancelled:
            return U("已取消 H3D 导出");
        case H3dExportCode::Busy:
            return U("H3D 导出进行中，请等待当前导出完成");
        case H3dExportCode::NoResult:
            return fail + U("当前视口无结果数据，无法导出") + noFile;
        case H3dExportCode::DerivedCase:
            return fail + U("派生工况暂不支持导出 H3D，请切换到文件工况后重试") + noFile;
        case H3dExportCode::CornerData:
            return fail + U("当前云图使用了角点数据，暂不支持导出 H3D，请关闭\"使用角点数据\"后重试") + noFile;
        case H3dExportCode::GlobalLocation:
            return fail + U("云图变量\"") + failure.variable +
                   U("\"为整体/部件位结果，无网格数据位，不支持导出 H3D，请切换到节点位或单元位的变量") + noFile;
        case H3dExportCode::UnrecognizedComponents:
            return fail + U("云图变量\"") + failure.variable +
                   U("\"无法对应到 H3D 的规范分量，不支持导出 H3D。该变量在数据源中的分量为\"") +
                   joined(failure.components) +
                   U("\"（共 ") + count +
                   U(" 个），H3D 只承载分量名可识别的标量 1 / 矢量 3 / 张量 6；请切换到其他变量后重试") + noFile;
        case H3dExportCode::UnregenerableComponents:
            return fail + U("云图变量\"") + failure.variable + U("\"含无法在 H3D 中如实承载的分量\"") +
                   joined(failure.rejectedComponents) +
                   U("\"（规范分量之外，且不能由规范分量重新得到），为不丢失数据已拒绝导出，请切换到其他变量后重试") +
                   noFile;
        case H3dExportCode::LayerNotSelected:
            return fail + U("云图变量\"") + failure.variable +
                   U("\"为层变量且未选定层，当前数据源不支持按未选定层状态导出 H3D，请先选定层再导出") + noFile;
        case H3dExportCode::ComplexDerived:
            return fail + U("复数结果\"") + failure.variable + U("\"当前显示的是派生量\"") +
                   failure.displayComponent +
                   U("\"，无法对应到 H3D 的规范分量，不支持导出 H3D；请切换到具体的分量与复部后重试") + noFile;
        case H3dExportCode::NoFrames:
            if (failure.frameDomainSpecified)
                return fail + U("浮层动画帧域（") + QString::number(failure.frameDomainFirst) + U("~") +
                       QString::number(failure.frameDomainLast) + U("）内当前工况无帧，请调整动画帧范围后重试") +
                       noFile;
            return fail + U("当前视口无帧数据，无法导出") + noFile;
        case H3dExportCode::NoResultField:
            return fail + U("当前视口未开启云图且数据源无位移结果，没有可导出的结果，请开启云图后重试") + noFile;
        case H3dExportCode::DisplacementFrameEmpty:
            return fail + U("范围内有 ") + count + U(" 帧取不到位移结果的数据，无法如实写出（不补零）") + noFile;
        case H3dExportCode::MeshMismatch:
            return fail +
                   U("导出范围内各帧的网格模型不一致（变拓扑数据），暂不支持导出 H3D，请缩小帧范围至网格一致的帧后重试") +
                   noFile;
        case H3dExportCode::InvariantMismatch:
            // ST-4e（02 v0.7 两种完整形态，按能否确认节点平均类择一；【派生量名】只列不自洽的分量）
            if (failure.nodeAverageConfirmed)
                return fail + U("云图变量\"") + failure.variable + U("\"的派生量\"") +
                       joined(failure.mismatchedComponents) +
                       U("\"与该变量的 6 个张量分量不自洽，无法由规范分量重新计算得到（节点平均类结果的派生量在平均前已算出，故与张量分量不自洽）；为不丢失数据已拒绝导出，请改选对应的单元变量\"") +
                       failure.elementVariable + U("\"（非平均）或其他变量后重试") + noFile;
            return fail + U("云图变量\"") + failure.variable + U("\"的派生量\"") +
                   joined(failure.mismatchedComponents) +
                   U("\"与该变量的 6 个张量分量不自洽，无法由规范分量重新计算得到；为不丢失数据已拒绝导出，请改选其他变量后重试") +
                   noFile;
        case H3dExportCode::AllElementsUnsupported:
            return fail + U("模型 ") + count + U(" 个单元均不支持导出 H3D（") +
                   h3dExportSkipSummary(failure.skipped) + U("），无可写单元") + noFile;
        case H3dExportCode::DirCreateFailed:
            return fail + U("无法创建工作目录（") + failure.path + U("），请检查工作目录设置") + noFile;
        case H3dExportCode::MissingValueNotExpressible:
            return fail + U("云图变量\"") + failure.variable + U("\"在 ") + count + U(" 帧存在缺失值（共 ") +
                   QString::number(failure.missingEntities) + U(" 个），无法如实写出（不补零）") + noFile;
        case H3dExportCode::CannotCreateOutput:
            return fail + U("目标目录不可写或临时文件被占用（") + failure.path +
                   U("），请检查目录权限、确认临时文件未被占用或更换工作目录后重试") + noFile;
        case H3dExportCode::DiskFull:
            return fail + U("磁盘空间不足，请清理磁盘或更换工作目录") + noFile;
        case H3dExportCode::TargetLocked:
            return fail + U("目标文件被占用（") + failure.path + U("），请关闭占用该文件的程序后重试，已有文件未改动");
        case H3dExportCode::SourceAlias:
            return fail + U("目标路径与源结果文件相同，已拒绝写出，源文件未改动");
        case H3dExportCode::OutOfMemory:
            return fail + U("内存不足，请关闭其他程序或缩小导出帧范围后重试") + noFile;
        case H3dExportCode::IdentifierOverflow:
            // ST-10f（02 v0.7 R11 / 复审 V-6 / N-39）：编号超出 32 位、重复、非正同一分支
            //（库侧同一错误码），原因段原样带入库侧中文消息（写明是哪一种及涉及的编号）
            return fail + U("节点/单元编号无效，无法导出（") + failure.libraryReason + U("）") + noFile;
        case H3dExportCode::LibraryError:
            return fail + (failure.libraryCode + U(" ") + failure.libraryReason).trimmed() + noFile;
        case H3dExportCode::TempCleanupFailed:
            return U("H3D 导出已取消，未产生文件，但临时文件未能删除（") + failure.path +
                   U("），请关闭占用该文件的程序后手动删除");
        case H3dExportCode::Unexpected:
        default:
            // ST-12（02 v0.7 SB-3 / N-38）：兜底分支发现残留临时文件时追加路径（不尝试删除）
            if (!failure.path.isEmpty())
                return fail + U("发生未预期错误，未产生文件，但留有临时文件（") + failure.path +
                       U("），请关闭占用该文件的程序后手动删除");
            return fail + U("发生未预期错误") + noFile;
        }
    }

    QString h3dExportStartText(const H3dExportRequest &request, const H3dExportPreflight &preflight)
    {
        QString text = U("开始导出 H3D: ") + QFileInfo(request.targetPath).fileName() + U("（工况 ") +
                       preflight.caseName + U("，帧 ") + QString::number(preflight.frames.front());
        if (preflight.frames.size() > 1)
            text += U("~") + QString::number(preflight.frames.back());
        return text + U("）");
    }

    QString h3dExportDetailText(const H3dExportResult &result)
    {
        QString text = U("导出详情: 工况 ") + result.caseName + U("；帧 ") + QString::number(result.frameFirst);
        if (result.frameCount > 1)
            text += U("~") + QString::number(result.frameLast);
        text += U("（共 ") + QString::number(result.frameCount) + U(" 帧）；节点 ") + n(result.nodeCount) +
                U("；单元 ") + n(result.elementCount);
        if (result.skippedCount > 0)
            text += U("（已跳过 ") + n(result.skippedCount) + U(" 个单元：") + h3dExportSkipSummary(result.skipped);
        // 括号段与"属于未导出单元"段各自可省略，四种组合的衔接标点随 02 模板逐字
        const bool hasSkip = result.skippedCount > 0;
        const bool hasRows = result.unexportedElementRows > 0;
        if (hasRows)
            text += hasSkip ? U("）；属于未导出单元的结果行：") : U("；属于未导出单元的结果行：");
        else
            text += hasSkip ? U("）；结果项：") : U("；结果项：");
        if (hasRows)
            text += n(result.unexportedElementRows) + U(" 行；结果项：");
        text += result.resultItems.join(U("、")) + U("；耗时 ") +
                QString::number(result.elapsedMs / 1000.0, 'f', 1) + U(" 秒");
        return text;
    }

    QStringList h3dExportHintTexts(const H3dExportResult &result)
    {
        QStringList hints;
        const auto add = [&hints](const QString &text) { hints.append(U("H3D 导出提示: ") + text); };
        const QString variable = result.cloudVariable;
        if (result.hasDisplacement && !result.hasCloud)
            add(U("未包含云图结果（当前视口未开启云图）"));
        if (result.hasCloud && !result.hasDisplacement)
            add(U("未包含位移结果（数据源无位移）"));
        if (result.cloudMissingFrames > 0)
            add(U("云图变量\"") + variable + U("\"在 ") + QString::number(result.cloudMissingFrames) +
                U(" 帧存在缺失值（共 ") + n(result.cloudMissingEntities) +
                U(" 个实体无值），已按实际写出，未补零"));
        if (result.dispMissingFrames > 0)
            add(U("位移在 ") + QString::number(result.dispMissingFrames) + U(" 帧存在缺值节点（共 ") +
                n(result.dispMissingNodes) + U(" 个节点无位移值），已按实际写出，未补零"));
        if (!result.omittedMagnitudes.isEmpty())
            add(U("云图变量\"") + variable + U("\"的合量\"") + joined(result.omittedMagnitudes) +
                U("\"未单独写入文件；文件以该变量的规范分量（3 分量）承载，该合量可由规范分量重新计算得到（本库回读与重新导入本产品时自动派生）"));
        if (!result.omittedVonMises.isEmpty())
        {
            if (result.engineeringShear)
            {
                // 工程剪切变体（02 v0.7 N-36 / 复审 V-1 第 8 点）：不得出现"重新导入本产品时
                // 可由规范分量重新计算得到"——导入桥按张量剪切补算，与源数据可能不一致
                add(U("云图变量\"") + variable + U("\"的派生量\"") + joined(result.omittedVonMises) +
                    U("\"未单独写入文件；文件以该变量的规范分量（6 分量，剪切为工程剪切）承载；该量与按工程剪切由规范分量重算的结果一致，需由查看端按工程剪切重新计算；重新导入本产品时，导入链按张量剪切补算该量，补算值可能与源数据不一致"));
            }
            else
            {
                add(U("云图变量\"") + variable + U("\"的派生量\"") + joined(result.omittedVonMises) +
                    U("\"未单独写入文件；文件以该变量的规范分量（6 分量）承载；重新导入本产品时可由规范分量重新计算得到，仅用本产品的命令行工具或其他软件回读时不保证自动出现该量，需按规范分量自行计算"));
            }
        }
        if (!result.omittedInvariants.isEmpty())
        {
            if (result.engineeringShear)
            {
                add(U("云图变量\"") + variable + U("\"的张量派生量\"") + joined(result.omittedInvariants) +
                    U("\"未单独写入文件；文件以该变量的规范分量（6 分量，剪切为工程剪切）承载，这些量与按工程剪切由规范分量重算的结果一致，需由查看端按工程剪切重新计算；重新导入本产品时仅自动补算 von Mises（按张量剪切补算，可能与源数据不一致），其余不会自动出现，如需该量请在查看端按规范分量计算（同名派生量在不同软件中的定义可能不同）"));
            }
            else
            {
                add(U("云图变量\"") + variable + U("\"的张量派生量\"") + joined(result.omittedInvariants) +
                    U("\"未单独写入文件；文件以该变量的规范分量（6 分量）承载，这些量可由规范分量重新计算得到；重新导入本产品时仅自动补算 von Mises，其余不会自动出现，如需该量请在查看端按规范分量计算（同名派生量在不同软件中的定义可能不同）"));
            }
        }
        if (!result.otherDerivedDisplay.isEmpty())
            add(U("当前显示量\"") + result.otherDerivedDisplay +
                U("\"为派生量，未写入文件；文件以云图变量\"") + variable + U("\"的规范分量（") +
                QString::number(result.cloudComponentCount) + U(" 分量）承载，如需该量请在读取端按规范分量计算"));
        if (result.layerUnselected)
            add(U("云图变量\"") + variable + U("\"未选定层，已按界面当前显示值写出，文件内不带层信息"));
        if (result.modalOrderHint)
            add(U("模态帧名中的阶号为文件内帧序号，可能与实际模态阶数不一致，请以帧名中的频率为准"));
        if (result.userCoordHint)
            add(U("已按文件坐标系原始值写出，未应用用户坐标系/跟踪坐标"));
        if (result.lineElementCount > 0)
            add(U("模型含 ") + n(result.lineElementCount) +
                U(" 个一维单元，导出件中统一按杆单元写出，不区分梁、不显示单元与弹簧；几何与连接不变"));
        if (!result.ignoredTypeNames.isEmpty())
        {
            // 类型名最多列 8 个，超出写"等 K 类"；不报数量（该表可能只有类型名）
            QString list = result.ignoredTypeNames.join(U("、"));
            if (result.ignoredTypeNames.size() > 8)
                list = result.ignoredTypeNames.mid(0, 8).join(U("、")) + U(" 等 ") +
                       QString::number(result.ignoredTypeNames.size()) + U(" 类");
            add(U("另有导入时已忽略的单元类型（") + list + U("），同样不在导出件内"));
        }
        return hints;
    }
}
