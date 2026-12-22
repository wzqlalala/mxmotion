#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>

namespace MxGeo
{
    namespace
    {
        constexpr double kPiDatum = 3.14159265358979323846;

        gp_Trsf toTrsfDatum(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        void buildOrthonormalPlaneAxes(const QVector3D& unitNormal,
                                       QVector3D& outX,
                                       QVector3D& outY,
                                       const QVector3D& hintX = QVector3D())
        {
            QVector3D n = unitNormal.lengthSquared() > 1e-10f ? unitNormal.normalized() : QVector3D(0.0f, 0.0f, 1.0f);
            QVector3D x = hintX - QVector3D::dotProduct(hintX, n) * n;
            if (x.lengthSquared() < 1e-6f)
            {
                const QVector3D ref = (std::abs(n.z()) < 0.85f) ? QVector3D(0.0f, 0.0f, 1.0f) : QVector3D(1.0f, 0.0f, 0.0f);
                x = QVector3D::crossProduct(ref, n);
                if (x.lengthSquared() < 1e-6f)
                    x = QVector3D::crossProduct(QVector3D(0.0f, 1.0f, 0.0f), n);
            }
            x.normalize();
            QVector3D y = QVector3D::crossProduct(n, x).normalized();
            outX = x;
            outY = y;
        }

        QVector3D rotateVectorRodrigues(const QVector3D& v, const QVector3D& unitAxis, double angleDeg)
        {
            const float rad = static_cast<float>(angleDeg * (kPiDatum / 180.0));
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            return v * c + QVector3D::crossProduct(unitAxis, v) * s
                 + unitAxis * (QVector3D::dotProduct(unitAxis, v) * (1.0f - c));
        }

        QVector3D normalizePointInBounds(const QVector3D& pt, const BBox3D& box)
        {
            if (!box.isValid())
                return pt;
            const QVector3D span = box.maxPt - box.minPt;
            const float nx = (span.x() > 1.0e-3f) ? ((pt.x() - box.minPt.x()) / span.x()) : 0.5f;
            const float ny = (span.y() > 1.0e-3f) ? ((pt.y() - box.minPt.y()) / span.y()) : 0.5f;
            const float nz = (span.z() > 1.0e-3f) ? ((pt.z() - box.minPt.z()) / span.z()) : 0.5f;
            return QVector3D(nx, ny, nz);
        }

        QVector3D computeFaceLocalCentroid(const PartPrototype& proto, uint32_t fIdx)
        {
            if (fIdx < 1 || static_cast<int>(fIdx) > proto.faceMap.Extent())
                return QVector3D(0, 0, 0);
            if (fIdx < proto.faceMeta.size() && proto.faceMeta[fIdx].kind != AnalyticFeatureMeta::FeatureKind::Other)
                return proto.faceMeta[fIdx].origin;
            try
            {
                GProp_GProps props;
                BRepGProp::SurfaceProperties(proto.faceMap(static_cast<int>(fIdx)), props);
                const gp_Pnt c = props.CentreOfMass();
                return QVector3D(float(c.X()), float(c.Y()), float(c.Z()));
            }
            catch (...)
            {
                return QVector3D(0, 0, 0);
            }
        }

        QVector3D computeEdgeLocalMidpoint(const PartPrototype& proto, uint32_t eIdx, QVector3D* outUnitTangent = nullptr)
        {
            if (eIdx < 1 || static_cast<int>(eIdx) > proto.edgeMap.Extent())
                return QVector3D(0, 0, 0);
            try
            {
                const TopoDS_Edge edge = TopoDS::Edge(proto.edgeMap(static_cast<int>(eIdx)));
                BRepAdaptor_Curve crv(edge);
                const double uMid = 0.5 * (crv.FirstParameter() + crv.LastParameter());
                gp_Pnt pMid;
                gp_Vec tang;
                crv.D1(uMid, pMid, tang);
                if (outUnitTangent)
                {
                    if (tang.SquareMagnitude() > 1.0e-14)
                    {
                        tang.Normalize();
                        *outUnitTangent = QVector3D(float(tang.X()), float(tang.Y()), float(tang.Z()));
                    }
                    else if (eIdx < proto.edgeMeta.size())
                    {
                        *outUnitTangent = proto.edgeMeta[eIdx].axis;
                    }
                }
                return QVector3D(float(pMid.X()), float(pMid.Y()), float(pMid.Z()));
            }
            catch (...)
            {
                if (eIdx < proto.edgeMeta.size())
                {
                    if (outUnitTangent)
                        *outUnitTangent = proto.edgeMeta[eIdx].axis;
                    return proto.edgeMeta[eIdx].origin;
                }
                return QVector3D(0, 0, 0);
            }
        }
    } // namespace

    // =========================================================================
    // 1. 独立基准构造图元（基准平面 / 基准轴 / 基准坐标系）
    // =========================================================================
    const DatumObject* MxAssemblyDocument::datum(uint32_t datumId) const
    {
        for (const auto& d : m_datums)
            if (d.datumId == datumId)
                return &d;
        return nullptr;
    }

    bool MxAssemblyDocument::renameObject(NameTarget owner, uint32_t id, const QString& name,
                                           QString& error, bool validateOnly, bool restore)
    {
        error.clear();
        const QString value = restore ? name : name.trimmed();
        if (value.isEmpty() && !restore) {
            error = QStringLiteral("名称不能为空。");
            return false;
        }
        QString* destination = nullptr;
        bool conflict = false;
        auto check = [&](uint32_t key, QString& label) {
            if (key == id) destination = &label;
            else if (label.compare(value, Qt::CaseInsensitive) == 0) conflict = true;
        };
        switch (owner) {
        case NameTarget::Node:
            if (const auto* current = node(id))
                for (auto& row : m_nodes)
                    if (row.parentNodeId == current->parentNodeId) check(row.nodeId, row.name);
            break;
        case NameTarget::Datum:
            for (auto& row : m_datums) check(row.datumId, row.name);
            break;
        case NameTarget::Mate:
            for (auto& row : m_assemblyMates) check(row.mateId, row.name);
            break;
        case NameTarget::Feature: {
            uint32_t nodeId = 0;
            if (findFeatureRecord(id, &nodeId))
                for (auto& row : m_featureTimelines.at(nodeId).features) check(row.featureId, row.name);
            break;
        }
        }
        if (!destination) {
            error = QStringLiteral("该对象已不存在。");
            return false;
        }
        if (*destination == value) return true;
        if (!restore && conflict) {
            error = QStringLiteral("已有同名对象，请更换名称。");
            return false;
        }
        if (!validateOnly) {
            *destination = value;
            bumpRevision();
        }
        return true;
    }

    uint32_t MxAssemblyDocument::addDatumObject(const DatumObject& spec)
    {
        DatumObject copy = spec;
        copy.datumId = m_nextDatumId++;
        if (copy.normalOrAxis.lengthSquared() < 1e-10f)
            copy.normalOrAxis = QVector3D(0.0f, 0.0f, 1.0f);
        else
            copy.normalOrAxis.normalize();

        if (copy.kind == DatumKind::Plane || copy.kind == DatumKind::Csys)
            buildOrthonormalPlaneAxes(copy.normalOrAxis, copy.xAxis, copy.yAxis, copy.xAxis);

        if (copy.name.trimmed().isEmpty())
        {
            const QString prefix = (copy.kind == DatumKind::Plane)
                ? QStringLiteral("基准平面")
                : (copy.kind == DatumKind::Axis ? QStringLiteral("基准轴") : QStringLiteral("基准坐标系"));
            copy.name = QStringLiteral("%1_%2").arg(prefix).arg(copy.datumId);
        }
        m_datums.push_back(copy);
        ++m_revision;
        return copy.datumId;
    }

    bool MxAssemblyDocument::updateDatumObject(uint32_t datumId, const DatumObject& updated)
    {
        for (auto& d : m_datums)
        {
            if (d.datumId == datumId)
            {
                const QString keepName = updated.name.trimmed().isEmpty() ? d.name : updated.name;
                d = updated;
                d.datumId = datumId;
                d.name = keepName;
                if (d.normalOrAxis.lengthSquared() < 1e-10f)
                    d.normalOrAxis = QVector3D(0.0f, 0.0f, 1.0f);
                else
                    d.normalOrAxis.normalize();
                if (d.kind == DatumKind::Plane || d.kind == DatumKind::Csys)
                    buildOrthonormalPlaneAxes(d.normalOrAxis, d.xAxis, d.yAxis, d.xAxis);
                ++m_revision;
                return true;
            }
        }
        return false;
    }

    bool MxAssemblyDocument::removeDatumObject(uint32_t datumId)
    {
        for(const auto& mate:m_assemblyMates)
            if(mate.referenceDatumId==datumId || mate.parameters.value("thirdDatum").toInt()==int(datumId))
                return false;
        const auto it = std::remove_if(m_datums.begin(), m_datums.end(),
            [datumId](const DatumObject& d) { return d.datumId == datumId; });
        if (it == m_datums.end())
            return false;
        m_datums.erase(it, m_datums.end());
        ++m_revision;
        return true;
    }

    bool MxAssemblyDocument::setDatumVisible(uint32_t datumId, bool visible)
    {
        for (auto& d : m_datums)
        {
            if (d.datumId == datumId)
            {
                d.visible = visible;
                ++m_revision;
                return true;
            }
        }
        return false;
    }

    bool MxAssemblyDocument::computeDatumPlane(DatumPlaneMethod method,
                                               const QVector3D& p1World,
                                               const QVector3D& n1OrP2World,
                                               const QVector3D& p2OrP3World,
                                               const QVector3D& n2OrEdgeDirWorld,
                                               double offsetMm,
                                               double angleDeg,
                                               DatumObject& outDatum,
                                               QString& outError)
    {
        outDatum = DatumObject{};
        outDatum.kind = DatumKind::Plane;
        outDatum.planeMethod = method;
        outDatum.offsetMm = offsetMm;
        outDatum.angleDeg = angleDeg;

        switch (method)
        {
        case DatumPlaneMethod::OffsetFromPlane:
        {
            if (n1OrP2World.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("参考平面法向无效，请重新拾取基准面或零件平面。");
                return false;
            }
            const QVector3D n = n1OrP2World.normalized();
            outDatum.normalOrAxis = n;
            outDatum.originWorld = p1World + n * static_cast<float>(offsetMm);
            buildOrthonormalPlaneAxes(n, outDatum.xAxis, outDatum.yAxis);
            return true;
        }
        case DatumPlaneMethod::BisectorTwoFaces:
        {
            if (n1OrP2World.lengthSquared() < 1.0e-8f || n2OrEdgeDirWorld.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("二等分基准面需要两个有效的参考平面。");
                return false;
            }
            const QVector3D n1 = n1OrP2World.normalized();
            const QVector3D n2 = n2OrEdgeDirWorld.normalized();
            const QVector3D mid = 0.5f * (p1World + p2OrP3World);

            // 有符号等距轨迹: (X - p1)·n1 = (X - p2)·n2  <=>  X·(n1 - n2) = p1·n1 - p2·n2
            // 若两平面法向同向平行 (|n1 - n2| 极小)，回退为 X·(n1 + n2) 的平行中面
            QVector3D diff = n1 - n2;
            float diffLen = diff.length();
            QVector3D bNorm;
            float planeRhs = 0.0f;
            if (diffLen > 1.0e-3f)
            {
                bNorm = diff / diffLen;
                planeRhs = (QVector3D::dotProduct(p1World, n1) - QVector3D::dotProduct(p2OrP3World, n2)) / diffLen;
            }
            else
            {
                bNorm = (n1 + n2).normalized();
                planeRhs = 0.5f * (QVector3D::dotProduct(p1World, bNorm) + QVector3D::dotProduct(p2OrP3World, bNorm));
            }
            outDatum.normalOrAxis = bNorm;
            outDatum.originWorld = mid + (planeRhs - QVector3D::dotProduct(mid, bNorm) + static_cast<float>(offsetMm)) * bNorm;
            buildOrthonormalPlaneAxes(bNorm, outDatum.xAxis, outDatum.yAxis);
            outDatum.halfWidthMm = std::max(55.0f, 0.7f * (p2OrP3World - p1World).length());
            outDatum.halfHeightMm = std::max(42.0f, outDatum.halfWidthMm * 0.75f);
            return true;
        }
        case DatumPlaneMethod::AngleAroundEdge:
        {
            if (n1OrP2World.lengthSquared() < 1.0e-8f || n2OrEdgeDirWorld.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("成角度基准面需要有效的参考平面与旋转直线边。");
                return false;
            }
            const QVector3D refNorm = n1OrP2World.normalized();
            const QVector3D edgeDir = n2OrEdgeDirWorld.normalized();
            QVector3D rotNorm = rotateVectorRodrigues(refNorm, edgeDir, angleDeg);
            if (rotNorm.lengthSquared() < 1.0e-8f)
                rotNorm = refNorm;
            rotNorm.normalize();
            outDatum.normalOrAxis = rotNorm;
            outDatum.originWorld = p2OrP3World + rotNorm * static_cast<float>(offsetMm);
            buildOrthonormalPlaneAxes(rotNorm, outDatum.xAxis, outDatum.yAxis, edgeDir);
            return true;
        }
        case DatumPlaneMethod::ThreePoints:
        {
            const QVector3D v1 = n1OrP2World - p1World;
            const QVector3D v2 = p2OrP3World - p1World;
            const QVector3D cr = QVector3D::crossProduct(v1, v2);
            if (cr.lengthSquared() < 1.0e-6f)
            {
                outError = QStringLiteral("所选空间三点共线，无法唯一确定基准平面。");
                return false;
            }
            const QVector3D n = cr.normalized();
            outDatum.normalOrAxis = n;
            outDatum.originWorld = (p1World + n1OrP2World + p2OrP3World) / 3.0f + n * static_cast<float>(offsetMm);
            buildOrthonormalPlaneAxes(n, outDatum.xAxis, outDatum.yAxis, v1.normalized());
            return true;
        }
        case DatumPlaneMethod::NormalToCurve:
        {
            if (n1OrP2World.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("曲线切向矢量无效，请重新拾取空间曲线或边。");
                return false;
            }
            const QVector3D n = n1OrP2World.normalized();
            outDatum.normalOrAxis = n;
            outDatum.originWorld = p1World + n * static_cast<float>(offsetMm);
            buildOrthonormalPlaneAxes(n, outDatum.xAxis, outDatum.yAxis);
            return true;
        }
        }
        return false;
    }

    bool MxAssemblyDocument::computeDatumAxis(DatumAxisMethod method,
                                              const QVector3D& p1World,
                                              const QVector3D& d1OrP2World,
                                              const QVector3D& p2World,
                                              const QVector3D& n2World,
                                              DatumObject& outDatum,
                                              QString& outError)
    {
        outDatum = DatumObject{};
        outDatum.kind = DatumKind::Axis;
        outDatum.axisMethod = method;
        outDatum.halfWidthMm = 70.0f;

        switch (method)
        {
        case DatumAxisMethod::InferredCylinderAxis:
        case DatumAxisMethod::PointAndDirection:
        {
            if (d1OrP2World.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("基准轴方向矢量无效，请拾取回转面、圆边或有效方向。");
                return false;
            }
            outDatum.originWorld = p1World;
            outDatum.normalOrAxis = d1OrP2World.normalized();
            return true;
        }
        case DatumAxisMethod::TwoPoints:
        {
            const QVector3D delta = d1OrP2World - p1World;
            const float len = delta.length();
            if (len < 1.0e-3f)
            {
                outError = QStringLiteral("所选两点重合，无法构造基准轴。");
                return false;
            }
            outDatum.originWorld = 0.5f * (p1World + d1OrP2World);
            outDatum.normalOrAxis = delta / len;
            outDatum.halfWidthMm = std::max(50.0f, len * 0.72f);
            return true;
        }
        case DatumAxisMethod::TwoPlanesIntersection:
        {
            if (d1OrP2World.lengthSquared() < 1.0e-8f || n2World.lengthSquared() < 1.0e-8f)
            {
                outError = QStringLiteral("两平面交线基准轴需要两个有效的参考平面。");
                return false;
            }
            const QVector3D n1 = d1OrP2World.normalized();
            const QVector3D n2 = n2World.normalized();
            const QVector3D axisDir = QVector3D::crossProduct(n1, n2);
            if (axisDir.lengthSquared() < 1.0e-5f)
            {
                outError = QStringLiteral("所选两平面相互平行，不存在唯一交线。");
                return false;
            }
            // 求交线上距 mid = 0.5*(p1+p2) 最近的点: X = mid + a*n1 + b*n2
            const QVector3D mid = 0.5f * (p1World + p2World);
            const float c1 = QVector3D::dotProduct(p1World - mid, n1);
            const float c2 = QVector3D::dotProduct(p2World - mid, n2);
            const float d12 = QVector3D::dotProduct(n1, n2);
            const float det = 1.0f - d12 * d12;
            const float a = (c1 - d12 * c2) / std::max(det, 1.0e-6f);
            const float b = (c2 - d12 * c1) / std::max(det, 1.0e-6f);
            outDatum.originWorld = mid + a * n1 + b * n2;
            outDatum.normalOrAxis = axisDir.normalized();
            return true;
        }
        }
        return false;
    }

    DatumObject MxAssemblyDocument::makeDatumCsys(const QVector3D& originWorld,
                                                  const QVector3D& xDirWorld,
                                                  const QVector3D& zDirWorld,
                                                  const QString& name)
    {
        DatumObject d;
        d.kind = DatumKind::Csys;
        d.name = name;
        d.originWorld = originWorld;
        d.normalOrAxis = zDirWorld.lengthSquared() > 1e-8f ? zDirWorld.normalized() : QVector3D(0.0f, 0.0f, 1.0f);
        buildOrthonormalPlaneAxes(d.normalOrAxis, d.xAxis, d.yAxis, xDirWorld);
        d.halfWidthMm = 42.0f;
        return d;
    }

    // =========================================================================
    // 2. 空间锚点-法向持久拓扑命名与参数化特征历史树 (Part Feature Navigator DAG)
    // =========================================================================
    const PartFeatureTimeline* MxAssemblyDocument::partTimeline(uint32_t nodeId) const
    {
        const auto it = m_featureTimelines.find(nodeId);
        return (it != m_featureTimelines.end()) ? &it->second : nullptr;
    }

    std::vector<PersistentTopoRef> MxAssemblyDocument::capturePersistentTopoRefs(
        uint32_t nodeId,
        TopoKind kind,
        const std::vector<uint32_t>& subIndices) const
    {
        std::vector<PersistentTopoRef> out;
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!p)
            return out;

        out.reserve(subIndices.size());
        for (uint32_t idx : subIndices)
        {
            PersistentTopoRef ref;
            ref.topoKindRaw = static_cast<uint8_t>(kind);
            ref.fallbackSubIndex = idx;

            if (kind == TopoKind::Face && idx >= 1 && static_cast<int>(idx) <= p->faceMap.Extent())
            {
                const QVector3D rawCenter = computeFaceLocalCentroid(*p, idx);
                ref.localAnchorPt = normalizePointInBounds(rawCenter, p->localBounds);
                if (idx < p->faceMeta.size())
                {
                    ref.localDirOrNormal = p->faceMeta[idx].axis;
                    ref.characteristicRadius = p->faceMeta[idx].radius;
                }
                out.push_back(ref);
            }
            else if (kind == TopoKind::Edge && idx >= 1 && static_cast<int>(idx) <= p->edgeMap.Extent())
            {
                QVector3D unitTang(0, 0, 1);
                const QVector3D rawMid = computeEdgeLocalMidpoint(*p, idx, &unitTang);
                ref.localAnchorPt = normalizePointInBounds(rawMid, p->localBounds);
                ref.localDirOrNormal = unitTang;
                if (idx < p->edgeMeta.size())
                    ref.characteristicRadius = p->edgeMeta[idx].radius;
                out.push_back(ref);
            }
        }
        return out;
    }

    std::vector<uint32_t> MxAssemblyDocument::resolvePersistentTopoRefs(
        uint32_t protoId,
        TopoKind expectedKind,
        const std::vector<PersistentTopoRef>& refs) const
    {
        std::vector<uint32_t> resolved;
        const PartPrototype* p = prototype(protoId);
        if (!p || refs.empty())
            return resolved;

        if (expectedKind == TopoKind::Face)
        {
            const int nFaces = p->faceMap.Extent();
            if (nFaces <= 0)
                return resolved;
            std::vector<QVector3D> normCenters(static_cast<std::size_t>(nFaces + 1));
            for (int fi = 1; fi <= nFaces; ++fi)
                normCenters[static_cast<std::size_t>(fi)] = normalizePointInBounds(
                    computeFaceLocalCentroid(*p, static_cast<uint32_t>(fi)), p->localBounds);

            for (const auto& ref : refs)
            {
                if (static_cast<TopoKind>(ref.topoKindRaw) != TopoKind::Face)
                    continue;
                int bestIdx = 0;
                double bestCost = 1.0e18;
                const bool hasRefDir = ref.localDirOrNormal.lengthSquared() > 1.0e-6f;
                const QVector3D refDir = hasRefDir ? ref.localDirOrNormal.normalized() : QVector3D(0, 0, 1);

                for (int fi = 1; fi <= nFaces; ++fi)
                {
                    const auto& fm = p->faceMeta[static_cast<std::size_t>(fi)];
                    double dirPenalty = 0.0;
                    if (hasRefDir && fm.axis.lengthSquared() > 1.0e-6f)
                    {
                        const double dotVal = (ref.characteristicRadius > 1.0e-4)
                            ? std::abs(QVector3D::dotProduct(refDir, fm.axis.normalized()))
                            : static_cast<double>(QVector3D::dotProduct(refDir, fm.axis.normalized()));
                        if (dotVal < 0.65)
                            continue;
                        dirPenalty = (1.0 - dotVal) * 2.5;
                    }
                    double radPenalty = 0.0;
                    if (ref.characteristicRadius > 1.0e-4 || fm.radius > 1.0e-4)
                    {
                        const double maxR = std::max({1.0, ref.characteristicRadius, fm.radius});
                        radPenalty = std::abs(ref.characteristicRadius - fm.radius) / maxR * 1.5;
                    }
                    const double distNorm = (normCenters[static_cast<std::size_t>(fi)] - ref.localAnchorPt).length();
                    const double cost = distNorm + dirPenalty + radPenalty;
                    if (cost < bestCost)
                    {
                        bestCost = cost;
                        bestIdx = fi;
                    }
                }
                if (bestIdx <= 0 && ref.fallbackSubIndex >= 1 && static_cast<int>(ref.fallbackSubIndex) <= nFaces)
                    bestIdx = static_cast<int>(ref.fallbackSubIndex);
                if (bestIdx > 0 && std::find(resolved.begin(), resolved.end(), static_cast<uint32_t>(bestIdx)) == resolved.end())
                    resolved.push_back(static_cast<uint32_t>(bestIdx));
            }
        }
        else if (expectedKind == TopoKind::Edge)
        {
            const int nEdges = p->edgeMap.Extent();
            if (nEdges <= 0)
                return resolved;
            std::vector<QVector3D> normMids(static_cast<std::size_t>(nEdges + 1));
            std::vector<QVector3D> tangs(static_cast<std::size_t>(nEdges + 1));
            for (int ei = 1; ei <= nEdges; ++ei)
            {
                QVector3D t(0, 0, 1);
                const QVector3D mid = computeEdgeLocalMidpoint(*p, static_cast<uint32_t>(ei), &t);
                normMids[static_cast<std::size_t>(ei)] = normalizePointInBounds(mid, p->localBounds);
                tangs[static_cast<std::size_t>(ei)] = t;
            }

            for (const auto& ref : refs)
            {
                if (static_cast<TopoKind>(ref.topoKindRaw) != TopoKind::Edge)
                    continue;
                int bestIdx = 0;
                double bestCost = 1.0e18;
                const bool hasRefDir = ref.localDirOrNormal.lengthSquared() > 1.0e-6f;
                const QVector3D refDir = hasRefDir ? ref.localDirOrNormal.normalized() : QVector3D(0, 0, 1);

                for (int ei = 1; ei <= nEdges; ++ei)
                {
                    double dirPenalty = 0.0;
                    if (hasRefDir && tangs[static_cast<std::size_t>(ei)].lengthSquared() > 1.0e-6f)
                    {
                        const double absDot = std::abs(QVector3D::dotProduct(
                            refDir, tangs[static_cast<std::size_t>(ei)].normalized()));
                        if (absDot < 0.65)
                            continue;
                        dirPenalty = (1.0 - absDot) * 2.0;
                    }
                    double radPenalty = 0.0;
                    const double candRad = (ei < static_cast<int>(p->edgeMeta.size())) ? p->edgeMeta[ei].radius : 0.0;
                    if (ref.characteristicRadius > 1.0e-4 || candRad > 1.0e-4)
                    {
                        const double maxR = std::max({1.0, ref.characteristicRadius, candRad});
                        radPenalty = std::abs(ref.characteristicRadius - candRad) / maxR * 1.5;
                    }
                    const double distNorm = (normMids[static_cast<std::size_t>(ei)] - ref.localAnchorPt).length();
                    const double cost = distNorm + dirPenalty + radPenalty;
                    if (cost < bestCost)
                    {
                        bestCost = cost;
                        bestIdx = ei;
                    }
                }
                if (bestIdx <= 0 && ref.fallbackSubIndex >= 1 && static_cast<int>(ref.fallbackSubIndex) <= nEdges)
                    bestIdx = static_cast<int>(ref.fallbackSubIndex);
                if (bestIdx > 0 && std::find(resolved.begin(), resolved.end(), static_cast<uint32_t>(bestIdx)) == resolved.end())
                    resolved.push_back(static_cast<uint32_t>(bestIdx));
            }
        }
        return resolved;
    }

    uint32_t MxAssemblyDocument::recordPartFeature(PartFeatureRecord rec)
    {
        if (rec.targetNodeId == 0)
            return 0;
        auto& tl = m_featureTimelines[rec.targetNodeId];
        if (tl.features.empty())
            tl.baseProtoId = rec.preFeatureProtoId;

        if (tl.rollbackCount >= 0 && tl.rollbackCount < static_cast<int>(tl.features.size()))
        {
            // 若在历史回滚态插入新特征，将其插入当前回滚游标处并顺移后续特征（或按参数化造型惯例插入至当前位置）
            rec.featureId = m_nextFeatureId++;
            if (rec.name.trimmed().isEmpty())
                rec.name = QStringLiteral("特征_%1").arg(rec.featureId);
            tl.features.insert(tl.features.begin() + tl.rollbackCount, rec);
            tl.rollbackCount += 1;
            ++m_revision;
            return rec.featureId;
        }

        rec.featureId = m_nextFeatureId++;
        if (rec.name.trimmed().isEmpty())
            rec.name = QStringLiteral("特征_%1").arg(rec.featureId);
        tl.features.push_back(std::move(rec));
        ++m_revision;
        return tl.features.back().featureId;
    }

    const PartFeatureRecord* MxAssemblyDocument::findFeatureRecord(uint32_t featureId, uint32_t* outNodeId) const
    {
        for (const auto& kv : m_featureTimelines)
        {
            for (const auto& f : kv.second.features)
            {
                if (f.featureId == featureId)
                {
                    if (outNodeId)
                        *outNodeId = kv.first;
                    return &f;
                }
            }
        }
        return nullptr;
    }

    bool MxAssemblyDocument::replaySingleFeatureRecord(uint32_t nodeId,
                                                       PartFeatureRecord& rec,
                                                       QString& outError,
                                                       const SketchProfileResolver& sketchResolver)
    {
        AssemblyNode* n = mutableNode(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("特征重算目标部件不存在。");
            return false;
        }

        rec.preFeatureProtoId = n->protoId;
        if (rec.sketchIndex >= 0 && sketchResolver)
        {
            const TopoDS_Shape refreshed = sketchResolver(rec.sketchIndex);
            if (!refreshed.IsNull())
                rec.cachedSectionOrCurve = refreshed;
        }

        auto assignWorldShapeAsBaseProto = [&](const TopoDS_Shape& worldShape) -> uint32_t
        {
            if (worldShape.IsNull())
                return 0;
            bool invOk = false;
            const QMatrix4x4 invW = n->worldTransform.inverted(&invOk);
            const TopoDS_Shape localSh = invOk
                ? BRepBuilderAPI_Transform(worldShape, toTrsfDatum(invW), true).Shape()
                : worldShape;
            const uint32_t newProto = addPrototypeFromShape(
                n->name + QStringLiteral("_HistProto"), localSh, effectiveNodeColor(nodeId));
            if (newProto != 0)
                setNodePrototypeId(nodeId, newProto);
            return newProto;
        };

        uint32_t newProtoId = 0;
        switch (rec.kind)
        {
        case FeatureRecordKind::Extrude:
        {
            ExtrudeFeatureSpec spec;
            spec.sectionWorldShape = rec.cachedSectionOrCurve;
            spec.directionWorld = rec.vecDir;
            spec.endDepthMm = rec.p1;
            spec.startOffsetMm = rec.p2;
            spec.draftAngleDeg = rec.p3;
            spec.thinWallMm = rec.p4;
            spec.symmetric = rec.flagA;
            spec.throughAll = rec.flagB;
            spec.boolMode = static_cast<FeatureBoolMode>(rec.modeA);
            spec.targetNodeId = nodeId;
            spec.featureName = rec.name;
            if (rec.preFeatureProtoId == 0 || spec.boolMode == FeatureBoolMode::CreateNew)
                newProtoId = assignWorldShapeAsBaseProto(buildExtrudeToolShape(spec, outError));
            else
                newProtoId = applyExtrudeFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::Revolve:
        {
            RevolveFeatureSpec spec;
            spec.sectionWorldShape = rec.cachedSectionOrCurve;
            spec.axisOriginWorld = rec.vecOrigin;
            spec.axisDirWorld = rec.vecDir;
            spec.sweepAngleDeg = rec.p1;
            spec.startAngleDeg = rec.p2;
            spec.boolMode = static_cast<FeatureBoolMode>(rec.modeA);
            spec.targetNodeId = nodeId;
            spec.featureName = rec.name;
            if (rec.preFeatureProtoId == 0 || spec.boolMode == FeatureBoolMode::CreateNew)
                newProtoId = assignWorldShapeAsBaseProto(buildRevolveToolShape(spec, outError));
            else
                newProtoId = applyRevolveFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::Hole:
        {
            HoleFeatureSpec spec;
            spec.form = static_cast<HoleFormKind>(rec.modeA);
            spec.positionWorld = rec.vecOrigin;
            spec.drillDirWorld = rec.vecDir;
            spec.diameterMm = rec.p1;
            spec.depthMm = rec.p2;
            spec.cboreDiameterMm = rec.p3;
            spec.cboreDepthMm = rec.p4;
            spec.csinkDiameterMm = rec.p5;
            spec.csinkAngleDeg = (rec.p6 > 1.0) ? rec.p6 : 90.0;
            spec.tipAngleDeg = (rec.modeB > 0) ? static_cast<double>(rec.modeB) : 118.0;
            spec.throughAll = rec.flagB;
            spec.targetNodeId = nodeId;
            spec.featureName = rec.name;

            // 若记录了孔口放置平面持久拓扑引用，上游尺寸变化后自动将孔口中心随新平面平移！
            if (!rec.topoRefs.empty() && n->protoId != 0)
            {
                const auto faceIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
                const PartPrototype* curP = prototype(n->protoId);
                if (!faceIds.empty() && curP && faceIds.front() < curP->faceMeta.size())
                {
                    const auto& fm = curP->faceMeta[faceIds.front()];
                    if (fm.kind == AnalyticFeatureMeta::FeatureKind::Plane)
                    {
                        const QVector3D wPlanePt = n->worldTransform.map(fm.origin);
                        QVector3D wPlaneN = n->worldTransform.mapVector(fm.axis);
                        if (wPlaneN.lengthSquared() > 1e-8f)
                        {
                            wPlaneN.normalize();
                            const float shift = QVector3D::dotProduct(wPlanePt - spec.positionWorld, wPlaneN);
                            spec.positionWorld += wPlaneN * shift;
                            rec.vecOrigin = spec.positionWorld;
                        }
                    }
                }
            }
            newProtoId = applyHoleFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::Primitive:
        {
            ParametricPrimitiveSpec pSpec;
            pSpec.kind = static_cast<PrimitiveKind>(rec.modeB);
            pSpec.p1 = rec.p1;
            pSpec.p2 = rec.p2;
            pSpec.p3 = rec.p3;
            const auto bm = static_cast<FeatureBoolMode>(rec.modeA);
            if (rec.preFeatureProtoId == 0 || bm == FeatureBoolMode::CreateNew)
                newProtoId = assignWorldShapeAsBaseProto(buildPositionedPrimitiveWorldShape(pSpec, rec.vecOrigin, rec.vecDir, outError));
            else
                newProtoId = applyPositionedPrimitiveFeature(pSpec, rec.vecOrigin, rec.vecDir, bm, nodeId, rec.name, effectiveNodeColor(nodeId), outError);
            break;
        }
        case FeatureRecordKind::SweptSection:
        {
            SweptSectionSpec spec;
            spec.sectionWorldShape = rec.cachedSectionOrCurve;
            spec.spineWorldWire = rec.cachedSpineOrTool;
            spec.twistAngleDeg = rec.p2;
            spec.endScaleFactor = (rec.p3 > 0.05) ? rec.p3 : 1.0;
            spec.makeSolid = rec.flagB;
            spec.frenetMode = rec.flagA;
            spec.boolModeRaw = static_cast<uint8_t>(rec.modeA);
            spec.targetNodeId = nodeId;
            spec.featureName = rec.name;
            if (rec.preFeatureProtoId == 0 || static_cast<FeatureBoolMode>(rec.modeA) == FeatureBoolMode::CreateNew)
                newProtoId = assignWorldShapeAsBaseProto(buildSweptSectionWorldShape(spec, outError));
            else
                newProtoId = applySweptSectionFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::EdgeFillet:
        {
            const auto edgeIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Edge, rec.topoRefs);
            newProtoId = applyEdgeFillet(nodeId, edgeIds, rec.p1, outError);
            break;
        }
        case FeatureRecordKind::VarRadiusFillet:
        {
            VarRadiusFilletSpec spec;
            spec.targetNodeId = nodeId;
            spec.edgeSubIndices = resolvePersistentTopoRefs(n->protoId, TopoKind::Edge, rec.topoRefs);
            spec.startRadiusMm = rec.p1;
            spec.endRadiusMm = rec.p2;
            spec.midRadiusMm = rec.p3;
            spec.useMidRadius = rec.flagA;
            spec.featureName = rec.name;
            newProtoId = applyVarRadiusFilletFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::FaceBlend:
        {
            const auto faceIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
            if (faceIds.size() >= 2)
            {
                FaceBlendSpec spec;
                spec.targetNodeId = nodeId;
                spec.faceASubIndex = faceIds[0];
                spec.faceBSubIndex = faceIds[1];
                spec.radiusMm = rec.p1;
                spec.featureName = rec.name;
                newProtoId = applyFaceBlendFeature(spec, outError);
            }
            else
            {
                outError = QStringLiteral("面倒圆两侧参考面在上游几何变更后未能匹配。");
            }
            break;
        }
        case FeatureRecordKind::EdgeChamfer:
        {
            const auto edgeIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Edge, rec.topoRefs);
            newProtoId = applyAdvancedChamfer(nodeId, edgeIds, static_cast<ChamferMode>(rec.modeA), rec.p1, rec.p2, outError);
            break;
        }
        case FeatureRecordKind::ShellHollow:
        {
            const auto faceIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
            newProtoId = applyFaceShellHollow(nodeId, faceIds, rec.p1, outError);
            break;
        }
        case FeatureRecordKind::DraftFaces:
        {
            const auto faceIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
            newProtoId = applyDraftFaces(nodeId, faceIds, rec.vecDir, rec.vecOrigin, rec.p1, outError);
            break;
        }
        case FeatureRecordKind::OffsetThicken:
        {
            newProtoId = applyOffsetOrThickenShape(nodeId, rec.p1, outError);
            break;
        }
        case FeatureRecordKind::Rib:
        {
            RibFeatureSpec spec;
            spec.profileCurveWorld = rec.cachedSectionOrCurve;
            spec.sketchOriginWorld = rec.vecOrigin;
            spec.sketchNormalWorld = rec.vecAux;
            spec.intoBodyDirWorld = rec.vecDir;
            spec.thicknessMm = rec.p1;
            spec.draftAngleDeg = rec.p2;
            spec.parallelToSketchPlane = rec.flagA;
            spec.targetNodeId = nodeId;
            spec.featureName = rec.name;
            newProtoId = applyRibFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::Thread:
        {
            const auto faceIds = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
            if (!faceIds.empty())
            {
                ThreadFeatureSpec spec;
                spec.targetNodeId = nodeId;
                spec.cylinderFaceSubIndex = faceIds.front();
                spec.pitchMm = rec.p1;
                spec.threadLengthMm = rec.p2;
                spec.customDepthMm = rec.p3;
                spec.leftHand = rec.flagA;
                spec.designation = rec.name;
                newProtoId = applyThreadFeature(spec, outError);
            }
            else
            {
                outError = QStringLiteral("螺纹承载圆柱面在上游变更后未能匹配。");
            }
            break;
        }
        case FeatureRecordKind::TrimBodyOrSheet:
        {
            TrimBodySpec spec;
            spec.targetNodeId = nodeId;
            spec.planeOriginWorld = rec.vecOrigin;
            spec.planeNormalWorld = rec.vecDir;
            spec.cutterSheetNodeId = static_cast<uint32_t>(std::max(0, rec.modeA));
            spec.reverseKeepSide = rec.flagA;
            spec.featureName = rec.name;
            newProtoId = applyTrimBodyOrSheetFeature(spec, outError);
            break;
        }
        case FeatureRecordKind::ExtendSheet:
        {
            ExtendSheetSpec spec;
            spec.targetNodeId = nodeId;
            spec.faceOrEdgeSubIndices = resolvePersistentTopoRefs(n->protoId, TopoKind::Face, rec.topoRefs);
            spec.extensionLengthMm = rec.p1;
            spec.featureName = rec.name;
            newProtoId = applyExtendSheetFeature(spec, outError);
            break;
        }
        default:
            outError = QStringLiteral("暂不支持该类型特征的历史重算。");
            return false;
        }

        if (newProtoId == 0)
            return false;
        rec.resultProtoId = newProtoId;
        return true;
    }

    bool MxAssemblyDocument::replayPartTimeline(uint32_t nodeId,
                                                QString& outError,
                                                const SketchProfileResolver& sketchResolver)
    {
        const auto it = m_featureTimelines.find(nodeId);
        if (it == m_featureTimelines.end())
            return true;
        PartFeatureTimeline& tl = it->second;
        AssemblyNode* n = mutableNode(nodeId);
        if (!n || n->isSubAssembly)
            return false;

        const uint32_t backupProtoId = n->protoId;
        if (tl.baseProtoId != 0)
            setNodePrototypeId(nodeId, tl.baseProtoId);
        else
            n->protoId = 0;

        const int totalCount = static_cast<int>(tl.features.size());
        const int limit = (tl.rollbackCount >= 0) ? std::min(tl.rollbackCount, totalCount) : totalCount;

        if (tl.baseProtoId == 0 && limit == 0 && totalCount > 0)
        {
            setNodePrototypeId(nodeId, backupProtoId);
            outError = QStringLiteral("不能回滚至首个基座毛坯特征之前。");
            return false;
        }

        for (int i = 0; i < limit; ++i)
        {
            PartFeatureRecord& rec = tl.features[static_cast<std::size_t>(i)];
            if (rec.suppressed)
            {
                if (i == 0 && tl.baseProtoId == 0)
                {
                    rec.suppressed = false;
                    setNodePrototypeId(nodeId, backupProtoId);
                    outError = QStringLiteral("首个基座毛坯特征不可被抑制。");
                    return false;
                }
                continue;
            }
            if (!replaySingleFeatureRecord(nodeId, rec, outError, sketchResolver))
            {
                // 回滚至事务重算前的安全原型快照，防止中间态损坏零件几何！
                setNodePrototypeId(nodeId, backupProtoId);
                return false;
            }
        }
        ++m_revision;
        return true;
    }

    bool MxAssemblyDocument::updateFeatureRecordAndReplay(uint32_t featureId,
                                                          const PartFeatureRecord& updated,
                                                          QString& outError,
                                                          const SketchProfileResolver& sketchResolver)
    {
        for (auto& kv : m_featureTimelines)
        {
            for (auto& rec : kv.second.features)
            {
                if (rec.featureId == featureId)
                {
                    const PartFeatureRecord backup = rec;
                    rec = updated;
                    rec.featureId = featureId;
                    rec.targetNodeId = kv.first;
                    if (!replayPartTimeline(kv.first, outError, sketchResolver))
                    {
                        rec = backup;
                        return false;
                    }
                    return true;
                }
            }
        }
        outError = QStringLiteral("未找到待更新的特征历史记录。");
        return false;
    }

    bool MxAssemblyDocument::setFeatureSuppressedAndReplay(uint32_t featureId,
                                                           bool suppressed,
                                                           QString& outError,
                                                           const SketchProfileResolver& sketchResolver)
    {
        for (auto& kv : m_featureTimelines)
        {
            for (auto& rec : kv.second.features)
            {
                if (rec.featureId == featureId)
                {
                    const bool oldVal = rec.suppressed;
                    rec.suppressed = suppressed;
                    if (!replayPartTimeline(kv.first, outError, sketchResolver))
                    {
                        rec.suppressed = oldVal;
                        return false;
                    }
                    return true;
                }
            }
        }
        outError = QStringLiteral("未找到目标特征记录。");
        return false;
    }

    bool MxAssemblyDocument::rollbackPartToFeatureCount(uint32_t nodeId,
                                                        int activeCount,
                                                        QString& outError,
                                                        const SketchProfileResolver& sketchResolver)
    {
        const auto it = m_featureTimelines.find(nodeId);
        if (it == m_featureTimelines.end())
            return false;
        PartFeatureTimeline& tl = it->second;
        const int oldRollback = tl.rollbackCount;
        const int total = static_cast<int>(tl.features.size());
        tl.rollbackCount = (activeCount < 0 || activeCount >= total) ? -1 : activeCount;
        if (!replayPartTimeline(nodeId, outError, sketchResolver))
        {
            tl.rollbackCount = oldRollback;
            return false;
        }
        return true;
    }

    bool MxAssemblyDocument::deleteFeatureAndReplay(uint32_t featureId,
                                                    QString& outError,
                                                    const SketchProfileResolver& sketchResolver)
    {
        for (auto& kv : m_featureTimelines)
        {
            auto& vec = kv.second.features;
            for (std::size_t i = 0; i < vec.size(); ++i)
            {
                if (vec[i].featureId == featureId)
                {
                    if (i == 0 && kv.second.baseProtoId == 0 && vec.size() > 1)
                    {
                        outError = QStringLiteral("该特征为后续特征的基座毛坯，请先删除下游依赖特征。");
                        return false;
                    }
                    const PartFeatureRecord backup = vec[i];
                    vec.erase(vec.begin() + static_cast<std::ptrdiff_t>(i));
                    if (kv.second.rollbackCount > static_cast<int>(vec.size()))
                        kv.second.rollbackCount = -1;
                    if (!vec.empty() || kv.second.baseProtoId != 0)
                    {
                        if (!replayPartTimeline(kv.first, outError, sketchResolver))
                        {
                            vec.insert(vec.begin() + static_cast<std::ptrdiff_t>(i), backup);
                            return false;
                        }
                    }
                    return true;
                }
            }
        }
        outError = QStringLiteral("未找到待删除的特征记录。");
        return false;
    }
} // namespace MxGeo
