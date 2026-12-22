#pragma once
#pragma execution_character_set("utf-8")

#include "TrialDesktopActions.h"
#include "MotionPanelHub.h"
#include "NativeCableReport.h"
#include "mMotionAnimationPanel.h"
#include "mMotionScenario.h"
#include "mMotionResultData.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/ZsEngine_NephogramWindow.h"
#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <algorithm>
#include <cmath>
#include <functional>

namespace MxMotionExt::Trial {

using CableCheck=std::function<void(bool,QString,QString)>;
using CablePump=std::function<void(int)>;
void checkCableFields(QWidget*,const QDir&,const QString&,const QString&,
                      const MotionOcc::NativeMotionInput&,mxr::CCSMRendWidget*,const CableCheck&);

// 专项回归构造两个互相矛盾的峰值。仅替换测试进程内的显示数据，退出前恢复；不存盘或截图。
inline void checkDisplacementPeak(MechMotionData::mMotionScenario* scenario,int sid,
                                  const CablePump& wait,const CableCheck& test) {
    auto* result=scenario?scenario->getResult():nullptr;
    if (!result || result->m_flexBodies.isEmpty() || result->m_flexBodies.front().m_frames.size()<70) {
        test(false,"位移极值回归需要柔性体时程",{});return;
    }
    auto* hub=MotionPanelHub::instance();
    hub->uneditAll(true);
    const auto saved=result->m_flexBodies;
    auto fb=saved.front();
    fb.m_nInterfaces=0;
    fb.m_nModes=1;
    fb.m_interfacePose0.clear();
    fb.m_psi.clear();
    for (int i=0;i<fb.m_frames.size();++i) {
        auto& fr=fb.m_frames[i];
        fr.m_interfacePose.clear();
        fr.m_modalQ={i==25?100.:1.};
        fr.m_nodePositions=fb.m_nodeX0;
        for (int k=0;k<fr.m_nodePositions.size();k+=3) fr.m_nodePositions[k]+=i==67?7.:.1;
    }
    result->m_flexBodies={fb};
    hub->openAnimation(sid);wait(120);
    auto* ani=hub->activeAnimationPanel();
    if (ani) {
        ani->setFlexContourQuantity(int(FlexDynamicQuantity::DisplacementTotal));
        ani->setCurrentTime(0.);
        wait(80);
        ani->jumpToPeakFlexFrame();
        wait(80);
    }
    const int frame=ani?ani->displayedFrameFor(sid):-1;
    test(frame==67,"定位合位移极大帧，与模态系数极大帧区分",QString("极大帧 %1，预期 68，模态系数极大帧 26").arg(frame+1));
    hub->uneditAll(true);wait(50);
    result->m_flexBodies=saved;
}

inline bool cableExercise(const QString& name) {
    return name=="ribbon-slide.motion.json" || name=="cable-press.motion.json" ||
           name=="cable-capstan.motion.json";
}

inline void checkCableExercise(QWidget* main,MechMotionData::mMotionScenario* scenario,int sid,
             const MotionOcc::NativeMotionInput& input,const MotionOcc::RigidResult& result,
             const QDir& out,const QString& id,const QString& name,const CablePump& wait,const CableCheck& test) {
    const bool ribbon=name=="ribbon-slide.motion.json",pulley=name=="cable-capstan.motion.json";
    const QString group=pulley?"pulleyCables":"flexibleCables";
    auto* hub=MotionPanelHub::instance();
    const auto n=int(result.frames.size());
    auto* play=scenario?scenario->getResult():nullptr;
    if (!play || play->m_flexBodies.isEmpty() || n<5 || !result.complete()) {
        test(false,id+" 缺少线缆回放网格或求解未完成",{});return;
    }
    auto* viewport=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* view=viewport?viewport->getPreRenderWidget():nullptr;
    auto* ctrl=view?view->GetSymbolController():nullptr;
    auto meshSize=[&](const QString& key) {
        if (!ctrl || !ctrl->isExistSymbol(key)) return 0;
        auto* symbol=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(key);
        return symbol && symbol->_showState && !symbol->_faceIndex.empty() && symbol->_faceColorArray.size()==symbol->_vexter.size()
            ? int(symbol->_vexter.size()) : 0;
    };
    auto shot=[&](const QString& suffix) {
        wait(120);trialWindowImage(main).save(out.filePath(id+"-"+suffix+".png"));
    };
    const auto initial="mxCable_"+group+"_0";
    const auto animated=QString("mxCableFrame_%1").arg(play->m_flexBodies.front().m_bodyId);
    shot("installed");
    test(meshSize(initial)>8,id+" 安装位置显示截面",QString("顶点 %1").arg(meshSize(initial)));
    auto channel=[&](const QString& k)->const std::vector<double>&{
        static const std::vector<double> empty;
        for (const auto& c:result.channels)
            if (c.sourceType==group && c.sourceId==0 && c.variable==k && c.components==1 && int(c.values.size())==n)
                return c.values;
        return empty;
    };
    auto maxVal=[&](const QString& k) {
        const auto& v=channel(k);
        return v.empty()?std::numeric_limits<double>::quiet_NaN():*std::max_element(v.begin(),v.end());
    };
    if (pulley) {
        const auto& a=channel("SpanTension_1");const auto& b=channel("SpanTension_2");
        const auto& c=channel("SpanTension_3");const auto& l=channel("TotalLength");
        const double pi=std::acos(-1.),ratio=std::exp(.12*pi/2.);
        const int i=n/2;
        const bool match=n==241 && !a.empty() && !b.empty() && !c.empty() && !l.empty() &&
            std::abs(l[i]-320.-24.*pi)<1.e-5 && std::abs(a[0]-40.)<1.e-8 &&
            std::abs(b[i]/a[i]-ratio)<1.e-6 && std::abs(c[i]/b[i]-ratio)<1.e-6 &&
            std::abs(maxVal("MaxNominalStress")-maxVal("MaxTension")/5.)<1.e-7;
        test(match,id+" 双轮包角与三段张力比",QString("第三段峰值 %1 N，理论比 %2").arg(maxVal("SpanTension_3")).arg(ratio));
    } else {
        const auto& length=channel("CenterlineLength");
        const auto& radius=channel("MinBendRadius");
        const auto& pressure=channel("CableContactNormal");
        if (ribbon) {
            test(n==241 && !radius.empty() && radius.front()>87. && radius.back()<54. &&
                 maxVal("BendUtilization")>140. && maxVal("CenterlineLength")<154. && maxVal("MaxTorsionalMoment")<1.e-7,
                 id+" 移动端压缩排线，弯曲由满足变为超限",QString("最大弯曲比 %1%").arg(maxVal("BendUtilization")));
        } else {
            test(n==501 && !length.empty() && length.front()>159.99 && maxVal("CenterlineLength")<160.1 &&
                 !pressure.empty() && std::abs(pressure.front())<1.e-9 && std::abs(pressure.back())<1.e-9 &&
                 std::abs(maxVal("CableContactDepth")-.14)<.003 && std::abs(maxVal("CableContactNormal")-1.4)<.03 &&
                 maxVal("CableContactCount")==1.,id+" 压轮接触、卸载和线长",
                 QString("最大压入 %1 mm，最大法向力 %2 N").arg(maxVal("CableContactDepth")).arg(maxVal("CableContactNormal")));
        }
        QString error;
        const auto path=out.filePath(id+"-bend.csv");
        const auto ok=MotionOcc::exportCableBends(path,result,input.document,0,n-1,error);
        QFile file(path);
        const auto content=file.open(QIODevice::ReadOnly)?file.readAll():QByteArray();
        test(ok && content.count('\n')==n+1 && content.contains("满足") && content.contains(ribbon?"超限":"直线"),
             id+" 导出半径、弧长位置、坐标和检查结果",error);
    }
    hub->openAnimation(sid);wait(145);
    auto* ani=hub->activeAnimationPanel();
    auto* fit=ani?ani->findChild<QPushButton*>("mxFitMotion"):nullptr;
    auto* combo=ani?ani->findChild<QComboBox*>("originalMotionFlexContour"):nullptr;
    auto* jump=ani?ani->findChild<QPushButton*>("motionJumpFlexPeakBtn"):nullptr;
    auto* label=ani?ani->findChild<QLabel*>("motionFlexPeakSummary"):nullptr;
    if (!ani || !fit || !combo || !jump || !label) {
        test(false,id+" 线缆回放控件",{});hub->uneditAll(true);return;
    }
    fit->click();wait(125);
    ani->setFlexContourQuantity(int(FlexDynamicQuantity::DisplacementTotal));
    ani->setCurrentTime(result.frames[n/2].seconds);shot("displacement");
    test(meshSize(animated)>8 && !meshSize(initial),id+" 回放彩色截面，建模图元隐藏",
         QString("顶点 %1，安装顶点 %2").arg(meshSize(animated)).arg(meshSize(initial)));
    ani->setFlexContourQuantity(int(FlexDynamicQuantity::VonMisesStress));wait(130);
    const bool chosen=combo->currentData().toInt()==int(FlexDynamicQuantity::VonMisesStress);
    // 排线支持空间扭矩，绝对节点坐标圆线没有扭转自由度，滑轮绳仅有名义应力。
    using Quantity=FlexDynamicQuantity;
    QVector<int> expected{int(Quantity::DisplacementTotal)},actual;
    if (!pulley) {
        expected << int(Quantity::CableBendUse) << int(Quantity::CableCurvature) << int(Quantity::CableBending);
        if (ribbon) expected << int(Quantity::CableTorsion) << int(Quantity::CableNormalStrain)
                                 << int(Quantity::CableNormalStress);
    }
    expected << int(Quantity::VonMisesStress);
    QStringList labels;
    for (int i=0;i<combo->count();++i) {
        actual << combo->itemData(i).toInt();
        labels << combo->itemText(i);
    }
    test(actual==expected && chosen && jump->isEnabled() && label->text().contains("MPa") &&
         pulley==combo->currentText().contains("名义"),id+" 仅列可用物理量，区分名义应力和等效应力",
         labels.join(" / ")+"  "+label->text());
    jump->click();shot("stress");
    const int peak=ani->displayedFrameFor(sid);
    const auto& stress=channel(pulley?"MaxNominalStress":"MaxEquivalentStress");
    const double value=maxVal(pulley?"MaxNominalStress":"MaxEquivalentStress");
    test(chosen && peak>=0 && peak<int(stress.size()) && std::abs(stress[peak]-value)<1.e-6,
         id+" 极值帧与时程峰值一致",QString("第 %1 帧，峰值 %2 MPa").arg(peak+1).arg(value));
    // 排线算例采用默认连续色带。逐帧将三维网格颜色与当帧刻度、截面应力核对，并检查实际帧缓冲。
    if (ribbon && ctrl && view && !play->m_flexBodies.isEmpty()) {
        auto* bar=view->getColorTableRender();
        int examined=0,stale=0,badFrames=0,maxError=0,minPainted=INT_MAX,slotsUsed=0;
        const auto& samples=play->m_flexBodies.front().m_frames;
        for (int j:{40,120,200,81,201,60,125,241-1,101,198,203,82}) {
            if (j>=n || j>=samples.size() || !bar) break;
            ani->setCurrentTime(result.frames[j].seconds);wait(35);
            const auto stamp=trialWindowImage(main);
            auto* symbol=ctrl->isExistSymbol(animated)?ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(animated):nullptr;
            const auto& stress=samples[j].m_modalQ;
            const auto ticks=bar->GetValue();
            const int slotsCount=bar->GetColorCount();
            const auto* bytes=bar->GetColorData();
            if (slotsCount<2 || !bytes || !symbol || ticks.empty() || stress.size()!=symbol->_faceColorArray.size()) continue;
            const std::vector<unsigned char> palette(bytes,bytes+3*slotsCount);
            slotsUsed=slotsCount;
            const double a=*std::min_element(ticks.begin(),ticks.end());
            const double b=*std::max_element(ticks.begin(),ticks.end());
            if (b<=a) continue;
            for (int k=0;k<stress.size();++k) {
                const double f=std::clamp((stress[k]-a)/(b-a),0.,1.)*(slotsCount-1);
                const int left=std::min(slotsCount-2,int(f));
                const auto& color=symbol->_faceColorArray[k];
                for (int plane=0;plane<3;++plane) {
                    const double expected=palette[3*left+plane]*(left+1-f)+palette[3*left+3+plane]*(f-left);
                    const int diff=int(std::round(std::abs(color[plane]-expected)));
                    maxError=std::max(maxError,diff);
                    if (diff>2) ++stale;
                }
                ++examined;
            }
            const auto scale=main->devicePixelRatioF();
            const QRect box=QRect(view->mapTo(main,QPoint())*scale,view->size()*scale).intersected(stamp.rect());
            int painted=0;
            for (int y=box.y()+box.height()/6;y<box.y()+box.height()*2/3;++y)
                for (int x=box.x()+box.width()/3;x<box.x()+box.width()*2/3;++x) {
                    const auto pixel=stamp.pixel(x,y);
                    const int high=std::max({qRed(pixel),qBlue(pixel),qGreen(pixel)});
                    const int low=std::min({qRed(pixel),qBlue(pixel),qGreen(pixel)});
                    if (high>220 && low<45) ++painted;
                }
            minPainted=std::min(minPainted,painted);
            if (painted<std::max(100,box.width()*box.height()/600)) {
                if (!badFrames) stamp.save(out.filePath(id+"-color-mismatch.png"));
                ++badFrames;
            }
        }
        test(examined>=1200 && !stale && !badFrames,id+" 连续定位的排线颜色与当前刻度和截面应力一致",
             QString("色阶 %1，核对 %2 点，异常分量 %3，最大色差 %4，异常帧 %5，最少着色像素 %6")
                .arg(slotsUsed).arg(examined).arg(stale).arg(maxError).arg(badFrames).arg(minPainted));
    }
    auto* radiusInfo=ani->findChild<QLabel*>("motionCableRadius");
    auto* minimum=ani->findChild<QPushButton*>("motionCableMinimum");
    auto* first=ani->findChild<QPushButton*>("motionCableFirstViolation");
    auto* scopeBox=ani->findChild<QComboBox*>("originalMotionFlexScope");
    test(scopeBox && !scopeBox->isVisible(),id+" 只有一个柔性构件时隐藏无效范围选择",{});
    if (pulley) {
        test(radiusInfo && !radiusInfo->isVisible() && minimum && !minimum->isVisible() &&
             first && !first->isVisible(),id+" 拉索不显示柔性线缆半径检查",{});
    } else if (radiusInfo && minimum && first) {
        const auto& k=channel("PeakCurvature");
        const auto& limit=channel("MinBendLimit");
        int lowest=-1,crossing=-1;
        if (int(k.size())==n && int(limit.size())==n) {
            lowest=int(std::max_element(k.begin(),k.end())-k.begin());
            for (int i=0;i<n;++i) if (limit[i]*k[i]>1.+1.e-9) {crossing=i;break;}
        }
        const auto mark=[&](const QString& key,int frame) {
            if (!ctrl || frame<0 || frame>=n || !ctrl->isExistSymbol(key)) return false;
            auto* data=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(key);
            if (!data || !data->_showState || data->_vexter.size()!=1) return false;
            for (const auto& c:result.channels)
                if (c.sourceType==group && c.sourceId==0 && c.variable=="BendPoint" &&
                    c.components==3 && int(c.values.size())==n*3) {
                    const auto& v=c.values;
                    const int p=frame*3;
                    return (data->_vexter.first()-QVector3D(float(v[p]),float(v[p+1]),float(v[p+2]))).length()<1.e-4f;
                }
            return false;
        };
        const auto red=QStringLiteral("mxMotionBendViolation"), amber=QStringLiteral("mxMotionBendFocus");
        ani->setCurrentTime(result.frames[0].seconds);wait(40);
        const bool startOk=radiusInfo->isVisible() && (ribbon?radiusInfo->text().contains("87.44"):radiusInfo->text().contains("直线"));
        minimum->click();shot("tightest");
        const auto sample=ani->displayedFrameFor(sid);
        test(startOk && minimum->isVisible() && minimum->isEnabled() && sample==lowest &&
             mark(ribbon?red:amber,lowest) && ribbon==radiusInfo->text().contains("超限"),
             id+" 实际最小弯曲半径帧和空间坐标",
             QString("第 %1 帧，预期 %2，%3").arg(sample+1).arg(lowest+1).arg(radiusInfo->text()));
        if (ribbon && crossing>0) {
            first->click();shot("first");
            int index=ani->displayedFrameFor(sid);
            test(index==crossing && index<lowest && first->isEnabled() && mark(red,index) &&
                 radiusInfo->text().contains("超限"),id+" 首次超限与最小半径分别定位",
                 QString("第 %1 帧，预期 %2，%3").arg(index+1).arg(crossing+1).arg(radiusInfo->text()));
            ani->setCurrentTime(.46*result.frames[crossing-1].seconds+.54*result.frames[crossing].seconds);wait(40);
            test(!ctrl->isExistSymbol(red) && radiusInfo->text().contains("近帧"),id+" 插值位置只读邻近帧，不绘制虚假坐标",{});
        } else test(!ribbon && crossing<0 && !first->isEnabled(),id+" 全程满足下限，禁用首次超限按钮",{});
        ani->setCurrentTime(result.frames.front().seconds);wait(70);
        test(ctrl && !ctrl->isExistSymbol(red) && !ctrl->isExistSymbol(amber) && !radiusInfo->text().contains("超限"),
             id+" 时间轴返回首帧后移除热点",{});
    } else test(false,id+" 未找到弯曲定位按钮",{});
    hub->uneditAll(true);wait(125);
    test(meshSize(initial)>8 && !meshSize(animated),id+" 结束回放后恢复安装位置",QString("顶点 %1").arg(meshSize(initial)));
    hub->openEditExtendedEntity(group,0);shot("editor");
    test(meshSize(initial)>8,id+" 编辑时保持截面预览",QString("顶点 %1").arg(meshSize(initial)));
    if (QCoreApplication::arguments().contains("--trial-cable-edit"))
        checkCableFields(main,out,id,group,input,view,test);
    hub->uneditAll(true);wait(85);
}
} // namespace MxMotionExt::Trial
