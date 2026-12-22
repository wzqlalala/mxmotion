#pragma once
#pragma execution_character_set("utf-8")
#include "TrialCableEnvelope.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QScrollArea>
#include <QTableWidget>
#include <QSpinBox>
#include <QToolTip>
#include <QKeyEvent>

namespace MxMotionExt {
// 仅在隔离试用进程中运行。经真实属性行、文件选择器和文档历史验收。
template<class Root,class Wait,class Test,class Image,class Read,class Open,class Close,class History>
bool verifySectionPicker(Root currentPanel,const QDir& src,const QDir& out,QTimer& guard,
                         Wait wait,Test test,Image shot,Read read,Open open,Close close,History history) {
    const auto original=read(0);
    const auto other=read(1);
    const auto exercise=qEnvironmentVariable("MX_TRIAL_PROFILE");
    if (exercise.isEmpty() && (original["inspectionDiameter"].toDouble()!=7. || other["outerDiameter"].toDouble()!=6.5)) {
        test(false,"截面试件","请加载两根线的工装");return false;
    }
    QPointer<QWidget> picker;
    QPointer<QPushButton> take,save,apply,browse,cancel;
    QPointer<QComboBox> kind,items;
    QPointer<QCheckBox> beam;
    QPointer<QLabel> hint;
    QPointer<QTableWidget> grid;
    auto reveal=[&]{
        wait(100);
        if (!picker) return;
        for (QWidget* w=picker;w;w=w->parentWidget()) {
            if (auto* a=qobject_cast<QScrollArea*>(w)) {a->ensureWidgetVisible(picker,3,4);break;}
        }
        wait(100);
    };
    auto activate=[&] {
        close();wait(80);open();wait(260);
        picker=nullptr;
        QWidget* root=currentPanel();
        if (!root) {test(false,"截面与材料","未打开属性面板");return false;}
        const auto group=root->findChildren<QWidget*>("mxCableSectionPicker");
        for (auto* w:group) {
            for (auto* f=w->parentWidget();f;f=f->parentWidget()) {
                if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(f)) {
                    if (fold->isVisible()) {fold->setExpanded(true);picker=w;}break;
                }
            }
        }
        reveal();
        if (!picker || !picker->isVisible()) {
            shot("section-hidden");
            test(false,"截面与材料",QString("截面取用栏 %1 个，未展开。").arg(group.size()));return false;
        }
        auto button=[&](const QString& key){return picker->findChild<QPushButton*>("mxCableSection"+key);};
        take=button("Take");save=button("Save");apply=button("Apply");browse=button("Browse");cancel=button("Cancel");
        kind=picker->findChild<QComboBox*>("mxCableSectionSource");
        items=picker->findChild<QComboBox*>("mxCableSectionItem");
        beam=picker->findChild<QCheckBox*>("mxCableSectionBeam");
        hint=picker->findChild<QLabel*>("mxCableSectionMessage");
        grid=picker->findChild<QTableWidget*>("mxCableSectionPreview");
        const bool ok=take && save && apply && cancel && kind && items && beam && browse && hint && grid;
        if (!ok) test(false,"截面取用控件","缺少控件");
        return ok;
    };
    auto pane=[&](const QString& key) {
        reveal();
        if (!picker) return;
        shot(key);
        picker->grab().save(out.filePath(key+"-panel.png"));
        bool ok=true;
        QString detail=QString("宽 %1  高 %2").arg(picker->width()).arg(picker->height());
        for (auto* w:picker->findChildren<QWidget*>()) {
            if (!w->isVisibleTo(picker) || w->objectName().isEmpty() || !w->objectName().startsWith("mxCableSection")) continue;
            const QRect rect(w->mapTo(picker,QPoint()),w->size());
            const auto q=picker->rect().adjusted(-1,-1,1,1);
            if (q.contains(rect) && w->width()>=20 && w->height()>=w->fontMetrics().height()) continue;
            ok=false;detail+="  "+w->objectName();
        }
        if (grid && grid->isVisible()) {
            for (int r=0;r<grid->rowCount();++r) for (int c=1;c<=2;++c) {
                const auto* cell=grid->item(r,c);
                if (!cell) continue;
                const auto font=cell->font().resolve(grid->font());
                if (!cell->data(Qt::UserRole).isValid()) {
                    if (QFontMetrics(font).horizontalAdvance(cell->text())+6>grid->columnWidth(c)) {
                        ok=false;detail+=QString("  %1 需要 %2，列宽 %3").arg(cell->text())
                            .arg(QFontMetrics(font).horizontalAdvance(cell->text())+6).arg(grid->columnWidth(c));
                    }
                    continue;
                }
                bool number=false;
                const double shown=cell->text().toDouble(&number);
                const double exact=cell->data(Qt::UserRole).toDouble();
                if (!number || std::abs(shown-exact)>std::abs(exact)*.005 ||
                    grid->fontMetrics().horizontalAdvance(cell->text())+6>grid->columnWidth(c) ||
                    !cell->toolTip().contains('\n')) {
                    ok=false;detail+=QString("  %1/%2  显示 %3  实际 %4  宽 %5")
                        .arg(r).arg(c).arg(cell->text()).arg(exact,0,'g',10).arg(grid->columnWidth(c));
                }
            }
        }
        test(ok,key+" 取用栏边界",detail);
    };
    const auto sameExcept=[](QJsonObject a,QJsonObject b,const QStringList& keys) {
        for (const auto& k:keys) {a.remove(k);b.remove(k);}
        return a==b;
    };
    auto file=[&](const QString& path) {
        if (!picker || !kind || !take) return false;
        if (take->isVisible()) take->click();
        kind->setCurrentIndex(2);
        wait(40);
        if (!browse || !browse->isVisible()) return false;
        const bool found=saveCableDialog(path,guard,[&]{browse->click();},QFileDialog::AcceptOpen);
        wait(90);
        return found && picker && apply && hint;
    };
    auto loadBytes=[](const QString& path) {
        QFile in(path);return in.open(QFile::ReadOnly)?in.readAll():QByteArray();
    };
    auto writeBytes=[](const QString& path,const QByteArray& b) {
        QFile out(path);return out.open(QFile::WriteOnly) && out.write(b)==b.size();
    };
    if (!activate()) return false;
    if (!exercise.isEmpty()) {
        const bool press=exercise=="25";
        const auto profilePath=src.filePath(press?"press-jacket-46.mxsection.json":"slide-jacket-7.mxsection.json");
        const auto source=QJsonDocument::fromJson(loadBytes(profilePath)).object();
        const auto profile=source["section"].toObject();
        const auto check=[&](bool ok,const QString& label) {
            test(ok,exercise+" "+label,hint?hint->text():QString());return ok;
        };
        if (!check(original.value("sectionMode")=="Circular" && file(profilePath) && !profile.isEmpty()
                   && apply->isEnabled() && !beam->isVisible() && read(0)==original,"预览练习附件")) return false;
        pane("profile-preview");
        apply->click();wait(120);
        const auto changed=read(0);
        auto keys=profile.keys();keys<<"sectionYDirection";
        bool exact=changed.value("inspectionDiameter").toDouble()==(press?4.6:7.) &&
            sameExcept(changed,original,keys) && other==read(1);
        for (auto it=profile.begin();it!=profile.end();++it) exact=exact && changed.value(it.key())==it.value();
        if (!check(exact,"取用后逐字段核对")) return false;
        const auto emitPath=out.filePath("section.mxsection.json");
        if (!activate()) return false;
        const bool saved=saveCableDialog(emitPath,guard,[&]{save->click();});
        if (!check(saved && QJsonDocument::fromJson(loadBytes(emitPath)).object()==source && read(0)==changed,
                   "重新打开并另存截面")) return false;
        shot("profile-saved");
        close();wait(100);
        const bool undone=history(false);wait(110);
        if (!check(undone && read(0)==original && read(1)==other,"撤销取用")) return false;
        const bool redone=history(true);wait(110);
        return check(redone && read(0)==changed && read(1)==other,"重做取用");
    }
    const auto path=out.filePath("当前截面.mxsection.json");
    const bool saved=saveCableDialog(path,guard,[&]{save->click();});
    const auto bytes=loadBytes(path);
    const auto doc=QJsonDocument::fromJson(bytes).object();
    const auto profile=doc["section"].toObject();
    const bool isolated=saved && doc["format"]=="MxMotion.CableSection" && profile["inspectionDiameter"].toDouble()==7. &&
        doc["units"].toObject().value("inspectionDiameter")=="mm" && !profile.contains("name") && !profile.contains("localI") &&
        !profile.contains("sectionYDirection") && !profile.contains("preloadForce") && read(0)==original;
    test(isolated,"另存独立截面",QString::number(bytes.size())+" 字节");
    if (!isolated || !picker) return false;
    take->click();
    const int index=items->findData(1);
    items->setCurrentIndex(index);wait(80);
    test(index>0 && apply->isEnabled() && grid->rowCount()>=4 && !beam->isVisible() && read(0)==original,
         "工程线缆预览不改目标",hint->text());
    pane("copy-preview");
    cancel->click();wait(60);
    test(read(0)==original && take->isVisible() && !apply->isVisible(),"取消保留初始参数",hint->text());
    take->click();items->setCurrentIndex(items->findData(1));apply->click();wait(160);
    const auto copied=read(0);
    const QStringList circle={"sectionMode","outerDiameter","innerDiameter","youngModulus","poissonRatio","density"};
    bool equal=true;
    for (const auto& k:circle) if (copied[k]!=other[k]) equal=false;
    test(equal && read(1)==other && sameExcept(original,copied,circle),"仅复制有效圆截面",QString("外径 %1 mm，内径 %2 mm").arg(copied["outerDiameter"].toDouble()).arg(copied["innerDiameter"].toDouble()));
    if (!equal) return false;
    close();wait(90);
    const bool undo=history(false);wait(120);
    test(undo && read(0)==original && read(1)==other,"一步撤销截面","恢复直接刚度及原长比");
    const bool redo=history(true);wait(140);
    test(redo && read(0)==copied,"一步重做截面","恢复外径 6.5 mm");
    if (!activate()) return false;
    take->click();kind->setCurrentIndex(1);
    const int mat=items->findText("试验护套 P3",Qt::MatchContains);
    items->setCurrentIndex(mat);wait(100);
    test(mat>0 && apply->isEnabled() && read(0)==copied,"只读工程材料",items->currentText()+" "+hint->text());
    pane("material-preview");
    if (mat>0 && apply->isEnabled()) {
        apply->click();wait(160);
        const auto now=read(0);
        test(std::abs(now["density"].toDouble()-1280.)<1.e-9 && now["youngModulus"].toDouble()==910.25 &&
            now["poissonRatio"].toDouble()==.393 && sameExcept(now,copied,{"youngModulus","density","poissonRatio"}) &&
            read(1)==other,"材料换算 kg/mm³ 至 kg/m³",QString::number(now["density"].toDouble()));
    } else cancel->click();
    if (!activate()) return false;
    const auto beforeFile=read(0);
    const auto invalid=out.filePath("单位错误.mxsection.json");
    auto wrong=doc;auto units=doc["units"].toObject();units["massPerLength"]="kg/mm";wrong["units"]=units;
    bool bad=writeBytes(invalid,QJsonDocument(wrong).toJson()) && file(invalid);
    test(bad && hint->text().contains("kg/m") && !apply->isEnabled() && read(0)==beforeFile,
         "载入时检查量纲",hint?hint->text():QString());
    auto stale=out.filePath("变动截面.mxsection.json");
    bool changed=writeBytes(stale,bytes) && file(stale) && apply->isEnabled() && writeBytes(stale,bytes+" ");
    if (changed) {apply->click();wait(110);}
    test(changed && hint && hint->text().contains("变化") && read(0)==beforeFile,"预览来源变更时拒绝应用",hint?hint->text():QString());
    if (!file(path)) {test(false,"载入截面","文件选择失败");return false;}
    pane("file-preview");
    test(apply->isEnabled() && read(0)==beforeFile,"载入有效截面待确认",hint->text());
    apply->click();wait(160);
    const auto loaded=read(0);
    bool identical=true;
    for (auto it=profile.constBegin();it!=profile.constEnd();++it) if (loaded[it.key()]!=it.value()) identical=false;
    test(identical && sameExcept(loaded,beforeFile,profile.keys()) && read(1)==other,"应用独立文件保留安装定义","恢复 7 mm 检查外径");
    if (!activate() || !file(src.filePath("flat.mxsection.json"))) return false;
    test(beam->isVisible() && !beam->isChecked() && !apply->isEnabled() && read(0)==loaded,
         "矩形截面等待切换共旋梁",hint->text());
    pane("beam-preview");
    if (!beam->isVisible()) return false;
    beam->click();cancel->click();wait(80);
    test(read(0)==loaded && take->isVisible(),"取消切换单元","保留索单元与原截面");
    if (!file(src.filePath("flat.mxsection.json")) || !beam->isVisible()) return false;
    beam->click();apply->click();wait(160);
    const auto final=read(0);
    const auto orient=final.value("sectionYDirection").toObject();
    const bool flat=final["sectionMode"]=="Rectangular" && final["formulation"]=="CorotationalBeam" &&
        final["widthY"].toDouble()==16. && final["thicknessZ"].toDouble()==1.6 && !orient.isEmpty() &&
        sameExcept(final,loaded,{"sectionMode","formulation","widthY","thicknessZ","youngModulus","density","poissonRatio","sectionYDirection"});
    test(flat,"按目标路径确定 Y 轴",QJsonDocument(orient).toJson(QJsonDocument::Compact));
    shot("beam-applied");
    close();wait(100);
    const bool restore=history(false);wait(140);
    test(restore && read(0)==loaded && read(1)==other,"一并撤销单元、截面、方向","保留另一线缆");
    return flat;
}
// 从原工程的属性栏切换原长定义，含撤销、重开与移动夹具后的读回。
template<class Root,class Wait,class Test,class Image,class Read,class Open,class Close,class History>
bool verifyLengthEditor(Root currentPanel,const QString& prefix,const QDir& out,const QString& task,
                        Wait wait,Test test,Image shot,Read read,Open open,Close close,History history) {
    const auto original=read(0);
    const auto other=read(1);
    const bool press=task=="25";
    const bool legacy=task=="legacy";
    const double base=press?160.:153.402822990650;
    const auto path=out.filePath("reference-length.json");
    QPointer<QComboBox> mode;
    QPointer<QWidget> panel;
    auto show=[&](QWidget* w) {
        if (!w) return false;
        for (QWidget* f=w->parentWidget();f;f=f->parentWidget())
            if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(f)) {
                if (!fold->isExpanded()) {fold->setExpanded(true);wait(100);}
                break;
            }
        for (QWidget* f=w->parentWidget();f;f=f->parentWidget())
            if (auto* scroll=qobject_cast<QScrollArea*>(f)) {
                scroll->ensureWidgetVisible(w,4,18);break;
            }
        wait(100);
        return w->isVisible() && !w->visibleRegion().isEmpty();
    };
    auto field=[&](const QString& key)->QWidget* {
        if (!panel) return nullptr;
        return panel->findChild<QWidget*>(prefix+key);
    };
    auto start=[&] {
        close();wait(120);open();wait(250);
        QWidget* root=currentPanel();
        if (!root) return false;
        for (auto* w:root->findChildren<QWidget*>(prefix+"stretchMode")) {
            for (QWidget* f=w->parentWidget();f;f=f->parentWidget()) {
                if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(f)) {
                    if (!fold->isVisible()) break;
                    panel=f->parentWidget();mode=qobject_cast<QComboBox*>(w);
                    return mode && show(mode);
                }
            }
        }
        return false;
    };
    auto keyPress=[](QLineEdit* e,int code,const QString& text=QString()) {
        QKeyEvent down(QEvent::KeyPress,code,Qt::NoModifier,text);
        QKeyEvent up(QEvent::KeyRelease,code,Qt::NoModifier,text);
        QPointer<QLineEdit> held=e;
        QApplication::sendEvent(e,&down);
        if (held) QApplication::sendEvent(held.data(),&up);
    };
    auto input=[&](const QString& key,const QString& expression) {
        auto* e=qobject_cast<QLineEdit*>(field(key));
        if (!e || !show(e) || !e->isEnabled()) return false;
        e->setFocus(Qt::OtherFocusReason);e->selectAll();
        for (const auto ch:expression) keyPress(e,ch.toUpper().unicode(),QString(ch));
        const bool typed=e->text()==expression;
        keyPress(e,Qt::Key_Return);
        wait(100);QToolTip::hideText();
        return typed;
    };
    auto choose=[&](QComboBox* b,const QString& data) {
        if (!b || !show(b) || b->findData(data)<0) return false;
        b->setCurrentIndex(b->findData(data));
        wait(140);QToolTip::hideText();
        return true;
    };
    auto check=[&](const QString& label,bool ok) {
        test(ok,label,ok?QString():QString::fromUtf8(QJsonDocument(read(0)).toJson(QJsonDocument::Compact)));
        return ok;
    };
    if (!check("展开原长定义",start())) return false;
    if (task=="station") {
        const QString part=prefix=="native_"?"station_":"";
        const auto combo=[&](const QString& key){return qobject_cast<QComboBox*>(field(key));};
        const auto value=[&](){return read(0).value("waypoints").toArray().at(0).toObject();};
        auto* pos=combo(part+"materialMode");
        auto* form=combo("formulation");
        auto* inputMm=qobject_cast<QLineEdit*>(field(part+"materialStation"));
        const auto enabled=[&](QComboBox* b,const char* key) {
            if (!b || b->findData(key)<0) return false;
            const auto i=b->model()->index(b->findData(key),0);
            return bool(b->model()->flags(i)&Qt::ItemIsEnabled);
        };
        if (!check("索单元按比例分配",inputMm && pos && show(inputMm) && show(pos) &&
             !enabled(pos,"Fixed") && inputMm->isReadOnly() && pos->currentData()=="Auto" &&
             pos->toolTip().contains("共旋梁") && read(0)==original)) return false;
        if (!check("切换共旋梁",choose(form,"CorotationalBeam") && enabled(pos,"Fixed") &&
             read(0).value("formulation")=="CorotationalBeam")) return false;
        if (!check("改为指定位置保留安装时原长",choose(pos,"Fixed") &&
             !inputMm->isReadOnly() && value().value("materialStation")==40. &&
             read(0).value("referenceLength")==160. && mode->currentData()=="Length" &&
             !enabled(form,"ANCFCable") && !enabled(mode,"Force") && !enabled(mode,"Scale") &&
             !enabled(combo("routeMode"),"Arch"))) return false;
        if (!check("原长 15.8 cm",input("referenceLength","15.8[cm]") &&
             read(0).value("referenceLength")==158. && value().value("materialStation")==40.)) return false;
        const auto unchanged=read(0);
        if (!check("材料位置拒绝力单位",input(part+"materialStation","38[N]") && read(0)==unchanged)) return false;
        if (!check("材料位置不能超过原长",input(part+"materialStation","159") && read(0)==unchanged)) return false;
        if (!check("阻止局部原长小于安装弦长的 5%",input(part+"materialStation","2") && read(0)==unchanged)) return false;
        if (!check("夹持位置 0.03925 m",input(part+"materialStation","0.03925[m]") &&
             std::abs(value().value("materialStation").toDouble()-39.25)<1.e-11)) return false;
        const auto locked=read(0);
        const auto capture=[&](const QString& key){
            show(inputMm);wait(120);
            shot(key);
            for (auto* w=inputMm->parentWidget();w;w=w->parentWidget()) if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(w)) {
                fold->grab().save(out.filePath(key+"-panel.png"));break;
            }
        };
        capture("station-fixed");
        if (!check("总原长不能越过中夹",input("referenceLength","38[mm]") && read(0)==locked)) return false;
        close();wait(130);
        if (!check("撤销中夹定位一次",history(false) && read(0)==unchanged)) return false;
        wait(130);
        if (!check("重做中夹定位一次",history(true) && read(0)==locked)) return false;
        if (!check("重开指定材料点",start() && read(0)==locked)) return false;
        pos=combo(part+"materialMode");
        inputMm=qobject_cast<QLineEdit*>(field(part+"materialStation"));
        auto* elements=qobject_cast<QSpinBox*>(field("elementCount"));
        if (!check("重开材料位置控件",pos && pos->currentData()=="Fixed" && inputMm &&
             !inputMm->isReadOnly() && elements && show(elements))) return false;
        elements->setValue(20);wait(120);
        if (!check("重新划分保持 39.25 mm",read(0).value("elementCount")==20 &&
            std::abs(value().value("materialStation").toDouble()-39.25)<1.e-11)) return false;
        if (!check("改夹持方向约束保留材料点",choose(combo(part+"clampMode"),"Pinned") &&
            value().value("clampMode")=="Pinned" && std::abs(value().value("materialStation").toDouble()-39.25)<1.e-11)) return false;
        if (!check("切回按比例保留总原长",choose(pos,"Auto") && inputMm->isReadOnly() &&
            !value().contains("materialStation") && read(0).value("referenceLength")==158. &&
            enabled(mode,"Scale") && enabled(combo("formulation"),"ANCFCable"))) return false;
        capture("station-auto");
        if (!check("读取按比例分配的新位置",choose(pos,"Fixed") &&
            std::abs(value().value("materialStation").toDouble()-39.5)<1.e-9)) return false;
        const bool free=choose(combo(part+"clampMode"),"Free") &&
            !pos->isVisible() && !inputMm->isVisible() && !value().contains("materialStation");
        return check("取消中夹同时解除材料点",free);
    }
    if (legacy) {
        auto* fix=qobject_cast<QPushButton*>(field("fixContactRadius"));
        if (!check("旧工程保护隐含节点接触半径",!original.contains("contactRadius") && fix &&
                   input("visualDiameter","8") && read(0)==original)) return false;
        if (!check("接触栏提供固定当前半径",show(fix))) return false;
        shot("legacy-radius");
        fix->click();wait(100);
        if (!check("明确接触半径为 2 mm",read(0).value("contactRadius").toDouble()==2.)) return false;
        if (!check("显示径变化保留 2 mm 接触",input("visualDiameter","8") &&
                   read(0).value("contactRadius").toDouble()==2. && read(0).value("visualDiameter").toDouble()==8.))
            return false;
        close();wait(100);
        const bool undo=history(false);wait(130);
        const bool first=read(0).value("contactRadius").toDouble()==2. &&
                         read(0).value("visualDiameter")==original.value("visualDiameter");
        const bool undo2=history(false);wait(130);
        return check("独立撤销外观和半径",undo && first && undo2 && read(0)==original);
    }
    const auto active=[&](const QString& key){auto* f=field(key);return f && f->isVisible();};
    const auto saved=[&](double value) {
        return read(0).value("stretchMode")=="Length" &&
               std::abs(read(0).value("referenceLength").toDouble()-value)<1.e-9;
    };
    if (!check("切为按原长并按真实基准换算",choose(mode,"Length") && saved(base) &&
               active("referenceLength") && active("lengthBase") && active("equivalentRatio") &&
               !active("restLengthScale") && !active("preloadForce"))) return false;
    const auto untouched=read(0);
    if (!check("仅完成编辑不重写精确值",QMetaObject::invokeMethod(field("referenceLength"),"editingFinished",Qt::DirectConnection)
               && read(0)==untouched)) return false;
    shot("absolute-length");
    if (!check("拒绝过短原长",input("referenceLength","1") && read(0)==untouched)) return false;
    if (!check("原长拒绝力单位",input("referenceLength","16[N]") && read(0)==untouched)) return false;
    const auto chosen=press?158.4:153.;
    if (!check("原长带单位换算",input("referenceLength",press?"15.84[cm]":"0.153[m]") && saved(chosen))) return false;
    const auto fixed=read(0);
    close();wait(100);
    const bool undo=history(false);wait(150);
    if (!check("一次撤销原长数值",undo && read(0)==untouched)) return false;
    const bool redo=history(true);wait(160);
    if (!check("重做后重开面板",redo && read(0)==fixed && start() && mode->currentData()=="Length" &&
               active("referenceLength") && saved(chosen))) return false;
    if (!press) {
        if (!check("改拱高保持总原长",input("archHeight","25") && saved(chosen) &&
                   read(0).value("archHeight").toDouble()==25. && read(1)==other)) return false;
        auto* natural=qobject_cast<QComboBox*>(field("stressFreeState"));
        if (!check("换参考形状保持总原长",choose(natural,"Straight") && saved(chosen) &&
                   read(0).value("stressFreeState")=="Straight")) return false;
        if (!check("恢复安装时原长不跟随",choose(natural,"Assembled") && input("archHeight","24") &&
                   read(0)==fixed)) return false;
    }
    if (!check("换成等效倍率",choose(mode,"Scale") && !read(0).contains("referenceLength") &&
               std::abs(read(0).value("restLengthScale").toDouble()-chosen/base)<1.e-10)) return false;
    if (!check("倍率经预张力换回原长",choose(mode,"Force") && read(0).value("preloadForce").toDouble()>0. &&
               choose(mode,"Length") && saved(chosen))) return false;
    if (!check("原长大于换算基准时保留毫米输入",input("referenceLength","165") && choose(mode,"Force") &&
               mode->currentData()=="Length" && saved(165.))) return false;
    if (!check("恢复指定原长，另一根线不变",input("referenceLength",press?"158.4":"153") &&
               saved(chosen) && read(1)==other)) return false;
    show(field("equivalentRatio"));shot("absolute-edited");
    if (auto* f=field("referenceLength")) {
        for (QWidget* w=f;w;w=w->parentWidget())
            if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(w)) {
                fold->grab().save(out.filePath("absolute-panel.png"));break;
            }
    }
    const auto bytes=QJsonDocument(read(0)).toJson();
    QFile file(path);
    return check("记录已生效的原长定义",file.open(QIODevice::WriteOnly|QIODevice::Truncate) &&
                 file.write(bytes)==bytes.size());
}
} // namespace MxMotionExt
