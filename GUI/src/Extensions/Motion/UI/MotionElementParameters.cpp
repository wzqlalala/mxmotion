#include "MotionElementParameters.h"
#include "Engine/NativeMeasuredExpression.h"
#include "Engine/NativeLoadDependencies.h"
#include "Engine/NativeMotionFormat.h"
#include <QStandardItemModel>
#include <QResizeEvent>
#include "MotionSignalTablePage.h"
#include "Import/MotionMapping_p.h"
#include "mFramelessDialog.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QRegularExpression>
#include <functional>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using Dialog=MechMainWindow::mFramelessDialog;
using Document=MotionOcc::NativeMotionDocument;
const QStringList columns{"X","Y","Z","Rx","Ry","Rz"};
const QStringList measures{"DX","DY","DZ","DM","VX","VY","VZ","VM","WX","WY","WZ","AX","AY","AZ","VR",
                            "FX","FY","FZ","FM","TX","TY","TZ","TM"};
const QStringList quantities{"位移 X","位移 Y","位移 Z","距离","速度 X","速度 Y","速度 Z","速率","角速度 X","角速度 Y","角速度 Z","角位移 X","角位移 Y","角位移 Z","分离速度",
                              "力 X","力 Y","力 Z","合力","力矩 X","力矩 Y","力矩 Z","合力矩"};
const QStringList contactFields{"stiffness","forceExponent","materialDamping","penetrationDepth",
                                "staticFriction","dynamicFriction","stictionVelocity","frictionVelocity"};
const QStringList contactLabels{"法向刚度","力指数 n","法向阻尼","阻尼渐入深度",
                               "静摩擦系数","动摩擦系数","静摩擦过渡速度","动摩擦过渡速度"};
const QStringList componentNames{"力 X","力 Y","力 Z","力矩 X","力矩 Y","力矩 Z"};

QString inputUnit(const QString& code)
{
    if (code.startsWith('D')) return QStringLiteral("mm");
    if (code.startsWith('A')) return QStringLiteral("rad");
    if (code.startsWith('W')) return QStringLiteral("rad/s");
    if (code.startsWith('F')) return QStringLiteral("N");
    if (code.startsWith('T')) return QStringLiteral("N·mm");
    return QStringLiteral("mm/s");
}

QString markerName(const Document& doc,int id)
{
    if (id<0) return QStringLiteral("全局");
    const auto marker=doc.entity("markers",id);
    const auto owner=doc.entity("bodies",marker["bodyId"].toInt(-1)).value("name").toString();
    return (owner.isEmpty()?QString{}:owner+" / ")+marker["name"].toString();
}

QLabel* plain()
{
    auto* label=new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

QComboBox* combo()
{
    auto* box=new QComboBox;
    box->setMinimumWidth(0);
    box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    return box;
}

class Arguments final:public Dialog {
    using Program=MotionOcc::NativeMeasuredExpression;
    struct Selection {
        QComboBox *type=combo(),*i=combo(),*j=combo(),*axes=combo(),*motion=combo();
    };
    QVector<Selection> choices;
    QTableWidget* grid=new QTableWidget;
    QPushButton* more=new QPushButton("添加输入");
    QPushButton* less=new QPushButton("移除末项");
    QStandardItemModel* markers=new QStandardItemModel(this);
    QStandardItemModel* references=new QStandardItemModel(this);
    QStandardItemModel* forces=new QStandardItemModel(this);
    QStandardItemModel* moments=new QStandardItemModel(this);
    QStandardItemModel* ends=new QStandardItemModel(this);
    void updateButtons() {
        more->setEnabled(choices.size()<Program::limit);
        less->setEnabled(choices.size()>1);
    }
    void append(const QJsonObject& sample) {
        if (choices.size()>=Program::limit) return;
        const int n=choices.size();
        Selection a;
        choices.append(a);
        grid->insertRow(n);
        const auto label=Program::symbol(n);
        auto* item=new QTableWidgetItem(label);
        item->setTextAlignment(Qt::AlignCenter);
        grid->setItem(n,0,item);
        a.type->setObjectName(QString("mxInputType%1").arg(n));
        a.i->setObjectName(QString("mxInputMarker%1").arg(n));
        a.type->addItem("无",QString{});
        for (int k=0;k<quantities.size();++k)
            a.type->addItem(quantities[k]+" ("+inputUnit(measures[k])+")",measures[k]);
        a.type->setCurrentIndex(std::max(0,a.type->findData(sample["variable"].toString())));
        const auto sources=[this,a] {
            const auto code=a.type->currentData().toString();
            const auto measured=MotionOcc::NativeLoadDependencies::isLoad(code);
            auto* object=measured?(code.startsWith('T')?moments:forces):markers;
            auto* ref=measured?ends:references;
            const QSignalBlocker guardI(a.i),guardJ(a.j);
            if (object!=a.i->model()) a.i->setModel(object);
            if (ref!=a.j->model()) a.j->setModel(ref);
        };
        sources();
        for (auto* box:{a.axes,a.motion}) box->setModel(references);
        int col=1;
        for (auto* box:{a.type,a.i,a.j,a.axes,a.motion}) {
            grid->setCellWidget(n,col,box);
            box->setAccessibleName(label+" "+grid->horizontalHeaderItem(col)->text());
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMaxVisibleItems(18);
            ++col;
        }
        if (sample["sourceType"]=="markerLoads") {
            a.i->setCurrentIndex(a.i->findData(sample["sourceId"].toInt(-1)));
            a.j->setCurrentIndex(sample["reaction"].toBool()?1:0);
        } else {
            a.i->setCurrentIndex(std::max(0,a.i->findData(sample["markerIId"].toInt(-1))));
            a.j->setCurrentIndex(a.j->findData(sample["markerJId"].toInt(-1)));
        }
        connect(a.type,QOverload<int>::of(&QComboBox::currentIndexChanged),this,sources);
        a.axes->setCurrentIndex(a.axes->findData(sample["axisMarkerId"].toInt(-1)));
        a.motion->setCurrentIndex(a.motion->findData(sample["frameMarkerId"].toInt(-1)));
        auto refresh=[a] {
            const auto code=a.type->currentData().toString();
            a.i->setEnabled(!code.isEmpty());
            a.j->setEnabled(!code.isEmpty());
            a.axes->setEnabled(!code.isEmpty() && code!="VR" && !code.endsWith('M') && !code.startsWith('A'));
            a.motion->setEnabled(code.startsWith('V') && code!="VR");
            for (auto* box:{a.type,a.i,a.j,a.axes,a.motion})
                box->setToolTip(box->isEnabled()?box->currentText().toHtmlEscaped():QString());
        };
        for (auto* box:{a.type,a.i,a.j,a.axes,a.motion})
            connect(box,QOverload<int>::of(&QComboBox::currentIndexChanged),this,refresh);
        refresh();updateButtons();
    }
public:
    QJsonArray result;
    Arguments(QWidget* parent,const Document& doc,const QJsonArray& current,const QString& title):Dialog(parent) {
        setObjectName("mxLoadArguments");
        setWindowTitle(title+" · 输入量");
        setMinimumSize(520,315);
        resize(866,374);
        auto* layout=new QVBoxLayout;
        layout->setContentsMargins(16,16,16,12);
        auto add=[](QStandardItemModel* model,const QString& name,int id) {
            auto* item=new QStandardItem(name);
            item->setData(id,Qt::UserRole);
            item->setToolTip(name.toHtmlEscaped());
            model->appendRow(item);
        };
        add(references,"全局",-1);
        add(ends,"作用端",0);add(ends,"反作用端",1);
        for (const auto& v:doc.collection("markerLoads")) {
            const auto load=v.toObject();
            if (!load["enabled"].toBool(true)) continue;
            const auto name=load["name"].toString();
            if (load["hasForce"].toBool()) add(forces,name,load["id"].toInt());
            if (load["hasTorque"].toBool()) add(moments,name,load["id"].toInt());
        }
        for (const auto& v:doc.collection("markers")) {
            const auto marker=v.toObject();
            const int id=marker["id"].toInt(-1);
            const auto name=markerName(doc,id);
            add(markers,name,id);add(references,name,id);
        }
        grid->setObjectName("mxMeasuredArguments");
        grid->setColumnCount(6);
        grid->setHorizontalHeaderLabels({"变量","测量","测量点或载荷","相对点或作用端","分量坐标系","速度参考系"});
        grid->verticalHeader()->hide();
        grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
        grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        grid->verticalHeader()->setDefaultSectionSize(std::max(36,grid->fontMetrics().height()+18));
        auto* header=grid->horizontalHeader();
        header->setMinimumSectionSize(48);
        header->setSectionResizeMode(0,QHeaderView::Fixed);
        grid->setColumnWidth(0,52);
        for (int col=1;col<6;++col) header->setSectionResizeMode(col,QHeaderView::Interactive);
        for (int n=0;n<std::max(2,current.size());++n) append(current.at(n).toObject());
        layout->addWidget(grid,1);
        auto* status=plain();
        status->hide();
        layout->addWidget(status);
        auto* buttons=new QDialogButtonBox;
        buttons->addButton(more,QDialogButtonBox::ActionRole);
        buttons->addButton(less,QDialogButtonBox::ActionRole);
        more->setObjectName("mxAddLoadInput");
        less->setObjectName("mxRemoveLoadInput");
        connect(more,&QPushButton::clicked,this,[this] {
            append({});
            grid->scrollToItem(grid->item(choices.size()-1,0));
            choices.back().type->setFocus();
        });
        connect(less,&QPushButton::clicked,this,[this] {
            if (choices.size()<2) return;
            grid->removeRow(choices.size()-1);
            choices.removeLast();
            updateButtons();
        });
        auto* save=buttons->addButton("应用",QDialogButtonBox::AcceptRole);
        save->setObjectName("mxApplyArguments");
        auto* close=buttons->addButton("取消",QDialogButtonBox::RejectRole);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this,status] {
            result=QJsonArray{};
            for (int n=0;n<choices.size();++n) {
                const auto& a=choices[n];
                const auto type=a.type->currentData().toString();
                if (type.isEmpty()) continue;
                if (n>result.size()) {
                    status->show();
                    status->setText("请先定义 "+Program::symbol(result.size())+" 的测量");
                    grid->scrollToItem(grid->item(result.size(),0));return;
                }
                if (MotionOcc::NativeLoadDependencies::isLoad(type)) {
                    if (a.i->currentIndex()<0 || a.j->currentIndex()<0) {
                        status->show();
                        status->setText("请选择 "+Program::symbol(n)+" 对应的载荷和作用端");return;
                    }
                    result.append(QJsonObject{{"variable",type},{"sourceType","markerLoads"},{"sourceId",a.i->currentData().toInt()},
                        {"reaction",a.j->currentIndex()==1},{"axisMarkerId",a.axes->isEnabled()?a.axes->currentData().toInt():-1}});
                    continue;
                }
                if (a.i->currentIndex()<0 || a.i->currentData()==a.j->currentData()) {
                    status->show();
                    status->setText(Program::symbol(n)+" 需要两个不同的测量点");
                    grid->scrollToItem(grid->item(n,0));return;
                }
                result.append(QJsonObject{{"variable",type},{"markerIId",a.i->currentData().toInt()},
                    {"markerJId",a.j->currentData().toInt()},{"axisMarkerId",a.axes->isEnabled()?a.axes->currentData().toInt():-1},
                    {"frameMarkerId",a.motion->isEnabled()?a.motion->currentData().toInt():-1}});
            }
            accept();
        });
        layout->addWidget(buttons);
        setExternalLayout(layout,true);
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        Dialog::resizeEvent(event);
        const int available=std::max(690,width()-114);
        const int measuresWidth=std::max(152,grid->fontMetrics().horizontalAdvance(QStringLiteral("角速度 X (rad/s)"))+48);
        grid->setColumnWidth(1,measuresWidth);
        for (int col=2;col<6;++col) grid->setColumnWidth(col,std::max(135,(available-measuresWidth)/4));
    }
};

// 只修改单元格副本，切换页签不会触碰活动工程。
class Sheet final:public QTableWidget {
public:
    std::function<void(QString)> warn;
    Sheet() {
        setObjectName("mxElementGrid");
        setSelectionMode(ContiguousSelection);
        setEditTriggers(DoubleClicked|EditKeyPressed|AnyKeyPressed);
        setHorizontalScrollMode(ScrollPerPixel);
        verticalHeader()->setDefaultSectionSize(35);
        verticalHeader()->hide();
        setWordWrap(false);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->matches(QKeySequence::Copy) && !selectedRanges().isEmpty()) {
            const auto area=selectedRanges().first();
            QStringList rows;
            for (int r=area.topRow();r<=area.bottomRow();++r) {
                QStringList fields;
                for (int c=area.leftColumn();c<=area.rightColumn();++c) fields<<(item(r,c)?item(r,c)->text():QString{});
                rows<<fields.join('\t');
            }
            QApplication::clipboard()->setText(rows.join('\n'));return;
        }
        if (event->matches(QKeySequence::Paste)) {
            QString text=QApplication::clipboard()->text();
            if (text.size()>65536 || currentRow()<0 || currentColumn()<0) return;
            text.replace("\r\n","\n");
            if (text.endsWith('\n')) text.chop(1);
            const auto records=text.split('\n');
            QVector<QPair<QTableWidgetItem*,QString>> replacements;
            int r=currentRow(),num=-1;
            for (const auto& line:records) {
                const auto parts=line.split('\t');
                if (num>=0 && parts.size()!=num) {warn("各行的列数应相同");return;}
                num=parts.size();
                int c=currentColumn();
                for (const auto& v:parts) {
                    auto* target=item(r,c++);
                    if (!target || !(target->flags() & Qt::ItemIsEditable)) {warn("粘贴范围超出了可编辑区域");return;}
                    replacements.append(qMakePair(target,v.trimmed()));
                }
                ++r;
            }
            for (const auto& pair:replacements) pair.first->setText(pair.second);
            return;
        }
        QTableWidget::keyPressEvent(event);
    }
};
class Elements final:public Dialog {
    Document base,working;
    QComboBox *choice=combo(),*block=combo();
    QLabel *endpoints=plain(),*status=plain();
    Sheet* table=new Sheet;
    SignalTablePage* curves=nullptr;
    QPushButton* inputs=new QPushButton("输入量…");
    QPushButton* design=nullptr;
    QPushButton* apply=nullptr;
    QString group;
    int selected=-1,tab=-1;
    QJsonObject row;
    bool reading=false;
    void drawCell(int r,int c,const QString& value,bool edit=false,const QString& hint={}) {
        auto* item=new QTableWidgetItem(value);
        if (!edit) item->setFlags(item->flags()&~Qt::ItemIsEditable);
        if (!value.isEmpty()) item->setToolTip(value.toHtmlEscaped());
        if (!hint.isEmpty()) item->setToolTip((value+" "+hint).toHtmlEscaped());
        if (edit && group!="markerLoads") item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
        item->setData(Qt::UserRole,value);
        table->setItem(r,c,item);
    }
    void numeric(int r,int c,const QJsonValue& v,QString hint={}) {
        drawCell(r,c,QString::number(v.toDouble(),'g',15),true,hint);
    }
    bool readNumber(int r,int c,double& x) {
        auto* item=table->item(r,c);
        bool ok=false;
        const double v=item->text().trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(v)) {
            table->setCurrentCell(r,c);
            status->setText("请输入有限数值，可使用科学计数法");
            return false;
        }
        if (item->text()!=item->data(Qt::UserRole).toString()) x=v;
        return true;
    }
    void grid(int size,QStringList labels) {
        table->clear();table->setRowCount(size);table->setColumnCount(labels.size());
        for (int r=0;r<size;++r) table->setRowHidden(r,false);
        table->setHorizontalHeaderLabels(labels);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->horizontalHeader()->setMinimumSectionSize(58);
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    }
    void mark() {
        if (reading) return;
        apply->setEnabled(true);
        if (design) design->setEnabled(false);
        status->clear();
        explain();
    }
    void explain() {
        if (reading) return;
        if (group=="coordinateCouplings") {
            QVector<double> weights;
            QStringList names,units;
            for (int k=0;k<table->rowCount();++k) {
                const auto* item=table->item(k,3);
                if (!item) return;
                bool valid=false;
                const double x=item->text().trimmed().toDouble(&valid);
                if (!valid || !std::isfinite(x) || x==0.) {
                    endpoints->setText("请为各个运动副填写非零传动系数");return;
                }
                weights<<x;
                names<<table->item(k,0)->text()+"的"+table->item(k,1)->text();
                units<<table->item(k,2)->text();
            }
            if (weights.size()<2) return;
            QString expression=names.last()+" = ";
            for (int k=0;k+1<weights.size();++k) {
                const double ratio=-weights[k]/weights.last();
                if (!std::isfinite(ratio)) {endpoints->setText("请检查传动比例和单位");return;}
                if (k) expression+=ratio<0?" − ":" + ";
                else if (ratio<0) expression+="−";
                if (std::abs(ratio)!=1. || units.last()!=units[k]) {
                    expression+=QString::number(std::abs(ratio),'g',9);
                    if (units.last()!=units[k]) expression+=" "+units.last()+"/"+units[k];
                    expression+=" × ";
                }
                expression+=names[k];
            }
            endpoints->setText(expression);
            endpoints->setToolTip(expression.toHtmlEscaped());
            return;
        }
        if (group!="markerLoads") return;
        const int r=table->currentRow();
        const auto c=row["components"].toArray().at(r).toObject();
        const bool curve=c.contains("tableFunction");
        inputs->setText(curve?"查看曲线…":"输入量…");
        const bool editable=r>=0 && row[r<3?"hasForce":"hasTorque"].toBool() && (!row.value("singleForce").toBool() || r==2);
        inputs->setEnabled(editable);
        if (!editable) {status->clear();return;}
        QStringList vars;
        int n=0;
        for (const auto& v:c["inputs"].toArray()) {
            const auto m=v.toObject();
            const auto variable=m["variable"].toString();
            if (MotionOcc::NativeLoadDependencies::isLoad(variable)) {
                const auto source=working.entity("markerLoads",m["sourceId"].toInt(-1));
                vars<<QString("%1 = %2 (%3)　%4 · %5").arg(MotionOcc::NativeMeasuredExpression::symbol(n++),
                    quantities.value(measures.indexOf(variable)),inputUnit(variable),
                    source["name"].toString(),m["reaction"].toBool()?"反作用端":"作用端");
                continue;
            }
            const QString unit=inputUnit(variable);
            vars<<QString("%1 = %2 (%3)　%4 → %5").arg(MotionOcc::NativeMeasuredExpression::symbol(n++),
                quantities.value(measures.indexOf(variable)),unit,
                markerName(working,m["markerJId"].toInt(-1)),markerName(working,m["markerIId"].toInt(-1)));
        }
        if (curve) {
            const auto f=c["tableFunction"].toObject();
            const auto method=f["method"]=="Cubic"?QString("三次样条"):QString("Akima 插值");
            vars.prepend(method+"　横坐标 = "+f["abscissa"].toString()+"　层值 = "+f["level"].toString());
        }
        const auto full=vars.join("\n");
        status->setToolTip(full.toHtmlEscaped());
        if (vars.size()>2) vars=QStringList{vars.first(),QStringLiteral("共 %1 个测量值，选择输入量查看全部").arg(n)};
        status->setText(vars.isEmpty()?QStringLiteral("t 表示时间 (s)"):vars.join("\n"));
    }
    void showPage(int page) {
        reading=true;tab=page;status->clear();
        const bool force=group=="markerLoads";
        const bool curve=group=="splineTables";
        curves->setVisible(curve);table->setVisible(!curve);endpoints->setVisible(!curve);
        inputs->setVisible(force);
        block->setVisible(group=="matrixFields");
        if (curve) {
            curves->bind(row);
            reading=false;
            return;
        }
        if (group=="coordinateCouplings") {
            const auto terms=row.value("terms").toArray();
            grid(terms.size(),{"运动副","坐标","单位","传动系数","装配偏置"});
            table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
            for (int k=0;k<terms.size();++k) {
                const auto term=terms.at(k).toObject();
                const auto target=working.entity("joints",term["jointId"].toInt(-1));
                const bool angle=term["coordinate"]=="Rotation";
                drawCell(k,0,target["name"].toString());
                drawCell(k,1,angle?"转角":"位移");
                drawCell(k,2,angle?"rad":"mm");
                numeric(k,3,term["weight"],"按本行坐标的单位计算，负号决定方向");
                drawCell(k,4,QString::number(term["initial"].toDouble(),'g',10),false,
                         "原标记在装配位置的相对行程或转角，求解时满足上方的传动关系");
                table->item(k,4)->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            }
            table->setCurrentCell(0,3);
            reading=false;explain();return;
        }
        auto pair="作用端  "+markerName(working,row.value("markerIId").toInt(-1));
        if (group=="contacts") {
            pair="作用端  "+working.entity("bodies",row["actionBodyId"].toInt(-1))["name"].toString();
            pair+="　基端  "+working.entity("bodies",row["baseBodyId"].toInt(-1))["name"].toString();
        } else if (force) {
            pair+=QString(row.value("actionOnly").toBool()?"　参考端  ":"　反作用端  ")+working.entity("bodies",row["baseBodyId"].toInt(-1))["name"].toString();
            pair+="　分量坐标系  "+markerName(working,row.value("axisMarkerId").toInt(-1));
        } else pair+="　基端  "+markerName(working,row.value("markerJId").toInt(-1));
        endpoints->setText(pair);
        endpoints->setToolTip(pair.toHtmlEscaped());
        if (group=="contacts") {
            const int size=row.value("frictionLaw")=="SmoothCoulomb"?8:4;
            const QStringList units{"N/mmⁿ","—","N·s/mm","mm","—","—","mm/s","mm/s"};
            grid(size,{"接触参数","数值","单位"});
            table->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
            for (int r=0;r<size;++r) {
                drawCell(r,0,contactLabels[r]);
                numeric(r,1,row.value(contactFields[r]));
                drawCell(r,2,units[r]);
            }
            if (size>4 && !row.value("frictionEnabled").toBool())
                status->setText("当前接触的摩擦开关已关闭");
            table->setCurrentCell(0,1);
        } else if (force) {
            grid(6,{"分量","表达式","单位"});
            table->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
            for (int r=0;r<6;++r) {
                const bool single=row.value("singleForce").toBool();
                table->setRowHidden(r,single && r!=2);
                drawCell(r,0,single && r==2?(row.value("actionOnly").toBool()?"沿参考轴 Z":"沿两点连线"):componentNames[r]);
                const auto c=row["components"].toArray().at(r).toObject();
                if (c.contains("tableFunction")) {
                    const auto ref=c["tableFunction"].toObject()["tableId"].toInt(-1);
                    drawCell(r,1,"曲线　"+working.entity("splineTables",ref)["name"].toString());
                } else drawCell(r,1,c["expression"].toString(),row[r<3?"hasForce":"hasTorque"].toBool());
                drawCell(r,2,r<3?"N":"N·mm");
            }
            table->setCurrentCell(row.value("singleForce").toBool()?2:row["hasForce"].toBool()?0:3,1);
        } else if (tab==2) {
            grid(6,{"方向","参考值","单位","预载","单位"});
            for (int r=0;r<6;++r) {
                drawCell(r,0,columns[r]);numeric(r,1,row["reference"].toArray().at(r));
                drawCell(r,2,r<3?"mm":"rad");numeric(r,3,row["preload"].toArray().at(r));
                drawCell(r,4,r<3?"N":"N·mm");
            }
        } else if (tab==1 && row.contains("dampingRatioTime")) {
            grid(1,{"参数","数值","单位"});
            drawCell(0,0,"阻尼矩阵与刚度矩阵的比例");numeric(0,1,row["dampingRatioTime"]);drawCell(0,2,"s");
        } else {
            QStringList headings{"响应"};
            for (int c=0;c<6;++c) {
                auto unit=c<3?QString("mm"):QString("rad");
                if (page==1) unit+="/s";
                headings<<columns[c]+"\n"+unit;
            }
            grid(6,headings);
            const auto data=row[page?"dampingMatrix":"stiffnessMatrix"].toArray();
            for (int r=0;r<6;++r) {
                const QString unit=r<3?"N":"N·mm";
                drawCell(r,0,componentNames[r]+" ("+unit+")");
                for (int c=0;c<6;++c) {
                    const QString hint=unit+(page?"·s":"")+(c<3?"/mm":"/rad");
                    numeric(r,c+1,data.at(r*6+c),hint);
                }
            }
            table->setCurrentCell(0,1);
        }
        reading=false;
        explain();
    }
    void select(int index) {
        if (index<0) return;
        selected=index;
        group=choice->itemData(index).toString();
        const int id=choice->itemData(index,Qt::UserRole+1).toInt();
        row=working.entity(group,id);
        QSignalBlocker lock(block);
        block->setCurrentIndex(0);showPage(0);
    }
    bool flush() {
        if (selected<0) return true;
        auto edit=row;
        if (group=="splineTables") {
            if (!curves->flush(edit)) return false;
        } else if (group=="coordinateCouplings") {
            auto terms=edit.value("terms").toArray();
            for (int k=0;k<terms.size();++k) {
                auto term=terms.at(k).toObject();
                double c=term["weight"].toDouble();
                if (!readNumber(k,3,c)) return false;
                if (c==0.) {table->setCurrentCell(k,3);status->setText("传动系数不能为零");return false;}
                term["weight"]=c;terms[k]=term;
            }
            edit["terms"]=terms;
        } else if (group=="contacts") {
            for (int r=0;r<table->rowCount();++r) {
                double number=edit.value(contactFields[r]).toDouble();
                if (!readNumber(r,1,number)) return false;
                const bool positive=r==0 || r==1 || r==3 || r>=6;
                if (number<0. || (positive && number==0.)) {
                    table->setCurrentCell(r,1);
                    status->setText(contactLabels[r]+(positive?"应大于零":"不能为负"));return false;
                }
                edit[contactFields[r]]=number;
            }
            if (table->rowCount()==8 && edit["frictionVelocity"].toDouble()<=edit["stictionVelocity"].toDouble()) {
                table->setCurrentCell(7,1);
                status->setText("动摩擦过渡速度应大于静摩擦过渡速度");return false;
            }
        } else if (group=="markerLoads") {
            auto list=edit["components"].toArray();
            for (int r=0;r<6;++r) {
                auto c=list.at(r).toObject();
                if (c.contains("tableFunction")) continue;
                const auto text=table->item(r,1)->text().trimmed();
                QString compiled;
                const int n=c["inputs"].toArray().size();
                if ((text==c["expression"].toString() && !MotionOcc::NativeMeasuredExpression::valid(text,n)) ||
                    (text!=c["expression"].toString() && !compileFormula(text,1.,1.,compiled,nullptr,true,n))) {
                    table->setCurrentCell(r,1);
                    status->setText(componentNames[r]+" 的表达式或引用无效，请检查输入量");
                    return false;
                }
                if (!compiled.isEmpty()) c["expression"]=compiled;
                list[r]=c;
            }
            edit["components"]=list;
        } else if (tab==1 && edit.contains("dampingRatioTime")) {
            double x=edit.value("dampingRatioTime").toDouble();
            if (!readNumber(0,1,x)) return false;
            if (x<0.) {status->setText("阻尼比例不能为负");return false;}
            edit["dampingRatioTime"]=x;
        } else {
            const QStringList fields=tab==2?QStringList{"reference","preload"}:
                QStringList{tab==0?"stiffnessMatrix":"dampingMatrix"};
            for (const auto& key:fields) {
                auto array=edit[key].toArray();
                const int cols=tab==2?1:6;
                for (int r=0;r<6;++r) for (int c=0;c<cols;++c) {
                    double x=array.at(r*cols+c).toDouble();
                    if (!readNumber(r,c+(key=="preload"?3:1),x)) return false;
                    array[r*cols+c]=x;
                }
                edit[key]=array;
            }
        }
        row=edit;
        auto data=working.root["motionData"].toObject();
        auto items=data[group].toArray();
        for (int n=0;n<items.size();++n) {
            if (items.at(n).toObject()["id"]!=edit["id"]) continue;
            items[n]=edit;
            data[group]=items;
            working.root["motionData"]=data;
            MotionOcc::promoteMotionVersion(working.root,data);
            return true;
        }
        status->setText("当前元件已变化，请重新选择");return false;
    }
public:
    Elements(QWidget* parent,const Document& doc,bool variables,int firstTable):Dialog(parent),base(doc),working(doc) {
        setObjectName("mxImportedElements");
        const bool hasTables=!doc.collection("splineTables").isEmpty();
        setWindowTitle(!doc.collection("coordinateCouplings").isEmpty()?"导入参数 · 传动与载荷":hasTables?"导入参数 · 载荷与曲线":"导入参数 · 载荷与接触");
        setMinimumSize(520,445);resize(745,481);
        auto* layout=new QVBoxLayout;
        layout->setContentsMargins(16,14,16,14);
        auto* top=new QHBoxLayout;
        choice->setObjectName("mxElementChoice");
        block->setObjectName("mxElementBlock");
        inputs->setObjectName("mxElementInputs");
        status->setObjectName("mxElementStatus");
        block->addItems({"刚度矩阵","阻尼矩阵","参考值与预载"});
        block->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
        block->setFixedWidth(152);
        int start=0;
        for (const auto* family:{"markerLoads","matrixFields","contacts","splineTables","coordinateCouplings"}) {
            for (const auto& item:doc.collection(family)) {
                const auto obj=item.toObject();
                const bool contact=QString::fromLatin1(family)=="contacts";
                if (contact && obj.value("normalLaw")!="PowerStep") continue;
                const bool curve=QString::fromLatin1(family)=="splineTables";
                if (curve && obj["id"]==firstTable) start=choice->count();
                const auto prefix=QString::fromLatin1(family)=="coordinateCouplings"?"行程关联":curve?"插值曲线":contact?"接触":QString::fromLatin1(family)=="matrixFields"?"矩阵场力":"标记载荷";
                const auto name=obj["name"].toString();
                choice->addItem(name.startsWith(prefix)?name:QStringLiteral("%1　%2").arg(prefix,name),QString::fromLatin1(family));
                choice->setItemData(choice->count()-1,obj["id"].toInt(),Qt::UserRole+1);
            }
        }
        top->addWidget(new QLabel("元件"));top->addWidget(choice,1);
        top->addWidget(block);top->addWidget(inputs);
        layout->addLayout(top);
        layout->addWidget(endpoints);
        layout->addWidget(table,1);
        curves=new SignalTablePage(this,working,[this]{mark();},[this](const QString& message){status->setText(message);});
        layout->addWidget(curves,1);
        layout->addWidget(status);
        auto* buttons=new QDialogButtonBox;
        if (variables) {
            const auto ports=doc.root["modelMigration"].toObject()["ports"].toArray();
            design=buttons->addButton(ports.isEmpty()?"设计变量…":"输入与设计变量…",QDialogButtonBox::ActionRole);
            design->setObjectName("mxElementDesign");
            connect(design,&QPushButton::clicked,this,[this]{done(2);});
        }
        auto* reset=buttons->addButton("还原本次修改",QDialogButtonBox::ResetRole);
        apply=buttons->addButton("应用",QDialogButtonBox::AcceptRole);
        apply->setObjectName("mxApplyElements");apply->setEnabled(false);
        auto* close=buttons->addButton("取消",QDialogButtonBox::RejectRole);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(choice,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int i) {
            if (flush()) select(i);
            else {QSignalBlocker lock(choice);choice->setCurrentIndex(selected);}
        });
        connect(block,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int i) {
            if (flush()) showPage(i);
            else {QSignalBlocker lock(block);block->setCurrentIndex(tab);}
        });
        table->warn=[this](QString reason){status->setText(reason);};
        connect(table,&QTableWidget::cellChanged,this,[this]{mark();});
        connect(table,&QTableWidget::currentCellChanged,this,[this]{explain();});
        connect(inputs,&QPushButton::clicked,this,[this]{
            const auto n=table->currentRow();
            if (n<0 || n>=6 || group!="markerLoads") return;
            auto list=row["components"].toArray();
            auto c=list.at(n).toObject();
            if (c.contains("tableFunction")) {
                const auto id=c["tableFunction"].toObject()["tableId"].toInt(-1);
                for (int i=0;i<choice->count();++i)
                    if (choice->itemData(i)=="splineTables" && choice->itemData(i,Qt::UserRole+1).toInt()==id) {
                        choice->setCurrentIndex(i);break;
                    }
                return;
            }
            Arguments edit(this,working,c["inputs"].toArray(),table->item(n,0)->text());
            if (edit.exec()!=QDialog::Accepted || c["inputs"]==edit.result) return;
            c["inputs"]=edit.result;list[n]=c;row["components"]=list;
            mark();explain();
        });
        connect(reset,&QPushButton::clicked,this,[this]{
            working=base;select(selected);apply->setEnabled(false);
            if (design) design->setEnabled(true);
        });
        connect(apply,&QPushButton::clicked,this,[this]{
            if (!flush()) return;
            if (working.root==base.root) {status->setText("参数与当前模型一致");return;}
            QString error;
            if (!MotionOcc::validateNativeMotionDocument(working,error)) {status->setText(error);return;}
            accept();
        });
        layout->addWidget(buttons);
        setExternalLayout(layout,true);
        QSignalBlocker lock(choice);choice->setCurrentIndex(start);select(start);
    }
    Document resultDocument() const {return working;}
};
} // namespace

ElementChoice editElementParameters(QWidget* parent,Document& data,bool hasVariables,int firstTable)
{
    Elements edit(parent,data,hasVariables,firstTable);
    const auto code=edit.exec();
    if (code==2) return ElementChoice::Design;
    if (code!=QDialog::Accepted) return ElementChoice::Cancel;
    data=edit.resultDocument();
    return ElementChoice::Apply;
}
} // namespace MxMotionExt::Migration
