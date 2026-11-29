// 导入冒烟驱动（D 阶段后形态）：以 GUI 同款编排直驱 mIMxdbFile1（新链=唯一链路）
// 完整导入一次真实语料，观察导入成败与全程消息（链接/路径/线程时序的 GUI 编排面
// 验证）。用法：MxdbShadowDriver.exe <job.mxdb0>。三态开关与影子对账随 D 阶段旧链
// 退役下课（历史形态见战役档案 w1t5/w2 报告）。
//
// 帧文件发现：同目录 <base>_*.mxdb 数值排序（mPost3DResultPanel 同款 QCollator）；
// 观察口：mGlobalSignals::outputMessageSig 全量转发到 stdout；出现"结果帧文件数据
// 读取成功"=导入完成退出码 0，否则 1。
// T8（P4-a 批 C）+T1a（P4-b 稳定组）桥会话观察口：导入完成后桥会话应已建立
// 并按 db 登记（T1a 起登记恒化，不再看 MXR_POST_BRIDGE 开关——缺省环境面板批
// 也要经 findPostCorpusQuery 领 q），q 发放面探针非空=登记表有活会话可领。
// T3b（P4-b 稳定组）值登记观察口：值登记恒化后，缺省环境登记也须生效——
// postBridgeValueProbe 走生产登记路径后经发放面取 q 判 value 非空（已迁面板
// 的结果探针/路径曲线在缺省环境能否工作全靠这一步成立）。
// 退出码 3=导入完成但会话缺失、q 领不到或值登记后 q.value 为空（两环境同判）。
// 渲染 attach 在 GUI 面板层，驱动（导入面）不触发——此处仅验"会话建立+登记
// +q 可领+值可装载"。
#include <QApplication>
#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <algorithm>
#include <cstdio>

#include "mGlobalSignals.h"
#include "mIMxdbFile1.h"
#include "mPostBridgeAttach.h"   // postBridgeValueProbe（T3b 值钉）
// 诊断 dump 模式（-dump argv[2]）：帧表登记 + 原生 reader 直读帧文件对账
#include "mIMxdbFileNewChain.h"
#include "MxdbReaderCore/ProductLineMxdbReaders.h"
#include <cstdio>
#include <fstream>

namespace
{
// 与 PostSourceBridge/MxValueSource 同款版本嗅探（记录式 601/602 路由）
uint32_t sniffFileVersionDiag(const QString& file)
{
    std::ifstream v;
    v.open(file.toStdWString(), std::ios::in | std::ios::binary);
    if (!v)
        return 0;
    uint32_t version = 0;
    v.read(reinterpret_cast<char*>(&version), sizeof(version));
    return v.gcount() == static_cast<std::streamsize>(sizeof(version)) ? version : 0;
}

void dumpFrameTable(const QString& base)
{
    QVector<MIOFile::MxFrameEntryInfo> table;
    if (!MIOFile::findPostFrameTable(base, table))
    {
        std::printf("[dump] frame table: 无登记\n");
        return;
    }
    std::printf("[dump] frame table: %d 帧\n", static_cast<int>(table.size()));
    for (int i = 0; i < table.size(); ++i)
    {
        const auto& e = table.at(i);
        std::printf("[dump] 帧%d file=%s case=%s time=%g vars=%d\n",
            i + 1, e.file.toLocal8Bit().constData(),
            e.caseName.toLocal8Bit().constData(), e.frameTime,
            static_cast<int>(e.vars.size()));
        for (const auto& v : e.vars)
        {
            std::printf("[dump]   var '%s' rt=%d vt=%d ncompo=%d compo=[%s] varCount=%d layers=[",
                v.varName.toLocal8Bit().constData(), v.resultType, v.varType, v.nCompo,
                v.compoNames.join(QLatin1String(",")).toLocal8Bit().constData(), v.varCount);
            for (int k = 0; k < v.varLayer.size(); ++k)
                std::printf("%s%d(%s)", k ? ";" : "", v.varLayer.at(k),
                    v.varLayerNames1.at(k).join(QLatin1String(",")).toLocal8Bit().constData());
            std::printf("]\n");
        }
    }
}

void dumpRawFrames(const QVector<MIOFile::MxFrameEntryInfo>& table)
{
    for (int i = 0; i < table.size(); ++i)
    {
        const QString file = table.at(i).file;
        if (file.isEmpty())
            continue;
        const uint32_t ver = sniffFileVersionDiag(file);
        std::ifstream stream;
        auto reader = MxdbReader::createMxdbReader(stream,
            MxdbReader::MxdbProductLine::Implicit, ver);
        if (!reader || !reader->open(file.toStdWString()))
        {
            std::printf("[dump][raw] 帧%d 打开失败 %s\n", i + 1,
                file.toLocal8Bit().constData());
            continue;
        }
        MxdbReader::MxdbResultFrame rf;
        try {
            rf = reader->readResultFrame();
        } catch (const std::exception& ex) {
            std::printf("[dump][raw] 帧%d readResultFrame 异常: %s\n", i + 1, ex.what());
            continue;
        }
        std::printf("[dump][raw] 帧%d ver=0x%X case=%s time=%g dispBlock=%d walls=%d vars=%d\n",
            i + 1, rf.version, rf.caseName.c_str(), rf.timeOrFreqValue,
            static_cast<int>(rf.displacementValues.size()),
            static_cast<int>(rf.rigidWallPositions.size()),
            static_cast<int>(rf.variables.size()));
        for (const auto& v : rf.variables)
        {
            std::string compo;
            for (const auto& c : v.components)
                compo += (compo.empty() ? "" : ",") + c.name;
            std::printf("[dump][raw]   var '%s' rt=%d vt=%d ncompo=%d compo=[%s] shapes=%d entity=%d varByte=%lld resultGroups=%d\n",
                v.name.c_str(), v.resultType, v.varType, v.componentCount,
                compo.c_str(), static_cast<int>(v.shapes.size()), v.entityCount,
                static_cast<long long>(v.varByte),
                static_cast<int>(v.resultGroups.size()));
            for (const auto& sh : v.shapes)
            {
                std::string layers;
                for (const auto& l : sh.layers)
                    layers += (layers.empty() ? "" : ",") + l.name;
                std::printf("[dump][raw]     shape entityCount=%d layers=[%s]\n",
                    sh.entityCount, layers.c_str());
            }
            // 值行试读：每变量读前 1 个分量，输出行数/首行宽度/首行首值
            try {
                const auto vals = reader->readVariableValues(v, {});
                if (vals.empty())
                {
                    std::printf("[dump][raw]     values: 0 行\n");
                }
                else
                {
                    std::printf("[dump][raw]     values: %d 行，首行 eid=%d 宽=%d 首值=%g\n",
                        static_cast<int>(vals.size()), vals.front().entityId,
                        static_cast<int>(vals.front().realValues.size()),
                        vals.front().realValues.empty() ? -999.0 : vals.front().realValues.front());
                }
            } catch (const std::exception& ex) {
                std::printf("[dump][raw]     values 读异常: %s\n", ex.what());
            }
        }
        if (i >= 1)
            break;   // 只详 dump 前 2 帧（多帧语料帧间结构同构）
    }
}

void dumpInitialFile(const QString& initFile)
{
    const uint32_t ver = sniffFileVersionDiag(initFile);
    std::ifstream stream;
    auto reader = MxdbReader::createMxdbReader(stream,
        MxdbReader::MxdbProductLine::Implicit, ver);
    if (!reader || !reader->open(initFile.toStdWString()))
    {
        std::printf("[dump][mxdb0] 打开失败\n");
        return;
    }
    try {
        const auto f = reader->readInitialFrame();
        std::printf("[dump][mxdb0] ver=0x%X nodes=%d parts=%d walls=%d coords=%d sets=%d\n",
            f.version, static_cast<int>(f.nodes.size()),
            static_cast<int>(f.parts.size()),
            static_cast<int>(f.rigidWalls.size()),
            static_cast<int>(f.localCoordinateSystems.size()),
            static_cast<int>(f.sets.size()));
    } catch (const std::exception& ex) {
        std::printf("[dump][mxdb0] readInitialFrame 异常: %s\n", ex.what());
    }
}
} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::printf("用法: MxdbShadowDriver.exe <job.mxdb0>\n");
        return 2;
    }
    QApplication app(argc, argv);
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    const QString initFile = QString::fromLocal8Bit(argv[1]);
    const QFileInfo initInfo(initFile);
    if (!initInfo.exists())
    {
        std::printf("FAIL: 文件不存在 %s\n", initFile.toLocal8Bit().constData());
        return 2;
    }
    const QString base = initInfo.completeBaseName();
    QStringList frames;
    {
        const QDir dir = initInfo.absoluteDir();
        QCollator collator;
        collator.setNumericMode(true);
        QList<QFileInfo> list = dir.entryInfoList(QStringList{ base + "_*.mxdb" }, QDir::Files);
        for (const QFileInfo& fi : list)
            frames << fi.absoluteFilePath();
        std::sort(frames.begin(), frames.end(),
            [&collator](const QString& a, const QString& b) { return collator.compare(a, b) < 0; });
    }
    std::printf("语料: %s | 帧文件 %d 个\n", initFile.toLocal8Bit().constData(),
        static_cast<int>(frames.size()));
    if (frames.isEmpty())
    {
        std::printf("FAIL: 同目录无 %s_*.mxdb 帧文件\n", base.toLocal8Bit().constData());
        return 2;
    }
    // X1 1d-C：驱动随导入链 session-only 化去 db 构造（导入产物只进会话登记表）
    auto* mxdb = new MIOFile::mIMxdbFile1(initFile, frames);

    bool importDone = false;
    QObject::connect(mxdb, &MIOFile::mIMxdbFile1::finishedImportAllMxDbFileSig,
        &app, &QCoreApplication::quit);
    auto* gs = MxFunctions::mGlobalSignals::getInstance();
    QObject::connect(gs,
        static_cast<void (MxFunctions::mGlobalSignals::*)(int, const QString&, bool, bool)>(
            &MxFunctions::mGlobalSignals::outputMessageSig),
        [&](int type, const QString& msg) {
            std::printf("[msg type=%d] %s\n", type, msg.toLocal8Bit().constData());
            if (msg.contains(QStringLiteral("结果帧文件数据读取成功")))
                importDone = true;
        });

    mxdb->start();
    app.exec();
    mxdb->wait();
    // T8+T1a 桥会话观察口：T1a 会话登记恒化后，导入完成的任一环境（缺省 old
    // 或 v2）都应建成桥会话并按 db 登记。q 探针走 findPostCorpusQuery——面板批
    // 领 q 的同一发放面，非空即"登记表有活会话且发放面可用"。
    // X1 1d-D：开关拆——T8 观察口去掉 MXR_POST_BRIDGE 字段（V2 唯一路径）
    const bool hasBridge = MIOFile::findPostBridgeSession(base) != nullptr; // X1 1d-C：名键=completeBaseName（与导入器收尾自推同口径）
    const bool hasCorpusQuery = MIOFile::findPostCorpusQuery(base) != nullptr;
    std::printf("T8 桥会话: 会话登记=%s | q=%s\n",
        hasBridge ? "有" : "无", hasCorpusQuery ? "非空" : "空");
    // T3b 值登记观察口：probe 内部走生产登记路径（registerPostBridgeValueSelection
    // 在缺省环境也已恒化生效），随后经发放面取 q 读值表——行数>0 即"登记生效
    // 且值装载成功"。缺省环境 q.value() 为空=值功能（结果探针/路径曲线）必失败
    // 的回归信号。
    const int valueRows = MIOFile::postBridgeValueProbe(base);
    std::printf("T3b 值钉: 登记后 q.value 行数=%d\n", valueRows);
    // 诊断 dump 模式：dump 帧表登记 + 原生 reader 直读对账（值钉失败时定位断点）
    if (argc >= 3 && QString::fromLocal8Bit(argv[2]) == QStringLiteral("-dump"))
    {
        dumpInitialFile(initFile);
        dumpFrameTable(base);
        QVector<MIOFile::MxFrameEntryInfo> table;
        if (MIOFile::findPostFrameTable(base, table))
            dumpRawFrames(table);
    }
    if (importDone && (!hasBridge || !hasCorpusQuery || valueRows <= 0))
    {
        std::printf("FAIL: 导入完成但桥会话未建立/未登记、q 发放面为空或值登记后 q.value 为空"
            "（登记恒化预期两环境均有）\n");
        return 3;
    }
    std::printf("=== MxdbShadowDriver 结束：%s ===\n",
        importDone ? "导入完成(0)" : "导入未完成(1)");
    return importDone ? 0 : 1;
}
