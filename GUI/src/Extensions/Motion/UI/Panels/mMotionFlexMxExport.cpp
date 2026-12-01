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
    const size_t nJointPos = in.autoAttachPositions.size() / 3;
    std::vector<bool> jointClaimed(nJointPos, false);

    for (size_t gi = 0; gi < in.attachGroups.size(); ++gi) {
        const auto& rawGroup = in.attachGroups[gi];
        std::vector<int> group;
        group.reserve(rawGroup.size());
        for (int local : rawGroup) {
            if (local >= 0 && local < nNodes && !claimedSlaves.count(local)) {
                group.push_back(local);
                claimedSlaves.insert(local);
            }
        }
        if (group.empty()) {
            for (int local : rawGroup)
                if (local >= 0 && local < nNodes)
                    group.push_back(local);
        }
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
        if (in.attachGroups.size() == nJointPos && gi < nJointPos && !jointClaimed[gi]) {
            // 由运动副作用点顺序一一生成的附着组：主节点精确对齐原运动副铰点（含大内径筒孔与偏置耳座）
            jointClaimed[gi] = true;
            m.x = in.autoAttachPositions[3 * gi];
            m.y = in.autoAttachPositions[3 * gi + 1];
            m.z = in.autoAttachPositions[3 * gi + 2];
        } else {
            double bestJointD2 = std::max(16.0 * maxSpan2, 500.0 * 500.0);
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

    // 多部件运动体自动装配焊接：同一运动体包含多个独立几何部件（如推杆直动杆 + 滚子安装座 + 滚子销轴）时，
    // 各部件独立剖分的四面体子网格之间不共节点；若直接做 CB 缩减会产生 6*(K-1) 阶零频率相对刚体模态导致动力学奇异发散。
    // 此处在子网格贴合界面自动建立内部刚性连接器（不写入 ASET 外部接口集），将多部件组装为单一连续承力整体。
    std::vector<MasterRec> weldMasters;
    {
        std::vector<int> ufParent(static_cast<size_t>(nNodes), -1);
        auto ufFind = [&](int x) {
            while (ufParent[static_cast<size_t>(x)] != x) {
                ufParent[static_cast<size_t>(x)] = ufParent[static_cast<size_t>(ufParent[static_cast<size_t>(x)])];
                x = ufParent[static_cast<size_t>(x)];
            }
            return x;
        };
        for (const auto& tet : exportTets) {
            for (int v : tet) {
                if (ufParent[static_cast<size_t>(v)] < 0)
                    ufParent[static_cast<size_t>(v)] = v;
            }
            const int r0 = ufFind(tet[0]);
            for (int k = 1; k < 4; ++k) {
                const int rk = ufFind(tet[k]);
                if (rk != r0)
                    ufParent[static_cast<size_t>(rk)] = r0;
            }
        }

        std::vector<int> rootMap(static_cast<size_t>(nNodes), -1);
        std::vector<int> nodeComp(static_cast<size_t>(nNodes), -1);
        int nComp = 0;
        for (int i = 0; i < nNodes; ++i) {
            if (ufParent[static_cast<size_t>(i)] < 0)
                continue;
            const int r = ufFind(i);
            if (rootMap[static_cast<size_t>(r)] < 0)
                rootMap[static_cast<size_t>(r)] = nComp++;
            nodeComp[static_cast<size_t>(i)] = rootMap[static_cast<size_t>(r)];
        }

        if (nComp > 1) {
            double edgeSum = 0.0;
            int edgeCnt = 0;
            const size_t sampleTets = std::min<size_t>(exportTets.size(), 400);
            for (size_t ti = 0; ti < sampleTets; ++ti) {
                const int a = exportTets[ti][0];
                for (int k = 1; k < 4; ++k) {
                    const int b = exportTets[ti][k];
                    const double dx = in.nodeCoords[3 * a] - in.nodeCoords[3 * b];
                    const double dy = in.nodeCoords[3 * a + 1] - in.nodeCoords[3 * b + 1];
                    const double dz = in.nodeCoords[3 * a + 2] - in.nodeCoords[3 * b + 2];
                    edgeSum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    ++edgeCnt;
                }
            }
            const double avgEdge = edgeCnt > 0 ? (edgeSum / edgeCnt) : 5.0;

            std::vector<std::array<int, 3>> faces;
            faces.reserve(exportTets.size() * 4);
            for (const auto& tet : exportTets) {
                std::array<int, 3> f0{tet[0], tet[1], tet[2]};
                std::array<int, 3> f1{tet[0], tet[1], tet[3]};
                std::array<int, 3> f2{tet[0], tet[2], tet[3]};
                std::array<int, 3> f3{tet[1], tet[2], tet[3]};
                std::sort(f0.begin(), f0.end());
                std::sort(f1.begin(), f1.end());
                std::sort(f2.begin(), f2.end());
                std::sort(f3.begin(), f3.end());
                faces.push_back(f0);
                faces.push_back(f1);
                faces.push_back(f2);
                faces.push_back(f3);
            }
            std::sort(faces.begin(), faces.end());

            std::vector<uint8_t> isBoundary(static_cast<size_t>(nNodes), 0);
            for (size_t fi = 0; fi < faces.size(); ) {
                size_t fj = fi + 1;
                while (fj < faces.size() && faces[fj] == faces[fi])
                    ++fj;
                if (fj - fi == 1) {
                    for (int v : faces[fi])
                        isBoundary[static_cast<size_t>(v)] = 1;
                }
                fi = fj;
            }

            std::vector<std::vector<int>> compSurf(static_cast<size_t>(nComp));
            std::vector<std::vector<int>> compAll(static_cast<size_t>(nComp));
            for (int i = 0; i < nNodes; ++i) {
                const int c = nodeComp[static_cast<size_t>(i)];
                if (c < 0)
                    continue;
                compAll[static_cast<size_t>(c)].push_back(i);
                if (isBoundary[static_cast<size_t>(i)])
                    compSurf[static_cast<size_t>(c)].push_back(i);
            }
            for (int c = 0; c < nComp; ++c) {
                if (compSurf[static_cast<size_t>(c)].empty())
                    compSurf[static_cast<size_t>(c)] = compAll[static_cast<size_t>(c)];
            }

            auto dist2Between = [&](int u, int v) {
                const double dx = in.nodeCoords[3 * u] - in.nodeCoords[3 * v];
                const double dy = in.nodeCoords[3 * u + 1] - in.nodeCoords[3 * v + 1];
                const double dz = in.nodeCoords[3 * u + 2] - in.nodeCoords[3 * v + 2];
                return dx * dx + dy * dy + dz * dz;
            };

            struct CompPair {
                int a = 0;
                int b = 0;
                double minDist = 0.0;
                bool operator<(const CompPair& o) const { return minDist < o.minDist; }
            };
            std::vector<CompPair> pairs;
            for (int a = 0; a < nComp; ++a) {
                for (int b = a + 1; b < nComp; ++b) {
                    double bestD2 = std::numeric_limits<double>::infinity();
                    for (int u : compSurf[static_cast<size_t>(a)]) {
                        for (int v : compSurf[static_cast<size_t>(b)]) {
                            const double d2 = dist2Between(u, v);
                            if (d2 < bestD2)
                                bestD2 = d2;
                        }
                    }
                    if (std::isfinite(bestD2))
                        pairs.push_back({a, b, std::sqrt(bestD2)});
                }
            }
            std::sort(pairs.begin(), pairs.end());

            std::vector<int> compUf(static_cast<size_t>(nComp));
            for (int c = 0; c < nComp; ++c)
                compUf[static_cast<size_t>(c)] = c;
            auto compFind = [&](int x) {
                while (compUf[static_cast<size_t>(x)] != x) {
                    compUf[static_cast<size_t>(x)] = compUf[static_cast<size_t>(compUf[static_cast<size_t>(x)])];
                    x = compUf[static_cast<size_t>(x)];
                }
                return x;
            };

            const double contactTol = std::max(2.5, 1.5 * avgEdge);
            auto selectPatchTowards = [&](int srcComp, int dstComp, double minGap) {
                std::vector<std::pair<double, int>> scored;
                const auto& srcNodes = compSurf[static_cast<size_t>(srcComp)];
                const auto& dstNodes = compSurf[static_cast<size_t>(dstComp)];
                scored.reserve(srcNodes.size());
                for (int u : srcNodes) {
                    if (claimedSlaves.count(u))
                        continue;
                    double bestD2 = std::numeric_limits<double>::infinity();
                    for (int v : dstNodes) {
                        const double d2 = dist2Between(u, v);
                        if (d2 < bestD2)
                            bestD2 = d2;
                    }
                    scored.push_back({std::sqrt(bestD2), u});
                }
                if (scored.size() < 6) {
                    scored.clear();
                    for (int u : compAll[static_cast<size_t>(srcComp)]) {
                        if (claimedSlaves.count(u))
                            continue;
                        double bestD2 = std::numeric_limits<double>::infinity();
                        for (int v : dstNodes) {
                            const double d2 = dist2Between(u, v);
                            if (d2 < bestD2)
                                bestD2 = d2;
                        }
                        scored.push_back({std::sqrt(bestD2), u});
                    }
                }
                std::sort(scored.begin(), scored.end());
                const double captureMax = minGap + std::max(3.5, 2.0 * avgEdge);
                std::vector<int> chosen;
                for (const auto& item : scored) {
                    if (chosen.size() >= 12)
                        break;
                    if (item.first <= captureMax || chosen.size() < 6)
                        chosen.push_back(item.second);
                }
                return chosen;
            };

            auto findOwningExternalMaster = [&](int compIdx) -> int {
                for (size_t mi = 0; mi < masters.size(); ++mi) {
                    for (int s : masters[mi].slaves) {
                        if (s >= 0 && s < nNodes && nodeComp[static_cast<size_t>(s)] == compIdx)
                            return static_cast<int>(mi);
                    }
                }
                return -1;
            };

            for (const auto& pr : pairs) {
                const int ra = compFind(pr.a);
                const int rb = compFind(pr.b);
                if (pr.minDist > contactTol && ra == rb)
                    continue;

                std::vector<int> sideA = selectPatchTowards(pr.a, pr.b, pr.minDist);
                std::vector<int> sideB = selectPatchTowards(pr.b, pr.a, pr.minDist);
                if (sideA.size() < 4 && !sideB.empty()) {
                    const int extIdx = findOwningExternalMaster(pr.a);
                    if (extIdx >= 0) {
                        for (int v : sideB) {
                            masters[static_cast<size_t>(extIdx)].slaves.push_back(v);
                            claimedSlaves.insert(v);
                        }
                        std::sort(masters[static_cast<size_t>(extIdx)].slaves.begin(),
                                  masters[static_cast<size_t>(extIdx)].slaves.end());
                        compUf[static_cast<size_t>(rb)] = ra;
                    }
                    continue;
                }
                if (sideB.size() < 4 && !sideA.empty()) {
                    const int extIdx = findOwningExternalMaster(pr.b);
                    if (extIdx >= 0) {
                        for (int u : sideA) {
                            masters[static_cast<size_t>(extIdx)].slaves.push_back(u);
                            claimedSlaves.insert(u);
                        }
                        std::sort(masters[static_cast<size_t>(extIdx)].slaves.begin(),
                                  masters[static_cast<size_t>(extIdx)].slaves.end());
                        compUf[static_cast<size_t>(rb)] = ra;
                    }
                    continue;
                }
                if (sideA.empty() || sideB.empty())
                    continue;

                MasterRec w;
                w.id = nextMaster++;
                w.slaves.reserve(sideA.size() + sideB.size());
                for (int u : sideA) {
                    w.slaves.push_back(u);
                    claimedSlaves.insert(u);
                }
                for (int v : sideB) {
                    w.slaves.push_back(v);
                    claimedSlaves.insert(v);
                }
                std::sort(w.slaves.begin(), w.slaves.end());
                for (int idx : w.slaves) {
                    w.x += in.nodeCoords[3 * idx];
                    w.y += in.nodeCoords[3 * idx + 1];
                    w.z += in.nodeCoords[3 * idx + 2];
                }
                const double invW = 1.0 / static_cast<double>(w.slaves.size());
                w.x *= invW;
                w.y *= invW;
                w.z *= invW;
                weldMasters.push_back(std::move(w));
                compUf[static_cast<size_t>(rb)] = ra;
            }
        }
    }

    // 预分配连续字节缓冲高速格式化写出，避免 QTextStream + std::map 红黑树逐行分配
    QByteArray outBuf;
    outBuf.reserve(static_cast<int>(nNodes * 52 + nTets * 36 + 4096));
    char lineBuf[1024];
    auto appendFormatted = [&](const char* fmt, auto... args) {
        const int n = std::snprintf(lineBuf, sizeof(lineBuf), fmt, args...);
        if (n > 0)
            outBuf.append(lineBuf, std::min<int>(n, static_cast<int>(sizeof(lineBuf)) - 1));
    };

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
        rows.reserve(static_cast<size_t>(nNodes) + masters.size() + weldMasters.size());
        for (int i = 0; i < nNodes; ++i)
            rows.push_back({ nodeId(i), in.nodeCoords[3 * i], in.nodeCoords[3 * i + 1], in.nodeCoords[3 * i + 2] });
        for (const auto& m : masters)
            rows.push_back({ m.id, m.x, m.y, m.z });
        for (const auto& w : weldMasters)
            rows.push_back({ w.id, w.x, w.y, w.z });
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
    for (size_t g = 0; g < weldMasters.size(); ++g) {
        const MasterRec& w = weldMasters[g];
        const int nHdr = std::snprintf(lineBuf, sizeof(lineBuf),
                                       "*connector_part, name = \"rbe2\"\r\n"
                                       "*connector, type = rigid, n = %d\r\n"
                                       "*masternodes\r\n%d\r\n"
                                       "*slavenodes\r\n",
                                       510000 + static_cast<int>(g), w.id);
        if (nHdr > 0)
            outBuf.append(lineBuf, nHdr);
        std::vector<int> slaves;
        slaves.reserve(w.slaves.size());
        for (int local : w.slaves)
            slaves.push_back(nodeId(local));
        std::sort(slaves.begin(), slaves.end());
        appendIntList(outBuf, slaves, 8);
        outBuf.append("*slavedofs\r\n1, 2, 3, 4, 5, 6\r\n\r\n");
    }

    outBuf.append("*material, type = isolinearelastic, name = \"Material1\"\r\n");
    appendFormatted("%.8f, %.8f\r\n*density\r\n%.8e\r\n\r\n", in.E, in.nu, in.rho);
    outBuf.append("*section, type = structural, name = \"Property1\", mat = \"Material1\"\r\n"
                  "*solidsection\r\n\r\n"
                  "*constraint, type = ASET, name = \"CONSTRAINTS_UID_1\", set = \"set1\"\r\n"
                  "1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n\r\n");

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
