#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Defeaturing.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <queue>

namespace MxGeo
{
    namespace
    {
        constexpr double kPiVal = 3.14159265358979323846;

        uint32_t packPreviewAbgr(const QColor& c, uint8_t alpha = 255)
        {
            return (static_cast<uint32_t>(alpha) << 24)
                 | (static_cast<uint32_t>(c.blue()) << 16)
                 | (static_cast<uint32_t>(c.green()) << 8)
                 | static_cast<uint32_t>(c.red());
        }

        gp_Trsf toOcctTrsf(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        QMatrix4x4 fromOcctTrsf(const gp_Trsf& tr)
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

        gp_Dir safeDir(const QVector3D& v, const gp_Dir& fallback = gp_Dir(0, 0, 1))
        {
            if (v.lengthSquared() < 1.0e-10f)
                return fallback;
            const QVector3D n = v.normalized();
            return gp_Dir(n.x(), n.y(), n.z());
        }

        TopoDS_Shape unifyCleanDomain(const TopoDS_Shape& sh)
        {
            if (sh.IsNull())
                return sh;
            try
            {
                ShapeUpgrade_UnifySameDomain unifier(sh, Standard_True, Standard_True, Standard_False);
                unifier.SetLinearTolerance(1.0e-4);
                unifier.SetAngularTolerance(1.0e-3);
                unifier.Build();
                if (!unifier.Shape().IsNull())
                    return unifier.Shape();
            }
            catch (...) {}
            return sh;
        }
    } // namespace

    // =========================================================================
    // 1. 毫秒级实时半透明预览网格与边线快速离散（零文档污染，< 2 ms）
    // =========================================================================
    void MxAssemblyDocument::tessellatePreviewShape(const TopoDS_Shape& worldShape,
                                                    std::vector<RenderSolidVertex>& outSolidTris,
                                                    std::vector<RenderEdgeVertex>& outEdgeLines,
                                                    double linearDeflection)
    {
        outSolidTris.clear();
        outEdgeLines.clear();
        if (worldShape.IsNull())
            return;

        try
        {
            BRepMesh_IncrementalMesh mesher(worldShape, std::max(0.08, linearDeflection), false, 0.38, true);
            (void)mesher;
        }
        catch (...)
        {
            return;
        }

        const uint32_t triCol  = packPreviewAbgr(QColor(36, 198, 178), 168);
        const uint32_t edgeCol = packPreviewAbgr(QColor(14, 165, 233), 240);

        TopTools_IndexedMapOfShape faceMap;
        TopTools_IndexedMapOfShape edgeMap;
        TopExp::MapShapes(worldShape, TopAbs_FACE, faceMap);
        TopExp::MapShapes(worldShape, TopAbs_EDGE, edgeMap);

        std::vector<bool> edgeDone(static_cast<std::size_t>(edgeMap.Extent() + 1), false);

        for (int fi = 1; fi <= faceMap.Extent(); ++fi)
        {
            const TopoDS_Face face = TopoDS::Face(faceMap(fi));
            const bool reversed = (face.Orientation() == TopAbs_REVERSED);
            TopLoc_Location loc;
            const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
            if (tri.IsNull() || tri->NbNodes() < 3 || tri->NbTriangles() < 1)
                continue;
            const gp_Trsf tr = loc.Transformation();

            std::vector<QVector3D> pts(static_cast<std::size_t>(tri->NbNodes() + 1));
            for (int ni = 1; ni <= tri->NbNodes(); ++ni)
            {
                const gp_Pnt p = tri->Node(ni).Transformed(tr);
                pts[static_cast<std::size_t>(ni)] = QVector3D(float(p.X()), float(p.Y()), float(p.Z()));
            }

            for (int ti = 1; ti <= tri->NbTriangles(); ++ti)
            {
                int i1 = 0, i2 = 0, i3 = 0;
                tri->Triangle(ti).Get(i1, i2, i3);
                if (reversed)
                    std::swap(i2, i3);
                const QVector3D& p1 = pts[static_cast<std::size_t>(i1)];
                const QVector3D& p2 = pts[static_cast<std::size_t>(i2)];
                const QVector3D& p3 = pts[static_cast<std::size_t>(i3)];
                QVector3D fn = QVector3D::crossProduct(p2 - p1, p3 - p1);
                if (fn.lengthSquared() <= 1.0e-16f)
                    continue;
                fn.normalize();
                outSolidTris.push_back({p1.x(), p1.y(), p1.z(), fn.x(), fn.y(), fn.z(), triCol, 0.0f, 0.0f});
                outSolidTris.push_back({p2.x(), p2.y(), p2.z(), fn.x(), fn.y(), fn.z(), triCol, 0.0f, 0.0f});
                outSolidTris.push_back({p3.x(), p3.y(), p3.z(), fn.x(), fn.y(), fn.z(), triCol, 0.0f, 0.0f});
            }

            for (TopExp_Explorer expE(face, TopAbs_EDGE); expE.More(); expE.Next())
            {
                const TopoDS_Edge fEdge = TopoDS::Edge(expE.Current());
                const int ei = edgeMap.FindIndex(fEdge);
                if (ei <= 0 || edgeDone[static_cast<std::size_t>(ei)])
                    continue;
                const Handle(Poly_PolygonOnTriangulation) poly = BRep_Tool::PolygonOnTriangulation(fEdge, tri, loc);
                if (poly.IsNull() || poly->NbNodes() < 2)
                    continue;
                edgeDone[static_cast<std::size_t>(ei)] = true;
                const TColStd_Array1OfInteger& idxs = poly->Nodes();
                float arc = 0.0f;
                for (int k = idxs.Lower(); k < idxs.Upper(); ++k)
                {
                    const int n0 = idxs(k), n1 = idxs(k + 1);
                    if (n0 >= 1 && n0 <= tri->NbNodes() && n1 >= 1 && n1 <= tri->NbNodes())
                    {
                        const QVector3D& a = pts[static_cast<std::size_t>(n0)];
                        const QVector3D& b = pts[static_cast<std::size_t>(n1)];
                        const float seg = (b - a).length();
                        outEdgeLines.push_back({a.x(), a.y(), a.z(), edgeCol, arc, 0.0f});
                        arc += seg;
                        outEdgeLines.push_back({b.x(), b.y(), b.z(), edgeCol, arc, 0.0f});
                    }
                }
            }
        }
    }

    // =========================================================================
    // 2. 提取拾取子拓扑在世界坐标系下的精确 B-Rep 对象（面 / 边 / 实体）
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::extractSubShapeInWorld(uint32_t nodeId,
                                                            TopoKind kind,
                                                            uint32_t subIndex,
                                                            float explosionFactor) const
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
            return TopoDS_Shape();
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return TopoDS_Shape();

        TopoDS_Shape localSh = p->shape;
        if (kind == TopoKind::Face && subIndex >= 1 && static_cast<int>(subIndex) <= p->faceMap.Extent())
            localSh = p->faceMap(static_cast<int>(subIndex));
        else if (kind == TopoKind::Edge && subIndex >= 1 && static_cast<int>(subIndex) <= p->edgeMap.Extent())
            localSh = p->edgeMap(static_cast<int>(subIndex));
        else if (kind == TopoKind::Vertex && subIndex >= 1 && static_cast<int>(subIndex) <= p->vertexMap.Extent())
            localSh = p->vertexMap(static_cast<int>(subIndex));

        const QMatrix4x4 worldMtx = effectiveWorldMatrix(nodeId, explosionFactor);
        return BRepBuilderAPI_Transform(localSh, toOcctTrsf(worldMtx), true).Shape();
    }

    // =========================================================================
    // 3. 相切连续边链自动追踪（C1 端点切向夹角容差内 BFS 扩展）
    // =========================================================================
    std::vector<uint32_t> MxAssemblyDocument::findTangentConnectedEdges(uint32_t nodeId,
                                                                        uint32_t seedEdgeSubIndex,
                                                                        double maxAngleTolDeg) const
    {
        std::vector<uint32_t> result;
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
            return result;
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull() || seedEdgeSubIndex < 1 ||
            static_cast<int>(seedEdgeSubIndex) > p->edgeMap.Extent())
        {
            return result;
        }

        TopTools_IndexedDataMapOfShapeListOfShape vtxToEdges;
        TopExp::MapShapesAndAncestors(p->shape, TopAbs_VERTEX, TopAbs_EDGE, vtxToEdges);

        const double cosTol = std::cos(std::clamp(maxAngleTolDeg, 0.5, 45.0) * (kPiVal / 180.0));
        std::vector<bool> visited(static_cast<std::size_t>(p->edgeMap.Extent() + 1), false);
        std::queue<int> q;
        q.push(static_cast<int>(seedEdgeSubIndex));
        visited[seedEdgeSubIndex] = true;

        auto edgeTangentAtVertex = [](const TopoDS_Edge& edge, const TopoDS_Vertex& vtx, gp_Dir& outDir) -> bool {
            try
            {
                if (BRep_Tool::Degenerated(edge))
                    return false;
                TopoDS_Vertex vFirst, vLast;
                TopExp::Vertices(edge, vFirst, vLast, Standard_False);
                BRepAdaptor_Curve crv(edge);
                const double f = crv.FirstParameter();
                const double l = crv.LastParameter();
                double param = f;
                double sign = 1.0;
                if (vtx.IsSame(vLast) && !vtx.IsSame(vFirst))
                {
                    param = l;
                    sign = -1.0;
                }
                else if (!vtx.IsSame(vFirst))
                {
                    const gp_Pnt pv = BRep_Tool::Pnt(vtx);
                    if (pv.SquareDistance(crv.Value(l)) < pv.SquareDistance(crv.Value(f)))
                    {
                        param = l;
                        sign = -1.0;
                    }
                }
                const gp_Vec tang = crv.DN(param, 1) * sign;
                if (tang.SquareMagnitude() < 1.0e-14)
                    return false;
                outDir = gp_Dir(tang);
                return true;
            }
            catch (...)
            {
                return false;
            }
        };

        while (!q.empty())
        {
            const int curIdx = q.front();
            q.pop();
            result.push_back(static_cast<uint32_t>(curIdx));

            const TopoDS_Edge curEdge = TopoDS::Edge(p->edgeMap(curIdx));
            TopoDS_Vertex vA, vB;
            TopExp::Vertices(curEdge, vA, vB, Standard_False);
            const TopoDS_Vertex ends[2] = {vA, vB};

            for (const TopoDS_Vertex& v : ends)
            {
                if (v.IsNull() || !vtxToEdges.Contains(v))
                    continue;
                gp_Dir dirCur;
                if (!edgeTangentAtVertex(curEdge, v, dirCur))
                    continue;

                for (TopTools_ListIteratorOfListOfShape it(vtxToEdges.FindFromKey(v)); it.More(); it.Next())
                {
                    const TopoDS_Edge nbrEdge = TopoDS::Edge(it.Value());
                    const int nbrIdx = p->edgeMap.FindIndex(nbrEdge);
                    if (nbrIdx <= 0 || visited[static_cast<std::size_t>(nbrIdx)])
                        continue;
                    gp_Dir dirNbr;
                    if (!edgeTangentAtVertex(nbrEdge, v, dirNbr))
                        continue;
                    // 相邻两条边在公共顶点处指向各自内部的单位切矢应反向共线（dot <= -cosTol）
                    if (dirCur.Dot(dirNbr) <= -cosTol)
                    {
                        visited[static_cast<std::size_t>(nbrIdx)] = true;
                        q.push(nbrIdx);
                    }
                }
            }
        }
        return result;
    }

    // =========================================================================
    // 4. 设计特征统一内嵌布尔提交器（新建体 / 合并 / 减去 / 相交）
    // =========================================================================
    uint32_t MxAssemblyDocument::commitFeatureToolShape(const TopoDS_Shape& worldToolShape,
                                                        FeatureBoolMode boolMode,
                                                        uint32_t targetNodeId,
                                                        const QString& featureName,
                                                        const QColor& newPartColor,
                                                        QString& outError,
                                                        uint32_t* outAffectedNodeId)
    {
        if (worldToolShape.IsNull())
        {
            if (outError.isEmpty())
                outError = QStringLiteral("特征几何体构造为空，请检查截面或尺寸参数。");
            return 0;
        }

        if (boolMode == FeatureBoolMode::CreateNew || targetNodeId == 0)
        {
            QMatrix4x4 ident;
            ident.setToIdentity();
            const uint32_t newNodeId = addCustomShapePart(m_rootNodeId, featureName, worldToolShape, ident, newPartColor, 0);
            if (outAffectedNodeId)
                *outAffectedNodeId = newNodeId;
            const AssemblyNode* nn = node(newNodeId);
            return nn ? nn->protoId : 0;
        }

        AssemblyNode* targetNode = mutableNode(targetNodeId);
        if (!targetNode || targetNode->isSubAssembly)
        {
            outError = QStringLiteral("请先拾取一个有效的目标实体部件以执行布尔组合。");
            return 0;
        }
        const PartPrototype* targetProto = prototype(targetNode->protoId);
        if (!targetProto || targetProto->shape.IsNull())
        {
            outError = QStringLiteral("目标部件不含有效 B-Rep 实体。");
            return 0;
        }

        bool invOk = false;
        const QMatrix4x4 invTargetWorld = targetNode->worldTransform.inverted(&invOk);
        if (!invOk)
        {
            outError = QStringLiteral("目标部件世界矩阵不可逆。");
            return 0;
        }

        TopoDS_Shape combinedLocal;
        try
        {
            const TopoDS_Shape localTool = BRepBuilderAPI_Transform(
                worldToolShape, toOcctTrsf(invTargetWorld), true).Shape();

            if (boolMode == FeatureBoolMode::Unite)
            {
                BRepAlgoAPI_Fuse algo;
                TopTools_ListOfShape args, tools;
                args.Append(targetProto->shape);
                tools.Append(localTool);
                algo.SetArguments(args);
                algo.SetTools(tools);
                algo.SetFuzzyValue(1.0e-4);
                algo.SetRunParallel(Standard_True);
                algo.Build();
                if (algo.IsDone())
                    combinedLocal = unifyCleanDomain(algo.Shape());
            }
            else if (boolMode == FeatureBoolMode::Subtract)
            {
                BRepAlgoAPI_Cut algo;
                TopTools_ListOfShape args, tools;
                args.Append(targetProto->shape);
                tools.Append(localTool);
                algo.SetArguments(args);
                algo.SetTools(tools);
                algo.SetFuzzyValue(1.0e-4);
                algo.SetRunParallel(Standard_True);
                algo.Build();
                if (algo.IsDone())
                    combinedLocal = unifyCleanDomain(algo.Shape());
            }
            else
            {
                BRepAlgoAPI_Common algo;
                TopTools_ListOfShape args, tools;
                args.Append(targetProto->shape);
                tools.Append(localTool);
                algo.SetArguments(args);
                algo.SetTools(tools);
                algo.SetFuzzyValue(1.0e-4);
                algo.SetRunParallel(Standard_True);
                algo.Build();
                if (algo.IsDone())
                    combinedLocal = unifyCleanDomain(algo.Shape());
            }
        }
        catch (...)
        {
            outError = QStringLiteral("布尔组合求解异常，请检查特征与目标实体是否相交。");
            return 0;
        }

        if (combinedLocal.IsNull())
        {
            outError = QStringLiteral("布尔组合未产生有效实体结果。");
            return 0;
        }

        const QColor keepCol = effectiveNodeColor(targetNodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            targetNode->name + QStringLiteral("_") + featureName, combinedLocal, keepCol);
        if (AssemblyNode* tn = mutableNode(targetNodeId))
            tn->protoId = newProtoId;
        if (outAffectedNodeId)
            *outAffectedNodeId = targetNodeId;
        ++m_revision;
        return newProtoId;
    }

    // =========================================================================
    // 5. 设计特征构造：拉伸（支持平面/草图直接拉伸 + 起始偏置 + 对称/贯通 + 拔模角 + 薄壁）
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildExtrudeToolShape(const ExtrudeFeatureSpec& spec,
                                                           QString& outError) const
    {
        if (spec.sectionWorldShape.IsNull())
        {
            outError = QStringLiteral("请先拾取一个平面或草图闭合轮廓作为拉伸截面。");
            return TopoDS_Shape();
        }
        QVector3D dir = spec.directionWorld;
        if (dir.lengthSquared() < 1.0e-8f)
            dir = QVector3D(0.0f, 0.0f, 1.0f);
        dir.normalize();

        double dStart = spec.startOffsetMm;
        double dEnd   = spec.endDepthMm;
        if (spec.throughAll)
        {
            const BBox3D sb = computeSceneWorldBounds(0.0f);
            const double span = std::max(120.0, double(sb.diagonal()) * 1.25);
            if (spec.symmetric)
            {
                dStart = -0.5 * span;
                dEnd   =  0.5 * span;
            }
            else
            {
                dEnd = (dEnd >= 0.0) ? span : -span;
            }
        }
        else if (spec.symmetric)
        {
            const double half = 0.5 * std::max(0.1, std::abs(spec.endDepthMm));
            dStart = -half;
            dEnd   =  half;
        }

        const double span = dEnd - dStart;
        if (std::abs(span) < 1.0e-4)
        {
            outError = QStringLiteral("拉伸终止深度与起始偏置之差不能为零。");
            return TopoDS_Shape();
        }

        try
        {
            TopoDS_Shape baseSec = spec.sectionWorldShape;
            if (std::abs(dStart) > 1.0e-6)
            {
                gp_Trsf shift;
                shift.SetTranslation(gp_Vec(dir.x() * dStart, dir.y() * dStart, dir.z() * dStart));
                baseSec = BRepBuilderAPI_Transform(baseSec, shift, true).Shape();
            }

            const gp_Vec prismVec(dir.x() * span, dir.y() * span, dir.z() * span);
            TopoDS_Shape prism = BRepPrimAPI_MakePrism(baseSec, prismVec, true).Shape();
            if (prism.IsNull())
                return TopoDS_Shape();

            // 侧面拔模斜度（相对起始中性平面倾斜侧面）
            if (std::abs(spec.draftAngleDeg) > 1.0e-3 && std::abs(spec.draftAngleDeg) < 65.0)
            {
                GProp_GProps sp;
                BRepGProp::SurfaceProperties(baseSec, sp);
                const gp_Pnt neutralOrigin = sp.CentreOfMass();
                const gp_Dir pullDir = safeDir((span >= 0.0) ? dir : -dir);
                const gp_Pln neutralPln(neutralOrigin, pullDir);
                const double angRad = spec.draftAngleDeg * (kPiVal / 180.0);

                BRepOffsetAPI_DraftAngle drafter(prism);
                int draftedCount = 0;
                for (TopExp_Explorer expF(prism, TopAbs_FACE); expF.More(); expF.Next())
                {
                    const TopoDS_Face f = TopoDS::Face(expF.Current());
                    BRepAdaptor_Surface surf(f, false);
                    if (surf.GetType() == GeomAbs_Plane)
                    {
                        const gp_Dir fn = surf.Plane().Axis().Direction();
                        // 仅对法向与拉伸方向近似正交的侧面施加拔模
                        if (std::abs(fn.Dot(pullDir)) < 0.25)
                        {
                            drafter.Add(f, pullDir, angRad, neutralPln);
                            if (drafter.AddDone())
                                ++draftedCount;
                            else
                                drafter.Remove(f);
                        }
                    }
                }
                if (draftedCount > 0)
                {
                    drafter.Build();
                    if (drafter.IsDone() && !drafter.Shape().IsNull())
                        prism = drafter.Shape();
                }
            }

            // 薄壁拉伸（自动移除上下端盖面抽壳）
            if (std::abs(spec.thinWallMm) > 1.0e-3)
            {
                const gp_Dir pullDir = safeDir(dir);
                TopTools_ListOfShape capFaces;
                for (TopExp_Explorer expF(prism, TopAbs_FACE); expF.More(); expF.Next())
                {
                    const TopoDS_Face f = TopoDS::Face(expF.Current());
                    BRepAdaptor_Surface surf(f, false);
                    if (surf.GetType() == GeomAbs_Plane &&
                        std::abs(surf.Plane().Axis().Direction().Dot(pullDir)) > 0.96)
                    {
                        capFaces.Append(f);
                    }
                }
                if (!capFaces.IsEmpty())
                {
                    BRepOffsetAPI_MakeThickSolid hollow;
                    hollow.MakeThickSolidByJoin(prism, capFaces, -std::abs(spec.thinWallMm), 1.0e-3);
                    if (hollow.IsDone() && !hollow.Shape().IsNull())
                        prism = hollow.Shape();
                }
            }

            return prism;
        }
        catch (...)
        {
            outError = QStringLiteral("拉伸实体构造异常，请检查截面是否自交或拔模角是否过大。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyExtrudeFeature(const ExtrudeFeatureSpec& spec,
                                                     QString& outError,
                                                     uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape tool = buildExtrudeToolShape(spec, outError);
        if (tool.IsNull())
            return 0;
        return commitFeatureToolShape(
            tool, spec.boolMode, spec.targetNodeId, spec.featureName,
            QColor(118, 168, 214), outError, outAffectedNodeId);
    }

    // =========================================================================
    // 6. 设计特征构造：旋转（支持任意拾取轴线与起止角度 + 内嵌布尔）
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildRevolveToolShape(const RevolveFeatureSpec& spec,
                                                           QString& outError) const
    {
        if (spec.sectionWorldShape.IsNull())
        {
            outError = QStringLiteral("请先拾取一个平面或草图闭合轮廓作为旋转截面。");
            return TopoDS_Shape();
        }
        const double sweepDeg = std::clamp(spec.sweepAngleDeg, 0.5, 360.0);
        try
        {
            const gp_Ax1 ax(gp_Pnt(spec.axisOriginWorld.x(), spec.axisOriginWorld.y(), spec.axisOriginWorld.z()),
                            safeDir(spec.axisDirWorld));
            TopoDS_Shape sec = spec.sectionWorldShape;
            if (std::abs(spec.startAngleDeg) > 1.0e-4)
            {
                gp_Trsf rot0;
                rot0.SetRotation(ax, spec.startAngleDeg * (kPiVal / 180.0));
                sec = BRepBuilderAPI_Transform(sec, rot0, true).Shape();
            }
            BRepPrimAPI_MakeRevol rev(sec, ax, sweepDeg * (kPiVal / 180.0), true);
            rev.Build();
            if (!rev.IsDone())
            {
                outError = QStringLiteral("旋转特征生成失败，请确保旋转轴不穿过截面内部。");
                return TopoDS_Shape();
            }
            return rev.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("旋转特征几何求解异常。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyRevolveFeature(const RevolveFeatureSpec& spec,
                                                     QString& outError,
                                                     uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape tool = buildRevolveToolShape(spec, outError);
        if (tool.IsNull())
            return 0;
        return commitFeatureToolShape(
            tool, spec.boolMode, spec.targetNodeId, spec.featureName,
            QColor(138, 180, 218), outError, outAffectedNodeId);
    }

    // =========================================================================
    // 7. 工程孔特征构造：简单孔 / 沉头孔 (Counterbore) / 埋头孔 (Countersink) + 118° 钻尖
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildHoleToolShape(const HoleFeatureSpec& spec,
                                                        QString& outError) const
    {
        const double rMain = 0.5 * std::max(0.2, spec.diameterMm);
        QVector3D dDir = spec.drillDirWorld;
        if (dDir.lengthSquared() < 1.0e-8f)
            dDir = QVector3D(0.0f, 0.0f, -1.0f);
        dDir.normalize();

        double mainDepth = std::max(0.5, spec.depthMm);
        if (spec.throughAll)
        {
            const BBox3D sb = computeSceneWorldBounds(0.0f);
            mainDepth = std::max(100.0, double(sb.diagonal()) * 1.25);
        }

        try
        {
            // 向孔口外侧微量延伸 eps = 0.6 mm，确保布尔求差在共面孔口绝不残留零厚薄膜！
            constexpr double kMouthEps = 0.6;
            const QVector3D startPt = spec.positionWorld - dDir * float(kMouthEps);
            const gp_Dir occtDir = safeDir(dDir);
            const gp_Ax2 mainAx(gp_Pnt(startPt.x(), startPt.y(), startPt.z()), occtDir);

            TopoDS_Shape tool = BRepPrimAPI_MakeCylinder(mainAx, rMain, mainDepth + kMouthEps).Shape();

            // 盲孔锥形钻尖（如 118° 标准钻头）
            if (!spec.throughAll && spec.tipAngleDeg > 30.0 && spec.tipAngleDeg < 179.0)
            {
                const double halfTipRad = 0.5 * spec.tipAngleDeg * (kPiVal / 180.0);
                const double tipH = rMain / std::max(0.15, std::tan(halfTipRad));
                const QVector3D tipBase = spec.positionWorld + dDir * float(mainDepth);
                const gp_Ax2 tipAx(gp_Pnt(tipBase.x(), tipBase.y(), tipBase.z()), occtDir);
                const TopoDS_Shape coneTip = BRepPrimAPI_MakeCone(tipAx, rMain, 0.0, tipH).Shape();
                tool = BRepAlgoAPI_Fuse(tool, coneTip).Shape();
            }

            // 沉头孔台阶 (Counterbore)
            if (spec.form == HoleFormKind::Counterbored)
            {
                const double rCb = std::max(rMain + 0.2, 0.5 * spec.cboreDiameterMm);
                const double hCb = std::max(0.2, spec.cboreDepthMm);
                const TopoDS_Shape cbCyl = BRepPrimAPI_MakeCylinder(mainAx, rCb, hCb + kMouthEps).Shape();
                tool = BRepAlgoAPI_Fuse(tool, cbCyl).Shape();
            }
            // 埋头锥孔台阶 (Countersink)
            else if (spec.form == HoleFormKind::Countersunk)
            {
                const double rCs = std::max(rMain + 0.2, 0.5 * spec.csinkDiameterMm);
                const double halfAng = 0.5 * std::clamp(spec.csinkAngleDeg, 20.0, 160.0) * (kPiVal / 180.0);
                const double hCs = (rCs - rMain) / std::max(0.15, std::tan(halfAng));
                const TopoDS_Shape mouthLead = BRepPrimAPI_MakeCylinder(mainAx, rCs, kMouthEps).Shape();
                const gp_Ax2 coneAx(gp_Pnt(spec.positionWorld.x(), spec.positionWorld.y(), spec.positionWorld.z()), occtDir);
                const TopoDS_Shape csCone = BRepPrimAPI_MakeCone(coneAx, rCs, rMain, hCs).Shape();
                tool = BRepAlgoAPI_Fuse(tool, BRepAlgoAPI_Fuse(mouthLead, csCone).Shape()).Shape();
            }

            return unifyCleanDomain(tool);
        }
        catch (...)
        {
            outError = QStringLiteral("孔特征刀具几何构造异常，请检查孔径与沉头参数。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyHoleFeature(const HoleFeatureSpec& spec,
                                                  QString& outError,
                                                  uint32_t* outAffectedNodeId)
    {
        if (spec.targetNodeId == 0)
        {
            outError = QStringLiteral("请先拾取目标实体上的打孔表面或位置。");
            return 0;
        }
        const TopoDS_Shape holeTool = buildHoleToolShape(spec, outError);
        if (holeTool.IsNull())
            return 0;
        return commitFeatureToolShape(
            holeTool, FeatureBoolMode::Subtract, spec.targetNodeId,
            spec.featureName, QColor(180, 190, 204), outError, outAffectedNodeId);
    }

    // =========================================================================
    // 8. 定位基本体素构造（任意原点 + 任意轴向 + 内嵌布尔）
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildPositionedPrimitiveWorldShape(const ParametricPrimitiveSpec& spec,
                                                                        const QVector3D& originWorld,
                                                                        const QVector3D& axisDirWorld,
                                                                        QString& outError)
    {
        TopoDS_Shape localPrim = buildPrimitiveShape(spec, outError);
        if (localPrim.IsNull())
            return TopoDS_Shape();

        try
        {
            const gp_Ax3 srcFrame(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1));
            const gp_Ax3 dstFrame(gp_Pnt(originWorld.x(), originWorld.y(), originWorld.z()),
                                  safeDir(axisDirWorld));
            gp_Trsf tr;
            tr.SetTransformation(dstFrame, srcFrame);
            return BRepBuilderAPI_Transform(localPrim, tr, true).Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("基本体素空间姿态变换异常。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyPositionedPrimitiveFeature(const ParametricPrimitiveSpec& spec,
                                                                 const QVector3D& originWorld,
                                                                 const QVector3D& axisDirWorld,
                                                                 FeatureBoolMode boolMode,
                                                                 uint32_t targetNodeId,
                                                                 const QString& featureName,
                                                                 const QColor& color,
                                                                 QString& outError,
                                                                 uint32_t* outAffectedNodeId)
    {
        if (boolMode == FeatureBoolMode::CreateNew)
        {
            // 新建独立基本体零件时直接保存 ParametricPrimitiveSpec 配方，保留参数化享元重参能力
            const gp_Ax3 srcFrame(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1));
            const gp_Ax3 dstFrame(gp_Pnt(originWorld.x(), originWorld.y(), originWorld.z()),
                                  safeDir(axisDirWorld));
            gp_Trsf tr;
            tr.SetTransformation(dstFrame, srcFrame);
            const uint32_t nid = createPrimitivePart(m_rootNodeId, featureName, spec, fromOcctTrsf(tr), color, outError);
            if (outAffectedNodeId)
                *outAffectedNodeId = nid;
            const AssemblyNode* nn = node(nid);
            return nn ? nn->protoId : 0;
        }

        const TopoDS_Shape worldTool = buildPositionedPrimitiveWorldShape(spec, originWorld, axisDirWorld, outError);
        if (worldTool.IsNull())
            return 0;
        return commitFeatureToolShape(worldTool, boolMode, targetNodeId, featureName, color, outError, outAffectedNodeId);
    }

    // =========================================================================
    // 9. 沿边管道扫掠与多截面放样 (Tube along B-Rep Edge Chain & Loft Through Sections)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildTubeAlongEdgesShape(uint32_t pathNodeId,
                                                              const std::vector<uint32_t>& edgeSubIndices,
                                                              double outerDiameterMm,
                                                              double innerDiameterMm,
                                                              QString& outError) const
    {
        if (pathNodeId == 0 || edgeSubIndices.empty())
        {
            outError = QStringLiteral("请先拾取一条或一组相连的引导边作为管道路径。");
            return TopoDS_Shape();
        }

        const double rOut = 0.5 * std::max(0.4, outerDiameterMm);
        const double rIn  = std::clamp(0.5 * innerDiameterMm, 0.0, rOut - 0.1);

        try
        {
            BRepBuilderAPI_MakeWire wireMaker;
            for (uint32_t eIdx : edgeSubIndices)
            {
                const TopoDS_Shape wEdge = extractSubShapeInWorld(pathNodeId, TopoKind::Edge, eIdx, 0.0f);
                if (!wEdge.IsNull() && wEdge.ShapeType() == TopAbs_EDGE)
                    wireMaker.Add(TopoDS::Edge(wEdge));
            }
            if (!wireMaker.IsDone())
            {
                outError = QStringLiteral("所选引导边未能连接成连续单一路径线框。");
                return TopoDS_Shape();
            }
            const TopoDS_Wire spine = wireMaker.Wire();

            // 取首条边的起点与切向构造正交圆截面
            TopExp_Explorer expE(spine, TopAbs_EDGE);
            if (!expE.More())
                return TopoDS_Shape();
            BRepAdaptor_Curve crv(TopoDS::Edge(expE.Current()));
            const double p0 = crv.FirstParameter();
            const gp_Pnt startPt = crv.Value(p0);
            gp_Vec startTang = crv.DN(p0, 1);
            if (startTang.SquareMagnitude() < 1.0e-12)
                startTang = gp_Vec(0, 0, 1);
            const gp_Ax2 profAx(startPt, gp_Dir(startTang));

            const TopoDS_Wire outerWire = BRepBuilderAPI_MakeWire(
                BRepBuilderAPI_MakeEdge(gp_Circ(profAx, rOut)).Edge()).Wire();
            const TopoDS_Face outerDisk = BRepBuilderAPI_MakeFace(outerWire).Face();
            TopoDS_Shape pipeSolid = BRepOffsetAPI_MakePipe(spine, outerDisk).Shape();

            if (rIn > 0.05)
            {
                const TopoDS_Wire innerWire = BRepBuilderAPI_MakeWire(
                    BRepBuilderAPI_MakeEdge(gp_Circ(profAx, rIn)).Edge()).Wire();
                const TopoDS_Face innerDisk = BRepBuilderAPI_MakeFace(innerWire).Face();
                const TopoDS_Shape innerVoid = BRepOffsetAPI_MakePipe(spine, innerDisk).Shape();
                if (!innerVoid.IsNull())
                    pipeSolid = BRepAlgoAPI_Cut(pipeSolid, innerVoid).Shape();
            }
            return pipeSolid;
        }
        catch (...)
        {
            outError = QStringLiteral("沿边管道扫掠求解异常，请减小管道外径避免拐角自交。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyTubeAlongEdgesFeature(uint32_t pathNodeId,
                                                            const std::vector<uint32_t>& edgeSubIndices,
                                                            double outerDiameterMm,
                                                            double innerDiameterMm,
                                                            FeatureBoolMode boolMode,
                                                            uint32_t targetNodeId,
                                                            const QString& featureName,
                                                            QString& outError,
                                                            uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape tube = buildTubeAlongEdgesShape(
            pathNodeId, edgeSubIndices, outerDiameterMm, innerDiameterMm, outError);
        if (tube.IsNull())
            return 0;
        return commitFeatureToolShape(
            tube, boolMode, targetNodeId, featureName, QColor(88, 166, 214), outError, outAffectedNodeId);
    }

    TopoDS_Shape MxAssemblyDocument::buildLoftThroughSectionsShape(const std::vector<TopoDS_Shape>& sectionWorldShapes,
                                                                   bool ruledStraight,
                                                                   QString& outError)
    {
        if (sectionWorldShapes.size() < 2)
        {
            outError = QStringLiteral("截面放样至少需要 2 个不相交的闭合截面或平面。");
            return TopoDS_Shape();
        }
        try
        {
            BRepOffsetAPI_ThruSections loft(Standard_True, ruledStraight ? Standard_True : Standard_False, 1.0e-4);
            int addedWires = 0;
            for (const TopoDS_Shape& sec : sectionWorldShapes)
            {
                if (sec.IsNull())
                    continue;
                if (sec.ShapeType() == TopAbs_WIRE)
                {
                    loft.AddWire(TopoDS::Wire(sec));
                    ++addedWires;
                }
                else
                {
                    // 提取面的外边界 Wire
                    double bestPerim = -1.0;
                    TopoDS_Wire outerW;
                    for (TopExp_Explorer expW(sec, TopAbs_WIRE); expW.More(); expW.Next())
                    {
                        GProp_GProps lp;
                        BRepGProp::LinearProperties(expW.Current(), lp);
                        if (lp.Mass() > bestPerim)
                        {
                            bestPerim = lp.Mass();
                            outerW = TopoDS::Wire(expW.Current());
                        }
                    }
                    if (!outerW.IsNull())
                    {
                        loft.AddWire(outerW);
                        ++addedWires;
                    }
                }
            }
            if (addedWires < 2)
            {
                outError = QStringLiteral("有效闭合截面线框不足 2 个。");
                return TopoDS_Shape();
            }
            loft.CheckCompatibility(Standard_True);
            loft.Build();
            if (!loft.IsDone())
            {
                outError = QStringLiteral("多截面放样曲面拟合失败，请检查截面顺序是否一致。");
                return TopoDS_Shape();
            }
            return loft.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("多截面放样几何求解异常。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applyLoftThroughSectionsFeature(const std::vector<TopoDS_Shape>& sectionWorldShapes,
                                                                 bool ruledStraight,
                                                                 FeatureBoolMode boolMode,
                                                                 uint32_t targetNodeId,
                                                                 const QString& featureName,
                                                                 QString& outError,
                                                                 uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape lofted = buildLoftThroughSectionsShape(sectionWorldShapes, ruledStraight, outError);
        if (lofted.IsNull())
            return 0;
        return commitFeatureToolShape(
            lofted, boolMode, targetNodeId, featureName, QColor(124, 178, 206), outError, outAffectedNodeId);
    }

    // =========================================================================
    // 10. 细节修饰增强：三模式倒斜角、侧面拔模、曲面偏置加厚
    // =========================================================================
    uint32_t MxAssemblyDocument::applyAdvancedChamfer(uint32_t nodeId,
                                                      const std::vector<uint32_t>& edgeSubIndices,
                                                      ChamferMode mode,
                                                      double dist1Mm,
                                                      double dist2OrAngle,
                                                      QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请选择一个实体部件或拓扑边执行倒斜角。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        TopoDS_Shape chamfered;
        try
        {
            BRepFilletAPI_MakeChamfer mk(p->shape);
            TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
            TopExp::MapShapesAndAncestors(p->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);

            const double d1 = std::max(0.05, dist1Mm);
            int added = 0;

            auto addOneEdge = [&](const TopoDS_Edge& edge) {
                if (!edgeFaceMap.Contains(edge) || edgeFaceMap.FindFromKey(edge).Extent() < 2)
                    return;
                const TopoDS_Face refFace = TopoDS::Face(edgeFaceMap.FindFromKey(edge).First());
                if (mode == ChamferMode::Symmetric)
                {
                    mk.Add(d1, d1, edge, refFace);
                }
                else if (mode == ChamferMode::TwoDistances)
                {
                    mk.Add(d1, std::max(0.05, dist2OrAngle), edge, refFace);
                }
                else
                {
                    const double angRad = std::clamp(dist2OrAngle, 5.0, 85.0) * (kPiVal / 180.0);
                    mk.AddDA(d1, angRad, edge, refFace);
                }
                ++added;
            };

            if (!edgeSubIndices.empty())
            {
                for (uint32_t eIdx : edgeSubIndices)
                {
                    if (eIdx >= 1 && static_cast<int>(eIdx) <= p->edgeMap.Extent())
                        addOneEdge(TopoDS::Edge(p->edgeMap(static_cast<int>(eIdx))));
                }
            }
            else
            {
                for (int i = 1; i <= edgeFaceMap.Extent(); ++i)
                {
                    if (edgeFaceMap(i).Extent() >= 2)
                        addOneEdge(TopoDS::Edge(edgeFaceMap.FindKey(i)));
                }
            }

            if (added == 0)
            {
                outError = QStringLiteral("未找到可倒斜角的有效实体边。");
                return 0;
            }
            mk.Build();
            if (!mk.IsDone())
            {
                outError = QStringLiteral("倒斜角尺寸超出邻面宽度限制，请减小倒角距离。");
                return 0;
            }
            chamfered = mk.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("倒斜角特征构造异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            n->name + QStringLiteral("_倒角%1").arg(dist1Mm), chamfered, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applyDraftFaces(uint32_t nodeId,
                                                 const std::vector<uint32_t>& faceSubIndices,
                                                 const QVector3D& pullDirWorld,
                                                 const QVector3D& neutralPointWorld,
                                                 double draftAngleDeg,
                                                 QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly || faceSubIndices.empty())
        {
            outError = QStringLiteral("请先拾取至少一个待拔模的平面或圆柱侧面。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        bool invOk = false;
        const QMatrix4x4 invW = n->worldTransform.inverted(&invOk);
        if (!invOk)
            return 0;

        const QVector3D localPull = invW.mapVector(pullDirWorld).normalized();
        const QVector3D localNeutralPt = invW.map(neutralPointWorld);
        const gp_Dir occtPull = safeDir(localPull);
        const gp_Pln neutralPln(gp_Pnt(localNeutralPt.x(), localNeutralPt.y(), localNeutralPt.z()), occtPull);
        const double angRad = std::clamp(draftAngleDeg, -60.0, 60.0) * (kPiVal / 180.0);

        TopoDS_Shape drafted;
        try
        {
            BRepOffsetAPI_DraftAngle algo(p->shape);
            int okCount = 0;
            for (uint32_t fIdx : faceSubIndices)
            {
                if (fIdx < 1 || static_cast<int>(fIdx) > p->faceMap.Extent())
                    continue;
                const TopoDS_Face f = TopoDS::Face(p->faceMap(static_cast<int>(fIdx)));
                algo.Add(f, occtPull, angRad, neutralPln);
                if (algo.AddDone())
                    ++okCount;
                else
                    algo.Remove(f);
            }
            if (okCount == 0)
            {
                outError = QStringLiteral("所选表面与拔模方向平行或不支持拔模倾斜。");
                return 0;
            }
            algo.Build();
            if (!algo.IsDone())
            {
                outError = QStringLiteral("拔模斜度 %1° 导致拓扑退化，请减小角度。").arg(draftAngleDeg);
                return 0;
            }
            drafted = algo.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("拔模特征几何求解异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            n->name + QStringLiteral("_拔模%1deg").arg(draftAngleDeg), drafted, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applyOffsetOrThickenShape(uint32_t nodeId,
                                                           double offsetThicknessMm,
                                                           QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请选择一个部件执行整体偏置或曲面加厚。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull() || std::abs(offsetThicknessMm) < 1.0e-4)
        {
            outError = QStringLiteral("偏置厚度不能为零。");
            return 0;
        }

        TopoDS_Shape offsetRes;
        try
        {
            BRepOffsetAPI_MakeOffsetShape mk;
            mk.PerformByJoin(p->shape, offsetThicknessMm, 1.0e-3);
            if (!mk.IsDone() || mk.Shape().IsNull())
            {
                outError = QStringLiteral("偏置距离 %1 mm 超出局部最小曲率半径。").arg(offsetThicknessMm);
                return 0;
            }
            offsetRes = mk.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("整体偏置加厚求解异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            n->name + QStringLiteral("_偏置%1").arg(offsetThicknessMm), offsetRes, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    // =========================================================================
    // 11. 关联复制与拆分：线性阵列、圆周阵列（享元实例 / 布尔合并）、镜像体、平面拆分体
    // =========================================================================
    std::vector<uint32_t> MxAssemblyDocument::applyLinearPattern(uint32_t sourceNodeId,
                                                                 const QVector3D& dir1World,
                                                                 int count1,
                                                                 double pitch1Mm,
                                                                 const QVector3D& dir2World,
                                                                 int count2,
                                                                 double pitch2Mm,
                                                                 bool uniteIntoSingleSolid,
                                                                 QString& outError)
    {
        std::vector<uint32_t> createdIds;
        const AssemblyNode* src = node(sourceNodeId);
        if (!src || src->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个源实体部件执行线性阵列。");
            return createdIds;
        }
        const PartPrototype* proto = prototype(src->protoId);
        if (!proto || proto->shape.IsNull())
            return createdIds;

        const int n1 = std::clamp(count1, 1, 200);
        const int n2 = std::clamp(count2, 1, 200);
        if (n1 * n2 <= 1)
        {
            outError = QStringLiteral("阵列总份数需大于 1。");
            return createdIds;
        }

        const QVector3D u1 = (dir1World.lengthSquared() > 1e-8f) ? dir1World.normalized() : QVector3D(1, 0, 0);
        const QVector3D u2 = (dir2World.lengthSquared() > 1e-8f) ? dir2World.normalized() : QVector3D(0, 1, 0);
        const uint32_t keepProtoId = src->protoId;
        const uint32_t parentId = (src->parentNodeId != 0) ? src->parentNodeId : m_rootNodeId;
        const QMatrix4x4 srcWorld = src->worldTransform;
        const QString baseName = src->name;
        const auto keepCol = src->colorOverride;
        const int keepTrans = src->transparencyPercent;

        QMatrix4x4 parentWorld;
        parentWorld.setToIdentity();
        if (const AssemblyNode* pn = node(parentId))
            parentWorld = pn->worldTransform;
        bool invOk = false;
        const QMatrix4x4 invParent = parentWorld.inverted(&invOk);

        if (!uniteIntoSingleSolid)
        {
            // 享元实例模式：零新增 B-Rep 内存、共享同一 GPU VB/IB 并自动走硬件 Instancing！
            int idx = 1;
            for (int i = 0; i < n1; ++i)
            {
                for (int j = 0; j < n2; ++j)
                {
                    if (i == 0 && j == 0)
                        continue;
                    ++idx;
                    const QVector3D delta = u1 * float(i * pitch1Mm) + u2 * float(j * pitch2Mm);
                    QMatrix4x4 shiftW;
                    shiftW.translate(delta);
                    const QMatrix4x4 instWorld = shiftW * srcWorld;
                    const QMatrix4x4 instLocal = invOk ? (invParent * instWorld) : instWorld;
                    const uint32_t nid = addAssemblyNode(
                        parentId, QStringLiteral("%1_阵列%2").arg(baseName).arg(idx),
                        false, keepProtoId, instLocal, keepCol, keepTrans);
                    createdIds.push_back(nid);
                }
            }
            updateWorldTransformsAndExplosion();
            return createdIds;
        }

        // 合并为单实体模式
        bool invSrcOk = false;
        const QMatrix4x4 invSrcW = srcWorld.inverted(&invSrcOk);
        if (!invSrcOk)
            return createdIds;

        try
        {
            TopoDS_Shape acc = proto->shape;
            TopTools_ListOfShape tools;
            for (int i = 0; i < n1; ++i)
            {
                for (int j = 0; j < n2; ++j)
                {
                    if (i == 0 && j == 0)
                        continue;
                    const QVector3D deltaW = u1 * float(i * pitch1Mm) + u2 * float(j * pitch2Mm);
                    const QVector3D deltaL = invSrcW.mapVector(deltaW);
                    gp_Trsf tr;
                    tr.SetTranslation(gp_Vec(deltaL.x(), deltaL.y(), deltaL.z()));
                    tools.Append(BRepBuilderAPI_Transform(proto->shape, tr, true).Shape());
                }
            }
            BRepAlgoAPI_Fuse fuser;
            TopTools_ListOfShape args;
            args.Append(acc);
            fuser.SetArguments(args);
            fuser.SetTools(tools);
            fuser.SetRunParallel(Standard_True);
            fuser.Build();
            if (fuser.IsDone() && !fuser.Shape().IsNull())
            {
                const QColor col = effectiveNodeColor(sourceNodeId);
                const uint32_t newPid = addPrototypeFromShape(baseName + QStringLiteral("_线性阵列"), fuser.Shape(), col);
                if (AssemblyNode* mn = mutableNode(sourceNodeId))
                    mn->protoId = newPid;
                createdIds.push_back(sourceNodeId);
                ++m_revision;
            }
        }
        catch (...)
        {
            outError = QStringLiteral("线性阵列布尔合并求解异常。");
        }
        return createdIds;
    }

    std::vector<uint32_t> MxAssemblyDocument::applyCircularPattern(uint32_t sourceNodeId,
                                                                   const QVector3D& axisOriginWorld,
                                                                   const QVector3D& axisDirWorld,
                                                                   int totalCount,
                                                                   double totalSpanDeg,
                                                                   bool uniteIntoSingleSolid,
                                                                   QString& outError)
    {
        std::vector<uint32_t> createdIds;
        const AssemblyNode* src = node(sourceNodeId);
        if (!src || src->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个源实体部件执行圆周阵列。");
            return createdIds;
        }
        const PartPrototype* proto = prototype(src->protoId);
        if (!proto || proto->shape.IsNull())
            return createdIds;

        const int cnt = std::clamp(totalCount, 2, 360);
        const QVector3D axis = (axisDirWorld.lengthSquared() > 1e-8f) ? axisDirWorld.normalized() : QVector3D(0, 0, 1);
        const bool fullCircle = (std::abs(totalSpanDeg - 360.0) < 1.0e-3);
        const double stepDeg = fullCircle ? (360.0 / cnt) : (totalSpanDeg / std::max(1, cnt - 1));

        const uint32_t keepProtoId = src->protoId;
        const uint32_t parentId = (src->parentNodeId != 0) ? src->parentNodeId : m_rootNodeId;
        const QMatrix4x4 srcWorld = src->worldTransform;
        const QString baseName = src->name;
        const auto keepCol = src->colorOverride;
        const int keepTrans = src->transparencyPercent;

        QMatrix4x4 parentWorld;
        parentWorld.setToIdentity();
        if (const AssemblyNode* pn = node(parentId))
            parentWorld = pn->worldTransform;
        bool invOk = false;
        const QMatrix4x4 invParent = parentWorld.inverted(&invOk);

        if (!uniteIntoSingleSolid)
        {
            for (int k = 1; k < cnt; ++k)
            {
                QMatrix4x4 rotW;
                rotW.translate(axisOriginWorld);
                rotW.rotate(float(k * stepDeg), axis);
                rotW.translate(-axisOriginWorld);
                const QMatrix4x4 instWorld = rotW * srcWorld;
                const QMatrix4x4 instLocal = invOk ? (invParent * instWorld) : instWorld;
                const uint32_t nid = addAssemblyNode(
                    parentId, QStringLiteral("%1_周向%2").arg(baseName).arg(k + 1),
                    false, keepProtoId, instLocal, keepCol, keepTrans);
                createdIds.push_back(nid);
            }
            updateWorldTransformsAndExplosion();
            return createdIds;
        }

        bool invSrcOk = false;
        const QMatrix4x4 invSrcW = srcWorld.inverted(&invSrcOk);
        if (!invSrcOk)
            return createdIds;

        try
        {
            const TopoDS_Shape worldBase = BRepBuilderAPI_Transform(proto->shape, toOcctTrsf(srcWorld), true).Shape();
            const gp_Ax1 ax(gp_Pnt(axisOriginWorld.x(), axisOriginWorld.y(), axisOriginWorld.z()), safeDir(axis));
            TopTools_ListOfShape tools;
            for (int k = 1; k < cnt; ++k)
            {
                gp_Trsf rot;
                rot.SetRotation(ax, (k * stepDeg) * (kPiVal / 180.0));
                tools.Append(BRepBuilderAPI_Transform(worldBase, rot, true).Shape());
            }
            BRepAlgoAPI_Fuse fuser;
            TopTools_ListOfShape args;
            args.Append(worldBase);
            fuser.SetArguments(args);
            fuser.SetTools(tools);
            fuser.SetRunParallel(Standard_True);
            fuser.Build();
            if (fuser.IsDone() && !fuser.Shape().IsNull())
            {
                const TopoDS_Shape backLocal = BRepBuilderAPI_Transform(fuser.Shape(), toOcctTrsf(invSrcW), true).Shape();
                const QColor col = effectiveNodeColor(sourceNodeId);
                const uint32_t newPid = addPrototypeFromShape(baseName + QStringLiteral("_圆周阵列"), backLocal, col);
                if (AssemblyNode* mn = mutableNode(sourceNodeId))
                    mn->protoId = newPid;
                createdIds.push_back(sourceNodeId);
                ++m_revision;
            }
        }
        catch (...)
        {
            outError = QStringLiteral("圆周阵列布尔合并求解异常。");
        }
        return createdIds;
    }

    uint32_t MxAssemblyDocument::applyMirrorBody(uint32_t sourceNodeId,
                                                 const QVector3D& planeOriginWorld,
                                                 const QVector3D& planeNormalWorld,
                                                 bool uniteWithOriginal,
                                                 QString& outError)
    {
        const AssemblyNode* src = node(sourceNodeId);
        if (!src || src->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个源实体部件执行平面镜像。");
            return 0;
        }
        const PartPrototype* proto = prototype(src->protoId);
        if (!proto || proto->shape.IsNull())
            return 0;

        try
        {
            const TopoDS_Shape worldSrc = BRepBuilderAPI_Transform(
                proto->shape, toOcctTrsf(src->worldTransform), true).Shape();
            gp_Trsf mirrorTr;
            mirrorTr.SetMirror(gp_Ax2(gp_Pnt(planeOriginWorld.x(), planeOriginWorld.y(), planeOriginWorld.z()),
                                      safeDir(planeNormalWorld)));
            // SetCopy = true 保证镜像翻转手性后拓扑面法向正确重建
            const TopoDS_Shape mirroredWorld = BRepBuilderAPI_Transform(worldSrc, mirrorTr, Standard_True).Shape();

            if (uniteWithOriginal)
            {
                uint32_t affected = 0;
                commitFeatureToolShape(
                    mirroredWorld, FeatureBoolMode::Unite, sourceNodeId,
                    QStringLiteral("镜像合并"), effectiveNodeColor(sourceNodeId), outError, &affected);
                return affected;
            }

            QMatrix4x4 ident;
            ident.setToIdentity();
            const uint32_t parentId = (src->parentNodeId != 0) ? src->parentNodeId : m_rootNodeId;
            const QColor col = effectiveNodeColor(sourceNodeId);
            QMatrix4x4 parentW;
            parentW.setToIdentity();
            if (const AssemblyNode* pn = node(parentId))
                parentW = pn->worldTransform;
            bool invOk = false;
            const QMatrix4x4 invParent = parentW.inverted(&invOk);
            const TopoDS_Shape inParentSpace = invOk
                ? BRepBuilderAPI_Transform(mirroredWorld, toOcctTrsf(invParent), true).Shape()
                : mirroredWorld;

            return addCustomShapePart(parentId, src->name + QStringLiteral("_镜像"),
                                      inParentSpace, ident, col, src->transparencyPercent);
        }
        catch (...)
        {
            outError = QStringLiteral("平面镜像体几何变换异常。");
            return 0;
        }
    }

    std::vector<uint32_t> MxAssemblyDocument::applySplitBodyByPlane(uint32_t targetNodeId,
                                                                    const QVector3D& planeOriginWorld,
                                                                    const QVector3D& planeNormalWorld,
                                                                    QString& outError)
    {
        std::vector<uint32_t> resultNodes;
        const AssemblyNode* target = node(targetNodeId);
        if (!target || target->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个实体部件执行平面拆分体。");
            return resultNodes;
        }
        const PartPrototype* proto = prototype(target->protoId);
        if (!proto || proto->shape.IsNull())
            return resultNodes;

        bool invOk = false;
        const QMatrix4x4 invW = target->worldTransform.inverted(&invOk);
        if (!invOk)
            return resultNodes;

        const QVector3D localPt  = invW.map(planeOriginWorld);
        const QVector3D localNrm = invW.mapVector(planeNormalWorld).normalized();
        const double extent = std::max(200.0, double(proto->localBounds.diagonal()) * 2.5);

        try
        {
            const gp_Pln pln(gp_Pnt(localPt.x(), localPt.y(), localPt.z()), safeDir(localNrm));
            const TopoDS_Face cutterFace = BRepBuilderAPI_MakeFace(pln, -extent, extent, -extent, extent).Face();

            BRepAlgoAPI_Splitter splitter;
            TopTools_ListOfShape args, tools;
            args.Append(proto->shape);
            tools.Append(cutterFace);
            splitter.SetArguments(args);
            splitter.SetTools(tools);
            splitter.SetRunParallel(Standard_True);
            splitter.Build();
            if (!splitter.IsDone())
            {
                outError = QStringLiteral("拆分平面求解失败。");
                return resultNodes;
            }

            std::vector<TopoDS_Shape> subSolids;
            for (TopExp_Explorer expS(splitter.Shape(), TopAbs_SOLID); expS.More(); expS.Next())
                subSolids.push_back(expS.Current());

            if (subSolids.size() < 2)
            {
                outError = QStringLiteral("拆分平面未穿过目标实体内部，未产生 2 个及以上分体。");
                return resultNodes;
            }

            const QColor baseCol = effectiveNodeColor(targetNodeId);
            const QString baseName = target->name;
            const uint32_t parentId = (target->parentNodeId != 0) ? target->parentNodeId : m_rootNodeId;
            const QMatrix4x4 keepLocalTr = target->localTransform;
            const int keepTrans = target->transparencyPercent;

            // 第 1 块更新回原节点，其余分块作为同级独立部件挂入装配树
            const uint32_t pid0 = addPrototypeFromShape(baseName + QStringLiteral("_分体1"), subSolids[0], baseCol);
            if (AssemblyNode* mn = mutableNode(targetNodeId))
                mn->protoId = pid0;
            resultNodes.push_back(targetNodeId);

            for (std::size_t k = 1; k < subSolids.size(); ++k)
            {
                const QColor splitCol = baseCol.lighter(108 + static_cast<int>((k % 3) * 8));
                const uint32_t pidK = addPrototypeFromShape(
                    QStringLiteral("%1_分体%2").arg(baseName).arg(k + 1), subSolids[k], splitCol);
                const uint32_t nidK = addAssemblyNode(
                    parentId, QStringLiteral("%1_分体%2").arg(baseName).arg(k + 1),
                    false, pidK, keepLocalTr, splitCol, keepTrans);
                resultNodes.push_back(nidK);
            }
            updateWorldTransformsAndExplosion();
        }
        catch (...)
        {
            outError = QStringLiteral("平面拆分体内核求解异常。");
        }
        return resultNodes;
    }

    // =========================================================================
    // 12. 无历史同步建模 (Synchronous Direct Modeling，适用于任意外部导入 STEP / B-Rep)
    //     12.1 移动/拉出面与偏置区域 (Pull / Move Face & Offset Region)
    //     12.2 删除面自动愈合 (Delete Face & Heal via BRepAlgoAPI_Defeaturing)
    //     12.3 无历史调整圆孔直径 (Synchronous Resize Hole，支持同径孔阵列同步改径)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildSyncPullFacePreviewTool(uint32_t nodeId,
                                                                  const std::vector<uint32_t>& faceSubIndices,
                                                                  double signedDistanceMm,
                                                                  const QVector3D& customDirWorld,
                                                                  bool& outIsSubtractCut,
                                                                  QString& outError) const
    {
        outIsSubtractCut = (signedDistanceMm < 0.0);
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly || faceSubIndices.empty())
        {
            outError = QStringLiteral("请先拾取至少一个待拉出或推进的模型表面。");
            return TopoDS_Shape();
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull() || std::abs(signedDistanceMm) < 1.0e-4)
        {
            outError = QStringLiteral("拉出/移动距离不能为零。");
            return TopoDS_Shape();
        }

        const uint32_t f0 = faceSubIndices.front();
        if (f0 < 1 || static_cast<int>(f0) > p->faceMap.Extent())
            return TopoDS_Shape();

        QVector3D dirW = customDirWorld;
        if (dirW.lengthSquared() < 1.0e-8f)
        {
            if (static_cast<std::size_t>(f0) < p->faceMeta.size() &&
                p->faceMeta[f0].axis.lengthSquared() > 1.0e-6f)
            {
                dirW = n->worldTransform.mapVector(p->faceMeta[f0].axis);
            }
        }
        if (dirW.lengthSquared() < 1.0e-8f)
            dirW = QVector3D(0.0f, 0.0f, 1.0f);
        dirW.normalize();

        try
        {
            constexpr double kOverlapEps = 0.05;
            TopTools_ListOfShape prisms;
            for (uint32_t fIdx : faceSubIndices)
            {
                if (fIdx < 1 || static_cast<int>(fIdx) > p->faceMap.Extent())
                    continue;
                TopoDS_Shape wFace = extractSubShapeInWorld(nodeId, TopoKind::Face, fIdx, 0.0f);
                if (wFace.IsNull())
                    continue;

                QVector3D fDir = dirW;
                if (customDirWorld.lengthSquared() < 1.0e-8f &&
                    static_cast<std::size_t>(fIdx) < p->faceMeta.size() &&
                    p->faceMeta[fIdx].axis.lengthSquared() > 1.0e-6f)
                {
                    fDir = n->worldTransform.mapVector(p->faceMeta[fIdx].axis).normalized();
                }

                // 向原实体侧微量嵌入 kOverlapEps，确保 Fuse / Cut 交界严格流形且经 UnifySameDomain 无缝消去接缝！
                if (signedDistanceMm > 0.0)
                {
                    gp_Trsf backShift;
                    backShift.SetTranslation(gp_Vec(-fDir.x() * kOverlapEps, -fDir.y() * kOverlapEps, -fDir.z() * kOverlapEps));
                    wFace = BRepBuilderAPI_Transform(wFace, backShift, true).Shape();
                    const double len = signedDistanceMm + kOverlapEps;
                    prisms.Append(BRepPrimAPI_MakePrism(
                        wFace, gp_Vec(fDir.x() * len, fDir.y() * len, fDir.z() * len), true).Shape());
                }
                else
                {
                    gp_Trsf outShift;
                    outShift.SetTranslation(gp_Vec(fDir.x() * kOverlapEps, fDir.y() * kOverlapEps, fDir.z() * kOverlapEps));
                    wFace = BRepBuilderAPI_Transform(wFace, outShift, true).Shape();
                    const double len = std::abs(signedDistanceMm) + kOverlapEps;
                    prisms.Append(BRepPrimAPI_MakePrism(
                        wFace, gp_Vec(-fDir.x() * len, -fDir.y() * len, -fDir.z() * len), true).Shape());
                }
            }
            if (prisms.IsEmpty())
                return TopoDS_Shape();
            TopoDS_Shape acc = prisms.First();
            TopTools_ListIteratorOfListOfShape it(prisms);
            if (it.More())
                it.Next();
            for (; it.More(); it.Next())
                acc = BRepAlgoAPI_Fuse(acc, it.Value()).Shape();
            return acc;
        }
        catch (...)
        {
            outError = QStringLiteral("同步拉出/移动面扫掠体构造异常。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applySyncPullOrOffsetFaces(uint32_t nodeId,
                                                            const std::vector<uint32_t>& faceSubIndices,
                                                            double signedDistanceMm,
                                                            const QVector3D& customDirWorld,
                                                            QString& outError)
    {
        bool isCut = false;
        const TopoDS_Shape tool = buildSyncPullFacePreviewTool(
            nodeId, faceSubIndices, signedDistanceMm, customDirWorld, isCut, outError);
        if (tool.IsNull())
            return 0;

        uint32_t affected = 0;
        return commitFeatureToolShape(
            tool,
            isCut ? FeatureBoolMode::Subtract : FeatureBoolMode::Unite,
            nodeId,
            QStringLiteral("同步移动面"),
            effectiveNodeColor(nodeId),
            outError,
            &affected);
    }

    uint32_t MxAssemblyDocument::applySyncDeleteFacesAndHeal(uint32_t nodeId,
                                                             const std::vector<uint32_t>& faceSubIndices,
                                                             QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly || faceSubIndices.empty())
        {
            outError = QStringLiteral("请先拾取待删除并自动愈合的特征面，如圆孔壁、圆角面、倒角面或凹槽面。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        TopoDS_Shape healed;
        try
        {
            TopTools_ListOfShape facesToRemove;
            for (uint32_t fIdx : faceSubIndices)
            {
                if (fIdx >= 1 && static_cast<int>(fIdx) <= p->faceMap.Extent())
                    facesToRemove.Append(p->faceMap(static_cast<int>(fIdx)));
            }
            if (facesToRemove.IsEmpty())
            {
                outError = QStringLiteral("未找到有效的待移除表面拓扑。");
                return 0;
            }

            BRepAlgoAPI_Defeaturing defeaturer;
            defeaturer.SetShape(p->shape);
            defeaturer.AddFacesToRemove(facesToRemove);
            defeaturer.SetRunParallel(Standard_True);
            defeaturer.SetToFillHistory(Standard_False);
            defeaturer.Build();
            if (!defeaturer.IsDone() || defeaturer.Shape().IsNull())
            {
                outError = QStringLiteral("相邻曲面无法自然延展封闭所删除的特征面，请将同一特征的全部封闭面一并选中。");
                return 0;
            }
            healed = unifyCleanDomain(defeaturer.Shape());
        }
        catch (...)
        {
            outError = QStringLiteral("无历史删除面愈合求解异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            n->name + QStringLiteral("_删除面愈合"), healed, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applySyncResizeHole(uint32_t nodeId,
                                                     const std::vector<uint32_t>& holeFaceSubIndices,
                                                     double newDiameterMm,
                                                     QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly || holeFaceSubIndices.empty())
        {
            outError = QStringLiteral("请先拾取一个或多个圆柱孔内壁面以调整孔径。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        const double rNew = 0.5 * std::max(0.2, newDiameterMm);

        struct HoleRecord
        {
            uint32_t faceIdx = 0;
            QVector3D endA;
            QVector3D endB;
            QVector3D axis;
            double oldRadius = 0.0;
        };
        std::vector<HoleRecord> holes;
        for (uint32_t fIdx : holeFaceSubIndices)
        {
            if (fIdx < 1 || static_cast<int>(fIdx) > p->faceMap.Extent() ||
                static_cast<std::size_t>(fIdx) >= p->faceMeta.size())
            {
                continue;
            }
            const AnalyticFeatureMeta& fm = p->faceMeta[fIdx];
            if (fm.kind != AnalyticFeatureMeta::FeatureKind::Cylinder || fm.radius <= 0.05)
                continue;
            holes.push_back({fIdx, fm.axisEndA, fm.axisEndB, fm.axis.normalized(), fm.radius});
        }

        if (holes.empty())
        {
            outError = QStringLiteral("所选表面不是有效的解析圆柱孔面，请点击圆柱孔壁。");
            return 0;
        }

        TopoDS_Shape working = p->shape;
        try
        {
            // 第 1 步：若存在缩径孔 (rNew < oldRadius)，先用 BRepAlgoAPI_Defeaturing 愈合原孔面（或同轴回填）
            TopTools_ListOfShape shrinkFaces;
            for (const auto& h : holes)
            {
                if (rNew < h.oldRadius - 1.0e-5)
                    shrinkFaces.Append(p->faceMap(static_cast<int>(h.faceIdx)));
            }
            if (!shrinkFaces.IsEmpty())
            {
                BRepAlgoAPI_Defeaturing df;
                df.SetShape(working);
                df.AddFacesToRemove(shrinkFaces);
                df.SetRunParallel(Standard_True);
                df.SetToFillHistory(Standard_False);
                df.Build();
                if (df.IsDone() && !df.Shape().IsNull())
                {
                    working = unifyCleanDomain(df.Shape());
                }
                else
                {
                    // 兜底：同轴实心圆柱塞回填 Fuse 后同域面合并
                    for (const auto& h : holes)
                    {
                        if (rNew >= h.oldRadius - 1.0e-5)
                            continue;
                        const QVector3D spanVec = h.endB - h.endA;
                        const double len = std::max(0.5, double(spanVec.length()));
                        const QVector3D dir = (spanVec.lengthSquared() > 1e-6f) ? spanVec.normalized() : h.axis;
                        const gp_Ax2 plugAx(gp_Pnt(h.endA.x(), h.endA.y(), h.endA.z()), safeDir(dir));
                        const TopoDS_Shape plug = BRepPrimAPI_MakeCylinder(plugAx, h.oldRadius + 0.02, len).Shape();
                        working = BRepAlgoAPI_Fuse(working, plug).Shape();
                    }
                    working = unifyCleanDomain(working);
                }
            }

            // 第 2 步：沿每条原孔精确轴线段两端微量外扩 0.4 mm 执行新孔径圆柱布尔切除
            TopTools_ListOfShape drillTools;
            for (const auto& h : holes)
            {
                if (std::abs(rNew - h.oldRadius) <= 1.0e-5)
                    continue;
                QVector3D spanVec = h.endB - h.endA;
                QVector3D dir = (spanVec.lengthSquared() > 1e-6f) ? spanVec.normalized() : h.axis;
                double spanLen = double(spanVec.length());
                if (spanLen < 0.2)
                    spanLen = std::max(10.0, h.oldRadius * 4.0);

                constexpr double kEps = 0.4;
                const QVector3D pStart = h.endA - dir * float(kEps);
                const gp_Ax2 boreAx(gp_Pnt(pStart.x(), pStart.y(), pStart.z()), safeDir(dir));
                drillTools.Append(BRepPrimAPI_MakeCylinder(boreAx, rNew, spanLen + 2.0 * kEps).Shape());
            }

            if (!drillTools.IsEmpty())
            {
                BRepAlgoAPI_Cut cutter;
                TopTools_ListOfShape args;
                args.Append(working);
                cutter.SetArguments(args);
                cutter.SetTools(drillTools);
                cutter.SetFuzzyValue(1.0e-4);
                cutter.SetRunParallel(Standard_True);
                cutter.Build();
                if (!cutter.IsDone() || cutter.Shape().IsNull())
                {
                    outError = QStringLiteral("调整孔径至 Ø%1 mm 时布尔切除失败，请检查新孔径是否穿透零件外壁。").arg(newDiameterMm);
                    return 0;
                }
                working = unifyCleanDomain(cutter.Shape());
            }
        }
        catch (...)
        {
            outError = QStringLiteral("无历史调整孔径内核求解异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(
            n->name + QStringLiteral("_改径Ø%1").arg(newDiameterMm), working, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }
} // namespace MxGeo
