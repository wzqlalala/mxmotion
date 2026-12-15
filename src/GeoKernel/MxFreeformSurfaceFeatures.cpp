#include "GeoKernel/MxAssemblyDocument.h"

#include <BRepAdaptor_CompCurve.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_MakeFilling.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <GeomConvert.hxx>
#include <GeomFill_BSplineCurves.hxx>
#include <GeomLib.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierCurve.hxx>
#include <Geom_BoundedSurface.hxx>
#include <Geom_Curve.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_Surface.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <ShapeFix_Edge.hxx>
#include <ShapeFix_Shape.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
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
        constexpr double kPiSurf = 3.14159265358979323846;

        gp_Trsf toTrsfSurf(const QMatrix4x4& m)
        {
            gp_Trsf tr;
            tr.SetValues(
                m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                m(2, 0), m(2, 1), m(2, 2), m(2, 3));
            return tr;
        }

        TopoDS_Wire extractFirstWireFromShape(const TopoDS_Shape& sh)
        {
            if (sh.IsNull())
                return TopoDS_Wire();
            if (sh.ShapeType() == TopAbs_WIRE)
                return TopoDS::Wire(sh);
            if (sh.ShapeType() == TopAbs_FACE)
                return BRepTools::OuterWire(TopoDS::Face(sh));
            if (sh.ShapeType() == TopAbs_EDGE)
            {
                BRepBuilderAPI_MakeWire mw(TopoDS::Edge(sh));
                return mw.IsDone() ? mw.Wire() : TopoDS_Wire();
            }
            for (TopExp_Explorer expW(sh, TopAbs_WIRE); expW.More(); expW.Next())
                return TopoDS::Wire(expW.Current());

            BRepBuilderAPI_MakeWire mw;
            TopTools_ListOfShape edgeList;
            for (TopExp_Explorer expE(sh, TopAbs_EDGE); expE.More(); expE.Next())
                edgeList.Append(expE.Current());
            if (!edgeList.IsEmpty())
            {
                mw.Add(edgeList);
                if (mw.IsDone())
                    return mw.Wire();
            }
            return TopoDS_Wire();
        }

        bool computeWirePlaneAndCenter(const TopoDS_Wire& wire, gp_Pnt& outCenter, gp_Dir& outNormal, gp_Dir& outX)
        {
            std::vector<gp_Pnt> pts;
            for (TopExp_Explorer expE(wire, TopAbs_EDGE); expE.More(); expE.Next())
            {
                BRepAdaptor_Curve crv(TopoDS::Edge(expE.Current()));
                const double u0 = crv.FirstParameter();
                const double u1 = crv.LastParameter();
                for (int k = 0; k <= 4; ++k)
                    pts.push_back(crv.Value(u0 + (u1 - u0) * (k / 4.0)));
            }
            if (pts.size() < 2)
                return false;

            gp_XYZ sum(0, 0, 0);
            for (const gp_Pnt& p : pts)
                sum += p.XYZ();
            outCenter = gp_Pnt(sum / static_cast<double>(pts.size()));

            gp_Vec bestCross(0, 0, 0);
            for (std::size_t i = 0; i + 1 < pts.size(); ++i)
            {
                const gp_Vec a(outCenter, pts[i]);
                const gp_Vec b(outCenter, pts[i + 1]);
                bestCross += a.Crossed(b);
            }
            if (bestCross.SquareMagnitude() > 1.0e-10)
            {
                outNormal = gp_Dir(bestCross);
            }
            else
            {
                // 开放单直线段截面：取与弦方向正交的默认平面法向
                gp_Vec chord(pts.front(), pts.back());
                if (chord.SquareMagnitude() < 1.0e-10)
                    chord = gp_Vec(1, 0, 0);
                const gp_Vec ref = (std::abs(chord.Normalized().Z()) < 0.85) ? gp_Vec(0, 0, 1) : gp_Vec(0, 1, 0);
                outNormal = gp_Dir(chord.Crossed(ref));
            }

            gp_Vec xCand(outCenter, pts.front());
            xCand -= outNormal.XYZ() * xCand.Dot(gp_Vec(outNormal));
            if (xCand.SquareMagnitude() < 1.0e-10)
            {
                const gp_Vec ref = (std::abs(outNormal.Z()) < 0.85) ? gp_Vec(0, 0, 1) : gp_Vec(1, 0, 0);
                xCand = gp_Vec(outNormal).Crossed(ref);
            }
            outX = gp_Dir(xCand);
            return true;
        }

        // 计算边在关联曲面中点处指向曲面外部的单位切向矢量（供 G1 相切桥接曲面使用）
        bool computeOutwardSurfaceCrossTangent(const TopoDS_Edge& edge,
                                               const TopoDS_Face& face,
                                               gp_Vec& outUnitCrossTang)
        {
            if (edge.IsNull() || face.IsNull())
                return false;
            try
            {
                ShapeFix_Edge sfe;
                sfe.FixAddPCurve(edge, face, Standard_False, 1.0e-3);

                BRepAdaptor_Curve crv(edge);
                const double uMid = 0.5 * (crv.FirstParameter() + crv.LastParameter());
                gp_Pnt pEdge;
                gp_Vec edgeTang;
                crv.D1(uMid, pEdge, edgeTang);
                if (edgeTang.SquareMagnitude() < 1.0e-12)
                    return false;
                edgeTang.Normalize();

                GProp_GProps fProps;
                BRepGProp::SurfaceProperties(face, fProps);
                const gp_Pnt fCenter = fProps.CentreOfMass();

                BRepAdaptor_Surface surf(face, Standard_True);
                gp_Vec faceNorm(0, 0, 1);
                if (surf.GetType() == GeomAbs_Plane)
                {
                    gp_Dir n = surf.Plane().Axis().Direction();
                    if (face.Orientation() == TopAbs_REVERSED)
                        n.Reverse();
                    faceNorm = gp_Vec(n);
                }
                else
                {
                    const double su = 0.5 * (surf.FirstUParameter() + surf.LastUParameter());
                    const double sv = 0.5 * (surf.FirstVParameter() + surf.LastVParameter());
                    gp_Pnt sp;
                    gp_Vec du, dv;
                    surf.D1(su, sv, sp, du, dv);
                    gp_Vec n = du.Crossed(dv);
                    if (n.SquareMagnitude() > 1.0e-12)
                    {
                        n.Normalize();
                        if (face.Orientation() == TopAbs_REVERSED)
                            n.Reverse();
                        faceNorm = n;
                    }
                }

                gp_Vec crossT = faceNorm.Crossed(edgeTang);
                if (crossT.SquareMagnitude() < 1.0e-12)
                    return false;
                crossT.Normalize();

                // 确保切矢指向远离原支撑面质心的桥接外侧
                const gp_Vec fromFace(fCenter, pEdge);
                if (crossT.Dot(fromFace) < 0.0)
                    crossT.Reverse();
                outUnitCrossTang = crossT;
                return true;
            }
            catch (...)
            {
                return false;
            }
        }
    } // namespace

    // =========================================================================
    // 1. 引导扫掠 (SweptSection: 支持 2D/3D 引导线、线性扭转角、末端等比缩放、实体/开放片体)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildSweptSectionWorldShape(const SweptSectionSpec& spec,
                                                                 QString& outError) const
    {
        const TopoDS_Wire sectionWire = extractFirstWireFromShape(spec.sectionWorldShape);
        const TopoDS_Wire spineWire   = extractFirstWireFromShape(spec.spineWorldWire);
        if (sectionWire.IsNull())
        {
            outError = QStringLiteral("引导扫掠缺少有效的截面轮廓，请选择草图或边界环。");
            return TopoDS_Shape();
        }
        if (spineWire.IsNull())
        {
            outError = QStringLiteral("引导扫掠缺少有效的引导脊线，请选择三维草图或边链。");
            return TopoDS_Shape();
        }

        const bool hasTwistOrScale = (std::abs(spec.twistAngleDeg) > 0.05)
                                  || (std::abs(spec.endScaleFactor - 1.0) > 1.0e-3);
        const bool isClosedSection = BRep_Tool::IsClosed(sectionWire);

        // 标准无扭转无缩放扫掠：优先尝试精确解析/C1 MakePipeShell
        if (!hasTwistOrScale)
        {
            try
            {
                BRepOffsetAPI_MakePipeShell pipe(spineWire);
                if (spec.frenetMode)
                {
                    pipe.SetMode(Standard_False); // CorrectedFrenet 防拐点突变翻转
                }
                else
                {
                    pipe.SetDiscreteMode();
                }
                pipe.SetTransitionMode(BRepBuilderAPI_RoundCorner);
                pipe.Add(sectionWire, Standard_False, Standard_True);
                pipe.Build();
                if (pipe.IsDone() && !pipe.Shape().IsNull())
                {
                    if (spec.makeSolid && isClosedSection)
                        pipe.MakeSolid();
                    return pipe.Shape();
                }
            }
            catch (...) {}
        }

        // 平行输运标架 (Bishop Parallel Transport Frame) 多站截面放样：
        // 原生支持 0..720° 线性扭转 + 0.1..5.0 末端缩放 + 开放片体/封闭实体！
        try
        {
            BRepAdaptor_CompCurve spineCrv(spineWire);
            const double u0 = spineCrv.FirstParameter();
            const double u1 = spineCrv.LastParameter();
            if (std::abs(u1 - u0) < 1.0e-7)
            {
                outError = QStringLiteral("引导脊线长度过短，无法执行扫掠。");
                return TopoDS_Shape();
            }

            gp_Pnt secCenter;
            gp_Dir secNormal, secX;
            if (!computeWirePlaneAndCenter(sectionWire, secCenter, secNormal, secX))
            {
                outError = QStringLiteral("无法解析扫掠截面的局部平面标架。");
                return TopoDS_Shape();
            }

            // 将截面先归一化到局部 XY 平面原点（零位模板）
            gp_Trsf toLocalOrigin;
            toLocalOrigin.SetTransformation(gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)),
                                            gp_Ax3(secCenter, secNormal, secX));
            const TopoDS_Shape canonicalWireShape = BRepBuilderAPI_Transform(sectionWire, toLocalOrigin, true).Shape();
            const TopoDS_Wire canonicalWire = TopoDS::Wire(canonicalWireShape);

            const int numStations = std::clamp(
                static_cast<int>(std::ceil(std::abs(spec.twistAngleDeg) / 10.0)) + 20, 20, 72);

            gp_Pnt pStart;
            gp_Vec vStart;
            spineCrv.D1(u0, pStart, vStart);
            if (vStart.SquareMagnitude() < 1.0e-12)
                vStart = gp_Vec(0, 0, 1);
            gp_Dir prevT(vStart);

            gp_Vec initN = gp_Vec(secX) - gp_Vec(prevT) * gp_Vec(secX).Dot(gp_Vec(prevT));
            if (initN.SquareMagnitude() < 1.0e-8)
            {
                const gp_Vec ref = (std::abs(prevT.Z()) < 0.85) ? gp_Vec(0, 0, 1) : gp_Vec(1, 0, 0);
                initN = gp_Vec(prevT).Crossed(ref);
            }
            gp_Dir prevN(initN);
            const gp_Dir fixedN = prevN;

            const double endScale = std::clamp(spec.endScaleFactor, 0.08, 8.0);
            const double totalTwistRad = spec.twistAngleDeg * (kPiSurf / 180.0);

            BRepOffsetAPI_ThruSections loft(
                (spec.makeSolid && isClosedSection) ? Standard_True : Standard_False,
                Standard_False,
                1.0e-3);
            loft.SetMaxDegree(5);

            for (int k = 0; k < numStations; ++k)
            {
                const double s = static_cast<double>(k) / static_cast<double>(numStations - 1);
                const double u = u0 + s * (u1 - u0);
                gp_Pnt pCur;
                gp_Vec vCur;
                spineCrv.D1(u, pCur, vCur);
                gp_Dir curT = (vCur.SquareMagnitude() > 1.0e-12) ? gp_Dir(vCur) : prevT;

                gp_Dir curN = prevN;
                if (spec.frenetMode)
                {
                    // Bishop 最小旋转平行输运
                    gp_Vec proj = gp_Vec(prevN) - gp_Vec(curT) * gp_Vec(prevN).Dot(gp_Vec(curT));
                    if (proj.SquareMagnitude() > 1.0e-10)
                    {
                        curN = gp_Dir(proj);
                    }
                    else
                    {
                        const gp_Vec bin = gp_Vec(prevT).Crossed(gp_Vec(prevN));
                        curN = gp_Dir(bin.Crossed(gp_Vec(curT)));
                    }
                }
                else
                {
                    gp_Vec proj = gp_Vec(fixedN) - gp_Vec(curT) * gp_Vec(fixedN).Dot(gp_Vec(curT));
                    curN = (proj.SquareMagnitude() > 1.0e-10) ? gp_Dir(proj) : prevN;
                }
                prevT = curT;
                prevN = curN;

                gp_Dir twistedN = curN;
                if (std::abs(totalTwistRad) > 1.0e-6)
                {
                    gp_Trsf rotTwist;
                    rotTwist.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), curT), s * totalTwistRad);
                    twistedN = curN.Transformed(rotTwist);
                }

                const double scaleS = 1.0 + s * (endScale - 1.0);
                gp_Trsf trScale;
                trScale.SetScale(gp_Pnt(0, 0, 0), scaleS);

                gp_Trsf trPlace;
                trPlace.SetTransformation(gp_Ax3(pCur, curT, twistedN),
                                          gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)));

                const TopoDS_Shape scaledW = BRepBuilderAPI_Transform(canonicalWire, trScale, true).Shape();
                const TopoDS_Shape placedW = BRepBuilderAPI_Transform(scaledW, trPlace, true).Shape();
                loft.AddWire(TopoDS::Wire(placedW));
            }

            loft.Build();
            if (!loft.IsDone() || loft.Shape().IsNull())
            {
                outError = QStringLiteral("引导扫掠曲面拟合未收敛，请减小扭转角度或增大脊线曲率半径。");
                return TopoDS_Shape();
            }
            return loft.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("引导扫掠特征求解异常，请检查截面是否自交。");
            return TopoDS_Shape();
        }
    }

    uint32_t MxAssemblyDocument::applySweptSectionFeature(const SweptSectionSpec& spec,
                                                          QString& outError,
                                                          uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape tool = buildSweptSectionWorldShape(spec, outError);
        if (tool.IsNull())
            return 0;

        FeatureBoolMode bm = static_cast<FeatureBoolMode>(spec.boolModeRaw);
        if (!spec.makeSolid)
            bm = FeatureBoolMode::CreateNew; // 开放片体直接生成独立曲面片体部件

        return commitFeatureToolShape(
            tool, bm, spec.targetNodeId, spec.featureName, QColor(96, 178, 214), outError, outAffectedNodeId);
    }

    // =========================================================================
    // 2. 有界 N 边补片曲面 (BoundedPatch: G0 位置连续 / G1 相切连续 + 可选自动缝合)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildBoundedPatchWorldShape(const BoundedPatchSpec& spec,
                                                                 QString& outError) const
    {
        std::vector<TopoDS_Edge> edges;
        for (const auto& s : spec.boundaryWorldEdges)
        {
            for (TopExp_Explorer expE(s, TopAbs_EDGE); expE.More(); expE.Next())
                edges.push_back(TopoDS::Edge(expE.Current()));
        }
        if (edges.empty())
        {
            outError = QStringLiteral("请至少拾取一条闭合环或两条以上的边界边以构造有界补片曲面。");
            return TopoDS_Shape();
        }

        // 单条闭合边（如圆孔开口边缘）：优先直接构造解析面或盘面
        if (edges.size() == 1 && BRep_Tool::IsClosed(edges.front()))
        {
            try
            {
                BRepBuilderAPI_MakeWire mw(edges.front());
                if (mw.IsDone())
                {
                    BRepBuilderAPI_MakeFace mf(mw.Wire(), Standard_False);
                    if (mf.IsDone() && !mf.Shape().IsNull())
                        return mf.Shape();
                }
            }
            catch (...) {}
        }

        try
        {
            BRepOffsetAPI_MakeFilling filler(3, 16, 2, Standard_False, 1.0e-5, 1.0e-3, 0.02, 0.1, 8, 9);
            const bool hasSupportFaces = spec.tangentG1 && (spec.supportWorldFaces.size() == edges.size());

            for (std::size_t i = 0; i < edges.size(); ++i)
            {
                bool addedG1 = false;
                if (hasSupportFaces && !spec.supportWorldFaces[i].IsNull()
                    && spec.supportWorldFaces[i].ShapeType() == TopAbs_FACE)
                {
                    try
                    {
                        const TopoDS_Face supFace = TopoDS::Face(spec.supportWorldFaces[i]);
                        ShapeFix_Edge sfe;
                        sfe.FixAddPCurve(edges[i], supFace, Standard_False, 1.0e-3);
                        filler.Add(edges[i], supFace, GeomAbs_G1, Standard_True);
                        addedG1 = true;
                    }
                    catch (...)
                    {
                        addedG1 = false;
                    }
                }
                if (!addedG1)
                    filler.Add(edges[i], GeomAbs_C0, Standard_True);
            }

            filler.Build();
            if (filler.IsDone() && !filler.Shape().IsNull())
                return filler.Shape();
        }
        catch (...) {}

        // 兜底：若边界边构成平面或准平面闭合环，回退 BRepBuilderAPI_MakeFace
        try
        {
            BRepBuilderAPI_MakeWire mw;
            TopTools_ListOfShape eList;
            for (const auto& e : edges)
                eList.Append(e);
            mw.Add(eList);
            if (mw.IsDone())
            {
                BRepBuilderAPI_MakeFace mf(mw.Wire(), Standard_False);
                if (mf.IsDone() && !mf.Shape().IsNull())
                    return mf.Shape();
            }
        }
        catch (...) {}

        outError = QStringLiteral("所选边界未能围成有效补片曲面，请确保边界边首尾相连。");
        return TopoDS_Shape();
    }

    uint32_t MxAssemblyDocument::applyBoundedPatchFeature(const BoundedPatchSpec& spec,
                                                          QString& outError,
                                                          uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape patchWorld = buildBoundedPatchWorldShape(spec, outError);
        if (patchWorld.IsNull())
            return 0;

        if (spec.sewIntoTarget && spec.targetNodeId != 0)
        {
            AssemblyNode* targetNode = mutableNode(spec.targetNodeId);
            const PartPrototype* targetProto = (targetNode && !targetNode->isSubAssembly)
                ? prototype(targetNode->protoId) : nullptr;
            if (targetNode && targetProto && !targetProto->shape.IsNull())
            {
                bool invOk = false;
                const QMatrix4x4 invW = targetNode->worldTransform.inverted(&invOk);
                if (invOk)
                {
                    try
                    {
                        const TopoDS_Shape patchLocal = BRepBuilderAPI_Transform(patchWorld, toTrsfSurf(invW), true).Shape();
                        BRepBuilderAPI_Sewing sewer(1.0e-2);
                        sewer.Add(targetProto->shape);
                        sewer.Add(patchLocal);
                        sewer.Perform();
                        TopoDS_Shape sewed = sewer.SewedShape();
                        if (!sewed.IsNull())
                        {
                            if (sewed.ShapeType() == TopAbs_SHELL && BRep_Tool::IsClosed(sewed))
                            {
                                BRepBuilderAPI_MakeSolid ms(TopoDS::Shell(sewed));
                                if (ms.IsDone() && !ms.Shape().IsNull())
                                    sewed = ms.Shape();
                            }
                            const uint32_t newProto = addPrototypeFromShape(
                                targetProto->name + QStringLiteral("_PatchSew"), sewed, targetProto->defaultColor);
                            if (newProto != 0)
                            {
                                setNodePrototypeId(spec.targetNodeId, newProto);
                                if (outAffectedNodeId)
                                    *outAffectedNodeId = spec.targetNodeId;
                                return newProto;
                            }
                        }
                    }
                    catch (...) {}
                }
            }
        }

        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t newNode = addCustomShapePart(
            m_rootNodeId, spec.featureName, patchWorld, ident, QColor(86, 188, 210), 12);
        if (outAffectedNodeId)
            *outAffectedNodeId = newNode;
        const AssemblyNode* nn = node(newNode);
        return nn ? nn->protoId : 0;
    }

    // =========================================================================
    // 3. 桥接过渡曲面 (BridgeSurface: 双边 G0 直纹或 G1 支撑面相切连续 Coons/Hermite 曲面)
    // =========================================================================
    TopoDS_Shape MxAssemblyDocument::buildBridgeSurfaceWorldShape(const BridgeSurfaceSpec& spec,
                                                                  QString& outError) const
    {
        TopoDS_Edge edgeA, edgeB;
        for (TopExp_Explorer exp(spec.edgeWorldA, TopAbs_EDGE); exp.More(); exp.Next()) { edgeA = TopoDS::Edge(exp.Current()); break; }
        for (TopExp_Explorer exp(spec.edgeWorldB, TopAbs_EDGE); exp.More(); exp.Next()) { edgeB = TopoDS::Edge(exp.Current()); break; }
        if (edgeA.IsNull() || edgeB.IsNull())
        {
            outError = QStringLiteral("桥接曲面需要分别拾取起始边 A 与目标边 B。");
            return TopoDS_Shape();
        }

        try
        {
            double fA = 0.0, lA = 1.0, fB = 0.0, lB = 1.0;
            const Handle(Geom_Curve) cA = BRep_Tool::Curve(edgeA, fA, lA);
            const Handle(Geom_Curve) cB = BRep_Tool::Curve(edgeB, fB, lB);
            if (cA.IsNull() || cB.IsNull())
            {
                outError = QStringLiteral("所选桥接边界不含有效的三维参数曲线。");
                return TopoDS_Shape();
            }

            const gp_Pnt a0 = cA->Value(fA);
            const gp_Pnt a1 = cA->Value(lA);
            gp_Pnt b0 = cB->Value(fB);
            gp_Pnt b1 = cB->Value(lB);

            // 自动消除交叉扭结，并允许用户通过 reverseEdgeB 手动翻转配对方向
            const double directCost = a0.Distance(b0) + a1.Distance(b1);
            const double crossCost  = a0.Distance(b1) + a1.Distance(b0);
            bool flipB = (crossCost + 1.0e-4 < directCost);
            if (spec.reverseEdgeB)
                flipB = !flipB;
            if (flipB)
                std::swap(b0, b1);

            const double span0 = std::max(0.5, a0.Distance(b0));
            const double span1 = std::max(0.5, a1.Distance(b1));
            const double mag = std::clamp(spec.tangentMagnitude, 0.15, 4.0) * 0.36;

            gp_Vec tA(a0, b0), tB(b0, a0);
            tA.Normalize();
            tB.Normalize();

            if (spec.tangentG1)
            {
                TopoDS_Face faceA, faceB;
                if (!spec.faceWorldA.IsNull() && spec.faceWorldA.ShapeType() == TopAbs_FACE)
                    faceA = TopoDS::Face(spec.faceWorldA);
                if (!spec.faceWorldB.IsNull() && spec.faceWorldB.ShapeType() == TopAbs_FACE)
                    faceB = TopoDS::Face(spec.faceWorldB);

                gp_Vec crossA, crossB;
                if (computeOutwardSurfaceCrossTangent(edgeA, faceA, crossA))
                    tA = crossA;
                if (computeOutwardSurfaceCrossTangent(edgeB, faceB, crossB))
                    tB = crossB;
            }

            // 构造两侧三次 Hermite-Bezier 引导边轨 + Coons 双三次 NURBS 曲面
            TColgp_Array1OfPnt poles0(1, 4), poles1(1, 4);
            poles0(1) = a0;
            poles0(2) = a0.Translated(tA * (span0 * mag));
            poles0(3) = b0.Translated(tB * (span0 * mag));
            poles0(4) = b0;

            poles1(1) = a1;
            poles1(2) = a1.Translated(tA * (span1 * mag));
            poles1(3) = b1.Translated(tB * (span1 * mag));
            poles1(4) = b1;

            const Handle(Geom_BSplineCurve) bsRail0 = GeomConvert::CurveToBSplineCurve(new Geom_BezierCurve(poles0));
            const Handle(Geom_BSplineCurve) bsRail1 = GeomConvert::CurveToBSplineCurve(new Geom_BezierCurve(poles1));
            Handle(Geom_BSplineCurve) bsA = GeomConvert::CurveToBSplineCurve(
                new Geom_TrimmedCurve(cA, fA, lA));
            Handle(Geom_BSplineCurve) bsB = GeomConvert::CurveToBSplineCurve(
                new Geom_TrimmedCurve(cB, fB, lB));
            if (flipB && !bsB.IsNull())
                bsB->Reverse();

            GeomFill_BSplineCurves coons(
                bsA, bsRail1, bsB, bsRail0,
                spec.tangentG1 ? GeomFill_CoonsStyle : GeomFill_StretchStyle);
            if (!coons.Surface().IsNull())
            {
                BRepBuilderAPI_MakeFace mf(coons.Surface(), 1.0e-3);
                if (mf.IsDone() && !mf.Shape().IsNull())
                    return mf.Shape();
            }
        }
        catch (...) {}

        // 兜底：直纹/平滑双边放样
        try
        {
            BRepBuilderAPI_MakeWire wA(edgeA);
            BRepBuilderAPI_MakeWire wB(spec.reverseEdgeB ? TopoDS::Edge(edgeB.Reversed()) : edgeB);
            BRepOffsetAPI_ThruSections loft(Standard_False, !spec.tangentG1, 1.0e-3);
            loft.AddWire(wA.Wire());
            loft.AddWire(wB.Wire());
            loft.Build();
            if (loft.IsDone() && !loft.Shape().IsNull())
                return loft.Shape();
        }
        catch (...) {}

        outError = QStringLiteral("桥接过渡曲面生成失败，请检查所选两条边界的空间相对位姿。");
        return TopoDS_Shape();
    }

    uint32_t MxAssemblyDocument::applyBridgeSurfaceFeature(const BridgeSurfaceSpec& spec,
                                                           QString& outError,
                                                           uint32_t* outAffectedNodeId)
    {
        const TopoDS_Shape bridgeWorld = buildBridgeSurfaceWorldShape(spec, outError);
        if (bridgeWorld.IsNull())
            return 0;

        QMatrix4x4 ident;
        ident.setToIdentity();
        const uint32_t newNode = addCustomShapePart(
            m_rootNodeId, spec.featureName, bridgeWorld, ident, QColor(92, 196, 186), 10);
        if (outAffectedNodeId)
            *outAffectedNodeId = newNode;
        const AssemblyNode* nn = node(newNode);
        return nn ? nn->protoId : 0;
    }

    // =========================================================================
    // 4. 延伸片体 (ExtendSheet: 基于 GeomLib::ExtendSurfByLength 的 G1/C1 自然曲率延伸)
    // =========================================================================
    namespace
    {
        TopoDS_Shape buildExtendedLocalSheet(const PartPrototype& proto,
                                             const std::vector<uint32_t>& targetFaces,
                                             double extLenMm,
                                             QString& outError)
        {
            if (extLenMm <= 0.05)
            {
                outError = QStringLiteral("延伸长度必须大于 0.05 mm。");
                return TopoDS_Shape();
            }

            std::vector<int> faceIndices;
            if (!targetFaces.empty())
            {
                for (uint32_t idx : targetFaces)
                    if (idx >= 1 && static_cast<int>(idx) <= proto.faceMap.Extent())
                        faceIndices.push_back(static_cast<int>(idx));
            }
            else
            {
                for (int fi = 1; fi <= proto.faceMap.Extent(); ++fi)
                    faceIndices.push_back(fi);
            }
            if (faceIndices.empty())
            {
                outError = QStringLiteral("未找到可延伸的目标曲面片体。");
                return TopoDS_Shape();
            }

            BRepBuilderAPI_Sewing sewer(1.0e-2);
            int extendedCount = 0;

            for (int fi = 1; fi <= proto.faceMap.Extent(); ++fi)
            {
                const TopoDS_Face origFace = TopoDS::Face(proto.faceMap(fi));
                const bool shouldExtend = std::find(faceIndices.begin(), faceIndices.end(), fi) != faceIndices.end();
                if (!shouldExtend)
                {
                    sewer.Add(origFace);
                    continue;
                }

                try
                {
                    double u1 = 0, u2 = 0, v1 = 0, v2 = 0;
                    BRepTools::UVBounds(origFace, u1, u2, v1, v2);
                    const Handle(Geom_Surface) baseSurf = BRep_Tool::Surface(origFace);
                    if (baseSurf.IsNull() || !std::isfinite(u1) || !std::isfinite(u2)
                        || !std::isfinite(v1) || !std::isfinite(v2))
                    {
                        sewer.Add(origFace);
                        continue;
                    }

                    const Handle(Geom_RectangularTrimmedSurface) trimSurf =
                        new Geom_RectangularTrimmedSurface(baseSurf, u1, u2, v1, v2);
                    Handle(Geom_BoundedSurface) bSurf = GeomConvert::SurfaceToBSplineSurface(trimSurf);
                    if (bSurf.IsNull())
                    {
                        sewer.Add(origFace);
                        continue;
                    }

                    if (!bSurf->IsUPeriodic())
                    {
                        GeomLib::ExtendSurfByLength(bSurf, extLenMm, 1, Standard_True, Standard_False);
                        GeomLib::ExtendSurfByLength(bSurf, extLenMm, 1, Standard_True, Standard_True);
                    }
                    if (!bSurf->IsVPeriodic())
                    {
                        GeomLib::ExtendSurfByLength(bSurf, extLenMm, 1, Standard_False, Standard_False);
                        GeomLib::ExtendSurfByLength(bSurf, extLenMm, 1, Standard_False, Standard_True);
                    }

                    BRepBuilderAPI_MakeFace mf(bSurf, 1.0e-3);
                    if (mf.IsDone() && !mf.Shape().IsNull())
                    {
                        TopoDS_Face extFace = mf.Face();
                        if (origFace.Orientation() == TopAbs_REVERSED)
                            extFace.Reverse();
                        sewer.Add(extFace);
                        ++extendedCount;
                    }
                    else
                    {
                        sewer.Add(origFace);
                    }
                }
                catch (...)
                {
                    sewer.Add(origFace);
                }
            }

            if (extendedCount == 0)
            {
                outError = QStringLiteral("所选曲面为封闭周期面或边界受拓扑锁定，无法向外延伸。");
                return TopoDS_Shape();
            }

            sewer.Perform();
            return sewer.SewedShape();
        }
    } // namespace

    TopoDS_Shape MxAssemblyDocument::buildExtendSheetPreviewWorldShape(const ExtendSheetSpec& spec,
                                                                       QString& outError) const
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
            return TopoDS_Shape();

        const TopoDS_Shape localRes = buildExtendedLocalSheet(*p, spec.faceOrEdgeSubIndices, spec.extensionLengthMm, outError);
        if (localRes.IsNull())
            return TopoDS_Shape();
        return BRepBuilderAPI_Transform(localRes, toTrsfSurf(n->worldTransform), true).Shape();
    }

    uint32_t MxAssemblyDocument::applyExtendSheetFeature(const ExtendSheetSpec& spec, QString& outError)
    {
        AssemblyNode* n = mutableNode(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p || p->shape.IsNull())
        {
            outError = QStringLiteral("请先拾取待延伸的目标曲面片体。");
            return 0;
        }

        const TopoDS_Shape localRes = buildExtendedLocalSheet(*p, spec.faceOrEdgeSubIndices, spec.extensionLengthMm, outError);
        if (localRes.IsNull())
            return 0;

        const uint32_t newProto = addPrototypeFromShape(
            p->name + QStringLiteral("_ExtSheet"), localRes, p->defaultColor);
        if (newProto != 0)
            setNodePrototypeId(spec.targetNodeId, newProto);
        return newProto;
    }

    // =========================================================================
    // 5. 修剪体与片体 (TrimBodyOrSheet: 基准面或曲面刀具裁剪实体/开放片体，一键翻转保留侧)
    // =========================================================================
    namespace
    {
        TopoDS_Shape computeTrimmedLocalShape(const MxAssemblyDocument& doc,
                                              const TrimBodySpec& spec,
                                              QString& outError)
        {
            const AssemblyNode* targetNode = doc.node(spec.targetNodeId);
            const PartPrototype* targetProto = (targetNode && !targetNode->isSubAssembly)
                ? doc.prototype(targetNode->protoId) : nullptr;
            if (!targetNode || !targetProto || targetProto->shape.IsNull())
            {
                outError = QStringLiteral("请先拾取待修剪的目标实体或片体部件。");
                return TopoDS_Shape();
            }

            bool invOk = false;
            const QMatrix4x4 invTargetW = targetNode->worldTransform.inverted(&invOk);
            if (!invOk)
            {
                outError = QStringLiteral("目标部件变换矩阵不可逆。");
                return TopoDS_Shape();
            }

            TopoDS_Shape cutterLocal;
            QVector3D refOriginW = spec.planeOriginWorld;
            QVector3D refNormalW = spec.planeNormalWorld.lengthSquared() > 1e-8f
                ? spec.planeNormalWorld.normalized() : QVector3D(0, 0, 1);

            if (spec.cutterSheetNodeId != 0 && spec.cutterSheetNodeId != spec.targetNodeId)
            {
                const AssemblyNode* cutNode = doc.node(spec.cutterSheetNodeId);
                const PartPrototype* cutProto = (cutNode && !cutNode->isSubAssembly)
                    ? doc.prototype(cutNode->protoId) : nullptr;
                if (!cutNode || !cutProto || cutProto->shape.IsNull())
                {
                    outError = QStringLiteral("所选修剪刀具片体无效。");
                    return TopoDS_Shape();
                }
                const QMatrix4x4 cutToTarget = invTargetW * cutNode->worldTransform;
                cutterLocal = BRepBuilderAPI_Transform(cutProto->shape, toTrsfSurf(cutToTarget), true).Shape();

                if (!cutProto->faceMeta.empty() && cutProto->faceMeta.size() > 1)
                {
                    refOriginW = cutNode->worldTransform.map(cutProto->faceMeta[1].origin);
                    QVector3D wn = cutNode->worldTransform.mapVector(cutProto->faceMeta[1].axis);
                    if (wn.lengthSquared() > 1e-8f)
                        refNormalW = wn.normalized();
                }
            }
            else
            {
                const float span = std::max(500.0f, targetProto->localBounds.diagonal() * 3.0f);
                const gp_Pln worldPln(
                    gp_Pnt(refOriginW.x(), refOriginW.y(), refOriginW.z()),
                    gp_Dir(refNormalW.x(), refNormalW.y(), refNormalW.z()));
                const TopoDS_Face worldCutFace = BRepBuilderAPI_MakeFace(worldPln, -span, span, -span, span).Face();
                cutterLocal = BRepBuilderAPI_Transform(worldCutFace, toTrsfSurf(invTargetW), true).Shape();
            }

            try
            {
                BRepAlgoAPI_Splitter splitter;
                TopTools_ListOfShape args, tools;
                args.Append(targetProto->shape);
                tools.Append(cutterLocal);
                splitter.SetArguments(args);
                splitter.SetTools(tools);
                splitter.SetFuzzyValue(1.0e-4);
                splitter.SetRunParallel(Standard_True);
                splitter.Build();
                if (!splitter.IsDone() || splitter.Shape().IsNull())
                {
                    outError = QStringLiteral("修剪面与目标体求交失败。");
                    return TopoDS_Shape();
                }

                const TopoDS_Shape splitRes = splitter.Shape();
                bool hasSolids = false;
                for (TopExp_Explorer expS(splitRes, TopAbs_SOLID); expS.More(); expS.Next())
                {
                    hasSolids = true;
                    break;
                }

                std::vector<TopoDS_Shape> pieces;
                if (hasSolids)
                {
                    for (TopExp_Explorer expS(splitRes, TopAbs_SOLID); expS.More(); expS.Next())
                        pieces.push_back(expS.Current());
                }
                else
                {
                    for (TopExp_Explorer expF(splitRes, TopAbs_FACE); expF.More(); expF.Next())
                        pieces.push_back(expF.Current());
                }

                if (pieces.size() <= 1)
                {
                    outError = QStringLiteral("修剪平面/刀具未穿过目标部件，未产生可裁剪分块。");
                    return TopoDS_Shape();
                }

                BRep_Builder builder;
                TopoDS_Compound keptComp;
                builder.MakeCompound(keptComp);
                int keptCount = 0;

                for (const auto& piece : pieces)
                {
                    GProp_GProps props;
                    if (hasSolids)
                        BRepGProp::VolumeProperties(piece, props);
                    else
                        BRepGProp::SurfaceProperties(piece, props);
                    const gp_Pnt lc = props.CentreOfMass();
                    const QVector3D wc = targetNode->worldTransform.map(
                        QVector3D(float(lc.X()), float(lc.Y()), float(lc.Z())));
                    const float side = QVector3D::dotProduct(wc - refOriginW, refNormalW);
                    const bool keep = spec.reverseKeepSide ? (side <= 0.0f) : (side >= 0.0f);
                    if (keep)
                    {
                        builder.Add(keptComp, piece);
                        ++keptCount;
                    }
                }

                if (keptCount == 0)
                {
                    outError = QStringLiteral("当前保留侧为空，请尝试切换翻转保留侧。");
                    return TopoDS_Shape();
                }
                if (!hasSolids)
                {
                    BRepBuilderAPI_Sewing sewer(1.0e-3);
                    for (TopExp_Explorer expF(keptComp, TopAbs_FACE); expF.More(); expF.Next())
                        sewer.Add(expF.Current());
                    sewer.Perform();
                    if (!sewer.SewedShape().IsNull())
                        return sewer.SewedShape();
                }
                return keptComp;
            }
            catch (...)
            {
                outError = QStringLiteral("修剪体布尔分割异常。");
                return TopoDS_Shape();
            }
        }
    } // namespace

    TopoDS_Shape MxAssemblyDocument::buildTrimBodyPreviewWorldShape(const TrimBodySpec& spec,
                                                                    QString& outError) const
    {
        const AssemblyNode* n = node(spec.targetNodeId);
        if (!n || n->isSubAssembly)
            return TopoDS_Shape();
        const TopoDS_Shape localTrim = computeTrimmedLocalShape(*this, spec, outError);
        if (localTrim.IsNull())
            return TopoDS_Shape();
        return BRepBuilderAPI_Transform(localTrim, toTrsfSurf(n->worldTransform), true).Shape();
    }

    uint32_t MxAssemblyDocument::applyTrimBodyOrSheetFeature(const TrimBodySpec& spec, QString& outError)
    {
        AssemblyNode* n = mutableNode(spec.targetNodeId);
        const PartPrototype* p = (n && !n->isSubAssembly) ? prototype(n->protoId) : nullptr;
        if (!n || !p)
        {
            outError = QStringLiteral("请先拾取有效的待修剪部件。");
            return 0;
        }
        const TopoDS_Shape localTrim = computeTrimmedLocalShape(*this, spec, outError);
        if (localTrim.IsNull())
            return 0;

        const uint32_t newProto = addPrototypeFromShape(
            p->name + QStringLiteral("_Trimmed"), localTrim, p->defaultColor);
        if (newProto != 0)
            setNodePrototypeId(spec.targetNodeId, newProto);
        return newProto;
    }
} // namespace MxGeo
