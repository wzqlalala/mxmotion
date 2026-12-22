#pragma execution_character_set("utf-8")
#include "TrialAircraftSystemsPreview.h"
#include "TrialAircraftDiagram.h"
#include "TrialPanels.h"
#include "MotionMeasurementPanels.h"
#include "UiMetrics.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include <QProgressBar>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <algorithm>
#include <map>
#include <set>

namespace MxMotionExt::Trial::Fleet {
namespace {
using Test=sys::Test;
using Assembly=sys::Assembly;
class Editor;
QPointer<Editor> opened;
int h(){return MxFunctions::UiMetrics::controlHeight();}
bool vehicle(Test t) {return t!=Test::Strut && t!=Test::Lower && t!=Test::Raise;}
bool ground(Test t){return vehicle(t) && t!=Test::Drop;}
bool powered(Test t){return t==Test::Raise || t==Test::Lower;}
QString pathWithExtension(QString path,const QString& ext) {
    if(path.isEmpty() || path.endsWith(ext,Qt::CaseInsensitive))return path;
    if(path.endsWith(".json",Qt::CaseInsensitive) && ext.endsWith(".json"))path.chop(5);
    return path+ext;
}
enum Page { Table=1,Fields,Axes };
struct Job {
    std::atomic_bool cancel{false};
    std::atomic_int index{0},total{1};
};
class Editor final:public Dialog {
    Model* model;
    QJsonValue original;
    QWidget* host;
    QComboBox *test,*leg,*wheels,*gas,*axis[2];
    QLineEdit *name,*values[2];
    QTreeWidget* tree;
    QSplitter* split;
    QTableWidget* table;
    Projection* preview;
    MxVehicleView::Diagram* diagram;
    QComboBox* diagramWheel;
    QWidget *pages,*gridTools,*axesPanel,*gearTools,*fileBar;
    QPushButton *insert,*erase,*fill,*run,*results,*apply,*ok,*cancel,*changeWheels,*gearLoad,*gearSave;
    QLabel *title,*message,*summary;
    QProgressBar* progress;
    QTimer* clock;
    Setup setup;
    std::map<Test,Setup> drafts;
    std::vector<const sys::Input*> fields;
    Grid data;
    QPointer<QDialog> view;
    Runs output;
    std::shared_ptr<Job> job;
    QString section="ports";
    int selected=0;
    bool loading=false,invalid=false,modified=false,obsolete=false;
    Page page=Table;
    Sheet sheet=Sheet::Ports;
    Assembly& a(){return setup.plane;}
    void status(const QString& text,bool error=false) {
        message->setText(text);message->setToolTip(text);
        auto p=palette();
        if(error)p.setColor(QPalette::WindowText,p.color(QPalette::Base).lightness()>120?QColor(170,49,37):QColor(255,156,130));
        message->setPalette(p);
    }
    bool fail(const QString& text){status(text,true);return false;}
    bool live() const {
        return activeMeasurementModel()==model && measurementDocument().root.value("aircraftSystem")==original;
    }
    bool valid() {
        if(invalid)return fail("原工程的航空装配格式无效，未覆盖工程数据。");
        if(obsolete || !live())return fail("当前工程或航空装配已改变，请关闭后重新打开。");
        return true;
    }
    void clearResults() {
        if(view)view->close();
        output.reset();results->setEnabled(false);
    }
    bool showsDiagram() const {return page==Fields && (section=="轮胎" || section=="道面");}
    void updateDiagram() {
        if(!showsDiagram())return;
        auto next=a();
        for(int i=0;i<int(fields.size());++i) {
            auto& f=*fields[size_t(i)];
            double raw=0;QString error;
            if(auto* combo=qobject_cast<QComboBox*>(table->cellWidget(i,1)))raw=combo->currentIndex();
            else {
                auto* item=table->item(i,1);
                if(!item || !numberSI(item->text(),f.key,f.unit,raw,error) || raw<f.minSI || raw>f.maxSI) {
                    diagram->invalid("请检查"+text(f.title)+"及单位。");return;
                }
            }
            f.set(next,raw);
        }
        if(section=="道面") {
            auto road=Air::deckProfile(next.common,int(next.settings.roadLane));
            if(!next.common.roadType)road.description=QString("附着比　左 %1　右 %2")
                .arg(next.settings.leftGrip).arg(next.settings.rightGrip);
            diagram->showRoad(std::move(road));
        } else {
            bool ok=false;
            const auto radius=diagramWheel->currentData().toDouble(&ok);
            if(!ok){diagram->invalid("请先布置机轮。");return;}
            diagram->showTire(Air::tireView(next.common,radius,next.test!=Test::Static));
        }
    }
    void dirty() {
        if(loading)return;
        if(output)status("参数已更改，请重新计算。");
        else status({});
        clearResults();modified=true;updateDiagram();
    }
    template<class F> QPushButton* button(const QString& caption,const char* key,F action) {
        auto* b=new QPushButton(caption);b->setObjectName(key);b->setAutoDefault(false);
        connect(b,&QPushButton::clicked,this,action);return b;
    }
    void editCell(int i,int j,const Header& d,const QVariant& value) {
        auto* item=new QTableWidgetItem;
        table->setItem(i,j,item);item->setData(Qt::UserRole,value);
        if(!d.labels.isEmpty()) {
            auto* box=new QComboBox;box->addItems(d.labels);box->setCurrentText(value.toString());
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->setObjectName("mxFleetChoice");
            table->setCellWidget(i,j,box);item->setFlags(item->flags()&~Qt::ItemIsEditable);
            connect(box,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,i,j,box]{
                dirty();
                if(loading)return;
                if(page==Fields || (sheet==Sheet::Legs && j==1 && (i==1 || i==2))) {
                    const int previous=table->item(i,j)->data(Qt::UserRole+2).toInt();
                    if(!collect()) {QSignalBlocker b(box);box->setCurrentIndex(previous);return;}
                    QTimer::singleShot(0,this,[this]{navigate(section);});
                }
            });
            item->setData(Qt::UserRole+2,box->currentIndex());
        } else {
            const QString s=d.numeric?d.display().format(value.toDouble(),13):value.toString();
            item->setText(s);item->setData(Qt::UserRole+1,s);
            if(d.numeric)item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
        }
    }
    void fixedCell(int row,int col,const QString& caption) {
        auto* item=new QTableWidgetItem(caption);
        item->setFlags(item->flags()&~Qt::ItemIsEditable);
        item->setToolTip(caption);
        if(col==2)item->setTextAlignment(Qt::AlignCenter);
        table->setItem(row,col,item);
    }
    bool readCell(int i,int j,const Header& d,QVariant& val,const std::string& key="") {
        const auto* item=table->item(i,j);
        if(!item)return fail("表格内容不完整。");
        if(auto* b=qobject_cast<QComboBox*>(table->cellWidget(i,j))) {val=b->currentText();return true;}
        if(item->text()==item->data(Qt::UserRole+1).toString()) {val=item->data(Qt::UserRole);return true;}
        if(!d.numeric) {
            val=item->text().trimmed();
            if(!val.toString().isEmpty())return true;
            table->setCurrentCell(i,j);return fail("名称不能为空。");
        }
        QString error;double v=0;
        if(!numberSI(item->text(),key.empty() && d.unit=="m"?"stroke_m":key,d.unit,v,error)) {
            table->setCurrentCell(i,j);
            return fail(d.label+"　"+error);
        }
        val=v;return true;
    }
    bool collectAxes(Setup& next) {
        next.axes.clear();
        size_t total=1;
        for(int j=0;j<2;++j) {
            if(axis[j]->currentIndex()<=0)continue;
            auto f=sys::input(axis[j]->currentData().toString().toStdString());
            if(!f || !sys::active(*f,next.plane))return fail("所选参数已不适用，请重新选择。");
            if(!next.axes.empty() && f->key==next.axes.front().field)return fail("请为两个方向选择不同的参数。");
            sys::Variation range;range.field=f->key;
            auto strings=values[j]->text().split(QRegularExpression("[,，;；\\n]"));
            std::set<double> once;
            for(const auto& str:strings) {
                double v=0;QString why;
                if(str.trimmed().isEmpty() || !numberSI(str,f->key,f->unit,v,why)) {
                    values[j]->setFocus();return fail(text(f->title)+"　"+(why.isEmpty()?"请填写取值。":why));
                }
                if(!once.insert(v).second)return fail(text(f->title)+" 存在重复取值。");
                range.valuesSI.push_back(v);
            }
            total*=range.valuesSI.size();
            if(total>32)return fail("最多可以组合三十二个工况。");
            next.axes.push_back(std::move(range));
        }
        return true;
    }
    bool collect() {
        if(loading)return true;
        if(!valid())return false;
        auto next=setup;
        auto& model=next.plane;
        model.name=name->text().trimmed().toStdString();
        if(model.name.empty())return fail("请填写方案名称。");
        QString why;
        if(page==Axes) {
            if(!collectAxes(next))return false;
        } else if(page==Fields) {
            for(int i=0;i<table->rowCount();++i) {
                auto& f=*fields.at(size_t(i));
                double v;
                if(f.choices) {
                    auto* box=qobject_cast<QComboBox*>(table->cellWidget(i,1));
                    v=box?box->currentIndex():-1;
                } else {
                    QVariant cell;
                    if(!readCell(i,1,{text(f.title),f.unit},cell,f.key))return false;
                    v=cell.toDouble();
                }
                if(v<f.minSI || v>f.maxSI) {
                    auto u=display(f.key,f.unit);
                    table->setCurrentCell(i,1);
                    return fail(text(f.title)+" 的允许范围为 "+u.format(f.minSI)+" 至 "+u.format(f.maxSI)+" "+u.label());
                }
                f.set(model,v);
            }
        } else {
            if(sheet==Sheet::Gas)model.strut.gas=sys::Gas(gas->currentIndex());
            if(sheet==Sheet::Legs) {
                auto entries=data.rows;
                auto& row=entries[selected];
                const auto previous=row[1].toString();
                for(int j=0;j<data.headers.size();++j) {
                    if(table->isRowHidden(j))continue;
                    if(!readCell(j,1,data.headers[j],row[j]))return false;
                }
                if(row[1].toString()!=previous) {
                    for(int j=0;j<entries.size();++j)
                        if(j!=selected && entries[j][1].toString()==row[1].toString())entries[j][1]=previous;
                }
                if(!updateGrid(model,sheet,selected,entries,why))return fail(why);
            } else {
                QVector<Row> rows;
                for(int i=0;i<table->rowCount();++i) {
                    Row row;
                    for(int j=0;j<table->columnCount();++j) {
                        QVariant value;if(!readCell(i,j,data.headers[j],value))return false;
                        row<<value;
                    }
                    rows<<row;
                }
                if(!updateGrid(model,sheet,selected,rows,why))return fail(why);
            }
        }
        if(auto e=sys::validateAssembly(model))return fail(text(e.message));
        if(page!=Axes) {
            auto& axes=next.axes;
            auto count=axes.size();
            axes.erase(std::remove_if(axes.begin(),axes.end(),[&](const sys::Variation& v){
                auto* f=sys::input(v.field);return !f || !sys::active(*f,model);
            }),axes.end());
            if(count!=axes.size())status("本工况不适用的批算参数已移除。");
        }
        setup=std::move(next);
        preview->bind(a(),selected);summarize();
        return true;
    }
    void summarize() {
        size_t count=1;
        for(auto& range:setup.axes)count*=range.valuesSI.size();
        run->setText(count==1?"计算":QString("计算 %1 个工况").arg(int(count)));
        summary->setText(text(sys::modelScope(a().test)));
    }
    QTreeWidgetItem* item(QTreeWidgetItem* parent,const QString& label,const QString& id,int code,Page kind) {
        auto* child=new QTreeWidgetItem(parent,QStringList{label});
        child->setData(0,Qt::UserRole,id);child->setData(0,Qt::UserRole+1,code);child->setData(0,Qt::UserRole+2,int(kind));
        return child;
    }
    void navigate(const QString& wanted) {
        loading=true;
        tree->clear();
        auto group=[&](const QString& label) {
            auto* parent=new QTreeWidgetItem(tree,QStringList{label});parent->setExpanded(true);
            parent->setFlags(parent->flags()&~Qt::ItemIsSelectable);
            auto f=parent->font(0);f.setBold(true);parent->setFont(0,f);return parent;
        };
        QTreeWidgetItem* first=nullptr;
        if(vehicle(a().test)) {
            auto* layout=group("装配");
            first=item(layout,"机身安装口","ports",int(Sheet::Ports),Table);
            item(layout,"起落架与连接","legs",int(Sheet::Legs),Table);
            item(layout,"独立机轮","wheels",int(Sheet::Wheels),Table);
            item(layout,"机身振型","modes",int(Sheet::Modes),Table);
            if(a().test!=Test::Static)item(layout,"操纵记录","controls",int(Sheet::Controls),Table);
        }
        QTreeWidgetItem* suspension=nullptr;
        if(!powered(a().test)) {
            suspension=group("支柱特性");
            auto* line=item(suspension,"气弹簧","gas",int(Sheet::Gas),Table);
            if(!first)first=line;
            if(a().test!=Test::Static)item(suspension,"计量孔特性","holes",int(Sheet::Holes),Table);
        }
        auto* inputs=group("试验参数");
        QSet<QString> used;
        const QStringList sub{"第二气室","计量针","液压节流","摩擦与止挡","油气支柱","卸压阀"};
        for(const auto& f:sys::inputs()) {
            if(!sys::active(f,a()))continue;
            const auto id=text(f.group);
            if(used.contains(id))continue;
            auto* entry=item(suspension && sub.contains(id)?suspension:inputs,id,id,0,Fields);
            used.insert(id);if(!first)first=entry;
        }
        auto* studies=group("参数研究");
        item(studies,"工况组合","axes",0,Axes);
        QTreeWidgetItem* target=first;
        for(QTreeWidgetItemIterator it(tree);*it;++it) {
            if(!wanted.isEmpty() && (*it)->data(0,Qt::UserRole).toString()==wanted){target=*it;break;}
        }
        tree->setCurrentItem(target);tree->scrollToItem(target);showPage(target);
        loading=false;
    }

    void showPage(QTreeWidgetItem* node) {
        if(!node || !node->parent())return;
        const bool previous=loading;loading=true;
        section=node->data(0,Qt::UserRole).toString();
        page=Page(node->data(0,Qt::UserRole+2).toInt());
        sheet=Sheet(node->data(0,Qt::UserRole+1).toInt());
        title->setText(node->text(0));
        const bool gear=page==Table && (sheet==Sheet::Legs || sheet==Sheet::Wheels);
        const bool previewing=gear || (page==Table && sheet==Sheet::Ports);
        preview->setVisible(previewing);
        diagram->setVisible(showsDiagram());
        diagramWheel->setVisible(page==Fields && section=="轮胎");
        if(page==Fields && section=="轮胎") {
            const auto name=diagramWheel->currentText();
            diagramWheel->clear();
            for(const auto& g:a().gears)for(const auto& w:g.wheels)
                diagramWheel->addItem(text(g.name)+" · "+text(w.name),w.radius_m);
            if(diagramWheel->findText(name)>=0)diagramWheel->setCurrentText(name);
        }
        axesPanel->setVisible(page==Axes);
        pages->setVisible(page!=Axes);
        gridTools->setVisible(page==Table);
        gearTools->setVisible(gear);
        gas->setVisible(page==Table && sheet==Sheet::Gas);
        wheels->setVisible(sheet==Sheet::Wheels);changeWheels->setVisible(sheet==Sheet::Wheels);
        gearSave->setVisible(sheet==Sheet::Legs);gearLoad->setVisible(sheet==Sheet::Legs);
        const bool canAdd=page==Table && !gear && (sheet!=Sheet::Ports || a().test!=Test::Drop);
        insert->setVisible(canAdd);erase->setVisible(canAdd);
        insert->setText(sheet==Sheet::Ports?"添加起落架":"添加行");
        erase->setText(sheet==Sheet::Ports?"移除起落架":"删除行");
        fill->setVisible(sheet==Sheet::Holes || sheet==Sheet::Gas || sheet==Sheet::Controls);
        fill->setText(sheet==Sheet::Gas?"生成参考曲线":sheet==Sheet::Holes?"使用五点数据":"清空表格");
        table->setRowCount(0);table->clear();table->horizontalHeader()->setStretchLastSection(false);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        fields.clear();
        selected=std::max(0,std::min(int(a().gears.size())-1,selected));
        if(previewing)preview->bind(a(),selected);
        if(gear) {
            leg->clear();
            for(auto& g:a().gears)leg->addItem(text(g.name));
            leg->setCurrentIndex(selected);
            wheels->setCurrentIndex(wheels->findData(int(a().gears[size_t(selected)].wheels.size())));
        }
        if(page==Axes) {
            for(int j=0;j<2;++j) {
                axis[j]->clear();axis[j]->addItem("未选择");
                for(const auto& f:sys::inputs()) if(!f.choices && sys::active(f,a()))
                    axis[j]->addItem(header(text(f.title),display(f.key,f.unit)),text(f.key));
                values[j]->clear();
                if(j<int(setup.axes.size())) {
                    const auto& entry=setup.axes[size_t(j)];
                    auto* f=sys::input(entry.field);
                    axis[j]->setCurrentIndex(axis[j]->findData(text(entry.field)));
                    QStringList list;for(double v:entry.valuesSI)list<<display(f->key,f->unit).format(v,15);
                    values[j]->setText(list.join(", "));
                }
                values[j]->setEnabled(axis[j]->currentIndex()>0);
            }
            updateCount();
        } else if(page==Fields || sheet==Sheet::Legs) {
            table->setColumnCount(3);table->setHorizontalHeaderLabels({"参数","数值","单位"});
            if(page==Fields) {
                for(const auto& f:sys::inputs()) if(text(f.group)==section && sys::active(f,a()))fields.push_back(&f);
                table->setRowCount(int(fields.size()));
                for(int j=0;j<int(fields.size());++j) {
                    const auto& f=*fields[size_t(j)];
                    auto u=display(f.key,f.unit);fixedCell(j,0,text(f.title));
                    fixedCell(j,2,u.label());const double raw=f.read(a());
                    if(f.choices) {
                        auto list=labelsFor(f);
                        editCell(j,1,{text(f.title),"",false,list},list.value(int(raw)));
                    } else {
                        auto* item=new QTableWidgetItem(u.format(raw,13));
                        item->setData(Qt::UserRole,raw);item->setData(Qt::UserRole+1,item->text());
                        item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                        item->setToolTip(u.format(f.minSI)+" 至 "+u.format(f.maxSI)+" "+u.label());
                        table->setItem(j,1,item);
                    }
                }
            } else {
                data=grid(a(),sheet,selected);
                table->setRowCount(data.headers.size());
                auto style=a().gears[size_t(selected)].style;
                for(int j=0;j<data.headers.size();++j) {
                    auto& d=data.headers[j];
                    fixedCell(j,0,d.label);fixedCell(j,2,d.display().label());
                    editCell(j,1,d,data.rows[selected][j]);
                    table->setRowHidden(j,((j==6 || j==7) && style!=sys::Style::Trailing) ||
                                          (j==8 && style!=sys::Style::Tripod));
                }
                table->item(1,0)->setToolTip("更换已占用的安装口时，两套起落架交换连接。");
            }
            table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
            table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
            table->setColumnWidth(2,5*h());
        } else {
            data=grid(a(),sheet,selected);
            QStringList headerLabels;
            for(auto& f:data.headers)headerLabels<<f.title();
            table->setColumnCount(data.headers.size());table->setHorizontalHeaderLabels(headerLabels);
            for(const auto& row:data.rows)append(row);
            gas->setCurrentIndex(int(a().strut.gas));
            if(table->columnCount()<=5)table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            else {
                for(int i=0;i<headerLabels.size();++i) {
                    const int size=fontMetrics().horizontalAdvance(headerLabels[i])+h();
                    table->setColumnWidth(i,std::max(i==0?4*h():3*h(),size));
                }
                table->horizontalHeader()->setStretchLastSection(true);
            }
            if(table->rowCount())table->setCurrentCell(0,0);
        }
        if(previewing)split->setSizes({8*h(),0,10*h()});
        if(showsDiagram()){split->setSizes({0,7*h(),11*h()});updateDiagram();}
        summarize();loading=previous;
    }
    void append(const Row& row) {
        const int i=table->rowCount();
        table->insertRow(i);
        for(int j=0;j<data.headers.size();++j)editCell(i,j,data.headers[j],row.value(j));
    }
    void updateCount() {
        int count=1;
        for(int j=0;j<2;++j) if(axis[j]->currentIndex()>0)
            count*=values[j]->text().split(QRegularExpression("[,，;；\\n]")).size();
        auto* total=axesPanel->findChild<QLabel*>("mxFleetCount");
        total->setText(QString("组合工况　%1").arg(count));
    }
    void changeLeg(int index) {
        if(loading || index<0 || index==selected || index>=int(a().gears.size()))return;
        if(!collect()){QSignalBlocker hold(leg);leg->setCurrentIndex(selected);return;}
        selected=index;showPage(tree->currentItem());
    }
    void resizeGroup(bool add) {
        int row=table->currentRow();
        if(!collect())return;
        if(add) {
            if(a().ports.size()>=12){fail("最多允许十二个安装口。");return;}
            bool ok=false;
            const QString title=QInputDialog::getText(this,"添加起落架","安装口名称",QLineEdit::Normal,{},&ok).trimmed();
            if(!ok || title.isEmpty())return;
            auto socket=title.toStdString(),label=socket+"起落架";
            auto next=a();
            auto pt=next.ports.back().at;
            pt.x_m-=1.5;
            next.ports.push_back({socket,pt});next.gears.push_back(sys::layout(label,socket,sys::Style::Post,2));
            for(auto& shape:next.modes)shape.shape.push_back(0);
            if(auto e=sys::validateAssembly(next)){fail(text(e.message));return;}
            a()=std::move(next);row=int(a().ports.size())-1;
            selected=int(a().gears.size())-1;
        } else {
            if(row<0 || a().ports.size()<=3){fail("整机至少需要三个不共线的安装口。");return;}
            auto next=a();
            const auto socket=next.ports[size_t(row)].name;
            next.ports.erase(next.ports.begin()+row);
            for(auto& shape:next.modes)shape.shape.erase(shape.shape.begin()+row);
            auto which=std::find_if(next.gears.begin(),next.gears.end(),[&](auto& v){return v.socket==socket;});
            if(which==next.gears.end())return;
            next.gears.erase(which);
            if(auto e=sys::validateAssembly(next)){fail(text(e.message));return;}
            a()=std::move(next);selected=0;row=0;
        }
        dirty();showPage(tree->currentItem());table->setCurrentCell(row,0);
    }
    void changeRows(bool add) {
        if(sheet==Sheet::Ports){resizeGroup(add);return;}
        if(!add) {
            auto row=table->currentRow();if(row>=0){table->removeRow(row);dirty();}
            return;
        }
        const int count=table->rowCount();
        if(count>=(sheet==Sheet::Modes?12:sheet==Sheet::Controls?4096:512)){fail("已达到此表允许的行数。");return;}
        Row row;
        if(sheet==Sheet::Modes) {
            row={QString("弯曲模态 %1").arg(count+1),5200.,7.,.05};
            for(const auto& p:a().ports)row<<(p.at.x_m>0?0.:1.);
        } else if(sheet==Sheet::Controls) {
            row={count?table->item(count-1,0)->text().toDouble()+.5:0.,0.,0.,0.,0.,0.,0.};
        } else {
            double pos=count?table->item(count-1,0)->text().toDouble()*.001+.05:0.;
            row={pos,sheet==Sheet::Gas?30000.:a().common.hole0_m2};
        }
        loading=true;append(row);loading=false;dirty();table->setCurrentCell(count,0);table->scrollToBottom();
    }
    void generate() {
        if(sheet==Sheet::Controls){table->setRowCount(0);dirty();return;}
        if(sheet==Sheet::Holes) {
            table->setRowCount(0);dirty();
            if(collect()) {navigate("计量针");status("已恢复等行程五点计量孔。");}
            return;
        }
        auto o=a().strut;
        if(o.gas==sys::Gas::Measured)o.gas=sys::Gas::Single;
        if(auto e=sys::validateOleo(a().common,o)){fail(text(e.message));return;}
        loading=true;table->setRowCount(0);
        for(int i=0;i<=10;++i) {
            double x=i*a().common.maxStroke_m/10;
            append({x,sys::evaluate(a().common,o,x,0).force.gas_N});
        }
        gas->setCurrentIndex(int(sys::Gas::Measured));
        loading=false;dirty();
        status("已按当前气室参数生成静态参考点，可编辑或替换为实测值。");
    }
    void arrange() {
        if(!collect())return;
        auto& old=a().gears.at(size_t(selected));
        int n=wheels->currentData().toInt();if(n<=0)return;
        if(n==int(old.wheels.size()))return;
        auto next=old;
        double dx=std::max(1.05,2.25*old.wheels[0].radius_m),dy=std::max(.7,1.35*old.wheels[0].radius_m);
        auto layout=sys::layout(old.name,old.socket,old.style,n,dx,dy);
        next.wheels=layout.wheels;
        double inertia=old.pitchI_kgm2;
        for(auto& w:old.wheels)inertia-=w.mass_kg*w.at.x_m*w.at.x_m;
        if(inertia<=0)inertia=old.pitchI_kgm2;
        for(size_t i=0;i<next.wheels.size();++i) {
            auto& w=next.wheels[i];auto where=w.at;auto label=w.name;
            w=old.wheels[i%old.wheels.size()];w.at=where;w.name=label;
            inertia+=w.mass_kg*where.x_m*where.x_m;
        }
        next.pitchI_kgm2=inertia;
        old=std::move(next);dirty();showPage(tree->currentItem());
        status("已按轮径布置，轮心相对于轮架俯仰轴。");
    }
    void component(bool write) {
        if(!collect())return;
        const QString filter="起落架模板 (*.airgear.json)";
        auto path=write?QFileDialog::getSaveFileName(this,"保存起落架模板",{},filter,nullptr,QFileDialog::DontUseNativeDialog):
                         QFileDialog::getOpenFileName(this,"套用起落架模板",folder(),filter,nullptr,QFileDialog::DontUseNativeDialog);
        if(path.isEmpty())return;
        auto& g=a().gears.at(size_t(selected));QString error;
        if(write) {
            path=pathWithExtension(path,".airgear.json");
            if(!saveGear(path,g,error)){fail(error);return;}
            status("已保存 "+path);
        } else {
            sys::Gear loaded;
            if(!loadGear(path,loaded,error)){fail(error);return;}
            auto next=a();loaded.name=g.name;loaded.socket=g.socket;next.gears[size_t(selected)]=loaded;
            if(auto e=sys::validateAssembly(next)){fail(text(e.message));return;}
            a()=std::move(next);dirty();showPage(tree->currentItem());
            status("已套用模板，保留本机安装口与起落架名称。");
        }
    }
    void tableFile(bool write) {
        if((write && !collect()) || !valid())return;
        const QString filter="数据表 (*.csv)";
        auto path=write?QFileDialog::getSaveFileName(this,"导出参数表",{},filter,nullptr,QFileDialog::DontUseNativeDialog):
                        QFileDialog::getOpenFileName(this,"导入参数表",folder(),filter,nullptr,QFileDialog::DontUseNativeDialog);
        if(path.isEmpty())return;
        QString error;
        if(write) {
            path=pathWithExtension(path,".csv");
            if(!writeTable(path,a(),sheet,error,selected)){fail(error);return;}
            status("已导出 "+path);
        } else {
            auto next=a();
            if(sheet==Sheet::Gas)next.strut.gas=sys::Gas::Measured;
            if(!readTable(path,next,sheet,error,selected)){fail(error);return;}
            a()=std::move(next);dirty();navigate(section);status("已导入 "+QFileInfo(path).fileName());
        }
    }

    void loadSetup(Setup next,const QString& home={}) {
        clearResults();loading=true;
        setup=std::move(next);
        name->setText(text(a().name));test->setCurrentIndex(test->findData(int(a().test)));
        selected=0;modified=false;status({});
        navigate(home.isEmpty()?powered(a().test)?"双腔作动筒":a().test==Test::Strut?"支柱示功":"ports":home);
    }
    void chooseTest(Test t,const QString& home={}) {
        if(loading || job)return;
        const auto old=a().test;
        if(!collect()){QSignalBlocker hold(test);test->setCurrentIndex(test->findData(int(old)));return;}
        drafts[old]=setup;
        auto existing=drafts.find(t);
        if(existing!=drafts.end()){loadSetup(existing->second,home);return;}
        Setup next;next.plane=sys::example(t);
        auto& dest=next.plane;
        if(ground(t) && ground(old)) {
            dest.ports=a().ports;dest.gears=a().gears;dest.modes=a().modes;
            for(const auto& f:sys::inputs()) {
                const auto label=text(f.group);
                if(label=="机体" || label=="惯性" || label=="轮胎" || label=="机身弹性" ||
                   label=="转向支柱" || label=="摆振参数")f.set(dest,f.read(a()));
            }
        }
        if(!powered(t) && !powered(old)) {
            dest.strut=a().strut;
            for(auto& f:sys::inputs()) {
                const auto group=text(f.group);
                if(group=="液压节流" || group=="计量针" || group=="摩擦与止挡" || group=="油气支柱")
                    f.set(dest,f.read(a()));
            }
            if(t==Test::Strut)dest.settings.benchStroke_m=std::min(dest.settings.benchStroke_m,dest.common.maxStroke_m);
        }
        if(powered(t) && powered(old)) {
            dest.common=a().common;dest.settings=a().settings;
        }
        loadSetup(std::move(next),home);
        if(auto e=sys::validateAssembly(a()))status(text(e.message),true);
    }
    void reset() {
        auto t=a().test;
        if(modified && QMessageBox::question(this,"恢复示例","恢复当前工况的示例参数和装配？未保存的编辑将丢失。",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        Setup next;next.plane=sys::example(t);drafts.erase(t);loadSetup(std::move(next));
    }
    void planFile(bool write) {
        if(write && !collect())return;
        const QString filter="航空装配 (*.airsystem.json)";
        auto path=write?QFileDialog::getSaveFileName(this,"另存航空装配",{},filter,nullptr,QFileDialog::DontUseNativeDialog):
                        QFileDialog::getOpenFileName(this,"打开航空装配",folder(),filter,nullptr,QFileDialog::DontUseNativeDialog);
        if(path.isEmpty())return;
        QString error;
        if(write) {
            path=pathWithExtension(path,".airsystem.json");
            if(!setup.save(path,error)){fail(error);return;}
            modified=false;status("已保存 "+path);
        } else {
            Setup incoming;
            if(!incoming.load(path,error)){fail(error);return;}
            drafts.clear();loadSetup(std::move(incoming));
            status("已载入 "+QFileInfo(path).fileName());
        }
    }
    void saveProject(bool closeAfter) {
        if(job || !collect())return;
        auto doc=measurementDocument();
        auto next=setup.encode();Setup verify;QString error;
        if(!Setup::read(next,verify,error)){fail(error);return;}
        if(next!=original.toObject()) {
            doc.root["aircraftSystem"]=next;
            QPointer<Editor> self(this);
            commitTrialEdit(model,doc,"航空装配");
            if(!self)return;
            original=next;
        }
        modified=false;
        if(closeAfter)close();else status("航空装配已应用。");
    }
    void busy(bool active) {
        fileBar->setEnabled(!active);tree->setEnabled(!active);host->setEnabled(!active);
        apply->setEnabled(!active);ok->setEnabled(!active);cancel->setText(active?"停止计算":"取消");
        run->setEnabled(!active);progress->setVisible(active);
        results->setEnabled(!active && output && !output->batch.cases.empty());
    }
    void inspectResult() {
        if(!valid() || !output || output->batch.cases.empty())return;
        if(view) {view->show();view->raise();return;}
        view=inspect(this,output);
    }
    void start() {
        if(job || !collect())return;
        auto snapshot=setup;
        clearResults();auto task=std::make_shared<Job>();job=task;
        busy(true);status("正在计算…");progress->setRange(0,0);
        auto* worker=new QFutureWatcher<Runs>(this);
        connect(worker,&QFutureWatcher<Runs>::finished,this,[this,worker,task]{
            auto response=worker->result();worker->deleteLater();
            if(job!=task)return;
            job.reset();busy(false);
            if(!valid())return;
            if(!response){fail("计算未返回有效数据。");return;}
            if(response->batch.issue){fail(text(response->batch.issue.message));return;}
            output=response;
            const auto& batch=output->batch;
            int good=0;for(auto& c:batch.cases)if(c.data.complete)++good;
            if(batch.cancelled)status(QString("已取消，保留 %1 个已完成工况。").arg(good));
            else if(batch.cases.size()==1 && good==0)fail(text(batch.cases.front().data.issue.message));
            else status(QString("完成 %1 / %2 个工况").arg(good).arg(int(batch.cases.size())),good!=int(batch.cases.size()));
            results->setEnabled(!batch.cases.empty());
            if(!batch.cancelled && !batch.cases.empty())inspectResult();
        });
        worker->setFuture(QtConcurrent::run([snapshot,task]()->Runs {
            try {
                auto answer=std::make_shared<TrialSet>();answer->setup=snapshot;
                answer->batch=sys::sweep(snapshot.plane,snapshot.axes,[task]{return task->cancel.load();},
                    [task](int i,int n){task->index=i;task->total=n;});
                return answer;
            } catch(...) {return {};}
        }));
    }
    void closeEvent(QCloseEvent* event) override {
        if(job)job->cancel=true;
        if(view)view->close();
        if(opened==this)opened=nullptr;
        Dialog::closeEvent(event);
    }
    QWidget* makeAxes() {
        auto* area=new QWidget;
        auto* v=new QVBoxLayout(area);v->setContentsMargins(0,h()/3,0,0);
        auto* form=new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        for(int j=0;j<2;++j) {
            axis[j]=new QComboBox;axis[j]->setObjectName(QString("mxFleetAxis%1").arg(j));
            values[j]=new QLineEdit;values[j]->setObjectName(QString("mxFleetValues%1").arg(j));
            values[j]->setPlaceholderText("多个数值用逗号分开，可带单位");
            form->addRow(j==0?"第一参数":"第二参数",axis[j]);
            form->addRow("取值",values[j]);
            connect(axis[j],qOverload<int>(&QComboBox::currentIndexChanged),this,[this,j](int i) {
                if(loading)return;
                values[j]->setEnabled(i>0);values[j]->clear();
                if(const auto* f=sys::input(axis[j]->currentData().toString().toStdString()))
                    values[j]->setText(display(f->key,f->unit).format(f->read(a()),13));
                dirty();updateCount();
            });
            connect(values[j],&QLineEdit::textChanged,this,[this]{if(!loading){dirty();updateCount();}});
        }
        v->addLayout(form);
        auto* count=new QLabel;count->setObjectName("mxFleetCount");v->addWidget(count);
        v->addStretch(1);
        return area;
    }
  public:
    explicit Editor(Context& ctx):Dialog(ctx.parent->window()),model(ctx.model),original(ctx.doc.root.value("aircraftSystem")) {
        setObjectName("mxFleetEditor");setWindowTitle("航空装配与试验");setAttribute(Qt::WA_DeleteOnClose);setModal(false);
        auto* panel=new QWidget;auto* v=new QVBoxLayout(panel);
        fileBar=new QWidget;auto* bar=new QHBoxLayout(fileBar);bar->setContentsMargins(0,0,0,0);
        bar->addWidget(new QLabel("工况"));test=new QComboBox;test->setObjectName("mxFleetTest");
        for(int i=0;i<=int(Test::Strut);++i)test->addItem(text(sys::title(Test(i))),i);
        bar->addWidget(test);name=new QLineEdit;name->setMinimumWidth(3*h());name->setObjectName("mxFleetName");
        bar->addWidget(new QLabel("方案"));bar->addWidget(name,1);
        bar->addWidget(button("打开方案","mxFleetOpen",[this]{planFile(false);}));
        bar->addWidget(button("另存方案","mxFleetSave",[this]{planFile(true);}));
        bar->addWidget(button("恢复示例","mxFleetReset",[this]{reset();}));
        v->addWidget(fileBar);
        auto* body=new QSplitter;body->setChildrenCollapsible(false);v->addWidget(body,1);
        tree=new QTreeWidget;tree->setObjectName("mxFleetTree");
        tree->setHeaderHidden(true);tree->setUniformRowHeights(true);tree->setIndentation(h()*2/3);
        tree->setMinimumWidth(5*h());body->addWidget(tree);
        host=new QWidget;body->addWidget(host);
        auto* main=new QVBoxLayout(host);main->setContentsMargins(h()/4,0,0,0);
        auto* headline=new QHBoxLayout;
        title=new QLabel;auto bold=title->font();bold.setBold(true);title->setFont(bold);
        headline->addWidget(title);
        gas=new QComboBox;gas->setObjectName("mxFleetGas");
        for(int i=0;i<3;++i)gas->addItem(gasTitle(sys::Gas(i)));
        headline->addWidget(gas);headline->addStretch(1);
        gearTools=new QWidget;auto* tools=new QHBoxLayout(gearTools);tools->setContentsMargins(0,0,0,0);
        leg=new QComboBox;leg->setObjectName("mxFleetGear");leg->setMinimumWidth(5*h());leg->setMaximumWidth(11*h());
        leg->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        tools->addWidget(leg);
        gearSave=button("保存模板","mxFleetSaveGear",[this]{component(true);});
        gearLoad=button("套用模板","mxFleetLoadGear",[this]{component(false);});
        tools->addWidget(gearLoad);tools->addWidget(gearSave);
        wheels=new QComboBox;wheels->setObjectName("mxFleetWheelCount");
        for(int n:{1,2,4,6})wheels->addItem(n==1?"单轮":n==2?"双轮":n==4?"四轮":"六轮",n);
        tools->addWidget(wheels);
        changeWheels=button("重排轮组","mxFleetArrange",[this]{arrange();});tools->addWidget(changeWheels);
        diagramWheel=new QComboBox;diagramWheel->setObjectName("mxFleetDiagramWheel");
        diagramWheel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        diagramWheel->setMinimumWidth(9*h());diagramWheel->setMaximumWidth(15*h());
        diagramWheel->setToolTip("切换图示机轮。自由半径在独立机轮页设置。");
        connect(diagramWheel,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{if(!loading)updateDiagram();});
        headline->addWidget(diagramWheel);
        headline->addWidget(gearTools);main->addLayout(headline);
        split=new QSplitter(Qt::Vertical);main->addWidget(split,1);
        preview=new Projection;preview->setObjectName("mxFleetProjection");split->addWidget(preview);
        diagram=new MxVehicleView::Diagram(h(),true);diagram->setObjectName("mxFleetDiagram");
        split->addWidget(diagram);
        pages=new QWidget;auto* gridLayout=new QVBoxLayout(pages);gridLayout->setContentsMargins(0,0,0,0);
        split->addWidget(pages);
        table=new QTableWidget;table->setObjectName("mxFleetTable");
        table->verticalHeader()->setDefaultSectionSize(h()+h()/6);
        table->verticalHeader()->hide();table->setAlternatingRowColors(true);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::DoubleClicked|QAbstractItemView::EditKeyPressed|
                               QAbstractItemView::SelectedClicked|QAbstractItemView::AnyKeyPressed);
        table->setMinimumHeight(4*h());table->setTabKeyNavigation(true);
        gridLayout->addWidget(table,1);
        gridTools=new QWidget;auto* controls=new QHBoxLayout(gridTools);controls->setContentsMargins(0,0,0,0);
        insert=button("添加行","mxFleetAdd",[this]{changeRows(true);});
        erase=button("删除行","mxFleetRemove",[this]{changeRows(false);});
        fill=button("生成参考曲线","mxFleetFill",[this]{generate();});
        controls->addWidget(insert);controls->addWidget(erase);controls->addWidget(fill);controls->addStretch(1);
        controls->addWidget(button("导入表格","mxFleetReadTable",[this]{tableFile(false);}));
        controls->addWidget(button("导出表格","mxFleetWriteTable",[this]{tableFile(true);}));
        gridLayout->addWidget(gridTools);
        axesPanel=makeAxes();split->addWidget(axesPanel);split->setChildrenCollapsible(false);
        summary=new QLabel;summary->setWordWrap(true);summary->setObjectName("mxFleetSummary");main->addWidget(summary);
        message=new QLabel;message->setWordWrap(true);message->setObjectName("mxFleetStatus");message->setMinimumWidth(0);
        auto* footer=new QHBoxLayout;footer->addWidget(message,1);
        progress=new QProgressBar;progress->setMaximumWidth(5*h());progress->hide();footer->addWidget(progress);
        run=button("计算","mxFleetRun",[this]{start();});
        results=button("查看结果","mxFleetSee",[this]{inspectResult();});
        ok=button("确定","mxFleetOk",[this]{saveProject(true);});
        apply=button("应用","mxFleetApply",[this]{saveProject(false);});
        cancel=button("取消","mxFleetCancel",[this]{if(job){job->cancel=true;status("正在停止计算…");}else close();});
        for(auto* b:{run,results,ok,apply,cancel})footer->addWidget(b);
        v->addLayout(footer);
        connect(test,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(!loading && i>=0)chooseTest(Test(test->itemData(i).toInt()));});
        connect(leg,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){changeLeg(i);});
        connect(gas,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{dirty();});
        connect(name,&QLineEdit::textEdited,this,[this]{dirty();});
        connect(table,&QTableWidget::itemChanged,this,[this]{dirty();});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int row,int,int,int) {
            if(loading || row<0 || page!=Table || sheet!=Sheet::Ports || row>=int(a().ports.size()))return;
            for(size_t i=0;i<a().gears.size();++i)if(a().gears[i].socket==a().ports[size_t(row)].name) {
                selected=int(i);preview->bind(a(),selected);break;
            }
        });
        connect(tree,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* next,QTreeWidgetItem* prior){
            if(loading || !next || !next->parent())return;
            if(!collect()){QSignalBlocker hold(tree);tree->setCurrentItem(prior);return;}
            const auto id=next->data(0,Qt::UserRole).toString();
            if(sheet==Sheet::Gas || sheet==Sheet::Holes || page==Fields) {
                QTimer::singleShot(0,this,[this,id]{if(!job)navigate(id);});
            } else showPage(next);
        });
        preview->onSelect=[this](int k){
            if(page!=Table)return;
            if(sheet==Sheet::Ports) {
                for(size_t i=0;i<a().ports.size();++i)if(a().gears[size_t(k)].socket==a().ports[i].name)
                    table->setCurrentCell(int(i),0);
            } else leg->setCurrentIndex(k);
        };
        setContentWidget(panel);
        const auto* parent=ctx.parent->window();
        QRect bounds(parent->mapToGlobal({}),parent->size());
        resize(std::min(bounds.width()-h(),42*h()),std::min(bounds.height()-h(),27*h()));
        body->setSizes({8*h(),33*h()});move(bounds.center()-QPoint(width()/2,height()/2));
        Setup current;QString error;
        if(!original.isUndefined() && !Setup::read(original.toObject(),current,error))invalid=true;
        loadSetup(std::move(current));
        if(invalid)status(error,true);
        clock=new QTimer(this);clock->setInterval(180);
        connect(clock,&QTimer::timeout,this,[this]{
            if(!live() && !obsolete) {
                obsolete=true;if(job)job->cancel=true;clearResults();
                status("工程或装配已更改，请重新打开。",true);
            }
            if(job && job->total>1){progress->setRange(0,job->total);progress->setValue(job->index);}
        });
        clock->start();
    }
    ~Editor() override {if(job)job->cancel=true;}
    bool owns(Model* owner) const {return model==owner && !obsolete && live();}
    void openPage(const QString& key) {
        if(!invalid && !job) {
            if(key=="batch" && collect())navigate("axes");
            else if(key=="flight")chooseTest(a().test==Test::Deck?Test::Deck:Test::Flight,"controls");
            else if(key=="lower")chooseTest(a().test==Test::Raise?Test::Raise:Test::Lower,"双腔作动筒");
        }
        show();raise();
    }
};
}  // namespace
void open(Context& ctx,const QString& key) {
    if(opened && !opened->owns(ctx.model))opened->close();
    if(!opened)opened=new Editor(ctx);
    if(opened)opened->openPage(key);
}
}  // namespace MxMotionExt::Trial::Fleet

namespace MxMotionExt::Trial {
void openAircraftSystems(Context& ctx,const QString& command){Fleet::open(ctx,command);}
}  // namespace MxMotionExt::Trial
