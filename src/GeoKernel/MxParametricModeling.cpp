#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeFix_Solid.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>

namespace MxGeo
{
    namespace
    {
        gp_Trsf qMtxToOcctTrsf(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        TopoDS_Shape extractHitWorldSubShape(const MxAssemblyDocument& doc,
                                             const SmartPickHit& hit,
                                             float explosionFactor,
                                             QString& outLabel)
        {
            const AssemblyNode* n = doc.node(hit.instanceNodeId);
            if (!n || n->isSubAssembly)
                return TopoDS_Shape();
            const PartPrototype* p = doc.prototype(n->protoId);
            if (!p || p->shape.IsNull())
                return TopoDS_Shape();

            TopoDS_Shape localTarget = p->shape;
            outLabel = n->name;
            if (hit.topoKind == TopoKind::Vertex && hit.subShapeIndex >= 1
                && static_cast<int>(hit.subShapeIndex) <= p->vertexMap.Extent())
            {
                localTarget = p->vertexMap(static_cast<int>(hit.subShapeIndex));
                outLabel += QStringLiteral(" [顶点 #%1]").arg(hit.subShapeIndex);
            }
            else if (hit.topoKind == TopoKind::Edge && hit.subShapeIndex >= 1
                     && static_cast<int>(hit.subShapeIndex) <= p->edgeMap.Extent())
            {
                localTarget = p->edgeMap(static_cast<int>(hit.subShapeIndex));
                outLabel += QStringLiteral(" [边 #%1]").arg(hit.subShapeIndex);
            }
            else if (hit.topoKind == TopoKind::Face && hit.subShapeIndex >= 1
                     && static_cast<int>(hit.subShapeIndex) <= p->faceMap.Extent())
            {
                localTarget = p->faceMap(static_cast<int>(hit.subShapeIndex));
                outLabel += QStringLiteral(" [曲面 #%1]").arg(hit.subShapeIndex);
            }

            const QMatrix4x4 worldMtx = doc.effectiveWorldMatrix(n->nodeId, explosionFactor);
            return BRepBuilderAPI_Transform(localTarget, qMtxToOcctTrsf(worldMtx), true).Shape();
        }
    } // namespace

    TopoDS_Shape MxAssemblyDocument::buildPrimitiveShape(const ParametricPrimitiveSpec& spec, QString& outError)
    {
        try
        {
            switch (spec.kind)
            {
            case PrimitiveKind::Box:
            {
                const double dx = std::max(spec.p1, 0.1);
                const double dy = std::max(spec.p2, 0.1);
                const double dz = std::max(spec.p3, 0.1);
                return BRepPrimAPI_MakeBox(gp_Pnt(-0.5 * dx, -0.5 * dy, 0.0), dx, dy, dz).Shape();
            }
            case PrimitiveKind::Cylinder:
            {
                const double r = std::max(spec.p1, 0.1);
                const double h = std::max(spec.p2, 0.1);
                return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), r, h).Shape();
            }
            case PrimitiveKind::Sphere:
            {
                const double r = std::max(spec.p1, 0.1);
                return BRepPrimAPI_MakeSphere(gp_Pnt(0, 0, r), r).Shape();
            }
            case PrimitiveKind::Cone:
            {
                const double r1 = std::max(spec.p1, 0.05);
                const double r2 = std::max(spec.p2, 0.0);
                const double h  = std::max(spec.p3, 0.1);
                if (std::abs(r1 - r2) < 1e-5)
                    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), r1, h).Shape();
                return BRepPrimAPI_MakeCone(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), r1, r2, h).Shape();
            }
            case PrimitiveKind::Torus:
            {
                const double rMaj = std::max(spec.p1, 0.5);
                const double rMin = std::clamp(spec.p2, 0.1, rMaj * 0.92);
                return BRepPrimAPI_MakeTorus(gp_Ax2(gp_Pnt(0, 0, rMin), gp_Dir(0, 0, 1)), rMaj, rMin).Shape();
            }
            default:
                outError = QStringLiteral("未指定有效的参数化基本体类型。");
                return TopoDS_Shape();
            }
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 参数化基本体构造异常，请检查尺寸参数范围。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::createPrimitivePart(uint32_t parentNodeId,
                                                     const QString& name,
                                                     const ParametricPrimitiveSpec& spec,
                                                     const QMatrix4x4& localTr,
                                                     const QColor& color,
                                                     QString& outError)
    {
        TopoDS_Shape sh = buildPrimitiveShape(spec, outError);
        if (sh.IsNull())
            return 0;

        const uint32_t pid = addPrototypeFromShape(name + QStringLiteral("_Proto"), sh, color);
        for (auto& p : m_prototypes)
        {
            if (p.protoId == pid)
            {
                p.primitiveSpec = spec;
                break;
            }
        }

        if (m_rootNodeId == 0)
        {
            QMatrix4x4 ident;
            ident.setToIdentity();
            addAssemblyNode(0, QStringLiteral("新建装配总成"), true, 0, ident);
        }

        const uint32_t targetParent = (parentNodeId == 0) ? m_rootNodeId : parentNodeId;
        const AssemblyNode* pn = node(targetParent);
        const uint32_t validParent = (pn && pn->isSubAssembly) ? targetParent : m_rootNodeId;
        const uint32_t nid = addAssemblyNode(validParent, name, false, pid, localTr, color, 0);
        updateWorldTransformsAndExplosion();
        return nid;
    }

    bool MxAssemblyDocument::updatePrimitiveParameters(uint32_t protoId,
                                                       const ParametricPrimitiveSpec& newSpec,
                                                       QString& outError)
    {
        PartPrototype* targetProto = nullptr;
        for (auto& p : m_prototypes)
        {
            if (p.protoId == protoId)
            {
                targetProto = &p;
                break;
            }
        }
        if (!targetProto)
        {
            outError = QStringLiteral("未找到几何原型 #%1").arg(protoId);
            return false;
        }

        TopoDS_Shape newShape = buildPrimitiveShape(newSpec, outError);
        if (newShape.IsNull())
            return false;

        const QColor keepColor = targetProto->defaultColor;
        const QString keepName = targetProto->name;
        const uint32_t keepId  = targetProto->protoId;

        rebuildPrototypeInPlace(*targetProto, newShape, keepColor);
        targetProto->protoId = keepId;
        targetProto->name = keepName;
        targetProto->primitiveSpec = newSpec;
        ++m_revision;
        return true;
    }

    uint32_t MxAssemblyDocument::addCustomShapePart(uint32_t parentNodeId,
                                                    const QString& name,
                                                    const TopoDS_Shape& shape,
                                                    const QMatrix4x4& localTr,
                                                    const QColor& color,
                                                    int transparencyPct)
    {
        if (shape.IsNull())
            return 0;
        if (m_rootNodeId == 0)
        {
            QMatrix4x4 ident;
            ident.setToIdentity();
            addAssemblyNode(0, QStringLiteral("新建装配总成"), true, 0, ident);
        }
        const uint32_t pid = addPrototypeFromShape(name + QStringLiteral("_Proto"), shape, color);
        const uint32_t targetParent = (parentNodeId == 0) ? m_rootNodeId : parentNodeId;
        const AssemblyNode* pn = node(targetParent);
        const uint32_t validParent = (pn && pn->isSubAssembly) ? targetParent : m_rootNodeId;
        const uint32_t nid = addAssemblyNode(validParent, name, false, pid, localTr, color, transparencyPct);
        updateWorldTransformsAndExplosion();
        return nid;
    }

    bool MxAssemblyDocument::setNodePrototypeId(uint32_t nodeId, uint32_t protoId)
    {
        AssemblyNode* n = mutableNode(nodeId);
        if (!n || n->isSubAssembly || !prototype(protoId))
            return false;
        n->protoId = protoId;
        ++m_revision;
        return true;
    }

    bool MxAssemblyDocument::setNodeLocalTransform(uint32_t nodeId, const QMatrix4x4& newLocalTr)
    {
        AssemblyNode* n = mutableNode(nodeId);
        if (!n)
            return false;
        n->localTransform = newLocalTr;
        updateWorldTransformsAndExplosion();
        return true;
    }

    bool MxAssemblyDocument::setNodeWorldTransform(uint32_t nodeId, const QMatrix4x4& newWorldTr)
    {
        AssemblyNode* n = mutableNode(nodeId);
        if (!n)
            return false;
        QMatrix4x4 parentWorld;
        parentWorld.setToIdentity();
        if (n->parentNodeId != 0)
        {
            if (const AssemblyNode* pn = node(n->parentNodeId))
                parentWorld = pn->worldTransform;
        }
        bool invOk = false;
        const QMatrix4x4 invParent = parentWorld.inverted(&invOk);
        n->localTransform = invOk ? (invParent * newWorldTr) : newWorldTr;
        updateWorldTransformsAndExplosion();
        return true;
    }

    uint32_t MxAssemblyDocument::applyBooleanOperation(BooleanOp op,
                                                       uint32_t targetNodeId,
                                                       uint32_t toolNodeId,
                                                       bool hideToolNode,
                                                       QString& outError)
    {
        AssemblyNode* targetNode = mutableNode(targetNodeId);
        AssemblyNode* toolNode   = mutableNode(toolNodeId);
        if (!targetNode || !toolNode || targetNode->isSubAssembly || toolNode->isSubAssembly || targetNodeId == toolNodeId)
        {
            outError = QStringLiteral("请选择目标体与工具体两个不同的实体零件节点执行三维布尔运算。");
            return 0;
        }

        const PartPrototype* targetProto = prototype(targetNode->protoId);
        const PartPrototype* toolProto   = prototype(toolNode->protoId);
        if (!targetProto || !toolProto || targetProto->shape.IsNull() || toolProto->shape.IsNull())
        {
            outError = QStringLiteral("所选零件缺乏有效 B-Rep 实体。");
            return 0;
        }

        // 将工具体从世界坐标变换至目标体局部坐标系，使布尔结果保持目标体局部基准不变
        bool invOk = false;
        const QMatrix4x4 invTargetWorld = targetNode->worldTransform.inverted(&invOk);
        if (!invOk)
        {
            outError = QStringLiteral("目标零件变换矩阵不可逆。");
            return 0;
        }
        const QMatrix4x4 toolInTargetLocal = invTargetWorld * toolNode->worldTransform;

        TopoDS_Shape resultShape;
        try
        {
            const TopoDS_Shape movedTool = BRepBuilderAPI_Transform(
                toolProto->shape, qMtxToOcctTrsf(toolInTargetLocal), true).Shape();

            if (op == BooleanOp::Fuse)
            {
                BRepAlgoAPI_Fuse algo(targetProto->shape, movedTool);
                algo.Build();
                if (algo.IsDone()) resultShape = algo.Shape();
            }
            else if (op == BooleanOp::Cut)
            {
                BRepAlgoAPI_Cut algo(targetProto->shape, movedTool);
                algo.Build();
                if (algo.IsDone()) resultShape = algo.Shape();
            }
            else
            {
                BRepAlgoAPI_Common algo(targetProto->shape, movedTool);
                algo.Build();
                if (algo.IsDone()) resultShape = algo.Shape();
            }
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 布尔内核求解异常。");
            return 0;
        }

        if (resultShape.IsNull())
        {
            outError = QStringLiteral("布尔运算未产生有效几何实体。");
            return 0;
        }

        const QColor keepColor = effectiveNodeColor(targetNodeId);
        const QString opTag = (op == BooleanOp::Fuse) ? QStringLiteral("_布尔并")
                            : (op == BooleanOp::Cut)  ? QStringLiteral("_布尔差")
                                                      : QStringLiteral("_布尔交");
        const uint32_t newProtoId = addPrototypeFromShape(targetNode->name + opTag, resultShape, keepColor);

        // 注意：addPrototypeFromShape 可能导致 m_prototypes 扩容，重新获取节点指针
        if (AssemblyNode* tn = mutableNode(targetNodeId))
            tn->protoId = newProtoId;
        if (hideToolNode)
        {
            if (AssemblyNode* toolN = mutableNode(toolNodeId))
                toolN->visible = false;
        }
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applyEdgeFillet(uint32_t nodeId,
                                                 const std::vector<uint32_t>& edgeSubIndices,
                                                 double radiusMm,
                                                 QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个实体零件或拓扑边进行圆角操作。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull() || p->edgeMap.IsEmpty())
        {
            outError = QStringLiteral("目标零件无可用拓扑边。");
            return 0;
        }

        TopoDS_Shape filleted;
        try
        {
            BRepFilletAPI_MakeFillet mkFillet(p->shape);
            int addedEdges = 0;
            if (!edgeSubIndices.empty())
            {
                for (uint32_t eIdx : edgeSubIndices)
                {
                    if (eIdx >= 1 && static_cast<int>(eIdx) <= p->edgeMap.Extent())
                    {
                        mkFillet.Add(radiusMm, TopoDS::Edge(p->edgeMap(static_cast<int>(eIdx))));
                        ++addedEdges;
                    }
                }
            }
            else
            {
                // 未显式指定子边时，自动对双邻面实体边施加圆角
                TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
                TopExp::MapShapesAndAncestors(p->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);
                for (int i = 1; i <= edgeFaceMap.Extent(); ++i)
                {
                    if (edgeFaceMap(i).Extent() >= 2)
                    {
                        mkFillet.Add(radiusMm, TopoDS::Edge(edgeFaceMap.FindKey(i)));
                        ++addedEdges;
                    }
                }
            }

            if (addedEdges == 0)
            {
                outError = QStringLiteral("未找到可施加圆角的有效拓扑边。");
                return 0;
            }
            mkFillet.Build();
            if (!mkFillet.IsDone())
            {
                outError = QStringLiteral("圆角半径 R=%1 mm 超出局部几何曲率极限，请减小半径。").arg(radiusMm);
                return 0;
            }
            filleted = mkFillet.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 圆角特征构造失败，请检查圆角半径是否过大。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(n->name + QStringLiteral("_R%1").arg(radiusMm), filleted, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applyEdgeChamfer(uint32_t nodeId,
                                                  const std::vector<uint32_t>& edgeSubIndices,
                                                  double distanceMm,
                                                  QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请先选择一个实体零件或拓扑边进行倒角操作。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        TopoDS_Shape chamfered;
        try
        {
            BRepFilletAPI_MakeChamfer mkChamfer(p->shape);
            TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
            TopExp::MapShapesAndAncestors(p->shape, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);

            int addedEdges = 0;
            if (!edgeSubIndices.empty())
            {
                for (uint32_t eIdx : edgeSubIndices)
                {
                    if (eIdx >= 1 && static_cast<int>(eIdx) <= p->edgeMap.Extent())
                    {
                        const TopoDS_Edge edge = TopoDS::Edge(p->edgeMap(static_cast<int>(eIdx)));
                        if (edgeFaceMap.Contains(edge) && !edgeFaceMap.FindFromKey(edge).IsEmpty())
                        {
                            mkChamfer.Add(distanceMm, distanceMm, edge, TopoDS::Face(edgeFaceMap.FindFromKey(edge).First()));
                            ++addedEdges;
                        }
                    }
                }
            }
            else
            {
                for (int i = 1; i <= edgeFaceMap.Extent(); ++i)
                {
                    if (edgeFaceMap(i).Extent() >= 2)
                    {
                        mkChamfer.Add(distanceMm, distanceMm,
                                      TopoDS::Edge(edgeFaceMap.FindKey(i)),
                                      TopoDS::Face(edgeFaceMap(i).First()));
                        ++addedEdges;
                    }
                }
            }

            if (addedEdges == 0)
            {
                outError = QStringLiteral("未找到可施加倒角的有效拓扑边。");
                return 0;
            }
            mkChamfer.Build();
            if (!mkChamfer.IsDone())
            {
                outError = QStringLiteral("倒角尺寸 C=%1 mm 超出邻面宽度限制。").arg(distanceMm);
                return 0;
            }
            chamfered = mkChamfer.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 倒角特征构造异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(n->name + QStringLiteral("_C%1").arg(distanceMm), chamfered, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::applyFaceShellHollow(uint32_t nodeId,
                                                      const std::vector<uint32_t>& openFaceSubIndices,
                                                      double wallThicknessMm,
                                                      QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请拾取零件上的一个或多个开口端面执行薄壁抽壳。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull() || p->faceMap.Extent() < 2)
        {
            outError = QStringLiteral("目标实体面数不足以执行抽壳。");
            return 0;
        }

        TopoDS_Shape shelled;
        try
        {
            TopTools_ListOfShape closingFaces;
            for (uint32_t fIdx : openFaceSubIndices)
            {
                if (fIdx >= 1 && static_cast<int>(fIdx) <= p->faceMap.Extent())
                    closingFaces.Append(p->faceMap(static_cast<int>(fIdx)));
            }
            if (closingFaces.IsEmpty())
            {
                // 若未显式拾取子面，默认以 Z 向最高的顶面作为抽壳开口面
                int topFaceIdx = 1;
                float bestZ = -1e30f;
                for (int fi = 1; fi <= p->faceMap.Extent(); ++fi)
                {
                    if (static_cast<std::size_t>(fi) < p->faceMeta.size() && p->faceMeta[fi].origin.z() > bestZ)
                    {
                        bestZ = p->faceMeta[fi].origin.z();
                        topFaceIdx = fi;
                    }
                }
                closingFaces.Append(p->faceMap(topFaceIdx));
            }

            BRepOffsetAPI_MakeThickSolid mkShell;
            // 向内偏移抽壳采用负壁厚 (-abs(wallThicknessMm))
            mkShell.MakeThickSolidByJoin(p->shape, closingFaces, -std::abs(wallThicknessMm), 1.0e-3);
            if (!mkShell.IsDone())
            {
                outError = QStringLiteral("抽壳壁厚 t=%1 mm 求解失败，请减小壁厚。").arg(wallThicknessMm);
                return 0;
            }
            shelled = mkShell.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 薄壁抽壳求解异常。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(n->name + QStringLiteral("_抽壳%1").arg(wallThicknessMm), shelled, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    uint32_t MxAssemblyDocument::healAndSewShape(uint32_t nodeId,
                                                 double sewingToleranceMm,
                                                 QString& outError)
    {
        const AssemblyNode* n = node(nodeId);
        if (!n || n->isSubAssembly)
        {
            outError = QStringLiteral("请选择一个零件执行拓扑缝合与几何修复。");
            return 0;
        }
        const PartPrototype* p = prototype(n->protoId);
        if (!p || p->shape.IsNull())
            return 0;

        const bool hadSolids = TopExp_Explorer(p->shape, TopAbs_SOLID).More();
        TopoDS_Shape healed;
        try
        {
            BRepBuilderAPI_Sewing sewer(std::max(sewingToleranceMm, 1.0e-4));
            sewer.Add(p->shape);
            sewer.Perform();

            Handle(ShapeFix_Shape) fixer = new ShapeFix_Shape(sewer.SewedShape());
            fixer->SetPrecision(std::max(sewingToleranceMm, 1.0e-4));
            fixer->Perform();
            healed = fixer->Shape();

            // BRepBuilderAPI_Sewing 会把闭合实体表面输出为 TopoDS_Shell；若原形含 Solid 或壳体已闭合，自动重建为有效 TopoDS_Solid
            if (!healed.IsNull() && !TopExp_Explorer(healed, TopAbs_SOLID).More())
            {
                std::vector<TopoDS_Solid> rebuiltSolids;
                for (TopExp_Explorer expSh(healed, TopAbs_SHELL); expSh.More(); expSh.Next())
                {
                    const TopoDS_Shell sh = TopoDS::Shell(expSh.Current());
                    if (hadSolids || BRep_Tool::IsClosed(sh))
                    {
                        BRepBuilderAPI_MakeSolid ms(sh);
                        if (ms.IsDone() && !ms.Solid().IsNull())
                        {
                            Handle(ShapeFix_Solid) sfix = new ShapeFix_Solid(ms.Solid());
                            sfix->Perform();
                            const TopoDS_Shape fixedSolid = sfix->Solid();
                            if (!fixedSolid.IsNull() && fixedSolid.ShapeType() == TopAbs_SOLID)
                                rebuiltSolids.push_back(TopoDS::Solid(fixedSolid));
                            else
                                rebuiltSolids.push_back(ms.Solid());
                        }
                    }
                }
                if (rebuiltSolids.size() == 1)
                {
                    healed = rebuiltSolids.front();
                }
                else if (rebuiltSolids.size() > 1)
                {
                    TopoDS_Compound comp;
                    BRep_Builder bb;
                    bb.MakeCompound(comp);
                    for (const auto& s : rebuiltSolids)
                        bb.Add(comp, s);
                    healed = comp;
                }
            }
        }
        catch (...)
        {
            outError = QStringLiteral("几何修复与缝合执行异常。");
            return 0;
        }

        if (healed.IsNull())
        {
            outError = QStringLiteral("几何修复结果为空。");
            return 0;
        }

        const QColor col = effectiveNodeColor(nodeId);
        const uint32_t newProtoId = addPrototypeFromShape(n->name + QStringLiteral("_已修复"), healed, col);
        if (AssemblyNode* mn = mutableNode(nodeId))
            mn->protoId = newProtoId;
        ++m_revision;
        return newProtoId;
    }

    MinDistanceMeasurement MxAssemblyDocument::measureMinimumDistance(const SmartPickHit& hitA,
                                                                      const SmartPickHit& hitB,
                                                                      float explosionFactor) const
    {
        MinDistanceMeasurement res;
        if (!hitA.isValid() || !hitB.isValid())
            return res;

        TopoDS_Shape shA = extractHitWorldSubShape(*this, hitA, explosionFactor, res.labelA);
        TopoDS_Shape shB = extractHitWorldSubShape(*this, hitB, explosionFactor, res.labelB);
        if (shA.IsNull() || shB.IsNull())
            return res;

        try
        {
            BRepExtrema_DistShapeShape distTool(shA, shB);
            distTool.Perform();
            if (distTool.IsDone() && distTool.NbSolution() >= 1)
            {
                const gp_Pnt p1 = distTool.PointOnShape1(1);
                const gp_Pnt p2 = distTool.PointOnShape2(1);
                res.valid = true;
                res.distanceMm = distTool.Value();
                res.worldPointA = QVector3D(float(p1.X()), float(p1.Y()), float(p1.Z()));
                res.worldPointB = QVector3D(float(p2.X()), float(p2.Y()), float(p2.Z()));
            }
        }
        catch (...) {}
        return res;
    }

    std::vector<InterferencePair> MxAssemblyDocument::checkAssemblyInterferences(float explosionFactor) const
    {
        struct LeafWorld
        {
            uint32_t nodeId;
            QString name;
            BBox3D worldBox;
            TopoDS_Shape worldShape;
        };
        std::vector<LeafWorld> leaves;
        for (const auto& n : m_nodes)
        {
            if (n.isSubAssembly || !isNodeEffectivelyVisible(n.nodeId))
                continue;
            const PartPrototype* p = prototype(n.protoId);
            if (!p || p->shape.IsNull())
                continue;
            const QMatrix4x4 W = effectiveWorldMatrix(n.nodeId, explosionFactor);
            BBox3D wb;
            wb.expandBox(p->localBounds, W);
            leaves.push_back({n.nodeId, n.name, wb, BRepBuilderAPI_Transform(p->shape, qMtxToOcctTrsf(W), true).Shape()});
        }

        std::vector<InterferencePair> overlaps;
        for (std::size_t i = 0; i < leaves.size(); ++i)
        {
            for (std::size_t j = i + 1; j < leaves.size(); ++j)
            {
                const BBox3D& a = leaves[i].worldBox;
                const BBox3D& b = leaves[j].worldBox;
                if (a.maxPt.x() < b.minPt.x() || b.maxPt.x() < a.minPt.x()
                    || a.maxPt.y() < b.minPt.y() || b.maxPt.y() < a.minPt.y()
                    || a.maxPt.z() < b.minPt.z() || b.maxPt.z() < a.minPt.z())
                {
                    continue;
                }
                try
                {
                    BRepAlgoAPI_Common commonAlgo(leaves[i].worldShape, leaves[j].worldShape);
                    commonAlgo.Build();
                    if (commonAlgo.IsDone() && !commonAlgo.Shape().IsNull())
                    {
                        GProp_GProps vp;
                        BRepGProp::VolumeProperties(commonAlgo.Shape(), vp);
                        if (vp.Mass() > 1.0e-2)
                        {
                            overlaps.push_back({leaves[i].nodeId, leaves[j].nodeId, leaves[i].name, leaves[j].name, vp.Mass()});
                        }
                    }
                }
                catch (...) {}
            }
        }
        return overlaps;
    }
} // namespace MxGeo
