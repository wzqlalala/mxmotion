#pragma once
#pragma execution_character_set("utf-8")
#include "MotionLoadPage.h"
#include "NativePhysicalInput.h"
#include "NativeSurfaceIndex.h"

#include <QAction>
#include <QStyle>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QTimer>
#include <memory>

namespace MxLoadUi {

using ButtonStyle=std::function<void(QPushButton*,bool)>;

struct CaseHost {
    ButtonStyle style;
    QLineEdit* tolerance=nullptr;
    QWidget* bodyPicker=nullptr;
    QComboBox* body=nullptr;
    QWidget* geometry=nullptr;
    std::function<void(const Snapshot&,int)> resetGeometry;
    std::function<bool(int)> selectJoint;
    std::function<bool(const NativeLoadCaseOptions&,QJsonObject&,QString&)> addGeometry;
    std::function<void(const QString&)> exportedJson;
};

inline QComboBox* caseCombo(QWidget* parent,const char* name) {
    auto* box=new QComboBox(parent);
    box->setObjectName(name);
    MxMotionExt::makeComboCompactShrinkable(box,4);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumWidth(0);
    box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    return box;
}

class CasePage final : public Group {
public:
    CasePage(QWidget* parent,LoadPage* page,const CaseHost& host)
        :Group(QStringLiteral("构件静力工况"),parent) {
        auto* caseSec=this;
        auto* bodyCombo=host.body?host.body:caseCombo(caseSec,"mxCaseBody");
        bodyCombo->setObjectName("mxCaseBody");
        bodyCombo->setToolTip("从当前方案的求解结果中选择构件。每个时刻的载荷均换算到构件首帧姿态。");
        caseSec->addRow("分析构件:",host.bodyPicker?host.bodyPicker:bodyCombo);
        auto* jointList=new QListWidget(caseSec);
        jointList->setObjectName("mxCaseJoints");
        jointList->setSelectionMode(QAbstractItemView::SingleSelection);
        jointList->setMaximumHeight(6*(fontMetrics().height()+6));
        jointList->setToolTip("勾选参与选峰和传力的运动副。受力端按所选构件自动判定。");
        caseSec->addRow(jointList);
        auto* peaks=new QSpinBox(caseSec);
        peaks->setObjectName("mxCasePeaks");
        peaks->setButtonSymbols(QAbstractSpinBox::NoButtons);
        peaks->setRange(1,32);
        peaks->setValue(4);
        peaks->setToolTip("对每个运动副的力、力矩各分量及模值，分别按幅值选取峰值。");
        caseSec->addRow("每项峰数:",peaks);
        auto* tolerance=host.tolerance;
        tolerance->setObjectName("mxCaseTolerance");
        tolerance->setToolTip("相邻候选时刻距已保留时刻不超过此值时，合并到较早的一帧。");
        caseSec->addRow("合并容差:",tolerance);
        auto* inclusive=new QCheckBox("包含首尾帧和平台峰值",caseSec);
        inclusive->setObjectName("mxCaseIncludeBoundary");
        inclusive->setChecked(true);
        inclusive->setToolTip("单调载荷也可提取。连续等值的峰顶取首次到达的帧。");
        caseSec->addRow(inclusive);
        auto* sync=new QCheckBox("同步提取全部所选运动副",caseSec);
        sync->setObjectName("mxCaseSynchronized");
        sync->setChecked(true);
        sync->setToolTip("每个时刻均写出所有已选副的载荷。取消勾选后仅写出产生该极值的副。");
        caseSec->addRow(sync);
        auto* caseFormat=caseCombo(caseSec,"mxCaseFormat");
        caseFormat->addItems({"MX 结构载荷","JSON 工况"});
        caseSec->addRow("文件格式:",caseFormat);
        auto* startNode=new QSpinBox(caseSec);
        startNode->setObjectName("mxCaseFirstNode");
        startNode->setButtonSymbols(QAbstractSpinBox::NoButtons);
        startNode->setRange(1,2147483647);
        startNode->setValue(900001);
        startNode->setToolTip("MX 为各铰点按顺序创建参考节点。请在结构模型中核对编号和连接关系。");
        caseSec->addRow("起始节点:",startNode);
        if (host.geometry) {
            caseSec->addRow(host.geometry);
            caseSec->setRowVisible(host.geometry,false);
        }
        const auto showGeometry=[=] {
            if (!host.geometry || !host.selectJoint) return;
            auto* selected=jointList->currentItem();
            const int id=selected && selected->checkState()==Qt::Checked && caseFormat->currentIndex()==1?
                selected->data(Qt::UserRole).toInt():-1;
            const bool available=host.selectJoint(id);
            caseSec->setRowVisible(host.geometry,available && id>=0);
        };
        connect(jointList,&QListWidget::currentRowChanged,caseSec,showGeometry);
        connect(caseFormat,qOverload<int>(&QComboBox::currentIndexChanged),caseSec,[=](int index) {
            showGeometry();
            caseSec->setRowVisible(startNode,index==0);
            caseSec->refreshLayout();
        });
        auto* saveCases=new QPushButton("导出静力工况…",caseSec);
        saveCases->setObjectName("mxExportBodyLoadCasesBtn");
        host.style(saveCases,true);
        caseSec->addRow(saveCases);
        auto* status=new QLabel(caseSec);
        status->setObjectName("mxCaseStatus");
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        caseSec->addRow(status);
        const auto selectedData=[page]{return page->selectedSnapshot();};
        refreshAvailability=[=] {
            const auto data=selectedData();
            const bool valid=data.valid(page->scenarioId());
            showGeometry();
            bool checked=false;
            for (int i=0;i<jointList->count();++i) checked|=jointList->item(i)->checkState()==Qt::Checked;
            saveCases->setEnabled(valid && checked);
            status->setText(!valid?QStringLiteral("此方案没有可用结果，请先求解。"):
                !jointList->count()?QStringLiteral("此构件没有可用的运动副载荷。"):
                !checked?QStringLiteral("请勾选关联运动副。"):
                !data.result->complete()?QStringLiteral("部分结果，至 %1 s。").arg(data.result->frames.back().seconds,0,'g',9):QString());
            caseSec->refreshLayout();
        };
        const auto refreshJoints=[=] {
            const QSignalBlocker blocker(jointList);
            jointList->clear();
            const int bid=bodyCombo->currentIndex()<0?-1:bodyCombo->currentData().toInt();
            const auto data=selectedData();
            if (host.resetGeometry) host.resetGeometry(data,bid);
            if (bid>=0 && data.valid(page->scenarioId())) {
                std::set<int> present;
                for (const auto& source:nativeLoadChoices(*data.input,*data.result))
                    if (source.source.collection=="joints" && source.unavailable.isEmpty()) present.insert(source.source.id);
                for (const auto& value:data.input->document.collection("joints")) {
                    const auto o=value.toObject();
                    const int id=o["id"].toInt(-1);
                    const bool action=o["actionBodyId"].toInt(-1)==bid;
                    if (!present.count(id) || !o["enabled"].toBool(true) || (!action && o["baseBodyId"].toInt(-1)!=bid)) continue;
                    const auto label=o["name"].toString(QStringLiteral("运动副 %1").arg(id));
                    auto* row=new QListWidgetItem(label+(action?"  (I)":"  (J)"),jointList);
                    row->setToolTip(QString("%1，取 %2 端的力和力矩。").arg(label,action?"I":"J"));
                    row->setData(Qt::UserRole,id);
                    row->setFlags(row->flags()|Qt::ItemIsUserCheckable);
                    row->setCheckState(Qt::Checked);
                }
            }
            if (jointList->count()) jointList->setCurrentRow(0);
            const int lines=std::clamp(jointList->count(),1,5);
            jointList->setFixedHeight(lines*std::max(jointList->sizeHintForRow(0),jointList->fontMetrics().lineSpacing()+4)+6);
            refreshAvailability();
        };
        const auto refreshBodies=[=] {
            const QSignalBlocker blocker(bodyCombo);
            bodyCombo->clear();
            const auto data=selectedData();
            int firstMoving=-1;
            if (data.valid(page->scenarioId())) {
                for (const auto& value:data.input->document.collection("bodies")) {
                    const auto o=value.toObject();
                    const int id=o["id"].toInt(-1);
                    if (id<0) continue;
                    if (firstMoving<0 && !o["isFixed"].toBool()) firstMoving=bodyCombo->count();
                    bodyCombo->addItem(o["name"].toString(QStringLiteral("运动体 %1").arg(id)),id);
                }
            }
            bodyCombo->setCurrentIndex(std::max(0,firstMoving));
            refreshJoints();
        };
        connect(page->scenarioSelector(),qOverload<int>(&QComboBox::currentIndexChanged),caseSec,refreshBodies);
        connect(bodyCombo,qOverload<int>(&QComboBox::currentIndexChanged),caseSec,refreshJoints);
        connect(jointList,&QListWidget::itemChanged,caseSec,[=] {refreshAvailability();});
        for (auto* flag:{sync,inclusive}) connect(flag,&QCheckBox::toggled,caseSec,[=]{refreshAvailability();});
        connect(caseFormat,qOverload<int>(&QComboBox::currentIndexChanged),caseSec,[=]{refreshAvailability();});
        connect(tolerance,&QLineEdit::textChanged,caseSec,[=]{refreshAvailability();});
        connect(peaks,qOverload<int>(&QSpinBox::valueChanged),caseSec,[=]{refreshAvailability();});
        connect(startNode,qOverload<int>(&QSpinBox::valueChanged),caseSec,[=]{refreshAvailability();});
        connect(saveCases,&QPushButton::clicked,caseSec,[=] {
            const auto original=selectedData();
            const int id=page->scenarioId();
            if (!original.valid(id)) {refreshAvailability();return;}
            const auto expected=original.result->runId;
            const auto notify=[=](QString message){status->setText(message);caseSec->refreshLayout();};
            MotionOcc::NativeLoadCaseOptions opts;
            opts.analysisBodyId=bodyCombo->currentIndex()>=0?bodyCombo->currentData().toInt():-1;
            opts.peaksPerSignal=peaks->value();
            QString error;
            if (!MotionOcc::parsePhysicalValue(tolerance->text(),"s",opts.mergeTolerance,error) ||
                opts.mergeTolerance<0. || !std::isfinite(opts.mergeTolerance)) {
                notify("合并容差应为非负时间。");
                tolerance->setFocus();
                return;
            }
            opts.synchronized=sync->isChecked();
            opts.includeBoundaryPeaks=inclusive->isChecked();
            for (int i=0;i<jointList->count();++i)
                if (jointList->item(i)->checkState()==Qt::Checked)
                    opts.jointIds.push_back(jointList->item(i)->data(Qt::UserRole).toInt());
            const int first=startNode->value();
            const bool mx=caseFormat->currentIndex()==0;
            QJsonObject annotations;
            if (!mx && host.addGeometry && !host.addGeometry(opts,annotations,error)) {notify(error);return;}
            const auto suffix=mx?QStringLiteral(".mx"):QStringLiteral(".json");
            const QPointer<QWidget> alive(caseSec);
            auto path=QFileDialog::getSaveFileName(this,"导出构件静力工况","load-cases"+suffix,
                               mx?"MX 结构载荷 (*.mx)":"JSON 载荷工况 (*.json)");
            if (!alive || path.isEmpty()) return;
            if (QFileInfo(path).suffix().isEmpty()) path+=suffix;
            if (!path.endsWith(suffix,Qt::CaseInsensitive)) {notify("文件扩展名与所选格式不符。");return;}
            const auto data=selectedData();
            if (!data.valid(id) || page->scenarioId()!=id || data.result->runId!=expected) {
                notify("求解结果已改变，请重新选择。");
                return;
            }
            QJsonObject document;
            if (!buildNativeLoadCases(*data.input,*data.result,opts,document,error)) {notify(error);return;}
            const int count=document["cases"].toArray().size();
            for (auto i=annotations.begin();i!=annotations.end();++i) document.insert(i.key(),i.value());
            NativeCaseMapping mapping;
            mapping.firstNode=first;
            for (int joint:opts.jointIds) mapping.targets.push_back({joint,{}});
            const bool ok=mx?exportNativeCaseDocument(path,document,mapping,error):
                             saveNativeCaseDocument(path,document,error);
            if (!ok) {notify(error);return;}
            notify(QStringLiteral("已保存 %1，%2 个工况").arg(QFileInfo(path).fileName()).arg(count));
            if (!mx && host.exportedJson) host.exportedJson(path);
        });
        refreshBodies();
    }
    std::function<void()> refreshAvailability;
};

// 结构侧以工况所声明的唯一分析体为准，当前工作台中的对象编号不参与匹配。
class MappingPage final : public Group {
    struct Row {int id=-1;QString name,hint;QStringList selected;bool active=false;};
    QJsonObject data;
    QString original;
    NativeSurfaceIndex index;
    std::vector<Row> rows;
    QComboBox* format;
    QSpinBox* first;
    QLineEdit *sourcePath,*meshPath,*manual,*filter;
    QListWidget *joints,*choices;
    QWidget* meshRow;
    QLabel *info,*hint,*state;
    QPushButton* generate;
    ButtonStyle style;
    bool updating=false;

    bool mapped() const {return format->currentIndex()==0;}
    static QLabel* note(QWidget* parent) {
        auto* l=new QLabel(parent);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        return l;
    }
    QWidget* fileRow(QLineEdit*& field,const char* key,const QString& prompt,bool canClear=false) {
        auto* box=new QWidget(this);
        auto* layout=new QHBoxLayout(box);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(4);
        field=new QLineEdit(box);
        field->setObjectName(key);
        field->setReadOnly(true);
        field->setPlaceholderText(prompt);
        field->setMinimumWidth(0);
        field->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        layout->addWidget(field,1);
        auto* choose=new QPushButton(canClear?"网格…":"工况…",box);
        choose->setObjectName(QString(key)+"Browse");
        choose->setToolTip(canClear?"从单层结构网格读取单元面名和节点号。只读取当前文件。":"选择导出的构件静力工况 JSON 文件。");
        style(choose,false);
        choose->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        choose->setFixedWidth(choose->fontMetrics().horizontalAdvance(choose->text())+32);
        layout->addWidget(choose);
        if (canClear) {
            auto* clear=field->addAction(field->style()->standardIcon(QStyle::SP_DialogCloseButton),
                                        QLineEdit::TrailingPosition);
            clear->setToolTip("清除网格和面名，改用手工输入。");
            clear->setVisible(false);
            connect(field,&QLineEdit::textChanged,this,[clear](const QString& value){clear->setVisible(!value.isEmpty());});
            connect(clear,&QAction::triggered,this,[this]{loadMesh(QString());});
        }
        connect(choose,&QPushButton::clicked,this,[this,canClear] {
            QPointer<QWidget> alive(this);
            const auto p=canClear?
                QFileDialog::getOpenFileName(window(),"读取承载面",QString(),"结构网格 (*.inp)"):
                QFileDialog::getOpenFileName(window(),"打开构件静力工况",QString(),"JSON 工况 (*.json)");
            if (!alive || p.isEmpty()) return;
            if (canClear) loadMesh(p);
            else loadSource(p);
        });
        return box;
    }
    void message(const QString& text) {
        state->setText(text);
        setRowVisible(state,!text.isEmpty());
        refreshLayout();
    }
    static QString fileHint(const QJsonObject& obj,int id) {
        const auto key=QString::number(id);
        QStringList names;
        for (const auto& v:obj["geometryReferences"].toObject()[key].toArray()) {
            const auto face=v.toObject();
            if (face["instanceNodeId"].toInt()<=0 || face["faceIndex"].toInt()<=0) continue;
            names<<QString("%1 / %2").arg(face["instanceNodeId"].toInt()).arg(face["faceIndex"].toInt());
        }
        if (!names.isEmpty()) return QString("几何参考（实例 / 面） %1").arg(names.join("，"));
        for (const auto& v:obj["jointFaceBindings"].toObject()[key].toArray())
            if (v.toInt(-1)>=0) names<<QString::number(v.toInt());
        return names.isEmpty()?QString():QString("原几何面序号 %1").arg(names.join("，"));
    }
    void loadSource(const QString& path) {
        // 读取失败先清空旧工况。不能把旧文件中的受力端继续写入。
        data={};original.clear();rows.clear();
        sourcePath->clear();sourcePath->setToolTip(QString());
        info->clear();
        {
            QSignalBlocker blocked(joints);
            joints->clear();
        }
        updateControls();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {message(f.errorString());return;}
        QJsonParseError pe;
        const auto doc=QJsonDocument::fromJson(f.readAll(),&pe);
        if (f.error()!=QFile::NoError) {message(f.errorString());return;}
        QString error;
        if (pe.error!=QJsonParseError::NoError || !doc.isObject()) {
            message(QString("工况文件无法解析，请核对内容（位置 %1）。").arg(pe.offset));return;
        }
        if (!validateNativeCaseDocument(doc.object(),error)) {message(error);return;}
        data=doc.object();original=path;
        sourcePath->setText(QFileInfo(path).fileName());
        sourcePath->setToolTip(path);sourcePath->setCursorPosition(0);
        const auto meta=data["info"].toObject();
        const auto src=meta["source"].toObject();
        const auto bid=src["analysisBodyId"].toInt(-1);
        const auto cases=data["cases"].toArray();
        auto name=src["analysisBodyName"].toString().trimmed();
        if (name.isEmpty()) name=QString("构件 %1").arg(bid);
        info->setText(QString("%1，%2 个工况%3").arg(name).arg(cases.size())
                     .arg(src["complete"].toBool(true)?QString():QStringLiteral("（部分结果）")));
        info->setToolTip(QString("%1  %2 至 %3 s，构件首帧坐标").arg(src["scenarioName"].toString())
                         .arg(cases.first().toObject()["timeSeconds"].toDouble(),0,'g',9)
                         .arg(cases.last().toObject()["timeSeconds"].toDouble(),0,'g',9));
        std::set<int> used;
        for (const auto& step:cases)
            for (const auto& load:step.toObject()["loads"].toArray()) used.insert(load.toObject()["jointId"].toInt(-1));
        {
            QSignalBlocker blocked(joints);
            for (const auto& v:data["joints"].toArray()) {
                const auto j=v.toObject();const int id=j["id"].toInt(-1);
                if (!used.count(id)) continue;
                const auto end=j["actionBodyId"].toInt(-1)==bid?"I":"J";
                auto label=j["name"].toString().trimmed();
                if (label.isEmpty()) label=QString("运动副 %1").arg(id);
                label+=" ("+QString(end)+")";
                rows.push_back({id,label,fileHint(data,id),{},true});
                auto* item=new QListWidgetItem(label,joints);
                item->setData(Qt::UserRole,id);
                item->setFlags(item->flags()|Qt::ItemIsUserCheckable);
                item->setCheckState(Qt::Checked);
            }
            if (!rows.empty()) joints->setCurrentRow(0);
        }
        joints->setFixedHeight(std::clamp(joints->count(),1,5)*std::max(joints->sizeHintForRow(0),fontMetrics().height()+5)+6);
        updateControls();
    }
    void loadMesh(const QString& path) {
        meshPath->clear();
        meshPath->setToolTip("可直接填写接收模型中的单元面名，也可先选择结构网格。");
        index={};
        {
            QSignalBlocker blocked(choices);
            choices->clear();
        }
        for (auto& row:rows) row.selected.clear();
        if (path.isEmpty()) {updateControls();return;}
        QString error;
        if (!indexNativeSurfaceModel(path,index,error)) {updateControls();message(error);return;}
        meshPath->setText(QFileInfo(path).fileName());
        meshPath->setToolTip(QString("%1\n%2 个单元面，最大节点号 %3").arg(path).arg(index.surfaces.size()).arg(index.largestNode));
        meshPath->setCursorPosition(0);
        {
            QSignalBlocker blocked(choices);
            auto names=index.surfaces.values();
            std::sort(names.begin(),names.end());
            for (const auto& name:names) {
                auto* item=new QListWidgetItem(name,choices);
                item->setFlags(item->flags()|Qt::ItemIsUserCheckable);
                item->setCheckState(Qt::Unchecked);
                item->setToolTip(name);
            }
            choices->setFixedHeight(std::clamp(choices->count(),1,5)*std::max(choices->sizeHintForRow(0),fontMetrics().height()+4)+6);
        }
        updateControls();
    }
    Row* current() {
        const int i=joints->currentRow();
        return i>=0 && i<int(rows.size())?&rows[i]:nullptr;
    }
    QString buildMapping(NativeCaseMapping& map) {
        map.firstNode=first->value();
        map.format=mapped()?NativeLoadFormat::AbaqusInp:NativeLoadFormat::MxSimMx;
        QSet<QString> used;
        const bool fromGrid=mapped() && !index.path.isEmpty();
        if (fromGrid && !index.upToDate()) return "结构网格已改变，请重新读取。";
        QString warning;
        const auto mark=[&](const QString& text){if (warning.isEmpty()) warning=text;};
        for (int i=0;i<int(rows.size());++i) {
            auto& row=rows[i];auto* item=joints->item(i);
            row.active=item->checkState()==Qt::Checked;
            auto text=row.name;
            if (row.active) {
                const qint64 node=qint64(map.firstNode)+qint64(map.targets.size());
                if (node>999999999) mark("参考节点编号超出有效范围。");
                text=QString("%1    %2").arg(node).arg(text);
                if (mapped()) {
                    if (fromGrid && node<=999999999 && index.conflict(int(node)))
                        mark(QString("节点号 %1 或关联名称已使用，请更改起始节点。").arg(node));
                    if (row.selected.isEmpty()) mark(QString("请为 %1 指定承载面。").arg(row.name));
                    else text+=QString("  ·  %1 面").arg(row.selected.size());
                    for (const auto& s:row.selected) {
                        const auto name=s.trimmed().toUpper();
                        if (name.isEmpty()) mark(QString("%1 有空白面名。").arg(row.name));
                        if (fromGrid && !index.surfaces.contains(name)) mark(QString("网格中没有面 %1。").arg(name));
                        if (used.contains(name)) mark(QString("面 %1 重复使用，请检查已选运动副。").arg(name));
                        used.insert(name);
                    }
                }
                map.targets.push_back({row.id,mapped()?row.selected:QStringList()});
            }
            item->setText(text);
            item->setToolTip(text+(mapped() && !row.selected.isEmpty()?"\n"+row.selected.join(", "):QString())+
                             (row.hint.isEmpty()?QString():"\n"+row.hint));
        }
        if (map.targets.empty()) return data.isEmpty()?QStringLiteral("请选择构件工况文件。"):QStringLiteral("请勾选运动副。");
        return warning;
    }
    void updateControls(bool changeFocus=true) {
        if (updating) return;
        QScopedValueRollback<bool> guard(updating,true);
        const QSignalBlocker block(joints);
        NativeCaseMapping map;
        const auto issue=buildMapping(map);
        const bool present=!rows.empty();
        const auto* row=current();
        const bool use=mapped() && row && row->active;
        const bool byFile=use && !index.path.isEmpty();
        setRowVisible(info,present);
        setRowVisible(joints,present);
        setRowVisible(meshRow,mapped());
        setRowVisible(choices,byFile);
        setRowVisible(filter,byFile && choices->count()>5);
        setRowVisible(manual,use && !byFile);
        setRowVisible(hint,use);
        if (changeFocus && use) {
            const QSignalBlocker m(manual),c(choices);
            manual->setText(row->selected.join(", "));
            manual->setCursorPosition(0);
            filter->clear();
            for (int i=0;i<choices->count();++i) {
                auto* item=choices->item(i);
                item->setCheckState(row->selected.contains(item->text())?Qt::Checked:Qt::Unchecked);
            }
        }
        if (use) {
            QString text=row->name+" 的承载面";
            if (!row->hint.isEmpty()) text+="\n"+row->hint;
            hint->setText(text);
            hint->setToolTip("几何序号仅用于比对。分布耦合使用接收模型中的单元面名。");
        }
        generate->setEnabled(issue.isEmpty());
        const auto guidance=mapped()?(byFile?
              QStringLiteral("生成载荷片段，每步重设全部集中载荷。"):
              QStringLiteral("面名和节点号未对照网格。每步重设全部集中载荷。")):
              QStringLiteral("请在结构模型中连接参考节点。");
        message(issue.isEmpty()?guidance:issue);
    }
    void write() {
        NativeCaseMapping map;
        QString issue;
        {
            QSignalBlocker blocked(joints);
            issue=buildMapping(map);
        }
        if (!issue.isEmpty()) {updateControls();return;}
        const bool inp=mapped();
        const auto suffix=inp?QStringLiteral(".inp"):QStringLiteral(".mx");
        QPointer<QWidget> alive(this);
        const auto expected=data;
        auto path=QFileDialog::getSaveFileName(window(),"导出结构载荷","load-steps"+suffix,
                     inp?"INP 载荷片段 (*.inp)":"MX 参考节点载荷 (*.mx)");
        if (!alive || path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path+=suffix;
        if (!path.endsWith(suffix,Qt::CaseInsensitive)) {message("文件扩展名与所选格式不符。");return;}
        if (QFileInfo(path)==QFileInfo(original) || (!index.path.isEmpty() && QFileInfo(path)==QFileInfo(index.path))) {
            message("请选择其他文件名，保留原工况和结构网格。");return;
        }
        if (data!=expected || (inp && !index.path.isEmpty() && !index.upToDate())) {
            message("工况或结构网格已改变，请重新选择。");return;
        }
        if (!exportNativeCaseDocument(path,data,map,issue)) {message(issue);return;}
        message(QString("已保存 %1，共 %2 个参考节点。").arg(QFileInfo(path).fileName()).arg(map.targets.size()));
    }
public:
    MappingPage(QWidget* parent,const ButtonStyle& buttons)
        :Group(QStringLiteral("结构载荷映射"),parent),style(buttons) {
        setObjectName("mxLoadMapping");
        addRow(fileRow(sourcePath,"mxCaseFile","JSON 工况"));
        info=note(this);
        info->setObjectName("mxCaseSummary");
        addRow(info);
        format=caseCombo(this,"mxMappingFormat");
        format->addItems({"INP 分布耦合","MX 参考节点载荷"});
        format->setToolTip("INP 将参考节点与三维结构单元面分布耦合。MX 输出节点与载荷，连接关系需在接收模型中建立。");
        addRow("文件格式:",format);
        meshRow=fileRow(meshPath,"mxCaseGrid","可选 INP 网格",true);
        addRow(meshRow);
        first=new QSpinBox(this);
        first->setObjectName("mxMappingFirstNode");
        first->setButtonSymbols(QAbstractSpinBox::NoButtons);
        first->setRange(1,999999999);
        first->setValue(900001);
        first->setToolTip("按勾选顺序连续编号。避免与结构模型现有节点重号。");
        addRow("起始节点:",first);
        joints=new QListWidget(this);
        joints->setObjectName("mxMappingJoints");
        joints->setToolTip("勾选要导出的运动副。单击一行，为当前连接点分配承载面。");
        joints->setSelectionMode(QAbstractItemView::SingleSelection);
        joints->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        joints->setTextElideMode(Qt::ElideMiddle);
        addRow(joints);
        hint=note(this);addRow(hint);
        manual=new QLineEdit(this);
        manual->setObjectName("mxMappingSurfaceNames");
        manual->setPlaceholderText("结构面名，多个用逗号分隔");
        manual->setToolTip("使用全局单元面名。多个面取并集，与同一参考节点相连。");
        addRow(manual);
        filter=new QLineEdit(this);
        filter->setPlaceholderText("查找单元面");
        filter->setClearButtonEnabled(true);
        addRow(filter);
        choices=new QListWidget(this);
        choices->setObjectName("mxMappingSurfaces");
        choices->setToolTip("勾选一个或多个单元面。多个面先取并集，再建立一处分布耦合。");
        choices->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        choices->setTextElideMode(Qt::ElideMiddle);
        addRow(choices);
        state=note(this);state->setObjectName("mxMappingStatus");
        addRow(state);
        generate=new QPushButton("导出结构载荷…",this);
        generate->setObjectName("mxGenerateRbe3StaticCasesBtn");
        generate->setToolTip("生成结构载荷文件。请在接收模型中核对坐标、单位、耦合自由度和边界条件。");
        style(generate,true);
        addRow(generate);
        connect(format,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{updateControls();});
        connect(first,qOverload<int>(&QSpinBox::valueChanged),this,[this]{updateControls(false);});
        connect(joints,&QListWidget::currentRowChanged,this,[this]{updateControls();});
        connect(joints,&QListWidget::itemChanged,this,[this]{updateControls();});
        connect(filter,&QLineEdit::textChanged,this,[this](const QString& text) {
            for (int i=0;i<choices->count();++i) {
                auto* item=choices->item(i);
                item->setHidden(!item->text().contains(text.trimmed(),Qt::CaseInsensitive));
            }
        });
        connect(manual,&QLineEdit::textChanged,this,[this](const QString& value) {
            if (updating || !current()) return;
            auto list=value.trimmed().isEmpty()?QStringList():QString(value).replace("，",",").split(',');
            for (auto& name:list) name=name.trimmed();
            current()->selected=list;
            updateControls(false);
        });
        connect(choices,&QListWidget::itemChanged,this,[this](QListWidgetItem* item) {
            if (updating || !current()) return;
            auto& list=current()->selected;
            if (item->checkState()==Qt::Checked) list.push_back(item->text());
            else list.removeAll(item->text());
            updateControls(false);
        });
        connect(generate,&QPushButton::clicked,this,[this]{write();});
        updateControls();
    }
};
} // namespace MxLoadUi
