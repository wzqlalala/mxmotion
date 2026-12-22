#pragma execution_character_set("utf-8")
#include "TrialAircraftSystemsPreview.h"
#include "mFramelessDialog.h"
#include "UiMetrics.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QTableView>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionExt::Trial::Fleet {
namespace {
using Air::Result;
using Air::Column;
using Dialog=MechMainWindow::mFramelessDialog;
int heightUnit(){return MxFunctions::UiMetrics::controlHeight();}
QString columnName(const Column& c) {return header(text(c.title),display(c.key,c.unit));}
QString reading(const Column& c,double value,int digits=8) {
    auto u=display(c.key,c.unit);
    return (u.format(value,digits)+" "+u.label()).trimmed();
}
QString state(const Result& r) {
    return r.complete?"完成":r.issue.key=="cancel"?"已取消":r.rows.empty()?"未运行":"中止";
}
QString axisName(const Setup& setup,const sys::Assembly& a) {
    QStringList parts;
    for(const auto& d:setup.axes) if(const auto* f=sys::input(d.field))
        parts<<text(f->title)+" "+reading({f->key,f->title,f->unit},f->read(a));
    return parts.isEmpty()?text(a.name):parts.join("　");
}
QVector<Column> metricColumns(const TrialSet& v) {
    QVector<Column> items;
    for(auto& c:v.batch.cases)for(auto& metric:c.data.metrics)
        if(std::none_of(items.begin(),items.end(),[&](const Column& q){return metric.quantity.key==q.key;}))
            items<<metric.quantity;
    return items;
}
QString metricText(const Result& r,const Column& d,int digits=9) {
    for(auto& q:r.metrics)if(q.quantity.key==d.key)return display(d.key,d.unit).format(q.value,digits);
    return {};
}
int firstGood(const TrialSet& v) {
    for(size_t i=0;i<v.batch.cases.size();++i)if(v.batch.cases[i].data.complete)return int(i);
    for(size_t i=0;i<v.batch.cases.size();++i)if(!v.batch.cases[i].data.rows.empty())return int(i);
    return 0;
}
QColor seriesColor(int i) {
    const QColor colors[]={QColor(20,96,168),QColor(199,83,27),QColor(11,132,106),QColor(130,83,161),
        QColor(153,115,27),QColor(158,42,96),QColor(57,108,122),QColor(94,112,41)};
    return colors[i%8];
}
QString defaultKey(sys::Test t) {
    switch(t) {
    case sys::Test::Raise:case sys::Test::Lower:return "angle_rad";
    case sys::Test::Strut:return "axial_N";
    case sys::Test::Brake:return "gear2.wheel1.brake_Pa";
    case sys::Test::Shimmy:return "gear1.steer_rad";
    case sys::Test::Depart:case sys::Test::Flight:return "z_m";
    case sys::Test::Tip:return "pitch_rad";
    case sys::Test::Deck:return "gear1.normal_N";
    default:return "normal_N";
    }
}
int preferred(const Result& r,sys::Test t) {
    const int i=r.index(defaultKey(t).toStdString());
    return i>=0?i:std::min(1,int(r.columns.size())-1);
}
QString sparkline(const Result& r,sys::Test test) {
    if(r.rows.size()<2)return {};
    int j=preferred(r,test);
    if(j<0)return {};
    double lo=r.rows.front()[j],hi=lo;
    for(auto& q:r.rows){lo=std::min(lo,q[j]);hi=std::max(hi,q[j]);}
    const double t=r.rows.back().front();
    if(t<=0)return {};
    QString path;
    const size_t step=1+r.rows.size()/760;
    for(size_t i=0;;i=std::min(i+step,r.rows.size()-1)) {
        auto& v=r.rows[i];
        path+=QString("%1,%2 ").arg(600*v[0]/t,0,'f',2).arg(84-76*(v[j]-lo)/std::max(1e-20,hi-lo),0,'f',2);
        if(i+1==r.rows.size())break;
    }
    return QString("<p>%1　%2 至 %3</p><svg viewBox='0 0 600 90'><polyline points='%4' stroke='#1864a3' fill='none' stroke-width='1.5'/></svg>")
        .arg(text(r.columns[j].title).toHtmlEscaped(),reading(r.columns[j],lo),reading(r.columns[j],hi),path);
}
QByteArray bom(const QString& data){return QByteArray::fromHex("efbbbf")+data.toUtf8();}
}  // namespace

QString caseTitle(const TrialSet& v,int i) {return axisName(v.setup,v.batch.cases.at(size_t(i)).setup);}
bool exportCase(const QString& file,const Result& r,QString& error,const QVector<int>& selection) {
    if(r.rows.empty()){error="此工况没有可导出的采样。";return false;}
    QVector<int> cols{0};
    for(int i=1;i<int(r.columns.size());++i) if(selection.isEmpty()||selection.contains(i))cols<<i;
    QSaveFile f(file);
    if(!f.open(QIODevice::WriteOnly)){error=f.errorString();return false;}
    f.write(QByteArray::fromHex("efbbbf"));
    QVector<double> factors;
    QStringList labels;
    for(int col:cols) {
        const auto& c=r.columns[size_t(col)];
        factors<<display(c.key,c.unit).multiplier;
        labels<<csvCell(columnName(c));
    }
    f.write(labels.join(',').toUtf8()+"\r\n");
    QByteArray buf;
    for(const auto& v:r.rows) {
        for(int i=0;i<cols.size();++i) {
            if(i)buf+=',';
            buf+=QByteArray::number(v[size_t(cols[i])]*factors[i],'g',16);
        }
        buf+="\r\n";
        if(buf.size()>262144) {
            if(f.write(buf)!=buf.size()){error=f.errorString();return false;}
            buf.clear();
        }
    }
    if(f.write(buf)!=buf.size()||!f.commit()){error=f.errorString();return false;}
    error.clear();return true;
}
bool exportBatch(const QString& path,const TrialSet& v,QString& error) {
    const QFileInfo file(path);
    if(file.exists() || !file.dir().exists() || file.fileName().isEmpty()) {
        error="请选择一个新的输出文件夹，已有目录将保留。";return false;
    }
    QTemporaryDir temporary(file.dir().filePath(".aircraft-XXXXXX"));
    if(!temporary.isValid()){error=temporary.errorString();return false;}
    QDir root(temporary.path());
    if(!v.setup.save(root.filePath("批算方案.airsystem.json"),error))return false;
    const auto metrics=metricColumns(v);
    QStringList labels{"工况","状态","原因","采样数"};
    for(auto& m:metrics)labels<<columnName(m);
    for(auto& title:labels)title=csvCell(title);
    QString summary=labels.join(',')+"\r\n";
    auto page=QString::fromUtf8(R"(<html lang="zh-CN"><meta charset="utf-8"><title>航空系统试验</title>
<style>body{font:15px "Microsoft YaHei",sans-serif;max-width:1040px;margin:32px auto;color:#193146}
h1{font-size:24px}h2{font-size:18px;border-bottom:2px solid #255d86;padding:8px 0}table{border-collapse:collapse;width:100%}
th,td{text-align:left;border-bottom:1px solid #d4dde4;padding:6px 10px}th{background:#eef3f8}
a{margin-right:18px;color:#155992}svg{width:640px;max-width:100%;background:#f8fafc}
p{line-height:1.6}section{break-inside:avoid}@media print{a{display:none}}</style><body>)");
    const auto& a=v.setup.plane;
    page+="<h1>"+text(a.name).toHtmlEscaped()+" · "+text(sys::title(a.test))+"</h1><p>"+text(sys::modelScope(a.test))+"</p>";
    page+="<p>本报告采用输入方案中的工程参数，结果限于所选模型的适用范围。</p>";
    page+="<a href='批算方案.airsystem.json'>复算方案</a><a href='指标对比.csv'>指标对比</a>";
    if(v.batch.cancelled)page+="<p>批算已取消，仅列出已开始的工况。</p>";
    if(!a.gears.empty()) {
        page+="<h2>装配关系</h2><table><tr><th>安装口</th><th>起落架</th><th>构型</th><th>机轮数</th><th>全伸高度 (mm)</th></tr>";
        for(auto& g:a.gears)page+=QString("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
            .arg(text(g.socket).toHtmlEscaped(),text(g.name).toHtmlEscaped(),styleTitle(g.style)).arg(int(g.wheels.size())).arg(g.length_m*1e3);
        page+="</table>";
    }
    for(int i=0;i<int(v.batch.cases.size());++i) {
        const auto& c=v.batch.cases[size_t(i)];
        const auto& r=c.data;
        const auto caption=caseTitle(v,i);
        const QString sub=QString("工况%1").arg(i+1,2,10,QLatin1Char('0'));
        if(!root.mkdir(sub)){error="无法创建工况文件夹。";return false;}
        QDir folder(root.filePath(sub));
        Setup one;one.plane=c.setup;
        if(!writeFile(folder.filePath("输入.airsystem.json"),QJsonDocument(one.encode()).toJson(),error))return false;
        if(!r.rows.empty() && !exportCase(folder.filePath("采样.csv"),r,error))return false;
        QStringList row{csvCell(caption),csvCell(state(r)),csvCell(text(r.issue.message)),QString::number(int(r.rows.size()))};
        for(auto& m:metrics)row<<metricText(r,m,16);
        summary+=row.join(',')+"\r\n";
        QString data="指标,数值,单位\r\n",events="时间 (s),事件\r\n";
        page+="<section><h2>"+caption.toHtmlEscaped()+"　"+state(r)+"</h2>";
        if(!r.complete)page+="<p>"+text(r.issue.message).toHtmlEscaped()+"</p>";
        page+="<a href='"+sub+"/输入.airsystem.json'>工况输入</a>";
        if(!r.rows.empty())page+="<a href='"+sub+"/采样.csv'>全部采样</a>";
        page+="<a href='"+sub+"/事件.csv'>事件</a><a href='"+sub+"/指标.csv'>指标</a>"+sparkline(r,c.setup.test);
        if(!r.metrics.empty())page+="<table><tr><th>指标</th><th>数值</th></tr>";
        for(auto& q:r.metrics) {
            auto& m=q.quantity;auto u=display(m.key,m.unit);
            data+=csvCell(text(m.title))+","+u.format(q.value,16)+","+csvCell(u.label())+"\r\n";
            page+="<tr><td>"+text(m.title).toHtmlEscaped()+"</td><td>"+reading(m,q.value)+"</td></tr>";
        }
        if(!r.metrics.empty())page+="</table>";
        for(auto& e:r.events) events+=QString::number(e.time_s,'g',16)+","+csvCell(text(e.name))+"\r\n";
        if(!writeFile(folder.filePath("事件.csv"),bom(events),error) ||
           !writeFile(folder.filePath("指标.csv"),bom(data),error))return false;
        page+="</section>";
    }
    if(!writeFile(root.filePath("指标对比.csv"),bom(summary),error)||
       !writeFile(root.filePath("试验报告.html"),(page+"</body></html>").toUtf8(),error))return false;
    if(!file.dir().rename(root.dirName(),file.fileName())){error="无法保存到指定位置，请检查目录权限。";return false;}
    temporary.setAutoRemove(false);error.clear();return true;
}

namespace {
class Samples final:public QAbstractTableModel {
    const Result* r=nullptr;
  public:
    explicit Samples(QObject* owner):QAbstractTableModel(owner){}
    void select(const Result* next) {beginResetModel();r=next;endResetModel();}
    int rowCount(const QModelIndex& p=QModelIndex()) const override {return !p.isValid() && r?int(r->rows.size()):0;}
    int columnCount(const QModelIndex& p=QModelIndex()) const override {return !p.isValid() && r?int(r->columns.size()):0;}
    QVariant headerData(int section,Qt::Orientation direction,int role) const override {
        if(r && direction==Qt::Horizontal && (role==Qt::DisplayRole || role==Qt::ToolTipRole))
            return columnName(r->columns[size_t(section)]);
        return {};
    }
    QVariant data(const QModelIndex& i,int role) const override {
        if(!i.isValid() || !r)return {};
        if(role==Qt::TextAlignmentRole)return int(Qt::AlignRight|Qt::AlignVCenter);
        if(role!=Qt::DisplayRole && role!=Qt::ToolTipRole)return {};
        const auto& c=r->columns[size_t(i.column())];
        return display(c.key,c.unit).format(r->rows[size_t(i.row())][size_t(i.column())],role==Qt::ToolTipRole?15:8);
    }
};

class Plot final:public QWidget {
    Runs runs;
    QVector<int> shown;
    int active=0,index=0,frame=0,abscissa=0;
    QRectF area;
    double xlo=0,xhi=1,ylo=0,yhi=1;
    Air::Unit ux,uy;
    QPointF xy(const std::vector<double>& v) const {
        return {area.left()+area.width()*(v[size_t(abscissa)]*ux.multiplier-xlo)/(xhi-xlo),
                area.bottom()-area.height()*(v[size_t(index)]*uy.multiplier-ylo)/(yhi-ylo)};
    }
    void pick(QMouseEvent* e) {
        if(!(e->buttons()&Qt::LeftButton) || !area.contains(e->pos()))return;
        const auto& rows=runs->batch.cases[size_t(active)].data.rows;
        double best=std::numeric_limits<double>::max();int it=0;
        for(int i=0;i<int(rows.size());++i) {
            auto v=xy(rows[size_t(i)])-QPointF(e->pos());
            double d=std::abs(v.x())+(abscissa?std::abs(v.y()):0.);
            if(d<best){it=i;best=d;}
        }
        if(moveTo)moveTo(it);
    }
    void mousePressEvent(QMouseEvent* e)override{pick(e);}
    void mouseMoveEvent(QMouseEvent* e)override{pick(e);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.fillRect(rect(),palette().base());p.setRenderHint(QPainter::Antialiasing);
        p.setPen(palette().color(QPalette::Text));
        const auto& r=runs->batch.cases[size_t(active)].data;
        if(r.rows.empty() || index<0 || shown.isEmpty()) {
            area={};p.drawText(rect(),Qt::AlignCenter|Qt::TextWordWrap,r.rows.empty()?text(r.issue.message):"请勾选工况");return;
        }
        QFont face=font();face.setPixelSize(std::max(12,qRound(.54*heightUnit())));p.setFont(face);
        const double h=p.fontMetrics().height(),pad=.6*h;
        const auto cy=columnName(r.columns[size_t(index)]),cx=columnName(r.columns[size_t(abscissa)]);
        p.drawText(QRectF(pad,0,width()-2*pad,h*1.8),Qt::AlignVCenter|Qt::AlignLeft,cy);
        p.drawText(QRectF(pad,height()-1.6*h,width()-2*pad,h*1.5),Qt::AlignVCenter|Qt::AlignHCenter,cx);
        const double gutter=p.fontMetrics().horizontalAdvance("-8.8888e+04")+pad;
        area=QRectF(gutter,2.1*h,width()-gutter-2.9*h,height()-5.65*h);
        if(area.width()<20 || area.height()<20)return;
        auto label=[&](double value){return QString::number(std::abs(value)<1e-12?0:value,'g',7);};
        const int ticks=std::max(1,std::min({5,int(area.height()/(h*1.35)),int(area.width()/gutter)}));
        for(int i=0;i<=ticks;++i) {
            const double x=area.left()+area.width()*i/ticks,y=area.bottom()-area.height()*i/ticks;
            p.setPen(QPen(palette().color(QPalette::Midlight),1));
            p.drawLine(QPointF(x,area.top()),QPointF(x,area.bottom()));
            p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRectF(0,y-h*.65,gutter-pad,h*1.3),Qt::AlignVCenter|Qt::AlignRight,label(ylo+(yhi-ylo)*i/ticks));
            p.drawText(QRectF(x-3*h,area.bottom()+pad,6*h,h*1.4),Qt::AlignCenter,label(xlo+(xhi-xlo)*i/ticks));
        }
        p.save();p.setClipRect(area.adjusted(-4,-4,4,4));
        for(int i:shown) {
            const auto& data=runs->batch.cases[size_t(i)].data;
            if(data.rows.empty())continue;
            QPainterPath path;path.moveTo(xy(data.rows.front()));
            for(auto& row:data.rows)path.lineTo(xy(row));
            QPen pen(seriesColor(i),i==active?2.25:1.45);
            if(i>=8)pen.setStyle(Qt::PenStyle(2+(i/8-1)%3));
            p.setPen(pen);p.drawPath(path);
            if(data.rows.size()==1) {p.setBrush(seriesColor(i));p.drawEllipse(xy(data.rows.front()),3.8,3.8);p.setBrush(Qt::NoBrush);}
        }
        if(shown.contains(active) && frame>=0 && frame<int(r.rows.size())) {
            QPointF pt=xy(r.rows[size_t(frame)]);
            p.setPen(QPen(palette().color(QPalette::Text),1,Qt::DashLine));
            p.drawLine(QPointF(pt.x(),area.top()),QPointF(pt.x(),area.bottom()));
            p.setPen(QPen(seriesColor(active),2));p.setBrush(palette().base());p.drawEllipse(pt,4,4);
        }
        p.restore();
    }
  public:
    std::function<void(int)> moveTo;
    explicit Plot(Runs set):runs(std::move(set)) {
        setObjectName("mxFleetPlot");setMinimumHeight(6*heightUnit());setCursor(Qt::CrossCursor);
    }
    void marker(int i) {frame=i;update();}
    void choose(int which,int col,int x,const QVector<int>& visible) {
        shown=visible;active=which;index=col;abscissa=x;
        const auto& r=runs->batch.cases[size_t(which)].data;
        if(!r.rows.empty() && !shown.isEmpty() && index>=0) {
            const auto& a=r.columns[size_t(abscissa)];const auto& b=r.columns[size_t(index)];
            ux=display(a.key,a.unit);uy=display(b.key,b.unit);
            bool found=false;
            for(int i:visible)for(const auto& v:runs->batch.cases[size_t(i)].data.rows) {
                double px=v[size_t(abscissa)]*ux.multiplier,py=v[size_t(index)]*uy.multiplier;
                if(!found){xlo=xhi=px;ylo=yhi=py;found=true;}
                else {xlo=std::min(xlo,px);xhi=std::max(xhi,px);ylo=std::min(ylo,py);yhi=std::max(yhi,py);}
            }
            if (xlo==xhi){xlo-=.5;xhi+=.5;}
            const double margin=ylo==yhi ? .05*std::max(1.,std::abs(ylo)) : (yhi-ylo)*.06;
            ylo-=margin;yhi+=margin;
        }
        update();
    }
};

class Viewer final:public Dialog {
    Runs runs;
    int current=0,channel=1;
    Plot* plot;
    Projection* preview;
    int selectedGear=0;
    QTableWidget *cases,*metrics,*events;
    QTreeWidget* channels;
    QLineEdit* search;
    Samples* samples;
    QTableView* data;
    QComboBox* x;
    QSlider* frame;
    QLabel *readout,*message;
    QTabWidget* tabs;
    QTimer* timer;
    QPushButton *play,*save;
    bool loading=false;
    const Result& result() const {return runs->batch.cases.at(size_t(current)).data;}
    void status(QString s){message->setText(s);message->setToolTip(s);}
    void pause(){timer->stop();play->setText("播放");}
    void displaySample() {
        const auto& r=result();
        int i=frame->value();plot->marker(i);
        const auto& plane=runs->batch.cases[size_t(current)].setup;
        if(!plane.gears.empty())preview->bind(plane,selectedGear,&r,i);
        if(i>=int(r.rows.size()) || channel<0){readout->clear();return;}
        const auto& row=r.rows[size_t(i)];
        QString label=reading(r.columns.front(),row[0]);
        if(r.index("phase")>=0)label+="　"+text(r.labels.at(size_t(row[size_t(r.index("phase"))])));
        readout->setText(label+"　"+text(r.columns[size_t(channel)].title)+"  "+reading(r.columns[size_t(channel)],row[size_t(channel)]));
    }
    void refresh() {
        if(loading)return;
        QVector<int> shown;
        for(int i=0;i<cases->rowCount();++i)
            if(cases->item(i,0)->checkState()==Qt::Checked)shown<<i;
        int abscissa=std::max(0,x->currentData().toInt());
        plot->choose(current,channel,abscissa,shown);displaySample();
    }
    void pickCase(int i) {
        if(i<0 || loading)return;
        pause();loading=true;
        int oldX=x->currentData().toInt();
        current=i;
        const auto& r=result();
        samples->select(&r);x->clear();channels->clear();
        auto choose=channel>0 && channel<int(r.columns.size())?channel:preferred(r,runs->setup.plane.test);
        QTreeWidgetItem* chosen=nullptr;
        QMap<QString,QTreeWidgetItem*> parents;
        for(int j=0;j<int(r.columns.size());++j) {
            const auto& c=r.columns[size_t(j)];
            const auto name=columnName(c);
            x->addItem(name,j);
            data->setColumnWidth(j,std::max(4*heightUnit(),fontMetrics().horizontalAdvance(name)+heightUnit()));
            if(!j)continue;
            auto group=text(c.title).section(" · ",0,-2);
            if(group.isEmpty())group="试验结果";
            if(!parents.contains(group)) {
                auto* parent=new QTreeWidgetItem(channels,{group});
                parent->setFlags(parent->flags()&~Qt::ItemIsSelectable);
                parents.insert(group,parent);
            }
            auto* item=new QTreeWidgetItem(parents[group],{name.section(" · ",-1)});
            item->setData(0,Qt::UserRole,j);item->setToolTip(0,name);
            if(j==choose)chosen=item;
        }
        channel=choose;
        x->setCurrentIndex(std::max(0,x->findData(oldX)));
        if(chosen) {chosen->parent()->setExpanded(true);channels->setCurrentItem(chosen);channels->scrollToItem(chosen);}
        events->setRowCount(int(r.events.size()));
        for(int j=0;j<events->rowCount();++j) {
            auto& e=r.events[size_t(j)];
            events->setItem(j,0,new QTableWidgetItem(QString::number(e.time_s,'g',9)));
            events->setItem(j,1,new QTableWidgetItem(text(e.name)));
        }
        play->setEnabled(r.rows.size()>1);frame->setRange(0,std::max(0,int(r.rows.size())-1));
        frame->setValue(0);save->setEnabled(!r.rows.empty());
        status(r.issue?text(r.issue.message):QString());
        search->clear();loading=false;refresh();
    }
    void exportSelected() {
        auto path=QFileDialog::getSaveFileName(this,"导出采样数据",QString(),"采样数据 (*.csv)",nullptr,QFileDialog::DontUseNativeDialog);
        if(path.isEmpty())return;
        auto cols=data->selectionModel()->selectedColumns();
        QVector<int> selected;
        if(tabs->currentWidget()==data)for(const auto& c:cols)if(c.column()>0)selected<<c.column();
        if(tabs->currentIndex()==0 && channel>0){selected<<channel;if(x->currentData().toInt()>0)selected<<x->currentData().toInt();}
        QString error;
        if(!path.endsWith(".csv",Qt::CaseInsensitive))path+=".csv";
        status(exportCase(path,result(),error,selected)?"已导出 "+path:error);
    }
    void exportAll() {
        auto parent=QFileDialog::getExistingDirectory(this,"选择结果存放位置",{},QFileDialog::DontUseNativeDialog);
        if(parent.isEmpty())return;
        QDir base(parent);
        QString name="航空试验结果";
        for(int i=2;base.exists(name);++i)name=QString("航空试验结果 (%1)").arg(i);
        auto path=base.filePath(name);QString error;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        bool ok=exportBatch(path,*runs,error);QApplication::restoreOverrideCursor();
        status(ok?"已导出 "+path:error);
    }

  public:
    explicit Viewer(QWidget* owner,Runs set):Dialog(owner),runs(std::move(set)) {
        setAttribute(Qt::WA_DeleteOnClose);setModal(false);setObjectName("mxFleetResults");
        const int h=heightUnit();
        setWindowTitle(text(runs->setup.plane.name)+" · 航空试验结果");
        auto* panel=new QWidget;
        auto* layout=new QVBoxLayout(panel);
        auto* parts=new QSplitter;parts->setChildrenCollapsible(false);
        layout->addWidget(parts,1);
        auto* left=new QWidget;
        auto* side=new QVBoxLayout(left);side->setContentsMargins(0,0,0,0);
        auto table=[&](const QString& id) {
            auto* w=new QTableWidget;
            w->setObjectName(id);w->verticalHeader()->hide();w->verticalHeader()->setDefaultSectionSize(h);
            w->setSelectionBehavior(QAbstractItemView::SelectRows);w->setEditTriggers(QAbstractItemView::NoEditTriggers);
            w->setSelectionMode(QAbstractItemView::SingleSelection);w->setAlternatingRowColors(true);
            w->horizontalHeader()->setDefaultAlignment(Qt::AlignVCenter|Qt::AlignLeft);
            return w;
        };
        const int n=int(runs->batch.cases.size());
        cases=table("mxFleetCases");cases->setColumnCount(2);
        cases->setHorizontalHeaderLabels({"对比工况","状态"});cases->setRowCount(n);
        cases->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        cases->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
        cases->setMinimumHeight(h*(1+std::min(4,n))+8);
        cases->setMaximumHeight(h*(1+std::min(6,n))+12);
        cases->verticalHeader()->setMinimumSectionSize(h-2);
        cases->verticalHeader()->setDefaultSectionSize(h);
        side->addWidget(cases);
        for(int i=0;i<n;++i) {
            const auto& c=runs->batch.cases[size_t(i)];
            auto* item=new QTableWidgetItem(caseTitle(*runs,i));
            item->setToolTip(item->text());
            item->setForeground(seriesColor(i));
            item->setCheckState(c.data.rows.empty()?Qt::Unchecked:Qt::Checked);
            if(c.data.rows.empty())item->setFlags(item->flags()&~Qt::ItemIsUserCheckable);
            cases->setItem(i,0,item);
            auto* summary=new QTableWidgetItem(state(c.data));
            summary->setToolTip(text(c.data.issue.message));cases->setItem(i,1,summary);
        }
        auto fitCases=[this,n,h]{
            const int rows=cases->verticalHeader()->defaultSectionSize();
            const int header=std::max(h,cases->horizontalHeader()->height());
            cases->setMaximumHeight(header+std::min(n,6)*rows+4);
            cases->setMinimumHeight(header+std::min(n,4)*rows+4);
        };
        QTimer::singleShot(0,this,fitCases);
        search=new QLineEdit;search->setPlaceholderText("筛选结果通道");search->setClearButtonEnabled(true);
        search->setObjectName("mxFleetFilter");side->addWidget(search);
        channels=new QTreeWidget;channels->setObjectName("mxFleetChannels");
        channels->setHeaderHidden(true);channels->setUniformRowHeights(true);
        channels->setAlternatingRowColors(true);side->addWidget(channels,1);
        parts->addWidget(left);
        tabs=new QTabWidget;tabs->setObjectName("mxFleetResultTabs");parts->addWidget(tabs);
        auto* page=new QWidget;auto* graph=new QVBoxLayout(page);
        auto* axis=new QHBoxLayout;
        x=new QComboBox;x->setObjectName("mxFleetX");x->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        axis->addWidget(new QLabel("横轴"));axis->addWidget(x,1);
        graph->addLayout(axis);
        auto* stack=new QSplitter(Qt::Vertical);
        preview=new Projection;preview->setObjectName("mxFleetPlayback");
        preview->onSelect=[this](int j){selectedGear=j;displaySample();};
        stack->addWidget(preview);
        preview->setVisible(!runs->setup.plane.gears.empty());
        plot=new Plot(runs);stack->addWidget(plot);stack->setSizes({8*h,11*h});
        graph->addWidget(stack,1);
        readout=new QLabel;readout->setObjectName("mxFleetCursor");readout->setWordWrap(true);
        graph->addWidget(readout);
        auto* controls=new QHBoxLayout;
        frame=new QSlider(Qt::Horizontal);frame->setObjectName("mxFleetFrame");
        play=new QPushButton("播放");play->setObjectName("mxFleetPlay");
        controls->addWidget(play);controls->addWidget(frame,1);graph->addLayout(controls);
        timer=new QTimer(this);timer->setInterval(33);
        tabs->addTab(page,"曲线对比");
        metrics=table("mxFleetMetrics");tabs->addTab(metrics,"指标对比");
        const auto cols=metricColumns(*runs);
        metrics->setColumnCount(n+1);metrics->setRowCount(cols.size());
        QStringList titles{"指标"};
        for(int i=0;i<n;++i)titles<<caseTitle(*runs,i);
        metrics->setHorizontalHeaderLabels(titles);
        for(int j=0;j<cols.size();++j) {
            metrics->setItem(j,0,new QTableWidgetItem(columnName(cols[j])));
            for(int i=0;i<n;++i) {
                auto v=metricText(runs->batch.cases[size_t(i)].data,cols[j]);
                auto* item=new QTableWidgetItem(v.isEmpty()?"—":v);
                item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);metrics->setItem(j,i+1,item);
            }
        }
        metrics->resizeColumnsToContents();
        events=table("mxFleetEvents");events->setColumnCount(2);events->setHorizontalHeaderLabels({"时间 (s)","事件"});
        events->horizontalHeader()->setStretchLastSection(true);events->setColumnWidth(0,5*h);
        tabs->addTab(events,"事件");
        data=new QTableView;data->setObjectName("mxFleetSamples");data->setAlternatingRowColors(true);
        samples=new Samples(this);data->setModel(samples);data->setSelectionBehavior(QAbstractItemView::SelectColumns);
        data->setSelectionMode(QAbstractItemView::ExtendedSelection);data->verticalHeader()->hide();
        data->verticalHeader()->setDefaultSectionSize(h);
        tabs->addTab(data,"采样数据");
        auto* commands=new QHBoxLayout;
        message=new QLabel;message->setWordWrap(true);message->setMinimumWidth(0);message->setObjectName("mxFleetResultStatus");
        commands->addWidget(message,1);
        save=new QPushButton("导出当前曲线");save->setObjectName("mxFleetSeries");
        commands->addWidget(save);
        auto* all=new QPushButton("导出整组");all->setObjectName("mxFleetExport");commands->addWidget(all);
        auto* closeButton=new QPushButton("关闭");commands->addWidget(closeButton);layout->addLayout(commands);
        connect(all,&QPushButton::clicked,this,[this]{exportAll();});
        connect(save,&QPushButton::clicked,this,[this]{exportSelected();});
        connect(closeButton,&QPushButton::clicked,this,&QDialog::close);
        connect(cases,&QTableWidget::currentCellChanged,this,[this](int row,int,int,int){pickCase(row);});
        connect(cases,&QTableWidget::itemChanged,this,[this](QTableWidgetItem*){refresh();});
        connect(x,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(frame,&QSlider::valueChanged,this,[this]{displaySample();});
        connect(play,&QPushButton::clicked,this,[this]{
            if(timer->isActive())return pause();
            if(frame->value()>=frame->maximum())frame->setValue(0);
            timer->start();play->setText("暂停");
        });
        connect(timer,&QTimer::timeout,this,[this]{
            const int delta=std::max(1,int(.033/runs->setup.plane.settings.sample_s));
            frame->setValue(std::min(frame->maximum(),frame->value()+delta));
            if(frame->value()>=frame->maximum())pause();
        });
        connect(tabs,&QTabWidget::currentChanged,this,[this](int tab){
            if(tab)pause();
            save->setText(tab==0?"导出当前曲线":"导出采样数据");
            save->setToolTip(tab==3?"选中多列可仅导出所选通道，未选择时导出全部。":"");
        });
        connect(search,&QLineEdit::textChanged,this,[this](const QString& needle) {
            for(int i=0;i<channels->topLevelItemCount();++i) {
                auto* group=channels->topLevelItem(i);
                int count=0;
                for(int j=0;j<group->childCount();++j) {
                    auto* child=group->child(j);
                    const bool visible=child->toolTip(0).contains(needle,Qt::CaseInsensitive);
                    child->setHidden(!visible);if(visible)++count;
                }
                group->setHidden(count==0);
                if(count && !needle.isEmpty())group->setExpanded(true);
            }
        });
        connect(channels,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* item,QTreeWidgetItem*){
            if(loading || !item || !item->parent())return;
            channel=item->data(0,Qt::UserRole).toInt();
            const auto id=text(result().columns[size_t(channel)].key);
            if(id.startsWith("gear"))selectedGear=id.section('.',0,0).mid(4).toInt()-1;
            tabs->setCurrentIndex(0);refresh();
        });
        connect(events,&QTableWidget::cellDoubleClicked,this,[this](int row,int) {
            const auto& r=result();if(r.rows.empty())return;
            auto it=std::lower_bound(r.rows.begin(),r.rows.end(),r.events[size_t(row)].time_s,
                        [](const std::vector<double>& v,double t){return v.front()<t;});
            frame->setValue(std::min(frame->maximum(),int(it-r.rows.begin())));tabs->setCurrentIndex(0);
        });
        connect(data,&QTableView::doubleClicked,this,[this](const QModelIndex& i) {
            frame->setValue(i.row());tabs->setCurrentIndex(0);
            if(i.column()>0)for(QTreeWidgetItemIterator it(channels);*it;++it)
                if((*it)->data(0,Qt::UserRole).toInt()==i.column()){channels->setCurrentItem(*it);break;}
        });
        plot->moveTo=[this](int j){pause();frame->setValue(j);};
        channel=-1;cases->setCurrentCell(firstGood(*runs),0);
        if(runs->setup.plane.test==sys::Test::Static)tabs->setCurrentIndex(1);
        setContentWidget(panel);
        const QRect bounds(owner->mapToGlobal({}),owner->size());
        resize(std::min(bounds.width()-h,50*h),std::min(bounds.height()-h,29*h));
        parts->setSizes({15*h,34*h});move(bounds.center()-QPoint(width()/2,height()/2));
    }
};
}  // namespace
QDialog* inspect(QWidget* parent,Runs runs) {
    if(!runs || runs->batch.cases.empty())return nullptr;
    auto* viewer=new Viewer(parent,std::move(runs));viewer->show();return viewer;
}
}  // namespace MxMotionExt::Trial::Fleet
