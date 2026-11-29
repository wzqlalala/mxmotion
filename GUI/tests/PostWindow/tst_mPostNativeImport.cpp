// NativeImportTest（2026-11 native 重启，新链形态）。X1 前的旧测试（写
// mPostDataBase 断言）随旧链删除；本测试验证恢复后的编排端到端：
//   自包含：write_h3d 合成临时 H3D（库 writer 仅要求 Tet4+subcase≥1，读端
//   14.01/CFG204 子集恰好可读回）→ mIONativeFile 导入线程（read_result→
//   PostSourceBridge 商软桥→corpus 注入构造→三登记）→ 登记表与 q 值面断言。
//   样本驱动：环境变量 MXDB_TEST_SAMPLE_FILE 提供真实商软文件（op2/rst/rth/
//   odb/h3d/d3plot）时追加完整导入冒烟（valid q + 帧数 + 变量表非空）。
//   向量图读场（2026-11-26）：合成与样本两条都调 readNodeVectorField（向量图
//   "应用渲染"的读场入口），断言取得到位移场且读场期间输出窗口零消息。
// 桥/值源/压缩的逐条契约在 PostSourceBridge 仓 native_bridge_tests（自包含，
// 不在此重复）；本测试只覆盖 GUI 侧编排与登记形态。
#include "NativeReadersIO/mIONativeFile.h"
#include "mIMxdbFileNewChain.h"
#include "mGlobalSignals.h"
#include "mPostDeformation.h"   // readNodeVectorField（向量图读场，native 会话回归）

#include "PostBridge/PostCorpus.h"
#include "PostBridge/PostCorpusQuery.h"
#include "PostBridge/PostSetStore.h"

#include <native_readers/result.hpp>

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QStringList>
#include <QTemporaryDir>
#include <QVector3D>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace
{

int g_outputMessages = 0;   // outputMessageSig 观察计数（main 里累加）

void consoleMessageHandler(QtMsgType, const QMessageLogContext&, const QString& message)
{
    std::fprintf(stderr, "%s\n", qPrintable(message));
}

bool feq(double a, double b)
{
    return std::fabs(a - b) <= 1e-9 * (1.0 + std::fabs(b));
}

// 同步跑一次导入线程：finished → 退出事件循环；返回线程对象（调用方读结果）
MIOFile::mIONativeFile* runImportSync(const QString& file, const QString& bdf)
{
    auto* importer = new MIOFile::mIONativeFile(file, bdf, nullptr);
    QEventLoop loop;
    QObject::connect(importer, &QThread::finished, &loop, &QEventLoop::quit);
    importer->start();
    loop.exec();
    importer->wait();
    return importer;
}

// 向量图读场回归（2026-11-26）：native 会话上 readNodeVectorField 必须经 q 取到位移
// 场，且读场期间输出窗口零消息。此前它先试 mIMxdbFile1 直读——帧表条目 file 记的是
// 源结果文件，mxdb 读器打不开，每试一次刷一对"版本错误/打开失败"（向量图点"应用
// 渲染"按全帧读场，刷 2×(帧数+1) 行），失败后才回落 q。verifyNode 为空=不核对值
//（连续节点号→场矢量）；返回 0=通过
int checkNodeVectorField(const char* tag, const QString& postName, int frame,
    const std::shared_ptr<postbridge::PostCorpusQuery>& q,
    const std::function<bool(int cid, const QVector3D&)>& verifyNode)
{
    const int before = g_outputMessages;
    const QHash<int, QVector3D> field = PostWindow::readNodeVectorField(
        postName, QStringLiteral("Displacement"), frame, nullptr);
    const int emitted = g_outputMessages - before;
    if (emitted != 0) {
        std::printf("%s: 向量图读场（第%d帧）期间输出窗口有 %d 条消息（应为 0）\n",
                    tag, frame, emitted);
        return 1;
    }
    if (field.isEmpty()) {
        std::printf("%s: 向量图读场（第%d帧）为空\n", tag, frame);
        return 2;
    }
    const auto rows = q->valueAt(frame, "Displacement", "X", "", "").rows();
    if (field.size() != static_cast<int>(rows.size())) {
        std::printf("%s: 向量图读场（第%d帧）行数=%d want %zu\n",
                    tag, frame, field.size(), rows.size());
        return 3;
    }
    if (verifyNode) {
        for (auto it = field.cbegin(); it != field.cend(); ++it) {
            if (!verifyNode(it.key(), it.value())) {
                std::printf("%s: 向量图读场（第%d帧）连续号 %d 的值 (%g, %g, %g) 不符\n",
                            tag, frame, it.key(), it.value().x(), it.value().y(), it.value().z());
                return 4;
            }
        }
    }
    return 0;
}

// 合成 H3D 语料：8 节点双 Tet4（part 1/2），两帧双场
//（Displacement 三分量=节点位移，Stress 六张量——h3d writer 全场可表示）
native_readers::Dataset synthDataset()
{
    using native_readers::Field;
    using native_readers::Frame;
    using native_readers::Node;
    native_readers::Dataset ds;
    ds.name = "e2e";
    ds.source_format = "H3D";
    for (int i = 1; i <= 8; ++i) {
        Node n;
        n.id = i;
        n.xyz = { i * 1.0, 0.25 * i, -0.5 * i };
        ds.nodes.push_back(n);
    }
    native_readers::Element tet1;
    tet1.id = 10; tet1.part_id = 1; tet1.type = "TETRA"; tet1.mxdb_type = 340;
    tet1.nodes = { 1, 2, 3, 4 };
    native_readers::Element tet2;
    tet2.id = 20; tet2.part_id = 2; tet2.type = "TETRA"; tet2.mxdb_type = 340;
    tet2.nodes = { 5, 6, 7, 8 };
    ds.elements = { tet1, tet2 };
    ds.parts = { native_readers::Part{1, "PartOne"}, native_readers::Part{2, "PartTwo"} };

    for (int frameNo = 1; frameNo <= 2; ++frameNo) {
        Frame f;
        f.name = "state";
        f.subcase = 1;
        f.time = 0.5 * frameNo;
        f.domain_type = 0;
        {
            Field disp;
            disp.name = "Displacement";
            disp.location = "nodal";
            disp.components = { "X", "Y", "Z" };
            for (int i = 1; i <= 8; ++i) {
                disp.ids.push_back(i);
                disp.values.push_back(0.1 * i * frameNo);
                disp.values.push_back(0.0);
                disp.values.push_back(0.0);
            }
            f.fields.push_back(std::move(disp));
        }
        {
            Field stress;
            stress.name = "Stress";
            stress.location = "element";
            stress.components = { "XX", "YY", "ZZ", "XY", "YZ", "ZX" };
            for (native_readers::Id id : { native_readers::Id(10), native_readers::Id(20) }) {
                stress.ids.push_back(id);
                for (int c = 0; c < 6; ++c)
                    stress.values.push_back(1.0 * c + 0.5 * frameNo);
            }
            f.fields.push_back(std::move(stress));
        }
        ds.frames.push_back(std::move(f));
    }
    return ds;
}

// 自包含端到端：合成文件 → 导入线程 → 三登记 + q 值面断言（返回 0=通过）
int runSyntheticE2E()
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        std::printf("native_e2e: 临时目录不可用\n");
        return 10;
    }
    const QString h3dFile = dir.filePath("native_e2e.h3d");
    try {
        native_readers::write_h3d(synthDataset(),
                                  std::filesystem::path(h3dFile.toStdWString()));
    } catch (const std::exception& e) {
        std::printf("native_e2e: write_h3d 失败：%s\n", e.what());
        return 11;
    }

    auto* importer = runImportSync(h3dFile, QString());
    const bool ok = importer->isReadSuccess();
    const QString postName = importer->getModelName();
    delete importer;
    if (!ok) {
        std::printf("native_e2e: 导入失败（%s）\n", qPrintable(h3dFile));
        return 12;
    }

    // 三登记之桥会话：q 领取 + 帧族断言
    auto q = MIOFile::findPostCorpusQuery(postName);
    if (!q->valid()) {
        std::printf("native_e2e: 会话未登记（postName=%s）\n", qPrintable(postName));
        return 13;
    }
    if (q->frames().count() != 2) {
        std::printf("native_e2e: 帧数=%d want 2\n", q->frames().count());
        return 14;
    }
    const auto* md1 = q->frames().metadata(1);
    if (md1 == nullptr || md1->caseName != "Subcase 1" ||
        !feq(md1->timeOrFreqValue, 0.5)) {
        std::printf("native_e2e: 帧1 元数据异常\n");
        return 15;
    }
    const auto varNames = q->frames().variableNames();
    bool hasDisp = false, hasStress = false;
    for (const auto& n : varNames) {
        if (n == "Displacement") hasDisp = true;
        if (n == "Stress") hasStress = true;
    }
    if (!hasDisp || !hasStress) {
        std::printf("native_e2e: 变量表缺 Displacement/Stress\n");
        return 16;
    }
    // 部件命名：h3d 写出件携带部件标题（H3D 导出重写 FR-13；库侧写出口已写部件定义块，
    // 合成数据 ds.parts 已填 PartOne/PartTwo）。断言由"写出件不带部件标题 → 回退
    // Part_1/Part_2"增强为断言真实部件名（04 C-7 / 01 B-3，其余断言不动）
    if (q->partName(1, 0) != "PartOne" || q->partName(1, 1) != "PartTwo") {
        std::printf("native_e2e: 部件名 '%s'/'%s'\n",
                    q->partName(1, 0).c_str(), q->partName(1, 1).c_str());
        return 17;
    }
    // 值面：valueAt 即席读（节点域键=连续号；h3d 读回的节点序经桥归一）
    const auto rows = q->valueAt(1, "Displacement", "X", "", "").rows();
    if (rows.size() != 8) {
        std::printf("native_e2e: Displacement X 行数=%zu want 8\n", rows.size());
        return 18;
    }
    // 单元域 vonMises 派生（两单元张量相同 → 值恒定）：六分量 c+0.5 的实体公式
    const auto vm = q->valueAt(1, "Stress", "vonMises", "", "").rows();
    if (vm.size() != 2) {
        std::printf("native_e2e: Stress vonMises 行数=%zu want 2\n", vm.size());
        return 19;
    }
    // 位移装载（corpus→NativeValueSource 分量查询链路）
    auto session = MIOFile::findPostBridgeSession(postName);
    auto corpus = std::static_pointer_cast<postbridge::PostCorpus>(session);
    const auto* disp = corpus ? corpus->displacementFor(1) : nullptr;
    // 值经 h3d float32 往返，按单精度容差断言（Vec3 本身 float 承载）
    if (disp == nullptr || disp->size() != 8 ||
        std::fabs((*disp)[7].x - 0.8) > 1e-6 * (1.0 + 0.8)) {
        std::printf("native_e2e: 位移装载异常（%p，size=%zu）\n",
                    static_cast<const void*>(disp), disp ? disp->size() : 0);
        return 20;
    }
    // 三登记之帧表：帧1 变量表 + 工况名
    MIOFile::MxFrameEntryInfo entry;
    if (!MIOFile::findPostFrameEntry(postName, 1, entry) ||
        entry.vars.isEmpty() || entry.caseName != "Subcase 1") {
        std::printf("native_e2e: 帧表登记异常\n");
        return 21;
    }
    // 三登记之集合储：native 无集合数据 → 空储非空句柄
    if (!MIOFile::findPostSetStore(postName)) {
        std::printf("native_e2e: 集合储未登记\n");
        return 22;
    }
    // 向量图读场：两帧都取得到、值=合成位移（X=0.1×节点号×帧号，Y=Z=0）、零消息
    //（值经 h3d float32 往返，按单精度容差断言）
    for (int frame = 1; frame <= 2; ++frame) {
        const int rc = checkNodeVectorField("native_e2e", postName, frame, q,
            [frame, &q](int cid, const QVector3D& v) {
                const int realId = q->realIdOf(cid);
                const double want = 0.1 * realId * frame;
                return realId > 0 && std::fabs(v.x() - want) <= 1e-6 * (1.0 + std::fabs(want))
                    && v.y() == 0.0f && v.z() == 0.0f;
            });
        if (rc != 0)
            return 22 + rc;
    }
    return 0;
}

// 样本驱动冒烟：真实商软文件完整导入（MXDB_TEST_SAMPLE_FILE 提供）
int runSampleSmoke()
{
    const QString sample = QString::fromLocal8Bit(std::getenv("MXDB_TEST_SAMPLE_FILE"));
    if (sample.isEmpty())
        return 0; // 未提供样本：不追加（口径同旧 NativeImportTest）
    auto* importer = runImportSync(sample, QString());
    const bool ok = importer->isReadSuccess();
    const QString postName = importer->getModelName();
    delete importer;
    if (!ok) {
        std::printf("native_sample: 导入失败（%s）\n", qPrintable(sample));
        return 30;
    }
    auto q = MIOFile::findPostCorpusQuery(postName);
    if (!q->valid() || q->frames().count() < 1 || q->frames().variableNames().empty()) {
        std::printf("native_sample: 会话/帧/变量断言失败（postName=%s）\n",
                    qPrintable(postName));
        return 31;
    }
    std::printf("native_sample: %s → %d 帧，%zu 个变量 PASS\n",
                qPrintable(sample), q->frames().count(),
                q->frames().variableNames().size());
    // 2026-11-24 模型元数据（材料/截面名、集合、求解器坐标系）：先如实打印，再对已知
    // 样例断言——ElasticPlasticMaterials_LGDISP：部件 PSOLID_1（属性名）、两个节点集
    // （SET 1、SET 2）、无求解器坐标系（文件里的坐标系只有全局系）
    QStringList partNames;
    for (int partId : q->parts(1))
        partNames << QString::fromStdString(q->partName(1, partId));
    QStringList nodeSetNames, elementSetNames;
    if (const auto store = MIOFile::findPostSetStore(postName)) {
        for (const auto& entry : store->nodeSets())
            nodeSetNames << QString::fromStdString(entry.first);
        for (const auto& entry : store->elementSets())
            elementSetNames << QString::fromStdString(entry.first);
    }
    QStringList coordinateNames;
    for (const auto& entry : q->coordinateSystems(1))
        coordinateNames << QString::fromStdString(entry.name);
    std::printf("native_sample: parts=[%s] nodeSets=[%s] elementSets=[%s] coordinates=[%s]\n",
                qPrintable(partNames.join(QStringLiteral(", "))),
                qPrintable(nodeSetNames.join(QStringLiteral(", "))),
                qPrintable(elementSetNames.join(QStringLiteral(", "))),
                qPrintable(coordinateNames.join(QStringLiteral(", "))));
    if (QFileInfo(sample).fileName().contains(QStringLiteral("ElasticPlasticMaterials_LGDISP"))) {
        if (!partNames.contains(QStringLiteral("PSOLID_1"))
            || nodeSetNames.size() != 2
            || !nodeSetNames.contains(QStringLiteral("SET 1"))
            || !nodeSetNames.contains(QStringLiteral("SET 2"))
            || !elementSetNames.isEmpty() || !coordinateNames.isEmpty()) {
            std::printf("native_sample: LGDISP 模型元数据断言失败\n");
            return 32;
        }
    }
    // 向量图读场（全帧——对齐向量图"应用渲染"的全帧场预推）：每帧零消息、非空、
    // 行数=q 即席读的行数
    const int frameCount = q->frames().count();
    for (int frame = 1; frame <= frameCount; ++frame) {
        const int rc = checkNodeVectorField("native_sample", postName, frame, q, nullptr);
        if (rc != 0)
            return 40 + rc;
    }
    std::printf("native_sample: 向量图读场 %d 帧零消息 PASS\n", frameCount);
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    qInstallMessageHandler(consoleMessageHandler);

    // 观察输出窗口通道（导入诊断/降级 note 走 mGlobalSignals，裸测试无 UI 接收者）
    auto* gs = MxFunctions::mGlobalSignals::getInstance();
    QObject::connect(gs,
        static_cast<void (MxFunctions::mGlobalSignals::*)(int, const QString&, bool, bool)>(
            &MxFunctions::mGlobalSignals::outputMessageSig),
        [](int type, const QString& msg) {
            ++g_outputMessages;
            std::printf("[msg type=%d] %s\n", type, msg.toLocal8Bit().constData());
        });

    if (int rc = runSyntheticE2E())
        return rc;
    std::printf("native_import: synthetic e2e OK\n");
    if (int rc = runSampleSmoke())
        return rc;
    std::printf("native_import: all checks passed\n");
    return 0;
}
