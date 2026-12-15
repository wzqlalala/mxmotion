#include "NativeMnfPreview.h"

#include "motion/core/Frame.h"
#include "motion/utils/Parsermnf.h"

#include <QDataStream>
#include <QFile>

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

namespace MotionOcc {

void orientSurfaceTrianglesOutward(const std::vector<double>& referenceNodes,
                                   std::vector<int>& surfaceTriangles)
{
    const int nNodes = static_cast<int>(referenceNodes.size() / 3);
    const int nTris = static_cast<int>(surfaceTriangles.size() / 3);
    if (nNodes < 3 || nTris < 1)
        return;

    struct TriFace {
        int v[3];
    };
    std::vector<TriFace> faces;
    faces.reserve(static_cast<std::size_t>(nTris));
    for (int t = 0; t < nTris; ++t) {
        const int a = surfaceTriangles[3 * t];
        const int b = surfaceTriangles[3 * t + 1];
        const int c = surfaceTriangles[3 * t + 2];
        if (a < 0 || b < 0 || c < 0 || a >= nNodes || b >= nNodes || c >= nNodes)
            continue;
        if (a == b || b == c || a == c)
            continue;
        faces.push_back({{a, b, c}});
    }
    if (faces.empty())
        return;

    // 1) 基于半边邻接的流形绕序一致性传播：共享同一无向边 (u, v) 的两个相邻三角片，
    //    必须以相反有向边 (u->v 与 v->u) 遍历该公共边，保证同连通片法向全部朝向同一侧。
    struct EdgeRef {
        int triIdx;
        int dir; // +1: min->max, -1: max->min
    };
    std::map<std::pair<int, int>, std::vector<EdgeRef>> edgeMap;
    for (int ti = 0; ti < static_cast<int>(faces.size()); ++ti) {
        const auto& f = faces[static_cast<std::size_t>(ti)];
        for (int e = 0; e < 3; ++e) {
            const int u = f.v[e];
            const int v = f.v[(e + 1) % 3];
            const std::pair<int, int> key = (u < v) ? std::make_pair(u, v) : std::make_pair(v, u);
            const int dir = (u < v) ? 1 : -1;
            edgeMap[key].push_back({ti, dir});
        }
    }

    std::vector<std::vector<std::pair<int, bool>>> adj(faces.size()); // (neighborTri, sameInputOrientation)
    for (const auto& kv : edgeMap) {
        const auto& refs = kv.second;
        if (refs.size() != 2)
            continue; // 非流形边跳过跨片传播，避免内部隔板误翻外表面
        const bool needFlipRelative = (refs[0].dir == refs[1].dir);
        adj[static_cast<std::size_t>(refs[0].triIdx)].push_back({refs[1].triIdx, needFlipRelative});
        adj[static_cast<std::size_t>(refs[1].triIdx)].push_back({refs[0].triIdx, needFlipRelative});
    }

    auto posOf = [&](int idx) -> Eigen::Vector3d {
        return Eigen::Vector3d(referenceNodes[3 * static_cast<std::size_t>(idx)],
                               referenceNodes[3 * static_cast<std::size_t>(idx) + 1],
                               referenceNodes[3 * static_cast<std::size_t>(idx) + 2]);
    };

    Eigen::Vector3d globalCentroid = Eigen::Vector3d::Zero();
    for (int i = 0; i < nNodes; ++i)
        globalCentroid += posOf(i);
    globalCentroid /= static_cast<double>(nNodes);

    std::vector<int> state(faces.size(), -1); // -1: unvisited, 0: keep, 1: flip
    for (int seed = 0; seed < static_cast<int>(faces.size()); ++seed) {
        if (state[static_cast<std::size_t>(seed)] != -1)
            continue;
        std::vector<int> comp;
        std::queue<int> q;
        state[static_cast<std::size_t>(seed)] = 0;
        q.push(seed);
        while (!q.empty()) {
            const int cur = q.front();
            q.pop();
            comp.push_back(cur);
            const int curFlip = state[static_cast<std::size_t>(cur)];
            for (const auto& nb : adj[static_cast<std::size_t>(cur)]) {
                const int wanted = nb.second ? (1 - curFlip) : curFlip;
                if (state[static_cast<std::size_t>(nb.first)] == -1) {
                    state[static_cast<std::size_t>(nb.first)] = wanted;
                    q.push(nb.first);
                }
            }
        }

        // 先应用连通片内部一致绕序
        Eigen::Vector3d compCentroid = Eigen::Vector3d::Zero();
        for (int ti : comp) {
            auto& f = faces[static_cast<std::size_t>(ti)];
            if (state[static_cast<std::size_t>(ti)] == 1)
                std::swap(f.v[1], f.v[2]);
            compCentroid += (posOf(f.v[0]) + posOf(f.v[1]) + posOf(f.v[2])) / 3.0;
        }
        compCentroid /= static_cast<double>(comp.size());

        // 2) 散度定理有向体积判据：闭合外表面满足 sum((a-c) . ((b-c) x (d-c))) = 6*V > 0 恒为外法向
        double signedVol6 = 0.0;
        double radialFlux = 0.0;
        for (int ti : comp) {
            const auto& f = faces[static_cast<std::size_t>(ti)];
            const Eigen::Vector3d pa = posOf(f.v[0]) - compCentroid;
            const Eigen::Vector3d pb = posOf(f.v[1]) - compCentroid;
            const Eigen::Vector3d pc = posOf(f.v[2]) - compCentroid;
            const Eigen::Vector3d crossVec = (pb - pa).cross(pc - pa);
            signedVol6 += pa.dot(pb.cross(pc));
            const Eigen::Vector3d fc = (posOf(f.v[0]) + posOf(f.v[1]) + posOf(f.v[2])) / 3.0;
            radialFlux += crossVec.dot(fc - globalCentroid);
        }

        const bool inward = (std::abs(signedVol6) > 1e-9) ? (signedVol6 < 0.0) : (radialFlux < 0.0);
        if (inward) {
            for (int ti : comp) {
                auto& f = faces[static_cast<std::size_t>(ti)];
                std::swap(f.v[1], f.v[2]);
            }
        }
    }

    surfaceTriangles.clear();
    surfaceTriangles.reserve(faces.size() * 3);
    for (const auto& f : faces) {
        surfaceTriangles.push_back(f.v[0]);
        surfaceTriangles.push_back(f.v[1]);
        surfaceTriangles.push_back(f.v[2]);
    }
}

RigidFlexResult makeMnfModePreview(const motion::utils::MnfData& data)
{
    const auto& nodes = data.matrices.at("SELNOD").data;
    const auto& modes = data.matrices.at("SELMOD").data;
    const auto& translation = data.matrices.at("T_MODE").data;
    const double lengthToMm = data.units.si_length * 1000.0;

    RigidFlexResult result;
    result.flexId = -1;
    result.bodyId = -1;
    result.modeCount = static_cast<int>(modes.rows());
    result.surfaceTriangles = data.surface_triangles;
    auto& basis = result.modalBasis;
    basis.requestedCount = data.total_modes - data.rigid_modes;
    basis.kind = QStringLiteral("MNF");
    result.referenceNodes.reserve(static_cast<std::size_t>(nodes.rows()) * 3);
    basis.shapes.reserve(static_cast<std::size_t>(translation.size()));
    std::vector<int> interfaceRows;
    for (Eigen::Index node = 0; node < nodes.rows(); ++node) {
        result.sourceNodeIds.push_back(static_cast<int>(nodes(node, 0)));
        if (nodes(node, 4) != 0.0)
            interfaceRows.push_back(static_cast<int>(node));
        for (Eigen::Index component = 0; component < 3; ++component) {
            result.referenceNodes.push_back(nodes(node, component + 1) * lengthToMm);
            for (Eigen::Index mode = 0; mode < modes.rows(); ++mode)
                basis.shapes.push_back(translation(component, node * modes.rows() + mode) * lengthToMm);
        }
    }
    if (!interfaceRows.empty())
        basis.attachmentGroups.push_back(std::move(interfaceRows));
    if (!result.surfaceTriangles.empty())
        orientSurfaceTrianglesOutward(result.referenceNodes, result.surfaceTriangles);
    for (Eigen::Index mode = 0; mode < modes.rows(); ++mode) {
        basis.sourceModeIds.push_back(static_cast<int>(modes(mode, 0)));
        double freqHz = modes(mode, 1) / data.units.si_time;
        if (freqHz < 0.0 && freqHz > -1e-3)
            freqHz = 0.0;
        basis.frequenciesHz.push_back(freqHz);
    }
    if (data.rigid_modes > 0)
        basis.diagnostics.append(QStringLiteral("文件中的 %1 阶近零刚体模态已从预览中筛除。").arg(data.rigid_modes));

    QString error;
    if (!validateFlexModes(result, error))
        throw std::runtime_error(error.toUtf8().constData());
    return result;
}

bool readMnfModePreview(const QString& path, RigidFlexResult& result, QString& error)
{
    // 1) 优先支持 MxSim 原生自包含模态中性归档 ("MXMN" 头 + qCompress 数据流)
    {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly))
        {
            const QByteArray magic = f.read(4);
            if (magic == QByteArrayLiteral("MXMN"))
            {
                const QByteArray raw = qUncompress(f.readAll());
                if (raw.isEmpty())
                {
                    error = QStringLiteral("模态中性归档解压失败：%1").arg(path);
                    return false;
                }
                QDataStream in(raw);
                in.setVersion(QDataStream::Qt_5_15);
                qint32 ver = 0;
                in >> ver;
                if (ver >= 1)
                {
                    RigidFlexResult r;
                    r.modalBasis.kind = QStringLiteral("MNF");
                    QVector<double> refNodes, freqs, shapes;
                    QVector<int> surfTris, tets, srcNodeIds;
                    qint32 modeCnt = 0, resCnt = 0;
                    double dens = 7.85e-6;
                    in >> refNodes >> surfTris >> tets >> srcNodeIds >> freqs >> shapes >> modeCnt >> resCnt >> dens;
                    r.referenceNodes.assign(refNodes.cbegin(), refNodes.cend());
                    r.surfaceTriangles.assign(surfTris.cbegin(), surfTris.cend());
                    r.tetrahedra.assign(tets.cbegin(), tets.cend());
                    r.sourceNodeIds.assign(srcNodeIds.cbegin(), srcNodeIds.cend());
                    r.modalBasis.frequenciesHz.assign(freqs.cbegin(), freqs.cend());
                    r.modalBasis.shapes.assign(shapes.cbegin(), shapes.cend());
                    r.modeCount = modeCnt;
                    r.modalBasis.requestedCount = modeCnt;
                    r.modalBasis.residualModeCount = resCnt;
                    r.densityKgMm3 = dens;
                    orientSurfaceTrianglesOutward(r.referenceNodes, r.surfaceTriangles);
                    result = std::move(r);
                    error.clear();
                    return true;
                }
            }
        }
    }

    // 2) 标准二进制 MNF 解析器
    try {
        motion::utils::MnfParseOptions options;
        options.include_all_nodes = true;
        options.include_surface_topology = true;
        options.include_quadratic_invariants = false;
        result = makeMnfModePreview(motion::utils::MotionParserMnf().Parse(path.toUtf8().toStdString(), options));
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        error = QString::fromUtf8(exception.what());
        return false;
    }
}

MnfInterfaceMatch matchMnfInterfaceNodes(const RigidFlexResult& preview,
    const std::array<double, 3>& referenceTranslationMm,
    const std::array<double, 3>& referenceEuler321Deg,
    const std::array<double, 3>& jointOriginMm)
{
    const auto finite = [](const auto& xyz) {
        return std::all_of(xyz.begin(), xyz.end(), [](double value) { return std::isfinite(value); });
    };
    if (!finite(referenceTranslationMm) || !finite(referenceEuler321Deg) || !finite(jointOriginMm))
        throw std::invalid_argument("MNF 匹配的参考位姿或运动副位置包含无效数值。");
    if (preview.referenceNodes.size() % 3 != 0 ||
        preview.referenceNodes.size() / 3 != preview.sourceNodeIds.size())
        throw std::invalid_argument("MNF 匹配所需的节点坐标与编号数量不一致。");

    // Same intrinsic yaw-pitch-roll composition as NativeMotionSolver.
    constexpr double degreesToRadians = 3.14159265358979323846 / 180.0;
    const auto rotation = motion::Q_from_AngZ(referenceEuler321Deg[2] * degreesToRadians) *
        motion::Q_from_AngY(referenceEuler321Deg[1] * degreesToRadians) *
        motion::Q_from_AngX(referenceEuler321Deg[0] * degreesToRadians);
    const motion::MotionFrame<> referencePose(motion::MotionVector<>(
        referenceTranslationMm[0], referenceTranslationMm[1], referenceTranslationMm[2]), rotation);
    const auto distance = [](const std::array<double, 3>& first, const std::array<double, 3>& second) {
        return std::hypot(first[0] - second[0], first[1] - second[1], first[2] - second[2]);
    };

    MnfInterfaceMatch result;
    std::set<int> rows;
    for (const auto& group : preview.modalBasis.attachmentGroups)
        rows.insert(group.begin(), group.end());

    const auto appendCandidateRows = [&](const std::set<int>& candidateRows, std::set<int>& seenNodeIds) {
        for (int row : candidateRows) {
            if (row < 0 || static_cast<std::size_t>(row) >= preview.sourceNodeIds.size())
                throw std::invalid_argument("MNF 接口节点索引越界。");
            const int nodeId = preview.sourceNodeIds[row];
            if (nodeId < 0 || !seenNodeIds.insert(nodeId).second)
                continue;
            const auto* local = preview.referenceNodes.data() + 3 * static_cast<std::size_t>(row);
            const auto position = referencePose.TransformPointLocalToParent(motion::MotionVector<>(local[0], local[1], local[2]));
            const std::array<double, 3> worldMm{position.x(), position.y(), position.z()};
            const double distanceMm = distance(worldMm, jointOriginMm);
            if (!finite(worldMm) || !std::isfinite(distanceMm))
                throw std::invalid_argument("MNF 接口节点坐标无法转换到 CAD 世界坐标系。");
            result.candidates.push_back({nodeId, worldMm, distanceMm});
        }
    };

    std::set<int> nodeIds;
    result.candidates.reserve(rows.empty() ? preview.sourceNodeIds.size() : rows.size() + 32);
    if (!rows.empty())
        appendCandidateRows(rows, nodeIds);

    double bestFlaggedDist = std::numeric_limits<double>::infinity();
    for (const auto& c : result.candidates)
        bestFlaggedDist = std::min(bestFlaggedDist, c.distanceMm);

    // 若外部 MNF 未标记显式接口节点 (SELNOD 第5列全0)，或当前连接点距显式接口节点较远 (> 2 mm)，
    // 自动纳入距离最近的常规网格节点候选，降低无 RBE2/ASET 标记或补充连接点的门槛
    if (rows.empty() || bestFlaggedDist > 2.0) {
        struct RowDist { int row; double dist; };
        std::vector<RowDist> meshNear;
        meshNear.reserve(preview.sourceNodeIds.size());
        for (std::size_t row = 0; row < preview.sourceNodeIds.size(); ++row) {
            if (rows.count(static_cast<int>(row)))
                continue;
            const auto* local = preview.referenceNodes.data() + 3 * row;
            const auto pos = referencePose.TransformPointLocalToParent(motion::MotionVector<>(local[0], local[1], local[2]));
            const double d = distance({pos.x(), pos.y(), pos.z()}, jointOriginMm);
            if (std::isfinite(d))
                meshNear.push_back({static_cast<int>(row), d});
        }
        const std::size_t keepCount = std::min<std::size_t>(meshNear.size(), 64);
        if (keepCount > 0) {
            std::partial_sort(meshNear.begin(), meshNear.begin() + static_cast<std::ptrdiff_t>(keepCount), meshNear.end(),
                              [](const RowDist& a, const RowDist& b) { return a.dist < b.dist; });
            std::set<int> extraRows;
            for (std::size_t i = 0; i < keepCount; ++i)
                extraRows.insert(meshNear[i].row);
            appendCandidateRows(extraRows, nodeIds);
        }
    }
    if (result.candidates.empty()) return result;

    std::sort(result.candidates.begin(), result.candidates.end(), [](const auto& first, const auto& second) {
        if (first.distanceMm != second.distanceMm) return first.distanceMm < second.distanceMm;
        return first.nodeId < second.nodeId;
    });
    const auto& nearest = result.candidates.front();
    result.toleranceMm = 0.05; // Used when the file exports only one interface node.
    if (result.candidates.size() > 1) {
        const auto& next = result.candidates[1];
        result.gapMm = next.distanceMm - nearest.distanceMm;
        // Require a close local match while keeping a bounded absolute tolerance.
        result.toleranceMm = std::clamp(0.05 * distance(nearest.worldMm, next.worldMm), 1e-5, 0.5);
        const double tieToleranceMm = std::max(1e-6, 0.1 * result.toleranceMm);
        if (*result.gapMm <= tieToleranceMm) {
            result.confidence = MnfMatchConfidence::Ambiguous;
            return result;
        }
    }
    result.confidence = nearest.distanceMm <= result.toleranceMm
        ? MnfMatchConfidence::Confident : MnfMatchConfidence::Review;
    return result;
}

} // namespace MotionOcc
