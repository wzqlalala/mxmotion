#include "mMotionFlexMxExport.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionFlexBridge.h"

#include <QFile>
#include <QTextStream>
#include <QVector>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace mMotionFlexMxExport {

namespace {

//样例数字风格：节点 7 位小数、材料 8 位、密度科学计数
QString fmtNode(double v)
{
    return QString::number(v, 'f', 7);
}
QString fmtMat(double v)
{
    return QString::number(v, 'f', 8);
}
QString fmtSci(double v)
{
    return QString::number(v, 'e', 8);   // 7.8900000e-09 同款
}

//逗号列表折行（样例 slavenodes 每行 8 个左右；每行 8 项，缩进对齐）
void writeIntList(QTextStream& out, const std::vector<int>& vals, int perLine)
{
    for (size_t i = 0; i < vals.size(); ++i) {
        out << vals[i];
        if (i + 1 < vals.size()) {
            out << (",");
            if ((i + 1) % perLine == 0)
                out << "\r\n";
            else
                out << " ";
        }
    }
    out << "\r\n";
}

// MxSim 的 D3T4 要求正雅可比。旧工程和重新剖分的网格可能使用相反的节点绕序。
bool orderedTetrahedra(const mMotionFlexBridge::FlexInput& in,
                       std::vector<std::array<int, 4>>& result, QString* err)
{
    std::vector<std::array<double, 3>> nodes(in.nodeCoords.size() / 3);
    for (size_t i = 0; i < nodes.size(); ++i) {
        for (size_t axis = 0; axis < 3; ++axis) {
            const double value = in.nodeCoords[3 * i + axis];
            if (!std::isfinite(value)) {
                if (err) *err = QStringLiteral("节点 %1 的坐标不是有限值。").arg(i + 1);
                return false;
            }
            // 按实际写出的七位小数检查，避免原始坐标不同的点舍入后重合。
            nodes[i][axis] = fmtNode(value).toDouble();
        }
    }

    result.resize(in.tetIds.size() / 4);
    for (size_t i = 0; i < result.size(); ++i) {
        auto& tet = result[i];
        std::copy_n(in.tetIds.begin() + 4 * i, 4, tet.begin());
        for (int node : tet) {
            if (node < 0 || static_cast<size_t>(node) >= nodes.size()) {
                if (err) *err = QStringLiteral("四面体单元 %1 含有越界的节点索引 %2。").arg(i + 1).arg(node);
                return false;
            }
        }
        std::array<std::array<double, 3>, 3> edges;
        double scale = 0;
        for (size_t j = 0; j < 3; ++j) {
            for (size_t axis = 0; axis < 3; ++axis) {
                edges[j][axis] = nodes[tet[j + 1]][axis] - nodes[tet[0]][axis];
                scale = std::max(scale, std::abs(edges[j][axis]));
            }
        }
        if (scale > 0) {
            for (auto& edge : edges)
                for (auto& component : edge)
                    component /= scale;
        }
        const auto& a = edges[0];
        const auto& b = edges[1];
        const auto& c = edges[2];
        const double det = a[0] * (b[1] * c[2] - b[2] * c[1])
                         + a[1] * (b[2] * c[0] - b[0] * c[2])
                         + a[2] * (b[0] * c[1] - b[1] * c[0]);
        if (!std::isfinite(det) || std::abs(det) <= 32 * std::numeric_limits<double>::epsilon()) {
            if (err) *err = QStringLiteral("四面体单元 %1 在导出精度下退化，无法写入 D3T4。").arg(i + 1);
            return false;
        }
        if (det < 0)
            std::swap(tet[1], tet[2]);
    }
    return true;
}

}  // namespace

static bool writeMx(const mMotionFlexBridge::FlexInput& in, const QString& mxPath, QString* err, bool supplementSmallGroups,
                    std::vector<int>* writtenMasterIds = nullptr)
{
    const int nNodes = (int)(in.nodeCoords.size() / 3);
    const int nTets = (int)(in.tetIds.size() / 4);
    if (nNodes < 4 || nTets < 1 || in.nodeCoords.size() % 3 != 0 || in.tetIds.size() % 4 != 0) {
        if (err) *err = QString::fromUtf8("体网格不可用（节点 %1 / 单元 %2）").arg(nNodes).arg(nTets);
        return false;
    }
    if (in.attachGroups.empty()) {
        if (err) *err = QString::fromUtf8("附着组为空：MNF 导出需要显式连接端面节点（master 由组质心自动生成）");
        return false;
    }
    if (!(in.E > 0) || !(in.rho > 0)) {
        if (err) *err = QString::fromUtf8("材料属性无效（E=%1, rho=%2）").arg(in.E).arg(in.rho);
        return false;
    }

    std::vector<std::array<int, 4>> exportTets;
    if (!orderedTetrahedra(in, exportTets, err))
        return false;

    QFile file(mxPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (err) *err = QString::fromUtf8("无法写入文件：%1").arg(mxPath);
        return false;
    }
    QTextStream out(&file);
    out.setCodec("UTF-8");

    //节点 ID 口径：优先模型网格全局 ID（与界面拾取一致）；未提供时回退局部 1..N
    const bool useGlobalIds = (int)in.nodeGlobalIds.size() == nNodes;
    auto nodeId = [&](int localIdx) -> int {
        return useGlobalIds ? in.nodeGlobalIds[localIdx] : (localIdx + 1);
    };

    // ---- 接口 master 先算（每组质心/关联铰点 + id 从全局最大之后顺排）----
    //master 必须写进 *node（求解器校验"主节点不存在"；参考样例的 master 同样来自 fem GRID）
    struct MasterRec { int id; double x = 0, y = 0, z = 0; std::vector<int> slaves; };
    std::vector<MasterRec> masters;
    masters.reserve(in.attachGroups.size());
    int nextMaster = 0;
    for (int i = 0; i < nNodes; ++i)
        nextMaster = std::max(nextMaster, nodeId(i));
    ++nextMaster;
    std::set<int> claimedSlaves;
    for (const auto& rawGroup : in.attachGroups)
        for (int local : rawGroup)
            if (local >= 0 && local < nNodes)
                claimedSlaves.insert(local);

    const size_t nJointPos = in.autoAttachPositions.size() / 3;
    std::vector<bool> jointClaimed(nJointPos, false);

    for (const auto& rawGroup : in.attachGroups) {
        std::vector<int> group;
        group.reserve(rawGroup.size());
        for (int local : rawGroup)
            if (local >= 0 && local < nNodes)
                group.push_back(local);
        if (group.empty())
            continue;
        MasterRec m;
        m.id = nextMaster++;
        double maxSpan2 = 0.0;
        for (int local : group) {
            m.x += in.nodeCoords[3 * local];
            m.y += in.nodeCoords[3 * local + 1];
            m.z += in.nodeCoords[3 * local + 2];
        }
        const double inv = 1.0 / group.size();
        m.x *= inv; m.y *= inv; m.z *= inv;
        for (int local : group) {
            const double dx = in.nodeCoords[3 * local] - m.x;
            const double dy = in.nodeCoords[3 * local + 1] - m.y;
            const double dz = in.nodeCoords[3 * local + 2] - m.z;
            maxSpan2 = std::max(maxSpan2, dx * dx + dy * dy + dz * dz);
        }
        // 若该接口组关联了尚未被占用的运动副铰点，将 RBE2 主节点精确对齐至运动副铰点中心，
        // 避免耳片单侧偏心节点簇将主节点拉离销孔轴线；同时保证每个运动副至多对应唯一主节点
        double bestJointD2 = std::max(4.0 * maxSpan2, 30.0 * 30.0);
        size_t bestJointK = nJointPos;
        for (size_t k = 0; k < nJointPos; ++k) {
            if (jointClaimed[k])
                continue;
            const double dx = in.autoAttachPositions[3 * k] - m.x;
            const double dy = in.autoAttachPositions[3 * k + 1] - m.y;
            const double dz = in.autoAttachPositions[3 * k + 2] - m.z;
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (d2 <= bestJointD2) {
                bestJointD2 = d2;
                bestJointK = k;
            }
        }
        if (bestJointK < nJointPos) {
            jointClaimed[bestJointK] = true;
            m.x = in.autoAttachPositions[3 * bestJointK];
            m.y = in.autoAttachPositions[3 * bestJointK + 1];
            m.z = in.autoAttachPositions[3 * bestJointK + 2];
        }
        // 护栏：D3T4 实体节点仅有 3 个平动自由度，RBE2 约束 6 自由度至少需要 4 个不共面从节点；
        // 粗网格下若组内节点不足 4 个，自动补齐距主节点最近的未占用网格节点，杜绝 CMS 奇异产生 NaN
        if (supplementSmallGroups && group.size() < 4 && nNodes >= 4) {
            std::vector<std::pair<double, int>> cands;
            cands.reserve(nNodes);
            for (int i = 0; i < nNodes; ++i) {
                if (claimedSlaves.count(i))
                    continue;
                const double dx = in.nodeCoords[3 * i] - m.x;
                const double dy = in.nodeCoords[3 * i + 1] - m.y;
                const double dz = in.nodeCoords[3 * i + 2] - m.z;
                cands.push_back({dx * dx + dy * dy + dz * dz, i});
            }
            std::sort(cands.begin(), cands.end());
            const size_t targetCount = std::min<size_t>(6, group.size() + cands.size());
            for (size_t ci = 0; ci < cands.size() && group.size() < targetCount; ++ci) {
                group.push_back(cands[ci].second);
                claimedSlaves.insert(cands[ci].second);
            }
            std::sort(group.begin(), group.end());
        }
        m.slaves = std::move(group);
        masters.push_back(std::move(m));
    }

    // ---- 工况头（与样例逐卡同构）----
    out << "*implicit_analysis\r\n";
    out << "*subcase, name = \"cms\"\r\n";
    out << "*analysis, type = generic\r\n";
    out << "*cms\r\n";
    out << "\"cms\"\r\n\r\n";
    out << "*globaloutput, type = mnf\r\n";
    out << "disp\r\n\r\n";

    // ---- 节点（单卡一次写完，按 id 升序——同 mOMxFile::writeNodeData 的 map 有序口径；
    //      网格节点 + master 虚拟节点合并排序）----
    {
        std::map<int, std::array<double, 3>> table;
        for (int i = 0; i < nNodes; ++i)
            table[nodeId(i)] = { in.nodeCoords[3 * i], in.nodeCoords[3 * i + 1], in.nodeCoords[3 * i + 2] };
        for (const auto& m : masters)
            table[m.id] = { m.x, m.y, m.z };
        out << "*node\r\n";
        for (const auto& kv : table) {
            out << kv.first << ", "
                << fmtNode(kv.second[0]) << ", "
                << fmtNode(kv.second[1]) << ", "
                << fmtNode(kv.second[2]) << "\r\n";
        }
        out << "\r\n";
    }

    // ---- 单元（D3T4 一阶四面体；id 1..T）----
    out << "*element, type = D3T4, part = \"part1\", section = \"Property1\"\r\n";
    for (int t = 0; t < nTets; ++t) {
        out << (t + 1) << ", "
            << nodeId(exportTets[t][0]) << ", "
            << nodeId(exportTets[t][1]) << ", "
            << nodeId(exportTets[t][2]) << ", "
            << nodeId(exportTets[t][3]) << "\r\n";
    }
    out << "\r\n";

    // ---- 接口 RBE2：每组一个 connector ----
    for (size_t g = 0; g < masters.size(); ++g) {
        const MasterRec& m = masters[g];
        out << "*connector_part, name = \"rbe2\"\r\n";
        out << "*connector, type = rigid, n = " << (500000 + (int)g) << "\r\n";
        out << "*masternodes\r\n" << m.id << "\r\n";
        out << "*slavenodes\r\n";
        std::vector<int> slaves;
        slaves.reserve(m.slaves.size());
        for (int local : m.slaves)
            slaves.push_back(nodeId(local));
        std::sort(slaves.begin(), slaves.end());
        writeIntList(out, slaves, 8);
        out << "*slavedofs\r\n";
        writeIntList(out, { 1, 2, 3, 4, 5, 6 }, 6);
        out << "\r\n";
    }

    // ---- 材料/截面 ----
    out << "*material, type = isolinearelastic, name = \"Material1\"\r\n";
    out << fmtMat(in.E) << ", " << fmtMat(in.nu) << "\r\n";
    out << "*density\r\n" << fmtSci(in.rho) << "\r\n\r\n";
    out << "*section, type = structural, name = \"Property1\", mat = \"Material1\"\r\n";
    out << "*solidsection\r\n\r\n";

    // ---- 界面约束：ASET 引 set1（全部 master），DOF 1-6 ----
    out << "*constraint, type = ASET, name = \"CONSTRAINTS_UID_1\", set = \"set1\"\r\n";
    for (int d = 1; d <= 6; ++d)
        out << d << "\r\n";
    out << "\r\n";

    // ---- 缩减方法：CB + 阶数（首字段上截止频率留空，同样例 ", 10"）----
    const int order = in.modeCount > 0 ? in.modeCount : 6;
    out << "*CMSMethod, method = CB, name = \"cms\"\r\n";
    if (in.freqCutoff > 0) out << QString::number(in.freqCutoff, 'g', 15);
    out << ", " << order << "\r\n\r\n";

    //注：不写 *unit 卡——本机 MxSim 3.0.2.0-dev(10-21) 不识别该关键字（M-INPUT-001
    // 直接失败）；求解器内部固定 tonne-N-mm-s 口径，与我们导出的 E(MPa)/ρ(tonne/mm³)
    // 自洽。新版求解器若要求显式单位卡再恢复（参考样例为 *unit + MGG, N, MM, S）。

    // ---- 接口节点集 ----
    out << "*set, type = node, name = \"set1\"\r\n";
    for (const auto& m : masters)
        out << m.id << "\r\n";
    out << "\r\n";

    out << "*end*\r\n";
    out.flush();
    if (out.status() != QTextStream::Ok || !file.flush()) {
        if (err) *err = QStringLiteral("写入结构缩减输入文件失败。");
        return false;
    }
    file.close();
    if (writtenMasterIds) {
        writtenMasterIds->clear();
        for (const auto& master : masters) writtenMasterIds->push_back(master.id);
    }
    return true;
}

bool exportMxForMnf(const mMotionFlexBridge::FlexInput& in, const QString& mxPath, QString* err)
{
    return writeMx(in, mxPath, err, true);
}

bool exportPreparedMxForMnf(const mMotionFlexBridge::FlexInput& in, const QString& mxPath, QString* err,
                            std::vector<int>* writtenMasterIds)
{
    return writeMx(in, mxPath, err, false, writtenMasterIds);
}

}  // namespace mMotionFlexMxExport
