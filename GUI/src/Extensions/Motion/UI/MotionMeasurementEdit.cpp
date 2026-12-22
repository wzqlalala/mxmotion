#pragma execution_character_set("utf-8")
#include "MotionMeasurementPanels.h"
#include "MxMateJointRules.h"
#include "MotionPanelHub.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "NativeMeasurementSignals.h"
#include "NativeJointFriction.h"
#include "NativeMotionTypedPanels.h"
#include "NativePhysicalInput.h"
#include "mPanelHostProvider.h"
#include "mGetSetTypeTemplate.h"
#include "mFoldSection.h"
#include "mMotionPickerActivate.h"
#include "../MotionTrial.h"
#include "../Advanced/TrialAdvanced.h"
#include <QCheckBox>
#include <QToolTip>
#include <QVector3D>
#include <QStandardItemModel>

namespace MxMotionExt {
int pickMeasurementFeature(const MotionOcc::NativeMotionDocument&,bool,int&);
namespace {
using namespace MotionOcc;
using namespace MechMainWindow;

QVector3D v3(const QJsonValue& value) {
    const auto a=value.toArray();
    if(a.size()==3) return QVector3D(a[0].toDouble(),a[1].toDouble(),a[2].toDouble());
    const auto o=value.toObject();
    return QVector3D(o.value("x").toDouble(),o.value("y").toDouble(),o.value("z").toDouble());
}
QJsonObject xyz(const QVector3D& value) {return {{"x",value.x()},{"y",value.y()},{"z",value.z()}};}
int currentId(const QComboBox* box) {return box->currentIndex()<0?-1:box->currentData().toInt();}
const QMap<QString,QString> labels{
    {"Position","位置"},{"Rotation","姿态角"},{"Velocity","线速度"},{"AngularVelocity","角速度"},
    {"Acceleration","线加速度"},{"AngularAcceleration","角加速度"},
    {"ReactionForce","全局系基本体反力"},{"ReactionTorque","全局系基本体反力矩"},
    {"JointReactionForce","副参考系动作体反力"},{"JointReactionTorque","副参考系动作体反力矩"},
    {"JointCoordinate","单自由度坐标"},{"JointRate","单自由度速度"},
    {"FrictionForceZ","动作体轴向摩擦力 · J+Z"},{"FrictionTorqueZ","动作体摩擦力矩 · J+Z"},{"RadialLoad","径向载荷 · J XY"},
    {"SwingAngle","两轴摆角"},{"Angle","指定轴转角"},{"Distance","两点距离"},
    {"DeltaPosition","相对位置 B − A"},{"DeltaVelocity","相对速度 B − A"},{"DeltaAcceleration","相对加速度 B − A"},
    {"RelVelocity","距离变化速度"},{"RelAcceleration","距离变化加速度"},{"SignedPlaneDistance","点到平面有向距离"},
    {"SurfaceDistance","点到有限面最近距"},{"PointEdgeDistance","点到有限边最近距"},{"EdgeEdgeDistance","边到边最近距"},
    {"EdgeFaceDistance","边到面最近距"},{"FaceFaceDistance","面到面最近距"},
    {"ActuationForce","驱动力"},{"ActuationTorque","驱动力矩"},{"ImposedValue","驱动位移"},{"ImposedSpeed","驱动速度"},
    {"ImposedAcc","驱动加速度"},{"Coordinate","实际位移"},{"Rate","实际速度"},{"CoordinateAcceleration","实际加速度"}
};

class MeasurementPanel final : public QWidget {
    NativeMotionDocument doc;
    ModelData::mModelData* model;
    QJsonObject row;
    int id;
    QVector<NativeSignal> sources;
    QVBoxLayout* root;
    FoldSection *base,*common,*geometry,*expression,*object;
    QComboBox *kind,*component,*axes,*ref,*body,*joint,*drive,*source,*variable,*unit,*a,*b,*momentBody,*axisBody;
    QLineEdit *formula,*chord;
    QCheckBox* shift;
    QLabel *binding,*status;
    void showStatus(const QString& text) {
        status->setText(text);
        status->setVisible(!text.isEmpty());
    }
    mPointPickerWidget *pointA,*pointB,*momentPoint,*reference;
    mDirectionSelectorWidget *dir,*dirB;
    QPushButton *featureA,*featureB;
    FoldSection* section(const QString& title) {
        auto* f=new FoldSection(title,this);root->addWidget(f);return f;
    }
    QComboBox* selection(FoldSection* owner,const QString& label,const QString& col,int selected) {
        auto* combo=new QComboBox(owner);
        combo->addItem(QString(),-1);
        const auto names=MxMateJoints::objectLabels(doc.collection(col),"未命名");
        for(const auto& item:doc.collection(col)) {
            const auto o=item.toObject();
            const int key=o.value("id").toInt(-1);
            combo->addItem(names.value(key),key);
        }
        combo->setCurrentIndex(combo->findData(selected));
        owner->addRow(label,combo);return combo;
    }
    mDirectionSelectorWidget* direction(const QString& title,const QString& field) {
        auto* input=new mDirectionSelectorWidget(title,false,QString(),false,QString(),false,geometry);
        installMotionDirectionPickerCalculator(input);
        input->setDirectionMode(mDirectionSelectorWidget::DirectInput);
        input->setDirection(row.contains(field)?v3(row.value(field)):QVector3D(0,0,1));
        geometry->addRow(input);
        connect(input,&mDirectionSelectorWidget::layoutRefreshRequested,geometry,&FoldSection::refreshLayout);
        return input;
    }
    QVector3D center(int key) const {return v3(doc.entity("bodies",key).value("centerOfMass"));}
    mPointPickerWidget* point(const QString& title,QComboBox* owner,const QJsonValue& local) {
        auto* editor=new mPointPickerWidget(title,"模型拾取",geometry);
        installSafePointPickerCalculator(editor);
        editor->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        editor->setCoordinate(center(currentId(owner))+v3(local));
        geometry->addRow(editor);
        return editor;
    }
    QString type() const {return kind->currentData().toString();}
    QString quantity() const {return variable->currentData().toString();}
    void populate(QString selected={}) {
        QSignalBlocker guard(variable);
        variable->clear();
        if(type()=="Output") {
            for(const auto& f:sources) if(source->currentData().toString()==f.kind+":"+QString::number(f.id)) {
                variable->addItem(f.title+(f.unit.isEmpty()?QString():" ("+f.unit+")"),f.variable);
                variable->setItemData(variable->count()-1,f.vectorValue,Qt::UserRole+1);
                variable->setItemData(variable->count()-1,f.token,Qt::ToolTipRole);
            }
        } else {
            auto list=nativeSensorVariables(type());
            const auto d=doc.entity("drives",currentId(drive));
            if(type()=="DriveActuation" && (d.value("controlMode")=="Force" || d.value("controlMode")=="Torque"))
                list=QStringList{"ActuationForce","ActuationTorque","Coordinate","Rate","CoordinateAcceleration","ReactionForce","ReactionTorque"};
            const auto j=doc.entity("joints",currentId(joint));
            for(const auto& field:list) {
                variable->addItem(labels.value(field,field),field);
                if(type()!="JointReaction") continue;
                QString why;
                auto jt=j.value("jointType").toString();
                if((field=="JointCoordinate" || field=="JointRate") && jt!="Revolute" && jt!="Translational") why="请选择旋转副或移动副。";
                if(field=="SwingAngle" && jt!="Spherical") why="请选择球副。";
                if(field.startsWith("Friction") || field=="RadialLoad") why=jointFrictionIssue(j,field);
                if(!why.isEmpty()) {
                    auto* m=qobject_cast<QStandardItemModel*>(variable->model());
                    if(m) {auto* item=m->item(variable->count()-1);item->setEnabled(false);item->setToolTip(why);}
                }
            }
        }
        const auto idx=variable->findData(selected);
        if(idx>=0) variable->setCurrentIndex(idx);
        variable->setObjectName(type()=="JointReaction"?"mxJointMeasurementVariable":type()=="Distance"?"mxDistanceQuantity":"mxMeasurementVariable");
        updateFields();
    }
    QJsonObject definition() const {
        auto updated=row;
        const auto k=type(),v=quantity();
        if(updated["name"].toString().trimmed().isEmpty())updated["name"]=QString("测量-%1").arg(id);
        updated["sensorType"]=k;
        updated["id"]=id;
        updated["variable"]=k=="Expression"?"Expression":v;
        updated["coordSystem"]=!common->isHidden() && axes->isEnabled()?axes->currentData().toString():QString("GlobalFixed");
        updated["referenceBodyId"]=updated.value("coordSystem")=="BodyFixed"?currentId(ref):-1;
        updated["componentMode"]=common->isHidden()?QString("Magnitude"):component->currentData().toString();
        updated.remove("component");updated.remove("referenceFrame");
        if(k!="Expression") {updated.remove("outputUnit");updated.remove("expression");}
        if(k!="Output") {updated.remove("sourceType");updated.remove("sourceId");}
        // 初始化各页时会补入候选对象。保存仅保留当前测量实际引用的对象，避免删除无关元件时误报依赖。
        if(!k.startsWith("Body")) {updated.remove("targetBodyId");updated.remove("referencePoint");}
        if(k!="DriveActuation") updated.remove("targetDriveId");
        if(k!="JointReaction") {updated.remove("targetJointId");updated.remove("useMomentPoint");updated.remove("momentPoint");}
        if(k!="Distance") {
            for(const auto* key:{"pointA","pointB","surfaceRef","featureRefA","surfaceTriangles",
                    "featureTrianglesA","surfaceDeflectionMm","planeNormal"}) updated.remove(key);
        }
        if(k!="Angle") {
            for(const auto* key:{"axisBodyId","bodyAId","bodyBId","axisDirection","axisDirectionB"}) updated.remove(key);
        }
        const auto local=[&](QComboBox* combo,mPointPickerWidget* pick) {
            return xyz(pick->coordinate()-center(currentId(combo)));
        };
        const auto pointRef=[&](QComboBox* combo,mPointPickerWidget* pick) {
            return QJsonObject{{"bodyId",currentId(combo)},{"localPos",local(combo,pick)}};
        };
        if(k=="Output") {
            const auto tokens=source->currentData().toString().split(':');
            updated["sourceType"]=tokens.value(0);updated["sourceId"]=tokens.size()>1?tokens[1].toInt():-1;
        } else if(k=="Expression") {
            updated["outputUnit"]=unit->currentText().trimmed();updated["expression"]=formula->text().trimmed();
        } else if(k=="JointReaction") {
            updated["targetJointId"]=currentId(joint);
            updated["useMomentPoint"]=shift->isChecked() && v.endsWith("Torque");
            if(updated.value("useMomentPoint").toBool()) updated["momentPoint"]=pointRef(momentBody,momentPoint);
            else updated.remove("momentPoint");
        } else if(k=="DriveActuation") updated["targetDriveId"]=currentId(drive);
        else if(k.startsWith("Body")) {
            updated["targetBodyId"]=currentId(body);updated["referencePoint"]=local(body,reference);
        } else if(k=="Distance") {
            updated["pointA"]=pointRef(a,pointA);updated["pointB"]=pointRef(b,pointB);
            if(v=="SignedPlaneDistance") updated["planeNormal"]=xyz(dir->getDirection().value<QVector3D>());
            else updated.remove("planeNormal");
            if(!featureB->isHidden()) {
                double tol=0;QString error;
                if(parsePhysicalValue(chord->text(),"mm",tol,error)) updated["surfaceDeflectionMm"]=tol;
            } else {updated.remove("surfaceRef");updated.remove("surfaceTriangles");updated.remove("surfaceDeflectionMm");}
            if(featureA->isHidden()) {updated.remove("featureRefA");updated.remove("featureTrianglesA");}
        } else if(k=="Angle") {
            updated["axisBodyId"]=v=="SwingAngle"?-1:currentId(axisBody);
            updated["axisDirection"]=xyz(dir->getDirection().value<QVector3D>());
            updated["bodyAId"]=currentId(a);updated["bodyBId"]=currentId(b);
            if(v=="SwingAngle") updated["axisDirectionB"]=xyz(dirB->getDirection().value<QVector3D>());
            else updated.remove("axisDirectionB");
        }
        return updated;
    }
    void pickFeature(bool left) {
        const auto v=quantity();
        const bool edge=left?v!="FaceFaceDistance":v.endsWith("EdgeDistance");
        int index=-1;
        QPointer<MeasurementPanel> alive(this);
        const auto snapshot=doc;
        const int part=pickMeasurementFeature(snapshot,edge,index);
        if(!alive || part<0 || index<0 || activeMeasurementModel()!=model) return;
        int bodyId=-1;
        for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it) {
            if(!it.value().contains(part)) continue;
            if(bodyId>=0) {showStatus("该零件关联多个运动体，请检查绑定。");return;}
            bodyId=it.key();
        }
        QString error;
        const auto feature=advancedFeatureRef(model,part,index,edge,error);
        if(feature.isEmpty()) {showStatus(error);return;}
        row[left?"featureRefA":"surfaceRef"]=feature;
        row.remove(left?"featureTrianglesA":"surfaceTriangles");
        auto* target=left?a:b;
        target->setCurrentIndex(target->findData(bodyId));
        updateFields();
    }

    void updateFields() {
        const auto t=type(),v=quantity();
        const bool dist=t=="Distance",angle=t=="Angle",moment=t=="JointReaction" && v.endsWith("Torque");
        const bool surface=dist && (v=="SurfaceDistance" || v.endsWith("EdgeDistance") || v.endsWith("FaceDistance"));
        const bool first=surface && (v.startsWith("Edge") || v=="FaceFaceDistance");
        const bool vec=t.startsWith("Body") || v.startsWith("Delta") || (t=="Output"?variable->currentData(Qt::UserRole+1).toBool():
            (t=="DriveActuation" || t=="JointReaction") && (v.endsWith("Torque") || v.endsWith("Force")));
        expression->setVisible(t=="Expression");
        common->setVisible(vec);
        const bool jointAxes=v.startsWith("JointReaction");
        axes->setEnabled(!jointAxes);
        common->setRowVisible(axes,!jointAxes);
        common->setRowVisible(ref,axes->isEnabled() && axes->currentIndex()==1);
        object->setVisible(t!="Expression");
        object->setRowVisible(source,t=="Output");object->setRowVisible(joint,t=="JointReaction");
        object->setRowVisible(drive,t=="DriveActuation");object->setRowVisible(body,t.startsWith("Body"));
        geometry->setVisible(dist || angle || moment || t.startsWith("Body"));
        geometry->setRowVisible(reference,t.startsWith("Body"));
        geometry->setRowVisible(shift,moment);geometry->setRowVisible(momentBody,moment && shift->isChecked());
        geometry->setRowVisible(momentPoint,moment && shift->isChecked());
        geometry->setRowVisible(axisBody,angle && v!="SwingAngle");
        geometry->setRowVisible(a,dist || angle);geometry->setRowVisible(b,dist || angle);
        geometry->setRowVisible(pointA,dist && !first);geometry->setRowVisible(pointB,dist && !surface);
        geometry->setRowVisible(dir,angle || v=="SignedPlaneDistance");geometry->setRowVisible(dirB,angle && v=="SwingAngle");
        a->setEnabled(!first);
        b->setEnabled(!surface);
        auto caption=[&](bool left) {
            const auto side=left?QString("A"):QString("B");
            const auto ref=row.value(left?"featureRefA":"surfaceRef").toObject();
            const bool edge=left?v!="FaceFaceDistance":v.endsWith("EdgeDistance");
            const auto title=edge?QString("边"):QString("面");
            const auto idx=ref.value(edge?"edgeId":"faceId").toInt(-1);
            if(idx<0)return "拾取 "+side+" 侧几何"+title;
            const auto parts=doc.root.value("geometryExchange").toObject().value("parts").toArray();
            const auto names=MxMateJoints::objectLabels(parts,"零件",true);
            return side+" · "+names.value(ref.value("nodeId").toInt(),"已选")+" · "+title;
        };
        featureA->setText(caption(true));featureB->setText(caption(false));
        geometry->setRowVisible(chord,surface);geometry->setRowVisible(featureA,first);geometry->setRowVisible(featureB,surface);
        dir->setToolTip(v=="SignedPlaneDistance"?"点 B 位于平面上，法向随 B 所属体转动。A 位于法向一侧时为正。":"");
        const auto u=nativeSensorQuantityUnit(definition(),doc);
        binding->setText(QString("S%1%2  ·  %3").arg(id).arg(vec && component->currentData()=="All"?"_X / Y / Z / Mag":"").arg(u));
        showStatus({});
        for(auto* f:{base,common,geometry,expression,object}) f->refreshLayout();
    }
    void save() {
        auto changed=definition();
        if(activeMeasurementModel()!=model) {showStatus("当前模型已切换，请重新打开测量。");return;}
        auto next=measurementDocument();
        if(next.entity("sensors",id)!=doc.entity("sensors",id)) {showStatus("此测量已修改，请重新打开。");return;}
        if(doc.entity("sensors",id).isEmpty() || changed.value("name").toString().trimmed().isEmpty()){
            const auto base=kind->currentText()+"_"+QString::number(id);
            QSet<QString> names;
            for(const auto& item:next.collection("sensors")){
                const auto other=item.toObject();
                if(other["id"].toInt()!=id)names.insert(other["name"].toString().toCaseFolded());
            }
            QString title=base;
            for(int n=2;names.contains(title.toCaseFolded());++n)title=base+"_"+QString::number(n);
            changed["name"]=title;
        }
        if(type()=="JointReaction" && currentId(joint)<0) {showStatus("请选择目标运动副。");return;}
        if(type()=="DriveActuation" && currentId(drive)<0) {showStatus("请选择目标驱动。");return;}
        if(changed.value("coordSystem")=="BodyFixed" && currentId(ref)<0) {showStatus("请选择随体坐标系的参考体。");return;}
        if(!featureB->isHidden() && type()=="Distance") {
            for(bool left:{true,false}) {
                if(left && featureA->isHidden()) continue;
                const auto link=changed.value(left?"featureRefA":"surfaceRef").toObject();
                const bool edge=left?quantity()!="FaceFaceDistance":quantity().endsWith("EdgeDistance");
                if(link.isEmpty() && !changed.value(left?"featureTrianglesA":"surfaceTriangles").toArray().isEmpty()) continue;
                if(link.value(edge?"edgeId":"faceId").toInt(-1)<1) {
                    showStatus(QString("请重新拾取 %1 侧的几何%2。").arg(left?"A":"B",edge?"边":"面"));
                    return;
                }
            }
            double tol=0;QString err;
            if(!parsePhysicalValue(chord->text(),"mm",tol,err) || !(tol>0)) {showStatus("请输入正的离散弦高。");return;}
        }
        replaceMeasurementRow(next,"sensors",changed);
        auto issue=nativeTypedRecordIssue(changed,"sensors",next);
        if(issue.isEmpty()) issue=signalIssue(next,changed);
        if(!issue.isEmpty()) {showStatus(issue);return;}
        QPointer<MeasurementPanel> alive(this);
        commitTrialEdit(model,next,doc.entity("sensors",id).isEmpty()?"新建测量":"修改测量");
        if(alive) {
            doc=measurementDocument();
            row=doc.entity("sensors",id);
            showStatus("已保存测量。");
        }
    }
public:
    void selectType(MechMotionData::SensorType type) {
        using Type=MechMotionData::SensorType;
        QString key;
        switch(type) {
        case Type::BodyDisplacement:key="BodyDisplacement";break;
        case Type::BodyVelocity:key="BodyVelocity";break;
        case Type::BodyAcceleration:key="BodyAcceleration";break;
        case Type::JointReaction:key="JointReaction";break;
        case Type::DriveActuation:key="DriveActuation";break;
        case Type::Distance:key="Distance";break;
        case Type::Angle:key="Angle";break;
        case Type::Output:key="Output";break;
        case Type::Expression:key="Expression";break;
        }
        const int index=kind->findData(key);
        if(index>=0)kind->setCurrentIndex(index);
    }
    MeasurementPanel(const NativeMotionDocument& input,int sid) :
        doc(input),model(activeMeasurementModel()),row(input.entity("sensors",sid)),id(sid),sources(nativeSignalVariables(doc)) {
        setObjectName("mMotionSensorPanel");
        if(id<0) {
            id=nextExtendedEntityId(doc,"sensors");
            row={{"id",id},{"name",QString("测量-%1").arg(id)},{"sensorType","Distance"},{"variable","Distance"},{"enabled",true}};
        }
        completeNativeTypedRecord(row,"sensors",doc);
        root=new QVBoxLayout(this);root->setSpacing(MxFunctions::UiMetrics::rowGap());
        base=section("基本信息");
        kind=new QComboBox(base);kind->setObjectName("mxMeasurementType");
        const QList<QPair<QString,QString>> kinds{{"体位移","BodyDisplacement"},{"体速度","BodyVelocity"},{"体加速度","BodyAcceleration"},
            {"关节反力","JointReaction"},{"驱动输出","DriveActuation"},{"距离","Distance"},{"角度","Angle"},{"元件输出","Output"},{"自定义测量","Expression"}};
        for(const auto& k:kinds) kind->addItem(k.first,k.second);
        kind->setCurrentIndex(kind->findData(row.value("sensorType").toString()));
        base->addRow("测量类型:",kind);
        object=section("测量对象");
        source=new QComboBox(object);source->setObjectName("mxMeasurementSource");
        source->addItem("请选择已启用的元件",QString());
        for(const auto& s:sources) {
            const auto token=s.kind+":"+QString::number(s.id);
            if(source->findData(token)<0) source->addItem(s.group+" · "+s.name,token);
        }
        source->setCurrentIndex(std::max(0,source->findData(row.value("sourceType").toString()+":"+QString::number(row.value("sourceId").toInt(-1)))));
        object->addRow("目标元件:",source);
        body=selection(object,"目标体:","bodies",row.value("targetBodyId").toInt(-1));
        joint=selection(object,"目标关节:","joints",row.value("targetJointId").toInt(-1));
        drive=selection(object,"目标驱动:","drives",row.value("targetDriveId").toInt(-1));
        variable=new QComboBox(object);object->addRow("变量:",variable);
        common=section("通用参数");
        axes=new QComboBox(common);axes->addItem("全局坐标系","GlobalFixed");axes->addItem("随体坐标系","BodyFixed");
        axes->setCurrentIndex(row.value("coordSystem")=="BodyFixed"?1:0);
        common->addRow("坐标系:",axes);
        ref=selection(common,"参考体:","bodies",row.value("referenceBodyId").toInt(-1));
        component=new QComboBox(common);
        for(const auto& v:QStringList{"X","Y","Z","Magnitude","All"}) component->addItem(v=="All"?QString("全部"):v=="Magnitude"?QString("模值"):v,v);
        const auto mode=row.value("componentMode").toString("Magnitude");
        component->setCurrentIndex(std::max(0,component->findData(mode=="Mag"?QString("Magnitude"):mode)));
        common->addRow("分量模式:",component);
        expression=section("自定义测量");
        unit=new QComboBox(expression);unit->setEditable(true);unit->setObjectName("mxMeasurementUnit");
        unit->addItems({"mm","s","mm/s","mm/s²","°","°/s","N","N·mm","N·m","MPa","L/min","V","A","W","J","1"});
        unit->setCurrentText(row.value("outputUnit").toString("mm"));
        formula=new QLineEdit(row.value("expression").toString(),expression);
        formula->setMaxLength(2*1024*1024);formula->setObjectName("mxMeasurementExpression");
        auto* editor=new QPushButton("编辑函数…",expression);editor->setObjectName("mxMeasurementEditFormula");
        expression->addRow("输出单位:",unit);expression->addRow("测量公式:",formula);expression->addRow(editor);
        connect(editor,&QPushButton::clicked,this,[this]{
            auto text=formula->text();
            if(editModelFormula(this,text,unit->currentText(),false,false,true,false,&doc)) formula->setText(text);
        });
        geometry=section("测量点及参考轴");
        const auto pa=row.value("pointA").toObject(),pb=row.value("pointB").toObject(),mp=row.value("momentPoint").toObject();
        reference=point("参考点",body,row.value("referencePoint"));
        shift=new QCheckBox("指定取矩点");shift->setChecked(row.value("useMomentPoint").toBool());geometry->addRow(shift);
        momentBody=selection(geometry,"取矩点所属体:","bodies",mp.value("bodyId").toInt(-1));
        momentPoint=point("取矩点",momentBody,mp.value("localPos"));
        axisBody=selection(geometry,"轴参考体:","bodies",row.value("axisBodyId").toInt(-1));
        a=selection(geometry,"运动体 A:","bodies",type()=="Angle"?row.value("bodyAId").toInt(-1):pa.value("bodyId").toInt(-1));
        pointA=point("点 A 坐标",a,pa.value("localPos"));
        featureA=new QPushButton("拾取 A 侧边或面");geometry->addRow(featureA);
        b=selection(geometry,"运动体 B:","bodies",type()=="Angle"?row.value("bodyBId").toInt(-1):pb.value("bodyId").toInt(-1));
        pointB=point("点 B 坐标",b,pb.value("localPos"));
        featureB=new QPushButton("拾取 B 侧边或面");geometry->addRow(featureB);
        dir=direction("方向或法向",row.value("variable")=="SignedPlaneDistance"?"planeNormal":"axisDirection");
        dirB=direction("B 侧方向","axisDirectionB");
        chord=new QLineEdit(QString::number(row.value("surfaceDeflectionMm").toDouble(.02)));
        geometry->addRow("离散弦高 (mm):",chord);
        chord->setToolTip("按离散边界计算有限距离。请核对拾取对象与运动体。");
        binding=new QLabel;binding->setWordWrap(true);base->addRow("模型变量:",binding);
        status=new QLabel;status->setWordWrap(true);status->setStyleSheet("color:"+MxFunctions::UiPalette::errorHex());
        status->setTextFormat(Qt::PlainText);status->hide();
        root->addWidget(status);
        connect(featureA,&QPushButton::clicked,this,[this]{pickFeature(true);});
        connect(featureB,&QPushButton::clicked,this,[this]{pickFeature(false);});
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Save)->setText("保存");buttons->button(QDialogButtonBox::Save)->setObjectName("mxSaveMeasurement");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        root->addWidget(buttons);root->addStretch();
        populate(row.value("variable").toString());
        connect(buttons,&QDialogButtonBox::accepted,this,[this]{save();});
        connect(buttons,&QDialogButtonBox::rejected,this,[]{if(auto* h=MechCommon::panelHostRef())h->unEditInfoWindow();});
        for(auto* cmb:{kind,source,drive,joint}) connect(cmb,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,cmb]{populate(cmb==kind?QString():quantity());});
        for(auto* cmb:{variable,axes,component,unit}) connect(cmb,&QComboBox::currentTextChanged,this,[this]{updateFields();});
        connect(shift,&QCheckBox::toggled,this,[this]{updateFields();});
    }
};
}

void MotionPanelHub::openNewSensor(MechMotionData::SensorType type) {
    if(!activeMeasurementModel())return;
    openMeasurement();
    if(m_measurementPanel)static_cast<MeasurementPanel*>(m_measurementPanel.data())->selectType(type);
}
void MotionPanelHub::openMeasurement(int sensorId) {
    if(!activeMeasurementModel()) return;
    if(auto* host=MechCommon::panelHostRef()) host->unEditInfoWindow();
    const auto doc=measurementDocument();
    if(sensorId>=0 && doc.entity("sensors",sensorId).isEmpty()) return;
    auto* panel=new MeasurementPanel(doc,sensorId);
    mountPanel(panel);
    m_measurementPanel=panel;
}
namespace {
bool readEntityNumericField(const NativeMotionDocument& doc,const QString& col,int id,const QString& field,double& val) {
    const auto key=field.split('.');
    QJsonValue v=doc.entity(col,id);
    for(const auto& part:key) v=v.toObject().value(part);
    if(key.size()>2 || !v.isDouble()) return false;
    val=v.toDouble();
    return true;
}
bool writeEntityNumericField(NativeMotionDocument& doc,const QString& col,int id,const QString& field,double val) {
    if(!std::isfinite(val)) return false;
    auto entity=doc.entity(col,id);
    const auto key=field.split('.');
    if(key.size()==2) {
        auto obj=entity.value(key[0]).toObject();
        obj[key[1]]=val;
        entity[key[0]]=obj;
    } else entity[field]=val;
    replaceMeasurementRow(doc,col,entity);
    return true;
}
}
void MotionPanelHub::openGlobalParameters() {
    auto* model=activeMeasurementModel();
    if(!model) return;
    const auto doc=measurementDocument();
    MechMainWindow::mFramelessDialog dialog(motionDialogParent());
    dialog.setObjectName("mxGlobalParameters");
    dialog.setWindowTitle("全局参数");
    dialog.resize(740,465);
    auto* root=new QVBoxLayout;
    auto* commands=new QHBoxLayout;
    auto* add=new QPushButton("添加参数");
    auto* del=new QPushButton("移除");
    commands->addWidget(add);commands->addWidget(del);commands->addStretch();
    root->addLayout(commands);
    auto* grid=new QTableWidget(0,4);
    grid->setObjectName("mxGlobalParameterTable");
    grid->setHorizontalHeaderLabels({"符号","数值或公式","绑定字段","单位"});
    grid->horizontalHeaderItem(0)->setToolTip("模型函数使用 P_ 加符号引用参数。");
    grid->horizontalHeaderItem(1)->setToolTip("公式可引用前面各行的参数。");
    grid->horizontalHeaderItem(2)->setToolTip("可留空。绑定后参数值将写入相应的模型属性。");
    grid->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    grid->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    grid->setAlternatingRowColors(true);
    root->addWidget(grid);
    auto append=[=](const QJsonObject& o) {
        const int i=grid->rowCount();
        grid->insertRow(i);
        grid->setItem(i,0,new QTableWidgetItem(o.value("name").toString("p_"+QString::number(i+1))));
        grid->item(i,0)->setData(Qt::UserRole,o.value("name").toString());
        grid->setItem(i,1,new QTableWidgetItem(o.value("formula").toString(QString::number(o.value("value").toDouble(),'g',15))));
        grid->item(i,1)->setToolTip(QString::number(o.value("value").toDouble(),'g',15));
        grid->setItem(i,2,new QTableWidgetItem(o.value("binding").toString()));
        grid->setItem(i,3,new QTableWidgetItem(o.value("unit").toString()));
    };
    for(const auto& v:doc.root.value("globalParameters").toArray()) append(v.toObject());
    auto* status=new QLabel;status->setTextFormat(Qt::PlainText);status->hide();
    status->setWordWrap(true);
    root->addWidget(status);
    auto* footer=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    footer->button(QDialogButtonBox::Ok)->setText("确定");footer->button(QDialogButtonBox::Cancel)->setText("取消");
    root->addWidget(footer);
    dialog.setExternalLayout(root);
    connect(add,&QPushButton::clicked,&dialog,[=]{append({});grid->setCurrentCell(grid->rowCount()-1,0);});
    connect(del,&QPushButton::clicked,&dialog,[=]{if(grid->currentRow()>=0) grid->removeRow(grid->currentRow());});
    connect(footer,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(footer,&QDialogButtonBox::accepted,&dialog,[&] {
            if(model!=activeMeasurementModel()) {dialog.reject();return;}
            auto next=doc;
            QJsonArray paramArr;
            auto issue=[=](int r,const QString& reason) {
                if(r>=0) grid->setCurrentCell(r,1);
                status->setStyleSheet("color:"+MxFunctions::UiPalette::errorHex());
                status->show();
                status->setText((r>=0?QString("第 %1 行 · ").arg(r+1):QString())+reason);
            };
            for(int r=0;r<grid->rowCount();++r) {
                auto field=[&](int c){return grid->item(r,c)?grid->item(r,c)->text().trimmed():QString();};
                paramArr.append(QJsonObject{{"name",field(0)},{"formula",field(1)},{"binding",field(2)},{"unit",field(3)},
                    {"originalName",grid->item(r,0)?grid->item(r,0)->data(Qt::UserRole).toString():QString()}});
            }
            int badRow=-1;
            QString error;
            if(!MotionOcc::applyGlobalParameters(next,paramArr,error,badRow)) {issue(badRow,error);return;}
            const auto resolved=next.root.value("globalParameters").toArray();
            QSet<QString> bindings;
            for(int r=0;r<resolved.size();++r) {
                const auto row=resolved[r].toObject();
                const auto binding=row.value("binding").toString();
                if(binding.isEmpty()) continue;
                const auto tk=binding.split(':');
                bool ok=false;
                const int id=tk.value(1).toInt(&ok);
                const auto col=tk.value(0),field=tk.value(2);
                const auto obj=next.entity(col,id);
                double raw=0;
                if(!ok || id<0 || tk.size()!=3 || field=="id" || field.endsWith("Id") || bindings.contains(binding) ||
                   !readEntityNumericField(next,col,id,field,raw)) {
                    issue(r,"绑定字段不存在、不可修改或重复绑定。请检查 集合:编号:字段。");
                    return;
                }
                bindings.insert(binding);
                double val=row.value("value").toDouble();
                const auto unit=row.value("unit").toString();
                if(!unit.isEmpty()) {
                    QString target;
                    if(col=="bodies" && field=="mass") target="kg";
                    if(field.startsWith("origin.") || field.startsWith("localPosition.") || field.startsWith("position.") ||
                       field=="radius" || field=="stroke" || field.endsWith("Diameter")) target="mm";
                    if(col=="scenarios" && (field=="endTime" || field=="stepSize")) target="s";
                    if(col=="electricMotors" && field=="windingResistance") target="Ohm";
                    if(col=="vectorForces" && field=="magnitude") target=obj.value("loadType")=="Torque"?"N*mm":"N";
                    if(col=="springs") {
                        const bool torsion=obj.value("springType")=="Torsional";
                        if(field=="stiffness") target=torsion?"N*mm/deg":"N/mm";
                        if(field=="damping") target=torsion?"N*mm*s/deg":"N*s/mm";
                        if(field=="preload") target=torsion?"N*mm":"N";
                        if(field=="freeValue" || field=="installValue") target=torsion?"deg":"mm";
                    }
                    if(col=="drives" && (field=="constantValue" || field=="effortLimit")) {
                        const bool rotate=obj.value("motionType")=="Rotation";
                        const auto mode=obj.value("controlMode").toString();
                        if(mode=="Force" || mode=="Torque" || field=="effortLimit") target=rotate?"N*mm":"N";
                        else {target=rotate?"deg":"mm";if(mode=="Velocity") target+="/s";}
                    }
                    if(target.isEmpty() || !MotionOcc::convertPhysicalValue(val,unit,target,val)) {
                        issue(r,target.isEmpty()?"此字段暂不支持带单位绑定。":"绑定字段需要 "+target+"，请核对单位。");
                        return;
                    }
                }
                if(!writeEntityNumericField(next,col,id,field,val)) {issue(r,"无法更新绑定字段。"); return;}
            }
            if(next.root!=doc.root) commitTrialEdit(model,next,"修改全局参数");
            dialog.accept();
    });
    dialog.exec();
}
} // namespace MxMotionExt
