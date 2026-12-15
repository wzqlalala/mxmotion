#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Defeaturing.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Builder.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>

namespace MxGeo
{
    namespace
    {
        constexpr double kPiPv = 3.14159265358979323846;

        gp_Trsf toTrsfPv(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        gp_Dir safeDirPv(const QVector3D& v, const gp_Dir& fb = gp_Dir(0, 0, 1))
        {
            if (v.lengthSquared() < 1.0e-10f)
                return fb;
            const QVector3D n = v.normalized();
            return gp_Dir(n.x(), n.y(), n.z());
        }

        TopoDS_Shape toWorldPv(const TopoDS_Shape& localShape, const QMatrix4x4& worldMtx)
        {
            if (localShape.IsNull())
                return TopoDS_Shape();
            return BRepBuilderAPI_Transform(localShape, toTrsfPv(worldMtx), true).Shape();
        }
    } // namespace

    TopoDS_Shape MxAssemblyDocument::buildEdgeFilletPreviewWorldShape(uint32_t nodeId,
                                                                      const std::vector<uint32_t>& edgeSubIndices,
                                                                      double radiusMm,
                                                                      QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || edgeSubIndices.empty() || radiusMm <= 0.05)
            return TopoDS_Shape();

        try
        {
            BRepFilletAPI_MakeFillet mk(p->shape);
            int added = 0;
            for (uint32_t eIdx : edgeSubIndices)
            {
                if (eIdx >= 1 && static_cast<int>(eIdx) <= p->edgeMap.Extent())
                {
                    mk.Add(radiusMm, TopoDS::Edge(p->edgeMap(static_cast<int>(eIdx))));
                    ++added;
                }
            }
            if (added == 0)
                return TopoDS_Shape();
            mk.Build();
            if (!mk.IsDone() || mk.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(mk.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("圆角预览超出曲率极限");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildAdvancedChamferPreviewWorldShape(uint32_t nodeId,
                                                                           const std::vector<uint32_t>& edgeSubIndices,
                                                                           ChamferMode mode,
                                                                           double dist1Mm,
                                                                           double dist2OrAngle,
                                                                           QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || edgeSubIndices.empty() || dist1Mm <= 0.05)
            return TopoDS_Shape();

        try
        {
            BRepFilletAPI_MakeChamfer mk(p->shape);
            TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
            TopExp::MapShapesAndAncestors(p->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);

            int added = 0;
            for (uint32_t eIdx : edgeSubIndices)
            {
                if (eIdx < 1 || static_cast<int>(eIdx) > p->edgeMap.Extent())
                    continue;
                const TopoDS_Edge edge = TopoDS::Edge(p->edgeMap(static_cast<int>(eIdx)));
                if (!edgeFaceMap.Contains(edge) || edgeFaceMap.FindFromKey(edge).Extent() < 2)
                    continue;
                const TopoDS_Face refFace = TopoDS::Face(edgeFaceMap.FindFromKey(edge).First());
                if (mode == ChamferMode::Symmetric)
                    mk.Add(dist1Mm, dist1Mm, edge, refFace);
                else if (mode == ChamferMode::TwoDistances)
                    mk.Add(dist1Mm, std::max(0.05, dist2OrAngle), edge, refFace);
                else
                    mk.AddDA(dist1Mm, std::clamp(dist2OrAngle, 5.0, 85.0) * (kPiPv / 180.0), edge, refFace);
                ++added;
            }
            if (added == 0)
                return TopoDS_Shape();
            mk.Build();
            if (!mk.IsDone() || mk.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(mk.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("倒角预览超出邻面限制");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildShellHollowPreviewWorldShape(uint32_t nodeId,
                                                                       const std::vector<uint32_t>& openFaceSubIndices,
                                                                       double wallThicknessMm,
                                                                       QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || openFaceSubIndices.empty() || std::abs(wallThicknessMm) < 0.05)
            return TopoDS_Shape();

        try
        {
            TopTools_ListOfShape closingFaces;
            for (uint32_t fIdx : openFaceSubIndices)
                if (fIdx >= 1 && static_cast<int>(fIdx) <= p->faceMap.Extent())
                    closingFaces.Append(p->faceMap(static_cast<int>(fIdx)));
            if (closingFaces.IsEmpty())
                return TopoDS_Shape();

            BRepOffsetAPI_MakeThickSolid mkShell;
            mkShell.MakeThickSolidByJoin(p->shape, closingFaces, -std::abs(wallThicknessMm), 1.0e-3);
            if (!mkShell.IsDone() || mkShell.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(mkShell.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("抽壳预览求解异常");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildDraftFacesPreviewWorldShape(uint32_t nodeId,
                                                                      const std::vector<uint32_t>& faceSubIndices,
                                                                      const QVector3D& pullDirWorld,
                                                                      const QVector3D& neutralPointWorld,
                                                                      double draftAngleDeg,
                                                                      QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || faceSubIndices.empty() || std::abs(draftAngleDeg) < 0.05)
            return TopoDS_Shape();

        bool invOk = false;
        const QMatrix4x4 invW = n->worldTransform.inverted(&invOk);
        if (!invOk)
            return TopoDS_Shape();

        try
        {
            const QVector3D localPull = invW.mapVector(pullDirWorld).normalized();
            const QVector3D localPt   = invW.map(neutralPointWorld);
            const gp_Dir occtPull     = safeDirPv(localPull);
            const gp_Pln neutralPln(gp_Pnt(localPt.x(), localPt.y(), localPt.z()), occtPull);
            const double angRad = std::clamp(draftAngleDeg, -60.0, 60.0) * (kPiPv / 180.0);

            BRepOffsetAPI_DraftAngle algo(p->shape);
            int okCnt = 0;
            for (uint32_t fIdx : faceSubIndices)
            {
                if (fIdx < 1 || static_cast<int>(fIdx) > p->faceMap.Extent())
                    continue;
                const TopoDS_Face f = TopoDS::Face(p->faceMap(static_cast<int>(fIdx)));
                algo.Add(f, occtPull, angRad, neutralPln);
                if (algo.AddDone()) ++okCnt;
                else algo.Remove(f);
            }
            if (okCnt == 0)
                return TopoDS_Shape();
            algo.Build();
            if (!algo.IsDone() || algo.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(algo.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("拔模预览异常");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildOffsetThickenPreviewWorldShape(uint32_t nodeId,
                                                                         double offsetThicknessMm,
                                                                         QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || std::abs(offsetThicknessMm) < 0.05)
            return TopoDS_Shape();

        try
        {
            BRepOffsetAPI_MakeOffsetShape mk;
            mk.PerformByJoin(p->shape, offsetThicknessMm, 1.0e-3);
            if (!mk.IsDone() || mk.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(mk.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("偏置加厚预览异常");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildBooleanPreviewWorldShape(BooleanOp op,
                                                                   uint32_t targetNodeId,
                                                                   uint32_t toolNodeId,
                                                                   QString& outError) const
    {
        const AssemblyNode* tNode = node(targetNodeId);
        const AssemblyNode* uNode = node(toolNodeId);
        if (!tNode || !uNode || tNode->isSubAssembly || uNode->isSubAssembly || targetNodeId == toolNodeId)
            return TopoDS_Shape();
        const PartPrototype* tProto = prototype(tNode->protoId);
        const PartPrototype* uProto = prototype(uNode->protoId);
        if (!tProto || !uProto || tProto->shape.IsNull() || uProto->shape.IsNull())
            return TopoDS_Shape();

        try
        {
            const TopoDS_Shape wTarget = toWorldPv(tProto->shape, tNode->worldTransform);
            const TopoDS_Shape wTool   = toWorldPv(uProto->shape, uNode->worldTransform);
            if (op == BooleanOp::Fuse)
            {
                BRepAlgoAPI_Fuse algo(wTarget, wTool);
                algo.Build();
                return algo.IsDone() ? algo.Shape() : TopoDS_Shape();
            }
            if (op == BooleanOp::Cut)
            {
                BRepAlgoAPI_Cut algo(wTarget, wTool);
                algo.Build();
                return algo.IsDone() ? algo.Shape() : TopoDS_Shape();
            }
            BRepAlgoAPI_Common algo(wTarget, wTool);
            algo.Build();
            return algo.IsDone() ? algo.Shape() : TopoDS_Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("布尔预览异常");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildLinearPatternPreviewWorldShape(uint32_t sourceNodeId,
                                                                         const QVector3D& dir1World,
                                                                         int count1,
                                                                         double pitch1Mm,
                                                                         const QVector3D& dir2World,
                                                                         int count2,
                                                                         double pitch2Mm,
                                                                         QString& /*outError*/) const
    {
        const AssemblyNode* src = node(sourceNodeId);
        const PartPrototype* proto = src ? prototype(src->protoId) : nullptr;
        if (!src || src->isSubAssembly || !proto || proto->shape.IsNull())
            return TopoDS_Shape();

        const int n1 = std::clamp(count1, 1, 24);
        const int n2 = std::clamp(count2, 1, 24);
        if (n1 * n2 <= 1)
            return TopoDS_Shape();

        const QVector3D u1 = (dir1World.lengthSquared() > 1e-8f) ? dir1World.normalized() : QVector3D(1, 0, 0);
        const QVector3D u2 = (dir2World.lengthSquared() > 1e-8f) ? dir2World.normalized() : QVector3D(0, 1, 0);
        const TopoDS_Shape worldBase = toWorldPv(proto->shape, src->worldTransform);

        TopoDS_Compound comp;
        BRep_Builder bb;
        bb.MakeCompound(comp);
        int cap = 0;
        for (int i = 0; i < n1 && cap < 48; ++i)
        {
            for (int j = 0; j < n2 && cap < 48; ++j)
            {
                if (i == 0 && j == 0)
                    continue;
                const QVector3D d = u1 * float(i * pitch1Mm) + u2 * float(j * pitch2Mm);
                gp_Trsf shift;
                shift.SetTranslation(gp_Vec(d.x(), d.y(), d.z()));
                bb.Add(comp, BRepBuilderAPI_Transform(worldBase, shift, true).Shape());
                ++cap;
            }
        }
        return (cap > 0) ? TopoDS_Shape(comp) : TopoDS_Shape();
    }

    TopoDS_Shape MxAssemblyDocument::buildCircularPatternPreviewWorldShape(uint32_t sourceNodeId,
                                                                           const QVector3D& axisOriginWorld,
                                                                           const QVector3D& axisDirWorld,
                                                                           int totalCount,
                                                                           double totalSpanDeg,
                                                                           QString& /*outError*/) const
    {
        const AssemblyNode* src = node(sourceNodeId);
        const PartPrototype* proto = src ? prototype(src->protoId) : nullptr;
        if (!src || src->isSubAssembly || !proto || proto->shape.IsNull() || totalCount < 2)
            return TopoDS_Shape();

        const int cnt = std::clamp(totalCount, 2, 48);
        const QVector3D axis = (axisDirWorld.lengthSquared() > 1e-8f) ? axisDirWorld.normalized() : QVector3D(0, 0, 1);
        const bool fullCircle = (std::abs(totalSpanDeg - 360.0) < 1.0e-3);
        const double stepDeg = fullCircle ? (360.0 / cnt) : (totalSpanDeg / std::max(1, cnt - 1));
        const TopoDS_Shape worldBase = toWorldPv(proto->shape, src->worldTransform);
        const gp_Ax1 ax(gp_Pnt(axisOriginWorld.x(), axisOriginWorld.y(), axisOriginWorld.z()), safeDirPv(axis));

        TopoDS_Compound comp;
        BRep_Builder bb;
        bb.MakeCompound(comp);
        for (int k = 1; k < cnt; ++k)
        {
            gp_Trsf rot;
            rot.SetRotation(ax, (k * stepDeg) * (kPiPv / 180.0));
            bb.Add(comp, BRepBuilderAPI_Transform(worldBase, rot, true).Shape());
        }
        return comp;
    }

    TopoDS_Shape MxAssemblyDocument::buildMirrorBodyPreviewWorldShape(uint32_t sourceNodeId,
                                                                      const QVector3D& planeOriginWorld,
                                                                      const QVector3D& planeNormalWorld,
                                                                      QString& /*outError*/) const
    {
        const AssemblyNode* src = node(sourceNodeId);
        const PartPrototype* proto = src ? prototype(src->protoId) : nullptr;
        if (!src || src->isSubAssembly || !proto || proto->shape.IsNull())
            return TopoDS_Shape();

        try
        {
            const TopoDS_Shape worldSrc = toWorldPv(proto->shape, src->worldTransform);
            gp_Trsf mirrorTr;
            mirrorTr.SetMirror(gp_Ax2(gp_Pnt(planeOriginWorld.x(), planeOriginWorld.y(), planeOriginWorld.z()),
                                      safeDirPv(planeNormalWorld)));
            return BRepBuilderAPI_Transform(worldSrc, mirrorTr, Standard_True).Shape();
        }
        catch (...)
        {
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildSplitPlaneCutterPreviewWorldShape(uint32_t targetNodeId,
                                                                            const QVector3D& planeOriginWorld,
                                                                            const QVector3D& planeNormalWorld) const
    {
        double halfExt = 90.0;
        if (const AssemblyNode* t = node(targetNodeId))
        {
            if (const PartPrototype* p = prototype(t->protoId); p && p->localBounds.isValid())
                halfExt = std::max(45.0, double(p->localBounds.diagonal()) * 0.72);
        }
        try
        {
            const gp_Pln pln(gp_Pnt(planeOriginWorld.x(), planeOriginWorld.y(), planeOriginWorld.z()),
                             safeDirPv(planeNormalWorld));
            return BRepBuilderAPI_MakeFace(pln, -halfExt, halfExt, -halfExt, halfExt).Face();
        }
        catch (...)
        {
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildSyncDeleteFacesPreviewWorldShape(uint32_t nodeId,
                                                                           const std::vector<uint32_t>& faceSubIndices,
                                                                           QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || faceSubIndices.empty())
            return TopoDS_Shape();

        try
        {
            TopTools_ListOfShape facesToRemove;
            for (uint32_t fIdx : faceSubIndices)
                if (fIdx >= 1 && static_cast<int>(fIdx) <= p->faceMap.Extent())
                    facesToRemove.Append(p->faceMap(static_cast<int>(fIdx)));
            if (facesToRemove.IsEmpty())
                return TopoDS_Shape();

            BRepAlgoAPI_Defeaturing df;
            df.SetShape(p->shape);
            df.AddFacesToRemove(facesToRemove);
            df.SetRunParallel(Standard_True);
            df.SetToFillHistory(Standard_False);
            df.Build();
            if (!df.IsDone() || df.Shape().IsNull())
                return TopoDS_Shape();
            return toWorldPv(df.Shape(), n->worldTransform);
        }
        catch (...)
        {
            outError = QStringLiteral("删除面愈合预览异常");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildSyncResizeHolePreviewWorldShape(uint32_t nodeId,
                                                                          const std::vector<uint32_t>& holeFaceSubIndices,
                                                                          double newDiameterMm,
                                                                          QString& outError) const
    {
        const AssemblyNode* n = node(nodeId);
        const PartPrototype* p = n ? prototype(n->protoId) : nullptr;
        if (!n || n->isSubAssembly || !p || p->shape.IsNull() || holeFaceSubIndices.empty() || newDiameterMm <= 0.2)
            return TopoDS_Shape();

        const double rNew = 0.5 * newDiameterMm;
        TopoDS_Compound comp;
        BRep_Builder bb;
        bb.MakeCompound(comp);
        int cnt = 0;

        try
        {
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
                QVector3D spanVec = fm.axisEndB - fm.axisEndA;
                QVector3D dir = (spanVec.lengthSquared() > 1e-6f) ? spanVec.normalized() : fm.axis.normalized();
                double spanLen = double(spanVec.length());
                if (spanLen < 0.2)
                    spanLen = std::max(10.0, fm.radius * 4.0);
                const QVector3D pStart = fm.axisEndA - dir * 0.3f;
                const gp_Ax2 boreAx(gp_Pnt(pStart.x(), pStart.y(), pStart.z()), safeDirPv(dir));
                const TopoDS_Shape localCyl = BRepPrimAPI_MakeCylinder(boreAx, rNew, spanLen + 0.6).Shape();
                bb.Add(comp, toWorldPv(localCyl, n->worldTransform));
                ++cnt;
            }
        }
        catch (...)
        {
            outError = QStringLiteral("调整孔径预览异常");
            return TopoDS_Shape();
        }
        return (cnt > 0) ? TopoDS_Shape(comp) : TopoDS_Shape();
    }
} // namespace MxGeo
