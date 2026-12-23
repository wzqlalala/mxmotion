#include "MotionSignalTablePage.h"
#include "NativeSignalTable.h"
#include "NativeMotionDocument.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using Document=MotionOcc::NativeMotionDocument;

class Data final:public QAbstractTableModel {
public:
    QVector<QVector<double>> columns;
    QVector<double> levels;
    QStringList units;
    std::function<void(QString)> warn;
    explicit Data(QObject* parent):QAbstractTableModel(parent) {}
    int offset() const {return levels.isEmpty()?0:1;}
    int rowCount(const QModelIndex& = {}) const override {return columns.isEmpty()?0:columns.first().size()+offset();}
    int columnCount(const QModelIndex& = {}) const override {return columns.size();}
    Qt::ItemFlags flags(const QModelIndex& index) const override {
        auto f=QAbstractTableModel::flags(index);
        if (index.isValid() && (index.row()>=offset() || index.column()>0)) f|=Qt::ItemIsEditable;
        return f;
    }
    QVariant headerData(int n,Qt::Orientation o,int role) const override {
        if (role!=Qt::DisplayRole) return {};
        if (o==Qt::Vertical) return n<offset()?QString("Z"):QString::number(n+1-offset());
        const auto unit=units.value(n?1:0);
        const auto label=n?(offset()?QString("Y %1").arg(n):QString("Y")):QString("X");
        return unit.isEmpty()?label:label+" ("+unit+")";
    }
    QVariant data(const QModelIndex& i,int role) const override {
        if (!i.isValid()) return {};
        const int c=i.column(),r=i.row()-offset();
        if (role==Qt::TextAlignmentRole) return int(Qt::AlignRight|Qt::AlignVCenter);
        if (r<0 && role==Qt::BackgroundRole) return QApplication::palette().alternateBase();
        if (role!=Qt::DisplayRole && role!=Qt::EditRole && role!=Qt::ToolTipRole) return {};
        if (r<0 && !c) return units.value(2).isEmpty()?QString("层值"):QStringLiteral("层值 (%1)").arg(units[2]);
        const auto value=r<0?levels[c-1]:columns[c][r];
        return QString::number(value,'g',role==Qt::DisplayRole?14:17);
    }
    bool setData(const QModelIndex& i,const QVariant& value,int role) override {
        if (role!=Qt::EditRole) return false;
        return paste(i,value.toString());
    }
    bool paste(QModelIndex start,QString text) {
        if (!start.isValid()) return false;
        if (text.size()>16*1024*1024) {warn("请分批粘贴曲线数据");return false;}
        text.replace("\r\n","\n");
        if (text.endsWith('\n')) text.chop(1);
        const auto lines=text.split('\n');
        int n=-1;
        QVector<double> values;
        // 整块校验通过后一次更新，防止越界或格式错误留下半列数据。
        for (const auto& line:lines) {
            const auto cells=line.split('\t');
            if (n<0) n=cells.size();
            if (n!=cells.size() || start.row()+lines.size()>rowCount() ||
                start.column()+n>columnCount() || !(flags(start)&Qt::ItemIsEditable)) {
                warn("请在可编辑区域粘贴等长的数字列");return false;
            }
            for (const auto& cell:cells) {
                bool ok=false;
                const auto v=cell.trimmed().toDouble(&ok);
                if (!ok || !std::isfinite(v)) {warn("请输入有限数值，可使用科学计数法");return false;}
                values<<v;
            }
        }
        bool changed=false;
        for (int k=0;k<values.size();++k) {
            const auto c=start.column()+k%n,r=start.row()+k/n-offset();
            auto& v=r<0?levels[c-1]:columns[c][r];
            if (v==values[k]) continue;
            v=values[k];changed=true;
        }
        if (changed) emit dataChanged(start,index(start.row()+lines.size()-1,start.column()+n-1));
        return true;
    }
    void load(const QJsonObject& row) {
        beginResetModel();
        columns.clear();levels.clear();
        const auto values=[](const QJsonValue& value) {
            QVector<double> result;
            const auto a=value.toArray();
            result.reserve(a.size());
            for (const auto& x:a) result<<x.toDouble();
            return result;
        };
        columns<<values(row["x"]);
        for (const auto& v:row["values"].toArray()) columns<<values(v);
        levels=values(row["levels"]);
        units=QStringList{row["xUnit"].toString(),row["yUnit"].toString(),row["zUnit"].toString()};
        endResetModel();
    }
    void write(QJsonObject& row) const {
        const auto numbers=[](const QVector<double>& data){
            QJsonArray a;
            for (const auto d:data) a.append(d);
            return a;
        };
        row["x"]=numbers(columns.first());
        row["levels"]=numbers(levels);
        QJsonArray all;
        for (int i=1;i<columns.size();++i) all.append(numbers(columns[i]));
        row["values"]=all;
    }
    int changeRows(int current,bool insert) {
        int pos=std::clamp(current-offset(),0,columns.first().size()-1);
        const auto n=columns.first().size();
        if (insert) {
            if (qint64(n+1)*(columnCount()-1)>2000000) {warn("单张曲线表最多两百万点");return -1;}
            const bool last=pos==n-1;
            QVector<double> points;
            for (const auto& c:columns) {
                const auto v=last?c[pos]+(c[pos]-c[pos-1]):c[pos]*.5+c[pos+1]*.5;
                if (!std::isfinite(v)) {warn("插入的坐标超出数值范围");return -1;}
                points<<v;
            }
            ++pos;
            beginInsertRows({},pos+offset(),pos+offset());
            for (int k=0;k<columns.size();++k) columns[k].insert(pos,points[k]);
            endInsertRows();
        } else {
            if (n<=4 || current<offset()) {warn("请选中数据点，每层至少保留四个点");return -1;}
            beginRemoveRows({},pos+offset(),pos+offset());
            for (auto& c:columns) c.removeAt(pos);
            endRemoveRows();
        }
        return std::min(pos+offset(),rowCount()-1);
    }
};
class Values final:public QTableView {
public:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->matches(QKeySequence::Copy) && !selectionModel()->selection().isEmpty()) {
            const auto a=selectionModel()->selection().first();
            QStringList rows;
            for (int r=a.top();r<=a.bottom();++r) {
                QStringList cells;
                for (int c=a.left();c<=a.right();++c) cells<<model()->data(model()->index(r,c),Qt::EditRole).toString();
                rows<<cells.join('\t');
            }
            QApplication::clipboard()->setText(rows.join('\n'));return;
        }
        if (event->matches(QKeySequence::Paste)) {
            static_cast<Data*>(model())->paste(currentIndex(),QApplication::clipboard()->text());return;
        }
        QTableView::keyPressEvent(event);
    }
};

class Graph final:public QWidget {
public:
    QVector<QPointF> samples,knots;
    QString error,heading;
    int selected=-1;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),palette().base());
        const auto text=palette().text().color();
        p.setPen(text);
        auto tickFont=font();
        tickFont.setPixelSize(std::clamp(qRound(13.*logicalDpiX()/96.),13,18));
        p.setFont(tickFont);
        const QFontMetrics metrics(tickFont);
        if (!error.isEmpty() || samples.isEmpty()) {
            p.drawText(rect().adjusted(12,12,-12,-12),Qt::AlignCenter|Qt::TextWordWrap,error);return;
        }
        p.drawText(rect().adjusted(10,6,-8,0),Qt::AlignTop|Qt::AlignLeft,metrics.elidedText(heading,Qt::ElideRight,width()-22));
        auto lo=samples[0].y(),hi=lo;
        for (const auto& v:samples) {lo=std::min(lo,v.y());hi=std::max(hi,v.y());}
        for (const auto& v:knots) {lo=std::min(lo,v.y());hi=std::max(hi,v.y());}
        const auto margin=hi>lo?.08*(hi-lo):std::max(.05*std::abs(hi),.1);
        hi+=margin;lo-=margin;
        const auto xmin=samples.first().x(),xmax=samples.last().x();
        if (!std::isfinite(hi-lo) || !(hi>lo) || !std::isfinite(xmax-xmin) || !(xmax>xmin)) return;
        const auto rough=(hi-lo)/4.;
        if (!(rough>0.)) return;
        const auto decade=std::pow(10.,std::floor(std::log10(rough)));
        if (!(decade>0.) || std::abs(hi/decade)>1.e12) return;
        const auto units=rough/decade;
        const auto step=decade*(units<=1.?1.:units<=2.?2.:units<=2.5?2.5:units<=5.?5.:10.);
        lo=std::floor(lo/step)*step;hi=std::ceil(hi/step)*step;
        const int count=std::max(1,qRound((hi-lo)/step));
        const auto label=[&](int n){
            const auto y=lo+n*step;
            return QString::number(std::abs(y)<1.e-10*step?0.:y,'g',4);
        };
        int left=38;
        for (int n=0;n<=count;++n) left=std::max(left,metrics.horizontalAdvance(label(n))+14);
        const QRectF region(left,42,width()-left-18,height()-76);
        const auto screen=[&](const QPointF& v) {
            return QPointF(region.left()+region.width()*((v.x()-xmin)/(xmax-xmin)),
                           region.bottom()-region.height()*((v.y()-lo)/(hi-lo)));
        };
        for (int n=0;n<=count;++n) {
            const auto y=lo+step*n,py=screen({xmin,y}).y();
            p.setPen(palette().midlight().color());
            p.drawLine(QPointF(region.left(),py),QPointF(region.right(),py));
            p.setPen(text);p.drawText(QRectF(0,py-11,left-7,22),Qt::AlignVCenter|Qt::AlignRight,label(n));
        }
        for (int n=0;n<=2;++n) {
            const auto x=xmin+(xmax-xmin)*(n*.5);
            auto label=QString::number(x,'g',4);
            const int w=std::min<int>(metrics.horizontalAdvance(label)+5,region.width()*.45);
            p.drawText(QRectF(screen({x,lo}).x()-w*(n*.5),region.bottom()+5,w,24),Qt::AlignCenter,label);
        }
        if (hi>0 && lo<0) {p.setPen(palette().mid().color());p.drawLine(screen({xmin,0}),screen({xmax,0}));}
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(palette().highlight().color(),2));
        QPolygonF points;
        for (const auto& v:samples) points<<screen(v);
        p.drawPolyline(points);
        p.setBrush(palette().base());
        if (knots.size()<=128) for (const auto& v:knots) p.drawEllipse(screen(v),3.,3.);
        if (selected>=0 && selected<knots.size()) {
            p.setBrush(palette().highlight());p.drawEllipse(screen(knots[selected]),4.5,4.5);
        }
    }
};
struct Usage {
    QString group,title;
    int index=-1,component=-1;
    QJsonObject function;
};
} // namespace

struct SignalTablePage::Editor {
    Document& working;
    std::function<void()> mark;
    std::function<void(QString)> warn;
    QVector<Usage> uses;
    Data* data;
    Values* grid=new Values;
    Graph* graph=new Graph;
    QComboBox* consumer=new QComboBox;
    QComboBox* method=new QComboBox;
    QCheckBox* linear=new QCheckBox("线性外推");
    QTimer* timer;
    bool loading=true;
    int layer=1;
    Editor(Document& doc):working(doc) {}
    void touch() {
        if (loading) return;
        mark();
        timer->start(80);
    }
    void selectMethod() {
        const auto i=consumer->currentIndex();
        const auto f=uses.value(i).function;
        const bool was=loading;
        loading=true;
        method->setCurrentIndex(f["method"]=="Cubic"?1:0);
        method->setEnabled(i>=0 && i<uses.size());
        consumer->setToolTip(consumer->currentText().toHtmlEscaped());
        loading=was;
        if (!loading) render();
    }
    void render() {
        if (loading || data->columns.size()<=layer) return;
        graph->samples.clear();graph->knots.clear();
        graph->setProperty("curvePointCount",0);
        graph->error.clear();
        graph->update();
        const auto& xs=data->columns[0];
        const auto& ys=data->columns[layer];
        if (xs.size()<4 || xs.size()!=ys.size()) return;
        QJsonArray x,y;
        for (int k=0;k<xs.size();++k) {
            x.append(xs[k]);y.append(ys[k]);
            graph->knots.append(QPointF(xs[k],ys[k]));
        }
        QJsonObject row{{"id",0},{"x",x},{"values",QJsonArray{QJsonValue(y)}},{"levels",QJsonArray{}},{"linearEnds",linear->isChecked()}};
        graph->error=MotionOcc::validateSignalTable(row);
        if (!graph->error.isEmpty()) return;
        Document preview;
        preview.root["motionData"]=QJsonObject{{"splineTables",QJsonArray{row}}};
        // 预览使用与求解相同的曲线，只显示当前层的原始纵坐标，保留端部外推区间。
        const QJsonObject f{{"tableId",0},{"abscissa","x"},{"level","0"},{"scale",1.},{"order",0},
                            {"method",method->currentIndex()?"Cubic":"Akima"}};
        try {
            MotionOcc::NativeSignalTable curve(preview,f);
            graph->heading=QStringLiteral("曲线值　%1 点").arg(xs.size());
            if (!data->levels.isEmpty()) graph->heading+=QString("　Z = %1").arg(data->levels[layer-1],0,'g',8);
            const auto width=xs.last()-xs.first();
            const auto lower=xs.first()-.05*width;
            if (!std::isfinite(width) || !std::isfinite(lower)) {graph->error="坐标范围过大";return;}
            QVector<double> points;
            for (int n=0;n<=512;++n) points.append(lower+width*(1.1*n/512.));
            for (const auto v:xs) points.append(v);
            std::sort(points.begin(),points.end());
            for (const auto t:points) graph->samples.append(QPointF(t,curve.value(0,t)));
            graph->setProperty("curvePointCount",graph->samples.size());
        } catch (const std::exception& e) {graph->error=QString::fromUtf8(e.what());}
    }
    void bind(const QJsonObject& source) {
        loading=true;
        timer->stop();
        layer=1;
        data->load(source);
        grid->setCurrentIndex(data->index(data->offset(),1));
        grid->scrollToTop();
        graph->selected=0;
        linear->setChecked(source["linearEnds"].toBool());
        uses.clear();consumer->clear();
        for (const auto& group:QStringList{"springs","markerLoads","plantOutputs"}) {
            const auto rows=working.collection(group);
            for (int n=0;n<rows.size();++n) {
                const auto row=rows[n].toObject();
                const auto add=[&](const QJsonObject& f,int component) {
                    if (f.isEmpty() || f["tableId"]!=source["id"]) return;
                    auto name=row["name"].toString();
                    if (component>=0) name+=" · "+QStringList{"力 X","力 Y","力 Z","力矩 X","力矩 Y","力矩 Z"}.value(component);
                    if (group=="springs") {
                        const auto x=f["abscissa"].toString();
                        if (x.contains("v")) name+=" · 分离速度";
                        if (x.contains("x")) name+=" · 两点距离";
                    }
                    if (f["order"].toInt()) name+=QString(" · %1 阶导数").arg(f["order"].toInt());
                    uses.append({group,name,n,component,f});consumer->addItem(name);
                };
                add(row["tableFunction"].toObject(),-1);
                const auto list=row["components"].toArray();
                for (int k=0;k<list.size();++k) add(list.at(k).toObject()["tableFunction"].toObject(),k);
            }
        }
        if (uses.isEmpty()) consumer->addItem("暂无引用");
        consumer->setEnabled(!uses.isEmpty());
        selectMethod();
        loading=false;
        render();
    }
    bool flush(QJsonObject& source) {
        data->write(source);
        source["linearEnds"]=linear->isChecked();
        const auto error=MotionOcc::validateSignalTable(source);
        if (!error.isEmpty()) {warn(error);return false;}
        auto motion=working.root["motionData"].toObject();
        for (const auto& group:QStringList{"markerLoads","springs","plantOutputs"}) {
            auto all=motion.value(group).toArray();
            bool changed=false;
            for (const auto& use:uses) {
                if (use.group!=group) continue;
                auto row=all.at(use.index).toObject();
                if (use.component<0) row["tableFunction"]=use.function;
                else {
                    auto list=row["components"].toArray();
                    auto component=list.at(use.component).toObject();
                    component["tableFunction"]=use.function;
                    list[use.component]=component;
                    row["components"]=list;
                }
                if (row==all.at(use.index).toObject()) continue;
                all[use.index]=row;
                changed=true;
            }
            if (changed) motion[group]=all;
        }
        working.root["motionData"]=motion;
        return true;
    }
    void save() {
        QJsonObject row;
        data->write(row);
        row["linearEnds"]=linear->isChecked();
        const auto error=MotionOcc::validateSignalTable(row);
        if (!error.isEmpty()) {warn(error);return;}
        auto file=QFileDialog::getSaveFileName(grid,"导出曲线数据","曲线.csv","逗号分隔值 (*.csv)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".csv",Qt::CaseInsensitive)) file+=".csv";
        QSaveFile dest(file);
        if (!dest.open(QIODevice::WriteOnly)) {warn(dest.errorString());return;}
        QByteArray out="\xef\xbb\xbfX";
        for (int i=1;i<data->columnCount();++i) {
            out+=",Y";
            if (data->offset()) out+="(Z="+QByteArray::number(data->levels[i-1],'g',17)+")";
        }
        out+="\r\n";
        for (int n=0;n<data->columns.first().size();++n) {
            for (int i=0;i<data->columnCount();++i) {
                if (i) out+=',';
                out+=QByteArray::number(data->columns[i][n],'g',17);
            }
            out+="\r\n";
        }
        if (dest.write(out)!=out.size() || !dest.commit()) warn("未能保存，请检查目标路径或文件是否被占用");
        else warn(QStringLiteral("已导出 %1 个数据点").arg(data->columns.first().size()));
    }
};

SignalTablePage::SignalTablePage(QWidget* owner,Document& working,std::function<void()> mark,std::function<void(QString)> notify)
    :QWidget(owner),editor(std::make_shared<Editor>(working))
{
    auto* e=editor.get();
    e->warn=notify;e->mark=mark;
    e->timer=new QTimer(this);
    e->timer->setSingleShot(true);
    e->data=new Data(this);e->data->warn=notify;
    e->grid->setModel(e->data);
    e->grid->setObjectName("mxSplineGrid");
    e->graph->setObjectName("mxSplinePreview");
    e->method->setObjectName("mxSplineMethod");e->method->addItems({"Akima 插值","三次样条"});
    e->consumer->setObjectName("mxSplineConsumer");
    e->consumer->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    e->linear->setObjectName("mxSplineLinear");
    e->linear->setToolTip("在数据范围外沿端点切线延伸。关闭时沿首尾区间的三次曲线延伸。");
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    auto* top=new QHBoxLayout;
    top->addWidget(new QLabel("使用位置"));top->addWidget(e->consumer,1);top->addWidget(e->method);top->addWidget(e->linear);
    layout->addLayout(top);
    auto* body=new QSplitter(Qt::Horizontal);
    body->setChildrenCollapsible(false);
    body->addWidget(e->grid);body->addWidget(e->graph);
    e->grid->setMinimumWidth(165);e->graph->setMinimumSize(235,158);
    e->grid->setSelectionMode(QAbstractItemView::ContiguousSelection);
    e->grid->verticalHeader()->setDefaultSectionSize(29);
    e->grid->horizontalHeader()->setMinimumSectionSize(60);
    e->grid->horizontalHeader()->setFont(e->linear->font());
    e->grid->verticalHeader()->setFont(e->linear->font());
    e->grid->verticalHeader()->setMinimumWidth(26);
    e->graph->setFont(e->linear->font());
    e->grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    e->grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    body->setSizes({294,340});
    layout->addWidget(body,1);
    auto* bottom=new QHBoxLayout;
    for (bool insert:{true,false}) {
        auto* button=new QPushButton(insert?"插入点":"删除点");
        button->setObjectName(insert?"mxSplineInsert":"mxSplineDelete");
        button->setAutoDefault(false);
        bottom->addWidget(button);
        connect(button,&QPushButton::clicked,this,[e,insert]{
            const int index=e->data->changeRows(e->grid->currentIndex().row(),insert);
            if (index<0) return;
            e->grid->setCurrentIndex(e->data->index(index,e->layer));
            e->touch();
        });
    }
    bottom->addStretch(1);
    auto* save=new QPushButton("导出数据…");save->setAutoDefault(false);
    bottom->addWidget(save);
    layout->addLayout(bottom);
    connect(save,&QPushButton::clicked,this,[e]{e->save();});
    connect(e->timer,&QTimer::timeout,this,[e]{e->render();});
    connect(e->grid->selectionModel(),&QItemSelectionModel::currentChanged,this,[e](const QModelIndex& current) {
        if (e->loading || !current.isValid()) return;
        const bool layer=current.column()>0 && current.column()!=e->layer;
        if (layer) e->layer=current.column();
        e->graph->selected=current.row()-e->data->offset();
        if (layer) e->render(); else e->graph->update();
    });
    connect(e->data,&QAbstractItemModel::dataChanged,this,[e]{e->touch();});
    connect(e->linear,&QCheckBox::toggled,this,[e]{e->touch();});
    connect(e->consumer,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[e]{if (!e->loading) e->selectMethod();});
    connect(e->method,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[e](int key){
        if (e->loading || e->consumer->currentIndex()<0 || e->uses.isEmpty()) return;
        e->uses[e->consumer->currentIndex()].function["method"]=key?"Cubic":"Akima";
        e->touch();
    });
}
void SignalTablePage::bind(const QJsonObject& source) {editor->bind(source);}
bool SignalTablePage::flush(QJsonObject& source) {return editor->flush(source);}
} // namespace MxMotionExt::Migration
