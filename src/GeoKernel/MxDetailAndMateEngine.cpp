#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAdaptor_CompCurve.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GCE2d_MakeSegment.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <GeomAPI_PointsToBSpline.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TColgp_Array1OfPnt2d.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Dir.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <QQuaternion>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace MxGeo
{
    namespace
    {
        constexpr double kPiDetail = 3.14159265358979323846;

        gp_Trsf toTrsfDetail(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        TopoDS_Shape buildVarRadiusLocalShape(const PartPrototype& proto,
                                              const VarRadiusFilletSpec& spec,
                                              QString& outError)
        {
            if (spec.edgeSubIndices.empty())
            {
                outError = QStringLiteral("请先拾取至少一条待做变半径倒圆的实体边。");
                return TopoDS_Shape();
            }
            const double r1 = std::max(0.05, spec.startRadiusMm);
            const double r2 = std::max(0.05, spec.endRadiusMm);
            const double rm = std::max(0.05, spec.midRadiusMm);

            try
            {
                BRepFilletAPI_MakeFillet mk(proto.shape);
                int added = 0;

                TColgp_Array1OfPnt2d lawPts(1, 3);
                lawPts(1) = gp_Pnt2d(0.0, r1);
                lawPts(2) = gp_Pnt2d(0.5, rm);
                lawPts(3) = gp_Pnt2d(1.0, r2);

                for (uint32_t eIdx : spec.edgeSubIndices)
                {
                    if (eIdx < 1 || static_cast<int>(eIdx) > proto.edgeMap.Extent())
                        continue;
                    const TopoDS_Edge edge = TopoDS::Edge(proto.edgeMap(static_cast<int>(eIdx)));
                    if (spec.useMidRadius)
                        mk.Add(lawPts, edge);
                    else
                        mk.Add(r1, r2, edge);
                    ++added;
                }
                if (added == 0)
                {
                    outError = QStringLiteral("未找到有效的目标倒圆边。");
                    return TopoDS_Shape();
                }
                mk.Build();
                if (!mk.IsDone() || mk.Shape().IsNull())
                {
                    outError = QStringLiteral("变半径倒圆超出邻面宽度限制，请适当减小起止半径。");
                    return TopoDS_Shape();
                }
                return mk.Shape();
            }
            catch (...)
            {
                outError = QStringLiteral("变半径倒圆曲率求解失败，请减小起止圆角半径。");
                return TopoDS_Shape();
            }
        }

        std::vector<uint32_t> findSharedOrBridgedEdgesBetweenFaces(const MxAssemblyDocument& doc,
                                                                   uint32_t nodeId,
                                                                   const PartPrototype& proto,
                                                                   uint32_t faceAIdx,
                                                                   uint32_t faceBIdx)
        {
            std::vector<uint32_t> shared;
            if (faceAIdx < 1 || faceBIdx < 1
                || static_cast<int>(faceAIdx) > proto.faceMap.Extent()
                || static_cast<int>(faceBIdx) > proto.faceMap.Extent()
                || faceAIdx == faceBIdx)
            {
                return shared;
            }

            const TopoDS_Face fA = TopoDS::Face(proto.faceMap(static_cast<int>(faceAIdx)));
            const TopoDS_Face fB = TopoDS::Face(proto.faceMap(static_cast<int>(faceBIdx)));

            TopTools_IndexedMapOfShape edgesA;
            TopExp::MapShapes(fA, TopAbs_EDGE, edgesA);

            for (TopExp_Explorer expB(fB, TopAbs_EDGE); expB.More(); expB.Next())
            {
                const TopoDS_Edge eB = TopoDS::Edge(expB.Current());
                if (edgesA.Contains(eB))
                {
                    const int globalIdx = proto.edgeMap.FindIndex(eB);
                    if (globalIdx > 0)
                    {
                        const auto chain = doc.findTangentConnectedEdges(nodeId, static_cast<uint32_t>(globalIdx), 8.0);
                        for (uint32_t cid : chain)
                            if (std::find(shared.begin(), shared.end(), cid) == shared.end())
                                shared.push_back(cid);
                        if (std::find(shared.begin(), shared.end(), static_cast<uint32_t>(globalIdx)) == shared.end())
                            shared.push_back(static_cast<uint32_t>(globalIdx));
                    }
                }
            }
            return shared;
        }
    } // namespace

    // =========================================================================
    // 1. 变半径边倒圆 (VarRadiusFillet: 支持 2 点线性渐变与 3 点带中点曲率渐变 + 实时预览)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildVarRadiusFilletPreviewWorldShape(const VarRadiusFilletSpec& spec,
                                                                           QString& outError) const
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
            return TopoDS_Shape();
        const TopoDS_Shape localSh = buildVarRadiusLocalShape(*p, spec, outError);
        if (localSh.IsNull())
            return TopoDS_Shape();
        return BRepBuilderAPI_Transform(localSh, toTrsfDetail(n->worldTransform), true).Shape();
    }

    uint32_t MxAssemblyDocument::applyVarRadiusFilletFeature(const VarRadiusFilletSpec& spec, QString& outError)
    {
        AssemblyNode* n = mutableNode(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
        {
            outError = QStringLiteral("请先拾取有效的变半径倒圆目标部件。");
            return 0;
        }
        const TopoDS_Shape localSh = buildVarRadiusLocalShape(*p, spec, outError);
        if (localSh.IsNull())
            return 0;
        const uint32_t newProto = addPrototypeFromShape(
            p->name + QStringLiteral("_VarFillet"), localSh, p->defaultColor);
        if (newProto != 0)
            setNodePrototypeId(spec.targetNodeId, newProto);
        return newProto;
    }

    // =========================================================================
    // 2. 双面间倒圆 (FaceBlend: 拾取面 A 与面 B 自动提取交界相切边链生成滚球过渡圆角)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildFaceBlendPreviewWorldShape(const FaceBlendSpec& spec,
                                                                     QString& outError) const
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull() || spec.radiusMm <= 0.05)
            return TopoDS_Shape();

        const auto sharedEdges = findSharedOrBridgedEdgesBetweenFaces(*this, spec.targetNodeId, *p, spec.faceASubIndex, spec.faceBSubIndex);
        if (sharedEdges.empty())
        {
            outError = QStringLiteral("所选两平面或曲面不相邻且无公共交界棱边，请拾取相邻的两个表面。");
            return TopoDS_Shape();
        }
        return buildEdgeFilletPreviewWorldShape(spec.targetNodeId, sharedEdges, spec.radiusMm, outError);
    }

    uint32_t MxAssemblyDocument::applyFaceBlendFeature(const FaceBlendSpec& spec, QString& outError)
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
        {
            outError = QStringLiteral("请先拾取同一零件上的两个相邻表面。");
            return 0;
        }
        const auto sharedEdges = findSharedOrBridgedEdgesBetweenFaces(*this, spec.targetNodeId, *p, spec.faceASubIndex, spec.faceBSubIndex);
        if (sharedEdges.empty())
        {
            outError = QStringLiteral("所选两个表面不存在公共交界棱边，无法执行双面倒圆。");
            return 0;
        }
        return applyEdgeFillet(spec.targetNodeId, sharedEdges, spec.radiusMm, outError);
    }

    // =========================================================================
    // 3. 加强筋 (Rib: 支持开放/闭合草图线自动延伸嵌入目标实体壁厚中心并对称加厚融合)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildRibToolWorldShape(const RibFeatureSpec& spec, QString& outError) const
    {
        if (spec.profileCurveWorld.IsNull())
        {
            outError = QStringLiteral("加强筋需要有效的开放或闭合草图轮廓曲线。");
            return TopoDS_Shape();
        }
        const AssemblyNode* targetNode = node(spec.targetNodeId);
        const PartPrototype* targetProto = (targetNode && !targetNode->isSubAssembly)
            ? prototype(targetNode->protoId) : nullptr;
        if (!targetNode || !targetProto || targetProto->shape.IsNull())
        {
            outError = QStringLiteral("加强筋需要指定一个有效的目标实体部件。");
            return TopoDS_Shape();
        }

        const double halfT = std::max(0.1, spec.thicknessMm * 0.5);
        QVector3D nSketch = spec.sketchNormalWorld.lengthSquared() > 1e-8f
            ? spec.sketchNormalWorld.normalized() : QVector3D(0, 1, 0);
        QVector3D uInto = spec.intoBodyDirWorld.lengthSquared() > 1e-8f
            ? spec.intoBodyDirWorld.normalized() : QVector3D(0, 0, -1);

        // 提取轮廓线
        TopoDS_Wire profileWire;
        if (spec.profileCurveWorld.ShapeType() == TopAbs_WIRE)
            profileWire = TopoDS::Wire(spec.profileCurveWorld);
        else if (spec.profileCurveWorld.ShapeType() == TopAbs_EDGE)
            profileWire = BRepBuilderAPI_MakeWire(TopoDS::Edge(spec.profileCurveWorld)).Wire();
        else
        {
            for (TopExp_Explorer expW(spec.profileCurveWorld, TopAbs_WIRE); expW.More(); expW.Next())
            {
                profileWire = TopoDS::Wire(expW.Current());
                break;
            }
            if (profileWire.IsNull())
            {
                BRepBuilderAPI_MakeWire mw;
                TopTools_ListOfShape el;
                for (TopExp_Explorer expE(spec.profileCurveWorld, TopAbs_EDGE); expE.More(); expE.Next())
                    el.Append(expE.Current());
                if (!el.IsEmpty())
                {
                    mw.Add(el);
                    if (mw.IsDone())
                        profileWire = mw.Wire();
                }
            }
        }
        if (profileWire.IsNull())
        {
            outError = QStringLiteral("无法从所选对象提取有效的加强筋轮廓线。");
            return TopoDS_Shape();
        }

        try
        {
            const TopoDS_Shape targetWorldShape = BRepBuilderAPI_Transform(
                targetProto->shape, toTrsfDetail(targetNode->worldTransform), true).Shape();
            const double maxDiag = std::max(80.0, static_cast<double>(targetProto->localBounds.diagonal()) * 1.5);

            // 若用户未显式给定合适的延伸方向，自动指向目标实体世界包围盒中心
            BBox3D wBox;
            wBox.expandBox(targetProto->localBounds, targetNode->worldTransform);
            BRepAdaptor_CompCurve compCrv(profileWire);
            const double u0 = compCrv.FirstParameter();
            const double u1 = compCrv.LastParameter();
            const gp_Pnt pMidG = compCrv.Value(0.5 * (u0 + u1));
            const QVector3D pMidW(float(pMidG.X()), float(pMidG.Y()), float(pMidG.Z()));

            if (spec.parallelToSketchPlane)
            {
                // 确保 uInto 落在草图平面内
                uInto = uInto - QVector3D::dotProduct(uInto, nSketch) * nSketch;
                if (uInto.lengthSquared() < 1e-6f)
                {
                    QVector3D toCenter = wBox.center() - pMidW;
                    toCenter -= QVector3D::dotProduct(toCenter, nSketch) * nSketch;
                    uInto = (toCenter.lengthSquared() > 1e-6f) ? toCenter.normalized() : QVector3D(0, 0, -1);
                }
                else
                {
                    uInto.normalize();
                }

                // 沿轮廓采样，使用射线求交自动探测进入目标壁体与穿出外壁的距离，确保完全嵌入壁厚内部且绝不穿出背面！
                IntCurvesFace_ShapeIntersector rayTester;
                rayTester.Load(targetWorldShape, 1.0e-3);

                auto probeStopDepth = [&](const gp_Pnt& startPt, const gp_Dir& dir) -> double
                {
                    rayTester.Perform(gp_Lin(startPt, dir), -0.5, maxDiag);
                    if (!rayTester.IsDone() || rayTester.NbPnt() == 0)
                        return -1.0;
                    std::vector<double> ws;
                    for (int i = 1; i <= rayTester.NbPnt(); ++i)
                    {
                        const double w = rayTester.WParameter(i);
                        if (w >= -0.25)
                            ws.push_back(std::max(0.0, w));
                    }
                    if (ws.empty())
                        return -1.0;
                    std::sort(ws.begin(), ws.end());
                    if (ws.size() >= 2)
                    {
                        // 进入内壁 ws[0]，穿出外壁 ws[1] -> 停在壁厚中点，严丝合缝融合且不刺穿外壁！
                        return std::max(1.5, 0.5 * (ws[0] + ws[1]));
                    }
                    return std::max(2.0, ws[0] + halfT);
                };

                gp_Dir rayDir(uInto.x(), uInto.y(), uInto.z());
                // 若正方向完全未命中实体，自动翻转测试反方向！
                if (probeStopDepth(pMidG, rayDir) < 0.0 && probeStopDepth(pMidG, rayDir.Reversed()) > 0.0)
                {
                    rayDir.Reverse();
                    uInto = -uInto;
                }

                const int kSamples = 17;
                std::vector<gp_Pnt> frontPts(kSamples);
                std::vector<gp_Pnt> backPts(kSamples);
                double fallbackDepth = maxDiag * 0.35;

                // 先收集有效探测深度作为未命中端点的平滑回退值
                std::vector<double> depths(kSamples, -1.0);
                double sumValid = 0.0;
                int cntValid = 0;
                for (int i = 0; i < kSamples; ++i)
                {
                    const double s = static_cast<double>(i) / static_cast<double>(kSamples - 1);
                    frontPts[i] = compCrv.Value(u0 + s * (u1 - u0));
                    const double d = probeStopDepth(frontPts[i], rayDir);
                    depths[i] = d;
                    if (d > 0.0)
                    {
                        sumValid += d;
                        ++cntValid;
                    }
                }
                if (cntValid > 0)
                    fallbackDepth = sumValid / cntValid;

                for (int i = 0; i < kSamples; ++i)
                {
                    const double d = (depths[i] > 0.0) ? depths[i] : fallbackDepth;
                    // 端点沿切向微延 0.35 mm 确保与侧壁面零缝隙重叠融合
                    gp_Pnt fp = frontPts[i];
                    if (i == 0 || i == kSamples - 1)
                    {
                        gp_Pnt tmpP;
                        gp_Vec tang;
                        compCrv.D1((i == 0) ? u0 : u1, tmpP, tang);
                        if (tang.SquareMagnitude() > 1e-12)
                        {
                            tang.Normalize();
                            fp.Translate(tang * ((i == 0) ? -0.35 : 0.35));
                            frontPts[i] = fp;
                        }
                    }
                    backPts[i] = fp.Translated(gp_Vec(rayDir) * d);
                }

                // 组装闭合筋腹板面：前缘原始曲线（或光滑样条） + 右侧边 + 背部嵌入线 + 左侧边
                TColgp_Array1OfPnt arrFront(1, kSamples), arrBack(1, kSamples);
                for (int i = 0; i < kSamples; ++i)
                {
                    arrFront(i + 1) = frontPts[i];
                    arrBack(i + 1)  = backPts[kSamples - 1 - i];
                }
                const Handle(Geom_BSplineCurve) cFront = GeomAPI_PointsToBSpline(arrFront, 1, 3).Curve();
                const Handle(Geom_BSplineCurve) cBack  = GeomAPI_PointsToBSpline(arrBack, 1, 3).Curve();

                BRepBuilderAPI_MakeWire webWire;
                webWire.Add(BRepBuilderAPI_MakeEdge(cFront).Edge());
                webWire.Add(BRepBuilderAPI_MakeEdge(frontPts.back(), backPts.back()).Edge());
                webWire.Add(BRepBuilderAPI_MakeEdge(cBack).Edge());
                webWire.Add(BRepBuilderAPI_MakeEdge(backPts.front(), frontPts.front()).Edge());

                const gp_Pln sketchPln(frontPts[kSamples / 2], gp_Dir(nSketch.x(), nSketch.y(), nSketch.z()));
                BRepBuilderAPI_MakeFace mkWebFace(sketchPln, webWire.Wire(), Standard_True);
                if (!mkWebFace.IsDone())
                {
                    outError = QStringLiteral("加强筋腹板闭合轮廓面生成失败。");
                    return TopoDS_Shape();
                }

                gp_Trsf shiftHalf;
                shiftHalf.SetTranslation(gp_Vec(-nSketch.x() * halfT, -nSketch.y() * halfT, -nSketch.z() * halfT));
                const TopoDS_Shape shiftedFace = BRepBuilderAPI_Transform(mkWebFace.Face(), shiftHalf, true).Shape();
                const gp_Vec extrudeVec(nSketch.x() * (2.0 * halfT),
                                        nSketch.y() * (2.0 * halfT),
                                        nSketch.z() * (2.0 * halfT));
                return BRepPrimAPI_MakePrism(shiftedFace, extrudeVec, Standard_True).Shape();
            }
            else
            {
                // 垂直于草图面延伸模式（腔体顶视筋网）：在草图面内加厚轮廓线为带状面，再沿法向打入腔体底面
                QVector3D extrDir = (QVector3D::dotProduct(wBox.center() - pMidW, nSketch) >= 0.0f) ? nSketch : -nSketch;
                IntCurvesFace_ShapeIntersector rayTester;
                rayTester.Load(targetWorldShape, 1.0e-3);
                const gp_Dir gDir(extrDir.x(), extrDir.y(), extrDir.z());
                rayTester.Perform(gp_Lin(pMidG, gDir), -0.5, maxDiag);
                double depth = maxDiag * 0.4;
                if (rayTester.IsDone() && rayTester.NbPnt() >= 2)
                {
                    std::vector<double> ws;
                    for (int i = 1; i <= rayTester.NbPnt(); ++i)
                        if (rayTester.WParameter(i) >= 0.0)
                            ws.push_back(rayTester.WParameter(i));
                    std::sort(ws.begin(), ws.end());
                    if (ws.size() >= 2)
                        depth = std::max(1.5, 0.5 * (ws[0] + ws[1]));
                    else if (!ws.empty())
                        depth = std::max(2.0, ws[0] + halfT);
                }

                const int kSamples = 17;
                TColgp_Array1OfPnt leftPts(1, kSamples), rightPts(1, kSamples);
                const gp_Vec gNorm(nSketch.x(), nSketch.y(), nSketch.z());
                for (int i = 0; i < kSamples; ++i)
                {
                    const double s = static_cast<double>(i) / static_cast<double>(kSamples - 1);
                    gp_Pnt p;
                    gp_Vec t;
                    compCrv.D1(u0 + s * (u1 - u0), p, t);
                    if (t.SquareMagnitude() < 1e-12)
                        t = gp_Vec(1, 0, 0);
                    gp_Vec side = gNorm.Crossed(t);
                    if (side.SquareMagnitude() < 1e-12)
                        side = gp_Vec(0, 1, 0);
                    side.Normalize();
                    leftPts(i + 1) = p.Translated(side * halfT);
                    rightPts(kSamples - i) = p.Translated(-side * halfT);
                }

                BRepBuilderAPI_MakeWire stripWire;
                stripWire.Add(BRepBuilderAPI_MakeEdge(GeomAPI_PointsToBSpline(leftPts, 1, 3).Curve()).Edge());
                stripWire.Add(BRepBuilderAPI_MakeEdge(leftPts(kSamples), rightPts(1)).Edge());
                stripWire.Add(BRepBuilderAPI_MakeEdge(GeomAPI_PointsToBSpline(rightPts, 1, 3).Curve()).Edge());
                stripWire.Add(BRepBuilderAPI_MakeEdge(rightPts(kSamples), leftPts(1)).Edge());

                const gp_Pln sketchPln(pMidG, gp_Dir(nSketch.x(), nSketch.y(), nSketch.z()));
                BRepBuilderAPI_MakeFace mkStrip(sketchPln, stripWire.Wire(), Standard_True);
                if (!mkStrip.IsDone())
                    return TopoDS_Shape();
                return BRepPrimAPI_MakePrism(mkStrip.Face(), gp_Vec(gDir) * depth, Standard_True).Shape();
            }
        }
        catch (...)
        {
            outError = QStringLiteral("加强筋几何构造异常，请检查草图曲线与目标体位置关系。");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildRibPreviewWorldShape(const RibFeatureSpec& spec, QString& outError) const
    {
        return buildRibToolWorldShape(spec, outError);
    }

    uint32_t MxAssemblyDocument::applyRibFeature(const RibFeatureSpec& spec, QString& outError)
    {
        const TopoDS_Shape ribWorldTool = buildRibToolWorldShape(spec, outError);
        if (ribWorldTool.IsNull())
            return 0;
        return commitFeatureToolShape(
            ribWorldTool, FeatureBoolMode::Unite, spec.targetNodeId,
            spec.featureName, QColor(148, 178, 206), outError, nullptr);
    }

    // =========================================================================
    // 4. 三维螺旋真螺纹 (Thread: ISO 68-1 60° 梯形牙型 + 圆柱参数面精确螺旋线 + 轴向锁定无扭转扫掠)
    // =========================================================================
    double MxAssemblyDocument::recommendedIsoCoarsePitchMm(double nominalDiameterMm, QString* outDesignation)
    {
        struct IsoMetricRow { double d; double p; };
        static constexpr IsoMetricRow kTable[] = {
            {2.0, 0.4},  {2.5, 0.45}, {3.0, 0.5},  {4.0, 0.7},  {5.0, 0.8},
            {6.0, 1.0},  {8.0, 1.25}, {10.0, 1.5}, {12.0, 1.75},{14.0, 2.0},
            {16.0, 2.0}, {18.0, 2.5}, {20.0, 2.5}, {22.0, 2.5}, {24.0, 3.0},
            {27.0, 3.0}, {30.0, 3.5}, {36.0, 4.0}, {42.0, 4.5}, {48.0, 5.0},
            {56.0, 5.5}, {64.0, 6.0}
        };
        const IsoMetricRow* best = &kTable[7]; // 默认 M10x1.5
        double bestDiff = 1.0e18;
        for (const auto& row : kTable)
        {
            const double diff = std::abs(nominalDiameterMm - row.d);
            if (diff < bestDiff)
            {
                bestDiff = diff;
                best = &row;
            }
        }
        if (outDesignation)
        {
            const double dispD = (bestDiff <= 1.6) ? best->d : std::round(nominalDiameterMm * 10.0) / 10.0;
            *outDesignation = QStringLiteral("M%1×%2")
                .arg(dispD, 0, 'g', 4)
                .arg(best->p, 0, 'g', 3);
        }
        return best->p;
    }

    TopoDS_Shape MxAssemblyDocument::buildThreadCutterLocalShape(const PartPrototype& proto,
                                                                 const ThreadFeatureSpec& spec,
                                                                 QString& outError) const
    {
        if (spec.cylinderFaceSubIndex < 1 || static_cast<int>(spec.cylinderFaceSubIndex) > proto.faceMap.Extent())
        {
            outError = QStringLiteral("请先拾取一个有效的圆柱内孔面或外轴圆柱面。");
            return TopoDS_Shape();
        }

        const TopoDS_Face cylFace = TopoDS::Face(proto.faceMap(static_cast<int>(spec.cylinderFaceSubIndex)));
        BRepAdaptor_Surface surf(cylFace, Standard_True);
        if (surf.GetType() != GeomAbs_Cylinder)
        {
            outError = QStringLiteral("所选表面不是圆柱面，三维螺旋螺纹仅适用于圆柱孔壁或圆柱外轴。");
            return TopoDS_Shape();
        }

        const gp_Cylinder cyl = surf.Cylinder();
        const double R = cyl.Radius();
        const double P = std::clamp(spec.pitchMm, 0.25, std::max(0.5, R * 1.2));
        if (R < 0.8)
        {
            outError = QStringLiteral("圆柱半径过小，无法加工三维螺旋螺纹。");
            return TopoDS_Shape();
        }

        const auto& fm = proto.faceMeta[spec.cylinderFaceSubIndex];
        const bool isInternalHole = (cylFace.Orientation() == TopAbs_REVERSED) || fm.isInternalHole;

        const double vMin = surf.FirstVParameter();
        const double vMax = surf.LastVParameter();
        const double cylSpan = (std::isfinite(vMin) && std::isfinite(vMax)) ? std::abs(vMax - vMin) : 20.0;
        const double effLen = std::clamp(spec.threadLengthMm, P * 1.2, std::max(P * 1.2, cylSpan + P));

        // 稍微超出起始孔口 0.45*P 实现自然退刀切入
        const double vStart = std::min(vMin, vMax) - 0.35 * P;
        const double nTurns = std::clamp(effLen / P + 0.35, 1.2, 48.0);
        const double totalAngle = 2.0 * kPiDetail * nTurns;

        try
        {
            const gp_Ax3 cylPos = cyl.Position();
            const gp_Dir axDir  = cylPos.Direction();
            const gp_Dir xDir   = cylPos.XDirection();
            const gp_Pnt axOrg  = cylPos.Location();

            // 1. 在解析圆柱面上利用 2D 斜直线精确映射为 C∞ 三维螺旋曲线
            const Handle(Geom_CylindricalSurface) hCylSurf = new Geom_CylindricalSurface(cylPos, R);
            const double uStart = 0.0;
            const double uEnd   = spec.leftHand ? -totalAngle : totalAngle;
            const gp_Pnt2d uv0(uStart, vStart);
            const gp_Pnt2d uv1(uEnd, vStart + nTurns * P);

            const Handle(Geom2d_TrimmedCurve) seg2d = GCE2d_MakeSegment(uv0, uv1).Value();
            TopoDS_Edge helixEdge = BRepBuilderAPI_MakeEdge(seg2d, hCylSurf).Edge();
            BRepLib::BuildCurves3d(helixEdge, 1.0e-5, GeomAbs_C2, 14, 128);
            const TopoDS_Wire helixWire = BRepBuilderAPI_MakeWire(helixEdge).Wire();

            // 2. 在螺旋起点 (u = 0, v = vStart) 的径向-轴向子午面 (xDir, axDir) 内构造 ISO 60° 梯形牙槽截面
            //    牙槽轴向底宽 0.80*P < P，彻底杜绝相邻螺圈自交，同时保留 ISO 标准牙顶平台！
            const double toothDepth = (spec.customDepthMm > 0.02)
                ? std::min(spec.customDepthMm, R * 0.65)
                : std::min(0.541266 * P, R * 0.62);
            const double airEmbed = 0.08 * P;
            const double dzBase   = 0.40 * P; // 半底宽 (总宽 0.80*P < 1.0*P)
            const double tan30    = 0.57735026919;
            const double dzRoot   = std::max(0.055 * P, dzBase - (toothDepth + airEmbed) * tan30);

            // 内螺纹：空腔在 r < R，实体在 r > R -> 从 rBase = R - airEmbed 向外切至 rRoot = R + toothDepth
            // 外螺纹：空腔在 r > R，轴体在 r < R -> 从 rBase = R + airEmbed 向内切至 rRoot = R - toothDepth
            const double rBase = isInternalHole ? std::max(0.2, R - airEmbed) : (R + airEmbed);
            const double rRoot = isInternalHole ? (R + toothDepth) : std::max(0.2, R - toothDepth);

            auto meridianPt = [&](double r, double vAxial) -> gp_Pnt
            {
                return axOrg.Translated(gp_Vec(xDir) * r + gp_Vec(axDir) * vAxial);
            };

            const gp_Pnt p1 = meridianPt(rBase, vStart - dzBase);
            const gp_Pnt p2 = meridianPt(rRoot, vStart - dzRoot);
            const gp_Pnt p3 = meridianPt(rRoot, vStart + dzRoot);
            const gp_Pnt p4 = meridianPt(rBase, vStart + dzBase);

            BRepBuilderAPI_MakePolygon poly;
            poly.Add(p1);
            poly.Add(p2);
            poly.Add(p3);
            poly.Add(p4);
            poly.Close();
            if (!poly.IsDone())
            {
                outError = QStringLiteral("螺纹 ISO 60° 牙型截面构造失败。");
                return TopoDS_Shape();
            }

            // 3. 使用 SetMode(axDir) 将副法向严格锁定在圆柱轴线上，确保牙型在全部螺圈中保持纯径向不扭转！
            BRepOffsetAPI_MakePipeShell pipe(helixWire);
            pipe.SetMode(axDir);
            pipe.SetTolerance(1.0e-3, 1.0e-3, 1.0e-2);
            pipe.SetMaxDegree(5);
            pipe.Add(poly.Wire(), Standard_False, Standard_False);
            pipe.Build();
            if (!pipe.IsDone() || pipe.Shape().IsNull())
            {
                outError = QStringLiteral("三维螺旋螺纹扫掠体求解未收敛，请检查螺距与长度参数。");
                return TopoDS_Shape();
            }
            pipe.MakeSolid();
            return pipe.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("三维螺旋螺纹几何构造异常。");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxAssemblyDocument::buildThreadPreviewWorldShape(const ThreadFeatureSpec& spec,
                                                                  QString& outError) const
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
            return TopoDS_Shape();

        const TopoDS_Shape cutterLocal = buildThreadCutterLocalShape(*p, spec, outError);
        if (cutterLocal.IsNull())
            return TopoDS_Shape();
        return BRepBuilderAPI_Transform(cutterLocal, toTrsfDetail(n->worldTransform), true).Shape();
    }

    uint32_t MxAssemblyDocument::applyThreadFeature(const ThreadFeatureSpec& spec, QString& outError)
    {
        AssemblyNode* n = mutableNode(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
        {
            outError = QStringLiteral("请先拾取待攻丝或车削螺纹的圆柱面。");
            return 0;
        }

        const TopoDS_Shape cutterLocal = buildThreadCutterLocalShape(*p, spec, outError);
        if (cutterLocal.IsNull())
            return 0;

        try
        {
            BRepAlgoAPI_Cut cutAlgo;
            TopTools_ListOfShape args, tools;
            args.Append(p->shape);
            tools.Append(cutterLocal);
            cutAlgo.SetArguments(args);
            cutAlgo.SetTools(tools);
            cutAlgo.SetFuzzyValue(1.0e-4);
            cutAlgo.SetRunParallel(Standard_True);
            cutAlgo.Build();
            if (!cutAlgo.IsDone() || cutAlgo.Shape().IsNull())
            {
                outError = QStringLiteral("三维螺旋螺纹布尔切削失败，请适当减小螺距或螺纹长度。");
                return 0;
            }

            const uint32_t newProto = addPrototypeFromShape(
                p->name + QStringLiteral("_Thread"), cutAlgo.Shape(), p->defaultColor);
            if (newProto != 0)
                setNodePrototypeId(spec.targetNodeId, newProto);
            return newProto;
        }
        catch (...)
        {
            outError = QStringLiteral("三维螺旋螺纹布尔求差异常。");
            return 0;
        }
    }

    // =========================================================================
    // 5. 三维装配配合约束求解器 (3D Assembly Positioning Mates: 支持同轴+贴合/偏置复合自由度保持)
    // =========================================================================
    namespace
    {
        struct PartActiveDofLock
        {
            bool fixedPose = false;
            bool hasAxisLock = false;
            QVector3D lockedAxisOriginW{0, 0, 0};
            QVector3D lockedAxisDirW{0, 0, 1};
            bool hasPlaneTranslationLock = false;
            QVector3D lockedPlaneNormalW{0, 0, 1};
        };

        void extractPickLocalAnchorAndAxis(const MxAssemblyDocument& doc,
                                           const SmartPickHit& hit,
                                           QVector3D& outLocalPt,
                                           QVector3D& outLocalAxis)
        {
            outLocalPt = QVector3D(0, 0, 0);
            outLocalAxis = QVector3D(0, 0, 1);
            const AssemblyNode* n = doc.node(hit.instanceNodeId);
            if (!n)
                return;

            bool invOk = false;
            const QMatrix4x4 invW = n->worldTransform.inverted(&invOk);
            if (!invOk)
                return;

            if (hit.hasAnalyticInference)
            {
                outLocalPt = invW.map(hit.worldFeature.origin);
                QVector3D la = invW.mapVector(hit.worldFeature.axis);
                if (la.lengthSquared() > 1e-8f)
                    outLocalAxis = la.normalized();
                return;
            }
            outLocalPt = invW.map(hit.worldHitPoint);
            const PartPrototype* p = doc.prototype(n->protoId);
            if (p)
            {
                if (hit.topoKind == TopoKind::Face && hit.subShapeIndex < p->faceMeta.size())
                {
                    if (p->faceMeta[hit.subShapeIndex].axis.lengthSquared() > 1e-8f)
                        outLocalAxis = p->faceMeta[hit.subShapeIndex].axis.normalized();
                }
                else if (hit.topoKind == TopoKind::Edge && hit.subShapeIndex < p->edgeMeta.size())
                {
                    if (p->edgeMeta[hit.subShapeIndex].axis.lengthSquared() > 1e-8f)
                        outLocalAxis = p->edgeMeta[hit.subShapeIndex].axis.normalized();
                }
            }
        }

        bool resolveMateWorldGeometry(const MxAssemblyDocument& doc,
                                      const AssemblyMateConstraint& mate,
                                      const QMatrix4x4& movingWorldTr,
                                      QVector3D& outMovPtW,
                                      QVector3D& outMovAxisW,
                                      QVector3D& outRefPtW,
                                      QVector3D& outRefAxisW)
        {
            outMovPtW = movingWorldTr.map(mate.movingLocalPoint);
            outMovAxisW = movingWorldTr.mapVector(mate.movingLocalAxis);
            if (outMovAxisW.lengthSquared() < 1e-8f)
                outMovAxisW = QVector3D(0, 0, 1);
            else
                outMovAxisW.normalize();

            if (mate.kind == AssemblyMateKind::FixComponent)
            {
                outRefPtW = outMovPtW;
                outRefAxisW = outMovAxisW;
                return true;
            }

            if (mate.referenceDatumId != 0)
            {
                const DatumObject* d = doc.datum(mate.referenceDatumId);
                if (!d)
                    return false;
                outRefPtW = d->originWorld;
                outRefAxisW = d->normalOrAxis.lengthSquared() > 1e-8f ? d->normalOrAxis.normalized() : QVector3D(0, 0, 1);
                return true;
            }

            const AssemblyNode* refNode = doc.node(mate.referenceNodeId);
            if (!refNode)
                return false;
            outRefPtW = refNode->worldTransform.map(mate.referenceLocalPoint);
            outRefAxisW = refNode->worldTransform.mapVector(mate.referenceLocalAxis);
            if (outRefAxisW.lengthSquared() < 1e-8f)
                outRefAxisW = QVector3D(0, 0, 1);
            else
                outRefAxisW.normalize();
            return true;
        }

        QMatrix4x4 buildRotationAroundPoint(const QVector3D& pivotW, const QQuaternion& qRot)
        {
            QMatrix4x4 tr;
            tr.setToIdentity();
            tr.translate(pivotW);
            tr.rotate(qRot);
            tr.translate(-pivotW);
            return tr;
        }

        bool solveSingleMateStep(const MxAssemblyDocument& doc,
                                 const AssemblyMateConstraint& mate,
                                 QMatrix4x4& ioMovingWorldTr,
                                 PartActiveDofLock& ioLock,
                                 double& outResidual)
        {
            outResidual = 0.0;
            if (mate.suppressed)
                return true;

            if (mate.kind == AssemblyMateKind::FixComponent)
            {
                ioLock.fixedPose = true;
                return true;
            }
            if (ioLock.fixedPose)
                return true;

            QVector3D pMov, uMov, pRef, uRef;
            if (!resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef))
                return false;

            switch (mate.kind)
            {
            case AssemblyMateKind::Concentric:
            {
                // 1. 旋转使运动件回转轴与参考回转轴严格共线（默认同向，flipAlignment 时反向）
                QVector3D targetDir = mate.flipAlignment ? -uRef : uRef;
                if (!mate.flipAlignment && QVector3D::dotProduct(uMov, uRef) < 0.0f)
                {
                    // 默认优先选择最小旋转角同轴对齐，若显式勾选 flipAlignment 则强制取反
                    targetDir = -uRef;
                }
                else if (mate.flipAlignment && QVector3D::dotProduct(uMov, uRef) < 0.0f)
                {
                    targetDir = uRef;
                }

                const QQuaternion qAlign = QQuaternion::rotationTo(uMov, targetDir);
                ioMovingWorldTr = buildRotationAroundPoint(pMov, qAlign) * ioMovingWorldTr;

                // 重新评估旋转后的轴点，将 pMov 垂直平移投影到参考轴线 (pRef, uRef) 上（保留轴向位置！）
                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                const QVector3D delta = pMov - pRef;
                const QVector3D axialProj = QVector3D::dotProduct(delta, uRef) * uRef;
                const QVector3D radialErr = delta - axialProj;

                QMatrix4x4 trShift;
                trShift.setToIdentity();
                trShift.translate(-radialErr);
                ioMovingWorldTr = trShift * ioMovingWorldTr;

                ioLock.hasAxisLock = true;
                ioLock.lockedAxisOriginW = pRef;
                ioLock.lockedAxisDirW = uRef;

                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                const QVector3D rem = (pMov - pRef) - QVector3D::dotProduct(pMov - pRef, uRef) * uRef;
                outResidual = rem.length() + (1.0 - std::abs(QVector3D::dotProduct(uMov, uRef))) * 50.0;
                return true;
            }
            case AssemblyMateKind::TouchAlign:
            case AssemblyMateKind::DistanceOffset:
            {
                // 接触贴合（默认外法向相对贴合 nMov = -nRef；flipAlignment=true 时同向共面对齐 nMov = +nRef）
                const QVector3D targetNormal = mate.flipAlignment ? uRef : -uRef;

                if (!ioLock.hasAxisLock)
                {
                    const QQuaternion qAlign = QQuaternion::rotationTo(uMov, targetNormal);
                    ioMovingWorldTr = buildRotationAroundPoint(pMov, qAlign) * ioMovingWorldTr;
                }
                else
                {
                    // 若该运动件已受同轴约束锁定轴线 uAxis：若当前平面法向与锁定轴正交（如键槽侧面），仅绕锁定轴旋转！
                    const QVector3D uAxis = ioLock.lockedAxisDirW;
                    QVector3D movPerp = uMov - QVector3D::dotProduct(uMov, uAxis) * uAxis;
                    QVector3D tgtPerp = targetNormal - QVector3D::dotProduct(targetNormal, uAxis) * uAxis;
                    if (movPerp.lengthSquared() > 1e-4f && tgtPerp.lengthSquared() > 1e-4f)
                    {
                        movPerp.normalize();
                        tgtPerp.normalize();
                        const QQuaternion qSpin = QQuaternion::rotationTo(movPerp, tgtPerp);
                        ioMovingWorldTr = buildRotationAroundPoint(ioLock.lockedAxisOriginW, qSpin) * ioMovingWorldTr;
                    }
                }

                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                const float desiredSignedDist = (mate.kind == AssemblyMateKind::DistanceOffset)
                    ? static_cast<float>(mate.flipAlignment ? -mate.offsetOrAngle : mate.offsetOrAngle)
                    : 0.0f;
                const float curSignedDist = QVector3D::dotProduct(pMov - pRef, uRef);
                const float gap = desiredSignedDist - curSignedDist;

                QVector3D shiftVec = uRef * gap;
                if (ioLock.hasAxisLock)
                {
                    // 严格沿已锁定的同轴方向滑动，绝不破坏已建立的同轴度！
                    const float cosAxial = QVector3D::dotProduct(ioLock.lockedAxisDirW, uRef);
                    if (std::abs(cosAxial) > 0.12f)
                        shiftVec = ioLock.lockedAxisDirW * (gap / cosAxial);
                    else
                        shiftVec = QVector3D(0, 0, 0);
                }

                QMatrix4x4 trShift;
                trShift.setToIdentity();
                trShift.translate(shiftVec);
                ioMovingWorldTr = trShift * ioMovingWorldTr;

                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                outResidual = std::abs(QVector3D::dotProduct(pMov - pRef, uRef) - desiredSignedDist);
                return true;
            }
            case AssemblyMateKind::Parallel:
            {
                const QVector3D targetDir = mate.flipAlignment ? -uRef : uRef;
                const QQuaternion qAlign = QQuaternion::rotationTo(uMov, targetDir);
                const QVector3D pivot = ioLock.hasAxisLock ? ioLock.lockedAxisOriginW : pMov;
                ioMovingWorldTr = buildRotationAroundPoint(pivot, qAlign) * ioMovingWorldTr;
                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                outResidual = (1.0 - std::abs(QVector3D::dotProduct(uMov, uRef))) * 50.0;
                return true;
            }
            case AssemblyMateKind::Perpendicular:
            case AssemblyMateKind::Angle:
            {
                const double targetDeg = (mate.kind == AssemblyMateKind::Perpendicular)
                    ? 90.0
                    : (mate.flipAlignment ? (180.0 - mate.offsetOrAngle) : mate.offsetOrAngle);
                const double curCos = std::clamp(static_cast<double>(QVector3D::dotProduct(uMov, uRef)), -1.0, 1.0);
                const double curDeg = std::acos(curCos) * (180.0 / kPiDetail);
                const double deltaDeg = targetDeg - curDeg;

                QVector3D rotAxis = ioLock.hasAxisLock
                    ? ioLock.lockedAxisDirW
                    : QVector3D::crossProduct(uRef, uMov);
                if (rotAxis.lengthSquared() < 1e-6f)
                {
                    const QVector3D ref = (std::abs(uRef.z()) < 0.85f) ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0);
                    rotAxis = QVector3D::crossProduct(uRef, ref);
                }
                rotAxis.normalize();
                const QQuaternion qRot = QQuaternion::fromAxisAndAngle(rotAxis, static_cast<float>(deltaDeg));
                const QVector3D pivot = ioLock.hasAxisLock ? ioLock.lockedAxisOriginW : pMov;
                ioMovingWorldTr = buildRotationAroundPoint(pivot, qRot) * ioMovingWorldTr;

                resolveMateWorldGeometry(doc, mate, ioMovingWorldTr, pMov, uMov, pRef, uRef);
                const double newCos = std::clamp(static_cast<double>(QVector3D::dotProduct(uMov, uRef)), -1.0, 1.0);
                outResidual = std::abs(std::acos(newCos) * (180.0 / kPiDetail) - targetDeg);
                return true;
            }
            default:
                return true;
            }
        }
    } // namespace

    const AssemblyMateConstraint* MxAssemblyDocument::assemblyMate(uint32_t mateId) const
    {
        for (const auto& m : m_assemblyMates)
            if (m.mateId == mateId)
                return &m;
        return nullptr;
    }

    AssemblyMateConstraint MxAssemblyDocument::makeMateFromPicks(AssemblyMateKind kind,
                                                                 const SmartPickHit& movingHit,
                                                                 const SmartPickHit& refHit,
                                                                 uint32_t refDatumId,
                                                                 double offsetOrAngle,
                                                                 bool flipAlignment) const
    {
        AssemblyMateConstraint m;
        m.kind = kind;
        m.movingNodeId = movingHit.instanceNodeId;
        m.movingTopoKindRaw = static_cast<uint8_t>(movingHit.topoKind);
        m.movingSubIndex = movingHit.subShapeIndex;
        extractPickLocalAnchorAndAxis(*this, movingHit, m.movingLocalPoint, m.movingLocalAxis);

        m.referenceDatumId = refDatumId;
        if (refDatumId == 0 && refHit.isValid())
        {
            m.referenceNodeId = refHit.instanceNodeId;
            m.referenceTopoKindRaw = static_cast<uint8_t>(refHit.topoKind);
            m.referenceSubIndex = refHit.subShapeIndex;
            extractPickLocalAnchorAndAxis(*this, refHit, m.referenceLocalPoint, m.referenceLocalAxis);
        }

        m.offsetOrAngle = offsetOrAngle;
        m.flipAlignment = flipAlignment;
        return m;
    }

    bool MxAssemblyDocument::previewAssemblyMateTransform(const AssemblyMateConstraint& draftMate,
                                                          QMatrix4x4& outNewMovingWorldTr,
                                                          double* outResidualError) const
    {
        const AssemblyNode* movNode = node(draftMate.movingNodeId);
        if (!movNode)
            return false;

        outNewMovingWorldTr = movNode->worldTransform;
        PartActiveDofLock dofLock;

        // 先应用该运动件已存在的全部激活配合，锁定先前建立的同轴/固定自由度，再叠加当前草稿配合！
        for (const auto& existing : m_assemblyMates)
        {
            if (existing.suppressed || existing.movingNodeId != draftMate.movingNodeId || existing.mateId == draftMate.mateId)
                continue;
            double dummyErr = 0.0;
            solveSingleMateStep(*this, existing, outNewMovingWorldTr, dofLock, dummyErr);
        }

        double err = 0.0;
        const bool ok = solveSingleMateStep(*this, draftMate, outNewMovingWorldTr, dofLock, err);
        if (outResidualError)
            *outResidualError = err;
        return ok;
    }

    uint32_t MxAssemblyDocument::addAssemblyMate(const AssemblyMateConstraint& mate, QString& outError)
    {
        if (mate.movingNodeId == 0 || !node(mate.movingNodeId))
        {
            outError = QStringLiteral("请先拾取有效的待定位运动组件零件。");
            return 0;
        }
        if (mate.kind != AssemblyMateKind::FixComponent && mate.referenceDatumId == 0)
        {
            if (mate.referenceNodeId == 0 || !node(mate.referenceNodeId))
            {
                outError = QStringLiteral("请拾取有效的参考目标组件或基准图元。");
                return 0;
            }
            if (mate.referenceNodeId == mate.movingNodeId)
            {
                outError = QStringLiteral("运动组件与参考目标组件不能是同一个零件。");
                return 0;
            }
        }

        AssemblyMateConstraint copy = mate;
        copy.mateId = m_nextMateId++;
        if (copy.name.trimmed().isEmpty())
        {
            QString kindLabel;
            switch (copy.kind)
            {
            case AssemblyMateKind::Concentric:     kindLabel = QStringLiteral("同轴配合"); break;
            case AssemblyMateKind::TouchAlign:     kindLabel = QStringLiteral("接触贴合"); break;
            case AssemblyMateKind::DistanceOffset: kindLabel = QStringLiteral("距离配合"); break;
            case AssemblyMateKind::Parallel:       kindLabel = QStringLiteral("平行配合"); break;
            case AssemblyMateKind::Perpendicular:  kindLabel = QStringLiteral("垂直配合"); break;
            case AssemblyMateKind::Angle:          kindLabel = QStringLiteral("角度配合"); break;
            case AssemblyMateKind::FixComponent:   kindLabel = QStringLiteral("固定组件"); break;
            }
            copy.name = QStringLiteral("%1_%2").arg(kindLabel).arg(copy.mateId);
        }
        m_assemblyMates.push_back(copy);
        solveAssemblyMates(&outError);
        ++m_revision;
        return copy.mateId;
    }

    bool MxAssemblyDocument::updateAssemblyMate(uint32_t mateId,
                                                const AssemblyMateConstraint& updated,
                                                QString& outError)
    {
        for (auto& m : m_assemblyMates)
        {
            if (m.mateId == mateId)
            {
                const QString keepName = updated.name.trimmed().isEmpty() ? m.name : updated.name;
                m = updated;
                m.mateId = mateId;
                m.name = keepName;
                solveAssemblyMates(&outError);
                ++m_revision;
                return true;
            }
        }
        outError = QStringLiteral("未找到目标装配配合约束。");
        return false;
    }

    bool MxAssemblyDocument::removeAssemblyMate(uint32_t mateId)
    {
        const auto it = std::remove_if(m_assemblyMates.begin(), m_assemblyMates.end(),
            [mateId](const AssemblyMateConstraint& m) { return m.mateId == mateId; });
        if (it == m_assemblyMates.end())
            return false;
        m_assemblyMates.erase(it, m_assemblyMates.end());
        ++m_revision;
        return true;
    }

    bool MxAssemblyDocument::setAssemblyMateSuppressed(uint32_t mateId, bool suppressed, QString& outError)
    {
        for (auto& m : m_assemblyMates)
        {
            if (m.mateId == mateId)
            {
                m.suppressed = suppressed;
                solveAssemblyMates(&outError);
                ++m_revision;
                return true;
            }
        }
        outError = QStringLiteral("未找到目标装配配合约束。");
        return false;
    }

    bool MxAssemblyDocument::solveAssemblyMates(QString* outDiagnostic)
    {
        if (m_assemblyMates.empty())
            return true;

        bool allSatisfied = true;
        // 多遍松弛求解支持链式装配依赖 (Part C -> Part B -> Part A)
        for (int pass = 0; pass < 3; ++pass)
        {
            std::unordered_map<uint32_t, PartActiveDofLock> locks;
            allSatisfied = true;

            for (auto& mate : m_assemblyMates)
            {
                if (mate.suppressed)
                {
                    mate.satisfied = true;
                    mate.maxError = 0.0;
                    continue;
                }
                const AssemblyNode* movNode = node(mate.movingNodeId);
                if (!movNode)
                {
                    mate.satisfied = false;
                    allSatisfied = false;
                    continue;
                }

                QMatrix4x4 curW = movNode->worldTransform;
                double err = 0.0;
                const bool ok = solveSingleMateStep(*this, mate, curW, locks[mate.movingNodeId], err);
                setNodeWorldTransform(mate.movingNodeId, curW);
                mate.maxError = err;
                mate.satisfied = ok && (err < 0.05);
                if (!mate.satisfied)
                {
                    allSatisfied = false;
                    if (outDiagnostic && pass == 2)
                        *outDiagnostic = QStringLiteral("配合 %1 存在过约束残差 %2").arg(mate.name).arg(err, 0, 'f', 3);
                }
            }
            if (allSatisfied)
                break;
        }
        return allSatisfied;
    }
} // namespace MxGeo
