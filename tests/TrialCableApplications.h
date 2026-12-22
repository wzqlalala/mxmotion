#pragma once
#pragma execution_character_set("utf-8")

#include "TrialWireConnections.h"
#include <QElapsedTimer>
#include <QScrollBar>
#include <QSaveFile>
#include "NativeCableDynamics.h"

namespace MxMotionExt::TrialApplications {
namespace Study=MotionOcc::CableStudy;
namespace Response=MotionOcc::CableResponse;
using MotionOcc::NativeMotionDocument;
using MotionOcc::RigidResult;

template<class Test>
bool output(const RigidResult& result,const NativeMotionDocument& doc,bool car,const QString& variant,const QDir& out,Test test) {
    bool valid=true;
    const auto check=[&](bool ok,const QString& label,const QString& detail) {
        test(ok,label,detail);valid=valid && ok;return ok;
    };
    const auto sc=doc.collection("scenarios").first().toObject();
    const auto n=std::size_t(std::llround(sc["endTime"].toDouble()/sc["stepSize"].toDouble()))+1;
    if (!check(result.complete() && result.frames.size()==n,"时段、接受帧和终止状态",QString("%1 / %2").arg(result.frames.size()).arg(n)))
        return false;
    const auto cables=doc.collection("flexibleCables");
    if (!check(cables.size()==(car?4:1),"线缆及载荷对象",QString::number(cables.size()))) return false;
    const auto filename=[&](QString suffix) {return out.filePath(variant+suffix+".csv");};
    for (const auto& raw:cables) {
        const auto row=raw.toObject();
        const int id=row["id"].toInt(-1);
        const auto key="-"+QString::number(id);
        const auto name=row["name"].toString();
        QString reason;
        Study::Path path;
        if (!check(Study::readPath(result,doc,id,path,reason,false) &&
            Study::exportPath(filename("-path"+key),path,reason),"中心线与节点  "+name,reason)) continue;
        if (car && (row.contains("harnessBranch") || !row["harnessGuides"].toArray().isEmpty()))
            check(MotionOcc::Harness::exportCsv(filename(key),result,id,reason),"分支与夹具  "+name,reason);
        const auto* f=Study::column(result,id,"ClampForceJ");
        const auto* k=Study::column(result,id,"PeakCurvature");
        const auto* s=Study::column(result,id,"MaxEquivalentStress");
        const auto* axial=Study::column(result,id,"MaxTension");
        const bool channels=f && f->components==3 && k && s && axial &&
            k->components==1 && s->components==1 && axial->components==1;
        if (!check(channels,"弯曲、应力及末端反力  "+name,channels?QString():QString("缺少结果通道。"))) continue;
        Study::TableWriter table(filename("-loads"+key),reason);
        bool ok=table.start("time_s,curvature_per_mm,axial_N,equivalent_MPa,Jx_N,Jy_N,Jz_N,J_N");
        double maxF=0.,maxS=0.,maxK=0.;
        for (std::size_t i=0;i<n && ok;++i) {
            const auto* p=f->values.data()+3*i;
            const double force=std::hypot(p[0],std::hypot(p[1],p[2]));
            maxF=std::max(maxF,force);maxK=std::max(maxK,k->values[i]);maxS=std::max(maxS,s->values[i]);
            using Study::number;
            ok=table.row({number(result.frames[i].seconds),number(k->values[i]),number(axial->values[i]),
                number(s->values[i]),number(p[0]),number(p[1]),number(p[2]),number(force)});
        }
        check(ok && table.finish() && maxF>0. && maxS>0. && maxK>0.,"载荷导出  "+name,
            QString("夹力 %1 N，最小半径 %2 mm，应力 %3 MPa").arg(maxF,0,'g',12).arg(1./maxK,0,'g',12).arg(maxS,0,'g',12)+reason);
        Response::Study analysis;
        Study::Snapshot trace;
        if (!check(analysis.bind(result,doc,id,reason),"材料节点  "+name,reason)) continue;
        if (car) {
            using Ref=Response::Vibration::Reference;
            const double freq=qEnvironmentVariable("MX_TRIAL_FREQUENCY","20").toDouble();
            const double amplitude=qEnvironmentVariable("MX_TRIAL_AMPLITUDE","1").toDouble();
            if (!check(analysis.vibration(result,{2,Ref::World,.5,1.,freq},-1,trace,reason) &&
                analysis.saveVibration(filename("-response"+key),reason),"竖向振动  "+name,reason)) continue;
            const auto& end=analysis.vib.nodes.back();
            check(std::abs(end.amplitudeMm-amplitude)<1.e-5,"输入幅值  "+name,Study::number(end.amplitudeMm));
            const auto node=analysis.vib.nodes.size()/2;
            check(analysis.vibration(result,{2,Ref::LastEnd,.5,1.,freq},int(node),trace,reason) &&
                analysis.saveVibration(filename("-relative"+key),reason),"相对发动机  "+name,
                analysis.valid?Study::number(analysis.vib.nodes[node].amplitudeMm):reason);
        }
        Response::CycleOptions opt;opt.rangeFloorStrain=.00002;
        if (!check(analysis.fatigue(result,0.,result.frames.back().seconds,opt,false,trace,reason) &&
            !analysis.cycles.hasLife && !analysis.cycles.hasDamage && analysis.saveHistory(filename("-strain"+key),reason) &&
            analysis.saveCycles(filename("-spectrum"+key),reason) && analysis.saveSections(filename("-sections"+key),reason),
            "无曲线时保留应变和雨流谱  "+name,reason)) continue;
        const auto* reaction=Study::column(result,id,"CableContactForce");
        if (row["contactEnabled"].toBool()) {
            const auto* normal=Study::column(result,id,"CableContactNormal");
            const auto* depth=Study::column(result,id,"CableContactDepth");
            const auto* friction=Study::column(result,id,"CableContactFriction");
            const auto* count=Study::column(result,id,"CableContactCount");
            const bool complete=reaction && reaction->components==3 && reaction->values.size()==3*n &&
                normal && normal->values.size()==n && depth && depth->values.size()==n &&
                friction && friction->values.size()==n && count && count->values.size()==n;
            if (!check(complete,"接触反力、压入和接触数通道",reason)) continue;
            Study::TableWriter contact(filename("-contact"+key),reason);
            bool stored=contact.start("time_s,Fx_N,Fy_N,Fz_N,magnitude_N,normalSum_N,frictionSum_N,depthMax_mm,hits");
            double peak=0.,peakNorm=0.,indent=0.;
            for (std::size_t t=0;t<n && stored;++t) {
                const auto* u=reaction->values.data()+3*t;
                const double norm=std::hypot(u[0],std::hypot(u[1],u[2]));
                peak=std::max(peak,normal->values[t]);peakNorm=std::max(peakNorm,norm);indent=std::max(indent,depth->values[t]);
                using Study::number;
                stored=normal->values[t]>=0. && norm<=normal->values[t]+friction->values[t]+1.e-10 &&
                    contact.row({number(result.frames[t].seconds),number(u[0]),number(u[1]),number(u[2]),number(norm),
                        number(normal->values[t]),number(friction->values[t]),number(depth->values[t]),number(count->values[t])});
            }
            Study::Snapshot a,b,y;
            const bool loaded=Study::capture(result,doc,id,"CableContactNormal",a,reason) &&
                Study::capture(result,doc,id,"CableContactForce",b,reason) &&
                Study::capture(result,doc,id,"CableContactForce",y,reason,1,true);
            const bool nearZero=variant=="clear" || variant=="node42";
            check(stored && contact.finish() && loaded && (nearZero?peak<1.e-9:peak>1.e-6) &&
                std::abs(a.trace.frames[a.peak].value-peak)<1.e-12 &&
                std::abs(b.trace.frames[b.peak].value-peakNorm)<1.e-12,"接触合力、法向力总和及分量",
                QString("法向和 %1 N，合力模 %2 N，压入 %3 mm").arg(peak,0,'g',12).arg(peakNorm,0,'g',12).arg(indent,0,'g',12)+reason);
        } else if (!car) check(!reaction,"未施加零件接触时无虚假反力",reason);
        if (analysis.material.count>0) {
            namespace F=MotionOcc::CableField;
            using Contour=F::Contour;
            const int count=analysis.material.count;
            const int sides=car?8:4;
            const int size=(count+1)*sides+2;
            const auto contour=F::buildContour(result,-10000-id,size,int(n));
            bool equal=contour.supports(Contour::NormalStrain) && contour.supports(Contour::NormalStress);
            std::vector<double> samples(size);
            double largest=0.;
            for (int f=0;f<int(n) && equal;++f) {
                std::vector<double> envelope(count);
                const auto& sec=analysis.material.section;
                for (int j=0;j<count;++j) {
                    const auto v=analysis.material.at(f,j);
                    double peak=0.;
                    for (int end=0;end<2;++end) {
                        const auto y=v.bendYPerMm[end],z=v.bendZPerMm[end],e=v.axialStrain[end];
                        if (car) {
                            const auto phi=std::atan2(y,-z);
                            const auto b=sec.outerRadiusMm*(y*std::sin(phi)-z*std::cos(phi));
                            peak=std::max({peak,std::abs(e+b),std::abs(e-b)});
                        } else {
                            for (double a:{-.5,.5}) for (double b:{-.5,.5})
                                peak=std::max(peak,std::abs(e+a*y*sec.thicknessZMm-b*z*sec.widthYMm));
                        }
                    }
                    largest=std::max(largest,peak);
                    envelope[j]=peak;
                    equal=equal && std::abs(contour.get(Contour::NormalStress,f,j)-peak*sec.youngModulusMPa)<1.e-9;
                }
                equal=equal && contour.project(Contour::NormalStrain,f,f,0.,samples);
                for (int j=0;j<=count && equal;++j) {
                    const double value=std::max(envelope[std::max(0,j-1)],envelope[std::min(count-1,j)]);
                    equal=std::abs(samples[j*sides]-100.*value)<1.e-9;
                }
            }
            check(equal && largest>0.,"正应变与正应力外缘云图",Study::number(largest*100.)+" %");
        }
        auto details=[&]{
            const auto& a=analysis.cycles;const auto& h=a.critical;
            return QString("单元 %1 端 %2 纤维 %3  应变幅 %4  周次 %5  首尾差 %6")
                .arg(h.segment+1).arg(h.end?"J":"I").arg(h.fiber+1).arg(h.peakAmplitudeStrain,0,'g',12).arg(h.cycleCount).arg(a.closureErrorStrain);
        };
        check(analysis.cycles.critical.peakAmplitudeStrain>0.,"固定位置  "+name,details());
        if (!car) {
            opt.repeatBlock=true;
            const bool open=analysis.fatigue(result,0.,4.2,opt,true,trace,reason);
            check(open && !analysis.cycles.closed && !analysis.cycles.hasLife,"首帧起算须保留开放端点",details()+reason);
            const bool repeat=analysis.fatigue(result,2.2,4.2,opt,true,trace,reason);
            check(repeat && analysis.cycles.closed && !analysis.cycles.hasLife &&
                  analysis.saveCycles(filename("-last-cycle"+key),reason),"末周期的闭合与计数",details()+reason);
            // 仅供测试的已知数列，既不进入工程也不作为缺省材料。
            opt.curve.source="数值测试";opt.curve.conditions="已知幂律";opt.curve.minMeanStrain=-1.;opt.curve.maxMeanStrain=1.;
            opt.curve.points={{1.e-12,1.e24},{.1,100.}};opt.repetitions=10;
            const bool life=analysis.fatigue(result,2.2,4.2,opt,false,trace,reason);
            double sum=0.;
            for (const auto& v:analysis.cycles.cycles) sum+=v.count*v.amplitudeStrain*v.amplitudeStrain;
            check(life && analysis.cycles.hasLife && sum>0. && std::abs(analysis.cycles.damagePerBlock/sum-1.)<1.e-8 &&
                  std::abs(analysis.cycles.damageAtRepetitions/sum-10.)<1.e-8,"人工幂律逐周校验",reason);
            opt.curve.points[0].amplitudeStrain=.01;
            check(analysis.fatigue(result,2.2,4.2,opt,false,trace,reason) && !analysis.cycles.hasLife &&
                !analysis.cycles.hasDamage && !analysis.cycles.cycles.empty(),"曲线未覆盖时禁止外推",reason);
        }
    }
    return valid;
}

template<class Panel,class Wait,class Test,class Shot>
bool results(QWidget* host,Panel panel,bool car,const QDir& out,Wait wait,Test test,Shot shot) {
    bool valid=true;
    auto check=[&](bool ok,const QString& label,const QString& detail) {
        test(ok,label,detail);valid=valid && ok;return ok;
    };
    auto command=[&](const QString& id) {
        for (auto* w:host->findChildren<QToolButton*>()) if (w->property("mxActionId")=="mxRoute"+id && w->isEnabled()) {
            w->click();wait(410);return true;
        }
        return false;
    };
    const bool triggered=command(car?"Vibration":"Cycles");
    auto* root=panel();
    if (!check(triggered && root,"线缆专用检查",QString())) return false;
    auto combo=[&](const char* key){return root->findChild<QComboBox*>(key);};
    auto button=[&](const char* key){return root->findChild<QPushButton*>(key);};
    auto value=[&](const char* key,const QString& text){
        auto* w=root->findChild<QLineEdit*>(key);
        if (!w) return false;
        w->setText(text);wait(320);return true;
    };
    auto choose=[&](const char* key,int index){
        auto* w=combo(key);
        if (!w || index<0 || index>=w->count()) return false;
        w->setCurrentIndex(index);wait(120);return true;
    };
    auto frame=[&](QWidget* w,int pad=50){
        for (auto* p=w?w->parentWidget():nullptr;p;p=p->parentWidget()) if (auto* area=qobject_cast<QScrollArea*>(p)) {
            area->ensureWidgetVisible(w,3,pad);break;
        }
        wait(160);
    };
    auto* source=combo("mxCableStudySource");
    auto* mode=combo("mxCableStudyMode");
    auto* title=root->findChild<QLabel*>("mxCableStudyReading");
    auto* issue=root->findChild<QLabel*>("mxCableStudyIssue");
    auto* owner=root->findChild<QWidget*>("motionCableStudy");
    auto* locate=button("mxCableStudyLocate");
    auto* zoom=button("mxCableFrameLine");
    auto* history=button("mxCableStudyHistory");
    MotionCableStudyPanel* study=nullptr;
    CableResponsePanel* response=nullptr;
    if (owner) for (auto* c:owner->children()) {
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(c)) study=p;
        if (auto* p=dynamic_cast<CableResponsePanel*>(c)) response=p;
    }
    if (!check(mode && source && title && issue && study && response && locate && zoom && history &&
       mode->currentData().toString()==(car?"vibration":"cycles"),"检查面板和时程入口",mode?mode->currentText():QString())) return false;
    const auto contour=[&]{auto* c=combo("originalMotionFlexContour");return c?c->currentData().toInt():-1;};
    const auto detail=[&]{return title->text().simplified()+" "+issue->text().simplified();};
    if (car) {
        const int n=combo("mxWireStation")?combo("mxWireStation")->count():0;
        const bool ok=n==26 && choose("mxWireStation",13) && value("mxWireFrom","500 ms") &&
            value("mxWireTo","1 s") && value("mxWireFrequency","20 Hz");
        QString error;
        check(ok && locate->isEnabled() && study->save(out.filePath("panel-vibration.csv"),false,error)
             && response->study().vib.harmonic(),"时间量纲、振动测点和响应导出",detail()+error);
        if (zoom->isVisible()) zoom->click();
        locate->click();wait(260);frame(title,152);shot("car-Z");
        auto* harness=button("mxCableFrameHarness");
        if (harness && harness->isVisible()) {harness->click();wait(320);shot("car-bay");}
        check(harness && harness->isVisible() && harness->isEnabled(),"整束取景",detail());
        const bool referenceOk=choose("mxWireReference",2);
        check(referenceOk && study->save(out.filePath("panel-relative.csv"),false,error) && title->text().contains("末端 J"),
            "以发动机端为参考",detail()+error);
        history->click();wait(310);frame(title,160);shot("car-relative");
        history->click();wait(170);
        check(value("mxWireFrequency","20 mm") && !locate->isEnabled() && !title->isVisible(),"频率量纲校验及过期结果清理",detail());
        check(value("mxWireFrequency","501 Hz") && !locate->isEnabled(),"采样频率约束",detail());
        value("mxWireFrequency","20 Hz");
        if (auto* whole=button("mxCableFrameScene")) whole->click();
        wait(330);shot("car-overview");
    } else {
        QString error;
        auto* repeat=root->findChild<QCheckBox*>("mxWireRepeat");
        if (!check(repeat && locate->isEnabled() && value("mxWireFloor","0.00002") &&
                study->save(out.filePath("panel-strain.csv"),false,error),"材料点读数与导出",detail()+error)) return false;
        if (zoom->isVisible()) zoom->click();
        locate->click();wait(310);frame(title,136);shot("wing-strain");
        check(contour()==44,"正应变着色与带符号时程",QString::number(contour()));
        if (!repeat->isChecked()) repeat->click();
        wait(180);
        check(!response->study().cycles.closed && !response->study().cycles.hasLife,"非闭合区间拦截",detail());
        const bool repeatOk=value("mxWireFrom","2.2 s") && value("mxWireTo","4.2 s") &&
            response->study().cycles.closed && !response->study().cycles.hasLife &&
            title->text().contains("块内雨流循环") && title->text().contains("范围达标循环");
        check(repeatOk && response->exportData(out.filePath("panel-period.csv"),1,error),"末周期雨流谱",detail()+error);
        choose("mxWireSignal",1);history->click();wait(280);frame(title,160);shot("wing-period");
        check(contour()==45,"正应力着色与带符号时程",QString::number(contour()));
        history->click();wait(160);
        const bool manual=choose("mxWireSelection",1) && choose("mxWireSegment",0) && choose("mxWireSide",0) &&
            choose("mxWireFiber",1) && response->study().cycles.critical.fiber==1;
        check(manual && response->exportData(out.filePath("panel-selected.csv"),1,error),"手动固定点与截面方向",detail()+error);
        if (response->study().material.count==48) {
            const bool interval=value("mxWireFrom","3.880 s") && value("mxWireTo","3.884 s");
            const auto& reduced=response->study().cycles;
            check(interval && !reduced.closed && reduced.critical.cycleCount==.5 && !reduced.hasLife &&
                issue->text().contains("回程"),"三帧单调回程拒绝重复块",detail());
            value("mxWireTo","4.2 s");value("mxWireFrom","2.2 s");
        }
        choose("mxWireSelection",0);
        // 用临时的人工幂律复核文件、量纲、适用性确认与移除。任何时候都不写入用户模型。
        const auto synthetic=out.filePath("arithmetic-only.mxlife.json");
        const auto writeCurve=[&](const QString& unit) {
            const auto text=QStringLiteral(R"({"format":"MxMotion.StrainLife","version":1,"source":"算术测试","conditions":"无材料含义","strainUnit":"%1","minMeanStrain":-1,"maxMeanStrain":1,"points":[{"amplitudeStrain":1e-12,"cyclesToFailure":1e24},{"amplitudeStrain":0.1,"cyclesToFailure":100}]})").arg(unit).toUtf8();
            QSaveFile file(synthetic);
            return file.open(QIODevice::WriteOnly) && file.write(text)==text.size() && file.commit();
        };
        const bool invalid=writeCurve("%");
        response->attachCurve(synthetic);wait(140);
        check(invalid && !response->study().cycles.hasLife && !response->study().cycles.hasDamage &&
            issue->text().contains("无量纲"),"导入错误单位的寿命曲线",detail());
        const bool fileReady=writeCurve("1");
        response->attachCurve(synthetic);wait(140);
        auto* approval=root->findChild<QCheckBox*>("mxWireConfirmed");
        if (!check(fileReady && approval && !approval->isChecked() && !response->study().cycles.hasLife,
                "曲线适用性须单独确认",detail())) return false;
        approval->click();wait(180);
        const bool changed=value("mxWireBlocks","10");
        const auto& life=response->study().cycles;
        check(changed && life.hasLife && life.hasDamage && life.damagePerBlock>0. && title->text().contains("10 块累计损伤") &&
              std::abs(life.damageAtRepetitions/life.damagePerBlock-10.)<1.e-9 &&
              response->exportData(out.filePath("arithmetic-spectrum.csv"),1,error),"重复块与算术曲线导出",detail()+error);
        if (auto* detach=button("mxWireDetach")) detach->click();
        wait(100);
        check(!response->study().cycles.hasLife && !response->study().cycles.hasDamage && !approval->isChecked(),
            "移除曲线后旧损伤失效",detail());

        if (auto* quantities=combo("mxCableStudyQuantity")) {
            const int k=quantities->findData("CableContactNormal");
            if (k>=0) {
                choose("mxCableStudyMode",0);wait(130);
                const bool reaction=choose("mxCableStudyQuantity",k) && locate->isEnabled() &&
                    study->save(out.filePath("panel-normal.csv"),false,error);
                check(reaction,"从载荷检查面板导出接触法向力",detail()+error);
                locate->click();wait(200);history->click();wait(150);frame(title,150);shot("wing-contact");
                history->click();wait(100);
                const auto normalText=title->text();
                const bool sum=choose("mxCableStudyQuantity",quantities->findData("CableContactForce")) &&
                    study->save(out.filePath("panel-sum.csv"),false,error);
                check(sum && title->text()!=normalText && quantities->currentData()=="CableContactForce","从载荷检查面板导出零件接触合力",detail()+error);
            }
        }
        if (auto* whole=button("mxCableFrameScene")) whole->click();
        if (!command("PartGap")) return false;
        auto* part=combo("mxCableStudyPart");
        auto* query=button("mxCableGapRun");
        if (!part || !query) return false;
        auto* carrier=combo("mxCableStudyCarrier");
        if (carrier) carrier->setCurrentIndex(carrier->findData(carrier->findData(2)>=0?2:0));
        value("mxCablePartFilter","橙色检查柱");
        if (!part->count()) value("mxCablePartFilter","CLEARANCE_POST");
        if (!part->count()) value("mxCablePartFilter","#33");
        if (part->count()==1) part->setCurrentIndex(0);
        value("mxCableGapLimit","2");
        const QString choice=part->currentText();
        const bool selected=part->currentIndex()>=0 && query->isEnabled();
        if (selected) query->click();
        QElapsedTimer t;t.start();wait(120);
        while (selected && !query->isEnabled() && t.elapsed()<90000) wait(140);
        const bool found=selected && locate->isEnabled() && study->save(out.filePath("panel-gap.csv"),false,error);
        check(found,"检查柱全程表面净距及定位",choice+" "+detail()+error);
        const bool focused=zoom->isVisible() && zoom->isEnabled();
        if (focused) {zoom->click();wait(160);}
        check(focused && choice.contains("检查柱"),"按名称选择检查柱并聚焦",choice);
        if (found) locate->click();
        wait(250);frame(title,145);shot("wing-clearance");
        auto* timeline=button("mxCableGapPlot");
        auto* saveTimeline=button("mxCableGapSeries");
        const bool sampled=found && timeline && timeline->isVisible() && timeline->isEnabled() &&
            saveTimeline && saveTimeline->isEnabled() && study->saveGapFrames(out.filePath("panel-gap-series.csv"),error);
        check(sampled,"按保存时刻导出检查柱净距",detail()+error);
        if (sampled) {
            timeline->click();wait(330);
            locate->click();wait(170);
            check(timeline->text().contains("还原"),"逐帧净距与阈值曲线",detail());
            frame(title,135);shot("wing-gap-curve");
            const bool edited=value("mxCableGapLimit","1 mm");
            check(edited && !saveTimeline->isEnabled() && !locate->isEnabled() &&
                !study->saveGapFrames(out.filePath("stale.csv"),error) &&
                !QFileInfo::exists(out.filePath("stale.csv")),"改变阈值后旧的逐帧时程失效",error);
        }
    }
    return valid;
}
} // namespace MxMotionExt::TrialApplications
