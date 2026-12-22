#pragma execution_character_set("utf-8")
#include "TrialAircraft.h"
#include "mFramelessDialog.h"
#include "UiMetrics.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QMouseEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace MxMotionExt::Trial::Air {
namespace {
using Metrics=MxFunctions::UiMetrics;
int h(){return Metrics::controlHeight();}
int gap(){return Metrics::rowGap();}
QColor series(const QPalette& pal) {return pal.color(QPalette::Highlight);}
QString magnitude(double value,int precision=6) {
    return QString::number(std::abs(value)<1e-12?0:value,'g',precision);
}
QString labelAt(const Result& r,std::size_t i) {
    return i<r.labels.size()?text(r.labels[i]):QString();
}
QString heading(const Result& r) {
    return r.study==Study::Shimmy?"判定":r.study==Study::Trim?"支点":"动作";
}

class DataModel final:public QAbstractTableModel {
    Snapshot trial;
    QStringList names;
    QVector<Unit> conversion;
public:
    DataModel(QObject* owner,Snapshot snapshot):QAbstractTableModel(owner),trial(std::move(snapshot)) {
        const auto& r=trial->result;
        if(!r.labels.empty())names<<heading(r);
        for(const auto& c:r.columns) {
            if(c.key!="station") names<<caption(c);
            conversion<<display(c.key,c.unit);
        }
    }
    int rowCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:int(trial->result.rows.size());}
    int columnCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:names.size();}
    QVariant headerData(int section,Qt::Orientation axis,int role) const override {
        if(role==Qt::DisplayRole && axis==Qt::Horizontal)return names.value(section);
        return {};
    }
    QVariant data(const QModelIndex& idx,int role) const override {
        if(!idx.isValid())return {};
        const auto& r=trial->result;
        const int i=idx.row(),j=idx.column();
        if(j==0&&!r.labels.empty())return role==Qt::DisplayRole?QVariant(labelAt(r,i)):QVariant();
        if(role==Qt::TextAlignmentRole)return int(Qt::AlignRight|Qt::AlignVCenter);
        const int k=j-(!r.labels.empty()&&r.study!=Study::Trim?1:0);
        if(role==Qt::DisplayRole||role==Qt::ToolTipRole)
            return conversion[k].format(r.rows[i][k],role==Qt::DisplayRole?9:16);
        return {};
    }
};
class Sheet final:public QTableView {
public:
    explicit Sheet(Snapshot run) {
        setObjectName("mxAirSamples");
        setModel(new DataModel(this,run));
        setSelectionMode(ContiguousSelection);
        setSelectionBehavior(SelectItems);
        setEditTriggers(NoEditTriggers);
        verticalHeader()->hide();
        verticalHeader()->setDefaultSectionSize(h());
        horizontalHeader()->setResizeContentsPrecision(30);
        horizontalHeader()->setMinimumSectionSize(4*h());
        horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        resizeColumnsToContents();
        setHorizontalScrollMode(ScrollPerPixel);
        setAlternatingRowColors(true);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if(!event->matches(QKeySequence::Copy)) {QTableView::keyPressEvent(event);return;}
        auto ranges=selectionModel()->selection();
        if(ranges.isEmpty())return;
        const auto range=ranges.front();
        QString output;
        for(int i=range.top();i<=range.bottom();++i) {
            if(i!=range.top()) output+="\n";
            for(int j=range.left();j<=range.right();++j) {
                if(j!=range.left())output+="\t";
                output+=model()->data(model()->index(i,j)).toString();
            }
        }
        QApplication::clipboard()->setText(output);
    }
};

class Plot final : public QWidget {
    Snapshot current,previous;
    QRectF graph;
    QPointF lower,upper;
    int x=0,y=1,selected=0;
    bool showPrevious=false;
    QPointF location(const std::vector<double>& row) const {
        return {graph.left()+(row[x]-lower.x())/(upper.x()-lower.x())*graph.width(),
                graph.bottom()-(row[y]-lower.y())/(upper.y()-lower.y())*graph.height()};
    }
    void pick(const QPoint& pos) {
        if(!graph.contains(pos))return;
        double best=std::numeric_limits<double>::max();
        int choice=0;
        const auto& rows=current->result.rows;
        for(int i=0;i<int(rows.size());++i) {
            const auto delta=location(rows[i])-pos;
            const double d=delta.x()*delta.x()+(x==0?0:delta.y()*delta.y());
            if(d<best){best=d;choice=i;}
        }
        if(moveTo)moveTo(choice);
    }
    void mousePressEvent(QMouseEvent* ev) override {if(ev->button()==Qt::LeftButton)pick(ev->pos());}
    void mouseMoveEvent(QMouseEvent* ev) override {if(ev->buttons()&Qt::LeftButton)pick(ev->pos());}
    void drawSupports(QPainter& p) {
        const auto& plan=current->plan.p;
        const auto& r=current->result;
        const auto ink=palette().color(QPalette::Text), accent=series(palette());
        const int u=h();
        const double length=plan.front_m+plan.rear_m;
        const double topInset=showPrevious?4.*u:3.2*u;
        const double bottomInset=showPrevious?2.8*u:2.*u;
        const double k=std::min((height()-topInset-bottomInset)/length,(width()-7.*u)/plan.track_m);
        const double cx=width()*.5, top=(height()-k*length+topInset-bottomInset)*.5;
        const QPointF nose(cx,top),left(cx-k*plan.track_m*.5,top+k*length),right(2*cx-left.x(),left.y());
        const QPointF centre(cx,top+k*plan.front_m);
        p.setPen(QPen(ink,1,Qt::DashLine));
        p.drawLine(nose-QPointF(0,u),QPointF(cx,left.y()+u));
        QPolygonF triangle;triangle<<nose<<left<<right;
        auto fill=accent;fill.setAlpha(23);
        p.setBrush(fill);p.setPen(QPen(accent,1.5));p.drawPolygon(triangle);
        p.setPen(ink);
        p.drawText(QRectF(0,0,width(),u*1.5),Qt::AlignCenter,
                   QString("轴距 %1 m　　轮距 %2 m").arg(magnitude(length),magnitude(plan.track_m)));
        const auto dot=[&](QPointF pos,int index) {
            const double n=r.rows[index][3];
            const double w=std::min(double(u)*.35,u*2.6/n);
            p.setBrush(ink);p.setPen(Qt::NoPen);
            for(int i=0;i<n;++i)
                p.drawRoundedRect(QRectF(pos.x()+(i-n*.5)*w+w*.06,pos.y()-.44*u,w*.88,u*.88),w*.25,w*.25);
            p.setPen(ink);
            const auto label=labelAt(r,index)+"　"+magnitude(r.rows[index][5]*.001,5)+" kN";
            const int widthText=p.fontMetrics().horizontalAdvance(label)+gap();
            double x0=std::min(std::max(pos.x()-widthText*.5,0.),double(width()-widthText));
            if(index==1)x0=std::min(x0,cx-widthText-gap());
            if(index==2)x0=std::max(x0,cx+gap());
            p.drawText(QRectF(x0,pos.y()+(index==0?-1.55:.6)*u,widthText,u),Qt::AlignCenter,label);
            if(showPrevious&&previous) {
                const double delta=r.rows[index][5]-previous->result.rows[index][5];
                p.drawText(QRectF(x0,pos.y()+(index==0?-2.5:1.5)*u,widthText,u),Qt::AlignCenter,
                           "变化 "+magnitude(delta*.001,5)+" kN");
            }
        };
        dot(nose,0);dot(left,1);dot(right,2);
        p.setPen(QPen(accent,2));p.setBrush(palette().base());
        p.drawEllipse(centre,.28*u,.28*u);p.drawLine(centre-QPointF(.44*u,0),centre+QPointF(.44*u,0));
        p.drawLine(centre-QPointF(0,.44*u),centre+QPointF(0,.44*u));
        p.drawText(QRectF(centre+QPointF(.55*u,-u*.5),QSizeF(3*u,u)),Qt::AlignVCenter,"重心");
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        QFont labels=font();
        labels.setPixelSize(std::max(12,Metrics::bodyFontSize()+1));
        p.setFont(labels);
        p.fillRect(rect(),palette().base());
        p.setRenderHint(QPainter::Antialiasing);
        if(!current||current->result.rows.empty())return;
        const auto& r=current->result;
        if(r.study==Study::Trim){drawSupports(p);return;}
        const auto& xc=r.columns[x];const auto& yc=r.columns[y];
        const auto xu=display(xc.key,xc.unit),yu=display(yc.key,yc.unit);
        double x0=r.rows[0][x],x1=x0,y0=r.rows[0][y],y1=y0;
        auto bounds=[&](const Result& data){
            for(const auto& row:data.rows) {
                x0=std::min(x0,row[x]);x1=std::max(x1,row[x]);
                y0=std::min(y0,row[y]);y1=std::max(y1,row[y]);
            }
        };
        bounds(r);
        if(showPrevious&&previous)bounds(previous->result);
        // 坐标按显示单位分格。曲线保留原始数据，游标始终定位真实采样点。
        const auto makeAxis=[](double& lo,double& hi,const Unit& unit,int count) {
            const double span=hi-lo;
            const bool constant=span<=1e-10*std::max(1.,std::abs(hi));
            const double pad=constant?.05*std::max(1./unit.multiplier,std::abs(hi)):.04*span;
            if(constant || lo!=0)lo-=pad;
            if(constant || hi!=0)hi+=pad;
            const double raw=(hi-lo)*unit.multiplier/count;
            const double unitStep=std::pow(10.,std::floor(std::log10(raw)));
            const double q=raw/unitStep;
            const double step=(q<1.4?1.:q<2.3?2.:q<3.5?2.5:q<7.5?5.:10.)*unitStep;
            const double first=std::ceil(lo*unit.multiplier/step-1.e-10);
            const double last=std::floor(hi*unit.multiplier/step+1.e-10);
            QVector<QPair<double,QString>> labels;
            for(int i=0;i<32 && first+i<=last;++i) {
                const double v=(first+i)*step;
                labels.append(qMakePair(v/unit.multiplier,QString::number(v==0?0:v,'g',8)));
            }
            return labels;
        };
        const auto ink=palette().color(QPalette::Text),accent=series(palette());
        const int u=h(),g=gap();
        const auto yt=makeAxis(y0,y1,yu,std::max(3,std::min(height()/(2*u),7)));
        const auto xt=makeAxis(x0,x1,xu,std::max(3,std::min((width()-3*u)/(4*u),8)));
        lower=QPointF(x0,y0);upper=QPointF(x1,y1);
        int yw=0,xw=0;
        for(const auto& t:yt)yw=std::max(yw,p.fontMetrics().horizontalAdvance(t.second));
        for(const auto& t:xt)xw=std::max(xw,p.fontMetrics().horizontalAdvance(t.second));
        graph=QRectF(rect()).adjusted(std::max(yw+2*g,xw/2+g),1.55*u,-xw*.5-2*g,-2.1*u);
        if(graph.width()<=0||graph.height()<=0)return;
        auto grid=ink;grid.setAlpha(38);
        for(const auto& t:yt) {
            const auto py=graph.bottom()-graph.height()*(t.first-y0)/(y1-y0);
            p.setPen(grid);p.drawLine(QPointF(graph.left(),py),QPointF(graph.right(),py));
            p.setPen(ink);p.drawText(QRectF(0,py-.5*u,graph.left()-g,u),Qt::AlignRight|Qt::AlignVCenter,t.second);
        }
        double next=-1;
        for(const auto& t:xt) {
            const auto px=graph.left()+graph.width()*(t.first-x0)/(x1-x0);
            if(px-xw*.5<next)continue;
            next=px+xw*.5+g;
            p.setPen(grid);p.drawLine(QPointF(px,graph.bottom()),QPointF(px,graph.top()));
            p.setPen(ink);p.drawText(QRectF(px-xw*.5-g,graph.bottom()+g,xw+2*g,u),Qt::AlignCenter,t.second);
        }
        p.setPen(ink);
        p.drawLine(graph.bottomLeft(),graph.bottomRight());p.drawLine(graph.bottomLeft(),graph.topLeft());
        p.drawText(QRectF(g,g,width()*.65,u),Qt::AlignLeft|Qt::AlignVCenter,caption(yc));
        p.drawText(QRectF(graph.left(),height()-u,graph.width(),u),Qt::AlignCenter,caption(xc));
        if(showPrevious&&previous) {
            p.drawText(QRectF(0,g,width()-g,u),Qt::AlignVCenter|Qt::AlignRight,"实线  本次　　虚线  上次");
        }
        const auto path=[&](const Result& data,QPen pen){
            QPainterPath curve;curve.moveTo(location(data.rows.front()));
            for(std::size_t i=1;i<data.rows.size();++i)curve.lineTo(location(data.rows[i]));
            p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawPath(curve);
        };
        if(showPrevious&&previous)path(previous->result,QPen(ink,1.3,Qt::DashLine));
        if(y0<0&&y1>0){
            auto zero=graph.bottom()+graph.height()*y0/(y1-y0);
            p.setPen(QPen(ink,1,Qt::DotLine));p.drawLine(QPointF(graph.left(),zero),QPointF(graph.right(),zero));
        }
        path(r,QPen(accent,1.8));
        const QPointF pt=location(r.rows[selected]);
        p.setPen(QPen(ink,1,Qt::DashLine));p.drawLine(pt,QPointF(pt.x(),graph.bottom()));
        p.setPen(QPen(accent,2));p.setBrush(palette().base());p.drawEllipse(pt,g*.8,g*.8);
    }
public:
    std::function<void(int)> moveTo;
    Plot(Snapshot now,Snapshot old):current(std::move(now)),previous(std::move(old)) {
        setObjectName("mxAirPlot");
        setMinimumSize(14*h(),10*h());
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setToolTip(current->result.study==Study::Trim?"支承三角形与各站静载":"单击或拖动曲线读取采样值");
    }
    void select(int i,int j,int row,bool compare) {
        x=i;y=j;selected=row;showPrevious=compare;update();
    }
};

QTableWidget* table(const QStringList& titles) {
    auto* view=new QTableWidget(0,titles.size());
    view->setHorizontalHeaderLabels(titles);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->verticalHeader()->hide();view->verticalHeader()->setDefaultSectionSize(h());
    view->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    view->horizontalHeader()->setStretchLastSection(true);
    view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    return view;
}
void add(QTableWidget* table,const QStringList& items) {
    int row=table->rowCount();table->insertRow(row);
    for(int col=0;col<items.size();++col) {
        auto* item=new QTableWidgetItem(items[col]);item->setToolTip(items[col]);
        table->setItem(row,col,item);
    }
}
class Window final:public MechMainWindow::mFramelessDialog {
    Snapshot run,prev;
    Plot* plot;
    QLabel *readout,*message;
    QComboBox *x,*y;
    QCheckBox* compare;
    QSlider* frame;
    QPushButton* play;
    QTimer timer;
    QTabWidget* tabs;
    QTableWidget *summary;
    QWidget* panel;
    void select() {
        const auto& r=run->result;
        const int i=x->currentIndex(),j=y->currentIndex(),row=frame->value();
        if(i<0||j<0)return;
        plot->select(i,j,row,compare->isChecked());
        if(r.study==Study::Trim)return;
        const auto& rowData=r.rows[row];
        auto item=[&](int col) {
            auto& q=r.columns[col];
            const auto unit=display(q.key,q.unit);
            return text(q.title)+"  "+magnitude(rowData[col]*unit.multiplier,7)+" "+unit.label();
        };
        QStringList values{item(i),item(j)};
        if(i!=0&&j!=0)values.prepend(item(0));
        if(!r.labels.empty())values.prepend(labelAt(r,row));
        readout->setText(values.join("　"));
    }
    void metrics() {
        summary->setRowCount(0);
        const bool diff=compare->isChecked();
        summary->setColumnHidden(2,!diff);
        summary->setMinimumWidth((diff?14:11)*h());
        for(const auto& m:run->result.metrics) {
            const auto& c=m.quantity;
            auto u=display(c.key,c.unit);
            QString prior="—";
            if(diff)for(const auto& v:prev->result.metrics)if(v.quantity.key==c.key)prior=u.format(v.value,6);
            add(summary,{caption(c),u.format(m.value,6),prior});
        }
    }
    void output(bool report) {
        const auto& r=run->result;
        const auto path=QFileDialog::getSaveFileName(this,report?"生成试验报告":"导出航空数据",
            text(studyTitle(r.study))+(report?".html":".csv"),report?"网页报告 (*.html)":"逗号分隔数据 (*.csv)",nullptr,
            QFileDialog::DontUseNativeDialog);
        if(path.isEmpty()||!isVisible())return;
        QString problem;
        QByteArray image;
        if(report){
            QBuffer buffer(&image);buffer.open(QIODevice::WriteOnly);
            if(!plot->grab().save(&buffer,"PNG")){message->setText("未能生成曲线图。");return;}
        }
        const bool ok=report?saveReport(path,*run,compare->isChecked()?prev.get():nullptr,image,problem):
                             saveCsv(path,*run,problem);
        message->setText(ok?("已保存 "+QFileInfo(path).fileName()):problem);
        message->setToolTip(ok?path:problem);
    }
    void pause(){timer.stop();play->setText("播放");}
public:
    Window(QWidget* owner,Snapshot now,Snapshot before):mFramelessDialog(owner),run(std::move(now)),prev(std::move(before)) {
        const auto& r=run->result;
        const bool trim=r.study==Study::Trim, time=r.columns.front().key=="time_s";
        setObjectName("mxAirResults");
        setWindowTitle(text(studyTitle(r.study))+(r.complete?" · 航空试验结果":" · 已中止"));
        setAttribute(Qt::WA_DeleteOnClose);setModal(false);
        panel=new QWidget;
        auto* root=new QVBoxLayout(panel);
        root->setSpacing(gap());root->setContentsMargins(2*gap(),2*gap(),2*gap(),2*gap());
        auto* title=new QLabel(text(scope(r.study)));title->setWordWrap(true);root->addWidget(title);
        if(!r.complete) {
            auto* failure=new QLabel("计算中止　"+text(r.issue.message)+"　仅保留中止前结果。");
            failure->setWordWrap(true);root->addWidget(failure);
        }
        tabs=new QTabWidget;tabs->setObjectName("mxAirTabs");root->addWidget(tabs,1);
        auto* page=new QWidget;auto* layout=new QVBoxLayout(page);
        tabs->addTab(page,trim?"静载分配":"结果曲线");
        auto* header=new QHBoxLayout;layout->addLayout(header);
        x=new QComboBox;y=new QComboBox;
        x->setObjectName("mxAirAbscissa");y->setObjectName("mxAirOrdinate");
        for(auto* box:{x,y}) {
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->setMinimumWidth(5*h());box->setMaxVisibleItems(16);
            for(const auto& c:r.columns)box->addItem(caption(c));
        }
        if(!trim) {
            header->addWidget(new QLabel("横轴"));header->addWidget(x,1);
            header->addWidget(new QLabel("纵轴"));header->addWidget(y,1);
        } else {x->setParent(page);x->hide();y->setParent(page);y->hide();header->addStretch();}
        auto* diagram=new QPushButton("示功图");diagram->setObjectName("mxAirWork");
        header->addWidget(diagram);
        diagram->setVisible(r.study==Study::Drop);
        connect(diagram,&QPushButton::clicked,this,[this]{
            x->setCurrentIndex(run->result.index("main_stroke_m"));y->setCurrentIndex(run->result.index("main_axial_N"));
        });
        compare=new QCheckBox("对比上次");compare->setObjectName("mxAirCompare");header->addWidget(compare);
        compare->setEnabled(bool(prev));compare->setChecked(bool(prev));
        compare->setToolTip(prev?"本次实线，上次虚线":"改变参数并再次计算同类试验后可用");
        auto* middle=new QHBoxLayout;layout->addLayout(middle,1);
        plot=new Plot(run,prev);middle->addWidget(plot,1);
        summary=table({"指标","本次","上次"});
        summary->setObjectName("mxAirMetrics");
        summary->horizontalHeader()->setStretchLastSection(false);
        summary->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        summary->setMaximumWidth(h()*16);
        middle->addWidget(summary);
        auto* bottom=new QHBoxLayout;
        layout->addLayout(bottom);
        play=new QPushButton("播放");play->setObjectName("mxAirPlay");play->setVisible(time);bottom->addWidget(play);
        frame=new QSlider(Qt::Horizontal);frame->setObjectName("mxAirFrame");
        frame->setRange(0,int(r.rows.size()-1));frame->setVisible(!trim);bottom->addWidget(frame,1);
        readout=new QLabel;readout->setObjectName("mxAirReadout");readout->setVisible(!trim);
        readout->setTextInteractionFlags(Qt::TextSelectableByMouse);readout->setWordWrap(true);layout->addWidget(readout);
        auto* data=new Sheet(run);
        tabs->addTab(data,"采样数据");
        if(!r.events.empty()) {
            auto* events=table({"全局时间 (s)","事件"});events->setObjectName("mxAirEvents");
            for(auto& e:r.events)add(events,{magnitude(e.time_s,10),text(e.name)});
            tabs->addTab(events,"事件记录");
            connect(events,&QTableWidget::cellDoubleClicked,this,[this](int i,int){
                const auto& state=run->result;
                const double t=state.events.at(i).time_s;
                auto it=std::lower_bound(state.rows.begin(),state.rows.end(),t,[](const auto& a,double v){return a[0]<v;});
                frame->setValue(int(it-state.rows.begin()));
                tabs->setCurrentIndex(0);
            });
        }
        auto* inputs=table(prev?QStringList{"参数组","名称","本次","上次"}:QStringList{"参数组","名称","本次"});
        for(const auto& f:fields()){
            const bool show=relevant(f,r.study,run->plan.p);
            const bool was=prev&&relevant(f,r.study,prev->plan.p);
            if(!show&&!was)continue;
            QStringList row{text(f.group),text(f.title),show?parameterText(f,run->plan.p):"—"};
            if(prev)row<<(was?parameterText(f,prev->plan.p):"—");
            add(inputs,row);
        }
        tabs->addTab(inputs,"试验条件");
        auto* buttons=new QHBoxLayout;
        root->addLayout(buttons);
        message=new QLabel(QString("%1 组数据").arg(qulonglong(r.rows.size())));
        message->setObjectName("mxAirExportStatus");message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        buttons->addWidget(message,1);
        auto button=[&](QString id,QString title,auto onClick) {
            auto* b=new QPushButton(title);b->setObjectName(id);b->setAutoDefault(false);
            connect(b,&QPushButton::clicked,this,onClick);buttons->addWidget(b);
        };
        button("mxAirCsv","导出数据",[this]{output(false);});
        button("mxAirReport","生成报告",[this]{output(true);});
        button("mxAirClose","关闭",[this]{close();});
        plot->moveTo=[this](int k){pause();frame->setValue(k);};
        connect(x,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{select();});
        connect(y,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{select();});
        connect(frame,&QSlider::valueChanged,this,[this]{select();});
        connect(compare,&QCheckBox::toggled,this,[this]{select();metrics();});
        connect(play,&QPushButton::clicked,this,[this]{
            if(timer.isActive()){pause();return;}
            if(frame->value()>=frame->maximum())frame->setValue(0);
            play->setText("暂停");timer.start(30);
        });
        connect(&timer,&QTimer::timeout,this,[this]{
            const auto& rows=run->result.rows;
            const double t=rows[frame->value()][0]+.03;
            const auto it=std::lower_bound(rows.begin(),rows.end(),t,[](const auto& row,double v){return row[0]<v;});
            frame->setValue(int(it-rows.begin()));
            if(frame->value()>=frame->maximum())pause();
        });
        connect(tabs,&QTabWidget::currentChanged,this,[this](int index){if(index)pause();});
        connect(data,&QTableView::doubleClicked,this,[this](const QModelIndex& i){
            if(run->result.study!=Study::Trim){
                const int col=i.column()-(run->result.labels.empty()?0:1);
                if(col>0)y->setCurrentIndex(col);
                frame->setValue(i.row());
            }
            tabs->setCurrentIndex(0);
        });
        x->setCurrentIndex(0);y->setCurrentIndex(1);
        if(r.study==Study::Drop||r.study==Study::Landing) {
            auto it=std::max_element(r.rows.begin(),r.rows.end(),[](const auto& a,const auto& b){return a[1]<b[1];});
            frame->setValue(int(it-r.rows.begin()));
        } else if(r.study==Study::DoorCycle)y->setCurrentIndex(r.index("hinge_Nm"));
        else if(r.index("gear_rad")>=0)y->setCurrentIndex(r.index("gear_rad"));
        metrics();select();
        setContentWidget(panel);
        const QRect bounds(owner->mapToGlobal({}),owner->size());
        resize(std::min(bounds.width()-2*h(),42*h()),std::min(bounds.height()-2*h(),25*h()));
        move(bounds.center()-QPoint(width()/2,height()/2));
    }
};
}  // namespace
QDialog* inspect(QWidget* parent,Snapshot run,Snapshot previous) {
    auto* win=new Window(parent,std::move(run),std::move(previous));
    win->show();return win;
}
}  // namespace MxMotionExt::Trial::Air
