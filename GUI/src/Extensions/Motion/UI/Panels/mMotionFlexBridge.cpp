#include "mMotionFlexBridge.h"
#include "FemMesh.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMnfPreview.h"
#include <QJsonArray>
#include <QJsonObject>

//【刚柔耦合】AutoFlex 柔性体桥接实现（数据收集 + 引擎构建）
#include "mModelData.h"
#include "mMeshData.h"
#include "mElementFunction.h"
#include "mPhysicalFieldEnum.h"

#include "mMotionAutoFlexManager.h"
#include "mMotionAutoFlex.h"
#include "mMotionJointManager.h"
#include "mMotionJointBase.h"
#include "mMotionJointBasic.h"
#include "mMotionJointPointOnSurface.h"
#include "mMotionJointPointOnCurve.h"
#include "mMotionJointCurveOnCurve.h"
#include "mMotionJointUniversal.h"
#include "mMotionJointScrew.h"
#include "mMotionJointPerpendicular.h"
#include "mMotionJointConstantVelocity.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"
#include "mMotionBodyManager.h"
#include "mMotionBody.h"

#include "MeshEntity.h"
#include "MXGeoSolid.h"
#include "MXMeshParameters.h"
#include "MXMeshTetrahedron.h"
#include "MXMeshVertex.h"
#include "MXMesh.h"
#include "MotionUiHelpers.h"
#include "mFramelessDialog.h"
#include "mGlobalSignals.h"
#include "mViewportModelManager.h"

#include "motion/modal/FlexBodyBuilder.h"
#include "motion/physics/System.h"
#include "motion/physics/Body.h"
#include "motion/physics/Marker.h"
#include "motion/physics/LinkMarkers.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyz.h"
#include "mMotionResultData.h"
#include "mViewportModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/mFlexBodyRender.h"
#include <Eigen/Dense>
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>
#include <array>
#include <set>
#include <fstream>
#include <cmath>
#include <iostream>
#include <map>

using namespace MxFunctions;

namespace mMotionFlexBridge {

// ---------- 材料取值：遍历所有 MaterialClass 找 E/ν/ρ（属性可能挂在任一 class 下） ----------
static bool getMaterialProps(MechModelData::mModelData* modelData, int materialId, double& E, double& nu, double& rho,
                             const std::function<void(const QString&)>& log)
{
    auto& matMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechMaterialData::mMaterialManager>(Physical_Material);
    auto mat = matMgr.getMaterialData(materialId);
    if (!mat)
        return false;

    bool hasE = false, hasNu = false, hasRho = false;
    auto all = mat->getAllProps();
    for (auto itClass = all.constBegin(); itClass != all.constEnd(); ++itClass) {
        const auto& props = itClass.value();
        if (props.contains(MatProp_YoungsModulus) && !hasE) {
            const QVariant v = props.value(MatProp_YoungsModulus);
            if (v.isValid() && v.canConvert<double>()) { E = v.toDouble(); hasE = true; }
        }
        if (props.contains(MatProp_Botson) && !hasNu) {
            const QVariant v = props.value(MatProp_Botson);
            if (v.isValid() && v.canConvert<double>()) { nu = v.toDouble(); hasNu = true; }
        }
        if (props.contains(MatProp_Density) && !hasRho) {
            const QVariant v = props.value(MatProp_Density);
            if (v.isValid() && v.canConvert<double>()) { rho = v.toDouble(); hasRho = true; }
        }
    }
    if (!hasE || !hasNu || !hasRho) {
        log(QString("  [柔性体] 材料 %1 缺少弹性模量/泊松比/密度（E=%2 nu=%3 rho=%4），无法生成柔体")
                .arg(materialId).arg(hasE).arg(hasNu).arg(hasRho));
        return false;
    }
    return true;
}

// ---------- 网格收集：直接按 mPartData::_parteledata 读取目标部件四面体（避免 getAllElements 扫描全模型） ----------
bool collectExistingPartTetraMesh(MechModelData::mModelData* modelData, const std::set<int>& partIds,
                                  std::vector<double>& coords, std::vector<int>& tets,
                                  std::map<int, int>& globalToLocal,
                                  const std::function<void(const QString&)>& log)
{
    const auto emitLog = [&](const QString& msg) {
        if (log)
            log(msg);
    };
    auto meshData = modelData ? MxMotionExt::mxMotionModel(modelData)->getMeshData() : nullptr;
    if (!meshData || partIds.empty())
        return false;
    coords.clear();
    tets.clear();
    globalToLocal.clear();

    bool anyPartFound = false;
    int totalPartElems = 0;
    std::vector<int> emptyMeshParts;
    for (int pid : partIds) {
        mPartData* partData = meshData->getPartData((uint64_t)pid);
        if (!partData)
            continue;
        anyPartFound = true;

        const int nPartElems = partData->_parteledata.currentelenum;
        const int* realIds = partData->_parteledata.realids;
        totalPartElems += std::max(0, nPartElems);
        if (nPartElems <= 0 || !realIds) {
            emptyMeshParts.push_back(pid);
            continue;
        }

        std::vector<double> pCoords;
        std::vector<int> pTets;
        std::vector<int> pGlobalIds;
        std::unordered_map<int, int> pG2L;
        std::vector<int> tetElemIds;
        pCoords.reserve(static_cast<size_t>(nPartElems) * 3);
        pTets.reserve(static_cast<size_t>(nPartElems) * 4);
        pGlobalIds.reserve(static_cast<size_t>(nPartElems));
        pG2L.reserve(static_cast<size_t>(nPartElems));
        tetElemIds.reserve(static_cast<size_t>(nPartElems));

        for (int ei = 0; ei < nPartElems; ++ei) {
            const int eid = realIds[ei];
            if (partData->getMeshTypeByElement(eid) != MxFunctions::MeshType::MeshTet)
                continue;
            auto ns = partData->getNodesByElementId(eid);
            if (ns.size() != 4)
                continue;
            int local[4] = { -1, -1, -1, -1 };
            bool ok = true;
            for (int k = 0; k < 4; ++k) {
                auto found = pG2L.find(ns[k]);
                if (found == pG2L.end()) {
                    const QVector3D p = meshData->getVectorById(ns[k]);
                    if (std::isnan(p.x()) || std::isnan(p.y()) || std::isnan(p.z()))
                        { ok = false; break; }
                    const int idx = (int)(pCoords.size() / 3);
                    pCoords.push_back(p.x()); pCoords.push_back(p.y()); pCoords.push_back(p.z());
                    pGlobalIds.push_back(ns[k]);
                    pG2L.emplace(ns[k], idx);
                    local[k] = idx;
                } else {
                    local[k] = found->second;
                }
            }
            if (!ok)
                continue;
            // 统一校正四面体为右手正雅可比体积 ((p1-p0) x (p2-p0)) . (p3-p0) > 0，确保下游求解与导出面绕序一致
            {
                const double ux = pCoords[3 * local[1]] - pCoords[3 * local[0]];
                const double uy = pCoords[3 * local[1] + 1] - pCoords[3 * local[0] + 1];
                const double uz = pCoords[3 * local[1] + 2] - pCoords[3 * local[0] + 2];
                const double vx = pCoords[3 * local[2]] - pCoords[3 * local[0]];
                const double vy = pCoords[3 * local[2] + 1] - pCoords[3 * local[0] + 1];
                const double vz = pCoords[3 * local[2] + 2] - pCoords[3 * local[0] + 2];
                const double wx = pCoords[3 * local[3]] - pCoords[3 * local[0]];
                const double wy = pCoords[3 * local[3] + 1] - pCoords[3 * local[0] + 1];
                const double wz = pCoords[3 * local[3] + 2] - pCoords[3 * local[0] + 2];
                const double det = (uy * vz - uz * vy) * wx + (uz * vx - ux * vz) * wy + (ux * vy - uy * vx) * wz;
                if (det < 0.0)
                    std::swap(local[1], local[2]);
            }
            pTets.push_back(local[0]); pTets.push_back(local[1]);
            pTets.push_back(local[2]); pTets.push_back(local[3]);
            tetElemIds.push_back(eid);
        }
        if (pTets.empty()) {
            emptyMeshParts.push_back(pid);
            continue;
        }

        // 单个部件内部历史重剖残留碎片自愈：若部件本身包含 K 个三维几何体（Compound 多实体单部件），
        // 则保留最新最大单元 ID 的前 K 个连通分量，避免把合法多实体部件的子实体误判为残留网格剔除
        int expectedSolids = 1;
        try {
            GeoServer::mGeoEngineHandle* geoEngine =
                (modelData && modelData->getGeoEngineDataMgr()) ? &modelData->getGeoEngineDataMgr()->engine() : nullptr;
            const auto ids3D = geoEngine
                ? geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3)
                : getGEOServer.geoCalculate().getAllGeoIDByPart(pid, 3);
            if (!ids3D.empty())
                expectedSolids = static_cast<int>(ids3D.size());
        } catch (...) {
        }

        const int nT = (int)pTets.size() / 4;
        std::vector<int> comp(nT, -1);
        std::vector<std::vector<int>> nodeTets((int)pCoords.size() / 3);
        for (int t = 0; t < nT; ++t)
            for (int k = 0; k < 4; ++k)
                nodeTets[pTets[4 * t + k]].push_back(t);
        struct CompInfo { int id = 0; int maxEid = -1; int size = 0; };
        std::vector<CompInfo> comps;
        int nComp = 0;
        for (int t = 0; t < nT; ++t) {
            if (comp[t] != -1)
                continue;
            std::vector<int> stack{ t };
            comp[t] = nComp;
            int size = 0;
            int maxEid = -1;
            while (!stack.empty()) {
                const int cur = stack.back();
                stack.pop_back();
                ++size;
                maxEid = std::max(maxEid, tetElemIds[cur]);
                for (int k = 0; k < 4; ++k)
                    for (int nb : nodeTets[pTets[4 * cur + k]])
                        if (comp[nb] == -1) { comp[nb] = nComp; stack.push_back(nb); }
            }
            comps.push_back({ nComp, maxEid, size });
            ++nComp;
        }
        const int keepCompCount = std::min(nComp, std::max(1, expectedSolids));
        std::vector<uint8_t> keepComp(static_cast<size_t>(nComp), 1);
        if (nComp > keepCompCount) {
            std::sort(comps.begin(), comps.end(), [](const CompInfo& a, const CompInfo& b) {
                if (a.maxEid != b.maxEid) return a.maxEid > b.maxEid;
                return a.size > b.size;
            });
            std::fill(keepComp.begin(), keepComp.end(), 0);
            int keptElems = 0;
            for (int ci = 0; ci < keepCompCount; ++ci) {
                keepComp[static_cast<size_t>(comps[static_cast<size_t>(ci)].id)] = 1;
                keptElems += comps[static_cast<size_t>(ci)].size;
            }
            emitLog(QString("  [柔性体] 部件 %1（含 %2 个三维体）检测到 %3 个不连通网格片段：保留最新网格 %4 单元，剔除 %5 个残留单元")
                    .arg(pid).arg(expectedSolids).arg(nComp).arg(keptElems).arg(nT - keptElems));
        }

        for (int t = 0; t < nT; ++t) {
            if (!keepComp[static_cast<size_t>(comp[t])])
                continue;
            int mergedLocal[4] = { -1, -1, -1, -1 };
            for (int k = 0; k < 4; ++k) {
                const int pIdx = pTets[4 * t + k];
                const int gid = pGlobalIds[pIdx];
                auto found = globalToLocal.find(gid);
                if (found == globalToLocal.end()) {
                    const int idx = (int)(coords.size() / 3);
                    coords.push_back(pCoords[3 * pIdx]);
                    coords.push_back(pCoords[3 * pIdx + 1]);
                    coords.push_back(pCoords[3 * pIdx + 2]);
                    globalToLocal[gid] = idx;
                    mergedLocal[k] = idx;
                } else {
                    mergedLocal[k] = found->second;
                }
            }
            tets.push_back(mergedLocal[0]); tets.push_back(mergedLocal[1]);
            tets.push_back(mergedLocal[2]); tets.push_back(mergedLocal[3]);
        }
    }

    if (!anyPartFound) {
        emitLog(QString::fromUtf8("  [柔性体] 未找到部件数据（partId=%1）").arg(*partIds.begin()));
        return false;
    }
    if (tets.empty()) {
        emitLog(QString("  [柔性体] 部件 %1 未读取到四面体（单元表 tet=0，部件总单元 %2）")
                .arg(*partIds.begin()).arg(totalPartElems));
        return false;
    }
    if (!emptyMeshParts.empty() && partIds.size() > 1) {
        GeoServer::mGeoEngineHandle* geoEngine =
            (modelData && modelData->getGeoEngineDataMgr()) ? &modelData->getGeoEngineDataMgr()->engine() : nullptr;
        for (int missPid : emptyMeshParts) {
            bool has3DSolid = false;
            try {
                const auto ids3D = geoEngine
                    ? geoEngine->geoCalculate().getAllGeoIDByPart(missPid, 3)
                    : getGEOServer.geoCalculate().getAllGeoIDByPart(missPid, 3);
                has3DSolid = !ids3D.empty();
            } catch (...) {}
            if (has3DSolid) {
                emitLog(QStringLiteral("  [柔性体] 多部件运动体中的三维实体部件 %1 尚未产出四面体单元").arg(missPid));
                return false;
            }
        }
    }
    return true;
}

static bool collectPartTetraMesh(MechModelData::mModelData* modelData, const std::set<int>& partIds,
                                 std::vector<double>& coords, std::vector<int>& tets,
                                 std::map<int, int>& globalToLocal,
                                 const std::function<void(const QString&)>& log)
{
    return collectExistingPartTetraMesh(modelData, partIds, coords, tets, globalToLocal, log);
}

namespace {
    std::map<std::pair<int, int>, double> s_lastMeshedElemSize;
    int s_previewModelId = -1;
    bool s_previewActive = false;
    std::set<int> s_previewShrinkGeoParts;
    std::map<int, bool> s_previewSavedMeshMasks;

    struct PreviewUploadSig {
        int modelId = -1;
        bool isMnf = false;
        int entityOrBodyId = -1;
        int totalElemCount = -1;
        int maxElemId = -1;
        double pose[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
        bool matches(const PreviewUploadSig& rhs) const {
            if (modelId != rhs.modelId || isMnf != rhs.isMnf || entityOrBodyId != rhs.entityOrBodyId
                || totalElemCount != rhs.totalElemCount || maxElemId != rhs.maxElemId)
                return false;
            for (int i = 0; i < 6; ++i) {
                if (std::abs(pose[i] - rhs.pose[i]) > 1e-12)
                    return false;
            }
            return true;
        }
    };
    PreviewUploadSig s_uploadedPreviewSig;

    struct CachedAutoFlexSurface {
        std::set<int> partIds;
        int totalElemCount = -1;
        int maxElemId = -1;
        QVector<QVector3D> nodes;
        QVector<uint32_t> tris;
        QVector<double> halfValues;
    };
    std::map<std::pair<int, int>, CachedAutoFlexSurface> s_autoFlexSurfaceCache;

    struct CachedMnfSurface {
        QString mnfPath;
        qint64 fileSize = -1;
        qint64 mtimeMs = -1;
        std::vector<double> localNodes;
        QVector<QVector3D> identityNodes;
        QVector<uint32_t> tris;
        QVector<double> halfValues;
    };
    std::map<std::pair<int, int>, CachedMnfSurface> s_mnfSurfaceCache;

    void extractOuterSurfaceFast(const std::vector<double>& coords,
                                 const std::vector<int>& tets,
                                 QVector<QVector3D>& outNodes,
                                 QVector<uint32_t>& outTris)
    {
        const int nNodes = static_cast<int>(coords.size() / 3);
        const size_t nTets = tets.size() / 4;
        outNodes.clear();
        outTris.clear();
        if (nNodes < 4 || nTets == 0)
            return;

        outNodes.reserve(nNodes);
        for (int i = 0; i < nNodes; ++i)
            outNodes.push_back(QVector3D(float(coords[3 * i]), float(coords[3 * i + 1]), float(coords[3 * i + 2])));

        struct FaceEntry {
            int k0, k1, k2;
            int o0, o1, o2;
            bool operator<(const FaceEntry& rhs) const {
                if (k0 != rhs.k0) return k0 < rhs.k0;
                if (k1 != rhs.k1) return k1 < rhs.k1;
                return k2 < rhs.k2;
            }
            bool sameKey(const FaceEntry& rhs) const {
                return k0 == rhs.k0 && k1 == rhs.k1 && k2 == rhs.k2;
            }
        };

        std::vector<FaceEntry> faces;
        faces.reserve(nTets * 4);
        const auto pushFace = [&](int a, int b, int c, int opp) {
            const QVector3D& pa = outNodes[a];
            const QVector3D& pb = outNodes[b];
            const QVector3D& pc = outNodes[c];
            const QVector3D& popp = outNodes[opp];
            const QVector3D n = QVector3D::crossProduct(pb - pa, pc - pa);
            if (QVector3D::dotProduct(n, pa - popp) < 0.0f)
                std::swap(b, c);
            int key[3] = { a, b, c };
            if (key[0] > key[1]) std::swap(key[0], key[1]);
            if (key[1] > key[2]) std::swap(key[1], key[2]);
            if (key[0] > key[1]) std::swap(key[0], key[1]);
            faces.push_back({ key[0], key[1], key[2], a, b, c });
        };

        for (size_t t = 0; t < nTets; ++t) {
            const int n0 = tets[4 * t], n1 = tets[4 * t + 1], n2 = tets[4 * t + 2], n3 = tets[4 * t + 3];
            if (n0 < 0 || n1 < 0 || n2 < 0 || n3 < 0 || n0 >= nNodes || n1 >= nNodes || n2 >= nNodes || n3 >= nNodes)
                continue;
            pushFace(n0, n1, n2, n3);
            pushFace(n0, n1, n3, n2);
            pushFace(n0, n2, n3, n1);
            pushFace(n1, n2, n3, n0);
        }

        std::sort(faces.begin(), faces.end());
        outTris.reserve(static_cast<int>(faces.size() / 2));
        for (size_t i = 0; i < faces.size(); ) {
            size_t j = i + 1;
            while (j < faces.size() && faces[i].sameKey(faces[j]))
                ++j;
            if (j - i == 1) {
                outTris.push_back(static_cast<uint32_t>(faces[i].o0));
                outTris.push_back(static_cast<uint32_t>(faces[i].o1));
                outTris.push_back(static_cast<uint32_t>(faces[i].o2));
            }
            i = j;
        }
    }

    void computePartElemSignature(mMeshData* meshData, const std::set<int>& partIds, int& outTotalCount, int& outMaxEid)
    {
        outTotalCount = 0;
        outMaxEid = -1;
        if (!meshData)
            return;
        for (int pid : partIds) {
            mPartData* pd = meshData->getPartData((uint64_t)pid);
            if (!pd || pd->_parteledata.currentelenum <= 0 || !pd->_parteledata.realids)
                continue;
            const int n = pd->_parteledata.currentelenum;
            outTotalCount += n;
            outMaxEid = std::max(outMaxEid, pd->_parteledata.realids[n - 1]);
            outMaxEid = std::max(outMaxEid, pd->_parteledata.realids[0]);
        }
    }

    bool partHasActualMeshElements(mMeshData* meshData, int pid)
    {
        if (!meshData)
            return false;
        mPartData* pd = meshData->getPartData(static_cast<uint64_t>(pid));
        return pd && pd->_parteledata.currentelenum > 0;
    }

    glm::mat4 makePartShrinkMatrix(const QVector3D& anchor)
    {
        glm::mat4 shrink(1e-7f);
        shrink[3] = glm::vec4(anchor.x(), anchor.y(), anchor.z(), 1.0f);
        return shrink;
    }

    void restorePreviewGeoParts()
    {
        if (s_previewShrinkGeoParts.empty() && s_previewSavedMeshMasks.empty())
            return;
        MechPreData::mViewportModel* targetVm = nullptr;
        if (s_previewModelId >= 0)
            targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(s_previewModelId);
        if (!targetVm)
            targetVm = getCVM;
        if (targetVm) {
            if (!s_previewShrinkGeoParts.empty() && targetVm->getPreRenderWidget() && targetVm->getPreRenderWidget()->getPreRender()) {
                auto preRender = targetVm->getPreRenderWidget()->getPreRender();
                for (int pid : s_previewShrinkGeoParts)
                    preRender->setModelMat(pid, glm::mat4(1.0f));
                preRender->updateModelMatrix();
            }
            if (!s_previewSavedMeshMasks.empty() && targetVm->getModelData() && targetVm->getModelData()->getMeshData()) {
                auto* meshData = targetVm->getModelData()->getMeshData();
                bool meshMaskChanged = false;
                for (const auto& kv : s_previewSavedMeshMasks) {
                    const int pid = kv.first;
                    const bool origMeshMask = kv.second;
                    if (meshData->getMeshPartMask(pid) != origMeshMask) {
                        meshData->setMeshPartMask(pid, origMeshMask);
                        meshMaskChanged = true;
                    }
                }
                if (meshMaskChanged)
                    targetVm->updateAllMeshModelOperate(mxr::ShowOnePart);
            }
        }
        s_previewShrinkGeoParts.clear();
        s_previewSavedMeshMasks.clear();
        s_previewModelId = -1;
    }

    // 零 VBO 重打包切换预览隐藏：几何部件通过 GPU 部件矩阵缩至微点隐藏（避免 200+ 部件模型全量 mergePartGeometry 卡顿），
    // 有限元网格层仅在部件确实存在体网格单元时才切换 MeshPartMask。
    void applyPreviewPartMasks(MechModelData::mModelData* modelData, const std::set<int>& targetPartIds, const QVector3D& shrinkAnchor)
    {
        if (!modelData || !modelData->getMeshData() || !getCVM)
            return;
        const int modelId = modelData->getModelDataID();
        if (s_previewModelId != -1 && s_previewModelId != modelId)
            restorePreviewGeoParts();

        auto* meshData = modelData->getMeshData();
        auto preRender = getCVM->getPreRenderWidget() ? getCVM->getPreRenderWidget()->getPreRender() : nullptr;
        bool matDirty = false;
        bool meshShowChanged = false;
        bool meshHideChanged = false;

        // 1. 恢复不再处于本次预览目标集合内的旧部件
        for (auto it = s_previewShrinkGeoParts.begin(); it != s_previewShrinkGeoParts.end(); ) {
            const int pid = *it;
            if (targetPartIds.count(pid) == 0) {
                if (preRender) {
                    preRender->setModelMat(pid, glm::mat4(1.0f));
                    matDirty = true;
                }
                it = s_previewShrinkGeoParts.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = s_previewSavedMeshMasks.begin(); it != s_previewSavedMeshMasks.end(); ) {
            const int pid = it->first;
            if (targetPartIds.count(pid) == 0) {
                const bool origMesh = it->second;
                if (meshData->getMeshPartMask(pid) != origMesh) {
                    meshData->setMeshPartMask(pid, origMesh);
                    meshShowChanged = true;
                }
                it = s_previewSavedMeshMasks.erase(it);
            } else {
                ++it;
            }
        }

        // 2. 隐藏本次进入预览的部件几何（GPU 矩阵极速隐藏）与实际存在的底层 FEA 网格层
        const glm::mat4 shrinkMat = makePartShrinkMatrix(shrinkAnchor);
        for (int pid : targetPartIds) {
            if (preRender && !meshData->getGeoPartMask(pid)) {
                s_previewShrinkGeoParts.insert(pid);
                preRender->setModelMat(pid, shrinkMat);
                matDirty = true;
            }
            if (partHasActualMeshElements(meshData, pid)) {
                if (s_previewSavedMeshMasks.find(pid) == s_previewSavedMeshMasks.end())
                    s_previewSavedMeshMasks[pid] = meshData->getMeshPartMask(pid);
                if (!meshData->getMeshPartMask(pid)) {
                    meshData->setMeshPartMask(pid, true);
                    meshHideChanged = true;
                }
            }
        }

        s_previewModelId = (s_previewShrinkGeoParts.empty() && s_previewSavedMeshMasks.empty()) ? -1 : modelId;

        if (matDirty && preRender)
            preRender->updateModelMatrix();
        if (meshShowChanged)
            getCVM->updateAllMeshModelOperate(mxr::ShowOnePart);
        else if (meshHideChanged)
            getCVM->updateAllMeshModelOperate(mxr::HideOnePart);
    }

    // 对齐底座 mMeshThread::slot_createMeshByPartId：彻底删除目标部件旧网格并复位几何体/面/边 NoMesh 状态与全局编号水位线
    void prepareCleanMeshEntityForParts(MechModelData::mModelData* modelData,
                                        mMeshData* meshData,
                                        const std::set<int>& partIds,
                                        const std::set<int>& solidGeoIds)
    {
        if (!meshData)
            return;
        MeshEntity* entity = meshData->getMeshEntity();
        for (int pid : partIds) {
            const QString partName = meshData->getPartNameByPartId(pid);
            if (!partName.isEmpty())
                meshData->deleteMeshPart(partName);
        }
        if (entity && !solidGeoIds.empty()) {
            std::set<int> solidFaceIds, solidEdgeIds;
            for (int sid : solidGeoIds) {
                auto itSolid = entity->m_idToGSolid.find(sid);
                if (itSolid == entity->m_idToGSolid.end() || !itSolid->second)
                    continue;
                MXGeoSolid* solid = itSolid->second;
                solid->reset_nomesh_status();
                solid->setMeshStatic(NoMesh);
                for (auto* face : solid->getface()) {
                    if (!face) continue;
                    solidFaceIds.insert(face->getGeoTag());
                    face->setMeshStatic(NoMesh);
                    for (auto* edge : face->getEdgesOfGeoFaces()) {
                        if (!edge) continue;
                        solidEdgeIds.insert(edge->getGeoTag());
                        edge->setMeshStatic(NoMesh);
                    }
                }
            }
            if (!solidFaceIds.empty() || !solidEdgeIds.empty())
                meshData->deleteElementByGeoSolid(solidGeoIds, solidFaceIds, solidEdgeIds);
        }
        // 同步全局节点/单元编号水位线（对齐 mMeshThread.cpp 全部剖分入口，防止删网格后重剖节点号撞车）
        MXMeshParameters* params = MXMeshParameters::getInstance();
        params->_meshOrder = 1;
        const int maxN = std::max(0, meshData->getMaxNodeId());
        const int maxE = std::max(0, meshData->getMaxEleId());
        if (maxN == 0)
            params->_nodeNum = 0;
        else if (maxN > params->_nodeNum)
            params->_nodeNum = maxN;
        params->_elementNum = maxE;

        if (modelData) {
            const int modelId = modelData->getModelDataID();
            for (int pid : partIds)
                s_lastMeshedElemSize.erase({ modelId, pid });
            invalidateFlexPreviewCache(modelId, -1);
        }
    }

    std::set<int> collectSolidGeoIdsForParts(MechModelData::mModelData* modelData, const std::set<int>& partIds)
    {
        std::set<int> solidGeoIds;
        GeoServer::mGeoEngineHandle* geoEngine =
            (modelData && modelData->getGeoEngineDataMgr()) ? &modelData->getGeoEngineDataMgr()->engine() : nullptr;
        for (int partId : partIds) {
            std::vector<int> ids3D = geoEngine
                ? geoEngine->geoCalculate().getAllGeoIDByPart(partId, 3)
                : getGEOServer.geoCalculate().getAllGeoIDByPart(partId, 3);
            for (int g : ids3D)
                solidGeoIds.insert(g);
        }
        return solidGeoIds;
    }

    // 异步导入 STEP 后底座按分片 QTimer 向 MeshEntity::m_idToGSolid 注册实体；若在主线程立即触发剖分，等待其排空就绪。
    void waitForMeshEntitySolidsReady(MeshEntity* entity, const std::set<int>& solidIds)
    {
        if (!entity || solidIds.empty() || !qApp || QThread::currentThread() != qApp->thread())
            return;
        auto allRegistered = [&]() {
            for (int sid : solidIds) {
                if (entity->m_idToGSolid.find(sid) == entity->m_idToGSolid.end() || !entity->m_idToGSolid[sid])
                    return false;
            }
            return true;
        };
        if (allRegistered())
            return;
        QElapsedTimer waitTimer;
        waitTimer.start();
        while (!allRegistered() && waitTimer.elapsed() < 3000)
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
    }

    // 底座的几何网格代理可能保留了装配变换前的顶点分量，而边和面的求值在世界坐标系。
    // 用同一模型的 CAD 拓扑 ID 批量校准本次剖分的端点，含共用顶点及闭合曲线的接缝。
    bool synchronizeMeshVertexPositions(MeshEntity* entity, const std::set<int>& solidIds,
                                        const std::function<void(const QString&)>& log) try
    {
        std::map<GeoServer::mGeoEngineHandle*, std::set<MXGeoPoint*>> verticesByEngine;
        for (int id : solidIds) {
            const auto it = entity->m_idToGSolid.find(id);
            if (it == entity->m_idToGSolid.end() || !it->second || !it->second->engine())
                continue;
            auto& vertices = verticesByEngine[it->second->engine()];
            for (auto* face : it->second->getface()) {
                if (!face) continue;
                for (auto* edge : face->getEdgesOfGeoFaces()) {
                    if (!edge || !edge->engineAttached()) continue;
                    for (auto* vertex : {edge->getBeginVertex(), edge->getEndVertex()})
                        if (vertex) vertices.insert(vertex);
                }
            }
        }
        // 先读取并校验全部 CAD 数据，再修改代理；失败时保留已建网格。
        std::vector<std::pair<MXGeoPoint*, QVector3D>> corrections;
        for (const auto& group : verticesByEngine) {
            std::set<int> tags;
            for (auto* vertex : group.second)
                tags.insert(vertex->getGeoTag());
            if (tags.empty()) continue;
            std::map<int, QVector3D> positions;
            for (const auto& attr : group.first->geoCalculate().CalculateVertexAttr({tags.begin(), tags.end()}))
                positions.emplace(attr.id, attr.m_coor);
            for (auto* vertex : group.second) {
                const auto found = positions.find(vertex->getGeoTag());
                if (found == positions.end() || !std::isfinite(found->second.x()) ||
                    !std::isfinite(found->second.y()) || !std::isfinite(found->second.z())) {
                    log(QStringLiteral("  [柔性体] 未取得 CAD 顶点 %1 的有效装配坐标。").arg(vertex->getGeoTag()));
                    return false;
                }
                if (QVector3D(vertex->x(), vertex->y(), vertex->z()) != found->second)
                    corrections.emplace_back(vertex, found->second);
            }
        }
        for (const auto& correction : corrections) {
            auto* vertex = correction.first;
            const auto& world = correction.second;
            // CAD 属性以 float 返回，已一致的分量保留其原始双精度值。
            const auto coordinate = [](double old, float cad) { return static_cast<float>(old) == cad ? old : double(cad); };
            vertex->set_xyz(coordinate(vertex->x(), world.x()), coordinate(vertex->y(), world.y()),
                            coordinate(vertex->z(), world.z()));
        }
        return true;
    } catch (const std::exception& e) {
        log(QStringLiteral("  [柔性体] 读取 CAD 顶点装配坐标失败：%1").arg(QString::fromUtf8(e.what())));
        return false;
    } catch (...) {
        log(QStringLiteral("  [柔性体] 读取 CAD 顶点装配坐标失败。"));
        return false;
    }

    void configureAdaptiveMeshSizes(MechModelData::mModelData* modelData,
                                    MeshEntity* entity,
                                    const std::set<int>& partIds,
                                    double elementSize,
                                    const std::function<void(const QString&)>& emitLog)
    {
        const bool standard = (elementSize > 0.0 && elementSize < 1.0e8 && std::isfinite(elementSize));
        entity->setMeshPattern(standard ? MeshEntity::MeshPattern::STANDRAD_MESHING
                                        : MeshEntity::MeshPattern::AUTOMATED_MESHING);

        GeoServer::mGeoEngineHandle* geoEngine =
            (modelData && modelData->getGeoEngineDataMgr()) ? &modelData->getGeoEngineDataMgr()->engine() : nullptr;

        // 仅对本次目标柔体所属的 3D 实体设置剖分尺寸，严禁调用全局 setPreMeshSize(3, ...) 遍历全机数百个无关部件！
        const std::set<int> targetSolids = collectSolidGeoIdsForParts(modelData, partIds);
        if (standard) {
            for (int sid : targetSolids) {
                auto itS = entity->m_idToGSolid.find(sid);
                if (itS != entity->m_idToGSolid.end() && itS->second)
                    MeshEntity::setPreMeshSizeOnGeoSolid(itS->second, elementSize, true);
            }
        }
        if (!geoEngine)
            return;

        // 多几何体大小悬殊时同步参考 MeshEntity 单体默认推荐尺寸，细小附体按各自几何实体尺度加密
        std::map<int, double> solidRecommended;
        if (targetSolids.size() > 1) {
            try {
                std::vector<int> solidVec(targetSolids.begin(), targetSolids.end());
                std::vector<double> defSizes;
                bool sizeDiff = false;
                entity->calculateDefaultMeshsizeBaseAttributeForSolidMesh(solidVec, defSizes, sizeDiff);
                if (sizeDiff && defSizes.size() == solidVec.size()) {
                    for (std::size_t k = 0; k < solidVec.size(); ++k)
                        if (defSizes[k] > 1e-3 && std::isfinite(defSizes[k]))
                            solidRecommended[solidVec[k]] = defSizes[k];
                }
            } catch (...) {
            }
        }

        for (int partId : partIds) {
            try {
                const auto solidIds = geoEngine->geoCalculate().getAllGeoIDByPart(partId, 3);
                if (solidIds.empty())
                    continue;
                const auto bb = geoEngine->geoCalculate().getBoundingBox(partId);
                double dims[3] = {
                    std::abs(double(bb.second.x()) - double(bb.first.x())),
                    std::abs(double(bb.second.y()) - double(bb.first.y())),
                    std::abs(double(bb.second.z()) - double(bb.first.z()))
                };
                std::sort(std::begin(dims), std::end(dims));
                if (!(dims[0] > 1e-3) || !std::isfinite(dims[0]) || !std::isfinite(dims[2]))
                    continue;
                // 细销轴/薄壁件自适应限幅：最小厚度方向至少保证 ~3 个单元尺度，杜绝圆柱销表面三角网格自交重叠导致三维剖分 0 单元
                const double safeMaxForPart = std::max(std::max(0.4, 0.03 * dims[2]), 0.34 * dims[0]);
                const double baseSize = standard ? elementSize : std::max(1.0, 0.12 * dims[2]);
                double minApplied = baseSize;
                for (int sid : solidIds) {
                    double sidTarget = safeMaxForPart;
                    auto itRec = solidRecommended.find(sid);
                    if (itRec != solidRecommended.end())
                        sidTarget = std::min(sidTarget, std::max({0.4, 0.02 * dims[2], itRec->second}));
                    if (sidTarget < baseSize - 1e-6) {
                        if (!standard)
                            entity->setMeshPattern(MeshEntity::MeshPattern::STANDRAD_MESHING);
                        auto itS = entity->m_idToGSolid.find(sid);
                        if (itS != entity->m_idToGSolid.end() && itS->second)
                            MeshEntity::setPreMeshSizeOnGeoSolid(itS->second, sidTarget, true);
                        minApplied = std::min(minApplied, sidTarget);
                    }
                }
                if (minApplied < baseSize - 1e-6 && emitLog) {
                    emitLog(QStringLiteral("  [柔性体] 细小部件 %1（最小尺度 %2 mm）自动加密局部剖分尺寸至 %3 mm")
                                .arg(partId).arg(dims[0], 0, 'f', 2).arg(minApplied, 0, 'f', 2));
                }
            } catch (...) {
            }
        }
    }

    class TetraMeshWorkerThread final : public QThread
    {
    public:
        TetraMeshWorkerThread(mMeshData* meshData,
                              MeshEntity* entity,
                              std::set<int> solidGeoIds,
                              std::unordered_map<uint, MeshShapeType> shapeMap,
                              QObject* parent = nullptr)
            : QThread(parent)
            , m_meshData(meshData)
            , m_entity(entity)
            , m_solidGeoIds(std::move(solidGeoIds))
            , m_shapeMap(std::move(shapeMap))
        {}

        QString errorText;

    protected:
        void run() override
        {
            try {
                auto mesh = std::make_shared<MXMesh>();
                mesh->saveMeshShape(3, m_shapeMap);
                mesh->setMeshData(m_meshData);
                mesh->MXMeshInterface(3, m_entity, m_solidGeoIds, {});
            } catch (const std::exception& e) {
                errorText = QString::fromUtf8(e.what());
            } catch (...) {
                errorText = QStringLiteral("四面体网格剖分引擎内部异常");
            }
        }

    private:
        mMeshData* m_meshData = nullptr;
        MeshEntity* m_entity = nullptr;
        std::set<int> m_solidGeoIds;
        std::unordered_map<uint, MeshShapeType> m_shapeMap;
    };
}

void invalidateFlexPreviewCache(int modelId, int bodyId)
{
    s_uploadedPreviewSig = PreviewUploadSig{};
    if (modelId < 0) {
        s_autoFlexSurfaceCache.clear();
        s_lastMeshedElemSize.clear();
        return;
    }
    if (bodyId < 0) {
        for (auto it = s_autoFlexSurfaceCache.begin(); it != s_autoFlexSurfaceCache.end(); ) {
            if (it->first.first == modelId)
                it = s_autoFlexSurfaceCache.erase(it);
            else
                ++it;
        }
        for (auto it = s_lastMeshedElemSize.begin(); it != s_lastMeshedElemSize.end(); ) {
            if (it->first.first == modelId)
                it = s_lastMeshedElemSize.erase(it);
            else
                ++it;
        }
    } else {
        s_autoFlexSurfaceCache.erase({ modelId, bodyId });
    }
}

void cacheMnfSurfacePreview(int modelId, int mnfEntityId, const QString& resolvedMnfPath,
                            const std::vector<double>& localRefNodes, const std::vector<int>& surfaceTris)
{
    if (modelId < 0 || mnfEntityId < 0 || localRefNodes.size() < 9 || surfaceTris.size() < 3)
        return;
    s_uploadedPreviewSig = PreviewUploadSig{};
    const int nNodes = static_cast<int>(localRefNodes.size() / 3);
    CachedMnfSurface entry;
    entry.mnfPath = resolvedMnfPath;
    if (!resolvedMnfPath.isEmpty()) {
        const QFileInfo fi(resolvedMnfPath);
        if (fi.exists()) {
            entry.fileSize = fi.size();
            entry.mtimeMs = fi.lastModified().toMSecsSinceEpoch();
        }
    }
    entry.localNodes = localRefNodes;
    entry.identityNodes.reserve(nNodes);
    for (int i = 0; i < nNodes; ++i) {
        entry.identityNodes.push_back(QVector3D(
            static_cast<float>(localRefNodes[3 * i]),
            static_cast<float>(localRefNodes[3 * i + 1]),
            static_cast<float>(localRefNodes[3 * i + 2])));
    }
    entry.tris.reserve(static_cast<int>(surfaceTris.size()));
    for (int idx : surfaceTris) {
        if (idx >= 0 && idx < nNodes)
            entry.tris.push_back(static_cast<uint32_t>(idx));
    }
    if (entry.tris.size() < 3)
        return;
    entry.halfValues.fill(0.5, nNodes);
    s_mnfSurfaceCache[{ modelId, mnfEntityId }] = std::move(entry);
}

void invalidateMnfSurfacePreview(int modelId, int mnfEntityId)
{
    s_uploadedPreviewSig = PreviewUploadSig{};
    if (modelId < 0) {
        s_mnfSurfaceCache.clear();
        return;
    }
    if (mnfEntityId < 0) {
        for (auto it = s_mnfSurfaceCache.begin(); it != s_mnfSurfaceCache.end(); ) {
            if (it->first.first == modelId)
                it = s_mnfSurfaceCache.erase(it);
            else
                ++it;
        }
    } else {
        s_mnfSurfaceCache.erase({ modelId, mnfEntityId });
    }
}

void cleanPartsTetraMesh(MechModelData::mModelData* modelData, const std::set<int>& partIds, bool updateViewport)
{
    if (!modelData || partIds.empty())
        return;
    auto* meshData = MxMotionExt::mxMotionModel(modelData)->getMeshData();
    if (!meshData)
        return;

    const int modelId = modelData->getModelDataID();
    if (s_previewModelId == modelId) {
        for (int pid : partIds) {
            if (s_previewShrinkGeoParts.count(pid) > 0 || s_previewSavedMeshMasks.count(pid) > 0) {
                clearFlexBodyPreview();
                break;
            }
        }
    }

    const std::set<int> solidGeoIds = collectSolidGeoIdsForParts(modelData, partIds);
    prepareCleanMeshEntityForParts(modelData, meshData, partIds, solidGeoIds);

    std::set<int> showGeoPids;
    for (int pid : partIds) {
        if (meshData->getGeoPartMask(pid)) {
            meshData->setGeoPartMask(pid, false);
            showGeoPids.insert(pid);
        }
    }

    if (updateViewport) {
        MechPreData::mViewportModel* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId);
        if (!targetVm && getCVM && getCVM->getModelData() == modelData)
            targetVm = getCVM;
        if (targetVm) {
            targetVm->clearPick();
            if (!showGeoPids.empty())
                targetVm->updateAllGeoModelOperate(mxr::ShowOnePart, showGeoPids);
            targetVm->updateAllMeshModelOperate(mxr::DeleteOnePart);
        }
    }
}

void cleanBodyTetraMeshIfUnused(MechModelData::mModelData* modelData, int bodyId, int ignoreFlexId)
{
    if (!modelData || bodyId < 0)
        return;
    auto proxy = MxMotionExt::mxMotionModel(modelData);
    auto& relMgr = proxy->getMapRelationManager();
    std::set<int> candidateParts = relMgr.getMapRelation<std::set<int>>(
        { Physical_MotionBody, bodyId }, Physical_Part, MapRelation_None);
    if (candidateParts.empty()) {
        const auto& rec = MxMotionExt::mxMotionRecord(modelData);
        for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
            if (pid > 0) candidateParts.insert(pid);
    }
    if (candidateParts.empty())
        return;

    // 排除仍被同一模型中其他自动柔性体引用的部件
    auto& flexMgr = proxy->getManager<MechMotionData::mMotionAutoFlexManager>(Physical_MotionAutoFlex);
    for (int fid : flexMgr.getAllIDs()) {
        if (fid == ignoreFlexId)
            continue;
        const int otherBodyId = relMgr.getMapRelation<int>(
            { Physical_MotionAutoFlex, fid }, Physical_MotionBody, MapRelation_None);
        if (otherBodyId < 0)
            continue;
        const std::set<int> otherParts = relMgr.getMapRelation<std::set<int>>(
            { Physical_MotionBody, otherBodyId }, Physical_Part, MapRelation_None);
        for (int op : otherParts)
            candidateParts.erase(op);
    }
    invalidateFlexPreviewCache(modelData->getModelDataID(), bodyId);
    if (!candidateParts.empty())
        cleanPartsTetraMesh(modelData, candidateParts, true);
}

bool ensureTetraMesh(MechModelData::mModelData* modelData, const std::set<int>& partIds,
                     double elementSize, const std::function<void(const QString&)>& log,
                     bool forceRemesh)
{
    const auto emitLog = [&](const QString& msg) {
        if (log)
            log(msg);
    };
    if (!modelData || partIds.empty())
        return false;
    auto meshData = MxMotionExt::mxMotionModel(modelData)->getMeshData();
    if (!meshData || !meshData->getMeshEntity())
        return false;

    const int modelId = modelData->getModelDataID();
    bool sizeChanged = false;
    if (elementSize > 0.0) {
        for (int pid : partIds) {
            auto it = s_lastMeshedElemSize.find({ modelId, pid });
            if (it != s_lastMeshedElemSize.end() && std::abs(it->second - elementSize) > 1e-6)
                sizeChanged = true;
        }
    }

    // 已有体网格且未要求按新尺寸重剖时直接复用
    if (!forceRemesh && !sizeChanged) {
        std::vector<double> coords; std::vector<int> tets; std::map<int, int> g2l;
        if (collectExistingPartTetraMesh(modelData, partIds, coords, tets, g2l)) {
            if (elementSize > 0.0) {
                for (int pid : partIds)
                    s_lastMeshedElemSize[{ modelId, pid }] = elementSize;
            }
            return true;
        }
    }

    const std::set<int> solidGeoIds = collectSolidGeoIdsForParts(modelData, partIds);
    if (solidGeoIds.empty()) {
        emitLog(QString("  [柔性体] 部件 %1 无 3D 几何，无法自动生成体网格")
                .arg(partIds.empty() ? -1 : *partIds.begin()));
        return false;
    }

    MeshEntity* entity = meshData->getMeshEntity();
    waitForMeshEntitySolidsReady(entity, solidGeoIds);
    emitLog(QString("  [柔性体] 自动生成体网格（目标尺寸 %1，体 %2 个）...").arg(elementSize).arg(solidGeoIds.size()));
    {
        if (!synchronizeMeshVertexPositions(entity, solidGeoIds, emitLog))
            return false;
        prepareCleanMeshEntityForParts(modelData, meshData, partIds, solidGeoIds);

        std::unordered_map<uint, MeshShapeType> meshShapeMap;
        for (int sid : solidGeoIds)
            meshShapeMap[static_cast<uint>(sid)] = MeshShapeType::TET_MESH;

        configureAdaptiveMeshSizes(modelData, entity, partIds, elementSize, emitLog);

        auto mesh = std::make_shared<MXMesh>();
        mesh->saveMeshShape(3, meshShapeMap);
        mesh->setMeshData(meshData);
        mesh->MXMeshInterface(3, entity, solidGeoIds, {});
        meshData->ensureMesh();

        bool hidAnyMesh = false;
        for (int pid : partIds) {
            if (!meshData->getMeshPartMask(pid)) {
                meshData->setMeshPartMask(pid, true);
                hidAnyMesh = true;
            }
        }
        if (hidAnyMesh && getCVM)
            getCVM->updateAllMeshModelOperate(mxr::HideOnePart);
    }

    std::vector<double> coords; std::vector<int> tets; std::map<int, int> g2l;
    if (!collectExistingPartTetraMesh(modelData, partIds, coords, tets, g2l, emitLog)) {
        emitLog("  [柔性体] 自动体网格生成失败（无四面体产出）——见上方诊断");
        return false;
    }
    emitLog(QString("  [柔性体] 体网格生成完成：节点 %1 / 四面体 %2")
            .arg(coords.size() / 3).arg(tets.size() / 4));
    if (elementSize > 0.0) {
        for (int pid : partIds)
            s_lastMeshedElemSize[{ modelId, pid }] = elementSize;
    }
    invalidateFlexPreviewCache(modelId, -1);
    return true;
}

void ensureTetraMeshAsync(MechModelData::mModelData* modelData,
                          const std::set<int>& partIds,
                          double elementSize,
                          QWidget* parentWidget,
                          const QString& progressTitle,
                          const std::function<void(const QString&)>& log,
                          std::function<void(bool ok)> onFinished,
                          bool forceRemesh)
{
    const auto emitLog = [log](const QString& msg) {
        if (log)
            log(msg);
    };
    const auto finishImmediate = [&onFinished](bool ok) {
        if (onFinished)
            onFinished(ok);
    };

    if (!modelData || partIds.empty()) {
        finishImmediate(false);
        return;
    }
    auto* meshData = MxMotionExt::mxMotionModel(modelData)->getMeshData();
    if (!meshData || !meshData->getMeshEntity()) {
        finishImmediate(false);
        return;
    }

    const int modelId = modelData->getModelDataID();
    bool sizeChanged = false;
    if (elementSize > 0.0) {
        for (int pid : partIds) {
            auto it = s_lastMeshedElemSize.find({ modelId, pid });
            if (it != s_lastMeshedElemSize.end() && std::abs(it->second - elementSize) > 1e-6)
                sizeChanged = true;
        }
    }

    // 已有匹配尺寸的体网格时零延迟直接回调，不弹进度窗、不启动子线程
    if (!forceRemesh && !sizeChanged) {
        std::vector<double> coords; std::vector<int> tets; std::map<int, int> g2l;
        if (collectExistingPartTetraMesh(modelData, partIds, coords, tets, g2l)) {
            if (elementSize > 0.0) {
                for (int pid : partIds)
                    s_lastMeshedElemSize[{ modelId, pid }] = elementSize;
            }
            finishImmediate(true);
            return;
        }
    }

    const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
    if (silentUi) {
        finishImmediate(ensureTetraMesh(modelData, partIds, elementSize, log, forceRemesh));
        return;
    }

    const std::set<int> solidGeoIds = collectSolidGeoIdsForParts(modelData, partIds);
    if (solidGeoIds.empty()) {
        emitLog(QString("  [柔性体] 部件 %1 无 3D 几何，无法自动生成体网格")
                .arg(partIds.empty() ? -1 : *partIds.begin()));
        finishImmediate(false);
        return;
    }

    // 主线程预处理：清旧预览与旧部件网格、复位 NoMesh 状态机与全局编号水位线、配置尺寸参数
    if (s_previewModelId == modelId) {
        for (int pid : partIds) {
            if (s_previewShrinkGeoParts.count(pid) > 0 || s_previewSavedMeshMasks.count(pid) > 0) {
                clearFlexBodyPreview();
                break;
            }
        }
    }
    MeshEntity* entity = meshData->getMeshEntity();
    waitForMeshEntitySolidsReady(entity, solidGeoIds);
    emitLog(QString("  [柔性体] 后台多线程生成体网格（目标尺寸 %1 mm，几何体 %2 个）...")
                .arg(elementSize).arg(solidGeoIds.size()));
    if (!synchronizeMeshVertexPositions(entity, solidGeoIds, emitLog)) {
        finishImmediate(false);
        return;
    }
    prepareCleanMeshEntityForParts(modelData, meshData, partIds, solidGeoIds);

    std::unordered_map<uint, MeshShapeType> meshShapeMap;
    for (int sid : solidGeoIds)
        meshShapeMap[static_cast<uint>(sid)] = MeshShapeType::TET_MESH;

    configureAdaptiveMeshSizes(modelData, entity, partIds, elementSize, emitLog);

    QWidget* hostWin = MxMotionExt::motionDialogParent(parentWidget);
    auto* progressDlg = new MechMainWindow::mFramelessDialog(hostWin);
    progressDlg->setTitleBarCloseOnly(true);
    progressDlg->setWindowTitle(progressTitle.isEmpty() ? QStringLiteral("柔性体网格剖分") : progressTitle);
    progressDlg->setWindowModality(Qt::WindowModal);
    auto* pLay = new QVBoxLayout();
    const int inset = MxFunctions::UiMetrics::windowInset() * 2;
    pLay->setContentsMargins(inset, MxFunctions::UiMetrics::rowGap() * 2, inset, MxFunctions::UiMetrics::rowGap() * 2);
    pLay->setSpacing(MxFunctions::UiMetrics::rowGap() + 2);
    auto* lbl = new QLabel(QStringLiteral("正在后台剖分四面体网格（目标尺寸 %1 mm）...").arg(elementSize, 0, 'g', 6));
    pLay->addWidget(lbl);
    auto* bar = new QProgressBar();
    bar->setRange(0, 0);
    bar->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
    pLay->addWidget(bar);
    progressDlg->setExternalLayout(pLay, true);
    progressDlg->resize(400, 132);
    progressDlg->show();

    emit MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);

    QPointer<MechMainWindow::mFramelessDialog> dlgGuard(progressDlg);
    auto* worker = new TetraMeshWorkerThread(meshData, entity, solidGeoIds, std::move(meshShapeMap), qApp);
    QObject::connect(worker, &QThread::finished, qApp,
        [worker, dlgGuard, modelId, partIds, elementSize, emitLog, onFinished = std::move(onFinished)]() mutable {
            emit MxFunctions::mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
            const QString workerErr = worker->errorText;
            worker->deleteLater();

            if (dlgGuard) {
                dlgGuard->blockSignals(true);
                dlgGuard->close();
                dlgGuard->deleteLater();
            }

            MechModelData::mModelData* liveMd = nullptr;
            MechPreData::mViewportModel* targetVm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId);
            if (targetVm)
                liveMd = targetVm->getModelData();
            if (!liveMd && getCVM && getCVM->getModelData() && getCVM->getModelData()->getModelDataID() == modelId) {
                targetVm = getCVM;
                liveMd = getCVM->getModelData();
            }

            bool ok = false;
            if (workerErr.isEmpty() && liveMd && liveMd->getMeshData()) {
                auto* liveMesh = liveMd->getMeshData();
                // 对齐底座 mMeshPanel::done：回到主线程提交 ensureMesh() 与默认隐藏掩码
                liveMesh->ensureMesh();
                bool hidAnyMesh = false;
                for (int pid : partIds) {
                    if (!liveMesh->getMeshPartMask(pid)) {
                        liveMesh->setMeshPartMask(pid, true);
                        hidAnyMesh = true;
                    }
                }
                if (hidAnyMesh && targetVm)
                    targetVm->updateAllMeshModelOperate(mxr::HideOnePart);

                std::vector<double> coords; std::vector<int> tets; std::map<int, int> g2l;
                ok = collectExistingPartTetraMesh(liveMd, partIds, coords, tets, g2l, emitLog);
                if (ok) {
                    emitLog(QString("  [柔性体] 体网格生成完成：节点 %1 / 四面体 %2")
                                .arg(coords.size() / 3).arg(tets.size() / 4));
                    if (elementSize > 0.0) {
                        for (int pid : partIds)
                            s_lastMeshedElemSize[{ modelId, pid }] = elementSize;
                    }
                    invalidateFlexPreviewCache(modelId, -1);
                } else {
                    emitLog("  [柔性体] 自动体网格生成失败（无四面体产出）——见上方诊断");
                }
            } else if (!workerErr.isEmpty()) {
                emitLog(QString("  [柔性体] 后台剖分异常：%1").arg(workerErr));
            }

            if (onFinished)
                onFinished(ok);
        });
    worker->start();
}

std::vector<double> collectJointAttachPointsGui(MechModelData::mModelData* modelData, int bodyId)
{
    std::vector<double> pts;
    if (!modelData || bodyId < 0)
        return pts;
    auto& jointMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
    auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();
    // 各副类型 origin 的取值链（与 mOMotionJsonFile 的关节导出同款 dynamic_cast 链）
    auto originOf = [](MechMotionData::mMotionJointBase* j) -> QVector3D {
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointBasic*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointPointOnSurface*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointPointOnCurve*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointCurveOnCurve*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointUniversal*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointScrew*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointPerpendicular*>(j)) return v->getOrigin();
        if (auto* v = dynamic_cast<MechMotionData::mMotionJointConstantVelocity*>(j)) return v->getOrigin();
        return QVector3D();
    };
    for (int jid : jointMgr.getAllIDs()) {
        auto* joint = jointMgr.getData(jid);
        if (!joint)
            continue;
        const int actionId = relMgr.getMapRelation<int>({ Physical_MotionJoint, jid }, Physical_MotionBody, MxFunctions::MapRelation_MotionActionBody);
        const int baseId = relMgr.getMapRelation<int>({ Physical_MotionJoint, jid }, Physical_MotionBody, MxFunctions::MapRelation_MotionBaseBody);
        if (actionId != bodyId && baseId != bodyId)
            continue;
        const QVector3D o = originOf(joint);
        bool dup = false;
        for (size_t k = 0; k + 2 < pts.size(); k += 3)
            if (std::abs(pts[k] - o.x()) < 1e-6 && std::abs(pts[k + 1] - o.y()) < 1e-6 && std::abs(pts[k + 2] - o.z()) < 1e-6) { dup = true; break; }
        if (dup)
            continue;
        pts.push_back(o.x());
        pts.push_back(o.y());
        pts.push_back(o.z());
    }
    return pts;
}

namespace {
    bool collectEmbeddedAutoFlexTetraMesh(MechModelData::mModelData* modelData,
                                          int bodyId,
                                          int flexId,
                                          std::vector<double>& coords,
                                          std::vector<int>& tets,
                                          std::map<int, int>& globalToLocal)
    {
        coords.clear();
        tets.clear();
        globalToLocal.clear();
        if (!modelData || (bodyId < 0 && flexId < 0))
            return false;

        const auto& rec = MxMotionExt::mxMotionRecord(modelData);
        QJsonObject def = (flexId >= 0) ? rec.extDoc.entity(QStringLiteral("autoFlexBodies"), flexId) : QJsonObject{};
        if (def.isEmpty() && bodyId >= 0) {
            for (const auto& val : rec.extDoc.collection(QStringLiteral("autoFlexBodies"))) {
                const QJsonObject obj = val.toObject();
                if (obj.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId) {
                    def = obj;
                    break;
                }
            }
        }
        if (def.isEmpty())
            return false;

        const QString meshFile = def.value(QStringLiteral("meshFile")).toString().trimmed();
        if (!meshFile.isEmpty()) {
            MotionOcc::FemMesh parsed;
            QString err;
            if (MotionOcc::readNetgenMesh(rec.extDoc.assetPath(meshFile), MotionOcc::MeshKind::Volume, parsed, err)
                && !parsed.nodes.empty() && !parsed.tetrahedra.empty()) {
                coords.reserve(parsed.nodes.size() * 3);
                for (std::size_t i = 0; i < parsed.nodes.size(); ++i) {
                    coords.push_back(parsed.nodes[i][0]);
                    coords.push_back(parsed.nodes[i][1]);
                    coords.push_back(parsed.nodes[i][2]);
                    globalToLocal[static_cast<int>(i) + 1] = static_cast<int>(i);
                }
                tets.reserve(parsed.tetrahedra.size() * 4);
                for (const auto& tet : parsed.tetrahedra) {
                    for (int k = 0; k < 4; ++k)
                        tets.push_back(static_cast<int>(tet[k]));
                }
                return true;
            }
        }

        const QJsonObject meshObj = def.value(QStringLiteral("mesh")).toObject();
        const QJsonArray nodesArr = meshObj.value(QStringLiteral("nodes")).toArray();
        const QJsonArray tetsArr = meshObj.value(QStringLiteral("tetrahedra")).toArray();
        if (nodesArr.isEmpty() || tetsArr.isEmpty())
            return false;

        coords.reserve(static_cast<std::size_t>(nodesArr.size()) * 3);
        for (const auto& nv : nodesArr) {
            double x = NAN, y = NAN, z = NAN;
            if (nv.isArray()) {
                const QJsonArray na = nv.toArray();
                if (na.size() >= 3) {
                    x = na[0].toDouble(NAN);
                    y = na[1].toDouble(NAN);
                    z = na[2].toDouble(NAN);
                }
            } else if (nv.isObject()) {
                const QJsonObject no = nv.toObject();
                x = no.value(QStringLiteral("x")).toDouble(NAN);
                y = no.value(QStringLiteral("y")).toDouble(NAN);
                z = no.value(QStringLiteral("z")).toDouble(NAN);
            }
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
                coords.clear();
                return false;
            }
            coords.push_back(x);
            coords.push_back(y);
            coords.push_back(z);
        }

        const int nNodes = static_cast<int>(coords.size() / 3);
        tets.reserve(static_cast<std::size_t>(tetsArr.size()) * 4);
        for (const auto& tv : tetsArr) {
            const QJsonArray ta = tv.toArray();
            if (ta.size() != 4)
                continue;
            const int i0 = ta[0].toInt(-1), i1 = ta[1].toInt(-1), i2 = ta[2].toInt(-1), i3 = ta[3].toInt(-1);
            if (i0 < 0 || i1 < 0 || i2 < 0 || i3 < 0 || i0 >= nNodes || i1 >= nNodes || i2 >= nNodes || i3 >= nNodes)
                continue;
            tets.push_back(i0);
            tets.push_back(i1);
            tets.push_back(i2);
            tets.push_back(i3);
        }
        if (nNodes < 4 || tets.size() < 4) {
            coords.clear();
            tets.clear();
            return false;
        }

        const QJsonArray nodeIdsArr = meshObj.value(QStringLiteral("nodeIds")).toArray();
        if (nodeIdsArr.size() == nNodes) {
            for (int i = 0; i < nNodes; ++i)
                globalToLocal[nodeIdsArr[i].toInt(i + 1)] = i;
        } else {
            for (int i = 0; i < nNodes; ++i)
                globalToLocal[i + 1] = i;
        }
        return true;
    }
}

bool collectBodyTetraMesh(MechModelData::mModelData* modelData, const std::set<int>& partIds,
                          double elementSize,
                          std::vector<double>& coords, std::vector<int>& tets,
                          std::map<int, int>& globalToLocal,
                          const std::function<void(const QString&)>& log,
                          int fallbackBodyId,
                          int fallbackFlexId)
{
    if (!partIds.empty()) {
        if (collectPartTetraMesh(modelData, partIds, coords, tets, globalToLocal, log))
            return true;
        if (ensureTetraMesh(modelData, partIds, elementSize, log)
            && collectPartTetraMesh(modelData, partIds, coords, tets, globalToLocal, log))
            return true;
    }
    return collectEmbeddedAutoFlexTetraMesh(modelData, fallbackBodyId, fallbackFlexId, coords, tets, globalToLocal);
}

std::vector<FlexInput> collectFlexInputs(motion::MotionSystem* sys, MechModelData::mModelData* modelData,
                                         const std::function<void(const QString&)>& log)
{
    std::vector<FlexInput> result;
    if (!modelData)
        return result;

    auto& flexMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionAutoFlexManager>(Physical_MotionAutoFlex);
    auto& bodyMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
    auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();

    for (int flexId : flexMgr.getAllIDs()) {
        auto* flex = flexMgr.getData(flexId);
        if (!flex || !flex->isEnabled())
            continue;

        FlexInput in;
        in.flexId = flexId;
        in.name = flex->getName();
        in.modeCount = flex->getModeCount();
        in.connectionRadius = flex->getConnectionRadius();
        //【面板直通】阻尼/截断频率（引擎 FlexBodyBuilder 同名参数）
        in.dampingType = static_cast<int>(flex->getDampingType());
        in.modalDampingRatio = flex->getModalDampingRatio();
        in.rayleighAlpha = flex->getRayleighMass();
        in.rayleighBeta = flex->getRayleighStiffness();
        in.freqCutoff = flex->getFreqCutoff();

        // 目标刚体（一对一无 role 映射）
        in.bodyId = relMgr.getMapRelation<int>({ Physical_MotionAutoFlex, flexId }, Physical_MotionBody, MapRelation_None);
        if (in.bodyId < 0) {
            in.error = "未设置目标刚体";
            result.push_back(in);
            continue;
        }
        if (auto* body = bodyMgr.getData(in.bodyId))
            in.bodyFixed = body->getIsFixed();

        // 材料：取值失败/无材料 → 内置钢回退（多体形态无材料模块，与质量补算同口径）
        if (!getMaterialProps(modelData, flex->getMaterialId(), in.E, in.nu, in.rho,
                              [](const QString&) {})) {
            in.E = 2.1e5; in.nu = 0.3; in.rho = 7.85e-6;  // MPa / - / kg/mm³
            log(QString("  [柔性体] %1：材料 %2 缺有效属性，使用内置钢（E=2.1e5 MPa, nu=0.3, rho=7.85e-6 kg/mm³）")
                    .arg(flex->getName()).arg(flex->getMaterialId()));
        }
        //【单位制】引擎 mm 模型自洽制为 (mm, tonne, s)：密度 kg/mm³ → tonne/mm³（÷1000）。
        // 不换算则特征频率低 √1000≈31.6 倍（实测 12x12x200 钢悬臂梁 250.7 Hz → 39.9 Hz）
        in.rho /= 1000.0;

        // 几何：body → part 两跳（若无 CAD 体网格，则回退读取 JSON 内嵌体网格）
        std::set<int> partIds = relMgr.getMapRelation<std::set<int>>({ Physical_MotionBody, in.bodyId }, Physical_Part, MapRelation_None);
        std::map<int, int> globalToLocal;
        if (!collectBodyTetraMesh(modelData, partIds, flex->getElementSize(), in.nodeCoords, in.tetIds, globalToLocal, log,
                                  in.bodyId, flexId)) {
            in.error = "体网格不可用且自动生成失败";
            result.push_back(in);
            continue;
        }
        // 全局节点 ID 表（与 nodeCoords 同序）：mx 导出按界面拾取的模型网格 ID 写出
        in.nodeGlobalIds.resize(in.nodeCoords.size() / 3, 0);
        for (const auto& kv : globalToLocal)
            if (kv.second >= 0 && kv.second < (int)in.nodeGlobalIds.size())
                in.nodeGlobalIds[kv.second] = kv.first;
        for (int i = 0; i < (int)in.nodeGlobalIds.size(); ++i)
            if (in.nodeGlobalIds[i] <= 0)
                in.nodeGlobalIds[i] = i + 1;

        // 附着点：attachPoints 是网格节点 ID；不在网格里则按坐标找最近节点；
        // 半径>0 时围绕各点球域扩展。全部选中点合并成集合后按体网格面连通分量
        // 分组（同一端面选多点归一组接口；不同端面自然分开）
        const int nNodes = (int)(in.nodeCoords.size() / 3);
        if (!flex->getAttachPoints().isEmpty()) {
            std::set<int> selected;
            for (int ptId : flex->getAttachPoints()) {
                int local = -1;
                auto found = globalToLocal.find(ptId);
                if (found != globalToLocal.end()) {
                    local = found->second;
                } else if (auto* meshData = MxMotionExt::mxMotionModel(modelData)->getMeshData()) {
                    const QVector3D p = meshData->getVectorById(ptId);
                    double bestD2 = 1e300;
                    for (int i = 0; i < nNodes; ++i) {
                        const double dx = in.nodeCoords[3 * i] - p.x();
                        const double dy = in.nodeCoords[3 * i + 1] - p.y();
                        const double dz = in.nodeCoords[3 * i + 2] - p.z();
                        const double d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 < bestD2) { bestD2 = d2; local = i; }
                    }
                    if (local >= 0)
                        log(QString("  [柔性体] %1：附着点 %2 不在网格节点中，已吸附最近节点（距离²=%3）")
                                .arg(flex->getName()).arg(ptId).arg(bestD2, 0, 'g', 4));
                }
                if (local >= 0)
                    selected.insert(local);
            }
            // 仅当用户仅拾取了少量种子节点（<= 4 个）时才按半径做球域扩展；
            // 若 attachPoints 已由 autoAttachFromJoints 或端面批量拾取展开为节点簇，禁止二次叠加半径扩张（避免将半根连杆焊死为刚性块）
            if (in.connectionRadius > 0 && selected.size() <= 4) {
                std::set<int> expanded = selected;
                for (int c : selected) {
                    const double cx = in.nodeCoords[3 * c], cy = in.nodeCoords[3 * c + 1], cz = in.nodeCoords[3 * c + 2];
                    for (int i = 0; i < nNodes; ++i) {
                        const double dx = in.nodeCoords[3 * i] - cx, dy = in.nodeCoords[3 * i + 1] - cy, dz = in.nodeCoords[3 * i + 2] - cz;
                        if (dx * dx + dy * dy + dz * dz <= in.connectionRadius * in.connectionRadius)
                            expanded.insert(i);
                    }
                }
                selected = std::move(expanded);
            }
            // 优先按该刚体关联的运动副铰点就近归组，确保双耳片叉头（U型耳座两侧不连通耳片）归入同一个接口主节点；
            // 远离所有运动副的孤立手选端面再按体网格面连通分量分组
            const std::vector<double> guiJointPts = collectJointAttachPointsGui(modelData, in.bodyId);
            if (!selected.empty() && !guiJointPts.empty()) {
                const size_t nJoints = guiJointPts.size() / 3;
                std::vector<std::vector<int>> perJoint(nJoints);
                const double catchR = std::max(in.connectionRadius * 2.5, 30.0);
                const double catchR2 = catchR * catchR;
                std::set<int> remaining;
                for (int v : selected) {
                    const double vx = in.nodeCoords[3 * v], vy = in.nodeCoords[3 * v + 1], vz = in.nodeCoords[3 * v + 2];
                    double bestD2 = catchR2;
                    size_t bestJ = nJoints;
                    for (size_t j = 0; j < nJoints; ++j) {
                        const double dx = vx - guiJointPts[3 * j];
                        const double dy = vy - guiJointPts[3 * j + 1];
                        const double dz = vz - guiJointPts[3 * j + 2];
                        const double d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 <= bestD2) {
                            bestD2 = d2;
                            bestJ = j;
                        }
                    }
                    if (bestJ < nJoints)
                        perJoint[bestJ].push_back(v);
                    else
                        remaining.insert(v);
                }
                for (auto& g : perJoint) {
                    if (!g.empty()) {
                        std::sort(g.begin(), g.end());
                        in.attachGroups.push_back(std::move(g));
                    }
                }
                selected = std::move(remaining);
            }
            // 剩余未匹配运动副的手选节点按体网格面连通分量分组（共享四面体面且都在集合内的节点连通）
            if (!selected.empty()) {
                std::map<std::array<int, 3>, int> faceCount;
                for (size_t t = 0; t + 3 < in.tetIds.size(); t += 4) {
                    const int a = in.tetIds[t], b = in.tetIds[t + 1], c = in.tetIds[t + 2], d = in.tetIds[t + 3];
                    for (auto f : { std::array<int, 3>{a, b, c}, {a, b, d}, {a, c, d}, {b, c, d} }) {
                        std::sort(f.begin(), f.end());
                        ++faceCount[f];
                    }
                }
                std::map<int, std::set<int>> adjacent;
                for (const auto& kv : faceCount)
                    for (int a : kv.first)
                        for (int b : kv.first)
                            if (a != b && selected.count(a) && selected.count(b))
                                adjacent[a].insert(b);
                while (!selected.empty()) {
                    std::vector<int> group;
                    std::set<int> pending{ *selected.begin() };
                    selected.erase(selected.begin());
                    while (!pending.empty()) {
                        const int v = *pending.begin();
                        pending.erase(pending.begin());
                        group.push_back(v);
                        for (int nb : adjacent[v])
                            if (selected.erase(nb))
                                pending.insert(nb);
                    }
                    std::sort(group.begin(), group.end());
                    in.attachGroups.push_back(std::move(group));
                }
            }
        }

        //【自动附着】运动副作用点 → 容差内节点组（UG 语义：连接位置由副声明，用户无需选择）。
        //手动附着组已建时跳过：两组会叠加成同一批节点的重复焊接（实测 16 节点被焊成
        // 96 约束行 = 2×48，冗余约束使 K_IIc 鞍形阵奇异、秩差 90）——"保存后求解崩溃"
        // 的根因；手选优先，自动仅作留空兜底
        if (sys && in.attachGroups.empty()) {
            auto rigidBody = sys->SearchBody(std::to_string(in.bodyId).c_str());
            if (rigidBody) {
                std::vector<std::pair<double, double>> pts;  // 去重用
                for (auto& link : sys->Get_linklist()) {
                    auto refLink = std::dynamic_pointer_cast<motion::MotionLinkMarkers>(link);
                    if (!refLink)
                        continue;
                    motion::MotionMarker* mks[2] = { refLink->GetMarker1(), refLink->GetMarker2() };
                    for (auto* mk : mks) {
                        if (!mk || mk->GetBody() != rigidBody.get())
                            continue;
                        const auto& p = mk->GetAbsCoord().pos;
                        bool dup = false;
                        for (auto& q : pts)
                            if (std::abs(q.first - p.x()) < 1e-6 && std::abs(q.second - p.y()) < 1e-6) { dup = true; break; }
                        if (dup) continue;
                        pts.push_back({ p.x(), p.y() });
                        in.autoAttachPositions.push_back(p.x());
                        in.autoAttachPositions.push_back(p.y());
                        in.autoAttachPositions.push_back(p.z());
                    }
                }
            }
        } else if (!sys) {
            // GUI 离线导出 .mx / .mnf 时同步携带该刚体上的运动副精确铰点坐标，使 RBE2 主节点精确落于运动副原点
            in.autoAttachPositions = collectJointAttachPointsGui(modelData, in.bodyId);
        }

        in.valid = true;
        result.push_back(in);
    }
    return result;
}

double recommendBodyElementSize(MechModelData::mModelData* modelData, int bodyId)
{
    if (!modelData || bodyId < 0)
        return 5.0;

    auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();
    std::set<int> partIds = relMgr.getMapRelation<std::set<int>>({ Physical_MotionBody, bodyId }, Physical_Part, MapRelation_None);
    if (partIds.empty()) {
        const auto& rec = MxMotionExt::mxMotionRecord(modelData);
        for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
            if (pid > 0) partIds.insert(pid);
    }
    if (partIds.empty())
        return 5.0;

    // 1. 先求目标运动体整体包围盒对角线尺度，避免大型带细孔航空/车辆构件被细孔特征拉到百万单元级微米网格
    double bboxDiag = 0.0;
    try {
        GeoServer::mGeoEngineHandle* geoEngine =
            modelData->getGeoEngineDataMgr() ? &modelData->getGeoEngineDataMgr()->engine() : nullptr;
        if (geoEngine) {
            double minX = 1e300, minY = 1e300, minZ = 1e300;
            double maxX = -1e300, maxY = -1e300, maxZ = -1e300;
            bool anyBox = false;
            for (int pid : partIds) {
                const auto bb = geoEngine->geoCalculate().getBoundingBox(pid);
                if (!std::isfinite(bb.first.x()) || !std::isfinite(bb.second.x()))
                    continue;
                minX = std::min({minX, double(bb.first.x()), double(bb.second.x())});
                minY = std::min({minY, double(bb.first.y()), double(bb.second.y())});
                minZ = std::min({minZ, double(bb.first.z()), double(bb.second.z())});
                maxX = std::max({maxX, double(bb.first.x()), double(bb.second.x())});
                maxY = std::max({maxY, double(bb.first.y()), double(bb.second.y())});
                maxZ = std::max({maxZ, double(bb.first.z()), double(bb.second.z())});
                anyBox = true;
            }
            if (anyBox) {
                const double d = std::hypot(maxX - minX, std::hypot(maxY - minY, maxZ - minZ));
                if (d > 1e-3 && std::isfinite(d))
                    bboxDiag = d;
            }
        }
    } catch (...) {
    }

    // 2. 与体网格剖分面板（mSolidMeshPanel）对齐，调用 MeshEntity::calculateDefaultMeshsizeBaseAttributeForSolidMesh
    double computed = 0.0;
    try {
        if (mMeshData* meshData = modelData->getMeshData()) {
            if (MeshEntity* entity = meshData->getMeshEntity()) {
                const std::set<int> solidIds = collectSolidGeoIdsForParts(modelData, partIds);
                if (!solidIds.empty()) {
                    std::vector<int> solidVec(solidIds.begin(), solidIds.end());
                    std::vector<double> defaultSizes;
                    bool sizeDiff = false;
                    const double base = entity->calculateDefaultMeshsizeBaseAttributeForSolidMesh(solidVec, defaultSizes, sizeDiff);
                    if (sizeDiff && !defaultSizes.empty()) {
                        double maxSolid = 0.0;
                        for (double s : defaultSizes)
                            if (std::isfinite(s) && s > maxSolid) maxSolid = s;
                        if (maxSolid > 1e-3)
                            computed = maxSolid;
                    }
                    if (!(computed > 1e-3) && std::isfinite(base) && base > 1e-3)
                        computed = base;
                }
            }
        }
    } catch (...) {
    }

    if (bboxDiag > 1e-3) {
        if (!(computed > 1e-3))
            computed = std::max(0.5, 0.055 * bboxDiag);
        else
            computed = std::clamp(computed, std::max(0.4, 0.04 * bboxDiag), std::max(1.0, 0.15 * bboxDiag));
    }

    if (!(computed > 1e-3) || !std::isfinite(computed))
        return 5.0;
    // 与体网格剖分面板一致保留小数点后 5 位精度
    const double rounded = QString::number(computed, 'f', 5).toDouble();
    return rounded > 1e-3 ? rounded : computed;
}

FlexOutput buildOne(motion::MotionSystem& sys, const FlexInput& in)
{
    motion::modal::MotionFlexBodyParams P;
    P.node_coords = in.nodeCoords;
    P.attach_groups = in.attachGroups;

    // 自动附着：connectionRadius > 0 时严格按用户半径收组；connectionRadius <= 0（默认 0）时自动搜寻最近节点簇
    if (!in.autoAttachPositions.empty()) {
        double avgEdge = 5.0;
        {
            double sum = 0.0;
            int cnt = 0;
            const auto& c = in.nodeCoords;
            const int nT = (int)in.tetIds.size() / 4;
            for (int t = 0; t < nT && t < 400; ++t) {
                const int n0 = in.tetIds[4 * t];
                for (int k = 1; k < 4; ++k) {
                    const int nk = in.tetIds[4 * t + k];
                    const double dx = c[3 * n0] - c[3 * nk], dy = c[3 * n0 + 1] - c[3 * nk + 1], dz = c[3 * n0 + 2] - c[3 * nk + 2];
                    sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    ++cnt;
                }
            }
            if (cnt > 0) avgEdge = sum / cnt;
        }
        const int nNodes = (int)(in.nodeCoords.size() / 3);
        const bool manualRad = (in.connectionRadius > 0.0);
        for (size_t a = 0; a + 2 < in.autoAttachPositions.size(); a += 3) {
            std::vector<int> group;
            const double ax = in.autoAttachPositions[a], ay = in.autoAttachPositions[a + 1], az = in.autoAttachPositions[a + 2];
            if (manualRad) {
                const double tol2 = in.connectionRadius * in.connectionRadius;
                for (int i = 0; i < nNodes; ++i) {
                    const double dx = in.nodeCoords[3 * i] - ax, dy = in.nodeCoords[3 * i + 1] - ay, dz = in.nodeCoords[3 * i + 2] - az;
                    if (dx * dx + dy * dy + dz * dz <= tol2)
                        group.push_back(i);
                }
                if ((int)group.size() > 16) {
                    std::sort(group.begin(), group.end(), [&](int lhs, int rhs) {
                        const double dl = (in.nodeCoords[3*lhs]-ax)*(in.nodeCoords[3*lhs]-ax) + (in.nodeCoords[3*lhs+1]-ay)*(in.nodeCoords[3*lhs+1]-ay) + (in.nodeCoords[3*lhs+2]-az)*(in.nodeCoords[3*lhs+2]-az);
                        const double dr = (in.nodeCoords[3*rhs]-ax)*(in.nodeCoords[3*rhs]-ax) + (in.nodeCoords[3*rhs+1]-ay)*(in.nodeCoords[3*rhs+1]-ay) + (in.nodeCoords[3*rhs+2]-az)*(in.nodeCoords[3*rhs+2]-az);
                        return dl < dr;
                    });
                    group.resize(16);
                }
            } else if (nNodes > 0) {
                std::vector<std::pair<double, int>> sorted;
                sorted.reserve(static_cast<size_t>(nNodes));
                for (int i = 0; i < nNodes; ++i) {
                    const double d = std::hypot(in.nodeCoords[3 * i] - ax, in.nodeCoords[3 * i + 1] - ay, in.nodeCoords[3 * i + 2] - az);
                    sorted.emplace_back(d, i);
                }
                std::sort(sorted.begin(), sorted.end());
                const double dMin = sorted.front().first;
                const double autoBand = std::max({dMin + 2.0 * avgEdge, 1.35 * dMin, 3.0 * avgEdge});
                const size_t minTarget = std::min<size_t>(8, sorted.size());
                const size_t maxTarget = std::min<size_t>(16, sorted.size());
                for (size_t k = 0; k < sorted.size() && group.size() < maxTarget; ++k) {
                    if (sorted[k].first <= autoBand || group.size() < minTarget)
                        group.push_back(sorted[k].second);
                    else
                        break;
                }
            }
            if (!group.empty()) {
                std::sort(group.begin(), group.end());
                P.attach_groups.push_back(std::move(group));
            }
        }
    }

    P.tet_node_ids = in.tetIds;
    P.young_modulus = in.E;
    P.poisson_ratio = in.nu;
    P.density = in.rho;
    P.n_modes = in.modeCount > 0 ? in.modeCount : 6;
    //【面板直通】阻尼/截断频率
    P.damping_type = in.dampingType;
    P.modal_damping_ratio = in.modalDampingRatio;
    P.rayleigh_alpha = in.rayleighAlpha;
    P.rayleigh_beta = in.rayleighBeta;
    P.freq_cutoff_hz = in.freqCutoff;

    //【推荐模式】目标刚体本身作为接口体：副保持在原刚体上不失效（不改挂/不删除），
    // 每个附着组都焊到这同一个刚体上（external_interfaces 同组共享一个体）
    if (in.bodyId >= 0) {
        auto target = sys.SearchBody(std::to_string(in.bodyId).c_str());
        if (target) {
            //【参考系修正·全路径】parser 把体参考系放在 COM（JSON centerOfMass），距铰点
            // 可达 ~L/2。CB 缩减边界 DOF 跟参考系走——在 COM 时焊接约束带巨大力臂，
            // KKT 鞍形阵数值奇异（实测稀疏LU NumericalIssue、秩亏90）；即使分解成功，
            // 模态坐标也混入力臂记账（弹性变形虚增 160 倍）。修正：把参考系移到首个
            // 附着组质心（自动路径=首副点；手动路径=首组节点质心），再重设该体全部
            // marker 的绝对坐标（副约束方程在原位置闭合）
            bool moved = false;
            double ax = 0, ay = 0, az = 0;
            if (!in.autoAttachPositions.empty()) {
                ax = in.autoAttachPositions[0];
                ay = in.autoAttachPositions[1];
                az = in.autoAttachPositions[2];
                moved = true;
            }
            else if (!P.attach_groups.empty() && !P.attach_groups.front().empty()) {
                const auto& g = P.attach_groups.front();
                for (int local : g) {
                    ax += in.nodeCoords[3 * local];
                    ay += in.nodeCoords[3 * local + 1];
                    az += in.nodeCoords[3 * local + 2];
                }
                const double inv = 1.0 / g.size();
                ax *= inv; ay *= inv; az *= inv;
                moved = true;
            }
            if (moved) {
                const auto oldRot = target->GetRot();
                // 保存所有 marker 的绝对坐标
                std::vector<std::pair<motion::MotionMarker*, motion::MotionCoordsys<>>> savedMarkers;
                for (auto& mk : target->GetMarkerList()) {
                    if (mk)
                        savedMarkers.emplace_back(mk.get(), mk->GetAbsCoord());
                }
                // 移参考系（姿态不变）
                target->SetPos(motion::MotionVector<double>(ax, ay, az));
                target->SetRot(oldRot);
                // 重设 marker 绝对坐标（副约束方程在原位置闭合）
                for (auto& kv : savedMarkers)
                    kv.first->Impose_Abs_Coord(kv.second);
            }
            for (size_t gi = 0; gi < P.attach_groups.size(); ++gi)
                P.external_interfaces.push_back(target);
        }
    }

    motion::modal::MotionFlexBodyResult R = motion::modal::BuildFlexBody(sys, P);

    FlexOutput out;
    out.nodes = R.n_mesh_nodes;
    out.tets = R.n_mesh_elements;
    out.modes = R.n_modes;
    out.interfaces = (int)R.interface_bodies.size();
    out.interfaceBodies = R.interface_bodies;
    out.assembly = R.assembly;
    out.nodeX0 = std::move(R.node_x0);
    out.surfaceTris = std::move(R.surface_tris);
    out.psiInternal = std::move(R.psi_internal);
    return out;
}

bool previewFlexBodyMesh(MechModelData::mModelData* modelData, int bodyId, const QString& message)
{
    if (!getCVM || !getCVM->getPreRenderWidget())
        return false;
    mxr::mFlexBodyRender* rend = getCVM->getPreRenderWidget()->getPreRender()->getFlexBodyRender();
    if (!rend || !modelData || bodyId < 0)
        return false;

    const int modelId = modelData->getModelDataID();
    auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();
    std::set<int> partIds = relMgr.getMapRelation<std::set<int>>({ Physical_MotionBody, bodyId }, Physical_Part, MapRelation_None);
    if (partIds.empty()) {
        const auto& rec = MxMotionExt::mxMotionRecord(modelData);
        for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
            if (pid > 0) partIds.insert(pid);
    }

    auto* meshData = modelData->getMeshData();
    int curTotalElems = 0, curMaxEid = -1;
    computePartElemSignature(meshData, partIds, curTotalElems, curMaxEid);

    const std::pair<int, int> cacheKey{ modelId, bodyId };
    auto cacheIt = s_autoFlexSurfaceCache.find(cacheKey);
    const bool cacheHit = (cacheIt != s_autoFlexSurfaceCache.end()
                           && cacheIt->second.partIds == partIds
                           && cacheIt->second.totalElemCount == curTotalElems
                           && cacheIt->second.maxElemId == curMaxEid
                           && !cacheIt->second.nodes.isEmpty()
                           && !cacheIt->second.tris.isEmpty());

    if (!cacheHit) {
        std::vector<double> coords;
        std::vector<int> tets;
        std::map<int, int> g2l;
        bool hasMesh = collectExistingPartTetraMesh(modelData, partIds, coords, tets, g2l);
        if (!hasMesh) {
            const auto& rec = MxMotionExt::mxMotionRecord(modelData);
            for (const auto& val : rec.extDoc.collection(QStringLiteral("autoFlexBodies"))) {
                const QJsonObject obj = val.toObject();
                if (obj.value(QStringLiteral("targetBodyId")).toInt(-1) != bodyId)
                    continue;
                const QJsonObject meshObj = obj.value(QStringLiteral("mesh")).toObject();
                const QJsonArray nodesArr = meshObj.value(QStringLiteral("nodes")).toArray();
                const QJsonArray tetsArr = meshObj.value(QStringLiteral("tetrahedra")).toArray();
                if (!nodesArr.isEmpty() && !tetsArr.isEmpty()) {
                    coords.reserve(nodesArr.size() * 3);
                    for (const auto& nv : nodesArr) {
                        const QJsonArray na = nv.toArray();
                        if (na.size() >= 3) {
                            coords.push_back(na[0].toDouble());
                            coords.push_back(na[1].toDouble());
                            coords.push_back(na[2].toDouble());
                        }
                    }
                    tets.reserve(tetsArr.size() * 4);
                    for (const auto& tv : tetsArr) {
                        const QJsonArray ta = tv.toArray();
                        if (ta.size() == 4) {
                            for (int k = 0; k < 4; ++k)
                                tets.push_back(ta[k].toInt(-1));
                        }
                    }
                    hasMesh = (!coords.empty() && !tets.empty());
                    if (hasMesh)
                        break;
                }
            }
        }
        if (!hasMesh) {
            if (s_previewActive) {
                rend->deleteFlexBody(message);
                s_previewActive = false;
            }
            restorePreviewGeoParts();
            return false;
        }

        CachedAutoFlexSurface built;
        built.partIds = partIds;
        built.totalElemCount = curTotalElems;
        built.maxElemId = curMaxEid;
        extractOuterSurfaceFast(coords, tets, built.nodes, built.tris);
        if (built.nodes.isEmpty() || built.tris.isEmpty()) {
            if (s_previewActive) {
                rend->deleteFlexBody(message);
                s_previewActive = false;
            }
            restorePreviewGeoParts();
            return false;
        }
        built.halfValues.fill(0.5, built.nodes.size());
        cacheIt = s_autoFlexSurfaceCache.insert_or_assign(cacheKey, std::move(built)).first;
    }

    const QVector3D autoAnchor = cacheIt->second.nodes.isEmpty() ? QVector3D(0.0f, 0.0f, 0.0f) : cacheIt->second.nodes.front();
    applyPreviewPartMasks(modelData, partIds, autoAnchor);

    PreviewUploadSig wantSig;
    wantSig.modelId = modelId;
    wantSig.isMnf = false;
    wantSig.entityOrBodyId = bodyId;
    wantSig.totalElemCount = curTotalElems;
    wantSig.maxElemId = curMaxEid;
    if (!s_previewActive || !s_uploadedPreviewSig.matches(wantSig)) {
        static const unsigned char kPreviewCyanRgb[6] = { 82, 204, 209, 82, 204, 209 };
        rend->deleteFlexBody(message);
        rend->appendFlexBodyValue(message, cacheIt->second.nodes, cacheIt->second.tris, kPreviewCyanRgb, 2);
        rend->setFlexValueRange(message, 0.0, 1.0);
        rend->updateFlexValues(message, cacheIt->second.nodes, cacheIt->second.halfValues);
        s_uploadedPreviewSig = wantSig;
    }
    s_previewActive = true;
    return true;
}

bool previewMnfBodyMesh(MechModelData::mModelData* modelData, int mnfEntityId, const QString& message)
{
    if (!modelData || mnfEntityId < 0 || !getCVM || !getCVM->getPreRenderWidget())
        return false;
    auto* rend = getCVM->getPreRenderWidget()->getPreRender()->getFlexBodyRender();
    if (!rend)
        return false;

    const int modelId = modelData->getModelDataID();
    auto& rec = MxMotionExt::mxMotionRecord(modelData);
    const QJsonObject def = rec.extDoc.entity(QStringLiteral("importedMnfBodies"), mnfEntityId);
    if (def.isEmpty())
        return false;
    const QString mnfPath = MxMotionExt::resolveMnfAssetOnDisk(rec, def.value(QStringLiteral("mnfFile")).toString());
    const QFileInfo fi(mnfPath);
    const qint64 curSize = fi.exists() ? fi.size() : -1;
    const qint64 curMtime = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : -1;

    const std::pair<int, int> cacheKey{ modelId, mnfEntityId };
    auto cacheIt = s_mnfSurfaceCache.find(cacheKey);
    const bool cacheHit = (cacheIt != s_mnfSurfaceCache.end()
                           && cacheIt->second.mnfPath == mnfPath
                           && cacheIt->second.fileSize == curSize
                           && cacheIt->second.mtimeMs == curMtime
                           && !cacheIt->second.localNodes.empty()
                           && cacheIt->second.tris.size() >= 3);

    if (!cacheHit) {
        MotionOcc::RigidFlexResult preview;
        QString err;
        if (!MotionOcc::readMnfModePreview(mnfPath, preview, err))
            return false;

        std::vector<int> srcTris = preview.surfaceTriangles;
        if (srcTris.empty() && def.contains(QStringLiteral("fallbackSurfaceTriangles"))) {
            for (const auto& tv : def.value(QStringLiteral("fallbackSurfaceTriangles")).toArray())
                srcTris.push_back(tv.toInt(-1));
            MotionOcc::orientSurfaceTrianglesOutward(preview.referenceNodes, srcTris);
        }
        cacheMnfSurfacePreview(modelId, mnfEntityId, mnfPath, preview.referenceNodes, srcTris);
        cacheIt = s_mnfSurfaceCache.find(cacheKey);
        if (cacheIt == s_mnfSurfaceCache.end()) {
            if (s_previewActive) {
                rend->deleteFlexBody(message);
                s_previewActive = false;
            }
            s_uploadedPreviewSig = PreviewUploadSig{};
            restorePreviewGeoParts();
            return false;
        }
    }

    const auto trArr = def.value(QStringLiteral("referenceTranslationMm")).toArray();
    const auto euArr = def.value(QStringLiteral("referenceEuler321Deg")).toArray();
    const double tx = trArr.size() > 0 ? trArr[0].toDouble() : 0.0;
    const double ty = trArr.size() > 1 ? trArr[1].toDouble() : 0.0;
    const double tz = trArr.size() > 2 ? trArr[2].toDouble() : 0.0;
    const double rx = euArr.size() > 0 ? euArr[0].toDouble() : 0.0;
    const double ry = euArr.size() > 1 ? euArr[1].toDouble() : 0.0;
    const double rz = euArr.size() > 2 ? euArr[2].toDouble() : 0.0;
    const bool identityPose = (std::abs(tx) < 1e-12 && std::abs(ty) < 1e-12 && std::abs(tz) < 1e-12
                               && std::abs(rx) < 1e-12 && std::abs(ry) < 1e-12 && std::abs(rz) < 1e-12);

    const int bodyId = def.value(QStringLiteral("targetBodyId")).toInt(-1);
    std::set<int> partIds;
    if (bodyId >= 0) {
        auto& relMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();
        partIds = relMgr.getMapRelation<std::set<int>>(
            { Physical_MotionBody, bodyId }, Physical_Part, MxFunctions::MapRelation_None);
        if (partIds.empty()) {
            for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
                if (pid > 0) partIds.insert(pid);
        }
    }

    const QVector3D mnfAnchor = !cacheIt->second.identityNodes.isEmpty()
        ? QVector3D(cacheIt->second.identityNodes.front().x() + static_cast<float>(tx),
                    cacheIt->second.identityNodes.front().y() + static_cast<float>(ty),
                    cacheIt->second.identityNodes.front().z() + static_cast<float>(tz))
        : QVector3D(static_cast<float>(tx), static_cast<float>(ty), static_cast<float>(tz));
    applyPreviewPartMasks(modelData, partIds, mnfAnchor);

    PreviewUploadSig wantSig;
    wantSig.modelId = modelId;
    wantSig.isMnf = true;
    wantSig.entityOrBodyId = mnfEntityId;
    wantSig.totalElemCount = static_cast<int>(cacheIt->second.tris.size());
    wantSig.pose[0] = tx; wantSig.pose[1] = ty; wantSig.pose[2] = tz;
    wantSig.pose[3] = rx; wantSig.pose[4] = ry; wantSig.pose[5] = rz;
    if (s_previewActive && s_uploadedPreviewSig.matches(wantSig)) {
        return true;
    }

    QVector<QVector3D> transformedNodes;
    const QVector<QVector3D>* nodesPtr = &cacheIt->second.identityNodes;
    if (!identityPose) {
        const auto& localNodes = cacheIt->second.localNodes;
        const int nNodes = static_cast<int>(localNodes.size() / 3);
        transformedNodes.reserve(nNodes);
        constexpr double d2r = 3.14159265358979323846 / 180.0;
        const auto rot = motion::Q_from_AngZ(rz * d2r) * motion::Q_from_AngY(ry * d2r) * motion::Q_from_AngX(rx * d2r);
        const motion::MotionFrame<> refPose(motion::MotionVector<>(tx, ty, tz), rot);
        for (int i = 0; i < nNodes; ++i) {
            const auto w = refPose.TransformPointLocalToParent(motion::MotionVector<>(
                localNodes[3 * i], localNodes[3 * i + 1], localNodes[3 * i + 2]));
            transformedNodes.push_back(QVector3D(float(w.x()), float(w.y()), float(w.z())));
        }
        nodesPtr = &transformedNodes;
    }

    static const unsigned char kPreviewMnfRgb[6] = { 96, 178, 232, 96, 178, 232 };
    rend->deleteFlexBody(message);
    rend->appendFlexBodyValue(message, *nodesPtr, cacheIt->second.tris, kPreviewMnfRgb, 2);
    rend->setFlexValueRange(message, 0.0, 1.0);
    rend->updateFlexValues(message, *nodesPtr, cacheIt->second.halfValues);
    s_uploadedPreviewSig = wantSig;
    s_previewActive = true;
    return true;
}

void clearFlexBodyPreview()
{
    if (!s_previewActive && s_previewShrinkGeoParts.empty() && s_previewSavedMeshMasks.empty())
        return;
    if (s_previewActive && getCVM && getCVM->getPreRenderWidget()) {
        if (auto* rend = getCVM->getPreRenderWidget()->getPreRender()->getFlexBodyRender())
            rend->deleteFlexBody(QStringLiteral("__flex_preview__"));
    }
    s_previewActive = false;
    s_uploadedPreviewSig = PreviewUploadSig{};
    restorePreviewGeoParts();
}

QVector<double> nxContourValues(const QVector<double>& x0Flat, const QVector<double>& xtFlat,
                                const QVector<double>& weights, const QQuaternion* knownRot)
{
    const int N = x0Flat.size() / 3;
    if (N < 3 || x0Flat.size() != 3 * N || xtFlat.size() != x0Flat.size())
        return QVector<double>(N > 0 ? N : 0, 0.0);

    // 渲染顶点是单精度；纳米级弹性残差须使用求解器保存的双精度坐标。
    const auto current = [&](int i) { return Eigen::Map<const Eigen::Vector3d>(xtFlat.constData() + 3 * i); };
    // 质量加权（集总体积权）质心
    Eigen::Vector3d c0 = Eigen::Vector3d::Zero(), cT = Eigen::Vector3d::Zero();
    double wSum = 0.0;
    auto wOf = [&](int i) { return (i < weights.size() && weights[i] > 0.0) ? weights[i] : 1.0; };
    for (int i = 0; i < N; ++i) {
        const double w = wOf(i);
        c0 += w * Eigen::Vector3d(x0Flat[3 * i], x0Flat[3 * i + 1], x0Flat[3 * i + 2]);
        cT += w * current(i);
        wSum += w;
    }
    if (wSum <= 0.0)
        return QVector<double>(N, 0.0);
    c0 /= wSum;
    cT /= wSum;

    // 旋转：优先用已知平滑旋转（接口体姿态），避免 SVD 帧间跳变；
    // 无已知旋转时回退到 SVD 拟合（Umeyama）
    Eigen::Matrix3d R;
    if (knownRot) {
        const QMatrix3x3 qm = knownRot->toRotationMatrix();
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                R(r, c) = qm(r, c);
    } else {
        Eigen::Matrix3d H = Eigen::Matrix3d::Zero();
        for (int i = 0; i < N; ++i) {
            const double w = wOf(i);
            const Eigen::Vector3d a(x0Flat[3 * i] - c0[0], x0Flat[3 * i + 1] - c0[1], x0Flat[3 * i + 2] - c0[2]);
            const Eigen::Vector3d b = current(i) - cT;
            H += w * (a * b.transpose());
        }
        Eigen::JacobiSVD<Eigen::Matrix3d> svd(H, Eigen::ComputeFullU | Eigen::ComputeFullV);
        R = svd.matrixV() * svd.matrixU().transpose();
        if (R.determinant() < 0.0) {
            Eigen::Matrix3d V = svd.matrixV();
            V.col(2) *= -1.0;
            R = V * svd.matrixU().transpose();
        }
    }
    double coordinateScale = 0.0;

    QVector<double> out(N);
    for (int i = 0; i < N; ++i) {
        const Eigen::Vector3d x0(x0Flat[3 * i], x0Flat[3 * i + 1], x0Flat[3 * i + 2]);
        out[i] = (R * (x0 - c0) - (current(i) - cT)).norm();
        coordinateScale = std::max({coordinateScale, x0.cwiseAbs().maxCoeff(), current(i).cwiseAbs().maxCoeff()});
    }
    // 整帧仅有双精度拟合的舍入残差时，避免自适应色标将纯刚体运动显示为变形。
    const double roundoff = 32 * std::numeric_limits<double>::epsilon() * coordinateScale;
    if (*std::max_element(out.cbegin(), out.cend()) <= roundoff)
        out.fill(0.0);
    return out;
}

//【UG 口径·自由基】从网格几何提取自由基前 3 阶弯曲模态（解析 Euler-Bernoulli 形状）
FreeModeData computeFreeMode(const QVector<double>& x0Flat, const QVector<int>& tetIds, double density)
{
    FreeModeData fm;
    const int N = x0Flat.size() / 3;
    if (N < 4 || tetIds.size() < 4)
        return fm;
    const int nT = tetIds.size() / 4;

    // 1) 节点集总质量
    fm.nodeMasses.fill(0.0, N);
    for (int t = 0; t < nT; ++t) {
        const int ia = tetIds[4*t], ib = tetIds[4*t+1], ic = tetIds[4*t+2], id = tetIds[4*t+3];
        if (ia<0||ia>=N||ib<0||ib>=N||ic<0||ic>=N||id<0||id>=N) continue;
        Eigen::Vector3d a(x0Flat[3*ia],x0Flat[3*ia+1],x0Flat[3*ia+2]);
        Eigen::Vector3d b(x0Flat[3*ib],x0Flat[3*ib+1],x0Flat[3*ib+2]);
        Eigen::Vector3d c(x0Flat[3*ic],x0Flat[3*ic+1],x0Flat[3*ic+2]);
        Eigen::Vector3d d(x0Flat[3*id],x0Flat[3*id+1],x0Flat[3*id+2]);
        const double vol = std::abs((b-a).dot((c-a).cross(d-a))) / 6.0;
        const double q = density * vol / 4.0;
        fm.nodeMasses[ia]+=q; fm.nodeMasses[ib]+=q; fm.nodeMasses[ic]+=q; fm.nodeMasses[id]+=q;
    }

    // 2) 主轴（梁方向）+ 次轴（弯曲方向）
    Eigen::Vector3d centroid = Eigen::Vector3d::Zero();
    double totalM = 0;
    for (int i = 0; i < N; ++i) {
        centroid += Eigen::Vector3d(x0Flat[3*i],x0Flat[3*i+1],x0Flat[3*i+2]) * fm.nodeMasses[i];
        totalM += fm.nodeMasses[i];
    }
    if (totalM <= 0) return fm;
    centroid /= totalM;

    Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
    for (int i = 0; i < N; ++i) {
        Eigen::Vector3d d(x0Flat[3*i]-centroid[0],x0Flat[3*i+1]-centroid[1],x0Flat[3*i+2]-centroid[2]);
        cov += fm.nodeMasses[i] * (d * d.transpose());
    }
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es3(cov);
    Eigen::Vector3d axis = es3.eigenvectors().col(2).normalized();    // 主轴 = 梁方向
    // 弯曲方向不需要：标量模态与方向无关

    // 3) 参数化 ξ ∈ [0,1]（从梁一端到另一端）
    double sMin = 1e30, sMax = -1e30;
    for (int i = 0; i < N; ++i) {
        Eigen::Vector3d d(x0Flat[3*i]-centroid[0],x0Flat[3*i+1]-centroid[1],x0Flat[3*i+2]-centroid[2]);
        const double sd = d.dot(axis);
        sMin = std::min(sMin, sd); sMax = std::max(sMax, sd);
    }
    const double L = std::max(sMax - sMin, 1e-10);

    // 4) 自由-自由梁前 3 阶弯曲模态形状（Euler-Bernoulli 解析公式）
    //    φₙ(ξ) = cosh(βₙξ) + cos(βₙξ) - σₙ[sinh(βₙξ) + sin(βₙξ)]
    //    β₁=4.730 (2 节点), β₂=7.853 (4 节点), β₃=10.996 (6 节点)
    //    归一化到 |φₙ(0)| = 1（两端值）
    

    // 余弦模态（数值无条件稳定，cosh(11)≈30000 有精度风险）：
    // 第 n 阶自由-自由弯曲模态 ≈ cos((n+1)·π·ξ)（两端非零、内部节点）
    // 第 1 阶 cos(2πξ)：两端=1、25% 和 75% 处=0（双蓝块）
    // 第 2 阶 cos(4πξ)：4 节点（随帧演化修正）
    // 第 3 阶 cos(6πξ)：6 节点（细节演化）
    const int modeOrders[FreeModeData::kNumModes] = {2, 4, 6};  // cos(nπξ) 的 n
    for (int k = 0; k < FreeModeData::kNumModes; ++k) {
        fm.modeShapes[k].resize(N);
        fm.modeMass[k] = 0;
        for (int i = 0; i < N; ++i) {
            Eigen::Vector3d d(x0Flat[3*i]-centroid[0],x0Flat[3*i+1]-centroid[1],x0Flat[3*i+2]-centroid[2]);
            const double sd = d.dot(axis);
            const double xi = (sd - sMin) / L;
            const double phi = std::cos(modeOrders[k] * 3.14159265358979323846 * xi);
            fm.modeShapes[k][i] = phi;
            fm.modeMass[k] += fm.nodeMasses[i] * phi * phi;
        }
    }

    return fm;
}

//【UG 口径·云图】把当前弹性变形投影到各阶自由基模态，取叠加贡献量（随帧演化）
QVector<double> freeModeContour(const FreeModeData& fm, const QVector<double>& elasticFlat)
{
    const int N = fm.nodeMasses.size();
    if (N < 3 || elasticFlat.size() != 3 * N)
        return QVector<double>(N, 0.0);

    // 各阶投影系数：用弹性变形模长（方向无关）投影到标量模态
    double q[FreeModeData::kNumModes] = {0, 0, 0};
    for (int k = 0; k < FreeModeData::kNumModes; ++k) {
        if (fm.modeMass[k] <= 0 || fm.modeShapes[k].size() != N) continue;
        double num = 0;
        for (int i = 0; i < N; ++i) {
            const double emag = std::sqrt(elasticFlat[3*i]*elasticFlat[3*i]
                                        + elasticFlat[3*i+1]*elasticFlat[3*i+1]
                                        + elasticFlat[3*i+2]*elasticFlat[3*i+2]);
            num += fm.nodeMasses[i] * fm.modeShapes[k][i] * emag;
        }
        q[k] = num / fm.modeMass[k];
    }

    // 叠加贡献量：Σ|φₖ(ξ)·qₖ| —— 各阶绝对值叠加（无正负抵消 → 帧间平滑，
    // 且各阶幅值不同步变化 → 形态随帧演化）
    QVector<double> out(N);
    for (int i = 0; i < N; ++i) {
        double sum = 0;
        for (int k = 0; k < FreeModeData::kNumModes; ++k) {
            if (fm.modeShapes[k].size() != N) continue;
            sum += std::abs(fm.modeShapes[k][i] * q[k]);
        }
        out[i] = sum;
    }
    return out;
}

void exportFlexResult(const FlexInput& in, const FlexOutput& out, const FlexCaptureFrameData& cap,
                      MechMotionData::mMotionFlexBodyData& dest)
{
    using namespace MechMotionData;
    dest.m_bodyId = in.bodyId;
    dest.m_name = in.name;
    dest.m_nModes = out.modes;
    dest.m_nInterfaces = out.interfaces;

    // 一次性数据全部由引擎 DLL 内收集带出（跨 DLL dynamic_cast 已实测丢节点导致错位爆炸）
    for (double v : out.nodeX0)
        dest.m_nodeX0.push_back(v);
    for (int t : in.tetIds)
        dest.m_tetIds.push_back(t);
    for (int t : out.surfaceTris)
        dest.m_surfaceTris.push_back(t);
    for (double v : out.psiInternal)
        dest.m_psi.push_back(v);

    // 一次性：接口初始位姿
    // 接口初始位姿：取第一帧采集值（求解结束再调本函数时 GetCoord() 已是终态，
    // 用终态当参考会让每帧 Δp/Δrot 全错——甩飞场景下爆炸的根源）
    if (!cap.times.empty() && 7 * out.interfaces <= (int)cap.poseFlat.size()) {
        // poseFlat 采集的是 Chrono data()=[w,x,y,z] 顺序，桥接/渲染端需保持一致
        for (int k = 0; k < 7 * out.interfaces; ++k)
            dest.m_interfacePose0.push_back(cap.poseFlat[k]);
    }
    else {
        for (auto& b : out.interfaceBodies) {
            if (!b) continue;
            const auto& coord = b->GetCoord();
            dest.m_interfacePose0.push_back(coord.pos.x());
            dest.m_interfacePose0.push_back(coord.pos.y());
            dest.m_interfacePose0.push_back(coord.pos.z());
            const double* q4 = coord.rot.data();  // Chrono: [w,x,y,z]（采集和渲染端须一致）
            for (int k = 0; k < 4; ++k)
                dest.m_interfacePose0.push_back(q4[k]);
        }
    }

    // 帧数据（采集于每步进度回调）
    const int nFrames = (int)cap.times.size();
    dest.m_frames.reserve(nFrames);
    for (int f = 0; f < nFrames; ++f) {
        mMotionFlexFrame fr;
        fr.m_time = cap.times[f];
        const double* q = cap.qFlat.data() + (size_t)f * out.modes;
        for (int i = 0; i < out.modes; ++i) fr.m_modalQ.push_back(q[i]);
        const double* p = cap.poseFlat.data() + (size_t)f * 7 * out.interfaces;
        for (int i = 0; i < 7 * out.interfaces; ++i) fr.m_interfacePose.push_back(p[i]);
        dest.m_frames.push_back(std::move(fr));
    }
}

int reattachJointsToFlex(motion::MotionSystem& sys, const FlexInput& in, FlexOutput& out,
                         const std::function<void(const QString&)>& log)
{
    // 引擎刚体命名 = parts_map key = std::to_string(bodyId)（ParserAdams.cpp:2078）
    auto rigidBody = sys.SearchBody(std::to_string(in.bodyId).c_str());
    if (!rigidBody) {
        // 外部接口体模式：刚体已被 BuildFlexBody 移入柔体装配（顶层搜不到属正常），无需改挂
        return 0;
    }

    // 最近的 interface body（按绝对位置）
    auto nearestInterface = [&out](const motion::MotionVector<>& pos) -> std::shared_ptr<motion::MotionBody> {
        std::shared_ptr<motion::MotionBody> best;
        double bestD2 = 1e300;
        for (auto& b : out.interfaceBodies) {
            if (!b) continue;
            const motion::MotionVector<> d = b->GetPos() - pos;
            const double d2 = d.Length2();
            if (d2 < bestD2) { bestD2 = d2; best = b; }
        }
        return best;
    };

    int reattached = 0;
    const auto links = sys.Get_linklist();  // 拷贝快照，改挂不增删 link
    for (auto& link : links) {
        // 只有 ReferenceMarkers 系（运动副/驱动/弹簧等双 marker link）可改挂
        auto refLink = std::dynamic_pointer_cast<motion::MotionLinkMarkers>(link);
        if (!refLink)
            continue;
        motion::MotionMarker* m[2] = { refLink->GetMarker1(), refLink->GetMarker2() };
        if (!m[0] && !m[1])
            continue;
        motion::MotionMarker* newM[2] = { nullptr, nullptr };
        bool touched = false;
        for (int i = 0; i < 2; ++i) {
            if (m[i] && m[i]->GetBody() == rigidBody.get()) {
                auto itf = nearestInterface(m[i]->GetAbsCoord().pos);
                if (!itf)
                    continue;
                auto mk = std::make_shared<motion::MotionMarker>();
                itf->AddMarker(mk);
                mk->Impose_Abs_Coord(m[i]->GetAbsCoord());  // 保持原 marker 的绝对坐标系
                newM[i] = mk.get();
                touched = true;
            }
        }
        if (!touched)
            continue;
        refLink->ReferenceMarkers(newM[0] ? newM[0] : m[0],
                                  newM[1] ? newM[1] : m[1]);
        refLink->Update(0.0, true);
        ++reattached;
        log(QString("  [柔性体] %1：副 %2 已改挂到柔性体接口").arg(in.name).arg(QString::fromStdString(refLink->GetNameString())));
    }

    //【外部接口体模式】原刚体保留：它是柔体的接口体，副保持在它身上，
    // 约束变量永远有效（早期"改挂+RemoveBody"方案会使副约束变量悬垂导致 NaN，已弃用）。
    // rigidBody 现在等价于 out.interfaceBodies[0]，不做任何事。

    // 兜底：没有任何 link 转挂且原刚体是固定的 → 固定首个 interface（悬臂）
    if (reattached == 0 && in.bodyFixed && !out.interfaceBodies.empty() && out.interfaceBodies[0]) {
        out.interfaceBodies[0]->SetBodyFixed(true);
        log(QString("  [柔性体] %1：目标刚体无运动副且为固定体，接口已固定（悬臂）").arg(in.name));
    }
    return reattached;
}

}  // namespace mMotionFlexBridge
