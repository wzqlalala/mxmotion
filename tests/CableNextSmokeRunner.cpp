#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef GetObject
#undef GetObject
#endif
#ifdef DrawText
#undef DrawText
#endif
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#endif

#include "CableNextSmokeRunner.h"

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "MotionCore/Engine/NativeMotionCables.h"
#include "MotionCore/Engine/NativeCableReview.h"
#include "MotionCore/Engine/NativeMotionDocument.h"
#include "MotionCore/Engine/NativeMotionSolver.h"
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionCore/UI/MotionMediaExporter.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxPostOverlayTypes.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxOutputInfoWindow.h"
#include "XiaoMai/MxXiaoMaiToolEngine.h"
#include "XiaoMai/MxXiaoMaiWorkbench.h"

#include <DockWidget.h>

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <Bnd_Box.hxx>
#include <Geom_BSplineCurve.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Solid.hxx>
#include <BRep_Builder.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QSet>
#include <QSlider>
#include <QTextStream>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <vector>

#include "CablePanelRoundTrip.inc"
#include "TrialTwinCable.h"
#include "TrialStationSlide.h"
#include "TrialCableEnvelope.h"
#include "TrialCableSection.h"
#include "TrialCableEdge.h"
#include "TrialCableRouting.h"
#include "TrialCableRouteRecord.h"
#include "TrialCableDynamics.h"
#include "TrialCableHarnessRecord.h"
#include "TrialCableRibbon.h"
#include "TrialWireConnections.h"
#include "TrialCableApplications.h"
#include <BRepAdaptor_Curve.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include "PointModeUiCheck.h"
#include <QThread>

namespace MxTests
{
    namespace
    {
        QJsonObject makeVec3(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        bool finishedCableCase(const MotionOcc::RigidResult* r, size_t count, double end, QString& issue)
        {
            if (r && r->complete() && r->frames.size()==count &&
                std::abs(r->frames.back().seconds-end)<1.e-8)
                return true;
            if (r) {
                issue+=QString(" 实际 %1/%2 帧，终时 %3/%4 s，%5。%6")
                    .arg(r->frames.size()).arg(count).arg(r->frames.empty()?0.:r->frames.back().seconds)
                    .arg(end).arg(MotionOcc::terminationText(r->termination),r->diagnostics.value(r->diagnostics.size()-1));
            } else {
                issue+=QStringLiteral(" 无结果。");
            }
            return false;
        }

        int countDistinctRgbBuckets(const QImage& img)
        {
            if (img.isNull())
                return 0;
            std::set<uint32_t> buckets;
            const int stepX = std::max(1, img.width() / 160);
            const int stepY = std::max(1, img.height() / 120);
            for (int y = 0; y < img.height(); y += stepY)
            {
                for (int x = 0; x < img.width(); x += stepX)
                {
                    const QRgb c = img.pixel(x, y);
                    const uint32_t key = ((qRed(c) >> 4) << 8) | ((qGreen(c) >> 4) << 4) | (qBlue(c) >> 4);
                    buckets.insert(key);
                }
            }
            return static_cast<int>(buckets.size());
        }

        const MotionOcc::ResultChannel* findChannel(const MotionOcc::RigidResult* res,
                                                    const QString& sourceType,
                                                    int sourceId,
                                                    const QString& variable)
        {
            if (!res)
                return nullptr;
            for (const auto& ch : res->channels)
            {
                if (ch.sourceType == sourceType && ch.sourceId == sourceId && ch.variable == variable)
                    return &ch;
            }
            return nullptr;
        }

        double channelScalarAt(const MotionOcc::ResultChannel* ch, std::size_t frameIdx)
        {
            if (!ch || ch->components <= 0)
                return 0.0;
            const std::size_t idx = frameIdx * static_cast<std::size_t>(ch->components);
            if (idx >= ch->values.size())
                return 0.0;
            if (ch->components == 1)
                return ch->values[idx];
            if (ch->components == 3 && idx + 2 < ch->values.size())
            {
                const double x = ch->values[idx];
                const double y = ch->values[idx + 1];
                const double z = ch->values[idx + 2];
                return std::sqrt(x * x + y * y + z * z);
            }
            return ch->values[idx];
        }

        double channelPeakAbs(const MotionOcc::ResultChannel* ch)
        {
            if (!ch || ch->values.empty() || ch->components <= 0)
                return 0.0;
            const std::size_t rows = ch->values.size() / static_cast<std::size_t>(ch->components);
            double peak = 0.0;
            for (std::size_t i = 0; i < rows; ++i)
                peak = std::max(peak, std::abs(channelScalarAt(ch, i)));
            return peak;
        }

        // 对照规定轨迹和独立生成的收放表。各索收紧量均为 (1-cos(phi))/2 mm。
        bool checkWinchLaw(const MotionOcc::RigidResult* r,QString& summary)
        {
            if (!r || !r->complete() || r->frames.size()!=121) return false;
            double maxError=0.,maxPowerResidual=0.,peak=0.;
            for (int index=0;index<4;++index) {
                const auto channel=[&](QString key,QString unit) {
                    const auto* ch=findChannel(r,"pulleyCables",index,key);
                    return ch && ch->components==1 && ch->values.size()==r->frames.size() &&
                        ch->unit==unit ? ch : nullptr;
                };
                const auto* stretch=channel("Extension","mm");
                const auto* t1=channel("SpanTension_1","N");
                const auto* t2=channel("SpanTension_2","N");
                const auto* feed=channel("CablePayoutRate","mm/s");
                const auto* work=channel("WinchPower","W");
                const auto* loss=channel("CableDampingLoss","W");
                const auto* velocity=channel("CableLengthRate","mm/s");
                if (!(stretch && t1 && t2 && feed && work && loss && velocity)) return false;
                double high=0.,low=0.;
                for (size_t i=0;i<r->frames.size();++i) {
                    const double w=2.*std::acos(-1.)/1.2;
                    const double u=w*r->frames[i].seconds;
                    const double phase=u-std::sin(u);
                    const double x=48./18.+.5*(1.-std::cos(phase));
                    const double expected=18.*x+.2*w*std::sin(phase)*(1.-std::cos(u));
                    const double payout=feed->values[i],actual=t1->values[i],P=work->values[i];
                    const double elastic=18.*stretch->values[i]*(velocity->values[i]-payout)*.001;
                    const double residual=P+velocity->values[i]*actual*.001-elastic-loss->values[i];
                    if (!std::isfinite(residual) || !std::isfinite(t2->values[i]) ||
                        std::abs(actual-t2->values[i])>1.e-8 || std::abs(stretch->values[i]-x)>1.e-6 ||
                        std::abs(P+payout*actual*.001)>1.e-8 || loss->values[i]<-1.e-9) return false;
                    maxPowerResidual=std::max(maxPowerResidual,std::abs(residual));
                    maxError=std::max(maxError,std::abs(actual-expected));
                    peak=std::max(peak,actual);
                    high=std::max(high,P);low=std::min(low,P);
                }
                if (high<10. || low> -10.) return false;
            }
            summary=QString("4×121 帧，峰值 %1 N，最大张力误差 %2 N，最大功率余差 %3 W")
                .arg(peak,0,'g',8).arg(maxError,0,'g',7).arg(maxPowerResidual,0,'g',5);
            return maxError<.002 && maxPowerResidual<1.e-7;
        }

        bool checkAntennaLift(const MotionOcc::RigidResult* r,QString& summary)
        {
            if (!r || !r->complete() || r->frames.size()!=251) return false;
            double peak=0.;int liftedFrames=0;
            for (int i=1;i<=5;++i) {
                const auto* angle=findChannel(r,"pulleyCables",0,QString("WrapAngle_%1").arg(i));
                const auto* reaction=findChannel(r,"pulleyCables",0,QString("PulleyReaction_%1").arg(i));
                if (!angle || !reaction || angle->values.size()!=251 || reaction->values.size()!=753 ||
                    angle->values.front()<=0.) return false;
                for (size_t k=0;k<251;++k) {
                    const bool lifted=(i==4 && k>=43 && k<117) || (i==2 && k>=127) || (i==5 && k>=159);
                    const double value=angle->values[k],force=channelScalarAt(reaction,k);
                    if (!std::isfinite(force) || !std::isfinite(value) || (value==0.)!=lifted ||
                        (lifted && std::abs(force)>1.e-9)) return false;
                    peak=std::max(peak,value);
                    if (lifted) ++liftedFrames;
                }
            }
            summary=QString("5×251 帧，脱离 %1 轮帧，最大包角 %2°").arg(liftedFrames).arg(peak);
            return peak>200. && peak<202.;
        }

        QString resolveRepoCaseJsonPath(const QString& rel)
        {
            const auto staged=qEnvironmentVariable("MX_CASES_STAGE").trimmed();
            if (!staged.isEmpty())
                return QDir(staged).absoluteFilePath(rel);
            QDir probe(QCoreApplication::applicationDirPath());
            for (int depth = 0; depth < 6; ++depth)
            {
                const QString cand1 = probe.filePath(rel);
                if (QFileInfo::exists(cand1))
                    return QFileInfo(cand1).absoluteFilePath();
                const QString cand2 = probe.filePath(QStringLiteral("dist/") + rel);
                if (QFileInfo::exists(cand2))
                    return QFileInfo(cand2).absoluteFilePath();
                if (!probe.cdUp())
                    break;
            }
            return QString();
        }

        QString resolveAerospaceCaseJsonPath()
        {
            return resolveRepoCaseJsonPath(QStringLiteral(
                "案例库/03_刚柔耦合与动态应力/05_两级折展天线抗弯馈电线缆与滑轮同步拉索/antenna-deploy-cables.motion.json"));
        }

        void resetBlankMotionWorkspace(MxUi::MxMainWindow& window)
        {
            auto* wb = window.motionWorkbench();
            window.assemblyDocument().clear();
            window.workspaceSession().clearAllMeshesDirect();
            window.postRenderState().clearPostResults();
            window.postRenderState().cableRoutes.clear();
            window.postRenderState().pulleyCables.clear();
            window.postRenderState().spanGlyphs.clear();
            window.postRenderState().jointGlyphs.clear();
            window.postRenderState().springs.clear();
            window.postRenderState().forceVectors.clear();
            if (wb)
            {
                wb->clearModel(1);
                MotionOcc::NativeMotionDocument doc = wb->motionDocument();
                MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(doc);
                wb->applyMotionDocumentDirect(doc);
            }
        }

        void addRigidBodyToDoc(MotionOcc::NativeMotionDocument& doc,
                               int id,
                               const QString& name,
                               bool fixed,
                               double massKg,
                               const QVector3D& comMm)
        {
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("bodies"), QJsonObject{
                    {QStringLiteral("id"), id},
                    {QStringLiteral("name"), name},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("isFixed"), fixed},
                    {QStringLiteral("isCustomMassProps"), true},
                    {QStringLiteral("mass"), massKg},
                    {QStringLiteral("centerOfMass"), makeVec3(comMm.x(), comMm.y(), comMm.z())},
                    {QStringLiteral("inertia"), QJsonArray{12000.0, 12000.0, 12000.0, 0.0, 0.0, 0.0}},
                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}
                });
        }

        void addSliderXSetup(MotionOcc::NativeMotionDocument& doc,
                             const QString& posExpr,
                             double endTimeSec = 0.20,
                             double stepSec = 0.005)
        {
            addRigidBodyToDoc(doc, 0, QStringLiteral("固定机架"), true, 100.0, QVector3D(0.0f, 0.0f, 0.0f));
            addRigidBodyToDoc(doc, 1, QStringLiteral("受控滑块"), false, 2.0, QVector3D(100.0f, 0.0f, 0.0f));

            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("joints"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("滑台导轨移动副")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("jointType"), QStringLiteral("Translational")},
                    {QStringLiteral("actionBodyId"), 1},
                    {QStringLiteral("baseBodyId"), 0},
                    {QStringLiteral("origin"), makeVec3(100.0, 0.0, 0.0)},
                    {QStringLiteral("axis"), makeVec3(1.0, 0.0, 0.0)}
                });

            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("drives"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("滑台位移驱动")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("targetType"), QStringLiteral("Joint")},
                    {QStringLiteral("targetJointId"), 0},
                    {QStringLiteral("motionType"), QStringLiteral("Translation")},
                    {QStringLiteral("controlMode"), QStringLiteral("Position")},
                    {QStringLiteral("expression"), posExpr}
                });

            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("scenarios"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("线缆动力学验证方案")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                    {QStringLiteral("endTime"), endTimeSec},
                    {QStringLiteral("stepSize"), stepSec},
                    {QStringLiteral("presetMode"), QStringLiteral("AUTO")},
                    {QStringLiteral("usePreset"), true},
                    {QStringLiteral("gravity"), makeVec3(0.0, 0.0, 0.0)}
                });
        }
    } // namespace

    int runCableNextSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        outDir.mkpath(QStringLiteral("."));
        window.setSnapshotCanvasSize(2560, 1600);

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        QTimer modalGuard;
        QObject::connect(&modalGuard, &QTimer::timeout, &window, [&reportLines] {
            if (QWidget* mw = QApplication::activeModalWidget())
            {
                if (mw->property("mxAsyncProgressDialog").toBool())
                    return;
                reportLines.push_back(QStringLiteral("[MODAL_AUTO_DISMISSED] %1 (%2)")
                    .arg(mw->windowTitle(), mw->metaObject()->className()));
                mw->close();
            }
        });
        modalGuard.start(50);

        QSet<QString> completedChecks;
        auto recordCheck = [&](const QString& name, bool ok, const QString& detail) {
            completedChecks.insert(name);
            if (ok) ++passCount; else ++failCount;
            const QString line = QStringLiteral("[%1] %2 — %3")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail);
            // 通过项可能描述“错误单位”等负例。测试报告保存全文，避免把断言名称当成工程诊断。
            reportLines.push_back(line);
            if (!ok)
                window.appendLog(line);
        };

        auto* wb = window.motionWorkbench();
        if (!wb)
        {
            recordCheck(QStringLiteral("NEXT-CABLE-WORKBENCH-INIT"), false, QStringLiteral("motionWorkbench is null"));
            return 1;
        }

        const QString inspectTask = qEnvironmentVariable("MX_CABLE_BENCH_TASK").trimmed();
        if(inspectTask=="section" || inspectTask=="route" || inspectTask=="harness") {
            const QDir src(qEnvironmentVariable("MX_CABLE_SRC_DIR"));
            window.switchUiTheme(0);
            window.unEditInfoWindow();
            resetBlankMotionWorkspace(window);
            PointModeUiCheck::settle(150);
            QString err;
            const auto lengthTest=qEnvironmentVariable("MX_TRIAL_LENGTH");
            const auto profile=qEnvironmentVariable("MX_TRIAL_PROFILE");
            const bool press=lengthTest=="25" || lengthTest=="legacy" || profile=="25";
            const auto target=inspectTask=="harness" && profile=="35"?"car-vibration.motion.json":
                inspectTask=="harness" && profile=="36"?"satellite-fold.motion.json":
                inspectTask=="harness" && profile=="37"?"satellite-fold-clear.motion.json":
                inspectTask=="harness" && profile=="38"?"satellite-fold-distributed.motion.json":
                inspectTask=="harness" && profile=="33"?"engine-branches.motion.json":
                inspectTask=="harness" && profile=="34"?"cross-slide.motion.json":
                inspectTask=="harness"?"engine-harness.motion.json":profile=="32"?"free-lead.motion.json":
                              inspectTask=="route"?"route-tray.motion.json":
                press?"cable-press.motion.json":profile=="28"?"twin-slide-b.motion.json":"twin-slide-a.motion.json";
            const bool loaded=qEnvironmentVariable("MX_TRIAL_ROUTE_SOURCE")=="new" ||
                              wb->importMotionModelFile(src.filePath(target),&err);
            recordCheck(profile=="35"?"导入整车线束":(profile=="36" || profile=="37" || profile=="38")?"导入卫星工装":profile=="34"?"导入交叉线台架":inspectTask=="harness"?"导入发动机台架":inspectTask=="route"?"布线初始工作区":"导入截面试件",loaded,err);
            const auto close=[&]{window.unEditInfoWindow();};
            const auto open=[&]{wb->openFlexibleCableEditorPanel(0);};
            const auto read=[&](int id){return wb->motionDocument().entity("flexibleCables",id);};
            const auto history=[&](bool redo) {
                auto& stack=window.undoStack();
                if (redo) {if (!stack.canRedo()) return false;stack.redo();}
                else {if (!stack.canUndo()) return false;stack.undo();}
                return true;
            };
            const auto shot=[&](const QString& key){window.captureCompositeScreenshot().save(outDir.filePath(key+".png"));};
            const auto test=[&](bool ok,const QString& label,const QString& detail){recordCheck(label,ok,detail);};
            const auto wait=[](int ms){PointModeUiCheck::settle(ms);};
            wait(210);
            auto edgeActive=[](QWidget* w) {
                auto& hub=MxUi::MxPickTargetHub::instance();
                return hub.isActiveOwner(w) && hub.activeFilter()==MxRender::PickFilterMode::EdgeOnly;
            };
            auto edgePick=[&](QWidget* w,const QString& feature) {
                auto& hub=MxUi::MxPickTargetHub::instance();
                if (!edgeActive(w)) return false;
                if (feature=="mouse") {
                    auto* vp=window.primaryViewport();
                    if (!vp || !vp->isVisible()) return false;
                    const auto ratio=vp->devicePixelRatioF();
                    QPointF screen;
                    if (!vp->camera().worldToScreen(QVector3D(-16.284271f,34.f,84.284271f),
                        qRound(vp->width()*ratio),qRound(vp->height()*ratio),screen,nullptr,
                        MxRender::MxBgfxContext::instance().homogeneousDepth())) return false;
                    const QPoint pos=(screen/ratio).toPoint();
                    if (!vp->rect().contains(pos)) return false;
                    for (auto type:{QEvent::MouseMove,QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
                        const auto b=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
                        QMouseEvent ev(type,pos,vp->mapToGlobal(pos),b,type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                        QApplication::sendEvent(vp,&ev);
                        wait(type==QEvent::MouseMove?160:40);
                    }
                    wait(170);
                    return true;
                }
                auto& assembly=window.assemblyDocument();
                QStringList seen;
                for (const auto& nd:assembly.nodes()) {
                    if (nd.isSubAssembly) continue;
                    const auto* proto=assembly.prototype(nd.protoId);
                    if (!proto) continue;
                    const auto world=assembly.effectiveWorldMatrix(nd.nodeId,0.f);
                    for (int i=1;i<=proto->edgeMap.Extent();++i) {
                        BRepAdaptor_Curve crv(TopoDS::Edge(proto->edgeMap(i)));
                        const auto length=GCPnts_AbscissaPoint::Length(crv,crv.FirstParameter(),crv.LastParameter());
                        auto at=[&](double u) {
                            const auto p=crv.Value(u);
                            return world.map(QVector3D(float(p.X()),float(p.Y()),float(p.Z())));
                        };
                        const auto p=at(crv.FirstParameter());
                        seen<<QString("%1/%2 %3 (%4,%5,%6)").arg(nd.nodeId).arg(i).arg(length).arg(p.x()).arg(p.y()).arg(p.z());
                        const bool match=feature=="closed"?std::abs(length-75.398223686155)<1.e-5 :
                            feature=="line"?std::abs(length-100.)<1.e-5 && std::abs(p.x()-12.)<1.e-6 && std::abs(p.z()-56.)<1.e-6 :
                            std::abs(length-62.8318530718)<1.e-5 && std::abs(p.y()-34.)<1.e-6;
                        if (!match) continue;
                        const auto mid=at((crv.FirstParameter()+crv.LastParameter())*.5);
                        const auto hit=assembly.enrichGpuPickHit(nd.nodeId,MxGeo::TopoKind::Edge,uint32_t(i),
                            mid+QVector3D(0,100,100),QVector3D(0,-1,-1).normalized(),0.f);
                        return hit.isValid() && hub.dispatchViewportHit(assembly,hit,0.f);
                    }
                }
                recordCheck("EDGE-INSTANCE",false,seen.join(" | "));
                return false;
            };
            const auto routingTest=[&]{
                const auto size=qEnvironmentVariable("MX_TRIAL_SIZE").split('x');
                if (size.size()==2)
                    window.setSnapshotCanvasSize(size[0].toInt(),size[1].toInt());
                if (qEnvironmentVariable("MX_TRIAL_ROUTE_LAYOUT")=="model") window.applyWorkspaceLayoutPreset(2);
                window.switchToPage(QStringLiteral("线缆"));
                wait(180);
                auto* vp=window.primaryViewport();
                if (!vp) return false;
                const auto fit=[&]{
                    auto& cam=vp->camera();
                    const auto z=QVector3D(.28f,-1.f,.52f).normalized();
                    const auto x=QVector3D::crossProduct({0,0,1},z).normalized();
                    const auto y=QVector3D::crossProduct(z,x).normalized();
                    cam.setOrthographic(true);
                    cam.setOrientation(QQuaternion::fromAxes(x,y,z).normalized());
                    MxGeo::BBox3D box;
                    box.minPt={-38.f,-63.f,-8.f};box.maxPt={238.f,63.f,104.f};
                    cam.fitBounds(box);
                    vp->update();
                };
                const auto project=[vp](QVector3D v,QPoint& at) {
                    QPointF pixel;
                    const auto d=vp->devicePixelRatioF();
                    if (!vp->camera().worldToScreen(v,qRound(vp->width()*d),qRound(vp->height()*d),
                        pixel,nullptr,MxRender::MxBgfxContext::instance().homogeneousDepth())) return false;
                    at=(pixel/d).toPoint();
                    return true;
                };
                const auto save=[&](const QString& base=QStringLiteral("optimized.motion.json")){
                    const auto file=outDir.filePath(base);
                    if (!wb->exportMotionModelFile(file,&err)) return false;
                    wait(150);resetBlankMotionWorkspace(window);wait(150);
                    return wb->importMotionModelFile(file,&err);
                };
                if (qEnvironmentVariable("MX_TRIAL_ROUTE_SOURCE")=="new")
                    return MxMotionExt::verifyFreshCableRouting(vp,wait,test,shot,close);
                if (qEnvironmentVariable("MX_TRIAL_ROUTE_RECORD")=="1")
                    return MxMotionExt::recordCableRoute(&window,vp,outDir,[&]{return window.captureCompositeScreenshot();},
                                                         wait,test,project,read,fit);
                if (profile=="32") {
                    if (!MxMotionExt::verifyWeightLead(vp,project,wait,test,shot,read,close,fit,outDir)) return false;
                    const bool solved=wb->runSolveScenario(0,&err) && wb->lastSolvedResult();
                    test(solved,"自由端释放求解",err);
                    if (!solved || !MxMotionExt::verifyFreeLeadRelease(*wb->lastSolvedResult(),outDir.filePath("lead-release.csv"),test))
                        return false;
                    const auto initial=qEnvironmentVariable("MX_TRIAL_INITIAL");
                    const bool preserve=initial=="preserve";
                    const bool applied=initial=="fit" || preserve;
                    const auto setStart=[&] {
                        if (!MxMotionExt::TrialCableStart::choose(&window,"mxCable_",1,wait,test,shot,read,
                             [&]{wb->openFlexibleCableEditorPanel(1);},close,history)) return false;
                        const bool expired=!wb->lastSolvedResult() || wb->isHistoricalResult();
                        test(expired,"改变初态后旧结果失效",{});
                        return expired;
                    };
                    if (preserve && !setStart()) return false;
                    if (initial!="lead" && !MxMotionExt::verifyFitInstallation(wait,test,shot,read,close,save,fit,outDir))
                        return false;
                    if (initial!="lead" && !applied) return true;
                    if (applied && !preserve && (!wb->runSolveScenario(0,&err) || !wb->lastSolvedResult() ||
                        !MxMotionExt::TrialCableStart::verifyInstalled(*wb->lastSolvedResult(),test))) return false;
                    if (!preserve && !setStart()) return false;
                    const auto selected=read(1);
                    const bool restored=save("equilibrium.motion.json") && read(1)==selected;
                    test(restored,"初态随线缆保存重开",err);
                    const bool ran=restored && wb->runSolveScenario(0,&err) && wb->lastSolvedResult();
                    test(ran,"引线初态求解",err);
                    const auto* current=wb->lastPreparedInput();
                    const bool fresh=ran && current && !wb->isHistoricalResult() &&
                        MotionOcc::cableStartsInEquilibrium(current->document.entity("flexibleCables",1));
                    test(fresh,"复算结果与当前平衡初态一致",{});
                    return fresh && MxMotionExt::TrialCableStart::verifyLead(*wb->lastSolvedResult(),read(1),outDir,applied,test) &&
                        (applied || MxMotionExt::TrialCableStart::checkLeadInputs(*current,test));
                }
                if (!MxMotionExt::verifyCableRouting(vp,project,wait,test,shot,read,close,history,save,fit,outDir)) return false;
                const auto archive=outDir.filePath("optimized.mxmres");
                const bool reopened=wb->runSolveScenario(0,&err) && wb->exportMotionResultArchive(archive,0,&err)
                                    && wb->importMotionResultArchive(archive,&err);
                test(reopened,"优化路径的结果归档重开",err);
                return reopened && wb->lastSolvedResult() &&
                       MxMotionExt::verifyRoutedHistory(*wb->lastSolvedResult(),outDir.filePath("optimized.csv"),test);
            };
            const auto harnessTest=[&] {
                const auto size=qEnvironmentVariable("MX_TRIAL_SIZE").split('x');
                if (size.size()==2) window.setSnapshotCanvasSize(size[0].toInt(),size[1].toInt());
                window.switchToPage(QStringLiteral("线缆"));
                wait(350);
                const bool car=profile=="35";
                const bool application=car || profile=="36" || profile=="37" || profile=="38";
                if ((application || profile=="33" || profile=="34") && qEnvironmentVariableIsSet("MX_TRIAL_WIRES")) {
                    const bool branches=profile=="33";
                    const auto variant=qEnvironmentVariable("MX_TRIAL_WIRES");
                    shot(profile+"-rig");
                    if (application && variant=="replay") {
                        const bool ok=MxMotionExt::TrialHarness::record(&window,outDir,
                            [&]{return window.captureCompositeScreenshot();},wait,[&]{return wb->lastSolvedResult();},err,profile);
                        test(ok,"线束界面操作回放",err);
                        return ok;
                    }
                    if (variant=="panel") {
                        const bool ok=MxMotionExt::TrialWires::edit(&window,outDir,branches,wait,test,shot,read,
                            [&](int key){wb->openFlexibleCableEditorPanel(key);},close,history);
                        test(ok,"线束编辑与恢复",QString());
                        return ok;
                    }
                    if (variant=="base") {
                        const auto file=outDir.filePath("saved.motion.json");
                        const auto original=wb->motionDocument().collection("flexibleCables");
                        const bool exported=wb->exportMotionModelFile(file,&err);
                        close();resetBlankMotionWorkspace(window);wait(150);
                        const QString stepName=car?"car-vibration.step":application?"satellite-fold.step":branches?"engine-harness.step":"cross-slide.step";
                        if (!QFileInfo::exists(outDir.filePath(stepName))) QFile::copy(src.filePath(stepName),outDir.filePath(stepName));
                        const bool stored=exported && wb->importMotionModelFile(file,&err) &&
                            wb->motionDocument().collection("flexibleCables")==original;
                        test(stored,"线束关系随工程写入读回",err);
                        if (!stored) return false;
                    }
                    const auto archive=outDir.filePath(profile+".mxmres");
                    const bool ran=wb->runSolveScenario(0,&err) && wb->lastSolvedResult();
                    test(ran,"线束动力学",err);
                    if (!ran) return false;
                    const auto before=wb->lastSolvedResult()->runId;
                    const bool restored=wb->exportMotionResultArchive(archive,0,&err) && wb->importMotionResultArchive(archive,&err) &&
                        wb->lastSolvedResult() && wb->lastSolvedResult()->runId==before;
                    test(restored,"线束归档重开",err);
                    if (!restored) return false;
                    const bool saved=application?
                        MxMotionExt::TrialApplications::output(*wb->lastSolvedResult(),wb->motionDocument(),car,variant,outDir,test):
                        MxMotionExt::TrialWires::output(*wb->lastSolvedResult(),wb->motionDocument(),branches,variant,outDir,test);
                    test(saved,"线束归档数据",QString());
                    if (variant!="base") return saved;
                    window.switchToPage(QStringLiteral("线缆"));wait(200);
                    const bool panel=application?
                        MxMotionExt::TrialApplications::results(&window,[&]{return window.mainWidget();},car,outDir,wait,test,shot):
                        MxMotionExt::TrialWires::results(&window,[&]{return window.mainWidget();},branches,outDir,wait,test,shot);
                    test(panel,"线束结果面板",QString());
                    return saved && panel;
                }
                shot("31-rig");
                if (qEnvironmentVariableIsSet("MX_TRIAL_CABLE_RIBBON")) {
                    return MxMotionExt::TrialHarness::ribbon31(&window,"mxCable_",wait,test,shot,read,close,
                        [&]{return wb->lastSolvedResult();},[&]{window.switchToPage(QStringLiteral("线缆"));});
                }
                if (qEnvironmentVariable("MX_TRIAL_HARNESS_RECORD")=="1") {
                    const bool recorded=MxMotionExt::TrialHarness::record(&window,outDir,
                        [&]{return window.captureCompositeScreenshot();},wait,[&]{return wb->lastSolvedResult();},err);
                    test(recorded,"31 实际操作与复算",err);
                    return recorded;
                }
                const bool balancedHarness=qEnvironmentVariable("MX_TRIAL_INITIAL")=="harness";
                if (balancedHarness && !MxMotionExt::TrialCableStart::choose(
                        &window,"mxCable_",0,wait,test,shot,read,open,close,history)) return false;
                const auto archive=outDir.filePath("31.mxmres");
                const bool reopened=wb->runSolveScenario(0,&err) && wb->exportMotionResultArchive(archive,0,&err)
                             && wb->importMotionResultArchive(archive,&err);
                test(reopened,"台架结果归档重开",err);
                const auto* run=reopened?wb->lastSolvedResult():nullptr;
                const bool valid=run && MxMotionExt::TrialHarness::verify(*run,false,err) &&
                    (!balancedHarness || MxMotionExt::TrialCableStart::initialHarness(*run,read(0),outDir,false,err));
                test(valid,"核对往复位移及两束线的弯曲与载荷",err);
                if (!valid) return false;
                const bool saved=MotionOcc::CableField::exportCsv(*run,0,outDir.filePath("31-fields.csv"),err);
                test(saved,"导出逐段结果",err);
                const auto* messages = window.outputInfoWindow();
                const auto before = messages ? messages->warningAndErrorCount() : std::pair<int, int>{};
                const bool panels=saved && MxMotionExt::TrialHarness::check(&window,[&]{return window.mainWidget();},wait,test,shot,outDir);
                if (panels && qEnvironmentVariable("MX_TRIAL_ARCH_LIMITS")=="1" &&
                    qEnvironmentVariable("MX_TRIAL_ARCH")=="1") {
                    const auto after = messages ? messages->warningAndErrorCount() : std::pair<int, int>{};
                    test(messages && before == after &&
                             completedChecks.contains(QStringLiteral("31 拒绝错误的夹具力单位")) &&
                             completedChecks.contains(QStringLiteral("31 按名称选用随动接线盒，拒绝空结果与多匹配")),
                         QStringLiteral("31 输入拒绝用例通过后工作台告警计数不变"),
                         QStringLiteral("警告 %1 → %2，错误 %3 → %4")
                             .arg(before.first).arg(after.first).arg(before.second).arg(after.second));
                }
                if (qEnvironmentVariable("MX_TRIAL_ARCH")=="1") {
                    const bool applied=read(0)["archOffsetJ"].toDouble()>9.;
                    const auto file=outDir.filePath("31-optimized.motion.json");
                    const bool stored=applied && wb->exportMotionModelFile(file,&err);
                    const bool rollback=applied && history(false) && !read(0).contains("archOffsetJ");
                    test(rollback,"31 应用预成形并撤销",QString("更新 %1  撤销 %2").arg(applied).arg(rollback));
                    if (!stored || !rollback) {test(false,"31 优化后工程另存",err);return false;}
                    window.unEditInfoWindow();
                    resetBlankMotionWorkspace(window);
                    wait(160);
                    const auto step=outDir.filePath("engine-harness.step");
                    if (!QFileInfo::exists(step)) QFile::copy(src.filePath("engine-harness.step"),step);
                    const bool repeated=wb->importMotionModelFile(file,&err) && wb->runSolveScenario(0,&err) &&
                        wb->lastSolvedResult() && MxMotionExt::TrialHarness::verifyUpdated(*wb->lastSolvedResult(),outDir,err,read(0)) &&
                        (!balancedHarness || MxMotionExt::TrialCableStart::initialHarness(*wb->lastSolvedResult(),read(0),outDir,true,err));
                    test(repeated,"31 优化后工程另存、重开并复算",err);
                    if (repeated) {
                        wb->openAnimationAndContourPanel(false,true,true);
                        wait(270);wb->seekAnimationTime(.846);wait(220);shot("31-after");
                        if (auto* zoom=window.mainWidget()->findChild<QPushButton*>("mxCableFrameLine")) zoom->click();
                        wait(310);shot("31-after-local");
                        if (!MxMotionExt::TrialHarness::verifyRadiusOwner(&window,wait,test,shot)) return false;
                    }
                    return repeated && panels;
                }
                return panels;
            };
            const bool ok=loaded && (inspectTask=="harness" ? harnessTest() : inspectTask=="route" ? routingTest() : qEnvironmentVariable("MX_TRIAL_EDGE")=="1"
                ? MxMotionExt::verifyCableEdge([&]{return window.mainWidget();},"mxCable_",outDir,wait,test,shot,read,open,close,history,edgePick,edgeActive)
                : lengthTest.isEmpty()
                ? MxMotionExt::verifySectionPicker([&]{return window.mainWidget();},src,outDir,modalGuard,wait,test,shot,read,open,close,history)
                : MxMotionExt::verifyLengthEditor([&]{return window.mainWidget();},"mxCable_",outDir,lengthTest,wait,test,shot,read,open,close,history));
            close();modalGuard.stop();
            QFile report(outDir.filePath("cable_section_report.txt"));
            if(!report.open(QIODevice::WriteOnly|QIODevice::Text|QIODevice::Truncate))return 1;
            QTextStream ts(&report);ts.setCodec("UTF-8");
            for(const auto& s:reportLines)ts<<s<<'\n';
            ts<<QString("SUMMARY: %1 PASS, %2 FAIL\n").arg(passCount).arg(failCount);
            ts.flush();
            return ok && failCount==0 && ts.status()==QTextStream::Ok?0:1;
        }
        if(inspectTask=="point-mode"){
            const auto src=qEnvironmentVariable("MX_CABLE_SRC_DIR").trimmed();
            const auto read=[&](){return wb->motionDocument().entity("vectorForces",1);};
            const auto load=[&](const QString& path,QString& err){
                window.unEditInfoWindow();
                resetBlankMotionWorkspace(window);
                PointModeUiCheck::settle();
                if(!read().isEmpty()){err="旧文档尚未清空";return false;}
                if(!wb->importMotionModelFile(path,&err))return false;
                PointModeUiCheck::settle(180);
                return !read().isEmpty();
            };
            const auto save=[&](const QString& path,QString& err){return wb->exportMotionModelFile(path,&err);};
            const auto open=[&]{window.unEditInfoWindow();wb->openVectorForceOrBushingPanel(1,"vectorForces");};
            const auto takeHistory=[&](bool redo){
                auto& stack=window.undoStack();
                if(redo){if(!stack.canRedo())return false;stack.redo();}
                else{if(!stack.canUndo())return false;stack.undo();}
                return true;
            };
            const auto test=[&](bool ok,const QString& tag,const QString& why){recordCheck(tag,ok,why);};
            if(src.isEmpty())recordCheck("POINT-SOURCE",false,"请设置 MX_CABLE_SRC_DIR 为练习目录");
            const bool ok=!src.isEmpty() && PointModeUiCheck::run(outDir,QDir(src).filePath("support-moment.motion.json"),
                "mxLoadKind",load,save,read,open,takeHistory,test);
            window.unEditInfoWindow();modalGuard.stop();
            QFile report(outDir.filePath("point-mode-report.txt"));
            if(!report.open(QIODevice::WriteOnly|QIODevice::Text|QIODevice::Truncate))return 1;
            QTextStream ts(&report);ts.setCodec("UTF-8");
            for(const auto& s:reportLines)ts<<s<<'\n';
            ts<<"SUMMARY: "<<passCount<<" PASS, "<<failCount<<" FAIL\n";
            ts.flush();
            return ok && failCount==0 && ts.status()==QTextStream::Ok ? 0:1;
        }
        if (inspectTask=="twin" || inspectTask=="press" || inspectTask=="station") {
            const bool station=inspectTask=="station";
            const bool press=inspectTask=="press" || station;
            const auto envelope=qEnvironmentVariable("MX_TRIAL_CABLE_ENVELOPE");
            const bool ribbon=press && envelope=="24";
            const QDir src(qEnvironmentVariable("MX_CABLE_SRC_DIR"));
            window.switchUiTheme(0);
            const auto wait=[](int ms){
                QElapsedTimer timer;timer.start();
                do {QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(3);}
                while (timer.elapsed()<ms);
            };
            const auto test=[&](bool pass,const QString& tag,const QString& detail) {
                recordCheck(tag,pass,detail);
            };
            for (const bool shifted:{false,true}) {
                window.unEditInfoWindow();
                resetBlankMotionWorkspace(window);
                const QString letter=shifted?"b":"a";
                if (press && shifted) break;
                const auto file=src.filePath(station?QString("station-slide.motion.json"):ribbon?QString("ribbon-slide.motion.json"):press?QString("cable-press.motion.json"):"twin-slide-"+letter+".motion.json");
                QString err;
                const bool loaded=wb->importMotionModelFile(file,&err);
                if (station && loaded && qEnvironmentVariable("MX_TRIAL_STATION_CASE")=="catalog") {
                    wait(320);
                    window.captureCompositeScreenshot().save(outDir.filePath("29-rig.png"));
                    const auto eye=window.primaryViewport()->camera().orientation().rotatedVector({0.f,0.f,1.f});
                    const auto target=QVector3D(.35f,-1.f,.52f).normalized();
                    test((eye-target).length()<1.e-4f,"29 三夹具视向",QString("%1 %2 %3").arg(eye.x()).arg(eye.y()).arg(eye.z()));
                }
                const bool solved=loaded && wb->runSolveScenario(0,&err);
                const auto code=station?QString("29"):ribbon?QString("24"):press?QString("25"):shifted?QString("28"):QString("27");
                const auto archive=outDir.filePath(code+".mxmres");
                const bool reopened=solved && wb->exportMotionResultArchive(archive,0,&err) &&
                                     wb->importMotionResultArchive(archive,&err);
                test(reopened,code+" 结果归档重开",err);
                const auto* result=wb->lastSolvedResult();
                const bool valid=solved && result && result->complete() && (station?true:(press && !ribbon)?(result->frames.size()==501 || result->frames.size()==1001):result->frames.size()==241);
                test(valid,code+" 导入求解",err);
                if (!valid) continue;
                if (envelope.isEmpty() || !MxMotionExt::diameterFixture().isEmpty()) {
                    MxMotionExt::verifyDiameterSnapshot(*result,code,test);
                    const bool entry=MxMotionExt::clickCableInspection(&window);
                    test(entry,code+" 线缆与拉索功能区","线缆检查");
                    if (!entry) wb->openAnimationAndContourPanel(true,true);
                    if (!station) window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
                    window.primaryViewport()->fitAll();
                    wait(250);
                    auto shot=[&](const QString& name) {
                        wait(100);
                        window.captureCompositeScreenshot().save(outDir.filePath(code+"-"+name+".png"));
                        if (auto* s=window.mainWidget()->findChild<QWidget*>("motionCableStudy"))
                            s->grab().save(outDir.filePath(code+"-"+name+"-panel.png"));
                    };
                    auto mark=[&](bool first) {
                        const auto& points=window.sceneSelection().transientPointMarkers;
                        if (points.size()<2 || wb->isAnimationPlaying()) return false;
                        const auto d=(points[points.size()-2].worldPos-points.back().worldPos).length();
                        return std::abs(d-(first?4.:MxMotionExt::diameterFixture()=="inspect"?(shifted?8.268:.732):(shifted?9.268:.268)))<0.005 &&
                               (!first || std::abs(wb->currentAnimationTimeSec()-(MxMotionExt::diameterFixture()=="inspect"?.105:.118))<.0001);
                    };
                    if (station || MxMotionExt::spanFixture()) {
                        const auto spanMark=[&](double distance,double time) {
                            const auto& points=window.sceneSelection().transientPointMarkers;
                            if (points.size()<2 || wb->isAnimationPlaying()) return false;
                            const auto d=(points[points.size()-2].worldPos-points.back().worldPos).length();
                            return std::abs(d-distance)<.001 && std::abs(wb->currentAnimationTimeSec()-time)<.00001;
                        };
                        if (station) {
                            auto* plot=wb->plotDockWidget();
                            const auto original=plot?plot->buildPublicationSeries().titles:QStringList();
                            const auto chart=[&](const QString& title,const QString& unit,double end) {
                                auto* graph=wb->plotDockWidget();
                                if (!graph) return false;
                                const auto series=graph->buildPublicationSeries();
                                if (title.isEmpty()) return !graph->hasCableHistory() && series.titles==original;
                                if (!graph->hasCableHistory() || series.titles.size()!=1 ||
                                    !series.titles[0].contains(title) || series.yAxisTitle!=unit ||
                                    size_t(series.xs[0].size())!=result->frames.size() ||
                                    std::abs(series.ys[0].back()-end)>1.e-7) return false;
                                for (int k=0;k<series.xs[0].size();++k)
                                    if (series.xs[0][k]!=result->frames[size_t(k)].seconds) return false;
                                return true;
                            };
                            MxMotionExt::verifyStationSlide(window.mainWidget(),*result,outDir,wait,test,shot,spanMark,chart);
                        }
                        else MxMotionExt::verifySpanPosition(window.mainWidget(),*result,outDir,code,wait,test,shot,spanMark);
                    } else if (press) MxMotionExt::verifyPressSurface(window.mainWidget(),*result,outDir,wait,test,shot);
                    else MxMotionExt::verifyTwinCable(window.mainWidget(),*result,outDir,code,shifted,wait,test,shot,mark);
                    if (!envelope.isEmpty()) {window.unEditInfoWindow();wait(100);}
                }
                if (!envelope.isEmpty()) {
                    if (ribbon) {
                        const bool entry=MxMotionExt::clickCableInspection(&window);
                        wait(350);
                        const auto path=outDir.filePath("24-xyz.csv");
                        test(entry && MxMotionExt::saveCableNodes(window.mainWidget(),path,modalGuard),
                             "24 逐帧中心线",path);
                        window.unEditInfoWindow();wait(80);
                    }
                    wb->openMotionGeometryPanel(true);
                    window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
                    window.primaryViewport()->fitAll();
                    wait(250);
                    const auto snap=[&](QWidget* panel,const QString& tag) {
                        window.captureCompositeScreenshot().save(outDir.filePath(code+"-"+tag+".png"));
                        if(tag=="envelope")panel->grab().save(outDir.filePath(code+"-envelope-panel.png"));
                    };
                    const auto keep=[&](QPushButton* into,QString& why) {
                        QPointer<QPushButton> guardButton(into);
                        into->click();wait(140);
                        auto* status=window.mainWidget()->findChild<QLabel*>("mxGeometryDetails");
                        if (status) why+="  "+status->text();
                        return guardButton && !into->isEnabled() && status && status->text().contains("已添加");
                    };
                    MxMotionExt::verifyCableEnvelope(window.mainWidget(),code,outDir,wait,test,snap,keep,modalGuard);
                    continue;
                }
            }
            window.unEditInfoWindow();modalGuard.stop();
            QFile report(outDir.filePath("cable_twin_report.txt"));
            if (!report.open(QIODevice::WriteOnly|QIODevice::Text|QIODevice::Truncate)) return 1;
            QTextStream ts(&report);ts.setCodec("UTF-8");
            for (const auto& s:reportLines) ts << s << '\n';
            ts << QStringLiteral("SUMMARY: %1 PASS, %2 FAIL\n").arg(passCount).arg(failCount);
            // 外径工装同一批次跑时程检查及包络。未指定外径只允许导出中心线和力学量。
            const int solves=press?1:2;
            const bool sized=!MxMotionExt::diameterFixture().isEmpty();
            const bool missing=MxMotionExt::missingFixtureDiameter();
            const int dimensionChecks=sized?(press?1:4):0;
            const int inspectionChecks=MxMotionExt::spanFixture()?(press?8:14):envelope.isEmpty() || sized ?
                (missing?(press?6:12):(press?8:33)):0;
            const int envelopeChecks=envelope.isEmpty()?0:missing?solves:ribbon?6:5*solves;
            const int expected=station?(19+(qEnvironmentVariable("MX_TRIAL_STATION_CASE")=="catalog"?1:0)):
                2*solves+dimensionChecks+inspectionChecks+envelopeChecks;
        if (passCount+failCount!=expected)
            ts << "Expected " << expected << " checks, found " << (passCount+failCount) << '\n';
        ts.flush();
        return failCount==0 && passCount==expected && ts.status()==QTextStream::Ok ? 0:1;
        }
        if (inspectTask == QLatin1String("inspect"))
        {
            const QString srcDir = qEnvironmentVariable("MX_CABLE_SRC_DIR").trimmed();
            const QStringList files{
                QStringLiteral("ISIS_3U_Structure.stp"),
                QStringLiteral("nanocom-ant430-deployed.stp"),
                QStringLiteral("P110UA.stp"),
                QStringLiteral("end_effector_fenestrated.STEP"),
                QStringLiteral("RobotcableComplet.stp")
            };
            QJsonObject rep;
            for (const QString& fn : files)
            {
                const QString fullPath = QDir(srcDir).filePath(fn);
                resetBlankMotionWorkspace(window);
                QString impErr;
                const bool ok = window.assemblyDocument().importCadFile(fullPath, impErr);
                QJsonObject fileObj{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), impErr}};
                if (ok)
                {
                    auto& adoc = window.assemblyDocument();
                    const auto sb = adoc.computeSceneWorldBounds();
                    fileObj[QStringLiteral("sceneMin")] = makeVec3(sb.minPt.x(), sb.minPt.y(), sb.minPt.z());
                    fileObj[QStringLiteral("sceneMax")] = makeVec3(sb.maxPt.x(), sb.maxPt.y(), sb.maxPt.z());
                    fileObj[QStringLiteral("leafCount")] = adoc.totalLeafInstanceCount();
                    fileObj[QStringLiteral("protoCount")] = adoc.uniquePrototypeCount();

                    QJsonArray nodesArr;
                    for (const auto& nd : adoc.nodes())
                    {
                        QJsonObject no{
                            {QStringLiteral("nodeId"), static_cast<int>(nd.nodeId)},
                            {QStringLiteral("parentId"), static_cast<int>(nd.parentNodeId)},
                            {QStringLiteral("isSubAsm"), nd.isSubAssembly},
                            {QStringLiteral("protoId"), static_cast<int>(nd.protoId)},
                            {QStringLiteral("name"), nd.name},
                            {QStringLiteral("color"), adoc.effectiveNodeColor(nd.nodeId).name()}
                        };
                        if (!nd.isSubAssembly)
                        {
                            if (const auto* pr = adoc.prototype(nd.protoId))
                            {
                                MxGeo::BBox3D wbBox;
                                wbBox.expandBox(pr->localBounds, nd.worldTransform);
                                no[QStringLiteral("min")] = makeVec3(wbBox.minPt.x(), wbBox.minPt.y(), wbBox.minPt.z());
                                no[QStringLiteral("max")] = makeVec3(wbBox.maxPt.x(), wbBox.maxPt.y(), wbBox.maxPt.z());
                                no[QStringLiteral("tris")] = static_cast<int>(pr->triIndices.size() / 3);
                                const auto mp = adoc.computeSubtreeRigidMassProperties(nd.nodeId);
                                no[QStringLiteral("centroid")] = makeVec3(mp.centroidMm.x(), mp.centroidMm.y(), mp.centroidMm.z());
                                no[QStringLiteral("volMm3")] = mp.volumeMm3;

                                QJsonArray cyls;
                                for (std::size_t fi = 1; fi < pr->faceMeta.size() && cyls.size() < 8; ++fi)
                                {
                                    const auto& fm = pr->faceMeta[fi];
                                    if (fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder && fm.radius >= 0.4)
                                    {
                                        const QVector3D wo = nd.worldTransform.map(fm.origin);
                                        const QVector3D wa = nd.worldTransform.mapVector(fm.axis).normalized();
                                        cyls.append(QJsonObject{
                                            {QStringLiteral("faceId"), static_cast<int>(fi)},
                                            {QStringLiteral("r"), fm.radius},
                                            {QStringLiteral("hole"), fm.isInternalHole},
                                            {QStringLiteral("origin"), makeVec3(wo.x(), wo.y(), wo.z())},
                                            {QStringLiteral("axis"), makeVec3(wa.x(), wa.y(), wa.z())}
                                        });
                                    }
                                }
                                if (!cyls.isEmpty())
                                    no[QStringLiteral("cylinders")] = cyls;
                            }
                        }
                        nodesArr.append(no);
                    }
                    fileObj[QStringLiteral("nodes")] = nodesArr;
                }
                rep[fn] = fileObj;
            }
            QFile outF(outDir.filePath(QStringLiteral("cad_inspect_report.json")));
            if (outF.open(QIODevice::WriteOnly | QIODevice::Truncate))
                outF.write(QJsonDocument(rep).toJson(QJsonDocument::Indented));
            modalGuard.stop();
            return 0;
        }

        if (inspectTask == QLatin1String("build_steps"))
        {
            const QString srcDir = qEnvironmentVariable("MX_CABLE_SRC_DIR").trimmed();
            const QString builtDirPath = outDir.absolutePath();
            outDir.mkpath(QStringLiteral("."));

            auto trsfFromQMatrix = [](const QMatrix4x4& m) -> gp_Trsf {
                gp_Trsf t;
                t.SetValues(
                    m(0, 0), m(0, 1), m(0, 2), m(0, 3),
                    m(1, 0), m(1, 1), m(1, 2), m(1, 3),
                    m(2, 0), m(2, 1), m(2, 2), m(2, 3));
                return t;
            };

            auto transformShape = [](const TopoDS_Shape& s, const gp_Trsf& tr) -> TopoDS_Shape {
                if (s.IsNull()) return s;
                return BRepBuilderAPI_Transform(s, tr, Standard_True).Shape();
            };

            // CNC V-grooved pulley sheave rotated around Y axis at local origin
            auto makeGroovedSheaveY = [](double pitchR, double width, double boreR) -> TopoDS_Shape {
                const double halfW = width * 0.5;
                const double grooveHalf = std::min(halfW * 0.45, 2.2);
                const double rFlange = pitchR + 2.4;
                const double rWeb = std::max(boreR + 2.2, pitchR * 0.62);
                const double hubHalf = halfW * 0.85;
                // Profile in X-Y plane (x = radial R, y = axial Y), then revolve around Y axis!
                const std::vector<gp_Pnt> pts = {
                    gp_Pnt(boreR,   -hubHalf, 0.0),
                    gp_Pnt(rWeb,    -hubHalf, 0.0),
                    gp_Pnt(rWeb,    -halfW,   0.0),
                    gp_Pnt(rFlange, -halfW,   0.0),
                    gp_Pnt(rFlange, -grooveHalf, 0.0),
                    gp_Pnt(pitchR,   0.0,     0.0),
                    gp_Pnt(rFlange,  grooveHalf, 0.0),
                    gp_Pnt(rFlange,  halfW,   0.0),
                    gp_Pnt(rWeb,     halfW,   0.0),
                    gp_Pnt(rWeb,     hubHalf, 0.0),
                    gp_Pnt(boreR,    hubHalf, 0.0)
                };
                BRepBuilderAPI_MakePolygon poly;
                for (const gp_Pnt& pt : pts) poly.Add(pt);
                poly.Close();
                TopoDS_Face face = BRepBuilderAPI_MakeFace(poly.Wire());
                gp_Ax1 axY(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 1.0, 0.0));
                return BRepPrimAPI_MakeRevol(face, axY, 2.0 * M_PI).Shape();
            };

            auto makeCylinderAlongY = [](double radius, double yLen) -> TopoDS_Shape {
                gp_Ax2 ax(gp_Pnt(0.0, -yLen * 0.5, 0.0), gp_Dir(0.0, 1.0, 0.0));
                return BRepPrimAPI_MakeCylinder(ax, radius, yLen).Shape();
            };

            auto makeCenteredBox = [](double xMin, double xMax, double yMin, double yMax, double zMin, double zMax) -> TopoDS_Shape {
                return BRepPrimAPI_MakeBox(gp_Pnt(xMin, yMin, zMin), gp_Pnt(xMax, yMax, zMax)).Shape();
            };

            auto exportGeoExchangeDump = [&](MxGeo::MxAssemblyDocument& doc,
                                             const QString& stepFilePath,
                                             const QMap<QString, int>& subAsmToBodyId,
                                             const QMap<int, QString>& bodyNames) -> QJsonObject {
                QString expErr;
                const bool expOk = doc.exportStepFile(stepFilePath, 0, expErr);
                QJsonObject out{{QStringLiteral("ok"), expOk}, {QStringLiteral("error"), expErr}, {QStringLiteral("stepFile"), QFileInfo(stepFilePath).fileName()}};
                if (!expOk) return out;

                MxGeo::MxAssemblyDocument verifyDoc;
                QString impErr;
                if (!verifyDoc.importCadFile(stepFilePath, impErr)) {
                    out[QStringLiteral("ok")] = false;
                    out[QStringLiteral("error")] = QStringLiteral("Re-import failed: ") + impErr;
                    return out;
                }

                QJsonArray partsArr;
                QMap<int, QList<int>> bodyLeafParts;
                QMap<int, QList<uint32_t>> bodyLeafNodes;
                int leafSeq = 0;

                // Walk nodes in stable pre-order matching STEP import part numbering
                std::function<void(uint32_t, int)> walk = [&](uint32_t nid, int curBodyId) {
                    const auto* n = verifyDoc.node(nid);
                    if (!n) return;
                    int nextBodyId = curBodyId;
                    for (auto it = subAsmToBodyId.cbegin(); it != subAsmToBodyId.cend(); ++it) {
                        if (n->name.contains(it.key(), Qt::CaseSensitive))
                            nextBodyId = it.value();
                    }
                    if (!n->isSubAssembly) {
                        ++leafSeq;
                        partsArr.append(QJsonObject{
                            {QStringLiteral("partId"), leafSeq},
                            {QStringLiteral("name"), n->name},
                            {QStringLiteral("occurrence"), n->name}
                        });
                        if (nextBodyId >= 0) {
                            bodyLeafParts[nextBodyId].append(leafSeq);
                            bodyLeafNodes[nextBodyId].append(nid);
                        }
                        return;
                    }
                    for (uint32_t cid : n->childIds)
                        walk(cid, nextBodyId);
                };
                walk(verifyDoc.rootNodeId(), -1);

                QJsonArray bindingsArr;
                QJsonArray bodiesPropsArr;
                for (auto it = bodyNames.cbegin(); it != bodyNames.cend(); ++it) {
                    const int bid = it.key();
                    QJsonArray pids;
                    for (int pid : bodyLeafParts.value(bid))
                        pids.append(pid);
                    bindingsArr.append(QJsonObject{{QStringLiteral("bodyId"), bid}, {QStringLiteral("partIds"), pids}});

                    // Compute combined world mass props across all leaf parts assigned to this body (density scaled to Al 2.7e-6 kg/mm^3)
                    double totalMass = 0.0;
                    QVector3D weightedCom(0, 0, 0);
                    std::vector<MxGeo::MassProperties> subProps;
                    for (uint32_t lnid : bodyLeafNodes.value(bid)) {
                        const auto mp = verifyDoc.computeSubtreeRigidMassProperties(lnid);
                        if (mp.volumeMm3 > 1e-6) {
                            subProps.push_back(mp);
                            totalMass += mp.volumeMm3 * 2.70e-6;
                            weightedCom += mp.centroidMm * static_cast<float>(mp.volumeMm3 * 2.70e-6);
                        }
                    }
                    if (totalMass > 1e-9) weightedCom /= static_cast<float>(totalMass);
                    // Parallel axis theorem at combined COM
                    double Ixx = 0, Iyy = 0, Izz = 0, Ixy = 0, Ixz = 0, Iyz = 0;
                    for (const auto& sp : subProps) {
                        const double scale = (sp.volumeMm3 * 2.70e-6) / std::max(sp.massKg, 1e-18);
                        const double m = sp.volumeMm3 * 2.70e-6;
                        const double dx = sp.centroidMm.x() - weightedCom.x();
                        const double dy = sp.centroidMm.y() - weightedCom.y();
                        const double dz = sp.centroidMm.z() - weightedCom.z();
                        Ixx += sp.inertiaAtCentroid[0] * scale + m * (dy * dy + dz * dz);
                        Iyy += sp.inertiaAtCentroid[4] * scale + m * (dx * dx + dz * dz);
                        Izz += sp.inertiaAtCentroid[8] * scale + m * (dx * dx + dy * dy);
                        Ixy += sp.inertiaAtCentroid[1] * scale - m * dx * dy;
                        Ixz += sp.inertiaAtCentroid[2] * scale - m * dx * dz;
                        Iyz += sp.inertiaAtCentroid[5] * scale - m * dy * dz;
                    }
                    bodiesPropsArr.append(QJsonObject{
                        {QStringLiteral("id"), bid},
                        {QStringLiteral("name"), it.value()},
                        {QStringLiteral("massKg"), std::max(totalMass, 0.02)},
                        {QStringLiteral("com"), makeVec3(weightedCom.x(), weightedCom.y(), weightedCom.z())},
                        {QStringLiteral("inertia"), QJsonArray{
                            std::max(Ixx, 5.0), std::max(Iyy, 5.0), std::max(Izz, 5.0), Ixy, Ixz, Iyz}}
                    });
                }
                out[QStringLiteral("parts")] = partsArr;
                out[QStringLiteral("bindings")] = bindingsArr;
                out[QStringLiteral("bodiesProps")] = bodiesPropsArr;
                out[QStringLiteral("leafCount")] = verifyDoc.totalLeafInstanceCount();
                return out;
            };

            auto exportFlexTetMeshJson = [](const MxGeo::PartPrototype& proto,
                                            const QMatrix4x4& worldTr,
                                            double elemSizeMm,
                                            const QVector<QVector3D>& jointOrigins,
                                            double attachRadiusMm) -> QJsonObject {
                MxMesh::MeshSizingConfig cfg;
                cfg.globalMaxSizeMm = elemSizeMm;
                cfg.globalMinSizeMm = std::max(1.5, elemSizeMm * 0.42);
                cfg.curvatureAngleDeg = (elemSizeMm < 12.5) ? 48.0 : 30.0;
                cfg.growthRate = 0.45;
                cfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;
                cfg.optimizeRcmNumbering = false;
                MxMesh::PartMeshData pm;
                QString mErr;
                const bool ok = MxMesh::MxMeshEngine::generatePrototypeMesh(proto, cfg, pm, mErr);
                QJsonObject obj{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), mErr}};
                if (!ok) return obj;
                QJsonArray nodesArr, tetsArr;
                std::unordered_map<uint32_t, int> idToIdx;
                idToIdx.reserve(pm.nodes.size());
                for (int i = 0; i < static_cast<int>(pm.nodes.size()); ++i) {
                    const auto& mn = pm.nodes[static_cast<std::size_t>(i)];
                    idToIdx.emplace(mn.id, i);
                    const QVector3D wp = worldTr.map(mn.pos);
                    nodesArr.append(QJsonArray{wp.x(), wp.y(), wp.z()});
                }
                for (const auto& te : pm.tets) {
                    auto it0 = idToIdx.find(te.nodes[0]);
                    auto it1 = idToIdx.find(te.nodes[1]);
                    auto it2 = idToIdx.find(te.nodes[2]);
                    auto it3 = idToIdx.find(te.nodes[3]);
                    if (it0 == idToIdx.end() || it1 == idToIdx.end() ||
                        it2 == idToIdx.end() || it3 == idToIdx.end()) {
                        continue;
                    }
                    tetsArr.append(QJsonArray{it0->second, it1->second, it2->second, it3->second});
                }
                QJsonArray attachArr;
                for (const QVector3D& jo : jointOrigins) {
                    QVector<QPair<double, int>> dists;
                    dists.reserve(static_cast<int>(pm.nodes.size()));
                    for (int i = 0; i < static_cast<int>(pm.nodes.size()); ++i) {
                        const QVector3D wp = worldTr.map(pm.nodes[static_cast<std::size_t>(i)].pos);
                        dists.push_back({static_cast<double>((wp - jo).length()), i});
                    }
                    std::sort(dists.begin(), dists.end());
                    QJsonArray grp;
                    for (const auto& kv : dists) {
                        if (kv.first <= attachRadiusMm || grp.size() < 6)
                            grp.append(kv.second);
                        if (grp.size() >= 18) break;
                    }
                    attachArr.append(grp);
                }
                obj[QStringLiteral("nodes")] = nodesArr;
                obj[QStringLiteral("tetrahedra")] = tetsArr;
                obj[QStringLiteral("attachGroups")] = attachArr;
                obj[QStringLiteral("nodeCount")] = nodesArr.size();
                obj[QStringLiteral("tetCount")] = tetsArr.size();
                return obj;
            };

            QJsonObject masterDump;

            // CASE A: 3U CubeSat Deployable Solar/Antenna Wing + UHF Array
            {
                MxGeo::MxAssemblyDocument busDoc, antDoc, p110Doc, outDoc;
                QString err;
                const bool bOk = busDoc.importCadFile(QDir(srcDir).filePath(QStringLiteral("ISIS_3U_Structure.stp")), err);
                const bool aOk = antDoc.importCadFile(QDir(srcDir).filePath(QStringLiteral("nanocom-ant430-deployed.stp")), err);
                const bool pOk = p110Doc.importCadFile(QDir(srcDir).filePath(QStringLiteral("P110UA.stp")), err);

                outDoc.resetToEmptyAssembly(QStringLiteral("Satellite_3U_Deployable_Antenna_Assembly"));
                const uint32_t rootId = outDoc.rootNodeId();
                const uint32_t asmBus   = outDoc.createSubAssembly(rootId, QStringLiteral("Bus_3U_Platform"));
                const uint32_t asmInner = outDoc.createSubAssembly(rootId, QStringLiteral("Inner_Deployable_Wing"));
                const uint32_t asmOuter = outDoc.createSubAssembly(rootId, QStringLiteral("Outer_Deployable_Panel"));

                int busSeq = 0;
                if (bOk) {
                    for (const auto& nd : busDoc.nodes()) {
                        if (nd.isSubAssembly) continue;
                        const auto* pr = busDoc.prototype(nd.protoId);
                        if (!pr || pr->shape.IsNull()) continue;
                        const auto mp = busDoc.computeSubtreeRigidMassProperties(nd.nodeId);
                        if (mp.volumeMm3 < 40.0) continue;
                        QColor col(0x3A, 0x46, 0x59);
                        if (nd.name.contains(QLatin1String("SSP"), Qt::CaseInsensitive) || nd.name.contains(QLatin1String("TSP"), Qt::CaseInsensitive))
                            col = QColor(0x1E, 0x29, 0x3B);
                        else if (nd.name.contains(QLatin1String("RIB"), Qt::CaseInsensitive))
                            col = QColor(0x8D, 0x99, 0xAE);
                        else if (nd.name.contains(QLatin1String("SPRING"), Qt::CaseInsensitive))
                            col = QColor(0xD9, 0x77, 0x06);
                        else if (nd.name.contains(QLatin1String("SCREW"), Qt::CaseInsensitive) || nd.name.contains(QLatin1String("PIN"), Qt::CaseInsensitive))
                            col = QColor(0xCB, 0xD5, 0xE1);
                        else if (nd.name.contains(QLatin1String("KILL"), Qt::CaseInsensitive) || nd.name.contains(QLatin1String("BRACKET"), Qt::CaseInsensitive))
                            col = QColor(0x64, 0x74, 0x8B);
                        const QString safeName = QStringLiteral("BusPart_%1_%2").arg(++busSeq, 2, 10, QLatin1Char('0')).arg(nd.name.left(18).replace(QLatin1Char(' '), QLatin1Char('_')));
                        const TopoDS_Shape ws = transformShape(pr->shape, trsfFromQMatrix(nd.worldTransform));
                        outDoc.addCustomShapePart(asmBus, safeName, ws, QMatrix4x4(), col);
                    }
                }
                if (aOk) {
                    QMatrix4x4 antShift;
                    antShift.translate(33.0f, -91.0f, 341.0f);
                    int antSeq = 0;
                    for (const auto& nd : antDoc.nodes()) {
                        if (nd.isSubAssembly) continue;
                        const auto* pr = antDoc.prototype(nd.protoId);
                        if (!pr || pr->shape.IsNull()) continue;
                        const auto mp = antDoc.computeSubtreeRigidMassProperties(nd.nodeId);
                        if (mp.volumeMm3 < 2.0) continue;
                        QColor col = antDoc.effectiveNodeColor(nd.nodeId);
                        if (nd.name.contains(QLatin1String("panel-top"), Qt::CaseInsensitive)) col = QColor(0x2B, 0x3A, 0x4A);
                        else if (nd.name.contains(QLatin1String("antenna-100"), Qt::CaseInsensitive)) col = QColor(0xD4, 0xAF, 0x37);
                        else if (nd.name.contains(QLatin1String("bracket"), Qt::CaseInsensitive)) col = QColor(0x94, 0xA3, 0xB8);
                        else if (nd.name.contains(QLatin1String("fork"), Qt::CaseInsensitive)) col = QColor(0xE2, 0xC0, 0x7D);
                        const QString safeName = QStringLiteral("AntTop_%1_%2").arg(++antSeq, 2, 10, QLatin1Char('0')).arg(nd.name.left(16).replace(QLatin1Char(' '), QLatin1Char('_')));
                        const TopoDS_Shape ws = transformShape(pr->shape, trsfFromQMatrix(antShift * nd.worldTransform));
                        outDoc.addCustomShapePart(asmBus, safeName, ws, QMatrix4x4(), col);
                    }
                }
                {
                    TopoDS_Shape clevisA = makeCenteredBox(98.5, 113.0, -40.0, -32.0, 279.0, 291.0);
                    TopoDS_Shape clevisB = makeCenteredBox(98.5, 113.0, -68.0, -60.0, 279.0, 291.0);
                    TopoDS_Shape clevisBridge = makeCenteredBox(98.5, 102.5, -72.0, -28.0, 274.0, 296.0);
                    TopoDS_Shape rootBracket = BRepAlgoAPI_Fuse(BRepAlgoAPI_Fuse(clevisA, clevisB).Shape(), clevisBridge).Shape();
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Root_Hinge_Clevis"), rootBracket, QMatrix4x4(), QColor(0x94, 0xA3, 0xB8));

                    QMatrix4x4 pinTr; pinTr.translate(108.0f, -50.0f, 285.0f);
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Root_Hinge_Pin"), makeCylinderAlongY(2.4, 42.0), pinTr, QColor(0xE2, 0xE8, 0xF0));

                    TopoDS_Shape latchStop = makeCenteredBox(100.0, 115.0, -60.0, -40.0, 291.5, 299.0);
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Root_Latch_HardStop"), latchStop, QMatrix4x4(), QColor(0xDC, 0x26, 0x26));

                    TopoDS_Shape busShvBracket = makeCenteredBox(98.0, 108.0, -2.0, 11.0, 304.0, 316.0);
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Sheave_Bus_Bracket"), busShvBracket, QMatrix4x4(), QColor(0x47, 0x55, 0x69));
                    QMatrix4x4 shvTr0; shvTr0.translate(106.0f, 8.0f, 310.0f);
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Sheave_Bus_Guide"), makeGroovedSheaveY(9.0, 7.0, 2.2), shvTr0, QColor(0xD9, 0x77, 0x06));
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Sheave_Bus_Axle"), makeCylinderAlongY(2.1, 14.0), shvTr0, QColor(0x94, 0xA3, 0xB8));

                    TopoDS_Shape busClamp = makeCenteredBox(96.0, 102.0, -104.0, -96.0, 260.0, 270.0);
                    outDoc.addCustomShapePart(asmBus, QStringLiteral("Clamp_Bus_RF"), busClamp, QMatrix4x4(), QColor(0xB4, 0x53, 0x09));
                }

                QJsonObject innerFlexMeshDump;
                {
                    TopoDS_Shape plate = makeCenteredBox(111.0, 116.0, -97.0, -3.0, 113.0, 287.0);
                    TopoDS_Shape win1  = makeCenteredBox(109.0, 118.0, -80.0, -20.0, 132.0, 168.0);
                    TopoDS_Shape win2  = makeCenteredBox(109.0, 118.0, -80.0, -20.0, 224.0, 260.0);
                    TopoDS_Shape cut1  = BRepAlgoAPI_Cut(plate, win1).Shape();
                    TopoDS_Shape ribbed = BRepAlgoAPI_Cut(cut1, win2).Shape();
                    TopoDS_Shape rootLug = makeCenteredBox(103.5, 112.0, -59.0, -41.0, 279.5, 290.5);
                    TopoDS_Shape interLugA = makeCenteredBox(115.5, 127.0, -40.0, -32.0, 110.0, 120.5);
                    TopoDS_Shape interLugB = makeCenteredBox(115.5, 127.0, -68.0, -60.0, 110.0, 120.5);
                    TopoDS_Shape shvLug1 = makeCenteredBox(111.5, 118.0, -4.5, 11.0, 254.0, 266.0);
                    TopoDS_Shape shvLug2 = makeCenteredBox(111.5, 118.0, -4.5, 11.0, 134.0, 146.0);
                    ribbed = BRepAlgoAPI_Fuse(ribbed, rootLug).Shape();
                    ribbed = BRepAlgoAPI_Fuse(ribbed, interLugA).Shape();
                    ribbed = BRepAlgoAPI_Fuse(ribbed, interLugB).Shape();
                    ribbed = BRepAlgoAPI_Fuse(ribbed, shvLug1).Shape();
                    ribbed = BRepAlgoAPI_Fuse(ribbed, shvLug2).Shape();

                    const uint32_t frameNid = outDoc.addCustomShapePart(
                        asmInner, QStringLiteral("Inner_Ribbed_FlexFrame"), ribbed, QMatrix4x4(), QColor(0x3B, 0x6B, 0xA5));
                    if (const auto* fnd = outDoc.node(frameNid)) {
                        if (const auto* fpr = outDoc.prototype(fnd->protoId)) {
                            innerFlexMeshDump = exportFlexTetMeshJson(
                                *fpr, fnd->worldTransform, 14.0,
                                {QVector3D(108.0f, -50.0f, 285.0f), QVector3D(122.0f, -50.0f, 115.0f)}, 14.0);
                        }
                    }
                    if (pOk) {
                        const float zBays[2] = {155.5f, 244.5f};
                        int pvSeq = 0;
                        for (int bay = 0; bay < 2; ++bay) {
                            QMatrix4x4 sh;
                            sh.translate(116.9f, -50.0f, zBays[bay]);
                            sh.rotate(90.0f, 0.0f, 1.0f, 0.0f);
                            sh.rotate(90.0f, 0.0f, 0.0f, 1.0f);
                            sh.translate(-49.0f, 41.3f, 0.9f);
                            for (const auto& nd : p110Doc.nodes()) {
                                if (nd.isSubAssembly) continue;
                                const auto* pr = p110Doc.prototype(nd.protoId);
                                if (!pr || pr->shape.IsNull()) continue;
                                const auto mp = p110Doc.computeSubtreeRigidMassProperties(nd.nodeId);
                                if (mp.volumeMm3 < 15.0 || nd.name.contains(QLatin1String("covar"), Qt::CaseInsensitive)) continue;
                                QColor col = p110Doc.effectiveNodeColor(nd.nodeId);
                                if (nd.name.contains(QLatin1String("Board"), Qt::CaseInsensitive)) col = QColor(0x16, 0x35, 0x64);
                                else if (nd.name.contains(QLatin1String("3G30C"), Qt::CaseInsensitive) || nd.name.contains(QLatin1String("3G28"), Qt::CaseInsensitive)) col = QColor(0x1E, 0x29, 0x4B);
                                else if (nd.name.contains(QLatin1String("covar"), Qt::CaseInsensitive)) col = QColor(0xD4, 0xAF, 0x37);
                                const QString safeName = QStringLiteral("InnerSolar%1_%2_%3").arg(bay + 1).arg(++pvSeq, 2, 10, QLatin1Char('0')).arg(nd.name.left(12).replace(QLatin1Char(' '), QLatin1Char('_')));
                                outDoc.addCustomShapePart(asmInner, safeName, transformShape(pr->shape, trsfFromQMatrix(sh * nd.worldTransform)), QMatrix4x4(), col);
                            }
                        }
                    }
                    QMatrix4x4 shv1; shv1.translate(116.0f, 8.0f, 260.0f);
                    QMatrix4x4 shv2; shv2.translate(116.0f, 8.0f, 140.0f);
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("Sheave_Inner_Upper"), makeGroovedSheaveY(8.0, 6.5, 2.0), shv1, QColor(0xD9, 0x77, 0x06));
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("Sheave_Inner_Upper_Axle"), makeCylinderAlongY(1.9, 12.0), shv1, QColor(0x94, 0xA3, 0xB8));
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("Sheave_Inner_Lower"), makeGroovedSheaveY(8.0, 6.5, 2.0), shv2, QColor(0xD9, 0x77, 0x06));
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("Sheave_Inner_Lower_Axle"), makeCylinderAlongY(1.9, 12.0), shv2, QColor(0x94, 0xA3, 0xB8));
                    QMatrix4x4 pin2Tr; pin2Tr.translate(122.0f, -50.0f, 115.0f);
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("InterPanel_Hinge_Pin"), makeCylinderAlongY(2.4, 42.0), pin2Tr, QColor(0xE2, 0xE8, 0xF0));
                    outDoc.addCustomShapePart(asmInner, QStringLiteral("Clamp_Inner_RF"), makeCenteredBox(111.0, 116.5, -104.0, -96.0, 240.0, 250.0), QMatrix4x4(), QColor(0xB4, 0x53, 0x09));
                }

                {
                    TopoDS_Shape oPlate = makeCenteredBox(129.5, 134.5, -97.0, -3.0, 113.0, 287.0);
                    TopoDS_Shape oWin1  = makeCenteredBox(128.0, 136.0, -80.0, -20.0, 132.0, 168.0);
                    TopoDS_Shape oWin2  = makeCenteredBox(128.0, 136.0, -80.0, -20.0, 224.0, 260.0);
                    TopoDS_Shape oRib   = BRepAlgoAPI_Cut(BRepAlgoAPI_Cut(oPlate, oWin1).Shape(), oWin2).Shape();
                    TopoDS_Shape oLug   = makeCenteredBox(118.0, 130.0, -59.0, -41.0, 110.0, 120.5);
                    TopoDS_Shape oShvLug = makeCenteredBox(129.5, 134.5, -4.5, 11.0, 159.0, 171.0);
                    oRib = BRepAlgoAPI_Fuse(oRib, oLug).Shape();
                    oRib = BRepAlgoAPI_Fuse(oRib, oShvLug).Shape();
                    outDoc.addCustomShapePart(asmOuter, QStringLiteral("Outer_Ribbed_Frame"), oRib, QMatrix4x4(), QColor(0x64, 0x74, 0x8B));

                    if (pOk) {
                        const float zBays[2] = {155.5f, 244.5f};
                        int pvSeq = 0;
                        for (int bay = 0; bay < 2; ++bay) {
                            QMatrix4x4 sh;
                            sh.translate(128.6f, -50.0f, zBays[bay]);
                            sh.rotate(-90.0f, 0.0f, 1.0f, 0.0f);
                            sh.rotate(90.0f, 0.0f, 0.0f, 1.0f);
                            sh.translate(-49.0f, 41.3f, 0.9f);
                            for (const auto& nd : p110Doc.nodes()) {
                                if (nd.isSubAssembly) continue;
                                const auto* pr = p110Doc.prototype(nd.protoId);
                                if (!pr || pr->shape.IsNull()) continue;
                                const auto mp = p110Doc.computeSubtreeRigidMassProperties(nd.nodeId);
                                if (mp.volumeMm3 < 15.0 || nd.name.contains(QLatin1String("covar"), Qt::CaseInsensitive)) continue;
                                QColor col = p110Doc.effectiveNodeColor(nd.nodeId);
                                if (nd.name.contains(QLatin1String("Board"), Qt::CaseInsensitive)) col = QColor(0x16, 0x35, 0x64);
                                else if (nd.name.contains(QLatin1String("3G30C"), Qt::CaseInsensitive) || nd.name.contains(QLatin1String("3G28"), Qt::CaseInsensitive)) col = QColor(0x1E, 0x29, 0x4B);
                                else if (nd.name.contains(QLatin1String("covar"), Qt::CaseInsensitive)) col = QColor(0xD4, 0xAF, 0x37);
                                const QString safeName = QStringLiteral("OuterSolar%1_%2_%3").arg(bay + 1).arg(++pvSeq, 2, 10, QLatin1Char('0')).arg(nd.name.left(12).replace(QLatin1Char(' '), QLatin1Char('_')));
                                outDoc.addCustomShapePart(asmOuter, safeName, transformShape(pr->shape, trsfFromQMatrix(sh * nd.worldTransform)), QMatrix4x4(), col);
                            }
                        }
                    }

                    QMatrix4x4 shv3; shv3.translate(132.0f, 8.0f, 165.0f);
                    outDoc.addCustomShapePart(asmOuter, QStringLiteral("Sheave_Outer_Sync"), makeGroovedSheaveY(8.0, 6.5, 2.0), shv3, QColor(0xD9, 0x77, 0x06));
                    outDoc.addCustomShapePart(asmOuter, QStringLiteral("Sheave_Outer_Sync_Axle"), makeCylinderAlongY(1.9, 12.0), shv3, QColor(0x94, 0xA3, 0xB8));
                    outDoc.addCustomShapePart(asmOuter, QStringLiteral("Clamp_Outer_RF"), makeCenteredBox(129.0, 134.5, -104.0, -96.0, 195.0, 205.0), QMatrix4x4(), QColor(0xB4, 0x53, 0x09));
                    outDoc.addCustomShapePart(asmOuter, QStringLiteral("Outer_Tip_Feedhorn"), makeCenteredBox(129.0, 137.0, -68.0, -32.0, 285.0, 294.0), QMatrix4x4(), QColor(0xD4, 0xAF, 0x37));
                }

                const QString stepOut = QDir(builtDirPath).filePath(QStringLiteral("satellite-3u-deployable-array.step"));
                QJsonObject dumpA = exportGeoExchangeDump(
                    outDoc, stepOut,
                    {{QStringLiteral("Bus_3U_Platform"), 0},
                     {QStringLiteral("Inner_Deployable_Wing"), 1},
                     {QStringLiteral("Outer_Deployable_Panel"), 2}},
                    {{0, QStringLiteral("航天器3U主平台与UHF天线")},
                     {1, QStringLiteral("一级折展支撑框与内翼阵面")},
                     {2, QStringLiteral("外级折展光伏阵面")}});
                dumpA[QStringLiteral("innerFlexMesh")] = innerFlexMeshDump;
                masterDump[QStringLiteral("caseA")] = dumpA;
            }

            // CASE B: OpenRST Surgical Multi-Pulley Tendon Wrist (5x Scaled mm)
            {
                MxGeo::MxAssemblyDocument rstDoc, outDoc;
                QString err;
                const bool rOk = rstDoc.importCadFile(QDir(srcDir).filePath(QStringLiteral("end_effector_fenestrated.STEP")), err);
                outDoc.resetToEmptyAssembly(QStringLiteral("OpenRST_Surgical_Cable_Wrist"));
                const uint32_t rootId = outDoc.rootNodeId();
                const uint32_t asmBase  = outDoc.createSubAssembly(rootId, QStringLiteral("Surgical_Base_Shaft"));
                const uint32_t asmPitch = outDoc.createSubAssembly(rootId, QStringLiteral("Pitch_Wrist_Clevis"));
                const uint32_t asmJawA  = outDoc.createSubAssembly(rootId, QStringLiteral("Fenestrated_Jaw_A"));
                const uint32_t asmJawB  = outDoc.createSubAssembly(rootId, QStringLiteral("Fenestrated_Jaw_B"));

                QJsonObject jawAFlexDump;
                if (rOk) {
                    QMatrix4x4 sc5;
                    sc5.scale(5.0f, 5.0f, 5.0f);
                    int seq = 0;
                    for (const auto& nd : rstDoc.nodes()) {
                        if (nd.isSubAssembly) continue;
                        const auto* pr = rstDoc.prototype(nd.protoId);
                        if (!pr || pr->shape.IsNull()) continue;
                        const auto mp = rstDoc.computeSubtreeRigidMassProperties(nd.nodeId);
                        const double cy = mp.centroidMm.y();
                        uint32_t parentAsm = asmBase;
                        if (nd.name.contains(QLatin1String("jaw_link_a"), Qt::CaseInsensitive)) parentAsm = asmJawA;
                        else if (nd.name.contains(QLatin1String("jaw_link_b"), Qt::CaseInsensitive)) parentAsm = asmJawB;
                        else if (nd.name.contains(QLatin1String("pitch_link"), Qt::CaseInsensitive) || cy > 13.5) parentAsm = asmPitch;

                        QColor col(0x94, 0xA3, 0xB8);
                        if (nd.name.contains(QLatin1String("bearing"), Qt::CaseInsensitive)) col = QColor(0xD9, 0x77, 0x06);
                        else if (nd.name.contains(QLatin1String("jaw_link_a"), Qt::CaseInsensitive)) col = QColor(0x3B, 0x82, 0xF6);
                        else if (nd.name.contains(QLatin1String("jaw_link_b"), Qt::CaseInsensitive)) col = QColor(0x64, 0x74, 0x8B);
                        else if (nd.name.contains(QLatin1String("pitch_link"), Qt::CaseInsensitive)) col = QColor(0xCB, 0xD5, 0xE1);
                        else if (nd.name.contains(QLatin1String("shaft"), Qt::CaseInsensitive)) col = QColor(0x33, 0x41, 0x55);

                        QMatrix4x4 jawPreOpen;
                        if (parentAsm == asmJawA) {
                            jawPreOpen.translate(0.0f, 112.5f, 0.0f);
                            jawPreOpen.rotate(14.0f, 0.0f, 0.0f, 1.0f);
                            jawPreOpen.translate(0.0f, -112.5f, 0.0f);
                        } else if (parentAsm == asmJawB) {
                            jawPreOpen.translate(0.0f, 112.5f, 0.0f);
                            jawPreOpen.rotate(-14.0f, 0.0f, 0.0f, 1.0f);
                            jawPreOpen.translate(0.0f, -112.5f, 0.0f);
                        }
                        const TopoDS_Shape ws = transformShape(pr->shape, trsfFromQMatrix(jawPreOpen * sc5 * nd.worldTransform));
                        const QString safeName = QStringLiteral("Rst_%1_%2").arg(++seq, 2, 10, QLatin1Char('0')).arg(nd.name.left(20).replace(QLatin1Char(' '), QLatin1Char('_')));
                        const uint32_t newNid = outDoc.addCustomShapePart(parentAsm, safeName, ws, QMatrix4x4(), col);

                        if (parentAsm == asmJawA && jawAFlexDump.isEmpty()) {
                            if (const auto* jnd = outDoc.node(newNid)) {
                                if (const auto* jpr = outDoc.prototype(jnd->protoId)) {
                                    jawAFlexDump = exportFlexTetMeshJson(
                                        *jpr, jnd->worldTransform, 11.5,
                                        {QVector3D(0.0f, 112.5f, 0.0f)}, 8.0);
                                }
                            }
                        }
                    }
                    gp_Ax2 axZ(gp_Pnt(0.0, 162.0, -6.5), gp_Dir(0.0, 0.0, 1.0));
                    outDoc.addCustomShapePart(
                        asmBase, QStringLiteral("Silicone_Tissue_Target"),
                        BRepPrimAPI_MakeCylinder(axZ, 2.6, 13.0).Shape(),
                        QMatrix4x4(), QColor(0x0E, 0xA5, 0xE9));
                }

                const QString stepOut = QDir(builtDirPath).filePath(QStringLiteral("openrst-surgical-wrist.step"));
                QJsonObject dumpB = exportGeoExchangeDump(
                    outDoc, stepOut,
                    {{QStringLiteral("Surgical_Base_Shaft"), 0},
                     {QStringLiteral("Pitch_Wrist_Clevis"), 1},
                     {QStringLiteral("Fenestrated_Jaw_A"), 2},
                     {QStringLiteral("Fenestrated_Jaw_B"), 3}},
                    {{0, QStringLiteral("微创手术器械主轴基座")},
                     {1, QStringLiteral("俯仰腕部铰链支座")},
                     {2, QStringLiteral("左开窗柔性精密抓钳")},
                     {3, QStringLiteral("右开窗对称抓钳")}});
                dumpB[QStringLiteral("jawAFlexMesh")] = jawAFlexDump;
                masterDump[QStringLiteral("caseB")] = dumpB;
            }

            // CASE C: 4-Spool Planar Cable-Driven Parallel Robot (CDPR)
            {
                MxGeo::MxAssemblyDocument cdprDoc, outDoc;
                QString err;
                const bool cOk = cdprDoc.importCadFile(QDir(srcDir).filePath(QStringLiteral("RobotcableComplet.stp")), err);
                outDoc.resetToEmptyAssembly(QStringLiteral("CDPR_FourSpool_Cable_Robot"));
                const uint32_t rootId = outDoc.rootNodeId();
                const uint32_t asmFrame    = outDoc.createSubAssembly(rootId, QStringLiteral("CDPR_Gantry_Frame_And_Spools"));
                const uint32_t asmPlatform = outDoc.createSubAssembly(rootId, QStringLiteral("CDPR_Moving_Platform"));

                QMatrix4x4 rotZ90;
                rotZ90.rotate(-90.0f, 0.0f, 0.0f, 1.0f);
                rotZ90.translate(200.0f, -168.0f, 522.0f);

                QJsonArray spoolsArr, redirectArr, eyeboltArr, pfSolidsInfo;
                if (cOk) {
                    QSet<uint32_t> platNodes;
                    for (const auto& nd : cdprDoc.nodes()) {
                        if (nd.isSubAssembly && nd.name.contains(QLatin1String("Plateform"), Qt::CaseInsensitive)) {
                            for (uint32_t cid : cdprDoc.collectSubtreeNodeIds(nd.nodeId))
                                platNodes.insert(cid);
                        }
                    }
                    int gSeq = 0, pSeq = 0;
                    for (const auto& nd : cdprDoc.nodes()) {
                        if (nd.isSubAssembly) continue;
                        const auto* pr = cdprDoc.prototype(nd.protoId);
                        if (!pr || pr->shape.IsNull()) continue;
                        const auto mp = cdprDoc.computeSubtreeRigidMassProperties(nd.nodeId);
                        if (mp.volumeMm3 < 10.0) continue;

                        const bool isPlat = platNodes.contains(nd.nodeId);
                        TopoDS_Shape ws = transformShape(pr->shape, trsfFromQMatrix(rotZ90 * nd.worldTransform));
                        QColor col = cdprDoc.effectiveNodeColor(nd.nodeId);

                        int rawSolidCount = 0;
                        for (TopExp_Explorer sc(ws, TopAbs_SOLID); sc.More(); sc.Next()) ++rawSolidCount;
                        if (isPlat && rawSolidCount >= 2) {
                            TopoDS_Compound kept;
                            BRep_Builder bb;
                            bb.MakeCompound(kept);
                            int keptCount = 0;
                            for (TopExp_Explorer exp(ws, TopAbs_SOLID); exp.More(); exp.Next()) {
                                Bnd_Box sb;
                                BRepBndLib::Add(exp.Current(), sb);
                                Standard_Real xmin, ymin, zmin, xmax, ymax, zmax;
                                sb.Get(xmin, ymin, zmin, xmax, ymax, zmax);
                                const double diag = std::hypot(xmax - xmin, std::hypot(ymax - ymin, zmax - zmin));
                                pfSolidsInfo.append(QJsonObject{
                                    {QStringLiteral("diag"), diag},
                                    {QStringLiteral("min"), makeVec3(xmin, ymin, zmin)},
                                    {QStringLiteral("max"), makeVec3(xmax, ymax, zmax)}
                                });
                                if (diag > 20.0 && diag < 420.0) {
                                    bb.Add(kept, exp.Current());
                                    ++keptCount;
                                }
                            }
                            if (keptCount == 0) continue;
                            ws = kept;
                            col = QColor(0x25, 0x63, 0xEB);
                        } else if (nd.name.contains(QLatin1String("Ross_Frame"), Qt::CaseInsensitive)) {
                            col = QColor(0x94, 0xA3, 0xB8);
                        } else if (nd.name.contains(QLatin1String("NewSpool"), Qt::CaseInsensitive)) {
                            col = QColor(0xDC, 0x26, 0x26);
                            const QVector3D tc = rotZ90.map(mp.centroidMm);
                            spoolsArr.append(makeVec3(tc.x(), tc.y(), tc.z()));
                        } else if (nd.name.contains(QLatin1String("NewRedirecteur"), Qt::CaseInsensitive)) {
                            col = QColor(0xF5, 0x9E, 0x0B);
                            const QVector3D tc = rotZ90.map(mp.centroidMm);
                            redirectArr.append(makeVec3(tc.x(), tc.y(), tc.z()));
                        } else if (nd.name.contains(QLatin1String("EYEBOLT"), Qt::CaseInsensitive)) {
                            col = QColor(0xD9, 0x77, 0x06);
                            const QVector3D tc = rotZ90.map(mp.centroidMm);
                            eyeboltArr.append(makeVec3(tc.x(), tc.y(), tc.z()));
                        } else if (nd.name.contains(QLatin1String("SupportPlate"), Qt::CaseInsensitive)) {
                            col = QColor(0x33, 0x41, 0x55);
                        }

                        const QString safeName = QStringLiteral("%1_%2_%3")
                            .arg(isPlat ? QStringLiteral("Plat") : QStringLiteral("Frame"))
                            .arg(isPlat ? ++pSeq : ++gSeq, 2, 10, QLatin1Char('0'))
                            .arg(nd.name.left(18).replace(QLatin1Char(' '), QLatin1Char('_')));
                        outDoc.addCustomShapePart(isPlat ? asmPlatform : asmFrame, safeName, ws, QMatrix4x4(), col);
                    }
                }

                const QString stepOut = QDir(builtDirPath).filePath(QStringLiteral("planar-cable-robot-34parts.step"));
                QJsonObject dumpC = exportGeoExchangeDump(
                    outDoc, stepOut,
                    {{QStringLiteral("CDPR_Gantry_Frame_And_Spools"), 0},
                     {QStringLiteral("CDPR_Moving_Platform"), 1}},
                    {{0, QStringLiteral("索驱龙门机架与四卷筒驱动总成")},
                     {1, QStringLiteral("中央滑车动平台总成")}});
                dumpC[QStringLiteral("spools")] = spoolsArr;
                dumpC[QStringLiteral("redirecteurs")] = redirectArr;
                dumpC[QStringLiteral("eyebolts")] = eyeboltArr;
                dumpC[QStringLiteral("pfSolidsInfo")] = pfSolidsInfo;
                masterDump[QStringLiteral("caseC")] = dumpC;
            }

            QFile dumpF(outDir.filePath(QStringLiteral("benchmarks_geometry_dump.json")));
            if (dumpF.open(QIODevice::WriteOnly | QIODevice::Truncate))
                dumpF.write(QJsonDocument(masterDump).toJson(QJsonDocument::Indented));
            modalGuard.stop();
            return 0;
        }

        if (inspectTask == QLatin1String("export_media"))
        {
            window.switchUiTheme(0);
            window.setSnapshotCanvasSize(2560, 1600);
            window.switchToPage(QStringLiteral("运动结果"));

            auto applyCamera = [](MxRender::MxBgfxViewport* vp,
                                  const QVector3D& minPt,
                                  const QVector3D& maxPt,
                                  const QVector3D& eyeDir,
                                  const QVector3D& worldUp,
                                  float distScale) {
                if (!vp) return;
                MxGeo::BBox3D box;
                box.minPt = minPt;
                box.maxPt = maxPt;
                const QVector3D zAxis = eyeDir.normalized();
                QVector3D xAxis = QVector3D::crossProduct(worldUp, zAxis);
                if (xAxis.lengthSquared() < 1e-8f)
                    xAxis = QVector3D(1.0f, 0.0f, 0.0f);
                xAxis.normalize();
                const QVector3D yAxis = QVector3D::crossProduct(zAxis, xAxis).normalized();
                auto& cam = vp->camera();
                cam.setOrthographic(false);
                cam.setOrientation(QQuaternion::fromAxes(xAxis, yAxis, zAxis).normalized());
                cam.fitBounds(box);
                cam.setDistance(cam.effectiveEyeDistance() * distScale);
            };

            struct MediaCaseSpec {
                QString key;
                QString relJson;
                QVector3D boxMin;
                QVector3D boxMax;
                QVector3D eyeDir;
                QVector3D worldUp;
                float distScale;
                double deformScale;
                bool hasAltAngle = false;
                QVector3D altEyeDir{};
                QString altSuffix{};
            };

            const QList<MediaCaseSpec> specs = {
                {
                    QStringLiteral("caseA_aerospace"),
                    QStringLiteral("案例库/03_刚柔耦合与动态应力/05_两级折展天线抗弯馈电线缆与滑轮同步拉索/antenna-deploy-cables.motion.json"),
                    QVector3D(-155.0f, -180.0f, 15.0f),
                    QVector3D(920.0f, 180.0f, 545.0f),
                    QVector3D(0.72f, 1.38f, 0.68f),
                    QVector3D(0.0f, 0.0f, 1.0f),
                    0.88f,
                    1.0,
                    true,
                    QVector3D(0.85f, -1.32f, 0.68f),
                    QStringLiteral("rear")
                },
                {
                    QStringLiteral("caseB_surgical"),
                    QStringLiteral("案例库/03_刚柔耦合与动态应力/06_微创手术器械多滑轮腱绳与柔性抓钳/surgical_wrist_tendon.motion.json"),
                    QVector3D(-36.0f, 2.0f, -28.0f),
                    QVector3D(36.0f, 208.0f, 60.0f),
                    QVector3D(0.88f, -0.48f, 1.08f),
                    QVector3D(0.0f, 0.0f, 1.0f),
                    0.82f,
                    1.0
                },
                {
                    QStringLiteral("caseC_cdpr"),
                    QStringLiteral("案例库/01_基础机构与精密传动/05_四卷筒平面索驱并联机器人多滑轮与脐带线缆/cdpr_four_spool_cables.motion.json"),
                    QVector3D(-650.0f, -160.0f, -235.0f),
                    QVector3D(650.0f, 50.0f, 1190.0f),
                    QVector3D(0.55f, -1.45f, 0.42f),
                    QVector3D(0.0f, 0.0f, 1.0f),
                    0.98f,
                    1.0
                }
            };

            const QString mediaFilter = qEnvironmentVariable("MX_CABLE_MEDIA_FILTER").trimmed();
            QJsonObject manifest;
            {
                QFile prevMf(outDir.filePath(QStringLiteral("media_export_manifest.json")));
                if (prevMf.open(QIODevice::ReadOnly)) {
                    const QJsonDocument prevDoc = QJsonDocument::fromJson(prevMf.readAll());
                    if (prevDoc.isObject())
                        manifest = prevDoc.object();
                }
            }
            for (const auto& sp : specs) {
                if (!mediaFilter.isEmpty() && !sp.key.contains(mediaFilter, Qt::CaseInsensitive))
                    continue;
                const QString jsonPath = resolveRepoCaseJsonPath(sp.relJson);
                resetBlankMotionWorkspace(window);
                QString loadErr, solveErr;
                const bool loaded = !jsonPath.isEmpty() && wb->importMotionModelFile(jsonPath, &loadErr);
                const bool solved = loaded && wb->runSolveScenario(0, &solveErr);
                const auto* res = wb->lastSolvedResult();
                QJsonObject cObj{
                    {QStringLiteral("loaded"), loaded},
                    {QStringLiteral("solved"), solved},
                    {QStringLiteral("error"), loadErr + solveErr},
                    {QStringLiteral("frames"), res ? static_cast<int>(res->frames.size()) : 0}
                };
                if (!solved || !res || res->frames.size() < 10) {
                    manifest[sp.key] = cObj;
                    continue;
                }

                wb->openAnimationAndContourPanel(true);
                wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
                wb->setContourColormap(MxRender::ContourColormapKind::CaeRainbow, true);
                wb->setContourFlexScope(sp.key == QLatin1String("caseB_surgical") ? -1 : -2);
                wb->setDeformationScale(sp.deformScale);
                wb->setAnimationSymbolsVisible(true);
                wb->showCurvePlotDock(false);
                if (auto* pw = wb->plotDockWidget()) {
                    const auto& chs = pw->discoveredChannels();
                    QList<int> candidates;
                    for (int ci = 0; ci < chs.size(); ++ci) {
                        const auto& c = chs[ci];
                        if (c.y.size() < 2 || c.label.contains(QStringLiteral("固连")))
                            continue;
                        auto [itMin, itMax] = std::minmax_element(c.y.begin(), c.y.end());
                        if ((*itMax - *itMin) < 1e-2)
                            continue;
                        const bool isFlexLabel = c.label.contains(QStringLiteral("线束"))
                            || c.label.contains(QStringLiteral("线缆"))
                            || c.label.contains(QStringLiteral("导管"));
                        const bool wantJoint = (c.domainKey == QLatin1String("joints") && c.variableKey == QLatin1String("Coordinate"));
                        const bool wantBodyDisp = (c.domainKey == QLatin1String("bodies") && c.variableKey == QLatin1String("Displacement") && c.entityId != 0
                            && (c.label.contains(QStringLiteral("· X")) || c.label.contains(QStringLiteral("· Z")) || c.label.contains(QStringLiteral("· x")) || c.label.contains(QStringLiteral("· z"))));
                        const bool wantCable = (c.domainKey == QLatin1String("springs") || c.domainKey == QLatin1String("pulleyCables") || c.domainKey == QLatin1String("flexibleCables") || c.domainKey == QLatin1String("tensionCables"))
                            && !c.label.contains(QStringLiteral("扭簧"))
                            && ((isFlexLabel && c.variableKey == QLatin1String("MaxEquivalentStress"))
                                || (!isFlexLabel && (c.variableKey == QLatin1String("MaxTension") || c.variableKey == QLatin1String("Magnitude"))));
                        if (wantJoint || wantBodyDisp || wantCable)
                            candidates.append(ci);
                    }
                    QList<int> picks;
                    for (int ci : candidates) {
                        const auto& y = chs[ci].y;
                        const int mid = y.size() / 2;
                        bool dup = false;
                        for (int pi : picks) {
                            const auto& yp = chs[pi].y;
                            if (std::abs(y.front() - yp.front()) < 0.25 && std::abs(y[mid] - yp[yp.size() / 2]) < 0.25 && std::abs(y.back() - yp.back()) < 0.25) {
                                dup = true;
                                break;
                            }
                        }
                        if (!dup) {
                            picks.append(ci);
                            if (picks.size() >= 5) break;
                        }
                    }
                    if (picks.isEmpty()) {
                        for (int ci = 0; ci < chs.size(); ++ci) {
                            if (chs[ci].entityId != 0 && chs[ci].y.size() >= 2) {
                                picks.append(ci);
                                if (picks.size() >= 4) break;
                            }
                        }
                    }
                    if (!picks.isEmpty()) {
                        pw->clearOverlayCurves();
                        pw->selectChannelByIndex(picks.first());
                        for (int k = 1; k < picks.size(); ++k)
                            pw->addOverlayChannel(picks[k]);
                    }
                    QString cErr;
                    pw->exportPublicationChart(outDir.filePath(sp.key + QStringLiteral("_curves.png")), QSize(1600, 960), &cErr);
                }

                const int totalF = static_cast<int>(res->frames.size());
                const int sampleCount = 48;
                QVector<int> frameIndices;
                for (int i = 0; i < sampleCount; ++i) {
                    frameIndices.push_back(std::clamp((i * (totalF - 1)) / std::max(1, sampleCount - 1), 0, totalF - 1));
                }

                auto captureSeries = [&](const QVector3D& eyeDir, const QString& viewTag, bool withWorkbench) {
                    if (withWorkbench) {
                        wb->showCurvePlotDock(false);
                        window.setSnapshotCanvasSize(2560, 1600);
                    }
                    applyCamera(window.primaryViewport(), sp.boxMin, sp.boxMax, eyeDir, sp.worldUp, sp.distScale);

                    QVector<QImage> mp4Frames, gifFrames;
                    mp4Frames.reserve(frameIndices.size());
                    gifFrames.reserve(frameIndices.size());

                    for (int si = 0; si < frameIndices.size(); ++si) {
                        const int fi = frameIndices[si];
                        if (withWorkbench && window.mainWidget()) {
                            if (QSlider* frameSlider = window.mainWidget()->findChild<QSlider*>()) {
                                if (frameSlider->maximum() >= fi)
                                    frameSlider->setValue(fi);
                            }
                        }
                        wb->seekAnimationFrame(fi);
                        applyCamera(window.primaryViewport(), sp.boxMin, sp.boxMax, eyeDir, sp.worldUp, sp.distScale);
                        wb->syncViewportSymbolsAndPostFrame();
                        QApplication::processEvents();
                        MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                        QImage raw = withWorkbench
                            ? window.captureCompositeScreenshot()
                            : window.primaryViewport()->grabFramebufferImage();
                        if (raw.isNull()) continue;

                        const int peakSampleIdx = (static_cast<int>(frameIndices.size()) * 4) / 5;
                        if (si == 0 || si == frameIndices.size() / 2 || si == peakSampleIdx) {
                            const QString tag = (si == 0) ? QStringLiteral("t0")
                                              : (si == frameIndices.size() / 2 ? QStringLiteral("mid") : QStringLiteral("peak"));
                            raw.save(outDir.filePath(QStringLiteral("%1_%2_%3.png").arg(sp.key, viewTag, tag)));
                        }
                        mp4Frames.push_back(raw.scaled(QSize(1920, 1200), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                        gifFrames.push_back(raw.scaled(QSize(1280, 800), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    }

                    QString vErr, gErr;
                    const bool mp4Ok = MxMotionExt::MotionMediaExporter::writeFramesToVideoFile(
                        outDir.filePath(QStringLiteral("%1_%2.mp4").arg(sp.key, viewTag)), mp4Frames, 24, &vErr);
                    const bool gifOk = MxMotionExt::MotionMediaExporter::writeFramesToVideoFile(
                        outDir.filePath(QStringLiteral("%1_%2.gif").arg(sp.key, viewTag)), gifFrames, 15, &gErr);
                    cObj[viewTag + QStringLiteral("_mp4")] = mp4Ok;
                    cObj[viewTag + QStringLiteral("_gif")] = gifOk;
                };

                captureSeries(sp.eyeDir, QStringLiteral("pure"), false);
                captureSeries(sp.eyeDir, QStringLiteral("workbench"), true);
                if (sp.hasAltAngle) {
                    captureSeries(sp.altEyeDir, sp.altSuffix + QStringLiteral("_pure"), false);
                }
                manifest[sp.key] = cObj;
            }

            QFile mf(outDir.filePath(QStringLiteral("media_export_manifest.json")));
            if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                mf.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
            modalGuard.stop();
            return 0;
        }

        // =====================================================================
        // 1. NEXT-CABLE-TENSION-PRELOAD: 只拉绳索预张力模式 vs 自由长度松弛单向切换
        // =====================================================================
        {
            resetBlankMotionWorkspace(window);
            MotionOcc::NativeMotionDocument doc = wb->motionDocument();
            // 滑块沿 +X 从 x=100 直线牵引到 x=112 mm (0..0.20s)
            addSliderXSetup(doc, QStringLiteral("60.0 * time"), 0.20, 0.005);

            // 绳索 0: 预张力模式 (d0=100, preload=50N, k=100N/mm => freeLen=99.5mm)
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("tensionCables"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("预紧力限位索")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("bodyIId"), 0},
                    {QStringLiteral("bodyJId"), 1},
                    {QStringLiteral("localI"), makeVec3(0.0, 12.0, 0.0)},
                    {QStringLiteral("localJ"), makeVec3(100.0, 12.0, 0.0)},
                    {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                    {QStringLiteral("preloadForce"), 50.0},
                    {QStringLiteral("initialSlack"), 0.0},
                    {QStringLiteral("stiffness"), 100.0},
                    {QStringLiteral("damping"), 0.0},
                    {QStringLiteral("engagementWidth"), 0.05}
                });

            // 绳索 1: 自由长度松弛启动模式 (d0=100 < freeLength=105 => 初态松弛 F=0, d>105 后受力)
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                doc, QStringLiteral("tensionCables"), QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("余量缓冲拉索")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("bodyIId"), 0},
                    {QStringLiteral("bodyJId"), 1},
                    {QStringLiteral("localI"), makeVec3(0.0, -12.0, 0.0)},
                    {QStringLiteral("localJ"), makeVec3(100.0, -12.0, 0.0)},
                    {QStringLiteral("preloadMode"), QStringLiteral("FreeLength")},
                    {QStringLiteral("freeLength"), 105.0},
                    {QStringLiteral("stiffness"), 100.0},
                    {QStringLiteral("damping"), 0.0},
                    {QStringLiteral("engagementWidth"), 0.05}
                });

            wb->applyMotionDocumentDirect(doc);
            QString err;
            const bool solved = wb->runSolveScenario(0, &err);
            const auto* res = wb->lastSolvedResult();
            const auto* chA = findChannel(res, QStringLiteral("tensionCables"), 0, QStringLiteral("Magnitude"));
            const auto* chB = findChannel(res, QStringLiteral("tensionCables"), 1, QStringLiteral("Magnitude"));
            const std::size_t nRows = (chA && chB) ? std::min(chA->values.size(), chB->values.size()) : 0;

            const double fA0 = channelScalarAt(chA, 0);
            const double fAEnd = (nRows > 0) ? channelScalarAt(chA, nRows - 1) : 0.0;
            const double fB0 = channelScalarAt(chB, 0);
            const double fBEarly = (nRows > 4) ? channelScalarAt(chB, 3) : 999.0; // t=0.015s -> d=100.9 < 105
            const double fBEnd = (nRows > 0) ? channelScalarAt(chB, nRows - 1) : 0.0;

            const bool ok = solved && nRows >= 20
                && std::abs(fA0 - 50.0) < 2.5
                && fAEnd > 1150.0
                && std::abs(fB0) < 1e-4 && std::abs(fBEarly) < 1e-4
                && std::abs(fBEnd - 700.0) < 35.0;

            recordCheck(QStringLiteral("NEXT-CABLE-TENSION-PRELOAD"), ok,
                        QStringLiteral("fA(0)=%1N, fA(end)=%2N; fB(0)=%3N, fB(early)=%4N, fB(end)=%5N (err='%6')")
                            .arg(fA0, 0, 'f', 2).arg(fAEnd, 0, 'f', 1)
                            .arg(fB0, 0, 'f', 4).arg(fBEarly, 0, 'f', 4).arg(fBEnd, 0, 'f', 1).arg(err));
        }

        // =====================================================================
        // 2. NEXT-CABLE-PULLEY-CAPSTAN: 多滑轮欧拉绞盘摩擦 T_out/T_in = exp(mu*beta) vs 等张力
        // =====================================================================
        {
            resetBlankMotionWorkspace(window);
            MotionOcc::NativeMotionDocument doc = wb->motionDocument();
            // 滑块沿 +X 拉出 20 mm/s (t=0..0.20s)
            addSliderXSetup(doc, QStringLiteral("20.0 * time"), 0.20, 0.004);

            const QJsonObject pulleyObj{
                {QStringLiteral("bodyId"), 0},
                {QStringLiteral("center"), makeVec3(0.0, 0.0, 40.0)},
                {QStringLiteral("axis"), makeVec3(0.0, 1.0, 0.0)},
                {QStringLiteral("radius"), 15.0},
                {QStringLiteral("wrapSide"), 1},
                {QStringLiteral("frictionCoeff"), 0.25}
            };

            const QJsonObject capstanDef{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("绞盘摩擦滑轮拉索")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("bodyIId"), 0},
                {QStringLiteral("bodyJId"), 1},
                {QStringLiteral("localI"), makeVec3(-60.0, 0.0, 0.0)},
                {QStringLiteral("localJ"), makeVec3(60.0, 0.0, 0.0)},
                {QStringLiteral("tensionMode"), QStringLiteral("CapstanFriction")},
                {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                {QStringLiteral("preloadForce"), 40.0},
                {QStringLiteral("initialSlack"), 0.0},
                {QStringLiteral("stiffness"), 200.0},
                {QStringLiteral("damping"), 0.5},
                {QStringLiteral("engagementWidth"), 0.05},
                {QStringLiteral("visualDiameter"), 3.0},
                {QStringLiteral("pulleys"), QJsonArray{pulleyObj}}
            };
            const QJsonObject equalDef{
                {QStringLiteral("id"), 1},
                {QStringLiteral("name"), QStringLiteral("无摩擦等张力对比拉索")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("bodyIId"), 0},
                {QStringLiteral("bodyJId"), 1},
                {QStringLiteral("localI"), makeVec3(-60.0, 0.0, 0.0)},
                {QStringLiteral("localJ"), makeVec3(60.0, 0.0, 0.0)},
                {QStringLiteral("tensionMode"), QStringLiteral("EqualTension")},
                {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                {QStringLiteral("preloadForce"), 40.0},
                {QStringLiteral("initialSlack"), 0.0},
                {QStringLiteral("stiffness"), 200.0},
                {QStringLiteral("damping"), 0.5},
                {QStringLiteral("engagementWidth"), 0.05},
                {QStringLiteral("visualDiameter"), 3.0},
                {QStringLiteral("pulleys"), QJsonArray{pulleyObj}}
            };
            MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("pulleyCables"), capstanDef);
            MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("pulleyCables"), equalDef);

            const auto previewChain = MotionOcc::evaluatePulleyPreviewChain(capstanDef);
            const double wrapRad = previewChain.wrapAngleRad.empty() ? 0.0 : previewChain.wrapAngleRad.front();
            const double expectedRatio = std::exp(0.25 * wrapRad);

            wb->applyMotionDocumentDirect(doc);
            QString err;
            const bool solved = wb->runSolveScenario(0, &err);
            const auto* res = wb->lastSolvedResult();

            const auto* capI = findChannel(res, QStringLiteral("pulleyCables"), 0, QStringLiteral("AnchorForceI"));
            const auto* capJ = findChannel(res, QStringLiteral("pulleyCables"), 0, QStringLiteral("AnchorForceJ"));
            const auto* capR = findChannel(res, QStringLiteral("pulleyCables"), 0, QStringLiteral("PulleyReaction_1"));
            const auto* eqI  = findChannel(res, QStringLiteral("pulleyCables"), 1, QStringLiteral("AnchorForceI"));
            const auto* eqJ  = findChannel(res, QStringLiteral("pulleyCables"), 1, QStringLiteral("AnchorForceJ"));

            const std::size_t lastIdx = (res && !res->frames.empty()) ? (res->frames.size() - 1) : 0;
            const double tCapI = channelScalarAt(capI, lastIdx);
            const double tCapJ = channelScalarAt(capJ, lastIdx);
            const double tCapR = channelScalarAt(capR, lastIdx);
            const double tEqI  = channelScalarAt(eqI, lastIdx);
            const double tEqJ  = channelScalarAt(eqJ, lastIdx);

            const double capRatio = (tCapI > 1e-3 && tCapJ > 1e-3) ? (std::max(tCapI, tCapJ) / std::min(tCapI, tCapJ)) : 0.0;
            const double eqRatio  = (tEqI > 1e-3 && tEqJ > 1e-3) ? (std::max(tEqI, tEqJ) / std::min(tEqI, tEqJ)) : 0.0;
            const double relErrCapstan = (expectedRatio > 1.0) ? std::abs(capRatio - expectedRatio) / expectedRatio : 1.0;

            const bool ok = solved && wrapRad > 0.3 && tCapR > 50.0
                && relErrCapstan < 0.05
                && std::abs(eqRatio - 1.0) < 0.02;

            recordCheck(QStringLiteral("NEXT-CABLE-PULLEY-CAPSTAN"), ok,
                        QStringLiteral("wrapRad=%1, expectedExp=%2, capstanRatio=%3 (relErr=%4%%), equalRatio=%5, reaction=%6N (err='%7')")
                            .arg(wrapRad, 0, 'f', 3).arg(expectedRatio, 0, 'f', 3)
                            .arg(capRatio, 0, 'f', 3).arg(relErrCapstan * 100.0, 0, 'f', 2)
                            .arg(eqRatio, 0, 'f', 3).arg(tCapR, 0, 'f', 1).arg(err));
        }

        // =====================================================================
        // 3. NEXT-CABLE-BEAM-ANCF-ADAPTIVE: 曲率自适应 1D 离散 + 共旋梁/ANCF 双公式动应力验证
        // =====================================================================
        {
            const QJsonObject adaptiveDef{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("拱形抗弯馈电线缆")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("bodyIId"), 0},
                {QStringLiteral("bodyJId"), 1},
                {QStringLiteral("localI"), makeVec3(0.0, 0.0, 0.0)},
                {QStringLiteral("localJ"), makeVec3(100.0, 0.0, 0.0)},
                {QStringLiteral("formulation"), QStringLiteral("CorotationalBeam")},
                {QStringLiteral("routeMode"), QStringLiteral("Arch")},
                {QStringLiteral("discretizationMode"), QStringLiteral("CurvatureAdaptive")},
                {QStringLiteral("elementCount"), 12},
                {QStringLiteral("endConditionI"), QStringLiteral("Clamped")},
                {QStringLiteral("endConditionJ"), QStringLiteral("Clamped")},
                {QStringLiteral("archHeight"), 45.0},
                {QStringLiteral("archDirection"), makeVec3(0.0, 0.0, 1.0)},
                {QStringLiteral("sectionMode"), QStringLiteral("Circular")},
                {QStringLiteral("outerDiameter"), 6.0},
                {QStringLiteral("innerDiameter"), 0.0},
                {QStringLiteral("youngModulus"), 2000.0},
                {QStringLiteral("poissonRatio"), 0.32},
                {QStringLiteral("density"), 1600.0},
                {QStringLiteral("stressFreeState"), QStringLiteral("Assembled")},
                {QStringLiteral("restLengthScale"), 1.0},
                {QStringLiteral("preloadForce"), 5.0},
                {QStringLiteral("rayleighBeta"), 0.004},
                {QStringLiteral("contactEnabled"), false}
            };
            QJsonObject uniformDef = adaptiveDef;
            uniformDef[QStringLiteral("discretizationMode")] = QStringLiteral("Uniform");

            const auto healthAdapt = MotionOcc::computeCableGeometricHealth(adaptiveDef);
            const auto nodesAdapt = MotionOcc::computeCableDiscretizedNodes(adaptiveDef, 12);
            const auto nodesUniform = MotionOcc::computeCableDiscretizedNodes(uniformDef, 12);

            auto segLen = [](const std::vector<std::array<double, 3>>& pts, std::size_t i) {
                const double dx = pts[i + 1][0] - pts[i][0];
                const double dy = pts[i + 1][1] - pts[i][1];
                const double dz = pts[i + 1][2] - pts[i][2];
                return std::sqrt(dx * dx + dy * dy + dz * dz);
            };
            const bool adaptMidFiner = (nodesAdapt.size() == 13 && nodesUniform.size() == 13)
                && (segLen(nodesAdapt, 5) < segLen(nodesAdapt, 0))
                && (segLen(nodesAdapt, 5) < segLen(nodesUniform, 5));

            bool beamOk = false, ancfOk = false;
            double beamMaxStress = 0.0, ancfMaxStress = 0.0, ancfMaxTen = 0.0;
            bool tube16Sided = false;

            for (const QString& form : {QStringLiteral("CorotationalBeam"), QStringLiteral("ANCFCable")})
            {
                resetBlankMotionWorkspace(window);
                MotionOcc::NativeMotionDocument doc = wb->motionDocument();
                addRigidBodyToDoc(doc, 0, QStringLiteral("固定端座"), true, 100.0, QVector3D(0.0f, 0.0f, 0.0f));
                addRigidBodyToDoc(doc, 1, QStringLiteral("垂向运动臂"), false, 2.0, QVector3D(100.0f, 0.0f, 0.0f));
                MxMotionCore::MxNextMotionBridge::upsertEntity(
                    doc, QStringLiteral("joints"), QJsonObject{
                        {QStringLiteral("id"), 0},
                        {QStringLiteral("name"), QStringLiteral("升降导轨")},
                        {QStringLiteral("enabled"), true},
                        {QStringLiteral("jointType"), QStringLiteral("Translational")},
                        {QStringLiteral("actionBodyId"), 1},
                        {QStringLiteral("baseBodyId"), 0},
                        {QStringLiteral("origin"), makeVec3(100.0, 0.0, 0.0)},
                        {QStringLiteral("axis"), makeVec3(0.0, 0.0, 1.0)}
                    });
                MxMotionCore::MxNextMotionBridge::upsertEntity(
                    doc, QStringLiteral("drives"), QJsonObject{
                        {QStringLiteral("id"), 0},
                        {QStringLiteral("name"), QStringLiteral("末端挠曲激励")},
                        {QStringLiteral("enabled"), true},
                        {QStringLiteral("targetType"), QStringLiteral("Joint")},
                        {QStringLiteral("targetJointId"), 0},
                        {QStringLiteral("motionType"), QStringLiteral("Translation")},
                        {QStringLiteral("controlMode"), QStringLiteral("Position")},
                        {QStringLiteral("expression"), QStringLiteral("-25.0 * (1.0 - COS(3.14159265 * MIN(time / 0.15, 1.0))) / 2.0")}
                    });
                MxMotionCore::MxNextMotionBridge::upsertEntity(
                    doc, QStringLiteral("scenarios"), QJsonObject{
                        {QStringLiteral("id"), 0},
                        {QStringLiteral("name"), QStringLiteral("线缆公式验证方案")},
                        {QStringLiteral("enabled"), true},
                        {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                        {QStringLiteral("endTime"), 0.16},
                        {QStringLiteral("stepSize"), 0.005},
                        {QStringLiteral("presetMode"), QStringLiteral("AUTO")},
                        {QStringLiteral("usePreset"), true},
                        {QStringLiteral("gravity"), makeVec3(0.0, 0.0, 0.0)}
                    });

                QJsonObject cDef = adaptiveDef;
                cDef[QStringLiteral("formulation")] = form;
                MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("flexibleCables"), cDef);
                wb->applyMotionDocumentDirect(doc);

                QString err;
                const bool sOk = wb->runSolveScenario(0, &err);
                const auto* res = wb->lastSolvedResult();
                const auto* chS = findChannel(res, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress"));
                const auto* chT = findChannel(res, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxTension"));
                const double pkS = channelPeakAbs(chS);
                const double pkT = channelPeakAbs(chT);
                const std::size_t nTubeVerts = (res && !res->flexBodies.empty())
                    ? (res->flexBodies.front().referenceNodes.size() / 3)
                    : 0;
                const bool has16Tube = (nTubeVerts >= static_cast<std::size_t>(MotionOcc::kCableTubeSides * 2 + 2))
                    && (((nTubeVerts - 2) % static_cast<std::size_t>(MotionOcc::kCableTubeSides)) == 0);

                if (form == QLatin1String("CorotationalBeam"))
                {
                    beamOk = sOk && pkS > 0.05 && pkT > 0.1 && has16Tube;
                    beamMaxStress = pkS;
                    tube16Sided = has16Tube;
                }
                else
                {
                    ancfOk = sOk && pkS > 0.05 && pkT > 0.1 && has16Tube;
                    ancfMaxStress = pkS;
                    ancfMaxTen = pkT;
                }
            }

            const bool ok = (nodesAdapt.size() == 13) && (healthAdapt.maxAdjacentGradingRatio <= 1.36)
                && adaptMidFiner && beamOk && ancfOk && tube16Sided;

            recordCheck(QStringLiteral("NEXT-CABLE-BEAM-ANCF-ADAPTIVE"), ok,
                        QStringLiteral("grading=%1, adaptMidFiner=%2, BeamPeakStress=%3MPa, ANCFPeakStress=%4MPa, ANCFPeakTen=%5N, 16Sided=%6")
                            .arg(healthAdapt.maxAdjacentGradingRatio, 0, 'f', 3)
                            .arg(adaptMidFiner ? 1 : 0)
                            .arg(beamMaxStress, 0, 'f', 2)
                            .arg(ancfMaxStress, 0, 'f', 2)
                            .arg(ancfMaxTen, 0, 'f', 2)
                            .arg(tube16Sided ? 1 : 0));
        }

        // =====================================================================
        // 4. NEXT-CABLE-OCCT-GEO-PICK: OCCT 滑轮圆柱面与 B-Rep 样条边线智能拾取提取
        // =====================================================================
        int uiPulleyCableId = -1;
        int uiFlexCableId = -1;
        int uiTensionCableId = -1;
        {
            resetBlankMotionWorkspace(window);
            auto& doc = window.assemblyDocument();

            // 1) 创建真实圆柱滑轮实体（半径 16mm，高 12mm，轴线绕 Y 轴，中心 (10, 0, 42)）
            QMatrix4x4 trPulley;
            trPulley.translate(10.0f, -6.0f, 42.0f);
            trPulley.rotate(-90.0f, 1.0f, 0.0f, 0.0f);
            const uint32_t pulleyNodeId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 16.0, 12.0, 0.0, trPulley, QStringLiteral("导向滑轮组件"));

            // 2) 创建真实 B-Spline 空间线缆引导边零件并挂载装配树
            TColgp_Array1OfPnt poles(1, 4);
            poles.SetValue(1, gp_Pnt(0.0, 0.0, 0.0));
            poles.SetValue(2, gp_Pnt(35.0, 15.0, 28.0));
            poles.SetValue(3, gp_Pnt(75.0, 18.0, 30.0));
            poles.SetValue(4, gp_Pnt(110.0, 0.0, 5.0));
            TColStd_Array1OfReal knots(1, 2);
            knots.SetValue(1, 0.0);
            knots.SetValue(2, 1.0);
            TColStd_Array1OfInteger mults(1, 2);
            mults.SetValue(1, 4);
            mults.SetValue(2, 4);
            Handle(Geom_BSplineCurve) bsp = new Geom_BSplineCurve(poles, knots, mults, 3);
            TopoDS_Shape splineShape = BRepBuilderAPI_MakeEdge(bsp).Shape();
            const uint32_t splineNodeId = doc.addCustomShapePart(
                doc.rootNodeId(), QStringLiteral("馈电引导边零件"), splineShape, QMatrix4x4(), QColor(24, 144, 255));

            wb->createBodiesOneKey(false);

            MxMotionCore::MxNextMotionBridge::SmartPulleyPickSeed pulleySeed;
            if (const auto* pNd = doc.node(pulleyNodeId))
            {
                if (const auto* proto = doc.prototype(pNd->protoId))
                {
                    for (std::size_t fi = 1; fi < proto->faceMeta.size(); ++fi)
                    {
                        if (proto->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                        {
                            const MxGeo::SmartPickHit hit = doc.enrichGpuPickHit(
                                pulleyNodeId, MxGeo::TopoKind::Face, static_cast<uint32_t>(fi),
                                QVector3D(10.0f, 0.0f, 120.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                            pulleySeed = MxMotionCore::MxNextMotionBridge::resolvePickToPulleySeed(
                                doc, wb->motionDocument(), hit);
                            if (pulleySeed.valid)
                                break;
                        }
                    }
                }
            }

            std::vector<QVector3D> extractedPts;
            int pickedEdgeBodyId = -1;
            QString edgeSummary;
            if (const auto* sNd = doc.node(splineNodeId))
            {
                if (const auto* proto = doc.prototype(sNd->protoId))
                {
                    if (proto->edgeMap.Extent() >= 1)
                    {
                        const MxGeo::SmartPickHit edgeHit = doc.enrichGpuPickHit(
                            splineNodeId, MxGeo::TopoKind::Edge, 1,
                            QVector3D(50.0f, 15.0f, 100.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                        MxMotionCore::MxNextMotionBridge::extractCableWaypointsFromPickedEdge(
                            doc, wb->motionDocument(), edgeHit, 7, extractedPts, &pickedEdgeBodyId, &edgeSummary);
                    }
                }
            }

            const bool startOk = !extractedPts.empty() && (extractedPts.front() - QVector3D(0.0f, 0.0f, 0.0f)).length() < 0.25f;
            const bool endOk   = !extractedPts.empty() && (extractedPts.back()  - QVector3D(110.0f, 0.0f, 5.0f)).length() < 0.25f;
            const bool midElevated = extractedPts.size() == 7 && extractedPts[3].z() > 15.0f;

            // 同步构造 3 类线缆实体供下一步 Test 5 窄侧栏 UI 与 D3D11 3D 预览校验
            MotionOcc::NativeMotionDocument mdoc = wb->motionDocument();
            int bGround = -1, bMove = -1;
            for (const auto& bv : mdoc.collection(QStringLiteral("bodies")))
            {
                const int bid = bv.toObject().value(QStringLiteral("id")).toInt(-1);
                if (bv.toObject().value(QStringLiteral("isFixed")).toBool()) bGround = bid;
                else if (bMove < 0) bMove = bid;
            }
            if (bGround < 0) bGround = 0;
            if (bMove < 0) bMove = bGround;

            uiTensionCableId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                mdoc, QStringLiteral("tensionCables"), QJsonObject{
                    {QStringLiteral("id"), -1},
                    {QStringLiteral("name"), QStringLiteral("只拉预紧拉索")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("bodyIId"), bGround},
                    {QStringLiteral("bodyJId"), bMove},
                    {QStringLiteral("localI"), makeVec3(-25.0, -25.0, 10.0)},
                    {QStringLiteral("localJ"), makeVec3(85.0, -25.0, 15.0)},
                    {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                    {QStringLiteral("preloadForce"), 45.0},
                    {QStringLiteral("initialSlack"), 0.0},
                    {QStringLiteral("stiffness"), 320.0}
                });

            uiPulleyCableId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                mdoc, QStringLiteral("pulleyCables"), QJsonObject{
                    {QStringLiteral("id"), -1},
                    {QStringLiteral("name"), QStringLiteral("OCCT拾取滑轮拉索")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("bodyIId"), bGround},
                    {QStringLiteral("bodyJId"), bMove},
                    {QStringLiteral("localI"), makeVec3(-30.0, 0.0, 18.0)},
                    {QStringLiteral("localJ"), makeVec3(70.0, 0.0, 18.0)},
                    {QStringLiteral("tensionMode"), QStringLiteral("CapstanFriction")},
                    {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                    {QStringLiteral("preloadForce"), 35.0},
                    {QStringLiteral("stiffness"), 500.0},
                    {QStringLiteral("visualDiameter"), 4.0},
                    {QStringLiteral("pulleys"), QJsonArray{QJsonObject{
                        {QStringLiteral("bodyId"), std::max(0, pulleySeed.bodyId)},
                        {QStringLiteral("center"), makeVec3(pulleySeed.centerMm.x(), pulleySeed.centerMm.y(), pulleySeed.centerMm.z())},
                        {QStringLiteral("axis"), makeVec3(pulleySeed.axisDir.x(), pulleySeed.axisDir.y(), pulleySeed.axisDir.z())},
                        {QStringLiteral("radius"), pulleySeed.radiusMm},
                        {QStringLiteral("wrapSide"), 1},
                        {QStringLiteral("frictionCoeff"), 0.12}
                    }}}
                });

            QJsonArray wpArr;
            for (std::size_t wi = 1; wi + 1 < extractedPts.size(); ++wi)
            {
                wpArr.append(QJsonObject{
                    {QStringLiteral("bodyId"), -1},
                    {QStringLiteral("point"), makeVec3(extractedPts[wi].x(), extractedPts[wi].y(), extractedPts[wi].z())},
                    {QStringLiteral("clampMode"), QStringLiteral("Free")}
                });
            }
            uiFlexCableId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                mdoc, QStringLiteral("flexibleCables"), QJsonObject{
                    {QStringLiteral("id"), -1},
                    {QStringLiteral("name"), QStringLiteral("OCCT样条抗弯线缆")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("bodyIId"), bGround},
                    {QStringLiteral("bodyJId"), bMove},
                    {QStringLiteral("localI"), makeVec3(0.0, 0.0, 0.0)},
                    {QStringLiteral("localJ"), makeVec3(110.0, 0.0, 5.0)},
                    {QStringLiteral("formulation"), QStringLiteral("CorotationalBeam")},
                    {QStringLiteral("routeMode"), QStringLiteral("Waypoints")},
                    {QStringLiteral("discretizationMode"), QStringLiteral("CurvatureAdaptive")},
                    {QStringLiteral("elementCount"), 14},
                    {QStringLiteral("outerDiameter"), 6.0},
                    {QStringLiteral("youngModulus"), 2200.0},
                    {QStringLiteral("waypoints"), wpArr}
                });

            wb->applyMotionDocumentDirect(mdoc);

            const bool ok = pulleySeed.valid && pulleySeed.bodyId >= 0
                && std::abs(pulleySeed.radiusMm - 16.0) < 0.25
                && extractedPts.size() == 7 && startOk && endOk && midElevated;

            recordCheck(QStringLiteral("NEXT-CABLE-OCCT-GEO-PICK"), ok,
                        QStringLiteral("pulleySeed=(valid:%1, r=%2mm, body=%3), edgeWaypoints=%4 (midZ=%5mm)")
                            .arg(pulleySeed.valid ? 1 : 0).arg(pulleySeed.radiusMm, 0, 'f', 2)
                            .arg(pulleySeed.bodyId).arg(extractedPts.size())
                            .arg(extractedPts.size() > 3 ? extractedPts[3].z() : 0.0, 0, 'f', 2));
        }

        // =====================================================================
        // 5. NEXT-CABLE-UI-AND-BGFX-PREVIEW: 窄侧栏三套面板布局 + D3D11 三维 16 边管柱与滑轮槽轮预览
        // =====================================================================
        {
            window.switchUiTheme(0);
            bool panelsOk = true;
            int maxObservedChildMinW = 0;

            auto checkAndGrabPanel = [&](const QString& pngName) {
                QApplication::processEvents();
                QWidget* panel = window.mainWidget();
                if (!panel)
                {
                    panelsOk = false;
                    return false;
                }
                for (QWidget* ch : panel->findChildren<QWidget*>())
                {
                    if (ch->isVisibleTo(panel))
                        maxObservedChildMinW = std::max(maxObservedChildMinW, ch->minimumWidth());
                }
                if (panel->minimumWidth() > 250)
                    panelsOk = false;
                if (!pngName.isEmpty())
                {
                    const int w = std::min(250, std::max(220, panel->width()));
                    const int h = std::max(560, panel->height());
                    panel->resize(w, h);
                    QApplication::processEvents();
                    // 面板外框合格仍可能截断子控件，按实际可见的交互行及操作条检查。
                    QFile geometry(outDir.filePath(pngName + ".layout.txt"));
                    if (!geometry.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
                    QTextStream summary(&geometry);
                    summary.setCodec("UTF-8");
                    summary << "panel " << panel->width() << " x " << panel->height() << '\n';
                    for (auto* c : panel->findChildren<QWidget*>()) {
                        if (!c->isVisibleTo(panel) || c->isWindow() || c->width() <= 0 || c->height() <= 0) continue;
                        const auto x = c->mapTo(panel, QPoint()).x();
                        const QString id = c->objectName();
                        const bool action = c->inherits("QPushButton");
                        const bool control = c->inherits("QComboBox") || c->inherits("QLineEdit")
                            || c->inherits("QToolButton") || action;
                        const bool lost = x < -1 || x + c->width() > panel->width() + 1;
                        if (lost || control || id.startsWith("native_") || id.startsWith("mxCable_"))
                            summary << (lost ? "overflow " : "         ") << c->metaObject()->className()
                                    << ' ' << id << " x=" << x << " w=" << c->width()
                                    << " min=" << c->minimumWidth() << " hint=" << c->minimumSizeHint().width()
                                    << " y=" << c->mapTo(panel, QPoint()).y() << '\n';
                        if (lost && control) panelsOk = false;
                    }
                    const QPixmap pm = panel->grab();
                    return !pm.isNull() && pm.save(outDir.filePath(pngName));
                }
                return true;
            };

            wb->openStopOrCableEditorPanel(QStringLiteral("tensionCables"), uiTensionCableId);
            const bool tensionPanelOk = checkAndGrabPanel(QString());
            const bool hasSpansInPanel = !window.postRenderState().spanGlyphs.empty();

            wb->openPulleyCableEditorPanel(uiPulleyCableId);
            const bool pulleyPanelSaved = checkAndGrabPanel(QStringLiteral("cable_next_panel_pulley.png"));
            const bool hasPulleysInPanel = !window.postRenderState().pulleyCables.empty();

            wb->openFlexibleCableEditorPanel(uiFlexCableId);
            const bool flexPanelSaved = checkAndGrabPanel(QStringLiteral("cable_next_panel_flexible.png"));
            const bool hasRoutesInPanel = !window.postRenderState().cableRoutes.empty();

            // 退出单实体编辑态进入前处理总览态，验证三类线缆与滑轮三维符号同屏协同预览
            window.unEditInfoWindow();
            QApplication::processEvents();
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            wb->syncViewportSymbolsAndPostFrame();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage pre3d = window.primaryViewport()->grabFramebufferImage();
            const bool savedPre3d = !pre3d.isNull() && pre3d.save(outDir.filePath(QStringLiteral("cable_next_pre_preview_3d.png")));
            const int buckets3d = countDistinctRgbBuckets(pre3d);

            const bool hasRoutes = hasRoutesInPanel && !window.postRenderState().cableRoutes.empty();
            const bool hasPulleys = hasPulleysInPanel && !window.postRenderState().pulleyCables.empty();
            const bool hasSpans = hasSpansInPanel && !window.postRenderState().spanGlyphs.empty();

            const bool ok = panelsOk && tensionPanelOk && pulleyPanelSaved && flexPanelSaved
                && savedPre3d && buckets3d >= 25 && hasRoutes && hasPulleys && hasSpans;

            recordCheck(QStringLiteral("NEXT-CABLE-UI-AND-BGFX-PREVIEW"), ok,
                        QStringLiteral("maxChildMinW=%1px, routes=%2, pulleys=%3, spans=%4, 3dBuckets=%5")
                            .arg(maxObservedChildMinW)
                            .arg(window.postRenderState().cableRoutes.size())
                            .arg(window.postRenderState().pulleyCables.size())
                            .arg(window.postRenderState().spanGlyphs.size())
                            .arg(buckets3d));
        }

        // =====================================================================
        MxTests::runCablePanelRoundTrip(window, uiFlexCableId, uiPulleyCableId, recordCheck);
        // 完整运行也必须执行面板检查。核对实际项目名，避免重复一项恰好抵消缺项。
        QSet<QString> expectedChecks{
            "NEXT-CABLE-TENSION-PRELOAD", "NEXT-CABLE-PULLEY-CAPSTAN",
            "NEXT-CABLE-BEAM-ANCF-ADAPTIVE", "NEXT-CABLE-OCCT-GEO-PICK",
            "NEXT-CABLE-UI-AND-BGFX-PREVIEW", "NEXT-CABLE-PANEL-FLEX-PATH",
            "NEXT-CABLE-PANEL-SECTION", "NEXT-CABLE-PANEL-FLEX-DIRECTION",
            "NEXT-CABLE-PANEL-PULLEY-DIRECTION", "NEXT-CABLE-PANEL-FLEX-STRETCH",
            "NEXT-CABLE-PANEL-GUIDES", "NEXT-CABLE-PANEL-WINCH"
        };
        const auto finishChecks = [&](const QString& path) {
            if (completedChecks != expectedChecks || passCount + failCount != expectedChecks.size()) {
                auto absent=(expectedChecks-completedChecks).values();
                auto unexpected=(completedChecks-expectedChecks).values();
                std::sort(absent.begin(),absent.end());
                std::sort(unexpected.begin(),unexpected.end());
                recordCheck("NEXT-CABLE-COVERAGE",false,
                    QStringLiteral("实际 %1，预计 %2，缺少 [%3]，额外 [%4]，重复 %5")
                        .arg(passCount+failCount).arg(expectedChecks.size())
                        .arg(QStringList(absent).join(", ")).arg(QStringList(unexpected).join(", "))
                        .arg(passCount+failCount-completedChecks.size()));
            }
            QFile report(outDir.filePath(path));
            if (!report.open(QIODevice::WriteOnly|QIODevice::Truncate|QIODevice::Text)) return 1;
            QTextStream ts(&report);
            ts.setCodec("UTF-8");
            for (const auto& line : reportLines) ts << line << '\n';
            ts << QStringLiteral("SUMMARY: %1 PASS, %2 FAIL\n").arg(passCount).arg(failCount);
            ts.flush();
            return failCount==0 && ts.status()==QTextStream::Ok && report.flush() ? 0 : 1;
        };
        if (inspectTask == QLatin1String("panels")) {
            modalGuard.stop();
            return finishChecks(QStringLiteral("cable_panels_report.txt"));
        }
        expectedChecks.unite(QSet<QString>{
            "NEXT-CABLE-AEROSPACE-LIFT", "NEXT-CABLE-AEROSPACE-SOLVE", "NEXT-CABLE-BEND-LOCATE",
            "NEXT-CABLE-CONTOUR-AND-GAUGE", "NEXT-CABLE-XIAOMAI-AGENT",
            "NEXT-CABLE-FOUR-WINCHES", "NEXT-CABLE-SURGICAL-AND-CDPR"
        });

        // 6. NEXT-CABLE-AEROSPACE-SOLVE: 两级折展天线抗弯馈电线缆与双滑轮同步拉索案例求解
        // =====================================================================
        const QString aerospacePath = resolveAerospaceCaseJsonPath();
        {
            resetBlankMotionWorkspace(window);
            QString loadErr, solveErr;
            const bool loaded = !aerospacePath.isEmpty() && wb->importMotionModelFile(aerospacePath, &loadErr);
            const bool solved = loaded && wb->runSolveScenario(0, &solveErr);
            const auto* res = wb->lastSolvedResult();

            const auto* fcStress = findChannel(res, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress"));
            const auto* pcTen    = findChannel(res, QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension"));
            const auto* tcForce  = findChannel(res, QStringLiteral("tensionCables"), 0, QStringLiteral("Magnitude"));

            const double peakStress = channelPeakAbs(fcStress);
            const double peakPulley = channelPeakAbs(pcTen);
            const double peakTen    = channelPeakAbs(tcForce);
            double rootAngleDeg = 0.0, interAngleDeg = 0.0;
            if (res && !res->frames.empty() && !res->frames.back().joints.empty()) {
                rootAngleDeg = std::abs(res->frames.back().joints.front().position);
                if (res->frames.back().joints.size() > 1)
                    interAngleDeg = res->frames.back().joints[1].position;
            }
            QString bodyDiag;
            if (res && !res->frames.empty()) {
                for (const auto& bs : res->frames.back().bodies) {
                    bodyDiag += QStringLiteral(" b%1(%2,%3,%4)").arg(bs.bodyId).arg(bs.positionMm[0], 0, 'f', 1).arg(bs.positionMm[1], 0, 'f', 1).arg(bs.positionMm[2], 0, 'f', 1);
                }
            }

            const bool finished=finishedCableCase(res,251,1.25,solveErr);
            const bool ok = loaded && solved && finished
                && peakStress > 0.1 && peakStress < 500.0
                && peakPulley >= 20.0 && peakPulley < 500.0
                && peakTen >= 15.0 && peakTen < 500.0
                && std::abs(rootAngleDeg - 90.0) < 3.5
                && std::abs(interAngleDeg - 180.0) < 3.5;

            QString liftSummary;
            const bool liftOK=checkAntennaLift(res,liftSummary);
            recordCheck(QStringLiteral("NEXT-CABLE-AEROSPACE-LIFT"),liftOK,liftSummary);
            recordCheck(QStringLiteral("NEXT-CABLE-AEROSPACE-SOLVE"), ok,
                        QStringLiteral("loaded=%1, frames=%2, rootAngle=%3°, interAngle=%4°, cableMaxStress=%5MPa, pulleyMaxTen=%6N, tensionEnd=%7N [%8] (err='%9')")
                            .arg(loaded ? 1 : 0)
                            .arg(res ? static_cast<int>(res->frames.size()) : 0)
                            .arg(rootAngleDeg, 0, 'f', 2)
                            .arg(interAngleDeg, 0, 'f', 2)
                            .arg(peakStress, 0, 'f', 2)
                            .arg(peakPulley, 0, 'f', 2)
                            .arg(peakTen, 0, 'f', 2)
                            .arg(bodyDiag.trimmed())
                            .arg(loadErr + solveErr));
        }

        // =====================================================================
        // 7. NEXT-CABLE-CONTOUR-AND-GAUGE: 管状线缆动应力云图、虚拟应变片、Scope(-3/-4) 隔离与内部环线消隐
        // =====================================================================
        {
            const auto* res = wb->lastSolvedResult();
            bool gaugeOk = false, suppressWireOk = false, scopeFilterOk = false;
            double gaugePeak = 0.0;

            if (res && !res->flexBodies.empty())
            {
                const MotionOcc::RigidFlexResult* cableFb = nullptr;
                for (const auto& fb : res->flexBodies)
                {
                    if (fb.bodyId <= -10000)
                    {
                        cableFb = &fb;
                        break;
                    }
                }
                if (cableFb)
                {
                    MxMotionCore::MxFlexStressEvaluator eval;
                    if (wb->lastPreparedInput() && eval.build(*cableFb,1800.,.32,MotionOcc::supportsCableStress(
                        *res,cableFb->bodyId,wb->lastPreparedInput()->document)))
                    {
                        const auto g = eval.evaluateVirtualGauge(
                            *cableFb, res->frames, MxMotionCore::FlexDynamicQuantity::VonMisesStress, -1);
                        gaugePeak = g.maxValue;
                        gaugeOk = g.valid && gaugePeak > 0.05 &&
                        !eval.supports(MxMotionCore::FlexDynamicQuantity::MaxPrincipalStress) &&
                        !eval.supports(MxMotionCore::FlexDynamicQuantity::StrainXX);

                        std::vector<float> xyz, scalars;
                        float mn = 0.0f, mx = 0.0f;
                        QVector3D hot;
                        const std::size_t pf = static_cast<std::size_t>(std::max(0, g.peakFrameIndex));
                        if (eval.evaluateFrame(*cableFb, pf, pf, 0.0, 5.0,
                                               MxMotionCore::FlexDynamicQuantity::VonMisesStress,
                                               xyz, scalars, mn, mx, hot))
                        {
                            std::vector<MxGeo::RenderSolidVertex> tris;
                            std::vector<MxGeo::RenderEdgeVertex> wires;
                            MxRender::MxPostOverlayBuilder::buildDeformedContourPrimitives(
                                xyz, scalars, cableFb->tetrahedra, cableFb->surfaceTriangles,
                                mn, mx, MxRender::ContourColormapKind::CaeRainbow, true, 12,
                                false, QVector3D(0.0f, 0.0f, 1.0f), 0.0f,
                                true, tris, wires, /*suppressInternalWireframe=*/true);
                            suppressWireOk = !tris.empty() && wires.empty();
                        }
                    }
                }
            }

            wb->openAnimationAndContourPanel(true);
            wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
            wb->setContourColormap(MxRender::ContourColormapKind::CaeRainbow, true);
            wb->setDeformationScale(1.0);
            wb->jumpToPeakFlexHotspotFrame();

            wb->setContourFlexScope(-4); // 仅线缆与拉索
            // 独立扫描已保存的曲率列，核对跳帧、首个超限及视口坐标。
            auto verifyCableBends = [&] {
                auto* panel=window.mainWidget();
                if (!panel || !res || res->frames.size()<2) return false;
                auto* minimum=panel->findChild<QPushButton*>("motionCableMinimum");
                auto* first=panel->findChild<QPushButton*>("motionCableFirstViolation");
                auto* label=panel->findChild<QLabel*>("motionCableRadius");
                if (!minimum || !first || !label || !label->isVisibleTo(panel)) return false;
                int maxFrame=-1, firstFrame=-1, maxId=-1, firstId=-1;
                double peak=0.;
                for (const auto& c:res->channels) {
                    if (c.sourceType!="flexibleCables" || c.variable!="PeakCurvature") continue;
                    if (c.values.size()!=res->frames.size()) return false;
                    const auto* limit=findChannel(res,c.sourceType,c.sourceId,"MinBendLimit");
                    for (size_t i=0;i<c.values.size();++i) {
                        if (c.values[i]>peak) {peak=c.values[i];maxFrame=int(i);maxId=c.sourceId;}
                        if (limit && i<limit->values.size() && c.values[i]*limit->values[i]>1.+1.e-9 &&
                            (firstFrame<0 || int(i)<firstFrame)) {firstFrame=int(i);firstId=c.sourceId;}
                    }
                }
                if (maxFrame<0 || !minimum->isEnabled() || first->isEnabled()!=(firstFrame>=0)) return false;
                const auto jump=[&](QPushButton* action,int frame,int id) {
                    const auto* xyz=findChannel(res,"flexibleCables",id,"BendPoint");
                    if (!xyz || xyz->values.size()!=res->frames.size()*3) return false;
                    wb->seekAnimationFrame(frame?0:1);
                    wb->setAnimationPlaying(true);
                    action->click();
                    if (wb->isAnimationPlaying() || wb->currentAnimationFrameIndex()!=frame ||
                        wb->currentAnimationTimeSec()!=res->frames[frame].seconds) return false;
                    const auto& v=xyz->values;
                    QVector3D expected{float(v[3*frame]),float(v[3*frame+1]),float(v[3*frame+2])};
                    for (const auto& m:window.sceneSelection().transientPointMarkers)
                        if ((m.worldPos-expected).length()<1.e-4f) return true;
                    return false;
                };
                if (!jump(minimum,maxFrame,maxId)) return false;
                if (firstFrame>=0 && !jump(first,firstFrame,firstId)) return false;
                wb->seekAnimationTime(.5*(res->frames[0].seconds+res->frames[1].seconds));
                if (!label->text().contains("近帧") || !window.sceneSelection().transientPointMarkers.empty()) return false;
                wb->setContourFlexScope(-3);
                if (label->isVisibleTo(panel) || !window.sceneSelection().transientPointMarkers.empty()) return false;
                wb->setContourFlexScope(-4);
                return label->isVisibleTo(panel);
            };
            const bool checkedBends=verifyCableBends();
            wb->setAnimationPlaying(false);
            wb->setContourFlexScope(-4);
            wb->jumpToPeakFlexHotspotFrame();
            auto* bendReadout=window.mainWidget()?window.mainWidget()->findChild<QLabel*>("motionCableRadius"):nullptr;
            recordCheck(QStringLiteral("NEXT-CABLE-BEND-LOCATE"), checkedBends,
                        bendReadout?bendReadout->text()+" / "+bendReadout->toolTip():QStringLiteral("缺少半径读数"));
            const auto& cableBatches=window.postRenderState().deformedFlexBatches;
            const std::size_t cableOnlyCount=cableBatches.size();
            int fields=0,context=0;
            for (const auto& batch:cableBatches) {
                if (batch.solidTris.empty()) continue;
                if (batch.bodyId<=-10000 && batch.bodyId>-20000 && batch.hasScalarField) ++fields;
                if (batch.bodyId<=-20000 && !batch.hasScalarField && !batch.hasHotspot &&
                    std::all_of(batch.solidTris.begin(),batch.solidTris.end(),[&](const auto& vertex) {
                        return vertex.abgr==batch.solidTris.front().abgr;
                    })) ++context;
            }
            wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::DisplacementTotal);
            const auto& displacement=window.postRenderState().deformedFlexBatches;
            const bool allDisplacements=displacement.size()==5 &&
                std::all_of(displacement.begin(),displacement.end(),[](const auto& b) {
                    return b.hasScalarField && b.bodyId<=-10000 && !b.solidTris.empty();
                });
            wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
            wb->setContourFlexScope(-3); // 仅结构柔体（含内翼CNC带筋柔性主框）
            const std::size_t structOnlyCount = window.postRenderState().deformedFlexBatches.size();
            scopeFilterOk = cableOnlyCount==5 && fields==2 && context==3 && allDisplacements && structOnlyCount>=1;

            wb->setContourFlexScope(-1);
            wb->showCurvePlotDock(false);
            window.switchToPage(QStringLiteral("运动结果"));
            window.switchUiTheme(0);
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            wb->syncViewportSymbolsAndPostFrame();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage contourVp = window.primaryViewport()->grabFramebufferImage();
            const QImage compositeShot = window.captureCompositeScreenshot();
            const bool savedVp = !contourVp.isNull() && contourVp.save(outDir.filePath(QStringLiteral("cable_next_aerospace_contour_vp.png")));
            const bool savedComp = !compositeShot.isNull()
                && compositeShot.size() == QSize(2560, 1600)
                && compositeShot.save(outDir.filePath(QStringLiteral("cable_next_aerospace_composite_2560x1600.png")));
            const int vpBuckets = countDistinctRgbBuckets(contourVp);

            const bool ok = gaugeOk && suppressWireOk && scopeFilterOk && savedVp && savedComp && vpBuckets >= 30;
            recordCheck(QStringLiteral("NEXT-CABLE-CONTOUR-AND-GAUGE"), ok,
                        QStringLiteral("gaugePeak=%1MPa, suppressWire=%2, scope(-4/-3)=(%3/%4), vpBuckets=%5, comp=%6x%7, fields=%8, neutral=%9, allMoved=%10")
                            .arg(gaugePeak, 0, 'f', 2)
                            .arg(suppressWireOk ? 1 : 0)
                            .arg(cableOnlyCount).arg(structOnlyCount)
                            .arg(vpBuckets)
                            .arg(compositeShot.width()).arg(compositeShot.height()).arg(fields).arg(context).arg(allDisplacements));
        }

        // =====================================================================
        // 8. NEXT-CABLE-XIAOMAI-AGENT: 小迈 AI 工具数组向量归一化、弯曲健康体检与全模型诊断预警
        // =====================================================================
        {
            auto* engine = window.xiaoMaiWorkbench() ? window.xiaoMaiWorkbench()->toolEngine() : nullptr;
            bool toolOk = false;
            int diagWarnCount = 0;
            bool bendTooTight = false;
            bool docValidAfterTools = false;

            if (engine)
            {
                bool mutated1 = false, mutated2 = false;
                QString trace1, trace2, traceDiag;

                // 故意给定急弯（R/D < 3.0）及 JSON 数组型坐标，检验小迈自动转 {x,y,z} 对象与健康诊断
                const QJsonObject flexRes = engine->executeTool(
                    QStringLiteral("motion_add_entity"),
                    QJsonObject{
                        {QStringLiteral("collection"), QStringLiteral("flexibleCables")},
                        {QStringLiteral("data"), QJsonObject{
                            {QStringLiteral("name"), QStringLiteral("小迈急弯告警测试线缆")},
                            {QStringLiteral("bodyIId"), 0},
                            {QStringLiteral("bodyJId"), 1},
                            {QStringLiteral("localI"), QJsonArray{0.0, 0.0, 0.0}},
                            {QStringLiteral("localJ"), QJsonArray{20.0, 0.0, 0.0}},
                            {QStringLiteral("routeMode"), QStringLiteral("Waypoints")},
                            {QStringLiteral("outerDiameter"), 10.0},
                        {QStringLiteral("minimumBendRadius"), 32.0},
                            {QStringLiteral("waypoints"), QJsonArray{
                                QJsonObject{{QStringLiteral("bodyId"), -1}, {QStringLiteral("point"), QJsonArray{10.0, 0.0, 12.0}}, {QStringLiteral("clampMode"), QStringLiteral("Free")}}
                            }}
                        }}
                    },
                    &mutated1, &trace1);

                const QJsonObject pulRes = engine->executeTool(
                    QStringLiteral("motion_add_entity"),
                    QJsonObject{
                        {QStringLiteral("collection"), QStringLiteral("pulleyCables")},
                        {QStringLiteral("data"), QJsonObject{
                            {QStringLiteral("name"), QStringLiteral("小迈数组滑轮坐标测试")},
                            {QStringLiteral("bodyIId"), 0},
                            {QStringLiteral("bodyJId"), 2},
                            {QStringLiteral("localI"), QJsonArray{-10.0, 0.0, 10.0}},
                            {QStringLiteral("localJ"), QJsonArray{250.0, 0.0, 10.0}},
                            {QStringLiteral("pulleys"), QJsonArray{
                                QJsonObject{
                                    {QStringLiteral("bodyId"), 1},
                                    {QStringLiteral("center"), QJsonArray{50.0, 0.0, 35.0}},
                                    {QStringLiteral("axis"), QJsonArray{0.0, 1.0, 0.0}},
                                    {QStringLiteral("radius"), 10.0},
                                    {QStringLiteral("wrapSide"), 1},
                                    {QStringLiteral("frictionCoeff"), 0.15}
                                }
                            }}
                        }}
                    },
                    &mutated2, &trace2);

                const QJsonObject diagRes = engine->executeTool(
                    QStringLiteral("motion_diagnose_and_clone"),
                    QJsonObject{{QStringLiteral("action"), QStringLiteral("Diagnose")}},
                    nullptr, &traceDiag);

                const QJsonObject flexData = flexRes.value(QStringLiteral("data")).toObject();
                const QJsonObject pulData  = pulRes.value(QStringLiteral("data")).toObject();
                const QJsonObject diagData = diagRes.value(QStringLiteral("data")).toObject();

                bendTooTight = flexData.value(QStringLiteral("cableHealth")).toObject().value(QStringLiteral("bendRadiusTooTight")).toBool(false);
                diagWarnCount = diagData.value(QStringLiteral("cableWarnings")).toArray().size();

                const QJsonObject storedFlex = flexData.value(QStringLiteral("entity")).toObject();
                auto unlimited=storedFlex;
                unlimited.remove("minimumBendRadius");
                const auto actual=MotionOcc::computeCableGeometricHealth(unlimited);
                const auto field=flexData.value("cableHealth").toObject();
                const bool checked=field.value("limitEnabled").toBool() &&
                    field.value("minimumBendRadius").toDouble()==32. &&
                    !actual.bendRadiusTooTight && actual.minBendRadiusMm>0. && actual.minBendRadiusMm<32. &&
                    std::abs(actual.minBendRadiusMm-field.value("minBendRadiusMm").toDouble())<1.e-8 &&
                    field.value("stationMm").toDouble()>0. && field.value("stationMm").toDouble()<actual.arcLengthMm &&
                    field.value("bendPointMm").toArray().size()==3;
                const bool wpNormalized = storedFlex.value(QStringLiteral("waypoints")).toArray().first().toObject()
                    .value(QStringLiteral("point")).toObject().contains(QStringLiteral("x"));
                const QJsonObject storedPul = pulData.value(QStringLiteral("entity")).toObject();
                const bool pulNormalized = storedPul.value(QStringLiteral("pulleys")).toArray().first().toObject()
                    .value(QStringLiteral("center")).toObject().contains(QStringLiteral("x"));

                QString valErr;
                docValidAfterTools = MotionOcc::validateNativeMotionDocument(wb->motionDocument(), valErr);

                toolOk = flexRes.value(QStringLiteral("ok")).toBool(false)
                    && pulRes.value(QStringLiteral("ok")).toBool(false)
                    && diagRes.value(QStringLiteral("ok")).toBool(false)
                    && checked && wpNormalized && pulNormalized && docValidAfterTools;
            }

            recordCheck(QStringLiteral("NEXT-CABLE-XIAOMAI-AGENT"),
                        toolOk && bendTooTight && diagWarnCount >= 1,
                        QStringLiteral("toolOk=%1, bendTooTight=%2, diagCableWarnings=%3, docValid=%4")
                            .arg(toolOk ? 1 : 0).arg(bendTooTight ? 1 : 0).arg(diagWarnCount).arg(docValidAfterTools ? 1 : 0));
        }

        // =====================================================================
        // 9. NEXT-CABLE-SURGICAL-AND-CDPR: 微创手术多滑轮腱绳 + 四卷筒索驱并联机器人验证
        // =====================================================================
        {
            const QString aeroPath = resolveRepoCaseJsonPath(QStringLiteral(
                "案例库/03_刚柔耦合与动态应力/05_两级折展天线抗弯馈电线缆与滑轮同步拉索/antenna-deploy-cables.motion.json"));
            const QString surgPath = resolveRepoCaseJsonPath(QStringLiteral(
                "案例库/03_刚柔耦合与动态应力/06_微创手术器械多滑轮腱绳与柔性抓钳/surgical_wrist_tendon.motion.json"));
            const QString cdprPath = resolveRepoCaseJsonPath(QStringLiteral(
                "案例库/01_基础机构与精密传动/05_四卷筒平面索驱并联机器人多滑轮与脐带线缆/cdpr_four_spool_cables.motion.json"));

            bool surgOk = false, cdprOk = false, aeroClearOk = false;
            double surgStress = 0.0, surgPulley = 0.0, cdprStress = 0.0, cdprPulley = 0.0;
            double surgMinJawDist = -999.0, surgMaxJawPen = 999.0;
            double cdprMinDist = -999.0, aeroMinDist = -999.0;
            QString diagErr;

            {
                resetBlankMotionWorkspace(window);
                QString lErr, sErr;
                const bool l = !surgPath.isEmpty() && wb->importMotionModelFile(surgPath, &lErr);
                const bool s = l && wb->runSolveScenario(0, &sErr);
                const auto* r = wb->lastSolvedResult();
                surgStress = channelPeakAbs(findChannel(r, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress")));
                surgPulley = channelPeakAbs(findChannel(r, QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension")));
                const double surgPulley1 = channelPeakAbs(findChannel(r, QStringLiteral("pulleyCables"), 1, QStringLiteral("MaxTension")));
                const auto jawClear = wb->computeSurfaceMeshClearanceSeries({2}, {3}, 1);
                surgMinJawDist = jawClear.valid ? jawClear.minDistanceMm : -999.0;
                surgMaxJawPen = jawClear.valid ? jawClear.maxPenetrationMm : 999.0;
                surgOk = l && s && finishedCableCase(r,201,1.,sErr)
                    && surgStress > 0.01 && surgPulley >= 10.0 && surgPulley1 >= 10.0 && surgPulley1 < 120.0
                    && jawClear.valid && jawClear.maxPenetrationMm <= 1e-6 && jawClear.minDistanceMm >= 0.20;
                if (!surgOk) {
                    diagErr += QStringLiteral("surg(%1 p1=%2N minJawDist=%3mm maxPen=%4mm worstF=%5) ")
                        .arg(lErr + sErr)
                        .arg(surgPulley1, 0, 'f', 1)
                        .arg(surgMinJawDist, 0, 'f', 3)
                        .arg(surgMaxJawPen, 0, 'f', 3)
                        .arg(jawClear.worstFrame);
                }
                if (l && s && r && !r->frames.empty() && window.primaryViewport()) {
                    // 输出 2560x1600 多帧视觉核查截图（对齐用户俯视正交视角与三维斜轴测视角：t=0.000s, t=0.525s, t=1.000s）
                    window.switchUiTheme(0);
                    window.setSnapshotCanvasSize(2560, 1600);
                    window.switchToPage(QStringLiteral("运动结果"));
                    wb->openAnimationAndContourPanel(true);
                    wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
                    wb->setContourColormap(MxRender::ContourColormapKind::CaeRainbow, true);
                    wb->setContourFlexScope(-1);
                    wb->setDeformationScale(1.0);
                    wb->setAnimationSymbolsVisible(true);
                    wb->showCurvePlotDock(false);

                    auto snapSurgFrame = [&](int fi, const QString& tag, bool topOrthoView) {
                        if (window.mainWidget()) {
                            if (QSlider* sl = window.mainWidget()->findChild<QSlider*>()) {
                                if (sl->maximum() >= fi) sl->setValue(fi);
                            }
                        }
                        wb->seekAnimationFrame(fi);
                        auto* vp = window.primaryViewport();
                        MxGeo::BBox3D box;
                        box.minPt = QVector3D(-36.0f, 0.0f, -28.0f);
                        box.maxPt = QVector3D(36.0f, 208.0f, 52.0f);
                        auto& cam = vp->camera();
                        if (topOrthoView) {
                            // 对齐用户截图坐标系：+Y 朝右(screen +X), -X 朝上(screen +Y), +Z 朝屏幕外(screen +Z)
                            cam.setOrthographic(true);
                            const QVector3D xAxis(0.0f, 1.0f, 0.0f);
                            const QVector3D yAxis(-1.0f, 0.0f, 0.0f);
                            const QVector3D zAxis(0.0f, 0.0f, 1.0f);
                            cam.setOrientation(QQuaternion::fromAxes(xAxis, yAxis, zAxis).normalized());
                            cam.fitBounds(box);
                            cam.setDistance(cam.effectiveEyeDistance() * 0.86f);
                        } else {
                            cam.setOrthographic(false);
                            const QVector3D zAxis = QVector3D(1.15f, -0.50f, 0.72f).normalized();
                            const QVector3D xAxis = QVector3D::crossProduct(QVector3D(0.0f, 0.0f, 1.0f), zAxis).normalized();
                            const QVector3D yAxis = QVector3D::crossProduct(zAxis, xAxis).normalized();
                            cam.setOrientation(QQuaternion::fromAxes(xAxis, yAxis, zAxis).normalized());
                            cam.fitBounds(box);
                            cam.setDistance(cam.effectiveEyeDistance() * 0.82f);
                        }
                        wb->syncViewportSymbolsAndPostFrame();
                        QApplication::processEvents();
                        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                        const QImage snapImg = window.captureCompositeScreenshot();
                        if (!snapImg.isNull())
                            snapImg.save(outDir.filePath(tag));
                    };

                    const int totalFrames = static_cast<int>(r->frames.size());
                    const int midFrame = std::clamp(105, 0, totalFrames - 1); // t = 0.525 s
                    snapSurgFrame(0, QStringLiteral("surgical_verify_f000_top_2560x1600.png"), true);
                    snapSurgFrame(midFrame, QStringLiteral("surgical_verify_f105_top_2560x1600.png"), true);
                    snapSurgFrame(totalFrames - 1, QStringLiteral("surgical_verify_f200_top_2560x1600.png"), true);
                    snapSurgFrame(midFrame, QStringLiteral("surgical_verify_f105_iso_2560x1600.png"), false);
                    snapSurgFrame(totalFrames - 1, QStringLiteral("surgical_verify_f200_iso_2560x1600.png"), false);
                }
            }
            {
                resetBlankMotionWorkspace(window);
                QString lErr, sErr;
                const bool l = !cdprPath.isEmpty() && wb->importMotionModelFile(cdprPath, &lErr);
                const bool s = l && wb->runSolveScenario(0, &sErr);
                const auto* r = wb->lastSolvedResult();
                cdprStress = channelPeakAbs(findChannel(r, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress")));
                cdprPulley = channelPeakAbs(findChannel(r, QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension")));
                const auto cdprClear = wb->computeSurfaceMeshClearanceSeries({1}, {0}, 4);
                cdprMinDist = cdprClear.valid ? cdprClear.minDistanceMm : -999.0;
                cdprOk = l && s && finishedCableCase(r,121,1.2,sErr) && cdprStress > 0.01 && cdprPulley >= 20.0
                    && cdprClear.valid && cdprClear.maxPenetrationMm <= 1e-6;
                QString reelSummary;
                const bool reelOK=checkWinchLaw(r,reelSummary);
                recordCheck(QStringLiteral("NEXT-CABLE-FOUR-WINCHES"),reelOK,reelSummary);
                if (!cdprOk) {
                    diagErr += QStringLiteral("cdpr(%1 minDist=%2mm) ").arg(lErr + sErr).arg(cdprMinDist, 0, 'f', 2);
                }
            }
            {
                resetBlankMotionWorkspace(window);
                QString lErr, sErr;
                const bool l = !aeroPath.isEmpty() && wb->importMotionModelFile(aeroPath, &lErr);
                const bool s = l && wb->runSolveScenario(0, &sErr);
                const auto aeroClear = (l && s) ? wb->computeSurfaceMeshClearanceSeries({2}, {0}, 4) : MxMotionUi::SurfaceClearanceSummary{};
                aeroMinDist = aeroClear.valid ? aeroClear.minDistanceMm : -999.0;
                aeroClearOk = l && s && finishedCableCase(wb->lastSolvedResult(),251,1.25,sErr) && aeroClear.valid && aeroClear.maxPenetrationMm <= 1e-6;
                if (!aeroClearOk) {
                    diagErr += QStringLiteral("aero(%1 minDist=%2mm)").arg(lErr + sErr).arg(aeroMinDist, 0, 'f', 2);
                }
            }

            recordCheck(QStringLiteral("NEXT-CABLE-SURGICAL-AND-CDPR"), surgOk && cdprOk && aeroClearOk,
                        QStringLiteral("surg(stress=%1MPa,pulley=%2N,minJawGap=%3mm,maxPen=%4mm) cdpr(stress=%5MPa,pulley=%6N,minGap=%7mm) aero(minGap=%8mm) %9")
                            .arg(surgStress, 0, 'f', 2).arg(surgPulley, 0, 'f', 1)
                            .arg(surgMinJawDist, 0, 'f', 3).arg(surgMaxJawPen, 0, 'f', 3)
                            .arg(cdprStress, 0, 'f', 2).arg(cdprPulley, 0, 'f', 1).arg(cdprMinDist, 0, 'f', 1)
                            .arg(aeroMinDist, 0, 'f', 1).arg(diagErr));
        }

        modalGuard.stop();

        return finishChecks(QStringLiteral("cable_next_smoke_report.txt"));
    }
}
