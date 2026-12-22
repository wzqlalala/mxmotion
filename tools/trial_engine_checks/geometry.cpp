#include "NativeMotionGeometry.h"
#include "NativeFlexSettings.h"
#include "NativeFlexExchange.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurementReplay.h"
#include "NativeDriveRestraints.h"
#include "NativeInitialPose.h"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QTextStream>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace MotionOcc;
using Doc=NativeMotionDocument;
using R=RigidResult;
using Term=ResultTermination;

QString err;
int failures=0;
void require(bool ok,QString why) {
    if(!ok) throw std::runtime_error(why.toStdString());
}
void test(QString name,bool ok,QString detail="") {
    if(!ok) ++failures;
    std::cout<<(ok?"OK ":"FAIL ")<<name.toStdString()<<" "<<detail.toStdString()<<std::endl;
}
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Circ.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepGProp.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <GProp_GProps.hxx>
#include "MxMotionGeometry.h"
#include "MxFlexStressRecovery.h"
#include "sweep_regression.h"
int main(int argc,char** argv) {
 QCoreApplication app(argc,argv);
 checkSweepRegression();
 QDir out=QDir::current();
 QString error;
    {
        using namespace MxMotionCore;
        RigidResult r;r.termination=ResultTermination::EndTime;r.runId="C01";
        for(int i=0;i<=90;++i) {
            RigidFrame f;f.seconds=.01*i;BodyState b;b.bodyId=1;
            const double h=i*std::acos(-1.)/360.;
            b.rotation={std::cos(h),0,0,std::sin(h)};
            f.bodies.push_back(b);r.frames.push_back(f);
        }
        PointTrack p;p.body=1;p.localMm={100,0,0};
        PathOptions opts;opts.stride=4;
        PathGeometry path;
        const auto csv=out.filePath("随体点 四分之一圆.csv"),step=out.filePath("随体点 四分之一圆.stp");
        TopoDS_Shape restored;
        bool ok=buildMotionPath(r,p,opts,path,error) && path.points.size()==24 && path.frames.back()==90 &&
            exportPathCsv(path,csv,error) && writeMotionStep(path.shape,step,error) && readMotionStep(step,restored,error);
        int edges=0;
        if(ok) for(TopExp_Explorer it(restored,TopAbs_EDGE);it.More();it.Next()) {
            BRepAdaptor_Curve curve(TopoDS::Edge(it.Current()));
            gp_Pnt a=curve.Value(curve.FirstParameter()),b=curve.Value(curve.LastParameter());
            ok=ok && curve.GetType()==GeomAbs_Circle && std::abs(curve.Circle().Radius()-100.)<1.e-6 &&
               a.Distance(gp_Pnt(100,0,0))<1.e-6 && b.Distance(gp_Pnt(0,100,0))<1.e-6;
            ++edges;
        }
        test("C01 中文 STEP 回读圆弧半径和两端",ok && edges==1,error+QString(" 弧 %1 边 %2").arg(path.arcs).arg(edges));
        p.relativeTo=1;
        test("C01 随动参考无伪轨迹",buildMotionPath(r,p,opts,path,error) && path.shape.IsNull() && path.points.size()==24,error);
    }
    {
        using namespace MxMotionCore;
        RigidResult r;r.termination=ResultTermination::EndTime;
            r.runId="C04";
        for(int i=0;i<=1;++i) {
            RigidFrame f;f.seconds=i;BodyState b;b.bodyId=1;
            const double h=i*std::acos(-1.)/4.;
            b.rotation={std::cos(h),0,0,std::sin(h)};
            f.bodies.push_back(b);r.frames.push_back(f);
        }
        const auto local=BRepPrimAPI_MakeBox(gp_Pnt(17,-1,-1),gp_Pnt(21,1,1)).Shape();
        SweepOptions opts;opts.body=1;opts.cellMm=2.;
        opts.obstacle=BRepPrimAPI_MakeBox(gp_Pnt(12.9,12.9,-.5),gp_Pnt(14.1,14.1,.5)).Shape();
        SweepResult swept;
        bool ok=buildMotionSweep(local,r,opts,swept,error);
        test("C04 仅中间碰撞补采",ok && swept.poses>2 && swept.intersection && swept.possible &&
             swept.witnessTime>.4 && swept.witnessTime<.6,error+swept.notes+QString(" 补采姿态 %1 时刻 %2 体积 %3").arg(swept.poses).arg(swept.witnessTime).arg(swept.volumeMm3));
        if(ok) {
            const auto step=out.filePath("转动凸起 近似包络.stp");
            TopoDS_Shape restored;
            ok=writeMotionStep(swept.shape,step,error) && readMotionStep(step,restored,error);
            GProp_GProps props;
            if(ok) BRepGProp::VolumeProperties(restored,props,true);
            for(int i=0;ok && i<=90;++i) {
                const double alpha=i*std::acos(-1.)/180.;
                gp_Pnt pt(19*std::cos(alpha),19*std::sin(alpha),.1);
                bool contained=false;
                for(TopExp_Explorer ex(restored,TopAbs_SOLID);ex.More() && !contained;ex.Next()) {
                    BRepClass3d_SolidClassifier classifier(ex.Current(),pt,1.e-6);
                    contained=classifier.State()==TopAbs_IN || classifier.State()==TopAbs_ON;
                }
                ok=contained;
            }
            test("C04 回读体积及 91 个中间点包含",ok && std::abs(props.Mass()-swept.volumeMm3)<1.e-5,error+QString(" 体积 %1").arg(props.Mass()));
            const auto surface=out.filePath("envelope-surface.csv"),mesh=out.filePath("envelope.stl"),positions=out.filePath("envelope-poses.csv");
            bool exported=exportSweepFile(swept,surface,SweepFile::SurfaceCsv,error) &&
                    exportSweepFile(swept,mesh,SweepFile::Stl,error) && exportSweepFile(swept,positions,SweepFile::PoseCsv,error);
            QFile scsv(surface),pcsv(positions);
            exported=exported && scsv.open(QIODevice::ReadOnly) && pcsv.open(QIODevice::ReadOnly) &&
                    scsv.readAll().count('\n')==int(2*swept.quads.size()+1) && pcsv.readAll().count('\n')==int(swept.poses+1) &&
                    QFileInfo(mesh).size()==qint64(84+100*swept.quads.size());
            test("C04 仅外部三角面和自适应姿态的 CSV、二进制 STL",exported,
                 QString("%1 个独立顶点、%2 个三角片、%3 个姿态").arg(swept.vertices.size()).arg(2*swept.quads.size()).arg(swept.poses)+error);
            const auto bytes=QFileInfo(mesh).size();
            test("C04 中断导出保护已有数据",!exportSweepFile(swept,mesh,SweepFile::Stl,error,[](int p){return p<100;}) &&
                 QFileInfo(mesh).size()==bytes,error);
            auto loop=r;loop.frames.clear();
            for(int i=0;i<=20;++i) {
                RigidFrame f;f.seconds=.05*i;
                for(int b:{1,2,3}) {
                    BodyState state;state.bodyId=b;state.rotation={1,0,0,0};
                    state.positionMm={b==3?0.:.3*std::min(i,20-i),b==1?0.:b==2?20.:40.,0};
                    f.bodies.push_back(state);
                }
                loop.frames.push_back(f);
            }
            SweepOptions combined;combined.cellMm=1;combined.maxStride=20;combined.skipStationary=true;
            const std::vector<SweepSource> sources{{1,local,"往返 A"},{2,local,"往返 B"},{3,local,"机架"}};
            SweepResult solution;
            bool valid=buildMotionSweep(sources,loop,combined,solution,error) && solution.included.size()==2 &&
                solution.skipped.size()==1 && solution.skippedFrames>0 && solution.stepBoundMm<=1.000001;
            double hi=-1;
            for(const auto& vertex:solution.vertices) hi=std::max(hi,vertex[0]);
            test("C04 组合包络折返不丢失、静止机架单列",valid && hi>=24 && solution.samples.back().seconds==1.,
                 QString("最大 X=%1 mm，合并 %2 帧，%3").arg(hi).arg(solution.skippedFrames).arg(solution.notes)+error);
            auto coincident=loop;
            for(auto& f:coincident.frames)f.bodies[1].positionMm=f.bodies[0].positionMm;
            SweepResult duplicate,solo;
            test("C04 两个重叠源的体积只计一次",
                buildMotionSweep(sources,coincident,combined,duplicate,error) &&
                buildMotionSweep(std::vector<SweepSource>{sources.front()},coincident,combined,solo,error) &&
                duplicate.volumeMm3==solo.volumeMm3 && solution.volumeMm3==2*solo.volumeMm3,error);
            combined.reference=1;combined.first=5;combined.last=14;
            test("C04 随动参考与起止帧",buildMotionSweep(std::vector<SweepSource>{{3,local,"机架"}},loop,combined,solution,error) &&
                solution.firstTime==loop.frames[5].seconds && solution.lastTime==loop.frames[14].seconds &&
                solution.reference==1 && std::abs(solution.samples.front().centerMm[0]+1.5)<1.e-9,error);
            opts.obstacle.Nullify();opts.safetyMm=4;
            SweepResult padded;
            test("C04 间隙增大扩大包络",buildMotionSweep(local,r,opts,padded,error) && padded.volumeMm3>swept.volumeMm3,error);
            test("C04 取消不留下半成品",!buildMotionSweep(local,r,opts,padded,error,[](int i){return i<20;}) && padded.shape.IsNull(),error);
        }
    }
    {
        using namespace MxMotionCore;
        using Q=FlexDynamicQuantity;
        RigidResult result;
        result.frames.resize(2);
        result.frames[1].seconds=.25;
        RigidFlexResult sample;
        sample.referenceNodes={0,0,0, 1,0,0, 0,1,0, 0,0,1, 2,0,0, 3,0,0, 2,1,0, 2,0,1};
        sample.tetrahedra={0,1,2,3,4,5,6,7};
        sample.nodePositions={sample.referenceNodes,sample.referenceNodes};
        sample.modalBasis.shapes.assign(48,0.);
        sample.modalBasis.shapes[6]=1;
        sample.modalBasis.shapes[31]=1;
        sample.modalBasis.frequenciesHz={100,200};
        sample.sourceNodeIds={11,12,13,14,51,52,53,54};
        sample.modalCoordinates={{.005,.001},{.010,.002}};
        sample.bodyId=2;
        result.flexBodies.push_back(sample);
        sample.modalCoordinates={{.1,.02},{.03,.09}};
        sample.bodyId=9;
        result.flexBodies.push_back(sample);
        sample.tetrahedra.clear();
        sample.bodyId=10;
        result.flexBodies.push_back(sample);
        std::vector<MxFlexStressEvaluator> evaluators(3);
        for(int i=0;i<3;++i) evaluators[i].build(result.flexBodies[i],1000.,0.);
        FlexFieldEnvelope field;
        field.scan(result,evaluators,Q::VonMisesStress);
        auto peak=field.peak(result,evaluators,-1);
        const auto& b=field.bodies[1];
        test("F03 全部柔体峰值",peak.valid && peak.incompleteCoverage && peak.includedBodies==2 && peak.selectedBodies==3 &&
             peak.flexIndex==1 && peak.bodyId==9 && peak.peakFrameIndex==0 && peak.nodeNumber==11 &&
             peak.valueSeries==QVector<double>{100,30} && !field.bodies.back().hasData(),QString("ID=%1，%2 MPa，%3/%4 构件")
             .arg(peak.bodyId).arg(peak.peakAbsSignedValue).arg(peak.includedBodies).arg(peak.selectedBodies));
        auto end=evaluators[1].evaluateVirtualGauge(result.flexBodies[1],result.frames,Q::VonMisesStress,4);
        test("F03 单帧与节点包络",end.valueSeries==QVector<double>{20,90} && b.hasData() && b.values[0]==100 && b.values[4]==90 &&
             b.frames[0]==0 && b.frames[4]==1 && field.peak(result,evaluators,0).peakFrameIndex==1 &&
             !field.peak(result,evaluators,2).valid,QString("帧1 (100,20)，帧2 (30,90)，包络 (%1,%2)").arg(b.values[0]).arg(b.values[4]));
        QString path=out.filePath("峰值包络.csv");
        QFile csv(path);
        const bool written=field.exportCsv(result,-3,path,error) && csv.open(QIODevice::ReadOnly);
        const auto table=written?csv.readAll().trimmed().split('\n'):QList<QByteArray>{};
        test("F03 包络节点源号与时刻",written && table.size()==18 && table[13].startsWith("9,0,51,5,2,0,0,90,0.25,2,2,2,") &&
             table[17].split(',').size()==13 && table[17].contains("缺少有效数据"),error);
        result.flexBodies[1].modalCoordinates[1][1]=-.17;
        result.flexBodies[0].nodePositions.resize(1);
        field.scan(result,evaluators,Q::StressXX);
        peak=field.peak(result,evaluators,1);
        test("F03 有符号峰值与缺帧",peak.valid && peak.peakAbsSignedValue==-170 && peak.peakFrameIndex==1 && peak.nodeNumber==51 &&
             !peak.incompleteCoverage && field.peak(result,evaluators,0).incompleteCoverage && field.bodies[0].validFrames==1);
    }

 std::cout<<"FAILURES="<<failures<<std::endl;
 return failures;
}
