#pragma once

#include "GeometryWorkbench/MxMateRecognition.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MxUi::MateRecognition {
class Review final : public QDialog {
    MxMainWindow* host;
    Document& doc;
    QComboBox *scope = new QComboBox(this), *kind = new QComboBox(this);
    QDoubleSpinBox* gap = new QDoubleSpinBox(this);
    QTableWidget* table = new QTableWidget(0,4,this);
    QLabel* status = new QLabel(this);
    QPushButton* ok = nullptr;
    QHash<uint32_t,QString> labels;
    std::vector<Candidate> rows;
    std::vector<Mate> selected;
    double scannedGap = -1.;
    const MxRender::SceneSelectionState originalSelection;

    void highlight(int row) {
        auto& selection = host->sceneSelection();
        selection.partSurfaceHighlights = originalSelection.partSurfaceHighlights;
        selection.transientPointMarkers = originalSelection.transientPointMarkers;
        selection.transientDirectionMarkers = originalSelection.transientDirectionMarkers;
        auto& marks = selection.tempTopoHighlights;
        marks.erase(std::remove_if(marks.begin(),marks.end(),[this](const auto& h){return h.ownerTag==this;}),marks.end());
        if(row >= 0 && row < table->rowCount() && !table->isRowHidden(row)) {
            const auto& m = rows.at(size_t(row)).mate;
            auto mark = [&](uint32_t id, uint32_t index, QColor color) {
                MxGeo::SmartPickHit hit;
                hit.instanceNodeId = id;
                hit.protoId = doc.node(id)->protoId;
                hit.topoKind = MxGeo::TopoKind::Face;
                hit.subShapeIndex = index;
                marks.push_back({this, hit, color});
                color.setAlpha(110);
                selection.partSurfaceHighlights[id] = color;
            };
            mark(m.movingNodeId,m.movingSubIndex,QColor(0,152,225));
            mark(m.referenceNodeId,m.referenceSubIndex,QColor(255,139,22));
            auto extra=[&](const QString& p,QColor color) {
                const auto id=m.parameters.value(p).toInt();
                if(id && doc.node(id))mark(id,m.parameters.value(p+"Index").toInt(),color);
            };
            extra("movingSecond",QColor(0,152,225));extra("referenceSecond",QColor(255,139,22));
            extra("third",QColor(19,172,105));
            // 内孔经常被轴遮挡，叠加接合位置和有效轴段，位置来自实际相交区域。
            const auto& c = rows.at(size_t(row));
            const QColor centerColor(26,170,113);
            selection.transientPointMarkers.push_back({c.center,centerColor,5.f});
            if(m.kind == Kind::Concentric) {
                const auto axis = doc.node(m.referenceNodeId)->worldTransform.mapVector(m.referenceLocalAxis).normalized();
                const auto span = axis * float(c.overlap * .5);
                selection.transientDirectionMarkers.push_back({c.center-span,c.center+span,centerColor,false});
            }
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void refreshSelection() {
        QSignalBlocker blocker(table);
        Connections graph(doc);
        selected.clear();
        int visible = 0;
        for(int i=0;i<table->rowCount();++i) {
            if(table->isRowHidden(i)) continue;
            ++visible;
            if(table->item(i,0)->checkState() != Qt::Checked) continue;
            const auto& m = rows[i].mate;
            graph.join(m);
            selected.push_back(m);
        }
        for(int i=0;i<table->rowCount();++i) {
            auto* item = table->item(i,0);
            const auto& m = rows[i].mate;
            const bool allowed = item->checkState()==Qt::Checked || graph.allowed(m);
            item->setFlags(item->flags().setFlag(Qt::ItemIsUserCheckable,allowed).setFlag(Qt::ItemIsEnabled,allowed));
            item->setToolTip(allowed ? QStringLiteral("勾选后可创建配合") : QStringLiteral("已有连接路径。请先取消同组配合，避免重复或闭环。"));
        }
        status->setText(!visible ? tr("当前范围内没有可用配合") : tr("候选 %1 项，已选 %2 项").arg(visible).arg(selected.size()));
        ok->setEnabled(!selected.empty());
    }

    void filter() {
        const uint32_t id = scope->currentData().toUInt();
        const int type = kind->currentData().toInt();
        int first = -1;
        {
            QSignalBlocker blocker(table);
            for(int i=0;i<table->rowCount();++i) {
                const auto& m = rows[i].mate;
                const bool match = (type<0 || type == int(m.kind)) &&
                    (m.kind!=Kind::DistanceOffset || m.offsetOrAngle<=gap->value()+1.e-5) &&
                    (!id || AssemblyScope::contains(doc,id,m.movingNodeId) || AssemblyScope::contains(doc,id,m.referenceNodeId) ||
                     (m.thirdNodeId() && AssemblyScope::contains(doc,id,m.thirdNodeId())));
                table->setRowHidden(i,!match);
                if(!match) table->item(i,0)->setCheckState(Qt::Unchecked);
                if(match && first<0) first=i;
            }
            table->setCurrentCell(first,1);
        }
        highlight(first);
        refreshSelection();
    }

    void scan() {
        const double limit = gap->value();
        if(limit <= scannedGap) {filter();return;}
        AsyncTaskOptions opts;
        opts.parent = this;
        opts.title = tr("智能识别配合");
        opts.initialStage = tr("正在核对平面、圆柱和球面…");
        opts.indeterminate = true;
        opts.cancellable = false;
        std::vector<Candidate> result;
        if(!runAsyncWithProgress(opts,[&](AsyncTaskContext&){
            result = candidates(doc,limit);
            return true;
        })) {
            status->setText(tr("无法识别配合，请检查实体几何。"));
            ok->setEnabled(false);
            return;
        }
        scannedGap = limit;
        rows = std::move(result);
        QSignalBlocker blocker(table);
        table->clearContents();
        table->setRowCount(int(rows.size()));
        for(int i=0;i<int(rows.size());++i) {
            auto& c = rows[i];
            auto& m = c.mate;
            m.name = tr("%1 · %2 / %3").arg(title(m.kind),labels.value(m.movingNodeId),labels.value(m.referenceNodeId));
            auto cell = [&](int col,const QString& text) {
                auto* item = new QTableWidgetItem(text);
                item->setToolTip(text);
                item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                table->setItem(i,col,item);
                return item;
            };
            auto* item = cell(0,title(m.kind));
            item->setCheckState(Qt::Unchecked);
            cell(1,labels.value(m.movingNodeId));
            cell(2,labels.value(m.referenceNodeId));
            if(m.kind==Kind::Concentric) {
                auto* size = cell(3,tr("径向间隙 %1").arg(c.clearance,0,'g',5));
                size->setToolTip(tr("径向间隙 %1 mm，轴向重叠 %2 mm").arg(c.clearance,0,'g',6).arg(c.overlap,0,'g',6));
            } else if(m.kind==Kind::Width)cell(3,tr("单侧间隙 %1").arg(c.clearance,0,'g',6));
            else if(m.kind==Kind::Tangent)cell(3,m.parameters["tangentKind"]=="cylinderCylinder"?
                (m.parameters["internal"].toBool()?tr("圆柱内切"):tr("圆柱外切")):
                m.parameters["tangentKind"]=="spherePlane"?tr("球面与平面"):tr("圆柱与平面"));
            else if(m.kind==Kind::Symmetry){
                const auto* d=doc.datum(m.parameters.value("thirdDatum").toInt());
                cell(3,tr("对称面 · %1").arg(d?d->name:labels.value(m.thirdNodeId())));
            } else cell(3,tr("面间距 %1").arg(m.offsetOrAngle,0,'g',6));
        }
        filter();
    }

    void apply() {
        if(gap->value()>scannedGap) {scan();return;}
        QString error;
        const auto before = doc.capturePositions();
        if(!commit(doc,selected,error)) {status->setText(error);return;}
        const auto after = doc.capturePositions();
        auto restore = [w=host](const MxGeo::AssemblyPositionSnapshot& state) {
            w->assemblyDocument().restorePositions(state);
            w->refreshAssemblyTree();
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        const auto label = tr("智能识别配合 · 已创建 %1 项").arg(selected.size());
        host->undoStack().push(label,[restore,after]{restore(after);},[restore,before]{restore(before);});
        host->appendLog(label);
        accept();
    }

public:
    explicit Review(MxMainWindow* w) : QDialog(w), host(w),doc(w->assemblyDocument()),originalSelection(w->sceneSelection()) {
        setObjectName("mxMateRecognition");
        setWindowTitle(tr("智能识别配合"));
        setWindowFlag(Qt::WindowContextHelpButtonHint,false);
        const int h = scope->sizeHint().height();
        auto* layout = new QVBoxLayout(this);
        auto* filters = new QHBoxLayout;
        layout->addLayout(filters);
        scope->setObjectName("mxRecognizeScope");
        scope->addItem(tr("全部零件"),0);
        scope->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        scope->setMinimumContentsLength(8);
        QHash<QString,int> counts;
        for(const auto& n:doc.nodes()) ++counts[n.name];
        QHash<QString,int> serial;
        for(const auto& n:doc.nodes()) {
            if(n.nodeId==doc.rootNodeId()) continue;
            QString name=n.name;
            if(counts.value(name)>1) {
                QString suffix;
                for(int i=++serial[name];i;i=(i-1)/26) suffix.prepend(QChar('A'+(i-1)%26));
                name+=tr("（%1）").arg(suffix);
            }
            labels[n.nodeId]=name;
            scope->addItem(n.isSubAssembly ? tr("装配 · %1").arg(name) : name,n.nodeId);
        }
        const int current = scope->findData(host->workspaceSession().selectedTreeNodeId());
        if(current>0) scope->setCurrentIndex(current);
        kind->setObjectName("mxRecognizeType");
        kind->addItem(tr("所有类型"),-1);
        for(auto type:{Kind::Concentric,Kind::TouchAlign,Kind::DistanceOffset,Kind::Width,Kind::Symmetry,Kind::Tangent})
            kind->addItem(title(type),int(type));
        gap->setObjectName("mxRecognizeGap");
        gap->setDecimals(3);
        gap->setRange(0.,1.e6);
        gap->setValue(1.);
        gap->setSingleStep(.1);
        gap->setSuffix(" mm");
        gap->setToolTip(tr("仅控制距离配合的最大面间距，设为零时不识别距离配合。"));
        gap->setKeyboardTracking(false);
        scope->setToolTip(tr("列出与所选零件或子装配有关的配合。"));
        filters->addWidget(new QLabel(tr("范围"),this));
        filters->addWidget(scope,1);
        filters->addWidget(kind);
        filters->addWidget(new QLabel(tr("最大面间距"),this));
        filters->addWidget(gap);
        table->setObjectName("mxRecognizedPairs");
        table->setHorizontalHeaderLabels({tr("配合"),tr("移动件"),tr("参考件"),tr("几何量 (mm)")});
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(h);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        for(int col:{0,3}) table->horizontalHeader()->setSectionResizeMode(col,QHeaderView::ResizeToContents);
        layout->addWidget(table);
        auto* bar = new QHBoxLayout;
        status->setWordWrap(true);
        status->setObjectName("mxRecognitionStatus");
        bar->addWidget(status,1);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,this);
        ok = buttons->button(QDialogButtonBox::Ok);
        ok->setText(tr("确定"));
        ok->setEnabled(false);
        buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
        bar->addWidget(buttons);
        layout->addLayout(bar);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,this,[this]{apply();});
        connect(scope,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{filter();});
        connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{filter();});
        connect(gap,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{scan();});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int i,int,int,int){highlight(i);});
        connect(table,&QTableWidget::itemChanged,this,[this]{refreshSelection();});
        resize(h*24,h*15);
        move(host->mapToGlobal(QPoint(h,h*6)));
    }
    void run() {scan();exec();highlight(-1);}
};

inline void open(MxMainWindow* host) {
    if(!host) return;
    host->unEditInfoWindow();
    Review dialog(host);
    dialog.run();
}
}

