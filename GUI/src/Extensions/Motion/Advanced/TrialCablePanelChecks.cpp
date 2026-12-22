#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "NativeMotionSolver.h"
#include "NativeCableInspection.h"
#include "NativeCableReferences.h"
#include "NativeMeasurementReplay.h"
#include "MotionExtendedPanels.h"
#include "mTreeModel.h"
#include <QTreeView>
#include <QGridLayout>
#include <QToolButton>
#include <QToolTip>
#include <QHelpEvent>
#include "mDirectionSelectorWidget.h"
#include "mPointPickerWidget.h"
#include "mFoldSection.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/label/SymbolDescription.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <functional>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Trial {
void checkCableFields(QWidget* main,const QDir& out,const QString& id,
                      const QString& group,const MotionOcc::NativeMotionInput& input,
                      mxr::CCSMRendWidget* view,const std::function<void(bool,QString,QString)>& test) {
    QString notes;
    DesktopActions ui(main,out,id+"-tools",notes);
    auto* summary=ui.visible("native_section_summary");
    auto* parent=summary?summary->parentWidget():nullptr;
    if (!parent) {test(false,id+" 未找到线缆属性窗口",notes);return;}
    const auto current=[&]() {return measurementDocument().entity(group,0);};
    const auto original=current();
    const auto snapshot=[&](const QString& key) {ui.wait(130);trialWindowImage(main).save(out.filePath(id+"-"+key+".png"));};
    const auto object=[&](const QString& key) {return parent->findChild<QWidget*>("native_"+key);};
    const auto reveal=[&](QWidget* w) {
        if (!w || !w->isVisible()) return false;
        for (auto* p=w->parentWidget();p;p=p->parentWidget()) {
            if (auto* area=qobject_cast<QScrollArea*>(p)) area->ensureWidgetVisible(w,4,12);
        }
        ui.wait(65);
        return !w->visibleRegion().isEmpty();
    };
    const auto fold=[&](const QString& key,bool on=true) {
        auto* f=dynamic_cast<MechMainWindow::FoldSection*>(object("section_"+key));
        if (!f) return false;
        if (on!=f->isExpanded()) {
            bool hit=false;
            for (auto* b:f->findChildren<QAbstractButton*>()) {
                if (b->text()==f->title() && reveal(b)) {hit=ui.tap(b);break;}
            }
            if (!hit) f->setExpanded(on);
            ui.wait(160);
        }
        return f->isExpanded()==on;
    };
    const auto number=[&](const QString& key,const QString& text) {
        auto* field=qobject_cast<QLineEdit*>(object(key));
        if (!field || !reveal(field)) {notes+=" 未显示 "+key;return false;}
        const bool typed=ui.replaceText(field,text);
        if (typed) ui.key(field,Qt::Key_Return);
        ui.wait(95);
        if (!typed) notes+=" 输入失败 "+key+" "+field->text();
        return typed;
    };
    const auto choose=[&](const QString& key,const QVariant& v) {
        auto* cb=qobject_cast<QComboBox*>(object(key));
        if (!cb || !reveal(cb) || !cb->isEnabled()) {notes+=" 选择器不可见 "+key;return false;}
        const int ix=cb->findData(v);
        if (ix<0) {notes+=" 缺少选项 "+key;return false;}
        if (cb->currentIndex()==ix) return true;
        if (!ui.tap(cb,{cb->width()-9,cb->height()/2})) return false;
        ui.wait(80);
        auto* list=cb->view();
        const auto target=cb->model()->index(ix,cb->modelColumn());
        list->scrollTo(target);
        ui.wait(50);
        const auto area=list->visualRect(target).intersected(list->viewport()->rect());
        const bool hit=!area.isEmpty() && list->indexAt(area.center())==target && ui.tap(list->viewport(),area.center());
        ui.wait(110);
        if (!hit || cb->currentIndex()!=ix) {
            notes+=QString(" 选择失败 %1 %2→%3").arg(key).arg(cb->currentIndex()).arg(ix);
            cb->hidePopup();return false;
        }
        return true;
    };
    const auto tap=[&](const QString& key) {
        auto* button=object(key);
        if (!button || !reveal(button) || !button->isEnabled()) {notes+=" 操作不可用 "+key;return false;}
        const auto hit=ui.tap(button);
        ui.wait(85);return hit;
    };
    // 24 的宽度方向为 +Y，26 的首轮轮轴为 -Y。本次反向两次后恢复原记录。
    using CableDirection=MechMainWindow::mDirectionSelectorWidget;
    const auto directionCheck=[&](CableDirection* axis,bool wheel) {
        if (!axis || !reveal(axis) || current()!=original) return false;
        const auto mode=[&](CableDirection::DirectionMode next) {
            axis->setDirectionMode(next);ui.wait(85);
            return axis->directionMode()==next && current()==original;
        };
        const auto edit=[&](bool start,const QString& text) {
            auto* ctrl=start?axis->startPickController():axis->endPickController();
            auto* pick=ctrl?ctrl->widget():nullptr;
            auto* box=pick?pick->parentWidget():nullptr;
            auto* grid=box?qobject_cast<QGridLayout*>(box->layout()):nullptr;
            if (!grid || !grid->itemAtPosition(0,1) || grid->itemAtPosition(0,1)->widget()!=pick) return false;
            auto* cell=grid->itemAtPosition(1,1);
            auto* field=cell?qobject_cast<QLineEdit*>(cell->widget()):nullptr;
            if (!field || !reveal(field) || !ui.replaceText(field,text)) return false;
            ui.key(field,Qt::Key_Return);ui.wait(85);
            return true;
        };
        auto flipped=original;
        const QJsonObject dir{{"x",0.},{"y",wheel?1.:-1.},{"z",0.}};
        if (wheel) {
            auto list=original.value("pulleys").toArray();
            if (list.isEmpty()) return false;
            auto first=list.at(0).toObject();
            first["axis"]=dir;list[0]=first;flipped["pulleys"]=list;
        } else flipped["sectionYDirection"]=dir;
        const bool pending=mode(CableDirection::SelectObject) && mode(CableDirection::CustomCoordinate)
            && edit(true,"1,1,0") && current()==original && mode(CableDirection::DirectInput)
            && mode(CableDirection::CustomCoordinate) && edit(true,"1,1,0") && current()==original
            && edit(false,"1,1,0") && current()==original;
        const bool complete=pending && edit(false,wheel?"1,2,0":"1,0,0") && current()==flipped;
        bool reversed=false;
        if (complete) for (auto* b:axis->findChildren<QToolButton*>()) {
            if (b->toolTip()!=QStringLiteral("反向") || !b->isEnabled() || !reveal(b)) continue;
            reversed=ui.tap(b);ui.wait(90);break;
        }
        const bool restored=mode(CableDirection::DirectInput);
        if (!pending || !complete || !reversed || !restored)
            notes+=QString(" 方向流程 未完成保持=%1 完成=%2 翻向=%3 恢复=%4")
                .arg(pending).arg(complete).arg(reversed).arg(restored);
        return pending && complete && reversed && restored;
    };
    const auto changedOnly=[&](const QString& key,double target) {
        auto row=original;row[key]=target;return row==current();
    };
    const auto rerun=[&](const std::function<bool(const MotionOcc::RigidResult&)>& verify) {
        MotionOcc::NativeMotionInput in=input;
        in.document=measurementDocument();
        QString error;
        MotionOcc::RigidResult r;
        const bool done=MotionOcc::validateNativeMotionDocument(in.document,error) &&
              MotionOcc::solveNativeMotion(in,r,error)==MotionOcc::SolveStatus::Completed && r.complete();
        if (!done) notes+=" 复算 "+error;
        return done && verify(r);
    };
    const auto highlighted=[&](const QVector3D& point,double r) {
        if (!view) return false;
        auto* ctrl=view->GetSymbolController();
        const QString key="mxCableSelectedStation";
        if (!ctrl || !ctrl->isExistSymbol(key)) return false;
        auto* mark=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(key);
        if (!mark || !mark->_showState || mark->_vexter.isEmpty() ||
            mark->_pointIndex_size.size()!=1 || (mark->_vexter[0]-point).length()>1.e-4) return false;
        if (r==0.) return mark->_lineIndex.empty();
        if (mark->_lineIndex.size()<48u) return false;
        for (int i=1;i<mark->_vexter.size();++i) {
            const auto delta=mark->_vexter[i]-point;
            if (std::abs(delta.length()-r)>1.e-4 || std::abs(delta.y())>1.e-4) return false;
        }
        return true;
    };
    auto treeLimit=[&](bool alarm) {
        ui.wait(90);
        for (auto* tree:main->findChildren<QTreeView*>()) {
            if (!tree->model() || !tree->isVisible()) continue;
            const auto name=original.value("name").toString();
            const auto start=tree->model()->index(0,0,tree->rootIndex());
            const auto matches=tree->model()->match(start,Qt::DisplayRole,name,-1,Qt::MatchExactly|Qt::MatchRecursive);
            for (const auto& idx:matches) {
                const auto path=idx.data(MechPreData::Roles::Icon2Role).toString();
                if (path.isEmpty()) continue;
                tree->scrollTo(idx);
                ui.wait(75);
                const auto rect=tree->visualRect(idx);
                if (!rect.isValid()) continue;
                const auto pt=rect.intersected(tree->viewport()->rect()).center();
                QHelpEvent hover(QEvent::ToolTip,pt,tree->viewport()->mapToGlobal(pt));
                QApplication::sendEvent(tree->viewport(),&hover);
                ui.wait(65);
                const auto tip=QToolTip::text();
                snapshot(alarm?"tree-limit":"tree-normal");
                QToolTip::hideText();
                const bool good=path.endsWith(alarm?"cable_limit.svg":"conn_flexible_cable.svg") &&
                      !QIcon(path).pixmap(20,20).isNull() && tip.contains("半径下限") && tip.contains("超限")==alarm;
                if (good) return true;
                notes+=" 图标 "+path+" 提示 "+tip;
            }
        }
        return false;
    };
    if (id=="24") {
        for (const QString family:{"flexibleCables","tensionCables","pulleyCables"}) {
            auto doc=input.document;
            const auto entity=createDefaultExtendedEntity(doc,family);
            auto data=doc.root["motionData"].toObject();
            auto list=data[family].toArray();
            list.append(entity);
            data[family]=list;
            doc.root["motionData"]=data;
            QString problem;
            const bool valid=MotionOcc::validateNativeMotionDocument(doc,problem);
            if (valid && family=="flexibleCables") problem=MotionOcc::cableAnalysisIssue(entity);
            if (valid && family=="pulleyCables") problem=MotionOcc::pulleyPathIssue(entity);
            test(valid && problem.isEmpty() && entity["preloadForce"].toDouble(-1.)==0. &&
                 entity["bodyIId"].toInt(-1)==1 && (family!="flexibleCables" || entity["stressFreeState"]=="Assembled"),
                 id+" 新建"+extendedCollectionLabel(family)+"采用有效路径、活动安装体和零预张力",problem);
        }
        auto probe=input.document;
        QJsonObject data;
        data["tensionCables"]=QJsonArray{QJsonObject{{"id",0},{"name","绳索甲"},{"markerIId",5},{"markerJId",7},{"bodyIId",8}}};
        data["markers"]=QJsonArray{QJsonObject{{"id",5},{"bodyId",9}},QJsonObject{{"id",7},{"bodyId",3}}};
        data["flexibleCables"]=QJsonArray{QJsonObject{{"id",1},{"name","线缆乙"},{"bodyIId",8},{"endConditionI","Free"},
            {"waypoints",QJsonArray{QJsonObject{{"clampMode","Free"},{"bodyId",8}},QJsonObject{{"clampMode","Clamped"},{"bodyId",9}}}}}};
        probe.root["motionData"]=data;
        test(!MotionOcc::expressionDependents(probe,"markers",5).isEmpty() &&
             MotionOcc::expressionDependents(probe,"bodies",9).size()==2 &&
             MotionOcc::expressionDependents(probe,"bodies",5).isEmpty() &&
             MotionOcc::expressionDependents(probe,"bodies",8).isEmpty(),
             id+" 删除保护区分标记点、间接连接、自由点及同号无关对象",{});
        MotionOcc::clearUnusedCableBindings(probe,8);
        const auto f=probe.entity("flexibleCables",1);
        const auto way=f["waypoints"].toArray();
        test(f["bodyIId"]==-1 && way.first().toObject()["bodyId"]==-1 && way.at(1).toObject()["bodyId"]==9 &&
            probe.entity("tensionCables",0)["markerIId"]==5 && probe.entity("tensionCables",0)["bodyIId"]==-1,
            id+" 清除未启用的旧连接编号不改变有效连接",{});
    } else {
        const auto dependencies=[&](int body){return MotionOcc::expressionDependents(input.document,"bodies",body).join(" ");};
        const bool clamp=id=="25";
        const auto a=dependencies(clamp?1:0), b=dependencies(clamp?2:1);
        test(a.contains(clamp?"路径点 1":"滑轮 1") && b.contains(clamp?"接触体":"首端") &&
             (clamp || a.contains("滑轮 2")),id+" 删除前明确引用所在的连接位置",a+" "+b);
    }
    test(original==input.document.entity(group,0) && !object("name"),id+" 打开属性不写入模型，没有额外名称框",notes);
    if (group=="flexibleCables" && original.value("sectionMode")=="Rectangular") {
        const bool changed=number("minimumBendRadius","0.1m");
        auto* legend=qobject_cast<QLabel*>(object("installedRadius"));
        const bool red=view && view->GetSymbolController()->isExistSymbol("mxMotionBendViolation");
        snapshot("limit");
        test(changed && changedOnly("minimumBendRadius",100.) && red && legend && legend->text().contains("超限"),
             id+" 米转换毫米，安装状态最小半径越限标记",
             QString("限值 %1 mm，标记 %2，%3 %4").arg(current()["minimumBendRadius"].toDouble()).arg(red)
                .arg(legend?legend->text():QString(),notes));
        const bool alarmShown=treeLimit(true);
        test(alarmShown,id+" 模型树安装超限图标与悬停读数",notes);
        const bool invalid=number("minimumBendRadius","5N");
        test(invalid && changedOnly("minimumBendRadius",100.),id+" 力量纲不能写入弯曲半径",notes);
        const bool reset=number("minimumBendRadius","76mm");
        test(reset && original==current() && view && !view->GetSymbolController()->isExistSymbol("mxMotionBendViolation"),
             id+" 恢复限值时移除标记，原记录不变",notes);
        const bool alarmCleared=treeLimit(false);
        test(alarmCleared,id+" 恢复半径下限后模型树清除警告",notes);
        bool section=fold("material");
        auto* direction=dynamic_cast<MechMainWindow::mDirectionSelectorWidget*>(object("sectionYDirection"));
        section=section && reveal(direction);
        snapshot("section");
        auto* type=qobject_cast<QComboBox*>(object("formulation"));
        const bool model=type && !(type->model()->flags(type->model()->index(type->findData("ANCFCable"),0))&Qt::ItemIsEnabled);
        test(section && model && current()==original,id+" 矩形截面使用方向拾取并防止误选索单元",notes);
        const bool picked=directionCheck(direction,false);
        test(picked,id+" 截面 Y 切方式与半选不写入，两点完整后反向还原",notes);
        const bool automatic=choose("orientation","Auto");
        auto* hint=qobject_cast<QLabel*>(object("cableIssue"));
        test(automatic && hint && hint->isVisible() && hint->text().contains("指定首端 Y 轴"),
             id+" 自动截面方向提醒",notes);
        const bool restored=direction && automatic && !current().contains("sectionYDirection") && !direction->isVisible() &&
                            choose("orientation","User") && direction->isVisible() && current()==original;
        test(restored,id+" 自动方向与指定宽度方向切换",notes);
        const bool width=number("widthY","1.8cm");
        test(width && changedOnly("widthY",18.),id+" 改排线宽度不改路径和端部连接",notes);
        // 排线例改变宽度之后再测，避免影响上面以原始记录为基准的断言。
        const auto beam=current();
        const double ea=beam.value("widthY").toDouble()*beam.value("thicknessZ").toDouble()*
                        beam.value("youngModulus").toDouble();
        const auto matches=[&](const QString& mode,double force,double scale) {
            auto row=current();
            const double t=row.value("preloadForce").toDouble(-1.);
            const double s=row.value("restLengthScale").toDouble(-1.);
            if (row.value("stretchMode")!=mode || std::abs(force-t)>1.e-8 || std::abs(s-scale)>1.e-12) return false;
            row.remove("stretchMode");row["preloadForce"]=0.;row["restLengthScale"]=1.;
            return row==beam;
        };
        auto* definition=qobject_cast<QComboBox*>(object("stretchMode"));
        const bool round=width && ea>0. && definition && fold("reference") &&
            number("preloadForce","100") && matches("Force",100.,1.) &&
            choose("stretchMode","Scale") && matches("Scale",0.,ea/(ea+100.)) &&
            choose("stretchMode","Force") && matches("Force",100.,1.);
        test(round,id+" 共旋梁 100 N 与等效原长比往返",notes);
        const bool zero=round && number("preloadForce","0") && choose("stretchMode","Scale") &&
            matches("Scale",0.,1.);
        const bool slack=zero && number("restLengthScale","1.1") && matches("Scale",0.,1.1)
            && definition->findData("Force")>=0;
        if (slack) {
            definition->setCurrentIndex(definition->findData("Force"));ui.wait(100);QToolTip::hideText();
        }
        const bool rejected=slack && definition->currentData().toString()=="Scale" && matches("Scale",0.,1.1)
            && number("restLengthScale","0.05") && matches("Scale",0.,1.1);
        QToolTip::hideText();
        const bool recovered=rejected && number("restLengthScale","1") && matches("Scale",0.,1.);
        test(recovered,id+" 零预张力、松弛不能换成非负预张力、0.05 下限拒绝与恢复",notes);
    } else if (group=="flexibleCables") {
        const auto path=original["waypoints"].toArray();
        auto* table=qobject_cast<QTableWidget*>(object("waypoints_table"));
        auto* picker=dynamic_cast<MechMainWindow::mPointPickerWidget*>(object("station_point"));
        const bool ready=table && table->rowCount()==1 && table->item(0,2) && table->item(0,2)->text()=="中间卡箍"
                         && picker && reveal(picker) && picker->coordinate()==QVector3D(40,0,40);
        snapshot("clamp");
        test(highlighted(QVector3D(40,0,40),0.),id+" 选中夹持点在视口标出实际位置",notes);
        const bool closeRoute=fold("route",false) && view && !view->GetSymbolController()->isExistSymbol("mxCableSelectedStation");
        const bool openRoute=fold("route",true) && highlighted(QVector3D(40,0,40),0.);
        test(closeRoute && openRoute && current()==original,id+" 折叠路径时隐藏拾取标记，展开恢复",notes);
        test(ready,id+" 夹具所在运动体和通用点拾取",table && table->item(0,2)?table->item(0,2)->text():notes);
        bool added=tap("waypoints_add");
        auto two=current()["waypoints"].toArray();
        test(added && two.size()==2 && two.first()==path.first() &&
             two.last().toObject()["point"].toObject()["x"].toDouble()==100. &&
             two.last().toObject()["clampMode"]=="Free" && object("station_bodyId") && !object("station_bodyId")->isVisible(),
             id+" 在夹具和末端之间插入无约束点",notes);
        bool moved=tap("waypoints_up");
        auto switched=current()["waypoints"].toArray();
        bool ordered=moved && switched.size()==2 && !path.isEmpty() && !two.isEmpty() && switched.last()==path.first() && switched.first()==two.last();
        test(ordered && tap("waypoints_remove") && current()==original,id+" 路径重排和移除后保留原挂载体",notes);
        const bool show=fold("contact");
        auto* list=qobject_cast<QListWidget*>(object("contactBodyIds"));
        auto* speed=qobject_cast<QLineEdit*>(object("contactTransitionSpeed"));
        bool picked=false;
        if (list) for (int i=1;i<list->count();++i)
            picked|=list->item(i)->data(Qt::UserRole).toInt()==2 && list->item(i)->checkState()==Qt::Checked;
        const bool edit=show && picked && reveal(speed) && number("contactTransitionSpeed","2mm/s");
        snapshot("contact");
        test(edit && changedOnly("contactTransitionSpeed",2.),id+" 接触对象、过渡速度与夹持路径独立",notes);
        test(rerun([](const auto& r) {
            for (const auto& c:r.channels) if (c.variable=="CableContactNormal")
                return c.values.size()==501 && std::abs(*std::max_element(c.values.begin(),c.values.end())-1.4)<.04;
            return false;
        }),id+" 改过渡速度后复算压入与卸载",notes);
        const bool switchedToBeam=fold("material") && choose("sectionMode","Rectangular");
        const auto axis=current().value("sectionYDirection").toObject();
        auto* direction=dynamic_cast<MechMainWindow::mDirectionSelectorWidget*>(object("sectionYDirection"));
        const bool locked=switchedToBeam && direction && reveal(direction) &&
            current().value("formulation")=="CorotationalBeam" && std::abs(axis["y"].toDouble())>.99999 &&
            current()["waypoints"]==path;
        test(locked,id+" 首次选用矩形截面即记录首端 Y 轴，保留中夹",notes);
        if (locked) snapshot("direction");
        const bool kept=choose("sectionMode","Circular") && fold("mesh") && choose("formulation","ANCFCable") &&
            choose("sectionMode","DirectRigidity") && choose("formulation","CorotationalBeam") &&
            current().value("sectionYDirection")==axis && current()["waypoints"]==path;
        test(kept,id+" 切换截面与单元类型保留已保存的方向",notes);
    } else if (group=="pulleyCables") {
        auto* table=qobject_cast<QTableWidget*>(object("pulleys_table"));
        auto* picker=dynamic_cast<MechMainWindow::mPointPickerWidget*>(object("station_center"));
        auto* axis=dynamic_cast<MechMainWindow::mDirectionSelectorWidget*>(object("station_axis"));
        const bool ready=table && table->rowCount()==2 && picker && axis && reveal(axis);
        snapshot("wheel");
        test(ready && picker->coordinate()==QVector3D(0,0,0) && axis->getDirection().value<QVector3D>()==QVector3D(0,-1,0),
             id+" 轮心与轮轴分别使用点、方向拾取",notes);
        const bool picked=directionCheck(axis,true);
        test(picked,id+" 首轮轮轴切方式与半选不写入，两点完整后反向还原",notes);
        auto selectWheel=[&](int i) {
            if (!table || !reveal(table)) return false;
            const auto idx=table->model()->index(i,0);
            const auto hit=ui.tap(table->viewport(),table->visualRect(idx).center());
            ui.wait(100);
            const auto center=QVector3D(120*i,0,0);
            return hit && table->currentRow()==i && picker && picker->coordinate()==center &&
                   highlighted(center,24.) && current()==original;
        };
        const bool wheel1=highlighted({},24.);
        const bool wheel2=selectWheel(1);
        snapshot("wheel2");
        const bool back=selectWheel(0);
        test(wheel1 && wheel2 && back,id+" 选择滑轮行时同步轮心和节圆，选择不修改模型",
             QString("首轮 %1，次轮 %2，返回 %3 ").arg(wheel1).arg(wheel2).arg(back)+notes);
        const bool toggle=choose("station_keepWrap",true);
        auto altered=current()["pulleys"].toArray();
        auto initial=original["pulleys"].toArray();
        test(toggle && altered.size()==2 && altered.first().toObject()["keepWrap"].toBool() &&
             altered.last()==initial.last() && choose("station_keepWrap",false) && current()==original,
             id+" 允许脱离和保持包绕逐轮保存",notes);
        const bool down=tap("pulleys_down");
        auto switched=current()["pulleys"].toArray();
        const bool sequence=down && switched.size()==2 && switched[0]==initial[1] && switched[1]==initial[0];
        test(sequence && tap("pulleys_up") && current()==original,id+" 绕绳顺序变更后轮参数完整",notes);
        const bool equal=choose("tensionMode","EqualTension");
        auto* mu=object("station_frictionCoeff");
        bool constant=equal && mu && !mu->isVisible() && rerun([](const auto& r) {
            int spans=0;
            for (const auto& c:r.channels) if (c.sourceType=="pulleyCables" && c.variable.startsWith("SpanTension_")) {
                ++spans;
                if (c.values.size()!=241) return false;
                for (double x:c.values) if (std::abs(x-40.)>1.e-6) return false;
            }
            return spans==3;
        });
        test(constant,id+" 等张力复算，三跨全时程为 40 N",notes);
        const bool sizes=fold("sizes") && number("stressArea","0");
        snapshot("area");
        const bool noStress=sizes && rerun([](const auto& r) {
            for (const auto& c:r.channels) if (c.sourceType=="pulleyCables" && c.variable=="MaxNominalStress") return false;
            for (const auto& f:r.flexBodies) if (f.bodyId==-20000) return f.modalCoordinates.empty();
            return false;
        });
        test(noStress,id+" 未定义承载面积不输出应力",notes);
        const double ideal=320.+24.*std::acos(-1.);
        const bool switchOn=fold("tension") && choose("preloadMode","FreeLength") &&
            std::abs(current()["freeLength"].toDouble()-ideal+2.)<1.e-8;
        const bool fromLength=switchOn && number("freeLength","394mm") && choose("preloadMode","PreloadForce") &&
            std::abs(current()["preloadForce"].toDouble()-(ideal-394.)*20.)<1.e-7;
        const bool fromForce=fromLength && number("preloadForce","40N") && choose("preloadMode","FreeLength") &&
            std::abs(current()["freeLength"].toDouble()-ideal+2.)<1.e-8 && choose("preloadMode","PreloadForce");
        test(fromForce,id+" 多次切换自由长度和初张力均保留当前安装状态",
             QString("原长 %1 mm，初张力 %2 N ").arg(current()["freeLength"].toDouble()).arg(current()["preloadForce"].toDouble())+notes);
        auto* curve=qobject_cast<QTableWidget*>(object("winchPayout"));
        auto* enable=object("winchPayoutEnabled");
        const auto setOn=[&](bool state) {
            if (!enable || !reveal(enable) || !ui.tap(enable,QPoint(8,enable->height()/2))) return false;
            ui.wait(115);
            return current()["winchPayoutEnabled"].toBool(!state)==state && curve && curve->isVisible()==state;
        };
        const bool open=fold("winch") && setOn(true) && curve && curve->rowCount()==2 &&
            !(curve->item(0,0)->flags()&Qt::ItemIsEditable);
        const auto cell=[&](int i,int col,const QString& value) {
            if (!curve || !reveal(curve) || i>=curve->rowCount()) return false;
            auto* item=curve->item(i,col);
            curve->scrollToItem(item);
            if (!ui.tap(curve->viewport(),curve->visualItemRect(item).center())) return false;
            ui.key(curve,Qt::Key_F2);ui.wait(45);
            for (auto* edit:curve->findChildren<QLineEdit*>()) if (edit->isVisible()) {
                if (!ui.replaceText(edit,value)) return false;
                ui.key(edit,Qt::Key_Return);ui.wait(75);
                return true;
            }
            notes+=" 单元格未进入编辑。";return false;
        };
        const bool inputOK=open && cell(1,0,"120ms") && cell(1,1,"-0.001m");
        const QJsonArray expected{QJsonArray{0.,0.},QJsonArray{.12,-1.}};
        test(inputOK && current()["winchPayout"].toArray()==expected,id+" 收放表输入毫秒与米，自动换算为秒和毫米",
            QString::fromUtf8(QJsonDocument(current()["winchPayout"].toArray()).toJson(QJsonDocument::Compact))+notes);
        const bool exact=inputOK && cell(1,0,"0") && cell(1,1,"9N") && current()["winchPayout"].toArray()==expected;
        QToolTip::hideText();
        test(exact,id+" 收放表拒绝重复时刻和错误量纲，保留原值",notes);
        const bool appended=exact && tap("winchInsert") && curve->rowCount()==3 && cell(2,1,"0") &&
            choose("winchInterpolation","CubicSpline");
        const auto law=current()["winchPayout"].toArray();
        const bool retained=appended && setOn(false) && current()["winchPayout"].toArray()==law &&
            rerun([](const auto& r) {
                for (const auto& c:r.channels) if (c.variable=="CablePayout" || c.variable=="WinchPower") return false;
                return true;
            }) && setOn(true) && current()["winchPayout"].toArray()==law;
        ui.wait(80);
        const auto* range=object("winchRange");
        if (curve && range) notes+=QString("表格 %1/%2，范围 %3/%4。")
            .arg(curve->visibleRegion().boundingRect().height()).arg(curve->height())
            .arg(range->visibleRegion().boundingRect().height()).arg(range->height());
        test(retained && curve && range && curve->visibleRegion().boundingRect().height()>=curve->height()-2 &&
             range->visibleRegion().boundingRect().height()>=range->height()-2,
             id+" 展开收放区后完整显示表格与插值范围",notes);
        snapshot("winch");
        test(retained && current()["winchInterpolation"]=="CubicSpline",id+" 关闭收放恢复定长，重新启用后保留原表",notes);
        const bool powered=retained && rerun([](const auto& r) {
            bool pull=false,power=false;
            for (const auto& c:r.channels) if (c.sourceType=="pulleyCables" && c.values.size()==241) {
                if (c.variable=="MaxTension") pull=std::abs(c.values[120]-60.)<1.e-5;
                if (c.variable=="WinchPower") power=c.values[60]>0. && c.values[180]<0.;
            }
            return pull && power;
        });
        test(powered,id+" 收紧 1 mm 后 0.12 s 三跨张力恢复计算值，功率换向",notes);

    }
    const auto adjusted=current();
    const auto document=measurementDocument();
    auto* hub=MotionPanelHub::instance();
    hub->uneditAll(true);ui.wait(110);
    hub->openEditExtendedEntity(group,0);ui.wait(150);
    test(adjusted==current() && adjusted!=original,id+" 关闭再打开保留本次修改",notes);
    if (group=="flexibleCables" && original.value("sectionMode")=="Rectangular") {
        auto* summaryAgain=ui.visible("native_section_summary");
        auto* body=summaryAgain?summaryAgain->parentWidget():nullptr;
        auto* mode=body?body->findChild<QComboBox*>("native_stretchMode"):nullptr;
        test(mode && mode->currentData().toString()=="Scale" && current().value("restLengthScale")==1.,
             id+" 原长比 1 重开后保留按原长比编辑",notes);
    }
    QString issue;
    MotionOcc::NativeMotionDocument readback;
    const auto path=out.filePath(id+"-edited.motion.json");
    const bool saved=MotionOcc::writeNativeMotionDocument(path,document,issue,true) &&
        MotionOcc::readNativeMotionDocument(path,readback,issue) && readback.entity(group,0)==adjusted;
    test(saved,id+" 保存与重新读取保留端点、方向和挂载关系",issue);
}
} // namespace MxMotionExt::Trial
