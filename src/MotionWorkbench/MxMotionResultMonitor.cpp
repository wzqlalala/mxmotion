#include "MxReadoutGeometry.h"
#include "MotionCurveTicks.h"
#include "MotionReadoutMenu.h"
#include "MotionResultIdentity.h"
#include "NativeCableReport.h"
#include <QFileInfo>
#include "Engine/NativeBodyLoads.h"
#include "MxMotionWorkbench.h"
#include "MxMotionResultLabels.h"
#include "NativePhysicalInput.h"
#include "NativeMeasurementReplay.h"
#include "MotionCore/MxMeasurementSurface.h"
#include "MotionCore/MxMotionCadLinks.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include "UiMetrics.h"
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QSaveFile>
#include <QMouseEvent>
#include <QSplitter>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include "mFramelessDialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QToolButton>
#include <QMenu>
#include <QDoubleSpinBox>
#include <QQuaternion>
#include <QTableView>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace MxMotionUi {
namespace {
using namespace MotionOcc;
enum Column { Watch, Object, Quantity, Current, Unit, Minimum, MinTime, Maximum, MaxTime, Count };
QString format(double x,int digits=9) {
    return std::isfinite(x)?QString::number(x,'g',digits):QStringLiteral("—");
}
QString quoted(QString text) {
    // 电子表格打开自定义对象名时按文本处理。
    text.replace('"',"\"\"");
    if(!text.isEmpty() && QString("=-+@\t\r").contains(text.at(0))) text.prepend('\'');
    return "\""+text+"\"";
}
QString convertedUnit(QString original) {
    static const QMap<QString,QString> si{{"mm","m"},{"N·mm","N·m"},{"N*mm","N·m"},{"mm/s","m/s"},
        {"mm/s²","m/s²"},{"mm/s^2","m/s²"},{"°","rad"},{"°/s","rad/s"},{"°/s²","rad/s²"},
        {"MPa","Pa"},{"kPa","Pa"},{"mm²","m²"},{"mm³","m³"}};
    return si.value(original,original);
}
QString sensorLabel(const QJsonObject& s) {
    const auto var=s.value("variable").toString();
    static const QMap<QString,QString> labels{
        {"Distance","两点距离"},{"RelVelocity","距离变化率"},{"RelAcceleration","距离二阶导数"},
        {"DeltaPosition","位置 B − A"},{"DeltaVelocity","速度 B − A"},{"DeltaAcceleration","加速度 B − A"},
        {"Expression","自定义测量"},{"SurfaceDistance","点面最近距"},{"PointEdgeDistance","点线最近距"},
        {"EdgeEdgeDistance","线线最近距"},{"EdgeFaceDistance","线面最近距"},{"FaceFaceDistance","面面最近距"},{"SignedPlaneDistance","有向平面距"},{"Angle","相对转角"},
        {"SwingAngle","两轴摆角"},{"JointCoordinate","单自由度坐标"},{"JointRate","单自由度速度"},{"Position","测点位置"}};
    QString label=labels.value(var,resultVariableNames().value(var,"测量值"));
    if(s.value("useMomentPoint").toBool() && var.endsWith("Torque")) label+=" · 指定取矩点";
    if(s.value("coordSystem")=="BodyFixed" && !var.startsWith("JointReaction"))
        label.replace("全局系","").append(QString(" · 体 %1 坐标系").arg(s.value("referenceBodyId").toInt()));
    return label;
}

struct Readout {
    int channel=0,component=0;
    QString key,object,quantity,unit,domain;
    double factor=1;
    int decimals=-1;
    bool actionState=false;
    QString display(double v) const {
        if(actionState) return MotionCurveTicks::stateLabel(v);
        if(decimals<0 || !std::isfinite(v)) return format(v);
        return QString::number(v,'f',decimals);
    }
    bool preferred=false;
    mutable bool scanned=false;
    mutable int least=-1,greatest=-1;
    mutable int repeatMin=-1,repeatMax=-1;
    double value(const RigidResult* result,int frame) const {
        const double invalid=std::numeric_limits<double>::quiet_NaN();
        if(!result || frame<0 || frame>=int(result->frames.size()) || channel>=int(result->channels.size())) return invalid;
        const auto& c=result->channels[channel];
        const size_t idx=size_t(frame)*c.components;
        if(c.components<=0 || idx+c.components>c.values.size()) return invalid;
        if(component<0 && c.components==3)
            return std::hypot(c.values[idx],c.values[idx+1],c.values[idx+2])*factor;
        if(component<0 || component>=c.components) return invalid;
        return c.values[idx+component]*factor;
    }
    void extremes(const RigidResult* result,int begin,int end) const {
        if(scanned) return;
        scanned=true;
        double lo=std::numeric_limits<double>::infinity(),hi=-lo;
        for(int i=begin;i<=end;++i) {
            const double v=value(result,i);
            if(!std::isfinite(v)) continue;
            if(v<lo) {least=i;lo=v;}
            if(v>hi) {greatest=i;hi=v;}
        }
    }
};

class ReadoutModel final : public QAbstractTableModel {
public:
    explicit ReadoutModel(MxMotionWorkbench* owner,QObject* parent):QAbstractTableModel(parent),wb(owner) {}
    int columnCount(const QModelIndex& = {}) const override {return Count;}
    int rowCount(const QModelIndex& = {}) const override {return visible.size();}
    QVariant headerData(int i,Qt::Orientation o,int role) const override {
        if(o!=Qt::Horizontal || role!=Qt::DisplayRole) return {};
        static const QStringList headers{"关注","对象","测量量与分量","当前值","单位","最小值","时刻 / s","最大值","时刻 / s"};
        return headers.value(i);
    }
    QVariant data(const QModelIndex& idx,int role) const override {
        if(!idx.isValid() || idx.row()>=visible.size()) return {};
        const auto* r=wb->lastSolvedResult();
        if(!r) return {};
        const auto& item=rows[visible[idx.row()]];
        const int col=idx.column();
        if(role==Qt::UserRole) return item.key;
        if(role==Qt::UserRole+1 && col==Current) return item.value(r,frame);
        if(role==Qt::ToolTipRole) {
            if(col>=Minimum) return QStringLiteral("双击定位到对应原始帧。再次双击可依次查找相同的极值。");
            if(col==Unit) return QStringLiteral("双击设置本行显示单位和小数位数，导出保留原精度。");
            return item.object+" · "+item.quantity+"\n"+item.key;
        }
        if(role==Qt::CheckStateRole && col==Watch) return watched.contains(item.key)?Qt::Checked:Qt::Unchecked;
        if(role==Qt::TextAlignmentRole && col>=Current) return int(Qt::AlignVCenter|(col==Unit?Qt::AlignHCenter:Qt::AlignRight));
        if(role!=Qt::DisplayRole) return {};
        if(col>=Minimum) item.extremes(r,first,last);
        switch(col) {
        case Object:return item.object;
        case Quantity:return item.quantity;
        case Current:return item.display(item.value(r,frame));
        case Unit:return item.unit;
        case Minimum:return item.display(item.value(r,item.least));
        case Maximum:return item.display(item.value(r,item.greatest));
        case MinTime:case MaxTime: {
            const int visited=col==MinTime?item.repeatMin:item.repeatMax;
            const int i=visited>=0?visited:(col==MinTime?item.least:item.greatest);
            return i>=0 && i<int(r->frames.size())?format(r->frames[i].seconds):QStringLiteral("—");
        }
        default:return {};
        }
    }
    Qt::ItemFlags flags(const QModelIndex& idx) const override {
        auto f=QAbstractTableModel::flags(idx);
        if(idx.column()==Watch) f|=Qt::ItemIsUserCheckable;
        return f;
    }
    bool setData(const QModelIndex& idx,const QVariant& check,int role) override {
        if(!idx.isValid() || idx.column()!=Watch || role!=Qt::CheckStateRole || idx.row()>=visible.size()) return false;
        auto key=rows[visible[idx.row()]].key;
        if(check.toInt()==Qt::Checked) watched.insert(key); else watched.remove(key);
        if(onlyWatched) filter();
        else emit dataChanged(idx,idx,{Qt::CheckStateRole});
        if(persist) persist();
        return true;
    }
    void setFrame(int i) {
        frame=i;
        if(!visible.isEmpty()) emit dataChanged(index(0,Current),index(rowCount()-1,Current),{Qt::DisplayRole});
    }
    void filter() {
        beginResetModel();visible.clear();
        for(int i=0;i<rows.size();++i) {
            const auto& item=rows[i];
            if(onlyWatched && !watched.contains(item.key)) continue;
            if(!domain.isEmpty() && domain!=item.domain) continue;
            if(!query.isEmpty() && !(item.object+" "+item.quantity+" "+item.key).contains(query,Qt::CaseInsensitive)) continue;
            visible.append(i);
        }
        endResetModel();
    }
    void reload() {
        beginResetModel();
        rows.clear(); visible.clear(); watched.clear();
        const auto* r=wb->lastSolvedResult();
        frame=wb->currentAnimationFrameIndex(); first=0;last=r?int(r->frames.size())-1:-1;
        const auto config=wb->motionDocument().root.value("measurementView").toObject();
        for(auto v:config.value("watched").toArray()) watched.insert(v.toString());
        if(r) {
            const auto& model=wb->lastPreparedInput()->document.root.isEmpty()?wb->motionDocument():wb->lastPreparedInput()->document;
            const auto extensions=MotionOcc::bodyLoadSignals(model);
            for(size_t i=0;i<r->channels.size();++i) {
                const auto& c=r->channels[i];
                if(c.components<1) continue;
                const auto entity=MotionOcc::resultEntity(model,r->scenarioId,c.sourceType,c.sourceId);
                const bool sensor=c.sourceType=="sensors";
                const auto mode=entity.value("componentMode").toString("Magnitude");
                auto group=resultDomainNames().value(c.sourceType,{c.sourceType,c.sourceType});
                auto label=entity.value("name").toString(group.second+" #"+QString::number(c.sourceId));
                auto variable=sensor?sensorLabel(entity):resultVariableLabel(c.sourceType,c.variable);
                if(c.variable=="RulerPointA")variable="标尺 A 端坐标";
                if(c.variable=="RulerPointB")variable="标尺 B 端坐标";
                for (const auto& f:extensions) if (f.kind==c.sourceType && f.id==c.sourceId && f.variable==c.variable) {
                    group.second=f.group; label=f.name; variable=f.title;break;
                }
                for(int k=0;k<c.components+(c.components==3);++k) {
                    const bool mag=k==c.components;
                    Readout item;
                    item.channel=int(i); item.component=mag?-1:k;
                    item.actionState=c.sourceType=="actions" && c.variable=="ActionState";
                    item.domain=sensor?QStringLiteral("测量"):group.second;
                    item.key=MotionOcc::resultRowKey(r->scenarioId,c.sourceType,c.sourceId,c.variable,item.component);
                    if(c.sourceType=="actions" && wb->motionDocument().collection("scenarios").size()==1) {
                        const auto legacy=QString("actions/%1/%2/%3").arg(c.sourceId).arg(c.variable).arg(item.component);
                        if(watched.remove(legacy)) watched.insert(item.key);
                    }
                    item.object=sensor?QString("S%1 · %2").arg(c.sourceId).arg(label):label;
                    QString part;
                    if(c.components==3) part=mag?"模值":QString("XYZ").mid(k,1);
                    else if(c.components>1) part=QString::number(k+1);
                    item.quantity=part.isEmpty()?variable:variable+" · "+part;
                    item.unit=c.unit;
                    if(si) {
                        auto u=convertedUnit(c.unit);
                        if(u!=c.unit && convertPhysicalValue(1.,c.unit,u,item.factor)) item.unit=u;
                    }
                    const auto display=config.value("rowFormats").toObject().value(item.key).toObject();
                    const QString custom=display.value("unit").toString();
                    double scale=1;
                    if(!custom.isEmpty() && convertPhysicalValue(1,c.unit,custom,scale)) {
                        item.unit=custom;
                        item.factor=scale;
                    }
                    item.decimals=std::clamp(display.value("decimals").toInt(-1),-1,12);
                    item.preferred=sensor && c.variable=="SensorValue" && (part.isEmpty() || mode=="All" || (mag?mode=="Magnitude":part==mode));
                    if(item.preferred && !config.contains("watched")) watched.insert(item.key);
                    rows.append(item);
                }
            }
            std::stable_partition(rows.begin(),rows.end(),[](const auto& item){return item.preferred;});
        }
        endResetModel();
        filter();
    }
    bool interval(double t0,double t1) {
        auto* r=wb->lastSolvedResult();
        if(!r || !std::isfinite(t0) || !std::isfinite(t1) || t0>t1) return false;
        const auto& f=r->frames;
        auto lo=std::lower_bound(f.begin(),f.end(),t0-5e-12*std::max(1.,std::abs(t0)),[](const auto& p,double t){return p.seconds<t;});
        auto hi=std::upper_bound(f.begin(),f.end(),t1+5e-12*std::max(1.,std::abs(t1)),[](double t,const auto& p){return t<p.seconds;});
        if(lo>=hi) return false;
        first=int(lo-f.begin());last=int(hi-f.begin())-1;
        for(auto& row:rows) {row.scanned=false; row.least=row.greatest=row.repeatMin=row.repeatMax=-1;}
        if(rowCount())emit dataChanged(index(0,Minimum),index(rowCount()-1,MaxTime),{Qt::DisplayRole});
        return true;
    }
    void jump(int row,bool maximum) {
        const auto* r=wb->lastSolvedResult();
        if(!r || row<0 || row>=visible.size()) return;
        const auto& item=rows[visible[row]];
        item.extremes(r,first,last);
        const int peak=maximum?item.greatest:item.least;
        if(peak<0) return;
        auto& previous=maximum?item.repeatMax:item.repeatMin;
        int target=peak;
        for(int i=previous+1;previous>=0 && i<=last;++i)
            if(item.value(r,i)==item.value(r,peak)) {target=i;break;}
        previous=target;
        const auto position=index(row,maximum?MaxTime:MinTime);
        emit dataChanged(position,position,{Qt::DisplayRole});
        wb->setAnimationPlaying(false);
        wb->seekAnimationFrame(target);
    }
    bool writeCsv(const QString& path,QString* error,const QVector<int>* subset=nullptr,int sample=-1) const {
        const auto& indices=subset?*subset:visible;
        const auto* r=wb->lastSolvedResult();
        auto fail=[&](const QString& message){if(error) *error=message; return false;};
        const int begin=sample>=0?sample:first,end=sample>=0?sample:last;
        if(!r || indices.isEmpty() || begin<0 || end<begin || end>=int(r->frames.size())) return fail("当前没有可以导出的通道。");
        for(const auto i:indices) if(i<0 || i>=rows.size())return fail("通道已变更，请重新选择。");
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly)) return fail(file.errorString());
        QTextStream stream(&file);
        stream.setCodec("UTF-8");stream.setGenerateByteOrderMark(true);
        stream<<QStringLiteral("帧,时间 [s]");
        for(int i:indices) {
            const auto& item=rows[i];
            const auto unitLabel=item.unit.isEmpty()?QString():" ["+item.unit+"]";
            const auto header=item.object+" · "+item.quantity+unitLabel+" ("+item.key+")";
            stream<<','<<quoted(header);
        }
        stream<<"\r\n";
        for(int f=begin;f<=end;++f) {
            stream<<f+1<<','<<format(r->frames[f].seconds,17);
            for(int i:indices) {
                const double v=rows[i].value(r,f);
                stream<<',';
                if(std::isfinite(v)) stream<<format(v,17);
            }
            stream<<"\r\n";
        }
        stream.flush();
        if(stream.status()!=QTextStream::Ok || !file.commit()) return fail(file.errorString());
        if(error) error->clear();return true;
    }
    QVector<Readout> rows;
    QVector<int> visible;
    QSet<QString> watched;
    QString query,domain;
    int frame=0,first=0,last=-1;
    bool onlyWatched=false,si=false;
    std::function<void()> persist;
private:
    MxMotionWorkbench* wb;
};

// 右侧曲线与数值共用相同的帧、单位及选区，非等间距帧按实际时刻绘制。
// 每个像素列保留首次、极小、极大和末次样本的先后顺序；鼠标始终查找原始帧。
class ReadoutTrend final: public QWidget {
public:
    ReadoutTrend(MxMotionWorkbench* owner,ReadoutModel* data,QTableView* source)
        :wb(owner),model(data),table(source) {
        setObjectName("mxReadoutTrend");
        setMinimumSize(268,112);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        setToolTip("单击或拖动定位到原始帧，移动指针查看数值。");
        connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,this,[this]{resetCurve();});
        connect(model,&QAbstractTableModel::modelReset,this,[this]{resetCurve();});
    }
protected:
    void resizeEvent(QResizeEvent*) override {resetCurve();}
    void mousePressEvent(QMouseEvent* e) override {if (e->button()==Qt::LeftButton) point(e->pos(),true);}
    void mouseMoveEvent(QMouseEvent* e) override {point(e->pos(),e->buttons().testFlag(Qt::LeftButton));}
    void leaveEvent(QEvent*) override {hover=-1;update();}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto fg=palette().color(QPalette::Text);
        const auto line=palette().color(QPalette::Mid);
        const auto accent=palette().color(QPalette::Highlight);
        p.fillRect(rect(),palette().base());
        p.setPen(line);p.drawRect(rect().adjusted(0,0,-1,-1));
        const auto* r=wb->lastSolvedResult();
        int index=table->currentIndex().row();
        if (index<0 && model->rowCount()) index=0;
        p.setPen(fg);
        if (!r || index<0 || index>=model->rowCount() || model->last<model->first ||
            model->last>=int(r->frames.size())) {
            p.drawText(rect(),Qt::AlignCenter,"请选择有数据的测量行");
            return;
        }
        const auto& item=model->rows[model->visible[index]];
        item.extremes(r,model->first,model->last);
        if (item.greatest<0 || item.least<0 || model->last==model->first) {
            p.drawText(rect(),Qt::AlignCenter,"区间内没有足够的有效帧");
            return;
        }
        const auto first=r->frames[model->first].seconds,last=r->frames[model->last].seconds;
        if (!(last>first)) return;
        double hi=item.value(r,item.greatest),lo=item.value(r,item.least);
        if (item.actionState) MotionCurveTicks::stateBounds(lo,hi);
        else MotionCurveTicks::expandConstant(lo,hi);
        const int row=qMin((height()-8)/4,fontMetrics().height()+2);
        const int axisHeight=height()-2*row-2*((row+1)/2)-8;
        const auto ticks=item.actionState
            ? MotionCurveTicks::stateAxis(lo,hi,axisHeight,row+2)
            : MotionCurveTicks::vertical(lo,hi,axisHeight,2.*row);
        int gutter=15;
        for(const auto& tick:ticks) gutter=std::max(gutter,fontMetrics().horizontalAdvance(tick.label)+15);
        const QRectF bounds(gutter,row+(row+1)/2+4,width()-gutter-14,axisHeight);
        if (bounds!=area) {area=bounds;dirty=true;}
        if (area.width()<48 || area.height()<25) return;
        const int marker=hover>=model->first && hover<=model->last?hover:model->frame;
        const bool inRange=marker>=model->first && marker<=model->last;
        const auto value=inRange?item.value(r,marker):NAN;
        const QString current=inRange?format(r->frames[marker].seconds,6)+" s   "+item.display(value)+" "+item.unit:"当前帧在区间外";
        const auto right=std::min(width()*2/3,fontMetrics().horizontalAdvance(current)+16);
        const auto title=item.object+" · "+item.quantity;
        p.drawText(QRect(8,2,width()-right-10,row),Qt::AlignVCenter,fontMetrics().elidedText(title,Qt::ElideRight,width()-right-12));
        p.drawText(QRect(width()-right,2,right-6,row),Qt::AlignRight|Qt::AlignVCenter,fontMetrics().elidedText(current,Qt::ElideMiddle,right-8));
        for (const auto& tick:ticks) {
            const auto y=area.bottom()-tick.position*area.height();
            p.setPen(line);p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            p.setPen(fg);p.drawText(QRectF(1,y-row*.5,gutter-7,row),Qt::AlignRight|Qt::AlignVCenter,tick.label);
        }
        QRectF axis(gutter,area.bottom()+(row+1)/2+2,area.width(),row);
        const auto times=MotionCurveTicks::labels(first,last,1);
        const int left=fontMetrics().horizontalAdvance(times.first())+5;
        const int tickRight=fontMetrics().horizontalAdvance(times.last())+5;
        if(axis.width()<left+tickRight+fontMetrics().horizontalAdvance("时间 / s")) axis.setLeft(5);
        const bool both=axis.width()>=left+tickRight;
        if (axis.width()>=left) p.drawText(axis,Qt::AlignLeft|Qt::AlignVCenter,times.first());
        if (both) p.drawText(axis,Qt::AlignRight|Qt::AlignVCenter,times.last());
        const auto space=axis.adjusted(left,0,both?-tickRight:0,0);
        if(space.width()>=fontMetrics().horizontalAdvance("s"))
            p.drawText(space,Qt::AlignCenter,space.width()>=fontMetrics().horizontalAdvance("时间 / s")?"时间 / s":"s");
        auto pt=[&](int i,double v) {
            return QPointF(area.left()+area.width()*MotionCurveTicks::fraction(r->frames[i].seconds,first,last),
                           area.bottom()-area.height()*MotionCurveTicks::fraction(v,lo,hi));
        };
        if (dirty) {
            path=QPainterPath();
            int column=-1,start=-1,end=-1,low=-1,high=-1;
            bool connected=false;
            auto flush=[&]{
                if (start<0) return;
                std::array<int,4> ids{start,std::min(low,high),std::max(low,high),end};
                int previous=-1;
                for (int id:ids) if(id!=previous) {
                    const auto point=pt(id,item.value(r,id));
                    if (!connected) path.moveTo(point);
                    else {
                        if (item.actionState) path.lineTo(point.x(),path.currentPosition().y());
                        path.lineTo(point);
                    }
                    previous=id;
                    connected=true;
                }
                start=-1;
            };
            for(int i=model->first;i<=model->last;++i) {
                const double v=item.value(r,i);
                if (!std::isfinite(v)) {flush();connected=false;continue;}
                const int x=int(pt(i,v).x());
                if (column!=x) flush();
                if (start<0) {start=low=high=i;column=x;}
                end=i;
                if (v<item.value(r,low)) low=i;
                if (v>item.value(r,high)) high=i;
            }
            flush();
            dirty=false;
        }
        p.setRenderHint(QPainter::Antialiasing,true);
        p.setPen(QPen(accent,1.8));
        p.drawPath(path);
        if (inRange && std::isfinite(value)) {
            const auto dot=pt(marker,value);
            p.setPen(QPen(fg,1,Qt::DashLine));
            p.drawLine(QPointF(dot.x(),area.top()),QPointF(dot.x(),area.bottom()));
            p.setPen(QPen(palette().base(),1.25));p.setBrush(accent);p.drawEllipse(dot,4.,4.);
        }
    }
private:
    void resetCurve() {dirty=true;hover=-1;area={};update();}
    void point(const QPoint& pos,bool seek) {
        const auto* r=wb->lastSolvedResult();
        if (area.width()<=0 || !r || model->last<=model->first || model->last>=int(r->frames.size())) return;
        const auto& f=r->frames;
        const double t=f[model->first].seconds+std::clamp((pos.x()-area.left())/area.width(),0.,1.)*
            (f[model->last].seconds-f[model->first].seconds);
        auto it=std::lower_bound(f.begin()+model->first,f.begin()+model->last+1,t,
            [](const auto& sample,double time){return sample.seconds<time;});
        hover=std::min(model->last,int(it-f.begin()));
        if (hover>model->first && t-f[hover-1].seconds<=f[hover].seconds-t) --hover;
        if (seek && hover!=model->frame) {wb->setAnimationPlaying(false);wb->seekAnimationFrame(hover);}
        update();
    }
    MxMotionWorkbench* wb;
    ReadoutModel* model;
    QTableView* table;
    QPainterPath path;
    QRectF area;
    int hover=-1;
    bool dirty=true;
};
} // namespace

class ReadoutTable final : public QTableView {
public:
    void fitQuantity() {
        if (fitting || !model() || model()->columnCount() < Count) return;
        fitting=true;
        const int minimum=qMax(142,fontMetrics().horizontalAdvance("全局系基本体反力 · Z")+20);
        int space=viewport()->width();
        for(int i=0;i<Count;++i)
            if(i!=Quantity && !isColumnHidden(i)) space-=columnWidth(i);
        auto* header=horizontalHeader();
        const auto mode=space>=minimum ? QHeaderView::Stretch : QHeaderView::Interactive;
        if(header->sectionResizeMode(Quantity)!=mode) {
            header->setSectionResizeMode(Quantity,mode);
            if(mode==QHeaderView::Interactive) setColumnWidth(Quantity,minimum);
        }
        fitting=false;
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QTableView::resizeEvent(event);
        fitQuantity();
    }
private:
    bool fitting=false;
};

class MxMotionResultMonitor final : public QWidget {
public:
    MxMotionResultMonitor(MxMotionWorkbench* owner,QWidget* parent):QWidget(parent),wb(owner) {
        setObjectName("mxMeasurementMonitor");
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(8,6,8,6);layout->setSpacing(5);
        auto* tools=new QHBoxLayout;
        tools->setSpacing(6);
        domain=new QComboBox;
        domain->setMinimumWidth(85); domain->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        search=new QLineEdit;
        search->setObjectName("mxMonitorSearch");search->setClearButtonEnabled(true);
        search->setPlaceholderText("查找对象或分量");
        only=new QCheckBox("只看关注");
        only->setObjectName("mxOnlyWatched");
        auto* compact=new QCheckBox("仅当前值");
        compact->setObjectName("mxCurrentOnly");
        compact->setToolTip("隐藏极值和对应时刻，保留当前值、单位和同屏曲线。");
        labels=new QCheckBox("视口标注");
        labels->setObjectName("mxMonitorHud");
        labels->setToolTip("显示关注项。距离标尺跟随测量端点，力箭头指示受力方向。关闭后仍可查看和导出数值。");
        auto* rowFormat=new QPushButton("格式…");
        rowFormat->setObjectName("mxReadoutFormat");
        rowFormat->setToolTip("为选中行指定单位与小数位。也可以双击单位单元格。");
        auto* units=new QComboBox;
        units->setObjectName("mxMonitorUnits"); units->addItems({"工程单位","国际单位"});
        auto* csv=new QToolButton;
        csv->setText("导出 CSV");
        csv->setToolButtonStyle(Qt::ToolButtonTextOnly);
        csv->setMinimumWidth(csv->fontMetrics().horizontalAdvance(csv->text())+36);
        csv->setMinimumHeight(MxFunctions::UiMetrics::controlHeight());
        csv->setObjectName("mxReadoutExport");
        csv->setPopupMode(QToolButton::MenuButtonPopup);
        auto* menu=new MxMotionUi::ReadoutExportMenu(csv);
        auto* filtered=menu->addAction("当前筛选的通道…");
        auto* picked=menu->addAction("选中的行…");
        picked->setObjectName("mxExportSelected");
        auto* sample=menu->addAction("选中行的当前帧…");
        sample->setObjectName("mxExportSelectedFrame");
        auto* annotation=menu->addAction("关注项与标注坐标…");
        annotation->setObjectName("mxSaveReadoutGeometry");
        auto* bends=menu->addAction("线缆弯曲检查…");
        bends->setObjectName("mxExportCableBend");
        bends->setToolTip("导出所选时间区间内柔性线缆的最小半径、弧长位置、坐标和检查结果。");
        csv->setMenu(menu);
        csv->setToolTip("导出区间时程。展开菜单可导出选中行、当前帧和标注坐标。");
        auto* inlineCurve=new QCheckBox("同屏曲线");
        inlineCurve->setObjectName("mxInlineCurve");
        inlineCurve->setToolTip("在数值表旁显示当前行的曲线，竖线跟随回放时刻。");
        auto* curve=new QPushButton("详细曲线");
        curve->setToolTip("在函数与曲线窗口打开选中通道，也可双击测量行。");
        auto* copy=new QPushButton("复制");
        tools->addWidget(domain);tools->addWidget(search,1);tools->addWidget(only);tools->addWidget(compact);
        tools->addWidget(inlineCurve);tools->addWidget(units);tools->addWidget(curve);tools->addWidget(copy);tools->addWidget(csv);
        layout->addLayout(tools);
        table=new ReadoutTable;
        table->setObjectName("mxReadoutTable");
        table->setSelectionBehavior(QTableView::SelectRows);
        table->setSelectionMode(QTableView::ExtendedSelection);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        table->setAlternatingRowColors(true);
        table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        model=new ReadoutModel(wb,this);
        table->setModel(model);
        table->horizontalHeader()->setMinimumSectionSize(40);
        table->horizontalHeader()->setSectionResizeMode(Quantity,QHeaderView::Stretch);
        auto* split=new QSplitter(Qt::Horizontal);
        split->setChildrenCollapsible(false);
        split->addWidget(table);
        trend=new ReadoutTrend(wb,model,table);
        split->addWidget(trend);
        split->setSizes({710,385});
        trend->hide();
        layout->addWidget(split,1);
        connect(inlineCurve,&QCheckBox::toggled,this,[this,split](bool on) {
            if (on) {
                if(!table->currentIndex().isValid() && model->rowCount()) table->selectRow(0);
            }
            trend->setVisible(on);
            if (on) split->setSizes({int(.64*split->width()),int(.36*split->width())});
        });
        // 科学计数法的指数和符号必须可读。表格较窄时保留分量名称，允许水平滚动。
        auto sizeColumns=[this](bool small) {
            const auto fm=table->fontMetrics();
            const int numeric=qMax(108,fm.horizontalAdvance("-1.23456789e-108")+16);
            const int seconds=qMax(82,fm.horizontalAdvance("0.123456789")+16);
            for(int c=0;c<Count;++c) {
                if(c==Quantity)continue;
                const int width=c==Watch?qMax(46,fm.horizontalAdvance("关注")+18):
                    c==Unit?qMax(small?62:72,fm.horizontalAdvance("N·mm")+16):
                    c==Object?qMax(small?132:158,fm.horizontalAdvance("J27 后撑杆与轮架")+18):
                    (c==MinTime || c==MaxTime)?seconds:numeric;
                table->setColumnWidth(c,width);
            }
            table->fitQuantity();
        };
        sizeColumns(false);
        connect(inlineCurve,&QCheckBox::toggled,this,sizeColumns);
        auto* strip=new QHBoxLayout;
        clock=new QLabel;
        clock->setObjectName("mxReadoutClock");
        clock->setTextInteractionFlags(Qt::TextSelectableByMouse);
        strip->addWidget(clock,1);
        auto* interval=new QPushButton("应用区间");
        auto* reset=new QPushButton("全程");
        range0=new QLineEdit; range1=new QLineEdit;
        range0->setObjectName("mxReadoutStart");range1->setObjectName("mxReadoutEnd");
        for(auto* el:{range0,range1}) el->setMaximumWidth(90);
        auto* arrows=new QPushButton("力箭头…");
        arrows->setObjectName("mxReadoutScale");
        arrows->setToolTip("设定全局力箭头长度比例。零值仅显示方向。");
        connect(arrows,&QPushButton::clicked,this,[this]{setForceScale();});
        strip->addWidget(labels);strip->addWidget(arrows);strip->addWidget(rowFormat);
        strip->addWidget(new QLabel("区间 / s"));strip->addWidget(range0);
        strip->addWidget(new QLabel("至"));strip->addWidget(range1);
        strip->addWidget(interval);strip->addWidget(reset);
        layout->addLayout(strip);
        connect(table,&QTableView::doubleClicked,this,[this](const QModelIndex& i) {
            if(i.column()==Unit) setRowFormat(i.row());
            else if(i.column()>=Minimum) model->jump(i.row(),i.column()>=Maximum);
            else if(i.column()>Watch) plot();
        });
        connect(labels,&QCheckBox::toggled,this,[this](bool visible){
            auto doc=wb->motionDocument();
            auto cfg=doc.root.value("measurementView").toObject();
            cfg["viewportLabels"]=visible;
            doc.root["measurementView"]=cfg;
            wb->commitMotionDocument(doc,"设置测量标注");
            tick();
        });
        connect(rowFormat,&QPushButton::clicked,this,[this]{setRowFormat(table->currentIndex().row());});
        connect(curve,&QPushButton::clicked,this,[this]{plot();});
        connect(search,&QLineEdit::textChanged,this,[this](QString q){model->query=q.trimmed();model->filter();tick();});
        connect(domain,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            model->domain=domain->currentData().toString();model->filter();tick();
        });
        connect(only,&QCheckBox::toggled,this,[this](bool on){model->onlyWatched=on;model->filter();tick();});
        connect(units,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
            model->si=i==1;
            const auto* result=wb->lastSolvedResult();
            const int a=model->first,b=model->last;
            model->reload();
            if(result && a>=0 && b>=a && b<int(result->frames.size()))
                model->interval(result->frames[a].seconds,result->frames[b].seconds);
            tick();
        });
        connect(compact,&QCheckBox::toggled,this,[this](bool on) {
            for(int c=Minimum;c<Count;++c) table->setColumnHidden(c,on);
            table->fitQuantity();
        });
        connect(interval,&QPushButton::clicked,this,[this]{setInterval();});
        connect(reset,&QPushButton::clicked,this,[this]{fullInterval();});
        connect(menu,&QMenu::aboutToShow,this,[this,filtered,picked,sample,annotation,bends] {
            const bool selected=table->selectionModel()->hasSelection();
            picked->setEnabled(selected);
            sample->setEnabled(selected);
            filtered->setEnabled(model->rowCount()>0);
            annotation->setEnabled(std::any_of(model->rows.cbegin(),model->rows.cend(),
                [this](const Readout& row){return model->watched.contains(row.key);}));
            bends->setVisible(MotionOcc::hasCableBendData(wb->lastSolvedResult()));
        });
        connect(filtered,&QAction::triggered,this,[this]{saveChannels(ExportKind::Filtered);});
        connect(picked,&QAction::triggered,this,[this]{saveChannels(ExportKind::Selected);});
        connect(sample,&QAction::triggered,this,[this]{saveChannels(ExportKind::Sample);});
        connect(annotation,&QAction::triggered,this,[this]{saveChannels(ExportKind::Anchors);});
        connect(bends,&QAction::triggered,this,[this]{saveChannels(ExportKind::Bends);});
        connect(csv,&QToolButton::clicked,this,[this]{saveChannels(ExportKind::Filtered);});
        connect(copy,&QPushButton::clicked,this,[this]{
            QStringList lines;
            auto selected=table->selectionModel()->selectedRows();
            std::sort(selected.begin(),selected.end(),[](auto a,auto b){return a.row()<b.row();});
            for(auto row:selected) {
                QStringList fields;
                for(int c=Object;c<Count;++c) if(!table->isColumnHidden(c)) fields<<model->index(row.row(),c).data().toString();
                lines<<fields.join("\t");
            }
            if(!lines.isEmpty()) QApplication::clipboard()->setText(lines.join("\n"));
        });
        model->persist=[this]{
            auto config=wb->motionDocument().root.value("measurementView").toObject();
            auto keys=model->watched.values();std::sort(keys.begin(),keys.end());
            config["watched"]=QJsonArray::fromStringList(keys);
            auto doc=wb->motionDocument();
            doc.root["measurementView"]=config;
            wb->commitMotionDocument(doc,"更新关注的测量");
            tick();
        };
    }

    bool writeCsv(const QString& path,QString* error) const {return model->writeCsv(path,error);}
    QVector<int> selectedRows() const {
        QVector<int> selection;
        for(const auto& i:table->selectionModel()->selectedRows())
            if(i.row()>=0 && i.row()<model->visible.size())selection.append(model->visible.at(i.row()));
        std::sort(selection.begin(),selection.end());
        return selection;
    }
    bool writeSelection(const QString& path,bool currentFrame,QString* error) const {
        const auto selected=selectedRows();
        const int sample=currentFrame?wb->currentAnimationFrameIndex():-1;
        if(currentFrame && sample<0) { if(error) *error="没有可导出的当前帧。"; return false; }
        return model->writeCsv(path,error,&selected,sample);
    }
    bool writeGeometryCsv(const QString& path,QString* error) const {
        const auto* r=wb->lastSolvedResult();
        const auto fail=[&](const QString& msg){if(error)*error=msg;return false;};
        if(!r || model->first<0 || model->last<model->first || model->last>=int(r->frames.size()))
            return fail("当前没有可导出的有效帧。");
        QVector<const Readout*> watched;
        for(const auto& item:model->rows)
            if(model->watched.contains(item.key) && item.channel<int(r->channels.size()))watched.append(&item);
        if(watched.isEmpty())return fail("请在数值监测中勾选关注项。");
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly))return fail(file.errorString());
        QTextStream stream(&file);
        stream.setCodec("UTF-8");stream.setGenerateByteOrderMark(true);
        stream<<QStringLiteral("帧,时间 [s],通道,对象,变量,数值,单位,标注类型,A X [mm],A Y [mm],A Z [mm],B X [mm],B Y [mm],B Z [mm],Fx [N],Fy [N],Fz [N],运行编号\r\n");
        const auto& doc=wb->lastPreparedInput()->document;
        const ReadoutGeometryIndex geometry(wb->isHistoricalResult()?nullptr:&doc,r->channels);
        for(int f=model->first;f<=model->last;++f) {
            const auto& frame=r->frames.at(f);
            for(const auto* item:watched) {
                const auto& c=r->channels.at(item->channel);
                const auto value=item->value(r,f);
                const auto g=geometry.resolve(frame.bodies,f,c,item->component);
                auto triple=[&](const Vector3d& p,bool valid) {
                    for(double x:p) {
                        stream<<',';
                        if(valid && std::isfinite(x))stream<<format(x,17);
                    }
                };
                stream<<f+1<<','<<format(frame.seconds,17)<<','<<quoted(item->key)<<','<<quoted(item->object)
                      <<','<<quoted(item->quantity)<<',';
                if(std::isfinite(value))stream<<format(value,17);
                stream<<','<<quoted(item->unit)<<','<<QString::fromUtf8(g.force?"力":g.ruler?"标尺":g.anchored?"测点":"数值");
                triple(g.a,g.anchored);triple(g.b,g.ruler);triple(g.globalForceN,g.force);
                stream<<','<<quoted(r->runId)<<"\r\n";
            }
        }
        stream.flush();
        if(stream.status()!=QTextStream::Ok || !file.commit())return fail(file.errorString());
        if(error)error->clear();
        return true;
    }
    void reload() {
        ++modelRevision;
        const auto* r=wb->lastSolvedResult();
        const auto revision=wb->property("mxLoadedDocument").toULongLong();
        const int documentId=0;
        if(documentId!=lastDocumentId || revision!=lastLoad) {
            lastDocumentId=documentId;
            lastLoad=revision;
            lastRun.clear();
            model->domain.clear();
            model->query.clear();
            model->onlyWatched=false;
            const QSignalBlocker typing(search),watch(only);
            search->clear();
            only->setChecked(false);
        }
        const int a=model->first,b=model->last;
        const bool keep=r && !r->runId.isEmpty() && lastRun==r->runId && a>=0 && b>=a && b<int(r->frames.size());
        lastRun=r?r->runId:QString();
        const QSignalBlocker noChange(labels);
        labels->setChecked(wb->motionDocument().root.value("measurementView").toObject().value("viewportLabels").toBool());
        model->reload();
        const QSignalBlocker block(domain);
        domain->clear(); domain->addItem("全部通道","");
        for(const auto& row:model->rows) if(domain->findData(row.domain)<0) domain->addItem(row.domain,row.domain);
        domain->setCurrentIndex(std::max(domain->findData(model->domain),0));
        if(model->domain!=domain->currentData().toString()) {model->domain.clear();model->filter();}
        if(keep) {
            const double from=r->frames[a].seconds,to=r->frames[b].seconds;
            range0->setText(format(from,12));range1->setText(format(to,12));
            model->interval(from,to);tick();
        } else fullInterval();
    }
    bool needsUpdates() const {return isVisible() || labels->isChecked();}
    void tick() {
        const auto* r=wb->lastSolvedResult();
        auto* post=wb->hostBindings().postRenderState;
        if(post) post->measurementLabels.clear();
        if (trend->isVisible()) trend->update();
        if(!r || r->frames.empty()) {clock->setText("暂无结果，请先求解或载入结果归档");return;}
        const int i=wb->currentAnimationFrameIndex();
        if (i<0 || i>=int(r->frames.size())) {clock->setText("当前帧不可用");return;}
        model->setFrame(i);
        if(post && !wb->flexEnvelopeVisible() && labels->isChecked() && i>=0 && i<int(r->frames.size())) updateLabels(*post,*r,i);
        clock->setText(QString("%1第 %2 / %3 帧   ·   %4 s   ·   %5 个通道").arg((wb->isHistoricalResult()?QStringLiteral("历史 · "):QString())+terminationText(r->termination)+"   ")
            .arg(i+1).arg(r->frames.size()).arg(format(r->frames[i].seconds)).arg(model->rowCount()));
        clock->setToolTip("运行编号 "+r->runId+"\n"+r->diagnostics.join("\n"));
    }
private:
    MxMotionWorkbench* wb;
    QComboBox* domain;
    ReadoutTable* table;
    ReadoutModel* model;
    ReadoutTrend* trend;
    QLabel* clock;
    QCheckBox* labels;
    QLineEdit *range0,*range1;
    QLineEdit* search=nullptr;
    QCheckBox* only=nullptr;
    int lastDocumentId=-1;
    enum class ExportKind { Filtered,Selected,Sample,Anchors,Bends };
    void saveChannels(ExportKind mode) {
        const auto* initial=wb->lastSolvedResult();
        if(!initial || initial->frames.empty()) {clock->setText("请先求解或读取结果");return;}
        const auto run=initial->runId;
        const auto sid=initial->scenarioId;
        const auto revision=wb->property("mxLoadedDocument");
        const auto reload=modelRevision;
        const int sample=wb->currentAnimationFrameIndex();
        const auto selected=selectedRows();
        const int first=model->first,last=model->last;
        QString title="导出数值",file="测量结果.csv";
        if(mode==ExportKind::Selected) {title="导出选中行";file="选中通道.csv";}
        if(mode==ExportKind::Sample) {
            if(sample<0) {clock->setText("没有可导出的当前帧");return;}
            title="导出选中行的当前帧";file=QString("选中通道_第%1帧.csv").arg(sample+1);
        }
        if(mode==ExportKind::Anchors) {title="导出关注项与标注坐标";file="测量标注.csv";}
        if(mode==ExportKind::Bends) {title="导出线缆弯曲检查";file="线缆弯曲检查.csv";}
        const auto path=QFileDialog::getSaveFileName(this,title,file,"CSV 文件 (*.csv)");
        if(path.isEmpty())return;
        const auto* r=wb->lastSolvedResult();
        if(!r || r->runId!=run || r->scenarioId!=sid || wb->property("mxLoadedDocument")!=revision ||
           reload!=modelRevision || !wb->lastPreparedInput()) {
            clock->setText("求解结果已更换，请重新选择通道");return;
        }
        QString error;
        bool ok=false;
        switch(mode) {
        case ExportKind::Filtered:ok=writeCsv(path,&error);break;
        case ExportKind::Selected:ok=model->writeCsv(path,&error,&selected);break;
        case ExportKind::Sample:ok=model->writeCsv(path,&error,&selected,sample);break;
        case ExportKind::Anchors:ok=writeGeometryCsv(path,&error);break;
        case ExportKind::Bends:ok=MotionOcc::exportCableBends(path,*r,wb->lastPreparedInput()->document,first,last,error);break;
        }
        clock->setText(ok?QStringLiteral("已保存 ")+QFileInfo(path).fileName():error);
    }
    quint64 modelRevision=0;
    quint64 lastLoad=0;
    QString lastRun;
    void updateLabels(MxRender::UnifiedPostRenderState& post,const RigidResult& r,int frame) {
        const auto& doc=wb->lastPreparedInput()->document;
        const auto& f=r.frames.at(frame);
        const ReadoutGeometryIndex geometry(wb->isHistoricalResult()?nullptr:&doc,r.channels);
        const double mmPerN=wb->motionDocument().root["measurementView"].toObject()["forceScale"].toDouble();
        for(const auto& item:model->rows) {
            if(!model->watched.contains(item.key) || item.channel>=int(r.channels.size())) continue;
            const double value=item.value(&r,frame);
            if(!std::isfinite(value)) continue;
            const auto& c=r.channels[item.channel];
            MxRender::MeasurementLabel label;
            const bool sensor=c.sourceType=="sensors";
            QString name=item.object;
            if(!sensor || c.components>1) name+=" · "+item.quantity;
            label.reading=item.display(value)+" "+item.unit;
            label.text=(wb->isHistoricalResult()?"历史 · ":"")+name+"    "+label.reading;
            geometry.resolve(f.bodies,frame,c,item.component).project(label,mmPerN);
            if(label.span)label.rulerValue=value;
            post.measurementLabels.push_back(std::move(label));
        }
    }
    void setForceScale() {
        auto doc=wb->motionDocument();
        auto cfg=doc.root["measurementView"].toObject();
        MechMainWindow::mFramelessDialog dialog(this);
        dialog.setObjectName("mxReadoutVectorSettings");dialog.setWindowTitle("力箭头");
        dialog.resize(372,184);
        auto* form=new QFormLayout;
        auto* scale=new QDoubleSpinBox;
        scale->setObjectName("mxMmPerN");
        scale->setDecimals(8);scale->setRange(0.,1.e6);scale->setSingleStep(.1);
        scale->setSpecialValueText("仅显示方向");scale->setValue(cfg["forceScale"].toDouble());
        scale->setKeyboardTracking(false);
        auto* note=new QLabel;note->setWordWrap(true);
        auto explain=[&](double k) {note->setText(k>0.?
            QString("100 N 对应 %1 mm。按实际受力方向投影到视图。").arg(format(100*k)):
            QStringLiteral("所有非零力以相同的屏幕长度指示方向。填入正值后，箭头长度随力值变化。"));};
        connect(scale,qOverload<double>(&QDoubleSpinBox::valueChanged),&dialog,explain);
        explain(scale->value());
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("确定");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        form->addRow("长度比例 / (mm/N)",scale);form->addRow(note);form->addRow(buttons);
        dialog.setExternalLayout(form);
        if(dialog.exec()!=QDialog::Accepted)return;
        cfg["forceScale"]=scale->value();
        cfg["viewportLabels"]=true;
        doc.root["measurementView"]=cfg;
        wb->commitMotionDocument(doc,"设置力箭头比例");
    }
    void setRowFormat(int row) {
        const auto* r=wb->lastSolvedResult();
        if(!r || row<0 || row>=model->visible.size()) {clock->setText("请先选择一个测量行");return;}
        const auto item=model->rows.at(model->visible.at(row));
        const auto original=r->channels.at(item.channel).unit;
        auto cfg=wb->motionDocument().root.value("measurementView").toObject();
        auto formats=cfg.value("rowFormats").toObject();
        const auto old=formats.value(item.key).toObject();
        MechMainWindow::mFramelessDialog dialog(this);
        dialog.setObjectName("mxMeasurementFormat");
        dialog.setWindowTitle("数值显示格式");dialog.resize(380,205);
        auto* form=new QFormLayout;
        auto* units=new QComboBox;
        units->setEditable(true);units->setObjectName("mxFormatUnit");
        units->addItem("跟随整体设置");
        QStringList choices{original,"mm","cm","m","in","s","ms","N","kN","mN","N·mm","N·m","mm/s","m/s","mm/s²","m/s²",
                            "°","rad","°/s","rad/s","rpm","W","kW","A","mA","V","mV","Pa","kPa","MPa","bar","L/min","m³/s"};
        choices.removeDuplicates();
        double factor=1;
        for(const auto& u:choices) if(!u.isEmpty() && convertPhysicalValue(1,original,u,factor)) units->addItem(u);
        if(!old.value("unit").toString().isEmpty()) units->setCurrentText(old.value("unit").toString());
        auto* decimals=new QSpinBox;decimals->setRange(-1,12);decimals->setSpecialValueText("自动");
        decimals->setObjectName("mxFormatDigits");decimals->setValue(item.decimals);
        auto* issue=new QLabel;
        issue->setWordWrap(true);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("确定");
        buttons->button(QDialogButtonBox::Ok)->setObjectName("mxSaveFormat");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        form->addRow(new QLabel(item.object+" · "+item.quantity));
        form->addRow("显示单位",units);form->addRow("小数位数",decimals);
        form->addRow(issue);form->addRow(buttons);
        dialog.setExternalLayout(form);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
            QString u=units->currentText().trimmed();
            if(u==units->itemText(0)) u.clear();
            if(!u.isEmpty() && !convertPhysicalValue(1,original,u,factor)) {issue->setText("请填写与原单位 "+original+" 相容的单位。");return;}
            if(u.isEmpty() && decimals->value()<0) formats.remove(item.key);
            else formats[item.key]=QJsonObject{{"unit",u},{"decimals",decimals->value()}};
            dialog.accept();
        });
        if(dialog.exec()!=QDialog::Accepted) return;
        cfg["rowFormats"]=formats;
        auto doc=wb->motionDocument();
        doc.root["measurementView"]=cfg;
        wb->commitMotionDocument(doc,"修改测量单位与精度");
        tick();
    }
    void fullInterval() {
        const auto* r=wb->lastSolvedResult();
        if(r && !r->frames.empty()) {
            const double a=r->frames.front().seconds,b=r->frames.back().seconds;
            range0->setText(format(a,12)); range1->setText(format(b,12)); model->interval(a,b);
        } else {range0->clear();range1->clear();}
        tick();
    }
    void setInterval() {
        double start=0,end=0;
        QString error;
        if(!parsePhysicalValue(range0->text(),"s",start,error) || !parsePhysicalValue(range1->text(),"s",end,error) ||
           !model->interval(start,end)) {
            clock->setText("指定区间没有有效帧，已保留原区间");return;
        }
        const auto& f=wb->lastSolvedResult()->frames;
        range0->setText(format(f[model->first].seconds,12));
        range1->setText(format(f[model->last].seconds,12));
        tick();
    }
    void plot() {
        const auto* r=wb->lastSolvedResult();
        if(!r || !table->currentIndex().isValid()) {clock->setText("请先选择一个通道");return;}
        const auto& row=model->rows[model->visible[table->currentIndex().row()]];
        QVector<double> times,values;
        for(int i=model->first;i<=model->last;++i) {
            const double value=row.value(r,i);
            if(!std::isfinite(value)) {clock->setText("所选区间含无效帧，不能连续绘图");return;}
            times.append(r->frames[i].seconds); values.append(value);
        }
        if(times.size()<2) {clock->setText("曲线至少需要两个有效帧");return;}
        wb->showCurvePlotDock();
        if(auto* plot=wb->plotDockWidget()) {
            plot->clearOverlayCurves();
            plot->setXAxisChannelIndex(-1);
            plot->setTimeWindow(false,0,0);
            plot->addCustomOverlaySeries(row.object+" · "+row.quantity,row.unit,times,values,QColor(18,105,197));
        }
    }
};

void MxMotionWorkbench::showMeasurementMonitor() {
    if(!m_host.dockManager) return;
    if(!m_monitorDock) {
        m_monitorDock=new ads::CDockWidget("数值监测",m_host.mainWindow);
        m_monitorDock->setObjectName("dock_motion_measurements");
        if(!m_monitorWidget) m_monitorWidget=new MxMotionResultMonitor(this,m_host.mainWindow);
        m_monitorDock->setWidget(m_monitorWidget,ads::CDockWidget::ForceNoScrollArea);
        // 带标注的工程会先在后台建立读数表。重新挂到停靠窗后应解除显式隐藏。
        m_monitorWidget->show();
        if(m_plotDock && m_plotDock->dockAreaWidget())
            m_host.dockManager->addDockWidgetTabToArea(m_monitorDock,m_plotDock->dockAreaWidget());
        else m_host.dockManager->addDockWidget(ads::BottomDockWidgetArea,m_monitorDock);
        refreshMeasurementMonitor();
    }
    m_monitorDock->toggleView(true);
    if(auto* area=m_monitorDock->dockAreaWidget()) area->setCurrentDockWidget(m_monitorDock);
    m_monitorDock->raise();
    refreshMeasurementMonitor(false);
}

bool MxMotionWorkbench::exportMeasurementCsv(const QString& path,QString* error) {
    if(!m_monitorWidget) showMeasurementMonitor();
    return m_monitorWidget && m_monitorWidget->writeCsv(path,error);
}

bool MxMotionWorkbench::exportMeasurementSelectionCsv(const QString& path,bool currentFrame,QString* error)
{
    return m_monitorWidget && m_monitorWidget->writeSelection(path,currentFrame,error);
}

bool MxMotionWorkbench::exportMeasurementGeometryCsv(const QString& path,QString* error) {
    if(!m_monitorWidget)showMeasurementMonitor();
    return m_monitorWidget && m_monitorWidget->writeGeometryCsv(path,error);
}

void MxMotionWorkbench::refreshMeasurementMonitor(bool rebuild) {
    if(!m_monitorWidget && m_hasSolvedResult && m_motionDoc.root.value("measurementView").toObject().value("viewportLabels").toBool()) {
        m_monitorWidget=new MxMotionResultMonitor(this,m_host.mainWindow);
        m_monitorWidget->hide();rebuild=true;
    }
    if(!m_monitorWidget) return;
    if(rebuild) m_monitorWidget->reload();
    else if(m_monitorWidget->needsUpdates()) m_monitorWidget->tick();
}
} // namespace MxMotionUi

namespace MxMotionUi {
namespace {
QByteArray physicsKey(const MotionOcc::NativeMotionDocument& doc,int scenario,const MxGeo::MxAssemblyDocument* assembly) {
    // 不参与物理计算的测量、显示偏好、名称及其他工况不改变本次解。
    auto root=doc.root;
    if (!root.contains("_resultGeometrySource"))
        root["_resultGeometrySource"]=assembly?MxMotionCore::motionAssemblySignature(*assembly,doc,scenario):QString();
    auto extensions=MotionOcc::bodyLoadInputs(root.value("pluginExtensions").toObject());
    if (extensions.isEmpty()) root.remove("pluginExtensions");
    else root["pluginExtensions"]=extensions;
    const auto inputs=MotionOcc::inputMeasurements(doc,scenario);
    for(const auto& name:{"measurementView","motionVehicleDisplay","entityIdWatermarks","camera","preview","viewState"}) root.remove(name);
    auto data=root.value("motionData").toObject();
    for(const auto& group:data.keys()) {
        if(!data.value(group).isArray()) continue;
        QJsonArray records;
        for(const auto& v:data.value(group).toArray()) {
            if(!v.isObject()) { records.append(v);continue; }
            auto row=v.toObject();
            int id=row.value("id").toInt(-1);
            if(group=="scenarios" && id!=scenario) continue;
            // 求解副本已排除停用约束。重开归档后，保留在模型树中的同一批停用对象不应造成历史误判。
            if((group=="joints" || group=="couplings" || group=="drives") && !row.value("enabled").toBool(true)) continue;
            if(group=="sensors" && !inputs.contains(id)) continue;
            if(group=="sensors" && row.contains("surfaceRef") && !row.value("surfaceRef").toObject().isEmpty())
                row.remove("surfaceTriangles");
            if(group=="sensors" && !row.value("featureRefA").toObject().isEmpty()) row.remove("featureTrianglesA");
            if(group=="scenarios") for(const auto& key:{"curves","curveRequests","currentCurveRequest","xAxisCurveRequestId","trackedMarkerIds"}) row.remove(key);
            if(id>=0) row.remove("name");
            records.append(row);
        }
        data[group]=records;
    }
    data.remove("curves");
    data.remove("curveRequests");
    root["motionData"]=data;
    QByteArray buffer;
    QDataStream stream(&buffer,QIODevice::WriteOnly);
    stream<<doc.bodyPartBindings;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(root).toJson(QJsonDocument::Compact));
    hash.addData(buffer);
    return hash.result();
}
}

void MxMotionWorkbench::recordResultSource(int scenarioId,const MotionOcc::NativeMotionDocument& source) {
    m_resultSources.insert(scenarioId,physicsKey(source,scenarioId,m_host.assemblyDoc));
    m_resultIsHistorical=false;
    if(m_plotDock) m_plotDock->setWindowTitle("函数与曲线");
}

void MxMotionWorkbench::synchronizeResultMeasurements() {
    if(!m_hasSolvedResult || m_activeScenarioId<0) return;
    auto& previous=m_lastPreparedInput.document;
    const bool wasHistorical=m_resultIsHistorical;
    m_resultIsHistorical=m_resultSources.value(m_activeScenarioId)!=physicsKey(m_motionDoc,m_activeScenarioId,m_host.assemblyDoc);
    if(wasHistorical!=m_resultIsHistorical) {
        const auto label=m_resultIsHistorical?QStringLiteral("函数与曲线 · 历史结果"):QStringLiteral("函数与曲线");
        if(m_plotDock) m_plotDock->setWindowTitle(label);
        if(m_resultIsHistorical && m_host.setStatusBanner)
            m_host.setStatusBanner("模型输入已改变。当前显示历史结果，请重新求解当前工况。");
        refreshMeasurementMonitor(false);
    }
    if(m_resultIsHistorical) return;
    auto next=previous;
    auto md=next.root.value("motionData").toObject();
    md["sensors"]=m_motionDoc.collection("sensors");
    next.root["motionData"]=md;
    if(next.collection("sensors")==previous.collection("sensors")) return;
    if(m_host.assemblyDoc) {
        std::map<int,MotionOcc::Vector3d> centers;
        for(const auto& body:m_lastPreparedInput.bodies) centers[body.body.id]=body.properties.centerMm;
        QString error;
        if(!MxMotionCore::prepareMeasurementSurfaces(*m_host.assemblyDoc,next,centers,error)) {
            logMessage(error);
            return;
        }
    }
    if(next.collection("sensors")==previous.collection("sensors")) return;
    QSet<int> changed;
    for(const auto& value:previous.collection("sensors")) {
        const int id=value.toObject().value("id").toInt();
        if(next.entity("sensors",id)!=value.toObject()) changed.insert(id);
    }
    QVector<MotionOcc::ResultChannel> added;
    for(const auto& value:next.collection("sensors")) {
        const auto row=value.toObject();
        const int id=row.value("id").toInt(-1);
        if(previous.entity("sensors",id)==row && row.value("sensorType")!="Expression") continue;
        changed.insert(id);
        if(!row.value("enabled").toBool(true)) continue;
        MotionOcc::ResultChannel channel;
        QString error;
        QVector<MotionOcc::ResultChannel> ends;
        if(MotionOcc::replayMeasurement(next,row,m_lastResult,channel,error,&ends)) {
            added.push_back(std::move(channel));added+=ends;
        }
        else logMessage(error);
    }
    auto update=[&](MotionOcc::RigidResult& r){
        auto& channels=r.channels;
        channels.erase(std::remove_if(channels.begin(),channels.end(),[&](const auto& ch){
            return ch.sourceType=="sensors" && changed.contains(ch.sourceId);
        }),channels.end());
        for(const auto& ch:added) channels.push_back(ch);
    };
    update(m_lastResult);
    update(m_resultsByScenario.at(m_activeScenarioId));
    previous=next;
    m_inputsByScenario.at(m_activeScenarioId).document=next;
    refreshMeasurementMonitor();
    if(m_plotWidget) {
        m_plotWidget->setNamedDocument(&previous,isHistoricalResult()?nullptr:&m_motionDoc);
        m_plotWidget->setResultData(m_lastResult);
        m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
    }
}
} // namespace MxMotionUi
