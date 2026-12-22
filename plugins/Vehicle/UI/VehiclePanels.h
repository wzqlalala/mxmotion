#pragma once
#include "Physics/TireDynamics.h"
#include <QtWidgets>
#include "MxPluginSdk/MxVehicleWorkbench.h"
#include "../MeasurementSdk/motion/physics/PhysicalExpression.h"
#include <memory>

namespace MxVehiclePlugin {
// 工作台提供 JSON 快照；整个编辑过程在副本上进行，只有确定时才交回模型。
inline void positionTool(QWidget* dlg,QWidget* parent) {
    auto* main=parent?parent->window():nullptr;
    if(!main || !dlg)return;
    const auto screen=QGuiApplication::screenAt(main->mapToGlobal(main->rect().center()));
    if(!screen)return;
    const auto area=screen->availableGeometry();
    auto h=std::min(dlg->height(),std::max(340,area.height()-74));
    dlg->resize(std::min(dlg->width(),std::max(360,area.width()-28)),h);
    if(main->width()>dlg->width()+570 && main->height()>h+80){
        auto pos=main->mapToGlobal(QPoint(14,std::min(176,main->height()-h-48)));
        pos.setX(std::max(area.left()+8,std::min(pos.x(),area.right()-dlg->width()-8)));
        pos.setY(std::max(area.top()+36,std::min(pos.y(),area.bottom()-h-8)));
        dlg->move(pos);
    }
}

// 以字段标注为默认单位。允许完整输入后再提示量纲，防止键入异量纲时只留下数值部分。
class VehicleQuantity final:public QValidator {
public:
    QString display;
    bool nonnegative;
    VehicleQuantity(bool positive,QObject* parent):QValidator(parent),nonnegative(positive){}
    bool parse(const QString& text,double& out,QString& error) const {
        error.clear();
        const auto label=display.isEmpty()?QString("无量纲"):display;
        const auto str=text.trimmed();
        static const QRegularExpression pattern(QStringLiteral(R"(^([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)\s*(.*)$)"));
        auto match=pattern.match(str);bool valid=false;
        const auto number=match.captured(1).toDouble(&valid);
        if(!match.hasMatch() || !valid || !std::isfinite(number)){
            error=QString("请输入有效数值，字段单位为 %1。").arg(label);return false;
        }
        auto suffix=match.captured(2).trimmed();
        if(suffix.startsWith('[') && suffix.endsWith(']')){
            suffix=suffix.mid(1,suffix.size()-2).trimmed();
            if(suffix.isEmpty()){error=QString("请填写单位 %1 或同量纲单位。").arg(label);return false;}
        }
        if(suffix.isEmpty())out=number;
        else try {
            using namespace motion::measure;
            const auto from=Unit::parse(suffix.toStdString()),to=Unit::parse(display.toStdString());
            if(!(from.dim==to.dim)){
                error=QString("量纲不匹配。%1 不能换算为 %2。").arg(suffix,label);return false;
            }
            out=convert(number,from,to);
        } catch(const std::exception&){
            error=QString("无法识别单位 %1，请使用 %2 或同量纲单位。").arg(suffix,label);return false;
        }
        if(!std::isfinite(out)){error="换算结果超出有效范围。";return false;}
        if(nonnegative && out<0){error="该参数不能为负值。";return false;}
        return true;
    }
    State validate(QString& text,int&)const override{
        double value;QString issue;return parse(text,value,issue)?Acceptable:Intermediate;
    }
};
class VehicleNumber final:public QLineEdit {
    QLabel* unit;
    VehicleQuantity* check;
    void hint(){
        bool bare=false;
        const auto number=text().trimmed().toDouble(&bare);Q_UNUSED(number)
        double v=0;QString issue;
        const bool ok=check->parse(text(),v,issue);
        const auto label=ok?check->display:QString("!");
        unit->setText(label);
        unit->setVisible(!ok || bare);
        setTextMargins(0,0,!ok || bare?unit->sizeHint().width()+6:0,0);
        unit->setStyleSheet(ok?"QLabel{background:transparent;border:none;}"
                              :"QLabel{background:transparent;border:none;color:#bd352e;font-weight:bold;}");
        if(!ok)setToolTip(issue);
        else if(!bare)setToolTip(QString("换算结果 %1 %2").arg(v,0,'g',14).arg(check->display));
        else setToolTip(property("mxNumberHint").toString());
    }
public:
    VehicleNumber(double initial,const QString& u,bool positive,QWidget* parent):QLineEdit(parent),unit(new QLabel(this)),
        check(new VehicleQuantity(positive,this)) {
        setValidator(check);setMaxLength(150);
        auto* layout=new QHBoxLayout(this);
        layout->setContentsMargins(4,2,6,2);
        layout->addStretch();layout->addWidget(unit);
        unit->setAttribute(Qt::WA_TransparentForMouseEvents);
        setUnit(u);setValue(initial);setMinimumHeight(26);
        connect(this,&QLineEdit::textChanged,this,[this]{hint();});
        connect(this,&QLineEdit::editingFinished,this,[this]{normalizeQuantity();});
    }
    void setUnit(const QString& u){check->display=u;hint();}
    void focusOutEvent(QFocusEvent* e)override{
        normalizeQuantity();QLineEdit::focusOutEvent(e);
    }
    bool event(QEvent* e)override{
        if(e->type()==QEvent::KeyPress){
            const int key=static_cast<QKeyEvent*>(e)->key();
            if(key==Qt::Key_Tab || key==Qt::Key_Backtab || key==Qt::Key_Return || key==Qt::Key_Enter)normalizeQuantity();
        }
        return QLineEdit::event(e);
    }
    void normalizeQuantity(){
        bool plain=false;text().trimmed().toDouble(&plain);
        if(!plain && hasAcceptableInput())setValue(value());
    }
    void setValue(double v){setText(QString::number(v,'g',15));hint();}
    double value() const{double v=0;QString why;return check->parse(text(),v,why)?v:0.;}
    QString diagnostic() const{double v=0;QString why;check->parse(text(),v,why);return why;}
    void setParameterHint(const QString& tip){setProperty("mxNumberHint",tip);setToolTip(tip);}
    QLineEdit* widget(){return this;}
    const QLineEdit* widget() const{return this;}
    void setWidgetEnabled(bool e){setEnabled(e);}
    void onValueChanged(std::function<void(double)> f) {
        connect(this,&QLineEdit::textChanged,this,[this,f]{f(value());});
    }
};

class VectorEntry final:public QWidget {
    MxPluginSdk::IMxPointPickerHandle* point=nullptr;
    MxPluginSdk::IMxDirectionPickerHandle* axis=nullptr;
    QDoubleSpinBox* cells[3];
public:
    VectorEntry(const QString& label,QWidget* p,MxPluginSdk::IVehicleWorkbench* ui,bool direction):QWidget(p) {
        if(ui){
            auto* col=new QVBoxLayout(this);col->setContentsMargins(0,0,0,0);col->setSpacing(0);
            if(direction){
                axis=ui->direction(label,this);col->addWidget(axis->widget());
            }else{
                point=ui->point(label,this);col->addWidget(point->widget());
            }
            return;
        }
        auto* box=new QHBoxLayout(this);box->setContentsMargins(0,0,0,0);
        box->addWidget(new QLabel(label));
        for(auto& c:cells){c=new QDoubleSpinBox;c->setDecimals(8);c->setRange(-1e10,1e10);
            c->setButtonSymbols(QAbstractSpinBox::NoButtons);c->setMinimumWidth(65);c->setMaximumWidth(150);
            c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);box->addWidget(c,1);}
    }
    QWidget* widget(){return this;}
    void setDirection(QVector3D v){
        if(axis){axis->setDirection(v);return;}
        if(point){point->setCoordinate(v);return;}
        for(int i=0;i<3;++i)cells[i]->setValue(v[i]);
    }
    void addPicker(bool direction,std::function<void(int)> pick) {
        auto* b=new QToolButton(this);
        b->setText("拾取");b->setObjectName("mxPickVector");
        b->setPopupMode(QToolButton::InstantPopup);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);b->setMinimumSize(64,26);
        auto* menu=new QMenu(b);
        const QStringList options=direction?QStringList{"","直边方向或圆弧轴线","平面法向或回转轴线"}:
                                            QStringList{"顶点","圆弧中心或边中心","轴心或面心"};
        for(int i=direction?1:0;i<3;++i){
            auto* item=menu->addAction(options[i]);item->setData(i);
            connect(item,&QAction::triggered,this,[pick,i]{pick(i);});
        }
        b->setMenu(menu);
        layout()->addWidget(b);
        if(direction){
            auto* reverse=new QPushButton("反向",this);
            reverse->setObjectName("mxReverseVector");reverse->setAutoDefault(false);reverse->setFixedWidth(48);
            connect(reverse,&QPushButton::clicked,this,[this]{setDirection(-this->direction());});
            layout()->addWidget(reverse);
        }
    }
    void setCoordinate(QVector3D v,bool){setDirection(v);}
    QVector3D coordinate()const{
        if(point)return point->coordinate();
        if(axis)return axis->direction();
        return QVector3D(float(cells[0]->value()),float(cells[1]->value()),float(cells[2]->value()));}
    QVector3D direction()const{return coordinate();}
    void onCoordinateChanged(std::function<void(QVector3D)> f){
        if(point){point->onCoordinateChanged(f);return;}
        if(axis){axis->onDirectionChanged(f);return;}
        for(auto* c:cells) connect(c,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this,f]{f(coordinate());});
    }
    void onDirectionChanged(std::function<void(QVector3D)> f){onCoordinateChanged(f);}
};

class HubEntry final:public QComboBox {
public:
    HubEntry(QWidget* p):QComboBox(p){}
    QWidget* widget(){return this;}
    int bodyId(int fallback) const{return currentIndex()<0?fallback:currentData().toInt();}
    void onBodyChanged(std::function<void(int)> f){
        connect(this,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,f]{f(bodyId(-1));});
    }
};
class VehicleSection final:public QObject {
    QFormLayout* form=nullptr;
    QWidget* content=nullptr;
    MxPluginSdk::IMxFoldSectionHandle* section=nullptr;
public:
    VehicleSection(const QString& name,QWidget* p,MxPluginSdk::IVehicleWorkbench* ui,bool open):QObject(p){
        if(ui){
            section=ui->section(name,p,open);content=section->widget();
        }else{
            content=new QGroupBox(name,p);form=new QFormLayout(content);
            form->setSpacing(6);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        }
    }
    QWidget* widget(){return content;}
    void addRow(const QString& label,QWidget* w){if(section)section->addRow(label,w);else form->addRow(label,w);}
    void addRow(QWidget* w){if(section)section->addRow(w);else form->addRow(w);}
    void setRowVisible(QWidget* w,bool on) {
        if(section){section->setRowVisible(w,on);return;}
        w->setVisible(on);
        if(auto* l=form->labelForField(w))l->setVisible(on);
    }
};
class VehiclePanel final:public QDialog {
    QVBoxLayout* sections;
public:
    MxPluginSdk::IVehicleWorkbench* ui=nullptr;
    std::function<bool(QString&)> submit;
    VehiclePanel(QWidget* p,const QString& title,const QString& name,MxPluginSdk::IVehicleWorkbench* native):QDialog(p),ui(native) {
        if(ui){
            setWindowFlags(Qt::Widget);setObjectName(name);setWindowTitle(title);
            auto* column=new QVBoxLayout(this);column->setContentsMargins(0,0,0,0);
            auto* scroll=new QScrollArea(this);scroll->setObjectName("mxVehicleInputs");
            scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            scroll->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
            scroll->setMinimumHeight(104);
            auto* container=new QWidget;
            sections=new QVBoxLayout(container);sections->setSpacing(6);sections->setContentsMargins(0,0,0,0);
            sections->setAlignment(Qt::AlignTop);
            sections->setSizeConstraint(QLayout::SetMinAndMaxSize);
            scroll->setWidget(container);column->addWidget(scroll,1);
            return;
        }
        setWindowTitle(title);setObjectName(name);resize(560,name=="mVehicleRoadPanel"?750:880);
        auto* column=new QVBoxLayout(this);
        auto* scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
        auto* body=new QWidget;sections=new QVBoxLayout(body);sections->setContentsMargins(0,0,4,0);
        sections->setAlignment(Qt::AlignTop);
        scroll->setWidget(body);column->addWidget(scroll);
    }
    QWidget* widget(){return this;}
    VehicleSection* addFoldSection(const QString& title,bool open){
        auto* g=new VehicleSection(title,this,ui,open);sections->addWidget(g->widget());return g;
    }
    void setDiagram(QWidget* view) {
        // 示意图与提交按钮位于滚动区之外，输入靠下的力学参数时仍能对照几何。
        static_cast<QVBoxLayout*>(layout())->insertWidget(0,view);
    }
    void setCommitCallbacks(std::function<bool(bool)> commit) {
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("确定");buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        auto* issue=new QLabel(this);issue->setWordWrap(true);issue->setTextFormat(Qt::PlainText);issue->hide();
        issue->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);layout()->addWidget(issue);
        buttons->button(QDialogButtonBox::Ok)->setObjectName("mxVehicleOk");
        buttons->button(QDialogButtonBox::Cancel)->setObjectName("mxVehicleCancel");
        layout()->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,this,[this,commit,issue]{
            issue->hide();
            if(!commit(true))return;
            if(!ui){accept();return;}
            QString reason;
            if(!submit || !submit(reason)){issue->setText(reason);issue->show();}
        });
        connect(buttons,&QDialogButtonBox::rejected,this,[this]{if(ui)ui->cancel();else reject();});
    }
};
struct VehicleHost {
    QWidget* parent;
    QVector<MxPluginSdk::MotionBodySummary> bodies;
    std::unique_ptr<VehiclePanel> active;
    MxPluginSdk::IVehicleWorkbench* ui=nullptr;
    const MxPluginSdk::VehicleScene* scene=nullptr;
    VectorEntry* currentPick=nullptr;
    int dimension=-1;
    bool direction=false;
    std::function<void()> repaint;
    void controls(VectorEntry* entry,bool axis) {
        if(!scene || !scene->pick)return;
        entry->addPicker(axis,[this,entry,axis](int d){
            currentPick=entry;direction=axis;dimension=d;
            if(active)active->done(7);
        });
    }
    void preview(const QVector3D& at,const QVector3D& x,const QVector3D& y,int body,
                 bool road=false,int cols=0,const QVector<QVector3D>& points={}) {
        if(!scene || !scene->preview)return;
        const QVector3D frame[]={at,x,y};
        scene->preview(scene->context,cols,points.constData(),points.size(),frame,road,body);
    }
    void clearPreview(){
        if(scene && scene->preview)scene->preview(scene->context,0,nullptr,0,nullptr,false,-1);
    }
    bool execute() {
        if(!active)return false;
        positionTool(active.get(),parent);
        for(;;){
            currentPick=nullptr;
            const int result=active->exec();
            if(result!=7 || !currentPick || !scene || !scene->pick){
                clearPreview();repaint={};return result==QDialog::Accepted;
            }
            auto* entry=currentPick;
            QVector3D point;QString why;
            if(scene->pick(scene->context,dimension,direction,point,why))entry->setDirection(point);
            else if(!why.isEmpty())QMessageBox::warning(parent,"模型拾取",why);
            if(repaint)repaint();
        }
    }
    QWidget* mainWindow()const{return active?active.get():parent;}
    MxPluginSdk::UiDesignTokens uiTokens() const {
        MxPluginSdk::UiDesignTokens tok;
        const auto palette=parent->palette();
        const bool dark=palette.color(QPalette::Base).lightness()<120;
        tok.backgroundHex=palette.color(QPalette::Window).name();tok.surfaceHex=palette.color(QPalette::Base).name();
        tok.textHex=palette.color(QPalette::Text).name();tok.panelHex=dark?"#2B3444":"#F1F6FC";
        tok.labelHex=dark?"#CFD9E8":"#264360";tok.mutedHex=dark?"#A6BAC8":"#687B92";
        tok.primaryHex=dark?"#68B0FF":"#0074C9";tok.errorHex=dark?"#FFA296":"#BF2424";
        tok.borderHex=dark?"#4F6378":"#D8E1EA";
        return tok;
    }
    void styleActionButton(QPushButton* b,bool primary)const {
        if(primary && !ui) b->setStyleSheet("QPushButton:enabled{background:#0877cb;color:white;border:1px solid #0877cb;border-radius:3px;padding:2px 10px;}");
        b->setMinimumHeight(26);
    }
    void showFramelessWarning(const QString& title,const QString& why) {QMessageBox::warning(mainWindow(),title,why);}
    VehiclePanel* createActionPanel(const QString& title,const QString& id,bool,bool,bool){
        active=std::make_unique<VehiclePanel>(parent,title,id,ui);return active.get();
    }
    QDialog* createToolDialog(const QString& title,QWidget* content) {
        auto* dlg=new QDialog(mainWindow());dlg->setWindowTitle(title);
        auto* layout=new QVBoxLayout(dlg);layout->setContentsMargins(0,0,0,0);layout->addWidget(content);return dlg;
    }
    QComboBox* createCompactCombo(QWidget* p){return new QComboBox(p);}
    QLineEdit* createCompactLineEdit(const QString& name,const QString& hint,QWidget* p){
        auto* c=new QLineEdit(name,p);c->setPlaceholderText(hint);return c;
    }
    VehicleNumber* createNumberEdit(double v,const QString& unit,bool positive,QWidget* p){
        return new VehicleNumber(v,unit,positive,p);
    }
    HubEntry* createBodyPicker(MxPluginSdk::PluginBodyRole,const QString& label,int id,bool,QWidget* p) {
        auto* combo=new HubEntry(p);combo->addItem(label,-1);
        // 新版宿主可在此下拉框旁接入视口拾取，旧版仍使用相同的运动体编号。
        if(ui)combo->setProperty("mxMotionBodyPicker",true);
        QMap<QString,int> occurrences;
        for(const auto& b:bodies) {
            auto name=b.name.trimmed();
            if(name.isEmpty())name="运动体";
            const int n=++occurrences[name];
            combo->addItem(n==1?name:name+QString("（%1）").arg(n),b.bodyId);
        }
        combo->setCurrentIndex(combo->findData(id));return combo;
    }
    VectorEntry* createPointPicker(const QString& text,const QString&,QWidget* p){
        auto* entry=new VectorEntry(text,p,ui,false);if(!ui)controls(entry,false);return entry;
    }
    VectorEntry* createDirectionPicker(const QString& text,QWidget* p){
        auto* entry=new VectorEntry(text,p,ui,true);if(!ui)controls(entry,true);return entry;
    }
};
struct VehiclePanelController {
    VehicleHost* m_host;
    VehicleModelStore* m_store;
    void openTireModelPanel(int,const VehicleEntity&,bool);
    void openRoadProfilePanel(int,const VehicleEntity&,bool);
    bool commitEntityFromPanel(int model,VehicleEntity row,bool,int& id) {
        row.name=row.name.trimmed();
        if(row.name.isEmpty()) {
            m_host->showFramelessWarning("名称检查","车辆对象名称不能为空。");return false;
        }
        // 保留工程中的原名，编号后缀只在新建对象时生成。
        for(const auto& item:m_store->entities(model)) {
            if(item.id!=id && item.name.compare(row.name,Qt::CaseInsensitive)==0) {
                m_host->showFramelessWarning("名称检查","已存在同名车辆对象："+row.name);return false;
            }
        }
        id=m_store->upsertEntity(model,row);return id>0;
    }
};
}
