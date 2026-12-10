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
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <IGESControl_Reader.hxx>
#include <Poly_Polygon3D.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_Writer.hxx>
#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDF_Tool.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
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

#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <cmath>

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

        QString readXcafLabelName(const TDF_Label& lbl, const QString& fallback)
        {
            Handle(TDataStd_Name) nameAttr;
            if (lbl.FindAttribute(TDataStd_Name::GetID(), nameAttr) && !nameAttr.IsNull())
            {
                const TCollection_ExtendedString& ext = nameAttr->Get();
                QString s = QString::fromUtf16(reinterpret_cast<const ushort*>(ext.ToExtString()), ext.Length()).trimmed();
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
            return QColor::fromRgbF(
                std::clamp(qc.Red(),   0.0, 1.0),
                std::clamp(qc.Green(), 0.0, 1.0),
                std::clamp(qc.Blue(),  0.0, 1.0));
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
            return QStringLiteral("%1 Ø%2 mm · 轴心 (%3, %4, %5) · 轴向 (%6, %7, %8)")
                .arg(w.isInternalHole ? QStringLiteral("圆柱内孔") : QStringLiteral("外圆柱轴颈"))
                .arg(w.radius * 2.0, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::CircleEdge:
            return QStringLiteral("圆弧/圆孔边 Ø%1 mm · 圆心 (%2, %3, %4) · 法向 (%5, %6, %7)")
                .arg(w.radius * 2.0, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::Plane:
            return QStringLiteral("平面 · 形心 (%1, %2, %3) · 法向 (%4, %5, %6)")
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::Sphere:
            return QStringLiteral("球面 R%1 mm · 球心 (%2, %3, %4)")
                .arg(w.radius, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2);
        case FeatureKind::Cone:
            return QStringLiteral("圆锥面 · 轴点 (%1, %2, %3) · 轴向 (%4, %5, %6)")
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        case FeatureKind::LineEdge:
            return QStringLiteral("直线边 L=%1 mm · 中点 (%2, %3, %4) · 方向 (%5, %6, %7)")
                .arg(w.spanLength, 0, 'f', 2)
                .arg(w.origin.x(), 0, 'f', 2).arg(w.origin.y(), 0, 'f', 2).arg(w.origin.z(), 0, 'f', 2)
                .arg(w.axis.x(), 0, 'f', 3).arg(w.axis.y(), 0, 'f', 3).arg(w.axis.z(), 0, 'f', 3);
        default:
            return QStringLiteral("自由曲面/拓扑图元");
        }
    }

    MxAssemblyDocument::MxAssemblyDocument() = default;

    void MxAssemblyDocument::clear()
    {
        m_prototypes.clear();
        m_nodes.clear();
        m_rootNodeId = 0;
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
        return QColor(182, 196, 214);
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
        BBox3D box;
        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p)
                continue;
            box.expandBox(p->localBounds, effectiveWorldMatrix(n.nodeId, explosionFactor));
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
        proto.edgeVertices.clear();
        proto.edgeIndices.clear();
        proto.segEdgeIds.clear();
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
        const double linDefl = std::clamp(diag * 0.0012, 0.015, 0.85);
        BRepMesh_IncrementalMesh mesher(shape, linDefl, false, 0.11, true);
        (void)mesher;

        TopExp::MapShapes(shape, TopAbs_VERTEX, proto.vertexMap);
        TopExp::MapShapes(shape, TopAbs_EDGE,   proto.edgeMap);
        TopExp::MapShapes(shape, TopAbs_FACE,   proto.faceMap);
        TopExp::MapShapes(shape, TopAbs_SOLID,  proto.solidMap);

        // 1. 提取精确单位密度质量属性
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

        // 2. 拓扑顶点表
        proto.topoVertexPoints.resize(static_cast<std::size_t>(proto.vertexMap.Extent() + 1));
        for (int vi = 1; vi <= proto.vertexMap.Extent(); ++vi)
        {
            const gp_Pnt pt = BRep_Tool::Pnt(TopoDS::Vertex(proto.vertexMap(vi)));
            const QVector3D qpt(float(pt.X()), float(pt.Y()), float(pt.Z()));
            proto.topoVertexPoints[static_cast<std::size_t>(vi)] = qpt;
            proto.localBounds.expand(qpt);
        }

        // 3. 提取所有 B-Rep 面的解析曲面语义与三角化网格
        proto.faceMeta.resize(static_cast<std::size_t>(proto.faceMap.Extent() + 1));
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
                    BRepGProp::SurfaceProperties(face, sProps);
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

            const bool hasUvNodes = tri->HasUVNodes();
            BRepGProp_Face propFace(face);

            for (int ni = 1; ni <= tri->NbNodes(); ++ni)
            {
                const QVector3D& qp = localPts[static_cast<std::size_t>(ni)];
                QVector3D fallbackN = accumNrms[static_cast<std::size_t>(ni)];
                if (fallbackN.lengthSquared() > 1e-16f)
                    fallbackN.normalize();
                else
                    fallbackN = QVector3D(0.0f, 0.0f, 1.0f);

                QVector3D qn = fallbackN;
                if (hasUvNodes)
                {
                    try
                    {
                        const gp_Pnt2d uv = tri->UVNode(ni);
                        gp_Pnt sPnt;
                        gp_Vec sVec;
                        propFace.Normal(uv.X(), uv.Y(), sPnt, sVec);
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
        proto.edgeMeta.resize(static_cast<std::size_t>(proto.edgeMap.Extent() + 1));
        const uint32_t edgeAbgr = packAbgr(QColor(30, 41, 59), 255);
        for (int ei = 1; ei <= proto.edgeMap.Extent(); ++ei)
        {
            const TopoDS_Edge edge = TopoDS::Edge(proto.edgeMap(ei));
            if (BRep_Tool::Degenerated(edge))
                continue;
            const float encodedEdgeSub = static_cast<float>(encodeSubShapeCode(TopoKind::Edge, static_cast<uint32_t>(ei)));

            AnalyticFeatureMeta emeta;
            std::vector<QVector3D> polyline;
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

                GCPnts_QuasiUniformDeflection discretizer(crv, linDefl * 0.55);
                if (discretizer.IsDone() && discretizer.NbPoints() >= 2)
                {
                    polyline.reserve(static_cast<std::size_t>(discretizer.NbPoints()));
                    for (int pi = 1; pi <= discretizer.NbPoints(); ++pi)
                    {
                        const gp_Pnt pt = discretizer.Value(pi);
                        polyline.emplace_back(float(pt.X()), float(pt.Y()), float(pt.Z()));
                    }
                }
            }
            catch (...) {}

            proto.edgeMeta[static_cast<std::size_t>(ei)] = emeta;
            if (polyline.size() < 2)
                continue;

            float cumArc = 0.0f;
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
        }
    }

    uint32_t MxAssemblyDocument::addPrototypeFromShape(const QString& name,
                                                       const TopoDS_Shape& rawShape,
                                                       const QColor& defaultColor,
                                                       const std::vector<QColor>& faceColors)
    {
        PartPrototype proto;
        proto.protoId = static_cast<uint32_t>(m_prototypes.size() + 1);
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
        AssemblyNode n;
        n.nodeId = static_cast<uint32_t>(m_nodes.size() + 1);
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

    bool MxAssemblyDocument::importCadFile(const QString& filePath, QString& outError)
    {
        const QFileInfo fi(filePath);
        if (!fi.exists())
        {
            outError = QStringLiteral("CAD 文件不存在：%1").arg(filePath);
            return false;
        }
        const QString ext = fi.suffix().toLower();
        const QByteArray localPath = QFileInfo(filePath).absoluteFilePath().toLocal8Bit();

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
            const uint32_t root = addAssemblyNode(0, fi.completeBaseName(), true, 0, ident);
            const uint32_t pid  = addPrototypeFromShape(fi.completeBaseName(), sh, QColor(176, 194, 214));
            addAssemblyNode(root, fi.completeBaseName(), false, pid, ident);
            updateWorldTransformsAndExplosion();
            return true;
        }

        if (ext == QLatin1String("igs") || ext == QLatin1String("iges"))
        {
            IGESControl_Reader reader;
            if (reader.ReadFile(localPath.constData()) != IFSelect_RetDone)
            {
                outError = QStringLiteral("读取 IGES 文件失败：%1").arg(filePath);
                return false;
            }
            reader.TransferRoots();
            TopoDS_Shape sh = reader.OneShape();
            if (sh.IsNull())
            {
                outError = QStringLiteral("IGES 文件不含有效几何：%1").arg(filePath);
                return false;
            }
            clear();
            QMatrix4x4 ident;
            ident.setToIdentity();
            const uint32_t root = addAssemblyNode(0, fi.completeBaseName(), true, 0, ident);
            const uint32_t pid  = addPrototypeFromShape(fi.completeBaseName(), sh, QColor(176, 194, 214));
            addAssemblyNode(root, fi.completeBaseName(), false, pid, ident);
            updateWorldTransformsAndExplosion();
            return true;
        }

        // STEP XCAF 装配树完整层级与颜色读取
        Handle(TDocStd_Document) doc = new TDocStd_Document("MDTV-XCAF");
        STEPCAFControl_Reader cafReader;
        cafReader.SetNameMode(true);
        cafReader.SetColorMode(true);
        if (cafReader.ReadFile(localPath.constData()) != IFSelect_RetDone || !cafReader.Transfer(doc))
        {
            outError = QStringLiteral("读取 STEP XCAF 装配文档失败：%1").arg(filePath);
            return false;
        }

        Handle(XCAFDoc_ShapeTool) shapeTool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
        Handle(XCAFDoc_ColorTool) colorTool = XCAFDoc_DocumentTool::ColorTool(doc->Main());
        TDF_LabelSequence freeShapes;
        shapeTool->GetFreeShapes(freeShapes);
        if (freeShapes.IsEmpty())
        {
            outError = QStringLiteral("STEP 文件未发现顶层装配或实体：%1").arg(filePath);
            return false;
        }

        clear();
        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t docRoot = addAssemblyNode(0, fi.completeBaseName(), true, 0, ident);
        QHash<QString, uint32_t> labelToProtoId;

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

            const QString instName = readXcafLabelName(
                lbl, readXcafLabelName(refLbl, QStringLiteral("部件_%1").arg(m_nodes.size() + 1)));

            if (XCAFDoc_ShapeTool::IsAssembly(refLbl))
            {
                const uint32_t subAsmId = addAssemblyNode(parentNodeId, instName, true, 0, combinedTr);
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

            if (protoId == 0)
            {
                QColor defCol(176, 194, 214);
                Quantity_Color pqc;
                if (!colorTool.IsNull() && (colorTool->GetColor(refLbl, XCAFDoc_ColorSurf, pqc)
                                         || colorTool->GetColor(refLbl, XCAFDoc_ColorGen, pqc)))
                {
                    defCol = quantityToQColor(pqc);
                }

                TopoDS_Shape cleanShape = partShape;
                cleanShape.Location(TopLoc_Location());
                TopTools_IndexedMapOfShape fmap;
                TopExp::MapShapes(cleanShape, TopAbs_FACE, fmap);
                std::vector<QColor> fColors(static_cast<std::size_t>(fmap.Extent()));
                if (!colorTool.IsNull())
                {
                    for (int fi = 1; fi <= fmap.Extent(); ++fi)
                    {
                        Quantity_Color fqc;
                        if (colorTool->GetColor(fmap(fi), XCAFDoc_ColorSurf, fqc)
                         || colorTool->GetColor(fmap(fi), XCAFDoc_ColorGen, fqc))
                        {
                            fColors[static_cast<std::size_t>(fi - 1)] = quantityToQColor(fqc);
                        }
                    }
                }
                protoId = addPrototypeFromShape(readXcafLabelName(refLbl, instName), cleanShape, defCol, fColors);
                labelToProtoId.insert(protoKey, protoId);
            }

            std::optional<QColor> instCol = hasInstColor ? std::optional<QColor>(quantityToQColor(qc)) : std::nullopt;
            addAssemblyNode(parentNodeId, instName, false, protoId, combinedTr, instCol, 0);
        };

        for (Standard_Integer i = 1; i <= freeShapes.Length(); ++i)
            visitLabel(freeShapes.Value(i), docRoot, ident);

        updateWorldTransformsAndExplosion();
        return totalLeafInstanceCount() > 0;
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
            const TCollection_ExtendedString ext(reinterpret_cast<const Standard_ExtString>(name.utf16()));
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
            setLabelUtf16Name(pLbl, p->name);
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

        STEPCAFControl_Writer cafWriter;
        cafWriter.SetNameMode(true);
        cafWriter.SetColorMode(true);
        if (!cafWriter.Transfer(xcafDoc, STEPControl_AsIs))
        {
            outError = QStringLiteral("转换 STEP XCAF 装配文档失败。");
            return false;
        }
        const QByteArray localPath = QFileInfo(filePath).absoluteFilePath().toLocal8Bit();
        if (cafWriter.Write(localPath.constData()) != IFSelect_RetDone)
        {
            outError = QStringLiteral("写出 STEP 文件失败：%1").arg(filePath);
            return false;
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

        float bestT = 1e30f;
        for (std::size_t ti = 0; ti < p->triFaceIds.size(); ++ti)
        {
            if (kind == TopoKind::Face && p->triFaceIds[ti] != subIndex)
                continue;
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
                    cand.suggestedType = QStringLiteral("旋转副 (Revolute)");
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
} // namespace MxGeo
