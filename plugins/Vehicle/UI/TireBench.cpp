#include "UI/TireBench.h"

#include <QAbstractTableModel>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxVehiclePlugin {
namespace {
QString fmt(double x,int digits=6) {return QString::number(x,'g',digits);}
QString axisLabel(const QString& mode) {
    if (mode=="Compression") return "压缩量 / mm";
    if (mode=="SlipRatio") return "滑移率";
    if (mode=="Twist") return "静态扭角 / °";
    if (mode=="Steering") return "转向角 / °";
    return "侧偏角 / °";
}
QString xUnit(const QString& mode) {return mode=="Compression"?"mm":mode=="SlipRatio"?"":"°";}

class SampleTable final:public QAbstractTableModel {
public:
    TireTestResult dataSet;
    QString sweep;
    explicit SampleTable(QObject* parent):QAbstractTableModel(parent){}
    int rowCount(const QModelIndex& p={}) const override {return p.isValid()?0:dataSet.samples.size();}
    int columnCount(const QModelIndex& p={}) const override {return p.isValid()?0:dataSet.fields.size()+1;}
    QVariant data(const QModelIndex& idx,int role=Qt::DisplayRole) const override {
        if (role==Qt::TextAlignmentRole) return int(Qt::AlignRight|Qt::AlignVCenter);
        if (!idx.isValid() || (role!=Qt::ToolTipRole && role!=Qt::DisplayRole)) return {};
        const int i=idx.row(),j=idx.column();
        if (j>=35 && j<=37 && dataSet.samples.at(i)[8]==0.) return QString("—");
        return fmt(j?dataSet.samples.at(i).at(j-1):dataSet.x.at(i),role==Qt::ToolTipRole?15:7);
    }
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override {
        if (role!=Qt::DisplayRole && role!=Qt::ToolTipRole) return {};
        if (orientation==Qt::Vertical) return section+1;
        if (!section) return axisLabel(sweep);
        const auto& f=dataSet.fields[section-1];
        const bool component=f.variable=="Fx" || f.variable=="Fy" || f.variable=="Fz" ||
                             f.variable=="Mx" || f.variable=="My" || f.variable=="Mz";
        const auto label=role==Qt::ToolTipRole?f.title+" · "+f.variable:(component?f.variable:f.title);
        return label+(f.unit=="1"?"":" / "+f.unit);
    }
    void set(TireTestResult values,QString mode) {
        beginResetModel();dataSet=std::move(values);sweep=mode;endResetModel();
    }
};

class TirePlot final:public QWidget {
public:
    TireTest test;
    SampleTable* model=nullptr;
    MxPluginSdk::UiDesignTokens colors;
    int cursor=-1;
    std::function<void(int)> choose;
    explicit TirePlot(QWidget* parent):QWidget(parent){setMinimumHeight(205);setMouseTracking(true);}
private:
    QRectF area;
    void mousePressEvent(QMouseEvent* e) override {
        const auto n=model->rowCount();
        if (!n || !area.contains(e->pos())) return;
        const int i=std::clamp(int(std::lround((e->pos().x()-area.left())*(n-1)/area.width())),0,n-1);
        if (choose) choose(i);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),QColor(colors.surfaceHex));
        p.setRenderHint(QPainter::Antialiasing);
        const auto& r=model->dataSet;
        if (r.x.isEmpty()) {p.setPen(QColor(colors.mutedHex));p.drawText(rect(),Qt::AlignCenter,"修改条件后，点击计算。");return;}
        const auto field=r.fields.at(r.outputIndex);
        const auto& x=r.x;
        double lo=std::numeric_limits<double>::max(),hi=-lo;
        for (const auto& row:r.samples) {const double y=row[r.outputIndex];lo=std::min(y,lo);hi=std::max(y,hi);}
        for (const auto& v:test.reference) {
            auto row=v.toArray();
            if (row[0].toDouble()<x.first() || row[0].toDouble()>x.last()) continue;
            lo=std::min(lo,row[1].toDouble());hi=std::max(hi,row[1].toDouble());
        }
        const double padding=std::max((hi-lo)*.05,1.e-6*std::max(1.,std::abs(hi)));
        lo-=padding;hi+=padding;
        area=QRectF(84,32,width()-110,height()-82);
        auto px=[&](double v){return area.left()+area.width()*(v-x.first())/(x.last()-x.first());};
        auto py=[&](double v){return area.bottom()-area.height()*(v-lo)/(hi-lo);};
        auto color=QColor(colors.primaryHex),accent=QColor("#DC7B28");
        p.setPen(QColor(colors.textHex));
        p.drawText(QRect(10,4,width()-240,24),Qt::AlignVCenter|Qt::AlignLeft,field.title+" · "+field.variable+" / "+field.unit);
        const auto legend=[&](int left,QColor c,QString text) {
            p.setPen(QPen(c,2));p.drawLine(left,16,left+19,16);
            p.setPen(QColor(colors.textHex));p.drawText(left+25,21,text);
        };
        legend(width()-194,color,"计算");
        if (!test.reference.isEmpty()) legend(width()-106,accent,"参考");
        QColor band=color;band.setAlpha(18);
        const double from=std::max(x.first(),test.fitFrom),to=std::min(x.last(),test.fitTo);
        if (from<to) p.fillRect(QRectF(px(from),area.top(),px(to)-px(from),area.height()),band);
        for (int i=0;i<=4;++i) {
            const double tx=x.first()+(x.last()-x.first())*i/4.,ty=lo+(hi-lo)*i/4.;
            p.setPen(QPen(QColor(colors.borderHex),.75));
            p.drawLine(QPointF(px(tx),area.top()),QPointF(px(tx),area.bottom()));
            p.drawLine(QPointF(area.left(),py(ty)),QPointF(area.right(),py(ty)));
            p.setPen(QColor(colors.labelHex));
            p.drawText(QRectF(0,py(ty)-10,76,20),Qt::AlignRight|Qt::AlignVCenter,fmt(ty,4));
            p.drawText(QRectF(px(tx)-42,area.bottom()+3,84,20),Qt::AlignCenter,fmt(tx,5));
        }
        p.drawText(QRectF(0,height()-25,width(),22),Qt::AlignCenter,axisLabel(test.sweep));
        p.save();p.setClipRect(area.adjusted(-3,-3,3,3));
        QPainterPath path;
        for (int i=0;i<x.size();++i) {
            const QPointF pt(px(x[i]),py(r.samples[i][r.outputIndex]));
            if (i) path.lineTo(pt);else path.moveTo(pt);
        }
        p.setPen(QPen(color,2.1));p.drawPath(path);
        if (!test.reference.isEmpty()) {
            path=QPainterPath();
            p.setPen(QPen(accent,1.8));
            int i=0;
            for (const auto& v:test.reference) {
                auto row=v.toArray();QPointF pt(px(row[0].toDouble()),py(row[1].toDouble()));
                if (i++) path.lineTo(pt);else path.moveTo(pt);
                if (test.reference.size()<=100) p.drawEllipse(pt,2.7,2.7);
            }
            p.setPen(QPen(accent,1.6,Qt::DashLine));p.drawPath(path);
        }
        if (cursor>=0 && cursor<x.size()) {
            double ix=px(x[cursor]),value=r.samples[cursor][r.outputIndex],iy=py(value);
            p.setPen(QPen(QColor(colors.mutedHex),1,Qt::DashLine));
            p.drawLine(QPointF(ix,area.top()),QPointF(ix,area.bottom()));
            p.setBrush(color);p.setPen(Qt::NoPen);p.drawEllipse(QPointF(ix,iy),4.,4.);
            QString caption=fmt(x[cursor])+"  ·  "+fmt(value)+" "+field.unit;
            const int tw=p.fontMetrics().horizontalAdvance(caption)+16;
            const QRectF badge(std::clamp(ix+6,area.left(),std::max(area.left(),area.right()-tw)),
                std::clamp(iy-31,area.top(),area.bottom()-25),tw,24);
            p.setBrush(QColor(colors.panelHex));p.setPen(QColor(colors.borderHex));p.drawRoundedRect(badge,3,3);
            p.setPen(QColor(colors.textHex));p.drawText(badge,Qt::AlignCenter,caption);
        }
        p.restore();
    }
};
}

bool editTireBench(VehicleHost* host,const QVector<VehicleEntity>& entities,VehicleEntity& tire) {
    VehicleEntity draft=tire;
    auto* content=new QWidget();
    std::unique_ptr<QDialog> dialog(host->createToolDialog("单轮试验台",content));
    dialog->setObjectName("mxTireBench");
    dialog->resize(1070,702);
    auto* root=new QVBoxLayout(content);
    const auto tok=host->uiTokens();
    root->setContentsMargins(12,12,12,12);root->setSpacing(tok.rowGap);
    auto button=[&](const QString& id,const QString& text,const QString& hint,bool primary=false) {
        auto* b=new QPushButton(text,content);
        // 通用次按钮样式会占用 objectName，稳定的动作标识另存。
        b->setProperty("mxActionId",id);
        b->setObjectName(id);b->setToolTip(hint);b->setAutoDefault(false);
        host->styleActionButton(b,primary);b->setFixedHeight(tok.controlHeight);
        return b;
    };
    auto* title=new QLabel(draft.name+"   ·   "+(draft.subType=="Combined"?"联合滑移":"简化轮胎"));
    title->setTextFormat(Qt::PlainText);
    auto* banner=new QHBoxLayout;
    auto* run=button("mxRunTireTest","计算","用当前输入重新计算全部试验点。",true);
    auto* save=button("mxSaveTireTable","导出 CSV","导出完整逐点通道、参考值、误差及计算条件。");
    banner->addWidget(title,1);banner->addWidget(run);banner->addWidget(save);
    root->addLayout(banner);
    auto* main=new QHBoxLayout;main->setSpacing(12);
    root->addLayout(main,1);
    // 试验输入单独滚动，导入和标定操作始终完整可见。
    auto* side=new QWidget(content);
    side->setFixedWidth(264);
    auto* inputs=new QVBoxLayout(side);
    inputs->setContentsMargins(0,0,0,0);inputs->setSpacing(tok.rowGap);
    main->addWidget(side);
    auto* scroll=new QScrollArea(side);
    scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
    inputs->addWidget(scroll,1);
    auto* left=new QWidget;
    scroll->setWidget(left);
    auto* form=new QFormLayout(left);
    form->setContentsMargins(0,0,5,4);form->setSpacing(tok.rowGap);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto input=TireTest::read(draft.params.value("bench").toObject());
    auto* sweep=host->createCompactCombo(left);
    sweep->setObjectName("mxTireSweep");
    for (const auto& row:QStringList{"垂向压缩|Compression","滚动扫转角|Steering","滚动侧偏|SlipAngle","静态扭转|Twist","纵向滑移|SlipRatio"})
        sweep->addItem(row.section('|',0,0),row.section('|',1,1));
    sweep->setCurrentIndex(std::max(0,sweep->findData(input.sweep)));
    auto* output=host->createCompactCombo(left);
    output->setObjectName("mxTireOutput");
    output->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    output->setMinimumContentsLength(4);
    for (const auto& f:tireFields()) {
        output->addItem(f.title+" · "+f.variable,f.variable);
        output->setItemData(output->count()-1,f.title+" · "+f.variable+(f.unit=="1"?"":" / "+f.unit),Qt::ToolTipRole);
    }
    output->setCurrentIndex(std::max(0,output->findData(input.output)));
    form->addRow("试验类型",sweep);form->addRow("曲线输出",output);
    QVector<VehicleNumber*> editors;
    auto edit=[&](const QString& key,const QString& label,double v,const QString& unit,bool positive=false) {
        auto* h=host->createNumberEdit(v,unit,positive,left);
        h->widget()->setObjectName(key);
        editors<<h;
        form->addRow(label,h->widget());return h;
    };
    auto* from=edit("mxTireFrom","起点",input.from,xUnit(input.sweep));
    auto* to=edit("mxTireTo","终点",input.to,xUnit(input.sweep));
    auto* count=new QSpinBox;
    count->setObjectName("mxTireCount");
    count->setRange(2,5001);count->setValue(input.samples);count->setFixedHeight(tok.controlHeight);
    form->addRow("采样点数",count);
    auto* control=host->createCompactCombo(left);
    control->setObjectName("mxTireControl");
    control->addItem("恒定压缩量");control->addItem("给定静态轮荷");
    control->setCurrentIndex(input.normalLoadN>0?1:0);
    form->addRow("控制方式",control);
    auto* compression=edit("mxTireCompression","压缩量",input.deflectionMm,"mm",true);
    auto* load=edit("mxTireLoad","轮荷",input.normalLoadN>0?input.normalLoadN:2350.,"N",true);
    auto* speed=edit("mxTireSpeed","车速",input.speedKmh,"km/h");
    auto* camber=edit("mxTireCamber","外倾角",input.camberDeg,"°");
    auto* station=edit("mxTireStation","道面里程",input.stationMm,"mm");
    auto* lateral=edit("mxTireLateral","横向位置",input.lateralMm,"mm");
    auto* fitFrom=edit("mxTireFitFrom","拟合起点",input.fitFrom,xUnit(input.sweep));
    auto* fitTo=edit("mxTireFitTo","拟合终点",input.fitTo,xUnit(input.sweep));
    auto* reference=button("mxTireRef","导入参考","导入两列 CSV，仅在数据重合区间内计算对比误差。");
    auto* discard=button("mxTireClearRef","清除参考","移除试验台上的参考数据，保持当前轮胎参数。");
    auto* pair=new QHBoxLayout;pair->setSpacing(tok.rowGap);
    pair->addWidget(reference);pair->addWidget(discard);inputs->addLayout(pair);
    auto* header=new QLabel;
    header->setWordWrap(true);header->setTextInteractionFlags(Qt::TextSelectableByMouse);
    header->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);inputs->addWidget(header);
    auto* calibrate=button("mxTireFit","用参考斜率标定刚度","按所选区间做线性回归，将斜率换算到当前刚度单位。请在线性区内拟合。");
    auto* lookup=button("mxTireAdoptTable","用参考点替换力值曲线","以参考曲线为本构输入，范围外停止计算。回正力矩只用于静态扭转。");
    inputs->addWidget(calibrate);inputs->addWidget(lookup);
    auto* right=new QVBoxLayout;right->setSpacing(6);main->addLayout(right,1);
    auto* conditions=new QLabel;
    conditions->setTextFormat(Qt::PlainText);conditions->setWordWrap(true);
    conditions->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);right->addWidget(conditions);
    auto* model=new SampleTable(content);
    auto* graph=new TirePlot(content);
    graph->colors=tok;graph->model=model;graph->setObjectName("mxTirePlot");
    graph->setToolTip("淡色范围为线性拟合区间。点击曲线可定位到数值表。");
    right->addWidget(graph,4);
    auto* summary=new QLabel;
    summary->setWordWrap(true);summary->setTextFormat(Qt::PlainText);
    summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    summary->setObjectName("mxTireFitReport");right->addWidget(summary);
    auto* table=new QTableView(content);table->setModel(model);table->setObjectName("mxTireSamples");
    table->setMinimumHeight(130);table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);table->setAlternatingRowColors(true);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->verticalHeader()->setDefaultSectionSize(tok.controlHeight);
    table->horizontalHeader()->setDefaultSectionSize(98);table->horizontalHeader()->setMinimumSectionSize(60);
    table->horizontalHeader()->setMinimumHeight(tok.controlHeight);
    right->addWidget(table,3);
    auto* bottom=new QHBoxLayout;root->addLayout(bottom);
    auto* message=new QLabel;message->setObjectName("mxTireMessage");
    message->setTextFormat(Qt::PlainText);message->setWordWrap(true);message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto* accept=button("mxTireKeep","保留设置","保存试验条件、参考数据及已确认采用的曲线或刚度。",true);
    auto* cancel=button("mxTireCancel","取消","放弃本次试验设置和参数修改。");
    bottom->addWidget(message,1);bottom->addWidget(accept);bottom->addWidget(cancel);
    auto feedback=[&](const QString& text,bool warn=false){
        message->setStyleSheet("color:"+(warn?tok.errorHex:tok.labelHex)+";");message->setText(text);
    };
    auto choose=[&](int index) {
        const auto& r=model->dataSet;
        if (index<0 || index>=r.samples.size()) return;
        graph->cursor=index;graph->update();
        table->selectRow(index);
        table->scrollTo(model->index(index,0),QAbstractItemView::EnsureVisible);
    };
    graph->choose=choose;
    QObject::connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,content,[&](const QModelIndex& now) {
        graph->cursor=now.row();graph->update();
    });
    auto modify=[&] {
        save->setEnabled(false);calibrate->setEnabled(false);lookup->setEnabled(false);
        if (model->rowCount()) {
            model->set({},{});graph->cursor=-1;graph->update();
            summary->clear();conditions->clear();
            feedback("条件已改变，请重新计算。");
        }
    };
    // Qt 5 的表单需同时收起标签和值。保留原控件和输入，隐藏项不参与校验。
    auto showField=[form](QWidget* field,bool active) {
        if (auto* label=form->labelForField(field)) label->setVisible(active);
        field->setEnabled(active);
        field->setVisible(active);
    };
    auto sync=[&] {
        const auto mode=sweep->currentData().toString();
        const bool radial=mode=="Compression";
        showField(control,!radial);
        showField(compression->widget(),!radial && control->currentIndex()==0);
        showField(load->widget(),!radial && control->currentIndex()==1);
        showField(speed->widget(),!radial && mode!="Twist");
        output->setToolTip(output->currentData(Qt::ToolTipRole).toString());
        header->setText(QString("CSV 首行\n%1\n参考数据 %2 点").arg(tireCurveHeader(mode,output->currentData().toString())).arg(input.reference.size()));
        discard->setEnabled(!input.reference.isEmpty());
    };
    auto compute=[&]() -> bool {
        modify();
        for (const auto* ed:editors) if (ed->widget()->isEnabled() && !ed->widget()->hasAcceptableInput()) {
            feedback(ed->diagnostic(),true);return false;
        }
        input.sweep=sweep->currentData().toString();input.output=output->currentData().toString();
        input.from=from->value();input.to=to->value();input.samples=count->value();
        input.deflectionMm=compression->value();
        input.normalLoadN=control->isEnabled() && control->currentIndex()==1?load->value():0.;
        if (load->widget()->isEnabled() && !(input.normalLoadN>0.)) {feedback("给定轮荷须为正值。",true);return false;}
        input.speedKmh=speed->value();input.camberDeg=camber->value();input.stationMm=station->value();
        input.lateralMm=lateral->value();input.fitFrom=fitFrom->value();input.fitTo=fitTo->value();
        TireTestResult result;QString error;
        if (!runTireTest(draft,entities,input,result,error)) {feedback(error,true);return false;}
        conditions->setText(result.description);
        const auto field=result.fields[result.outputIndex];
        const auto slopeUnit=field.unit+(xUnit(input.sweep).isEmpty()?QString():"/"+xUnit(input.sweep));
        QStringList stats;
        if (result.fitCount>1) stats<<QString("区间斜率 %1 %2 · %3 点").arg(fmt(result.slope),slopeUnit).arg(result.fitCount);
        else stats<<"拟合区间不足两个计算点";
        if (result.referenceFitCount>1) stats<<QString("参考斜率 %1 %2").arg(fmt(result.referenceSlope),slopeUnit);
        if (result.comparisonCount>0)
            stats<<QString("均方根误差 %1 %3 · 最大误差 %2 %3 · %4 点").arg(fmt(result.rmse),fmt(result.maxError),field.unit).arg(result.comparisonCount);
        summary->setText(stats.join("    "));
        const bool supported=(input.sweep=="Compression" && input.output=="Fz") || (draft.subType=="Combined" &&
            ((input.sweep=="SlipAngle" && input.output=="Fy") || (input.sweep=="Twist" && input.output=="Mz") ||
             (input.sweep=="SlipRatio" && input.output=="Fx")));
        calibrate->setEnabled(supported && result.referenceFitCount>1);
        lookup->setEnabled(supported && !input.reference.isEmpty());
        save->setEnabled(true);
        graph->test=input;
        model->set(std::move(result),input.sweep);
        const auto metrics=table->horizontalHeader()->fontMetrics();
        for (int i=0;i<model->columnCount();++i)
            table->setColumnWidth(i,std::max(i?86:112,metrics.horizontalAdvance(model->headerData(i,Qt::Horizontal,Qt::DisplayRole).toString())+18));
        choose(model->rowCount()/2);
        feedback(QString("接地系 X 沿滚动方向，Y 沿侧向，Z 沿道面法向。Mx、My、Mz 关于接地点。%1")
            .arg(draft.subType=="Linear"?"简化模型没有侧向力和接地矩。":""));
        return true;
    };
    auto* context=content;
    QObject::connect(run,&QPushButton::clicked,context,[&]{compute();});
    QObject::connect(save,&QPushButton::clicked,context,[&]{
        auto file=QFileDialog::getSaveFileName(dialog.get(),"导出单轮试验数据",draft.name+"_test.csv","CSV 数据 (*.csv)");
        if (file.isEmpty()) return;
        QString why;
        if (model->dataSet.exportCsv(file,input,why)) feedback("已导出 "+file);
        else feedback(why,true);
    });
    QObject::connect(reference,&QPushButton::clicked,context,[&]{
        auto path=QFileDialog::getOpenFileName(dialog.get(),"导入参考曲线",{},"参考曲线 (*.csv)");
        if (path.isEmpty()) return;
        QJsonArray values;
        QString why;
        if (!readTireCurve(path,sweep->currentData().toString(),output->currentData().toString(),values,why)) {feedback(why,true);return;}
        input.reference=values;
        sync();compute();
    });
    QObject::connect(discard,&QPushButton::clicked,context,[&]{
        input.reference={};sync();compute();
    });
    // 草稿只在本次对话框中保留。切换试验时恢复各自的区间，参考曲线还必须匹配输出分量。
    struct SweepDraft {
        QString output;
        QVector<QVariant> limits;
    };
    QMap<QString,SweepDraft> sweeps;
    QMap<QPair<QString,QString>,QJsonArray> references;
    auto channel=qMakePair(sweep->currentData().toString(),output->currentData().toString());
    auto changeChannel=[&]{
        references[channel]=input.reference;
        channel=qMakePair(sweep->currentData().toString(),output->currentData().toString());
        input.reference=references.value(channel);
        modify();sync();
    };
    QObject::connect(output,qOverload<int>(&QComboBox::currentIndexChanged),context,changeChannel);
    QObject::connect(control,qOverload<int>(&QComboBox::currentIndexChanged),context,[&]{modify();sync();});
    QObject::connect(sweep,qOverload<int>(&QComboBox::currentIndexChanged),context,[&]{
        const auto mode=sweep->currentData().toString();
        const auto limits={from,to,fitFrom,fitTo};
        SweepDraft last;
        last.output=channel.second;
        for (auto* ed:limits) {
            // 有效值保留完整精度，尚未通过校验的输入保留原文。
            last.limits.append(ed->widget()->hasAcceptableInput()?QVariant(ed->value()):QVariant(ed->widget()->text()));
            ed->setUnit(xUnit(mode));
        }
        sweeps.insert(channel.first,last);
        const QSignalBlocker block(output);
        if (sweeps.contains(mode)) {
            const auto saved=sweeps.value(mode);
            int i=0;
            for (auto* ed:limits) {
                const auto& v=saved.limits.at(i++);
                if (v.userType()==QMetaType::Double) ed->setValue(v.toDouble());
                else ed->widget()->setText(v.toString());
            }
            output->setCurrentIndex(output->findData(saved.output));
        } else {
            const bool radial=mode=="Compression",slip=mode=="SlipRatio";
            from->setValue(radial?0.:slip?-.1:-8.);to->setValue(radial?25.:slip?.1:8.);
            fitFrom->setValue(radial?0.:slip?-.01:-1.);fitTo->setValue(radial?10.:slip?.01:1.);
            output->setCurrentIndex(output->findData(radial?"Fz":slip?"Fx":mode=="Twist"?"Mz":"Fy"));
        }
        changeChannel();
    });
    for (auto* ed:editors) QObject::connect(ed->widget(),&QLineEdit::textEdited,context,[&]{modify();});
    QObject::connect(count,qOverload<int>(&QSpinBox::valueChanged),context,[&]{modify();});
    QObject::connect(calibrate,&QPushButton::clicked,context,[&]{
        auto old=draft;
        QString error;
        if (!fitTireParameter(input,model->dataSet,draft,error)) {feedback(error,true);return;}
        if (!compute()) {draft=old;return;}
        feedback("已用实测区间的斜率更新刚度并复算，相关查表曲线已移除。点击保留设置后生效。");
    });
    QObject::connect(lookup,&QPushButton::clicked,context,[&]{
        auto old=draft;
        const auto key=input.sweep=="Compression"?"verticalCurve":input.sweep=="SlipAngle"?"sideCurve":
            input.sweep=="Twist"?"twistCurve":"tractionCurve";
        draft.params[key]=input.reference;
        if (!compute()) {
            draft=old;
            feedback(message->text()+" 已保留原模型，请检查数据范围。",true);return;
        }
        feedback("已使用参考曲线重新计算。当前对比使用了同一组数据，验证时请另选实测曲线。");
    });
    QObject::connect(accept,&QPushButton::clicked,context,[&] {
        if (!compute()) return;
        draft.params["bench"]=input.json();
        dialog->accept();
    });
    QObject::connect(cancel,&QPushButton::clicked,dialog.get(),&QDialog::reject);
    sync();compute();
    positionTool(dialog.get(),host->parent);
    const bool ok=dialog->exec()==QDialog::Accepted;
    // 回调引用了局部试验设置，先销毁整棵控件树再离开本作用域。
    dialog.reset();
    if (ok) tire=std::move(draft);
    return ok;
}
}
