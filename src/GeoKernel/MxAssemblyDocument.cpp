#include "MxAssemblyDocument.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRepGProp_Face.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <DESTEP_Parameters.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <Geom_Surface.hxx>
#include <IGESCAFControl_Reader.hxx>
#include <IGESControl_Reader.hxx>
#include <Interface_Static.hxx>
#include <Poly_Polygon3D.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_Color.hxx>
#include <RWGltf_CafReader.hxx>
#include <RWObj_CafReader.hxx>
#include <RWStl.hxx>
#include <Resource_Unicode.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_Writer.hxx>
#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TCollection_HAsciiString.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDF_Tool.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_MaterialTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Sphere.hxx>
#include <gp_Torus.hxx>
#include <gp_Trsf.hxx>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QtGui/private/qzipreader_p.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace MxGeo
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        uint32_t packAbgr(const QColor& c, uint8_t alpha = 255)
        {
            return (static_cast<uint32_t>(alpha) << 24)
                 | (static_cast<uint32_t>(c.blue()) << 16)
                 | (static_cast<uint32_t>(c.green()) << 8)
                 | static_cast<uint32_t>(c.red());
        }

        QMatrix4x4 trsfToQMatrix(const gp_Trsf& tr)
        {
            QMatrix4x4 m;
            m.setToIdentity();
            for (int r = 1; r <= 3; ++r)
            {
                for (int c = 1; c <= 3; ++c)
                    m(r - 1, c - 1) = static_cast<float>(tr.Value(r, c));
                m(r - 1, 3) = static_cast<float>(tr.TranslationPart().Coord(r));
            }
            return m;
        }

        gp_Trsf qMatrixToTrsf(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        QString decodeStepStringLiteral(const QByteArray& rawLiteral);

        QString readXcafLabelName(const TDF_Label& lbl, const QString& fallback)
        {
            Handle(TDataStd_Name) nameAttr;
            if (lbl.FindAttribute(TDataStd_Name::GetID(), nameAttr) && !nameAttr.IsNull())
            {
                const TCollection_ExtendedString& ext = nameAttr->Get();
                QString s = QString::fromUtf16(reinterpret_cast<const ushort*>(ext.ToExtString()), ext.Length()).trimmed();
                if (s.contains(QStringLiteral("\\X2\\")) || s.contains(QStringLiteral("MXUHEX_")))
                    s = decodeStepStringLiteral(s.toUtf8());
                if (!s.isEmpty())
                    return s;
            }
            return fallback;
        }

        QString xcafLabelEntryKey(const TDF_Label& lbl)
        {
            TCollection_AsciiString entry;
            TDF_Tool::Entry(lbl, entry);
            return QString::fromLatin1(entry.ToCString());
        }

        QColor quantityToQColor(const Quantity_Color& qc)
        {
            Standard_Real r = 0.0;
            Standard_Real g = 0.0;
            Standard_Real b = 0.0;
            qc.Values(r, g, b, Quantity_TOC_sRGB);
            return QColor::fromRgbF(
                std::clamp(r, 0.0, 1.0),
                std::clamp(g, 0.0, 1.0),
                std::clamp(b, 0.0, 1.0));
        }

        AnalyticFeatureMeta transformFeatureToWorld(const AnalyticFeatureMeta& local, const QMatrix4x4& worldMtx)
        {
            AnalyticFeatureMeta out = local;
            out.origin   = worldMtx.map(local.origin);
            out.axisEndA = worldMtx.map(local.axisEndA);
            out.axisEndB = worldMtx.map(local.axisEndB);
            QVector3D wAxis = worldMtx.mapVector(local.axis);
            if (wAxis.lengthSquared() > 1e-12f)
                wAxis.normalize();
            out.axis = wAxis;
            const float scaleApprox = worldMtx.mapVector(QVector3D(1.0f, 0.0f, 0.0f)).length();
            out.radius     = local.radius * scaleApprox;
            out.spanLength = local.spanLength * scaleApprox;
            return out;
        }

        bool intersectRayTriangle(const QVector3D& orig,
                                  const QVector3D& dir,
                                  const QVector3D& v0,
                                  const QVector3D& v1,
                                  const QVector3D& v2,
                                  float& outT)
        {
            const QVector3D e1 = v1 - v0;
            const QVector3D e2 = v2 - v0;
            const QVector3D h = QVector3D::crossProduct(dir, e2);
            const float a = QVector3D::dotProduct(e1, h);
            if (std::abs(a) < 1e-8f)
                return false;
            const float f = 1.0f / a;
            const QVector3D s = orig - v0;
            const float u = f * QVector3D::dotProduct(s, h);
            if (u < 0.0f || u > 1.0f)
                return false;
            const QVector3D q = QVector3D::crossProduct(s, e1);
            const float v = f * QVector3D::dotProduct(dir, q);
            if (v < 0.0f || u + v > 1.0f)
                return false;
            const float t = f * QVector3D::dotProduct(e2, q);
            if (t <= 1e-4f)
                return false;
            outT = t;
            return true;
        }

        bool intersectRayAabb(const QVector3D& orig,
                              const QVector3D& dir,
                              const BBox3D& box)
        {
            if (!box.isValid())
                return false;
            float tmin = 0.0f;
            float tmax = 1e30f;
            for (int i = 0; i < 3; ++i)
            {
                const float o = (i == 0) ? orig.x() : (i == 1 ? orig.y() : orig.z());
                const float d = (i == 0) ? dir.x()  : (i == 1 ? dir.y()  : dir.z());
                const float bmin = (i == 0) ? box.minPt.x() : (i == 1 ? box.minPt.y() : box.minPt.z());
                const float bmax = (i == 0) ? box.maxPt.x() : (i == 1 ? box.maxPt.y() : box.maxPt.z());
                if (std::abs(d) < 1e-8f)
                {
                    if (o < bmin - 0.5f || o > bmax + 0.5f)
                        return false;
                }
                else
                {
                    float t1 = (bmin - 0.5f - o) / d;
                    float t2 = (bmax + 0.5f - o) / d;
                    if (t1 > t2)
                        std::swap(t1, t2);
                    tmin = std::max(tmin, t1);
                    tmax = std::min(tmax, t2);
                    if (tmin > tmax)
                        return false;
                }
            }
            return true;
        }
    } // namespace

    void BBox3D::expand(const QVector3D& p)
    {
        minPt.setX(std::min(minPt.x(), p.x()));
        minPt.setY(std::min(minPt.y(), p.y()));
        minPt.setZ(std::min(minPt.z(), p.z()));
        maxPt.setX(std::max(maxPt.x(), p.x()));
        maxPt.setY(std::max(maxPt.y(), p.y()));
        maxPt.setZ(std::max(maxPt.z(), p.z()));
    }

    void BBox3D::expandBox(const BBox3D& b, const QMatrix4x4& tr)
    {
        if (!b.isValid())
            return;
        const float xs[2] = {b.minPt.x(), b.maxPt.x()};
        const float ys[2] = {b.minPt.y(), b.maxPt.y()};
        const float zs[2] = {b.minPt.z(), b.maxPt.z()};
        for (float x : xs)
            for (float y : ys)
                for (float z : zs)
                    expand(tr.map(QVector3D(x, y, z)));
    }

    QString AnalyticFeatureMeta::summaryText(const QMatrix4x4& worldMtx) const
    {
        const AnalyticFeatureMeta w = transformFeatureToWorld(*this, worldMtx);
        switch (w.kind)
        {
        case FeatureKind::Cylinder:
            return QStringLiteral("%1 Ø%2 mm · 轴心 %3, %4, %5 · 轴向 %6, %7, %8")
                .arg(w.isInternalHole ? QStringLiteral("圆柱内孔") : QStringLiteral("外圆柱轴颈"))
                .arg(w.radius * 2.0, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::CircleEdge:
            return QStringLiteral("圆弧边 Ø%1 mm · 圆心 %2, %3, %4 · 法向 %5, %6, %7")
                .arg(w.radius * 2.0, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::Plane:
            return QStringLiteral("平面 · 形心 %1, %2, %3 · 法向 %4, %5, %6")
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::Sphere:
            return QStringLiteral("球面 R%1 mm · 球心 %2, %3, %4")
                .arg(w.radius, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2);
        case FeatureKind::Cone:
            return QStringLiteral("圆锥面 · 轴点 %1, %2, %3 · 轴向 %4, %5, %6")
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::LineEdge:
            return QStringLiteral("直线边 L=%1 mm · 中点 %2, %3, %4 · 方向 %5, %6, %7")
                .arg(w.spanLength, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        default:
            return QStringLiteral("自由曲面与拓扑图元");
        }
    }

    MxAssemblyDocument::MxAssemblyDocument()
    {
        initDefaultProjectMaterials();
    }

    void MxAssemblyDocument::clear()
    {
        m_prototypes.clear();
        m_nodes.clear();
        m_nextProtoId = 1;
        m_nextNodeId = 1;
        m_datums.clear();
        m_nextDatumId = 1;
        m_featureTimelines.clear();
        m_nextFeatureId = 1;
        m_assemblyMates.clear();
        m_nextMateId = 1;
        initDefaultProjectMaterials();
        m_rootNodeId = 0;
        m_lastCadImportReport = CadImportReport{};
        ++m_revision;
    }

    void MxAssemblyDocument::resetToEmptyAssembly(const QString& rootName)
    {
        clear();
        QMatrix4x4 ident;
        ident.setToIdentity();
        const QString cleanRoot = rootName.trimmed().isEmpty()
            ? QStringLiteral("新建装配总成")
            : rootName.trimmed();
        addAssemblyNode(0, cleanRoot, true, 0, ident);
        updateWorldTransformsAndExplosion();
        ++m_revision;
    }

    AssemblyDocumentSnapshot MxAssemblyDocument::captureSnapshot() const
    {
        AssemblyDocumentSnapshot snap;
        snap.prototypes       = m_prototypes;
        snap.nodes            = m_nodes;
        snap.nextProtoId      = m_nextProtoId;
        snap.nextNodeId       = m_nextNodeId;
        snap.datums           = m_datums;
        snap.nextDatumId      = m_nextDatumId;
        snap.featureTimelines = m_featureTimelines;
        snap.nextFeatureId    = m_nextFeatureId;
        snap.assemblyMates    = m_assemblyMates;
        snap.nextMateId       = m_nextMateId;
        snap.materials        = m_materials;
        snap.nextMaterialId   = m_nextMaterialId;
        snap.rootNodeId       = m_rootNodeId;
        return snap;
    }

    void MxAssemblyDocument::restoreSnapshot(const AssemblyDocumentSnapshot& snap)
    {
        m_prototypes       = snap.prototypes;
        m_nodes            = snap.nodes;
        m_nextProtoId      = std::max<uint32_t>(1u, snap.nextProtoId);
        m_nextNodeId       = std::max<uint32_t>(1u, snap.nextNodeId);
        for (const auto& p : m_prototypes)
            m_nextProtoId = std::max(m_nextProtoId, p.protoId + 1);
        for (const auto& n : m_nodes)
            m_nextNodeId = std::max(m_nextNodeId, n.nodeId + 1);
        m_datums           = snap.datums;
        m_nextDatumId      = snap.nextDatumId;
        m_featureTimelines = snap.featureTimelines;
        m_nextFeatureId    = snap.nextFeatureId;
        m_assemblyMates    = snap.assemblyMates;
        m_nextMateId       = snap.nextMateId;
        if (snap.materials.empty())
        {
            initDefaultProjectMaterials();
        }
        else
        {
            m_materials      = snap.materials;
            m_nextMaterialId = std::max<uint32_t>(1u, snap.nextMaterialId);
            for (const auto& m : m_materials)
                m_nextMaterialId = std::max(m_nextMaterialId, m.materialId + 1u);
        }
        m_rootNodeId       = snap.rootNodeId;
        updateWorldTransformsAndExplosion();
        ++m_revision;
    }

    const PartPrototype* MxAssemblyDocument::prototype(uint32_t protoId) const
    {
        for (const auto& p : m_prototypes)
            if (p.protoId == protoId)
                return &p;
        return nullptr;
    }

    const AssemblyNode* MxAssemblyDocument::node(uint32_t nodeId) const
    {
        for (const auto& n : m_nodes)
            if (n.nodeId == nodeId)
                return &n;
        return nullptr;
    }

    AssemblyNode* MxAssemblyDocument::mutableNode(uint32_t nodeId)
    {
        for (auto& n : m_nodes)
            if (n.nodeId == nodeId)
                return &n;
        return nullptr;
    }

    int MxAssemblyDocument::totalLeafInstanceCount() const
    {
        int cnt = 0;
        for (const auto& n : m_nodes)
            if (!n.isSubAssembly && n.protoId > 0)
                ++cnt;
        return cnt;
    }

    int MxAssemblyDocument::prototypeInstanceCount(uint32_t protoId) const
    {
        int cnt = 0;
        for (const auto& n : m_nodes)
            if (!n.isSubAssembly && n.protoId == protoId)
                ++cnt;
        return cnt;
    }

    bool MxAssemblyDocument::isNodeEffectivelyVisible(uint32_t nodeId) const
    {
        uint32_t cur = nodeId;
        while (cur != 0)
        {
            const AssemblyNode* n = node(cur);
            if (!n || !n->visible)
                return false;
            cur = n->parentNodeId;
        }
        return true;
    }

    QColor MxAssemblyDocument::effectiveNodeColor(uint32_t nodeId) const
    {
        uint32_t cur = nodeId;
        while (cur != 0)
        {
            const AssemblyNode* n = node(cur);
            if (!n)
                break;
            if (n->colorOverride.has_value())
                return *n->colorOverride;
            if (!n->isSubAssembly)
            {
                if (const PartPrototype* p = prototype(n->protoId))
                    return p->defaultColor;
            }
            cur = n->parentNodeId;
        }
        return partColorFromLoop(0);
    }

    QColor MxAssemblyDocument::partColorFromLoop(std::size_t zeroBasedIndex)
    {
        // 1:1 对齐原版 MxSim.Motion (mModelStruct.h PartColorLoop) 八色柔和工业部件轮换色板
        static constexpr int kPartColorLoop[8][3] = {
            {0xD5, 0x8F, 0x8F}, // 0: #D58F8F (213, 143, 143)
            {0xE3, 0xC1, 0xA4}, // 1: #E3C1A4 (227, 193, 164)
            {0xDE, 0xDE, 0x9E}, // 2: #DEDE9E (222, 222, 158)
            {0x7F, 0xD5, 0xA6}, // 3: #7FD5A6 (127, 213, 166)
            {0x82, 0xC5, 0xE0}, // 4: #82C5E0 (130, 197, 224)
            {0x98, 0xB9, 0xE9}, // 5: #98B9E9 (152, 185, 233)
            {0xDE, 0xB1, 0xE8}, // 6: #DEB1E8 (222, 177, 232)
            {0xA9, 0xA8, 0xAD}  // 7: #A9A8AD (169, 168, 173)
        };
        const auto& rgb = kPartColorLoop[zeroBasedIndex % 8u];
        return QColor(rgb[0], rgb[1], rgb[2]);
    }

    void MxAssemblyDocument::applyUniformPrototypeColor(uint32_t protoId, const QColor& color)
    {
        if (!color.isValid())
            return;
        for (auto& proto : m_prototypes)
        {
            if (proto.protoId == protoId)
            {
                proto.defaultColor = color;
                const uint32_t packed = packAbgr(color, 255);
                for (auto& tv : proto.triVertices)
                    tv.abgr = packed;
                ++m_revision;
                break;
            }
        }
    }

    QMatrix4x4 MxAssemblyDocument::effectiveWorldMatrix(uint32_t nodeId, float explosionFactor) const
    {
        const AssemblyNode* n = node(nodeId);
        if (!n)
            return QMatrix4x4();
        QMatrix4x4 m = n->worldTransform;
        if (std::abs(explosionFactor) > 1e-5f)
        {
            const QVector3D shift = n->explodeVector * explosionFactor;
            m(0, 3) += shift.x();
            m(1, 3) += shift.y();
            m(2, 3) += shift.z();
        }
        return m;
    }

    BBox3D MxAssemblyDocument::computeSceneWorldBounds(float explosionFactor) const
    {
        BBox3D solidBox;
        BBox3D auxWireBox;
        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p || !p->localBounds.isValid())
                continue;
            const QMatrix4x4 wMat = effectiveWorldMatrix(n.nodeId, explosionFactor);
            if (!p->triVertices.empty())
                solidBox.expandBox(p->localBounds, wMat);
            else if (!p->edgeVertices.empty() || !p->topoVertexPoints.empty())
                auxWireBox.expandBox(p->localBounds, wMat);
        }
        BBox3D box = solidBox;
        if (solidBox.isValid())
        {
            const float allowDist = std::max(500.0f, solidBox.diagonal() * 1.5f);
            for (const auto& n : m_nodes)
            {
                if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                    continue;
                const PartPrototype* p = prototype(n.protoId);
                if (!p || !p->triVertices.empty() || !p->localBounds.isValid() || p->edgeVertices.empty())
                    continue;
                const QMatrix4x4 wMat = effectiveWorldMatrix(n.nodeId, explosionFactor);
                const QVector3D wCen = wMat.map(p->localBounds.center());
                if ((wCen - solidBox.center()).length() <= allowDist)
                    box.expandBox(p->localBounds, wMat);
            }
        }
        else
        {
            box = auxWireBox;
        }
        if (!box.isValid())
        {
            box.expand(QVector3D(-50.0f, -50.0f, -50.0f));
            box.expand(QVector3D( 50.0f,  50.0f,  50.0f));
        }
        return box;
    }

    void MxAssemblyDocument::rebuildPrototypeInPlace(PartPrototype& proto,
                                                     const TopoDS_Shape& rawShape,
                                                     const QColor& defaultColor,
                                                     const std::vector<QColor>& faceColors)
    {
        proto.defaultColor = defaultColor;
        proto.vertexMap.Clear();
        proto.edgeMap.Clear();
        proto.faceMap.Clear();
        proto.solidMap.Clear();
        proto.faceMeta.clear();
        proto.edgeMeta.clear();
        proto.triVertices.clear();
        proto.triIndices.clear();
        proto.triFaceIds.clear();
        proto.faceTriOffset.clear();
        proto.faceTriCount.clear();
        proto.edgeVertices.clear();
        proto.edgeIndices.clear();
        proto.segEdgeIds.clear();
        proto.edgeSegOffset.clear();
        proto.edgeSegCount.clear();
        proto.topoVertexPoints.clear();
        proto.localBounds = BBox3D{};

        // 剥离顶层位移，保证原型本身驻留纯净局部坐标系
        TopoDS_Shape shape = rawShape;
        shape.Location(TopLoc_Location());
        proto.shape = shape;

        Bnd_Box bnd;
        BRepBndLib::Add(shape, bnd);
        double xmin = 0, ymin = 0, zmin = 0, xmax = 10, ymax = 10, zmax = 10;
        if (!bnd.IsVoid())
            bnd.Get(xmin, ymin, zmin, xmax, ymax, zmax);
        const double diag = std::max(1.0, std::sqrt((xmax - xmin) * (xmax - xmin)
                                                  + (ymax - ymin) * (ymax - ymin)
                                                  + (zmax - zmin) * (zmax - zmin)));
        const double linDefl = std::clamp(diag * 0.00075, 0.008, 0.55);
        BRepMesh_IncrementalMesh mesher(shape, linDefl, false, 0.14, true);
        (void)mesher;

        TopExp::MapShapes(shape, TopAbs_VERTEX, proto.vertexMap);
        TopExp::MapShapes(shape, TopAbs_EDGE,   proto.edgeMap);
        TopExp::MapShapes(shape, TopAbs_FACE,   proto.faceMap);
        TopExp::MapShapes(shape, TopAbs_SOLID,  proto.solidMap);

        // 1. 单位密度质量、质心和惯量使用原始曲面积分，不随面数或显示网格精度切换。
        // 使用常规积分重载，纯网格模型仍使用其三角面。
        GProp_GProps vProps;
        BRepGProp::VolumeProperties(shape, vProps);
        proto.unitDensityMass.volumeMm3 = std::max(0.0, vProps.Mass());
        proto.unitDensityMass.massKg    = proto.unitDensityMass.volumeMm3;
        const gp_Pnt c = vProps.CentreOfMass();
        proto.unitDensityMass.centroidMm = QVector3D(float(c.X()), float(c.Y()), float(c.Z()));
        const gp_Mat mat = vProps.MatrixOfInertia();
        for (int r = 1; r <= 3; ++r)
            for (int col = 1; col <= 3; ++col)
                proto.unitDensityMass.inertiaAtCentroid[(r - 1) * 3 + (col - 1)] = mat.Value(r, col);

        // 2. 拓扑顶点表（不在此处直接撑大 localBounds，避免 CATIA/NX STEP 复合体中远离实体的 (0,0,0) 辅助基准点污染实体包围盒）
        proto.topoVertexPoints.resize(static_cast<std::size_t>(proto.vertexMap.Extent() + 1));
        for (int vi = 1; vi <= proto.vertexMap.Extent(); ++vi)
        {
            const gp_Pnt pt = BRep_Tool::Pnt(TopoDS::Vertex(proto.vertexMap(vi)));
            const QVector3D qpt(float(pt.X()), float(pt.Y()), float(pt.Z()));
            proto.topoVertexPoints[static_cast<std::size_t>(vi)] = qpt;
        }

        // 3. 提取所有 B-Rep 面的解析曲面语义与三角化网格
        proto.faceMeta.resize(static_cast<std::size_t>(proto.faceMap.Extent() + 1));
        proto.faceTriOffset.assign(static_cast<std::size_t>(proto.faceMap.Extent() + 1), 0u);
        proto.faceTriCount.assign(static_cast<std::size_t>(proto.faceMap.Extent() + 1), 0u);
        for (int fi = 1; fi <= proto.faceMap.Extent(); ++fi)
        {
            const TopoDS_Face face = TopoDS::Face(proto.faceMap(fi));
            const bool reversed = (face.Orientation() == TopAbs_REVERSED);
            const QColor fCol = (static_cast<std::size_t>(fi - 1) < faceColors.size() && faceColors[fi - 1].isValid())
                                ? faceColors[fi - 1]
                                : defaultColor;
            const uint32_t abgr = packAbgr(fCol, 255);
            const float encodedSub = static_cast<float>(encodeSubShapeCode(TopoKind::Face, static_cast<uint32_t>(fi)));

            // 解析曲面语义识别
            AnalyticFeatureMeta meta;
            try
            {
                BRepAdaptor_Surface surf(face, true);
                double u0 = surf.FirstUParameter(), u1 = surf.LastUParameter();
                double v0 = surf.FirstVParameter(), v1 = surf.LastVParameter();
                if (surf.GetType() == GeomAbs_Cylinder)
                {
                    const gp_Cylinder cyl = surf.Cylinder();
                    const gp_Pnt axLoc = cyl.Location();
                    const gp_Dir axDir = cyl.Axis().Direction();
                    meta.kind = AnalyticFeatureMeta::FeatureKind::Cylinder;
                    meta.radius = cyl.Radius();
                    meta.isInternalHole = reversed;
                    meta.axis = QVector3D(float(axDir.X()), float(axDir.Y()), float(axDir.Z()));
                    if (std::isfinite(v0) && std::isfinite(v1))
                    {
                        const gp_Pnt pA = axLoc.Translated(gp_Vec(axDir) * v0);
                        const gp_Pnt pB = axLoc.Translated(gp_Vec(axDir) * v1);
                        const gp_Pnt pM = axLoc.Translated(gp_Vec(axDir) * (0.5 * (v0 + v1)));
                        meta.axisEndA = QVector3D(float(pA.X()), float(pA.Y()), float(pA.Z()));
                        meta.axisEndB = QVector3D(float(pB.X()), float(pB.Y()), float(pB.Z()));
                        meta.origin   = QVector3D(float(pM.X()), float(pM.Y()), float(pM.Z()));
                        meta.spanLength = std::abs(v1 - v0);
                    }
                    else
                    {
                        meta.origin = QVector3D(float(axLoc.X()), float(axLoc.Y()), float(axLoc.Z()));
                        meta.axisEndA = meta.origin - meta.axis * 10.0f;
                        meta.axisEndB = meta.origin + meta.axis * 10.0f;
                    }
                }
                else if (surf.GetType() == GeomAbs_Plane)
                {
                    const gp_Pln pln = surf.Plane();
                    gp_Dir nrm = pln.Axis().Direction();
                    if (reversed)
                        nrm.Reverse();
                    GProp_GProps sProps;
                    BRepGProp::SurfaceProperties(face, sProps, false, true);
                    const gp_Pnt fc = sProps.CentreOfMass();
                    meta.kind = AnalyticFeatureMeta::FeatureKind::Plane;
                    meta.origin = QVector3D(float(fc.X()), float(fc.Y()), float(fc.Z()));
                    meta.axis   = QVector3D(float(nrm.X()), float(nrm.Y()), float(nrm.Z()));
                }
                else if (surf.GetType() == GeomAbs_Sphere)
                {
                    const gp_Sphere sph = surf.Sphere();
                    const gp_Pnt sc = sph.Location();
                    meta.kind = AnalyticFeatureMeta::FeatureKind::Sphere;
                    meta.radius = sph.Radius();
                    meta.origin = QVector3D(float(sc.X()), float(sc.Y()), float(sc.Z()));
                }
                else if (surf.GetType() == GeomAbs_Cone)
                {
                    const gp_Cone cn = surf.Cone();
                    const gp_Pnt ap = cn.Apex();
                    const gp_Dir ad = cn.Axis().Direction();
                    meta.kind = AnalyticFeatureMeta::FeatureKind::Cone;
                    meta.origin = QVector3D(float(ap.X()), float(ap.Y()), float(ap.Z()));
                    meta.axis   = QVector3D(float(ad.X()), float(ad.Y()), float(ad.Z()));
                    meta.axisEndA = meta.origin - meta.axis * 15.0f;
                    meta.axisEndB = meta.origin + meta.axis * 15.0f;
                    meta.radius = cn.RefRadius();
                }
                else if (surf.GetType() == GeomAbs_Torus)
                {
                    const gp_Torus tor = surf.Torus();
                    const gp_Pnt tc = tor.Location();
                    const gp_Dir td = tor.Axis().Direction();
                    meta.kind = AnalyticFeatureMeta::FeatureKind::Torus;
                    meta.origin = QVector3D(float(tc.X()), float(tc.Y()), float(tc.Z()));
                    meta.axis   = QVector3D(float(td.X()), float(td.Y()), float(td.Z()));
                    meta.axisEndA = meta.origin - meta.axis * 10.0f;
                    meta.axisEndB = meta.origin + meta.axis * 10.0f;
                    meta.radius = tor.MajorRadius();
                }
                (void)u0; (void)u1;
            }
            catch (...) {}
            proto.faceMeta[static_cast<std::size_t>(fi)] = meta;

            TopLoc_Location loc;
            const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
            if (tri.IsNull() || tri->NbNodes() < 3 || tri->NbTriangles() < 1)
                continue;
            const gp_Trsf faceTr = loc.Transformation();

            const uint32_t baseVertex = static_cast<uint32_t>(proto.triVertices.size());
            const uint32_t firstFaceTri = static_cast<uint32_t>(proto.triFaceIds.size());
            std::vector<QVector3D> localPts(static_cast<std::size_t>(tri->NbNodes() + 1));
            std::vector<QVector3D> accumNrms(static_cast<std::size_t>(tri->NbNodes() + 1), QVector3D(0.0f, 0.0f, 0.0f));

            for (int ni = 1; ni <= tri->NbNodes(); ++ni)
            {
                const gp_Pnt p = tri->Node(ni).Transformed(faceTr);
                const QVector3D qp(float(p.X()), float(p.Y()), float(p.Z()));
                localPts[static_cast<std::size_t>(ni)] = qp;
                proto.localBounds.expand(qp);
            }

            for (int ti = 1; ti <= tri->NbTriangles(); ++ti)
            {
                int i1 = 0, i2 = 0, i3 = 0;
                tri->Triangle(ti).Get(i1, i2, i3);
                if (reversed)
                    std::swap(i2, i3);
                const QVector3D& p1 = localPts[static_cast<std::size_t>(i1)];
                const QVector3D& p2 = localPts[static_cast<std::size_t>(i2)];
                const QVector3D& p3 = localPts[static_cast<std::size_t>(i3)];
                const QVector3D fn = QVector3D::crossProduct(p2 - p1, p3 - p1);
                if (fn.lengthSquared() <= 1e-18f)
                    continue;
                accumNrms[static_cast<std::size_t>(i1)] += fn;
                accumNrms[static_cast<std::size_t>(i2)] += fn;
                accumNrms[static_cast<std::size_t>(i3)] += fn;

                proto.triIndices.push_back(baseVertex + static_cast<uint32_t>(i1 - 1));
                proto.triIndices.push_back(baseVertex + static_cast<uint32_t>(i2 - 1));
                proto.triIndices.push_back(baseVertex + static_cast<uint32_t>(i3 - 1));
                proto.triFaceIds.push_back(static_cast<uint32_t>(fi));
            }
            proto.faceTriOffset[static_cast<std::size_t>(fi)] = firstFaceTri;
            proto.faceTriCount[static_cast<std::size_t>(fi)]  = static_cast<uint32_t>(proto.triFaceIds.size()) - firstFaceTri;

            const Handle(Geom_Surface) surfHandle = BRep_Tool::Surface(face);
            const bool canEvalSurfaceNormal = tri->HasUVNodes() && !surfHandle.IsNull();
            std::unique_ptr<BRepGProp_Face> propFacePtr;
            if (canEvalSurfaceNormal)
            {
                try { propFacePtr = std::make_unique<BRepGProp_Face>(face); }
                catch (...) { propFacePtr.reset(); }
            }

            for (int ni = 1; ni <= tri->NbNodes(); ++ni)
            {
                const QVector3D& qp = localPts[static_cast<std::size_t>(ni)];
                QVector3D fallbackN = accumNrms[static_cast<std::size_t>(ni)];
                if (fallbackN.lengthSquared() > 1e-16f)
                    fallbackN.normalize();
                else
                    fallbackN = QVector3D(0.0f, 0.0f, 1.0f);

                QVector3D qn = fallbackN;
                if (propFacePtr)
                {
                    try
                    {
                        const gp_Pnt2d uv = tri->UVNode(ni);
                        gp_Pnt sPnt;
                        gp_Vec sVec;
                        propFacePtr->Normal(uv.X(), uv.Y(), sPnt, sVec);
                        if (sVec.SquareMagnitude() > 1e-18)
                        {
                            QVector3D analyticN(float(sVec.X()), float(sVec.Y()), float(sVec.Z()));
                            analyticN.normalize();
                            if (accumNrms[static_cast<std::size_t>(ni)].lengthSquared() > 1e-16f
                                && QVector3D::dotProduct(analyticN, fallbackN) < -0.05f)
                            {
                                analyticN = -analyticN;
                            }
                            qn = analyticN;
                        }
                    }
                    catch (...) {}
                }
                proto.triVertices.push_back({qp.x(), qp.y(), qp.z(), qn.x(), qn.y(), qn.z(), abgr, 0.0f, encodedSub});
            }
        }

        // 4. 提取所有 B-Rep 拓扑特征边与解析曲线语义
        //    优先从相邻面 Poly_Triangulation 提取严格共顶点的 PolygonOnTriangulation 折线，
        //    从几何源头消除曲面弦高差引发的 Z-Fighting，仅对独立悬空线框回退曲线离散采样。
        std::vector<std::vector<QVector3D>> triEdgePolylines(static_cast<std::size_t>(proto.edgeMap.Extent() + 1));
        for (int fi = 1; fi <= proto.faceMap.Extent(); ++fi)
        {
            const TopoDS_Face face = TopoDS::Face(proto.faceMap(fi));
            TopLoc_Location faceLoc;
            const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, faceLoc);
            if (tri.IsNull())
                continue;
            const gp_Trsf trsf = faceLoc.Transformation();
            for (TopExp_Explorer expE(face, TopAbs_EDGE); expE.More(); expE.Next())
            {
                const TopoDS_Edge fEdge = TopoDS::Edge(expE.Current());
                const int ei = proto.edgeMap.FindIndex(fEdge);
                if (ei <= 0 || !triEdgePolylines[static_cast<std::size_t>(ei)].empty())
                    continue;
                const Handle(Poly_PolygonOnTriangulation) poly = BRep_Tool::PolygonOnTriangulation(fEdge, tri, faceLoc);
                if (poly.IsNull() || poly->NbNodes() < 2)
                    continue;
                const TColStd_Array1OfInteger& idxs = poly->Nodes();
                auto& pts = triEdgePolylines[static_cast<std::size_t>(ei)];
                pts.reserve(static_cast<std::size_t>(poly->NbNodes()));
                for (int k = idxs.Lower(); k <= idxs.Upper(); ++k)
                {
                    const int nodeIdx = idxs(k);
                    if (nodeIdx >= 1 && nodeIdx <= tri->NbNodes())
                    {
                        const gp_Pnt p = tri->Node(nodeIdx).Transformed(trsf);
                        pts.emplace_back(float(p.X()), float(p.Y()), float(p.Z()));
                    }
                }
                if (pts.size() < 2)
                    pts.clear();
            }
        }

        proto.edgeMeta.resize(static_cast<std::size_t>(proto.edgeMap.Extent() + 1));
        proto.edgeSegOffset.assign(static_cast<std::size_t>(proto.edgeMap.Extent() + 1), 0u);
        proto.edgeSegCount.assign(static_cast<std::size_t>(proto.edgeMap.Extent() + 1), 0u);
        const uint32_t edgeAbgr = packAbgr(QColor(30, 41, 59), 255);
        for (int ei = 1; ei <= proto.edgeMap.Extent(); ++ei)
        {
            const TopoDS_Edge edge = TopoDS::Edge(proto.edgeMap(ei));
            if (BRep_Tool::Degenerated(edge))
                continue;
            const float encodedEdgeSub = static_cast<float>(encodeSubShapeCode(TopoKind::Edge, static_cast<uint32_t>(ei)));

            AnalyticFeatureMeta emeta;
            std::vector<QVector3D> polyline = triEdgePolylines[static_cast<std::size_t>(ei)];
            try
            {
                BRepAdaptor_Curve crv(edge);
                const double f = crv.FirstParameter();
                const double l = crv.LastParameter();
                if (crv.GetType() == GeomAbs_Circle)
                {
                    const gp_Circ circ = crv.Circle();
                    const gp_Pnt cc = circ.Location();
                    const gp_Dir cd = circ.Axis().Direction();
                    emeta.kind = AnalyticFeatureMeta::FeatureKind::CircleEdge;
                    emeta.radius = circ.Radius();
                    emeta.origin = QVector3D(float(cc.X()), float(cc.Y()), float(cc.Z()));
                    emeta.axis   = QVector3D(float(cd.X()), float(cd.Y()), float(cd.Z()));
                    emeta.axisEndA = emeta.origin - emeta.axis * 8.0f;
                    emeta.axisEndB = emeta.origin + emeta.axis * 8.0f;
                }
                else if (crv.GetType() == GeomAbs_Line && std::isfinite(f) && std::isfinite(l))
                {
                    const gp_Pnt p0 = crv.Value(f);
                    const gp_Pnt p1 = crv.Value(l);
                    const QVector3D q0(float(p0.X()), float(p0.Y()), float(p0.Z()));
                    const QVector3D q1(float(p1.X()), float(p1.Y()), float(p1.Z()));
                    emeta.kind = AnalyticFeatureMeta::FeatureKind::LineEdge;
                    emeta.origin = (q0 + q1) * 0.5f;
                    emeta.axis = (q1 - q0).normalized();
                    emeta.axisEndA = q0;
                    emeta.axisEndB = q1;
                    emeta.spanLength = (q1 - q0).length();
                }

                if (polyline.size() < 2)
                {
                    GCPnts_QuasiUniformDeflection discretizer(crv, linDefl * 0.55);
                    if (discretizer.IsDone() && discretizer.NbPoints() >= 2)
                    {
                        polyline.clear();
                        polyline.reserve(static_cast<std::size_t>(discretizer.NbPoints()));
                        for (int pi = 1; pi <= discretizer.NbPoints(); ++pi)
                        {
                            const gp_Pnt pt = discretizer.Value(pi);
                            polyline.emplace_back(float(pt.X()), float(pt.Y()), float(pt.Z()));
                        }
                    }
                }
            }
            catch (...) {}

            proto.edgeMeta[static_cast<std::size_t>(ei)] = emeta;
            if (polyline.size() < 2)
                continue;

            float cumArc = 0.0f;
            const uint32_t firstEdgeSeg = static_cast<uint32_t>(proto.segEdgeIds.size());
            uint32_t prevIdx = static_cast<uint32_t>(proto.edgeVertices.size());
            proto.edgeVertices.push_back({polyline[0].x(), polyline[0].y(), polyline[0].z(), edgeAbgr, 0.0f, encodedEdgeSub});
            for (std::size_t k = 1; k < polyline.size(); ++k)
            {
                cumArc += (polyline[k] - polyline[k - 1]).length();
                const uint32_t curIdx = static_cast<uint32_t>(proto.edgeVertices.size());
                proto.edgeVertices.push_back({polyline[k].x(), polyline[k].y(), polyline[k].z(), edgeAbgr, cumArc, encodedEdgeSub});
                proto.edgeIndices.push_back(prevIdx);
                proto.edgeIndices.push_back(curIdx);
                proto.segEdgeIds.push_back(static_cast<uint32_t>(ei));
                prevIdx = curIdx;
            }
            proto.edgeSegOffset[static_cast<std::size_t>(ei)] = firstEdgeSeg;
            proto.edgeSegCount[static_cast<std::size_t>(ei)]  = static_cast<uint32_t>(proto.segEdgeIds.size()) - firstEdgeSeg;
        }

        // 纯线框或纯点集原型的包围盒回退
        if (!proto.localBounds.isValid())
        {
            for (const auto& ev : proto.edgeVertices)
                proto.localBounds.expand(QVector3D(ev.px, ev.py, ev.pz));
        }
        if (!proto.localBounds.isValid())
        {
            for (std::size_t vi = 1; vi < proto.topoVertexPoints.size(); ++vi)
                proto.localBounds.expand(proto.topoVertexPoints[vi]);
        }
    }

    uint32_t MxAssemblyDocument::addPrototypeFromShape(const QString& name,
                                                       const TopoDS_Shape& rawShape,
                                                       const QColor& defaultColor,
                                                       const std::vector<QColor>& faceColors)
    {
        for (const auto& existing : m_prototypes)
            m_nextProtoId = std::max(m_nextProtoId, existing.protoId + 1);
        PartPrototype proto;
        proto.protoId = m_nextProtoId++;
        proto.name = name;
        rebuildPrototypeInPlace(proto, rawShape, defaultColor, faceColors);
        m_prototypes.push_back(std::move(proto));
        return m_prototypes.back().protoId;
    }

    uint32_t MxAssemblyDocument::addAssemblyNode(uint32_t parentId,
                                                 const QString& name,
                                                 bool isSubAsm,
                                                 uint32_t protoId,
                                                 const QMatrix4x4& localTr,
                                                 std::optional<QColor> colorOverride,
                                                 int transparencyPct)
    {
        for (const auto& existing : m_nodes)
            m_nextNodeId = std::max(m_nextNodeId, existing.nodeId + 1);
        AssemblyNode n;
        n.nodeId = m_nextNodeId++;
        n.parentNodeId = parentId;
        n.name = name;
        n.isSubAssembly = isSubAsm;
        n.protoId = protoId;
        n.localTransform = localTr;
        n.colorOverride = colorOverride;
        n.transparencyPercent = std::clamp(transparencyPct, 0, 90);
        m_nodes.push_back(std::move(n));
        const uint32_t newId = m_nodes.back().nodeId;

        if (parentId == 0)
        {
            m_rootNodeId = newId;
        }
        else if (AssemblyNode* p = mutableNode(parentId))
        {
            p->childIds.push_back(newId);
        }
        return newId;
    }

    void MxAssemblyDocument::updateNodeWorldRecursive(uint32_t nodeId, const QMatrix4x4& parentWorld)
    {
        AssemblyNode* n = mutableNode(nodeId);
        if (!n)
            return;
        n->worldTransform = parentWorld * n->localTransform;
        for (uint32_t cid : n->childIds)
            updateNodeWorldRecursive(cid, n->worldTransform);
    }

    void MxAssemblyDocument::updateWorldTransformsAndExplosion()
    {
        if (m_rootNodeId == 0)
            return;
        QMatrix4x4 ident;
        ident.setToIdentity();
        updateNodeWorldRecursive(m_rootNodeId, ident);

        // 基于装配全局质心与轴向位置自动推导每个实例的自然径向+轴向爆炸向量
        const BBox3D fullBox = computeSceneWorldBounds(0.0f);
        const QVector3D asmCenter = fullBox.center();
        const float explodeSpan = std::max(40.0f, fullBox.diagonal() * 0.42f);

        for (auto& n : m_nodes)
        {
            if (n.isSubAssembly)
                continue;
            const PartPrototype* p = prototype(n.protoId);
            const QVector3D partCenter = p ? n.worldTransform.map(p->localBounds.center())
                                           : n.worldTransform.map(QVector3D(0, 0, 0));
            const QVector3D delta = partCenter - asmCenter;
            QVector3D radial(delta.x(), delta.y(), 0.0f);
            const float rLen = radial.length();
            if (rLen > 5.0f)
                radial = (radial / rLen) * (explodeSpan * 0.55f);
            const float axialSign = (std::abs(delta.z()) < 4.0f) ? 0.0f : (delta.z() > 0.0f ? 1.0f : -1.0f);
            const float axialMag  = axialSign * (explodeSpan * 0.65f + std::abs(delta.z()) * 0.6f);
            n.explodeVector = radial + QVector3D(0.0f, 0.0f, axialMag);
        }
        ++m_revision;
    }

    void MxAssemblyDocument::buildPlanetaryGearboxShowcase()
    {
        clear();

        // 1. 构造下箱体安装法兰壳体（带内腔与 8 个 Ø10 mm 真实圆柱安装螺栓孔）
        TopoDS_Shape baseFlange = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -28.0), gp_Dir(0, 0, 1)), 96.0, 28.0).Shape();
        TopoDS_Shape ringHousing = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -14.0), gp_Dir(0, 0, 1)), 74.0, 44.0).Shape();
        baseFlange = BRepAlgoAPI_Fuse(baseFlange, ringHousing).Shape();
        TopoDS_Shape innerCavity = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -12.0), gp_Dir(0, 0, 1)), 62.0, 48.0).Shape();
        TopoDS_Shape shaftThrough = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -32.0), gp_Dir(0, 0, 1)), 16.0, 30.0).Shape();
        baseFlange = BRepAlgoAPI_Cut(baseFlange, innerCavity).Shape();
        baseFlange = BRepAlgoAPI_Cut(baseFlange, shaftThrough).Shape();
        for (int k = 0; k < 8; ++k)
        {
            const double ang = k * (2.0 * kPi / 8.0);
            const double hx = 83.0 * std::cos(ang);
            const double hy = 83.0 * std::sin(ang);
            TopoDS_Shape boltHole = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(hx, hy, -32.0), gp_Dir(0, 0, 1)), 5.0, 34.0).Shape();
            baseFlange = BRepAlgoAPI_Cut(baseFlange, boltHole).Shape();
        }
        const uint32_t protoHousing = addPrototypeFromShape(QStringLiteral("下箱体法兰壳体_Proto"), baseFlange, QColor(136, 152, 172));

        // 2. 半透明观察上盖（OIT 顺序无关半透明验证壳体，带中心输出轴承孔）
        TopoDS_Shape topCover = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0.0), gp_Dir(0, 0, 1)), 74.0, 22.0).Shape();
        TopoDS_Shape coverInner = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -2.0), gp_Dir(0, 0, 1)), 64.0, 18.0).Shape();
        TopoDS_Shape coverBore  = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -2.0), gp_Dir(0, 0, 1)), 18.0, 28.0).Shape();
        topCover = BRepAlgoAPI_Cut(topCover, coverInner).Shape();
        topCover = BRepAlgoAPI_Cut(topCover, coverBore).Shape();
        const uint32_t protoCover = addPrototypeFromShape(QStringLiteral("半透明观察上盖_Proto"), topCover, QColor(132, 182, 232));

        // 3. 固定内齿圈（带内壁分度槽特征）
        TopoDS_Shape ringGear = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -8.0), gp_Dir(0, 0, 1)), 61.5, 28.0).Shape();
        TopoDS_Shape ringBore = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -10.0), gp_Dir(0, 0, 1)), 53.0, 32.0).Shape();
        ringGear = BRepAlgoAPI_Cut(ringGear, ringBore).Shape();
        const uint32_t protoRing = addPrototypeFromShape(QStringLiteral("固定内齿圈_Proto"), ringGear, QColor(98, 114, 134));

        // 4. 中心太阳轮与输入传动轴
        TopoDS_Shape sunGear = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -7.0), gp_Dir(0, 0, 1)), 19.0, 26.0).Shape();
        TopoDS_Shape sunBore = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -9.0), gp_Dir(0, 0, 1)), 10.0, 30.0).Shape();
        sunGear = BRepAlgoAPI_Cut(sunGear, sunBore).Shape();
        for (int t = 0; t < 6; ++t)
        {
            const double ang = t * (2.0 * kPi / 6.0);
            TopoDS_Shape tooth = BRepPrimAPI_MakeBox(gp_Pnt(-2.5, -2.5, -7.0), 5.0, 5.0, 26.0).Shape();
            gp_Trsf tr;
            tr.SetTranslation(gp_Vec(19.0 * std::cos(ang), 19.0 * std::sin(ang), 0.0));
            sunGear = BRepAlgoAPI_Fuse(sunGear, BRepBuilderAPI_Transform(tooth, tr, true).Shape()).Shape();
        }
        const uint32_t protoSun = addPrototypeFromShape(QStringLiteral("中心太阳轮_Proto"), sunGear, QColor(214, 158, 72));

        TopoDS_Shape inputShaft = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -48.0), gp_Dir(0, 0, 1)), 9.8, 68.0).Shape();
        const uint32_t protoShaft = addPrototypeFromShape(QStringLiteral("输入传动轴_Proto"), inputShaft, QColor(196, 206, 218));

        // 5. 行星轮享元原型（1 份几何原型 -> 4 个行星轮实例共享 GPU Instancing！）
        TopoDS_Shape planetGear = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -6.0), gp_Dir(0, 0, 1)), 16.5, 24.0).Shape();
        TopoDS_Shape planetBore = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -8.0), gp_Dir(0, 0, 1)), 6.5, 28.0).Shape();
        planetGear = BRepAlgoAPI_Cut(planetGear, planetBore).Shape();
        const uint32_t protoPlanet = addPrototypeFromShape(QStringLiteral("行星齿轮_享元Proto"), planetGear, QColor(84, 136, 196));

        // 6. 行星销轴享元原型（1 份几何原型 -> 4 根销轴实例共享！）
        TopoDS_Shape planetPin = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -10.0), gp_Dir(0, 0, 1)), 6.4, 38.0).Shape();
        const uint32_t protoPin = addPrototypeFromShape(QStringLiteral("行星销轴_享元Proto"), planetPin, QColor(214, 222, 232));

        // 7. 行星架输出托盘（带 4 个 Ø13 mm 销轴孔与输出轴颈）
        TopoDS_Shape carrier = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 20.0), gp_Dir(0, 0, 1)), 46.0, 8.0).Shape();
        TopoDS_Shape outStub = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 28.0), gp_Dir(0, 0, 1)), 15.0, 28.0).Shape();
        carrier = BRepAlgoAPI_Fuse(carrier, outStub).Shape();
        for (int k = 0; k < 4; ++k)
        {
            const double ang = k * (0.5 * kPi);
            TopoDS_Shape pinHole = BRepPrimAPI_MakeCylinder(
                gp_Ax2(gp_Pnt(36.0 * std::cos(ang), 36.0 * std::sin(ang), 18.0), gp_Dir(0, 0, 1)), 6.5, 12.0).Shape();
            carrier = BRepAlgoAPI_Cut(carrier, pinHole).Shape();
        }
        const uint32_t protoCarrier = addPrototypeFromShape(QStringLiteral("行星架输出轴_Proto"), carrier, QColor(92, 158, 146));

        // 8. M8 内六角安装螺栓享元原型（1 份几何原型 -> 8 颗法兰螺栓实例共享！）
        TopoDS_Shape boltShank = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -26.0), gp_Dir(0, 0, 1)), 4.6, 26.0).Shape();
        TopoDS_Shape boltHead  = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0.0), gp_Dir(0, 0, 1)), 7.5, 7.5).Shape();
        TopoDS_Shape boltHex   = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 3.0), gp_Dir(0, 0, 1)), 3.5, 6.0).Shape();
        TopoDS_Shape bolt      = BRepAlgoAPI_Cut(BRepAlgoAPI_Fuse(boltShank, boltHead).Shape(), boltHex).Shape();
        const uint32_t protoBolt = addPrototypeFromShape(QStringLiteral("M8内六角螺栓_享元Proto"), bolt, QColor(82, 96, 114));

        // ================= 构建多级 XCAF 风格装配树 =================
        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t root = addAssemblyNode(0, QStringLiteral("精密行星齿轮减速器总成"), true, 0, ident);

        // 子装配 1：箱体与内齿圈分总成
        const uint32_t subHousing = addAssemblyNode(root, QStringLiteral("箱体与内齿圈分总成"), true, 0, ident);
        addAssemblyNode(subHousing, QStringLiteral("下箱体安装法兰"), false, protoHousing, ident);
        addAssemblyNode(subHousing, QStringLiteral("固定内齿圈"), false, protoRing, ident);
        QMatrix4x4 coverTr;
        coverTr.translate(0.0f, 0.0f, 30.0f);
        addAssemblyNode(subHousing, QStringLiteral("半透明观察上盖"), false, protoCover, coverTr, QColor(125, 185, 245), 55);

        // 子装配 2：输入太阳轮轴系
        const uint32_t subInput = addAssemblyNode(root, QStringLiteral("输入太阳轮轴系"), true, 0, ident);
        addAssemblyNode(subInput, QStringLiteral("输入传动轴"), false, protoShaft, ident);
        addAssemblyNode(subInput, QStringLiteral("中心太阳轮"), false, protoSun, ident);

        // 子装配 3：行星架与行星轮总成（4×行星轮 + 4×销轴 享元实例化）
        const uint32_t subCarrier = addAssemblyNode(root, QStringLiteral("行星架与行星轮分总成"), true, 0, ident);
        addAssemblyNode(subCarrier, QStringLiteral("行星架输出托盘"), false, protoCarrier, ident);
        for (int k = 0; k < 4; ++k)
        {
            const float ang = float(k * (0.5 * kPi));
            QMatrix4x4 pTr;
            pTr.translate(36.0f * std::cos(ang), 36.0f * std::sin(ang), 0.0f);
            addAssemblyNode(subCarrier, QStringLiteral("行星齿轮-%1").arg(k + 1), false, protoPlanet, pTr);
            addAssemblyNode(subCarrier, QStringLiteral("行星销轴-%1").arg(k + 1), false, protoPin, pTr);
        }

        // 子装配 4：法兰紧固螺栓组（8×螺栓 享元实例化）
        const uint32_t subBolts = addAssemblyNode(root, QStringLiteral("法兰紧固螺栓组"), true, 0, ident);
        for (int k = 0; k < 8; ++k)
        {
            const float ang = float(k * (2.0 * kPi / 8.0));
            QMatrix4x4 bTr;
            bTr.translate(83.0f * std::cos(ang), 83.0f * std::sin(ang), 0.0f);
            addAssemblyNode(subBolts, QStringLiteral("M8紧固螺栓-%1").arg(k + 1), false, protoBolt, bTr);
        }

        updateWorldTransformsAndExplosion();
    }

    CadMaterialInfo MxAssemblyDocument::lookupEngineeringMaterialByName(const QString& rawMaterialName,
                                                                        double explicitDensityKgPerMm3)
    {
        CadMaterialInfo info;
        const QString m = rawMaterialName.trimmed();
        if (!m.isEmpty())
            info.name = m;
        const QString u = m.toLower();

        auto setProps = [&](const QString& stdName, const QString& cat, double rhoKgMm3, double eMPa, double nu, double yieldMPa) {
            if (info.name.isEmpty())
                info.name = stdName;
            info.category         = cat;
            info.densityKgPerMm3  = rhoKgMm3;
            info.youngModulusMPa  = eMPa;
            info.poissonRatio     = nu;
            info.yieldStrengthMPa = yieldMPa;
            info.fromCadExplicit  = !m.isEmpty() || (explicitDensityKgPerMm3 > 0.0);
        };

        if (u.contains(QStringLiteral("7075")) || u.contains(QStringLiteral("2a12")) || u.contains(QStringLiteral("ly12")))
            setProps(QStringLiteral("铝合金7075"), QStringLiteral("轻合金"), 2.81e-6, 71700.0, 0.33, 503.0);
        else if (u.contains(QStringLiteral("铝")) || u.contains(QStringLiteral("6061")) || u.contains(QStringLiteral("6063"))
              || u.contains(QStringLiteral("zl10")) || u.contains(QStringLiteral("alum")) || u.contains(QStringLiteral("al-")))
            setProps(QStringLiteral("铝合金6061"), QStringLiteral("轻合金"), 2.70e-6, 68900.0, 0.33, 276.0);
        else if (u.contains(QStringLiteral("钛")) || u.contains(QStringLiteral("tc4")) || u.contains(QStringLiteral("ti-6al"))
              || u.contains(QStringLiteral("titan")))
            setProps(QStringLiteral("钛合金TC4"), QStringLiteral("轻合金"), 4.43e-6, 113800.0, 0.342, 860.0);
        else if (u.contains(QStringLiteral("灰铸铁")) || u.contains(QStringLiteral("ht200")) || u.contains(QStringLiteral("ht250"))
              || u.contains(QStringLiteral("ht300")) || u.contains(QStringLiteral("gray cast")))
            setProps(QStringLiteral("灰铸铁HT250"), QStringLiteral("铸铁材料"), 7.20e-6, 120000.0, 0.26, 250.0);
        else if (u.contains(QStringLiteral("球墨")) || u.contains(QStringLiteral("qt450")) || u.contains(QStringLiteral("qt500"))
              || u.contains(QStringLiteral("qt600")) || u.contains(QStringLiteral("ductile")))
            setProps(QStringLiteral("球墨铸铁QT500"), QStringLiteral("铸铁材料"), 7.30e-6, 169000.0, 0.275, 320.0);
        else if (u.contains(QStringLiteral("不锈")) || u.contains(QStringLiteral("304")) || u.contains(QStringLiteral("316"))
              || u.contains(QStringLiteral("stainless")) || u.contains(QStringLiteral("06cr")))
            setProps(QStringLiteral("不锈钢304"), QStringLiteral("钢铁材料"), 7.93e-6, 193000.0, 0.29, 205.0);
        else if (u.contains(QStringLiteral("锡青铜")) || u.contains(QStringLiteral("qsn")) || u.contains(QStringLiteral("bronze")))
            setProps(QStringLiteral("锡青铜"), QStringLiteral("有色金属"), 8.80e-6, 110000.0, 0.34, 290.0);
        else if (u.contains(QStringLiteral("铜")) || u.contains(QStringLiteral("h62"))
              || u.contains(QStringLiteral("brass")) || u.contains(QStringLiteral("copper")))
            setProps(QStringLiteral("黄铜H62"), QStringLiteral("有色金属"), 8.50e-6, 105000.0, 0.34, 240.0);
        else if (u.contains(QStringLiteral("镁")) || u.contains(QStringLiteral("az31")) || u.contains(QStringLiteral("az91"))
              || u.contains(QStringLiteral("magnes")))
            setProps(QStringLiteral("镁合金AZ91"), QStringLiteral("轻合金"), 1.78e-6, 45000.0, 0.35, 160.0);
        else if (u.contains(QStringLiteral("尼龙")) || u.contains(QStringLiteral("pa6")) || u.contains(QStringLiteral("pom"))
              || u.contains(QStringLiteral("abs")) || u.contains(QStringLiteral("peek")) || u.contains(QStringLiteral("nylon"))
              || u.contains(QStringLiteral("塑料")) || u.contains(QStringLiteral("树脂")))
            setProps(QStringLiteral("工程塑料PA66"), QStringLiteral("高分子与弹性体"), 1.15e-6, 2800.0, 0.39, 80.0);
        else if (u.contains(QStringLiteral("橡胶")) || u.contains(QStringLiteral("rubber")) || u.contains(QStringLiteral("epdm")))
            setProps(QStringLiteral("工程橡胶"), QStringLiteral("高分子与弹性体"), 1.10e-6, 15.0, 0.48, 12.0);
        else if (!m.isEmpty())
            setProps(m, QStringLiteral("钢铁材料"), 7.85e-6, 206000.0, 0.30, 355.0);

        if (explicitDensityKgPerMm3 > 1.0e-12)
        {
            info.densityKgPerMm3 = explicitDensityKgPerMm3;
            info.fromCadExplicit = true;
            // 若无明确材料名，按密度区间自动推断弹性模量量级
            if (m.isEmpty())
            {
                if (explicitDensityKgPerMm3 >= 2.5e-6 && explicitDensityKgPerMm3 <= 3.0e-6)
                {
                    info.name = QStringLiteral("铝合金");
                    info.youngModulusMPa = 70000.0;
                    info.poissonRatio = 0.33;
                }
                else if (explicitDensityKgPerMm3 >= 4.2e-6 && explicitDensityKgPerMm3 <= 4.7e-6)
                {
                    info.name = QStringLiteral("钛合金");
                    info.youngModulusMPa = 113800.0;
                    info.poissonRatio = 0.34;
                }
                else if (explicitDensityKgPerMm3 >= 0.9e-6 && explicitDensityKgPerMm3 <= 1.6e-6)
                {
                    info.name = QStringLiteral("工程聚合物");
                    info.youngModulusMPa = 3000.0;
                    info.poissonRatio = 0.38;
                }
            }
        }
        return info;
    }

    namespace
    {
        QString normalizeMatKey(const QString& s)
        {
            QString out;
            out.reserve(s.size());
            for (QChar c : s.trimmed())
            {
                if (!c.isSpace() && c != QLatin1Char('_') && c != QLatin1Char('-'))
                    out.append(c.toLower());
            }
            return out;
        }
    }

    const std::vector<CadMaterialInfo>& MxAssemblyDocument::standardMaterialLibrary()
    {
        static const std::vector<CadMaterialInfo> kLib = [] {
            std::vector<CadMaterialInfo> list;
            auto add = [&](uint32_t id, const QString& name, const QString& cat,
                           double rho, double eMPa, double nu, double yieldMPa, double damp, const QString& desc) {
                CadMaterialInfo m;
                m.materialId       = id;
                m.name             = name;
                m.category         = cat;
                m.description      = desc;
                m.densityKgPerMm3  = rho;
                m.youngModulusMPa  = eMPa;
                m.poissonRatio     = nu;
                m.yieldStrengthMPa = yieldMPa;
                m.materialDamping  = damp;
                m.fromCadExplicit  = true;
                list.push_back(std::move(m));
            };
            add(1,  QStringLiteral("结构钢"),              QStringLiteral("钢铁材料"),       7.85e-6, 206000.0, 0.30,  235.0,  0.02,  QStringLiteral("通用机械构件碳素结构钢 Q235"));
            add(2,  QStringLiteral("45号结构钢"),          QStringLiteral("钢铁材料"),       7.85e-6, 209000.0, 0.28,  355.0,  0.02,  QStringLiteral("优质碳素调质结构钢，适用于曲轴、连杆与传动轴"));
            add(3,  QStringLiteral("合金渗碳钢 20CrMnTi"), QStringLiteral("钢铁材料"),       7.80e-6, 207000.0, 0.29,  835.0,  0.015, QStringLiteral("重载精密齿轮与花键传动常用渗碳合金钢"));
            add(4,  QStringLiteral("轴承钢 GCr15"),        QStringLiteral("钢铁材料"),       7.81e-6, 208000.0, 0.30,  1617.0, 0.01,  QStringLiteral("滚动轴承内外圈、滚子与精密销轴高碳铬钢"));
            add(5,  QStringLiteral("弹簧钢 60Si2Mn"),      QStringLiteral("钢铁材料"),       7.85e-6, 206000.0, 0.29,  1175.0, 0.015, QStringLiteral("高弹性极限板簧、螺旋弹簧与弹性卡簧钢"));
            add(6,  QStringLiteral("不锈钢 304"),          QStringLiteral("钢铁材料"),       7.93e-6, 193000.0, 0.29,  205.0,  0.02,  QStringLiteral("奥氏体耐蚀不锈钢 06Cr19Ni10"));
            add(7,  QStringLiteral("灰铸铁 HT250"),        QStringLiteral("铸铁材料"),       7.20e-6, 120000.0, 0.26,  250.0,  0.04,  QStringLiteral("高阻尼机座、箱体壳体与导轨灰口铸铁"));
            add(8,  QStringLiteral("球墨铸铁 QT500"),      QStringLiteral("铸铁材料"),       7.30e-6, 169000.0, 0.275, 320.0,  0.03,  QStringLiteral("行星架、减速器壳体与重载支座球墨铸铁"));
            add(9,  QStringLiteral("铝合金 6061"),         QStringLiteral("轻合金"),         2.70e-6, 68900.0,  0.33,  276.0,  0.02,  QStringLiteral("轻量化结构件与运动支架变形铝合金"));
            add(10, QStringLiteral("铝合金 7075"),         QStringLiteral("轻合金"),         2.81e-6, 71700.0,  0.33,  503.0,  0.018, QStringLiteral("航空高强超硬铝合金，适用于摇臂、起落架与高速往复活塞"));
            add(11, QStringLiteral("钛合金 TC4"),          QStringLiteral("轻合金"),         4.43e-6, 113800.0, 0.342, 860.0,  0.015, QStringLiteral("航空航天高比强度 Ti-6Al-4V 钛合金"));
            add(12, QStringLiteral("镁合金 AZ91"),         QStringLiteral("轻合金"),         1.78e-6, 45000.0,  0.35,  160.0,  0.025, QStringLiteral("超轻量化壳体与便携机构压铸镁合金"));
            add(13, QStringLiteral("锡青铜"),              QStringLiteral("有色金属"),       8.80e-6, 110000.0, 0.34,  290.0,  0.025, QStringLiteral("耐磨蜗轮齿圈、轴瓦与滑动衬套锡青铜 QSn6.5-0.1"));
            add(14, QStringLiteral("黄铜 H62"),            QStringLiteral("有色金属"),       8.50e-6, 105000.0, 0.34,  240.0,  0.025, QStringLiteral("导套、阀芯与导电连接结构普通黄铜"));
            add(15, QStringLiteral("工程塑料 PA66"),       QStringLiteral("高分子与弹性体"), 1.15e-6, 2800.0,   0.39,  80.0,   0.06,  QStringLiteral("自润滑轻载齿轮、滑块与保持架增强尼龙"));
            add(16, QStringLiteral("工程橡胶"),            QStringLiteral("高分子与弹性体"), 1.10e-6, 15.0,     0.48,  12.0,   0.15,  QStringLiteral("隔振垫、缓冲限位块与弹性衬套橡胶材料"));
            return list;
        }();
        return kLib;
    }

    void MxAssemblyDocument::initDefaultProjectMaterials()
    {
        m_materials.clear();
        m_nextMaterialId = 1;
        const auto& lib = standardMaterialLibrary();
        const uint32_t defaultPresetIds[] = {1, 9, 10, 11, 13, 7};
        for (uint32_t pid : defaultPresetIds)
        {
            for (const auto& item : lib)
            {
                if (item.materialId == pid)
                {
                    CadMaterialInfo copy = item;
                    copy.materialId = m_nextMaterialId++;
                    m_materials.push_back(std::move(copy));
                    break;
                }
            }
        }
    }

    const CadMaterialInfo* MxAssemblyDocument::findMaterialById(uint32_t materialId) const
    {
        if (materialId == 0)
            return nullptr;
        for (const auto& m : m_materials)
            if (m.materialId == materialId)
                return &m;
        return nullptr;
    }

    const CadMaterialInfo* MxAssemblyDocument::findMaterialByName(const QString& name) const
    {
        const QString trimmed = name.trimmed();
        if (trimmed.isEmpty())
            return nullptr;
        for (const auto& m : m_materials)
            if (m.name.compare(trimmed, Qt::CaseInsensitive) == 0)
                return &m;
        const QString nk = normalizeMatKey(trimmed);
        for (const auto& m : m_materials)
            if (!nk.isEmpty() && normalizeMatKey(m.name) == nk)
                return &m;
        return nullptr;
    }

    uint32_t MxAssemblyDocument::upsertProjectMaterial(const CadMaterialInfo& mat, QString* outError)
    {
        const QString cleanName = mat.name.trimmed();
        if (cleanName.isEmpty())
        {
            if (outError) *outError = QStringLiteral("材料名称不能为空");
            return 0;
        }
        if (!std::isfinite(mat.densityKgPerMm3) || mat.densityKgPerMm3 <= 0.0)
        {
            if (outError) *outError = QStringLiteral("材料密度必须为正数");
            return 0;
        }
        if (!std::isfinite(mat.youngModulusMPa) || mat.youngModulusMPa <= 0.0)
        {
            if (outError) *outError = QStringLiteral("弹性模量必须为正数");
            return 0;
        }
        if (!std::isfinite(mat.poissonRatio) || mat.poissonRatio <= -1.0 || mat.poissonRatio >= 0.5)
        {
            if (outError) *outError = QStringLiteral("泊松比需满足各向同性连续介质范围 -1.0 至 0.5");
            return 0;
        }
        if (!std::isfinite(mat.yieldStrengthMPa) || mat.yieldStrengthMPa < 0.0)
        {
            if (outError) *outError = QStringLiteral("屈服强度不能为负数");
            return 0;
        }
        if (!std::isfinite(mat.materialDamping) || mat.materialDamping < 0.0)
        {
            if (outError) *outError = QStringLiteral("材料阻尼系数不能为负数");
            return 0;
        }

        for (const auto& ex : m_materials)
        {
            if (ex.materialId != mat.materialId && ex.name.compare(cleanName, Qt::CaseInsensitive) == 0)
            {
                if (outError) *outError = QStringLiteral("已存在同名工程材料：%1").arg(cleanName);
                return 0;
            }
        }

        CadMaterialInfo clean = mat;
        clean.name = cleanName;
        if (clean.category.trimmed().isEmpty())
            clean.category = QStringLiteral("自定义材料");

        if (clean.materialId != 0)
        {
            for (auto& ex : m_materials)
            {
                if (ex.materialId == clean.materialId)
                {
                    const QString prevName = ex.name;
                    ex = clean;
                    m_nextMaterialId = std::max(m_nextMaterialId, ex.materialId + 1u);
                    for (auto& nd : m_nodes)
                    {
                        if (nd.isSubAssembly)
                            continue;
                        if (nd.material.materialId == ex.materialId ||
                            normalizeMatKey(nd.material.name) == normalizeMatKey(prevName))
                        {
                            const bool keepExplicit = nd.material.fromCadExplicit;
                            nd.material = ex;
                            nd.material.fromCadExplicit = keepExplicit || clean.fromCadExplicit;
                            nd.densityKgPerMm3 = ex.densityKgPerMm3;
                        }
                    }
                    ++m_revision;
                    return ex.materialId;
                }
            }
        }

        for (const auto& ex : m_materials)
            m_nextMaterialId = std::max(m_nextMaterialId, ex.materialId + 1u);
        if (clean.materialId == 0)
            clean.materialId = m_nextMaterialId++;
        else
            m_nextMaterialId = std::max(m_nextMaterialId, clean.materialId + 1u);

        m_materials.push_back(clean);
        ++m_revision;
        return clean.materialId;
    }

    bool MxAssemblyDocument::removeProjectMaterial(uint32_t materialId, QString* outError)
    {
        if (m_materials.size() <= 1)
        {
            if (outError) *outError = QStringLiteral("工程至少需要保留一种基础材料");
            return false;
        }
        auto it = std::find_if(m_materials.begin(), m_materials.end(),
                               [materialId](const CadMaterialInfo& m) { return m.materialId == materialId; });
        if (it == m_materials.end())
        {
            if (outError) *outError = QStringLiteral("未找到待删除的材料条目");
            return false;
        }
        const QString deletedName = it->name;
        m_materials.erase(it);

        const CadMaterialInfo& fallback = m_materials.front();
        for (auto& nd : m_nodes)
        {
            if (nd.isSubAssembly)
                continue;
            if (nd.material.materialId == materialId ||
                normalizeMatKey(nd.material.name) == normalizeMatKey(deletedName))
            {
                nd.material = fallback;
                nd.densityKgPerMm3 = fallback.densityKgPerMm3;
            }
        }
        ++m_revision;
        return true;
    }

    int MxAssemblyDocument::assignMaterialToNodes(uint32_t materialId, const std::vector<uint32_t>& targetNodeIds)
    {
        const CadMaterialInfo* mat = findMaterialById(materialId);
        if (!mat || targetNodeIds.empty())
            return 0;

        int updatedCount = 0;
        for (uint32_t rootId : targetNodeIds)
        {
            for (uint32_t subId : collectSubtreeNodeIds(rootId))
            {
                AssemblyNode* nd = mutableNode(subId);
                if (!nd || nd->isSubAssembly || nd->protoId == 0)
                    continue;
                nd->material = *mat;
                nd->material.fromCadExplicit = true;
                nd->densityKgPerMm3 = mat->densityKgPerMm3;
                ++updatedCount;
            }
        }
        if (updatedCount > 0)
            ++m_revision;
        return updatedCount;
    }

    int MxAssemblyDocument::countLeafPartsUsingMaterial(uint32_t materialId) const
    {
        return static_cast<int>(leafNodesUsingMaterial(materialId).size());
    }

    std::vector<uint32_t> MxAssemblyDocument::leafNodesUsingMaterial(uint32_t materialId) const
    {
        std::vector<uint32_t> out;
        const CadMaterialInfo* mat = findMaterialById(materialId);
        if (!mat)
            return out;
        const QString nk = normalizeMatKey(mat->name);
        for (const auto& nd : m_nodes)
        {
            if (nd.isSubAssembly || nd.protoId == 0)
                continue;
            if (nd.material.materialId == materialId ||
                (!nk.isEmpty() && normalizeMatKey(nd.material.name) == nk))
            {
                out.push_back(nd.nodeId);
            }
        }
        return out;
    }

    void MxAssemblyDocument::registerAllNodeMaterialsInCatalog()
    {
        if (m_materials.empty())
            initDefaultProjectMaterials();

        for (auto& nd : m_nodes)
        {
            if (nd.isSubAssembly || nd.protoId == 0)
                continue;
            const QString mName = nd.material.name.trimmed().isEmpty()
                ? QStringLiteral("结构钢")
                : nd.material.name.trimmed();
            const CadMaterialInfo* found = findMaterialByName(mName);
            if (found &&
                std::abs(found->densityKgPerMm3 - nd.material.densityKgPerMm3) <= std::max(1.0e-10, found->densityKgPerMm3 * 0.03) &&
                std::abs(found->youngModulusMPa - nd.material.youngModulusMPa) <= std::max(1.0, found->youngModulusMPa * 0.05))
            {
                nd.material.materialId = found->materialId;
                if (nd.material.category.trimmed().isEmpty())
                    nd.material.category = found->category;
            }
            else
            {
                CadMaterialInfo toInsert = nd.material;
                toInsert.materialId = 0;
                toInsert.name = mName;
                if (found)
                {
                    int suffix = 2;
                    while (findMaterialByName(QStringLiteral("%1_%2").arg(mName).arg(suffix)) != nullptr)
                        ++suffix;
                    toInsert.name = QStringLiteral("%1_%2").arg(mName).arg(suffix);
                }
                const uint32_t newId = upsertProjectMaterial(toInsert);
                if (newId != 0)
                    nd.material.materialId = newId;
            }
        }
    }

    bool MxAssemblyDocument::exportMaterialLibraryJson(const QString& filePath, QString& outError) const
    {
        QJsonArray arr;
        for (const auto& m : m_materials)
        {
            arr.append(QJsonObject{
                {QStringLiteral("id"),               static_cast<int>(m.materialId)},
                {QStringLiteral("name"),             m.name},
                {QStringLiteral("category"),         m.category},
                {QStringLiteral("description"),      m.description},
                {QStringLiteral("densityKgPerMm3"),  m.densityKgPerMm3},
                {QStringLiteral("youngModulusMPa"),  m.youngModulusMPa},
                {QStringLiteral("poissonRatio"),     m.poissonRatio},
                {QStringLiteral("yieldStrengthMPa"), m.yieldStrengthMPa},
                {QStringLiteral("materialDamping"),  m.materialDamping}
            });
        }
        QJsonObject root{
            {QStringLiteral("format"),    QStringLiteral("MxSim.MaterialLibrary")},
            {QStringLiteral("version"),   1},
            {QStringLiteral("materials"), arr}
        };
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            outError = QStringLiteral("无法写入材料库文件：%1").arg(filePath);
            return false;
        }
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        f.close();
        return true;
    }

    int MxAssemblyDocument::importMaterialLibraryJson(const QString& filePath, QString& outError)
    {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly))
        {
            outError = QStringLiteral("无法读取材料库文件：%1").arg(filePath);
            return -1;
        }
        QJsonParseError pe{};
        const QJsonDocument jdoc = QJsonDocument::fromJson(f.readAll(), &pe);
        f.close();
        if (pe.error != QJsonParseError::NoError || (!jdoc.isObject() && !jdoc.isArray()))
        {
            outError = QStringLiteral("材料库 JSON 解析失败：%1").arg(pe.errorString());
            return -1;
        }

        QJsonArray arr;
        if (jdoc.isArray())
        {
            arr = jdoc.array();
        }
        else
        {
            const QJsonObject root = jdoc.object();
            if (root.value(QStringLiteral("materials")).isArray())
                arr = root.value(QStringLiteral("materials")).toArray();
            else if (root.value(QStringLiteral("motionData")).toObject().value(QStringLiteral("materials")).isArray())
                arr = root.value(QStringLiteral("motionData")).toObject().value(QStringLiteral("materials")).toArray();
        }

        int imported = 0;
        for (const auto& v : arr)
        {
            const QJsonObject o = v.toObject();
            const QString mName = o.value(QStringLiteral("name")).toString().trimmed();
            if (mName.isEmpty())
                continue;
            CadMaterialInfo info = lookupEngineeringMaterialByName(mName);
            info.name = mName;
            if (o.contains(QStringLiteral("category")))
                info.category = o.value(QStringLiteral("category")).toString(info.category);
            if (o.contains(QStringLiteral("description")))
                info.description = o.value(QStringLiteral("description")).toString();
            const double rho = o.contains(QStringLiteral("densityKgPerMm3"))
                ? o.value(QStringLiteral("densityKgPerMm3")).toDouble(info.densityKgPerMm3)
                : o.value(QStringLiteral("density")).toDouble(info.densityKgPerMm3);
            const double ym = o.contains(QStringLiteral("youngModulusMPa"))
                ? o.value(QStringLiteral("youngModulusMPa")).toDouble(info.youngModulusMPa)
                : o.value(QStringLiteral("youngModulus")).toDouble(info.youngModulusMPa);
            info.densityKgPerMm3  = rho;
            info.youngModulusMPa  = ym;
            info.poissonRatio     = o.value(QStringLiteral("poissonRatio")).toDouble(info.poissonRatio);
            info.yieldStrengthMPa = o.value(QStringLiteral("yieldStrengthMPa"))
                .toDouble(o.value(QStringLiteral("yieldStrength")).toDouble(info.yieldStrengthMPa));
            info.materialDamping  = o.value(QStringLiteral("materialDamping")).toDouble(info.materialDamping);
            info.fromCadExplicit  = true;

            if (const CadMaterialInfo* existing = findMaterialByName(mName))
                info.materialId = existing->materialId;
            else
                info.materialId = 0;

            if (upsertProjectMaterial(info) != 0)
                ++imported;
        }
        return imported;
    }

    QString MxAssemblyDocument::supportedCadOpenDialogFilter()
    {
        return QStringLiteral(
            "全部支持格式 (*.mxmotion *.motion.json *.zip *.json *.mxmres *.step *.stp *.p21 *.iges *.igs *.brep *.brp *.gltf *.glb *.obj *.stl *.z3 *.z3prt *.z3asm *.ics *.caxa *.ccad *.sv *.svp *.sva *.ndp *.nda *.par *.asm *.cadpkg);;"
            "国产三维 CAD 模型 (*.z3 *.z3prt *.z3asm *.ics *.caxa *.ccad *.sv *.svp *.sva *.ndp *.nda *.par *.asm *.cadpkg *.glb *.gltf);;"
            "工业标准 CAD 几何 (*.step *.stp *.p21 *.iges *.igs *.brep *.brp *.obj *.stl);;"
            "多体仿真工程与算例包 (*.mxmotion *.motion.json *.zip *.json *.mxmres)");
    }

    namespace
    {
        // 识别国产 CAD 来源软件标识
        QString detectCadSystemFromExtAndHeader(const QString& ext, const QByteArray& headBytes)
        {
            const QString h = QString::fromLatin1(headBytes.left(4096)).toUpper();
            if (ext == QLatin1String("z3") || ext == QLatin1String("z3prt") || ext == QLatin1String("z3asm") || h.contains(QLatin1String("ZW3D")) || h.contains(QLatin1String("ZWSOFT")))
                return QStringLiteral("中望3D ZW3D");
            if (ext == QLatin1String("ics") || ext == QLatin1String("caxa") || h.contains(QLatin1String("CAXA")))
                return QStringLiteral("数码大方 CAXA 实体设计");
            if (ext == QLatin1String("ccad") || ext == QLatin1String("crowncad") || h.contains(QLatin1String("CROWNCAD")) || h.contains(QLatin1String("HUAWEI CLOUD CAD")))
                return QStringLiteral("皇冠CAD CrownCAD");
            if (ext == QLatin1String("sv") || ext == QLatin1String("svp") || ext == QLatin1String("sva") || h.contains(QLatin1String("SINOVATION")) || h.contains(QLatin1String("HOTEAM")))
                return QStringLiteral("华天软件 SINOVATION");
            if (ext == QLatin1String("ndp") || ext == QLatin1String("nda") || h.contains(QLatin1String("NEWDIM")) || h.contains(QLatin1String("TIANGONG")) || h.contains(QLatin1String("THINKDESIGN")))
                return QStringLiteral("新迪天工 CAD");
            if (h.contains(QLatin1String("GSTAR")))
                return QStringLiteral("浩辰 3D");
            if (ext == QLatin1String("gltf") || ext == QLatin1String("glb"))
                return QStringLiteral("三维场景装配 glTF");
            if (ext == QLatin1String("igs") || ext == QLatin1String("iges"))
                return QStringLiteral("IGES 标准几何");
            if (ext == QLatin1String("obj"))
                return QStringLiteral("OBJ 多部件模型");
            if (ext == QLatin1String("stl"))
                return QStringLiteral("STL 三角网格几何");
            if (ext == QLatin1String("brep") || ext == QLatin1String("brp"))
                return QStringLiteral("OpenCASCADE B-Rep");
            if (h.contains(QLatin1String("AP242")))
                return QStringLiteral("STEP AP242 带语义装配");
            return QStringLiteral("STEP 标准三维装配");
        }

        // 解码 STEP 字符串字面量（支持 \X2\<UTF16BE>\X0\、UTF-8 以及国产 CAD 常见的 GB18030 / GBK 8-bit 编码）
        QString decodeStepStringLiteral(const QByteArray& rawLiteral)
        {
            // 先剥离 ISO-10303-21 物理文件 72 列折行插入的换行符，再处理 MXUHEX_ 内部转义与 \X2\...\X0\ 十六进制 UTF-16BE 转义
            QByteArray work = rawLiteral;
            work.replace("\r", "");
            work.replace("\n", "");
            if (work.contains("MXUHEX_"))
            {
                QString out;
                int pos = 0;
                while (pos < work.size())
                {
                    const int idx = work.indexOf("MXUHEX_", pos);
                    if (idx < 0)
                    {
                        out += QString::fromUtf8(work.mid(pos));
                        break;
                    }
                    if (idx > pos)
                        out += QString::fromUtf8(work.mid(pos, idx - pos));
                    const int endIdx = work.indexOf("_END", idx + 7);
                    if (endIdx < 0)
                    {
                        out += QString::fromUtf8(work.mid(idx));
                        break;
                    }
                    const QByteArray hexPart = work.mid(idx + 7, endIdx - (idx + 7)).simplified().replace(" ", "");
                    QVector<ushort> u16;
                    u16.reserve(hexPart.size() / 4);
                    for (int h = 0; h + 3 < hexPart.size(); h += 4)
                    {
                        bool okHex = false;
                        const ushort code = hexPart.mid(h, 4).toUShort(&okHex, 16);
                        if (okHex) u16.push_back(code);
                    }
                    if (!u16.isEmpty())
                        out += QString::fromUtf16(u16.constData(), u16.size());
                    pos = endIdx + 4;
                }
                return out.trimmed();
            }
            if (work.contains("\\X2\\"))
            {
                QString out;
                int pos = 0;
                while (pos < work.size())
                {
                    const int idx = work.indexOf("\\X2\\", pos);
                    if (idx < 0)
                    {
                        out += QString::fromUtf8(work.mid(pos));
                        break;
                    }
                    if (idx > pos)
                        out += QString::fromUtf8(work.mid(pos, idx - pos));
                    const int endIdx = work.indexOf("\\X0\\", idx + 4);
                    if (endIdx < 0)
                    {
                        out += QString::fromUtf8(work.mid(idx));
                        break;
                    }
                    const QByteArray hexPart = work.mid(idx + 4, endIdx - (idx + 4)).simplified().replace(" ", "");
                    QVector<ushort> u16;
                    u16.reserve(hexPart.size() / 4);
                    for (int h = 0; h + 3 < hexPart.size(); h += 4)
                    {
                        bool okHex = false;
                        const ushort code = hexPart.mid(h, 4).toUShort(&okHex, 16);
                        if (okHex) u16.push_back(code);
                    }
                    if (!u16.isEmpty())
                        out += QString::fromUtf16(u16.constData(), u16.size());
                    pos = endIdx + 4;
                }
                return out.trimmed();
            }

            // 检测是否含高位非 ASCII 字节：优先严格验证 UTF-8，若含非法 UTF-8 序列则按 GB18030 解码（兼容国产 CAXA / ZW3D 旧版导出）
            bool hasHighByte = false;
            for (char c : work)
            {
                if (static_cast<unsigned char>(c) >= 0x80) { hasHighByte = true; break; }
            }
            if (!hasHighByte)
                return QString::fromLatin1(work).trimmed();

            QTextCodec::ConverterState state;
            QTextCodec* utf8Codec = QTextCodec::codecForName("UTF-8");
            const QString utf8Str = utf8Codec->toUnicode(work.constData(), work.size(), &state);
            if (state.invalidChars == 0)
                return utf8Str.trimmed();

            if (QTextCodec* gbCodec = QTextCodec::codecForName("GB18030"))
                return gbCodec->toUnicode(work).trimmed();
            return utf8Str.trimmed();
        }

        // 将含直接 UTF-8 或 GB18030 中文引号字符串的 STEP 字节流标准化为 ISO-10303-21 \X2\<UTF16BE>\X0\ 纯 ASCII 流
        // 使 OpenCASCADE STEPCAFControl_Reader 在 Windows 与国产 Linux 任意 Locale 下均 100% 零乱码还原中文部件名
        bool normalizeStepNonAsciiToIsoX2(const QByteArray& rawStep, QByteArray& outNormalized)
        {
            bool anyHigh = false;
            for (char c : rawStep)
            {
                if (static_cast<unsigned char>(c) >= 0x80) { anyHigh = true; break; }
            }
            if (!anyHigh)
                return false;

            outNormalized.clear();
            outNormalized.reserve(rawStep.size() + 4096);
            int i = 0;
            const int n = rawStep.size();
            while (i < n)
            {
                const char ch = rawStep[i];
                if (ch != '\'')
                {
                    outNormalized.append(ch);
                    ++i;
                    continue;
                }
                // 读取单引号包裹的 STEP 字符串字面量（双单引号 '' 表示转义单引号）
                int start = i + 1;
                int j = start;
                bool strHasHigh = false;
                while (j < n)
                {
                    if (rawStep[j] == '\'')
                    {
                        if (j + 1 < n && rawStep[j + 1] == '\'')
                        {
                            j += 2;
                            continue;
                        }
                        break;
                    }
                    if (static_cast<unsigned char>(rawStep[j]) >= 0x80)
                        strHasHigh = true;
                    ++j;
                }
                if (j >= n || !strHasHigh)
                {
                    outNormalized.append(rawStep.mid(i, std::min(n, j + 1) - i));
                    i = j + 1;
                    continue;
                }

                const QByteArray innerRaw = rawStep.mid(start, j - start);
                const QString decoded = decodeStepStringLiteral(innerRaw);
                outNormalized.append('\'');
                outNormalized.append("\\X2\\");
                for (int k = 0; k < decoded.size(); ++k)
                {
                    const ushort u = decoded[k].unicode();
                    outNormalized.append(QByteArray::number(u, 16).rightJustified(4, '0').toUpper());
                }
                outNormalized.append("\\X0\\'");
                i = j + 1;
            }
            return true;
        }

        double normalizeCadDensityToKgMm3(double rawDensity)
        {
            if (rawDensity <= 0.0 || !std::isfinite(rawDensity))
                return 0.0;
            // kg/mm³ 量级 (如 7.85e-6, 2.7e-6)
            if (rawDensity >= 1.0e-8 && rawDensity <= 5.0e-5)
                return rawDensity;
            // g/cm³ 或 t/m³ 量级 (如 7.85, 2.70, 1.15) -> * 1e-6
            if (rawDensity >= 0.05 && rawDensity <= 30.0)
                return rawDensity * 1.0e-6;
            // kg/m³ 量级 (如 7850, 2700, 4430) -> * 1e-9
            if (rawDensity >= 50.0 && rawDensity <= 30000.0)
                return rawDensity * 1.0e-9;
            // t/mm³ 量级 (如 7.85e-9) -> * 1e3
            if (rawDensity >= 1.0e-11 && rawDensity < 1.0e-8)
                return rawDensity * 1.0e3;
            return rawDensity;
        }

        struct ParsedStepSemanticExtras
        {
            QHash<QString, CadMaterialInfo> partMaterialsByName;
            QStringList groundedPartNames;
            struct RawJointSpec
            {
                QString name;
                QString motionType; // Revolute / Prismatic / Cylindrical / Spherical / Planar / Fixed / Screw / Universal / Gear
                QString partA;
                QString partB;
                bool hasPlacement = false;
                QVector3D origin{0, 0, 0};
                QVector3D axis{0, 0, 1};
                double pitchOrRatio = 1.0;
            };
            QVector<RawJointSpec> explicitJoints;
        };

        // 直接从 STEP AP214/AP242 文本实体表解析材料指定、杨氏模量/泊松比/密度属性及 STEP AP242 运动副 / 装配配合定义
        ParsedStepSemanticExtras parseStepAp242MaterialsAndKinematics(const QByteArray& rawStep)
        {
            ParsedStepSemanticExtras out;
            if (rawStep.isEmpty() || rawStep.size() > 64 * 1024 * 1024)
                return out;

            struct StepEnt
            {
                QByteArray type;
                QByteArray args;
            };
            QHash<int, StepEnt> ents;
            // 合并跨行 STEP 实体语句 #id = TYPE(...);
            const int dataIdx = rawStep.indexOf("DATA;");
            const int startOff = (dataIdx >= 0) ? (dataIdx + 5) : 0;
            int pos = startOff;
            const int total = rawStep.size();
            while (pos < total)
            {
                const int hashPos = rawStep.indexOf('#', pos);
                if (hashPos < 0)
                    break;
                // 确保 # 位于语句起始附近
                int semiPos = hashPos + 1;
                bool inStr = false;
                while (semiPos < total)
                {
                    const char c = rawStep[semiPos];
                    if (c == '\'') inStr = !inStr;
                    else if (c == ';' && !inStr) break;
                    ++semiPos;
                }
                if (semiPos >= total)
                    break;

                const QByteArray stmt = rawStep.mid(hashPos, semiPos - hashPos).simplified();
                pos = semiPos + 1;

                const int eqIdx = stmt.indexOf('=');
                const int lpIdx = stmt.indexOf('(', eqIdx + 1);
                const int rpIdx = stmt.lastIndexOf(')');
                if (eqIdx <= 1 || lpIdx <= eqIdx || rpIdx <= lpIdx)
                    continue;
                bool idOk = false;
                const int eid = stmt.mid(1, eqIdx - 1).trimmed().toInt(&idOk);
                if (!idOk || eid <= 0)
                    continue;
                StepEnt e;
                e.type = stmt.mid(eqIdx + 1, lpIdx - (eqIdx + 1)).trimmed().toUpper();
                e.args = stmt.mid(lpIdx + 1, rpIdx - (lpIdx + 1)).trimmed();
                ents.insert(eid, std::move(e));
            }
            if (ents.isEmpty())
                return out;

            auto extractFirstQuoted = [](const QByteArray& s) -> QString {
                const int q1 = s.indexOf('\'');
                if (q1 < 0) return {};
                int q2 = q1 + 1;
                while (q2 < s.size())
                {
                    if (s[q2] == '\'')
                    {
                        if (q2 + 1 < s.size() && s[q2 + 1] == '\'') { q2 += 2; continue; }
                        break;
                    }
                    ++q2;
                }
                if (q2 >= s.size()) return {};
                return decodeStepStringLiteral(s.mid(q1 + 1, q2 - (q1 + 1)));
            };

            auto extractAllRefs = [](const QByteArray& s) -> QVector<int> {
                QVector<int> refs;
                int i = 0;
                while (i < s.size())
                {
                    if (s[i] == '\'')
                    {
                        ++i;
                        while (i < s.size() && s[i] != '\'') ++i;
                        ++i;
                        continue;
                    }
                    if (s[i] == '#')
                    {
                        int j = i + 1;
                        while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
                        if (j > i + 1)
                            refs.push_back(s.mid(i + 1, j - (i + 1)).toInt());
                        i = j;
                        continue;
                    }
                    ++i;
                }
                return refs;
            };

            auto parseVec3FromNumbers = [](const QByteArray& s, QVector3D& outVec) -> bool {
                const int lp = s.indexOf('(');
                const int rp = s.indexOf(')', lp + 1);
                if (lp < 0 || rp <= lp) return false;
                const QList<QByteArray> nums = s.mid(lp + 1, rp - (lp + 1)).split(',');
                if (nums.size() < 3) return false;
                bool ok0 = false, ok1 = false, ok2 = false;
                const float x = nums[0].trimmed().toFloat(&ok0);
                const float y = nums[1].trimmed().toFloat(&ok1);
                const float z = nums[2].trimmed().toFloat(&ok2);
                if (!ok0 || !ok1 || !ok2) return false;
                outVec = QVector3D(x, y, z);
                return true;
            };

            // 1. 建立 PRODUCT / PRODUCT_DEFINITION / KINEMATIC_LINK -> 部件名称映射
            QHash<int, QString> idToPartName;
            for (auto it = ents.cbegin(); it != ents.cend(); ++it)
            {
                if (it.value().type == "PRODUCT" || it.value().type == "NEXT_ASSEMBLY_USAGE_OCCURRENCE")
                {
                    const QString nm = extractFirstQuoted(it.value().args);
                    if (!nm.isEmpty())
                        idToPartName.insert(it.key(), nm);
                }
            }
            for (int pass = 0; pass < 4; ++pass)
            {
                for (auto it = ents.cbegin(); it != ents.cend(); ++it)
                {
                    if (idToPartName.contains(it.key()))
                        continue;
                    const QByteArray& t = it.value().type;
                    if (t == "PRODUCT_DEFINITION_FORMATION" ||
                        t == "PRODUCT_DEFINITION_FORMATION_WITH_SPECIFIED_SOURCE" ||
                        t == "PRODUCT_DEFINITION" ||
                        t == "PRODUCT_DEFINITION_SHAPE" ||
                        t == "KINEMATIC_LINK" ||
                        t == "KINEMATIC_LINK_REPRESENTATION" ||
                        t == "KINEMATIC_LINK_REPRESENTATION_ASSOCIATION" ||
                        t == "SHAPE_REPRESENTATION" ||
                        t == "ADVANCED_BREP_SHAPE_REPRESENTATION")
                    {
                        for (int r : extractAllRefs(it.value().args))
                        {
                            if (idToPartName.contains(r))
                            {
                                idToPartName.insert(it.key(), idToPartName.value(r));
                                break;
                            }
                        }
                        if (!idToPartName.contains(it.key()) && t == "KINEMATIC_LINK")
                        {
                            const QString kn = extractFirstQuoted(it.value().args);
                            if (!kn.isEmpty())
                                idToPartName.insert(it.key(), kn);
                        }
                    }
                }
            }

            // 2. 解析 MATERIAL_DESIGNATION 与物理量表征项（密度 / 弹性模量 / 泊松比）
            QHash<int, double> measureValues;
            QHash<int, QString> measureNames;
            for (auto it = ents.cbegin(); it != ents.cend(); ++it)
            {
                const QByteArray& t = it.value().type;
                if (t.contains("MEASURE_REPRESENTATION_ITEM") || t.contains("VALUE_REPRESENTATION_ITEM") || t.contains("DENSITY_MEASURE"))
                {
                    const QString nm = extractFirstQuoted(it.value().args);
                    QRegularExpression numRe(QStringLiteral(R"(([-+]?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?))"));
                    // 跳过首段名称字符串后再匹配数值
                    const int qEnd = it.value().args.indexOf('\'', it.value().args.indexOf('\'') + 1);
                    const QString rest = QString::fromLatin1(qEnd >= 0 ? it.value().args.mid(qEnd + 1) : it.value().args);
                    const auto m = numRe.match(rest);
                    if (m.hasMatch())
                    {
                        measureValues.insert(it.key(), m.captured(1).toDouble());
                        measureNames.insert(it.key(), nm);
                    }
                }
            }

            for (auto it = ents.cbegin(); it != ents.cend(); ++it)
            {
                if (it.value().type == "MATERIAL_DESIGNATION")
                {
                    const QString matName = extractFirstQuoted(it.value().args);
                    if (matName.isEmpty())
                        continue;
                    CadMaterialInfo mat = MxAssemblyDocument::lookupEngineeringMaterialByName(matName);
                    mat.fromCadExplicit = true;
                    for (int r : extractAllRefs(it.value().args))
                    {
                        if (idToPartName.contains(r))
                            out.partMaterialsByName.insert(idToPartName.value(r), mat);
                    }
                }
            }
            // 关联 MATERIAL_PROPERTY_REPRESENTATION / PROPERTY_DEFINITION_REPRESENTATION 中的密度、杨氏模量、泊松比
            for (auto it = ents.cbegin(); it != ents.cend(); ++it)
            {
                const QByteArray& t = it.value().type;
                if (t == "MATERIAL_PROPERTY_REPRESENTATION" || t == "PROPERTY_DEFINITION_REPRESENTATION")
                {
                    QString targetPart;
                    int repId = 0;
                    for (int r : extractAllRefs(it.value().args))
                    {
                        if (idToPartName.contains(r))
                            targetPart = idToPartName.value(r);
                        else if (ents.contains(r))
                        {
                            for (int rr : extractAllRefs(ents[r].args))
                            {
                                if (idToPartName.contains(rr)) targetPart = idToPartName.value(rr);
                            }
                            if (ents[r].type == "REPRESENTATION")
                                repId = r;
                        }
                    }
                    if (targetPart.isEmpty() || repId == 0)
                        continue;
                    CadMaterialInfo mat = out.partMaterialsByName.value(targetPart, CadMaterialInfo{});
                    for (int itemRef : extractAllRefs(ents[repId].args))
                    {
                        if (!measureValues.contains(itemRef))
                            continue;
                        const QString mn = measureNames.value(itemRef).toLower();
                        const double mv = measureValues.value(itemRef);
                        if (mn.contains(QStringLiteral("density")) || mn.contains(QStringLiteral("密度")))
                        {
                            const double rho = normalizeCadDensityToKgMm3(mv);
                            if (rho > 0.0) { mat.densityKgPerMm3 = rho; mat.fromCadExplicit = true; }
                        }
                        else if (mn.contains(QStringLiteral("young")) || mn.contains(QStringLiteral("elastic")) || mn.contains(QStringLiteral("弹性模量")))
                        {
                            // 自动归一化 Pa -> MPa 或 GPa -> MPa
                            double eMPa = mv;
                            if (eMPa > 1.0e8) eMPa *= 1.0e-6;
                            else if (eMPa > 0.5 && eMPa < 1000.0) eMPa *= 1000.0;
                            if (eMPa > 1.0) { mat.youngModulusMPa = eMPa; mat.fromCadExplicit = true; }
                        }
                        else if (mn.contains(QStringLiteral("poisson")) || mn.contains(QStringLiteral("泊松")))
                        {
                            if (mv > 0.0 && mv < 0.499) { mat.poissonRatio = mv; mat.fromCadExplicit = true; }
                        }
                    }
                    if (mat.fromCadExplicit)
                        out.partMaterialsByName.insert(targetPart, mat);
                }
            }

            // 3. 解析 AXIS2_PLACEMENT_3D 坐标系供 STEP AP242 运动副读取原点与轴线
            auto resolveAxis2Placement = [&](int placementId, QVector3D& outOrigin, QVector3D& outAxis) -> bool {
                if (!ents.contains(placementId) || ents[placementId].type != "AXIS2_PLACEMENT_3D")
                    return false;
                const QVector<int> refs = extractAllRefs(ents[placementId].args);
                if (refs.isEmpty() || !ents.contains(refs[0]))
                    return false;
                if (!parseVec3FromNumbers(ents[refs[0]].args, outOrigin))
                    return false;
                outAxis = QVector3D(0.0f, 0.0f, 1.0f);
                if (refs.size() >= 2 && ents.contains(refs[1]))
                {
                    QVector3D dir;
                    if (parseVec3FromNumbers(ents[refs[1]].args, dir) && dir.lengthSquared() > 1.0e-8f)
                        outAxis = dir.normalized();
                }
                return true;
            };

            // 4. 解析 STEP AP242 运动副 (REVOLUTE_PAIR / PRISMATIC_PAIR / CYLINDRICAL_PAIR / SPHERICAL_PAIR / PLANAR_PAIR / SCREW_PAIR / UNIVERSAL_PAIR / GEAR_PAIR / FULLY_CONSTRAINED_PAIR)
            auto mapStepPairType = [](const QByteArray& t) -> QString {
                if (t.contains("REVOLUTE_PAIR"))          return QStringLiteral("Revolute");
                if (t.contains("PRISMATIC_PAIR"))         return QStringLiteral("Prismatic");
                if (t.contains("CYLINDRICAL_PAIR"))       return QStringLiteral("Cylindrical");
                if (t.contains("SPHERICAL_PAIR"))         return QStringLiteral("Spherical");
                if (t.contains("PLANAR_PAIR"))            return QStringLiteral("Planar");
                if (t.contains("SCREW_PAIR"))             return QStringLiteral("Screw");
                if (t.contains("UNIVERSAL_PAIR"))         return QStringLiteral("Universal");
                if (t.contains("GEAR_PAIR"))              return QStringLiteral("Gear");
                if (t.contains("FULLY_CONSTRAINED_PAIR")) return QStringLiteral("Fixed");
                return {};
            };

            for (auto it = ents.cbegin(); it != ents.cend(); ++it)
            {
                const QString mType = mapStepPairType(it.value().type);
                if (!mType.isEmpty())
                {
                    ParsedStepSemanticExtras::RawJointSpec js;
                    js.name = extractFirstQuoted(it.value().args);
                    js.motionType = mType;
                    const QVector<int> refs = extractAllRefs(it.value().args);
                    // 标准 STEP AP242 LowOrderKinematicPair 格式: ('name', 'desc', #item_def_trsf_or_joint, ...)
                    // 其中 KINEMATIC_JOINT -> (#link1, #link2) 且变换关联两个 #axis2_placement_3d
                    for (int r : refs)
                    {
                        if (!ents.contains(r)) continue;
                        const StepEnt& re = ents[r];
                        if (re.type == "AXIS2_PLACEMENT_3D" && !js.hasPlacement)
                            js.hasPlacement = resolveAxis2Placement(r, js.origin, js.axis);
                        else if (re.type == "ITEM_DEFINED_TRANSFORMATION")
                        {
                            for (int trRef : extractAllRefs(re.args))
                            {
                                if (!js.hasPlacement && resolveAxis2Placement(trRef, js.origin, js.axis))
                                    js.hasPlacement = true;
                            }
                        }
                        else if (re.type == "KINEMATIC_JOINT" || re.type == "ORIENTED_JOINT")
                        {
                            const QVector<int> jRefs = extractAllRefs(re.args);
                            for (int jr : jRefs)
                            {
                                if (idToPartName.contains(jr))
                                {
                                    if (js.partA.isEmpty()) js.partA = idToPartName.value(jr);
                                    else if (js.partB.isEmpty() && idToPartName.value(jr) != js.partA)
                                        js.partB = idToPartName.value(jr);
                                }
                                else if (ents.contains(jr) && ents[jr].type == "KINEMATIC_JOINT")
                                {
                                    for (int kjr : extractAllRefs(ents[jr].args))
                                    {
                                        if (idToPartName.contains(kjr))
                                        {
                                            if (js.partA.isEmpty()) js.partA = idToPartName.value(kjr);
                                            else if (js.partB.isEmpty() && idToPartName.value(kjr) != js.partA)
                                                js.partB = idToPartName.value(kjr);
                                        }
                                    }
                                }
                            }
                        }
                        else if (idToPartName.contains(r))
                        {
                            if (js.partA.isEmpty()) js.partA = idToPartName.value(r);
                            else if (js.partB.isEmpty() && idToPartName.value(r) != js.partA)
                                js.partB = idToPartName.value(r);
                        }
                    }
                    if (!js.partA.isEmpty())
                        out.explicitJoints.push_back(std::move(js));
                }
                // 同时兼容国产 CAD 以 DESCRIPTIVE_REPRESENTATION_ITEM / PROPERTY_DEFINITION 导出的装配配合标签
                else if (it.value().type == "PROPERTY_DEFINITION")
                {
                    const QString propName = extractFirstQuoted(it.value().args);
                    const QString pu = propName.toUpper();
                    if (pu.startsWith(QStringLiteral("CAD_MATE:")) || pu.startsWith(QStringLiteral("ASSEMBLY_CONSTRAINT:")) || propName.startsWith(QStringLiteral("装配约束:")))
                    {
                        // 格式示例: CAD_MATE:Revolute:PartA:PartB:0,0,15:0,0,1 或 装配约束:同轴:曲柄:机架:0,0,15:0,0,1
                        const QStringList segs = propName.split(QLatin1Char(':'));
                        if (segs.size() >= 3)
                        {
                            const QString kindRaw = segs[1].trimmed().toLower();
                            if (kindRaw == QLatin1String("ground") || kindRaw == QLatin1String("fixed_ground") || kindRaw == QStringLiteral("固定机架"))
                            {
                                out.groundedPartNames.push_back(segs[2].trimmed());
                            }
                            else if (segs.size() >= 4)
                            {
                                ParsedStepSemanticExtras::RawJointSpec js;
                                js.partA = segs[2].trimmed();
                                js.partB = segs[3].trimmed();
                                if (kindRaw.contains(QStringLiteral("revolute")) || kindRaw.contains(QStringLiteral("旋转")) || kindRaw.contains(QStringLiteral("同轴")) || kindRaw.contains(QStringLiteral("concentric")))
                                    js.motionType = QStringLiteral("Revolute");
                                else if (kindRaw.contains(QStringLiteral("prismatic")) || kindRaw.contains(QStringLiteral("移动")) || kindRaw.contains(QStringLiteral("滑移")))
                                    js.motionType = QStringLiteral("Prismatic");
                                else if (kindRaw.contains(QStringLiteral("cylindrical")) || kindRaw.contains(QStringLiteral("圆柱")))
                                    js.motionType = QStringLiteral("Cylindrical");
                                else if (kindRaw.contains(QStringLiteral("spherical")) || kindRaw.contains(QStringLiteral("球")))
                                    js.motionType = QStringLiteral("Spherical");
                                else if (kindRaw.contains(QStringLiteral("planar")) || kindRaw.contains(QStringLiteral("平面")) || kindRaw.contains(QStringLiteral("贴合")))
                                    js.motionType = QStringLiteral("Planar");
                                else if (kindRaw.contains(QStringLiteral("gear")) || kindRaw.contains(QStringLiteral("齿轮")))
                                    js.motionType = QStringLiteral("Gear");
                                else
                                    js.motionType = QStringLiteral("Fixed");

                                js.name = QStringLiteral("%1_%2").arg(js.motionType).arg(out.explicitJoints.size() + 1);
                                if (segs.size() >= 6)
                                {
                                    const QStringList oNums = segs[4].split(QLatin1Char(','));
                                    const QStringList aNums = segs[5].split(QLatin1Char(','));
                                    if (oNums.size() >= 3 && aNums.size() >= 3)
                                    {
                                        js.origin = QVector3D(oNums[0].toFloat(), oNums[1].toFloat(), oNums[2].toFloat());
                                        QVector3D av(aNums[0].toFloat(), aNums[1].toFloat(), aNums[2].toFloat());
                                        js.axis = av.lengthSquared() > 1e-8f ? av.normalized() : QVector3D(0, 0, 1);
                                        js.hasPlacement = true;
                                    }
                                }
                                out.explicitJoints.push_back(std::move(js));
                            }
                        }
                    }
                }
            }
            return out;
        }

        // 解析伴随或容器内嵌的国产 CAD 属性与装配约束清单 JSON (manifest.json / *.cadmeta.json)
        void mergeSidecarCadMetaJson(const QJsonObject& metaObj,
                                     QString& inOutVendor,
                                     ParsedStepSemanticExtras& inOutExtras)
        {
            if (metaObj.isEmpty())
                return;
            const QString vendor = metaObj.value(QStringLiteral("cadSystem")).toString().trimmed();
            if (!vendor.isEmpty())
                inOutVendor = vendor;

            const QJsonObject mats = metaObj.value(QStringLiteral("materials")).toObject();
            for (auto it = mats.begin(); it != mats.end(); ++it)
            {
                const QJsonObject mo = it.value().toObject();
                const QString mName = mo.value(QStringLiteral("name")).toString(it.key());
                const double rho = normalizeCadDensityToKgMm3(mo.value(QStringLiteral("density")).toDouble(0.0));
                CadMaterialInfo info = MxAssemblyDocument::lookupEngineeringMaterialByName(mName, rho);
                if (mo.contains(QStringLiteral("youngModulusMPa")))
                    info.youngModulusMPa = mo.value(QStringLiteral("youngModulusMPa")).toDouble(info.youngModulusMPa);
                else if (mo.contains(QStringLiteral("youngModulus")))
                {
                    double e = mo.value(QStringLiteral("youngModulus")).toDouble();
                    if (e > 1.0e8) e *= 1.0e-6;
                    if (e > 1.0) info.youngModulusMPa = e;
                }
                if (mo.contains(QStringLiteral("poissonRatio")))
                    info.poissonRatio = mo.value(QStringLiteral("poissonRatio")).toDouble(info.poissonRatio);
                info.fromCadExplicit = true;
                inOutExtras.partMaterialsByName.insert(it.key(), info);
            }

            for (const auto& gv : metaObj.value(QStringLiteral("groundedParts")).toArray())
            {
                const QString gn = gv.toString().trimmed();
                if (!gn.isEmpty() && !inOutExtras.groundedPartNames.contains(gn))
                    inOutExtras.groundedPartNames.push_back(gn);
            }

            for (const auto& cv : metaObj.value(QStringLiteral("constraints")).toArray())
            {
                const QJsonObject co = cv.toObject();
                const QString cType = co.value(QStringLiteral("type")).toString().trimmed();
                const QString pA = co.value(QStringLiteral("partA")).toString(co.value(QStringLiteral("actionPart")).toString()).trimmed();
                const QString pB = co.value(QStringLiteral("partB")).toString(co.value(QStringLiteral("basePart")).toString()).trimmed();
                if (cType.compare(QStringLiteral("Ground"), Qt::CaseInsensitive) == 0 ||
                    cType == QStringLiteral("固定机架"))
                {
                    if (!pA.isEmpty() && !inOutExtras.groundedPartNames.contains(pA))
                        inOutExtras.groundedPartNames.push_back(pA);
                    continue;
                }
                if (pA.isEmpty())
                    continue;

                ParsedStepSemanticExtras::RawJointSpec js;
                js.name = co.value(QStringLiteral("name")).toString();
                js.partA = pA;
                js.partB = pB;
                const QString tl = cType.toLower();
                if (tl.contains(QStringLiteral("revolute")) || tl.contains(QStringLiteral("concentric")) || tl.contains(QStringLiteral("同轴")) || tl.contains(QStringLiteral("旋转")) || tl.contains(QStringLiteral("铰接")))
                    js.motionType = QStringLiteral("Revolute");
                else if (tl.contains(QStringLiteral("prismatic")) || tl.contains(QStringLiteral("slider")) || tl.contains(QStringLiteral("移动")) || tl.contains(QStringLiteral("滑轨")))
                    js.motionType = QStringLiteral("Prismatic");
                else if (tl.contains(QStringLiteral("cylindrical")) || tl.contains(QStringLiteral("圆柱")))
                    js.motionType = QStringLiteral("Cylindrical");
                else if (tl.contains(QStringLiteral("spherical")) || tl.contains(QStringLiteral("球")))
                    js.motionType = QStringLiteral("Spherical");
                else if (tl.contains(QStringLiteral("planar")) || tl.contains(QStringLiteral("平面")) || tl.contains(QStringLiteral("贴合")))
                    js.motionType = QStringLiteral("Planar");
                else if (tl.contains(QStringLiteral("screw")) || tl.contains(QStringLiteral("螺旋")))
                    js.motionType = QStringLiteral("Screw");
                else if (tl.contains(QStringLiteral("universal")) || tl.contains(QStringLiteral("万向")))
                    js.motionType = QStringLiteral("Universal");
                else if (tl.contains(QStringLiteral("gear")) || tl.contains(QStringLiteral("齿轮")))
                    js.motionType = QStringLiteral("Gear");
                else
                    js.motionType = QStringLiteral("Fixed");

                const QJsonArray origArr = co.value(QStringLiteral("origin")).toArray();
                const QJsonArray axisArr = co.value(QStringLiteral("axis")).toArray();
                if (origArr.size() >= 3)
                {
                    js.origin = QVector3D(float(origArr[0].toDouble()), float(origArr[1].toDouble()), float(origArr[2].toDouble()));
                    js.hasPlacement = true;
                }
                if (axisArr.size() >= 3)
                {
                    QVector3D av(float(axisArr[0].toDouble()), float(axisArr[1].toDouble()), float(axisArr[2].toDouble()));
                    if (av.lengthSquared() > 1e-8f) js.axis = av.normalized();
                }
                js.pitchOrRatio = co.value(QStringLiteral("ratio")).toDouble(co.value(QStringLiteral("pitch")).toDouble(1.0));
                inOutExtras.explicitJoints.push_back(std::move(js));
            }
        }
    } // namespace

    bool MxAssemblyDocument::importCadFile(const QString& filePath, QString& outError)
    {
        const QFileInfo origFi(filePath);
        if (!origFi.exists())
        {
            outError = QStringLiteral("CAD 文件不存在：%1").arg(filePath);
            return false;
        }

        QString workingPath = origFi.absoluteFilePath();
        QString ext = origFi.suffix().toLower();
        QTemporaryDir unpackTempDir;
        ParsedStepSemanticExtras semanticExtras;

        QByteArray headBytes;
        {
            QFile hf(workingPath);
            if (hf.open(QIODevice::ReadOnly))
            {
                headBytes = hf.read(4096);
                hf.close();
            }
        }
        QString detectedVendor = detectCadSystemFromExtAndHeader(ext, headBytes);

        // 检查同目录是否存在伴随的 <basename>.cadmeta.json 属性与约束侧车文件
        const QString sidecarMetaPath = origFi.dir().filePath(origFi.completeBaseName() + QStringLiteral(".cadmeta.json"));
        if (QFileInfo::exists(sidecarMetaPath))
        {
            QFile mf(sidecarMetaPath);
            if (mf.open(QIODevice::ReadOnly))
            {
                mergeSidecarCadMetaJson(QJsonDocument::fromJson(mf.readAll()).object(), detectedVendor, semanticExtras);
                mf.close();
            }
        }

        // 支持国产 CAD 工程容器包 (.z3 / .z3prt / .z3asm / .ics / .caxa / .ccad / .sv / .svp / .sva / .ndp / .nda / .par / .asm / .cadpkg)
        const bool isDomesticExt =
            ext == QLatin1String("z3") || ext == QLatin1String("z3prt") || ext == QLatin1String("z3asm") ||
            ext == QLatin1String("ics") || ext == QLatin1String("caxa") ||
            ext == QLatin1String("ccad") || ext == QLatin1String("crowncad") ||
            ext == QLatin1String("sv") || ext == QLatin1String("svp") || ext == QLatin1String("sva") ||
            ext == QLatin1String("ndp") || ext == QLatin1String("nda") || ext == QLatin1String("par") ||
            ext == QLatin1String("asm") || ext == QLatin1String("psm") || ext == QLatin1String("cadpkg");

        if (headBytes.startsWith("PK\x03\x04") && unpackTempDir.isValid())
        {
            QZipReader zip(workingPath);
            if (zip.isReadable())
            {
                QString bestGeomFile;
                int bestPriority = 999;
                for (const QZipReader::FileInfo& entry : zip.fileInfoList())
                {
                    if (!entry.isFile) continue;
                    const QString cleanRel = QFileInfo(entry.filePath).fileName();
                    if (cleanRel.isEmpty()) continue;
                    const QString outPath = QDir(unpackTempDir.path()).filePath(cleanRel);
                    QFile ef(outPath);
                    if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    {
                        ef.write(zip.fileData(entry.filePath));
                        ef.close();
                    }
                    const QString subExt = QFileInfo(cleanRel).suffix().toLower();
                    if (cleanRel.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                    {
                        const QJsonObject jo = QJsonDocument::fromJson(zip.fileData(entry.filePath)).object();
                        mergeSidecarCadMetaJson(jo, detectedVendor, semanticExtras);
                    }
                    int prio = 999;
                    if (subExt == QLatin1String("step") || subExt == QLatin1String("stp") || subExt == QLatin1String("p21")) prio = 1;
                    else if (subExt == QLatin1String("brep") || subExt == QLatin1String("brp")) prio = 2;
                    else if (subExt == QLatin1String("glb") || subExt == QLatin1String("gltf")) prio = 3;
                    else if (subExt == QLatin1String("iges") || subExt == QLatin1String("igs")) prio = 4;
                    else if (subExt == QLatin1String("obj")) prio = 5;
                    else if (subExt == QLatin1String("stl")) prio = 6;
                    if (prio < bestPriority)
                    {
                        bestPriority = prio;
                        bestGeomFile = outPath;
                    }
                }
                if (!bestGeomFile.isEmpty())
                {
                    workingPath = bestGeomFile;
                    ext = QFileInfo(bestGeomFile).suffix().toLower();
                }
            }
        }
        else if (isDomesticExt)
        {
            // 按文件头魔数自动识别内嵌标准流或自动桥接同目录同名中性缓存文件
            if (headBytes.contains("ISO-10303-21") || headBytes.contains("FILE_SCHEMA"))
                ext = QStringLiteral("step");
            else if (headBytes.startsWith("glTF") || headBytes.trimmed().startsWith("{"))
                ext = headBytes.startsWith("glTF") ? QStringLiteral("glb") : QStringLiteral("gltf");
            else if (headBytes.startsWith("DBRep_DrawableShape") || headBytes.contains("CASCADE Topology"))
                ext = QStringLiteral("brep");
            else
            {
                bool foundBridge = false;
                for (const QString& candExt : {QStringLiteral("step"), QStringLiteral("stp"), QStringLiteral("glb"),
                                               QStringLiteral("gltf"), QStringLiteral("igs"), QStringLiteral("iges"),
                                               QStringLiteral("brep"), QStringLiteral("stl")})
                {
                    const QString candPath = origFi.dir().filePath(origFi.completeBaseName() + QLatin1Char('.') + candExt);
                    if (QFileInfo::exists(candPath))
                    {
                        workingPath = candPath;
                        ext = candExt;
                        foundBridge = true;
                        break;
                    }
                }
                if (!foundBridge)
                {
                    outError = QStringLiteral("已识别 %1 原生专有二进制文件，请在 %1 中导出为 STEP AP214/AP242、glTF 或放置同名交换缓存后导入")
                        .arg(detectedVendor);
                    return false;
                }
            }
        }

        const QByteArray localPath = QFileInfo(workingPath).absoluteFilePath().toUtf8();

        if (ext == QLatin1String("brep") || ext == QLatin1String("brp"))
        {
            TopoDS_Shape sh;
            BRep_Builder builder;
            if (!BRepTools::Read(sh, localPath.constData(), builder) || sh.IsNull())
            {
                outError = QStringLiteral("读取 BREP 文件失败：%1").arg(filePath);
                return false;
            }
            clear();
            QMatrix4x4 ident;
            ident.setToIdentity();
            const uint32_t root = addAssemblyNode(0, origFi.completeBaseName(), true, 0, ident);
            const uint32_t pid  = addPrototypeFromShape(origFi.completeBaseName(), sh, partColorFromLoop(0));
            const uint32_t nid  = addAssemblyNode(root, origFi.completeBaseName(), false, pid, ident);
            if (semanticExtras.partMaterialsByName.contains(origFi.completeBaseName()))
            {
                if (auto* nd = mutableNode(nid))
                {
                    nd->material = semanticExtras.partMaterialsByName.value(origFi.completeBaseName());
                    nd->densityKgPerMm3 = nd->material.densityKgPerMm3;
                }
            }
            updateWorldTransformsAndExplosion();
            registerAllNodeMaterialsInCatalog();
            m_lastCadImportReport.sourceFilePath = origFi.absoluteFilePath();
            m_lastCadImportReport.detectedCadSystem = detectedVendor;
            m_lastCadImportReport.importedPartCount = 1;
            return true;
        }

        if (ext == QLatin1String("stl"))
        {
            Handle(Poly_Triangulation) tri = RWStl::ReadFile(localPath.constData());
            if (tri.IsNull() || tri->NbTriangles() <= 0)
            {
                outError = QStringLiteral("读取 STL 网格几何失败：%1").arg(filePath);
                return false;
            }
            TopoDS_Face triFace;
            BRep_Builder builder;
            builder.MakeFace(triFace, tri);
            clear();
            QMatrix4x4 ident;
            ident.setToIdentity();
            const uint32_t root = addAssemblyNode(0, origFi.completeBaseName(), true, 0, ident);
            const uint32_t pid  = addPrototypeFromShape(origFi.completeBaseName(), triFace, partColorFromLoop(0));
            addAssemblyNode(root, origFi.completeBaseName(), false, pid, ident);
            updateWorldTransformsAndExplosion();
            registerAllNodeMaterialsInCatalog();
            m_lastCadImportReport.sourceFilePath = origFi.absoluteFilePath();
            m_lastCadImportReport.detectedCadSystem = detectedVendor;
            m_lastCadImportReport.importedPartCount = 1;
            return true;
        }

        // 统一通过 XCAF 文档管线读取 STEP / IGES / glTF / GLB / OBJ（完整保留多级子装配树、中文部件名、颜色与材料）
        Handle(TDocStd_Document) doc = new TDocStd_Document("MDTV-XCAF");
        if (ext == QLatin1String("igs") || ext == QLatin1String("iges"))
        {
            IGESCAFControl_Reader igesCaf;
            igesCaf.SetNameMode(true);
            igesCaf.SetColorMode(true);
            if (igesCaf.ReadFile(localPath.constData()) != IFSelect_RetDone || !igesCaf.Transfer(doc))
            {
                outError = QStringLiteral("读取 IGES 装配几何失败：%1").arg(filePath);
                return false;
            }
        }
        else if (ext == QLatin1String("gltf") || ext == QLatin1String("glb"))
        {
            RWGltf_CafReader gltfReader;
            gltfReader.SetDocument(doc);
            gltfReader.SetParallel(true);
            if (!gltfReader.Perform(TCollection_AsciiString(localPath.constData()), Message_ProgressRange()))
            {
                outError = QStringLiteral("读取 glTF 三维装配文件失败：%1").arg(filePath);
                return false;
            }
        }
        else if (ext == QLatin1String("obj"))
        {
            RWObj_CafReader objReader;
            objReader.SetDocument(doc);
            if (!objReader.Perform(TCollection_AsciiString(localPath.constData()), Message_ProgressRange()))
            {
                outError = QStringLiteral("读取 OBJ 多部件几何失败：%1").arg(filePath);
                return false;
            }
        }
        else
        {
            // STEP AP203 / AP214 / AP242：预扫描材料与运动副语义，并将 UTF-8 / GB18030 中文无损转码为 \X2\...\X0\ 标准流
            QFile sf(workingPath);
            QByteArray stepPathForOcct = localPath;
            if (sf.open(QIODevice::ReadOnly))
            {
                const QByteArray rawStep = sf.readAll();
                sf.close();
                if (detectedVendor.startsWith(QStringLiteral("STEP")) || detectedVendor.isEmpty())
                    detectedVendor = detectCadSystemFromExtAndHeader(ext, rawStep.left(4096));
                const ParsedStepSemanticExtras parsedStep = parseStepAp242MaterialsAndKinematics(rawStep);
                for (auto it = parsedStep.partMaterialsByName.cbegin(); it != parsedStep.partMaterialsByName.cend(); ++it)
                {
                    if (!semanticExtras.partMaterialsByName.contains(it.key()))
                        semanticExtras.partMaterialsByName.insert(it.key(), it.value());
                }
                for (const QString& gn : parsedStep.groundedPartNames)
                {
                    if (!semanticExtras.groundedPartNames.contains(gn))
                        semanticExtras.groundedPartNames.push_back(gn);
                }
                for (const auto& js : parsedStep.explicitJoints)
                    semanticExtras.explicitJoints.push_back(js);

                QByteArray normalizedStep;
                if (unpackTempDir.isValid() && normalizeStepNonAsciiToIsoX2(rawStep, normalizedStep))
                {
                    const QString normFile = QDir(unpackTempDir.path()).filePath(QStringLiteral("_normalized_utf16.step"));
                    QFile nf(normFile);
                    if (nf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    {
                        nf.write(normalizedStep);
                        nf.close();
                        stepPathForOcct = QFileInfo(normFile).absoluteFilePath().toUtf8();
                    }
                }
            }

            Resource_Unicode::SetFormat(Resource_FormatType_UTF8);
            Interface_Static::SetCVal("read.step.codepage", "UTF8");
            DESTEP_Parameters readParams;
            readParams.ReadCodePage = Resource_FormatType_UTF8;
            readParams.ReadName     = true;
            readParams.ReadColor    = true;
            readParams.ReadLayer    = true;
            readParams.ReadProps    = true;
            STEPCAFControl_Reader cafReader;
            cafReader.SetNameMode(true);
            cafReader.SetColorMode(true);
            cafReader.SetMatMode(true);
            cafReader.SetPropsMode(true);
            cafReader.SetLayerMode(true);
            const IFSelect_ReturnStatus readStat = cafReader.ReadFile(stepPathForOcct.constData(), readParams);
            if ((readStat != IFSelect_RetDone && readStat != IFSelect_RetError) || !cafReader.Transfer(doc))
            {
                outError = QStringLiteral("读取 STEP XCAF 装配文档失败：%1").arg(filePath);
                return false;
            }
        }

        Handle(XCAFDoc_ShapeTool)    shapeTool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
        Handle(XCAFDoc_ColorTool)    colorTool = XCAFDoc_DocumentTool::ColorTool(doc->Main());
        Handle(XCAFDoc_MaterialTool) matTool   = XCAFDoc_DocumentTool::MaterialTool(doc->Main());
        TDF_LabelSequence freeShapes;
        shapeTool->GetFreeShapes(freeShapes);
        if (freeShapes.IsEmpty())
        {
            outError = QStringLiteral("CAD 文件未发现顶层装配或有效实体：%1").arg(filePath);
            return false;
        }

        clear();
        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t docRoot = addAssemblyNode(0, origFi.completeBaseName(), true, 0, ident);
        QHash<QString, uint32_t> labelToProtoId;
        QSet<uint32_t> protoHasExplicitCadColor;
        QSet<uint32_t> protoHasDistinctFaceColors;
        QSet<uint32_t> nodeHasExplicitCadColor;
        int importedSubAsmCount = 0;
        int explicitMatCount = 0;

        auto isWhiteDefaultSentinel = [](const QColor& c) -> bool {
            return c.isValid() && c.red() >= 252 && c.green() >= 252 && c.blue() >= 252;
        };
        auto sameQuantizedColor = [](const QColor& a, const QColor& b) -> bool {
            return a.isValid() && b.isValid()
                && std::abs(a.red()   - b.red())   <= 3
                && std::abs(a.green() - b.green()) <= 3
                && std::abs(a.blue()  - b.blue())  <= 3;
        };

        auto readLabelCadMaterial = [&](const TDF_Label& instLbl,
                                        const TDF_Label& protoLbl,
                                        const QString& instName,
                                        const QString& protoName) -> CadMaterialInfo
        {
            Handle(TCollection_HAsciiString) mName, mDesc, dName, dValType;
            Standard_Real rawDens = 0.0;
            bool gotXcafMat = false;
            if (!matTool.IsNull())
            {
                gotXcafMat = matTool->GetMaterial(instLbl, mName, mDesc, rawDens, dName, dValType)
                          || matTool->GetMaterial(protoLbl, mName, mDesc, rawDens, dName, dValType);
            }
            if (gotXcafMat)
            {
                const QString matStr = mName.IsNull() ? QString() : decodeStepStringLiteral(QByteArray(mName->ToCString()));
                const double rho = normalizeCadDensityToKgMm3(rawDens);
                CadMaterialInfo info = lookupEngineeringMaterialByName(matStr, rho);
                if (!mDesc.IsNull())
                    info.description = decodeStepStringLiteral(QByteArray(mDesc->ToCString()));
                info.fromCadExplicit = true;
                return info;
            }
            if (semanticExtras.partMaterialsByName.contains(instName))
                return semanticExtras.partMaterialsByName.value(instName);
            if (semanticExtras.partMaterialsByName.contains(protoName))
                return semanticExtras.partMaterialsByName.value(protoName);
            for (auto it = semanticExtras.partMaterialsByName.cbegin(); it != semanticExtras.partMaterialsByName.cend(); ++it)
            {
                if (!it.key().isEmpty() &&
                    (instName.contains(it.key(), Qt::CaseInsensitive) || protoName.contains(it.key(), Qt::CaseInsensitive)))
                    return it.value();
            }
            // 支持部件命名约定携带材料标签（如 连杆_7075铝合金 或 行星轮-20CrMnTi）
            for (const QString& candName : {instName, protoName})
            {
                const CadMaterialInfo guessed = lookupEngineeringMaterialByName(candName);
                if (guessed.name != QStringLiteral("结构钢") && guessed.name != candName)
                    return guessed;
            }
            return CadMaterialInfo{};
        };

        std::function<void(const TDF_Label&, uint32_t, const QMatrix4x4&)> visitLabel =
            [&](const TDF_Label& lbl, uint32_t parentNodeId, const QMatrix4x4& localTr)
        {
            TDF_Label refLbl = lbl;
            QMatrix4x4 combinedTr = localTr;
            if (XCAFDoc_ShapeTool::IsReference(lbl))
            {
                XCAFDoc_ShapeTool::GetReferredShape(lbl, refLbl);
                const TopLoc_Location loc = XCAFDoc_ShapeTool::GetLocation(lbl);
                combinedTr = combinedTr * trsfToQMatrix(loc.Transformation());
            }

            QString protoBaseName = readXcafLabelName(refLbl, QString());
            if (protoBaseName.endsWith(QStringLiteral("_Proto")) && protoBaseName.size() > 6)
                protoBaseName.chop(6);

            QString rawInstName = readXcafLabelName(lbl, QString());
            if (rawInstName.endsWith(QStringLiteral("_Proto")) && rawInstName.size() > 6)
                rawInstName.chop(6);

            // 过滤 STEP NEXT_ASSEMBLY_USAGE_OCCURRENCE 自动生成的纯数字序号或 NAUO* 占位标识，优先采用真实部件产品名
            auto isAutoStepOccurrenceId = [](const QString& s) -> bool {
                if (s.isEmpty())
                    return true;
                bool allDigits = true;
                for (QChar c : s)
                {
                    if (!c.isDigit()) { allDigits = false; break; }
                }
                if (allDigits)
                    return true;
                return s.startsWith(QStringLiteral("NAUO"), Qt::CaseInsensitive)
                    || s.startsWith(QStringLiteral("=>["), Qt::CaseInsensitive);
            };

            const QString instName = (!isAutoStepOccurrenceId(rawInstName))
                ? rawInstName
                : (protoBaseName.isEmpty() ? QStringLiteral("部件_%1").arg(m_nodes.size() + 1) : protoBaseName);

            if (XCAFDoc_ShapeTool::IsAssembly(refLbl))
            {
                const uint32_t subAsmId = addAssemblyNode(parentNodeId, instName, true, 0, combinedTr);
                ++importedSubAsmCount;
                TDF_LabelSequence comps;
                XCAFDoc_ShapeTool::GetComponents(refLbl, comps);
                for (Standard_Integer i = 1; i <= comps.Length(); ++i)
                {
                    QMatrix4x4 childIdent;
                    childIdent.setToIdentity();
                    visitLabel(comps.Value(i), subAsmId, childIdent);
                }
                return;
            }

            TopoDS_Shape partShape = XCAFDoc_ShapeTool::GetShape(refLbl);
            if (partShape.IsNull())
                return;

            // 吸收 refLbl 自带的局部位置并把原型归一化到无位移局部坐标系
            if (!partShape.Location().IsIdentity())
                combinedTr = combinedTr * trsfToQMatrix(partShape.Location().Transformation());

            const QString protoKey = xcafLabelEntryKey(refLbl);
            uint32_t protoId = labelToProtoId.value(protoKey, 0);
            Quantity_Color qc;
            bool hasInstColor = (!colorTool.IsNull())
                && (colorTool->GetColor(lbl, XCAFDoc_ColorSurf, qc)
                 || colorTool->GetColor(lbl, XCAFDoc_ColorGen, qc));
            QColor parsedInstCol;
            if (hasInstColor)
            {
                parsedInstCol = quantityToQColor(qc);
                if (isWhiteDefaultSentinel(parsedInstCol))
                    hasInstColor = false;
            }

            if (protoId == 0)
            {
                QColor defCol = partColorFromLoop(m_prototypes.size());
                bool hasProtoColor = false;
                Quantity_Color pqc;
                if (!colorTool.IsNull() && (colorTool->GetColor(refLbl, XCAFDoc_ColorSurf, pqc)
                                         || colorTool->GetColor(refLbl, XCAFDoc_ColorGen, pqc)))
                {
                    const QColor candProtoCol = quantityToQColor(pqc);
                    if (!isWhiteDefaultSentinel(candProtoCol))
                    {
                        defCol = candProtoCol;
                        hasProtoColor = true;
                    }
                }

                TopoDS_Shape cleanShape = partShape;
                cleanShape.Location(TopLoc_Location());
                TopTools_IndexedMapOfShape fmap;
                TopExp::MapShapes(cleanShape, TopAbs_FACE, fmap);
                std::vector<QColor> fColors(static_cast<std::size_t>(fmap.Extent()));
                std::vector<QColor> distinctFaceCols;
                if (!colorTool.IsNull())
                {
                    for (int fi = 1; fi <= fmap.Extent(); ++fi)
                    {
                        Quantity_Color fqc;
                        if (colorTool->GetColor(fmap(fi), XCAFDoc_ColorSurf, fqc)
                         || colorTool->GetColor(fmap(fi), XCAFDoc_ColorGen, fqc))
                        {
                            const QColor fc = quantityToQColor(fqc);
                            fColors[static_cast<std::size_t>(fi - 1)] = fc;
                            bool seen = false;
                            for (const QColor& ex : distinctFaceCols)
                            {
                                if (sameQuantizedColor(ex, fc))
                                {
                                    seen = true;
                                    break;
                                }
                            }
                            if (!seen)
                                distinctFaceCols.push_back(fc);
                        }
                    }
                }

                const bool multiFaceColored = (distinctFaceCols.size() >= 2);
                if (multiFaceColored)
                {
                    if (!hasProtoColor)
                    {
                        defCol = distinctFaceCols.front();
                        hasProtoColor = true;
                    }
                }
                else if (distinctFaceCols.size() == 1)
                {
                    const QColor& singleFaceCol = distinctFaceCols.front();
                    if (!isWhiteDefaultSentinel(singleFaceCol))
                    {
                        if (!hasProtoColor)
                        {
                            defCol = singleFaceCol;
                            hasProtoColor = true;
                        }
                        if (sameQuantizedColor(defCol, singleFaceCol))
                            fColors.clear();
                    }
                    else
                    {
                        fColors.clear();
                    }
                }
                else
                {
                    fColors.clear();
                }

                protoId = addPrototypeFromShape(protoBaseName.isEmpty() ? instName : protoBaseName, cleanShape, defCol, fColors);
                labelToProtoId.insert(protoKey, protoId);
                if (hasProtoColor || multiFaceColored)
                    protoHasExplicitCadColor.insert(protoId);
                if (multiFaceColored)
                    protoHasDistinctFaceColors.insert(protoId);
            }

            std::optional<QColor> instCol = hasInstColor ? std::optional<QColor>(parsedInstCol) : std::nullopt;
            const uint32_t newNodeId = addAssemblyNode(parentNodeId, instName, false, protoId, combinedTr, instCol, 0);
            if (hasInstColor)
                nodeHasExplicitCadColor.insert(newNodeId);
            if (AssemblyNode* nd = mutableNode(newNodeId))
            {
                nd->cadSourceId = protoBaseName.isEmpty() ? instName : protoBaseName;
                const CadMaterialInfo mat = readLabelCadMaterial(lbl, refLbl, instName, nd->cadSourceId);
                nd->material = mat;
                nd->densityKgPerMm3 = mat.densityKgPerMm3;
                if (mat.fromCadExplicit)
                    ++explicitMatCount;

                for (const QString& gName : semanticExtras.groundedPartNames)
                {
                    if (instName.compare(gName, Qt::CaseInsensitive) == 0 ||
                        nd->cadSourceId.compare(gName, Qt::CaseInsensitive) == 0 ||
                        instName.contains(gName, Qt::CaseInsensitive))
                    {
                        nd->cadGrounded = true;
                        break;
                    }
                }
            }
        };

        for (Standard_Integer i = 1; i <= freeShapes.Length(); ++i)
            visitLabel(freeShapes.Value(i), docRoot, ident);

        // 对齐原版 MxSim.Motion (PartColorLoop) 导入默认配色规则：
        // 1) 当 CAD 文件未写入显式颜色，或整套多零件装配被三维 CAD 导出器赋予同一种默认材质色
        //    （如 SolidWorks "medium steel" / 默认灰）且不含多色表面特征时，自动按部件顺序轮换赋 PartColorLoop 八色；
        // 2) 当单零件文件仅带低饱和度中性灰默认材质色时，同样采用 PartColorLoop 首色；
        // 3) 当 CAD 装配确实包含 >=2 种区分颜色或单件显式彩色涂装时，100% 保留原始显式颜色，仅对未着色零件补齐轮换色。
        {
            std::vector<uint32_t> importedLeafIds;
            importedLeafIds.reserve(m_nodes.size());
            std::vector<QColor> distinctExplicitCols;
            std::size_t explicitLeafCount = 0;
            const bool hasMultiFaceColors = !protoHasDistinctFaceColors.isEmpty();

            for (const auto& nd : m_nodes)
            {
                if (nd.isSubAssembly || nd.protoId == 0)
                    continue;
                importedLeafIds.push_back(nd.nodeId);
                const bool hasExplicit = nodeHasExplicitCadColor.contains(nd.nodeId)
                                      || protoHasExplicitCadColor.contains(nd.protoId);
                if (hasExplicit)
                {
                    ++explicitLeafCount;
                    const QColor eff = effectiveNodeColor(nd.nodeId);
                    bool seen = false;
                    for (const QColor& ex : distinctExplicitCols)
                    {
                        if (sameQuantizedColor(ex, eff))
                        {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen)
                        distinctExplicitCols.push_back(eff);
                }
            }

            const bool normalizeAllToPartColorLoop =
                !importedLeafIds.empty() && !hasMultiFaceColors && (
                    distinctExplicitCols.empty() ||
                    (importedLeafIds.size() >= 2 && distinctExplicitCols.size() == 1 && explicitLeafCount == importedLeafIds.size()) ||
                    (importedLeafIds.size() == 1 && distinctExplicitCols.size() == 1 && distinctExplicitCols.front().hsvSaturation() <= 38)
                );

            if (normalizeAllToPartColorLoop)
            {
                QSet<uint32_t> assignedProtos;
                for (std::size_t idx = 0; idx < importedLeafIds.size(); ++idx)
                {
                    AssemblyNode* nd = mutableNode(importedLeafIds[idx]);
                    if (!nd)
                        continue;
                    const QColor loopCol = partColorFromLoop(idx);
                    if (!assignedProtos.contains(nd->protoId))
                    {
                        assignedProtos.insert(nd->protoId);
                        applyUniformPrototypeColor(nd->protoId, loopCol);
                        nd->colorOverride = std::nullopt;
                    }
                    else
                    {
                        nd->colorOverride = loopCol;
                    }
                }
            }
            else
            {
                QSet<uint32_t> assignedUncoloredProtos;
                for (std::size_t idx = 0; idx < importedLeafIds.size(); ++idx)
                {
                    AssemblyNode* nd = mutableNode(importedLeafIds[idx]);
                    if (!nd)
                        continue;
                    const bool hasExplicit = nodeHasExplicitCadColor.contains(nd->nodeId)
                                          || protoHasExplicitCadColor.contains(nd->protoId);
                    if (hasExplicit)
                        continue;
                    const QColor loopCol = partColorFromLoop(idx);
                    if (!assignedUncoloredProtos.contains(nd->protoId))
                    {
                        assignedUncoloredProtos.insert(nd->protoId);
                        applyUniformPrototypeColor(nd->protoId, loopCol);
                        nd->colorOverride = std::nullopt;
                    }
                    else
                    {
                        nd->colorOverride = loopCol;
                    }
                }
            }
        }

        updateWorldTransformsAndExplosion();

        // 将 CAD 显式装配约束 / STEP AP242 运动副解析绑定到装配树节点 ID，并同步登记三维装配配合约束表
        auto resolvePartNameToNodeId = [&](const QString& targetName) -> uint32_t {
            if (targetName.trimmed().isEmpty())
                return 0;
            // 优先精确匹配叶子节点名或原始产品名
            for (const auto& n : m_nodes)
            {
                if (n.isSubAssembly || n.protoId == 0) continue;
                if (n.name.compare(targetName, Qt::CaseInsensitive) == 0 ||
                    n.cadSourceId.compare(targetName, Qt::CaseInsensitive) == 0)
                    return n.nodeId;
            }
            // 其次子串匹配（处理带实例序号后缀如 曲柄_1 vs 曲柄）
            for (const auto& n : m_nodes)
            {
                if (n.isSubAssembly || n.protoId == 0) continue;
                if (n.name.contains(targetName, Qt::CaseInsensitive) ||
                    targetName.contains(n.name, Qt::CaseInsensitive))
                    return n.nodeId;
            }
            return 0;
        };

        CadImportReport rep;
        rep.sourceFilePath = origFi.absoluteFilePath();
        rep.detectedCadSystem = detectedVendor;
        rep.importedSubAssemblyCount = importedSubAsmCount;
        rep.importedPartCount = totalLeafInstanceCount();
        rep.importedExplicitMaterialCount = explicitMatCount;

        for (const auto& n : m_nodes)
        {
            if (!n.isSubAssembly && n.cadGrounded)
            {
                rep.groundedNodeIds.push_back(n.nodeId);
                AssemblyMateConstraint fixMate;
                fixMate.mateId = m_nextMateId++;
                fixMate.name = QStringLiteral("固定机架_%1").arg(n.name);
                fixMate.kind = AssemblyMateKind::FixComponent;
                fixMate.movingNodeId = n.nodeId;
                fixMate.satisfied = true;
                m_assemblyMates.push_back(std::move(fixMate));
            }
        }

        const auto coaxCandidates = scanCoaxialJointCandidates(0.0f);
        for (const auto& rawJ : semanticExtras.explicitJoints)
        {
            const uint32_t nodeA = resolvePartNameToNodeId(rawJ.partA);
            const uint32_t nodeB = resolvePartNameToNodeId(rawJ.partB);
            if (nodeA == 0 || (nodeB == 0 && !rawJ.partB.isEmpty()))
                continue;
            if (nodeA == nodeB)
                continue;

            const QString candMotionType = rawJ.motionType.isEmpty() ? QStringLiteral("Revolute") : rawJ.motionType;
            bool isDupJoint = false;
            for (const auto& existingJ : rep.jointConstraints)
            {
                const bool samePair =
                    (existingJ.actionNodeId == nodeA && existingJ.baseNodeId == nodeB) ||
                    (existingJ.actionNodeId == nodeB && existingJ.baseNodeId == nodeA);
                if (samePair && existingJ.motionJointType == candMotionType)
                {
                    isDupJoint = true;
                    break;
                }
            }
            if (isDupJoint)
                continue;

            ImportedCadJointConstraint jc;
            jc.name = rawJ.name.trimmed().isEmpty()
                ? QStringLiteral("CAD约束_%1").arg(rep.jointConstraints.size() + 1)
                : rawJ.name.trimmed();
            jc.motionJointType = candMotionType;
            jc.actionNodeId = nodeA;
            jc.baseNodeId   = nodeB;
            jc.pitchOrRatio = rawJ.pitchOrRatio;
            jc.explicitFromCad = true;

            if (rawJ.hasPlacement)
            {
                jc.worldOrigin = rawJ.origin;
                jc.worldAxis   = rawJ.axis;
            }
            else
            {
                // 若 CAD 配合记录未显式给出世界轴心坐标，自动从两零件同轴孔轴面或包围盒交界中心精确提取
                bool matchedGeom = false;
                for (const auto& cc : coaxCandidates)
                {
                    if ((cc.nodeA == nodeA && cc.nodeB == nodeB) || (cc.nodeA == nodeB && cc.nodeB == nodeA))
                    {
                        jc.worldOrigin = cc.worldOrigin;
                        jc.worldAxis   = cc.worldAxis;
                        matchedGeom    = true;
                        break;
                    }
                }
                if (!matchedGeom)
                {
                    const MassProperties mpA = computeSubtreeRigidMassProperties(nodeA);
                    if (nodeB != 0)
                    {
                        const MassProperties mpB = computeSubtreeRigidMassProperties(nodeB);
                        jc.worldOrigin = (mpA.centroidMm + mpB.centroidMm) * 0.5f;
                    }
                    else
                    {
                        jc.worldOrigin = mpA.centroidMm;
                    }
                    jc.worldAxis = QVector3D(0.0f, 0.0f, 1.0f);
                }
            }

            rep.jointConstraints.push_back(jc);
            ++rep.importedExplicitConstraintCount;

            // 同步挂载到三维装配配合表
            AssemblyMateConstraint mate;
            mate.mateId = m_nextMateId++;
            mate.name   = jc.name;
            mate.movingNodeId    = nodeA;
            mate.referenceNodeId = nodeB;
            if (jc.motionJointType == QLatin1String("Revolute") || jc.motionJointType == QLatin1String("Cylindrical"))
                mate.kind = AssemblyMateKind::Concentric;
            else if (jc.motionJointType == QLatin1String("Planar"))
                mate.kind = AssemblyMateKind::TouchAlign;
            else if (jc.motionJointType == QLatin1String("Prismatic"))
                mate.kind = AssemblyMateKind::Parallel;
            else if (jc.motionJointType == QLatin1String("Fixed"))
                mate.kind = AssemblyMateKind::FixComponent;
            else
                mate.kind = AssemblyMateKind::Concentric;
            mate.satisfied = true;
            m_assemblyMates.push_back(std::move(mate));
        }

        rep.inferredConstraintCount = static_cast<int>(coaxCandidates.size());
        // 先按原始名称解析材料与约束，再替换导出器生成的名称。保留 cadSourceId 和真实产品名。
        const QRegularExpression placeholder(
            QStringLiteral(R"(^Open CASCADE STEP translator(?:\s+[\d.]+)*$)"),
            QRegularExpression::CaseInsensitiveOption);
        QSet<QString> usedNames;
        for (const auto& n : m_nodes)
            usedNames.insert(n.name);
        int partNumber = 0, groupNumber = 0;
        for (auto& n : m_nodes)
        {
            if (!placeholder.match(n.name.trimmed()).hasMatch()) continue;
            int& counter = n.isSubAssembly ? groupNumber : partNumber;
            do {
                QString suffix;
                for (int i = ++counter; i; i = (i - 1) / 26)
                    suffix.prepend(QChar('A' + (i - 1) % 26));
                n.name = (n.isSubAssembly ? QStringLiteral("子装配 ") : QStringLiteral("零件 ")) + suffix;
            } while (usedNames.contains(n.name));
            usedNames.insert(n.name);
        }
        registerAllNodeMaterialsInCatalog();
        m_lastCadImportReport = std::move(rep);
        return totalLeafInstanceCount() > 0;
    }

    uint32_t MxAssemblyDocument::appendCadPartToParent(uint32_t parentNodeId,
                                                       const QString& filePath,
                                                       const QString& preferredName,
                                                       int transparencyPct,
                                                       QString& outError)
    {
        const QFileInfo fi(filePath);
        if (!fi.exists())
        {
            outError = QStringLiteral("CAD 部件文件不存在：%1").arg(filePath);
            return 0;
        }
        if (m_rootNodeId == 0)
            resetToEmptyAssembly(QStringLiteral("导入装配总成"));

        const uint32_t targetParent = (parentNodeId != 0 && node(parentNodeId) && node(parentNodeId)->isSubAssembly)
            ? parentNodeId
            : m_rootNodeId;
        const QString ext = fi.suffix().toLower();
        const QByteArray localPath = fi.absoluteFilePath().toUtf8();
        const QString finalName = preferredName.trimmed().isEmpty() ? fi.completeBaseName() : preferredName.trimmed();

        TopoDS_Shape sh;
        if (ext == QLatin1String("brep") || ext == QLatin1String("brp"))
        {
            BRep_Builder builder;
            if (!BRepTools::Read(sh, localPath.constData(), builder) || sh.IsNull())
            {
                outError = QStringLiteral("读取 BREP 部件失败：%1").arg(filePath);
                return 0;
            }
        }
        else if (ext == QLatin1String("igs") || ext == QLatin1String("iges"))
        {
            IGESControl_Reader reader;
            if (reader.ReadFile(localPath.constData()) != IFSelect_RetDone)
            {
                outError = QStringLiteral("读取 IGES 部件失败：%1").arg(filePath);
                return 0;
            }
            reader.TransferRoots();
            sh = reader.OneShape();
        }
        else
        {
            Handle(TDocStd_Document) doc = new TDocStd_Document("MDTV-XCAF");
            Interface_Static::SetCVal("read.step.codepage", "UTF8");
            STEPCAFControl_Reader cafReader;
            cafReader.SetNameMode(true);
            cafReader.SetColorMode(true);
            if (cafReader.ReadFile(localPath.constData()) != IFSelect_RetDone || !cafReader.Transfer(doc))
            {
                outError = QStringLiteral("读取 STEP 部件失败：%1").arg(filePath);
                return 0;
            }
            Handle(XCAFDoc_ShapeTool) shapeTool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
            TDF_LabelSequence freeShapes;
            shapeTool->GetFreeShapes(freeShapes);
            if (freeShapes.Length() == 1)
                sh = XCAFDoc_ShapeTool::GetShape(freeShapes.Value(1));
            else if (freeShapes.Length() > 1)
            {
                TopoDS_Compound comp;
                BRep_Builder b;
                b.MakeCompound(comp);
                for (Standard_Integer i = 1; i <= freeShapes.Length(); ++i)
                {
                    TopoDS_Shape sub = XCAFDoc_ShapeTool::GetShape(freeShapes.Value(i));
                    if (!sub.IsNull())
                        b.Add(comp, sub);
                }
                sh = comp;
            }
        }

        if (sh.IsNull())
        {
            outError = QStringLiteral("部件不含有效三维拓扑：%1").arg(filePath);
            return 0;
        }

        QMatrix4x4 localTr;
        localTr.setToIdentity();
        if (!sh.Location().IsIdentity())
        {
            localTr = trsfToQMatrix(sh.Location().Transformation());
            sh.Location(TopLoc_Location());
        }

        const QColor col = partColorFromLoop(static_cast<std::size_t>(totalLeafInstanceCount()));
        const uint32_t pid = addPrototypeFromShape(finalName, sh, col);
        const uint32_t nid = addAssemblyNode(targetParent, finalName, false, pid, localTr, std::nullopt, transparencyPct);
        updateWorldTransformsAndExplosion();
        ++m_revision;
        return nid;
    }

    bool MxAssemblyDocument::exportStepFile(const QString& filePath, uint32_t rootNodeId, QString& outError) const
    {
        const uint32_t targetId = (rootNodeId == 0) ? m_rootNodeId : rootNodeId;
        const AssemblyNode* targetNode = node(targetId);
        if (targetId == 0 || !targetNode)
        {
            outError = QStringLiteral("当前装配文档为空。");
            return false;
        }

        // 构建标准 XCAF 装配文档：完整保留多级子装配树、享元原型共享引用与表面颜色
        Handle(TDocStd_Document) xcafDoc = new TDocStd_Document("MDTV-XCAF");
        Handle(XCAFDoc_ShapeTool) shapeTool = XCAFDoc_DocumentTool::ShapeTool(xcafDoc->Main());
        Handle(XCAFDoc_ColorTool) colorTool = XCAFDoc_DocumentTool::ColorTool(xcafDoc->Main());
        XCAFDoc_ShapeTool::SetAutoNaming(false);

        auto setLabelUtf16Name = [](const TDF_Label& lbl, const QString& name) {
            if (name.isEmpty())
                return;
            bool hasNonAscii = false;
            for (QChar ch : name)
            {
                if (ch.unicode() >= 0x80)
                {
                    hasNonAscii = true;
                    break;
                }
            }
            if (!hasNonAscii)
            {
                const TCollection_ExtendedString ext(reinterpret_cast<const Standard_ExtString>(name.utf16()));
                TDataStd_Name::Set(lbl, ext);
                return;
            }
            // 使用纯 7-bit [A-Z0-9_] 令牌承载 UTF-16BE 码元，规避 OCCT TCollection_AsciiString(ext,'?') 丢字并在写盘后还原为 ISO-10303-21 \X2\...\X0\ 转义
            QByteArray asciiToken("MXUHEX_");
            asciiToken.reserve(16 + name.size() * 4);
            for (int i = 0; i < name.size(); ++i)
                asciiToken.append(QByteArray::number(name[i].unicode(), 16).rightJustified(4, '0').toUpper());
            asciiToken.append("_END");
            const TCollection_ExtendedString ext(asciiToken.constData());
            TDataStd_Name::Set(lbl, ext);
        };
        auto qColorToQuantity = [](const QColor& c) {
            return Quantity_Color(c.redF(), c.greenF(), c.blueF(), Quantity_TOC_sRGB);
        };

        QHash<uint32_t, TDF_Label> protoLabels;
        int exportedLeafCount = 0;

        auto getOrCreateProtoLabel = [&](uint32_t protoId) -> TDF_Label {
            auto it = protoLabels.find(protoId);
            if (it != protoLabels.end())
                return it.value();
            const PartPrototype* p = prototype(protoId);
            if (!p || p->shape.IsNull())
                return TDF_Label();
            TDF_Label pLbl = shapeTool->AddShape(p->shape, false);
            QString cleanProtoName = p->name;
            if (cleanProtoName.endsWith(QStringLiteral("_Proto")) && cleanProtoName.size() > 6)
                cleanProtoName.chop(6);
            setLabelUtf16Name(pLbl, cleanProtoName);
            if (!colorTool.IsNull())
                colorTool->SetColor(pLbl, qColorToQuantity(p->defaultColor), XCAFDoc_ColorSurf);
            protoLabels.insert(protoId, pLbl);
            return pLbl;
        };

        std::function<TDF_Label(uint32_t)> buildXcafSubtree = [&](uint32_t nid) -> TDF_Label {
            const AssemblyNode* n = node(nid);
            if (!n)
                return TDF_Label();

            if (!n->isSubAssembly)
            {
                ++exportedLeafCount;
                return getOrCreateProtoLabel(n->protoId);
            }

            TDF_Label asmLbl = shapeTool->NewShape();
            setLabelUtf16Name(asmLbl, n->name);
            for (uint32_t cid : n->childIds)
            {
                const AssemblyNode* child = node(cid);
                if (!child)
                    continue;
                TDF_Label childDefLbl = buildXcafSubtree(cid);
                if (childDefLbl.IsNull())
                    continue;
                const TopLoc_Location childLoc(qMatrixToTrsf(child->localTransform));
                TDF_Label compLbl = shapeTool->AddComponent(asmLbl, childDefLbl, childLoc);
                setLabelUtf16Name(compLbl, child->name);
                if (!child->isSubAssembly && child->colorOverride.has_value() && !colorTool.IsNull())
                    colorTool->SetColor(compLbl, qColorToQuantity(*child->colorOverride), XCAFDoc_ColorSurf);
            }
            return asmLbl;
        };

        if (!targetNode->isSubAssembly)
        {
            // 导出单个叶子零件节点：包一层顶层组件以保留该实例的空间位姿与名称
            TDF_Label rootAsm = shapeTool->NewShape();
            setLabelUtf16Name(rootAsm, targetNode->name + QStringLiteral("_Export"));
            TDF_Label pLbl = getOrCreateProtoLabel(targetNode->protoId);
            if (!pLbl.IsNull())
            {
                TDF_Label compLbl = shapeTool->AddComponent(rootAsm, pLbl, TopLoc_Location(qMatrixToTrsf(targetNode->worldTransform)));
                setLabelUtf16Name(compLbl, targetNode->name);
                ++exportedLeafCount;
            }
        }
        else
        {
            buildXcafSubtree(targetId);
        }

        if (exportedLeafCount == 0)
        {
            outError = QStringLiteral("选定节点下无可导出的实体零件。");
            return false;
        }

        shapeTool->UpdateAssemblies();

        Resource_Unicode::SetFormat(Resource_FormatType_UTF8);
        Interface_Static::SetCVal("read.step.codepage", "UTF8");
        Interface_Static::SetCVal("write.step.schema", "AP242DIS");
        DESTEP_Parameters writeParams;
        writeParams.WriteSchema    = DESTEP_Parameters::WriteMode_StepSchema_AP242DIS;
        writeParams.WriteName      = true;
        writeParams.WriteColor     = true;
        writeParams.WriteLayer     = true;
        writeParams.WriteProps     = true;
        writeParams.WriteModelType = STEPControl_AsIs;

        STEPCAFControl_Writer cafWriter;
        cafWriter.SetNameMode(true);
        cafWriter.SetColorMode(true);
        if (!cafWriter.Transfer(xcafDoc, writeParams, STEPControl_AsIs))
        {
            outError = QStringLiteral("转换 STEP XCAF 装配文档失败。");
            return false;
        }
        const QByteArray localPath = QFileInfo(filePath).absoluteFilePath().toUtf8();
        if (cafWriter.Write(localPath.constData()) != IFSelect_RetDone)
        {
            outError = QStringLiteral("写出 STEP 文件失败：%1").arg(filePath);
            return false;
        }
        // 将写出 STEP 中的 MXUHEX_ 令牌与非 ASCII UTF-8 字符串统一标准化为 ISO-10303-21 \X2\<UTF16BE>\X0\ 纯 ASCII 转义
        {
            QFile rf(filePath);
            if (rf.open(QIODevice::ReadOnly))
            {
                QByteArray rawOut = rf.readAll();
                rf.close();
                bool modified = false;
                int searchPos = 0;
                while (true)
                {
                    // 处理 72 列折行可能打断 MXUHEX_..._END 的情形：直接在单引号字符串内匹配 MXUHEX_
                    const int idx = rawOut.indexOf("MXUHEX_", searchPos);
                    if (idx < 0)
                        break;
                    const int endIdx = rawOut.indexOf("_END", idx + 7);
                    if (endIdx < 0)
                        break;
                    QByteArray hexBody = rawOut.mid(idx + 7, endIdx - (idx + 7));
                    hexBody.replace("\r", "");
                    hexBody.replace("\n", "");
                    hexBody = hexBody.trimmed();
                    const QByteArray isoEsc = QByteArray("\\X2\\") + hexBody + QByteArray("\\X0\\");
                    rawOut.replace(idx, (endIdx + 4) - idx, isoEsc);
                    searchPos = idx + isoEsc.size();
                    modified = true;
                }
                QByteArray isoX2Out;
                if (normalizeStepNonAsciiToIsoX2(rawOut, isoX2Out))
                {
                    rawOut = std::move(isoX2Out);
                    modified = true;
                }
                if (modified)
                {
                    QFile wf(filePath);
                    if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    {
                        wf.write(rawOut);
                        wf.close();
                    }
                }
            }
        }
        return true;
    }

    uint32_t MxAssemblyDocument::createSubAssembly(uint32_t parentNodeId, const QString& name)
    {
        const uint32_t pid = (parentNodeId == 0) ? m_rootNodeId : parentNodeId;
        AssemblyNode* parent = mutableNode(pid);
        if (!parent || !parent->isSubAssembly)
            return 0;
        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t id = addAssemblyNode(pid, name, true, 0, ident);
        updateWorldTransformsAndExplosion();
        return id;
    }

    bool MxAssemblyDocument::reparentNode(uint32_t nodeId, uint32_t newParentNodeId)
    {
        if (nodeId == 0 || nodeId == m_rootNodeId || nodeId == newParentNodeId)
            return false;
        AssemblyNode* target = mutableNode(nodeId);
        AssemblyNode* newParent = mutableNode(newParentNodeId);
        if (!target || !newParent || !newParent->isSubAssembly)
            return false;

        // 防止将祖先节点拖入自己的子孙节点形成环
        uint32_t chk = newParentNodeId;
        while (chk != 0)
        {
            if (chk == nodeId)
                return false;
            const AssemblyNode* cn = node(chk);
            chk = cn ? cn->parentNodeId : 0;
        }

        // 保持重编组后零件在全局世界空间中的绝对位姿不变
        const QMatrix4x4 oldWorld = target->worldTransform;
        if (AssemblyNode* oldParent = mutableNode(target->parentNodeId))
        {
            auto& vec = oldParent->childIds;
            vec.erase(std::remove(vec.begin(), vec.end(), nodeId), vec.end());
        }
        target->parentNodeId = newParentNodeId;
        target->localTransform = newParent->worldTransform.inverted() * oldWorld;
        newParent->childIds.push_back(nodeId);
        updateWorldTransformsAndExplosion();
        return true;
    }

    void MxAssemblyDocument::isolateSubtree(uint32_t targetNodeId)
    {
        for (auto& n : m_nodes)
            n.visible = false;

        // 打开目标节点全部祖先与全部子孙可见性
        uint32_t anc = targetNodeId;
        while (anc != 0)
        {
            if (AssemblyNode* an = mutableNode(anc))
            {
                an->visible = true;
                anc = an->parentNodeId;
            }
            else
                break;
        }

        std::function<void(uint32_t)> showDesc = [&](uint32_t nid)
        {
            if (AssemblyNode* n = mutableNode(nid))
            {
                n->visible = true;
                for (uint32_t cid : n->childIds)
                    showDesc(cid);
            }
        };
        showDesc(targetNodeId);
        ++m_revision;
    }

    void MxAssemblyDocument::showAllNodes()
    {
        for (auto& n : m_nodes)
            n.visible = true;
        ++m_revision;
    }

    MassProperties MxAssemblyDocument::computeSubtreeRigidMassProperties(uint32_t nodeId, float explosionFactor) const
    {
        struct LeafTerm
        {
            double mass = 0.0;
            double vol  = 0.0;
            QVector3D worldCom;
            std::array<double, 9> worldRotInertia{};
        };
        std::vector<LeafTerm> terms;

        std::function<void(uint32_t)> collect = [&](uint32_t nid)
        {
            const AssemblyNode* n = node(nid);
            if (!n)
                return;
            if (!n->isSubAssembly)
            {
                if (const PartPrototype* p = prototype(n->protoId))
                {
                    const QMatrix4x4 W = effectiveWorldMatrix(nid, explosionFactor);
                    LeafTerm t;
                    t.vol  = p->unitDensityMass.volumeMm3;
                    t.mass = t.vol * n->densityKgPerMm3;
                    t.worldCom = W.map(p->unitDensityMass.centroidMm);

                    // 局部惯量张量旋转变换: I_rot = R * (rho * I_unit) * R^T
                    double R[3][3];
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c)
                            R[r][c] = W(r, c);

                    double Iloc[3][3];
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c)
                            Iloc[r][c] = p->unitDensityMass.inertiaAtCentroid[r * 3 + c] * n->densityKgPerMm3;

                    for (int i = 0; i < 3; ++i)
                    {
                        for (int j = 0; j < 3; ++j)
                        {
                            double sum = 0.0;
                            for (int a = 0; a < 3; ++a)
                                for (int b = 0; b < 3; ++b)
                                    sum += R[i][a] * Iloc[a][b] * R[j][b];
                            t.worldRotInertia[i * 3 + j] = sum;
                        }
                    }
                    terms.push_back(t);
                }
            }
            for (uint32_t cid : n->childIds)
                collect(cid);
        };
        collect(nodeId == 0 ? m_rootNodeId : nodeId);

        MassProperties total;
        if (terms.empty())
            return total;

        double sumM = 0.0;
        double sumV = 0.0;
        double wx = 0.0, wy = 0.0, wz = 0.0;
        for (const auto& t : terms)
        {
            sumV += t.vol;
            sumM += t.mass;
            wx += t.mass * t.worldCom.x();
            wy += t.mass * t.worldCom.y();
            wz += t.mass * t.worldCom.z();
        }
        total.volumeMm3 = sumV;
        total.massKg    = sumM;
        if (sumM <= 1e-18)
            return total;

        total.centroidMm = QVector3D(float(wx / sumM), float(wy / sumM), float(wz / sumM));

        // 平行轴定理合成绕总质心的全局 3x3 惯量张量
        for (const auto& t : terms)
        {
            const double dx = t.worldCom.x() - total.centroidMm.x();
            const double dy = t.worldCom.y() - total.centroidMm.y();
            const double dz = t.worldCom.z() - total.centroidMm.z();
            const double d2 = dx * dx + dy * dy + dz * dz;
            const double d[3] = {dx, dy, dz};

            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                {
                    const double kron = (i == j) ? d2 : 0.0;
                    total.inertiaAtCentroid[i * 3 + j] += t.worldRotInertia[i * 3 + j] + t.mass * (kron - d[i] * d[j]);
                }
            }
        }
        return total;
    }

    SmartPickHit MxAssemblyDocument::enrichGpuPickHit(uint32_t instanceNodeId,
                                                      TopoKind kind,
                                                      uint32_t subIndex,
                                                      const QVector3D& rayOrigin,
                                                      const QVector3D& rayDir,
                                                      float explosionFactor) const
    {
        SmartPickHit hit;
        const AssemblyNode* n = node(instanceNodeId);
        if (!n || n->isSubAssembly)
            return hit;
        const PartPrototype* p = prototype(n->protoId);
        if (!p)
            return hit;

        hit.instanceNodeId = instanceNodeId;
        hit.protoId        = n->protoId;
        hit.topoKind       = kind;
        hit.subShapeIndex  = subIndex;

        const QMatrix4x4 W = effectiveWorldMatrix(instanceNodeId, explosionFactor);
        hit.worldHitPoint  = W.map(p->localBounds.center());

        // 精确求取当前面/边的世界坐标交点与解析语义特征点磁吸
        const QMatrix4x4 invW = W.inverted();
        const QVector3D locOrig = invW.map(rayOrigin);
        QVector3D locDir = invW.mapVector(rayDir);
        if (locDir.lengthSquared() > 1e-12f)
            locDir.normalize();

        if (kind == TopoKind::Vertex && subIndex > 0 && subIndex < p->topoVertexPoints.size())
        {
            const QVector3D worldPt = W.map(p->topoVertexPoints[subIndex]);
            hit.worldHitPoint = worldPt;
            hit.rayDistance   = (worldPt - rayOrigin).length();
        }
        else if (kind == TopoKind::Edge && subIndex > 0 && subIndex < p->edgeSegCount.size() && p->edgeSegCount[subIndex] > 0)
        {
            const uint32_t segStart = p->edgeSegOffset[subIndex];
            const uint32_t segEnd   = segStart + p->edgeSegCount[subIndex];
            float bestDist2 = 1e30f;
            QVector3D bestLocPt = p->localBounds.center();
            for (uint32_t si = segStart; si < segEnd; ++si)
            {
                const auto& ev0 = p->edgeVertices[p->edgeIndices[si * 2 + 0]];
                const auto& ev1 = p->edgeVertices[p->edgeIndices[si * 2 + 1]];
                const QVector3D a(ev0.px, ev0.py, ev0.pz);
                const QVector3D b(ev1.px, ev1.py, ev1.pz);
                const QVector3D m = (a + b) * 0.5f;
                const float projT = std::max(0.0f, QVector3D::dotProduct(m - locOrig, locDir));
                const float d2 = (m - (locOrig + locDir * projT)).lengthSquared();
                if (d2 < bestDist2)
                {
                    bestDist2 = d2;
                    bestLocPt = m;
                }
            }
            const QVector3D worldPt = W.map(bestLocPt);
            hit.worldHitPoint = worldPt;
            hit.rayDistance   = (worldPt - rayOrigin).length();
        }
        else
        {
            std::size_t triBegin = 0;
            std::size_t triEnd   = p->triFaceIds.size();
            if (kind == TopoKind::Face && subIndex > 0 && subIndex < p->faceTriCount.size())
            {
                triBegin = p->faceTriOffset[subIndex];
                triEnd   = triBegin + p->faceTriCount[subIndex];
            }
            float bestT = 1e30f;
            for (std::size_t ti = triBegin; ti < triEnd; ++ti)
            {
                const auto& v0 = p->triVertices[p->triIndices[ti * 3 + 0]];
                const auto& v1 = p->triVertices[p->triIndices[ti * 3 + 1]];
                const auto& v2 = p->triVertices[p->triIndices[ti * 3 + 2]];
                float t = 0.0f;
                if (intersectRayTriangle(locOrig, locDir,
                                         QVector3D(v0.px, v0.py, v0.pz),
                                         QVector3D(v1.px, v1.py, v1.pz),
                                         QVector3D(v2.px, v2.py, v2.pz), t) && t < bestT)
                {
                    bestT = t;
                }
            }
            if (bestT < 1e29f)
            {
                const QVector3D worldPt = W.map(locOrig + locDir * bestT);
                hit.worldHitPoint = worldPt;
                hit.rayDistance   = (worldPt - rayOrigin).length();
            }
        }

        AnalyticFeatureMeta localMeta;
        if (kind == TopoKind::Face && subIndex < p->faceMeta.size())
            localMeta = p->faceMeta[subIndex];
        else if (kind == TopoKind::Edge && subIndex < p->edgeMeta.size())
            localMeta = p->edgeMeta[subIndex];

        if (localMeta.kind != AnalyticFeatureMeta::FeatureKind::Other)
        {
            hit.hasAnalyticInference = true;
            hit.worldFeature = transformFeatureToWorld(localMeta, W);
            // 自动在圆柱孔/轴的“上端圆心、轴中点、下端圆心”中选择距光标落点最近的特征磁吸点
            const QVector3D candidates[3] = {
                hit.worldFeature.origin,
                hit.worldFeature.axisEndA,
                hit.worldFeature.axisEndB
            };
            hit.snappedWorldCenter = candidates[0];
            if (hit.worldFeature.kind == AnalyticFeatureMeta::FeatureKind::Cylinder)
            {
                float bestDist = (candidates[0] - hit.worldHitPoint).lengthSquared();
                for (int i = 1; i < 3; ++i)
                {
                    const float d = (candidates[i] - hit.worldHitPoint).lengthSquared();
                    if (d < bestDist)
                    {
                        bestDist = d;
                        hit.snappedWorldCenter = candidates[i];
                    }
                }
            }
        }
        else
        {
            hit.snappedWorldCenter = hit.worldHitPoint;
        }
        return hit;
    }

    std::vector<SmartPickHit> MxAssemblyDocument::raycastDepthLayers(const QVector3D& rayOrigin,
                                                                     const QVector3D& rayDir,
                                                                     float explosionFactor) const
    {
        std::vector<SmartPickHit> layers;
        const QVector3D normDir = rayDir.normalized();

        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p)
                continue;

            const QMatrix4x4 W = effectiveWorldMatrix(n.nodeId, explosionFactor);
            const QMatrix4x4 invW = W.inverted();
            const QVector3D locOrig = invW.map(rayOrigin);
            QVector3D locDir = invW.mapVector(normDir);
            if (locDir.lengthSquared() <= 1e-12f)
                continue;
            locDir.normalize();

            if (!intersectRayAabb(locOrig, locDir, p->localBounds))
                continue;

            for (std::size_t ti = 0; ti < p->triFaceIds.size(); ++ti)
            {
                const auto& v0 = p->triVertices[p->triIndices[ti * 3 + 0]];
                const auto& v1 = p->triVertices[p->triIndices[ti * 3 + 1]];
                const auto& v2 = p->triVertices[p->triIndices[ti * 3 + 2]];
                float tLoc = 0.0f;
                if (!intersectRayTriangle(locOrig, locDir,
                                          QVector3D(v0.px, v0.py, v0.pz),
                                          QVector3D(v1.px, v1.py, v1.pz),
                                          QVector3D(v2.px, v2.py, v2.pz), tLoc))
                {
                    continue;
                }

                const uint32_t fid = p->triFaceIds[ti];
                const QVector3D worldPt = W.map(locOrig + locDir * tLoc);
                const float worldDist = (worldPt - rayOrigin).length();

                // 同一实例同一拓扑面去重合并（保留更近穿透点）
                bool merged = false;
                for (auto& existing : layers)
                {
                    if (existing.instanceNodeId == n.nodeId
                        && existing.topoKind == TopoKind::Face
                        && existing.subShapeIndex == fid)
                    {
                        if (worldDist < existing.rayDistance)
                        {
                            existing.worldHitPoint = worldPt;
                            existing.rayDistance   = worldDist;
                        }
                        merged = true;
                        break;
                    }
                }
                if (!merged)
                {
                    SmartPickHit h = enrichGpuPickHit(n.nodeId, TopoKind::Face, fid, rayOrigin, normDir, explosionFactor);
                    h.worldHitPoint = worldPt;
                    h.rayDistance   = worldDist;
                    layers.push_back(std::move(h));
                }
            }
        }

        std::sort(layers.begin(), layers.end(), [](const SmartPickHit& a, const SmartPickHit& b) {
            return a.rayDistance < b.rayDistance;
        });
        return layers;
    }

    std::vector<SmartPickHit> MxAssemblyDocument::findCoplanarSameDiameterHoles(const SmartPickHit& seedHole,
                                                                                float explosionFactor) const
    {
        std::vector<SmartPickHit> matches;
        if (!seedHole.isValid() || !seedHole.hasAnalyticInference)
            return matches;
        if (seedHole.worldFeature.kind != AnalyticFeatureMeta::FeatureKind::Cylinder || !seedHole.worldFeature.isInternalHole)
            return matches;

        const QVector3D seedAxis = seedHole.worldFeature.axis.normalized();
        const double seedR = seedHole.worldFeature.radius;
        const QVector3D seedOrigin = seedHole.worldFeature.origin;

        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p)
                continue;
            const QMatrix4x4 W = effectiveWorldMatrix(n.nodeId, explosionFactor);
            for (uint32_t fi = 1; fi < p->faceMeta.size(); ++fi)
            {
                const AnalyticFeatureMeta& fm = p->faceMeta[fi];
                if (fm.kind != AnalyticFeatureMeta::FeatureKind::Cylinder || !fm.isInternalHole)
                    continue;
                const AnalyticFeatureMeta wm = transformFeatureToWorld(fm, W);
                if (std::abs(wm.radius - seedR) > 0.05)
                    continue;
                if (std::abs(QVector3D::dotProduct(wm.axis.normalized(), seedAxis)) < 0.995f)
                    continue;
                // 孔中心处于同一垂直于孔轴的安装基准平面高度容差内
                const float axialOffset = std::abs(QVector3D::dotProduct(wm.origin - seedOrigin, seedAxis));
                if (axialOffset > 2.5f)
                    continue;

                SmartPickHit h;
                h.instanceNodeId = n.nodeId;
                h.protoId = n.protoId;
                h.topoKind = TopoKind::Face;
                h.subShapeIndex = fi;
                h.worldHitPoint = wm.origin;
                h.hasAnalyticInference = true;
                h.worldFeature = wm;
                h.snappedWorldCenter = wm.origin;
                matches.push_back(std::move(h));
            }
        }
        return matches;
    }

    std::vector<InferredJointCandidate> MxAssemblyDocument::scanCoaxialJointCandidates(float explosionFactor) const
    {
        struct CylEntry
        {
            uint32_t nodeId;
            QString partName;
            AnalyticFeatureMeta wm;
        };
        std::vector<CylEntry> holes;
        std::vector<CylEntry> shafts;

        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p)
                continue;
            const QMatrix4x4 W = effectiveWorldMatrix(n.nodeId, explosionFactor);
            for (uint32_t fi = 1; fi < p->faceMeta.size(); ++fi)
            {
                const auto& fm = p->faceMeta[fi];
                if (fm.kind != AnalyticFeatureMeta::FeatureKind::Cylinder)
                    continue;
                const AnalyticFeatureMeta wm = transformFeatureToWorld(fm, W);
                if (wm.isInternalHole)
                    holes.push_back({n.nodeId, n.name, wm});
                else
                    shafts.push_back({n.nodeId, n.name, wm});
            }
        }

        std::vector<InferredJointCandidate> results;
        for (const auto& hole : holes)
        {
            for (const auto& shaft : shafts)
            {
                if (hole.nodeId == shaft.nodeId)
                    continue;
                // 轴孔半径配合间隙 <= 0.6 mm
                if (std::abs(hole.wm.radius - shaft.wm.radius) > 0.6)
                    continue;
                const QVector3D ax = hole.wm.axis.normalized();
                if (std::abs(QVector3D::dotProduct(ax, shaft.wm.axis.normalized())) < 0.995f)
                    continue;
                // 同轴度检查：两中心连线垂直于轴线分量 < 0.25 mm
                const QVector3D diff = shaft.wm.origin - hole.wm.origin;
                const QVector3D perp = diff - ax * QVector3D::dotProduct(diff, ax);
                if (perp.length() > 0.25f)
                    continue;
                // 轴向高度有实际重叠区域
                const float axialDist = std::abs(QVector3D::dotProduct(diff, ax));
                if (axialDist > float(hole.wm.spanLength + shaft.wm.spanLength) * 0.65f)
                    continue;

                // 防止同一对零件重复推荐多条同轴记录
                bool dup = false;
                for (const auto& ex : results)
                {
                    if ((ex.nodeA == hole.nodeId && ex.nodeB == shaft.nodeId)
                     || (ex.nodeA == shaft.nodeId && ex.nodeB == hole.nodeId))
                    {
                        dup = true;
                        break;
                    }
                }
                if (!dup)
                {
                    InferredJointCandidate cand;
                    cand.suggestedType = QStringLiteral("旋转副");
                    cand.nodeA = hole.nodeId;
                    cand.nodeB = shaft.nodeId;
                    cand.partNameA = hole.partName;
                    cand.partNameB = shaft.partName;
                    cand.worldOrigin = hole.wm.origin;
                    cand.worldAxis   = ax;
                    cand.diameterMm  = hole.wm.radius * 2.0;
                    results.push_back(std::move(cand));
                }
            }
        }
        return results;
    }

    std::vector<uint32_t> MxAssemblyDocument::collectSubtreeNodeIds(uint32_t rootId) const
    {
        std::vector<uint32_t> collected;
        if (rootId == 0 || !node(rootId))
            return collected;
        std::function<void(uint32_t)> dfs = [&](uint32_t cur) {
            const AssemblyNode* n = node(cur);
            if (!n)
                return;
            if (std::find(collected.begin(), collected.end(), cur) != collected.end())
                return;
            collected.push_back(cur);
            for (uint32_t cid : n->childIds)
                dfs(cid);
        };
        dfs(rootId);
        return collected;
    }

    bool MxAssemblyDocument::removeNodesAndSubtrees(const std::vector<uint32_t>& targetNodeIds,
                                                    std::vector<uint32_t>* outRemovedNodeIds,
                                                    std::vector<uint32_t>* outOrphanedProtoIds)
    {
        if (outRemovedNodeIds)
            outRemovedNodeIds->clear();
        if (outOrphanedProtoIds)
            outOrphanedProtoIds->clear();

        std::vector<uint32_t> toRemove;
        for (uint32_t tid : targetNodeIds)
        {
            for (uint32_t sid : collectSubtreeNodeIds(tid))
            {
                if (std::find(toRemove.begin(), toRemove.end(), sid) == toRemove.end())
                    toRemove.push_back(sid);
            }
        }
        if (toRemove.empty())
            return false;

        auto isRemoved = [&](uint32_t id) {
            return std::find(toRemove.begin(), toRemove.end(), id) != toRemove.end();
        };

        if (m_rootNodeId != 0 && isRemoved(m_rootNodeId))
        {
            const QString prevRootName = node(m_rootNodeId) ? node(m_rootNodeId)->name : QStringLiteral("新建装配总成");
            if (outRemovedNodeIds)
            {
                for (const auto& nd : m_nodes)
                    outRemovedNodeIds->push_back(nd.nodeId);
            }
            if (outOrphanedProtoIds)
            {
                for (const auto& pr : m_prototypes)
                    outOrphanedProtoIds->push_back(pr.protoId);
            }
            resetToEmptyAssembly(prevRootName);
            return true;
        }

        if (outRemovedNodeIds)
            *outRemovedNodeIds = toRemove;

        for (auto& nd : m_nodes)
        {
            nd.childIds.erase(
                std::remove_if(nd.childIds.begin(), nd.childIds.end(), isRemoved),
                nd.childIds.end());
        }

        m_nodes.erase(
            std::remove_if(m_nodes.begin(), m_nodes.end(),
                           [&](const AssemblyNode& nd) { return isRemoved(nd.nodeId); }),
            m_nodes.end());

        for (uint32_t rid : toRemove)
            m_featureTimelines.erase(rid);

        m_assemblyMates.erase(
            std::remove_if(m_assemblyMates.begin(), m_assemblyMates.end(),
                           [&](const AssemblyMateConstraint& mate) {
                               return isRemoved(mate.movingNodeId) ||
                                      isRemoved(mate.referenceNodeId) ||
                                      isRemoved(mate.thirdNodeId());
                           }),
            m_assemblyMates.end());

        std::vector<uint32_t> referencedProtos;
        for (const auto& nd : m_nodes)
        {
            if (nd.protoId != 0 &&
                std::find(referencedProtos.begin(), referencedProtos.end(), nd.protoId) == referencedProtos.end())
            {
                referencedProtos.push_back(nd.protoId);
            }
        }
        for (const auto& kv : m_featureTimelines)
        {
            if (kv.second.baseProtoId != 0)
                referencedProtos.push_back(kv.second.baseProtoId);
            for (const auto& rec : kv.second.features)
            {
                if (rec.resultProtoId != 0)
                    referencedProtos.push_back(rec.resultProtoId);
            }
        }

        std::vector<uint32_t> orphanedProtos;
        m_prototypes.erase(
            std::remove_if(m_prototypes.begin(), m_prototypes.end(),
                           [&](const PartPrototype& pr) {
                               const bool alive = std::find(referencedProtos.begin(), referencedProtos.end(), pr.protoId)
                                                  != referencedProtos.end();
                               if (!alive)
                                   orphanedProtos.push_back(pr.protoId);
                               return !alive;
                           }),
            m_prototypes.end());

        if (outOrphanedProtoIds)
            *outOrphanedProtoIds = std::move(orphanedProtos);

        updateWorldTransformsAndExplosion();
        ++m_revision;
        return true;
    }
} // namespace MxGeo
