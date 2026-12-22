#pragma once
#include "TrialTwinCable.h"

namespace MxMotionExt {
// 同一末位置分别验证指定材料点、按初始位置分配和静止重装。读数取自重开的归档。
template<class Wait,class Test,class Image,class Marker,class Chart>
void verifyStationSlide(QWidget* root,const MotionOcc::RigidResult& result,const QDir& out,
                        Wait wait,Test test,Image shot,Marker markers,Chart chart) {
    const auto fixture=qEnvironmentVariable("MX_TRIAL_STATION_CASE");
    const bool reset=fixture=="reset";
    const bool automatic=fixture=="auto";
    const auto n=result.frames.size();
    const double material=reset?39.746875:automatic?39.5:39.25;
    const auto* force=MotionOcc::CableStudy::column(result,1,"ClampForce_1");
    const auto* station=MotionOcc::CableStudy::column(result,1,"MaterialStation_1");
    const auto* pos=MotionOcc::CableStudy::column(result,1,"ClampPoint_1");
    const auto* ref=MotionOcc::CableStudy::column(result,1,"ReferenceLength");
    const bool setup=force && station && pos && ref && force->components==3 && pos->components==3 &&
        station->components==1 && ref->components==1 && n==(reset?4:1201);
    test(setup,"29 归档通道与帧数",QString::number(n));
    if (!setup) return;
    double motion=0.,reaction=0.;
    double low=force->values.front(),high=low;
    for (size_t i=0;i<n;++i) {
        const double t=result.frames[i].seconds;
        const double u=reset?1.:std::min(1.,t/.02);
        const double x=40.+.25*u*u*(3.-2.*u);
        const double f=force->values[i*3];
        motion=std::max({motion,std::abs(pos->values[3*i]-x),std::abs(pos->values[3*i+1]),
            std::abs(pos->values[3*i+2]),std::abs(station->values[i]-material),std::abs(ref->values[i]-158.)});
        if ((reset && i) || t>=.027) {
            const double exact=450.*std::acos(-1.)*4.*((160.-x)/(158.-material)-x/material);
            reaction=std::max(reaction,std::abs(f-exact));
        }
        low=std::min(low,f);high=std::max(high,f);
    }
    test(motion<1.e-7 && reaction<1.e-5,"29 行程、材料点与保持反力",
         QString("最大误差 %1 mm / %2 N。末帧 %3 N").arg(motion).arg(reaction).arg(force->values[3*n-3],0,'g',12));
    auto* owner=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    MotionCableStudyPanel* panel=nullptr;
    if (owner) for (auto* child:owner->children())
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(child)) panel=p;
    if (!panel) {test(false,"29 线缆检查面板","入口未展开");return;}
    const auto combo=[&](const QString& suffix){return owner->findChild<QComboBox*>("mxCableStudy"+suffix);};
    auto* mode=combo("Mode");auto* q=combo("Quantity");auto* source=combo("Source");auto* span=combo("Span");
    auto* mount=combo("Mount");auto* axis=combo("Axis");auto* extreme=combo("Extreme");
    auto* readout=owner->findChild<QLabel*>("mxCableStudyReading");
    auto* delta=owner->findChild<QLabel*>("mxCableStudyDelta");
    auto* locate=owner->findChild<QPushButton*>("mxCableStudyLocate");
    auto* keep=owner->findChild<QPushButton*>("mxCableStudyKeep");
    auto* history=owner->findChild<QPushButton*>("mxCableStudyHistory");
    auto* forget=owner->findChild<QPushButton*>("mxCableStudyClear");
    if (!mode || !q || !source || !span || !mount || !axis || !extreme || !readout || !delta ||
        !locate || !keep || !forget || !history) {test(false,"29 线缆检查","缺少控件");return;}
    auto reveal=[&] {
        wait(65);
        for (auto* w=owner->parentWidget();w;w=w->parentWidget())
            if (auto* area=qobject_cast<QScrollArea*>(w)) {area->ensureWidgetVisible(readout,2,5);break;}
        wait(90);
    };
    const auto bounds=[&] {
        for (QWidget* w:QList<QWidget*>{mode,q,source,span,mount,axis,extreme,readout,delta,locate}) {
            if (!w->isVisibleTo(owner)) continue;
            const auto point=w->mapTo(owner,QPoint());
            if (point.x()<-1 || point.y()<0 || point.x()+w->width()>owner->width()+1 ||
                point.y()+w->height()>owner->height()+1 || w->height()<w->fontMetrics().height()) return false;
        }
        return readout->isVisibleTo(owner) && readout->height()>=readout->heightForWidth(readout->width());
    };
    QString error;
    const auto save=[&](const QString& tag) {return panel->save(out.filePath("29-"+tag+".csv"),false,error);};
    if (forget->isEnabled()) forget->click();
    source->setCurrentIndex(source->findData(1));
    mode->setCurrentIndex(0);
    q->setCurrentIndex(q->findData("ClampForce"));
    mount->setCurrentIndex(mount->findData("_1"));
    axis->setCurrentIndex(0);reveal();
    test(q->count()<=10 && q->currentText()=="夹具受力" && mount->count()==3 &&
         mount->currentIndex()==1 && mount->currentText()=="路径点 1" && axis->count()==4 &&
         axis->currentText()=="合量" && !extreme->isVisibleTo(owner) && save("norm"),
         "29 夹具按路径排序，物理量与分量分选",readout->text()+error);
    axis->setCurrentIndex(axis->findData(0));extreme->setCurrentIndex(1);reveal();
    const bool minOk=extreme->isVisibleTo(owner) && locate->text()=="定位最小值" && locate->isEnabled() &&
        readout->text().contains(QString::number(low,'g',6)+" N") && bounds() && save("min");
    test(minOk,"29 全局 X 最小值、边界与导出",readout->text()+error);
    locate->click();reveal();shot("min");
    history->click();reveal();shot("history");
    const bool presented=chart("全局 X","N",force->values[3*n-3]) && history->text()=="还原曲线" && bounds();
    test(presented,"29 图表沿实际原始时刻呈现所选全局力分量",history->text());
    keep->click();extreme->setCurrentIndex(0);reveal();
    test(locate->text()=="定位最大值" && readout->text().contains(QString::number(high,'g',6)+" N") &&
        delta->text().contains("极值") && save("max"),"29 区分正负两端极值",readout->text()+delta->text()+error);
    extreme->setCurrentIndex(1);axis->setCurrentIndex(axis->findData(1));reveal();
    test(delta->text().contains("分量") && axis->currentText()=="全局 Y" && save("y"),
         "29 基准拒绝错轴",readout->text()+delta->text()+error);
    axis->setCurrentIndex(axis->findData(0));mount->setCurrentIndex(0);reveal();
    test(delta->text().contains("夹具") && mount->currentData()=="I" && save("start"),
         "29 基准拒绝错夹具",readout->text()+delta->text()+error);
    mount->setCurrentIndex(1);reveal();
    test(delta->text().contains("已设为基准") && bounds(),"29 返回同位置同轴",delta->text());
    forget->click();q->setCurrentIndex(q->findData("ClampTorque"));axis->setCurrentIndex(axis->findData(2));reveal();
    test(q->currentText()=="夹具力矩" && axis->currentText()=="全局 Z" && mount->currentData()=="_1" &&
         readout->text().contains(" N·mm") && save("moment"),"29 夹具力矩保留所选夹具",readout->text()+error);
    q->setCurrentIndex(q->findData("CenterlineLength"));reveal();
    test(!mount->isVisibleTo(owner) && !axis->isVisibleTo(owner) && !extreme->isVisibleTo(owner) &&
        readout->text().contains("160 mm") && save("length"),"29 标量隐藏夹具属性",readout->text()+error);
    q->setCurrentIndex(q->findData("PeakCurvature"));reveal();
    test(chart("最大曲率","1/mm",0.),"29 直线按曲率显示，避免伪造半径",readout->text());
    mode->setCurrentIndex(mode->findText("夹具间余量"));span->setCurrentIndex(span->findData("0/1"));
    locate->click();reveal();shot("left");
    test(chart("首端 → 路径点 1","mm",material-40.25),"29 由载荷转到首段余量时程",readout->text());
    const bool left=span->currentData()=="0/1" && !q->isVisibleTo(owner) && span->isVisibleTo(owner) &&
        locate->text()=="定位最小余量" && bounds() && save("left");
    test(left && markers(40.25,reset?0.:.02),"29 首段余量与两处夹具定位",readout->text()+error);
    span->setCurrentIndex(span->findData("1/-1"));locate->click();reveal();shot("right");
    test(span->currentData()=="1/-1" && bounds() && save("right") && markers(reset?119.75:120.,0.),
         "29 末段余量与两处夹具定位",readout->text()+error);
    history->click();reveal();
    test(history->text()=="查看时程" && chart({},{},0.),"29 还原原有曲线",history->text());
}
} // namespace MxMotionExt
