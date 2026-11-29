// H3dExportTests（H3D 导出重写批次 B，2026-11-24）。导出适配层
//（src/PostIOFile/NativeReadersIO/mIONativeH3dExport）的无界面回归——本功能的主验证面
//（面板级交互走查由测试阶段做；生产代码不留测试专用分支，04 S-16）。
//
// 语料三种来路：
//   1) 内存 native Dataset → 商软桥（translateNativeModel / translateNativeFrames）→
//      NativeValueSource → PostCorpus 注入构造：与 mIONativeFile 导入线程的语料构建段同路径；
//   2) 手工构造 MxPostModel + 测试用 IValueSource：覆盖导入桥产生不了的源真实类型
//      （Line3、Quad9、全部 DiscreteKind）与复数 / 带层变量；
//   3) 标准验证数据（六面体Cube，mxdb）：读器层读初始帧与各帧 → 桥翻译（translateModel /
//      translateFrameMetadata）→ PostCorpus 文件构造 → 逐帧登记——与导入线程经
//      MxNewChainSession 做的是同一组调用（该类未导出；GUI 导入线程本身带 tsl 头依赖与界面
//      副作用，不在无头测试里驱动）。
//
// 运行形态：默认跑回归套件；手动模式（不进 ctest）：
//   --perf <数据目录> <输出目录> [Explicit|Implicit|-] [最多帧数|-] [云图变量名|-] [分量名|-]
//       界面侧性能基线：预检 / 写出耗时、峰值内存、成品体积、取消响应时间；
//   --invariants <数据目录> [Explicit|Implicit]
//       派生分量数值审计：源文件存储的不变量 vs 由 6 个规范分量按闭式公式重算的值。
// 环境变量 H3D_EXPORT_TEST_DATA_DIR 指定标准验证数据目录（缺省取工作区标准数据；不在场
// 则跳过真实数据用例）。
#include "NativeReadersIO/mIONativeH3dExport.h"
#include "NativeReadersIO/mIONativeFile.h"
#include "mIMxdbFileNewChain.h"
#include "mGlobalSignals.h"

#include <PostBridge/NativeBridge.h>
#include <PostBridge/NativeValueSource.h>
#include <PostBridge/PostCorpus.h>
#include <PostBridge/PostCorpusQuery.h>

#include <MxdbReaderCore/ProductLineMxdbReaders.h>

#include <native_readers/h3d_writer.hpp>
#include <native_readers/result.hpp>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
    using H3dExportCode = MIOFile::H3dExportCode;
    using H3dExportRequest = MIOFile::H3dExportRequest;
    using H3dExportPreflight = MIOFile::H3dExportPreflight;
    using H3dExportResult = MIOFile::H3dExportResult;
    using H3dSkipCategory = MIOFile::H3dSkipCategory;
    using native_readers::Id;

    int gChecks = 0;
    int gFailures = 0;

    void check(bool ok, const char *expression, int line)
    {
        ++gChecks;
        if (!ok)
        {
            ++gFailures;
            std::printf("  FAIL(line %d): %s\n", line, expression);
        }
    }
#define CHECK(expr) check((expr), #expr, __LINE__)

    // 文本类检查：失败时打印实际文本与期望文本（便于区分实现问题与用例书写错误）
    void checkText(bool ok, const QString &actual, const QString &expected, int line, bool whole)
    {
        ++gChecks;
        if (ok)
            return;
        ++gFailures;
        std::printf("  FAIL(line %d): text %s\n    expected: %s\n    actual  : %s\n", line,
                    whole ? "mismatch" : "not contained", expected.toLocal8Bit().constData(),
                    actual.toLocal8Bit().constData());
    }

    void checkTexts(bool ok, const QStringList &actual, const QString &expected, int line)
    {
        ++gChecks;
        if (ok)
            return;
        ++gFailures;
        std::printf("  FAIL(line %d): no text contains expected\n    expected: %s\n", line,
                    expected.toLocal8Bit().constData());
        for (const QString &text : actual)
            std::printf("    actual  : %s\n", text.toLocal8Bit().constData());
    }
#define EXPECT_TEXT(actual, expected) checkText((actual) == (expected), (actual), (expected), __LINE__, true)
#define EXPECT_CONTAINS(actual, part) \
    checkText(contains((actual), part), (actual), QString::fromUtf8(part), __LINE__, false)
#define EXPECT_ANY_CONTAINS(list, part) \
    checkTexts(std::any_of((list).begin(), (list).end(), \
                           [](const QString &t) { return contains(t, part); }), \
               (list), QString::fromUtf8(part), __LINE__)

    bool nearly(double a, double b)
    {
        return std::fabs(a - b) <= 1e-6 * (1.0 + std::fabs(b));
    }

    // 对称 3x3 张量（H3D 序 XX YY ZZ XY YZ ZX）的三个主值（三次方程闭式解），降序。
    // 仅用于构造 ST-4e 自洽测试数据——判定与导出实现共用适配层的 h3dCheckInvariant 纯函数。
    void principal3(const std::array<double, 6> &c, double out[3])
    {
        const double xx = c[0], yy = c[1], zz = c[2];
        const double xy = c[3], yz = c[4], zx = c[5];
        const double p1 = xy * xy + yz * yz + zx * zx;
        const double q = (xx + yy + zz) / 3.0;
        double e1 = xx, e2 = yy, e3 = zz;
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
            const double phi = std::acos(r) / 3.0;
            e1 = q + 2.0 * p * std::cos(phi);
            e3 = q + 2.0 * p * std::cos(phi + 2.0943951023931954923);   // 2π/3
            e2 = 3.0 * q - e1 - e3;
        }
        out[0] = std::max(e1, std::max(e2, e3));
        out[2] = std::min(e1, std::min(e2, e3));
        out[1] = e1 + e2 + e3 - out[0] - out[2];
    }

    void reportFailure(const char *stage, const MIOFile::H3dExportFailure &failure)
    {
        std::printf("  %s: code=%d %s\n", stage, static_cast<int>(failure.code),
                    qPrintable(MIOFile::h3dExportFailureText(failure)));
    }

    bool contains(const QString &text, const char *part)
    {
        return text.contains(QString::fromUtf8(part));
    }

    // ---------------------------------------------------------------------------
    // 内存 Dataset 构造件（native 源）
    // ---------------------------------------------------------------------------
    struct Builder
    {
        native_readers::Dataset ds;
        Id nextNode = 0;

        Builder()
        {
            ds.name = "model";
            ds.source_format = "Test";
        }

        // 节点号 1 起连续；坐标取 float32 可精确表示的数
        std::vector<Id> addNodes(int count)
        {
            std::vector<Id> ids;
            for (int k = 0; k < count; ++k)
            {
                ++nextNode;
                const double i = static_cast<double>(nextNode);
                ds.nodes.push_back(native_readers::Node{nextNode, {i, 0.5 * (nextNode % 7), 0.25 * (nextNode % 5)}});
                ids.push_back(nextNode);
            }
            return ids;
        }
        void addPart(long long id, const std::string &name)
        {
            ds.parts.push_back(native_readers::Part{id, name});
        }
        void addElement(long long id, long long part, int mxdbType, const std::vector<Id> &nodes)
        {
            native_readers::Element e;
            e.id = id;
            e.part_id = part;
            e.type = "T";
            e.mxdb_type = mxdbType;
            e.nodes = nodes;
            ds.elements.push_back(e);
        }
        native_readers::Frame &addFrame(double time, int domainType = 0)
        {
            native_readers::Frame f;
            f.name = "state";
            f.subcase = 1;
            f.time = time;
            f.domain_type = domainType;
            ds.frames.push_back(std::move(f));
            return ds.frames.back();
        }
    };

    void addField(native_readers::Frame &frame, const char *name, const char *location,
                  const std::vector<std::string> &components, const std::vector<Id> &ids,
                  const std::vector<double> &values, const std::vector<std::string> &layers = {})
    {
        native_readers::Field f;
        f.name = name;
        f.location = location;
        f.components = components;
        f.layers = layers;
        f.ids = ids;
        f.values = values;
        frame.fields.push_back(std::move(f));
    }

    std::vector<Id> nodeIds(int count)
    {
        std::vector<Id> ids;
        for (int i = 1; i <= count; ++i)
            ids.push_back(i);
        return ids;
    }

    // 单个 Hex8（8 节点，部件 1 "Solid"）
    Builder cube()
    {
        Builder b;
        b.addPart(1, "Solid");
        b.addElement(10, 1, 380, b.addNodes(8));   // 节点 1~8（addNodes 才真正建节点）
        return b;
    }

    // 每帧一个节点标量 Temperature（值 = 帧 × 10 + 节点号）
    void addTemperature(Builder &b, int frames, int nodeCount)
    {
        for (int f = 1; f <= frames; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<double> values;
            for (int i = 1; i <= nodeCount; ++i)
                values.push_back(f * 10.0 + i);
            addField(frame, "Temperature", "nodal", {"T"}, nodeIds(nodeCount), values);
        }
    }

    // ---------------------------------------------------------------------------
    // 语料构造与登记
    // ---------------------------------------------------------------------------
    postbridge::MxPostModel translateModel(const native_readers::Dataset &dataset)
    {
        postbridge::NativeTranslateReport report;
        return postbridge::translateNativeModel(
            dataset, MxPostStruct::MeshRef{MxPostStruct::MeshId(1), 1}, &report);
    }

    void registerCorpus(const QString &postName, const std::shared_ptr<postbridge::PostCorpus> &corpus)
    {
        MIOFile::storePostBridgeSession(postName, postName, corpus);
    }

    // native 源语料：镜像 mIONativeFile::importNative 的语料构建段
    std::shared_ptr<postbridge::PostCorpus> nativeCorpus(const native_readers::Dataset &dataset,
                                                          const QString &postName)
    {
        postbridge::NativeTranslateReport report;
        auto model = std::make_shared<const postbridge::MxPostModel>(postbridge::translateNativeModel(
            dataset, MxPostStruct::MeshRef{MxPostStruct::MeshId(1), 1}, &report));
        const auto frames = postbridge::translateNativeFrames(dataset, &report);
        auto source = std::make_shared<postbridge::NativeValueSource>(
            model, std::make_shared<native_readers::Dataset>(dataset));
        auto corpus =
            std::make_shared<postbridge::PostCorpus>(model, static_cast<int>(frames.size()), source);
        for (std::size_t i = 0; i < frames.size(); ++i)
            corpus->setFrameEntry(static_cast<int>(i) + 1, nullptr, frames[i]);
        registerCorpus(postName, corpus);
        return corpus;
    }

    // 登记某帧的云图值选择（等价于界面 readCloudData 尾部的登记）；坐标系 / 跟踪坐标供
    // T18 的 N-12 用例（复审 V-8）
    void select(postbridge::PostCorpus &corpus, int frame, const char *variable,
                const char *component = "", const char *layer = "", const char *complexPart = "",
                int varType = 0, const char *coordinateSystem = "", bool trackCoord = false)
    {
        postbridge::PostCorpus::ValueSelection selection;
        selection.variable = variable;
        selection.component = component;
        selection.layer = layer;
        selection.complexPart = complexPart;
        selection.varType = varType;
        selection.coordinateSystem = coordinateSystem;
        selection.trackCoord = trackCoord;
        corpus.setResultVariable(frame, selection);
    }

    H3dExportRequest makeRequest(const QString &postName, const QString &target, bool includeCloud,
                                 int frameCount)
    {
        H3dExportRequest request;
        request.postName = postName;
        request.currentFrame = 1;
        for (int f = 1; f <= frameCount; ++f)
        {
            request.frameIds.push_back(f);
            request.caseFrameIds.push_back(f);
        }
        request.includeCloud = includeCloud;
        request.targetPath = target;
        request.modelName = "m";
        return request;
    }

    bool exists(const QString &path)
    {
        return QFileInfo::exists(path);
    }

    bool tempLeftover(const QString &target)
    {
        return exists(target + ".mx~tmp");   // 库的临时文件名（atomic_output.hpp temp_path_for）
    }

    bool readBack(const QString &target, native_readers::Dataset &out)
    {
        try
        {
            out = native_readers::read_h3d(std::filesystem::path(target.toStdWString()),
                                           native_readers::ReadOptions());
            return true;
        }
        catch (const std::exception &e)
        {
            std::printf("  read_h3d failed: %s\n", e.what());
            return false;
        }
    }

    const native_readers::Field *findField(const native_readers::Dataset &data, std::size_t frame,
                                           const std::string &name)
    {
        if (frame >= data.frames.size())
            return nullptr;
        for (const auto &field : data.frames[frame].fields)
            if (field.name == name)
                return &field;
        return nullptr;
    }

    const native_readers::Element *findElement(const native_readers::Dataset &data, long long id)
    {
        for (const auto &element : data.elements)
            if (element.id == id)
                return &element;
        return nullptr;
    }

    // 读回的行按实体号排序后与期望逐值比对（写出处 double → 文件 float32，按 float32 相等判定）
    bool rowsEqual(const native_readers::Field &field, const std::vector<Id> &ids,
                   const std::vector<double> &values)
    {
        const std::size_t width = field.width();
        if (width == 0 || field.ids.size() != ids.size() || field.values.size() != values.size() ||
            field.values.size() != ids.size() * width)
            return false;
        std::vector<std::size_t> order(field.ids.size());
        for (std::size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
                  { return field.ids[a] < field.ids[b]; });
        for (std::size_t r = 0; r < order.size(); ++r)
        {
            if (field.ids[order[r]] != ids[r])
                return false;
            for (std::size_t c = 0; c < width; ++c)
                if (static_cast<float>(field.values[order[r] * width + c]) !=
                    static_cast<float>(values[r * width + c]))
                    return false;
        }
        return true;
    }

    std::map<std::string, std::pair<H3dSkipCategory, int>> skipMap(const std::vector<MIOFile::H3dSkipTypeRow> &rows)
    {
        std::map<std::string, std::pair<H3dSkipCategory, int>> out;
        for (const auto &row : rows)
            out[row.displayName.toStdString()] = {row.category, row.count};
        return out;
    }

    // ---------------------------------------------------------------------------
    // 测试用值源：按"变量 → 分量名表"应答；值 = 帧 × 1000 + 分量序 × 100 + 实体序
    // ---------------------------------------------------------------------------
    class FakeValueSource : public postbridge::IValueSource
    {
    public:
        std::map<std::string, std::vector<std::string>> variables;   // 变量 → 分量名表（空名=无分量名）
        std::set<std::string> elementDomain;                         // 单元域变量
        std::set<std::string> layered;                               // 有层变量：空层查询报错（mxdb 值源行为）
        std::vector<long long> cellIds;

        explicit FakeValueSource(const postbridge::MxPostModel &model)
        {
            _map = std::make_shared<postbridge::MxValueBlock::ContinuousIdMap>();
            for (std::size_t i = 0; i < model.nodeSourceIds.size(); ++i)
            {
                _map->emplace(model.nodeSourceIds[i], static_cast<int>(i));
                _nodeIds.push_back(model.nodeSourceIds[i]);
            }
            if (model.engineering)
                for (const auto &block : model.engineering->blocks)
                    for (const auto &cell : block.cell_ids)
                        cellIds.push_back(static_cast<long long>(cell.source_id));
        }

        postbridge::MxValueBlock query(const postbridge::MxValueQuery &q) const override
        {
            postbridge::MxValueBlock block;
            const auto table = variables.find(q.variable);
            if (table == variables.end())
            {
                block.error = "变量不存在：" + q.variable;
                return block;
            }
            if (layered.count(q.variable) != 0 && q.layer.empty())
            {
                block.error = "层变量须指定层";
                return block;
            }
            int component = -1;
            for (std::size_t k = 0; k < table->second.size(); ++k)
                if (table->second[k] == q.component && !q.component.empty())
                    component = static_cast<int>(k);
            if (component < 0 && table->second.size() == 1 && table->second[0].empty() && q.component.empty())
                component = 0;   // 无分量名的单标量
            if (component < 0)
            {
                block.error = "分量不在分量表：" + q.component;
                return block;
            }
            block.ok = true;
            if (elementDomain.count(q.variable) != 0)
            {
                for (std::size_t i = 0; i < cellIds.size(); ++i)
                {
                    block.entityIds.push_back(cellIds[i]);
                    block.values.push_back(q.frame * 1000.0 + component * 100.0 + static_cast<double>(i));
                }
            }
            else
            {
                for (std::size_t i = 0; i < _nodeIds.size(); ++i)
                {
                    block.entityIds.push_back(_nodeIds[i]);
                    block.values.push_back(q.frame * 1000.0 + component * 100.0 + static_cast<double>(i));
                }
                block.continuousIdMap = _map;
            }
            return block;
        }

        std::vector<std::pair<int, std::vector<std::pair<int, double>>>>
        elementNodeQuery(const postbridge::MxValueQuery &) const override
        {
            return {};
        }

        std::shared_ptr<const postbridge::MxValueBlock::ContinuousIdMap> domainMap(int) const override
        {
            return _map;
        }

    private:
        std::shared_ptr<postbridge::MxValueBlock::ContinuousIdMap> _map;
        std::vector<long long> _nodeIds;
    };

    // 应答函数可编程的值源（FakeValueSource 的线性值 pattern 不够用时——如 ST-4e 的
    // 自洽记录）：answer 非空时按它应答，否则回退线性 pattern
    class LambdaValueSource : public FakeValueSource
    {
    public:
        using FakeValueSource::FakeValueSource;
        std::function<postbridge::MxValueBlock(const postbridge::MxValueQuery &)> answer;

        postbridge::MxValueBlock query(const postbridge::MxValueQuery &q) const override
        {
            if (answer)
                return answer(q);
            return FakeValueSource::query(q);
        }
    };

    // 手工构造 MxPostModel（镜像 NativeBridge::translateNativeModel 的目录拼装）：覆盖导入桥
    // 产生不了的源真实类型
    postbridge::MxPostModel handModel(const std::vector<std::pair<MxPostStruct::CellType, int>> &cells,
                                      const std::vector<MxPostStruct::DiscreteElement> &discrete,
                                      const std::vector<std::string> &unsupportedTypeNames)
    {
        const MxPostStruct::MeshRef ref{MxPostStruct::MeshId(1), 1};
        postbridge::MxPostModel model;
        std::vector<MxPostStruct::Vec3> points;
        std::vector<MxPostStruct::CellType> types;
        std::vector<std::uint64_t> offsets{0};
        std::vector<std::uint32_t> indices;
        MxPostStruct::DatasetMetadata engineering;
        engineering.parts.push_back(MxPostStruct::PartSpec{1, "PartA", {ref.id}});
        MxPostStruct::MeshBlockSpec block;
        block.mesh = ref;
        block.part = 1;
        std::uint32_t nodeCount = 0;
        for (std::size_t i = 0; i < cells.size(); ++i)
        {
            for (int k = 0; k < cells[i].second; ++k)
            {
                const double n = static_cast<double>(nodeCount);
                points.push_back({n, 0.5 * (nodeCount % 7), 0.25 * (nodeCount % 5)});
                ++nodeCount;
                model.nodeSourceIds.push_back(nodeCount);
                block.point_ids.push_back(MxPostStruct::SourceEntity{"hand-node", nodeCount, nodeCount - 1});
                indices.push_back(nodeCount - 1);
            }
            offsets.push_back(indices.size());
            types.push_back(cells[i].first);
            block.cell_ids.push_back(MxPostStruct::SourceEntity{
                "hand-cell", static_cast<std::uint64_t>(100 + i), static_cast<std::uint32_t>(i)});
        }
        block.point_count = block.point_ids.size();
        block.cell_count = block.cell_ids.size();
        engineering.blocks.push_back(block);

        model.mesh = std::make_shared<const MxPostStruct::CellMesh>(
            ref, std::move(points), std::move(types), MxPostStruct::Csr(std::move(offsets), std::move(indices)));
        if (!discrete.empty())
        {
            model.engineeringObjects = std::make_shared<const MxPostStruct::EngineeringObjectCatalog>(
                std::vector<MxPostStruct::ElementSemantics>{}, std::vector<MxPostStruct::DiscreteElement>(discrete));
            model.engineeringObjects->validate_cell_mesh(*model.mesh);
            for (const auto &element : discrete)
                model.discretePartOwners.emplace_back(static_cast<long long>(element.identity.source.source_id),
                                                      static_cast<std::size_t>(0));
        }
        engineering.validate(std::vector<MxPostStruct::MeshRef>{ref});
        model.engineering = std::make_shared<const MxPostStruct::DatasetMetadata>(std::move(engineering));
        model.unsupportedTypeNames = unsupportedTypeNames;
        return model;
    }

    postbridge::FrameVariableMetadata handVariable(const char *name, const std::vector<std::string> &components,
                                                   bool complex = false, const std::vector<std::string> &layers = {})
    {
        postbridge::FrameVariableMetadata variable;
        variable.name = name;
        variable.resultType = 0;
        variable.varType = 0;
        variable.varCount = 1;
        variable.nCompo = static_cast<int>(components.size());
        variable.compoNames = components;
        variable.compoComplex.assign(components.size(), complex ? 1 : 0);
        if (!layers.empty())
        {
            variable.layerCounts.push_back(static_cast<int>(layers.size()));
            variable.layerNames1.push_back(layers);
            variable.layerNames = layers;
        }
        return variable;
    }

    // 手工语料：给定模型 + 测试值源 + 逐帧相同的元数据
    std::shared_ptr<postbridge::PostCorpus> handCorpus(const QString &postName,
                                                       const postbridge::MxPostModel &model,
                                                       const std::vector<postbridge::FrameVariableMetadata> &variables,
                                                       std::shared_ptr<FakeValueSource> &sourceOut, int frames = 2)
    {
        auto modelPtr = std::make_shared<const postbridge::MxPostModel>(model);
        auto source = std::make_shared<FakeValueSource>(*modelPtr);
        sourceOut = source;
        auto corpus = std::make_shared<postbridge::PostCorpus>(modelPtr, frames, source);
        for (int f = 1; f <= frames; ++f)
        {
            postbridge::FrameMetadata metadata;
            metadata.caseName = "HandCase";
            metadata.sameFrame = f == 1 ? 0 : 1;
            metadata.timeOrFreqValue = 0.1 * f;
            metadata.variables = variables;
            corpus->setFrameEntry(f, nullptr, metadata);
        }
        registerCorpus(postName, corpus);
        return corpus;
    }

    // ===========================================================================
    // T1 CellType 归类（导入桥能产生的类型）+ 可写类型"预检可写则库侧不拒收"
    // ===========================================================================
    void testCellTypeClassification()
    {
        std::printf("[T1] CellType 归类与可写类型写出回读\n");
        struct Spec
        {
            int type;
            int nodes;
            const char *name;
            bool writable;
            H3dSkipCategory category;
        };
        const Spec specs[] = {
            {121, 2, "D3B2", true, H3dSkipCategory::Other},      {230, 3, "CTRIA3", true, H3dSkipCategory::Other},
            {240, 4, "CQUAD4", true, H3dSkipCategory::Other},    {340, 4, "D3T4", true, H3dSkipCategory::Other},
            {360, 6, "D3P6", true, H3dSkipCategory::Other},      {380, 8, "D3H8", true, H3dSkipCategory::Other},
            {231, 6, "TRIA6", false, H3dSkipCategory::Quadratic}, {241, 8, "MBQ8", false, H3dSkipCategory::Quadratic},
            {341, 10, "D3T10", false, H3dSkipCategory::Quadratic}, {351, 13, "D3P13", false, H3dSkipCategory::Quadratic},
            {361, 15, "D3P15", false, H3dSkipCategory::Quadratic}, {381, 20, "D3H20", false, H3dSkipCategory::Quadratic},
            {350, 5, "D3P5", false, H3dSkipCategory::Other},     {110, 1, "MASS1", false, H3dSkipCategory::ZeroD},
        };
        const int specCount = static_cast<int>(sizeof(specs) / sizeof(specs[0]));
        Builder b;
        b.addPart(1, "P1");
        int cellNodes = 0;
        int writable = 0;
        for (const auto &spec : specs)
        {
            cellNodes += spec.nodes;
            if (spec.writable)
                ++writable;
        }
        // 另加 2 个不被任何单元引用的节点：N-4 被跳过单元的节点仍全部写出
        const std::vector<Id> nodes = b.addNodes(cellNodes + 2);
        std::vector<std::vector<Id>> connectivity;
        std::size_t cursor = 0;
        for (int i = 0; i < specCount; ++i)
        {
            const auto begin = nodes.begin() + static_cast<std::ptrdiff_t>(cursor);
            const auto end = nodes.begin() + static_cast<std::ptrdiff_t>(cursor + static_cast<std::size_t>(specs[i].nodes));
            connectivity.emplace_back(begin, end);
            cursor += static_cast<std::size_t>(specs[i].nodes);
            b.addElement(100 + i, 1, specs[i].type, connectivity.back());
        }
        addTemperature(b, 2, cellNodes + 2);
        const auto corpus = nativeCorpus(b.ds, "t1");
        select(*corpus, 1, "Temperature", "T");

        QTemporaryDir dir;
        const QString target = dir.filePath("t1.h3d");
        const H3dExportRequest request = makeRequest("t1", target, true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        if (pre.code != H3dExportCode::Ok)
        {
            reportFailure("preflight", pre.failure);
            return;
        }
        CHECK(pre.writableCount == writable);
        CHECK(pre.nodeCount == cellNodes + 2);
        CHECK(pre.elementCount == specCount);
        CHECK(pre.lineElementCount == 1);
        const auto skipped = skipMap(pre.skipped);
        CHECK(skipped.size() == specCount - writable);
        for (const auto &spec : specs)
        {
            const auto it = skipped.find(spec.name);
            if (spec.writable)
            {
                CHECK(it == skipped.end());
                continue;
            }
            CHECK(it != skipped.end());
            if (it == skipped.end())
                continue;
            CHECK(it->second.first == spec.category);
            CHECK(it->second.second == 1);
        }
        // 行序：四类顺序（二次单元 → 0D 单元 → 刚性连接 → 其他）→ 同类数量降序
        bool ordered = true;
        for (std::size_t i = 1; i < pre.skipped.size(); ++i)
            ordered = ordered && (pre.skipped[i - 1].category < pre.skipped[i].category ||
                                  (pre.skipped[i - 1].category == pre.skipped[i].category &&
                                   pre.skipped[i - 1].count >= pre.skipped[i].count));
        CHECK(ordered);

        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        if (result.code != H3dExportCode::Ok)
        {
            reportFailure("write", result.failure);
            return;
        }
        CHECK(result.elementCount == writable);
        CHECK(result.skippedCount == specCount - writable);
        CHECK(tempLeftover(target) == false);
        native_readers::Dataset read;
        if (!readBack(target, read))
            return;
        CHECK(read.nodes.size() == static_cast<std::size_t>(cellNodes + 2));
        CHECK(read.elements.size() == static_cast<std::size_t>(writable));
        CHECK(read.parts.size() == 1);
        for (int i = 0; i < specCount; ++i)
        {
            const auto *element = findElement(read, 100 + i);
            if (specs[i].writable)
            {
                CHECK(element != nullptr);
                if (!element)
                    continue;
                // 回读的 mxdb_type 经库的编码表还原为同一中立类型；连接与部件号逐项一致
                CHECK(native_readers::h3d_cell_kind(element->mxdb_type) ==
                      native_readers::h3d_cell_kind(specs[i].type));
                CHECK(element->nodes == connectivity[static_cast<std::size_t>(i)]);
                CHECK(element->part_id == 1);
            }
            else
            {
                CHECK(element == nullptr);   // 不支持单元不出现在导出件里
            }
        }
        // 节点坐标与标量云图逐值相等
        bool nodesEqual = read.nodes.size() == b.ds.nodes.size();
        for (std::size_t i = 0; nodesEqual && i < read.nodes.size(); ++i)
        {
            nodesEqual = read.nodes[i].id == b.ds.nodes[i].id &&
                         static_cast<float>(read.nodes[i].xyz[0]) == static_cast<float>(b.ds.nodes[i].xyz[0]) &&
                         static_cast<float>(read.nodes[i].xyz[1]) == static_cast<float>(b.ds.nodes[i].xyz[1]) &&
                         static_cast<float>(read.nodes[i].xyz[2]) == static_cast<float>(b.ds.nodes[i].xyz[2]);
        }
        CHECK(nodesEqual);
        const auto *temperature = findField(read, 1, "Temperature");
        CHECK(temperature != nullptr);
        if (temperature)
        {
            CHECK(temperature->location == "nodal");
            CHECK(temperature->components.size() == 1);
            std::vector<double> expected;
            for (std::size_t i = 0; i < nodes.size(); ++i)
                expected.push_back(20.0 + static_cast<double>(i + 1));
            CHECK(rowsEqual(*temperature, nodes, expected));
        }
    }

    // ===========================================================================
    // T2 DiscreteKind 10 个枚举 + 导入桥产生不了的源真实类型（Line3 / Quad9）+ 导入期已忽略类型名
    // ===========================================================================
    void testDiscreteKindsAndRareCellTypes()
    {
        std::printf("[T2] DiscreteKind 归类全量、Line3/Quad9、导入时已忽略的类型名\n");
        using DK = MxPostStruct::DiscreteKind;
        using CT = MxPostStruct::CellType;
        using E = MxdbReader::MxdbElementType;
        const MxPostStruct::MeshRef ref{MxPostStruct::MeshId(1), 1};
        std::vector<MxPostStruct::DiscreteElement> discrete;
        const auto make = [&](DK kind, std::optional<std::int64_t> code)
        {
            MxPostStruct::DiscreteElement d;
            d.identity.source = MxPostStruct::SourceObjectKey{
                "hand-cell", static_cast<std::uint64_t>(1000 + discrete.size())};
            d.identity.version = 1;
            d.identity.source_type = "T";
            d.identity.source_type_code = code;
            d.kind = kind;
            for (std::uint32_t node = 0; node < 2; ++node)
            {
                MxPostStruct::NodeEndpoint endpoint;
                endpoint.node = MxPostStruct::EngineeringEntityRef{ref, MxPostStruct::EntityDomain::Point, node};
                d.endpoints.push_back(endpoint);
            }
            discrete.push_back(d);
        };
        make(DK::ConcentratedMass, 110);
        make(DK::Spring, static_cast<std::int64_t>(E::Spring));
        make(DK::Damper, std::nullopt);
        make(DK::Bushing, std::nullopt);
        make(DK::Joint, std::nullopt);
        make(DK::Gap, static_cast<std::int64_t>(E::Gap));
        make(DK::Weld, std::nullopt);
        make(DK::Fastener, std::nullopt);
        make(DK::DisplayOnly, static_cast<std::int64_t>(E::DP3D));   // 离散粒子
        make(DK::DisplayOnly, static_cast<std::int64_t>(E::Rigid));  // 刚性连接
        make(DK::DisplayOnly, std::nullopt);                         // 码缺失：不放行
        make(DK::Unknown, std::nullopt);                             // 未分类：不放行

        const postbridge::MxPostModel model =
            handModel({{CT::Line3, 3}, {CT::Quad9, 9}, {CT::Hex8, 8}}, discrete, {"RBE2", " RBE3 "});
        std::shared_ptr<FakeValueSource> source;
        const auto corpus = handCorpus("t2", model,
                                       {handVariable("Displacement", {"X", "Y", "Z"}), handVariable("Temperature", {"T"})},
                                       source);
        source->variables["Displacement"] = {"X", "Y", "Z"};
        source->variables["Temperature"] = {"T"};
        select(*corpus, 1, "Temperature", "T");

        QTemporaryDir dir;
        const H3dExportRequest request = makeRequest("t2", dir.filePath("t2.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        if (pre.code != H3dExportCode::Ok)
        {
            reportFailure("preflight", pre.failure);
            return;
        }
        CHECK(pre.writableCount == 1);      // Hex8
        CHECK(pre.elementCount == 3 + 12);  // 网格 3 + 离散 12
        CHECK(pre.nodeCount == 20);
        CHECK(pre.lineElementCount == 0);   // Line3 是二次单元，不按杆单元写出
        const auto skipped = skipMap(pre.skipped);
        const std::pair<const char *, std::pair<H3dSkipCategory, int>> expected[] = {
            {"D3B3", {H3dSkipCategory::Quadratic, 1}},           {"九节点四边形", {H3dSkipCategory::Quadratic, 1}},
            {"MASS1", {H3dSkipCategory::ZeroD, 1}},              {"弹簧单元", {H3dSkipCategory::ZeroD, 1}},
            {"阻尼单元", {H3dSkipCategory::ZeroD, 1}},           {"衬套单元", {H3dSkipCategory::ZeroD, 1}},
            {"间隙单元", {H3dSkipCategory::ZeroD, 1}},           {"焊接单元", {H3dSkipCategory::ZeroD, 1}},
            {"紧固件单元", {H3dSkipCategory::ZeroD, 1}},         {"离散粒子", {H3dSkipCategory::ZeroD, 1}},
            {"刚性单元", {H3dSkipCategory::Rigid, 1}},           {"连接单元", {H3dSkipCategory::Other, 1}},
            {"未知类型单元", {H3dSkipCategory::Other, 2}},
        };
        CHECK(skipped.size() == sizeof(expected) / sizeof(expected[0]));
        for (const auto &item : expected)
        {
            const auto it = skipped.find(item.first);
            CHECK(it != skipped.end());
            if (it == skipped.end())
                continue;
            CHECK(it->second.first == item.second.first);
            CHECK(it->second.second == item.second.second);
        }
        // S-10：导入时已忽略的单元类型名（mxdb 桥旁路 unsupportedTypeNames；去首尾空白、去重）
        CHECK((pre.ignoredTypeNames == QStringList({"RBE2", "RBE3"})));

        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        if (result.code != H3dExportCode::Ok)
        {
            reportFailure("write", result.failure);
            return;
        }
        native_readers::Dataset read;
        if (!readBack(request.targetPath, read))
            return;
        CHECK(read.elements.size() == 1);
        CHECK(read.nodes.size() == 20);      // 被跳过单元的节点仍全部写出
        CHECK(read.parts.size() == 1);       // 全部单元被跳过的部件不写出；本例唯一部件含 Hex8
        const auto hints = MIOFile::h3dExportHintTexts(result);
        CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                          { return contains(h, "另有导入时已忽略的单元类型（RBE2、RBE3），同样不在导出件内"); }));
    }

    // ===========================================================================
    // T3 位移节点级缺值（04 条件 C-2 / 02 N-18）与整帧无值（ST-4c）
    // ===========================================================================
    void testDisplacementSparse()
    {
        std::printf("[T3] 位移节点级缺值：稀疏行写出、不补零；整帧无值拒绝\n");
        Builder b = cube();
        for (int f = 1; f <= 3; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<Id> ids;
            std::vector<double> values;
            for (int i = 1; i <= 8; ++i)
            {
                if (f == 2 && i % 2 == 0)
                    continue;   // 帧 2：偶数节点无位移值
                if (f == 3)
                    break;      // 帧 3：整帧无位移值
                ids.push_back(i);
                values.push_back(0.1 * f * i);
                values.push_back(0.0);
                values.push_back(-0.5);
            }
            addField(frame, "Displacement", "nodal", {"X", "Y", "Z"}, ids, values);
            std::vector<double> temperature;
            for (int i = 1; i <= 8; ++i)
                temperature.push_back(f * 10.0 + i);
            addField(frame, "Temperature", "nodal", {"T"}, nodeIds(8), temperature);
        }
        const auto corpus = nativeCorpus(b.ds, "t3");
        select(*corpus, 1, "Temperature", "T");
        // 结果库的位移缓存在节点级是补零的：仅凭它非空无法识别缺值（这正是 C-2 要求按行数核对的原因）
        const auto *cache = corpus->displacementFor(2);
        CHECK(cache != nullptr && cache->size() == 8);

        QTemporaryDir dir;
        // (a) 帧 1~2：帧 2 只有奇数节点有位移
        {
            H3dExportRequest request = makeRequest("t3", dir.filePath("a.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            if (pre.code != H3dExportCode::Ok)
            {
                reportFailure("preflight", pre.failure);
                return;
            }
            CHECK(pre.hasDisplacement && pre.hasCloud);
            CHECK(pre.dispMissingFrames == 1);
            CHECK(pre.dispMissingNodes == 4);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            if (result.code != H3dExportCode::Ok)
            {
                reportFailure("write", result.failure);
                return;
            }
            CHECK(result.dispMissingFrames == 1 && result.dispMissingNodes == 4);
            const auto hints = MIOFile::h3dExportHintTexts(result);
            // 数字两侧空格按 02 v0.7 N-34（R9 已回改模板）
            EXPECT_ANY_CONTAINS(hints, "H3D 导出提示: 位移在 1 帧存在缺值节点（共 4 个节点无位移值），已按实际写出，未补零");
            native_readers::Dataset read;
            if (!readBack(dir.filePath("a.h3d"), read))
                return;
            const auto *frame1 = findField(read, 0, "Displacement");
            const auto *frame2 = findField(read, 1, "Displacement");
            CHECK(frame1 != nullptr && frame2 != nullptr);
            if (!frame1 || !frame2)
                return;
            CHECK((frame1->components == std::vector<std::string>{"X", "Y", "Z"}));
            CHECK(frame1->ids == nodeIds(8));
            CHECK((frame2->ids == std::vector<Id>{1, 3, 5, 7}));   // 缺值节点没有位移行（不补零）
            bool valuesEqual = frame2->values.size() == 4 * 3;
            const Id sparse[4] = {1, 3, 5, 7};
            for (std::size_t r = 0; valuesEqual && r < 4; ++r)
                valuesEqual = nearly(frame2->values[r * 3], 0.1 * 2 * static_cast<double>(sparse[r])) &&
                              nearly(frame2->values[r * 3 + 1], 0.0) &&
                              nearly(frame2->values[r * 3 + 2], -0.5);
            CHECK(valuesEqual);
        }
        // (b) 帧 1~3：帧 3 整帧取不到位移 → ST-4c，不产生文件
        {
            H3dExportRequest request = makeRequest("t3", dir.filePath("b.h3d"), true, 3);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::DisplacementFrameEmpty);
            CHECK(pre.failure.count == 1);
            EXPECT_CONTAINS(MIOFile::h3dExportFailureText(pre.failure),
                            "H3D 导出失败: 范围内有 1 帧取不到位移结果的数据，无法如实写出（不补零），未产生文件");
            CHECK(exists(dir.filePath("b.h3d")) == false);
        }
        // (c) 未开云图：只写位移，提示"未包含云图结果"
        {
            H3dExportRequest request = makeRequest("t3", dir.filePath("c.h3d"), false, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.hasDisplacement && !result.hasCloud);
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(hints.size() == 2);
            CHECK(contains(hints.value(0), "H3D 导出提示: 未包含云图结果（当前视口未开启云图）"));
        }
        // (d) 未开云图且无位移 → ST-4b
        {
            Builder plain = cube();
            addTemperature(plain, 2, 8);
            nativeCorpus(plain.ds, "t3d");
            H3dExportRequest request = makeRequest("t3d", dir.filePath("d.h3d"), false, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::NoResultField);
            CHECK(exists(dir.filePath("d.h3d")) == false);
        }
    }

    // ===========================================================================
    // T5 复数结果：N-14 结果名（分量 × 复部 → ASCII 标识）；显示派生量拒绝（ST-3g）
    // ===========================================================================
    void testComplexResults()
    {
        std::printf("[T5] 复数结果：N-14 结果名；显示派生量拒绝\n");
        Builder b = cube();
        const postbridge::MxPostModel model = translateModel(b.ds);
        std::shared_ptr<FakeValueSource> source;
        const auto corpus = handCorpus("t5", model,
                                       {handVariable("Velocity", {"X", "Y", "Z"}, true),
                                        handVariable("Heat", {""}, true)},
                                       source);
        source->variables["Velocity"] = {"X", "Y", "Z"};
        source->variables["Heat"] = {""};
        QTemporaryDir dir;
        struct Case
        {
            const char *variable;
            const char *component;
            const char *complexPart;
            const char *fieldName;
            double valueBase;   // 期望值 = 1000（帧 1）+ valueBase + 节点序
        };
        // 本产品复部下拉串与值源英文别名 → Real / Imag / Magnitude / Phase（空 = 缺省实部）
        const Case cases[] = {
            {"Velocity", "Y", "虚部", "Velocity - Y (Imag)", 100.0},
            {"Velocity", "X", "", "Velocity - X (Real)", 0.0},
            {"Velocity", "Z", "Img", "Velocity - Z (Imag)", 200.0},
            {"Heat", "", "幅值", "Heat (Magnitude)", 0.0},
            {"Heat", "", "Amplitude", "Heat (Magnitude)", 0.0},
            {"Heat", "", "相位", "Heat (Phase)", 0.0},
            {"Heat", "", "Phase", "Heat (Phase)", 0.0},
            {"Heat", "", "实部", "Heat (Real)", 0.0},
            {"Heat", "", "Real", "Heat (Real)", 0.0},
        };
        int caseIndex = 0;
        for (const auto &item : cases)
        {
            ++caseIndex;
            select(*corpus, 1, item.variable, item.component, "", item.complexPart);
            // 目标文件按用例序号取名：不同复部串可得到同一结果名，而适配层不覆盖已有文件
            H3dExportRequest request = makeRequest("t5", dir.filePath(QString("c%1.h3d").arg(caseIndex)), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            if (pre.code != H3dExportCode::Ok)
            {
                reportFailure("preflight", pre.failure);
                continue;
            }
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            if (result.code != H3dExportCode::Ok)
            {
                reportFailure("write", result.failure);
                continue;
            }
            CHECK(result.resultItems.size() == 1);
            CHECK(result.resultItems.value(0) == QString::fromLatin1(item.fieldName) + QString::fromUtf8("（标量 1 分量，节点位）"));
            native_readers::Dataset read;
            if (!readBack(request.targetPath, read))
                continue;
            const auto *field = findField(read, 0, item.fieldName);
            CHECK(field != nullptr);
            if (!field)
                continue;
            CHECK(field->location == "nodal");
            CHECK(field->components.size() == 1);   // 1 个标量场
            CHECK(field->layers.empty());
            std::vector<double> expected;
            for (std::size_t i = 0; i < 8; ++i)
                expected.push_back(1000.0 + item.valueBase + static_cast<double>(i));
            CHECK(rowsEqual(*field, nodeIds(8), expected));
        }
        // 显示的是派生量（合量）→ ST-3g
        select(*corpus, 1, "Velocity", "Mag", "", "");
        H3dExportRequest request = makeRequest("t5", dir.filePath("g.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::ComplexDerived);
        CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
              QString::fromUtf8("H3D 导出失败: 复数结果\"Velocity\"当前显示的是派生量\"Mag\"，无法对应到 H3D 的规范分量，不支持导出 H3D；请切换到具体的分量与复部后重试，未产生文件"));
        CHECK(exists(request.targetPath) == false);
        // 复部取值不在支持范围 → 本层自有拒绝（ST-10g）
        select(*corpus, 1, "Velocity", "X", "", "whatever");
        const H3dExportPreflight pre2 = MIOFile::h3dExportPreflight(request);
        CHECK(pre2.code == H3dExportCode::LibraryError);
        CHECK(pre2.failure.libraryCode == QString::fromLatin1("H3D_EXPORT_ADAPTER"));
    }

    // ===========================================================================
    // T6 张量：规范分量按名映射逐值相等；可再生白名单内的派生分量省略并按三种表述提示
    // ===========================================================================
    void testTensorDerivedComponents()
    {
        std::printf("[T6] 张量：规范分量逐值相等、派生分量省略并报告\n");
        const std::vector<std::string> canonical = {"XX", "YY", "ZZ", "YZ", "XZ", "XY"};   // mxdb 剪切名序
        const std::vector<std::string> invariants = {"vonMises",   "Max Principal",    "Mid Principal",
                                                     "Min Principal", "Max Principal(abs)", "Max Shear",
                                                     "Tresca",    "Pressure"};
        const auto addTensor = [&](Builder &builder, const char *name, const std::vector<std::string> &comps)
        {
            for (int f = 1; f <= 2; ++f)
            {
                native_readers::Frame &frame = builder.addFrame(0.5 * f);
                std::vector<double> values;
                for (int i = 1; i <= 8; ++i)
                {
                    // 14 分量记录（02 v0.6 R8 起 ST-4e 生效）：派生分量按本产品闭式公式由
                    // 6 个规范分量算出后随记录存储（H0 张量剪切自洽——标准数据形态）；
                    // 6 分量记录只填规范分量。规范分量值 = cc*10 + i（H3D 序 XX YY ZZ XY YZ
                    // ZX 对应记录内 cc 0/1/2/5/3/4——记录内剪切名序是 YZ,XZ,XY）
                    const std::array<double, 6> h3d = {f * 100.0 + i, f * 100.0 + 10.0 + i, f * 100.0 + 20.0 + i,
                                                       f * 100.0 + 50.0 + i, f * 100.0 + 30.0 + i,
                                                       f * 100.0 + 40.0 + i};
                    double s[3];
                    principal3(h3d, s);
                    for (std::size_t cc = 0; cc < comps.size(); ++cc)
                    {
                        double v = f * 100.0 + static_cast<double>(cc) * 10.0 + i;
                        if (comps.size() == 14 && cc >= 6)
                        {
                            const std::string &comp = comps[cc];
                            if (comp == "vonMises")
                                v = std::sqrt(0.5 * ((h3d[0] - h3d[1]) * (h3d[0] - h3d[1]) +
                                                     (h3d[1] - h3d[2]) * (h3d[1] - h3d[2]) +
                                                     (h3d[2] - h3d[0]) * (h3d[2] - h3d[0])) +
                                              3.0 * (h3d[3] * h3d[3] + h3d[4] * h3d[4] + h3d[5] * h3d[5]));
                            else if (comp == "Pressure")
                                v = -(h3d[0] + h3d[1] + h3d[2]) / 3.0;
                            else if (comp == "Max Principal") v = s[0];
                            else if (comp == "Mid Principal") v = s[1];
                            else if (comp == "Min Principal") v = s[2];
                            else if (comp == "Max Principal(abs)")
                                v = std::fabs(s[0]) >= std::fabs(s[2]) ? s[0] : s[2];
                            else if (comp == "Max Shear") v = 0.5 * (s[0] - s[2]);
                            else if (comp == "Tresca") v = s[0] - s[2];
                        }
                        values.push_back(v);
                    }
                }
                addField(frame, name, "nodal", comps, nodeIds(8), values);
            }
        };
        std::vector<std::string> fourteen = canonical;
        fourteen.insert(fourteen.end(), invariants.begin(), invariants.end());
        Builder b = cube();
        addTensor(b, "StressLike", fourteen);
        const auto corpus = nativeCorpus(b.ds, "t6");
        QTemporaryDir dir;
        // 读回后分量序为 H3D 规范序 XX/YY/ZZ/XY/YZ/ZX：对应记录内的下标 0/1/2/5/3/4
        const std::size_t readIndex[6] = {0, 1, 2, 5, 3, 4};
        for (const char *display : {"XX", "vonMises", "Max Principal", "Max Principal(abs)", "Pressure"})
        {
            select(*corpus, 1, "StressLike", display);
            H3dExportRequest request = makeRequest("t6", dir.filePath(QString::fromLatin1(display) + ".h3d"), true, 2);
            request.targetPath = dir.filePath(QString::fromLatin1(display).replace(' ', '_') + ".h3d");
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            if (pre.code != H3dExportCode::Ok)
            {
                reportFailure("preflight", pre.failure);
                continue;
            }
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            if (result.code != H3dExportCode::Ok)
            {
                reportFailure("write", result.failure);
                continue;
            }
            CHECK(result.cloudComponentCount == 6);
            CHECK(result.resultItems == QStringList({"StressLike（张量 6 分量，节点位）"}));
            CHECK((result.omittedVonMises == QStringList({"vonMises"})));
            CHECK(!result.engineeringShear);   // H0（张量剪切）自洽
            CHECK(result.omittedInvariants == QStringList({"Max Principal", "Mid Principal", "Min Principal",
                                                           "Max Principal(abs)", "Max Shear", "Tresca", "Pressure"}));
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"StressLike\"的派生量\"vonMises\"未单独写入文件；文件以该变量的规范分量（6 分量）承载；重新导入本产品时可由规范分量重新计算得到，仅用本产品的命令行工具或其他软件回读时不保证自动出现该量，需按规范分量自行计算"); }));
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"StressLike\"的张量派生量\"Max Principal、Mid Principal、Min Principal、Max Principal(abs)、Max Shear、Tresca、Pressure\"未单独写入文件；文件以该变量的规范分量（6 分量）承载，这些量可由规范分量重新计算得到；重新导入本产品时仅自动补算 von Mises，其余不会自动出现，如需该量请在查看端按规范分量计算（同名派生量在不同软件中的定义可能不同）"); }));
            native_readers::Dataset read;
            if (!readBack(request.targetPath, read))
                continue;
            CHECK(read.frames.size() == 2);
            for (std::size_t f = 0; f < read.frames.size(); ++f)
            {
                // 文件里只有该张量场：没有任何派生标量场
                CHECK(read.frames[f].fields.size() == 1);
                const auto *field = read.frames[f].fields.empty() ? nullptr : &read.frames[f].fields[0];
                if (!field)
                    continue;
                CHECK((field->components == std::vector<std::string>{"XX", "YY", "ZZ", "XY", "YZ", "ZX"}));
                bool valuesEqual = field->values.size() == 8 * 6;
                for (int i = 0; valuesEqual && i < 8; ++i)
                    for (std::size_t c = 0; c < 6; ++c)
                        valuesEqual = nearly(field->values[static_cast<std::size_t>(i) * 6 + c],
                                              (static_cast<double>(f) + 1) * 100.0 +
                                                  static_cast<double>(readIndex[c]) * 10.0 + (i + 1));
                CHECK(valuesEqual);
            }
        }
        // 原生源桥给标准六张量追加 vonMises 伪分量：记录 7 分量 → 写出 6 个规范分量
        Builder six = cube();
        addTensor(six, "StressSix", canonical);
        const auto corpus6 = nativeCorpus(six.ds, "t6b");
        select(*corpus6, 1, "StressSix", "vonMises");
        {
            H3dExportRequest request = makeRequest("t6b", dir.filePath("six.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK((result.omittedVonMises == QStringList({"vonMises"})));
            CHECK(result.omittedInvariants.isEmpty());
            native_readers::Dataset read;
            if (readBack(request.targetPath, read) && !read.frames.empty() && !read.frames[0].fields.empty())
            {
                const auto &field = read.frames[0].fields[0];
                CHECK(field.name == "StressSix");
                CHECK((field.components == std::vector<std::string>{"XX", "YY", "ZZ", "XY", "YZ", "ZX"}));
                CHECK(read.frames[0].fields.size() == 1);
            }
            else
            {
                CHECK(false);
            }
        }
        // 显示量是白名单外、且不是记录内分量的派生量：写规范分量并如实提示（不承诺可重新得到）
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            std::shared_ptr<FakeValueSource> source;
            const auto hand = handCorpus("t6c", model, {handVariable("TensorH", canonical)}, source);
            source->variables["TensorH"] = canonical;
            select(*hand, 1, "TensorH", "SomeQuantity");
            H3dExportRequest request = makeRequest("t6c", dir.filePath("h.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.otherDerivedDisplay == QString("SomeQuantity"));
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 当前显示量\"SomeQuantity\"为派生量，未写入文件；文件以云图变量\"TensorH\"的规范分量（6 分量）承载，如需该量请在读取端按规范分量计算"); }));
        }
        // 矢量：合量显示量（伪分量 Mag，不在记录内）→ 文件以 3 个规范分量承载并提示；
        // 仅用本库回读时自动派生合量场
        {
            Builder vec = cube();
            for (int f = 1; f <= 2; ++f)
            {
                native_readers::Frame &frame = vec.addFrame(0.5 * f);
                std::vector<double> values;
                for (int i = 1; i <= 8; ++i)
                {
                    values.push_back(f * 1.0 * i);
                    values.push_back(2.0 * i);
                    values.push_back(-3.0);
                }
                addField(frame, "Velocity2", "nodal", {"X", "Y", "Z"}, nodeIds(8), values);
            }
            const auto corpusV = nativeCorpus(vec.ds, "t6d");
            select(*corpusV, 1, "Velocity2", "Mag");
            H3dExportRequest request = makeRequest("t6d", dir.filePath("v.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.omittedMagnitudes == QStringList({"Mag"}));
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"Velocity2\"的合量\"Mag\"未单独写入文件；文件以该变量的规范分量（3 分量）承载，该合量可由规范分量重新计算得到（本库回读与重新导入本产品时自动派生）"); }));
            native_readers::Dataset read;
            if (readBack(request.targetPath, read) && !read.frames.empty())
            {
                const auto *field = findField(read, 0, "Velocity2");
                CHECK((field != nullptr && field->components == std::vector<std::string>{"X", "Y", "Z"}));
                const auto *magnitude = findField(read, 0, "Velocity2 Magnitude");
                CHECK(magnitude != nullptr);
                if (field && magnitude && magnitude->ids.size() == 8)
                {
                    bool derivedOk = true;
                    for (std::size_t r = 0; r < 8; ++r)
                        derivedOk = derivedOk &&
                                    nearly(magnitude->values[r], std::sqrt(1.0 * (r + 1) * (r + 1) + 4.0 * (r + 1) * (r + 1) + 9.0));
                    CHECK(derivedOk);
                }
            }
            else
            {
                CHECK(false);
            }
        }
    }

    // ===========================================================================
    // T7 规范分量识别不出（ST-3d）与含不可再生分量（ST-3e）：整变量拒绝、不产生文件
    // ===========================================================================
    void testRejectedVariables()
    {
        std::printf("[T7] ST-3d / ST-3e 拒绝\n");
        struct Case
        {
            std::vector<std::string> comps;
            H3dExportCode code;
            QString mustContain;
        };
        const auto U = [](const char *text) { return QString::fromUtf8(text); };
        const std::vector<Case> cases = {
            {{"XX", "YY", "ZZ", "YZ", "XZ", "XY", "CID"}, H3dExportCode::UnregenerableComponents,
             U("H3D 导出失败: 云图变量\"Var\"含无法在 H3D 中如实承载的分量\"CID\"（规范分量之外，且不能由规范分量重新得到），为不丢失数据已拒绝导出，请切换到其他变量后重试，未产生文件")},
            {{"XX", "YY", "ZZ", "XY", "YZ", "ZX", "S1"}, H3dExportCode::UnregenerableComponents,
             U("含无法在 H3D 中如实承载的分量\"S1\"")},
            {{"X", "Y", "Z", "Intensity"}, H3dExportCode::UnregenerableComponents,
             U("含无法在 H3D 中如实承载的分量\"Intensity\"")},
            {{"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "FiberDist"}, H3dExportCode::UnregenerableComponents,
             U("含无法在 H3D 中如实承载的分量\"FiberDist\"")},   // 已省略的白名单内分量不列入被拒清单
            {{"P1", "P2", "P3"}, H3dExportCode::UnrecognizedComponents,
             U("H3D 导出失败: 云图变量\"Var\"无法对应到 H3D 的规范分量，不支持导出 H3D。该变量在数据源中的分量为\"P1、P2、P3\"（共 3 个），H3D 只承载分量名可识别的标量 1 / 矢量 3 / 张量 6；请切换到其他变量后重试，未产生文件")},
            {{"RX", "RY", "RZ"}, H3dExportCode::UnrecognizedComponents, U("为\"RX、RY、RZ\"（共 3 个）")},
            {{"A", "B"}, H3dExportCode::UnrecognizedComponents, U("为\"A、B\"（共 2 个）")},
            {{"XX", "YY", "ZZ", "XY", "YZ"}, H3dExportCode::UnrecognizedComponents, U("（共 5 个）")},
            {{"X", "Y", "Z", "U1"}, H3dExportCode::UnrecognizedComponents, U("（共 4 个）")},
        };
        QTemporaryDir dir;
        int index = 0;
        for (const auto &item : cases)
        {
            ++index;
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            std::shared_ptr<FakeValueSource> source;
            const auto corpus = handCorpus("t7", model, {handVariable("Var", item.comps)}, source, 1);
            select(*corpus, 1, "Var", item.comps.front().c_str());
            H3dExportRequest request = makeRequest("t7", dir.filePath(QString("r%1.h3d").arg(index)), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == item.code);
            checkText(MIOFile::h3dExportFailureText(pre.failure).contains(item.mustContain),
                      MIOFile::h3dExportFailureText(pre.failure), item.mustContain, __LINE__, false);
            CHECK(exists(request.targetPath) == false);
        }
    }

    // ===========================================================================
    // T10 单元位云图 + 模型含被跳过单元：属于未导出单元的结果行不写出并计数（N-23）
    // ===========================================================================
    void testElementDomainWithSkippedElements()
    {
        std::printf("[T10] 单元位结果：未导出单元的行不写出并计数\n");
        Builder b;
        b.addPart(1, "Solid");
        b.addPart(2, "Quadratic");
        b.addElement(10, 1, 340, b.addNodes(4));
        b.addElement(20, 2, 341, b.addNodes(10));
        const std::vector<std::string> comps = {"XX", "YY", "ZZ", "XY", "YZ", "XZ"};
        for (int f = 1; f <= 2; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<double> values;
            for (Id e : {Id(10), Id(20)})
                for (std::size_t c = 0; c < comps.size(); ++c)
                    values.push_back(f * 100.0 + static_cast<double>(c) * 10.0 + static_cast<double>(e));
            addField(frame, "StressE", "element", comps, {10, 20}, values);
        }
        const auto corpus = nativeCorpus(b.ds, "t10");
        select(*corpus, 1, "StressE", "XX", "", "", 1);
        QTemporaryDir dir;
        H3dExportRequest request = makeRequest("t10", dir.filePath("t10.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        CHECK(pre.writableCount == 1);
        CHECK(pre.skipped.size() == 1);
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        if (result.code != H3dExportCode::Ok)
        {
            reportFailure("write", result.failure);
            return;
        }
        CHECK(result.unexportedElementRows == 2);   // 2 帧 × 1 个未导出单元
        CHECK(result.resultItems == QStringList({"StressE（张量 6 分量，单元位）"}));
        CHECK(result.cloudMissingFrames == 0);      // 只按将写出的单元计缺值
        CHECK(contains(MIOFile::h3dExportDetailText(result), "；属于未导出单元的结果行：2 行；结果项：StressE（张量 6 分量，单元位）；耗时 "));
        native_readers::Dataset read;
        if (!readBack(request.targetPath, read))
            return;
        const auto *field = findField(read, 0, "StressE");
        CHECK(field != nullptr);
        if (!field)
            return;
        CHECK(field->location == "element");
        CHECK(field->ids == std::vector<Id>{10});
        std::vector<double> expected;
        for (std::size_t c = 0; c < 6; ++c)
            expected.push_back(100.0 + static_cast<double>(c) * 10.0 + 10.0);
        // 记录分量序 XX/YY/ZZ/XY/YZ/XZ 即规范序：回读序 XX/YY/ZZ/XY/YZ/ZX 逐位对应
        const std::size_t index[6] = {0, 1, 2, 3, 4, 5};
        for (std::size_t c = 0; c < 6; ++c)
            expected[c] = 100.0 + static_cast<double>(index[c]) * 10.0 + 10.0;
        const bool rowsOk = rowsEqual(*field, {10}, expected);
        CHECK(rowsOk);
        if (!rowsOk)
        {
            std::printf("    read: ids=%zu values=%zu comps=%zu [", field->ids.size(), field->values.size(),
                        field->components.size());
            for (std::size_t c = 0; c < field->components.size(); ++c)
                std::printf("%s%s", c ? "/" : "", field->components[c].c_str());
            std::printf("]\n    read values   :");
            for (double v : field->values)
                std::printf(" %g", v);
            std::printf("\n    expected values:");
            for (double v : expected)
                std::printf(" %g", v);
            std::printf("\n");
        }
    }

    // ===========================================================================
    // T11 层变量：选定层照写；未选层按数据源区分（原生源按显示值写出无层场 / mxdb 源拒绝）
    // ===========================================================================
    void testLayeredVariables()
    {
        std::printf("[T11] 层变量：选定层 / 未选层（原生源写出、mxdb 源拒绝）\n");
        Builder b = cube();
        for (int f = 1; f <= 2; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<double> values;
            for (int i = 1; i <= 8; ++i)
            {
                values.push_back(i * 10.0);   // 层 Z1
                values.push_back(i * 10.0 + 1.0);   // 层 Z2
            }
            addField(frame, "ShellT", "nodal", {"T"}, nodeIds(8), values, {"Z1", "Z2"});
        }
        const auto corpus = nativeCorpus(b.ds, "t11");
        QTemporaryDir dir;
        // (a) 选定层 Z2：层信息保留，值等于该层值
        {
            select(*corpus, 1, "ShellT", "T", "Z2");
            H3dExportRequest request = makeRequest("t11", dir.filePath("a.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(!result.layerUnselected);
            CHECK(result.resultItems == QStringList({"ShellT（标量 1 分量，节点位，层 Z2）"}));
            native_readers::Dataset read;
            if (readBack(request.targetPath, read))
            {
                const auto *field = findField(read, 0, "ShellT");
                CHECK(field != nullptr);
                if (field)
                {
                    CHECK(field->layers == std::vector<std::string>{"Z2"});
                    std::vector<double> expected;
                    for (int i = 1; i <= 8; ++i)
                        expected.push_back(i * 10.0 + 1.0);
                    CHECK(rowsEqual(*field, nodeIds(8), expected));
                }
            }
        }
        // (b) 原生源未选层：按界面当前显示值（跨层平均）写出无层场并提示
        {
            select(*corpus, 1, "ShellT", "T", "");
            H3dExportRequest request = makeRequest("t11", dir.filePath("b.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.layerUnselected);
            CHECK(result.resultItems == QStringList({"ShellT（标量 1 分量，节点位）"}));
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"ShellT\"未选定层，已按界面当前显示值写出，文件内不带层信息"); }));
            native_readers::Dataset read;
            if (readBack(request.targetPath, read))
            {
                const auto *field = findField(read, 0, "ShellT");
                CHECK(field != nullptr);
                if (field)
                {
                    CHECK(field->layers.empty());
                    std::vector<double> expected;
                    for (int i = 1; i <= 8; ++i)
                        expected.push_back(i * 10.0 + 0.5);
                    CHECK(rowsEqual(*field, nodeIds(8), expected));
                }
            }
        }
        // (c) mxdb 值源未选层：取不到显示值 → ST-3f
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            std::shared_ptr<FakeValueSource> source;
            postbridge::FrameVariableMetadata variable = handVariable("ShellF", {"T"}, false, {"Z1", "Z2"});
            const auto hand = handCorpus("t11c", model, {variable}, source, 1);
            source->variables["ShellF"] = {"T"};
            source->layered.insert("ShellF");
            select(*hand, 1, "ShellF", "T", "");
            H3dExportRequest request = makeRequest("t11c", dir.filePath("c.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::LayerNotSelected);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
                  QString::fromUtf8("H3D 导出失败: 云图变量\"ShellF\"为层变量且未选定层，当前数据源不支持按未选定层状态导出 H3D，请先选定层再导出，未产生文件"));
            CHECK(exists(request.targetPath) == false);
        }
    }

    // ===========================================================================
    // T12 各失败分支的码与文案（ST-1 / 3a / 3b / 3c / 4a / 4d / 6a / 10f 与面板侧按码查表的几条）
    // ===========================================================================
    void testRejectionCodes()
    {
        std::printf("[T12] 失败分支的码与文案\n");
        QTemporaryDir dir;
        const auto U = [](const char *text) { return QString::fromUtf8(text); };
        // ST-1：无当前结果库
        {
            const H3dExportRequest request = makeRequest("no-such-corpus", dir.filePath("x.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::NoResult);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) == U("H3D 导出失败: 当前视口无结果数据，无法导出，未产生文件"));
        }
        Builder b = cube();
        addTemperature(b, 2, 8);
        const auto corpus = nativeCorpus(b.ds, "t12");
        select(*corpus, 1, "Temperature", "T");
        // ST-3a：派生工况
        {
            postbridge::FrameMetadata metadata;
            metadata.caseName = "c";
            const int derived = corpus->appendDerivedFrame("Derived", 1, metadata,
                                                           postbridge::PostCorpus::DerivedFrameValues{});
            CHECK(derived > 2);
            H3dExportRequest request = makeRequest("t12", dir.filePath("a.h3d"), true, 1);
            request.currentFrame = derived;
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::DerivedCase);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
                  U("H3D 导出失败: 派生工况暂不支持导出 H3D，请切换到文件工况后重试，未产生文件"));
        }
        // ST-3b：角点数据
        {
            H3dExportRequest request = makeRequest("t12", dir.filePath("b.h3d"), true, 2);
            request.useCornerData = true;
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::CornerData);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
                  U("H3D 导出失败: 当前云图使用了角点数据，暂不支持导出 H3D，请关闭\"使用角点数据\"后重试，未产生文件"));
        }
        // ST-3c：整体/部件位
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            std::shared_ptr<FakeValueSource> source;
            postbridge::FrameVariableMetadata variable = handVariable("GlobalVar", {"G"});
            variable.varType = 2;
            const auto hand = handCorpus("t12c", model, {variable}, source, 1);
            select(*hand, 1, "GlobalVar", "G", "", "", 2);
            H3dExportRequest request = makeRequest("t12c", dir.filePath("c.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::GlobalLocation);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
                  U("H3D 导出失败: 云图变量\"GlobalVar\"为整体/部件位结果，无网格数据位，不支持导出 H3D，请切换到节点位或单元位的变量，未产生文件"));
        }
        // ST-4a：无帧（两种文案）
        {
            H3dExportRequest request = makeRequest("t12", dir.filePath("d.h3d"), true, 2);
            request.frameIds.clear();
            request.caseFrameIds.clear();
            H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::NoFrames);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) == U("H3D 导出失败: 当前视口无帧数据，无法导出，未产生文件"));
            request.frameDomainSpecified = true;
            request.frameDomainFirst = 3;
            request.frameDomainLast = 7;
            pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::NoFrames);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) ==
                  U("H3D 导出失败: 浮层动画帧域（3~7）内当前工况无帧，请调整动画帧范围后重试，未产生文件"));
        }
        // ST-4d：帧间网格模型不一致
        {
            Builder other = cube();
            postbridge::FrameMetadata metadata;
            metadata.caseName = "Subcase 1";   // 与帧 1 同工况（否则先命中"帧集合跨工况"的自有拒绝）
            corpus->setFrameEntry(2, std::make_shared<const postbridge::MxPostModel>(translateModel(other.ds)),
                                  metadata);
            H3dExportRequest request = makeRequest("t12", dir.filePath("e.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::MeshMismatch);
            EXPECT_TEXT(MIOFile::h3dExportFailureText(pre.failure),
                        U("H3D 导出失败: 导出范围内各帧的网格模型不一致（变拓扑数据），暂不支持导出 H3D，请缩小帧范围至网格一致的帧后重试，未产生文件"));
        }
        // ST-6a：全部单元不支持
        {
            Builder only;
            only.addPart(1, "P");
            only.addElement(10, 1, 341, only.addNodes(10));
            addTemperature(only, 1, 10);
            nativeCorpus(only.ds, "t12f");
            select(*nativeCorpus(only.ds, "t12f"), 1, "Temperature", "T");
            H3dExportRequest request = makeRequest("t12f", dir.filePath("f.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::AllElementsUnsupported);
            // 预检被拒时计数字段不填（只在成功时填）：数量在 failure.count / failure.skipped
            CHECK(pre.failure.count == 1);
            CHECK(pre.failure.skipped.size() == 1);
            CHECK(pre.failure.skipped.empty() || pre.failure.skipped[0].displayName == QString::fromLatin1("D3T10"));
            EXPECT_TEXT(MIOFile::h3dExportFailureText(pre.failure),
                        U("H3D 导出失败: 模型 1 个单元均不支持导出 H3D（D3T10: 1），无可写单元，未产生文件"));
        }
        // ST-10f：编号超限由库拒收（02 v0.7 R11 / 复审 V-6：适配层不做编号预判，库预检先于
        // 打开输出文件、不产生文件；中文原因经 failure.libraryReason 原样带回）
        {
            Builder big;
            big.addPart(1, "P");
            std::vector<Id> ids;
            for (int i = 0; i < 8; ++i)
            {
                const Id id = 3000000000LL + i;
                ids.push_back(id);
                big.ds.nodes.push_back(native_readers::Node{id, {double(i), 0.0, 0.0}});
            }
            big.addElement(10, 1, 380, ids);
            native_readers::Frame &frame = big.addFrame(1.0);
            std::vector<double> values(8, 1.0);
            addField(frame, "Temperature", "nodal", {"T"}, ids, values);
            nativeCorpus(big.ds, "t12g");
            select(*nativeCorpus(big.ds, "t12g"), 1, "Temperature", "T");
            H3dExportRequest request = makeRequest("t12g", dir.filePath("g.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);   // 预检不再拦编号
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::IdentifierOverflow);
            CHECK(result.failure.libraryReason == QString::fromUtf8("节点编号超出 32 位范围：3000000000"));
            EXPECT_TEXT(MIOFile::h3dExportFailureText(result.failure),
                        U("H3D 导出失败: 节点/单元编号无效，无法导出（节点编号超出 32 位范围：3000000000），未产生文件"));
            CHECK(exists(request.targetPath) == false);   // 库预检先于打开输出文件
            CHECK(tempLeftover(request.targetPath) == false);
        }
        // 面板侧判定、按码查表的几条文案
        {
            MIOFile::H3dExportFailure failure;
            failure.code = H3dExportCode::Busy;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出进行中，请等待当前导出完成"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::DirCreateFailed;
            failure.path = "E:/w";
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  U("H3D 导出失败: 无法创建工作目录（E:/w），请检查工作目录设置，未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::DiskFull;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出失败: 磁盘空间不足，请清理磁盘或更换工作目录，未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::TargetLocked;
            failure.path = "E:/a.h3d";
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  U("H3D 导出失败: 目标文件被占用（E:/a.h3d），请关闭占用该文件的程序后重试，已有文件未改动"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::SourceAlias;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出失败: 目标路径与源结果文件相同，已拒绝写出，源文件未改动"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::OutOfMemory;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出失败: 内存不足，请关闭其他程序或缩小导出帧范围后重试，未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::IdentifierOverflow;
            failure.libraryReason = U("节点编号非正：-3");
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  U("H3D 导出失败: 节点/单元编号无效，无法导出（节点编号非正：-3），未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::LibraryError;
            failure.libraryCode = "H3D_WRITE_WRITE_FAILED";
            failure.libraryReason = U("写出文件失败");
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出失败: H3D_WRITE_WRITE_FAILED 写出文件失败，未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::TempCleanupFailed;
            failure.path = "E:/a.h3d.mx~tmp";
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  U("H3D 导出已取消，未产生文件，但临时文件未能删除（E:/a.h3d.mx~tmp），请关闭占用该文件的程序后手动删除"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::Unexpected;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("H3D 导出失败: 发生未预期错误，未产生文件"));
            failure = MIOFile::H3dExportFailure();
            failure.code = H3dExportCode::Cancelled;
            CHECK(MIOFile::h3dExportFailureText(failure) == U("已取消 H3D 导出"));
        }
    }

    // ===========================================================================
    // T13 部件与模型名（FR-13 / N-4）、帧名与模态帧（FR-05 / N-15）
    // ===========================================================================
    void testPartsFramesAndModal()
    {
        std::printf("[T13] 部件、模型名、帧名、模态帧\n");
        // 全部单元被跳过的部件不写出；节点仍全部写出
        Builder b;
        b.addPart(1, "PartA");
        b.addPart(2, "PartB");
        b.addElement(10, 1, 380, b.addNodes(8));
        b.addElement(20, 2, 341, b.addNodes(10));
        addTemperature(b, 1, 18);
        select(*nativeCorpus(b.ds, "t13"), 1, "Temperature", "T");
        QTemporaryDir dir;
        {
            H3dExportRequest request = makeRequest("t13", dir.filePath("a.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.frameCount == 1);
            // 单帧：帧 a（共 1 帧）；开始提示写 帧 a
            CHECK(MIOFile::h3dExportDetailText(result) ==
                  QString::fromUtf8("导出详情: 工况 Subcase 1；帧 1（共 1 帧）；节点 18；单元 1（已跳过 1 个单元：D3T10: 1）；结果项：Temperature（标量 1 分量，节点位）；耗时 ") +
                      QString::number(result.elapsedMs / 1000.0, 'f', 1) + QString::fromUtf8(" 秒"));
            CHECK(MIOFile::h3dExportStartText(request, pre) == QString::fromUtf8("开始导出 H3D: a.h3d（工况 Subcase 1，帧 1）"));
            native_readers::Dataset read;
            if (readBack(request.targetPath, read))
            {
                CHECK(read.name == "m");   // 模型名
                CHECK(read.parts.size() == 1);
                CHECK(read.parts.empty() || read.parts[0].name == "PartA");
                CHECK(read.nodes.size() == 18);
                CHECK(read.frames.size() == 1);
                const bool frameNameOk = read.frames[0].name.find("1:Time = 5.000E-01") != std::string::npos;
                CHECK(frameNameOk);
                if (!frameNameOk)
                    std::printf("    frame name: \"%s\"\n", read.frames[0].name.c_str());
            }
        }
        // 模态帧：帧名 Mode N - F = 频率（频率全精度），阶号提示（N-15）
        Builder m = cube();
        {
            native_readers::Frame &frame = m.addFrame(12.345678901234567, 2);
            std::vector<double> values;
            for (int i = 1; i <= 8; ++i)
                values.push_back(i);
            addField(frame, "Temperature", "nodal", {"T"}, nodeIds(8), values);
        }
        const auto corpus = nativeCorpus(m.ds, "t13m");
        select(*corpus, 1, "Temperature", "T");
        {
            H3dExportRequest request = makeRequest("t13m", dir.filePath("m.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(result.modalOrderHint);
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 模态帧名中的阶号为文件内帧序号，可能与实际模态阶数不一致，请以帧名中的频率为准"); }));
            native_readers::Dataset read;
            if (readBack(request.targetPath, read) && !read.frames.empty())
            {
                CHECK(read.frames[0].domain_type == 2);
                CHECK(nearly(read.frames[0].time, 12.345678901234567));
                CHECK(read.frames[0].name.find("Mode 1 - F = 12.345678901234567") != std::string::npos);
            }
            else
            {
                CHECK(false);
            }
        }
    }

    // ===========================================================================
    // T9 取消（FR-14）：预检阶段、写出阶段；不产生文件、无临时文件；进度只增不减；不覆盖已有文件
    // ===========================================================================
    void testCancelAndProgress()
    {
        std::printf("[T9] 取消与进度\n");
        Builder b = cube();
        for (int f = 1; f <= 30; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<double> values;
            for (int i = 1; i <= 8; ++i)
            {
                values.push_back(0.1 * f * i);
                values.push_back(0.0);
                values.push_back(0.0);
            }
            addField(frame, "Displacement", "nodal", {"X", "Y", "Z"}, nodeIds(8), values);
            std::vector<double> temperature;
            for (int i = 1; i <= 8; ++i)
                temperature.push_back(f * 10.0 + i);
            addField(frame, "Temperature", "nodal", {"T"}, nodeIds(8), temperature);
        }
        const auto corpus = nativeCorpus(b.ds, "t9");
        select(*corpus, 1, "Temperature", "T");
        QTemporaryDir dir;
        H3dExportRequest request = makeRequest("t9", dir.filePath("c.h3d"), true, 30);
        // (a) 预检阶段（位移行数核对的检查点）取消
        {
            const MIOFile::H3dExportTick tick = [](const MIOFile::H3dExportProgress &p)
            {
                return p.stage != 0;   // 预检阶段即取消
            };
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request, tick);
            CHECK(pre.code == H3dExportCode::Cancelled);
            CHECK(MIOFile::h3dExportFailureText(pre.failure) == QString::fromUtf8("已取消 H3D 导出"));
            CHECK(exists(request.targetPath) == false);
        }
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        // (b) 写出阶段在第 3 帧完成后取消
        {
            bool requested = false;
            const MIOFile::H3dExportTick tick = [&requested](const MIOFile::H3dExportProgress &p)
            {
                if (p.stage == 1 && p.frameDone >= 3)
                {
                    requested = true;
                    return false;
                }
                return true;
            };
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre, tick);
            CHECK(requested);
            CHECK(result.code == H3dExportCode::Cancelled);
            CHECK(MIOFile::h3dExportFailureText(result.failure) == QString::fromUtf8("已取消 H3D 导出"));
            CHECK(exists(request.targetPath) == false);   // 不产生文件
            CHECK(tempLeftover(request.targetPath) == false);   // 临时文件已删除
        }
        // (c) 完整导出：进度阶段号与已完成帧数只增不减，写出阶段每帧恰推进一次
        {
            int lastStage = -1;
            int lastDone = 0;
            bool monotonic = true;
            int framesSeen = 0;
            std::set<int> doneValues;
            const MIOFile::H3dExportTick tick = [&](const MIOFile::H3dExportProgress &p)
            {
                monotonic = monotonic && p.stage >= lastStage && p.frameDone >= lastDone;
                lastStage = p.stage;
                lastDone = p.frameDone;
                if (p.stage == 1 && doneValues.insert(p.frameDone).second)
                    ++framesSeen;
                return true;
            };
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre, tick);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(monotonic);
            CHECK(framesSeen == 30);
            CHECK(lastDone == 29);
            CHECK(exists(request.targetPath));
        }
        // (d) 目标已存在：不覆盖（refuse_existing → 库侧 TargetExists，映射 ST-10g）
        {
            const qint64 sizeBefore = QFileInfo(request.targetPath).size();
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::LibraryError);
            CHECK(result.failure.libraryCode == QString::fromLatin1("H3D_WRITE_TARGET_EXISTS"));
            CHECK(QFileInfo(request.targetPath).size() == sizeBefore);
            CHECK(tempLeftover(request.targetPath) == false);
        }
    }

    // ===========================================================================
    // 标准验证数据（mxdb 多帧）：MxNewChainSession + 读器层建语料（与导入线程 mIMxdbFile1::run
    // 相同的语料构建代码）。帧文件表按文件名尾部序号排序（_1、_2 …）
    // ===========================================================================
    struct Sample
    {
        QString initFile;
        std::vector<QString> frameFiles;
        QString postName;
    };

    std::uint32_t fileVersion(const QString &path)
    {
        std::ifstream stream(path.toStdWString(), std::ios::in | std::ios::binary);
        std::uint32_t version = 0;
        stream.read(reinterpret_cast<char *>(&version), 4);
        return version;
    }

    int frameSerial(const QString &path)
    {
        const QString base = QFileInfo(path).completeBaseName();
        const int cut = base.lastIndexOf(QLatin1Char('_'));
        bool ok = false;
        const int serial = cut >= 0 ? base.mid(cut + 1).toInt(&ok) : 0;
        return ok ? serial : 0;
    }

    Sample loadSample(const QString &dir)
    {
        Sample sample;
        const QStringList files = QDir(dir).entryList(QStringList{"*.mxdb0", "*.mxdb"}, QDir::Files, QDir::Name);
        for (const QString &file : files)
        {
            if (file.endsWith(QLatin1String(".mxdb0"), Qt::CaseInsensitive))
                sample.initFile = QDir(dir).filePath(file);
            else
                sample.frameFiles.push_back(QDir(dir).filePath(file));
        }
        std::stable_sort(sample.frameFiles.begin(), sample.frameFiles.end(),
                         [](const QString &a, const QString &b) { return frameSerial(a) < frameSerial(b); });
        sample.postName = QFileInfo(sample.initFile).completeBaseName();
        return sample;
    }

    // 与 MxNewChainSession::projectInitial / projectResult / makeBridgeSessionOpaque
    //（mIMxdbFileNewChain.cpp）相同的语料构建调用：桥翻译初始帧模型与逐帧元数据 → PostCorpus
    // 文件构造 → 逐帧登记。该类未导出（无 MIOFILE_EXPORT），测试不能直接链接，故在此按其实现
    // 逐调用复刻（不含"帧内嵌模型与初始模型不同则重译"的变拓扑分支，标准数据不涉及）。
    std::shared_ptr<postbridge::PostCorpus> buildMxdbCorpus(const Sample &sample,
                                                            MxdbReader::MxdbProductLine line)
    {
        try
        {
            std::shared_ptr<const postbridge::MxPostModel> model;
            {
                std::ifstream stream;
                auto reader = MxdbReader::createMxdbReader(stream, line, fileVersion(sample.initFile));
                if (!reader || !reader->open(sample.initFile.toStdWString()))
                    return nullptr;
                model = std::make_shared<const postbridge::MxPostModel>(postbridge::translateModel(
                    reader->readInitialFrame(), MxPostStruct::MeshRef{MxPostStruct::MeshId(1), 1}));
            }
            std::vector<std::filesystem::path> files;
            std::vector<postbridge::FrameMetadata> metadata;
            for (const QString &file : sample.frameFiles)
            {
                std::ifstream stream;
                auto reader = MxdbReader::createMxdbReader(stream, line, fileVersion(file));
                if (!reader || !reader->open(file.toStdWString()))
                    continue;
                MxdbReader::MxdbResultFrame frame = reader->readResultFrame();
                files.emplace_back(file.toStdWString());
                metadata.push_back(postbridge::translateFrameMetadata(frame));
            }
            if (metadata.empty())
                return nullptr;
            auto corpus = std::make_shared<postbridge::PostCorpus>(model, std::move(files), line);
            for (std::size_t i = 0; i < metadata.size(); ++i)
                corpus->setFrameEntry(static_cast<int>(i) + 1, nullptr, metadata[i]);
            if (corpus->modelFor(1) == nullptr)
                return nullptr;
            MIOFile::storePostBridgeSession(sample.initFile, sample.postName, corpus);
            return corpus;
        }
        catch (const std::exception &e)
        {
            std::printf("  buildMxdbCorpus failed: %s\n", e.what());
            return nullptr;
        }
    }

    // 源值源查询 → 实体号 → 值
    std::map<long long, double> querySource(const postbridge::PostCorpus &corpus, int frame,
                                            const char *variable, const char *component)
    {
        std::map<long long, double> out;
        const auto *source = corpus.valueSourceFor(frame);
        if (!source)
            return out;
        postbridge::MxValueQuery query;
        query.frame = frame;
        query.variable = variable;
        query.component = component;
        postbridge::MxValueBlock block = source->query(query);
        if (!block.ok)
            return out;
        for (std::size_t i = 0; i < block.entityIds.size(); ++i)
            out[block.entityIds[i]] = block.values[i];
        return out;
    }

    // 回读分量名 → 源分量名（库的别名表：XZ ↔ ZX）
    std::string sourceNameFor(const std::string &readName, const std::vector<std::string> &sourceComps)
    {
        const auto has = [&sourceComps](const char *name)
        { return std::find(sourceComps.begin(), sourceComps.end(), name) != sourceComps.end(); };
        const std::string read(readName);
        if (has(read.c_str()))
            return read;
        if (read == "ZX" && has("XZ"))
            return "XZ";
        if (read == "XZ" && has("ZX"))
            return "ZX";
        return std::string();
    }

    // 回读的节点位场与源逐值比对（按实体号对齐；源 double → 文件 float32，按 float32 相等判定）。
    // 返回不一致的实体数；源值取不到或分量对不上时返回 -1
    int countMismatches(const native_readers::Field &field, const std::map<long long, double> &source,
                        std::size_t readIndex)
    {
        const std::size_t width = field.width();
        if (width == 0 || readIndex >= width)
            return -1;
        int mismatches = source.empty() ? -1 : 0;
        for (std::size_t r = 0; r < field.ids.size(); ++r)
        {
            const auto it = source.find(field.ids[r]);
            if (it == source.end() ||
                static_cast<float>(field.values[r * width + readIndex]) != static_cast<float>(it->second))
                ++mismatches;
        }
        if (field.ids.size() != source.size())
            ++mismatches;
        return mismatches;
    }

    // 某变量在全部帧、全部分量上与源逐值比对；返回 (帧数 × 分量数, 不一致实体累计)
    std::pair<int, int> compareWithSource(const postbridge::PostCorpus &corpus,
                                          const native_readers::Dataset &read, const char *variable)
    {
        int cells = 0;
        int mismatches = 0;
        const auto *metadata = corpus.metadataFor(1);
        const postbridge::FrameVariableMetadata *entry = nullptr;
        if (metadata)
            for (const auto &v : metadata->variables)
                if (v.name == variable)
                    entry = &v;
        if (!entry)
            return {-1, -1};
        const std::vector<std::string> sourceComps = entry->compoNames;
        for (std::size_t f = 0; f < read.frames.size(); ++f)
        {
            const auto *field = findField(read, f, variable);
            if (!field)
                return {-1, -1};
            for (std::size_t c = 0; c < field->components.size(); ++c)
            {
                const std::string sourceName = sourceNameFor(field->components[c], sourceComps);
                if (sourceName.empty())
                    return {-1, -1};
                const auto values = querySource(corpus, static_cast<int>(f) + 1, variable, sourceName.c_str());
                const int bad = countMismatches(*field, values, c);
                if (bad < 0)
                    return {-1, -1};
                ++cells;
                mismatches += bad;
            }
        }
        return {cells, mismatches};
    }

    MIOFile::mIONativeFile *runImportSync(const QString &file, const QString &bdf)
    {
        auto *importer = new MIOFile::mIONativeFile(file, bdf, nullptr);
        QEventLoop loop;
        QObject::connect(importer, &QThread::finished, &loop, &QEventLoop::quit);
        importer->start();
        loop.exec();
        importer->wait();
        return importer;
    }

    void consoleMessageHandler(QtMsgType, const QMessageLogContext &, const QString &message)
    {
        std::fprintf(stderr, "%s\n", qPrintable(message));
    }

    // 回填 01「暂定 24」①：结果库对该变量暴露的分量表（名称、个数、顺序、数据位）
    void printVariableTable(const postbridge::PostCorpus &corpus, int frame, const char *variable)
    {
        const auto *metadata = corpus.metadataFor(frame);
        if (!metadata)
            return;
        for (const auto &v : metadata->variables)
        {
            if (v.name != variable)
                continue;
            QStringList comps;
            for (const auto &c : v.compoNames)
                comps.append(QString::fromStdString(c));
            std::printf("  corpus variable \"%s\": varType=%d(0 节点位/1 单元位) resultType=%d components=%d "
                        "[%s] layers=%d\n",
                        qPrintable(QString::fromStdString(v.name)), v.varType, v.resultType, v.nCompo,
                        qPrintable(comps.join(QLatin1Char(','))), static_cast<int>(v.layerNames.size()));
        }
    }

    std::string joinFields(const native_readers::Dataset &data, std::size_t frame)
    {
        std::string out;
        if (frame >= data.frames.size())
            return out;
        for (const auto &field : data.frames[frame].fields)
        {
            if (!out.empty())
                out += ", ";
            out += field.name + "(";
            for (std::size_t c = 0; c < field.components.size(); ++c)
                out += (c ? "/" : "") + field.components[c];
            out += field.layers.empty() ? ")" : " ," + std::to_string(field.layers.size()) + " layers)";
        }
        return out;
    }

    // 导出一个变量（当前显示分量 = display）并打印回读事实；返回是否成功
    bool exportAndDescribe(const postbridge::PostCorpus &corpus, const H3dExportRequest &requestTemplate,
                           const char *variable, const char *display, const QString &target,
                           native_readers::Dataset &read)
    {
        select(const_cast<postbridge::PostCorpus &>(corpus), 1, variable, display);
        H3dExportRequest request = requestTemplate;
        request.targetPath = target;
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        if (pre.code != H3dExportCode::Ok)
        {
            std::printf("  export \"%s\" preflight: ", variable);
            reportFailure("preflight", pre.failure);
            return false;
        }
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        if (result.code != H3dExportCode::Ok)
        {
            std::printf("  export \"%s\" write: ", variable);
            reportFailure("write", result.failure);
            return false;
        }
        std::printf("  export \"%s\" (display \"%s\"): frames=%d nodes=%lld elements=%lld write=%.0f ms bytes=%lld\n",
                    variable, display, result.frameCount, static_cast<long long>(result.nodeCount),
                    static_cast<long long>(result.elementCount), result.elapsedMs,
                    static_cast<long long>(result.outputBytes));
        std::printf("    %s\n", qPrintable(MIOFile::h3dExportDetailText(result)));
        for (const QString &hint : MIOFile::h3dExportHintTexts(result))
            std::printf("    %s\n", qPrintable(hint));
        if (!readBack(target, read))
            return false;
        std::printf("  read_h3d frame 1 fields: %s\n", joinFields(read, 0).c_str());
        std::set<std::string> codes;
        for (const auto &d : read.diagnostics)
            codes.insert(d.code + "@" + d.variable);
        for (const auto &code : codes)
            std::printf("  read_h3d diagnostic: %s\n", code.c_str());
        const auto compared = compareWithSource(corpus, read, variable);
        std::printf("  compare \"%s\" with source: frame-components=%d mismatched entities=%d\n", variable,
                    compared.first, compared.second);
        return true;
    }

    void testStandardValidationData()
    {
        std::printf("[T15] 标准验证数据（六面体Cube，mxdb 多帧）：导出 → read_h3d 回读 / 重新导入\n");
        const char *env = std::getenv("H3D_EXPORT_TEST_DATA_DIR");
        const QString dir = env && *env ? QString::fromLocal8Bit(env)
                                        : QString::fromUtf8("E:/Work_Projects/TestDataCase/后处理结果文件/六面体Cube");
        if (!QDir(dir).exists())
        {
            std::printf("  标准验证数据不在场，跳过：%s\n", qPrintable(dir));
            return;
        }
        const Sample sample = loadSample(dir);
        if (sample.initFile.isEmpty() || sample.frameFiles.empty())
        {
            std::printf("  目录里没有 mxdb0 / mxdb 帧文件，跳过：%s\n", qPrintable(dir));
            return;
        }
        const auto corpus = buildMxdbCorpus(sample, MxdbReader::MxdbProductLine::Implicit);
        CHECK(corpus != nullptr);
        if (!corpus)
            return;
        const int frames = corpus->frameCount();
        std::printf("  corpus: postName=\"%s\" frames=%d nodes=%zu\n", qPrintable(sample.postName), frames,
                    corpus->modelFor(1)->mesh->point_count());

        // 回填①：结果库暴露的分量表
        for (const char *name : {"Displacement", "Stress(N)", "Strain(N)"})
            printVariableTable(*corpus, 1, name);

        QTemporaryDir out;
        H3dExportRequest requestTemplate = makeRequest(sample.postName, QString(), true, frames);
        requestTemplate.modelName = sample.postName;
        native_readers::Dataset read;

        // 应力：6 个规范分量逐值相等、8 个派生分量省略并报告
        if (exportAndDescribe(*corpus, requestTemplate, "Stress(N)", "XX", out.filePath("cube_stress.h3d"), read))
        {
            CHECK(read.frames.size() == static_cast<std::size_t>(frames));
            const auto compared = compareWithSource(*corpus, read, "Stress(N)");
            CHECK(compared.first == frames * 6);
            CHECK(compared.second == 0);
            const auto *field = findField(read, 0, "Stress(N)");
            CHECK(field != nullptr && field->components.size() == 6);
            CHECK(field != nullptr && field->location == "nodal");
            const auto *displacement = findField(read, 0, "Displacement");
            CHECK((displacement != nullptr && displacement->components == std::vector<std::string>{"X", "Y", "Z"}));
            // 仅用本库回读：除位移合量外没有派生出任何张量不变量
            //（场数 = 位移 + 应力 + 派生的位移合量；无位移时 = 应力）
            CHECK(findField(read, 0, "Displacement Magnitude") != nullptr);
            CHECK(read.frames[0].fields.size() == (displacement ? 3u : 1u));
            // 重新导入本产品 → 逐值比对（节点域值表键 = 连续号，经 q 的节点口映射回真实号）
            auto *importer = runImportSync(out.filePath("cube_stress.h3d"), QString());
            const bool imported = importer->isReadSuccess();
                const QString postName = importer->getModelName();
                delete importer;
                CHECK(imported);
                if (imported)
                {
                    const auto q = MIOFile::findPostCorpusQuery(postName);
                    CHECK(q && q->valid());
                    if (q && q->valid())
                    {
                        CHECK(q->frames().count() == frames);
                        int comparedRows = 0;
                        int mismatched = 0;
                        for (const char *component : {"XX", "XY", "YZ", "ZX"})
                        {
                            const std::string sourceName = sourceNameFor(component, {"XX", "YY", "ZZ", "YZ", "XZ", "XY"});
                            const auto source = querySource(*corpus, 1, "Stress(N)", sourceName.c_str());
                            const auto rows = q->valueAt(1, "Stress(N)", component, "", "").rows();
                            std::map<int, float> byId;
                            for (const auto &row : rows)
                                byId[row.first] = row.second;
                            for (const auto &item : source)
                            {
                                ++comparedRows;
                                const int cid = q->node(item.first).continuousId();
                                const auto it = byId.find(cid);
                                if (it == byId.end() || it->second != static_cast<float>(item.second))
                                    ++mismatched;
                            }
                        }
                        std::printf("  re-import compare Stress(N): rows=%d mismatched=%d\n", comparedRows, mismatched);
                        CHECK(comparedRows > 0);
                        CHECK(mismatched == 0);
                    }
                }
        }
        // 应变
        if (exportAndDescribe(*corpus, requestTemplate, "Strain(N)", "vonMises", out.filePath("cube_strain.h3d"), read))
        {
            const auto compared = compareWithSource(*corpus, read, "Strain(N)");
            CHECK(compared.first == frames * 6);
            CHECK(compared.second == 0);
        }
        // 位移（显示合量）：文件以位移矢量承载，本库回读派生合量场
        if (exportAndDescribe(*corpus, requestTemplate, "Displacement", "Mag", out.filePath("cube_disp.h3d"), read))
        {
            const auto compared = compareWithSource(*corpus, read, "Displacement");
            CHECK(compared.first == frames * 3);
            CHECK(compared.second == 0);
            CHECK(findField(read, 0, "Displacement Magnitude") != nullptr);
            CHECK(read.frames[0].fields.size() == 2);
        }
    }

    // 实测审计（手动模式，不进 ctest）：对语料里"六分量张量 + 派生分量"的变量——节点位
    // 与单元位都查——逐实体比较"源文件存储的派生分量值"与"由 6 个规范分量按闭式公式重算
    // 的值"。判定公式与容差与导出实现共用一个纯函数 h3dCheckInvariant（复审 V-1 第 10 点：
    // 不养两套公式）；每个候选分量在 H0（张量剪切）与 H1（工程剪切）两约定下各报告一次。
    // 候选 = 记录内规范分量之外的、纯函数认识的名字（白名单内 + Mises/Max.Principal 等别名
    // 候选——N-30：别名是否进白名单以本审计取证为前提）。
    int runInvariantAudit(int argc, char *argv[])
    {
        // --invariants <数据目录> [Explicit|Implicit|-] [帧号|-]
        // 帧号缺省 1；显式动力学语料的第 1 帧可能是全零初始场（如显式动态分析_多部件），
        // 全零张量的核对是平凡通过、不构成证据——这类数据须指定有数据的帧。
        const QString dataDir = QString::fromLocal8Bit(argv[2]);
        const bool explicitLine = argc >= 4 && std::strcmp(argv[3], "Explicit") == 0;
        const int frame = argc >= 5 && std::strcmp(argv[4], "-") != 0 ? std::atoi(argv[4]) : 1;
        const Sample sample = loadSample(dataDir);
        if (sample.initFile.isEmpty() || sample.frameFiles.empty())
        {
            std::printf("invariants: 目录里没有 mxdb0 / mxdb 帧文件：%s\n", qPrintable(dataDir));
            return 2;
        }
        const auto corpus = buildMxdbCorpus(
            sample, explicitLine ? MxdbReader::MxdbProductLine::Explicit : MxdbReader::MxdbProductLine::Implicit);
        if (!corpus || !corpus->metadataFor(1))
        {
            std::printf("invariants: 建语料失败：%s\n", qPrintable(dataDir));
            return 2;
        }
        if (frame < 1 || frame > corpus->frameCount())
        {
            std::printf("invariants: 帧号超出范围：%d（语料 %d 帧）\n", frame, corpus->frameCount());
            return 2;
        }
        for (const auto &variable : corpus->metadataFor(1)->variables)
        {
            if (variable.resultType != 0 || (variable.varType != 0 && variable.varType != 1))
                continue;
            if (variable.compoNames.size() < 6)
                continue;
            const auto plan = native_readers::h3d_field_plan(variable.compoNames);
            if (plan.shape != native_readers::H3dFieldShape::Tensor)
                continue;   // 只审计六分量张量（节点位与单元位都查——复审 V-1 验收最后一条）
            std::vector<MIOFile::H3dInvariantRow> none;
            MIOFile::H3dInvariantVerdict probe0, probe1;
            std::vector<std::string> candidates;
            for (const auto &name : variable.compoNames)
            {
                const std::size_t index = static_cast<std::size_t>(&name - variable.compoNames.data());
                if (std::find(plan.selected.begin(), plan.selected.end(), index) != plan.selected.end())
                    continue;   // 规范分量
                if (MIOFile::h3dCheckInvariant(name.c_str(), none, probe0, probe1))
                    candidates.push_back(name);
            }
            if (candidates.empty())
                continue;
            // 6 个规范分量逐实体取值；规范分量不齐的实体不比较（N-31 ⑤）
            std::map<long long, std::array<double, 6>> components;
            std::map<long long, unsigned char> have;
            bool ok = true;
            for (std::size_t k = 0; k < 6 && ok; ++k)
            {
                const auto values = querySource(*corpus, frame, variable.name.c_str(),
                                                variable.compoNames[plan.selected[k]].c_str());
                ok = !values.empty();
                for (const auto &item : values)
                {
                    components[item.first][k] = item.second;
                    have[item.first] |= static_cast<unsigned char>(1u << k);
                }
            }
            if (!ok)
            {
                std::printf("invariants: variable \"%s\" (varType=%d) 规范分量取不到值，跳过\n",
                            qPrintable(QString::fromStdString(variable.name)), variable.varType);
                continue;
            }
            double scale = 0;
            for (const auto &item : components)
                for (double v : item.second)
                    scale = std::max(scale, std::fabs(v));
            std::printf("invariants: variable \"%s\" varType=%d entities=%zu candidates=%zu maxAbsComponent=%g\n",
                        qPrintable(QString::fromStdString(variable.name)), variable.varType, components.size(),
                        candidates.size(), scale);
            for (const auto &name : candidates)
            {
                const auto stored = querySource(*corpus, frame, variable.name.c_str(), name.c_str());
                std::vector<MIOFile::H3dInvariantRow> rows;
                for (const auto &item : components)
                {
                    if (have[item.first] != 0x3F)
                        continue;
                    const auto it = stored.find(item.first);
                    if (it == stored.end())
                        continue;   // 派生分量无值的实体不比较
                    MIOFile::H3dInvariantRow row;
                    for (int c = 0; c < 6; ++c)
                        row.canonical[c] = item.second[static_cast<std::size_t>(c)];
                    row.stored = it->second;
                    rows.push_back(row);
                }
                MIOFile::H3dInvariantVerdict h0, h1;
                if (!MIOFile::h3dCheckInvariant(name.c_str(), rows, h0, h1))
                    continue;   // 防御：不认识的候选
                const char *verdict = h0.compared > 0 && h0.mismatched == 0 ? "=> H0(张量剪切) 自洽"
                                       : h1.compared > 0 && h1.mismatched == 0 ? "=> H1(工程剪切) 自洽"
                                                                               : "=> 两种约定都不自洽";
                std::printf("  stored \"%s\": compared=%d mismatchedH0=%d mismatchedH1=%d %s\n", name.c_str(),
                            h0.compared, h0.mismatched, h1.mismatched, verdict);
            }
        }
        return 0;
    }

    struct Memory
    {
        double workingSetMb = 0;
        double peakWorkingSetMb = 0;
        double peakCommitMb = 0;
    };

    Memory memoryNow()
    {
        Memory out;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS counters{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        {
            out.workingSetMb = static_cast<double>(counters.WorkingSetSize) / 1048576.0;
            out.peakWorkingSetMb = static_cast<double>(counters.PeakWorkingSetSize) / 1048576.0;
            out.peakCommitMb = static_cast<double>(counters.PeakPagefileUsage) / 1048576.0;
        }
#endif
        return out;
    }

    // 界面侧性能基线（手动模式，不进 ctest）：预检耗时、写出耗时、峰值内存、成品体积、取消响应时间
    int runPerf(int argc, char *argv[])
    {
        // --perf <数据目录> <输出目录> [Explicit|Implicit|-] [最多帧数|-] [云图变量名|-] [分量名|-]
        const QString dataDir = QString::fromLocal8Bit(argv[2]);
        const QString outDir = QString::fromLocal8Bit(argv[3]);
        const auto arg = [argc, argv](int index)
        { return argc > index && std::strcmp(argv[index], "-") != 0 ? QString::fromLocal8Bit(argv[index]) : QString(); };
        const bool explicitLine = !arg(4).isEmpty() && arg(4) == QString::fromLatin1("Explicit");
        const int maxFrames = arg(5).isEmpty() ? 0 : arg(5).toInt();
        const QString wantedVariable = arg(6);
        const QString wantedComponent = arg(7);
        const Sample sample = loadSample(dataDir);
        if (sample.initFile.isEmpty() || sample.frameFiles.empty())
        {
            std::printf("perf: 目录里没有 mxdb0 / mxdb 帧文件：%s\n", qPrintable(dataDir));
            return 2;
        }
        if (!QDir().mkpath(outDir))
        {
            std::printf("perf: 无法创建输出目录 %s\n", qPrintable(outDir));
            return 2;
        }
        QElapsedTimer timer;
        timer.start();
        const auto corpus =
            buildMxdbCorpus(sample, explicitLine ? MxdbReader::MxdbProductLine::Explicit : MxdbReader::MxdbProductLine::Implicit);
        if (!corpus)
        {
            std::printf("perf: 建语料失败\n");
            return 2;
        }
        const double buildMs = static_cast<double>(timer.elapsed());
        const int allFrames = corpus->frameCount();
        int frames = allFrames;
        if (maxFrames > 0 && maxFrames < frames)
            frames = maxFrames;

        // 云图变量：命令行指定 > Stress(N) > 第一个可导出（规范分量可对应且无白名单外分量）的
        // 非位移变量 > 位移。先打印该数据集的变量表（名称 / 数据位 / 分量名），供基线记录。
        QString variable;
        QString component;
        if (const auto *metadata = corpus->metadataFor(1))
        {
            const postbridge::FrameVariableMetadata *chosen = nullptr;
            for (const auto &v : metadata->variables)
            {
                QStringList comps;
                for (const auto &c : v.compoNames)
                    comps.append(QString::fromStdString(c));
                const auto plan = native_readers::h3d_field_plan(v.compoNames);
                std::printf("perf: variable \"%s\" varType=%d resultType=%d components=%d [%s] %s\n",
                            qPrintable(QString::fromStdString(v.name)), v.varType, v.resultType, v.nCompo,
                            qPrintable(comps.join(QLatin1Char(','))),
                            v.resultType != 0 || (v.varType != 0 && v.varType != 1)
                                ? "(not mesh location)"
                                : plan.shape == native_readers::H3dFieldShape::Unsupported || !plan.rejected.empty()
                                      ? "(NOT exportable as cloud variable)"
                                      : "(exportable)");
                if (!wantedVariable.isEmpty() && wantedVariable == QString::fromStdString(v.name))
                    chosen = &v;
                else if (wantedVariable.isEmpty() && !chosen && v.name == "Stress(N)")
                    chosen = &v;
            }
            if (!chosen && wantedVariable.isEmpty())
                for (const auto &v : metadata->variables)
                {
                    if (v.resultType != 0 || (v.varType != 0 && v.varType != 1) || v.compoNames.empty())
                        continue;
                    const auto plan = native_readers::h3d_field_plan(v.compoNames);
                    if (plan.shape == native_readers::H3dFieldShape::Unsupported || !plan.rejected.empty())
                        continue;
                    if (v.name.find("isplacement") != std::string::npos)
                        continue;
                    chosen = &v;
                    break;
                }
            if (!chosen && !wantedVariable.isEmpty())
            {
                std::printf("perf: 指定的云图变量 \"%s\" 不在数据集里\n", qPrintable(wantedVariable));
                return 2;
            }
            if (chosen)
            {
                variable = QString::fromStdString(chosen->name);
                component = wantedComponent.isEmpty() ? QString::fromStdString(chosen->compoNames.front())
                                                      : wantedComponent;
            }
        }
        select(*corpus, 1, variable.toStdString().c_str(), component.toStdString().c_str());
        H3dExportRequest request = makeRequest(sample.postName, QDir(outDir).filePath("perf.h3d"), !variable.isEmpty(), frames);
        request.modelName = sample.postName;

        const Memory before = memoryNow();
        // 缓存预算覆盖（NFR-04 缓存两条路径取证）：环境变量 H3D_PERF_CACHE_BUDGET=字节数
        // （"0" = 强制重读路径；未设 = 缺省 256 MiB）
        if (const char *budget = std::getenv("H3D_PERF_CACHE_BUDGET"))
            request.cacheBudgetBytes = std::atoll(budget);
        timer.restart();
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        const double preflightMs = static_cast<double>(timer.elapsed());
        if (pre.code != H3dExportCode::Ok)
        {
            reportFailure("perf preflight", pre.failure);
            return 2;
        }
        if (pre.cache)
            std::printf("perf: cache budget=%lld bytes=%lld dispFrames=%zu cloudBlocks=%zu\n",
                        static_cast<long long>(request.cacheBudgetBytes),
                        static_cast<long long>(pre.cache->bytes), pre.cache->displacement.size(),
                        pre.cache->cloud.size());
        else
            std::printf("perf: cache budget=%lld bytes=0 (no cache)\n",
                        static_cast<long long>(request.cacheBudgetBytes));
        const Memory afterPreflight = memoryNow();
        timer.restart();
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        const double writeMs = static_cast<double>(timer.elapsed());
        const Memory afterWrite = memoryNow();
        if (result.code != H3dExportCode::Ok)
        {
            reportFailure("perf write", result.failure);
            return 2;
        }
        std::printf("perf: data=\"%s\" frames=%d nodes=%lld elements=%lld skipped=%lld cloud=%s:%s outputBytes=%lld\n",
                    qPrintable(sample.postName), result.frameCount, static_cast<long long>(result.nodeCount),
                    static_cast<long long>(result.elementCount), static_cast<long long>(result.skippedCount),
                    qPrintable(variable), qPrintable(component), static_cast<long long>(result.outputBytes));
        std::printf("perf: buildCorpusMs=%.0f preflightMs=%.0f writeMs=%.0f totalMs=%.0f\n", buildMs, preflightMs,
                    writeMs, preflightMs + writeMs);
        std::printf("perf: workingSetMb before=%.0f afterPreflight=%.0f afterWrite=%.0f peakWorkingSetMb=%.0f "
                    "peakCommitMb=%.0f\n",
                    before.workingSetMb, afterPreflight.workingSetMb, afterWrite.workingSetMb,
                    afterWrite.peakWorkingSetMb, afterWrite.peakCommitMb);
        std::printf("perf: skipped=%s\n", qPrintable(MIOFile::h3dExportSkipSummary(result.skipped)));

        // 取消响应：写出阶段第 2 帧完成后请求取消，计"请求 → 导出函数返回"
        H3dExportRequest cancelRequest = request;
        cancelRequest.targetPath = QDir(outDir).filePath("perf_cancel.h3d");
        const H3dExportPreflight cancelPre = MIOFile::h3dExportPreflight(cancelRequest);
        if (cancelPre.code == H3dExportCode::Ok)
        {
            timer.start();
            bool requested = false;
            qint64 requestedAt = 0;
            const MIOFile::H3dExportTick tick = [&](const MIOFile::H3dExportProgress &p)
            {
                if (!requested && p.stage == 1 && p.frameDone >= 2)
                {
                    requested = true;
                    requestedAt = timer.elapsed();
                    return false;
                }
                return true;
            };
            const H3dExportResult cancelled = MIOFile::h3dExportWrite(cancelRequest, cancelPre, tick);
            const qint64 cancelMs = requested ? timer.elapsed() - requestedAt : -1;
            std::printf("perf: cancel requested=%d responseMs=%lld code=%d fileExists=%d tempLeftover=%d\n",
                        requested ? 1 : 0, static_cast<long long>(cancelMs), static_cast<int>(cancelled.code),
                        exists(cancelRequest.targetPath) ? 1 : 0, tempLeftover(cancelRequest.targetPath) ? 1 : 0);
        }
        return 0;
    }
}

    // ===========================================================================
    // T16 ST-4e 派生分量自洽核对（02 v0.7 N-31 / 复审 V-1 验收清单）：
    //  (a) H0（张量剪切）自洽 → 导出行为不变，约定记 H0；
    //  (b) H1（工程剪切）自洽 → 通过并记工程剪切，两条张量派生量提示用工程剪切变体；
    //  (c) 合成反例（派生量取平均前的值，05 实测形态）→ ST-4e 整变量拒绝，形态 (b) 文案；
    //  (d) 同帧存在同规范分量名集合的单元位张量变量 → 形态 (a) 文案（节点平均类）；
    //  (e) 剪切为零 → H0、H1 同时成立，记 H0；
    //  (f) 平面应力（σzz = 0，vonMises 存壳公式值）→ 通过。
    // ===========================================================================
    // 14 分量记录（记录内剪切名序 XX YY ZZ YZ XZ XY）在给定帧/实体/分量序下的存储值：
    // 派生分量按约定 conv 的闭式公式现算（H0=张量剪切 / H1=工程剪切 γ，剪切分量减半后
    // 重算）——与适配层 h3dCheckInvariant 的双约定判定同一套公式
    double tensorRecordValue(int f, int i, std::size_t cc, bool engineering,
                             const std::function<std::array<double, 6>(int, int)> &canonical)
    {
        const std::array<double, 6> c = canonical(f, i);
        const double s = engineering ? 0.5 : 1.0;
        const double xy = c[3] * s, yz = c[4] * s, zx = c[5] * s;
        double pr[3];
        principal3({c[0], c[1], c[2], xy, yz, zx}, pr);
        switch (cc)
        {
        case 0: return c[0];             // XX
        case 1: return c[1];             // YY
        case 2: return c[2];             // ZZ
        case 3: return c[4];             // YZ（记录内剪切名序 YZ,XZ,XY）
        case 4: return c[5];             // XZ（=ZX）
        case 5: return c[3];             // XY
        case 6:                          // vonMises
            return std::sqrt(0.5 * ((c[0] - c[1]) * (c[0] - c[1]) + (c[1] - c[2]) * (c[1] - c[2]) +
                                    (c[2] - c[0]) * (c[2] - c[0])) +
                             3.0 * (xy * xy + yz * yz + zx * zx));
        case 7: return pr[0];            // Max Principal
        case 8: return pr[1];            // Mid Principal
        case 9: return pr[2];            // Min Principal
        case 10:                         // Max Principal(abs)——绝对值最大者，保留符号
            return std::fabs(pr[0]) >= std::fabs(pr[2]) ? pr[0] : pr[2];
        case 11: return 0.5 * (pr[0] - pr[2]);   // Max Shear
        case 12: return pr[0] - pr[2];   // Tresca
        default: return -(c[0] + c[1] + c[2]) / 3.0;   // Pressure（压缩为正）
        }
    }

    void addTensorRecord(Builder &builder, const char *name, int frames, bool engineering,
                         const std::function<std::array<double, 6>(int, int)> &canonical)
    {
        // 14 分量记录：派生分量按约定 conv 的闭式公式现算后随记录存储——标准数据（H0）与
        // 工程应变（H1，剪切按 γ 存、主值/不变量按 γ/2 算）
        const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                "Mid Principal", "Min Principal", "Max Principal(abs)", "Max Shear",
                                                "Tresca", "Pressure"};
        for (int f = 1; f <= frames; ++f)
        {
            native_readers::Frame &frame = builder.addFrame(0.5 * f);
            std::vector<double> values;
            for (int i = 1; i <= 8; ++i)
                for (std::size_t cc = 0; cc < comps.size(); ++cc)
                    values.push_back(tensorRecordValue(f, i, cc, engineering, canonical));
            addField(frame, name, "nodal", comps, nodeIds(8), values);
        }
    }

    void testInvariantSelfConsistency()
    {
        std::printf("[T16] ST-4e 派生分量自洽核对（双约定判定）\n");
        QTemporaryDir dir;
        // (a) H0 自洽（非零剪切）：张量剪切约定下现算派生量随记录存储 → 导出成功，记 H0。
        // 与 (b) 同理由用手工语料构造（原生桥把派生分量折叠为现算 vonMises，存储派生值
        // 到不了值源）；手工语料使全部 8 个派生分量进入核对
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            auto modelPtr = std::make_shared<const postbridge::MxPostModel>(model);
            auto source = std::make_shared<LambdaValueSource>(*modelPtr);
            const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                    "Mid Principal", "Min Principal", "Max Principal(abs)",
                                                    "Max Shear", "Tresca", "Pressure"};
            const auto canonicalGen = [](int f, int i)
            { return std::array<double, 6>{f * 10.0 + i, f * 5.0 + i, -2.0 * i, 3.0, -1.0, 0.5}; };
            source->variables["TensorH0"] = comps;
            source->answer = [&canonicalGen, &comps, &source](const postbridge::MxValueQuery &q)
                -> postbridge::MxValueBlock
            {
                postbridge::MxValueBlock block;
                std::size_t cc = comps.size();
                for (std::size_t k = 0; k < comps.size(); ++k)
                    if (comps[k] == q.component)
                    {
                        cc = k;
                        break;
                    }
                if (cc == comps.size())
                {
                    block.error = "分量不在分量表：" + q.component;
                    return block;
                }
                block.ok = true;
                for (int i = 1; i <= 8; ++i)
                {
                    block.entityIds.push_back(i);
                    block.values.push_back(tensorRecordValue(q.frame, i, cc, false, canonicalGen));
                }
                block.continuousIdMap = source->domainMap(q.frame);
                return block;
            };
            auto corpus = std::make_shared<postbridge::PostCorpus>(modelPtr, 2, source);
            for (int f = 1; f <= 2; ++f)
            {
                postbridge::FrameMetadata metadata;
                metadata.caseName = "HandCase";
                metadata.sameFrame = f == 1 ? 0 : 1;
                metadata.timeOrFreqValue = 0.1 * f;
                metadata.variables = {handVariable("TensorH0", comps)};
                corpus->setFrameEntry(f, nullptr, metadata);
            }
            registerCorpus("t16a", corpus);
            select(*corpus, 1, "TensorH0", "XX");
            H3dExportRequest request = makeRequest("t16a", dir.filePath("h0.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            if (result.code != H3dExportCode::Ok)
                reportFailure("write", result.failure);
            CHECK(!result.engineeringShear);   // H0（张量剪切）自洽
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"TensorH0\"的派生量\"vonMises\"未单独写入文件；文件以该变量的规范分量（6 分量）承载；重新导入本产品时可由规范分量重新计算得到"); }));
        }
        // (b) H1 自洽（工程剪切）：剪切按 γ 存储、派生量按 γ/2 现算 → 通过，记工程剪切；
        // von Mises 与其他张量不变量提示均为工程剪切变体（02 v0.7 N-36）。
        // 注：原生桥会把"标准六张量 + 派生分量"的记录折叠为 6 个规范分量 + 现算（H0）
        // vonMises 伪分量，存储的派生值到不了值源——故 H1 情形用手工语料构造（登记的
        // 元数据分量名带派生量、值源按本函数应答存储值），这与 mxdb 源的真实形态一致
        //（05 批次 A2 取证：mxdb 派生分量按名查表取存储值，不现算）
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            auto modelPtr = std::make_shared<const postbridge::MxPostModel>(model);
            auto source = std::make_shared<LambdaValueSource>(*modelPtr);
            const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                    "Mid Principal", "Min Principal", "Max Principal(abs)",
                                                    "Max Shear", "Tresca", "Pressure"};
            const auto canonicalGen = [](int f, int i)
            { return std::array<double, 6>{f * 4.0 + i, f * 2.0 + i, -1.0 * i, 6.0, -2.0, 1.5}; };
            source->variables["StrainLike"] = comps;
            source->answer = [&canonicalGen, &comps, &source](const postbridge::MxValueQuery &q)
                -> postbridge::MxValueBlock
            {
                postbridge::MxValueBlock block;
                std::size_t cc = comps.size();
                for (std::size_t k = 0; k < comps.size(); ++k)
                    if (comps[k] == q.component)
                    {
                        cc = k;
                        break;
                    }
                if (cc == comps.size())
                {
                    block.error = "分量不在分量表：" + q.component;
                    return block;
                }
                block.ok = true;
                for (int i = 1; i <= 8; ++i)
                {
                    block.entityIds.push_back(i);
                    block.values.push_back(tensorRecordValue(q.frame, i, cc, true, canonicalGen));
                }
                block.continuousIdMap = source->domainMap(q.frame);
                return block;
            };
            auto corpus = std::make_shared<postbridge::PostCorpus>(modelPtr, 2, source);
            for (int f = 1; f <= 2; ++f)
            {
                postbridge::FrameMetadata metadata;
                metadata.caseName = "HandCase";
                metadata.sameFrame = f == 1 ? 0 : 1;
                metadata.timeOrFreqValue = 0.1 * f;
                metadata.variables = {handVariable("StrainLike", comps)};
                corpus->setFrameEntry(f, nullptr, metadata);
            }
            registerCorpus("t16b", corpus);
            select(*corpus, 1, "StrainLike", "vonMises");
            H3dExportRequest request = makeRequest("t16b", dir.filePath("h1.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            if (result.code != H3dExportCode::Ok)
                reportFailure("write", result.failure);
            CHECK(result.engineeringShear);
            const auto hints = MIOFile::h3dExportHintTexts(result);
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"StrainLike\"的派生量\"vonMises\"未单独写入文件；文件以该变量的规范分量（6 分量，剪切为工程剪切）承载；该量与按工程剪切由规范分量重算的结果一致，需由查看端按工程剪切重新计算；重新导入本产品时，导入链按张量剪切补算该量，补算值可能与源数据不一致"); }));
            CHECK(std::none_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "重新导入本产品时可由规范分量重新计算得到，仅用本产品的命令行工具"); }));
            CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                              { return contains(h, "H3D 导出提示: 云图变量\"StrainLike\"的张量派生量\"Max Principal、Mid Principal、Min Principal、Max Principal(abs)、Max Shear、Tresca、Pressure\"未单独写入文件；文件以该变量的规范分量（6 分量，剪切为工程剪切）承载，这些量与按工程剪切由规范分量重算的结果一致"); }));
        }
        // (c) 合成反例：派生量取平均前的值（05 实测形态——线性错位值两种约定都对不上）→
        // ST-4e 整变量拒绝，不产生文件；元数据里没有单元位张量变量 → 形态 (b) 文案
        {
            Builder b = cube();
            const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                    "Mid Principal", "Min Principal", "Max Principal(abs)",
                                                    "Max Shear", "Tresca", "Pressure"};
            for (int f = 1; f <= 1; ++f)
            {
                native_readers::Frame &frame = b.addFrame(0.5);
                std::vector<double> values;
                for (int i = 1; i <= 8; ++i)
                    for (std::size_t c = 0; c < comps.size(); ++c)
                        values.push_back(100.0 + c * 10.0 + i);   // 线性值：派生量与规范分量不自洽
                addField(frame, "TensorAvg", "nodal", comps, nodeIds(8), values);
            }
            const auto corpus = nativeCorpus(b.ds, "t16c");
            select(*corpus, 1, "TensorAvg", "XX");
            H3dExportRequest request = makeRequest("t16c", dir.filePath("bad.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::InvariantMismatch);
            CHECK(exists(request.targetPath) == false);
            CHECK(pre.failure.mismatchedComponents.size() == 8);   // 任一不自洽即拒绝；只列不自洽的分量
            EXPECT_TEXT(MIOFile::h3dExportFailureText(pre.failure),
                        QString::fromUtf8("H3D 导出失败: 云图变量\"TensorAvg\"的派生量\"vonMises、Max Principal、Mid Principal、Min Principal、Max Principal(abs)、Max Shear、Tresca、Pressure\"与该变量的 6 个张量分量不自洽，无法由规范分量重新计算得到；为不丢失数据已拒绝导出，请改选其他变量后重试，未产生文件"));
        }
        // (d) 同帧元数据里存在同规范分量名集合的单元位张量变量 → 形态 (a) 文案（节点平均类，
        // 改法写单元变量名）
        {
            Builder plain = cube();
            const postbridge::MxPostModel model = translateModel(plain.ds);
            std::shared_ptr<FakeValueSource> source;
            const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                    "Mid Principal", "Min Principal", "Max Principal(abs)",
                                                    "Max Shear", "Tresca", "Pressure"};
            postbridge::FrameVariableMetadata elementVar =
                handVariable("Element Stress(E)", {"XX", "YY", "ZZ", "YZ", "XZ", "XY"});
            elementVar.varType = 1;
            const auto hand = handCorpus("t16d", model, {handVariable("TensorAvgE", comps), elementVar}, source, 1);
            source->variables["TensorAvgE"] = comps;
            select(*hand, 1, "TensorAvgE", "XX");
            H3dExportRequest request = makeRequest("t16d", dir.filePath("bada.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::InvariantMismatch);
            CHECK(pre.failure.nodeAverageConfirmed);
            CHECK(pre.failure.elementVariable == QString::fromUtf8("Element Stress(E)"));
            EXPECT_TEXT(MIOFile::h3dExportFailureText(pre.failure),
                        QString::fromUtf8("H3D 导出失败: 云图变量\"TensorAvgE\"的派生量\"vonMises、Max Principal、Mid Principal、Min Principal、Max Principal(abs)、Max Shear、Tresca、Pressure\"与该变量的 6 个张量分量不自洽，无法由规范分量重新计算得到（节点平均类结果的派生量在平均前已算出，故与张量分量不自洽）；为不丢失数据已拒绝导出，请改选对应的单元变量\"Element Stress(E)\"（非平均）或其他变量后重试，未产生文件"));
        }
        // (e) 剪切为零：H0、H1 同时成立 → 通过，记 H0
        {
            Builder b = cube();
            addTensorRecord(b, "TensorZeroShear", 2, false,
                            [](int f, int i) { return std::array<double, 6>{f * 10.0 + i, 2.0 * i, -3.0 * i,
                                                                           0.0, 0.0, 0.0}; });
            const auto corpus = nativeCorpus(b.ds, "t16e");
            select(*corpus, 1, "TensorZeroShear", "XX");
            H3dExportRequest request = makeRequest("t16e", dir.filePath("zero.h3d"), true, 2);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
            CHECK(result.code == H3dExportCode::Ok);
            CHECK(!result.engineeringShear);   // H0、H1 同时成立记 H0
        }
        // (f) 平面应力（σzz = 0，vonMises 存壳公式值）：壳公式并入候选 → 通过
        {
            Builder b = cube();
            const std::vector<std::string> comps = {"XX", "YY", "ZZ", "YZ", "XZ", "XY", "vonMises", "Max Principal",
                                                    "Mid Principal", "Min Principal", "Max Principal(abs)",
                                                    "Max Shear", "Tresca", "Pressure"};
            for (int f = 1; f <= 1; ++f)
            {
                native_readers::Frame &frame = b.addFrame(0.5);
                std::vector<double> values;
                for (int i = 1; i <= 8; ++i)
                {
                    const double xx = 50.0 + i, yy = 20.0 + i, xy = 3.0 + 0.25 * i;
                    double pr[3];
                    principal3({xx, yy, 0.0, xy, 0.0, 0.0}, pr);
                    // 顺序与 comps 的派生段一致（vonMises 存壳公式值——平面应力候选，复审 V-1 第 3 点）
                    const double derived[8] = {
                        std::sqrt(xx * xx - xx * yy + yy * yy + 3.0 * xy * xy),
                        pr[0], pr[1], pr[2],
                        std::fabs(pr[0]) >= std::fabs(pr[2]) ? pr[0] : pr[2],
                        0.5 * (pr[0] - pr[2]),
                        pr[0] - pr[2],
                        -(xx + yy) / 3.0};
                    const double record[6] = {xx, yy, 0.0, 0.0, 0.0, xy};
                    for (const double v : record)
                        values.push_back(v);
                    for (const double v : derived)
                        values.push_back(v);
                }
                addField(frame, "ShellStress", "nodal", comps, nodeIds(8), values);
            }
            const auto corpus = nativeCorpus(b.ds, "t16f");
            select(*corpus, 1, "ShellStress", "XX");
            H3dExportRequest request = makeRequest("t16f", dir.filePath("shell.h3d"), true, 1);
            const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
            CHECK(pre.code == H3dExportCode::Ok);   // 实体公式对不上、壳公式对上 → H0 通过
            if (pre.code != H3dExportCode::Ok)
                reportFailure("preflight", pre.failure);
        }
    }

    // ===========================================================================
    // T17 预检缓存两条路径（02 v0.7 N-37 / 复审 V-4）：预算内命中——每帧每轴恰查询 1 次；
    // 预算为 0 强制重读——2 次；两条路径产物逐字节一致
    // ===========================================================================
    class CountingSource : public FakeValueSource
    {
    public:
        using FakeValueSource::FakeValueSource;
        mutable std::map<std::string, int> queries;   // "帧|变量|分量" → 查询次数

        postbridge::MxValueBlock query(const postbridge::MxValueQuery &q) const override
        {
            ++queries[std::to_string(q.frame) + "|" + q.variable + "|" + q.component];
            return FakeValueSource::query(q);
        }
    };

    void testPreflightCache()
    {
        std::printf("[T17] 预检缓存两条路径\n");
        QTemporaryDir dir;
        Builder b = cube();
        for (int f = 1; f <= 3; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            std::vector<double> disp;
            for (int i = 1; i <= 8; ++i)
            {
                disp.push_back(f * 1.0 + i);
                disp.push_back(2.0 * i);
                disp.push_back(-1.0 * i);
            }
            addField(frame, "Displacement", "nodal", {"X", "Y", "Z"}, nodeIds(8), disp);
            std::vector<double> temp;
            for (int i = 1; i <= 8; ++i)
                temp.push_back(f * 10.0 + i);
            addField(frame, "Temperature", "nodal", {"T"}, nodeIds(8), temp);
        }
        const postbridge::MxPostModel model = translateModel(b.ds);
        const std::vector<postbridge::FrameVariableMetadata> variables = {
            handVariable("Displacement", {"X", "Y", "Z"}), handVariable("Temperature", {"T"})};

        // 与 handCorpus 同款装配，但注入计数型值源
        QByteArray bytesOf(const QString &path);   // 定义在本函数之后（全局作用域）
        auto makeCorpus = [&](const QString &postName, std::shared_ptr<CountingSource> &sourceOut)
        {
            auto modelPtr = std::make_shared<const postbridge::MxPostModel>(model);
            auto source = std::make_shared<CountingSource>(*modelPtr);
            sourceOut = source;
            source->variables["Displacement"] = {"X", "Y", "Z"};
            source->variables["Temperature"] = {"T"};
            auto corpus = std::make_shared<postbridge::PostCorpus>(modelPtr, 3, source);
            for (int f = 1; f <= 3; ++f)
            {
                postbridge::FrameMetadata metadata;
                metadata.caseName = "HandCase";
                metadata.sameFrame = f == 1 ? 0 : 1;
                metadata.timeOrFreqValue = 0.1 * f;
                metadata.variables = variables;
                corpus->setFrameEntry(f, nullptr, metadata);
            }
            registerCorpus(postName, corpus);
            return corpus;
        };
        const auto axisQueries = [](const CountingSource &source)
        {
            int total = 0;
            for (const auto &item : source.queries)
                if (item.first.find("|Displacement|") != std::string::npos)
                    total += item.second;
            return total;
        };

        // 路径 1：预算内（缺省 256 MiB）→ 位移每帧每轴恰查询 1 次（预检读过、写出命中缓存）
        std::shared_ptr<CountingSource> source;
        const auto corpusA = makeCorpus("t17a", source);
        select(*corpusA, 1, "Temperature", "T");
        H3dExportRequest request = makeRequest("t17a", dir.filePath("cached.h3d"), true, 3);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        CHECK(pre.cache != nullptr && pre.cache->bytes > 0);
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        CHECK(axisQueries(*source) == 3 * 3);   // 3 帧 × 3 轴，各恰 1 次
        const QByteArray cachedBytes = bytesOf(dir.filePath("cached.h3d"));
        CHECK(!cachedBytes.isEmpty());

        // 路径 2：预算为 0（强制重读）→ 每帧每轴 2 次（预检 + 写出）；产物逐字节一致
        std::shared_ptr<CountingSource> source2;
        const auto corpusB = makeCorpus("t17b", source2);
        select(*corpusB, 1, "Temperature", "T");
        H3dExportRequest request2 = makeRequest("t17b", dir.filePath("reread.h3d"), true, 3);
        request2.cacheBudgetBytes = 0;
        const H3dExportPreflight pre2 = MIOFile::h3dExportPreflight(request2);
        CHECK(pre2.code == H3dExportCode::Ok);
        CHECK(pre2.cache == nullptr);
        const H3dExportResult result2 = MIOFile::h3dExportWrite(request2, pre2);
        CHECK(result2.code == H3dExportCode::Ok);
        CHECK(axisQueries(*source2) == 3 * 3 * 2);   // 预检一遍 + 写出一遍
        const QByteArray rereadBytes = bytesOf(dir.filePath("reread.h3d"));
        CHECK(rereadBytes == cachedBytes);   // 两条路径产物逐字节一致
    }

    QByteArray bytesOf(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QByteArray();
        return file.readAll();
    }

    // ===========================================================================
    // T18 N-12 用户坐标系 / 跟踪坐标：激活时按文件坐标系原始值写出并给等级 1 提示
    // ===========================================================================
    void testUserCoordinateHint()
    {
        std::printf("[T18] N-12 坐标系 / 跟踪坐标提示\n");
        QTemporaryDir dir;
        Builder b = cube();
        addTemperature(b, 2, 8);
        const auto corpus = nativeCorpus(b.ds, "t18");
        // select() 助手带坐标系 / 跟踪参数，经 setResultVariable 登记后由适配层读回
        select(*corpus, 1, "Temperature", "T", "", "", 0, "UserCS-1", false);
        H3dExportRequest request = makeRequest("t18", dir.filePath("cs.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        CHECK(result.userCoordHint);
        const auto hints = MIOFile::h3dExportHintTexts(result);
        CHECK(std::any_of(hints.begin(), hints.end(), [](const QString &h)
                          { return contains(h, "H3D 导出提示: 已按文件坐标系原始值写出，未应用用户坐标系/跟踪坐标"); }));
        // 跟踪坐标同样触发
        select(*corpus, 1, "Temperature", "T", "", "", 0, "Global", true);
        H3dExportRequest request2 = makeRequest("t18", dir.filePath("track.h3d"), true, 2);
        const H3dExportResult result2 = MIOFile::h3dExportWrite(request2, MIOFile::h3dExportPreflight(request2));
        CHECK(result2.code == H3dExportCode::Ok);
        CHECK(result2.userCoordHint);
        // 未激活（Global、无跟踪）不提示
        select(*corpus, 1, "Temperature", "T", "", "", 0, "Global", false);
        H3dExportRequest request3 = makeRequest("t18", dir.filePath("plain.h3d"), true, 2);
        const H3dExportResult result3 = MIOFile::h3dExportWrite(request3, MIOFile::h3dExportPreflight(request3));
        CHECK(result3.code == H3dExportCode::Ok);
        CHECK(!result3.userCoordHint);
    }

    // ===========================================================================
    // T19 云图缺值可表达（02 §3.5 / 复审 V-8）：某帧的场只给部分节点 → 提示数量并按实际
    // 写出；缺值节点没有行、不补零
    // ===========================================================================
    void testCloudMissingValues()
    {
        std::printf("[T19] 云图缺值提示与行数\n");
        QTemporaryDir dir;
        Builder b = cube();
        for (int f = 1; f <= 2; ++f)
        {
            native_readers::Frame &frame = b.addFrame(0.5 * f);
            // 帧 2 只给前 4 个节点（构造方式同 T3 的位移稀疏用例）
            const std::vector<Id> ids = f == 1 ? nodeIds(8) : std::vector<Id>{1, 2, 3, 4};
            std::vector<double> values;
            for (const Id id : ids)
                values.push_back(f * 10.0 + static_cast<double>(id));
            addField(frame, "Temperature", "nodal", {"T"}, ids, values);
        }
        const auto corpus = nativeCorpus(b.ds, "t19");
        select(*corpus, 1, "Temperature", "T");
        H3dExportRequest request = makeRequest("t19", dir.filePath("partial.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        CHECK(result.cloudMissingFrames == 1);
        CHECK(result.cloudMissingEntities == 4);
        const auto hints = MIOFile::h3dExportHintTexts(result);
        EXPECT_ANY_CONTAINS(hints,
                            "H3D 导出提示: 云图变量\"Temperature\"在 1 帧存在缺失值（共 4 个实体无值），已按实际写出，未补零");
        native_readers::Dataset read;
        if (readBack(request.targetPath, read) && !read.frames.empty())
        {
            const auto *field = findField(read, 1, "Temperature");
            CHECK(field != nullptr && field->ids.size() == 4);   // 帧 2 只有 4 行（缺值不写、不补零）
        }
    }

    // ===========================================================================
    // T20 静力帧名取工况内序号（02 v0.7 N-35 / 复审 SB-1）：帧域不从工况首帧起时，帧名
    // 序号 = 工况内帧序号（与界面显示名一致），文件内仿真序号仍为 1~k
    // ===========================================================================
    void testStaticFrameNameCaseIndex()
    {
        std::printf("[T20] N-35 静力帧名工况内序号\n");
        QTemporaryDir dir;
        Builder b = cube();
        addTemperature(b, 3, 8);
        const auto corpus = nativeCorpus(b.ds, "t20");
        select(*corpus, 3, "Temperature", "T");
        H3dExportRequest request = makeRequest("t20", dir.filePath("case.h3d"), true, 1);
        request.currentFrame = 3;
        request.frameIds = {3};        // 帧域 2~3 ∩ 当前工况（帧 2~3）→ 只导帧 3
        request.caseFrameIds = {2, 3}; // 工况含帧 2、3
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        const H3dExportResult result = MIOFile::h3dExportWrite(request, pre);
        CHECK(result.code == H3dExportCode::Ok);
        native_readers::Dataset read;
        if (readBack(request.targetPath, read) && !read.frames.empty())
        {
            // 文件内仿真序号 1，帧名序号 = 工况内序号 2
            const bool nameOk = read.frames[0].name.find("2:Time = ") != std::string::npos;
            CHECK(nameOk);
            if (!nameOk)
                std::printf("    frame name: \"%s\"\n", read.frames[0].name.c_str());
        }
        else
        {
            CHECK(false);
        }
    }

    // ===========================================================================
    // T21 编号三子情形（02 v0.7 ST-10f / 复审 V-8）：超出 / 重复 / 非正——原因段与库侧
    // 消息逐字一致
    // ===========================================================================
    void testIdentifierSubcases()
    {
        std::printf("[T21] 编号三子情形（超出 / 重复 / 非正）\n");
        QTemporaryDir dir;
        // 子情形 1：节点号超出 32 位（T12g 已覆盖超出——这里补单元号超出）
        {
            Builder b = cube();
            addTemperature(b, 1, 8);
            b.ds.elements[0].id = 2147483648LL;
            const auto corpus = nativeCorpus(b.ds, "t21a");
            select(*corpus, 1, "Temperature", "T");
            H3dExportRequest request = makeRequest("t21a", dir.filePath("elem_over.h3d"), true, 1);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, MIOFile::h3dExportPreflight(request));
            CHECK(result.code == H3dExportCode::IdentifierOverflow);
            CHECK(result.failure.libraryReason == QString::fromUtf8("单元 2147483648的编号超出 32 位范围"));
            EXPECT_TEXT(MIOFile::h3dExportFailureText(result.failure),
                        QString::fromUtf8("H3D 导出失败: 节点/单元编号无效，无法导出（单元 2147483648的编号超出 32 位范围），未产生文件"));
            CHECK(exists(request.targetPath) == false);
        }
        // 子情形 2：单元号重复（buildModelTable 把部件内重复单元号的旁路行也计入将写出单元，
        // RB-8/N-39：含重复单元号的模型无法导出、原因如实——已知限制）。
        // 注：原生桥自身在导入期即拒绝重复单元号（translateNativeModel 末尾的
        // DatasetMetadata::validate 把块内重复 source id 判为 InvalidLayout），重复单元号
        // 的真实触发面是 mxdb 桥的"部件内重复单元号"旁路行（MxPostTranslate
        // duplicateCellParts，首见行进网格、重复行原样旁路）——按该形态构造：翻译后的
        // 模型上注入一条部件 0 的旁路行（单元号与网格内首见行相同）
        {
            Builder b = cube();   // 网格：1 个单元，源号 10
            addTemperature(b, 1, 8);
            postbridge::NativeTranslateReport report;
            auto model = std::make_shared<const postbridge::MxPostModel>(postbridge::translateNativeModel(
                b.ds, MxPostStruct::MeshRef{MxPostStruct::MeshId(1), 1}, &report));
            auto mutableModel = std::make_shared<postbridge::MxPostModel>(*model);
            postbridge::MxPostModel::DuplicateCellRow row;
            row.element.id = 10;                              // 与网格内首见行同号
            row.element.type = "T";
            row.element.nodeIds = {1, 2, 3, 4, 5, 6, 7, 8};
            row.cellType = MxPostStruct::CellType::Hex8;
            row.filePos = 1;                                  // part.elements 内下标（归并序依据）
            row.rodRole = false;
            postbridge::MxPostModel::DuplicateCellPart part;
            part.partIndex = 0;
            part.rows.push_back(std::move(row));
            mutableModel->duplicateCellParts.push_back(std::move(part));
            const auto frames = postbridge::translateNativeFrames(b.ds, &report);
            auto modelConst = std::const_pointer_cast<const postbridge::MxPostModel>(mutableModel);
            auto source = std::make_shared<postbridge::NativeValueSource>(
                modelConst, std::make_shared<native_readers::Dataset>(b.ds));
            auto corpus = std::make_shared<postbridge::PostCorpus>(
                modelConst, static_cast<int>(frames.size()), source);
            for (std::size_t i = 0; i < frames.size(); ++i)
                corpus->setFrameEntry(static_cast<int>(i) + 1, nullptr, frames[i]);
            registerCorpus("t21b", corpus);
            select(*corpus, 1, "Temperature", "T");
            H3dExportRequest request = makeRequest("t21b", dir.filePath("dup.h3d"), true, 1);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, MIOFile::h3dExportPreflight(request));
            CHECK(result.code == H3dExportCode::IdentifierOverflow);
            CHECK(result.failure.libraryReason == QString::fromUtf8("单元编号重复：10"));
            CHECK(exists(request.targetPath) == false);
        }
        // 子情形 3：节点号非正（同步把单元连接改为引用 -7——连接引用未知节点号时
        // 桥按 unknown-node 跳过整单元，模型就没有可写单元了）
        {
            Builder b = cube();
            addTemperature(b, 1, 8);
            b.ds.nodes[0].id = -7;
            for (auto &nodeId : b.ds.elements[0].nodes)
                if (nodeId == 1)
                    nodeId = -7;
            const auto corpus = nativeCorpus(b.ds, "t21c");
            select(*corpus, 1, "Temperature", "T");
            H3dExportRequest request = makeRequest("t21c", dir.filePath("neg.h3d"), true, 1);
            const H3dExportResult result = MIOFile::h3dExportWrite(request, MIOFile::h3dExportPreflight(request));
            CHECK(result.code == H3dExportCode::IdentifierOverflow);
            CHECK(result.failure.libraryReason == QString::fromUtf8("节点编号非正：-7"));
            EXPECT_TEXT(MIOFile::h3dExportFailureText(result.failure),
                        QString::fromUtf8("H3D 导出失败: 节点/单元编号无效，无法导出（节点编号非正：-7），未产生文件"));
            CHECK(exists(request.targetPath) == false);
        }
        // ST-12 残留临时文件文案（02 v0.7 SB-3/N-38）按码查表断言
        {
            MIOFile::H3dExportFailure failure;
            failure.code = H3dExportCode::Unexpected;
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  QString::fromUtf8("H3D 导出失败: 发生未预期错误，未产生文件"));
            failure.path = "E:/w/报告动画2026-11-24-09-30-05.h3d.mx~tmp";
            CHECK(MIOFile::h3dExportFailureText(failure) ==
                  QString::fromUtf8("H3D 导出失败: 发生未预期错误，未产生文件，但留有临时文件（E:/w/报告动画2026-11-24-09-30-05.h3d.mx~tmp），请关闭占用该文件的程序后手动删除"));
        }
    }

    // ===========================================================================
    // T22 值源查询未预期异常（02 v0.7 N-38 / 复审 SB-7）：按"取不到值"处理、不补零，
    // 另留一条等级 1 诊断（同一"变量 × 分量"只一条）；行为与产物不变
    // ===========================================================================
    class ThrowingSource : public FakeValueSource
    {
    public:
        using FakeValueSource::FakeValueSource;
        std::set<std::string> throwComponents;   // 这些分量的查询抛非预期异常

        postbridge::MxValueBlock query(const postbridge::MxValueQuery &q) const override
        {
            if (throwComponents.count(q.component) != 0)
                throw std::runtime_error("值源内部崩溃（模拟）");
            return FakeValueSource::query(q);
        }
    };

    void testSourceAnomalyDiagnostics()
    {
        std::printf("[T22] 值源未预期异常诊断\n");
        QTemporaryDir dir;
        Builder plain = cube();
        const postbridge::MxPostModel model = translateModel(plain.ds);
        auto modelPtr = std::make_shared<const postbridge::MxPostModel>(model);
        auto source = std::make_shared<ThrowingSource>(*modelPtr);
        source->variables["Temperature"] = {"T"};
        source->variables["Displacement"] = {"X", "Y", "Z"};
        source->throwComponents.insert("Y");   // 位移 Y 轴查询崩溃 → 该轴按取不到处理
        auto corpus = std::make_shared<postbridge::PostCorpus>(modelPtr, 2, source);
        for (int f = 1; f <= 2; ++f)
        {
            postbridge::FrameMetadata metadata;
            metadata.caseName = "HandCase";
            metadata.sameFrame = f == 1 ? 0 : 1;
            metadata.timeOrFreqValue = 0.1 * f;
            metadata.variables = {handVariable("Displacement", {"X", "Y", "Z"}),
                                  handVariable("Temperature", {"T"})};
            corpus->setFrameEntry(f, nullptr, metadata);
        }
        registerCorpus("t22", corpus);
        select(*corpus, 1, "Temperature", "T");
        H3dExportRequest request = makeRequest("t22", dir.filePath("anomaly.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        // 预检的位移行数核对即触发：Y 轴取不到 → 没有节点三分量齐全 → ST-4c 拒绝（行为不变）
        CHECK(pre.code == H3dExportCode::DisplacementFrameEmpty);
        // 诊断即时留痕：两条帧只诊断一次（同一"变量 × 分量"一条，写首个发生帧）
        CHECK(pre.sourceAnomalies.size() == 1);
        EXPECT_TEXT(pre.sourceAnomalies.value(0),
                    QString::fromUtf8("H3D 导出提示: 读取变量\"Displacement\"的分量\"Y\"在帧 1 的数据时发生未预期异常，已按无值处理（未补零）；请核对导出结果，异常反复出现时请联系支持人员"));
        CHECK(exists(request.targetPath) == false);
    }

    // ===========================================================================
    // T23 深度审查 LA-05：预检与写出之间云图登记选择被改 → 写出拒绝（未经 ST-4e 的
    // 数据不得落盘）；恢复同一选择后正常导出（指纹不误伤正常流程）
    // ===========================================================================
    void testSelectionFingerprintGuard()
    {
        std::printf("[T23] 选择指纹：预检后改登记 → 拒绝；恢复后可导出\n");
        Builder b = cube();
        const postbridge::MxPostModel model = translateModel(b.ds);
        std::shared_ptr<FakeValueSource> source;
        const auto corpus = handCorpus("t23", model,
                                       {handVariable("Velocity", {"X", "Y", "Z"}, true),
                                        handVariable("Heat", {""}, true)},
                                       source);
        source->variables["Velocity"] = {"X", "Y", "Z"};
        source->variables["Heat"] = {""};
        QTemporaryDir dir;

        // 1) 预检选 Heat → 写出前改选 Velocity（变量、分量数都不同）→ 拒绝且不产生文件
        select(*corpus, 1, "Heat", "", "", "");
        H3dExportRequest request = makeRequest("t23", dir.filePath("t23.h3d"), true, 2);
        const H3dExportPreflight pre = MIOFile::h3dExportPreflight(request);
        CHECK(pre.code == H3dExportCode::Ok);
        if (pre.code != H3dExportCode::Ok)
        {
            reportFailure("preflight", pre.failure);
            return;
        }
        CHECK(!pre.cloudSelectionKey.isEmpty());
        select(*corpus, 1, "Velocity", "X", "", "");
        const H3dExportResult changed = MIOFile::h3dExportWrite(request, pre);
        CHECK(changed.code == H3dExportCode::LibraryError);
        CHECK(changed.failure.libraryCode == QString::fromLatin1("H3D_EXPORT_ADAPTER"));
        CHECK(exists(request.targetPath) == false);

        // 2) 恢复同一选择、重新预检 → 正常导出
        select(*corpus, 1, "Heat", "", "", "");
        const H3dExportPreflight pre2 = MIOFile::h3dExportPreflight(request);
        CHECK(pre2.code == H3dExportCode::Ok);
        const H3dExportResult ok = MIOFile::h3dExportWrite(request, pre2);
        CHECK(ok.code == H3dExportCode::Ok);
        if (ok.code != H3dExportCode::Ok)
            reportFailure("write", ok.failure);
    }

    // ===========================================================================
    // T24 深度审查 LA-03：规范分量含 Inf 的行必须计 mismatch（Inf 不得把容差撑成 Inf、
    // 任何存储值都判"自洽"）；NaN 存储值行为不变
    // ===========================================================================
    void testInvariantFiniteGuard()
    {
        std::printf("[T24] 自洽核对：Inf 规范分量 → 不自洽；NaN 存储值 → 不自洽\n");
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<MIOFile::H3dInvariantRow> rows;
        rows.push_back({{inf, 0, 0, 0, 0, 0}, 1.0});       // Inf 规范分量 + 有限存储值
        rows.push_back({{100, 100, 100, 0, 0, 0}, 1.0});   // 静水压张量 + 不匹配存储值（对照）
        MIOFile::H3dInvariantVerdict h0, h1;
        CHECK(MIOFile::h3dCheckInvariant("vonMises", rows, h0, h1));
        CHECK(h0.compared == 2);
        CHECK(h0.mismatched == 2);   // 修复前 Inf 行判"自洽"（容差 = Inf）
        MIOFile::H3dInvariantVerdict p0, p1;
        CHECK(MIOFile::h3dCheckInvariant("Pressure", rows, p0, p1));
        CHECK(p0.mismatched == 2);
        std::vector<MIOFile::H3dInvariantRow> nanRows;
        nanRows.push_back({{100, 100, 100, 0, 0, 0}, std::nan("")});
        MIOFile::H3dInvariantVerdict n0, n1;
        CHECK(MIOFile::h3dCheckInvariant("Pressure", nanRows, n0, n1));
        CHECK(n0.compared == 1);
        CHECK(n0.mismatched == 1);   // NaN 存储值：行为与修复前一致（原本即不匹配）
    }

    int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    qInstallMessageHandler(consoleMessageHandler);

    // 观察输出窗口通道（适配层不写输出窗口；导入线程的诊断走 mGlobalSignals）
    auto *gs = MxFunctions::mGlobalSignals::getInstance();
    QObject::connect(gs,
                     static_cast<void (MxFunctions::mGlobalSignals:: *)(int, const QString &, bool, bool)>(
                         &MxFunctions::mGlobalSignals::outputMessageSig),
                     [](int type, const QString &msg)
                     {
                         if (type != 1)   // 信息类（库回读 / 导入诊断逐帧一条）不回显，只看错误
                             std::printf("[msg type=%d] %s\n", type, msg.toLocal8Bit().constData());
                     });

    if (argc >= 3 && std::strcmp(argv[1], "--invariants") == 0)
        return runInvariantAudit(argc, argv);
    if (argc >= 4 && std::strcmp(argv[1], "--perf") == 0)
        return runPerf(argc, argv);

    testCellTypeClassification();
    testDiscreteKindsAndRareCellTypes();
    testDisplacementSparse();
    testComplexResults();
    testTensorDerivedComponents();
    testRejectedVariables();
    testElementDomainWithSkippedElements();
    testLayeredVariables();
    testRejectionCodes();
    testPartsFramesAndModal();
    testCancelAndProgress();
    testInvariantSelfConsistency();
    testPreflightCache();
    testUserCoordinateHint();
    testCloudMissingValues();
    testStaticFrameNameCaseIndex();
    testIdentifierSubcases();
    testSourceAnomalyDiagnostics();
    testStandardValidationData();
    testSelectionFingerprintGuard();
    testInvariantFiniteGuard();

    std::printf("h3d_export: checks=%d failures=%d\n", gChecks, gFailures);
    std::printf(gFailures == 0 ? "h3d_export: all checks passed\n" : "h3d_export: FAILED\n");
    return gFailures == 0 ? 0 : 1;
}
