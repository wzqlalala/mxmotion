#include "mMotionFlexMxExport.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionFlexBridge.h"

#include <QByteArray>
#include <QFile>
#include <QVector>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <vector>

namespace mMotionFlexMxExport {

namespace {

inline void appendIntList(QByteArray& buf, const std::vector<int>& vals, int perLine)
{
    char tmp[32];
    for (size_t i = 0; i < vals.size(); ++i) {
        const int len = std::snprintf(tmp, sizeof(tmp), "%d", vals[i]);
        if (len > 0)
            buf.append(tmp, len);
        if (i + 1 < vals.size()) {
            buf.append(',');
            if ((i + 1) % static_cast<size_t>(perLine) == 0)
                buf.append("\r\n", 2);
            else
                buf.append(' ');
        }
    }
    buf.append("\r\n", 2);
}

// MxSim 的 D3T4 要求正雅可比。按实际写出的七位小数快速数值舍入检查，避免逐节点 QString 构造开销。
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
            nodes[i][axis] = std::round(value * 1.0e7) * 1.0e-7;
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
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = QString::fromUtf8("无法写入文件：%1").arg(mxPath);
        return false;
    }

    const bool useGlobalIds = (int)in.nodeGlobalIds.size() == nNodes;
    auto nodeId = [&](int localIdx) -> int {
        return useGlobalIds ? in.nodeGlobalIds[localIdx] : (localIdx + 1);
    };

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

    // 预分配连续字节缓冲高速格式化写出，避免 QTextStream + std::map 红黑树逐行分配
    QByteArray outBuf;
    outBuf.reserve(static_cast<int>(nNodes * 52 + nTets * 36 + 4096));
    char lineBuf[256];

    outBuf.append("*implicit_analysis\r\n"
                  "*subcase, name = \"cms\"\r\n"
                  "*analysis, type = generic\r\n"
                  "*cms\r\n"
                  "\"cms\"\r\n\r\n"
                  "*globaloutput, type = mnf\r\n"
                  "disp\r\n\r\n");

    {
        struct NodeRow {
            int id;
            double x, y, z;
            bool operator<(const NodeRow& o) const { return id < o.id; }
        };
        std::vector<NodeRow> rows;
        rows.reserve(static_cast<size_t>(nNodes) + masters.size());
        for (int i = 0; i < nNodes; ++i)
            rows.push_back({ nodeId(i), in.nodeCoords[3 * i], in.nodeCoords[3 * i + 1], in.nodeCoords[3 * i + 2] });
        for (const auto& m : masters)
            rows.push_back({ m.id, m.x, m.y, m.z });
        std::sort(rows.begin(), rows.end());

        outBuf.append("*node\r\n", 7);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (i + 1 < rows.size() && rows[i].id == rows[i + 1].id)
                continue;
            const int n = std::snprintf(lineBuf, sizeof(lineBuf), "%d, %.7f, %.7f, %.7f\r\n",
                                        rows[i].id, rows[i].x, rows[i].y, rows[i].z);
            if (n > 0)
                outBuf.append(lineBuf, n);
        }
        outBuf.append("\r\n", 2);
    }

    outBuf.append("*element, type = D3T4, part = \"part1\", section = \"Property1\"\r\n");
    for (int t = 0; t < nTets; ++t) {
        const int n = std::snprintf(lineBuf, sizeof(lineBuf), "%d, %d, %d, %d, %d\r\n",
                                    t + 1,
                                    nodeId(exportTets[t][0]),
                                    nodeId(exportTets[t][1]),
                                    nodeId(exportTets[t][2]),
                                    nodeId(exportTets[t][3]));
        if (n > 0)
            outBuf.append(lineBuf, n);
    }
    outBuf.append("\r\n", 2);

    for (size_t g = 0; g < masters.size(); ++g) {
        const MasterRec& m = masters[g];
        const int nHdr = std::snprintf(lineBuf, sizeof(lineBuf),
                                       "*connector_part, name = \"rbe2\"\r\n"
                                       "*connector, type = rigid, n = %d\r\n"
                                       "*masternodes\r\n%d\r\n"
                                       "*slavenodes\r\n",
                                       500000 + static_cast<int>(g), m.id);
        if (nHdr > 0)
            outBuf.append(lineBuf, nHdr);
        std::vector<int> slaves;
        slaves.reserve(m.slaves.size());
        for (int local : m.slaves)
            slaves.push_back(nodeId(local));
        std::sort(slaves.begin(), slaves.end());
        appendIntList(outBuf, slaves, 8);
        outBuf.append("*slavedofs\r\n1, 2, 3, 4, 5, 6\r\n\r\n");
    }

    {
        const int nMat = std::snprintf(lineBuf, sizeof(lineBuf),
                                       "*material, type = isolinearelastic, name = \"Material1\"\r\n"
                                       "%.8f, %.8f\r\n"
                                       "*density\r\n%.8e\r\n\r\n"
                                       "*section, type = structural, name = \"Property1\", mat = \"Material1\"\r\n"
                                       "*solidsection\r\n\r\n"
                                       "*constraint, type = ASET, name = \"CONSTRAINTS_UID_1\", set = \"set1\"\r\n"
                                       "1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n\r\n",
                                       in.E, in.nu, in.rho);
        if (nMat > 0)
            outBuf.append(lineBuf, nMat);
    }

    const int order = in.modeCount > 0 ? in.modeCount : 6;
    outBuf.append("*CMSMethod, method = CB, name = \"cms\"\r\n");
    if (in.freqCutoff > 0) {
        const int nFc = std::snprintf(lineBuf, sizeof(lineBuf), "%.15g", in.freqCutoff);
        if (nFc > 0)
            outBuf.append(lineBuf, nFc);
    }
    {
        const int nOrd = std::snprintf(lineBuf, sizeof(lineBuf), ", %d\r\n\r\n*set, type = node, name = \"set1\"\r\n", order);
        if (nOrd > 0)
            outBuf.append(lineBuf, nOrd);
    }
    for (const auto& m : masters) {
        const int nM = std::snprintf(lineBuf, sizeof(lineBuf), "%d\r\n", m.id);
        if (nM > 0)
            outBuf.append(lineBuf, nM);
    }
    outBuf.append("\r\n*end*\r\n");

    if (file.write(outBuf) != outBuf.size() || !file.flush()) {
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
