#pragma once
#pragma execution_character_set("utf-8")

#include "MotionCableControls.h"
#include "NativeCableGuideFile.h"
#include "mFoldSection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolTip>
#include <functional>
#include <utility>

namespace MxMotionExt {
namespace CableHarness {

namespace H=MotionOcc::Harness;
using Fold=MechMainWindow::FoldSection;
using Edit=std::function<void(const QJsonObject&)>;

struct Services {
    std::function<Fold*(const QString&,const QString&)> fold;
    std::function<QJsonObject()> row,project;
    std::function<bool()> current;
    Edit apply;
    std::function<QLineEdit*(QWidget*,const QString&)> number;
    std::function<void(QLineEdit*,double)> setNumber;
    std::function<bool(QLineEdit*,double&)> readNumber;
    // 方向和支承交由宿主现有拾取控件处理。尚未应用的值不写进工程。
    std::function<QWidget*(Fold*)> makeAxis,makeBody;
    std::function<void(const QJsonObject&)> setAxis;
    std::function<QJsonObject()> axis;
    std::function<void(int)> setBody;
    std::function<int()> body;
    std::function<void(const motion::MotionVector<>*)> highlight;
};

class Panel final:public QObject {
    Services api;
    Fold *branch=nullptr,*guide=nullptr,*contact=nullptr;
    QComboBox *mainLine=nullptr,*mainNode=nullptr,*end=nullptr,*connection=nullptr;
    QComboBox *guideList=nullptr,*guideNode=nullptr,*mode=nullptr;
    QComboBox *pairList=nullptr,*other=nullptr;
    QWidget* axis=nullptr;
    QCheckBox* enabled=nullptr;
    QLineEdit *stiffness=nullptr,*damping=nullptr,*depth=nullptr,*friction=nullptr,*speed=nullptr;
    QPushButton *link=nullptr,*unlink=nullptr,*putGuide=nullptr,*dropGuide=nullptr,*putPair=nullptr,*dropPair=nullptr;
    QLabel *branchNote=nullptr,*guideNote=nullptr,*contactNote=nullptr,*radius=nullptr;
    QJsonObject previous;
    QJsonArray catalog;
    bool initializing=true;
    Fold* activeMark=nullptr;

    static QComboBox* combo(Fold* f,const QString& name,const QString& title,const QString& hint) {
        auto* c=new QComboBox(f);
        c->setObjectName("mxCable"+name);
        makeComboCompactShrinkable(c);
        c->setToolTip(hint);
        c->setProperty("cableHint",hint);
        connect(c,qOverload<int>(&QComboBox::currentIndexChanged),c,[c]{describe(c);});
        c->setMaxVisibleItems(12);
        f->addRow(title,c);
        return c;
    }
    static void item(QComboBox* c,const QString& txt,const QVariant& key,const QString& detail={}) {
        c->addItem(txt,key);
        c->setItemData(c->count()-1,detail.isEmpty()?txt:detail,Qt::ToolTipRole);
    }
    static void describe(QComboBox* box) {
        const auto hint=box->property("cableHint").toString();
        const auto detail=box->currentData(Qt::ToolTipRole).toString();
        box->setToolTip(detail.isEmpty() || detail==box->currentText()?hint:detail+"\n"+hint);
    }
    static void select(QComboBox* box,const QVariant& v) {
        const QSignalBlocker guard(box);
        box->setCurrentIndex(box->findData(v));
        describe(box);
    }
    static int numberOf(QComboBox* c) {return c->currentIndex()<0?-1:c->currentData().toInt();}
    static QLabel* note(Fold* f,const QString& name) {
        auto* label=new QLabel(f);
        label->setObjectName("mxCable"+name);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        f->addRow(label);f->setRowVisible(label,false);
        return label;
    }
    static void info(Fold* f,QLabel* label,const QString& text) {
        if (label->text()==text) return;
        label->setText(text);f->setRowVisible(label,!text.isEmpty());
        f->refreshLayout();
    }
    void problem(QLabel* label,const QString& text) {
        info(label==guideNote?guide:label==branchNote?branch:contact,label,text);
    }
    static QPushButton* button(Fold* f,const QString& name,const QString& label,const QString& tip,bool primary=false) {
        auto* b=new QPushButton(label,f);
        b->setObjectName("mxCable"+name);b->setToolTip(tip);
        styleCableRowAction(b,2,primary);
        return b;
    }
    static void buttons(Fold* f,QPushButton* a,QPushButton* b) {
        auto* row=new QWidget(f);
        auto* h=new QHBoxLayout(row);
        h->setContentsMargins(0,0,0,0);h->setSpacing(MxFunctions::UiMetrics::rowGap());
        h->addWidget(a,1,Qt::AlignTop);h->addWidget(b,1,Qt::AlignTop);
        row->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        row->setMinimumHeight(std::max(a->minimumHeight(),b->minimumHeight()));
        f->addRow(row);
    }
    QLineEdit* quantity(const QString& key,const QString& title,const QString& unit,const QString& hint) {
        auto* w=api.number(contact,unit);w->setObjectName("mxCable"+key);
        w->setToolTip(hint);w->setMinimumWidth(0);
        w->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        contact->addRow(title,w);
        return w;
    }
    QJsonObject line(int id) const {
        const auto self=api.row();
        if (id>=0 && self.value("id").toInt(-1)==id) return self;
        for (const auto& v:catalog) if (id>=0 && v.toObject().value("id").toInt(-1)==id) return v.toObject();
        return {};
    }
    void fillLines(QComboBox* boxes,bool self,int selected) {
        const QSignalBlocker guard(boxes);
        boxes->clear();
        const auto row=api.row();
        const int id=row.value("id").toInt(-1);
        if (!self) item(boxes,"请选择主线",-1);
        QHash<QString,int> names;
        for (const auto& value:catalog) {
            const auto c=value.toObject();
            if (H::active(c) && c.value("id").toInt(-1)>=0 && c.value("id").toInt(-1)!=id) ++names[H::title(c)];
        }
        for (const auto& value:catalog) {
            const auto candidate=value.toObject();
            const auto key=candidate.value("id").toInt(-1);
            if (key==id || key<0 || !H::active(candidate)) continue;
            const auto name=H::title(candidate);
            item(boxes,names.value(name)>1?QString("%1 (#%2)").arg(name).arg(key):name,key,
                 QString("%1\n编号 %2").arg(name).arg(key));
        }
        if (self) item(boxes,"自身非相邻段",id);
        if (selected>=0 && boxes->findData(selected)<0)
            item(boxes,QString("缺失或停用 #%1").arg(selected),selected);
        boxes->setCurrentIndex(selected<0 && self?0:boxes->findData(selected));
        describe(boxes);
    }
    static QString location(const motion::MotionVector<>& p,int digits) {
        return QString("(%1, %2, %3) mm").arg(p.x(),0,'g',digits).arg(p.y(),0,'g',digits).arg(p.z(),0,'g',digits);
    }
    // 选择的是离散后的材料点。过滤夹持节点，主线在同一自由节点可接多条支线。
    void fillNodes(QComboBox* c,const QJsonObject& def,int old,bool trunk,int editing=-1) {
        const QSignalBlocker guard(c);
        c->clear();
        if (trunk && def.isEmpty()) {
            item(c,"请先选择主线",-1);
            select(c,-1);
            c->setEnabled(false);
            return;
        }
        c->setEnabled(true);
        const auto install=H::installation(def);
        QSet<int> skip;
        const auto guides=def.value("harnessGuides").toArray();
        for (int i=0;i<guides.size();++i) if (i!=editing)
            skip.insert(guides.at(i).toObject().value("node").toInt(-1));
        if (!trunk) {
            const auto br=def.value("harnessBranch").toObject();
            if (!br.isEmpty()) skip.insert(br.value("end")=="I"?0:H::elements(def));
            for (const auto& v:catalog) {
                const auto child=v.toObject().value("harnessBranch").toObject();
                if (child.value("mainId").toInt(-2)==def.value("id").toInt(-1))
                    skip.insert(child.value("mainNode").toInt(-1));
            }
        }
        motion::MotionVector<> anchor;
        const bool nearest=trunk && H::vector(api.row().value("local"+end->currentData().toString()),anchor);
        double best=std::numeric_limits<double>::infinity();
        int closest=-1;
        for (int i=0;i<int(install.nodes.size());++i) {
            if (skip.contains(i) || !install.free(i) || (trunk && (i==0 || i==int(install.nodes.size())-1))) continue;
            const auto& p=install.nodes[i];
            const auto prefix=QString("节点 %1").arg(i+1);
            item(c,prefix,i,prefix+"\n"+location(p,14));
            const double d=nearest?(p-anchor).Length():std::abs(i-.5*H::elements(def));
            if (d<best) {best=d;closest=i;}
        }
        if (old>=0 && c->findData(old)<0) item(c,QString("节点 %1 已不可用").arg(old+1),old);
        if (!c->count()) item(c,"无可用节点",-1);
        select(c,old<0?closest:old);
    }
    void resetMark(Fold* f) {
        if (activeMark!=f) return;
        activeMark=nullptr;
        if (api.highlight) api.highlight(nullptr);
    }
    void mark(Fold* f) {
        if (!api.highlight || initializing || !f->isExpanded() || !f->isVisible()) return;
        const bool main=f==branch;
        const auto source=main?line(numberOf(mainLine)):api.row();
        const int i=numberOf(main?mainNode:guideNode);
        const auto path=H::installation(source);
        if (!path.free(i)) {resetMark(f);return;}
        activeMark=f;
        api.highlight(&path.nodes[i]);
    }
    void watchMark(Fold* f,QComboBox* target) {
        connect(f,&Fold::foldExpandChanged,this,[this,f](bool open){if (open) mark(f); else resetMark(f);});
        connect(target,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,f](int){
            mark(f);
        });
    }
    bool save(QJsonObject next,QLabel* label,bool removing=false) {
        if (!api.current()) {
            problem(label,"工程已更新，请重新选择线缆。");return false;
        }
        const auto doc=api.project();
        const auto why=H::issue(doc.value("flexibleCables").toArray(),doc.value("bodies").toArray(),next);
        if (!why.isEmpty() && !removing) {problem(label,why);return false;}
        problem(label,{});
        QPointer<Panel> keep(this);
        api.apply(next);
        return keep && api.row()==next;
    }
    void setBranch(bool remove) {
        auto row=api.row();
        if (remove) {
            row.remove("harnessBranch");save(row,branchNote,true);return;
        }
        const auto id=numberOf(mainLine), node=numberOf(mainNode);
        const auto main=line(id);
        const auto path=H::installation(main);
        if (id<0 || main.isEmpty()) {problem(branchNote,"请先选择一条主线。");return;}
        if (node<=0 || node>=H::elements(main) || !path.free(node)) {
            problem(branchNote,"请在主线上选择未夹持的内部节点。");return;
        }
        const auto side=end->currentData().toString();
        row["endCondition"+side]="Free";
        row["local"+side]=H::point(path.nodes[node]);
        row["body"+side+"Id"]=-1;
        row["harnessBranch"]=QJsonObject{{"mainId",id},{"mainNode",node},{"mainElements",H::elements(main)},
            {"end",side},{"mode",connection->currentData().toString()}};
        const auto why=MotionOcc::cableRouteIssue(row);
        if (!why.isEmpty()) {problem(branchNote,why);return;}
        save(row,branchNote);
    }
    void newNode() {
        if (initializing) return;
        fillNodes(mainNode,line(numberOf(mainLine)),-1,true);
        link->setEnabled(numberOf(mainNode)>0 && numberOf(mainLine)>=0);
        problem(branchNote,numberOf(mainLine)>=0 && numberOf(mainNode)<0?"主线上没有可用的内部节点。":QString());
        mark(branch);
    }
    void buildBranch() {
        branch=api.fold("branch","线束分支");
        mainLine=combo(branch,"Branch","主线","选定主线后，自动选中离当前支线端最近的可用内部节点。");
        end=combo(branch,"BranchEnd","支线端","连接时将此端对齐主线，并释放原有端部安装。");
        item(end,"首端 I","I");item(end,"尾端 J","J");
        mainNode=combo(branch,"BranchNode","主线节点","按主线起点依次编号，括号内为安装位置。");
        connection=combo(branch,"BranchType","连接方式","铰接只传递力。固接还传递力矩，并保持初始相对转角。");
        item(connection,"铰接","Pivot");item(connection,"固接","Weld");
        link=button(branch,"BranchApply","对齐并连接","将支线端移到主线节点，解除该端原有安装，保留材料和原长设置。",true);
        unlink=button(branch,"BranchRemove","解除连接","移除分支连接。保留当前位置，端点转为自由。");
        buttons(branch,link,unlink);
        branchNote=note(branch,"BranchNote");
        watchMark(branch,mainNode);
        connect(mainLine,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){newNode();});
        connect(end,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){newNode();});
        connect(link,&QPushButton::clicked,this,[this]{setBranch(false);});
        connect(unlink,&QPushButton::clicked,this,[this]{setBranch(true);});
    }

    static QString modeName(const QString& val) {
        return val=="Slide"?"直线导向":val=="Clamp"?"固接":"铰接";
    }
    void toggleAxis() {
        guide->setRowVisible(axis,mode->currentData().toString()=="Slide");
        guide->refreshLayout();
    }
    void showGuide(int index) {
        const auto row=api.row();
        const auto list=row.value("harnessGuides").toArray();
        const auto g=(index>=0 && index<list.size())?list.at(index).toObject():QJsonObject{};
        fillNodes(guideNode,row,g.value("node").toInt(-1),false,index);
        api.setBody(g.value("bodyId").toInt(-1));
        select(mode,g.value("mode").toString("Slide"));
        api.setAxis(g.value("axis").toObject({{"x",0},{"y",0},{"z",1}}));
        toggleAxis();
        putGuide->setText(index<0?"添加夹具":"更新夹具");
        dropGuide->setEnabled(index>=0);
        putGuide->setEnabled(numberOf(guideNode)>=0);
        problem(guideNote,numberOf(guideNode)<0?"没有可用节点，请先检查夹持位置或离散数量。":QString());
        mark(guide);
    }
    void listGuides(int selectIndex) {
        const auto list=api.row().value("harnessGuides").toArray();
        const QSignalBlocker guard(guideList);
        guideList->clear();
        for (int i=0;i<list.size();++i) {
            const auto g=list.at(i).toObject();
            const auto label=QString("%1  %2").arg(i+1).arg(modeName(g.value("mode").toString()));
            item(guideList,label,i,label+QString(" · 节点 %1").arg(1+g.value("node").toInt(-1)));
        }
        item(guideList,"新建夹具",-1);
        select(guideList,selectIndex>=list.size()?list.size()-1:selectIndex);
        showGuide(numberOf(guideList));
    }
    QJsonObject settings() const {
        QJsonObject x{{"mode",mode->currentData().toString()}};
        if (x.value("mode")=="Slide") x["axis"]=api.axis();
        return x;
    }
    void updateGuide(bool remove) {
        auto row=api.row();
        auto list=row.value("harnessGuides").toArray();
        int i=numberOf(guideList);
        if (remove) {
            if (i<0 || i>=list.size()) return;
            list.removeAt(i);
        } else {
            auto g=settings();
            g["bodyId"]=api.body();
            g["node"]=numberOf(guideNode);
            g["elementCount"]=H::elements(row);
            if (i<0) {i=list.size();list.append(g);}
            else list.replace(i,g);
        }
        if (list.isEmpty()) row.remove("harnessGuides"); else row["harnessGuides"]=list;
        if (save(row,guideNote,remove)) listGuides(i);
    }
    void file(bool exporting) {
        const QString filter="线缆夹具 (*.mxclip.json)";
        QPointer<Panel> alive(this);
        const auto path=exporting?QFileDialog::getSaveFileName(guide,"另存夹具设置","夹具.mxclip.json",filter):
            QFileDialog::getOpenFileName(guide,"载入夹具设置",{},filter);
        if (!alive || path.isEmpty() || !api.current()) return;
        if (exporting) {
            const auto out=path.endsWith(".mxclip.json",Qt::CaseInsensitive)?path:path+".mxclip.json";
            problem(guideNote,H::saveGuide(out,settings()));
        } else {
            QJsonObject cfg;
            const auto why=H::loadGuide(path,cfg);
            problem(guideNote,why);if (!why.isEmpty()) return;
            select(mode,cfg.value("mode").toString());
            if (cfg.contains("axis")) api.setAxis(cfg.value("axis").toObject());
            toggleAxis();
        }
    }
    void buildGuide() {
        guide=api.fold("guide","导向夹");
        guideList=combo(guide,"Guide","夹具","选择现有夹具进行修改，或选择新建夹具。");
        guideNode=combo(guide,"GuideNode","夹持节点","按线缆起点依次编号，固定的是该处材料点。");
        api.makeBody(guide);
        mode=combo(guide,"GuideMode","约束方式","直线导向允许该材料点沿随体直线滑动和自由转动。铰接限制平移。固接同时限制转动。");
        for (const auto& x:{"Slide","Pivot","Clamp"}) item(mode,modeName(x),x);
        axis=api.makeAxis(guide);
        auto* load=button(guide,"GuideLoad","载入设置","仅读取约束方式和方向，保留当前节点与支承。");
        auto* store=button(guide,"GuideStore","另存设置","保存约束方式和方向，不保存节点与支承编号。");
        buttons(guide,load,store);
        putGuide=button(guide,"GuideApply","添加夹具","应用当前节点、支承和约束方式。",true);
        dropGuide=button(guide,"GuideRemove","移除夹具","释放所选节点的夹持约束。");
        buttons(guide,putGuide,dropGuide);
        guideNote=note(guide,"GuideNote");
        watchMark(guide,guideNode);
        connect(guideList,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            if (!initializing) showGuide(numberOf(guideList));
        });
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){toggleAxis();});
        connect(putGuide,&QPushButton::clicked,this,[this]{updateGuide(false);});
        connect(dropGuide,&QPushButton::clicked,this,[this]{updateGuide(true);});
        connect(load,&QPushButton::clicked,this,[this]{file(false);});
        connect(store,&QPushButton::clicked,this,[this]{file(true);});
    }
    void showRadii() {
        const auto a=api.row(),b=line(numberOf(other));
        const double ra=H::contactRadiusMm(a),rb=H::contactRadiusMm(b);
        const bool usable=ra>0. && rb>0.;
        radius->setText(usable?QString("%1 / %2 mm").arg(ra,0,'g',7).arg(rb,0,'g',7):QStringLiteral("检查外径未定义"));
        radius->setToolTip("依次为当前线与配对线的接触半径，取自截面外径或检查外径。");
        putPair->setEnabled(usable);
        problem(contactNote,usable?QString():QStringLiteral("请使用圆截面，或为直接刚度截面设置检查外径。"));
    }
    void showPair(int index) {
        const auto list=api.row().value("cableContacts").toArray();
        const auto c=index>=0 && index<list.size()?list.at(index).toObject():QJsonObject{};
        fillLines(other,true,c.value("otherId").toInt(-1));
        enabled->setChecked(H::active(c));
        api.setNumber(stiffness,c.value("stiffness").toDouble(10.));
        api.setNumber(damping,c.value("damping").toDouble(0.));
        api.setNumber(depth,c.value("ramp").toDouble(.1));
        api.setNumber(friction,c.value("friction").toDouble(0.));
        api.setNumber(speed,c.value("transitionSpeed").toDouble(1.));
        putPair->setText(index<0?"添加接触":"更新接触");
        dropPair->setEnabled(index>=0);
        showRadii();
    }
    void listPairs(int selectIndex) {
        const auto row=api.row();
        const auto list=row.value("cableContacts").toArray();
        const QSignalBlocker guard(pairList);
        pairList->clear();
        for (int i=0;i<list.size();++i) {
            const auto c=list.at(i).toObject();
            const auto id=c.value("otherId").toInt(-1);
            const auto title=id==row.value("id").toInt(-2)?QStringLiteral("自身非相邻段"):H::title(line(id));
            const auto label=QString("%1  %2").arg(i+1).arg(title);
            item(pairList,H::active(c)?label:QString("%1  已停用").arg(i+1),i,
                 H::active(c)?label:label+" · 已停用");
        }
        item(pairList,"新建接触对",-1);
        select(pairList,selectIndex>=list.size()?list.size()-1:selectIndex);
        showPair(numberOf(pairList));
    }
    void updatePair(bool remove) {
        auto row=api.row();
        auto list=row.value("cableContacts").toArray();
        int i=numberOf(pairList);
        if (remove) {
            if (i<0 || i>=list.size()) return;
            list.removeAt(i);
        } else {
            QJsonObject c{{"otherId",numberOf(other)},{"enabled",enabled->isChecked()}};
            const std::pair<QLineEdit*,QString> fields[]={{stiffness,"stiffness"},{damping,"damping"},
                {depth,"ramp"},{friction,"friction"},{speed,"transitionSpeed"}};
            for (const auto& x:fields) {
                double value=0.;
                if (!api.readNumber(x.first,value) || !std::isfinite(value)) {
                    x.first->setFocus();
                    problem(contactNote,"请检查所选项的数值或单位。");return;
                }
                c[x.second]=value;
            }
            const auto why=H::contactIssue(c);
            if (!why.isEmpty()) {problem(contactNote,why);return;}
            if (i<0) {i=list.size();list.append(c);}
            else list.replace(i,c);
        }
        if (list.isEmpty()) row.remove("cableContacts"); else row["cableContacts"]=list;
        if (save(row,contactNote,remove)) listPairs(i);
    }
    void buildPair() {
        contact=api.fold("interContact","线间接触");
        pairList=combo(contact,"InterContact","接触对","在一条线中设置即可。选择现有接触修改参数，或新建接触对。");
        enabled=new QCheckBox("参与接触计算",contact);
        enabled->setObjectName("mxCablePairEnabled");
        enabled->setToolTip("关闭后保留参数。更新接触并重新求解可对比两种工况。");
        contact->addRow(enabled);
        other=combo(contact,"PairOther","配对线","可选另一条线，或只计算自身非相邻段。共享分支点的两条线不能直接配对。");
        radius=new QLabel(contact);
        radius->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        radius->setObjectName("mxCablePairRadii");contact->addRow("接触半径",radius);
        stiffness=quantity("PairStiffness","法向刚度","N/mm","每个局部接触点的线性刚度，须大于零。");
        damping=quantity("PairDamping","法向阻尼","N·s/mm","法向阻尼系数，取零关闭阻尼。");
        depth=quantity("PairRamp","渐入深度","mm","阻尼从零平滑增加到设定值所需的压入深度，须大于零。");
        friction=quantity("PairFriction","摩擦系数","","滑动摩擦系数。两条共旋梁可取正值，取零关闭摩擦。");
        speed=quantity("PairTransition","过渡速度","mm/s","滑动摩擦的平滑速度尺度，须大于零。此模型不产生静摩擦锁止。");
        putPair=button(contact,"PairApply","添加接触","同时向接触两侧施加相反的载荷。",true);
        dropPair=button(contact,"PairRemove","移除接触","从本线移除当前接触对。");
        buttons(contact,putPair,dropPair);
        contactNote=note(contact,"PairNote");
        connect(other,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){showRadii();});
        connect(pairList,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            if (!initializing) showPair(numberOf(pairList));
        });
        connect(putPair,&QPushButton::clicked,this,[this]{updatePair(false);});
        connect(dropPair,&QPushButton::clicked,this,[this]{updatePair(true);});
    }
    static void scrollIntoView(Fold* fold) {
        QTimer::singleShot(0,fold,[fold] {
            if (!fold->isVisible() || !fold->isExpanded()) return;
            for (auto* p=fold->parentWidget();p;p=p->parentWidget()) {
                auto* area=qobject_cast<QScrollArea*>(p);
                if (!area || !area->widget()) continue;
                const int y=fold->mapTo(area->widget(),QPoint()).y();
                auto* bar=area->verticalScrollBar();
                if (y<bar->value() || y+fold->height()+6>bar->value()+area->viewport()->height())
                    bar->setValue(qMax(0,y-4));
                break;
            }
        });
    }
public:
    Panel(QObject* parent,Services services):QObject(parent),api(std::move(services)) {
        buildBranch();buildGuide();buildPair();
        for (auto* f:{branch,guide,contact})
            connect(f,&Fold::foldExpandChanged,this,[f](bool open){if (open) scrollIntoView(f);});
        sync();
    }
    void sync() {
        const auto current=api.row();
        auto lines=api.project().value("flexibleCables").toArray();
        for (int i=0;i<lines.size();++i)
            if (lines.at(i).toObject().value("id")==current.value("id")) {lines.removeAt(i);break;}
        const bool first=previous.isEmpty();
        const bool othersChanged=catalog!=lines;
        if (!first && !othersChanged && previous==current) return;
        initializing=true;
        catalog=lines;
        const auto br=current.value("harnessBranch").toObject();
        const auto was=previous.value("harnessBranch").toObject();
        if (first || br!=was || othersChanged) {
            fillLines(mainLine,false,br.value("mainId").toInt(-1));
            select(end,br.value("end").toString("I"));
            select(connection,br.value("mode").toString("Pivot"));
            fillNodes(mainNode,line(numberOf(mainLine)),br.value("mainNode").toInt(-1),true);
            link->setEnabled(numberOf(mainNode)>0 && numberOf(mainLine)>=0);
            unlink->setEnabled(!br.isEmpty());
            link->setText(br.isEmpty()?"对齐并连接":"重新对齐");
            problem(branchNote,mainLine->count()<=1?"请先创建另一条柔性线缆作为主线。":QString());
        }
        if (first || othersChanged || current.value("harnessGuides")!=previous.value("harnessGuides"))
            listGuides(first?0:numberOf(guideList));
        else if (current!=previous)
            fillNodes(guideNode,current,numberOf(guideNode),false,numberOf(guideList));
        if (first || othersChanged || current.value("cableContacts")!=previous.value("cableContacts"))
            listPairs(first?0:numberOf(pairList));
        else if (H::contactRadiusMm(previous)!=H::contactRadiusMm(current)) showRadii();
        previous=current;initializing=false;
    }
};
} // namespace CableHarness
} // namespace MxMotionExt
