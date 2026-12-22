#pragma once
#include "TrialMateRecognition.h"
#include "PickCommonFunction.h"
#include <QListWidget>
#include <QDoubleSpinBox>
#include <QDateTime>

// 复用手动配合的几何来源、面高亮与编辑事务。候选只存在于当前面板。
namespace MxMotionExt::Trial {
namespace {
struct RecognitionData {
    PlacementSource source;
    QVector<RecognizedMate> candidates;
    QString issue;
};
class RecognitionPanel final:public QWidget {
    Model* model;
    QPointer<View> view;
    QPointer<MateOverlay> marks;
    NativeMotionDocument original;
    QString path;
    QFileInfo stamp;
    AssemblyStructure tree;
    QMap<int,QString> names;
    QSet<int> selected;
    std::shared_ptr<RecognitionData> data;
    QComboBox *scope=nullptr,*other=nullptr,*filter=nullptr;
    QListWidget* items=nullptr;
    QLabel *status=nullptr,*detail=nullptr;
    QDoubleSpinBox* distance=nullptr;
    QPushButton *accept=nullptr,*clear=nullptr;
    Section *criteria=nullptr,*results=nullptr;
    double scanned=0;
    bool busy=false;
    void message(const QString& text){
        status->setText(assemblyCaption(text));results->refreshLayout();
    }
    bool current()const{
        if(!sameModel(view,model))return false;
        const auto now=measurementDocument();
        const QFileInfo file(path);
        return file.isFile() && file.size()==stamp.size() && file.lastModified()==stamp.lastModified() &&
            trialSourceKey(original,-1)==trialSourceKey(now,-1) &&
            original.bodyPartBindings==now.bodyPartBindings && tree.liveToSlot==sourcePartMap(model,now) &&
            original.root.value("assemblyOffsets")==now.root.value("assemblyOffsets") &&
            original.root.value("assemblyDatums")==now.root.value("assemblyDatums") &&
            original.root.value("assemblyPositions")==now.root.value("assemblyPositions");
    }
    void clean(){
        if(!marks)return;
        for(int i=0;i<5;++i)marks->clear(i);
        marks->hide();
    }
    void closePanel(){
        clean();
        if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    }
    void hideEvent(QHideEvent* e)override {clean();QWidget::hideEvent(e);}
    void showEvent(QShowEvent* e)override {QWidget::showEvent(e);highlight(items->currentItem());}
    void highlight(QListWidgetItem* item){
        if(!item || !marks || !data || !isVisible() || !sameModel(view,model)){clean();return;}
        const auto& m=data->candidates.at(item->data(Qt::UserRole).toInt());
        const auto& ass=data->source.assembly;
        for(int i=0;i<2;++i){
            auto a=i?m.reference:m.moving;
            if(m.type==Width){QString issue;mateGeometry(ass,a,issue);}
            marks->markPart(i,tree.liveToSlot.key(a.slot),a,ass.effectiveWorldMatrix(a.slot));
        }
        marks->setProperty("pairedFaces",m.type==Width && m.extra.size()==2);
        for(int j=0;j<2;++j){
            const int index=m.type==Width && m.extra.size()==1?j-1:j;
            if(index<0 || index>=m.extra.size())marks->clear(3+j);
            else{
                const auto& f=m.extra[index];
                marks->markPart(3+j,tree.liveToSlot.key(f.slot),f,f.slot>0?ass.effectiveWorldMatrix(f.slot):QMatrix4x4());
            }
        }
        detail->setText(item->toolTip());results->refreshLayout();
    }
    QVector<int> chosen()const{
        QVector<int> ids;
        for(int i=0;i<items->count();++i){
            auto* row=items->item(i);
            if(row->checkState()==Qt::Checked)ids.append(row->data(Qt::UserRole).toInt());
        }
        return ids;
    }
    void selectionChanged(){
        const int count=chosen().size();
        accept->setEnabled(count>0 && !busy);clear->setEnabled(count>0 && !busy);
        message(items->count()?QString("共 %1 项，已选 %2 项").arg(items->count()).arg(count)
                :QString("当前范围没有可添加的配合。"));
    }
    void refresh(){
        if(!data || busy)return;
        const auto first=scope->currentData().toInt();
        const int second=first>0?other->currentData().toInt():0;
        criteria->setRowVisible(other,first>0);criteria->refreshLayout();
        QSet<int> allowed;
        if(scope->currentIndex()==1 && selected.size()>1)allowed=selected;
        else if(first<0){
            for(int live:tree.branches.value(-first).leaves)allowed.insert(tree.liveToSlot.value(live));
        }
        clean();detail->clear();
        {
            QSignalBlocker guard(items);
            items->clear();
            for(int i=0;i<data->candidates.size();++i){
                const auto& m=data->candidates.at(i);
                const int a=m.moving.slot,b=m.reference.slot;
                const int third=m.type==Symmetry && !m.extra.isEmpty()?m.extra.front().slot:0;
                if(first>0 && a!=first && b!=first && third!=first)continue;
                if(second && (second==first || (a!=second && b!=second && third!=second)))continue;
                if(!allowed.isEmpty() && (!allowed.contains(a) || !allowed.contains(b) ||
                                         (third>0 && !allowed.contains(third))))continue;
                if(filter->currentIndex() && filter->currentData().toInt()!=m.type)continue;
                if(m.type==Gap && m.measuredGap>distance->value()+1.e-5)continue;
                auto pair=names.value(a)+" — "+names.value(b);
                if(third)pair+=" · "+(third>0?names.value(third):assemblyCaption(m.extra.front().label));
                const auto mm=[](double value){return QString::number(std::abs(value)<1.e-7?0.:value,'g',5)+" mm";};
                const QString info=m.type==Coaxial?"径向间隙 "+mm(m.clearance)+"，重叠 "+mm(m.overlap):
                    m.type==Width?"两侧间隙各 "+mm(m.clearance):
                    m.type==Symmetry?"两定位点关于所示平面对称":
                    m.type==Tangent?(m.fields["tangentKind"]=="cylinderCylinder"?
                        (m.fields["internal"].toBool()?QString("圆柱内切"):QString("圆柱外切")):
                        m.fields["tangentKind"]=="spherePlane"?QString("球面与平面相切"):QString("圆柱与平面相切")):
                    m.type==Gap?"距离 "+mm(m.measuredGap):"端面贴合，重叠面积 "+QString::number(m.overlap,'g',5)+" mm²";
                auto* row=new QListWidgetItem(mateTitle(m.type)+"  "+pair,items);
                row->setData(Qt::UserRole,i);
                row->setCheckState(Qt::Unchecked);
                row->setToolTip(pair+"\n"+info);
            }
        }
        selectionChanged();
        if(items->count())items->setCurrentRow(0);
        else if(first>0 && first==second)message("请选择两个不同的零件。");
    }
    void load(){
        if(busy)return;
        busy=true;clean();items->clear();detail->clear();
        criteria->setEnabled(false);accept->setEnabled(false);clear->setEnabled(false);
        message("正在识别配合…");
        auto* watcher=new QFutureWatcher<std::shared_ptr<RecognitionData>>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
            data=watcher->result();watcher->deleteLater();busy=false;
            setProperty("loaded",true);
            if(!data->issue.isEmpty()){message(data->issue);return;}
            if(!current() || int(data->source.assembly.instances.size())!=tree.liveToSlot.size()){
                message("几何或装配已改变，请重新识别。");return;
            }
            if(names.isEmpty()){
                names=assemblyNames(data->source.assembly);
                QSignalBlocker block(scope);
                scope->addItem("全部装配",0);
                if(selected.size()>1)scope->addItem(QString("已选的 %1 件").arg(selected.size()),0);
                for(auto it=tree.branches.cbegin();it!=tree.branches.cend();++it)
                    if(it->leaves.size()>=2 && it->leaves.size()<tree.liveToSlot.size())
                        scope->addItem(assemblyPartTitle(it->title,"子装配")+QString("（%1 件）").arg(it->leaves.size()),-it.key());
                other->addItem("任意零件",0);
                for(auto it=names.cbegin();it!=names.cend();++it){
                    scope->addItem(it.value(),it.key());other->addItem(it.value(),it.key());
                }
                if(selected.size()>1)scope->setCurrentIndex(1);
                else if(selected.size()==1)scope->setCurrentIndex(scope->findData(*selected.begin()));
            }
            setProperty("mapped",int(data->source.assembly.instances.size()));
            criteria->setEnabled(true);refresh();
        });
        scanned=distance->value();
        watcher->setFuture(QtConcurrent::run([doc=original,file=path,prior=data,limit=scanned]{
            auto out=std::make_shared<RecognitionData>();
            try{
                if(prior)out->source=prior->source;
                else if(!loadPlacementShape(file,doc,out->source,out->issue)){
                    if(out->issue.isEmpty())out->issue="无法读取当前装配。";
                    return out;
                }
                out->candidates=recognizeMates(out->source,doc,limit);
            }catch(...){out->issue="识别失败，请检查装配几何。";}
            return out;
        }));
    }
    void commit(){
        if(busy || !data)return;
        const auto ids=chosen();
        if(ids.isEmpty())return;
        if(!current()){clean();accept->setEnabled(false);message("模型已改变，请重新识别。");return;}
        const auto now=measurementDocument();
        auto records=now.root.value("assemblyOffsets").toArray();
        int firstId=0;
        for(int id:ids){
            const auto row=recognizedMateRow(data->candidates.at(id),records);
            if(!firstId)firstId=row["id"].toInt();
            records.append(row);
        }
        QString issue;
        PlacementDraft draft;
        if(!matePreview(data->source,now,records,draft,issue)){message(issue);return;}
        if(!draft.deltas.isEmpty()){message("这组配合会移动零件，请逐项检查或改用手动配合。");return;}
        if(!checkMateIndependence(draft.document,tree.liveToSlot.size(),firstId,issue) ||
           !relinkPlacement(model,data->source,draft,issue)){message(issue);return;}
        busy=true;clean();
        QPointer<RecognitionPanel> guard(this);
        commitTrialEdit(model,draft.document,"智能识别配合");
        if(guard && isVisible())closePanel();
    }
public:
    RecognitionPanel(View* surface,Context& ctx,const QVector<int>& preset):model(ctx.model),view(surface),
        original(ctx.doc),path(ctx.stepFile()),stamp(path),tree(assemblyStructure(model,original)){
        setObjectName("mxRecognitionPanel");
        for(int id:preset)if(tree.liveToSlot.contains(id))selected.insert(tree.liveToSlot.value(id));
        if(preset.isEmpty())for(int id:MechPreData::getPreWidgetSelectPartID(surface))
            if(tree.liveToSlot.contains(id))selected.insert(tree.liveToSlot.value(id));
        auto* root=new QVBoxLayout(this);
        root->setSpacing(MxFunctions::UiMetrics::rowGap());
        criteria=new Section("智能识别配合",this);root->addWidget(criteria);
        auto combo=[&](const QString& name,const QString& key){
            auto* c=new QComboBox(criteria);c->setObjectName(key);
            c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            criteria->addRow(name,c);
            return c;
        };
        scope=combo("范围:","mxRecognitionScope");
        other=combo("配对:","mxRecognitionOther");
        criteria->setRowVisible(other,false);
        filter=combo("类型:","mxRecognitionFilter");filter->addItem("全部类型",-1);
        for(int k:{Coaxial,Coincident,Gap,Width,Symmetry,Tangent})filter->addItem(mateTitle(k),k);
        distance=new QDoubleSpinBox(criteria);distance->setObjectName("mxRecognitionDistance");
        distance->setRange(0.,1000.);distance->setDecimals(3);distance->setSingleStep(.1);
        distance->setValue(1.);distance->setSuffix(" mm");
        distance->setToolTip("只检查相向平面间的间距。设为零时仅显示同轴和贴合。");
        criteria->addRow("最大间距:",distance);
        results=new Section("候选配合",this);root->addWidget(results);
        items=new QListWidget(results);items->setObjectName("mxRecognitionItems");
        items->setSelectionMode(QAbstractItemView::SingleSelection);
        items->setFixedHeight(items->fontMetrics().height()*12);
        items->setTextElideMode(Qt::ElideMiddle);items->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        items->setToolTip("单击名称预览，勾选需要建立的配合。切换筛选条件会清空勾选。");
        results->addRow(items);
        detail=label(results,"mxRecognitionDetail");status=label(results,"mxRecognitionStatus");
        auto* bar=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
        accept=bar->button(QDialogButtonBox::Ok);accept->setText("确定");accept->setObjectName("mxRecognitionOk");
        clear=bar->addButton("清空",QDialogButtonBox::ResetRole);
        auto* cancel=bar->button(QDialogButtonBox::Cancel);cancel->setText("取消");cancel->setObjectName("mxRecognitionCancel");
        root->addWidget(bar);root->addStretch(1);
        for(auto* c:{scope,other,filter})connect(c,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,c]{
            if(c==scope){QSignalBlocker block(other);other->setCurrentIndex(0);}
            refresh();
        });
        distance->setKeyboardTracking(false);
        connect(distance,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this](double value){
            if(value>scanned)load();else refresh();
        });
        connect(items,&QListWidget::currentItemChanged,this,[this](QListWidgetItem* item){highlight(item);});
        connect(items,&QListWidget::itemChanged,this,[this](QListWidgetItem* row){
            items->setCurrentItem(row);selectionChanged();
        });
        connect(clear,&QPushButton::clicked,this,[this]{
            QSignalBlocker block(items);
            for(int i=0;i<items->count();++i)items->item(i)->setCheckState(Qt::Unchecked);
            selectionChanged();
        });
        connect(accept,&QPushButton::clicked,this,[this]{commit();});
        connect(cancel,&QPushButton::clicked,this,[this]{closePanel();});
        marks=new MateOverlay(surface);
        load();
    }
    ~RecognitionPanel()override {clean();delete marks.data();}
};
}
void startMateRecognition(const QVector<int>& liveParts){
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* hub=MotionPanelHub::instance();
    if(!vm || !vm->getModelData() || hub->isImportingMotionJson())return;
    auto* md=vm->getModelData();
    auto* surface=vm->getPreRenderWidget();
    if(!sameModel(surface,md))return;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    QString issue;
    if(!prepareAssemblyGeometry(md,issue)){Notice::warning(surface->window(),"智能识别配合",assemblyCaption(issue));return;}
    Context ctx{surface->window(),md,mxMotionRecord(md),measurementDocument(),-1};
    hub->mountMotionEditor(new RecognitionPanel(surface,ctx,liveParts));
}
}
