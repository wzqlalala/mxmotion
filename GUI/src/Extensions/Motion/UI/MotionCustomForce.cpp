#pragma execution_character_set("utf-8")
#include "MotionMeasurementPanels.h"
#include "MxMateJointRules.h"
#include "MotionPanelHub.h"
#include "MotionJsonBridge.h"
#include "MotionUiHelpers.h"
#include "mPanelHostProvider.h"
#include "mGetSetTypeTemplate.h"
#include "mFoldSection.h"
#include "mMotionPickerActivate.h"
#include "mMotionExprBuilderWidget.h"
#include "../MotionTrial.h"
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QVector3D>
#include <QScrollArea>
#include <QTimer>
#include <QPlainTextEdit>

namespace MxMotionExt {
namespace {
using namespace MechMainWindow;
using namespace MotionOcc;
QVector3D coordinates(const QJsonValue& data) {
    const auto o=data.toObject();
    const auto a=data.toArray();
    if(a.size()==3)return QVector3D(a[0].toDouble(),a[1].toDouble(),a[2].toDouble());
    return QVector3D(o["x"].toDouble(),o["y"].toDouble(),o["z"].toDouble());
}
QJsonObject jsonVector(QVector3D v) {return {{"x",v.x()},{"y",v.y()},{"z",v.z()}};}

// 与原有四类力元一致，localI、localJ 等字段使用初始装配坐标，求解器创建标记时转换为随体坐标。
class CustomForcePanel final:public QWidget {
    ModelData::mModelData* model;
    QJsonObject original;
    QComboBox* kind;
    mMotionExprBuilderWidget* formula;
    QString editingUnit;
    QMap<QString,QString> formulaByUnit;
    FoldSection* formulaGroup=nullptr;
    QLabel* message;
    struct End {
        FoldSection* group;
        QComboBox* body;
        mPointPickerWidget* picker;
        QString bodyKey,localKey;
        int id() const {return body->currentData().toInt();}
    };
    End action,base,origin,target;
    QVBoxLayout* root;
    FoldSection* section(const QString& title){
        auto* group=new FoldSection(title,this);
        root->addWidget(group);
        return group;
    }
    End endpoint(const NativeMotionDocument& doc,const QString& title,const QString& key,const QString& localKey) {
        auto* group=section(title);
        auto* body=new QComboBox(group);
        body->setObjectName("mxCustom_"+key);
        body->addItem("大地",-1);
        body->setToolTip("坐标按初始装配位置输入。选择大地时，该点固定在空间中。");
        const auto names=MxMateJoints::objectLabels(doc.collection("bodies"),"运动体");
        for(const auto& item:doc.collection("bodies")){
            const auto row=item.toObject();
            body->addItem(names.value(row["id"].toInt()),row["id"].toInt());
        }
        const int id=original.value(key).toInt(-1);
        body->setCurrentIndex(body->findData(id));
        group->addRow("运动体:",body);
        auto* picker=new mPointPickerWidget("指定点","模型拾取",group);
        picker->setObjectName("mxCustom_"+localKey);
        installSafePointPickerCalculator(picker);
        picker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        picker->setCoordinate(coordinates(original.value(localKey)));
        group->addRow(picker);
        // 新端点先定位到质心。切换运动体时保留已经拾取的装配点。
        auto old=std::make_shared<int>(id);
        connect(body,qOverload<int>(&QComboBox::currentIndexChanged),this,[body,picker,old]{
            const auto doc=measurementDocument();
            if((picker->coordinate()-coordinates(doc.entity("bodies",*old)["centerOfMass"])).length()<1.e-7)
                picker->setCoordinate(coordinates(doc.entity("bodies",body->currentData().toInt())["centerOfMass"]));
            *old=body->currentData().toInt();
        });
        return {group,body,picker,key,localKey};
    }
    bool torque() const {return kind->currentData().toString().endsWith("Torques");}
    bool three() const {return kind->currentData().toString().startsWith("three");}
    QString quantity() const {return torque()?"N·mm":"N";}
    QString key()const {return torque()?"torqueFunction":"forceFunction";}
    void refresh() {
        base.group->setVisible(!three());
        origin.group->setVisible(three());target.group->setVisible(three());
        // 保留同物理量的输入，防止从力改为力矩后将无单位数值改作另一种载荷。
        if(editingUnit!=quantity()) {
            formulaByUnit.insert(editingUnit,formula->expression());
            editingUnit=quantity();
            formula->setExpression({});
            formula->setUnit(editingUnit,"t: s");
            formula->setExpression(formulaByUnit.value(editingUnit));
        }
        showStatus({});
        kind->setToolTip(three()?"方向由起点指向终点。":torque()?"正力矩绕两点连线按右手定则计算。":"沿作用点与基本点的连线施力。");
    }
    void showStatus(const QString& text) {
        message->setText(text);
        message->setVisible(!text.isEmpty());
    }
    void revealFormula() {
        formulaGroup->setExpanded(true);
        QTimer::singleShot(0,this,[this]{
            auto* edit=formula->findChild<QPlainTextEdit*>("mxMotionExprEdit");
            if(!edit || !isVisible())return;
            edit->setFocus(Qt::OtherFocusReason);
            for(auto* w=parentWidget();w;w=w->parentWidget())
                if(auto* area=qobject_cast<QScrollArea*>(w)) {
                    area->ensureWidgetVisible(edit,6,edit->height()+8);
                    break;
                }
        });
    }
    void save() {
        if(model!=activeMeasurementModel())return;
        const auto col=kind->currentData().toString();
        const auto expression=formula->expression().trimmed();
        QString reason;
        if(expression.isEmpty()){showStatus("请输入载荷函数。");revealFormula();return;}
        if(!checkModelFormula(expression,quantity(),false,false,reason)){
            showStatus({});revealFormula();return;
        }
        auto doc=measurementDocument();
        auto row=original;
        if(!row.isEmpty() && doc.entity(col,row.value("id").toInt())!=row){
            showStatus("该载荷已更改，请重新打开。");return;
        }
        if(action.id()<0 && (three() || base.id()<0)){showStatus("请选择受力运动体。");return;}
        if(!three() && action.id()==base.id()){showStatus("请分别选择相对运动的两个对象。");return;}
        if((three()?target.picker->coordinate()-origin.picker->coordinate():action.picker->coordinate()-base.picker->coordinate()).lengthSquared()<1.e-16f) {
            showStatus("用于确定方向的两点重合，请重新选择。");return;
        }
        if(row.isEmpty()) {
            int id=1;
            for(const auto* group:{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"})
                id=std::max(id,nextExtendedEntityId(doc,group));
            row={{"id",id},{"name",QString("自定义%1-%2").arg(kind->currentText()).arg(id)},{"enabled",true},{"customFormula",true}};
            if(!three())row[torque()?"axisMode":"directionMode"]=0;
        }
        row[key()]=expression;
        for(const auto& end:{action,base,origin,target}) {
            if(end.group->isHidden())continue;
            if(end.body->currentIndex()<0 || (end.id()>=0 && doc.entity("bodies",end.id()).isEmpty())){
                showStatus("指定的运动体不存在，请重新选择。");return;
            }
            row[end.bodyKey]=end.id();
            const auto point=end.picker->coordinate();
            row[end.localKey]=jsonVector(point);
        }
        replaceMeasurementRow(doc,col,row);
        QPointer<CustomForcePanel> guard(this);
        commitTrialEdit(model,doc,"保存自定义力");
        if(guard && isVisible()){
            original=measurementDocument().entity(col,row["id"].toInt());
            kind->setEnabled(false);
            showStatus("已保存"+original["name"].toString()+"。");
        }
    }
public:
    CustomForcePanel(const NativeMotionDocument& doc,const QString& col,int id):
      model(activeMeasurementModel()),original(id<0?QJsonObject():doc.entity(col,id)) {
        setObjectName("mxCustomForcePanel");
        root=new QVBoxLayout(this);root->setSpacing(MxFunctions::UiMetrics::rowGap());
        auto* info=section("自定义力");
        kind=new QComboBox(info);kind->setObjectName("mxCustomForceType");
        kind->addItem("两点力","scalarForces");kind->addItem("两点力矩","scalarTorques");
        kind->addItem("三点力","threePointForces");kind->addItem("三点力矩","threePointTorques");
        if(id>=0){kind->setCurrentIndex(kind->findData(col));kind->setEnabled(false);}
        info->addRow("作用方式:",kind);
        action=endpoint(doc,"作用点","bodyIId","localI");
        base=endpoint(doc,"基本点","bodyJId","localJ");
        origin=endpoint(doc,"方向起点","originBodyId","localOrigin");
        target=endpoint(doc,"方向终点","targetBodyId","localTarget");
        auto* func=section("载荷函数");formulaGroup=func;
        formula=new mMotionExprBuilderWidget(func);formula->setObjectName("mxCustomFormula");
        formula->setProperty("mxPreferVariables",true);
        editingUnit=quantity();
        formula->setUnit(editingUnit,"t: s");
        formula->setExpression(original.value(key()).toString());
        func->addRow(formula);
        message=new QLabel(this);message->setTextFormat(Qt::PlainText);message->setWordWrap(true);message->setObjectName("mxCustomMessage");root->addWidget(message);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,this);
        buttons->button(QDialogButtonBox::Save)->setText("保存");
        buttons->button(QDialogButtonBox::Save)->setObjectName("mxSaveCustomForce");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        root->addWidget(buttons);root->addStretch();
        connect(buttons,&QDialogButtonBox::accepted,this,[this]{save();});
        connect(buttons,&QDialogButtonBox::rejected,this,[]{if(auto* h=MechCommon::panelHostRef())h->unEditInfoWindow();});
        connect(kind,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refresh();});
        connect(formula,&mMotionExprBuilderWidget::expressionChanged,this,[this]{showStatus({});});
        refresh();
    }
};
}

void MotionPanelHub::openCustomForce(const QString& col,int id) {
    if(!activeMeasurementModel())return;
    if(auto* host=MechCommon::panelHostRef())host->unEditInfoWindow();
    const auto doc=measurementDocument();
    if(id>=0 && doc.entity(col,id).isEmpty())return;
    auto* panel=new CustomForcePanel(doc,col,id);
    mountPanel(panel);
    m_measurementPanel=panel;
}
}
