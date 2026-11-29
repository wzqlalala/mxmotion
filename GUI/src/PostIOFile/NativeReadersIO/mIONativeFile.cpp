// 商软原生结果导入线程实现（新链形态，2026-11 native 重启）。编排镜像
// mMxdbThread 601/602 链：worker 线程读入→桥翻译→corpus 会话→三登记；
// 语义正本 = X1 前的 NativeReadersDataBuilder/mIONativeFile（GUI 0413b2a72^），
// 登记口径由 PostSourceBridge 商软桥承载（NativeBridge.h 头注的移植对照表）。
#include "mIONativeFile.h"

#include "mAppConfiguration.h"
#include "mGlobalSignals.h"

#include <PostBridge/NativeBridge.h>
#include <PostBridge/NativeValueSource.h>
#include <PostBridge/PostCorpus.h>
#include <PostBridge/PostSetStore.h>

#include <MxPostStruct/core.hpp>

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <filesystem>

namespace MIOFile
{
namespace
{

bool isChineseUi()
{
    return MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
}

void outputNote(int type, const QString& message)
{
    // 输出窗口通道，不弹窗（type 1=提示，type 2=红色错误行——调用侧的失败提醒
    // 走同一个信号，2026-11-24 核实：type 2 只着色，不弹框）
    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(type, message, false);
}

QString op2CompanionModel(const QString& resultFile)
{
    // OP2 的集合、坐标系与配套模型里的材料/截面只在配套 BDF/NAS 里。读取器只在 OP2
    // 自身没有网格时才自动找配套文件，自带网格的 OP2 要由调用方关联：先同名
    // .bdf/.nas（Windows 下不分大小写），否则同目录唯一的 .bdf/.nas；找不到或有
    // 两个以上返回空（不猜）。
    const QFileInfo info(resultFile);
    if (info.suffix().compare(QStringLiteral("op2"), Qt::CaseInsensitive) != 0)
        return QString();
    const QDir dir = info.absolutePath();
    const QString stem = info.completeBaseName();
    const QStringList sameName = dir.entryList(QStringList() << stem + ".bdf" << stem + ".nas", QDir::Files);
    if (!sameName.isEmpty())
        return dir.filePath(sameName.front());
    const QStringList unique = dir.entryList(QStringList() << "*.bdf" << "*.nas", QDir::Files);
    return unique.size() == 1 ? dir.filePath(unique.front()) : QString();
}

QString droppedPartsMessage(const postbridge::NativeTranslateReport& report)
{
    QStringList items;
    for (const auto& part : report.droppedParts)
    {
        QString item = QString::fromStdString(part.name);
        if (!part.typeNames.empty())
            item += QStringLiteral("（%1，%2 个）")
                        .arg(QString::fromStdString(part.typeNames))
                        .arg(static_cast<qulonglong>(part.elements));
        else
            item += QStringLiteral("（%1 个）").arg(static_cast<qulonglong>(part.elements));
        items.append(item);
    }
    return isChineseUi()
               ? QStringLiteral("以下部件未显示：其全部单元为暂不支持的类型——%1。其余内容已导入。")
                     .arg(items.join(QStringLiteral("、")))
               : QStringLiteral("Not displayed: parts whose elements are all of unsupported types - %1. "
                                "Everything else was imported.")
                     .arg(items.join(QStringLiteral("; ")));
}

// PSB FrameVariableMetadata → GUI MxFrameVarInfo（字段一一对应；mIMxdbFileNewChain
// toFrameVarInfo 同款，两处共同口径 = MxFrameVarInfo 的字段语义）
MxFrameVarInfo toFrameVarInfo(const postbridge::FrameVariableMetadata& v)
{
    MxFrameVarInfo info;
    info.resultType = v.resultType;
    info.varName = QString::fromStdString(v.name);
    info.varType = v.varType;
    info.varCount = static_cast<int>(v.varCount);
    info.nCompo = v.nCompo;
    info.isMag = v.isMag;
    info.varByte = v.varByte; // native 恒 0：值不按文件偏移直读，经 NativeValueSource 摊平
    for (const auto& c : v.compoNames)
        info.compoNames.append(QString::fromStdString(c));
    for (std::size_t i = 0; i < v.compoNames.size() && i < v.compoComplex.size(); ++i)
        info.compoComplex.insert(QString::fromStdString(v.compoNames[i]), v.compoComplex[i] != 0);
    for (int lc : v.layerCounts)
        info.varLayer.append(lc);
    for (const auto& ll : v.layerNames1)
    {
        QStringList names;
        for (const auto& n : ll)
            names.append(QString::fromStdString(n));
        info.varLayerNames1.append(names);
    }
    for (const auto& ln : v.layerNames)
        info.varLayerNames.append(QString::fromStdString(ln));
    return info;
}

} // namespace

mIONativeFile::mIONativeFile(const QString& resultFile, const QString& modelFile,
                             QObject* parent)
    : QThread(parent), _resultFile(resultFile), _modelFile(modelFile)
{
    QFileInfo file(_resultFile);
    _modelName = file.baseName();
}

mIONativeFile::~mIONativeFile() = default;

bool mIONativeFile::isReadSuccess() const
{
    return _ok;
}

QString mIONativeFile::getPathName() const
{
    return _resultFile;
}

QString mIONativeFile::getModelName() const
{
    return _modelName;
}

void mIONativeFile::run()
{
    MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);
    bool ok = false;
    try
    {
        ok = importNative();
    }
    catch (const std::exception& e)
    {
        qWarning() << "mIONativeFile: import exception:" << e.what();
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("原生结果导入异常（%1）！").arg(QString::fromUtf8(e.what()))
                : QStringLiteral("Native result import exception (%1)!").arg(QString::fromUtf8(e.what())),
            true);
    }
    catch (...)
    {
        qWarning() << "mIONativeFile: unknown import exception";
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("原生结果导入发生未知异常！")
                : QStringLiteral("Unknown exception during native result import!"),
            true);
    }
    _ok = ok;
    if (!ok)
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("原生结果文件%1读取失败！").arg(_resultFile)
                : QStringLiteral("Failed to read native result file %1!").arg(_resultFile),
            true);
    }
    MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
}

bool mIONativeFile::importNative()
{
    MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(5);

    // ---- 读入（全量 Dataset 常驻内存；诊断实时转输出窗口，0.3.3 统一诊断口径）----
    native_readers::ReadOptions options;
    if (!_modelFile.isEmpty())
        options.model_path = std::filesystem::path(_modelFile.toStdWString());
    // 附加源元数据的字节上限 64 → 128 MiB（条数上限不动）：大 ODB 的集合成员数组本身
    // 就要 70 MB 上下，64 MiB 时集合被截断；实测峰值内存只多约 30 MB。读取器 0.3.13
    // 本地修订后预算满时先让辅助记录让位，材料/属性/集合/坐标系不再被挤掉。
    options.max_metadata_bytes = 128ull * 1024 * 1024;
    // 没有显式指定配套模型时，OP2 自动关联同目录的配套 BDF/NAS（集合、坐标系来源）
    const QString companionModel =
        _modelFile.isEmpty() ? op2CompanionModel(_resultFile) : QString();
    options.diagnostic_sink = [](const native_readers::Diagnostic& diagnostic) {
        outputNote(1, QString::fromUtf8(
                          native_readers::format_diagnostic(diagnostic).c_str()));
    };
    native_readers::Dataset dataset;
    QString companionDropped;
    if (!companionModel.isEmpty())
        options.model_path = std::filesystem::path(companionModel.toStdWString());
    try
    {
        dataset = native_readers::read_result(
            std::filesystem::path(_resultFile.toStdWString()), options);
    }
    catch (const std::exception& e)
    {
        if (companionModel.isEmpty())
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
                isChineseUi()
                    ? QStringLiteral("原生结果解析失败（%1）。").arg(QString::fromUtf8(e.what()))
                    : QStringLiteral("Native result parse failed (%1).").arg(QString::fromUtf8(e.what())),
                true);
            return false;
        }
        // 自动关联的配套模型与 OP2 对不上（读取器拒绝合并）：按不带配套模型重读，
        // 结果照常导入，说明集合/坐标系可能不全
        companionDropped = QString::fromUtf8(e.what());
        options.model_path.clear();
        try
        {
            dataset = native_readers::read_result(
                std::filesystem::path(_resultFile.toStdWString()), options);
        }
        catch (const std::exception& e2)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
                isChineseUi()
                    ? QStringLiteral("原生结果解析失败（%1）。").arg(QString::fromUtf8(e2.what()))
                    : QStringLiteral("Native result parse failed (%1).").arg(QString::fromUtf8(e2.what())),
                true);
            return false;
        }
    }
    if (!companionDropped.isEmpty())
        outputNote(1, isChineseUi()
            ? QStringLiteral("配套模型 %1 与结果文件不一致（%2），已按不带配套模型导入：集合、坐标系可能不全。")
                  .arg(QFileInfo(companionModel).fileName(), companionDropped)
            : QStringLiteral("Companion model %1 does not match the result file (%2); imported without it, "
                             "sets and coordinate systems may be missing.")
                  .arg(QFileInfo(companionModel).fileName(), companionDropped));
    // 导入后诊断消费（diagnostics 优先；warnings 兜底防双份刷屏——0.3.3 适配口径）
    if (!dataset.diagnostics.empty())
    {
        for (const auto& diagnostic : dataset.diagnostics)
            outputNote(1, QString::fromUtf8(native_readers::format_diagnostic(diagnostic).c_str()));
    }
    else
    {
        for (const auto& warning : dataset.warnings)
            outputNote(1, QString::fromUtf8(warning.c_str()));
    }
    MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(50);

    if (dataset.source_metadata_truncated)
        outputNote(1, isChineseUi()
            ? QStringLiteral("源模型元数据达到保留上限，材料/属性/集合/坐标系可能不全。")
            : QStringLiteral("Source model metadata hit the retention limit; materials, sections, "
                             "sets and coordinate systems may be incomplete."));

    if (dataset.frames.empty())
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi() ? QStringLiteral("原生结果不含任何结果帧。")
                          : QStringLiteral("Native result contains no result frames."),
            true);
        return false;
    }

    // ---- 商软桥（PostSourceBridge）：几何 + 帧元数据 + 值源（worker 纯数据变换）----
    postbridge::NativeTranslateReport report;
    std::shared_ptr<const postbridge::MxPostModel> model;
    try
    {
        model = std::make_shared<const postbridge::MxPostModel>(
            postbridge::translateNativeModel(
                dataset, MxPostStruct::MeshRef{MxPostStruct::MeshId(1), 1}, &report));
    }
    catch (const std::exception& e)
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("原生结果几何翻译失败（%1）。").arg(QString::fromUtf8(e.what()))
                : QStringLiteral("Native result geometry translation failed (%1).").arg(QString::fromUtf8(e.what())),
            true);
        return false;
    }
    const auto frames = postbridge::translateNativeFrames(dataset, &report);

    // 整部件只有不支持单元（如 RBE2/RBE3）：模型里没有它，给红色错误行（不弹窗）
    if (!report.droppedParts.empty())
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, droppedPartsMessage(report), true);
    if (!report.metadataError.empty())
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("模型元数据视图构建失败（%1）：材料/属性/坐标系未显示，其余内容已导入。")
                      .arg(QString::fromUtf8(report.metadataError.c_str()))
                : QStringLiteral("Model metadata view failed (%1): materials, sections and coordinate "
                                 "systems are not shown; everything else was imported.")
                      .arg(QString::fromUtf8(report.metadataError.c_str())),
            true);
    if (report.names.multiSectionParts > 0)
        outputNote(1, isChineseUi()
            ? QStringLiteral("有 %1 个部件挂多个截面，模型树按覆盖单元最多的截面显示。")
                  .arg(static_cast<qulonglong>(report.names.multiSectionParts))
            : QStringLiteral("%1 part(s) reference more than one section; the tree shows the one "
                             "covering the most elements.")
                  .arg(static_cast<qulonglong>(report.names.multiSectionParts)));
    if (report.coordinates.stored > 0 || report.coordinates.skippedUnverified > 0 ||
        report.coordinates.skippedDegenerate > 0)
        outputNote(1, isChineseUi()
            ? QStringLiteral("已导入 %1 个求解器坐标系；另有 %2 个方向未确证、%3 个轴退化或左手系，未导入。")
                  .arg(static_cast<qulonglong>(report.coordinates.stored))
                  .arg(static_cast<qulonglong>(report.coordinates.skippedUnverified))
                  .arg(static_cast<qulonglong>(report.coordinates.skippedDegenerate))
            : QStringLiteral("Imported %1 solver coordinate system(s); %2 unverified and %3 degenerate "
                             "or left-handed ones were not imported.")
                  .arg(static_cast<qulonglong>(report.coordinates.stored))
                  .arg(static_cast<qulonglong>(report.coordinates.skippedUnverified))
                  .arg(static_cast<qulonglong>(report.coordinates.skippedDegenerate)));

    // 降级透出（老链"跳过计数不静默"口径）：不可用单元/不可显位场
    const std::size_t skippedElements = report.skippedUnsupportedType +
                                        report.skippedNodeCountMismatch +
                                        report.skippedUnknownNodeId;
    if (skippedElements > 0)
    {
        const QString typeNames = QString::fromStdString(report.unsupportedTypeNames);
        outputNote(1, isChineseUi()
            ? QStringLiteral("已跳过 %1/%2 个不可用单元（不支持类型 %3、节点数不符 %4、未知节点 %5）：%6")
                  .arg(skippedElements)
                  .arg(static_cast<qulonglong>(dataset.elements.size()))
                  .arg(report.skippedUnsupportedType)
                  .arg(report.skippedNodeCountMismatch)
                  .arg(report.skippedUnknownNodeId)
                  .arg(typeNames)
            : QStringLiteral("Skipped %1 of %2 unusable elements (unsupported type %3, node-count mismatch %4, unknown node %5): %6")
                  .arg(skippedElements)
                  .arg(static_cast<qulonglong>(dataset.elements.size()))
                  .arg(report.skippedUnsupportedType)
                  .arg(report.skippedNodeCountMismatch)
                  .arg(report.skippedUnknownNodeId)
                  .arg(typeNames));
    }
    if (report.skippedLocationFields > 0)
    {
        outputNote(1, isChineseUi()
            ? QStringLiteral("已跳过 %1 个无可显示位的场（如 %2）——整体/部件位场不支持云图显示。")
                  .arg(report.skippedLocationFields)
                  .arg(QString::fromStdString(report.skippedLocationExample))
            : QStringLiteral("Skipped %1 non-mesh result field(s) with no display location, e.g. %2.")
                  .arg(report.skippedLocationFields)
                  .arg(QString::fromStdString(report.skippedLocationExample)));
    }
    MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(70);

    // ---- 集合：源集合 → 会话集合存储（成员只留网格里存在的号；OP2 成员域先看
    //      HyperMesh $HMSET 声明、没有声明才按成员推断，两可不猜）----
    auto setStore = std::make_shared<postbridge::PostSetStore>();
    if (report.metadata)
    {
        try
        {
            const postbridge::NativeSetReport sets =
                postbridge::collectNativeSets(dataset, *report.metadata, *model, *setStore);
            if (sets.nodeSets + sets.elementSets > 0)
                outputNote(1, isChineseUi()
                    ? QStringLiteral("已导入 %1 个节点集、%2 个单元集。")
                          .arg(static_cast<qulonglong>(sets.nodeSets))
                          .arg(static_cast<qulonglong>(sets.elementSets))
                    : QStringLiteral("Imported %1 node set(s) and %2 element set(s).")
                          .arg(static_cast<qulonglong>(sets.nodeSets))
                          .arg(static_cast<qulonglong>(sets.elementSets)));
            QStringList skipped;
            if (sets.skippedUnknownDomain > 0)
                skipped.append(isChineseUi()
                    ? QStringLiteral("%1 个分不出节点集还是单元集").arg(static_cast<qulonglong>(sets.skippedUnknownDomain))
                    : QStringLiteral("%1 of undecided node/element domain").arg(static_cast<qulonglong>(sets.skippedUnknownDomain)));
            if (sets.skippedNoMembers > 0)
                skipped.append(isChineseUi()
                    ? QStringLiteral("%1 个在网格里没有成员").arg(static_cast<qulonglong>(sets.skippedNoMembers))
                    : QStringLiteral("%1 without members in the mesh").arg(static_cast<qulonglong>(sets.skippedNoMembers)));
            if (sets.skippedSurface > 0)
                skipped.append(isChineseUi()
                    ? QStringLiteral("%1 个表面集合（暂不支持）").arg(static_cast<qulonglong>(sets.skippedSurface))
                    : QStringLiteral("%1 surface set(s) (not supported yet)").arg(static_cast<qulonglong>(sets.skippedSurface)));
            if (sets.skippedDuplicate > 0)
                skipped.append(isChineseUi()
                    ? QStringLiteral("%1 个同名").arg(static_cast<qulonglong>(sets.skippedDuplicate))
                    : QStringLiteral("%1 duplicate names").arg(static_cast<qulonglong>(sets.skippedDuplicate)));
            if (!skipped.isEmpty())
                outputNote(1, isChineseUi()
                    ? QStringLiteral("有集合未导入：%1。").arg(skipped.join(QStringLiteral("，")))
                    : QStringLiteral("Some sets were not imported: %1.").arg(skipped.join(QStringLiteral("; "))));
            if (sets.droppedMembers > 0)
                outputNote(1, isChineseUi()
                    ? QStringLiteral("集合里有 %1 个成员号不在网格中，已过滤。")
                          .arg(static_cast<qulonglong>(sets.droppedMembers))
                    : QStringLiteral("%1 set member id(s) are not in the mesh and were dropped.")
                          .arg(static_cast<qulonglong>(sets.droppedMembers)));
        }
        catch (const std::exception& e)
        {
            setStore = std::make_shared<postbridge::PostSetStore>();
            outputNote(1, isChineseUi()
                ? QStringLiteral("源集合读取失败（%1），本次不带集合。").arg(QString::fromUtf8(e.what()))
                : QStringLiteral("Reading source sets failed (%1); imported without sets.")
                      .arg(QString::fromUtf8(e.what())));
        }
    }

    // ---- 值源（构造期值列压缩：64ecad4a9 移植，float 回验无损场常驻内存减半）----
    auto datasetHandle = std::make_shared<native_readers::Dataset>(std::move(dataset));
    std::shared_ptr<postbridge::NativeValueSource> source;
    try
    {
        source = std::make_shared<postbridge::NativeValueSource>(model, datasetHandle);
    }
    catch (const std::exception& e)
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            isChineseUi()
                ? QStringLiteral("原生结果值源构建失败（%1）。").arg(QString::fromUtf8(e.what()))
                : QStringLiteral("Native result value source construction failed (%1).").arg(QString::fromUtf8(e.what())),
            true);
        return false;
    }
    if (source->compressedFieldCount() > 0)
    {
        outputNote(1, isChineseUi()
            ? QStringLiteral("已压缩 %1 个场的值列（约 %2 MB 常驻内存节约）。")
                  .arg(source->compressedFieldCount())
                  .arg(source->compressedValueCount() * 4 / 1024 / 1024)
            : QStringLiteral("Compressed value columns of %1 field(s) (~%2 MB resident memory saved).")
                  .arg(source->compressedFieldCount())
                  .arg(source->compressedValueCount() * 4 / 1024 / 1024));
    }
    MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(80);

    // ---- corpus 会话（注入值源构造）+ 逐帧登记 + 三登记（镜像 mxdb 链收尾）----
    auto corpus = std::make_shared<postbridge::PostCorpus>(
        model, static_cast<int>(frames.size()), source);
    if (corpus->modelFor(1) == nullptr)
    {
        // 构造自洽性失败（模型缺位/帧数非法）——fail-soft 同 mxdb：无登记
        qWarning() << "mIONativeFile: corpus construction failed for" << _resultFile;
        return false;
    }
    for (std::size_t i = 0; i < frames.size(); ++i)
        corpus->setFrameEntry(static_cast<int>(i + 1), nullptr, frames[i]);

    QVector<MxFrameEntryInfo> frameTable;
    frameTable.reserve(static_cast<int>(frames.size()));
    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        MxFrameEntryInfo entry;
        entry.file = _resultFile; // native 单文件全帧（d3plot 族续文件库内自扫描）
        entry.caseName = QString::fromStdString(frames[i].caseName);
        entry.frameTime = frames[i].timeOrFreqValue;
        entry.frameNum = static_cast<int>(i + 1);
        for (const auto& v : frames[i].variables)
            entry.vars.append(toFrameVarInfo(v));
        frameTable.append(std::move(entry));
    }
    MIOFile::storePostBridgeSession(_resultFile, _modelName, std::move(corpus));
    MIOFile::storePostFrameTable(_resultFile, _modelName, std::move(frameTable));
    // 集合登记：源集合（H3D/RST/OP2 的节点集与单元集、ODB 集合分块聚合），没有
    // 集合的源是空储——集合面板经 findPostSetStore 拿空储 fail-soft（与 mxdb 链一致）
    MIOFile::storePostSetStore(_resultFile, _modelName, std::move(setStore));

    MxFunctions::mGlobalSignals::getInstance()->setProgressBarValue(95);
    return true;
}

} // namespace MIOFile
