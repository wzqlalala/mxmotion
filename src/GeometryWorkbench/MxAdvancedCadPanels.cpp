#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxFeatureModelingPanel.h"

#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"
#include "GeometryWorkbench/MxAssemblyScope.h"
#include "GeometryWorkbench/MxAdvancedMateInputs.h"
#include <QDoubleSpinBox>

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <QSignalBlocker>
#include <QPushButton>
#include <QPointer>

#include <algorithm>
#include <cmath>
#include <unordered_map>

using namespace MxFunctions;

namespace MxUi
{
    namespace
    {
        uint32_t packPreviewRgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
        {
            return (static_cast<uint32_t>(a) << 24)
                 | (static_cast<uint32_t>(b) << 16)
                 | (static_cast<uint32_t>(g) << 8)
                 | static_cast<uint32_t>(r);
        }

        void pushPreviewSeg(std::vector<MxGeo::RenderEdgeVertex>& out,
                            const QVector3D& a,
                            const QVector3D& b,
                            uint32_t col)
        {
            const float len = (b - a).length();
            out.push_back({a.x(), a.y(), a.z(), col, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), col, len, 0.0f});
        }

        QString mateOccurrence(const MxGeo::MxAssemblyDocument& doc,uint32_t id)
        {
            const auto* n=doc.node(id);
            return n?n->name:QString("未指定");
        }

        MxGeo::AnalyticFeatureMeta mateFeature(const MxGeo::MxAssemblyDocument& doc,const MxGeo::SmartPickHit& hit)
        {
            const auto* n=doc.node(hit.instanceNodeId);
            const auto* p=n && n->protoId==hit.protoId?doc.prototype(hit.protoId):nullptr;
            if(!p || !hit.subShapeIndex)return {};
            if(hit.topoKind==MxGeo::TopoKind::Face && hit.subShapeIndex<p->faceMeta.size())
                return p->faceMeta[hit.subShapeIndex];
            if(hit.topoKind==MxGeo::TopoKind::Edge && hit.subShapeIndex<p->edgeMeta.size())
                return p->edgeMeta[hit.subShapeIndex];
            return {};
        }

        bool validMateSupport(const MxGeo::MxAssemblyDocument& doc,const MxGeo::SmartPickHit& hit,MxGeo::AssemblyMateKind kind)
        {
            using Kind=MxGeo::AssemblyMateKind;
            using Tag=MxGeo::AnalyticFeatureMeta::FeatureKind;
            const auto* n=doc.node(hit.instanceNodeId);
            if(!n || n->protoId!=hit.protoId || n->isSubAssembly)return false;
            if(kind==Kind::FixComponent)return true;
            const auto f=mateFeature(doc,hit);
            if(kind==Kind::PointCoincidence) {
                if(hit.topoKind==MxGeo::TopoKind::Vertex) {
                    const auto* p=doc.prototype(hit.protoId);
                    return p && hit.subShapeIndex && hit.subShapeIndex<p->topoVertexPoints.size();
                }
                return f.kind==Tag::Sphere || f.kind==Tag::CircleEdge;
            }
            const bool axis=f.hasInferredAxis() || f.kind==Tag::LineEdge;
            if(kind==Kind::Concentric)return axis;
            if(kind==Kind::TouchAlign || kind==Kind::DistanceOffset)return f.kind==Tag::Plane;
            return axis || f.kind==Tag::Plane;
        }

        // 位姿预览与手柄公用实际装配坐标，旋转视口后仍可直接点箭头翻向。
        void mateHandle(MxMainWindow* window,const MxGeo::AssemblyMateConstraint& mate,QCheckBox* flip,QLineEdit* editor)
        {
            using Kind=MxGeo::AssemblyMateKind;
            auto& fp=window->sceneSelection().featurePreview;
            fp.clear();
            auto* n=window->assemblyDocument().node(mate.movingNodeId);
            if(!n || mate.kind==Kind::FixComponent || mate.kind==Kind::PointCoincidence ||
                    mate.kind==Kind::Perpendicular)return;
            fp.arrowOrigin=n->worldTransform.map(mate.movingLocalPoint);
            fp.arrowDirection=n->worldTransform.mapVector(mate.movingLocalAxis).normalized();
            fp.active=fp.showDirectionArrow=true;
            fp.arrowLengthMm=0;
            fp.handleLabel="翻向";
            fp.onArrowClicked=[button=QPointer<QCheckBox>(flip)]{if(button)button->click();};
            if(mate.kind==Kind::Angle || mate.kind==Kind::DistanceOffset || mate.axialOffsetEnabled) {
                fp.handleLabel=QString::number(mate.offsetOrAngle,'g',9)+(mate.kind==Kind::Angle?"°":" mm");
                fp.onDimensionEntered=[line=QPointer<QLineEdit>(editor)](const QString& value) {
                    if(!line)return;
                    line->setText(value);
                    QMetaObject::invokeMethod(line,"editingFinished",Qt::DirectConnection);
                };
            }
        }

        QString mateMovement(const QVector3D& delta)
        {
            const auto number=[](float value) {
                return QString::number(std::abs(value)<1.e-5?0.f:value,'g',6);
            };
            return QString("移动量  X %1   Y %2   Z %3 mm").arg(number(delta.x()),number(delta.y()),number(delta.z()));
        }

        void mateStatus(QLabel* label,const QString& text,bool issue=false)
        {
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            label->setText(text);
            label->setToolTip(text);
            label->setStyleSheet("color:"+(issue?UiPalette::errorHex():UiPalette::textHex()));
            const auto w=std::max(160,label->width());
            label->setFixedHeight(std::max(44,label->fontMetrics().boundingRect(
                {0,0,w-4,3000},Qt::TextWordWrap,text).height()+10));
            for(auto* parent=label->parentWidget();parent;parent=parent->parentWidget())
                if(auto* section=dynamic_cast<MechMainWindow::FoldSection*>(parent)) {section->refreshLayout();break;}
        }

        // Keep the unrounded text while editing. The degree and length parsers reject mixed dimensions.
        void watchMateValue(QLineEdit* edit,QWidget* panel,const std::function<void()>& refresh)
        {
            auto* timer=new QTimer(panel);timer->setSingleShot(true);timer->setInterval(140);
            QObject::connect(timer,&QTimer::timeout,panel,refresh);
            QObject::connect(edit,&QLineEdit::textEdited,panel,[timer]{timer->start();});
            QObject::connect(edit,&QLineEdit::editingFinished,panel,[timer,refresh]{timer->stop();refresh();});
        }

        struct AdvSeeThroughGuard
        {
            MxMainWindow* mw = nullptr;
            std::unordered_map<uint32_t, int> saved;

            explicit AdvSeeThroughGuard(MxMainWindow* w) : mw(w) {}
            ~AdvSeeThroughGuard() { restoreAll(); }

            void restoreAll()
            {
                if (!mw || saved.empty())
                    return;
                auto& d = mw->assemblyDocument();
                for (const auto& kv : saved)
                    if (auto* n = d.mutableNode(kv.first))
                        n->transparencyPercent = kv.second;
                saved.clear();
                d.bumpRevision();
            }

            void setSeeThrough(uint32_t nid, int minPct = 74)
            {
                if (!mw || nid == 0)
                    return;
                restoreAll();
                auto& d = mw->assemblyDocument();
                if (auto* n = d.mutableNode(nid))
                {
                    saved[nid] = n->transparencyPercent;
                    n->transparencyPercent = std::max(n->transparencyPercent, minPct);
                    d.bumpRevision();
                }
            }
        };

        QComboBox* makeAdvBoolCombo(MxGeo::FeatureBoolMode defMode, QWidget* parent)
        {
            auto* cmb = new QComboBox(parent);
            cmb->addItem(QStringLiteral("新建独立部件"), int(MxGeo::FeatureBoolMode::CreateNew));
            cmb->addItem(QStringLiteral("布尔求和"),     int(MxGeo::FeatureBoolMode::Unite));
            cmb->addItem(QStringLiteral("布尔求差"),     int(MxGeo::FeatureBoolMode::Subtract));
            cmb->addItem(QStringLiteral("布尔求交"),     int(MxGeo::FeatureBoolMode::Intersect));
            const int idx = cmb->findData(int(defMode));
            if (idx >= 0)
                cmb->setCurrentIndex(idx);
            return cmb;
        }

        int populateAnySketchCombo(QComboBox* cmb, MxMainWindow* mw, int filterMode /*0=2D only, 1=3D only, 2=Any*/)
        {
            if (!cmb || !mw)
                return 0;
            cmb->clear();
            int count = 0;
            int selIdx = -1;
            const auto* activeSk = mw->activeSketch();
            const auto& all = mw->sketches();
            for (std::size_t i = 0; i < all.size(); ++i)
            {
                const auto* sk = all[i].get();
                if (!sk)
                    continue;
                if (filterMode == 0 && sk->is3DSketch())
                    continue;
                if (filterMode == 1 && !sk->is3DSketch())
                    continue;
                const QString tag = sk->is3DSketch() ? QStringLiteral(" · 三维") : QStringLiteral(" · 二维");
                const QString act = (sk == activeSk) ? QStringLiteral(" · 当前") : QString();
                cmb->addItem(sk->name() + tag + act, static_cast<int>(i));
                if (sk == activeSk)
                    selIdx = count;
                ++count;
            }
            if (count > 0)
                cmb->setCurrentIndex(selIdx >= 0 ? selIdx : (count - 1));
            else
                cmb->addItem(QStringLiteral("暂无可用草图"), -1);
            return count;
        }

        MxSketch::MxSketchDocument* sketchFromCombo(MxMainWindow* mw, QComboBox* cmb, int* outIdx = nullptr)
        {
            if (!mw || !cmb)
                return nullptr;
            const int idx = cmb->currentData().toInt();
            if (outIdx)
                *outIdx = idx;
            const auto& all = mw->sketches();
            if (idx >= 0 && static_cast<std::size_t>(idx) < all.size())
                return all[static_cast<std::size_t>(idx)].get();
            return nullptr;
        }

        std::vector<MxGeo::SmartPickHit> filterInitialHits(MxMainWindow* mw, MxRender::PickFilterMode mode)
        {
            std::vector<MxGeo::SmartPickHit> out;
            if (!mw)
                return out;
            for (const auto& h : mw->sceneSelection().selectedHits)
            {
                if (!h.isValid())
                    continue;
                if (mode == MxRender::PickFilterMode::FaceOnly && h.topoKind != MxGeo::TopoKind::Face)
                    continue;
                if (mode == MxRender::PickFilterMode::EdgeOnly && h.topoKind != MxGeo::TopoKind::Edge)
                    continue;
                out.push_back(h);
            }
            if (out.empty() && mode == MxRender::PickFilterMode::PartOnly)
            {
                const uint32_t nid = mw->workspaceSession().selectedTreeNodeId();
                const auto* n = mw->assemblyDocument().node(nid);
                if (n && !n->isSubAssembly)
                {
                    MxGeo::SmartPickHit ph;
                    ph.instanceNodeId = n->nodeId;
                    ph.protoId = n->protoId;
                    ph.topoKind = MxGeo::TopoKind::Part;
                    ph.subShapeIndex = 1;
                    out.push_back(ph);
                }
            }
            return out;
        }

        MxGeo::MxAssemblyDocument::SketchProfileResolver makeSessionSketchResolver(MxMainWindow* mw)
        {
            return [mw](int skIdx) -> TopoDS_Shape {
                if (!mw || skIdx < 0 || static_cast<std::size_t>(skIdx) >= mw->sketches().size())
                    return TopoDS_Shape();
                auto* s = mw->sketches()[static_cast<std::size_t>(skIdx)].get();
                if (!s)
                    return TopoDS_Shape();
                QString dummy;
                TopoDS_Shape face = s->buildPlanarProfileFace(dummy);
                if (!face.IsNull())
                    return face;
                return s->buildCurveWireWorld(dummy);
            };
        }

        void pushProtoUndo(MxMainWindow* mw, uint32_t nid, uint32_t oldP, uint32_t newP, const QString& title)
        {
            if (!mw || nid == 0 || oldP == 0 || newP == 0 || oldP == newP)
                return;
            mw->undoStack().push(
                title,
                [mw, nid, newP] {
                    mw->assemblyDocument().setNodePrototypeId(nid, newP);
                    mw->refreshAssemblyTree();
                    mw->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mw, nid, oldP] {
                    mw->assemblyDocument().setNodePrototypeId(nid, oldP);
                    mw->refreshAssemblyTree();
                    mw->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        }

        void pushNewPartUndo(MxMainWindow* mw, uint32_t newNodeId, const QString& title)
        {
            if (!mw || newNodeId == 0)
                return;
            mw->undoStack().push(
                title,
                [mw, newNodeId] {
                    if (auto* n = mw->assemblyDocument().mutableNode(newNodeId)) n->visible = true;
                    mw->assemblyDocument().bumpRevision();
                    mw->refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mw, newNodeId] {
                    if (auto* n = mw->assemblyDocument().mutableNode(newNodeId)) n->visible = false;
                    mw->assemblyDocument().bumpRevision();
                    mw->refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        }
    } // namespace

    static MxActionPanelFrame* openCadPanel(MxMainWindow*,ModelingCommandKind,const MxGeo::AssemblyMateConstraint&);
    MxActionPanelFrame* openAdvancedCadModelingPanel(MxMainWindow* mainWin,ModelingCommandKind kind)
    {
        return openCadPanel(mainWin,kind,{});
    }
    static MxActionPanelFrame* openCadPanel(MxMainWindow* mainWin,ModelingCommandKind kind,
                                           const MxGeo::AssemblyMateConstraint& edit)
    {
        if (!mainWin)
            return nullptr;
        mainWin->unEditInfoWindow();

        auto& doc = mainWin->assemblyDocument();
        auto& sel = mainWin->sceneSelection();
        auto seeGuard = std::make_shared<AdvSeeThroughGuard>(mainWin);

        auto clearPreviewAndPick = [mainWin, seeGuard] {
            seeGuard->restoreAll();
            mainWin->sceneSelection().featurePreview.clear();
            MxPickTargetHub::instance().clearActiveReceiver();
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        auto finishRefresh = [mainWin, seeGuard](const QString& logMsg) {
            seeGuard->restoreAll();
            mainWin->sceneSelection().featurePreview.clear();
            mainWin->refreshAssemblyTree();
            mainWin->refreshPropertyAndSemanticPanels();
            if (!logMsg.isEmpty())
                mainWin->appendLog(logMsg);
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        // =====================================================================
        // 1. 独立基准平面 (DatumPlane: 5 种构造方式 + 实时三维边框预览)
        // =====================================================================
        if (kind == ModelingCommandKind::DatumPlane)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("基准平面"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("基准面类型与参考"), panel);
            auto* methodCombo = new QComboBox(sec);
            methodCombo->addItem(QStringLiteral("按距离偏置平面"),       int(MxGeo::DatumPlaneMethod::OffsetFromPlane));
            methodCombo->addItem(QStringLiteral("两平面二等分对称中面"), int(MxGeo::DatumPlaneMethod::BisectorTwoFaces));
            methodCombo->addItem(QStringLiteral("过直线边成指定角度"),   int(MxGeo::DatumPlaneMethod::AngleAroundEdge));
            methodCombo->addItem(QStringLiteral("空间三点定基准面"),     int(MxGeo::DatumPlaneMethod::ThreePoints));
            methodCombo->addItem(QStringLiteral("曲线法向截面基准"),     int(MxGeo::DatumPlaneMethod::NormalToCurve));

            auto* stdRefCombo = new QComboBox(sec);
            stdRefCombo->addItem(QStringLiteral("拾取模型表面"), -1);
            stdRefCombo->addItem(QStringLiteral("XY 主基准面 · Z=0"), 0);
            stdRefCombo->addItem(QStringLiteral("XZ 主基准面 · Y=0"), 1);
            stdRefCombo->addItem(QStringLiteral("YZ 主基准面 · X=0"), 2);

            auto* facePickA = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
            facePickA->bindSceneSelection(&sel);
            facePickA->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);
            auto* facePickB = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
            facePickB->bindSceneSelection(&sel);
            auto* edgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, false, false, false, sec);
            edgePick->bindSceneSelection(&sel);

            auto* pt1 = new MxPointPickerWidget(QStringLiteral("第一参考点 · mm"), QStringLiteral("拾取点 1"), sec);
            auto* pt2 = new MxPointPickerWidget(QStringLiteral("第二参考点 · mm"), QStringLiteral("拾取点 2"), sec);
            auto* pt3 = new MxPointPickerWidget(QStringLiteral("第三参考点 · mm"), QStringLiteral("拾取点 3"), sec);
            pt2->setCoordinate(QVector3D(50.0f, 0.0f, 0.0f));
            pt3->setCoordinate(QVector3D(0.0f, 50.0f, 25.0f));

            auto* offsetEdit = new mCalcLineEdit(QStringLiteral("25.0"), sec); offsetEdit->setUnit(QStringLiteral("mm"));
            auto* angleEdit  = new mCalcLineEdit(QStringLiteral("45.0"), sec); angleEdit->setUnit(QStringLiteral("°"));
            auto* sizeEdit   = new mCalcLineEdit(QStringLiteral("75.0"), sec); sizeEdit->setUnit(QStringLiteral("mm"));

            sec->addRow(QStringLiteral("构造方式:"), methodCombo);
            sec->addRow(QStringLiteral("参考基准:"), stdRefCombo);
            sec->addRow(QStringLiteral("第一平面:"), facePickA);
            sec->addRow(QStringLiteral("第二平面:"), facePickB);
            sec->addRow(QStringLiteral("参考边/曲线:"), edgePick);
            sec->addRow(pt1);
            sec->addRow(pt2);
            sec->addRow(pt3);
            sec->addRow(QStringLiteral("偏置距离:"), offsetEdit);
            sec->addRow(QStringLiteral("旋转角度:"), angleEdit);
            sec->addRow(QStringLiteral("显示半宽:"), sizeEdit);
            panel->addSection(sec);

            auto buildDraftDatum = [=](MxGeo::DatumObject& outD, QString& outErr) -> bool {
                const auto m = static_cast<MxGeo::DatumPlaneMethod>(methodCombo->currentData().toInt());
                QVector3D p1(0, 0, 0), n1(0, 0, 1), p2(0, 0, 0), n2(1, 0, 0);

                auto extractRefPlaneA = [&](QVector3D& outP, QVector3D& outN) -> bool {
                    const int stdCode = stdRefCombo->currentData().toInt();
                    if (stdCode == 0) { outP = {0, 0, 0}; outN = {0, 0, 1}; return true; }
                    if (stdCode == 1) { outP = {0, 0, 0}; outN = {0, 1, 0}; return true; }
                    if (stdCode == 2) { outP = {0, 0, 0}; outN = {1, 0, 0}; return true; }
                    if (!facePickA->hits().empty())
                    {
                        const auto& h = facePickA->hits().front();
                        outP = h.hasAnalyticInference ? h.worldFeature.origin : h.worldHitPoint;
                        outN = (h.hasAnalyticInference && h.worldFeature.axis.lengthSquared() > 1e-6f)
                            ? h.worldFeature.axis : QVector3D(0, 0, 1);
                        return true;
                    }
                    return false;
                };

                if (m == MxGeo::DatumPlaneMethod::OffsetFromPlane)
                {
                    if (!extractRefPlaneA(p1, n1))
                    {
                        outErr = QStringLiteral("请拾取一个参考表面或选择 XY/XZ/YZ 主基准面。");
                        return false;
                    }
                }
                else if (m == MxGeo::DatumPlaneMethod::BisectorTwoFaces)
                {
                    if (facePickA->hits().empty() || facePickB->hits().empty())
                    {
                        outErr = QStringLiteral("请分别拾取第一参考平面与第二参考平面。");
                        return false;
                    }
                    const auto& hA = facePickA->hits().front();
                    const auto& hB = facePickB->hits().front();
                    p1 = hA.hasAnalyticInference ? hA.worldFeature.origin : hA.worldHitPoint;
                    n1 = hA.worldFeature.axis;
                    p2 = hB.hasAnalyticInference ? hB.worldFeature.origin : hB.worldHitPoint;
                    n2 = hB.worldFeature.axis;
                }
                else if (m == MxGeo::DatumPlaneMethod::AngleAroundEdge)
                {
                    if (!extractRefPlaneA(p1, n1) || edgePick->hits().empty())
                    {
                        outErr = QStringLiteral("请选择参考平面并拾取一条旋转直线边。");
                        return false;
                    }
                    const auto& he = edgePick->hits().front();
                    p2 = he.hasAnalyticInference ? he.worldFeature.origin : he.worldHitPoint;
                    n2 = (he.hasAnalyticInference && he.worldFeature.axis.lengthSquared() > 1e-6f)
                        ? he.worldFeature.axis : QVector3D(1, 0, 0);
                }
                else if (m == MxGeo::DatumPlaneMethod::ThreePoints)
                {
                    p1 = pt1->coordinate();
                    n1 = pt2->coordinate();
                    p2 = pt3->coordinate();
                }
                else if (m == MxGeo::DatumPlaneMethod::NormalToCurve)
                {
                    if (edgePick->hits().empty())
                    {
                        outErr = QStringLiteral("请拾取一条空间曲线或棱边。");
                        return false;
                    }
                    const auto& he = edgePick->hits().front();
                    p1 = he.worldHitPoint;
                    n1 = (he.hasAnalyticInference && he.worldFeature.axis.lengthSquared() > 1e-6f)
                        ? he.worldFeature.axis : QVector3D(1, 0, 0);
                }

                if (!MxGeo::MxAssemblyDocument::computeDatumPlane(
                        m, p1, n1, p2, n2, offsetEdit->value(), angleEdit->value(), outD, outErr))
                    return false;

                outD.halfWidthMm = static_cast<float>(std::clamp(sizeEdit->value(), 20.0, 600.0));
                outD.halfHeightMm = outD.halfWidthMm * 0.76f;
                return true;
            };

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                MxGeo::DatumObject d;
                QString err;
                if (buildDraftDatum(d, err))
                {
                    const QVector3D O = d.originWorld;
                    const QVector3D X = d.xAxis.normalized();
                    const QVector3D Y = d.yAxis.normalized();
                    const QVector3D N = d.normalOrAxis.normalized();
                    const float hw = d.halfWidthMm, hh = d.halfHeightMm;
                    const QVector3D c0 = O - X * hw - Y * hh;
                    const QVector3D c1 = O + X * hw - Y * hh;
                    const QVector3D c2 = O + X * hw + Y * hh;
                    const QVector3D c3 = O - X * hw + Y * hh;
                    const uint32_t fCol = packPreviewRgba(56, 189, 248, 95);
                    const uint32_t eCol = packPreviewRgba(14, 165, 233, 255);
                    fp.solidTris.push_back({c0.x(), c0.y(), c0.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    fp.solidTris.push_back({c1.x(), c1.y(), c1.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    fp.solidTris.push_back({c2.x(), c2.y(), c2.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    fp.solidTris.push_back({c0.x(), c0.y(), c0.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    fp.solidTris.push_back({c2.x(), c2.y(), c2.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    fp.solidTris.push_back({c3.x(), c3.y(), c3.z(), N.x(), N.y(), N.z(), fCol, 0, 0});
                    pushPreviewSeg(fp.edgeLines, c0, c1, eCol);
                    pushPreviewSeg(fp.edgeLines, c1, c2, eCol);
                    pushPreviewSeg(fp.edgeLines, c2, c3, eCol);
                    pushPreviewSeg(fp.edgeLines, c3, c0, eCol);
                    fp.active = true;
                    fp.booleanPreviewStyle = 0;
                    fp.showDirectionArrow = true;
                    fp.arrowOrigin = O;
                    fp.arrowDirection = N;
                    fp.arrowLengthMm = std::max(24.0f, hw * 0.35f);
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncRows = [=] {
                const auto m = static_cast<MxGeo::DatumPlaneMethod>(methodCombo->currentData().toInt());
                const bool useStd = (m == MxGeo::DatumPlaneMethod::OffsetFromPlane || m == MxGeo::DatumPlaneMethod::AngleAroundEdge);
                const bool pickFaceA = (m == MxGeo::DatumPlaneMethod::BisectorTwoFaces)
                    || (useStd && stdRefCombo->currentData().toInt() == -1);
                sec->setRowVisible(stdRefCombo, useStd);
                sec->setRowVisible(facePickA, pickFaceA);
                sec->setRowVisible(facePickB, m == MxGeo::DatumPlaneMethod::BisectorTwoFaces);
                sec->setRowVisible(edgePick, m == MxGeo::DatumPlaneMethod::AngleAroundEdge || m == MxGeo::DatumPlaneMethod::NormalToCurve);
                sec->setRowVisible(pt1, m == MxGeo::DatumPlaneMethod::ThreePoints);
                sec->setRowVisible(pt2, m == MxGeo::DatumPlaneMethod::ThreePoints);
                sec->setRowVisible(pt3, m == MxGeo::DatumPlaneMethod::ThreePoints);
                sec->setRowVisible(angleEdit, m == MxGeo::DatumPlaneMethod::AngleAroundEdge);
                if (m == MxGeo::DatumPlaneMethod::ThreePoints)
                    pt1->activatePick();
                else if (m == MxGeo::DatumPlaneMethod::BisectorTwoFaces)
                    (facePickA->hits().empty() ? facePickA : facePickB)->activatePick();
                else if (m == MxGeo::DatumPlaneMethod::AngleAroundEdge)
                    (pickFaceA && facePickA->hits().empty() ? facePickA : edgePick)->activatePick();
                else if (m == MxGeo::DatumPlaneMethod::NormalToCurve)
                    edgePick->activatePick();
                else if (pickFaceA)
                    facePickA->activatePick();
                refreshPreview();
            };

            if (facePickA->hits().empty())
                stdRefCombo->setCurrentIndex(1); // 默认回退 XY 平面可直接预览偏置

            QObject::connect(methodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncRows(); });
            QObject::connect(stdRefCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncRows(); });
            QObject::connect(facePickA, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                const auto m = static_cast<MxGeo::DatumPlaneMethod>(methodCombo->currentData().toInt());
                if (m == MxGeo::DatumPlaneMethod::BisectorTwoFaces && !facePickA->hits().empty() && facePickB->hits().empty())
                    facePickB->activatePick();
                else if (m == MxGeo::DatumPlaneMethod::AngleAroundEdge && !facePickA->hits().empty() && edgePick->hits().empty())
                    edgePick->activatePick();
                refreshPreview();
            });
            QObject::connect(facePickB, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(edgePick,  &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(pt1, &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
            QObject::connect(pt2, &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
            QObject::connect(pt3, &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
            for (auto* ed : {offsetEdit, angleEdit, sizeEdit})
                QObject::connect(ed, &QLineEdit::editingFinished, panel, refreshPreview);

            syncRows();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::DatumObject d;
                QString err;
                if (!buildDraftDatum(d, err))
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("基准平面"), err);
                    return false;
                }
                const uint32_t did = mainWin->assemblyDocument().addDatumObject(d);
                const auto* added = mainWin->assemblyDocument().datum(did);
                const MxGeo::DatumObject snap = added ? *added : d;
                mainWin->undoStack().push(
                    QStringLiteral("创建基准平面: %1").arg(snap.name),
                    [mainWin, did] {
                        mainWin->assemblyDocument().setDatumVisible(did, true);
                        mainWin->refreshAssemblyTree();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    },
                    [mainWin, did] {
                        mainWin->assemblyDocument().setDatumVisible(did, false);
                        mainWin->refreshAssemblyTree();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    });
                finishRefresh(QStringLiteral("[基准构造] 已创建 %1").arg(snap.name));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 2. 独立基准轴与基准坐标系 (DatumAxis / DatumCsys)
        // =====================================================================
        if (kind == ModelingCommandKind::DatumAxis || kind == ModelingCommandKind::DatumCsys)
        {
            const bool isAxis = (kind == ModelingCommandKind::DatumAxis);
            auto* panel = new MxActionPanelFrame(isAxis ? QStringLiteral("基准轴") : QStringLiteral("基准坐标系"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(isAxis ? QStringLiteral("基准轴构造方式") : QStringLiteral("原点与三轴方位"), panel);
            QComboBox* axisMethodCombo = nullptr;
            MxTopoPickRowWidget* cylOrFaceA = nullptr;
            MxTopoPickRowWidget* faceB = nullptr;
            if (isAxis)
            {
                axisMethodCombo = new QComboBox(sec);
                axisMethodCombo->addItem(QStringLiteral("回转圆柱/圆孔中心轴"), int(MxGeo::DatumAxisMethod::InferredCylinderAxis));
                axisMethodCombo->addItem(QStringLiteral("空间两点连线定轴"),     int(MxGeo::DatumAxisMethod::TwoPoints));
                axisMethodCombo->addItem(QStringLiteral("两不平行平面交线定轴"), int(MxGeo::DatumAxisMethod::TwoPlanesIntersection));
                axisMethodCombo->addItem(QStringLiteral("指定基准点与方向定轴"), int(MxGeo::DatumAxisMethod::PointAndDirection));
                cylOrFaceA = new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll, false, false, false, sec);
                cylOrFaceA->bindSceneSelection(&sel);
                cylOrFaceA->setHits(sel.selectedHits, &doc, false);
                faceB = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
                faceB->bindSceneSelection(&sel);
                sec->addRow(QStringLiteral("构造方式:"), axisMethodCombo);
                sec->addRow(QStringLiteral("几何对象 1:"), cylOrFaceA);
                sec->addRow(QStringLiteral("参考平面 2:"), faceB);
            }

            auto* ptOrigin = new MxPointPickerWidget(QStringLiteral("基准点 / 起点 · mm"), QStringLiteral("模型拾取"), sec);
            auto* ptSecond = new MxPointPickerWidget(QStringLiteral("终点坐标 · mm"), QStringLiteral("拾取终点"), sec);
            ptSecond->setCoordinate(QVector3D(0.0f, 0.0f, 80.0f));
            auto* dirMain  = new MxDirectionPickerWidget(isAxis ? QStringLiteral("轴线方向") : QStringLiteral("Z 轴方向"), false, QString(), QString(), sec);
            dirMain->setDirection(QVector3D(0.0f, 0.0f, 1.0f), true);
            MxDirectionPickerWidget* dirX = nullptr;
            if (!isAxis)
            {
                dirX = new MxDirectionPickerWidget(QStringLiteral("X 轴参考方向"), false, QString(), QString(), sec);
                dirX->setDirection(QVector3D(1.0f, 0.0f, 0.0f), true);
            }

            sec->addRow(ptOrigin);
            sec->addRow(ptSecond);
            sec->addRow(dirMain);
            if (dirX)
                sec->addRow(dirX);
            panel->addSection(sec);

            if (isAxis)
            {
                auto syncAxisRows = [=] {
                    const auto m = static_cast<MxGeo::DatumAxisMethod>(axisMethodCombo->currentData().toInt());
                    sec->setRowVisible(cylOrFaceA, m == MxGeo::DatumAxisMethod::InferredCylinderAxis || m == MxGeo::DatumAxisMethod::TwoPlanesIntersection);
                    sec->setRowVisible(faceB, m == MxGeo::DatumAxisMethod::TwoPlanesIntersection);
                    sec->setRowVisible(ptOrigin, m == MxGeo::DatumAxisMethod::TwoPoints || m == MxGeo::DatumAxisMethod::PointAndDirection);
                    sec->setRowVisible(ptSecond, m == MxGeo::DatumAxisMethod::TwoPoints);
                    sec->setRowVisible(dirMain, m == MxGeo::DatumAxisMethod::PointAndDirection);
                    if (m == MxGeo::DatumAxisMethod::TwoPlanesIntersection)
                        (cylOrFaceA->hits().empty() ? cylOrFaceA : faceB)->activatePick();
                    else if (m == MxGeo::DatumAxisMethod::InferredCylinderAxis)
                        cylOrFaceA->activatePick();
                    else
                        ptOrigin->activatePick();
                };
                QObject::connect(axisMethodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncAxisRows(); });
                QObject::connect(cylOrFaceA, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                    const auto m = static_cast<MxGeo::DatumAxisMethod>(axisMethodCombo->currentData().toInt());
                    if (m == MxGeo::DatumAxisMethod::TwoPlanesIntersection && !cylOrFaceA->hits().empty() && faceB->hits().empty())
                        faceB->activatePick();
                });
                syncAxisRows();
            }
            else
            {
                sec->setRowVisible(ptSecond, false);
                ptOrigin->activatePick();
            }

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::DatumObject d;
                QString err;
                if (isAxis)
                {
                    const auto m = static_cast<MxGeo::DatumAxisMethod>(axisMethodCombo->currentData().toInt());
                    QVector3D p1 = ptOrigin->coordinate(), d1 = dirMain->direction(), p2(0, 0, 0), n2(0, 1, 0);
                    if (m == MxGeo::DatumAxisMethod::InferredCylinderAxis)
                    {
                        if (cylOrFaceA->hits().empty())
                        {
                            MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("基准轴"), QStringLiteral("请拾取一个圆柱面、圆锥面或圆弧边。"));
                            return false;
                        }
                        const auto& h = cylOrFaceA->hits().front();
                        p1 = h.hasAnalyticInference ? h.worldFeature.origin : h.worldHitPoint;
                        d1 = (h.hasAnalyticInference && h.worldFeature.axis.lengthSquared() > 1e-6f) ? h.worldFeature.axis : QVector3D(0, 0, 1);
                    }
                    else if (m == MxGeo::DatumAxisMethod::TwoPoints)
                    {
                        d1 = ptSecond->coordinate();
                    }
                    else if (m == MxGeo::DatumAxisMethod::TwoPlanesIntersection)
                    {
                        if (cylOrFaceA->hits().empty() || faceB->hits().empty())
                        {
                            MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("基准轴"), QStringLiteral("请分别拾取两个不平行的平面。"));
                            return false;
                        }
                        const auto& hA = cylOrFaceA->hits().front();
                        const auto& hB = faceB->hits().front();
                        p1 = hA.worldFeature.origin; d1 = hA.worldFeature.axis;
                        p2 = hB.worldFeature.origin; n2 = hB.worldFeature.axis;
                    }
                    if (!MxGeo::MxAssemblyDocument::computeDatumAxis(m, p1, d1, p2, n2, d, err))
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("基准轴"), err);
                        return false;
                    }
                }
                else
                {
                    d = MxGeo::MxAssemblyDocument::makeDatumCsys(
                        ptOrigin->coordinate(), dirX->direction(), dirMain->direction(), QString());
                }
                const uint32_t did = mainWin->assemblyDocument().addDatumObject(d);
                const auto* added = mainWin->assemblyDocument().datum(did);
                finishRefresh(QStringLiteral("[基准构造] 已创建 %1").arg(added ? added->name : panel->windowTitle()));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 3. 引导扫掠 (SweptSection: 任意草图/边环截面 + 3D/2D 引导线 + 扭转 + 缩放 + 实体/片体)
        // =====================================================================
        if (kind == ModelingCommandKind::SweptSection)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("引导扫掠"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* secInputs = new MechMainWindow::FoldSection(QStringLiteral("截面与引导脊线"), panel);
            auto* secSrcCombo = new QComboBox(secInputs);
            secSrcCombo->addItem(QStringLiteral("二维草图轮廓"), 0);
            secSrcCombo->addItem(QStringLiteral("拾取模型表面/边界边"), 1);
            auto* secSkCombo = new QComboBox(secInputs);
            const int n2d = populateAnySketchCombo(secSkCombo, mainWin, 0);
            auto* secTopoPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll, true, true, false, secInputs);
            secTopoPick->bindSceneSelection(&sel);
            if (n2d == 0)
                secSrcCombo->setCurrentIndex(1);

            auto* spineSrcCombo = new QComboBox(secInputs);
            spineSrcCombo->addItem(QStringLiteral("空间/平面草图引导线"), 0);
            spineSrcCombo->addItem(QStringLiteral("拾取模型相切边链"),    1);
            auto* spineSkCombo = new QComboBox(secInputs);
            const int n3d = populateAnySketchCombo(spineSkCombo, mainWin, 2);
            auto* spineEdgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, secInputs);
            spineEdgePick->bindSceneSelection(&sel);
            if (n3d <= 1)
                spineSrcCombo->setCurrentIndex(1);

            secInputs->addRow(QStringLiteral("截面来源:"), secSrcCombo);
            secInputs->addRow(QStringLiteral("截面草图:"), secSkCombo);
            secInputs->addRow(QStringLiteral("拾取截面:"), secTopoPick);
            secInputs->addRow(QStringLiteral("引导线来源:"), spineSrcCombo);
            secInputs->addRow(QStringLiteral("引导草图:"), spineSkCombo);
            secInputs->addRow(QStringLiteral("引导边链:"), spineEdgePick);
            panel->addSection(secInputs);

            auto* secLaw = new MechMainWindow::FoldSection(QStringLiteral("方位标架、扭转与缩放规律"), panel);
            auto* twistEdit = new mCalcLineEdit(QStringLiteral("0.0"), secLaw); twistEdit->setUnit(QStringLiteral("°"));
            auto* scaleEdit = new mCalcLineEdit(QStringLiteral("1.0"), secLaw);
            auto* solidChk  = new QCheckBox(QStringLiteral("封闭端面生成实体，取消则生成开放曲面片体"), secLaw);
            solidChk->setChecked(true);
            auto* frenetChk = new QCheckBox(QStringLiteral("最小旋转自然标架，取消则保持恒定法向"), secLaw);
            frenetChk->setChecked(true);
            auto* boolCombo = makeAdvBoolCombo(MxGeo::FeatureBoolMode::CreateNew, secLaw);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, secLaw);
            targetPick->bindSceneSelection(&sel);

            secLaw->addRow(QStringLiteral("总扭转角:"), twistEdit);
            secLaw->addRow(QStringLiteral("末端缩放比:"), scaleEdit);
            secLaw->addRow(solidChk);
            secLaw->addRow(frenetChk);
            secLaw->addRow(QStringLiteral("布尔模式:"), boolCombo);
            secLaw->addRow(QStringLiteral("目标部件:"), targetPick);
            panel->addSection(secLaw);

            auto buildSweepSpec = [=](MxGeo::SweptSectionSpec& sp, int* outSkIdx = nullptr) -> bool {
                sp = MxGeo::SweptSectionSpec{};
                if (outSkIdx) *outSkIdx = -1;
                if (secSrcCombo->currentData().toInt() == 0)
                {
                    int skIdx = -1;
                    if (auto* sk = sketchFromCombo(mainWin, secSkCombo, &skIdx))
                    {
                        QString dummy;
                        sp.sectionWorldShape = sk->buildCurveWireWorld(dummy);
                        if (outSkIdx) *outSkIdx = skIdx;
                    }
                }
                else if (!secTopoPick->hits().empty())
                {
                    const auto& h = secTopoPick->hits().front();
                    sp.sectionWorldShape = mainWin->assemblyDocument().extractSubShapeInWorld(
                        h.instanceNodeId, h.topoKind, h.subShapeIndex, 0.0f);
                }

                if (spineSrcCombo->currentData().toInt() == 0)
                {
                    if (auto* sk = sketchFromCombo(mainWin, spineSkCombo))
                    {
                        QString dummy;
                        sp.spineWorldWire = sk->buildCurveWireWorld(dummy);
                    }
                }
                else if (!spineEdgePick->hits().empty())
                {
                    const auto& h0 = spineEdgePick->hits().front();
                    sp.spineWorldWire = mainWin->assemblyDocument().extractSubShapeInWorld(
                        h0.instanceNodeId, MxGeo::TopoKind::Edge, h0.subShapeIndex, 0.0f);
                }

                sp.twistAngleDeg = twistEdit->value();
                sp.endScaleFactor = std::clamp(scaleEdit->value(), 0.1, 6.0);
                sp.makeSolid = solidChk->isChecked();
                sp.frenetMode = frenetChk->isChecked();
                sp.boolModeRaw = static_cast<uint8_t>(boolCombo->currentData().toInt());
                sp.targetNodeId = targetPick->primaryNodeId();
                sp.featureName = QStringLiteral("引导扫掠体");
                return !sp.sectionWorldShape.IsNull() && !sp.spineWorldWire.IsNull();
            };

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                MxGeo::SweptSectionSpec sp;
                if (buildSweepSpec(sp))
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildSweptSectionWorldShape(sp, err);
                    if (!sh.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.42);
                        fp.active = !fp.solidTris.empty();
                        fp.booleanPreviewStyle = (sp.boolModeRaw == uint8_t(MxGeo::FeatureBoolMode::Subtract)) ? 1 : 0;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncSweepRows = [=] {
                const bool secIsSk = (secSrcCombo->currentData().toInt() == 0);
                const bool spnIsSk = (spineSrcCombo->currentData().toInt() == 0);
                secInputs->setRowVisible(secSkCombo, secIsSk);
                secInputs->setRowVisible(secTopoPick, !secIsSk);
                secInputs->setRowVisible(spineSkCombo, spnIsSk);
                secInputs->setRowVisible(spineEdgePick, !spnIsSk);
                if (!secIsSk && (secTopoPick->hits().empty() || spnIsSk))
                    secTopoPick->activatePick();
                else if (!spnIsSk)
                    spineEdgePick->activatePick();
                refreshPreview();
            };

            QObject::connect(secSrcCombo,   qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncSweepRows(); });
            QObject::connect(spineSrcCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncSweepRows(); });
            QObject::connect(secSkCombo,    qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshPreview);
            QObject::connect(spineSkCombo,  qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshPreview);
            QObject::connect(secTopoPick,   &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(spineEdgePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(twistEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(scaleEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(solidChk,  &QCheckBox::toggled, panel, [=] { refreshPreview(); });
            QObject::connect(frenetChk, &QCheckBox::toggled, panel, [=] { refreshPreview(); });
            QObject::connect(boolCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPreview(); });

            syncSweepRows();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::SweptSectionSpec sp;
                int skIdx = -1;
                if (!buildSweepSpec(sp, &skIdx))
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("引导扫掠"), QStringLiteral("请同时指定有效的截面轮廓与引导脊线。"));
                    return false;
                }
                const uint32_t oldProto = (sp.targetNodeId != 0 && mainWin->assemblyDocument().node(sp.targetNodeId))
                    ? mainWin->assemblyDocument().node(sp.targetNodeId)->protoId : 0u;
                QString err;
                uint32_t affected = 0;
                const uint32_t newProto = mainWin->assemblyDocument().applySweptSectionFeature(sp, err, &affected);
                if (newProto == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("引导扫掠"), err);
                    return false;
                }
                if (affected != 0)
                {
                    MxGeo::PartFeatureRecord rec;
                    rec.targetNodeId = affected;
                    rec.kind = MxGeo::FeatureRecordKind::SweptSection;
                    rec.name = sp.featureName;
                    rec.preFeatureProtoId = (sp.boolModeRaw == uint8_t(MxGeo::FeatureBoolMode::CreateNew)) ? 0u : oldProto;
                    rec.resultProtoId = newProto;
                    rec.p2 = sp.twistAngleDeg;
                    rec.p3 = sp.endScaleFactor;
                    rec.modeA = sp.boolModeRaw;
                    rec.flagA = sp.frenetMode;
                    rec.flagB = sp.makeSolid;
                    rec.sketchIndex = skIdx;
                    rec.cachedSectionOrCurve = sp.sectionWorldShape;
                    rec.cachedSpineOrTool = sp.spineWorldWire;
                    mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                    if (sp.boolModeRaw == uint8_t(MxGeo::FeatureBoolMode::CreateNew) || !sp.makeSolid)
                        pushNewPartUndo(mainWin, affected, QStringLiteral("创建引导扫掠"));
                    else
                        pushProtoUndo(mainWin, affected, oldProto, newProto, QStringLiteral("布尔引导扫掠"));
                }
                finishRefresh(QStringLiteral("[曲面与扫掠] 已完成引导扫掠 %1").arg(sp.featureName));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 4. 有界补片曲面 & 桥接过渡曲面 & 延伸片体 (BoundedPatch / BridgeSurface / ExtendSheet)
        // =====================================================================
        if (kind == ModelingCommandKind::BoundedPatch ||
            kind == ModelingCommandKind::BridgeSurface ||
            kind == ModelingCommandKind::ExtendSheet)
        {
            if (kind == ModelingCommandKind::BoundedPatch)
            {
                auto* panel = new MxActionPanelFrame(QStringLiteral("有界补片曲面"), true);
                panel->setTeardownCallback(clearPreviewAndPick);
                auto* sec = new MechMainWindow::FoldSection(QStringLiteral("边界环与连续性"), panel);
                auto* edgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, sec);
                edgePick->bindSceneSelection(&sel);
                edgePick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::EdgeOnly), &doc, false);
                auto* g1Chk  = new QCheckBox(QStringLiteral("保持 G1 支撑曲面相切连续"), sec);
                g1Chk->setChecked(true);
                auto* sewChk = new QCheckBox(QStringLiteral("自动缝合入源部件，封闭壳体自动转为实体"), sec);

                sec->addRow(QStringLiteral("闭合边界边:"), edgePick);
                sec->addRow(g1Chk);
                sec->addRow(sewChk);
                panel->addSection(sec);

                auto buildSpec = [=](MxGeo::BoundedPatchSpec& sp) -> bool {
                    sp = MxGeo::BoundedPatchSpec{};
                    for (const auto& h : edgePick->hits())
                    {
                        TopoDS_Shape es = mainWin->assemblyDocument().extractSubShapeInWorld(
                            h.instanceNodeId, MxGeo::TopoKind::Edge, h.subShapeIndex, 0.0f);
                        if (!es.IsNull())
                            sp.boundaryWorldEdges.push_back(es);
                    }
                    sp.tangentG1 = g1Chk->isChecked();
                    sp.sewIntoTarget = sewChk->isChecked();
                    sp.targetNodeId = edgePick->primaryNodeId();
                    sp.featureName = QStringLiteral("有界补片曲面");
                    return !sp.boundaryWorldEdges.empty();
                };

                auto refreshPreview = [=] {
                    auto& fp = mainWin->sceneSelection().featurePreview;
                    fp.clear();
                    MxGeo::BoundedPatchSpec sp;
                    if (buildSpec(sp))
                    {
                        QString err;
                        const TopoDS_Shape sh = mainWin->assemblyDocument().buildBoundedPatchWorldShape(sp, err);
                        if (!sh.IsNull())
                        {
                            MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.38);
                            fp.active = !fp.solidTris.empty();
                        }
                    }
                    MxRender::MxBgfxContext::instance().requestFrame();
                };
                QObject::connect(edgePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                QObject::connect(g1Chk, &QCheckBox::toggled, panel, [=] { refreshPreview(); });
                edgePick->activatePick();
                refreshPreview();

                panel->setCommitCallbacks([=](bool) -> bool {
                    MxGeo::BoundedPatchSpec sp;
                    if (!buildSpec(sp))
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("有界补片曲面"), QStringLiteral("请拾取围成开口区域的边界边环。"));
                        return false;
                    }
                    const uint32_t oldP = (sp.targetNodeId != 0 && mainWin->assemblyDocument().node(sp.targetNodeId))
                        ? mainWin->assemblyDocument().node(sp.targetNodeId)->protoId : 0u;
                    QString err;
                    uint32_t affected = 0;
                    const uint32_t newP = mainWin->assemblyDocument().applyBoundedPatchFeature(sp, err, &affected);
                    if (newP == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("有界补片曲面"), err);
                        return false;
                    }
                    if (sp.sewIntoTarget && affected == sp.targetNodeId && oldP != 0)
                        pushProtoUndo(mainWin, affected, oldP, newP, QStringLiteral("补片缝合"));
                    else if (affected != 0)
                        pushNewPartUndo(mainWin, affected, QStringLiteral("创建有界补片曲面"));
                    finishRefresh(QStringLiteral("[自由曲面] 已生成 %1").arg(sp.featureName));
                    return true;
                });
                mainWin->setMainWidget(panel);
                mainWin->activatePanelDock();
                return panel;
            }

            if (kind == ModelingCommandKind::BridgeSurface)
            {
                auto* panel = new MxActionPanelFrame(QStringLiteral("桥接过渡曲面"), true);
                panel->setTeardownCallback(clearPreviewAndPick);
                auto* sec = new MechMainWindow::FoldSection(QStringLiteral("双侧桥接边界与相切张力"), panel);
                auto* edgeA = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, false, false, false, sec);
                edgeA->bindSceneSelection(&sel);
                auto* edgeB = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, false, false, false, sec);
                edgeB->bindSceneSelection(&sel);
                auto* g1Chk  = new QCheckBox(QStringLiteral("G1 相切连续过渡，取消则为 G0 直纹桥接"), sec);
                g1Chk->setChecked(true);
                auto* magEd  = new mCalcLineEdit(QStringLiteral("1.0"), sec);
                auto* revChk = new QCheckBox(QStringLiteral("反转目标边端点配对方向"), sec);

                sec->addRow(QStringLiteral("起始边界 A:"), edgeA);
                sec->addRow(QStringLiteral("目标边界 B:"), edgeB);
                sec->addRow(g1Chk);
                sec->addRow(QStringLiteral("相切张力比:"), magEd);
                sec->addRow(revChk);
                panel->addSection(sec);

                auto buildSpec = [=](MxGeo::BridgeSurfaceSpec& sp) -> bool {
                    if (edgeA->hits().empty() || edgeB->hits().empty())
                        return false;
                    const auto& hA = edgeA->hits().front();
                    const auto& hB = edgeB->hits().front();
                    sp.edgeWorldA = mainWin->assemblyDocument().extractSubShapeInWorld(hA.instanceNodeId, MxGeo::TopoKind::Edge, hA.subShapeIndex, 0.0f);
                    sp.edgeWorldB = mainWin->assemblyDocument().extractSubShapeInWorld(hB.instanceNodeId, MxGeo::TopoKind::Edge, hB.subShapeIndex, 0.0f);
                    sp.tangentG1 = g1Chk->isChecked();
                    sp.tangentMagnitude = magEd->value();
                    sp.reverseEdgeB = revChk->isChecked();
                    sp.featureName = QStringLiteral("桥接过渡曲面");
                    return !sp.edgeWorldA.IsNull() && !sp.edgeWorldB.IsNull();
                };

                auto refreshPreview = [=] {
                    auto& fp = mainWin->sceneSelection().featurePreview;
                    fp.clear();
                    MxGeo::BridgeSurfaceSpec sp;
                    if (buildSpec(sp))
                    {
                        QString err;
                        const TopoDS_Shape sh = mainWin->assemblyDocument().buildBridgeSurfaceWorldShape(sp, err);
                        if (!sh.IsNull())
                        {
                            MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.35);
                            fp.active = !fp.solidTris.empty();
                        }
                    }
                    MxRender::MxBgfxContext::instance().requestFrame();
                };
                QObject::connect(edgeA, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                    if (!edgeA->hits().empty() && edgeB->hits().empty())
                        edgeB->activatePick();
                    refreshPreview();
                });
                QObject::connect(edgeB, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                QObject::connect(g1Chk, &QCheckBox::toggled, panel, [=] { refreshPreview(); });
                QObject::connect(revChk,&QCheckBox::toggled, panel, [=] { refreshPreview(); });
                QObject::connect(magEd, &QLineEdit::editingFinished, panel, refreshPreview);
                edgeA->activatePick();

                panel->setCommitCallbacks([=](bool) -> bool {
                    MxGeo::BridgeSurfaceSpec sp;
                    if (!buildSpec(sp))
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("桥接过渡曲面"), QStringLiteral("请分别拾取起始边界 A 与目标边界 B。"));
                        return false;
                    }
                    QString err;
                    uint32_t affected = 0;
                    if (mainWin->assemblyDocument().applyBridgeSurfaceFeature(sp, err, &affected) == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("桥接过渡曲面"), err);
                        return false;
                    }
                    pushNewPartUndo(mainWin, affected, QStringLiteral("创建桥接过渡曲面"));
                    finishRefresh(QStringLiteral("[自由曲面] 已创建 %1").arg(sp.featureName));
                    return true;
                });
                mainWin->setMainWidget(panel);
                mainWin->activatePanelDock();
                return panel;
            }

            // ExtendSheet
            auto* panel = new MxActionPanelFrame(QStringLiteral("延伸片体"), true);
            panel->setTeardownCallback(clearPreviewAndPick);
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("目标曲面与延伸长度"), panel);
            auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, sec);
            facePick->bindSceneSelection(&sel);
            facePick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);
            auto* extEdit = new mCalcLineEdit(QStringLiteral("12.0"), sec); extEdit->setUnit(QStringLiteral("mm"));
            sec->addRow(QStringLiteral("目标曲面:"), facePick);
            sec->addRow(QStringLiteral("延伸长度 L:"), extEdit);
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                seeGuard->restoreAll();
                const uint32_t nid = facePick->primaryNodeId();
                if (nid != 0)
                {
                    MxGeo::ExtendSheetSpec sp;
                    sp.targetNodeId = nid;
                    sp.faceOrEdgeSubIndices = facePick->subIndicesForPrimaryNode();
                    sp.extensionLengthMm = extEdit->value();
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildExtendSheetPreviewWorldShape(sp, err);
                    if (!sh.IsNull())
                    {
                        seeGuard->setSeeThrough(nid, 72);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.40);
                        fp.active = !fp.solidTris.empty();
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            QObject::connect(facePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(extEdit,  &QLineEdit::editingFinished, panel, refreshPreview);
            facePick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                const uint32_t nid = facePick->primaryNodeId();
                if (nid == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("延伸片体"), QStringLiteral("请先拾取待延伸的开放曲面片体。"));
                    return false;
                }
                MxGeo::ExtendSheetSpec sp;
                sp.targetNodeId = nid;
                sp.faceOrEdgeSubIndices = facePick->subIndicesForPrimaryNode();
                sp.extensionLengthMm = extEdit->value();
                const uint32_t oldP = mainWin->assemblyDocument().node(nid)->protoId;
                const auto refs = mainWin->assemblyDocument().capturePersistentTopoRefs(nid, MxGeo::TopoKind::Face, sp.faceOrEdgeSubIndices);
                QString err;
                const uint32_t newP = mainWin->assemblyDocument().applyExtendSheetFeature(sp, err);
                if (newP == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("延伸片体"), err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = nid;
                rec.kind = MxGeo::FeatureRecordKind::ExtendSheet;
                rec.name = QStringLiteral("延伸片体 +%1mm").arg(sp.extensionLengthMm, 0, 'g', 4);
                rec.preFeatureProtoId = oldP;
                rec.resultProtoId = newP;
                rec.p1 = sp.extensionLengthMm;
                rec.topoRefs = refs;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                pushProtoUndo(mainWin, nid, oldP, newP, QStringLiteral("延伸片体"));
                finishRefresh(QStringLiteral("[自由曲面] 已将曲面片体向外延伸 %1 mm").arg(sp.extensionLengthMm));
                return true;
            });
            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 5. 修剪体与片体 (TrimBodyOrSheet: 基准面/平面/曲面刀具 + 一键翻转保留侧 + 实时预览)
        // =====================================================================
        if (kind == ModelingCommandKind::TrimBodyOrSheet)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("修剪体与片体"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("目标体与修剪刀具面"), panel);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            targetPick->bindSceneSelection(&sel);
            targetPick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);

            auto* toolModeCombo = new QComboBox(sec);
            toolModeCombo->addItem(QStringLiteral("基准平面 / 坐标平面"), 0);
            toolModeCombo->addItem(QStringLiteral("相交曲面片体刀具"),    1);

            auto* datumCombo = new QComboBox(sec);
            datumCombo->addItem(QStringLiteral("自定义点与法向平面"), 0);
            for (const auto& d : doc.datums())
                if (d.kind == MxGeo::DatumKind::Plane)
                    datumCombo->addItem(QStringLiteral("基准：%1").arg(d.name), int(d.datumId));

            auto* plnPt  = new MxPointPickerWidget(QStringLiteral("修剪平面原点 · mm"), QStringLiteral("拾取平面或点"), sec);
            auto* plnDir = new MxDirectionPickerWidget(QStringLiteral("修剪平面法向"), false, QString(), QString(), sec);
            plnDir->setDirection(QVector3D(1.0f, 0.0f, 0.0f), true);

            auto* sheetToolPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            sheetToolPick->bindSceneSelection(&sel);

            auto* revSideChk = new QCheckBox(QStringLiteral("翻转保留侧，切换裁剪掉的半空间"), sec);

            sec->addRow(QStringLiteral("被修剪部件:"), targetPick);
            sec->addRow(QStringLiteral("修剪方式:"),   toolModeCombo);
            sec->addRow(QStringLiteral("已有基准面:"), datumCombo);
            sec->addRow(plnPt);
            sec->addRow(plnDir);
            sec->addRow(QStringLiteral("刀具片体:"),   sheetToolPick);
            sec->addRow(revSideChk);
            panel->addSection(sec);

            auto buildTrimSpec = [=](MxGeo::TrimBodySpec& sp) -> bool {
                sp = MxGeo::TrimBodySpec{};
                sp.targetNodeId = targetPick->primaryNodeId();
                sp.reverseKeepSide = revSideChk->isChecked();
                if (sp.targetNodeId == 0)
                    return false;
                if (toolModeCombo->currentData().toInt() == 1)
                {
                    sp.cutterSheetNodeId = sheetToolPick->primaryNodeId();
                    return sp.cutterSheetNodeId != 0 && sp.cutterSheetNodeId != sp.targetNodeId;
                }
                const uint32_t did = static_cast<uint32_t>(datumCombo->currentData().toInt());
                if (did != 0)
                {
                    if (const auto* d = mainWin->assemblyDocument().datum(did))
                    {
                        sp.planeOriginWorld = d->originWorld;
                        sp.planeNormalWorld = d->normalOrAxis;
                        return true;
                    }
                }
                sp.planeOriginWorld = plnPt->coordinate();
                sp.planeNormalWorld = plnDir->direction();
                return true;
            };

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                seeGuard->restoreAll();
                MxGeo::TrimBodySpec sp;
                if (buildTrimSpec(sp))
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildTrimBodyPreviewWorldShape(sp, err);
                    if (!sh.IsNull())
                    {
                        seeGuard->setSeeThrough(sp.targetNodeId, 78);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.42);
                        fp.active = !fp.solidTris.empty();
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            auto syncTrimRows = [=] {
                const bool useSheet = (toolModeCombo->currentData().toInt() == 1);
                const bool useCustomPln = !useSheet && (datumCombo->currentData().toInt() == 0);
                sec->setRowVisible(datumCombo, !useSheet);
                sec->setRowVisible(plnPt, useCustomPln);
                sec->setRowVisible(plnDir, useCustomPln);
                sec->setRowVisible(sheetToolPick, useSheet);
                if (targetPick->hits().empty())
                    targetPick->activatePick();
                else if (useSheet)
                    sheetToolPick->activatePick();
                else if (useCustomPln)
                    plnPt->activatePick();
                refreshPreview();
            };

            QObject::connect(plnPt, &MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& h, const QVector3D&) {
                if (h.hasAnalyticInference && h.topoKind == MxGeo::TopoKind::Face && h.worldFeature.axis.lengthSquared() > 1e-6f)
                    plnDir->setDirection(h.worldFeature.axis, true);
                refreshPreview();
            });
            QObject::connect(targetPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                if (!targetPick->hits().empty())
                {
                    if (toolModeCombo->currentData().toInt() == 1 && sheetToolPick->hits().empty())
                        sheetToolPick->activatePick();
                    else if (toolModeCombo->currentData().toInt() == 0 && datumCombo->currentData().toInt() == 0)
                        plnPt->activatePick();
                }
                refreshPreview();
            });
            QObject::connect(sheetToolPick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(toolModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncTrimRows(); });
            QObject::connect(datumCombo,    qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { syncTrimRows(); });
            QObject::connect(plnPt,         &MxPointPickerWidget::coordinateChanged, panel, [=] { refreshPreview(); });
            QObject::connect(plnDir,        &MxDirectionPickerWidget::directionChanged, panel, [=] { refreshPreview(); });
            QObject::connect(revSideChk,    &QCheckBox::toggled, panel, [=] { refreshPreview(); });

            if (targetPick->hits().empty()) targetPick->activatePick();
            syncTrimRows();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::TrimBodySpec sp;
                if (!buildTrimSpec(sp))
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("修剪体与片体"), QStringLiteral("请拾取被修剪部件与有效的修剪基准面/片体。"));
                    return false;
                }
                const uint32_t oldP = mainWin->assemblyDocument().node(sp.targetNodeId)->protoId;
                QString err;
                const uint32_t newP = mainWin->assemblyDocument().applyTrimBodyOrSheetFeature(sp, err);
                if (newP == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("修剪体与片体"), err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = sp.targetNodeId;
                rec.kind = MxGeo::FeatureRecordKind::TrimBodyOrSheet;
                rec.name = QStringLiteral("修剪体");
                rec.preFeatureProtoId = oldP;
                rec.resultProtoId = newP;
                rec.vecOrigin = sp.planeOriginWorld;
                rec.vecDir = sp.planeNormalWorld;
                rec.modeA = static_cast<int>(sp.cutterSheetNodeId);
                rec.flagA = sp.reverseKeepSide;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                pushProtoUndo(mainWin, sp.targetNodeId, oldP, newP, QStringLiteral("修剪体与片体"));
                finishRefresh(QStringLiteral("[曲面与修剪] 已完成部件修剪裁剪"));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 6. 变半径倒圆 & 双面间倒圆 (VarRadiusBlend / FaceBlend)
        // =====================================================================
        if (kind == ModelingCommandKind::VarRadiusBlend || kind == ModelingCommandKind::FaceBlend)
        {
            const bool isVar = (kind == ModelingCommandKind::VarRadiusBlend);
            auto* panel = new MxActionPanelFrame(isVar ? QStringLiteral("变半径倒圆") : QStringLiteral("双面倒圆"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(isVar ? QStringLiteral("边链与渐变半径规律") : QStringLiteral("相邻双面与过渡半径"), panel);
            MxTopoPickRowWidget* edgePick = nullptr;
            MxTopoPickRowWidget* facePickA = nullptr;
            MxTopoPickRowWidget* facePickB = nullptr;

            auto* r1Edit   = new mCalcLineEdit(isVar ? QStringLiteral("2.0") : QStringLiteral("4.0"), sec); r1Edit->setUnit(QStringLiteral("mm"));
            auto* useMidChk= new QCheckBox(QStringLiteral("指定中点控制半径，三点平滑插值"), sec);
            auto* rMidEdit = new mCalcLineEdit(QStringLiteral("4.0"), sec); rMidEdit->setUnit(QStringLiteral("mm"));
            auto* r2Edit   = new mCalcLineEdit(QStringLiteral("6.0"), sec); r2Edit->setUnit(QStringLiteral("mm"));

            if (isVar)
            {
                edgePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, sec);
                edgePick->bindSceneSelection(&sel);
                edgePick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::EdgeOnly), &doc, false);
                sec->addRow(QStringLiteral("目标棱边:"), edgePick);
                sec->addRow(QStringLiteral("起始半径 R1:"), r1Edit);
                sec->addRow(useMidChk);
                sec->addRow(QStringLiteral("中点半径 Rm:"), rMidEdit);
                sec->addRow(QStringLiteral("终止半径 R2:"), r2Edit);
                sec->setRowVisible(rMidEdit, false);
            }
            else
            {
                facePickA = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
                facePickA->bindSceneSelection(&sel);
                facePickB = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
                facePickB->bindSceneSelection(&sel);
                sec->addRow(QStringLiteral("第一表面 A:"), facePickA);
                sec->addRow(QStringLiteral("第二表面 B:"), facePickB);
                sec->addRow(QStringLiteral("倒圆半径 R:"), r1Edit);
                useMidChk->hide(); rMidEdit->hide(); r2Edit->hide();
            }
            panel->addSection(sec);

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                seeGuard->restoreAll();
                QString err;
                TopoDS_Shape sh;
                uint32_t nid = 0;
                if (isVar)
                {
                    nid = edgePick->primaryNodeId();
                    if (nid != 0 && !edgePick->hits().empty())
                    {
                        MxGeo::VarRadiusFilletSpec sp;
                        sp.targetNodeId = nid;
                        sp.edgeSubIndices = edgePick->subIndicesForPrimaryNode();
                        sp.startRadiusMm = r1Edit->value();
                        sp.midRadiusMm = rMidEdit->value();
                        sp.useMidRadius = useMidChk->isChecked();
                        sp.endRadiusMm = r2Edit->value();
                        sh = mainWin->assemblyDocument().buildVarRadiusFilletPreviewWorldShape(sp, err);
                    }
                }
                else if (!facePickA->hits().empty() && !facePickB->hits().empty())
                {
                    const auto& hA = facePickA->hits().front();
                    const auto& hB = facePickB->hits().front();
                    if (hA.instanceNodeId == hB.instanceNodeId)
                    {
                        nid = hA.instanceNodeId;
                        MxGeo::FaceBlendSpec sp;
                        sp.targetNodeId = nid;
                        sp.faceASubIndex = hA.subShapeIndex;
                        sp.faceBSubIndex = hB.subShapeIndex;
                        sp.radiusMm = r1Edit->value();
                        sh = mainWin->assemblyDocument().buildFaceBlendPreviewWorldShape(sp, err);
                    }
                }
                if (!sh.IsNull() && nid != 0)
                {
                    seeGuard->setSeeThrough(nid, 74);
                    MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.35);
                    fp.active = !fp.solidTris.empty();
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            if (isVar)
            {
                QObject::connect(edgePick, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                QObject::connect(useMidChk, &QCheckBox::toggled, panel, [=](bool on) {
                    sec->setRowVisible(rMidEdit, on);
                    refreshPreview();
                });
                QObject::connect(rMidEdit, &QLineEdit::editingFinished, panel, refreshPreview);
                QObject::connect(r2Edit,   &QLineEdit::editingFinished, panel, refreshPreview);
                edgePick->activatePick();
            }
            else
            {
                QObject::connect(facePickA, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                    if (!facePickA->hits().empty() && facePickB->hits().empty())
                        facePickB->activatePick();
                    refreshPreview();
                });
                QObject::connect(facePickB, &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
                facePickA->activatePick();
            }
            QObject::connect(r1Edit, &QLineEdit::editingFinished, panel, refreshPreview);
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                QString err;
                if (isVar)
                {
                    const uint32_t nid = edgePick->primaryNodeId();
                    const auto eIds = edgePick->subIndicesForPrimaryNode();
                    if (nid == 0 || eIds.empty())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("变半径倒圆"), QStringLiteral("请先拾取至少一条待倒圆的实体棱边。"));
                        return false;
                    }
                    const uint32_t oldP = mainWin->assemblyDocument().node(nid)->protoId;
                    const auto refs = mainWin->assemblyDocument().capturePersistentTopoRefs(nid, MxGeo::TopoKind::Edge, eIds);
                    MxGeo::VarRadiusFilletSpec sp;
                    sp.targetNodeId = nid;
                    sp.edgeSubIndices = eIds;
                    sp.startRadiusMm = r1Edit->value();
                    sp.midRadiusMm = rMidEdit->value();
                    sp.useMidRadius = useMidChk->isChecked();
                    sp.endRadiusMm = r2Edit->value();
                    const uint32_t newP = mainWin->assemblyDocument().applyVarRadiusFilletFeature(sp, err);
                    if (newP == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("变半径倒圆"), err);
                        return false;
                    }
                    MxGeo::PartFeatureRecord rec;
                    rec.targetNodeId = nid;
                    rec.kind = MxGeo::FeatureRecordKind::VarRadiusFillet;
                    rec.name = QStringLiteral("变半径倒圆 R%1~R%2").arg(sp.startRadiusMm, 0, 'g', 3).arg(sp.endRadiusMm, 0, 'g', 3);
                    rec.preFeatureProtoId = oldP;
                    rec.resultProtoId = newP;
                    rec.p1 = sp.startRadiusMm;
                    rec.p2 = sp.endRadiusMm;
                    rec.p3 = sp.midRadiusMm;
                    rec.flagA = sp.useMidRadius;
                    rec.topoRefs = refs;
                    mainWin->assemblyDocument().recordPartFeature(std::move(rec));
                    pushProtoUndo(mainWin, nid, oldP, newP, QStringLiteral("变半径倒圆"));
                    finishRefresh(QStringLiteral("[细节特征] 已完成变半径倒圆 R%1 -> R%2 mm").arg(sp.startRadiusMm).arg(sp.endRadiusMm));
                    return true;
                }
                else
                {
                    if (facePickA->hits().empty() || facePickB->hits().empty())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("双面倒圆"), QStringLiteral("请分别拾取同一部件上相邻的两个表面。"));
                        return false;
                    }
                    const auto& hA = facePickA->hits().front();
                    const auto& hB = facePickB->hits().front();
                    const uint32_t nid = hA.instanceNodeId;
                    const uint32_t oldP = mainWin->assemblyDocument().node(nid)->protoId;
                    const auto refs = mainWin->assemblyDocument().capturePersistentTopoRefs(
                        nid, MxGeo::TopoKind::Face, {hA.subShapeIndex, hB.subShapeIndex});
                    MxGeo::FaceBlendSpec sp;
                    sp.targetNodeId = nid;
                    sp.faceASubIndex = hA.subShapeIndex;
                    sp.faceBSubIndex = hB.subShapeIndex;
                    sp.radiusMm = r1Edit->value();
                    const uint32_t newP = mainWin->assemblyDocument().applyFaceBlendFeature(sp, err);
                    if (newP == 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("双面倒圆"), err);
                        return false;
                    }
                    MxGeo::PartFeatureRecord rec;
                    rec.targetNodeId = nid;
                    rec.kind = MxGeo::FeatureRecordKind::FaceBlend;
                    rec.name = QStringLiteral("面倒圆 R%1").arg(sp.radiusMm, 0, 'g', 3);
                    rec.preFeatureProtoId = oldP;
                    rec.resultProtoId = newP;
                    rec.p1 = sp.radiusMm;
                    rec.topoRefs = refs;
                    mainWin->assemblyDocument().recordPartFeature(std::move(rec));
                    pushProtoUndo(mainWin, nid, oldP, newP, QStringLiteral("双面倒圆"));
                    finishRefresh(QStringLiteral("[细节特征] 已完成双面倒圆 R%1 mm").arg(sp.radiusMm));
                    return true;
                }
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 7. 加强筋 (RibFeature: 开放/闭合草图线 + 平行腹板筋/垂直腔体筋 + 自动壁厚嵌入融合)
        // =====================================================================
        if (kind == ModelingCommandKind::RibFeature)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("加强筋"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("筋轮廓草图与腹板厚度"), panel);
            auto* skCombo = new QComboBox(sec);
            populateAnySketchCombo(skCombo, mainWin, 0);
            auto* targetPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
            targetPick->bindSceneSelection(&sel);
            targetPick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::PartOnly), &doc, false);

            auto* orientCombo = new QComboBox(sec);
            orientCombo->addItem(QStringLiteral("平行于草图平面"), 1);
            orientCombo->addItem(QStringLiteral("垂直于草图平面"), 0);

            auto* thickEdit = new mCalcLineEdit(QStringLiteral("4.0"), sec); thickEdit->setUnit(QStringLiteral("mm"));
            auto* flipDirChk = new QCheckBox(QStringLiteral("反转延伸填充侧"), sec);

            sec->addRow(QStringLiteral("筋轮廓草图:"), skCombo);
            sec->addRow(QStringLiteral("目标实体:"),   targetPick);
            sec->addRow(QStringLiteral("腹板方位:"),   orientCombo);
            sec->addRow(QStringLiteral("对称筋厚 T:"), thickEdit);
            sec->addRow(flipDirChk);
            panel->addSection(sec);

            auto buildRibSpec = [=](MxGeo::RibFeatureSpec& sp, int* outSkIdx = nullptr) -> bool {
                sp = MxGeo::RibFeatureSpec{};
                int skIdx = -1;
                auto* sk = sketchFromCombo(mainWin, skCombo, &skIdx);
                if (outSkIdx) *outSkIdx = skIdx;
                if (!sk || targetPick->primaryNodeId() == 0)
                    return false;
                QString dummy;
                sp.profileCurveWorld = sk->buildCurveWireWorld(dummy);
                if (sp.profileCurveWorld.IsNull())
                    return false;

                sp.targetNodeId = targetPick->primaryNodeId();
                sp.sketchOriginWorld = sk->sketchPlane().origin;
                sp.sketchNormalWorld = sk->sketchPlane().normal;
                sp.parallelToSketchPlane = (orientCombo->currentData().toInt() == 1);
                sp.thicknessMm = std::max(0.2, thickEdit->value());
                sp.featureName = QStringLiteral("加强筋");

                const auto* tn = mainWin->assemblyDocument().node(sp.targetNodeId);
                const auto* tp = tn ? mainWin->assemblyDocument().prototype(tn->protoId) : nullptr;
                QVector3D bodyCenter = (tn && tp) ? tn->worldTransform.map(tp->localBounds.center()) : QVector3D(0, 0, 0);
                QVector3D autoDir = bodyCenter - sk->sketchPlane().origin;
                if (sp.parallelToSketchPlane)
                    autoDir -= QVector3D::dotProduct(autoDir, sp.sketchNormalWorld) * sp.sketchNormalWorld;
                if (autoDir.lengthSquared() < 1e-6f)
                    autoDir = -sk->sketchPlane().yAxis;
                autoDir.normalize();
                sp.intoBodyDirWorld = flipDirChk->isChecked() ? -autoDir : autoDir;
                return true;
            };

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                MxGeo::RibFeatureSpec sp;
                if (buildRibSpec(sp))
                {
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildRibPreviewWorldShape(sp, err);
                    if (!sh.IsNull())
                    {
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.35);
                        fp.active = !fp.solidTris.empty();
                        fp.booleanPreviewStyle = 0;
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(skCombo,     qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshPreview);
            QObject::connect(orientCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, refreshPreview);
            QObject::connect(targetPick,  &MxTopoPickRowWidget::hitsChanged, panel, refreshPreview);
            QObject::connect(thickEdit,   &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(flipDirChk,  &QCheckBox::toggled, panel, [=] { refreshPreview(); });
            targetPick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool) -> bool {
                MxGeo::RibFeatureSpec sp;
                int skIdx = -1;
                if (!buildRibSpec(sp, &skIdx))
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("加强筋"), QStringLiteral("请选择含有效曲线的二维草图并拾取目标实体部件。"));
                    return false;
                }
                const uint32_t oldP = mainWin->assemblyDocument().node(sp.targetNodeId)->protoId;
                QString err;
                const uint32_t newP = mainWin->assemblyDocument().applyRibFeature(sp, err);
                if (newP == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("加强筋"), err);
                    return false;
                }
                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = sp.targetNodeId;
                rec.kind = MxGeo::FeatureRecordKind::Rib;
                rec.name = QStringLiteral("%1 · T%2mm").arg(sp.featureName).arg(sp.thicknessMm, 0, 'g', 3);
                rec.preFeatureProtoId = oldP;
                rec.resultProtoId = newP;
                rec.p1 = sp.thicknessMm;
                rec.flagA = sp.parallelToSketchPlane;
                rec.vecOrigin = sp.sketchOriginWorld;
                rec.vecDir = sp.intoBodyDirWorld;
                rec.vecAux = sp.sketchNormalWorld;
                rec.sketchIndex = skIdx;
                rec.cachedSectionOrCurve = sp.profileCurveWorld;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                pushProtoUndo(mainWin, sp.targetNodeId, oldP, newP, QStringLiteral("创建加强筋"));
                finishRefresh(QStringLiteral("[细节特征] 已生成加强筋 %1 · 壁厚 %2 mm").arg(sp.featureName).arg(sp.thicknessMm));
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 8. 三维螺旋实体真螺纹 (ThreadFeature: ISO 60° 内孔攻丝 / 外轴车削真螺旋牙槽)
        // =====================================================================
        if (kind == ModelingCommandKind::ThreadFeature)
        {
            auto* panel = new MxActionPanelFrame(QStringLiteral("三维螺旋螺纹"), true);
            panel->setTeardownCallback(clearPreviewAndPick);

            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("承载圆柱面与 ISO 螺纹规格"), panel);
            auto* cylPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, sec);
            cylPick->bindSceneSelection(&sel);
            cylPick->setPromptText(QStringLiteral("拾取圆柱内孔壁或圆柱外轴面"));
            cylPick->setHits(filterInitialHits(mainWin, MxRender::PickFilterMode::FaceOnly), &doc, false);

            auto* desigLbl  = new QLabel(QStringLiteral("未拾取圆柱面"), sec);
            auto* pitchEdit = new mCalcLineEdit(QStringLiteral("1.5"), sec);  pitchEdit->setUnit(QStringLiteral("mm"));
            auto* lenEdit   = new mCalcLineEdit(QStringLiteral("16.0"), sec); lenEdit->setUnit(QStringLiteral("mm"));
            auto* leftChk   = new QCheckBox(QStringLiteral("左旋反扣螺纹，默认标准右旋"), sec);

            sec->addRow(QStringLiteral("圆柱孔/外轴:"), cylPick);
            sec->addRow(QStringLiteral("识别规格:"),    desigLbl);
            sec->addRow(QStringLiteral("标准螺距 P:"),  pitchEdit);
            sec->addRow(QStringLiteral("有效长度 L:"),  lenEdit);
            sec->addRow(leftChk);
            panel->addSection(sec);

            auto autoSyncFromPickedCyl = [=] {
                if (cylPick->hits().empty())
                    return;
                const auto& h = cylPick->hits().front();
                if (h.hasAnalyticInference && h.worldFeature.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                {
                    const double dia = h.worldFeature.radius * 2.0;
                    QString desig;
                    const double recPitch = MxGeo::MxAssemblyDocument::recommendedIsoCoarsePitchMm(dia, &desig);
                    pitchEdit->setValue(recPitch);
                    if (h.worldFeature.spanLength > 1.0)
                        lenEdit->setValue(std::max(recPitch * 2.0, std::round(h.worldFeature.spanLength * 0.85 * 10.0) / 10.0));
                    desigLbl->setText(QStringLiteral("%1 · %2 · Ø%3 mm")
                        .arg(desig,
                             h.worldFeature.isInternalHole ? QStringLiteral("内螺纹攻丝") : QStringLiteral("外螺纹车削"))
                        .arg(dia, 0, 'f', 2));
                }
            };

            auto refreshPreview = [=] {
                auto& fp = mainWin->sceneSelection().featurePreview;
                fp.clear();
                seeGuard->restoreAll();
                if (!cylPick->hits().empty())
                {
                    const auto& h = cylPick->hits().front();
                    MxGeo::ThreadFeatureSpec sp;
                    sp.targetNodeId = h.instanceNodeId;
                    sp.cylinderFaceSubIndex = h.subShapeIndex;
                    sp.pitchMm = pitchEdit->value();
                    sp.threadLengthMm = lenEdit->value();
                    sp.leftHand = leftChk->isChecked();
                    QString err;
                    const TopoDS_Shape sh = mainWin->assemblyDocument().buildThreadPreviewWorldShape(sp, err);
                    if (!sh.IsNull())
                    {
                        seeGuard->setSeeThrough(sp.targetNodeId, 72);
                        MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, fp.solidTris, fp.edgeLines, 0.25);
                        fp.active = !fp.solidTris.empty();
                        fp.booleanPreviewStyle = 1; // 珊瑚红螺旋切削牙槽实时预览
                    }
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            };

            QObject::connect(cylPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                autoSyncFromPickedCyl();
                refreshPreview();
            });
            QObject::connect(pitchEdit, &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(lenEdit,   &QLineEdit::editingFinished, panel, refreshPreview);
            QObject::connect(leftChk,   &QCheckBox::toggled, panel, [=] { refreshPreview(); });

            if (!cylPick->hits().empty())
                autoSyncFromPickedCyl();
            cylPick->activatePick();
            refreshPreview();

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                if (cylPick->hits().empty())
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("三维螺旋螺纹"), QStringLiteral("请先拾取一个圆柱内孔面或外轴圆柱面。"));
                    return false;
                }
                const auto& h = cylPick->hits().front();
                const uint32_t nid = h.instanceNodeId;
                const uint32_t oldP = mainWin->assemblyDocument().node(nid)->protoId;
                const auto refs = mainWin->assemblyDocument().capturePersistentTopoRefs(nid, MxGeo::TopoKind::Face, {h.subShapeIndex});

                QString desig;
                MxGeo::MxAssemblyDocument::recommendedIsoCoarsePitchMm(h.worldFeature.radius * 2.0, &desig);
                MxGeo::ThreadFeatureSpec sp;
                sp.targetNodeId = nid;
                sp.cylinderFaceSubIndex = h.subShapeIndex;
                sp.pitchMm = pitchEdit->value();
                sp.threadLengthMm = lenEdit->value();
                sp.leftHand = leftChk->isChecked();
                sp.designation = QStringLiteral("螺旋螺纹 %1 · P=%2").arg(desig).arg(sp.pitchMm, 0, 'g', 3);

                MxGeo::MxAssemblyDocument scratchDoc = mainWin->assemblyDocument();
                uint32_t newP = 0;
                QString err;
                AsyncTaskOptions thrOpts;
                thrOpts.title = QStringLiteral("加工三维螺旋实体真螺纹");
                thrOpts.initialStage = QStringLiteral("正在后台生成 %1 三维螺旋扫掠牙槽并执行布尔切削...").arg(sp.designation);
                thrOpts.cancellable = false;
                thrOpts.indeterminate = true;
                thrOpts.parent = mainWin;

                runAsyncWithProgress(thrOpts, [&](AsyncTaskContext&) -> bool {
                    newP = scratchDoc.applyThreadFeature(sp, err);
                    return newP != 0;
                });
                if (newP == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("三维螺旋螺纹"), err);
                    return false;
                }
                mainWin->assemblyDocument() = std::move(scratchDoc);

                MxGeo::PartFeatureRecord rec;
                rec.targetNodeId = nid;
                rec.kind = MxGeo::FeatureRecordKind::Thread;
                rec.name = sp.designation;
                rec.preFeatureProtoId = oldP;
                rec.resultProtoId = newP;
                rec.p1 = sp.pitchMm;
                rec.p2 = sp.threadLengthMm;
                rec.flagA = sp.leftHand;
                rec.topoRefs = refs;
                mainWin->assemblyDocument().recordPartFeature(std::move(rec));

                cylPick->clearHits(false);
                pushProtoUndo(mainWin, nid, oldP, newP, QStringLiteral("加工三维螺旋螺纹"));
                finishRefresh(QStringLiteral("[细节特征] 已完成 %1 三维实体攻丝/车削 · L=%2 mm").arg(sp.designation).arg(sp.threadLengthMm));
                if (!isOk)
                    cylPick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        // =====================================================================
        // 装配配合共用拾取序列、临时位置和单次撤销。
        // =====================================================================
        if (kind == ModelingCommandKind::AssemblyMate)
        {
            using Kind=MxGeo::AssemblyMateKind;
            using Feature=MxGeo::AnalyticFeatureMeta;
            using Tag=Feature::FeatureKind;
            const auto selected=filterInitialHits(mainWin,MxRender::PickFilterMode::SmartAll);
            const bool editing=edit.mateId!=0;
            auto* panel=new MxActionPanelFrame(editing?"编辑装配配合":"装配配合",true);
            panel->setObjectName(editing?"mate_edit":"mate_create");
            if(editing)panel->applyButton()->hide();
            sel.pickingAssemblyMate=true;
            auto originalPositions=std::make_shared<MxGeo::AssemblyPositionSnapshot>(doc.capturePositions());
            auto previewing=std::make_shared<bool>(false);
            auto restorePreviewPose=[=] {
                if(!*previewing) return;
                *previewing=false;
                mainWin->assemblyDocument().restorePositions(*originalPositions);
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            panel->setTeardownCallback([=] {
                mainWin->sceneSelection().pickingAssemblyMate=false;
                restorePreviewPose();clearPreviewAndPick();
            });
            auto* sec=new MechMainWindow::FoldSection("定位方式",panel);
            auto* mode=new QComboBox(sec);mode->setObjectName("mate_mode");
            mode->addItems({"建立约束","临时吸附"});
            mode->setToolTip("临时吸附只改变这一次的位置，不在树中新增配合。");
            sec->addRow("操作",mode);
            auto* enabled=new QCheckBox("启用配合",sec);
            enabled->setChecked(!edit.suppressed);enabled->setObjectName("mate_enabled");
            sec->addRow(enabled);sec->setRowVisible(enabled,editing);sec->setRowVisible(mode,!editing);
            const auto scope=sel.activeAssemblyId;
            if(scope && doc.node(scope)) {
                auto* level=new QLabel(mateOccurrence(doc,scope),sec);
                level->setTextFormat(Qt::PlainText);level->setWordWrap(true);
                sec->addRow("当前层级",level);
            }
            auto* kindCombo=new QComboBox(sec);kindCombo->setObjectName("mate_kind");
            kindCombo->addItem("自动识别",-1);
            kindCombo->addItem("同轴",int(Kind::Concentric));
            kindCombo->addItem("贴合",int(Kind::TouchAlign));
            kindCombo->addItem("距离",int(Kind::DistanceOffset));
            kindCombo->addItem("平行",int(Kind::Parallel));
            kindCombo->addItem("垂直",int(Kind::Perpendicular));
            kindCombo->addItem("夹角",int(Kind::Angle));
            kindCombo->addItem("固定",int(Kind::FixComponent));
            kindCombo->addItem("点重合",int(Kind::PointCoincidence));
            for(int i=int(Kind::Width);i<=int(Kind::EqualSpacing);++i)
                kindCombo->addItem(MxGeo::advancedMateLabel(Kind(i)),i);
            kindCombo->setMaxVisibleItems(20);
            auto picker=[&](const QString& id,const QString& prompt) {
                auto* pick=new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll,false,false,false,sec);
                pick->setObjectName(id);pick->bindSceneSelection(&sel);pick->setPromptText(prompt);
                return pick;
            };
            auto* movPick=picker("mate_moving","选择几何");
            auto* refPick=picker("mate_reference","选择几何");
            auto* second=picker("mate_moving_second","选择另一外侧面");
            auto* end=picker("mate_reference_second","选择另一内侧面");
            auto* pivot=picker("mate_third","选择平面");
            auto* leftLabel=new PanelLabel("移动件");
            auto* rightLabel=new PanelLabel("参考件");
            auto* endLabel=new PanelLabel("另一内侧");
            auto* pivotLabel=new PanelLabel("对称面");
            auto* swap=new QPushButton("交换移动件与参考件",sec);
            swap->setObjectName("mate_swap");
            auto* refDatumCombo=new QComboBox(sec);
            refDatumCombo->setObjectName("mate_datum");
            refDatumCombo->addItem("零件几何",0);
            for(const auto& d:doc.datums()) refDatumCombo->addItem(d.name,int(d.datumId));
            sec->addRow("方式",kindCombo);
            sec->addRow(leftLabel,movPick);
            sec->addRow("另一外面",second);
            sec->addRow("基准",refDatumCombo);
            sec->addRow(rightLabel,refPick);
            sec->addRow(endLabel,end);
            sec->addRow(pivotLabel,pivot);
            sec->addRow(swap);
            auto* continuous=new QCheckBox("连续装配",sec);continuous->setObjectName("mate_continue");
            auto* pattern=new QComboBox(sec);pattern->setObjectName("mate_pattern");
            pattern->addItems({"沿用参考件","链式接续"});
            pattern->setToolTip("单击应用后，沿用原参考几何，或以上一次的移动件作为下一个参考。");
            sec->addRow(continuous);sec->addRow("应用后",pattern);
            panel->addSection(sec);
            auto* dims=new MechMainWindow::FoldSection("方向与偏置",panel);
            auto* valEdit=new mCalcLineEdit("0",dims);
            valEdit->setObjectName("mate_offset");valEdit->setUnit("mm");
            auto* flipChk=new QCheckBox("翻转对齐方向",dims);flipChk->setObjectName("mate_flip");
            auto* axial=new QCheckBox("指定轴向偏置",dims);axial->setObjectName("mate_axial");
            axial->setToolTip("以参考轴正向为正。圆边取圆心，柱面取轴段中点。取消勾选可保留当前轴向位置。");
            auto* live=new QCheckBox("预览装配位置",dims);live->setChecked(true);live->setObjectName("mate_preview");
            auto* resLbl=new QLabel(dims);resLbl->setObjectName("mate_diagnosis");
            auto* widthMode=new QComboBox(dims);widthMode->setObjectName("mate_width_mode");
            widthMode->addItem("居中","center");widthMode->addItem("偏置","offset");
            widthMode->addItem("比例","ratio");widthMode->addItem("自由","free");
            auto* ratio=new QDoubleSpinBox(dims);ratio->setObjectName("mate_ratio");
            ratio->setRange(0,100);ratio->setDecimals(4);ratio->setValue(50);ratio->setSuffix(" %");
            ratio->setToolTip("第一侧间隙占总间隙的百分比。");
            auto* low=new mCalcLineEdit("0",dims);auto* high=new mCalcLineEdit("10",dims);
            low->setObjectName("mate_min");high->setObjectName("mate_max");
            auto* lock=new QCheckBox("锁定旋转",dims);lock->setObjectName("mate_lock_rotation");
            auto* inside=new QCheckBox("内切",dims);inside->setObjectName("mate_internal");
            auto* numberLabel=new PanelLabel("偏置");
            dims->addRow("宽度定位",widthMode);dims->addRow("间隙比例",ratio);
            dims->addRow("下限",low);dims->addRow("上限",high);
            dims->addRow(lock);dims->addRow(axial);dims->addRow(numberLabel,valEdit);
            dims->addRow(inside);dims->addRow(flipChk);dims->addRow(live);
            dims->addRow(resLbl);panel->addSection(dims);
            auto targetKind=[=] {
                if(kindCombo->currentData().toInt()!=-1) return Kind(kindCombo->currentData().toInt());
                const auto& hits=movPick->hits().empty() && !refDatumCombo->currentData().toInt()?refPick->hits():movPick->hits();
                const auto f=hits.empty()?Feature{}:mateFeature(mainWin->assemblyDocument(),hits.front());
                if(f.kind==Tag::Sphere || (!hits.empty() && hits.front().topoKind==MxGeo::TopoKind::Vertex))
                    return Kind::PointCoincidence;
                return f.hasInferredAxis() || f.kind==Tag::LineEdge ?Kind::Concentric:Kind::TouchAlign;
            };
            auto validGeometry=[=](const MxTopoPickRowWidget* pick,Kind k) {
                return !pick->hits().empty() && validMateSupport(mainWin->assemblyDocument(),pick->hits().front(),k);
            };
            auto fixedReference=std::make_shared<MxGeo::SmartPickHit>();
            auto picked=[](const MxTopoPickRowWidget* field){return field->hits().empty()?MxGeo::SmartPickHit{}:field->hits().front();};
            auto nearest=std::make_shared<bool>(!editing);
            auto needsOuter=[=]{
                return targetKind()==Kind::Width && mateFeature(mainWin->assemblyDocument(),picked(movPick)).kind==Tag::Plane;
            };
            auto buildDraftMate=[=](MxGeo::AssemblyMateConstraint& draft)->bool {
                const auto mk=targetKind();
                const bool fix=mk==Kind::FixComponent;
                const uint32_t did=fix?0:uint32_t(refDatumCombo->currentData().toInt());
                auto reject=[=](QString reason){
                    dims->setRowVisible(resLbl,!reason.isEmpty());
                    mateStatus(resLbl,reason,true);
                    return false;
                };
                if(movPick->hits().empty())return reject({});
                const auto& model=mainWin->assemblyDocument();
                const auto moving=movPick->hits().front();
                const auto label=mateOccurrence(model,moving.instanceNodeId);
                const bool plane=mk==Kind::TouchAlign || mk==Kind::DistanceOffset;
                const QString hint=mk==Kind::PointCoincidence?"请选择顶点、球面或圆边。":mk==Kind::Concentric?"请选圆柱面、圆边或直线边。":plane?"请选平面。":"请选平面、轴面或直线边。";
                if(!AssemblyScope::contains(model,scope,moving.instanceNodeId))
                    return reject("该零件不在当前装配内。请双击上层装配后再选择。");
                if(mk>=Kind::Width) {
                    using namespace AdvancedMate;
                    if(AssemblyScope::fixation(model,moving.instanceNodeId) && !editing)return reject("移动件已固定，请选择其他零件。");
                    const bool datum=did && usesReferenceDatum(mk);
                    const auto b=datum?Hit{}:picked(refPick);
                    const auto c=needsOuter()?picked(second):third(mk) && !did?picked(pivot):Hit{};
                    const auto e=secondPart(mk)?picked(end):Hit{};
                    if(!supported(model,mk,moving,true))return reject("请按移动件提示选择合适的几何。");
                    if((!datum && !b.isValid()) || ((needsOuter() || (third(mk) && !did)) && !c.isValid()) ||
                       (secondPart(mk) && !e.isValid()))return reject({});
                    for(const auto& h:{b,c,e})if(h.isValid() && !AssemblyScope::contains(model,scope,h.instanceNodeId))
                        return reject("选中的几何超出当前装配，请激活共同的上层装配。");
                    Options options;options.datum=did;options.flip=flipChk->isChecked();options.internal=inside->isChecked();
                    if(mk==Kind::Width) {
                        options.mode=widthMode->currentData().toString();
                        if(options.mode=="offset" && !valEdit->isValid())return reject("请输入有效的偏置长度。");
                        if(options.mode=="offset")options.value=valEdit->value();
                        if(options.mode=="ratio")options.value=ratio->value()/100.;
                    }
                    if(mk==Kind::DistanceRange || mk==Kind::AngleRange) {
                        if(!low->isValid() || !high->isValid())return reject("请检查上下限数值和单位。");
                        options.lo=low->value();options.hi=high->value();
                        if(options.lo>options.hi)return reject("下限不能大于上限。");
                    }
                    QString error;
                    if(!AdvancedMate::build(model,mk,moving,b,c,e,options,draft,error))return reject(error);
                    if(editing) {
                        draft.mateId=edit.mateId;draft.name=edit.name;draft.suppressed=!enabled->isChecked();
                        if(mk==Kind::RigidGroup && draft.movingNodeId==edit.movingNodeId && draft.referenceNodeId==edit.referenceNodeId)
                            draft.parameters=edit.parameters;
                    }
                    if(*nearest && (mk==Kind::Width || mk==Kind::SlotMate || mk==Kind::Tangent)) {
                        const auto& tr=model.node(draft.movingNodeId)->worldTransform;
                        const auto* ref=model.node(draft.referenceNodeId);
                        const auto r=ref?ref->worldTransform:QMatrix4x4{};
                        const auto u=tr.mapVector(draft.movingLocalAxis),v=r.mapVector(draft.referenceLocalAxis);
                        bool opposite=QVector3D::dotProduct(u,v)<0;
                        if(mk==Kind::Tangent && draft.parameters["tangentKind"]!="cylinderCylinder") {
                            const auto delta=tr.map(draft.movingLocalPoint)-r.map(draft.referenceLocalPoint);
                            opposite=draft.parameters["reverseRoles"].toBool()?QVector3D::dotProduct(-delta,u)<0:QVector3D::dotProduct(delta,v)<0;
                        }
                        const QSignalBlocker blocker(flipChk);
                        flipChk->setChecked(opposite);draft.flipAlignment=opposite;*nearest=false;
                    }
                    return true;
                }
                if(!validGeometry(movPick,mk)) return reject(label+"\n"+hint);
                if(AssemblyScope::fixation(model,moving.instanceNodeId))
                    return reject(label+" 已固定，请先解除固定。");
                MxGeo::SmartPickHit ref;
                if(!fix && !did) {
                    if(refPick->hits().empty())return reject({});
                    ref=refPick->hits().front();
                    if(!AssemblyScope::contains(model,scope,ref.instanceNodeId))
                        return reject("参考件不在当前装配内，请激活共同的上层装配。");
                    if(ref.instanceNodeId==moving.instanceNodeId) return reject("两个图元属于同一零件，请重新选择参考件。");
                    if(!validGeometry(refPick,mk))return reject("参考件不适用。"+hint);
                }
                const bool axialOffset=mk==Kind::Concentric && axial->isChecked();
                const bool needsValue=axialOffset || mk==Kind::DistanceOffset || mk==Kind::Angle;
                if(needsValue && !valEdit->isValid())return reject("检查数值和单位。长度可输入 1.2 cm，角度可输入 30°。");
                if(mk==Kind::Angle && (valEdit->value()<0 || valEdit->value()>180))return reject("夹角范围为 0° 至 180°。");
                draft=model.makeMateFromPicks(mk,moving,ref,did,needsValue?valEdit->value():0.,
                    !fix && mk!=Kind::PointCoincidence && mk!=Kind::Perpendicular && flipChk->isChecked());
                draft.axialOffsetEnabled=axialOffset;
                if(mk==Kind::Concentric && lock->isChecked() && !AdvancedMate::lock(model,draft))
                    return reject("锁转参考已失效，请重新选择。");
                return true;
            };
            auto refreshLiveMatePreview=[=] {
                restorePreviewPose();
                mainWin->sceneSelection().featurePreview.clear();
                mainWin->sceneSelection().hoveredHit={};
                MxRender::MxBgfxContext::instance().requestFrame();
                panel->okButton()->setEnabled(false);
                panel->applyButton()->setEnabled(false);
                MxGeo::AssemblyMateConstraint draft;
                if(!buildDraftMate(draft))return;
                dims->setRowVisible(resLbl,true);
                auto& model=mainWin->assemblyDocument();
                // Solve the complete constraint set in isolation so the preview and OK have identical conflict handling.
                auto simulated=model;
                QString why;
                if(!(editing?simulated.updateAssemblyMate(edit.mateId,draft,why):bool(simulated.addAssemblyMate(draft,why)))) { mateStatus(resLbl,why,true);return; }
                const auto point=draft.movingLocalPoint;
                const auto delta=simulated.node(draft.movingNodeId)->worldTransform.map(point)-
                                 model.node(draft.movingNodeId)->worldTransform.map(point);
                const bool temporary=mode->currentIndex()==1;
                const auto freedom=temporary?model.assemblyFreedom(draft.movingNodeId):simulated.assemblyFreedom(draft.movingNodeId);
                auto pose=simulated.capturePositions();
                QStringList moved;
                for(const auto& n:simulated.nodes()) {
                    if(!n.isSubAssembly && n.nodeId!=draft.movingNodeId &&
                       n.worldTransform!=model.node(n.nodeId)->worldTransform)
                        moved<<mateOccurrence(model,n.nodeId);
                }
                pose.mates=originalPositions->mates;
                if(live->isChecked()) {
                    model.restorePositions(pose); *previewing=true;
                    if(draft.kind<Kind::Width || !flipChk->isHidden())mateHandle(mainWin,draft,flipChk,valEdit);
                }
                QString result;
                if(draft.kind!=Kind::FixComponent) {
                    result+=(kindCombo->currentData().toInt()==-1?
                        QString(draft.kind==Kind::Concentric?"同轴":draft.kind==Kind::PointCoincidence?"点重合":"贴合"):kindCombo->currentText());
                    if(draft.axialOffsetEnabled) result+=QString("   轴向 %1 mm").arg(draft.offsetOrAngle);
                    result+=AdvancedMate::gaps(simulated,draft);
                    if(!draft.suppressed)result+="\n"+mateMovement(delta);else result+="\n已抑制";
                } else result="固定";
                if(!moved.isEmpty())result+="\n随动  "+moved.mid(0,3).join("、")+
                    (moved.size()>3?QString(" 等 %1 件").arg(moved.size()):QString());
                if(temporary)result+="\n临时吸附";
                result+="\n"+freedom;
                mateStatus(resLbl,result);
                panel->okButton()->setEnabled(true);
                panel->applyButton()->setEnabled(true);
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            auto savedNumber=std::make_shared<std::pair<double,double>>(0.,45.);
            auto wasAngle=std::make_shared<bool>(false);
            auto syncMateRows=[=] {
                // 固定件只能作参考。交换控件的实际内容，使预览、翻向和提交使用同一选择。
                auto& assembly=mainWin->assemblyDocument();
                if(targetKind()<Kind::Width && targetKind()!=Kind::FixComponent && !refDatumCombo->currentData().toInt() &&
                   !movPick->hits().empty() && AssemblyScope::fixation(assembly,movPick->hits().front().instanceNodeId) &&
                   (refPick->hits().empty() || !AssemblyScope::fixation(assembly,refPick->hits().front().instanceNodeId))) {
                    const auto first=movPick->hits();
                    movPick->setHits(refPick->hits(),&assembly,false);
                    refPick->setHits(first,&assembly,false);
                    if(movPick->hits().empty())movPick->activatePick();
                }
                const auto k=targetKind();
                const bool fix=k==Kind::FixComponent,axis=k==Kind::Concentric,angle=k==Kind::Angle;
                if(fix)mode->setCurrentIndex(0);
                mode->setEnabled(!fix);
                const bool advanced=k>=Kind::Width,width=k==Kind::Width,slot=k==Kind::SlotMate;
                const bool range=k==Kind::DistanceRange || k==Kind::AngleRange;
                const bool third=AdvancedMate::third(k);
                const bool datumAllowed=!fix && (!advanced || third || AdvancedMate::usesReferenceDatum(k));
                if(!datumAllowed){const QSignalBlocker block(refDatumCombo);refDatumCombo->setCurrentIndex(0);}
                const bool datum=refDatumCombo->currentData().toInt()!=0;
                const bool needsRef=!fix && (!datum || third);
                leftLabel->setText(width?"插入件":slot?"销轴":k==Kind::EqualSpacing?"中间点":k==Kind::Symmetry?"移动点":
                                   k==Kind::PointOnLine || k==Kind::PointOnPlane || k==Kind::DistanceRange?"移动点":
                                   k==Kind::LineOnPlane?"移动线":"移动件");
                rightLabel->setText(width?"槽内面一":slot?"槽端一":k==Kind::EqualSpacing?"起点":k==Kind::Symmetry?"参考点":
                                    k==Kind::PointOnPlane || k==Kind::LineOnPlane || k==Kind::DistanceRange?"参考面":
                                    k==Kind::PointOnLine?"参考线":"参考件");
                endLabel->setText(slot?"槽端二":"槽内面二");pivotLabel->setText(k==Kind::Symmetry?"对称面":"终点");
                movPick->setPromptText(width?"选外侧面、轴或点":slot?"选圆柱或圆边":k==Kind::Tangent?"选圆柱、平面或球面":
                    k==Kind::PointOnLine || k==Kind::PointOnPlane || k==Kind::DistanceRange || third?"选顶点或圆心":
                    k==Kind::LineOnPlane?"选直边或轴线":k==Kind::FrameAlign?"选面、轴或零件":"选择几何");
                refPick->setPromptText(width?"选第一内侧面":slot?"选第一端圆弧":third?"选参考点":"选择几何");
                end->setPromptText(slot?"选另一端圆弧":"选另一内侧面");
                pivot->setPromptText(k==Kind::Symmetry?"选对称面":"选另一端点");
                sec->setRowVisible(second,needsOuter());sec->setRowVisible(end,width || slot);
                sec->setRowVisible(pivot,third && !datum);
                if(!needsOuter())second->deactivatePick();
                if(!width && !slot)end->deactivatePick();
                if(!third || datum)pivot->deactivatePick();
                sec->setRowVisible(continuous,!fix && !editing);
                sec->setRowVisible(pattern,continuous->isChecked() && !fix && !datum && !advanced);
                *fixedReference=needsRef && movPick->hits().empty() && !refPick->hits().empty() &&
                    AssemblyScope::fixation(assembly,refPick->primaryNodeId()) ?
                    refPick->hits().front() : MxGeo::SmartPickHit{};
                sec->setRowVisible(refDatumCombo,datumAllowed && refDatumCombo->count()>1);
                sec->setRowVisible(refPick,needsRef);
                sec->setRowVisible(swap,needsRef && (!advanced || k==Kind::Tangent || k==Kind::RigidGroup || k==Kind::FrameAlign || k==Kind::Symmetry || k==Kind::AngleRange));
                swap->setEnabled(!movPick->hits().empty() && !refPick->hits().empty() &&
                    !AssemblyScope::fixation(assembly,refPick->hits().front().instanceNodeId));
                dims->setRowVisible(axial,axis);dims->setRowVisible(lock,axis);
                dims->setRowVisible(widthMode,width);dims->setRowVisible(ratio,width && widthMode->currentData().toString()=="ratio");
                dims->setRowVisible(low,range);dims->setRowVisible(high,range);
                if(range){low->setUnit(k==Kind::AngleRange?"°":"mm");high->setUnit(k==Kind::AngleRange?"°":"mm");}
                dims->setRowVisible(inside,k==Kind::Tangent && mateFeature(assembly,picked(movPick)).kind==Tag::Cylinder &&
                                    mateFeature(assembly,picked(refPick)).kind==Tag::Cylinder && !datum);
                numberLabel->setText(angle?"夹角":"偏置");
                dims->setRowVisible(valEdit,angle || k==Kind::DistanceOffset || (axis && axial->isChecked()) ||
                                    (width && widthMode->currentData().toString()=="offset"));
                const bool orient=advanced?(slot || needsOuter() || k==Kind::Tangent || k==Kind::FrameAlign || k==Kind::AngleRange):
                    (!fix && k!=Kind::PointCoincidence && k!=Kind::Perpendicular);
                dims->setRowVisible(flipChk,orient);dims->setRowVisible(live,!fix);
                if(angle!=*wasAngle) {
                    if(valEdit->isValid()) (*wasAngle?savedNumber->second:savedNumber->first)=valEdit->value();
                    valEdit->setUnit(angle?"°":"mm");
                    valEdit->setValue(angle?savedNumber->second:savedNumber->first);
                    *wasAngle=angle;
                }
                if(!needsRef)refPick->deactivatePick();
                refreshLiveMatePreview();
            };
            QObject::connect(axial,&QCheckBox::toggled,panel,syncMateRows);
            QObject::connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),panel,syncMateRows);
            QObject::connect(continuous,&QCheckBox::toggled,panel,syncMateRows);
            auto advance=[=] {
                if(targetKind()<Kind::Width)return;
                for(auto* row:{movPick,second,refPick,end,pivot})if(!row->isHidden() && row->hits().empty()){
                    row->activatePick();return;
                }
            };
            auto advancedPick=[=](MxTopoPickRowWidget* field) {
                using namespace AdvancedMate;
                const auto k=targetKind();
                const auto hit=picked(field);
                const auto& model=mainWin->assemblyDocument();
                auto reject=[&](const QString& reason){
                    field->clearHits(false);
                    syncMateRows();field->activatePick();
                    dims->setRowVisible(resLbl,true);mateStatus(resLbl,reason,true);
                };
                const bool moving=field==movPick;
                if(k==Kind::Width || k==Kind::SlotMate) {
                    auto* extraRow=moving?second:end;
                    if((moving || field==refPick) && (picked(extraRow).instanceNodeId!=hit.instanceNodeId ||
                       (moving && !needsOuter())))extraRow->clearHits(false);
                }
                if(hit.isValid()) {
                    if(moving && AssemblyScope::fixation(model,hit.instanceNodeId) && !editing)
                        return reject("该零件已固定，请选择可移动的零件。");
                    if(!AssemblyScope::contains(model,scope,hit.instanceNodeId))
                        return reject("该零件不在当前装配内，请激活共同的上层装配。");
                    if((moving || field==refPick) && picked(movPick).instanceNodeId==picked(refPick).instanceNodeId)
                        return reject("两处几何属于同一零件，请更换其中一件。");
                    if((moving || field==refPick) && !supported(model,k,hit,moving))
                        return reject(k==Kind::SlotMate?"请选择圆边或圆柱面。":k==Kind::Width && !moving?
                                      "请选槽的内侧平面。":"请按当前配合需要重新选择几何。");
                    if(k==Kind::Width && (field==second || field==end)){
                        const auto first=picked(field==second?movPick:refPick);
                        const auto a=feature(model,first),b=feature(model,hit);
                        if(hit.instanceNodeId!=first.instanceNodeId || b.kind!=Tag::Plane || a.kind!=Tag::Plane ||
                           V::crossProduct(a.axis,b.axis).length()>1.e-5f ||
                           std::abs(V::dotProduct(b.origin-a.origin,a.axis))<1.e-6f)
                            return reject("请选择同一零件上平行且不重合的另一侧面。");
                    }
                    if(field==end && k==Kind::SlotMate && (!circular(feature(model,hit)) ||
                       hit.instanceNodeId!=picked(refPick).instanceNodeId || hit==picked(refPick)))
                        return reject("请选同一槽件另一端的圆弧或圆柱面。");
                    if(field==pivot && k==Kind::Symmetry && feature(model,hit).kind!=Tag::Plane)
                        return reject("请选择对称平面，或在基准中选择一个平面。");
                }
                *nearest=true;syncMateRows();advance();
            };
            QObject::connect(kindCombo,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=]{
                *nearest=true;
                second->clearHits(false);pivot->clearHits(false);end->clearHits(false);
                {const QSignalBlocker block(refDatumCombo);refDatumCombo->setCurrentIndex(0);}
                syncMateRows();advance();
            });
            QObject::connect(widthMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,syncMateRows);
            QObject::connect(ratio,qOverload<double>(&QDoubleSpinBox::valueChanged),panel,refreshLiveMatePreview);
            for(auto* check:{enabled,lock,inside})QObject::connect(check,&QCheckBox::toggled,panel,refreshLiveMatePreview);
            for(auto* editValue:{low,high})watchMateValue(editValue,panel,refreshLiveMatePreview);
            for(auto* row:{second,pivot,end})QObject::connect(row,&MxTopoPickRowWidget::hitsChanged,panel,[=]{
                advancedPick(row);
            });
            QObject::connect(refDatumCombo,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=]{
                *nearest=true;syncMateRows();advance();
            });
            QObject::connect(live,&QCheckBox::toggled,panel,refreshLiveMatePreview);
            QObject::connect(flipChk,&QCheckBox::toggled,panel,refreshLiveMatePreview);
            QObject::connect(movPick,&MxTopoPickRowWidget::hitsChanged,panel,[=] {
                if(targetKind()>=Kind::Width){advancedPick(movPick);return;}
                syncMateRows();
                if(targetKind()!=Kind::FixComponent && !refDatumCombo->currentData().toInt() &&
                   validGeometry(movPick,targetKind()) && refPick->hits().empty()) refPick->activatePick();
            });
            QObject::connect(refPick,&MxTopoPickRowWidget::hitsChanged,panel,[=] {
                if(targetKind()>=Kind::Width){advancedPick(refPick);return;}
                auto& assembly=mainWin->assemblyDocument();
                // 首选固定件后，即使用户手动点了第二行，下一次拾取活动零件仍应补齐移动件。
                // 选另一固定面可直接替换参考，清空该行则释放原参考。
                if(fixedReference->isValid() && movPick->hits().empty() && !refPick->hits().empty() &&
                   !AssemblyScope::fixation(assembly,refPick->primaryNodeId())) {
                    movPick->setHits(refPick->hits(),&assembly,false);
                    refPick->setHits({*fixedReference},&assembly,false);
                    movPick->activatePick();
                }
                syncMateRows();
                if(fixedReference->isValid())movPick->activatePick();
            });
            QObject::connect(swap,&QPushButton::clicked,panel,[=] {
                restorePreviewPose();
                const auto first=movPick->hits();
                movPick->setHits(refPick->hits(),&mainWin->assemblyDocument(),false);
                refPick->setHits(first,&mainWin->assemblyDocument(),false);
                syncMateRows();
            });
            watchMateValue(valEdit,panel,refreshLiveMatePreview);
            if(editing) {
                const QSignalBlocker b0(kindCombo),b1(widthMode),b2(ratio),b3(flipChk),b4(inside),b5(refDatumCombo);
                kindCombo->setCurrentIndex(kindCombo->findData(int(edit.kind)));kindCombo->setEnabled(false);
                widthMode->setCurrentIndex(std::max(0,widthMode->findData(edit.parameters.value("widthMode").toString())));
                valEdit->setValue(edit.offsetOrAngle);ratio->setValue(edit.offsetOrAngle*100.);
                low->setValue(edit.parameters.value("min").toDouble());high->setValue(edit.parameters.value("max").toDouble());
                inside->setChecked(edit.parameters.value("internal").toBool());flipChk->setChecked(edit.flipAlignment);
                refDatumCombo->setCurrentIndex(std::max(0,refDatumCombo->findData(edit.parameters.value("thirdDatum").toInt(int(edit.referenceDatumId)))));
                auto restore=[&](MxTopoPickRowWidget* w,QString prefix){
                    const auto hit=AdvancedMate::restore(doc,edit,prefix);
                    if(hit.isValid())w->setHits({hit},&doc,false);
                };
                restore(movPick,"moving");restore(refPick,"reference");restore(second,"movingSecond");
                restore(end,"referenceSecond");restore(pivot,"third");
            } else {
                if(!selected.empty()) movPick->setHits({selected.front()},&doc,false);
                if(selected.size()==2) refPick->setHits({selected.back()},&doc,false);
            }
            syncMateRows();
            if(!editing){
                if(!validGeometry(movPick,targetKind()))movPick->activatePick();
                else if(refPick->hits().empty() && targetKind()!=Kind::FixComponent)refPick->activatePick();
            }

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                restorePreviewPose();
                MxGeo::AssemblyMateConstraint draft;
                if (!buildDraftMate(draft))
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("装配配合定位"), QStringLiteral("请检查运动组件、参考目标和偏置或夹角的单位。"));
                    return false;
                }
                const auto before = mainWin->assemblyDocument().capturePositions();
                QString err;
                const uint32_t mateId=editing?(mainWin->assemblyDocument().updateAssemblyMate(edit.mateId,draft,err)?edit.mateId:0):
                    mainWin->assemblyDocument().addAssemblyMate(draft,err);
                if (mateId == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("装配配合定位"), err);
                    return false;
                }
                auto after = mainWin->assemblyDocument().capturePositions();
                const bool temporary=mode->currentIndex()==1;
                const QString mName = temporary?"临时吸附":mainWin->assemblyDocument().assemblyMate(mateId)->name;
                if(temporary)after.mates=before.mates;
                auto restore = [mainWin](const MxGeo::AssemblyPositionSnapshot& state) {
                    mainWin->assemblyDocument().restorePositions(state);
                    mainWin->refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                };
                mainWin->undoStack().push(temporary?mName:(editing?QStringLiteral("修改%1"):QStringLiteral("添加%1")).arg(mName),
                    [restore, after] { restore(after); }, [restore, before] { restore(before); });

                *originalPositions=after;
                const bool retain=!isOk && continuous->isChecked() && draft.kind!=Kind::FixComponent;
                if(editing){finishRefresh("已修改 "+mName);return true;}
                if(retain && draft.kind<Kind::Width && pattern->currentIndex()==1 && !draft.referenceDatumId)
                    refPick->setHits(movPick->hits(),&mainWin->assemblyDocument(),false);
                movPick->clearHits(false);
                second->clearHits(false);*nearest=true;
                if(!retain){refPick->clearHits(false);end->clearHits(false);pivot->clearHits(false);}
                syncMateRows();
                finishRefresh(QStringLiteral("[装配配合] 已应用 %1").arg(mName));
                if (!isOk)
                    movPick->activatePick();
                return true;
            });

            mainWin->setMainWidget(panel);
            mainWin->activatePanelDock();
            return panel;
        }

        return nullptr;
    }

    // =========================================================================
    // 10. 模型树双击：原位编辑独立基准图元面板
    // =========================================================================
    MxActionPanelFrame* openEditDatumObjectPanel(MxMainWindow* mainWin, uint32_t datumId)
    {
        if (!mainWin)
            return nullptr;
        const MxGeo::DatumObject* origPtr = mainWin->assemblyDocument().datum(datumId);
        if (!origPtr)
            return nullptr;
        const MxGeo::DatumObject orig = *origPtr;

        mainWin->unEditInfoWindow();
        auto* panel = new MxActionPanelFrame(QStringLiteral("编辑基准：%1").arg(orig.name), false);
        auto committed = std::make_shared<bool>(false);
        panel->setTeardownCallback([mainWin, datumId, orig, committed] {
            if (!*committed)
            {
                mainWin->assemblyDocument().updateDatumObject(datumId, orig);
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("基准位姿与显示尺寸"), panel);
        auto* shiftEdit = new mCalcLineEdit(QStringLiteral("0.0"), sec); shiftEdit->setUnit(QStringLiteral("mm"));
        auto* sizeEdit  = new mCalcLineEdit(QString::number(orig.halfWidthMm), sec); sizeEdit->setUnit(QStringLiteral("mm"));

        sec->addRow(QStringLiteral("沿法向/轴微调:"), shiftEdit);
        sec->addRow(QStringLiteral("显示半宽:"), sizeEdit);
        panel->addSection(sec);

        auto applyLive = [=] {
            MxGeo::DatumObject cur = orig;
            cur.originWorld = orig.originWorld + orig.normalOrAxis.normalized() * static_cast<float>(shiftEdit->value());
            cur.offsetMm = orig.offsetMm + shiftEdit->value();
            cur.halfWidthMm = static_cast<float>(std::clamp(sizeEdit->value(), 20.0, 600.0));
            cur.halfHeightMm = cur.halfWidthMm * 0.76f;
            mainWin->assemblyDocument().updateDatumObject(datumId, cur);
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        QObject::connect(shiftEdit, &QLineEdit::editingFinished, panel, applyLive);
        QObject::connect(sizeEdit,  &QLineEdit::editingFinished, panel, applyLive);

        panel->setCommitCallbacks([=](bool) -> bool {
            applyLive();
            *committed = true;
            const MxGeo::DatumObject after = *mainWin->assemblyDocument().datum(datumId);
            mainWin->undoStack().push(
                QStringLiteral("编辑基准: %1").arg(after.name),
                [mainWin, datumId, after] {
                    mainWin->assemblyDocument().updateDatumObject(datumId, after);
                    mainWin->refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mainWin, datumId, orig] {
                    mainWin->assemblyDocument().updateDatumObject(datumId, orig);
                    mainWin->refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
            mainWin->refreshAssemblyTree();
            mainWin->appendLog(QStringLiteral("[基准编辑] 已更新 %1").arg(after.name));
            return true;
        });

        mainWin->setMainWidget(panel);
        mainWin->activatePanelDock();
        return panel;
    }

    // =========================================================================
    // 11. 模型树双击：参数化特征历史树节点原位回溯重参 + 下游全链自动重算面板
    // =========================================================================
    MxActionPanelFrame* openEditFeatureRecordPanel(MxMainWindow* mainWin, uint32_t featureId)
    {
        if (!mainWin)
            return nullptr;
        uint32_t ownerNodeId = 0;
        const MxGeo::PartFeatureRecord* recPtr = mainWin->assemblyDocument().findFeatureRecord(featureId, &ownerNodeId);
        if (!recPtr || ownerNodeId == 0)
            return nullptr;

        const MxGeo::PartFeatureRecord origRec = *recPtr;
        const auto* ownerNode = mainWin->assemblyDocument().node(ownerNodeId);
        const uint32_t beforePartProtoId = ownerNode ? ownerNode->protoId : 0u;

        mainWin->unEditInfoWindow();
        auto* panel = new MxActionPanelFrame(QStringLiteral("编辑特征：%1").arg(origRec.name), false);
        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("特征参数"), panel);


        mCalcLineEdit* e1 = nullptr;
        mCalcLineEdit* e2 = nullptr;
        mCalcLineEdit* e3 = nullptr;
        QCheckBox* chkA = nullptr;

        auto makeCalc = [&](double v, const QString& unit) {
            auto* w = new mCalcLineEdit(QString::number(v, 'g', 6), sec);
            if (!unit.isEmpty()) w->setUnit(unit);
            return w;
        };

        switch (origRec.kind)
        {
        case MxGeo::FeatureRecordKind::Extrude:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            e2 = makeCalc(origRec.p2, QStringLiteral("mm"));
            e3 = makeCalc(origRec.p3, QStringLiteral("°"));
            chkA = new QCheckBox(QStringLiteral("对称双向拉伸"), sec); chkA->setChecked(origRec.flagA);
            sec->addRow(QStringLiteral("拉伸深度:"), e1);
            sec->addRow(QStringLiteral("起始偏移:"), e2);
            sec->addRow(QStringLiteral("拔模斜度:"), e3);
            sec->addRow(chkA);
            break;
        case MxGeo::FeatureRecordKind::Revolve:
            e1 = makeCalc(origRec.p1, QStringLiteral("°"));
            e2 = makeCalc(origRec.p2, QStringLiteral("°"));
            sec->addRow(QStringLiteral("旋转扫掠角:"), e1);
            sec->addRow(QStringLiteral("起始角度:"),   e2);
            break;
        case MxGeo::FeatureRecordKind::Hole:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            e2 = makeCalc(origRec.p2, QStringLiteral("mm"));
            chkA = new QCheckBox(QStringLiteral("贯通全部实体"), sec); chkA->setChecked(origRec.flagB);
            sec->addRow(QStringLiteral("主孔直径 Ø:"), e1);
            sec->addRow(QStringLiteral("盲孔深度 H:"), e2);
            sec->addRow(chkA);
            break;
        case MxGeo::FeatureRecordKind::EdgeFillet:
        case MxGeo::FeatureRecordKind::FaceBlend:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            sec->addRow(QStringLiteral("圆角半径 R:"), e1);
            break;
        case MxGeo::FeatureRecordKind::VarRadiusFillet:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            e2 = makeCalc(origRec.p2, QStringLiteral("mm"));
            e3 = makeCalc(origRec.p3, QStringLiteral("mm"));
            chkA = new QCheckBox(QStringLiteral("启用中点控制半径"), sec); chkA->setChecked(origRec.flagA);
            sec->addRow(QStringLiteral("起始半径 R1:"), e1);
            sec->addRow(QStringLiteral("终止半径 R2:"), e2);
            sec->addRow(chkA);
            sec->addRow(QStringLiteral("中点半径 Rm:"), e3);
            break;
        case MxGeo::FeatureRecordKind::EdgeChamfer:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            e2 = makeCalc(origRec.p2, (origRec.modeA == int(MxGeo::ChamferMode::OffsetAndAngle)) ? QStringLiteral("°") : QStringLiteral("mm"));
            sec->addRow(QStringLiteral("倒角距离 D1:"), e1);
            sec->addRow(QStringLiteral("距离2 / 角度:"), e2);
            break;
        case MxGeo::FeatureRecordKind::ShellHollow:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            sec->addRow(QStringLiteral("抽壳壁厚 T:"), e1);
            break;
        case MxGeo::FeatureRecordKind::DraftFaces:
            e1 = makeCalc(origRec.p1, QStringLiteral("°"));
            sec->addRow(QStringLiteral("拔模斜度:"), e1);
            break;
        case MxGeo::FeatureRecordKind::OffsetThicken:
        case MxGeo::FeatureRecordKind::ExtendSheet:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            sec->addRow(QStringLiteral("偏置/延伸量:"), e1);
            break;
        case MxGeo::FeatureRecordKind::Rib:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            sec->addRow(QStringLiteral("对称筋厚 T:"), e1);
            break;
        case MxGeo::FeatureRecordKind::Thread:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            e2 = makeCalc(origRec.p2, QStringLiteral("mm"));
            chkA = new QCheckBox(QStringLiteral("左旋反扣螺纹"), sec); chkA->setChecked(origRec.flagA);
            sec->addRow(QStringLiteral("螺距 P:"),     e1);
            sec->addRow(QStringLiteral("有效长度 L:"), e2);
            sec->addRow(chkA);
            break;
        case MxGeo::FeatureRecordKind::SweptSection:
            e2 = makeCalc(origRec.p2, QStringLiteral("°"));
            e3 = makeCalc((origRec.p3 > 0.05) ? origRec.p3 : 1.0, QString());
            sec->addRow(QStringLiteral("总扭转角:"),   e2);
            sec->addRow(QStringLiteral("末端缩放比:"), e3);
            break;
        case MxGeo::FeatureRecordKind::TrimBodyOrSheet:
            chkA = new QCheckBox(QStringLiteral("翻转保留侧"), sec); chkA->setChecked(origRec.flagA);
            sec->addRow(chkA);
            break;
        default:
            e1 = makeCalc(origRec.p1, QStringLiteral("mm"));
            sec->addRow(QStringLiteral("主尺寸参数:"), e1);
            break;
        }
        panel->addSection(sec);

        panel->setCommitCallbacks([=](bool) -> bool {
            MxGeo::PartFeatureRecord upd = origRec;
            if (e1) upd.p1 = e1->value();
            if (e2) upd.p2 = e2->value();
            if (e3) upd.p3 = e3->value();
            if (chkA)
            {
                if (origRec.kind == MxGeo::FeatureRecordKind::Hole)
                    upd.flagB = chkA->isChecked();
                else
                    upd.flagA = chkA->isChecked();
            }

            MxGeo::MxAssemblyDocument scratchDoc = mainWin->assemblyDocument();
            const auto sketchResolver = makeSessionSketchResolver(mainWin);
            QString err;
            AsyncTaskOptions replayOpts;
            replayOpts.title = QStringLiteral("参数化特征历史树重算");
            replayOpts.initialStage = QStringLiteral("正在后台回溯重算特征 %1 及全部下游依赖特征...").arg(upd.name);
            replayOpts.cancellable = false;
            replayOpts.indeterminate = true;
            replayOpts.parent = mainWin;

            const bool replayOk = runAsyncWithProgress(replayOpts, [&](AsyncTaskContext&) -> bool {
                return scratchDoc.updateFeatureRecordAndReplay(featureId, upd, err, sketchResolver);
            });
            if (!replayOk)
            {
                MechMainWindow::mFramelessMessageBox::warning(mainWin, QStringLiteral("特征历史重算"), err);
                return false;
            }
            mainWin->assemblyDocument() = std::move(scratchDoc);
            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(mainWin->assemblyDocument());

            const auto* nAfter = mainWin->assemblyDocument().node(ownerNodeId);
            const uint32_t afterPartProtoId = nAfter ? nAfter->protoId : 0u;
            mainWin->undoStack().push(
                QStringLiteral("重编辑特征: %1").arg(upd.name),
                [mainWin, featureId, upd, ownerNodeId, afterPartProtoId] {
                    QString e;
                    mainWin->assemblyDocument().updateFeatureRecordAndReplay(featureId, upd, e, makeSessionSketchResolver(mainWin));
                    if (afterPartProtoId != 0)
                        mainWin->assemblyDocument().setNodePrototypeId(ownerNodeId, afterPartProtoId);
                    mainWin->refreshAssemblyTree();
                    mainWin->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [mainWin, featureId, origRec, ownerNodeId, beforePartProtoId] {
                    QString e;
                    mainWin->assemblyDocument().updateFeatureRecordAndReplay(featureId, origRec, e, makeSessionSketchResolver(mainWin));
                    if (beforePartProtoId != 0)
                        mainWin->assemblyDocument().setNodePrototypeId(ownerNodeId, beforePartProtoId);
                    mainWin->refreshAssemblyTree();
                    mainWin->refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });

            mainWin->refreshAssemblyTree();
            mainWin->refreshPropertyAndSemanticPanels();
            mainWin->appendLog(QStringLiteral("[特征历史树重算] 已更新特征 %1 并自动同步重算全部下游特征").arg(upd.name));
            MxRender::MxBgfxContext::instance().requestFrame();
            return true;
        });

        mainWin->setMainWidget(panel);
        mainWin->activatePanelDock();
        return panel;
    }

    // =========================================================================
    // 12. 模型树双击：原位编辑三维装配配合约束面板（实时位姿联动预览）
    // =========================================================================
    MxActionPanelFrame* openEditAssemblyMatePanel(MxMainWindow* mainWin, uint32_t mateId)
    {
        if (!mainWin)
            return nullptr;
        const MxGeo::AssemblyMateConstraint* origPtr = mainWin->assemblyDocument().assemblyMate(mateId);
        if (!origPtr)
            return nullptr;
        const MxGeo::AssemblyMateConstraint orig = *origPtr;
        if(orig.kind>=MxGeo::AssemblyMateKind::Width)return openCadPanel(mainWin,ModelingCommandKind::AssemblyMate,orig);
        mainWin->unEditInfoWindow();
        auto* panel = new MxActionPanelFrame(QStringLiteral("编辑装配配合：%1").arg(orig.name), false);
        panel->setObjectName("mate_edit");
        mainWin->sceneSelection().pickingAssemblyMate=true;
        const auto before = mainWin->assemblyDocument().capturePositions();
        auto committed = std::make_shared<bool>(false);
        panel->setTeardownCallback([mainWin, before, committed] {
            mainWin->sceneSelection().pickingAssemblyMate=false;
            mainWin->sceneSelection().featurePreview.clear();
            MxPickTargetHub::instance().clearActiveReceiver();
            MxRender::MxBgfxContext::instance().requestFrame();
            if (!*committed)
            {
                mainWin->assemblyDocument().restorePositions(before);
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        auto* sec=new MechMainWindow::FoldSection("配合与定位",panel);
        auto* enabled=new QCheckBox("启用配合",sec);
        enabled->setObjectName("mate_enabled");
        enabled->setChecked(!orig.suppressed);
        sec->addRow(enabled);
        const bool concentric=orig.kind==MxGeo::AssemblyMateKind::Concentric;
        const bool angle=orig.kind==MxGeo::AssemblyMateKind::Angle;
        const bool numeric=angle || orig.kind==MxGeo::AssemblyMateKind::DistanceOffset;
        const bool fixed=orig.kind==MxGeo::AssemblyMateKind::FixComponent;
        const auto& model=mainWin->assemblyDocument();
        const auto* moving=model.node(orig.movingNodeId);
        if(!moving){ delete panel;return nullptr; }
        auto* component=new QLabel(mateOccurrence(model,orig.movingNodeId),sec);
        component->setTextFormat(Qt::PlainText);component->setWordWrap(true);
        component->setToolTip(component->text());
        sec->addRow("移动件",component);
        if(!fixed) {
            QString ref=mateOccurrence(model,orig.referenceNodeId);
            if(orig.referenceDatumId) for(const auto& d:model.datums())
                if(d.datumId==orig.referenceDatumId) ref=d.name;
            auto* reference=new QLabel(ref,sec);reference->setWordWrap(true);
            reference->setTextFormat(Qt::PlainText);reference->setToolTip(ref);
            sec->addRow("参考件",reference);
        }
        auto* repair=new QCheckBox("重新选择几何",sec);
        repair->setObjectName("mate_repair");
        auto support=[&](const QString& id,const QString& text) {
            auto* picker=new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll,false,false,false,sec);
            picker->setObjectName(id);picker->setPromptText(text);
            picker->bindSceneSelection(&mainWin->sceneSelection());
            return picker;
        };
        auto* left=support("mate_repick_moving","重选移动几何");
        auto* right=support("mate_repick_reference","重选参考几何");
        if(!fixed) {
            sec->addRow(repair);sec->addRow("移动",left);sec->addRow("参考",right);
            sec->setRowVisible(left,false);sec->setRowVisible(right,false);
        } else {repair->hide();left->hide();right->hide();}
        auto* axial=new QCheckBox("指定轴向偏置",sec);
        axial->setChecked(orig.axialOffsetEnabled);axial->setObjectName("mate_axial");
        if(concentric) sec->addRow(axial);else axial->hide();
        auto* lock=new QCheckBox("锁定旋转",sec);lock->setObjectName("mate_lock_rotation");
        lock->setChecked(orig.parameters.value("lockRotation").toBool());
        if(concentric)sec->addRow(lock);else lock->hide();
        auto* valEdit=new mCalcLineEdit(QString::number(orig.offsetOrAngle,'g',16),sec);
        valEdit->setUnit(angle?"°":"mm");valEdit->setObjectName("mate_offset");
        if(concentric || numeric) {
            sec->addRow(angle?"夹角":"偏置",valEdit);
            sec->setRowVisible(valEdit,numeric || axial->isChecked());
        } else valEdit->hide();
        auto* flipChk=new QCheckBox("翻转对齐方向",sec);
        flipChk->setChecked(orig.flipAlignment);flipChk->setObjectName("mate_flip");
        auto* live=new QCheckBox("预览装配位置",sec);live->setChecked(true);live->setObjectName("mate_preview");
        auto* reset=new QPushButton("恢复修改前的设置",sec);reset->setObjectName("mate_reset");
        if(!fixed) {
            if(orig.kind!=MxGeo::AssemblyMateKind::PointCoincidence && orig.kind!=MxGeo::AssemblyMateKind::Perpendicular)
                sec->addRow(flipChk);
            else flipChk->hide();
            sec->addRow(live);sec->addRow(reset);
        }
        else {flipChk->hide();live->hide();reset->hide();}
        auto* diag=new QLabel(sec);diag->setObjectName("mate_diagnosis");
        sec->addRow(diag);
        panel->addSection(sec);
        auto applyLive=[=](bool commit=false)->bool {
            if(*committed) return false;
            auto& assembly=mainWin->assemblyDocument();
            assembly.restorePositions(before);
            panel->okButton()->setEnabled(false);
            mainWin->sceneSelection().featurePreview.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
            MxGeo::AssemblyMateConstraint upd=orig;
            upd.suppressed=!enabled->isChecked();
            upd.axialOffsetEnabled=concentric && axial->isChecked();
            if(numeric || upd.axialOffsetEnabled) {
                if(!valEdit->isValid() || (angle && (valEdit->value()<0. || valEdit->value()>180.))) {
                    mateStatus(diag,angle?"请输入 0° 至 180° 的夹角。":"请输入长度，例如 1.2 cm。",true);
                    return false;
                }
                upd.offsetOrAngle=valEdit->value();
            }
            upd.flipAlignment=flipChk->isChecked();
            if(repair->isChecked()) {
                if(left->hits().empty() && right->hits().empty()) {
                    mateStatus(diag,"待重新选择");return false;
                }
                MxGeo::SmartPickHit first,second;
                if(!left->hits().empty())first=left->hits().front();
                if(!right->hits().empty())second=right->hits().front();
                if(first.isValid() && second.isValid() && AssemblyScope::fixation(assembly,first.instanceNodeId))
                    std::swap(first,second);
                if((first.isValid() && !validMateSupport(assembly,first,orig.kind)) ||
                   (second.isValid() && !validMateSupport(assembly,second,orig.kind))) {
                    mateStatus(diag,"几何类型与这条配合不符，请重新选择。",true);return false;
                }
                const auto replacement=assembly.makeMateFromPicks(orig.kind,first,second,0,upd.offsetOrAngle,upd.flipAlignment);
                if(first.isValid()) {
                    upd.movingNodeId=replacement.movingNodeId;
                    upd.movingSubIndex=replacement.movingSubIndex;
                    upd.movingTopoKindRaw=replacement.movingTopoKindRaw;
                    upd.movingLocalPoint=replacement.movingLocalPoint;
                    upd.movingLocalAxis=replacement.movingLocalAxis;
                }
                if(second.isValid()) {
                    upd.referenceDatumId=0;
                    upd.referenceNodeId=replacement.referenceNodeId;
                    upd.referenceSubIndex=replacement.referenceSubIndex;
                    upd.referenceTopoKindRaw=replacement.referenceTopoKindRaw;
                    upd.referenceLocalPoint=replacement.referenceLocalPoint;
                    upd.referenceLocalAxis=replacement.referenceLocalAxis;
                }
                if(upd.referenceNodeId==upd.movingNodeId || AssemblyScope::fixation(assembly,upd.movingNodeId)) {
                    mateStatus(diag,"移动件不得固定，且与参考件必须是两个实例。",true);return false;
                }
            }
            QString error;
            if(!assembly.node(upd.movingNodeId)) {
                mateStatus(diag,"移动件不存在，请重新选择几何。",true);return false;
            }
            if(concentric){
                if(!lock->isChecked())upd.parameters={};
                else if(!AdvancedMate::lock(assembly,upd,&orig)){mateStatus(diag,"锁转参考已失效。",true);return false;}
            }
            const auto start=assembly.node(upd.movingNodeId)->worldTransform.map(upd.movingLocalPoint);
            if(!assembly.updateAssemblyMate(mateId,upd,error)) {
                mateStatus(diag,error,true);return false;
            }
            const auto anchor=assembly.node(upd.movingNodeId)->worldTransform.map(upd.movingLocalPoint);
            QString text;
            if(upd.suppressed)text+="已抑制，不限制装配位置。\n";
            if(numeric || upd.axialOffsetEnabled)
                text+=QString("%1 %3  →  %2 %3\n").arg(orig.offsetOrAngle,0,'g',10).arg(upd.offsetOrAngle,0,'g',10).arg(angle?"°":"mm");
            if(repair->isChecked())text+=mateOccurrence(assembly,upd.movingNodeId)+" → "+
                (upd.referenceDatumId && assembly.datum(upd.referenceDatumId)?assembly.datum(upd.referenceDatumId)->name:mateOccurrence(assembly,upd.referenceNodeId))+"\n";
            if(!angle)text+=mateMovement(anchor-start)+"\n";
            QStringList followers;
            for(const auto& n:assembly.nodes()) {
                auto p=before.localPoses.find(n.nodeId);
                if(p!=before.localPoses.end() && n.nodeId!=upd.movingNodeId && !n.isSubAssembly &&
                    n.localTransform!=p->second)followers<<n.name;
            }
            if(!followers.empty())
                text+=QString("另有 %1 件随动  %2\n").arg(followers.size()).arg(followers.join("、"));
            if(!commit && live->isChecked() && !upd.suppressed)
                text.prepend(QStringLiteral("预览  "));
            mateStatus(diag,text+assembly.assemblyFreedom(upd.movingNodeId));
            if(!commit) {
                auto result=live->isChecked()?assembly.capturePositions():before;
                result.mates=before.mates;
                assembly.restorePositions(result);
                if(live->isChecked() && !upd.suppressed)mateHandle(mainWin,upd,flipChk,valEdit);
            }
            panel->okButton()->setEnabled(true);
            return true;
        };
        auto refresh=[=]{applyLive(false);};
        QObject::connect(enabled,&QCheckBox::toggled,panel,refresh);
        QObject::connect(lock,&QCheckBox::toggled,panel,refresh);
        QObject::connect(repair,&QCheckBox::toggled,panel,[=](bool on) {
            sec->setRowVisible(left,on);sec->setRowVisible(right,on);
            if(on)left->activatePick();
            else {
                left->deactivatePick();right->deactivatePick();
                left->clearHits(false);right->clearHits(false);
            }
            refresh();
        });
        QObject::connect(left,&MxTopoPickRowWidget::hitsChanged,panel,[=] {
            refresh();
            if(right->hits().empty())right->activatePick();
        });
        QObject::connect(right,&MxTopoPickRowWidget::hitsChanged,panel,refresh);
        watchMateValue(valEdit,panel,refresh);
        QObject::connect(flipChk,&QCheckBox::toggled,panel,refresh);
        QObject::connect(live,&QCheckBox::toggled,panel,refresh);
        QObject::connect(axial,&QCheckBox::toggled,panel,[=](bool on) {
            sec->setRowVisible(valEdit,on);refresh();
        });
        QObject::connect(reset,&QPushButton::clicked,panel,[=] {
            const QSignalBlocker b1(axial),b2(flipChk),b3(live);
            valEdit->setValue(orig.offsetOrAngle);
            lock->setChecked(orig.parameters.value("lockRotation").toBool());
            repair->setChecked(false);
            enabled->setChecked(!orig.suppressed);
            axial->setChecked(orig.axialOffsetEnabled);flipChk->setChecked(orig.flipAlignment);
            if(concentric)sec->setRowVisible(valEdit,orig.axialOffsetEnabled);
            live->setChecked(true);refresh();
        });
        refresh();

        panel->setCommitCallbacks([=](bool) -> bool {
            if (!applyLive(true)) return false;
            *committed = true;
            const auto after = *mainWin->assemblyDocument().assemblyMate(mateId);
            const auto state = mainWin->assemblyDocument().capturePositions();
            auto restore = [mainWin](const MxGeo::AssemblyPositionSnapshot& item) {
                mainWin->assemblyDocument().restorePositions(item);
                mainWin->refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            mainWin->undoStack().push(QStringLiteral("编辑配合: %1").arg(after.name),
                [restore, state] { restore(state); }, [restore, before] { restore(before); });
            mainWin->appendLog(QStringLiteral("[装配配合] 已更新 %1").arg(after.name));
            return true;
        });

        mainWin->setMainWidget(panel);
        mainWin->activatePanelDock();
        return panel;
    }
} // namespace MxUi
