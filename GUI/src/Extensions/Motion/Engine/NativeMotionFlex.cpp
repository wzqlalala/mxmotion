#include "NativeFlexSettings.h"
#include "NativeReducedAutoFlex.h"
#include "NativeMotionRuntime.h"
#include "FemMesh.h"
#include "NativeMnfPreview.h"
#include "NativeMnfSelection.h"

#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/utils/Parsermnf.h"

#include <Eigen/Cholesky>

#include <QJsonArray>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QElapsedTimer>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {

int augmentMnfDataWithResidualVectors(motion::utils::MnfData& data,
                                      const NativeFlexGeometry& flexGeo)
{
    if (flexGeo.nodes.size() < 12 || flexGeo.tetrahedra.size() < 4)
        return 0;
    auto& matrices = data.matrices;
    if (!matrices.count("SELNOD") || !matrices.count("SELMOD") ||
        !matrices.count("T_MODE") || !matrices.count("R_MODE") ||
        !matrices.count("INVAR6") || !matrices.count("GENSTIFF"))
        return 0;

    const std::size_t nTetNodes = flexGeo.nodes.size() / 3;
    const auto& selNod = matrices.at("SELNOD").data;
    const auto& oldSelMod = matrices.at("SELMOD").data;
    const auto& oldTMode = matrices.at("T_MODE").data;
    const auto& oldRMode = matrices.at("R_MODE").data;
    const int nMnfNodes = static_cast<int>(selNod.rows());
    const int m0 = static_cast<int>(oldSelMod.rows());
    if (nMnfNodes <= 0 || m0 <= 0)
        return 0;

    const double massScale = data.units.si_mass > 0.0 ? data.units.si_mass : 1.0;
    const double lengthScale = (1000.0 * data.units.si_length) > 0.0 ? (1000.0 * data.units.si_length) : 1.0;
    const double inertiaScale = massScale * lengthScale * lengthScale;
    const double energyScale = (1000.0 * data.units.si_force * lengthScale) > 0.0
                                   ? (1000.0 * data.units.si_force * lengthScale)
                                   : inertiaScale;

    // 匹配网格节点在 MNF SELNOD 中的行索引（支持全量体节点 MNF 与仅含外表面+主节点的 MNF）
    const auto jsonNodeIds = flexGeo.definition.value("mesh").toObject().value("nodeIds").toArray();
    std::map<int, int> mnfIdToRow;
    for (int r = 0; r < nMnfNodes; ++r)
        mnfIdToRow[static_cast<int>(selNod(r, 0))] = r;

    std::vector<int> tetToMnfRow(nTetNodes, -1);
    int matchedById = 0;
    for (std::size_t i = 0; i < nTetNodes; ++i) {
        const int gid = (static_cast<int>(i) < jsonNodeIds.size()) ? jsonNodeIds[static_cast<int>(i)].toInt() : static_cast<int>(i + 1);
        auto it = mnfIdToRow.find(gid);
        if (it != mnfIdToRow.end()) {
            tetToMnfRow[i] = it->second;
            ++matchedById;
        }
    }
    if (matchedById == 0) {
        const std::size_t lim = std::min(nTetNodes, static_cast<std::size_t>(nMnfNodes));
        for (std::size_t i = 0; i < lim; ++i)
            tetToMnfRow[i] = static_cast<int>(i);
    }

    std::vector<double> existingShapesMm(3 * nTetNodes * static_cast<std::size_t>(m0), 0.0);
    for (std::size_t i = 0; i < nTetNodes; ++i) {
        const int mr = tetToMnfRow[i];
        if (mr < 0 || (mr + 1) * m0 > oldTMode.cols())
            continue;
        for (int d = 0; d < 3; ++d) {
            for (int m = 0; m < m0; ++m) {
                existingShapesMm[(3 * i + static_cast<std::size_t>(d)) * static_cast<std::size_t>(m0) + static_cast<std::size_t>(m)] =
                    oldTMode(d, mr * m0 + m) * lengthScale;
            }
        }
    }

    QStringList dummyDiag;
    const auto groups = resolveFlexAttachmentGroups(flexGeo, dummyDiag);
    std::vector<int> clamped;
    for (const auto& g : groups)
        clamped.insert(clamped.end(), g.begin(), g.end());

    motion::modal::TetraResidualModeOutput resOut;
    if (!motion::modal::ComputeTetraResidualVectorModes(
            flexGeo.nodes, flexGeo.tetrahedra,
            flexGeo.youngModulus, flexGeo.poissonRatio, flexGeo.density,
            clamped, existingShapesMm, m0, resOut, 6))
        return 0;

    const int rAdd = static_cast<int>(resOut.frequencies_hz.size());
    if (rAdd <= 0)
        return 0;
    const int mTotal = m0 + rAdd;

    // 1. SELMOD: [mode_id, freq_in_file_time_unit]
    Eigen::MatrixXd newSelMod = Eigen::MatrixXd::Zero(mTotal, std::max<Eigen::Index>(2, oldSelMod.cols()));
    newSelMod.topRows(m0) = oldSelMod;
    const int baseModeId = m0 > 0 ? static_cast<int>(oldSelMod(m0 - 1, 0)) : m0;
    for (int k = 0; k < rAdd; ++k) {
        newSelMod(m0 + k, 0) = baseModeId + k + 1;
        newSelMod(m0 + k, 1) = resOut.frequencies_hz[static_cast<std::size_t>(k)] * data.units.si_time;
    }
    matrices["SELMOD"].data = std::move(newSelMod);

    // 2. T_MODE & R_MODE: 3 x (nMnfNodes * mTotal)
    std::vector<int> mnfRowToTet(static_cast<std::size_t>(nMnfNodes), -1);
    for (std::size_t i = 0; i < nTetNodes; ++i) {
        if (tetToMnfRow[i] >= 0 && tetToMnfRow[i] < nMnfNodes)
            mnfRowToTet[static_cast<std::size_t>(tetToMnfRow[i])] = static_cast<int>(i);
    }
    Eigen::MatrixXd newTMode = Eigen::MatrixXd::Zero(3, nMnfNodes * mTotal);
    Eigen::MatrixXd newRMode = Eigen::MatrixXd::Zero(3, nMnfNodes * mTotal);
    for (int mr = 0; mr < nMnfNodes; ++mr) {
        newTMode.middleCols(mr * mTotal, m0) = oldTMode.middleCols(mr * m0, m0);
        newRMode.middleCols(mr * mTotal, m0) = oldRMode.middleCols(mr * m0, m0);
        const int ti = mnfRowToTet[static_cast<std::size_t>(mr)];
        if (ti >= 0) {
            for (int k = 0; k < rAdd; ++k) {
                for (int d = 0; d < 3; ++d) {
                    const double phiMm = resOut.shapes_row_major[(3 * static_cast<std::size_t>(ti) + static_cast<std::size_t>(d)) * static_cast<std::size_t>(rAdd) + static_cast<std::size_t>(k)];
                    newTMode(d, mr * mTotal + m0 + k) = phiMm / lengthScale;
                }
            }
        }
    }
    matrices["T_MODE"].data = std::move(newTMode);
    matrices["R_MODE"].data = std::move(newRMode);

    // 3. INVAR6 (模态质量矩阵) & GENSTIFF (广义刚度矩阵)
    Eigen::MatrixXd newInvar6 = Eigen::MatrixXd::Zero(mTotal, mTotal);
    newInvar6.topLeftCorner(m0, m0) = matrices.at("INVAR6").data;
    Eigen::MatrixXd newGenStiff = Eigen::MatrixXd::Zero(mTotal, mTotal);
    newGenStiff.topLeftCorner(m0, m0) = matrices.at("GENSTIFF").data;
    for (int k = 0; k < rAdd; ++k) {
        const double fk = resOut.frequencies_hz[static_cast<std::size_t>(k)];
        const double omega2 = std::pow(2.0 * 3.14159265358979323846 * fk, 2);
        newInvar6(m0 + k, m0 + k) = 1.0 / inertiaScale;
        newGenStiff(m0 + k, m0 + k) = omega2 / energyScale;
    }
    matrices["INVAR6"].data = std::move(newInvar6);
    matrices["GENSTIFF"].data = std::move(newGenStiff);

    // 4. INVAR3 (平移-模态动量积分 3 x mTotal), INVAR4 (转动-模态动量积分 3 x mTotal), INVAR8 (线性惯量导数 mTotal x 9)
    Eigen::MatrixXd newInvar3 = Eigen::MatrixXd::Zero(3, mTotal);
    if (matrices.count("INVAR3") && matrices.at("INVAR3").data.cols() == m0)
        newInvar3.leftCols(m0) = matrices.at("INVAR3").data;
    Eigen::MatrixXd newInvar4 = Eigen::MatrixXd::Zero(3, mTotal);
    if (matrices.count("INVAR4") && matrices.at("INVAR4").data.cols() == m0)
        newInvar4.leftCols(m0) = matrices.at("INVAR4").data;
    Eigen::MatrixXd newInvar8 = Eigen::MatrixXd::Zero(mTotal, 9);
    if (matrices.count("INVAR8") && matrices.at("INVAR8").data.rows() == m0)
        newInvar8.topRows(m0) = matrices.at("INVAR8").data;

    for (int k = 0; k < rAdd; ++k) {
        Eigen::Vector3d pInt = Eigen::Vector3d::Zero();
        Eigen::Vector3d hInt = Eigen::Vector3d::Zero();
        Eigen::Matrix3d uTen = Eigen::Matrix3d::Zero();
        for (std::size_t i = 0; i < nTetNodes; ++i) {
            const double mi = (i < resOut.lumped_node_mass.size()) ? resOut.lumped_node_mass[i] : 0.0;
            if (mi <= 0.0)
                continue;
            const int mr = tetToMnfRow[i];
            const Eigen::Vector3d xMm = (mr >= 0)
                ? Eigen::Vector3d(selNod(mr, 1) * lengthScale, selNod(mr, 2) * lengthScale, selNod(mr, 3) * lengthScale)
                : Eigen::Vector3d(flexGeo.nodes[3 * i], flexGeo.nodes[3 * i + 1], flexGeo.nodes[3 * i + 2]);
            const Eigen::Vector3d phiMm(
                resOut.shapes_row_major[(3 * i + 0) * static_cast<std::size_t>(rAdd) + static_cast<std::size_t>(k)],
                resOut.shapes_row_major[(3 * i + 1) * static_cast<std::size_t>(rAdd) + static_cast<std::size_t>(k)],
                resOut.shapes_row_major[(3 * i + 2) * static_cast<std::size_t>(rAdd) + static_cast<std::size_t>(k)]);
            pInt += mi * phiMm;
            hInt += mi * xMm.cross(phiMm);
            uTen += mi * (xMm.dot(phiMm) * Eigen::Matrix3d::Identity() - phiMm * xMm.transpose());
        }
        newInvar3.col(m0 + k) = pInt / (massScale * lengthScale);
        newInvar4.col(m0 + k) = hInt / inertiaScale;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                newInvar8(m0 + k, 3 * r + c) = uTen(r, c) / inertiaScale;
    }
    matrices["INVAR3"].data = std::move(newInvar3);
    matrices["INVAR4"].data = std::move(newInvar4);
    matrices["INVAR8"].data = std::move(newInvar8);
    data.total_modes += rAdd;
    return rAdd;
}

} // namespace

NativeFlexRuntime buildImportedMnfFlex(NativeMotionSystem& system, const PreparedBody& target,
                                       const QJsonObject& definition, const QString& path,
                                       const motion::MotionFrame<>& referencePose,
                                       const motion::MotionVector<>& initialVelocity,
                                       const motion::MotionVector<>& initialAngularVelocity,
                                       const std::set<int>& extraBoundNodeIds)
{
    const bool quadraticInvariants = definition.value("quadraticInvariants").toBool(false);
    motion::utils::MnfParseOptions options;
    options.include_all_nodes = true;
    options.include_surface_topology = true;
    options.include_quadratic_invariants = quadraticInvariants;
    applyMnfModeSelection(definition,options);
    auto data = motion::utils::MotionParserMnf().Parse(path.toUtf8().toStdString(), options);
    int augmentedResModes = 0;
    if (definition.value("modalAnalysisMode").toString() == QLatin1String("ResidualVector") &&
        system.sourceInput && system.sourceInput->geometry) {
        const int impId = definition.value("id").toInt(-1);
        const auto srcIt = system.sourceInput->geometry->reducedAutoFlexSources.find(impId);
        if (srcIt != system.sourceInput->geometry->reducedAutoFlexSources.end())
            augmentedResModes = augmentMnfDataWithResidualVectors(data, srcIt->second);
    }
    auto preview = makeMnfModePreview(data);
    if (definition.contains("sourceModeIds")) preview.modalBasis.requestedCount=preview.modeCount;
    if (augmentedResModes > 0) {
        preview.modalBasis.residualModeCount = augmentedResModes;
        preview.modalBasis.kind = QStringLiteral("FixedInterface+ResidualVector");
        preview.modalBasis.diagnostics.append(
            QStringLiteral("残余矢量模态分析模式：在 %1 阶固定界面主模态基础上增广 %2 阶静力残余矢量模态。")
                .arg(static_cast<int>(preview.modalBasis.frequenciesHz.size()) - augmentedResModes)
                .arg(augmentedResModes));
    }
    auto& matrices = data.matrices;

    const auto& nodes = matrices.at("SELNOD").data;
    std::map<int, Eigen::Index> allNodeRows;
    for (Eigen::Index row = 0; row < nodes.rows(); ++row)
        allNodeRows.emplace(preview.sourceNodeIds.at(static_cast<std::size_t>(row)), row);

    const auto bindings = definition.value("jointBindings").toObject();
    std::set<Eigen::Index> boundRows;
    for (auto binding = bindings.begin(); binding != bindings.end(); ++binding) {
        const int node = binding.value().toInt(-1);
        if (node < 0) continue;
        const auto found = allNodeRows.find(node);
        if (found == allNodeRows.end())
            throw std::runtime_error(QStringLiteral("MNF 运动副 %1 绑定的节点 %2 在 MNF 节点表中不存在。")
                .arg(binding.key()).arg(node).toStdString());
        boundRows.insert(found->second);
    }
    for (int extraNode : extraBoundNodeIds) {
        if (extraNode < 0) continue;
        const auto found = allNodeRows.find(extraNode);
        if (found == allNodeRows.end())
            throw std::runtime_error(QStringLiteral("MNF 附着节点 %1 在 MNF 节点表中不存在。")
                .arg(extraNode).toStdString());
        boundRows.insert(found->second);
    }

    // Keep the file's modal coordinates, but express geometry and energetics
    // in mxmotion's kg, mm, s system. Its force unit is millinewton.
    const double massScale = data.units.si_mass;
    const double lengthScale = 1000 * data.units.si_length;
    const double inertiaScale = massScale * lengthScale * lengthScale;
    const double energyScale = 1000 * data.units.si_force * lengthScale;
    matrices.at("INVAR1").data *= massScale;
    matrices.at("INVAR2").data *= massScale * lengthScale;
    matrices.at("INVAR3").data *= massScale * lengthScale;
    for (const char* name : {"INVAR4", "INVAR6", "INVAR7", "INVAR8"})
        matrices.at(name).data *= inertiaScale;
    if (quadraticInvariants) {
        for (const char* name : {"INVAR5", "INVAR9"})
            if (matrices.count(name)) matrices.at(name).data *= inertiaScale;
    }
    matrices.at("GENSTIFF").data *= energyScale;

    // HHT updates the engine nodes repeatedly while evaluating the tangent.
    // Only the bound interface nodes need to be updated during integration.
    const auto modeCount = static_cast<Eigen::Index>(preview.modalBasis.frequenciesHz.size());
    const auto boundCount = static_cast<Eigen::Index>(boundRows.size());
    Eigen::MatrixXd selectedNodes(boundCount, nodes.cols());
    Eigen::MatrixXd translation(3, boundCount * modeCount), rotation(3, boundCount * modeCount);
    std::vector<int> boundNodeIds;
    boundNodeIds.reserve(static_cast<std::size_t>(boundCount));
    Eigen::Index outputRow = 0;
    for (const auto row : boundRows) {
        boundNodeIds.push_back(preview.sourceNodeIds.at(static_cast<std::size_t>(row)));
        selectedNodes.row(outputRow) = nodes.row(row);
        translation.middleCols(outputRow * modeCount, modeCount) =
            matrices.at("T_MODE").data.middleCols(row * modeCount, modeCount) * lengthScale;
        rotation.middleCols(outputRow * modeCount, modeCount) =
            matrices.at("R_MODE").data.middleCols(row * modeCount, modeCount);
        ++outputRow;
    }
    selectedNodes.middleCols(1, 3) *= lengthScale;
    matrices.at("SELNOD").data = std::move(selectedNodes);
    matrices.at("T_MODE").data = std::move(translation);
    matrices.at("R_MODE").data = std::move(rotation);

    const double mass = matrices.at("INVAR1").data(0, 0);
    if (!(mass > 0) || !std::isfinite(mass))
        throw std::runtime_error("MNF 柔性体的质量无效。");
    const Eigen::Vector3d center = matrices.at("INVAR2").data.transpose() / mass;
    const Eigen::Matrix3d inertia = matrices.at("INVAR7").data - mass *
        (center.squaredNorm() * Eigen::Matrix3d::Identity() - center * center.transpose());
    if (!center.allFinite() || !inertia.allFinite() || !inertia.isApprox(inertia.transpose()) ||
        Eigen::LLT<Eigen::Matrix3d>(inertia).info() != Eigen::Success)
        throw std::runtime_error("MNF 柔性体关于质心的惯量无效。");

    auto flex = std::make_shared<motion::MotionFlexBodyAuxRef>();
    flex->setLevel(static_cast<int>(modeCount));
    flex->SetMass(mass);
    flex->SetInertia(motion::MotionMatrix33<>(inertia));
    flex->SetQuadraticInvariantsEnabled(quadraticInvariants);
    for (const auto& matrix : matrices)
        flex->set_matrix(matrix.first, matrix.second);
    const auto damping=NativeFlexSettings::read(definition,true);
    if (damping.dampingType==NativeFlexSettings::Rayleigh)
        flex->SetModalRayleighDamping(damping.mass,damping.stiffness);
    else if (damping.dampingType==NativeFlexSettings::Modal || damping.dampingType==NativeFlexSettings::None)
        flex->SetModalDampingRatio(damping.dampingType==NativeFlexSettings::Modal?damping.ratio:0.);
    else
        flex->UseAdamsDefaultModalDamping();
    flex->SetNameString(std::to_string(target.body.id));
    flex->SetFrame_COG_to_REF(motion::MotionFrame<>(motion::MotionVector<>(center), motion::QUNIT));
    flex->SetFrame_REF_to_abs(referencePose);
    flex->SetOriginPos(flex->GetPos());
    flex->SetPos_dt(initialVelocity);
    flex->SetWvel_par(initialAngularVelocity);
    flex->SetCollide(false);
    system.AddFlex(flex);
    flex->Update(false);

    NativeFlexRuntime runtime;
    runtime.id = definition.value("id").toInt();
    runtime.bodyId = target.body.id;
    runtime.importedBody = std::move(flex);
    runtime.importedNodeIds = std::move(preview.sourceNodeIds);
    runtime.importedBoundNodeIds = std::move(boundNodeIds);
    runtime.importedReferencePose = referencePose;
    {
        const auto refCoord = referencePose.GetCoord();
        runtime.referenceInterfacePoses = {
            refCoord.pos.x(), refCoord.pos.y(), refCoord.pos.z(),
            refCoord.rot.e0(), refCoord.rot.e1(), refCoord.rot.e2(), refCoord.rot.e3()
        };
        for (int nid : runtime.importedBoundNodeIds) {
            const auto nc = runtime.importedBody->GetNodeFrameAbs(nid).GetCoord();
            runtime.referenceInterfacePoses.insert(runtime.referenceInterfacePoses.end(), {
                nc.pos.x(), nc.pos.y(), nc.pos.z(),
                nc.rot.e0(), nc.rot.e1(), nc.rot.e2(), nc.rot.e3()
            });
        }
    }
    // 用于显示的备用面未必与文件的节点和振型对应，不参与接触力求解。
    runtime.hasImportedTopology = !preview.surfaceTriangles.empty();
    runtime.result.surface_tris = std::move(preview.surfaceTriangles);
    if (runtime.result.surface_tris.empty() && definition.contains("fallbackSurfaceTriangles")) {
        const auto triArr = definition.value("fallbackSurfaceTriangles").toArray();
        if (triArr.size() >= 3 && triArr.size() % 3 == 0) {
            std::vector<int> fallbackTris;
            fallbackTris.reserve(static_cast<std::size_t>(triArr.size()));
            bool validTris = true;
            const int nCount = static_cast<int>(runtime.importedNodeIds.size());
            for (const auto& tv : triArr) {
                const int idx = tv.toInt(-1);
                if (idx < 0 || idx >= nCount) { validTris = false; break; }
                fallbackTris.push_back(idx);
            }
            if (validTris) {
                orientSurfaceTrianglesOutward(preview.referenceNodes, fallbackTris);
                runtime.result.surface_tris = std::move(fallbackTris);
            }
        }
    }
    runtime.modalBasis = std::move(preview.modalBasis);
    runtime.modalBasis.diagnostics.append(QStringLiteral("动力学使用%1与%2。")
        .arg(quadraticInvariants ? QStringLiteral("完整二阶惯性耦合 INVAR1-9") : QStringLiteral("部分惯性耦合"))
        .arg(damping.description()));
    runtime.result.n_modes = static_cast<int>(modeCount);
    const auto modes = static_cast<std::size_t>(modeCount);
    runtime.result.node_x0.reserve(preview.referenceNodes.size());
    for (std::size_t node = 0; node < runtime.importedNodeIds.size(); ++node) {
        const auto index = 3 * node;
        const auto position = referencePose.TransformPointLocalToParent(motion::MotionVector<>(
            preview.referenceNodes[index], preview.referenceNodes[index + 1], preview.referenceNodes[index + 2]));
        runtime.result.node_x0.insert(runtime.result.node_x0.end(), {position.x(), position.y(), position.z()});
        for (std::size_t mode = 0; mode < modes; ++mode) {
            auto& shapes = runtime.modalBasis.shapes;
            const auto column = index * modes + mode;
            const auto rotated = referencePose.TransformDirectionLocalToParent(
                motion::MotionVector<>(shapes[column], shapes[column + modes], shapes[column + 2 * modes]));
            for (std::size_t component = 0; component < 3; ++component)
                shapes[column + component * modes] = rotated[component];
        }
    }
    runtime.result.psi_internal = runtime.modalBasis.shapes;
    return runtime;
}

std::vector<std::vector<int>> resolveFlexAttachmentGroups(const NativeFlexGeometry& source, QStringList& attachmentDiagnostics)
{
    auto groups = source.attachGroups;
    const double rawRadius = source.definition.value("connectionRadius").toDouble(0.0);
    const bool manualRadius = (rawRadius > 0.0);
    const std::size_t nNodes = source.nodes.size() / 3;

    double avgEdge = 0.0;
    {
        double total = 0.0;
        int count = 0;
        for (std::size_t t = 0; t + 3 < source.tetrahedra.size() && t < 1600; t += 4) {
            const int a = source.tetrahedra[t];
            for (int k = 1; k < 4; ++k) {
                const int b = source.tetrahedra[t + k];
                total += std::hypot(source.nodes[3 * a] - source.nodes[3 * b],
                                    source.nodes[3 * a + 1] - source.nodes[3 * b + 1],
                                    source.nodes[3 * a + 2] - source.nodes[3 * b + 2]);
                ++count;
            }
        }
        avgEdge = count > 0 ? (total / count) : 5.0;
    }

    const auto has3dSpan = [&](const std::vector<int>& idxs) -> bool {
        if (idxs.size() < 3) return false;
        const double ox = source.nodes[3 * idxs[0]], oy = source.nodes[3 * idxs[0] + 1], oz = source.nodes[3 * idxs[0] + 2];
        double span2 = 0.0, area2 = 0.0;
        for (std::size_t i = 1; i < idxs.size(); ++i) {
            const double ax = source.nodes[3 * idxs[i]] - ox;
            const double ay = source.nodes[3 * idxs[i] + 1] - oy;
            const double az = source.nodes[3 * idxs[i] + 2] - oz;
            span2 = std::max(span2, ax * ax + ay * ay + az * az);
            for (std::size_t j = 1; j < i; ++j) {
                const double bx = source.nodes[3 * idxs[j]] - ox;
                const double by = source.nodes[3 * idxs[j] + 1] - oy;
                const double bz = source.nodes[3 * idxs[j] + 2] - oz;
                const double cx = ay * bz - az * by;
                const double cy = az * bx - ax * bz;
                const double cz = ax * by - ay * bx;
                area2 = std::max(area2, cx * cx + cy * cy + cz * cz);
            }
        }
        return span2 > 1e-16 && area2 > 1e-12 * span2 * span2;
    };

    std::set<int> claimedByPort;
    for (const auto& existing : groups)
        if (source.independentInterfaces)
            claimedByPort.insert(existing.begin(), existing.end());

    for (std::size_t a = 0; a + 2 < source.attachPositions.size(); a += 3) {
        const double px = source.attachPositions[a];
        const double py = source.attachPositions[a + 1];
        const double pz = source.attachPositions[a + 2];

        std::vector<std::pair<double, int>> voronoiCands;
        std::vector<std::pair<double, int>> allUnclaimedCands;
        voronoiCands.reserve(nNodes);
        allUnclaimedCands.reserve(nNodes);
        double globalMinDist = std::numeric_limits<double>::infinity();

        for (std::size_t i = 0; i < nNodes; ++i) {
            const double d = std::hypot(source.nodes[3 * i] - px,
                                        source.nodes[3 * i + 1] - py,
                                        source.nodes[3 * i + 2] - pz);
            globalMinDist = std::min(globalMinDist, d);
            if (source.independentInterfaces && claimedByPort.count(static_cast<int>(i)))
                continue;
            allUnclaimedCands.emplace_back(d, static_cast<int>(i));

            if (source.independentInterfaces) {
                bool belongs = true;
                for (std::size_t other = 0; other + 2 < source.attachPositions.size(); other += 3) {
                    if (other == a) continue;
                    const double competing = std::hypot(source.nodes[3 * i] - source.attachPositions[other],
                                                        source.nodes[3 * i + 1] - source.attachPositions[other + 1],
                                                        source.nodes[3 * i + 2] - source.attachPositions[other + 2]);
                    if (competing <= d + 1e-10) { belongs = false; break; }
                }
                if (!belongs) continue;
            }
            voronoiCands.emplace_back(d, static_cast<int>(i));
        }

        if (manualRadius) {
            // 用户显式输入了 connectionRadius > 0：严格按用户给定半径筛选
            std::vector<std::pair<double, int>> nearest;
            for (const auto& item : voronoiCands)
                if (item.first <= rawRadius)
                    nearest.push_back(item);
            if (nearest.empty() && source.independentInterfaces) {
                for (const auto& item : allUnclaimedCands)
                    if (item.first <= rawRadius)
                        nearest.push_back(item);
            }
            if (nearest.empty()) {
                if (!source.attachGroups.empty()) continue;
                throw std::runtime_error(
                    QStringLiteral("柔性体 %1 的运动副作用点附近在手动指定半径 %2 mm 内没有网格节点（最近节点距离为 %3 mm）；请将影响半径设为 0（自动最近邻）或增大至 %4 mm 以上。")
                        .arg(source.id)
                        .arg(rawRadius, 0, 'g', 6)
                        .arg(std::isfinite(globalMinDist) ? globalMinDist : 0.0, 0, 'g', 6)
                        .arg(std::isfinite(globalMinDist) ? std::ceil(globalMinDist * 1.15) : rawRadius, 0, 'g', 6)
                        .toStdString());
            }
            std::sort(nearest.begin(), nearest.end());
            if (nearest.size() > 16) nearest.resize(16);
            std::vector<int> group;
            group.reserve(nearest.size());
            for (const auto& item : nearest) {
                group.push_back(item.second);
                if (source.independentInterfaces)
                    claimedByPort.insert(item.second);
            }
            attachmentDiagnostics.append(
                QStringLiteral("手动半径接口 %1：给定半径 %2 mm 内选取最近 %3 个节点。")
                    .arg(a / 3 + 1).arg(rawRadius, 0, 'g', 8).arg(group.size()));
            std::sort(group.begin(), group.end());
            if (std::find(groups.begin(), groups.end(), group) == groups.end())
                groups.push_back(std::move(group));
        } else {
            // 默认自动模式（connectionRadius <= 0）：自动搜寻距运动副作用点最近的非共线节点簇（兼容大内径筒孔中心轴与偏置耳片）
            auto& pool = (voronoiCands.size() >= 6 || allUnclaimedCands.empty()) ? voronoiCands : allUnclaimedCands;
            if (pool.empty()) {
                for (std::size_t i = 0; i < nNodes; ++i) {
                    const double d = std::hypot(source.nodes[3 * i] - px,
                                                source.nodes[3 * i + 1] - py,
                                                source.nodes[3 * i + 2] - pz);
                    pool.emplace_back(d, static_cast<int>(i));
                }
            }
            if (pool.empty()) {
                if (!source.attachGroups.empty()) continue;
                throw std::runtime_error(QStringLiteral("柔性体 %1 的体网格没有可用节点。").arg(source.id).toStdString());
            }
            std::sort(pool.begin(), pool.end());
            const double dMin = pool.front().first;
            const double autoBand = std::max({dMin + 2.0 * avgEdge, 1.35 * dMin, 3.0 * avgEdge});
            const std::size_t minTarget = std::min<std::size_t>(8, pool.size());
            const std::size_t maxTarget = std::min<std::size_t>(16, pool.size());

            std::vector<int> group;
            group.reserve(maxTarget);
            for (std::size_t k = 0; k < pool.size() && group.size() < maxTarget; ++k) {
                if (pool[k].first <= autoBand || group.size() < minTarget || !has3dSpan(group))
                    group.push_back(pool[k].second);
                else
                    break;
            }
            if (source.independentInterfaces) {
                for (int idx : group)
                    claimedByPort.insert(idx);
            }
            attachmentDiagnostics.append(
                QStringLiteral("自动最近邻接口 %1：最近节点距离 %2 mm，自适应包络 %3 mm，自动绑定 %4 个节点。")
                    .arg(a / 3 + 1).arg(dMin, 0, 'g', 6).arg(autoBand, 0, 'g', 6).arg(group.size()));
            std::sort(group.begin(), group.end());
            if (std::find(groups.begin(), groups.end(), group) == groups.end())
                groups.push_back(std::move(group));
        }
    }
    return groups;
}

std::vector<NativeFlexRuntime> buildNativeFlex(NativeMotionSystem& system,const NativeMotionInput& input,
                                             const SolverCallbacks& callbacks,bool inspectionOnly)
{
    std::vector<NativeFlexRuntime> out;
    for(const auto& prepared:input.geometry->flexBodies){
        NativeFlexGeometry source=prepared;
        if(!source.sourceBrep.isEmpty()){
            if(!QFileInfo::exists(source.meshWorkerPath))throw std::runtime_error(QStringLiteral("自动体网格程序不存在：%1；请安装/构建 MxMotionMeshWorker，或提供 meshFile。").arg(source.meshWorkerPath).toStdString());
            QTemporaryDir directory;if(!directory.isValid())throw std::runtime_error("无法创建柔性体自动网格临时目录。");
            QFile brep(directory.filePath("source.brep"));if(!brep.open(QIODevice::WriteOnly)||brep.write(source.sourceBrep)!=source.sourceBrep.size())throw std::runtime_error("无法保存自动网格 CAD 快照。");brep.close();
            double size=source.definition.value("elementSize").toDouble();
            if(size<=0){
                // The worker requires a length. Estimate it from the original
                // binding's inertia scale, while preserving a user value.
                const auto found=std::find_if(input.bodies.begin(),input.bodies.end(),[&](const PreparedBody& b){return b.body.id==source.bodyId;});
                if(found==input.bodies.end())throw std::runtime_error("柔性体质量属性不存在。");
                const auto& p=found->properties;size=std::sqrt(std::max({p.inertiaKgM2[0],p.inertiaKgM2[1],p.inertiaKgM2[2]})*1e6/std::max(p.massKg,1e-12))*.3;
                if(!std::isfinite(size)||size<=0)throw std::runtime_error("请给自动柔性体指定正的 elementSize。");
            }
            QProcess process;process.setProgram(source.meshWorkerPath);process.setWorkingDirectory(directory.path());
            process.setArguments({"volume","source.brep","result.vol",QString::number(size,'g',16)});process.start();
            if(!process.waitForStarted(5000))throw std::runtime_error(QStringLiteral("无法启动自动体网格：%1").arg(process.errorString()).toStdString());
            QElapsedTimer elapsed;elapsed.start();
            while(!process.waitForFinished(250)){
                if(callbacks.stopRequested&&callbacks.stopRequested()){process.kill();process.waitForFinished(5000);return {};}
                if(elapsed.elapsed()>120000){process.kill();process.waitForFinished(5000);throw std::runtime_error("自动柔性体网格超过 120 秒；请增大单元尺寸。");}
            }
            if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)throw std::runtime_error(QStringLiteral("自动体网格失败：%1").arg(QString::fromUtf8(process.readAllStandardError())).toStdString());
            FemMesh mesh;QString error;if(!readNetgenMesh(directory.filePath("result.vol"),MeshKind::Volume,mesh,error))throw std::runtime_error(error.toStdString());
            for(const auto& p:mesh.nodes)source.nodes.insert(source.nodes.end(),p.begin(),p.end());
            for(const auto& t:mesh.tetrahedra)for(auto i:t)source.tetrahedra.push_back(static_cast<int>(i));
            for(const auto& group:source.attachGroups)for(int i:group)if(i<0||static_cast<std::size_t>(i)>=source.nodes.size()/3)throw std::runtime_error("自动网格后的附着节点索引超出范围。");
        }
        motion::modal::MotionFlexBodyParams p;
        QStringList attachmentDiagnostics;
        p.node_coords=source.nodes;p.tet_node_ids=source.tetrahedra;
        p.young_modulus=source.youngModulus;p.poisson_ratio=source.poissonRatio;p.density=source.density;
        const int requestedModes=source.definition.value("modeCount").toInt(6);
        if (source.independentInterfaces && source.interfaceBodyIds.empty() && !inspectionOnly)
            throw std::runtime_error("独立接口自动柔性体尚未完成模态缩减，无法进入动力学求解。");
        p.n_modes=requestedModes;
        p.full_fem_dynamics=false;
        p.inspection_only=inspectionOnly;
        const auto damping=NativeFlexSettings::read(source.definition);
        p.damping_type=damping.dampingType;
        p.modal_damping_ratio=damping.ratio;
        p.rayleigh_alpha=damping.mass;
        p.rayleigh_beta=damping.stiffness;
        p.freq_cutoff_hz=damping.cutoff;
        p.include_residual_vectors = (source.definition.value("modalAnalysisMode").toString() == QLatin1String("ResidualVector"));
        p.attach_groups = resolveFlexAttachmentGroups(source, attachmentDiagnostics);
        const auto body=system.SearchBody(std::to_string(source.bodyId).c_str());
        if(!body)throw std::runtime_error("柔性体目标运动体未创建。");
        if(p.attach_groups.empty()&&!inspectionOnly&&body->GetBodyFixed()){
            // A fixed target still needs an explicit finite attachment patch.
            throw std::runtime_error("固定柔性体没有附着节点组；请指定 attachGroups，避免把整件柔体误当成固定刚体。");
        }
        if(p.attach_groups.empty()&&!inspectionOnly)
            throw std::runtime_error("自动柔性体没有实际附着接口，原运动体上的载荷和运动副无法传入自由网格。请指定附着节点或运动副接口；自由-自由模态仅可单独检查，不能把相互脱离的刚体和网格作为动态结果。");
        if(source.independentInterfaces&&source.interfaceBodyIds.size()!=p.attach_groups.size())
            throw std::runtime_error("独立柔性接口数量与附着节点组不一致。");
        for(std::size_t i=0;i<p.attach_groups.size();++i){
            const auto port=source.independentInterfaces?system.SearchBody(std::to_string(source.interfaceBodyIds[i]).c_str()):body;
            if(!port)throw std::runtime_error("独立柔性接口运动体尚未创建。");
            p.external_interfaces.push_back(port);
        }
        if(!source.independentInterfaces&&!p.attach_groups.empty()){
            // Shared patches belong to one six-coordinate rigid reference.
            // Their UNION may be a valid weld even if each listed group is a
            // single point. A point or a line alone cannot transmit all three
            // torque components, and makes the CMS static extension singular.
            std::set<int> unique;
            for(const auto& group:p.attach_groups)unique.insert(group.begin(),group.end());
            const auto at=[&](int i){return motion::MotionVector<>(source.nodes[3*i],source.nodes[3*i+1],source.nodes[3*i+2]);};
            double span2=0,area2=0;
            if(!unique.empty()){
                const auto origin=at(*unique.begin());
                for(int i:unique){const auto a=at(i)-origin;span2=std::max(span2,a.Length2());
                    for(int j:unique)area2=std::max(area2,(a%(at(j)-origin)).Length2());
                }
            }
            if(unique.size()<3||!(span2>0)||area2<=1e-16*span2*span2)
                throw std::runtime_error(QStringLiteral("自动柔性体 %1 的共享刚性附着区实际有 %2 个独立节点%3，不能传递完整三维力矩。至少需要 3 个非共线节点；请增大 connectionRadius 或重新选择附着节点。")
                    .arg(source.id).arg(unique.size()).arg(unique.size()>=3?QStringLiteral("，但节点共线或重合"):QString()).toStdString());
        }
        NativeFlexRuntime runtime;runtime.id=source.id;runtime.bodyId=source.bodyId;
        runtime.tetrahedra=source.tetrahedra;runtime.densityKgMm3=source.density;
        const auto meshIds=source.definition.value("mesh").toObject().value("nodeIds").toArray();
        if (std::size_t(meshIds.size())==source.nodes.size()/3)
            for (const auto& id:meshIds) runtime.importedNodeIds.push_back(id.toInt());
        // 小型多接口构件按固定顺序装配刚度。只在该构件缩减时切换，不影响后续大网格及整机求解。
        const int workers=system.GetNumThreadsMotion();
        const bool fixedOrder=source.independentInterfaces && p.tet_node_ids.size()<=4u*4096u && workers>1;
        if(fixedOrder)system.SetNumThreads(1,system.GetNumthreadsCollision(),system.GetNumthreadsEigen());
        runtime.result=motion::modal::BuildFlexBody(system,p);
        if(fixedOrder)system.SetNumThreads(workers,system.GetNumthreadsCollision(),system.GetNumthreadsEigen());
        if(!runtime.result.assembly||(!source.independentInterfaces&&runtime.result.n_modes<=0))throw std::runtime_error("柔性体模态缩减没有生成有效模态。");
        if (!source.tetrahedra.empty() && runtime.result.node_x0.size() >= 12) {
            struct OutwardFace { int count = 0; std::array<int, 3> tri{0, 0, 0}; };
            std::map<std::array<int, 3>, OutwardFace> bndFaces;
            const int nN = static_cast<int>(runtime.result.node_x0.size() / 3);
            const auto pt = [&](int i) {
                return motion::MotionVector<>(runtime.result.node_x0[3 * i], runtime.result.node_x0[3 * i + 1], runtime.result.node_x0[3 * i + 2]);
            };
            auto pushFace = [&](int a, int b, int c, int opp) {
                const auto pa = pt(a), pb = pt(b), pc = pt(c), po = pt(opp);
                if (((pb - pa) % (pc - pa)).Dot(pa - po) < 0.0)
                    std::swap(b, c);
                std::array<int, 3> key{a, b, c};
                std::sort(key.begin(), key.end());
                auto& rec = bndFaces[key];
                ++rec.count;
                rec.tri = {a, b, c};
            };
            for (std::size_t t = 0; t + 3 < source.tetrahedra.size(); t += 4) {
                const int n0 = source.tetrahedra[t], n1 = source.tetrahedra[t + 1], n2 = source.tetrahedra[t + 2], n3 = source.tetrahedra[t + 3];
                if (n0 < 0 || n1 < 0 || n2 < 0 || n3 < 0 || n0 >= nN || n1 >= nN || n2 >= nN || n3 >= nN)
                    continue;
                pushFace(n0, n1, n2, n3);
                pushFace(n0, n1, n3, n2);
                pushFace(n0, n2, n3, n1);
                pushFace(n1, n2, n3, n0);
            }
            std::vector<int> orientedTris;
            orientedTris.reserve(bndFaces.size() * 3);
            for (const auto& kv : bndFaces) {
                if (kv.second.count == 1) {
                    orientedTris.push_back(kv.second.tri[0]);
                    orientedTris.push_back(kv.second.tri[1]);
                    orientedTris.push_back(kv.second.tri[2]);
                }
            }
            if (!orientedTris.empty())
                runtime.result.surface_tris = std::move(orientedTris);
        }
        runtime.reducedDynamics=runtime.result.reduced_dynamics;
        runtime.modalBasis.requestedCount=p.n_modes;
        runtime.modalBasis.residualModeCount=runtime.result.n_residual_modes;
        runtime.modalBasis.kind=p.attach_groups.empty()?"FreeBody":(runtime.result.n_residual_modes>0?"FixedInterface+ResidualVector":"FixedInterface");
        runtime.modalBasis.cutoffHz=p.freq_cutoff_hz;
        runtime.modalBasis.frequenciesHz=runtime.result.mode_frequencies_hz;
        runtime.modalBasis.attachmentGroups=p.attach_groups;
        runtime.modalBasis.diagnostics=attachmentDiagnostics;
        runtime.modalBasis.diagnostics.append(damping.description());
        if (p.freq_cutoff_hz>0)
            runtime.modalBasis.diagnostics.append(QStringLiteral("截断频率 %1 Hz").arg(p.freq_cutoff_hz,0,'g',9));
        if (runtime.result.n_residual_modes > 0) {
            runtime.modalBasis.diagnostics.append(
                QStringLiteral("残余矢量模态分析模式：保留 %1 阶固定界面主模态 + %2 阶静力残余矢量模态。")
                    .arg(runtime.result.n_modes - runtime.result.n_residual_modes)
                    .arg(runtime.result.n_residual_modes));
        }
        const int modes=runtime.result.n_modes;
        const std::size_t boundary=6*runtime.result.interface_bodies.size(),columns=boundary+static_cast<std::size_t>(modes);
        if(modes>0&&runtime.result.psi_internal.size()!=source.nodes.size()*columns)
            throw std::runtime_error("真实模态基的节点/接口/列数不一致，不能显示无效振型。");
        runtime.modalBasis.shapes.reserve(source.nodes.size()*modes);
        for(std::size_t row=0;row<source.nodes.size();++row)
            for(int mode=0;mode<modes;++mode)
                runtime.modalBasis.shapes.push_back(runtime.result.psi_internal[row*columns+boundary+mode]);
        for(const auto& port:runtime.result.interface_bodies){
            bool numeric=false;const int id=QString::fromStdString(port->GetNameString()).toInt(&numeric);
            runtime.modalBasis.interfaceBodyIds.push_back(numeric?id:-1);
            const auto pose=port->GetCoord();
            runtime.referenceInterfacePoses.insert(runtime.referenceInterfacePoses.end(),{pose.pos.x(),pose.pos.y(),pose.pos.z(),pose.rot.e0(),pose.rot.e1(),pose.rot.e2(),pose.rot.e3()});
        }
        if(modes<p.n_modes)runtime.modalBasis.diagnostics.append(QStringLiteral("请求 %1 阶，当前附着条件/频率截断后实际保留 %2 阶。").arg(p.n_modes).arg(modes));
        if(!runtime.reducedDynamics){
            if (!inspectionOnly)
                throw std::runtime_error("自动柔性体没有生成可用于动力学求解的缩减基。");
            runtime.modalBasis.diagnostics.append(QStringLiteral("自由-自由模态仅用于检查。"));
            runtime.result.n_modes=0;
            runtime.result.psi_internal.clear();
        }
        runtime.result.assembly->SetInternalNodesUpdate(true);
        out.push_back(std::move(runtime));
    }
    return out;
}

void validateNativeFlex(const std::vector<NativeFlexRuntime>& flex,double time)
{
    for(const auto& runtime:flex){
        if (runtime.importedBody) {
            const auto& q = runtime.importedBody->GetModalAmplitudes();
            if (q.size() != runtime.result.n_modes || !q.allFinite())
                throw NativeFlexDivergence{runtime.id, time, QStringLiteral("MNF 模态坐标无效")};
            continue;
        }
        if(!runtime.result.assembly)throw std::runtime_error("柔性体模态装配不存在。");
        if(!runtime.reducedDynamics)continue;
        const auto& q=runtime.result.assembly->Get_modal_q();
        if(q.size()!=runtime.result.n_modes)throw std::runtime_error("柔性体模态坐标数量改变。");
        if(!q.allFinite()||q.squaredNorm()>1e6)
            throw NativeFlexDivergence{runtime.id,time,QStringLiteral("模态坐标非有限或模长超过 1000")};
    }
}

void captureNativeFlex(std::vector<NativeFlexRuntime>& flex,double time)
{
    validateNativeFlex(flex,time);
    struct PendingFrame {
        NativeFlexRuntime* runtime;
        std::vector<double> q,positions,poses;
    };
    std::vector<PendingFrame> pending;
    pending.reserve(flex.size());
    // Validate and stage ALL flexible bodies before appending any history. A
    // bad second body must not append a frame to the first body's result.
    for(auto& runtime:flex){
        if(!runtime.times.empty()&&time<=runtime.times.back())continue;
        PendingFrame frame{&runtime,{},{},{}};
        auto& positions=frame.positions;
        positions.reserve(runtime.result.node_x0.size());
        const auto appendPosition = [&](const motion::MotionVector<>& p) {
            if(!std::isfinite(p.x())||!std::isfinite(p.y())||!std::isfinite(p.z()))
                throw NativeFlexDivergence{runtime.id,time,QStringLiteral("柔性体节点位置出现非有限值")};
            positions.insert(positions.end(),{p.x(),p.y(),p.z()});
        };
        if (const auto& imported = runtime.importedBody) {
            const auto& q = imported->GetModalAmplitudes();
            frame.q.assign(q.data(), q.data() + q.size());
            const auto& reference = runtime.result.node_x0;
            using RowMajorMatrix = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
            const Eigen::Map<const RowMajorMatrix> basis(runtime.result.psi_internal.data(), reference.size(), q.size());
            const Eigen::VectorXd displacement = basis * q;
            const auto& currentPose = imported->GetFrame_REF_to_abs();
            const auto& curCoord = currentPose.GetCoord();
            frame.poses.insert(frame.poses.end(), {
                curCoord.pos.x(), curCoord.pos.y(), curCoord.pos.z(),
                curCoord.rot.e0(), curCoord.rot.e1(), curCoord.rot.e2(), curCoord.rot.e3()
            });
            if (!std::all_of(frame.poses.end() - 7, frame.poses.end(), [](double v) { return std::isfinite(v); })
                || curCoord.rot.Length2() < 1e-24) {
                throw NativeFlexDivergence{runtime.id, time, QStringLiteral("MNF 参考系位姿无效")};
            }
            for (int nid : runtime.importedBoundNodeIds) {
                const auto nc = imported->GetNodeFrameAbs(nid).GetCoord();
                frame.poses.insert(frame.poses.end(), {
                    nc.pos.x(), nc.pos.y(), nc.pos.z(),
                    nc.rot.e0(), nc.rot.e1(), nc.rot.e2(), nc.rot.e3()
                });
            }
            const auto& originalPose = runtime.importedReferencePose;
            const auto rotation = currentPose.GetRot() * originalPose.GetRot().GetConjugate();
            for (std::size_t row = 0; row < reference.size(); row += 3) {
                const motion::MotionVector<> deformed(reference[row] + displacement[row],
                    reference[row + 1] + displacement[row + 1], reference[row + 2] + displacement[row + 2]);
                appendPosition(currentPose.GetPos() + rotation.Rotate(deformed - originalPose.GetPos()));
            }
        } else {
            auto& assembly=*runtime.result.assembly;
            const auto& q=assembly.Get_modal_q();
            if(runtime.reducedDynamics) {
                assembly.SetInternalStateWithModes(true);
                frame.q.assign(q.data(),q.data()+q.size());
            }
            for(const auto& mesh:assembly.Get_internal_meshlist())for(const auto& node:mesh->GetNodes()){
                const auto xyz=std::dynamic_pointer_cast<motion::fea::MotionNodeFEAxyz>(node);
                if(!xyz)throw std::runtime_error("自动柔性体网格节点类型不受支持。");
                appendPosition(xyz->GetPos());
            }
        }
        if(positions.size()!=runtime.result.node_x0.size())throw std::runtime_error("柔性体结果节点数量与参考网格不一致。");
        if(!positions.empty()&&runtime.times.size()+1>300000000ULL/positions.size())throw std::runtime_error("柔性体动画结果超过 300000000 个坐标预算；请增大步长或简化网格。");
        for(const auto& body:runtime.result.interface_bodies){
            if(!body)throw std::runtime_error("柔性体接口运动体不存在。");
            const auto& pose=body->GetCoord();
            frame.poses.insert(frame.poses.end(),{pose.pos.x(),pose.pos.y(),pose.pos.z(),
                pose.rot.e0(),pose.rot.e1(),pose.rot.e2(),pose.rot.e3()});
            if(!std::all_of(frame.poses.end()-7,frame.poses.end(),[](double v){return std::isfinite(v);})
                ||pose.rot.Length2()<1e-24)
                throw NativeFlexDivergence{runtime.id,time,QStringLiteral("柔性体接口位姿无效")};
        }
        pending.push_back(std::move(frame));
    }
    for(auto& frame:pending){
        auto& runtime=*frame.runtime;
        runtime.times.push_back(time);
        runtime.modalCoordinates.push_back(std::move(frame.q));
        runtime.nodePositions.push_back(std::move(frame.positions));
        runtime.interfacePoses.push_back(std::move(frame.poses));
    }
}

SolveStatus inspectNativeFlexModes(const NativeMotionInput& input,int flexId,RigidFlexResult& result,
                                  QString& error,const SolverCallbacks& callbacks)
{
    try{
        if(!input.geometry)throw std::runtime_error("尚未准备柔性体几何。");
        const auto found=std::find_if(input.geometry->flexBodies.begin(),input.geometry->flexBodies.end(),
            [flexId](const NativeFlexGeometry& source){return source.id==flexId;});
        if(found==input.geometry->flexBodies.end())throw std::runtime_error("所选自动柔性体不存在或未启用。");
        if(callbacks.stopRequested&&callbacks.stopRequested()){error.clear();return SolveStatus::Stopped;}
        NativeMotionInput selected=input;
        auto geometry=std::make_shared<NativeMotionGeometry>();geometry->flexBodies.push_back(*found);selected.geometry=geometry;
        const bool freeModes = found->attachGroups.empty() && found->attachPositions.empty();
        if (freeModes) geometry->flexBodies.front().independentInterfaces = false;
        if (usesIndependentReduction(*found) && !freeModes) {
            NativeMotionInput reduced;
            if (!prepareReducedAutoFlexInput(selected, reduced, callbacks)) { error.clear(); return SolveStatus::Stopped; }
            if (reduced.geometry && !reduced.geometry->flexBodies.empty()) {
                // 多接口内存缩减在本次检查中使用与动力学相同的节点分组及端口位置。
                selected=std::move(reduced);
            } else {
                // 外部缩减只允许加载本次生成且与所选柔性体、目标体同时匹配的文件。
                QJsonObject imported;
                for (const auto& value : reduced.document.collection("importedMnfBodies")) {
                    const auto row=value.toObject();
                    const int id=row.value("id").toInt(-1);
                    if (!reduced.geometry || !reduced.geometry->reducedAutoFlexSources.count(id) ||
                        row.value("targetBodyId").toInt(-1)!=found->bodyId ||
                        row.value("sourceAutoFlexId").toInt(-1)!=found->id) continue;
                    if(!imported.isEmpty())throw std::runtime_error("同一构件生成了多个模态缩减文件，请检查接口设置。");
                    imported=row;
                }
                if(imported.value("mnfFile").toString().isEmpty())
                    throw std::runtime_error("当前柔性体没有对应的缩减文件，请重新检查网格和接口。");
                RigidFlexResult preview;
                if (found->definition.value("modalAnalysisMode").toString() == QLatin1String("ResidualVector")) {
                    motion::utils::MnfParseOptions options;
                    options.include_all_nodes = true;
                    options.include_surface_topology = true;
                    options.include_quadratic_invariants = false;
                    auto mnfData = motion::utils::MotionParserMnf().Parse(imported.value("mnfFile").toString().toUtf8().toStdString(), options);
                    const int resCnt = augmentMnfDataWithResidualVectors(mnfData, *found);
                    preview = makeMnfModePreview(mnfData);
                    if (resCnt > 0) {
                        preview.modalBasis.residualModeCount = resCnt;
                        preview.modalBasis.kind = QStringLiteral("FixedInterface+ResidualVector");
                        preview.modalBasis.diagnostics.append(
                            QStringLiteral("残余矢量模态分析模式：保留 %1 阶固定界面主模态 + %2 阶静力残余矢量模态。")
                                .arg(static_cast<int>(preview.modalBasis.frequenciesHz.size()) - resCnt)
                                .arg(resCnt));
                    }
                } else {
                    if (!readMnfModePreview(imported.value("mnfFile").toString(), preview, error)) return SolveStatus::Failed;
                }
                preview.flexId = found->id;
                preview.bodyId = found->bodyId;
                preview.reducedDynamics = true;
                result = std::move(preview);
                if (callbacks.progress) callbacks.progress(1);
                error.clear();
                return SolveStatus::Completed;
            }
        }
        NativeMotionSystem system;system.sourceInput=&selected;
        // Only the selected mesh and its actual interface frames are needed.
        // No joint parser, controller, transient integration or preload runs.
        const auto& targets=selected.geometry->flexBodies.front().interfaceBodyIds;
        std::set<int> ports(targets.begin(),targets.end());ports.insert(found->bodyId);
        for(const auto& source:selected.bodies)if(ports.count(source.body.id)){
            auto body=std::make_shared<motion::MotionBody>();
            body->SetNameString(std::to_string(source.body.id));
            body->SetPos(motion::MotionVector<>(source.properties.centerMm[0],source.properties.centerMm[1],source.properties.centerMm[2]));
            body->SetBodyFixed(source.body.fixed);
            body->SetMass(source.properties.massKg);
            const auto& inertia=source.properties.inertiaKgM2;
            body->SetInertiaXX(motion::MotionVector<>(inertia[0]*1e6,inertia[1]*1e6,inertia[2]*1e6));
            system.AddBody(body);
        }
        if(callbacks.progress)callbacks.progress(.05);
        auto runtime=buildNativeFlex(system,selected,callbacks,true);
        if(callbacks.stopRequested&&callbacks.stopRequested()){error.clear();return SolveStatus::Stopped;}
        if(runtime.size()!=1)throw std::runtime_error("模态检查没有生成所选网格的有效基。");
        const auto& source=runtime.front();
        RigidFlexResult next;next.flexId=source.id;next.bodyId=source.bodyId;
        next.referenceNodes=source.result.node_x0;next.surfaceTriangles=source.result.surface_tris;
        next.tetrahedra=source.tetrahedra;next.densityKgMm3=source.densityKgMm3;
        next.sourceNodeIds=source.importedNodeIds;
        next.reducedDynamics=source.reducedDynamics;next.modalBasis=source.modalBasis;
        next.interfaceCount=static_cast<int>(source.result.interface_bodies.size());
        next.initialInterfacePoses=source.referenceInterfacePoses;
        next.modeCount=source.result.n_modes;next.psiInternal=source.result.psi_internal;
        next.nodePositions.push_back(next.referenceNodes);next.interfacePoses.push_back(next.initialInterfacePoses);
        if(!validateFlexModes(next,error))return SolveStatus::Failed;
        result=std::move(next);error.clear();if(callbacks.progress)callbacks.progress(1);
        return SolveStatus::Completed;
    }catch(const std::exception& exception){error=QString::fromUtf8(exception.what());}
    catch(...){error=QStringLiteral("真实模态检查失败（未知引擎异常）。");}
    return SolveStatus::Failed;
}

} // namespace MotionOcc
