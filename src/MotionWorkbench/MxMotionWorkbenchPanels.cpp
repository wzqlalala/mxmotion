#include "NativeMeasurementSignals.h"
#include "MxMotionFlexReview.h"
#include "MxMotionCableView.h"
#include "MotionFrameLocator.h"
#include "MotionCableBendPanel.h"
#include <DockAreaWidget.h>
#include <DockWidget.h>
#include "MotionTraceLegend.h"
#include "NativeJointFriction.h"
#include <QStandardItemModel>
#include "MxMotionCadPicking.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "MotionCore/MxMeasurementSurface.h"

#include "MotionJsonTemplateExporter.h"
#include "MotionMediaExporter.h"
#include "MotionReportBuilderDialog.h"
#include "NativeMotionTypedPanels.h"
#include "mFramelessDialog.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QQuaternion>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace MxMotionUi
{
    using namespace Detail;

    // =========================================================================
    // 1. 统一参数面板路由器：按多体集合类型分发至 1:1 专业领域面板
    // =========================================================================
    void MxMotionWorkbench::openEntityEditorPanel(const QString& collection, int id)
    {
        if (collection == QLatin1String("bodies"))            { openBodyEditorPanel(id); return; }
        if (collection == QLatin1String("markers"))           { openMarkerEditorPanel(id); return; }
        if (collection == QLatin1String("joints"))            { openJointEditorPanel(id); return; }
        if (collection == QLatin1String("couplings"))         { openCouplingEditorPanel(id); return; }
        if (collection == QLatin1String("drives"))            { openDriveEditorPanel(id); return; }
        if (collection == QLatin1String("bodyDrives"))        { openBodyDriveEditorPanel(id); return; }
        if (collection == QLatin1String("springs"))           { openSpringEditorPanel(id); return; }
        if (collection == QLatin1String("softStops") ||
            collection == QLatin1String("tensionCables"))     { openStopOrCableEditorPanel(collection, id); return; }
        if (collection == QLatin1String("flexibleCables"))    { openFlexibleCableEditorPanel(id); return; }
        if (collection == QLatin1String("pulleyCables"))      { openPulleyCableEditorPanel(id); return; }
        if (collection == QLatin1String("vectorForces") ||
            collection == QLatin1String("scalarForces") ||
            collection == QLatin1String("scalarTorques") ||
            collection == QLatin1String("threePointForces") ||
            collection == QLatin1String("threePointTorques")) { openVectorForceOrBushingPanel(id, collection); return; }
        if (collection == QLatin1String("contacts"))          { openContactEditorPanel(id); return; }
        if (collection == QLatin1String("autoFlexBodies"))    { openAutoFlexEditorPanel(id); return; }
        if (collection == QLatin1String("importedMnfBodies")) { openImportedMnfPanel(id); return; }
        if (collection == QLatin1String("sensors"))           { openSensorEditorPanel(id); return; }
        if (collection == QLatin1String("controllers"))       { openControllerEditorPanel(id); return; }
        if (collection == QLatin1String("controlInputs"))     { openControlInputEditorPanel(id); return; }
        if (collection == QLatin1String("electroImports"))    { openElectroImportPanel(id); return; }
        if (collection == QLatin1String("electroExports"))    { openCoSimExportPanel(id); return; }
        if (collection == QLatin1String("scenarios"))         { openScenarioEditorPanel(id); return; }

        openMultiphysicsEntityPanel(collection, id);
    }

    // =========================================================================
    // 2. 传感器、PID 闭环控制器与外部控制输入面板（1:1 原版结构与三维联动高亮）
    // =========================================================================
    void MxMotionWorkbench::openSensorEditorPanel(int sensorId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("sensors"), sensorId);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("sensors");
        m_activeEditEntityId = sensorId;
        enterPreProcessingViewportMode();
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("sensors"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("测量与传感器"), false);
        panel->setObjectName(QStringLiteral("mMotionSensorPanel"));
        panel->setCommitBarVisible(false);

        auto bodyComOf = [this](int bid) -> QVector3D {
            return (bid >= 0) ? bodyLocalToWorldPoint(bid, QVector3D(0, 0, 0)) : QVector3D(0, 0, 0);
        };
        auto worldToBodyLocal = [bodyComOf](int bid, const QVector3D& worldPt) -> QVector3D {
            return (bid >= 0) ? (worldPt - bodyComOf(bid)) : worldPt;
        };

        // ==================== 1. 基础信息 ====================
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息"), panel->bodyWidget());
        auto* bindingLabel = new QLabel(foldBasic);
        bindingLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        foldBasic->addRow(QStringLiteral("函数变量:"),bindingLabel);
        auto* cmbType = new QComboBox(foldBasic);
        cmbType->setObjectName("mxMeasurementType");
        cmbType->addItem(QStringLiteral("体位移"),   QStringLiteral("BodyDisplacement"));
        cmbType->addItem(QStringLiteral("体速度"),   QStringLiteral("BodyVelocity"));
        cmbType->addItem(QStringLiteral("体加速度"), QStringLiteral("BodyAcceleration"));
        cmbType->addItem(QStringLiteral("运动副"), QStringLiteral("JointReaction"));
        cmbType->addItem(QStringLiteral("驱动输出"), QStringLiteral("DriveActuation"));
        cmbType->addItem(QStringLiteral("点、距离与间隙"), QStringLiteral("Distance"));
        cmbType->addItem(QStringLiteral("角度"),     QStringLiteral("Angle"));
        cmbType->addItem("元件输出","Output");
        cmbType->addItem("自定义函数","Expression");
        const QString initSt = row.value(QStringLiteral("sensorType")).toString(QStringLiteral("BodyDisplacement"));
        if (const int stIdx = cmbType->findData(initSt); stIdx >= 0)
            cmbType->setCurrentIndex(stIdx);
        foldBasic->addRow(new PanelLabel(QStringLiteral("测量类型:")), cmbType);
        panel->addSection(foldBasic);

        // ==================== 2. 通用参数 ====================
        auto* foldCommon = new MechMainWindow::FoldSection(QStringLiteral("通用参数"), panel->bodyWidget());
        auto* cmbCoord = new QComboBox(foldCommon);
        cmbCoord->addItem(QStringLiteral("全局坐标系"), QStringLiteral("GlobalFixed"));
        cmbCoord->addItem(QStringLiteral("局部坐标系"), QStringLiteral("BodyFixed"));
        const QString rawCoord = row.value(QStringLiteral("coordSystem")).toString(QStringLiteral("GlobalFixed"));
        cmbCoord->setCurrentIndex((rawCoord == QLatin1String("BodyFixed") || rawCoord == QLatin1String("BodyLocal")) ? 1 : 0);
        foldCommon->addRow(new PanelLabel(QStringLiteral("坐标系:")), cmbCoord);

        auto* axesBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ReferenceAux, QStringLiteral("大地"),
            row.value("referenceBodyId").toInt(-1),false,foldCommon);
        foldCommon->addRow(axesBody->withRowLabel(QStringLiteral("坐标参考体:")));
        auto* cmbComp = new QComboBox(foldCommon);
        cmbComp->addItem(QStringLiteral("X分量"), QStringLiteral("X"));
        cmbComp->addItem(QStringLiteral("Y分量"), QStringLiteral("Y"));
        cmbComp->addItem(QStringLiteral("Z分量"), QStringLiteral("Z"));
        cmbComp->addItem(QStringLiteral("模值"),  QStringLiteral("Magnitude"));
        cmbComp->addItem(QStringLiteral("全部"),  QStringLiteral("All"));
        const int cpIdx = cmbComp->findData(row.value(QStringLiteral("componentMode")).toString(QStringLiteral("Magnitude")));
        cmbComp->setCurrentIndex(cpIdx >= 0 ? cpIdx : 3);
        foldCommon->addRow(new PanelLabel(QStringLiteral("分量模式:")), cmbComp);
        panel->addSection(foldCommon);

        // ==================== 3. 类型特定折叠参数区（隐藏非当前类型区） ====================
        const int initTargetBody = row.value(QStringLiteral("targetBodyId")).toInt(-1);
        const QVector3D initRefLocal = readVec3Json(row.value(QStringLiteral("referencePoint")));

        int initDistBodyA = initTargetBody;
        int initDistBodyB = row.value(QStringLiteral("referenceBodyId")).toInt(-1);
        QVector3D initDistLocalA(0, 0, 0);
        QVector3D initDistLocalB(50, 0, 0);
        if (row.value(QStringLiteral("pointA")).isObject())
        {
            const QJsonObject pa = row.value(QStringLiteral("pointA")).toObject();
            initDistBodyA  = pa.value(QStringLiteral("bodyId")).toInt(initDistBodyA);
            initDistLocalA = pa.contains(QStringLiteral("localPos"))
                ? readVec3Json(pa.value(QStringLiteral("localPos")))
                : readVec3Json(pa);
        }
        if (row.value(QStringLiteral("pointB")).isObject())
        {
            const QJsonObject pb = row.value(QStringLiteral("pointB")).toObject();
            initDistBodyB  = pb.value(QStringLiteral("bodyId")).toInt(initDistBodyB);
            initDistLocalB = pb.contains(QStringLiteral("localPos"))
                ? readVec3Json(pb.value(QStringLiteral("localPos")), initDistLocalB)
                : readVec3Json(pb, initDistLocalB);
        }

        // --- 体状态传感器 -> 目标体 ---
        auto* foldBodyTarget = new MechMainWindow::FoldSection(QStringLiteral("目标体"), panel->bodyWidget());
        auto* cmbTargetBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"), initTargetBody, false, foldBodyTarget);
        auto* refPointPicker = new MxUi::MxPointPickerWidget(QStringLiteral("参考点"), QStringLiteral("模型拾取"), foldBodyTarget);
        refPointPicker->setCoordinate(bodyLocalToWorldPoint(comboInt(cmbTargetBody, -1), initRefLocal));
        auto* cmbBodyVar = new QComboBox(foldBodyTarget);

        auto populateBodyVarForType = [cmbBodyVar](const QString& st, const QString& currentVar) {
            const QSignalBlocker b(cmbBodyVar);
            cmbBodyVar->clear();
            if (st == QLatin1String("BodyVelocity"))
            {
                cmbBodyVar->addItem(QStringLiteral("线速度"), QStringLiteral("Velocity"));
                cmbBodyVar->addItem(QStringLiteral("角速度"), QStringLiteral("AngularVelocity"));
            }
            else if (st == QLatin1String("BodyAcceleration"))
            {
                cmbBodyVar->addItem(QStringLiteral("线加速度"), QStringLiteral("Acceleration"));
                cmbBodyVar->addItem(QStringLiteral("角加速度"), QStringLiteral("AngularAcceleration"));
            }
            else
            {
                cmbBodyVar->addItem(QStringLiteral("位置"),   QStringLiteral("Position"));
                cmbBodyVar->addItem(QStringLiteral("姿态角"), QStringLiteral("Rotation"));
            }
            QString mappedVar = currentVar;
            if (mappedVar == QLatin1String("Orientation"))
                mappedVar = QStringLiteral("Rotation");
            const int vIdx = cmbBodyVar->findData(mappedVar);
            cmbBodyVar->setCurrentIndex(vIdx >= 0 ? vIdx : 0);
        };
        populateBodyVarForType(initSt, row.value(QStringLiteral("variable")).toString());

        foldBodyTarget->addRow(cmbTargetBody->withRowLabel(QStringLiteral("目标体:")));
        foldBodyTarget->addRow(refPointPicker);
        foldBodyTarget->addRow(new PanelLabel(QStringLiteral("变量:")), cmbBodyVar);
        panel->addSection(foldBodyTarget);

        // --- 关节反力传感器 -> 目标关节 ---
        auto* foldJointTarget = new MechMainWindow::FoldSection(QStringLiteral("目标关节"), panel->bodyWidget());
        auto* cmbTargetJoint = new QComboBox(foldJointTarget);
        cmbTargetJoint->addItem(QStringLiteral("未选择"), -1);
        for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject jo = jv.toObject();
            const int jid = jo.value(QStringLiteral("id")).toInt(-1);
            cmbTargetJoint->addItem(jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid + 1)), jid);
        }
        if (const int jIdx = cmbTargetJoint->findData(row.value(QStringLiteral("targetJointId")).toInt(-1)); jIdx >= 0)
            cmbTargetJoint->setCurrentIndex(jIdx);

        auto* cmbJointVar = new QComboBox(foldJointTarget);
        cmbJointVar->addItem(QStringLiteral("全局系基本体反力"),   QStringLiteral("ReactionForce"));
        cmbJointVar->addItem(QStringLiteral("全局系基本体反力矩"), QStringLiteral("ReactionTorque"));
        cmbJointVar->addItem(QStringLiteral("副参考系动作体反力"), QStringLiteral("JointReactionForce"));
        cmbJointVar->addItem(QStringLiteral("副参考系动作体反力矩"), QStringLiteral("JointReactionTorque"));
        cmbJointVar->addItem("单自由度坐标","JointCoordinate");
        cmbJointVar->addItem("单自由度速度","JointRate");
        cmbJointVar->setObjectName("mxJointMeasurementVariable");
        cmbJointVar->addItem("动作体轴向摩擦力 · J+Z","FrictionForceZ");
        cmbJointVar->addItem("动作体摩擦力矩 · J+Z","FrictionTorqueZ");
        cmbJointVar->addItem("径向载荷 · J XY","RadialLoad");
        cmbJointVar->addItem("球铰摆角","SwingAngle");
        auto* jointHint=new QLabel(foldJointTarget);
        jointHint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        jointHint->setWordWrap(true);
        if (const int jvIdx = cmbJointVar->findData(row.value(QStringLiteral("variable")).toString()); jvIdx >= 0)
            cmbJointVar->setCurrentIndex(jvIdx);

        foldJointTarget->addRow(new PanelLabel(QStringLiteral("目标关节:")), cmbTargetJoint);
        foldJointTarget->addRow(new PanelLabel(QStringLiteral("变量:")), cmbJointVar);
        auto* shiftMoment = new QCheckBox("指定取矩点",foldJointTarget);
        shiftMoment->setChecked(row.value("useMomentPoint").toBool());
        const auto mp=row.value("momentPoint").toObject();
        auto* momentBody = new MxMotionBodyPickerWidget(this,BodyPickerRole::ReferenceAux,"大地",
            mp.value("bodyId").toInt(-1),false,foldJointTarget);
        auto* momentPick = new MxUi::MxPointPickerWidget("取矩点","模型拾取",foldJointTarget);
        momentPick->setCoordinate(bodyLocalToWorldPoint(comboInt(momentBody,-1),readVec3Json(mp.value("localPos"))));
        foldJointTarget->addRow(jointHint);
        foldJointTarget->addRow(shiftMoment);
        foldJointTarget->addRow(momentBody->withRowLabel(QStringLiteral("取矩点所属体:")));
        foldJointTarget->addRow(momentPick);
        panel->addSection(foldJointTarget);

        // --- 驱动输出传感器 -> 目标驱动 ---
        auto* foldDriveTarget = new MechMainWindow::FoldSection(QStringLiteral("目标驱动"), panel->bodyWidget());
        auto* cmbTargetDrive = new QComboBox(foldDriveTarget);
        cmbTargetDrive->addItem(QStringLiteral("未选择"), -1);
        for (const auto& dv : m_motionDoc.collection(QStringLiteral("drives")))
        {
            const QJsonObject dro = dv.toObject();
            const int did = dro.value(QStringLiteral("id")).toInt(-1);
            cmbTargetDrive->addItem(iconRes("Motion/drive.png"),
                                    dro.value(QStringLiteral("name")).toString(QStringLiteral("关节驱动_%1").arg(did + 1)), did);
        }
        if (const int dIdx = cmbTargetDrive->findData(row.value(QStringLiteral("targetDriveId")).toInt(-1)); dIdx >= 0)
            cmbTargetDrive->setCurrentIndex(dIdx);

        auto* cmbDriveVar = new QComboBox(foldDriveTarget);
        cmbDriveVar->addItem(QStringLiteral("驱动力"),     QStringLiteral("ActuationForce"));
        cmbDriveVar->addItem(QStringLiteral("驱动力矩"),   QStringLiteral("ActuationTorque"));
        cmbDriveVar->addItem(QStringLiteral("驱动位移"),   QStringLiteral("DrivePosition"));
        cmbDriveVar->addItem(QStringLiteral("驱动速度"),   QStringLiteral("DriveVelocity"));
        cmbDriveVar->addItem(QStringLiteral("驱动加速度"), QStringLiteral("DriveAcceleration"));
        cmbDriveVar->addItem(QStringLiteral("约束反力"),   QStringLiteral("ReactionForce"));
        cmbDriveVar->addItem(QStringLiteral("约束反力矩"), QStringLiteral("ReactionTorque"));
        {
            QString rawDVar = row.value(QStringLiteral("variable")).toString();
            if (rawDVar == QLatin1String("ImposedValue") || rawDVar == QLatin1String("Coordinate"))
                rawDVar = QStringLiteral("DrivePosition");
            else if (rawDVar == QLatin1String("ImposedSpeed") || rawDVar == QLatin1String("Rate"))
                rawDVar = QStringLiteral("DriveVelocity");
            else if (rawDVar == QLatin1String("ImposedAcc") || rawDVar == QLatin1String("CoordinateAcceleration"))
                rawDVar = QStringLiteral("DriveAcceleration");
            if (const int dvIdx = cmbDriveVar->findData(rawDVar); dvIdx >= 0)
                cmbDriveVar->setCurrentIndex(dvIdx);
        }
        foldDriveTarget->addRow(new PanelLabel(QStringLiteral("目标驱动:")), cmbTargetDrive);
        foldDriveTarget->addRow(new PanelLabel(QStringLiteral("变量:")), cmbDriveVar);
        panel->addSection(foldDriveTarget);

        auto* foldOutput=new MechMainWindow::FoldSection("输出测量",panel->bodyWidget());
        auto* outputSource=new QComboBox(foldOutput);
        auto* outputVariable=new QComboBox(foldOutput);
        outputSource->setObjectName("mxMeasurementSource");
        outputVariable->setObjectName("mxMeasurementVariable");
        outputSource->addItem("请选择已启用的元件",QString());
        const auto outputList=MotionOcc::nativeSignalVariables(m_motionDoc);
        for(const auto& f:outputList) {
            const auto key=f.kind+":"+QString::number(f.id);
            if(outputSource->findData(key)<0) outputSource->addItem(f.group+" · "+f.name+"  #"+QString::number(f.id),key);
        }
        auto populateOutput=[=](const QString& current) {
            QSignalBlocker block(outputVariable);
            outputVariable->clear();
            const auto key=outputSource->currentData().toString();
            for(const auto& f:outputList) if(key==f.kind+":"+QString::number(f.id)) {
                outputVariable->addItem(f.title+(f.unit.isEmpty()?QString():" ("+f.unit+")"),f.variable);
                outputVariable->setItemData(outputVariable->count()-1,f.vectorValue,Qt::UserRole+1);
                outputVariable->setItemData(outputVariable->count()-1,f.token,Qt::ToolTipRole);
            }
            const auto i=outputVariable->findData(current);
            if(i>=0) outputVariable->setCurrentIndex(i);
            outputVariable->setEnabled(outputVariable->count()>0);
        };
        outputSource->setCurrentIndex(std::max(0,outputSource->findData(row.value("sourceType").toString()+":"+QString::number(row.value("sourceId").toInt(-1)))));
        populateOutput(row.value("variable").toString());
        foldOutput->addRow("目标元件:",outputSource);
        foldOutput->addRow("输出变量:",outputVariable);
        outputVariable->setToolTip("可用于数值监测和动作条件。反馈到力函数时，请插入上一步值并指定初值。");
        panel->addSection(foldOutput);
        auto* foldFormula=new MechMainWindow::FoldSection("自定义测量",panel->bodyWidget());
        auto* resultUnit=new QComboBox(foldFormula);
        resultUnit->setObjectName("mxMeasurementUnit");
        resultUnit->setEditable(true);
        resultUnit->addItems({"mm","s","mm/s","mm/s²","°","°/s","N","N·mm","N·m","MPa","L/min","V","A","W","J","1"});
        resultUnit->setCurrentText(row.value("outputUnit").toString("mm"));
        auto* formulaText=new QLineEdit(row.value("expression").toString(),foldFormula);
        formulaText->setMaxLength(2*1024*1024);
        formulaText->setObjectName("mxMeasurementExpression");
        formulaText->setPlaceholderText("选择变量或输入带单位的表达式");
        auto* formulaButton=new QPushButton("编辑函数…",foldFormula);
        formulaButton->setObjectName("mxMeasurementEditFormula");
        foldFormula->addRow("输出单位:",resultUnit);
        foldFormula->addRow("测量公式:",formulaText);
        foldFormula->addRow(formulaButton);
        panel->addSection(foldFormula);

        // --- 距离传感器 -> 测量点 ---
        auto* foldDistPoints = new MechMainWindow::FoldSection(QStringLiteral("测量点"), panel->bodyWidget());
        auto* cmbPointABody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("大地"), initDistBodyA, false, foldDistPoints);
        auto* cmbPointBBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), initDistBodyB, false, foldDistPoints);
        // 同一个运动体上的两个测点也是合法的，不能沿用副的异体互斥限制。

        auto* pointAPicker = new MxUi::MxPointPickerWidget(QStringLiteral("点A坐标"), QStringLiteral("模型拾取"), foldDistPoints);
        auto* pointBPicker = new MxUi::MxPointPickerWidget(QStringLiteral("点B坐标"), QStringLiteral("模型拾取"), foldDistPoints);
        pointAPicker->setCoordinate(bodyLocalToWorldPoint(comboInt(cmbPointABody, -1), initDistLocalA));
        pointBPicker->setCoordinate(bodyLocalToWorldPoint(comboInt(cmbPointBBody, -1), initDistLocalB));

        auto* cmbDistVar = new QComboBox(foldDistPoints);
        cmbDistVar->setObjectName("mxDistanceQuantity");
        cmbDistVar->addItem("两点距离","Distance");
        cmbDistVar->addItem("相对位置 B − A","DeltaPosition");
        cmbDistVar->addItem("相对速度 B − A","DeltaVelocity");
        cmbDistVar->addItem("相对加速度 B − A","DeltaAcceleration");
        cmbDistVar->addItem("点到有限边最近距","PointEdgeDistance");
        cmbDistVar->addItem("点到有限面最近距","SurfaceDistance");
        cmbDistVar->addItem("边到边最近距","EdgeEdgeDistance");
        cmbDistVar->addItem("边到面最近距","EdgeFaceDistance");
        cmbDistVar->addItem("面到面最近距","FaceFaceDistance");
        cmbDistVar->addItem("点到平面有向距离","SignedPlaneDistance");
        cmbDistVar->addItem(QStringLiteral("距离变化率"),   QStringLiteral("RelVelocity"));
        cmbDistVar->addItem(QStringLiteral("距离二阶导数"), QStringLiteral("RelAcceleration"));
        {
            QString rawDistVar = row.value(QStringLiteral("variable")).toString(QStringLiteral("Distance"));
            if (rawDistVar == QLatin1String("RelativeVelocity"))     rawDistVar = QStringLiteral("RelVelocity");
            if (rawDistVar == QLatin1String("RelativeAcceleration")) rawDistVar = QStringLiteral("RelAcceleration");
            if (const int distIdx = cmbDistVar->findData(rawDistVar); distIdx >= 0)
                cmbDistVar->setCurrentIndex(distIdx);
        }

        // 边和面使用与运动副相同的单选控件。换变量时分别保留各侧点、边、面的草稿。
        struct Feature {
            MxUi::MxTopoPickRowWidget* picker=nullptr;
            bool edge=false;
            int body=-1;
            QJsonObject ref;
            QJsonArray triangles;
        };
        using FeaturePtr=std::shared_ptr<Feature>;
        auto featureRow=[&](bool sideA,bool edge) {
            const auto side=sideA?QStringLiteral("A"):QStringLiteral("B");
            const auto title=edge?QStringLiteral("边"):QStringLiteral("面");
            const auto filter=edge?MxRender::PickFilterMode::EdgeOnly:MxRender::PickFilterMode::FaceOnly;
            auto* picker=new MxUi::MxTopoPickRowWidget(filter,false,false,false,foldDistPoints);
            picker->setObjectName((edge?"mxMeasureEdge":"mxMeasureFace")+side);
            picker->bindSceneSelection(m_host.selectionState);
            picker->setPromptText("请选择"+title);
            if(auto* button=picker->findChild<QPushButton*>())button->setToolTip("在视口选择一个"+title);
            foldDistPoints->addRow(side+" 侧"+title, picker);
            auto feature=std::make_shared<Feature>();
            feature->picker=picker;
            feature->edge=edge;
            return feature;
        };
        foldDistPoints->addRow(new PanelLabel(QStringLiteral("变量:")), cmbDistVar);
        foldDistPoints->addRow(cmbPointABody->withRowLabel(QStringLiteral("点 A 所属体")));
        foldDistPoints->addRow(pointAPicker);
        const auto edgeA=featureRow(true,true),faceA=featureRow(true,false);
        foldDistPoints->addRow(cmbPointBBody->withRowLabel(QStringLiteral("点 B 所属体")));
        foldDistPoints->addRow(pointBPicker);
        const auto edgeB=featureRow(false,true),faceB=featureRow(false,false);
        auto featureFor=[=](const QString& variable,bool sideA)->FeaturePtr {
            if(sideA) {
                if(variable=="FaceFaceDistance")return faceA;
                if(variable=="EdgeFaceDistance" || variable=="EdgeEdgeDistance")return edgeA;
            } else {
                if(variable=="SurfaceDistance" || variable=="FaceFaceDistance" || variable=="EdgeFaceDistance")return faceB;
                if(variable=="PointEdgeDistance" || variable=="EdgeEdgeDistance")return edgeB;
            }
            return {};
        };
        for(bool sideA:{true,false}) {
            const auto f=featureFor(cmbDistVar->currentData().toString(),sideA);
            if(!f)continue;
            f->body=sideA?initDistBodyA:initDistBodyB;
            f->ref=row.value(sideA?"featureRefA":"surfaceRef").toObject();
            if(f->ref.isEmpty()) {
                // 兼容只带离散几何、不带原始拓扑引用的测量。
                f->triangles=row.value(sideA?"featureTrianglesA":"surfaceTriangles").toArray();
                continue;
            }
            if(!m_host.assemblyDoc)continue;
            MxGeo::SmartPickHit hit;
            hit.instanceNodeId=f->ref.value("nodeId").toInt();
            hit.subShapeIndex=f->ref.value(f->edge?"edgeId":"faceId").toInt();
            hit.topoKind=f->edge?MxGeo::TopoKind::Edge:MxGeo::TopoKind::Face;
            if(const auto* node=m_host.assemblyDoc->node(hit.instanceNodeId)) {
                hit.protoId=node->protoId;
                if(MxMotionCore::measurementFeatureReference(*m_host.assemblyDoc,hit,f->edge)==f->ref)
                    f->picker->setHits({hit},m_host.assemblyDoc,false);
            }
        }
        auto* normal=new MxUi::MxDirectionPickerWidget("平面法向",false,QString(),QString(),foldDistPoints);
        normal->setDirection(readVec3Json(row.value("planeNormal"),QVector3D(0,0,1)));
        auto* faceHint=new QLabel(foldDistPoints);
        faceHint->setWordWrap(true);
        auto* chord=makeCalcEdit(row.value("surfaceDeflectionMm").toDouble(.02),"mm",true,foldDistPoints);
        chord->setMinimum(1.e-6);
        foldDistPoints->addRow(normal);
        foldDistPoints->addRow(faceHint);
        foldDistPoints->addRow(QStringLiteral("离散弦高:"),chord);
        panel->addSection(foldDistPoints);

        // --- 角度传感器 -> 参考轴 + 测量体 ---
        auto* foldAngleRef = new MechMainWindow::FoldSection(QStringLiteral("参考轴"), panel->bodyWidget());
        auto* angleMode=new QComboBox(foldAngleRef);
        angleMode->setObjectName("mxMeasurementAngleMode");
        angleMode->addItem("绕轴转角","Angle");
        angleMode->addItem("两轴摆角","SwingAngle");
        angleMode->setCurrentIndex(row.value("variable")=="SwingAngle"?1:0);
        foldAngleRef->addRow(new PanelLabel("测量方式:"),angleMode);
        auto* cmbAxisBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ReferenceAux, QStringLiteral("大地"),
            row.value(QStringLiteral("axisBodyId")).toInt(-1), false, foldAngleRef);
        auto* dirAngle = new MxUi::MxDirectionPickerWidget(QStringLiteral("轴方向"), false, QString(), QString(), foldAngleRef);
        dirAngle->setDirection(readVec3Json(row.value(QStringLiteral("axisDirection")), QVector3D(0, 0, 1)));
        foldAngleRef->addRow(cmbAxisBody->withRowLabel(QStringLiteral("轴参考体:")));
        foldAngleRef->addRow(dirAngle);
        auto* dirB=new MxUi::MxDirectionPickerWidget("体 B 轴向",false,QString(),QString(),foldAngleRef);
        dirB->setDirection(readVec3Json(row.value("axisDirectionB"),dirAngle->direction()));
        foldAngleRef->addRow(dirB);
        dirB->setToolTip("第一轴随体 A，第二轴随体 B。两轴同向时为 0°，相反时为 180°。");
        panel->addSection(foldAngleRef);

        auto* foldAngleBodies = new MechMainWindow::FoldSection(QStringLiteral("测量体"), panel->bodyWidget());
        auto* cmbAngleBodyA = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("大地"),
            row.value(QStringLiteral("bodyAId")).toInt(initTargetBody), false, foldAngleBodies);
        auto* cmbAngleBodyB = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("bodyBId")).toInt(-1), false, foldAngleBodies);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbAngleBodyA, cmbAngleBodyB);
        foldAngleBodies->addRow(cmbAngleBodyA->withRowLabel(QStringLiteral("体A:")));
        foldAngleBodies->addRow(cmbAngleBodyB->withRowLabel(QStringLiteral("体B:")));
        panel->addSection(foldAngleBodies);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto refreshSensor3DHighlights = [=] {
            const QString st = cmbType->currentData().toString();
            const bool isBody  = st.startsWith(QLatin1String("Body"));
            const bool isJoint = (st == QLatin1String("JointReaction"));
            const bool isDrive = (st == QLatin1String("DriveActuation"));
            const bool isDist  = (st == QLatin1String("Distance"));
            const bool isAngle = (st == QLatin1String("Angle"));

            int hlA = -1, hlB = -1;
            std::vector<MxRender::TransientPointMarker3D> pts;
            std::vector<MxRender::TransientDirectionMarker3D> dirs;

            if (isBody)
            {
                hlA = comboInt(cmbTargetBody, -1);
                pts.push_back({refPointPicker->coordinate(), QColor(255, 128, 0), 4.6f});
            }
            else if (isJoint)
            {
                const QJsonObject jo = m_motionDoc.entity(QStringLiteral("joints"), comboInt(cmbTargetJoint, -1));
                if (!jo.isEmpty())
                {
                    hlA = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    hlB = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                    pts.push_back({readVec3Json(jo.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.6f});
                }
            }
            else if (isDrive)
            {
                const QJsonObject dro = m_motionDoc.entity(QStringLiteral("drives"), comboInt(cmbTargetDrive, -1));
                const QJsonObject jo  = m_motionDoc.entity(QStringLiteral("joints"), dro.value(QStringLiteral("targetJointId")).toInt(-1));
                if (!jo.isEmpty())
                {
                    hlA = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    hlB = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                    pts.push_back({readVec3Json(jo.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.6f});
                }
            }
            else if (isDist)
            {
                const auto var=cmbDistVar->currentData().toString();
                const auto a=featureFor(var,true),b=featureFor(var,false);
                hlA = a?a->body:comboInt(cmbPointABody, -1);
                hlB = b?b->body:comboInt(cmbPointBBody, -1);
                if(!a)pts.push_back({pointAPicker->coordinate(), QColor(255, 128, 0), 4.6f});
                if(!b)pts.push_back({pointBPicker->coordinate(), QColor(255, 0, 255), 4.6f});
            }
            else if (isAngle)
            {
                hlA = comboInt(cmbAngleBodyA, -1);
                hlB = comboInt(cmbAngleBodyB, -1);
                const bool swing=angleMode->currentData()=="SwingAngle";
                const QVector3D axOrigin = bodyComOf(swing?hlA:comboInt(cmbAxisBody, -1));
                if(swing) {
                    const auto origin=bodyComOf(hlB);
                    dirs.push_back({origin,origin+dirB->direction().normalized()*36.f,QColor(0,102,204),true});
                }
                QVector3D axDir = dirAngle->direction();
                if (axDir.lengthSquared() < 1.0e-8f) axDir = QVector3D(0, 0, 1);
                dirs.push_back({axOrigin, axOrigin + axDir.normalized() * 36.0f, QColor(0, 128, 0), true});
            }

            highlightDualBodiesInViewport(hlA, hlB);
            setPanelTransientMarkers(pts, dirs);
        };

        auto syncSensorTypeSections = [=](bool typeSwitched) {
            const QString st = cmbType->currentData().toString();
            const bool isBody  = st.startsWith(QLatin1String("Body"));
            const bool isJoint = (st == QLatin1String("JointReaction"));
            const bool isDrive = (st == QLatin1String("DriveActuation"));
            const bool isDist  = (st == QLatin1String("Distance"));
            const bool isAngle = (st == QLatin1String("Angle"));

            if (isBody && typeSwitched)
                populateBodyVarForType(st, QString());

            const auto dVar=cmbDistVar->currentData().toString();
            const auto jVar=cmbJointVar->currentData().toString();
            if (isJoint) {
                const auto joint=m_motionDoc.entity("joints",comboInt(cmbTargetJoint,-1));
                auto type=joint.value("jointType").toString();
                auto* items=qobject_cast<QStandardItemModel*>(cmbJointVar->model());
                for (int i=4;items && i<cmbJointVar->count();++i) {
                    auto key=cmbJointVar->itemData(i).toString();
                    QString why;
                    if (key=="JointRate" || key=="JointCoordinate") {
                        if (type!="Revolute" && type!="Translational") why="需要单自由度的旋转副或移动副。";
                    } else if(key=="SwingAngle") {
                        if(type!="Spherical") why="需要选择球副。";
                    } else why=MotionOcc::jointFrictionIssue(joint,key);
                    items->item(i)->setEnabled(why.isEmpty());
                    items->item(i)->setToolTip(why);
                }
                const auto issue=cmbJointVar->currentData(Qt::ToolTipRole).toString();
                const bool load=jVar=="FrictionForceZ" || jVar=="FrictionTorqueZ" || jVar=="RadialLoad";
                const QString help=jVar=="SwingAngle"?"以球副的初始轴向为共同零位，测量两侧轴线夹角。":
                    load?"J 为基本体的副参考系。摩擦取动作体沿 J 的 +Z 轴分量，径向载荷取 J 的 XY 平面合力模值。":
                    jVar.startsWith("JointCoord") || jVar=="JointRate"?"沿单自由度运动副的正方向测量。":
                    "全局系反力作用于基本体，副参考系反力作用于动作体。";
                cmbJointVar->setToolTip(issue.isEmpty()?help:issue);
                jointHint->setText(issue);
                foldJointTarget->setRowVisible(jointHint,!issue.isEmpty());
            }
            const auto driveVar=cmbDriveVar->currentData().toString();
            foldFormula->setVisible(st=="Expression");
            foldOutput->setVisible(st=="Output");
            const bool vector=(st=="Output" && outputVariable->currentData(Qt::UserRole+1).toBool())
                || isBody || (isDist && dVar.startsWith("Delta"))
                || (isJoint && (jVar.endsWith("Force") || jVar.endsWith("Torque")))
                || (isDrive && (driveVar.endsWith("Force") || driveVar.endsWith("Torque")));
            foldCommon->setVisible(vector);
            cmbComp->setEnabled(vector);
            cmbCoord->setEnabled(vector && !(isJoint && jVar.startsWith("JointReaction")));
            foldCommon->setRowVisible(axesBody,cmbCoord->isEnabled() && cmbCoord->currentIndex()==1);
            const bool moment=isJoint && jVar.endsWith("Torque");
            foldJointTarget->setRowVisible(shiftMoment,moment);
            foldJointTarget->setRowVisible(momentBody,moment && shiftMoment->isChecked());
            foldJointTarget->setRowVisible(momentPick,moment && shiftMoment->isChecked());
            const bool plane=isDist && dVar=="SignedPlaneDistance";
            const auto a=isDist?featureFor(dVar,true):FeaturePtr{};
            const auto b=isDist?featureFor(dVar,false):FeaturePtr{};
            const bool surface=bool(b);
            auto showPicker=[&](QWidget* widget,bool visible) {
                if(!visible)MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(widget);
                foldDistPoints->setRowVisible(widget,visible);
            };
            showPicker(cmbPointABody,isDist && !a);
            showPicker(pointAPicker,isDist && !a);
            showPicker(cmbPointBBody,isDist && !b);
            showPicker(pointBPicker,isDist && !b);
            for(const auto& f:{edgeA,faceA,edgeB,faceB})showPicker(f->picker,a==f || b==f);
            showPicker(normal,plane);
            foldDistPoints->setRowVisible(faceHint,surface);
            foldDistPoints->setRowVisible(chord,surface);
            normal->setToolTip("点 B 位于参考平面，法向随 B 所属体转动。A 在法向一侧时距离为正。");
            if(surface) {
                auto description=[&](const FeaturePtr& f){
                    if(!f)return QStringLiteral("测点");
                    if(!f->triangles.isEmpty())return QStringLiteral("已载入离散几何");
                    const auto title=f->edge?"边":"面";
                    if(f->ref.isEmpty())return QString("请选择%1").arg(title);
                    if(f->picker->hits().empty())return QString("引用失效，请重选%1").arg(title);
                    const auto body=f->body<0?QStringLiteral("大地"):
                        m_motionDoc.entity("bodies",f->body)["name"].toString(QString("运动体 %1").arg(f->body));
                    return QString("%1 · %2").arg(body,title);
                };
                faceHint->setText(QString("A   %1\nB   %2").arg(description(a),description(b)));
                faceHint->setToolTip("按离散几何计算最近距，包含有限边界。");
            }
            foldDistPoints->refreshLayout();
            foldJointTarget->refreshLayout();
            foldCommon->refreshLayout();

            foldBodyTarget->setVisible(isBody);
            foldJointTarget->setVisible(isJoint);
            foldDriveTarget->setVisible(isDrive);
            foldDistPoints->setVisible(isDist);
            const bool swing=angleMode->currentData()=="SwingAngle";
            foldAngleRef->setRowVisible(cmbAxisBody,!swing);
            foldAngleRef->setRowVisible(dirB,swing);
            foldAngleRef->refreshLayout();
            foldAngleRef->setVisible(isAngle);
            foldAngleBodies->setVisible(isAngle);

            if (typeSwitched)
            {
                if (isBody)      refPointPicker->activatePick();
                else if (isDist && a) a->picker->activatePick();
                else if (isDist) pointAPicker->activatePick();
                else             MxUi::MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(panel);
            }
        };

        auto showBinding = [=](const QJsonObject& object) {
            const auto unit=MotionOcc::nativeSensorQuantityUnit(object,m_motionDoc);
            const auto suffix=cmbComp->isEnabled() && cmbComp->currentData()=="All" ? "_X / Y / Z / Mag":"";
            bindingLabel->setText(QString("S%1%2  ·  %3").arg(sensorId).arg(suffix).arg(unit));
        };
        auto commitSensorLive = [=] {
            syncSensorTypeSections(false);
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("sensors"), sensorId);
            if (updated.isEmpty()) updated = row;

            const QString st = cmbType->currentData().toString();
            const QString coordSys = cmbCoord->currentData().toString();
            updated[QStringLiteral("sensorType")]    = st;
            updated[QStringLiteral("coordSystem")]   = cmbCoord->isEnabled()?coordSys:QStringLiteral("GlobalFixed");
            updated["referenceBodyId"]=(cmbCoord->isEnabled() && cmbCoord->currentIndex()==1)?comboInt(axesBody,-1):-1;
            updated[QStringLiteral("componentMode")] = cmbComp->currentData().toString();
            updated.remove(QStringLiteral("referenceFrame"));
            updated.remove(QStringLiteral("component"));
            if(st!="Expression") {updated.remove("expression");updated.remove("outputUnit");}
            if(st!="Output") {updated.remove("sourceType");updated.remove("sourceId");}
            if(!cmbComp->isEnabled()) updated["componentMode"]="Magnitude";
            if(st=="Output") {
                const auto parts=outputSource->currentData().toString().split(':');
                updated["sourceType"]=parts.value(0);
                updated["sourceId"]=parts.size()==2?parts.value(1).toInt():-1;
                updated["variable"]=outputVariable->currentData().toString();
            } else if(st=="Expression") {
                updated["variable"]="Expression";
                updated["outputUnit"]=resultUnit->currentText().trimmed();
                updated["expression"]=formulaText->text().trimmed();
            } else if (st.startsWith(QLatin1String("Body")))
            {
                const int tBody = comboInt(cmbTargetBody, -1);
                updated[QStringLiteral("targetBodyId")]    = tBody;
                updated[QStringLiteral("referencePoint")]  = makeVec3Json(worldToBodyLocal(tBody, refPointPicker->coordinate()));
                updated[QStringLiteral("variable")]        = cmbBodyVar->currentData().toString();
            }
            else if (st == QLatin1String("JointReaction"))
            {
                updated[QStringLiteral("targetJointId")] = comboInt(cmbTargetJoint, -1);
                updated[QStringLiteral("variable")]      = cmbJointVar->currentData().toString();
                updated["useMomentPoint"]=shiftMoment->isChecked() && cmbJointVar->currentData().toString().endsWith("Torque");
                const int body=comboInt(momentBody,-1);
                updated["momentPoint"]=QJsonObject{{"bodyId",body},{"localPos",makeVec3Json(worldToBodyLocal(body,momentPick->coordinate()))}};
            }
            else if (st == QLatin1String("DriveActuation"))
            {
                const int dId = comboInt(cmbTargetDrive, -1);
                updated[QStringLiteral("targetDriveId")] = dId;
                const QJsonObject dObj = m_motionDoc.entity(QStringLiteral("drives"), dId);
                const QString dMode = dObj.value(QStringLiteral("controlMode")).toString();
                const bool effort = (dMode == QLatin1String("Force") || dMode == QLatin1String("Torque"));
                QString dVar = cmbDriveVar->currentData().toString();
                if (dVar == QLatin1String("DrivePosition"))
                    dVar = effort ? QStringLiteral("Coordinate") : QStringLiteral("ImposedValue");
                else if (dVar == QLatin1String("DriveVelocity"))
                    dVar = effort ? QStringLiteral("Rate") : QStringLiteral("ImposedSpeed");
                else if (dVar == QLatin1String("DriveAcceleration"))
                    dVar = effort ? QStringLiteral("CoordinateAcceleration") : QStringLiteral("ImposedAcc");
                updated[QStringLiteral("variable")] = dVar;
            }
            else if (st == QLatin1String("Distance"))
            {
                const auto variable=cmbDistVar->currentData().toString();
                const auto a=featureFor(variable,true),b=featureFor(variable,false);
                const int bA = a?a->body:comboInt(cmbPointABody, -1);
                const int bB = b?b->body:comboInt(cmbPointBBody, -1);
                updated[QStringLiteral("pointA")] = QJsonObject{
                    {QStringLiteral("bodyId"), bA},
                    {QStringLiteral("localPos"), makeVec3Json(a?initDistLocalA:worldToBodyLocal(bA, pointAPicker->coordinate()))}
                };
                updated[QStringLiteral("pointB")] = QJsonObject{
                    {QStringLiteral("bodyId"), bB},
                    {QStringLiteral("localPos"), makeVec3Json(b?initDistLocalB:worldToBodyLocal(bB, pointBPicker->coordinate()))}
                };
                updated[QStringLiteral("variable")] = variable;
                updated["planeNormal"]=makeVec3Json(normal->direction());
                auto storeFeature=[&](const FeaturePtr& f,const QString& key,const QString& mesh) {
                    updated.remove(key);
                    updated.remove(mesh);
                    if(!f)return;
                    if(!f->ref.isEmpty())updated[key]=f->ref;
                    else if(!f->triangles.isEmpty())updated[mesh]=f->triangles;
                };
                storeFeature(a,"featureRefA","featureTrianglesA");
                storeFeature(b,"surfaceRef","surfaceTriangles");
                if(b)updated["surfaceDeflectionMm"]=chord->value();
                else updated.remove("surfaceDeflectionMm");
            }
            else if (st == QLatin1String("Angle"))
            {
                const bool swing=angleMode->currentData()=="SwingAngle";
                updated[QStringLiteral("axisBodyId")] = swing?-1:comboInt(cmbAxisBody,-1);
                if(swing) updated["axisDirectionB"]=makeVec3Json(dirB->direction());
                else updated.remove("axisDirectionB");
                QVector3D axDir = dirAngle->direction();
                if (axDir.lengthSquared() < 1.0e-8f) axDir = QVector3D(0, 0, 1);
                updated[QStringLiteral("axisDirection")] = makeVec3Json(axDir);
                updated[QStringLiteral("bodyAId")]       = comboInt(cmbAngleBodyA, -1);
                updated[QStringLiteral("bodyBId")]       = comboInt(cmbAngleBodyB, -1);
                updated[QStringLiteral("variable")]      = angleMode->currentData().toString();
            }

            auto refs=updated.value("cadReferences").toObject();
            const auto variable=updated.value("variable").toString();
            const bool geoA=bool(featureFor(variable,true)),geoB=bool(featureFor(variable,false));
            if (st!="Distance" || geoA) refs.remove("pointA");
            if (st!="Distance" || geoB) refs.remove("pointB");
            if (st!="JointReaction" || !updated.value("useMomentPoint").toBool()) refs.remove("momentPoint");
            if (!st.startsWith("Body")) refs.remove("referencePoint");
            if (refs.isEmpty()) updated.remove("cadReferences"); else updated["cadReferences"]=refs;
            if (st=="Distance" && !geoA) rememberPickedPoint(updated,"pointA",m_host.assemblyDoc,m_motionDoc,pointAPicker);
            if (st=="Distance" && !geoB) rememberPickedPoint(updated,"pointB",m_host.assemblyDoc,m_motionDoc,pointBPicker,
                variable=="SignedPlaneDistance"?normal->direction():QVector3D());
            if (st=="JointReaction" && updated.value("useMomentPoint").toBool())
                rememberPickedPoint(updated,"momentPoint",m_host.assemblyDoc,m_motionDoc,momentPick);
            if (st.startsWith("Body")) rememberPickedPoint(updated,"referencePoint",m_host.assemblyDoc,m_motionDoc,refPointPicker);
            showBinding(updated);
            upsertMotionEntityLive(QStringLiteral("sensors"), updated);
            QString issue = MotionOcc::nativeTypedRecordIssue(updated, QStringLiteral("sensors"), m_motionDoc);
            if (issue.isEmpty())
                issue = computeEntityValidationIssue(QStringLiteral("sensors"), updated);
            updateAlarm(issue);
            refreshSensor3DHighlights();
        };

        syncSensorTypeSections(false);
        showBinding(row);
        refreshSensor3DHighlights();
        connect(outputSource,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=]{populateOutput({});commitSensorLive();});
        connect(outputVariable,qOverload<int>(&QComboBox::currentIndexChanged),panel,commitSensorLive);
        connect(resultUnit,qOverload<int>(&QComboBox::activated),panel,commitSensorLive);
        connect(resultUnit->lineEdit(),&QLineEdit::editingFinished,panel,commitSensorLive);
        connect(formulaText,&QLineEdit::editingFinished,panel,commitSensorLive);
        connect(formulaButton,&QPushButton::clicked,panel,[=]{
            QString expr=formulaText->text().trimmed();
            if(editAcceptedCondition(m_host.mainWindow,resultUnit->currentText().trimmed(),expr)) {
                formulaText->setText(expr);
                commitSensorLive();
            }
        });
        connect(shiftMoment,&QCheckBox::toggled,panel,commitSensorLive);
        connect(chord,&QLineEdit::editingFinished,panel,commitSensorLive);
        connect(normal,&MxUi::MxDirectionPickerWidget::directionChanged,panel,commitSensorLive);
        connect(momentPick,&MxUi::MxPointPickerWidget::coordinateChanged,panel,commitSensorLive);
        {
            QString initIssue = MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("sensors"), m_motionDoc);
            if (initIssue.isEmpty())
                initIssue = computeEntityValidationIssue(QStringLiteral("sensors"), row);
            updateAlarm(initIssue);
        }

        connect(cmbType, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncSensorTypeSections(true);
            commitSensorLive();
        });
        for (MxMotionBodyPickerWidget* bp : {cmbTargetBody, cmbPointABody, cmbPointBBody,
                                             cmbAxisBody, cmbAngleBodyA, cmbAngleBodyB, axesBody, momentBody})
        {
            connect(bp, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitSensorLive(); });
        }
        for (QComboBox* cb : {cmbCoord, cmbComp, cmbBodyVar, cmbTargetJoint, cmbJointVar,
                              cmbTargetDrive, cmbDriveVar, angleMode})
        {
            connect(cb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitSensorLive(); });
        }
        connect(refPointPicker, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitSensorLive(); });
        connect(pointAPicker,   &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitSensorLive(); });
        connect(pointBPicker,   &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitSensorLive(); });
        connect(dirB, &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitSensorLive(); });
        connect(dirAngle,       &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitSensorLive(); });

        connect(cmbDistVar,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] {
            commitSensorLive();
            if(cmbType->currentData()!="Distance")return;
            const auto variable=cmbDistVar->currentData().toString();
            const auto a=featureFor(variable,true),b=featureFor(variable,false);
            if(a && a->picker->hits().empty())a->picker->activatePick();
            else if(b && b->picker->hits().empty())b->picker->activatePick();
            else if(!a)pointAPicker->activatePick();
        });
        for(const auto& f:{edgeA,faceA,edgeB,faceB}) {
            connect(f->picker,&MxUi::MxTopoPickRowWidget::hitsChanged,panel,[=] {
                // 清空时同步释放旧引用和旧离散数据，防止沿用上一次拾取的端点。
                f->ref={};f->triangles={};f->body=-1;
                if(m_host.assemblyDoc && f->picker->hits().size()==1) {
                    const auto& hit=f->picker->hits().front();
                    f->ref=MxMotionCore::measurementFeatureReference(*m_host.assemblyDoc,hit,f->edge);
                    if(f->ref.isEmpty())f->picker->clearHits(false);
                    else for(auto it=m_motionDoc.bodyPartBindings.cbegin();it!=m_motionDoc.bodyPartBindings.cend();++it)
                        if(it.value().contains(int(hit.instanceNodeId))) {f->body=it.key();break;}
                }
                commitSensorLive();
            });
        }

        auto bindPickerAutoBody = [=](MxUi::MxPointPickerWidget* picker, MxMotionBodyPickerWidget* bodyCombo) {
            connect(picker, &MxUi::MxPointPickerWidget::pointPicked, panel,
                    [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
                if (m_host.assemblyDoc)
                {
                    const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                        *m_host.assemblyDoc, m_motionDoc, hit);
                    const auto var=cmbDistVar->currentData().toString();
                    if(picker==pointBPicker && var=="SignedPlaneDistance" && hit.hasAnalyticInference &&
                       hit.worldFeature.kind==MxGeo::AnalyticFeatureMeta::FeatureKind::Plane)
                        normal->setDirection(hit.worldFeature.axis);
                    if(seed.valid && seed.bodyId>=0) bodyCombo->setBodyId(seed.bodyId,false);
                }
                commitSensorLive();
            });
        };
        bindPickerAutoBody(refPointPicker, cmbTargetBody);
        bindPickerAutoBody(pointAPicker,   cmbPointABody);
        bindPickerAutoBody(pointBPicker,   cmbPointBBody);
        bindPickerAutoBody(momentPick,     momentBody);

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        if (foldBodyTarget->isVisible())
            refPointPicker->activatePick();
        else if (foldDistPoints->isVisible()) {
            if(const auto a=featureFor(cmbDistVar->currentData().toString(),true)) a->picker->activatePick();
            else pointAPicker->activatePick();
        }

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openControllerEditorPanel(int controllerId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("controllers"), controllerId);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("controllers");
        m_activeEditEntityId = controllerId;
        enterPreProcessingViewportMode();
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("controllers"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑 PID 控制器"), false);
        panel->setObjectName(QStringLiteral("mMotionControllerPanel"));
        panel->setCommitBarVisible(false);

        // ==================== 1. 控制设置 ====================
        auto* foldCtrl = new MechMainWindow::FoldSection(QStringLiteral("控制设置"), panel->bodyWidget());

        auto* cmbDrive = new QComboBox(foldCtrl);
        cmbDrive->addItem(QStringLiteral("未选择"), -1);
        const int initDriveId = row.value(QStringLiteral("targetDriveId")).toInt(-1);
        for (const auto& dv : m_motionDoc.collection(QStringLiteral("drives")))
        {
            const QJsonObject dro = dv.toObject();
            const int did = dro.value(QStringLiteral("id")).toInt(-1);
            const QString mode = dro.value(QStringLiteral("controlMode")).toString();
            const bool validClosedLoop = (mode == QLatin1String("Velocity") ||
                                          mode == QLatin1String("Force")    ||
                                          mode == QLatin1String("Torque"));
            if (!validClosedLoop && did != initDriveId)
                continue;
            const bool isRot = (dro.value(QStringLiteral("motionType")).toString(QStringLiteral("Rotation")) == QLatin1String("Rotation"));
            const QString suffix = isRot ? QStringLiteral(" · 旋转") : QStringLiteral(" · 平移");
            cmbDrive->addItem(iconRes("Motion/drive.png"),
                              dro.value(QStringLiteral("name")).toString(QStringLiteral("关节驱动_%1").arg(did + 1)) + suffix,
                              did);
        }
        if (const int dIdx = cmbDrive->findData(initDriveId); dIdx >= 0)
            cmbDrive->setCurrentIndex(dIdx);

        auto* cmbFbType = new QComboBox(foldCtrl);
        cmbFbType->addItem(QStringLiteral("位移"), QStringLiteral("Position"));
        cmbFbType->addItem(QStringLiteral("速度"), QStringLiteral("Velocity"));
        const QString rawFbType = row.value(QStringLiteral("feedbackType")).toString(QStringLiteral("Position"));
        cmbFbType->setCurrentIndex(rawFbType == QLatin1String("Velocity") ? 1 : 0);

        auto* cmbFbSource = new QComboBox(foldCtrl);
        cmbFbSource->addItem(QStringLiteral("驱动自由度"), QStringLiteral("DriveDof"));
        cmbFbSource->addItem(QStringLiteral("传感器"),     QStringLiteral("Sensor"));
        const QString initFbSrc = row.value(QStringLiteral("feedbackSource")).toString(QStringLiteral("DriveDof"));
        cmbFbSource->setCurrentIndex(initFbSrc == QLatin1String("Sensor") ? 1 : 0);

        auto* cmbSensor = new QComboBox(foldCtrl);
        cmbSensor->setObjectName("mxControllerFeedbackSensor");
        cmbSensor->addItem(QStringLiteral("未选择"), -1);
        const int initSenId = row.value(QStringLiteral("feedbackSensorId")).toInt(-1);
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("sensors")))
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            const auto reason=MotionOcc::feedbackIssue(m_motionDoc,so);
            const bool eligible=reason.isEmpty();
            if (!eligible && sid != initSenId)
                continue;
            cmbSensor->addItem(iconRes("Motion/sensor_displacement.png"),
                               so.value(QStringLiteral("name")).toString(QStringLiteral("传感器_%1").arg(sid + 1)),
                               sid);
        }
        if (const int sIdx = cmbSensor->findData(initSenId); sIdx >= 0)
            cmbSensor->setCurrentIndex(sIdx);

        // 符号：未勾选 = +1.0 标准负反馈，勾选 = -1.0 反馈极性取反
        auto* chkFbSign = new QCheckBox(QStringLiteral("反馈取反"), foldCtrl);
        chkFbSign->setChecked(row.value(QStringLiteral("feedbackSign")).toDouble(1.0) < 0.0);

        const int initInputId = row.value(QStringLiteral("targetInputId")).toInt(-1);
        auto* cmbTargetSource = new QComboBox(foldCtrl);
        cmbTargetSource->addItem(QStringLiteral("常数"),     0);
        cmbTargetSource->addItem(QStringLiteral("控制输入"), 1);
        cmbTargetSource->setCurrentIndex(initInputId >= 0 ? 1 : 0);

        auto* cmbTargetInput = new QComboBox(foldCtrl);
        cmbTargetInput->setObjectName(QStringLiteral("mxControllerTargetInputCmb"));
        cmbTargetInput->addItem(QStringLiteral("未选择"), -1);
        for (const auto& iv : m_motionDoc.collection(QStringLiteral("controlInputs")))
        {
            const QJsonObject io = iv.toObject();
            const int cid = io.value(QStringLiteral("id")).toInt(-1);
            cmbTargetInput->addItem(iconRes("Motion/controlInput.png"),
                                    io.value(QStringLiteral("name")).toString(QStringLiteral("控制输入_%1").arg(cid + 1)),
                                    cid);
        }
        if (const int inIdx = cmbTargetInput->findData(initInputId); inIdx >= 0)
            cmbTargetInput->setCurrentIndex(inIdx);

        auto* leTarget = makeCalcEdit(row.value(QStringLiteral("targetValue")).toDouble(0.0), QString(), false, foldCtrl);

        foldCtrl->addRow(new PanelLabel(QStringLiteral("目标驱动:")),   cmbDrive);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("反馈量:")),     cmbFbType);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("反馈源:")),     cmbFbSource);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("反馈传感器:")), cmbSensor);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("符号:")),       chkFbSign);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("目标来源:")),   cmbTargetSource);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("控制输入:")),   cmbTargetInput);
        foldCtrl->addRow(new PanelLabel(QStringLiteral("目标值:")),     leTarget);
        panel->addSection(foldCtrl);

        // ==================== 2. PID 参数 ====================
        auto* foldPid = new MechMainWindow::FoldSection(QStringLiteral("PID 参数"), panel->bodyWidget());
        auto* leKp = makeCalcEdit(row.value(QStringLiteral("kp")).toDouble(1.0), QString(), false, foldPid);
        auto* leKi = makeCalcEdit(row.value(QStringLiteral("ki")).toDouble(0.0), QString(), false, foldPid);
        auto* leKd = makeCalcEdit(row.value(QStringLiteral("kd")).toDouble(0.0), QString(), false, foldPid);

        double initLimit = row.value(QStringLiteral("outputLimit")).toDouble(0.0);
        if (!row.contains(QStringLiteral("outputLimit")) && row.contains(QStringLiteral("maxOutput")))
            initLimit = std::max(0.0, row.value(QStringLiteral("maxOutput")).toDouble(0.0));
        auto* leOutputLimit = makeCalcEdit(std::max(0.0, initLimit), QString(), true, foldPid);
        leOutputLimit->setToolTip(QStringLiteral("0 表示不限制"));

        foldPid->addRow(new PanelLabel(QStringLiteral("比例系数 Kp:")), leKp);
        foldPid->addRow(new PanelLabel(QStringLiteral("积分系数 Ki:")), leKi);
        foldPid->addRow(new PanelLabel(QStringLiteral("微分系数 Kd:")), leKd);
        foldPid->addRow(new PanelLabel(QStringLiteral("输出限幅:")),    leOutputLimit);
        panel->addSection(foldPid);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto syncCtrlUi = [=] {
            const bool bySensor = (cmbFbSource->currentData().toString() == QLatin1String("Sensor"));
            cmbSensor->setEnabled(bySensor);
            cmbFbType->setEnabled(!bySensor);
            const bool useInput = (cmbTargetSource->currentIndex() == 1);
            cmbTargetInput->setEnabled(useInput);
            leTarget->setEnabled(!useInput || comboInt(cmbTargetInput, -1) < 0);
        };
        syncCtrlUi();

        auto refreshCtrlHighlight = [=] {
            const QJsonObject dro = m_motionDoc.entity(QStringLiteral("drives"), comboInt(cmbDrive, -1));
            const QJsonObject jo  = m_motionDoc.entity(QStringLiteral("joints"), dro.value(QStringLiteral("targetJointId")).toInt(-1));
            if (!jo.isEmpty())
            {
                highlightDualBodiesInViewport(jo.value(QStringLiteral("actionBodyId")).toInt(-1),
                                              jo.value(QStringLiteral("baseBodyId")).toInt(-1));
                setPanelTransientMarkers({{readVec3Json(jo.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.6f}});
            }
            else
            {
                clearPanelTransientHighlights();
            }
        };

        auto commitCtrlLive = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("controllers"), controllerId);
            if (updated.isEmpty()) updated = row;
            const bool useInput = (cmbTargetSource->currentIndex() == 1);
            const int chosenInputId = useInput ? comboInt(cmbTargetInput, -1) : -1;

            updated[QStringLiteral("controllerType")]   = QStringLiteral("PID");
            updated[QStringLiteral("targetDriveId")]    = comboInt(cmbDrive, -1);
            updated[QStringLiteral("feedbackType")]     = cmbFbType->currentData().toString();
            updated[QStringLiteral("feedbackSource")]   = cmbFbSource->currentData().toString();
            updated[QStringLiteral("feedbackSensorId")] = comboInt(cmbSensor, -1);
            updated[QStringLiteral("feedbackSign")]     = chkFbSign->isChecked() ? -1.0 : 1.0;
            updated[QStringLiteral("targetInputId")]    = chosenInputId;
            updated[QStringLiteral("targetValue")]      = leTarget->value();
            updated[QStringLiteral("kp")]               = leKp->value();
            updated[QStringLiteral("ki")]               = leKi->value();
            updated[QStringLiteral("kd")]               = leKd->value();
            updated[QStringLiteral("outputLimit")]      = std::max(0.0, leOutputLimit->value());
            updated.remove(QStringLiteral("setpoint"));
            updated.remove(QStringLiteral("minOutput"));
            updated.remove(QStringLiteral("maxOutput"));

            upsertMotionEntityLive(QStringLiteral("controllers"), updated);
            QString issue = MotionOcc::nativeTypedRecordIssue(updated, QStringLiteral("controllers"), m_motionDoc);
            if (issue.isEmpty() && useInput && chosenInputId < 0)
                issue = QStringLiteral("目标来源为控制输入时，请选择一条有效的控制输入轨迹。");
            if (issue.isEmpty())
                issue = computeEntityValidationIssue(QStringLiteral("controllers"), updated);
            updateAlarm(issue);
            refreshCtrlHighlight();
        };

        {
            QString initIssue = MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("controllers"), m_motionDoc);
            if (initIssue.isEmpty())
                initIssue = computeEntityValidationIssue(QStringLiteral("controllers"), row);
            updateAlarm(initIssue);
            refreshCtrlHighlight();
        }

        connect(cmbDrive,        qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitCtrlLive(); });
        connect(cmbFbType,       qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitCtrlLive(); });
        connect(cmbFbSource,     qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { syncCtrlUi(); commitCtrlLive(); });
        connect(cmbSensor,       qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitCtrlLive(); });
        connect(chkFbSign,       &QCheckBox::toggled,                             panel, [=](bool) { commitCtrlLive(); });
        connect(cmbTargetSource, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { syncCtrlUi(); commitCtrlLive(); });
        connect(cmbTargetInput,  qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { syncCtrlUi(); commitCtrlLive(); });
        for (auto* ed : {leTarget, leKp, leKi, leKd, leOutputLimit})
            connect(ed, &QLineEdit::editingFinished, panel, commitCtrlLive);

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openControlInputEditorPanel(int inputId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("controlInputs"), inputId);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("controlInputs");
        m_activeEditEntityId = inputId;
        enterPreProcessingViewportMode();
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("controlInputs"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑控制输入信号"), false);
        panel->setObjectName(QStringLiteral("mMotionControlInputPanel"));
        panel->setCommitBarVisible(false);

        const bool hadLegacyExpr = (!row.contains(QStringLiteral("inputType")) &&
                                    row.value(QStringLiteral("signalType")).toString() == QLatin1String("Expression")) ||
                                   row.value(QStringLiteral("inputType")).toString() == QLatin1String("Expression");

        // ==================== 1. 基础信息 ====================
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息"), panel->bodyWidget());

        auto* cmbFuncType = new QComboBox(foldBasic);
        cmbFuncType->addItem(QStringLiteral("常量"),       QStringLiteral("Constant"));
        cmbFuncType->addItem(QStringLiteral("线性"),       QStringLiteral("Linear"));
        cmbFuncType->addItem(QStringLiteral("二次多项式"), QStringLiteral("Quadratic"));
        cmbFuncType->addItem(QStringLiteral("三次多项式"), QStringLiteral("Cubic"));
        cmbFuncType->addItem(QStringLiteral("自定义曲线"), QStringLiteral("CustomCurve"));
        cmbFuncType->setObjectName("mxControlInputType");
        cmbFuncType->addItem("函数表达式","Expression");

        QString initType = row.value(QStringLiteral("inputType")).toString();
        if (initType.isEmpty())
        {
            const QString sigT = row.value(QStringLiteral("signalType")).toString();
            if (sigT == QLatin1String("Table"))
                initType = QStringLiteral("CustomCurve");
            else if (hadLegacyExpr)
                initType = QStringLiteral("Expression");
            else
                initType = QStringLiteral("Constant");
        }
        if (const int ftIdx = cmbFuncType->findData(initType); ftIdx >= 0)
            cmbFuncType->setCurrentIndex(ftIdx);

        foldBasic->addRow(new PanelLabel(QStringLiteral("函数类型:")), cmbFuncType);
        panel->addSection(foldBasic);

        // ==================== 2. 参数设置（堆叠页） ====================
        auto* foldParams = new MechMainWindow::FoldSection(QStringLiteral("参数设置"), panel->bodyWidget());
        auto* stkParams = new QStackedWidget(foldParams);
        // 曲线表和隐藏页有独立的最小宽度，窄停靠栏以当前页为准。
        stkParams->setMinimumWidth(0);
        stkParams->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);

        const QJsonArray initCoeffs = row.value(QStringLiteral("polyCoeffs")).toArray();
        auto coeffAt = [&](int idx, double fallback = 0.0) -> double {
            return (idx >= 0 && idx < initCoeffs.size()) ? initCoeffs[idx].toDouble(fallback) : fallback;
        };

        auto makeFormPage = [&](std::initializer_list<QPair<QString, MxFunctions::mCalcLineEdit**>> rowsSpec,
                                const QVector<double>& defaultsVec) -> QWidget* {
            auto* pg = new QWidget(stkParams);
            auto* fl = new QFormLayout(pg);
            fl->setContentsMargins(0, 2, 0, 2);
            fl->setSpacing(MxFunctions::UiMetrics::rowGap());
            int k = 0;
            for (const auto& item : rowsSpec)
            {
                const double dv = (k < defaultsVec.size()) ? defaultsVec[k] : 0.0;
                auto* ed = makeCalcEdit(dv, QString(), false, pg);
                *(item.second) = ed;
                fl->addRow(new PanelLabel(item.first), ed);
                ++k;
            }
            return pg;
        };

        MxFunctions::mCalcLineEdit* leConstC0 = nullptr;
        MxFunctions::mCalcLineEdit *leLinA = nullptr, *leLinB = nullptr;
        MxFunctions::mCalcLineEdit *leQuadA = nullptr, *leQuadB = nullptr, *leQuadC = nullptr;
        MxFunctions::mCalcLineEdit *leCubicA = nullptr, *leCubicB = nullptr, *leCubicC = nullptr, *leCubicD = nullptr;

        stkParams->addWidget(makeFormPage({{QStringLiteral("常量值:"), &leConstC0}}, {coeffAt(0, 0.0)}));
        stkParams->addWidget(makeFormPage({{QStringLiteral("常数项 a:"), &leLinA},
                                           {QStringLiteral("一次项 b:"), &leLinB}},
                                          {coeffAt(0, 0.0), coeffAt(1, 1.0)}));
        stkParams->addWidget(makeFormPage({{QStringLiteral("常数项 a:"), &leQuadA},
                                           {QStringLiteral("一次项 b:"), &leQuadB},
                                           {QStringLiteral("二次项 c:"), &leQuadC}},
                                          {coeffAt(0, 0.0), coeffAt(1, 0.0), coeffAt(2, 1.0)}));
        stkParams->addWidget(makeFormPage({{QStringLiteral("常数项 a:"), &leCubicA},
                                           {QStringLiteral("一次项 b:"), &leCubicB},
                                           {QStringLiteral("二次项 c:"), &leCubicC},
                                           {QStringLiteral("三次项 d:"), &leCubicD}},
                                          {coeffAt(0, 0.0), coeffAt(1, 0.0), coeffAt(2, 0.0), coeffAt(3, 1.0)}));

        auto* pageCurve = new QWidget(stkParams);
        auto* layCurve = new QVBoxLayout(pageCurve);
        layCurve->setContentsMargins(0, 2, 0, 2);
        auto* unitCurve=new QComboBox(pageCurve);
        unitCurve->setObjectName("mxControlCurveUnit");
        unitCurve->setEditable(true);
        unitCurve->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        unitCurve->addItems({"","mm","m","mm/s","m/s","°","rad","°/s","rad/s","rpm","1"});
        unitCurve->lineEdit()->setPlaceholderText("按反馈值");
        unitCurve->setToolTip("留空按反馈端数值读取。若指定单位，求解时换算至反馈单位。");
        unitCurve->setCurrentText(row.value("outputUnit").toString());
        auto* curveLine=new QHBoxLayout;
        curveLine->addWidget(new QLabel("目标单位",pageCurve));
        curveLine->addWidget(unitCurve,1);
        layCurve->addLayout(curveLine);
        auto* tblCurve = new MxTwoColumnCurveWidget("时间 t / s","目标值",pageCurve);
        tblCurve->tableWidget()->setObjectName("mxControlCurveTable");
        auto updateCurveUnit=[=] {
            const auto unit=unitCurve->currentText().trimmed();
            tblCurve->setHeaders("时间 t / s",unit.isEmpty()?"目标值":"目标值 / "+unit);
        };
        updateCurveUnit();
        {
            QVector<double> xs, ys;
            const QJsonArray cpArr = row.value(QStringLiteral("curvePoints")).toArray();
            for (const auto& pv : cpArr)
            {
                const QJsonArray pr = pv.toArray();
                if (pr.size() >= 2)
                {
                    xs.push_back(pr[0].toDouble());
                    ys.push_back(pr[1].toDouble());
                }
            }
            if (xs.size() >= 2)
                tblCurve->setPoints(xs, ys);
            else
                tblCurve->setFromJsonArrays(row.value(QStringLiteral("tableX")).toArray(),
                                            row.value(QStringLiteral("tableY")).toArray(),
                                            {0.0, 0.5, 1.0}, {0.0, 15.0, 30.0});
        }
        layCurve->addWidget(tblCurve);
        stkParams->addWidget(pageCurve);

        auto* pageExpr=new QWidget(stkParams);
        auto* layExpr=new QVBoxLayout(pageExpr);
        layExpr->setContentsMargins(0,2,0,2);
        layExpr->setSpacing(MxFunctions::UiMetrics::rowGap());
        auto* units=new QComboBox(pageExpr);
        units->setObjectName("mxControlInputUnit");
        units->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        units->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        units->setMinimumContentsLength(1);
        units->setEditable(true);
        units->addItems({"mm","m","mm/s","m/s","°","rad","°/s","rad/s","rpm","1"});
        QString unit=row.value("outputUnit").toString();
        if(unit.isEmpty()) {
            for(const auto& v:m_motionDoc.collection("controllers")) {
                const auto controller=v.toObject();
                if(controller.value("targetInputId").toInt(-1)!=inputId) continue;
                if(controller.value("feedbackSource")=="Sensor") {
                    unit=MotionOcc::nativeSensorQuantityUnit(m_motionDoc.entity("sensors",controller.value("feedbackSensorId").toInt(-1)),m_motionDoc);
                } else {
                    const auto drive=m_motionDoc.entity("drives",controller.value("targetDriveId").toInt(-1));
                    unit=drive.value("motionType")=="Rotation"?"°":"mm";
                    if(controller.value("feedbackType")=="Velocity") unit+="/s";
                }
                break;
            }
        }
        if(unit.isEmpty()) unit="mm";
        units->setCurrentText(unit);
        auto* unitRow=new QHBoxLayout;
        unitRow->addWidget(new QLabel("目标单位",pageExpr));
        unitRow->addWidget(units,1);
        layExpr->addLayout(unitRow);
        auto* exprBuilder=new MxUi::MxExprBuilderWidget(row.value("expression").toString("0"),pageExpr,unit);
        exprBuilder->setObjectName("mxControlTargetFunction");
        exprBuilder->setProperty("mxTimeOnly",true);
        attachModelFunctionEditor(exprBuilder,false,true);
        layExpr->addWidget(exprBuilder);
        units->setToolTip("时间窗外保持端点值。求解时目标按反馈单位换算。");
        auto* hint=new QLabel(pageExpr);
        hint->hide();
        hint->setWordWrap(true);
        hint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        hint->setMinimumHeight(2*hint->fontMetrics().lineSpacing()+2);
        layExpr->addWidget(hint);
        stkParams->addWidget(pageExpr);

        foldParams->addRow(stkParams);
        panel->addSection(foldParams);

        // ==================== 3. 时间范围 ====================
        auto* foldTime = new MechMainWindow::FoldSection(QStringLiteral("时间范围"), panel->bodyWidget());
        const double initT0 = row.contains(QStringLiteral("timeStart"))
            ? row.value(QStringLiteral("timeStart")).toDouble(0.0)
            : row.value(QStringLiteral("startTime")).toDouble(0.0);
        const double initT1 = row.contains(QStringLiteral("timeEnd"))
            ? row.value(QStringLiteral("timeEnd")).toDouble(1.0)
            : row.value(QStringLiteral("endTime")).toDouble(1.0);
        auto* leStart = makeCalcEdit(std::max(0.0, initT0), QStringLiteral("s"), true, foldTime);
        auto* leEnd   = makeCalcEdit(std::max(initT0 + 0.01, initT1), QStringLiteral("s"), true, foldTime);
        foldTime->addRow(new PanelLabel(QStringLiteral("开始时间:")), leStart);
        foldTime->addRow(new PanelLabel(QStringLiteral("结束时间:")), leEnd);
        panel->addSection(foldTime);

        auto syncInputPage = [=] {
            const int idx = std::clamp(cmbFuncType->currentIndex(), 0, stkParams->count() - 1);
            for(int i=0;i<stkParams->count();++i)
                stkParams->widget(i)->setSizePolicy(QSizePolicy::Ignored,
                    i==idx?QSizePolicy::Preferred:QSizePolicy::Ignored);
            stkParams->setCurrentIndex(idx);
            stkParams->updateGeometry();
            foldParams->refreshLayout();
        };
        syncInputPage();

        auto commitInputLive = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("controlInputs"), inputId);
            if (updated.isEmpty()) updated = row;

            const double t0 = std::max(0.0, leStart->value());
            const double t1 = std::max(t0 + 1.0e-4, leEnd->value());
            updated[QStringLiteral("timeStart")] = t0;
            updated[QStringLiteral("timeEnd")]   = t1;
            updated[QStringLiteral("startTime")] = t0;
            updated[QStringLiteral("endTime")]   = t1;

            const QString fType = cmbFuncType->currentData().toString();
            if (fType == QLatin1String("Constant"))
            {
                const double c0 = leConstC0->value();
                updated[QStringLiteral("inputType")]  = QStringLiteral("Constant");
                updated[QStringLiteral("polyCoeffs")] = QJsonArray{c0};
                updated[QStringLiteral("expression")] = QString::number(c0, 'g', 12);
                updated.remove(QStringLiteral("signalType"));
            }
            else if (fType == QLatin1String("Linear"))
            {
                const double a = leLinA->value(), b = leLinB->value();
                updated[QStringLiteral("inputType")]  = QStringLiteral("Linear");
                updated[QStringLiteral("polyCoeffs")] = QJsonArray{a, b};
                updated[QStringLiteral("expression")] = QStringLiteral("(%1) + (%2)*TIME")
                    .arg(a, 0, 'g', 12).arg(b, 0, 'g', 12);
                updated.remove(QStringLiteral("signalType"));
            }
            else if (fType == QLatin1String("Quadratic"))
            {
                const double a = leQuadA->value(), b = leQuadB->value(), c = leQuadC->value();
                updated[QStringLiteral("inputType")]  = QStringLiteral("Quadratic");
                updated[QStringLiteral("polyCoeffs")] = QJsonArray{a, b, c};
                updated[QStringLiteral("expression")] = QStringLiteral("(%1) + (%2)*TIME + (%3)*TIME*TIME")
                    .arg(a, 0, 'g', 12).arg(b, 0, 'g', 12).arg(c, 0, 'g', 12);
                updated.remove(QStringLiteral("signalType"));
            }
            else if (fType == QLatin1String("Cubic"))
            {
                const double a = leCubicA->value(), b = leCubicB->value(), c = leCubicC->value(), d = leCubicD->value();
                updated[QStringLiteral("inputType")]  = QStringLiteral("Cubic");
                updated[QStringLiteral("polyCoeffs")] = QJsonArray{a, b, c, d};
                updated[QStringLiteral("expression")] = QStringLiteral("(%1) + (%2)*TIME + (%3)*TIME*TIME + (%4)*TIME*TIME*TIME")
                    .arg(a, 0, 'g', 12).arg(b, 0, 'g', 12).arg(c, 0, 'g', 12).arg(d, 0, 'g', 12);
                updated.remove(QStringLiteral("signalType"));
            }
            else if (fType == QLatin1String("CustomCurve"))
            {
                updated[QStringLiteral("inputType")] = QStringLiteral("CustomCurve");
                QVector<double> xs, ys;
                if(!tblCurve->points(xs,ys)) return;
                const auto curveUnit=unitCurve->currentText().trimmed();
                if(!curveUnit.isEmpty()) updated["outputUnit"]=curveUnit;
                else updated.remove("outputUnit");
                QJsonArray pairs, xa, ya;
                for(int i=0;i<xs.size();++i) {
                    pairs.append(QJsonArray{xs[i],ys[i]});
                    xa.append(xs[i]);
                    ya.append(ys[i]);
                }
                updated[QStringLiteral("curvePoints")] = pairs;
                updated[QStringLiteral("tableX")]      = xa;
                updated[QStringLiteral("tableY")]      = ya;
                updated.remove(QStringLiteral("signalType"));
            }
            else if (fType == QLatin1String("Expression") && exprBuilder)
            {
                updated["signalType"]="Expression";
                updated["inputType"]="Expression";
                updated["expression"]=exprBuilder->expression().trimmed();
                updated["outputUnit"]=units->currentText().trimmed();
                updated.remove("curvePoints");
                updated.remove("polyCoeffs");
                const auto issue=MotionOcc::controlFunctionIssue(m_motionDoc,updated);
                hint->setText(issue);
                hint->setVisible(!issue.isEmpty());
                hint->setToolTip(hint->text());
                hint->setMinimumHeight(std::max(2*hint->fontMetrics().lineSpacing()+2,
                    hint->heightForWidth(std::max(140,hint->width()))));
                foldParams->refreshLayout();
            }
            if(fType!="Expression" && fType!="CustomCurve") updated.remove("outputUnit");
            if(fType!="CustomCurve") {
                updated.remove("curvePoints");
                updated.remove("tableX");
                updated.remove("tableY");
            }

            upsertMotionEntityLive(QStringLiteral("controlInputs"), updated);
        };

        connect(cmbFuncType, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncInputPage();
            commitInputLive();
        });
        for (auto* ed : {leConstC0, leLinA, leLinB, leQuadA, leQuadB, leQuadC,
                         leCubicA, leCubicB, leCubicC, leCubicD, leStart, leEnd})
        {
            if (ed)
                connect(ed, &QLineEdit::editingFinished, panel, commitInputLive);
        }
        tblCurve->onPointsMutated = commitInputLive;
        connect(unitCurve,&QComboBox::currentTextChanged,panel,[=] {
            updateCurveUnit();
            commitInputLive();
        });
        connect(exprBuilder,&MxUi::MxExprBuilderWidget::expressionChanged,panel,[=](const QString&) {commitInputLive();});
        connect(units,&QComboBox::currentTextChanged,panel,[=](const QString& value) {
            exprBuilder->setUnitText(value.trimmed());
            commitInputLive();
        });

        panel->setTeardownCallback([this] {
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 4. 多体求解方案设置面板（1:1 完整九分组架构 + 专家 11 积分器 / 10 求解器 + 即时生效）
    // =========================================================================
    void MxMotionWorkbench::openScenarioEditorPanel(int scenarioId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("scenarios"), scenarioId);
        if (row.isEmpty())
            return;
        panelHost->unEditInfoWindow();
        clearPanelTransientHighlights();
        m_activeTreeFolderKey.clear();
        m_activeEditCollection = QStringLiteral("scenarios");
        m_activeEditEntityId = scenarioId;
        enterPreProcessingViewportMode();
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("scenarios"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("多体求解方案设置"), false);
        panel->setObjectName(QStringLiteral("mMotionScenarioPanel"));
        panel->setCommitBarVisible(false);

        // ==================== 1. 分析类型 ====================
        auto* foldMode = new MechMainWindow::FoldSection(QStringLiteral("分析类型"), panel->bodyWidget());
        auto* cmbAnalysis = new QComboBox(foldMode);
        cmbAnalysis->setObjectName(QStringLiteral("mxScenarioAnalysisTypeCmb"));
        cmbAnalysis->addItem(QStringLiteral("动力学"),       QStringLiteral("Dynamic"));
        cmbAnalysis->addItem(QStringLiteral("运动学分析"),   QStringLiteral("Kinematic"));
        cmbAnalysis->addItem(QStringLiteral("准静态分析"),   QStringLiteral("QuasiStatic"));
        cmbAnalysis->addItem(QStringLiteral("静力平衡"),     QStringLiteral("Static"));
        cmbAnalysis->addItem(QStringLiteral("预载后动力学"), QStringLiteral("PreloadedDynamics"));
        if (const int atIdx = cmbAnalysis->findData(row.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"))); atIdx >= 0)
            cmbAnalysis->setCurrentIndex(atIdx);

        foldMode->addRow(new PanelLabel(QStringLiteral("求解模式:")), cmbAnalysis);
        panel->addSection(foldMode);

        // ==================== 2. 时间控制 ====================
        auto* foldTime = new MechMainWindow::FoldSection(QStringLiteral("时间控制"), panel->bodyWidget());
        auto* leEndTime = makeCalcEdit(row.value(QStringLiteral("endTime")).toDouble(0.5), QStringLiteral("s"), true, foldTime);
        auto* leStep    = makeCalcEdit(row.value(QStringLiteral("stepSize")).toDouble(0.005), QStringLiteral("s"), true, foldTime);
        auto* lblFrames = new QLabel(foldTime);
        lblFrames->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        foldTime->addRow(new PanelLabel(QStringLiteral("结束时间:")), leEndTime);
        foldTime->addRow(new PanelLabel(QStringLiteral("输出步长:")), leStep);
        foldTime->addRow(lblFrames);
        panel->addSection(foldTime);

        // ==================== 3. 物理环境 ====================
        auto* foldGrav = new MechMainWindow::FoldSection(QStringLiteral("物理环境"), panel->bodyWidget());
        const QVector3D initG = readVec3Json(row.value(QStringLiteral("gravity")), QVector3D(0, 0, -9806.65f));
        auto* dirGrav = new MxUi::MxDirectionPickerWidget(
            QStringLiteral("重力加速度"), true, QStringLiteral("重力大小"), QStringLiteral("mm/s²"), foldGrav);
        if (initG.length() > 1.0e-4f)
        {
            dirGrav->setDirection(initG.normalized());
            dirGrav->setMagnitude(initG.length());
        }
        else
        {
            dirGrav->setDirection(QVector3D(0, 0, -1));
            dirGrav->setMagnitude(0.0);
        }

        auto* cmbGravUnit = new QComboBox(foldGrav);
        cmbGravUnit->addItem(QStringLiteral("mm/s²"), 1.0);
        cmbGravUnit->addItem(QStringLiteral("m/s²"),  1000.0);
        cmbGravUnit->addItem(QStringLiteral("g"),     9806.65);
        auto prevGravFactor = std::make_shared<double>(1.0);

        foldGrav->addRow(dirGrav);
        foldGrav->addRow(new PanelLabel(QStringLiteral("重力单位:")), cmbGravUnit);
        panel->addSection(foldGrav);

        // ==================== 4. 求解策略 ====================
        auto* foldPreset = new MechMainWindow::FoldSection(QStringLiteral("求解策略"), panel->bodyWidget());
        auto* chkPreset = new QCheckBox(QStringLiteral("使用预设策略"), foldPreset);
        chkPreset->setToolTip(QStringLiteral("按接触、柔性体、限位与机电液特征自动匹配算法；取消勾选可展开积分器与求解器参数。"));
        chkPreset->setChecked(row.value(QStringLiteral("usePreset")).toBool(true));

        auto* cmbPresetMode = new QComboBox(foldPreset);
        cmbPresetMode->addItem(QStringLiteral("自动匹配"),   QStringLiteral("AUTO"));
        cmbPresetMode->addItem(QStringLiteral("快速预览"),   QStringLiteral("FAST"));
        cmbPresetMode->addItem(QStringLiteral("高精度求解"), QStringLiteral("HIGH_PRECISION"));
        const QString initPreset = row.value(QStringLiteral("presetMode")).toString(QStringLiteral("AUTO"));
        if (cmbPresetMode->findData(initPreset) < 0 && !initPreset.isEmpty())
            cmbPresetMode->addItem(initPreset, initPreset);
        if (const int pmIdx = cmbPresetMode->findData(initPreset); pmIdx >= 0)
            cmbPresetMode->setCurrentIndex(pmIdx);

        foldPreset->addRow(chkPreset);
        foldPreset->addRow(new PanelLabel(QStringLiteral("求解策略:")), cmbPresetMode);
        panel->addSection(foldPreset);

        // ==================== 5. 积分器设置（共 11 种） ====================
        auto* foldInteg = new MechMainWindow::FoldSection(QStringLiteral("积分器设置"), panel->bodyWidget());
        auto* cmbInteg = new QComboBox(foldInteg);
        cmbInteg->addItem(QStringLiteral("隐式欧拉"),               QStringLiteral("EULER_IMPLICIT"));
        cmbInteg->addItem(QStringLiteral("线性化隐式欧拉"),         QStringLiteral("EULER_IMPLICIT_LINEARIZED"));
        cmbInteg->addItem(QStringLiteral("投影隐式欧拉"),           QStringLiteral("EULER_IMPLICIT_PROJECTED"));
        cmbInteg->addItem(QStringLiteral("HHT 广义 α 法"),          QStringLiteral("HHT"));
        cmbInteg->addItem(QStringLiteral("Newmark-β 法"),           QStringLiteral("NEWMARK"));
        cmbInteg->addItem(QStringLiteral("隐式梯形法"),             QStringLiteral("TRAPEZOIDAL"));
        cmbInteg->addItem(QStringLiteral("线性化梯形法"),           QStringLiteral("TRAPEZOIDAL_LINEARIZED"));
        cmbInteg->addItem(QStringLiteral("显式 Heun 法"),           QStringLiteral("HEUN"));
        cmbInteg->addItem(QStringLiteral("RK45 龙格-库塔法"),       QStringLiteral("RUNGEKUTTA45"));
        cmbInteg->addItem(QStringLiteral("显式欧拉"),               QStringLiteral("EULER_EXPLICIT"));
        cmbInteg->addItem(QStringLiteral("蛙跳法"),                 QStringLiteral("LEAPFROG"));
        {
            QString rawIg = row.value(QStringLiteral("integratorType")).toString(QStringLiteral("EULER_IMPLICIT"));
            if (rawIg == QLatin1String("RK45")) rawIg = QStringLiteral("RUNGEKUTTA45");
            if (const int igIdx = cmbInteg->findData(rawIg); igIdx >= 0)
                cmbInteg->setCurrentIndex(igIdx);
        }

        auto* leAlpha = makeCalcEdit(row.value(QStringLiteral("integratorAlpha")).toDouble(-0.2), QString(), false, foldInteg);
        auto* leGamma = makeCalcEdit(row.value(QStringLiteral("integratorGamma")).toDouble(0.5),  QString(), true,  foldInteg);
        auto* leBeta  = makeCalcEdit(row.value(QStringLiteral("integratorBeta")).toDouble(0.25),  QString(), true,  foldInteg);
        auto* spIntegIters = new QSpinBox(foldInteg);
        spIntegIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spIntegIters->setRange(1, 10000);
        spIntegIters->setValue(row.value(QStringLiteral("integratorMaxIters")).toInt(50));
        auto* leIntegTol = makeCalcEdit(row.value(QStringLiteral("integratorTol")).toDouble(1.0e-8), QString(), true, foldInteg);

        foldInteg->addRow(new PanelLabel(QStringLiteral("积分方法:")),   cmbInteg);
        foldInteg->addRow(new PanelLabel(QStringLiteral("Alpha:")),      leAlpha);
        foldInteg->addRow(new PanelLabel(QStringLiteral("Gamma:")),      leGamma);
        foldInteg->addRow(new PanelLabel(QStringLiteral("Beta:")),       leBeta);
        foldInteg->addRow(new PanelLabel(QStringLiteral("最大迭代数:")), spIntegIters);
        foldInteg->addRow(new PanelLabel(QStringLiteral("收敛容差:")),   leIntegTol);
        panel->addSection(foldInteg);

        // ==================== 6. 求解器设置（共 10 种） ====================
        auto* foldSolver = new MechMainWindow::FoldSection(QStringLiteral("求解器设置"), panel->bodyWidget());
        auto* cmbLinSolver = new QComboBox(foldSolver);
        cmbLinSolver->addItem(QStringLiteral("稀疏 QR 直接法"),   QStringLiteral("SPARSE_QR"));
        cmbLinSolver->addItem(QStringLiteral("稀疏 LU 直接法"),   QStringLiteral("SPARSE_LU"));
        cmbLinSolver->addItem(QStringLiteral("GMRES"),            QStringLiteral("GMRES"));
        cmbLinSolver->addItem(QStringLiteral("MINRES"),           QStringLiteral("MINRES"));
        cmbLinSolver->addItem(QStringLiteral("PSOR"),             QStringLiteral("PSOR"));
        cmbLinSolver->addItem(QStringLiteral("APGD"),             QStringLiteral("APGD"));
        cmbLinSolver->addItem(QStringLiteral("PSSOR"),            QStringLiteral("PSSOR"));
        cmbLinSolver->addItem(QStringLiteral("PJACOBI"),          QStringLiteral("PJACOBI"));
        cmbLinSolver->addItem(QStringLiteral("PMINRES"),          QStringLiteral("PMINRES"));
        cmbLinSolver->addItem(QStringLiteral("Barzilai-Borwein"), QStringLiteral("BARZILAIBORWEIN"));
        {
            QString rawLs = row.value(QStringLiteral("solverType")).toString(QStringLiteral("SPARSE_QR"));
            if (rawLs == QLatin1String("BARZILAI_BORWEIN")) rawLs = QStringLiteral("BARZILAIBORWEIN");
            if (const int lsIdx = cmbLinSolver->findData(rawLs); lsIdx >= 0)
                cmbLinSolver->setCurrentIndex(lsIdx);
        }

        auto* spSolverIters = new QSpinBox(foldSolver);
        spSolverIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spSolverIters->setRange(1, 10000);
        spSolverIters->setValue(row.value(QStringLiteral("solverMaxIters")).toInt(100));
        const double initSolverTol = row.contains(QStringLiteral("solverTolerance"))
            ? row.value(QStringLiteral("solverTolerance")).toDouble(1.0e-8)
            : row.value(QStringLiteral("solverTol")).toDouble(1.0e-8);
        auto* leSolverTol = makeCalcEdit(initSolverTol, QString(), true, foldSolver);
        auto* chkSolverVerbose = new QCheckBox(QStringLiteral("输出日志"), foldSolver);
        chkSolverVerbose->setChecked(row.value(QStringLiteral("solverVerbose")).toBool(false));

        foldSolver->addRow(new PanelLabel(QStringLiteral("求解器类型:")), cmbLinSolver);
        foldSolver->addRow(new PanelLabel(QStringLiteral("最大迭代数:")), spSolverIters);
        foldSolver->addRow(new PanelLabel(QStringLiteral("收敛容差:")),   leSolverTol);
        foldSolver->addRow(chkSolverVerbose);
        panel->addSection(foldSolver);

        // ==================== 7. 静力平衡与预载 ====================
        auto* foldStatic = new MechMainWindow::FoldSection(QStringLiteral("静力平衡与预载"), panel->bodyWidget());
        auto* spStaticIters = new QSpinBox(foldStatic);
        spStaticIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spStaticIters->setRange(1, 1000);
        spStaticIters->setValue(std::clamp(row.value(QStringLiteral("staticMaxIterations")).toInt(100), 1, 1000));
        auto* leStaticTol       = makeCalcEdit(row.value(QStringLiteral("staticTolerance")).toDouble(1.0e-8), QString(), true, foldStatic);
        auto* leStaticConstrTol = makeCalcEdit(row.value(QStringLiteral("staticConstraintTolerance")).toDouble(1.0e-7), QString(), true, foldStatic);
        auto* leStaticDamping   = makeCalcEdit(std::clamp(row.value(QStringLiteral("staticStepDamping")).toDouble(1.0), 1.0e-3, 1.0), QString(), true, foldStatic);

        foldStatic->addRow(new PanelLabel(QStringLiteral("最大迭代数:")), spStaticIters);
        foldStatic->addRow(new PanelLabel(QStringLiteral("平衡容差:")),   leStaticTol);
        foldStatic->addRow(new PanelLabel(QStringLiteral("约束容差:")),   leStaticConstrTol);
        foldStatic->addRow(new PanelLabel(QStringLiteral("步长系数:")),   leStaticDamping);
        panel->addSection(foldStatic);

        // ==================== 8. 位置投影与柔性体积分 ====================
        auto* foldProjFlex = new MechMainWindow::FoldSection(QStringLiteral("位置投影与柔性体积分"), panel->bodyWidget());
        auto* chkPosProj = new QCheckBox(QStringLiteral("每步执行约束位置投影校正"), foldProjFlex);
        chkPosProj->setChecked(row.value(QStringLiteral("positionAssemblyPerStep")).toBool(true));

        auto* spProjIters = new QSpinBox(foldProjFlex);
        spProjIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spProjIters->setRange(1, 50);
        const int initProjIters = row.contains(QStringLiteral("positionAssemblyIterations"))
            ? row.value(QStringLiteral("positionAssemblyIterations")).toInt(50)
            : row.value(QStringLiteral("constraintProjectionIterations")).toInt(50);
        spProjIters->setValue(std::clamp(initProjIters, 1, 50));

        auto* cmbFlexInteg = new QComboBox(foldProjFlex);
        cmbFlexInteg->addItem(QStringLiteral("HHT 自适应积分"),  QStringLiteral("HHT"));
        cmbFlexInteg->addItem(QStringLiteral("Radau IIA 五阶"),  QStringLiteral("RADAU_IIA5"));
        cmbFlexInteg->addItem(QStringLiteral("线性化隐式欧拉"),  QStringLiteral("EULER_IMPLICIT_LINEARIZED"));
        if (const int fiIdx = cmbFlexInteg->findData(row.value(QStringLiteral("mnfIntegratorType")).toString(QStringLiteral("HHT"))); fiIdx >= 0)
            cmbFlexInteg->setCurrentIndex(fiIdx);

        auto* leMnfStep = makeCalcEdit(row.value(QStringLiteral("mnfMaxInternalStep")).toDouble(0.002), QStringLiteral("s"), true, foldProjFlex);

        auto* cmbProjWeight = new QComboBox(foldProjFlex);
        cmbProjWeight->addItem(QStringLiteral("质量加权"),        QStringLiteral("MASS"));
        cmbProjWeight->addItem(QStringLiteral("质量 + 刚度加权"), QStringLiteral("MASS_STIFFNESS"));
        const bool initStiffWeight = (row.value(QStringLiteral("independentPositionProjection")).toString() == QLatin1String("MASS_STIFFNESS")) ||
                                     row.value(QStringLiteral("mnfUseStiffnessProjectionWeight")).toBool(false);
        cmbProjWeight->setCurrentIndex(initStiffWeight ? 1 : 0);

        auto* spLinear=new QSpinBox(foldProjFlex);
        spLinear->setObjectName("mxLinearizedSubsteps");
        spLinear->setRange(0,64);spLinear->setSpecialValueText("自动");
        spLinear->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spLinear->setValue(row.value("linearizedSubsteps").toInt());
        spLinear->setToolTip("线性化隐式欧拉每个输出间隔内的最少积分步数。0 表示自动。大转角、动作触发和收敛检查仍可加密。其他积分器不使用此项。");
        foldProjFlex->addRow(chkPosProj);
        foldProjFlex->addRow(new PanelLabel(QStringLiteral("投影迭代数:")),   spProjIters);
        foldProjFlex->addRow(new PanelLabel(QStringLiteral("柔体积分器:")),   cmbFlexInteg);
        foldProjFlex->addRow(new PanelLabel(QStringLiteral("最大内部步长:")), leMnfStep);
        foldProjFlex->addRow(new PanelLabel(QStringLiteral("欧拉细分数:")), spLinear);
        foldProjFlex->addRow(new PanelLabel(QStringLiteral("接口投影权重:")), cmbProjWeight);
        panel->addSection(foldProjFlex);

        // ==================== 9. 机电液耦合初始化 ====================
        auto* foldHyd = new MechMainWindow::FoldSection(QStringLiteral("机电液耦合初始化"), panel->bodyWidget());
        auto* chkHydSteady = new QCheckBox(QStringLiteral("按初始静载平衡液压执行器腔压"), foldHyd);
        chkHydSteady->setChecked(row.value(QStringLiteral("hydraulicSteadyInit")).toBool(false));
        foldHyd->addRow(chkHydSteady);
        panel->addSection(foldHyd);

        auto updateAlarm = attachDynamicAlarmSection(panel);

        auto syncScenarioUi = [=] {
            const QString aType = cmbAnalysis->currentData().toString();
            const bool isStatic     = (aType == QLatin1String("Static"));
            const bool isQuasi      = (aType == QLatin1String("QuasiStatic"));
            const bool isKinematic  = (aType == QLatin1String("Kinematic"));
            const bool isPreloaded  = (aType == QLatin1String("PreloadedDynamics"));
            const bool usesTimeInteg = (!isStatic && !isQuasi && !isKinematic);

            if (isKinematic)
                cmbAnalysis->setToolTip(QStringLiteral("纯几何约束步进与逆动力学反力求解"));
            else if (isQuasi)
                cmbAnalysis->setToolTip(QStringLiteral("逐时刻求解静力与伺服稳态平衡"));
            else if (isStatic)
                cmbAnalysis->setToolTip(QStringLiteral("固定 t=0 载荷求解单帧静平衡"));
            else if (isPreloaded)
                cmbAnalysis->setToolTip(QStringLiteral("先求 t=0 静平衡再启动动力学"));
            else
                cmbAnalysis->setToolTip(QStringLiteral("含惯性与阻尼瞬态时间积分"));

            foldTime->setEnabled(!isStatic);
            if (isStatic)
            {
                lblFrames->setText(QStringLiteral("预计输出帧数: 1 帧"));
            }
            else
            {
                const int nFrames = std::max(2, static_cast<int>(std::ceil(leEndTime->value() / std::max(1.0e-6, leStep->value()))) + 1);
                lblFrames->setText(QStringLiteral("预计输出帧数: %1 帧").arg(nFrames));
            }

            const bool usePreset = chkPreset->isChecked();
            foldPreset->setEnabled(usesTimeInteg);
            foldPreset->setRowVisible(cmbPresetMode, usePreset);
            foldPreset->refreshLayout();

            foldInteg->setVisible(!usePreset);
            foldSolver->setVisible(!usePreset);
            foldInteg->setEnabled(usesTimeInteg);
            foldSolver->setEnabled(usesTimeInteg);

            const QString ig = cmbInteg->currentData().toString();
            foldInteg->setRowVisible(leAlpha, ig == QLatin1String("HHT"));
            foldInteg->setRowVisible(leGamma, ig == QLatin1String("NEWMARK"));
            foldInteg->setRowVisible(leBeta,  ig == QLatin1String("NEWMARK"));
            foldInteg->refreshLayout();

            foldStatic->setEnabled(aType != QLatin1String("Dynamic"));
            spProjIters->setEnabled(chkPosProj->isChecked());
            spLinear->setEnabled(usesTimeInteg && (usePreset || ig=="EULER_IMPLICIT_LINEARIZED" ||
                cmbFlexInteg->currentData().toString()=="EULER_IMPLICIT_LINEARIZED"));
            leMnfStep->setEnabled(cmbFlexInteg->currentData().toString() != QLatin1String("EULER_IMPLICIT_LINEARIZED"));
        };
        syncScenarioUi();

        auto saveScenarioLive = [=]() -> bool {
            if (leEndTime->value() <= 0.0 || leStep->value() <= 0.0)
                return false;
            syncScenarioUi();

            const double gUnitFactor = cmbGravUnit->currentData().toDouble();
            const double gMagMmS2    = std::max(0.0, dirGrav->magnitude()) * (gUnitFactor > 0.0 ? gUnitFactor : 1.0);
            QVector3D gDir = dirGrav->direction();
            if (gDir.lengthSquared() < 1.0e-8f) gDir = QVector3D(0, 0, -1);
            const QVector3D gVec = gDir.normalized() * static_cast<float>(gMagMmS2);

            QJsonObject updated = m_motionDoc.entity(QStringLiteral("scenarios"), scenarioId);
            if (updated.isEmpty()) updated = row;

            updated[QStringLiteral("analysisType")] = cmbAnalysis->currentData().toString();
            updated[QStringLiteral("endTime")]      = leEndTime->value();
            updated[QStringLiteral("stepSize")]     = leStep->value();
            updated[QStringLiteral("gravity")]      = makeVec3Json(gVec);
            updated[QStringLiteral("usePreset")]    = chkPreset->isChecked();

            const QString pMode = cmbPresetMode->currentData().toString();
            if (pMode == QLatin1String("AUTO"))
                updated.remove(QStringLiteral("presetMode"));
            else
                updated[QStringLiteral("presetMode")] = pMode;

            updated[QStringLiteral("integratorType")]     = cmbInteg->currentData().toString();
            updated[QStringLiteral("integratorAlpha")]    = leAlpha->value();
            updated[QStringLiteral("integratorGamma")]    = std::clamp(leGamma->value(), 0.5, 1.0);
            updated[QStringLiteral("integratorBeta")]     = std::max(0.0, leBeta->value());
            updated[QStringLiteral("integratorMaxIters")] = spIntegIters->value();
            updated[QStringLiteral("integratorTol")]      = std::max(1.0e-16, leIntegTol->value());

            updated[QStringLiteral("solverType")]      = cmbLinSolver->currentData().toString();
            updated[QStringLiteral("solverMaxIters")]  = spSolverIters->value();
            updated[QStringLiteral("solverTolerance")] = std::max(1.0e-16, leSolverTol->value());
            updated[QStringLiteral("solverTol")]       = std::max(1.0e-16, leSolverTol->value());
            updated[QStringLiteral("solverVerbose")]   = chkSolverVerbose->isChecked();

            updated[QStringLiteral("staticMaxIterations")]       = spStaticIters->value();
            updated[QStringLiteral("staticTolerance")]           = std::max(1.0e-16, leStaticTol->value());
            updated[QStringLiteral("staticConstraintTolerance")] = std::max(1.0e-16, leStaticConstrTol->value());
            updated[QStringLiteral("staticStepDamping")]         = std::clamp(leStaticDamping->value(), 1.0e-3, 1.0);

            updated[QStringLiteral("positionAssemblyPerStep")]         = chkPosProj->isChecked();
            updated[QStringLiteral("positionAssemblyIterations")]      = spProjIters->value();
            updated[QStringLiteral("constraintProjectionIterations")]  = spProjIters->value();
            const QString flexIg = cmbFlexInteg->currentData().toString();
            if (flexIg == QLatin1String("RADAU_IIA5"))
                updated.remove(QStringLiteral("mnfIntegratorType"));
            else
                updated[QStringLiteral("mnfIntegratorType")] = flexIg;
            if(spLinear->value()!=0 || updated.contains("linearizedSubsteps"))
                updated["linearizedSubsteps"]=spLinear->value();
            updated[QStringLiteral("mnfMaxInternalStep")]              = std::max(1.0e-6, leMnfStep->value());
            updated[QStringLiteral("independentPositionProjection")]   = cmbProjWeight->currentData().toString();
            updated[QStringLiteral("mnfUseStiffnessProjectionWeight")] = (cmbProjWeight->currentIndex() == 1);
            updated[QStringLiteral("hydraulicSteadyInit")]             = chkHydSteady->isChecked();

            updated.remove(QStringLiteral("flexIntegrator"));
            updated.remove(QStringLiteral("staticMaxIters"));
            updated.remove(QStringLiteral("staticForceTol"));
            updated.remove(QStringLiteral("enablePositionProjection"));

            upsertMotionEntityLive(QStringLiteral("scenarios"), updated);
            updateAlarm(MotionOcc::nativeTypedRecordIssue(updated, QStringLiteral("scenarios"), m_motionDoc));
            return true;
        };

        updateAlarm(MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("scenarios"), m_motionDoc));

        connect(cmbGravUnit, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const double nextFactor = cmbGravUnit->currentData().toDouble();
            if (nextFactor > 0.0 && *prevGravFactor > 0.0)
            {
                const double magMmS2 = dirGrav->magnitude() * (*prevGravFactor);
                *prevGravFactor = nextFactor;
                dirGrav->setMagnitude(magMmS2 / nextFactor);
            }
            saveScenarioLive();
        });
        for (QComboBox* cb : {cmbAnalysis, cmbPresetMode, cmbInteg, cmbLinSolver, cmbFlexInteg, cmbProjWeight})
            connect(cb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { syncScenarioUi(); saveScenarioLive(); });
        for (auto* ed : {leEndTime, leStep, leAlpha, leGamma, leBeta, leIntegTol, leSolverTol,
                         leStaticTol, leStaticConstrTol, leStaticDamping, leMnfStep})
            connect(ed, &QLineEdit::editingFinished, panel, [=] { saveScenarioLive(); });
        for (QSpinBox* sp : {spIntegIters, spSolverIters, spStaticIters, spProjIters, spLinear})
            connect(sp, qOverload<int>(&QSpinBox::valueChanged), panel, [=](int) { saveScenarioLive(); });
        for (QCheckBox* ck : {chkPreset, chkSolverVerbose, chkPosProj, chkHydSteady})
            connect(ck, &QCheckBox::toggled, panel, [=](bool) { syncScenarioUi(); saveScenarioLive(); });
        connect(dirGrav, &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { saveScenarioLive(); });
        connect(dirGrav, &MxUi::MxDirectionPickerWidget::magnitudeChanged, panel, [=](double) { saveScenarioLive(); });

        // 求解方案专属动作按钮行：立即求解 | 约束诊断
        auto* actionRow = new QWidget(panel->bodyWidget());
        auto* actionLay = new QHBoxLayout(actionRow);
        actionLay->setContentsMargins(2, 6, 2, 2);
        actionLay->setSpacing(6);
        auto* btnSolveNow = new QPushButton(QStringLiteral("立即求解"), actionRow);
        auto* btnDiagNow  = new QPushButton(QStringLiteral("约束诊断"), actionRow);
        btnSolveNow->setToolTip(QStringLiteral("保存当前求解方案参数并立即启动仿真计算"));
        btnDiagNow->setToolTip(QStringLiteral("在求解前对当前方案执行约束自由度、雅可比秩与装配残差诊断"));
        MxMotionExt::styleMotionPrimaryButton(btnSolveNow);
        MxMotionExt::styleMotionSecondaryButton(btnDiagNow);
        actionLay->addWidget(btnSolveNow, 2);
        actionLay->addWidget(btnDiagNow, 1);
        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), actionRow);

        connect(btnSolveNow, &QPushButton::clicked, panel, [=] {
            if (!saveScenarioLive())
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("求解设置校验"), QStringLiteral("仿真结束时间与输出步长必须大于 0 s。"));
                return;
            }
            QString err;
            if (!runSolveScenario(scenarioId, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("求解提示"), err);
            else
                openAnimationAndContourPanel(false);
        });
        connect(btnDiagNow, &QPushButton::clicked, panel, [=] {
            saveScenarioLive();
            showDiagnosticsDialog(scenarioId);
        });

        panel->setTeardownCallback([this] {
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            syncViewportSymbolsAndPostFrame();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 5. 四步交互式快速建模向导（1:1 顶部四步切换条 + 特征拾取建副 + 近邻接触对 + 响应总表）
    // =========================================================================
    void MxMotionWorkbench::openQuickModelingWizardPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;
        panelHost->unEditInfoWindow();
        enterPreProcessingViewportMode();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("多体动力学快速建模向导"), false);
        panel->setObjectName(QStringLiteral("mMotionQuickWizardPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        auto insertBeforeStretch = [panel](QWidget* w, int stretch = 0) {
            const int pos = std::max(0, panel->bodyLayout()->count() - 1);
            panel->bodyLayout()->insertWidget(pos, w, stretch);
        };

        // 顶部四步点击导航条 + 实时模型计数条
        auto* topNavWrap = new QWidget(panel->bodyWidget());
        auto* topNavLay  = new QVBoxLayout(topNavWrap);
        topNavLay->setContentsMargins(0, 0, 0, 2);
        topNavLay->setSpacing(4);

        auto* stepBar = new QWidget(topNavWrap);
        auto* stepBarLay = new QHBoxLayout(stepBar);
        stepBarLay->setContentsMargins(0, 0, 0, 0);
        stepBarLay->setSpacing(3);
        const QStringList stepTitles = {
            QStringLiteral("1 建体"),
            QStringLiteral("2 建副"),
            QStringLiteral("3 接触"),
            QStringLiteral("4 求解")
        };
        std::array<QPushButton*, 4> stepBtns{};
        for (int i = 0; i < 4; ++i)
        {
            auto* b = new QPushButton(stepTitles[i], stepBar);
            b->setMinimumWidth(40);
            b->setToolTip(QStringLiteral("切换至快速建模向导步骤：%1").arg(stepTitles[i]));
            stepBtns[static_cast<std::size_t>(i)] = b;
            stepBarLay->addWidget(b, 1);
        }
        topNavLay->addWidget(stepBar);

        auto* lblSummary = new QLabel(QStringLiteral("刚体 0 | 运动副 0 | 接触 0"), topNavWrap);
        lblSummary->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        topNavLay->addWidget(lblSummary);
        insertBeforeStretch(topNavWrap);

        auto* stack = new QStackedWidget(panel->bodyWidget());
        stack->setObjectName(QStringLiteral("mxWizardStackedSteps"));

        // ==================== 步骤 ①：导入与属性继承一键建体 ====================
        auto* page1 = new QWidget(stack);
        auto* p1Lay = new QVBoxLayout(page1);
        p1Lay->setContentsMargins(0, 0, 0, 0);
        p1Lay->setSpacing(6);
        auto* sec1 = new MechMainWindow::FoldSection(QStringLiteral("步骤1 导入与属性继承一键建体"), page1);

        auto* impRow = new QWidget(sec1);
        auto* impLay = new QHBoxLayout(impRow);
        impLay->setContentsMargins(0, 0, 0, 0);
        impLay->setSpacing(4);
        auto* btnImpJson   = new QPushButton(QStringLiteral("导入算例…"), impRow);
        auto* btnJsonTpl   = new QPushButton(QStringLiteral("JSON 模板…"), impRow);
        auto* btnOpenBatch = new QPushButton(QStringLiteral("选件详设…"), impRow);
        btnImpJson->setToolTip(QStringLiteral("从本地文件导入 .motion.json、.mxmotion 或 .zip 多体算例"));
        btnJsonTpl->setToolTip(QStringLiteral("导出标准多体模型 JSON 模板与字段说明"));
        btnOpenBatch->setToolTip(QStringLiteral("打开批量定义运动体面板细化选择零件与材料密度"));
        for (QPushButton* b : {btnImpJson, btnJsonTpl, btnOpenBatch})
        {
            MxMotionExt::styleMotionSecondaryButton(b);
            b->setMinimumWidth(42);
            impLay->addWidget(b, 1);
        }
        sec1->addRow(impRow);

        auto* cmbGroup = new QComboBox(sec1);
        cmbGroup->addItem(QStringLiteral("按零件独立建刚体"));
        cmbGroup->addItem(QStringLiteral("按子装配体合并建刚体"));
        sec1->addRow(new PanelLabel(QStringLiteral("建体粒度:")), cmbGroup);

        auto* chkInheritMat = new QCheckBox(QStringLiteral("继承 CAD 材料与装配层级"), sec1);
        chkInheritMat->setChecked(true);
        sec1->addRow(chkInheritMat);

        auto* chkAutoFixBase = new QCheckBox(QStringLiteral("自动固定基座/机架/跑道"), sec1);
        chkAutoFixBase->setChecked(true);
        sec1->addRow(chkAutoFixBase);

        auto* leFallbackRho = makeCalcEdit(7.85e-6, QStringLiteral("kg/mm³"), true, sec1);
        sec1->addRow(new PanelLabel(QStringLiteral("缺省密度:")), leFallbackRho);

        auto* btnBuildBodies = new QPushButton(QStringLiteral("一键继承生成全部刚体"), sec1);
        btnBuildBodies->setObjectName(QStringLiteral("mxWizardStep1CreateBodiesBtn"));
        btnBuildBodies->setToolTip(QStringLiteral("将装配全部几何零件一键生成运动体并自动识别固定基座"));
        MxMotionExt::styleMotionPrimaryButton(btnBuildBodies);
        sec1->addRow(btnBuildBodies);

        auto* tblBodies = new QTableWidget(0, 3, sec1);
        tblBodies->setHorizontalHeaderLabels({
            QStringLiteral("固定/体"), QStringLiteral("质量 / kg"), QStringLiteral("材质")
        });
        tblBodies->verticalHeader()->setVisible(false);
        tblBodies->verticalHeader()->setDefaultSectionSize(23);
        tblBodies->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblBodies->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblBodies->setMinimumHeight(120);
        tblBodies->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tblBodies->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tblBodies->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        sec1->addRow(tblBodies);

        p1Lay->addWidget(sec1);
        p1Lay->addStretch();
        stack->addWidget(page1);

        // ==================== 步骤 ②：视口选孔面/平面特征快捷建副 ====================
        auto* page2 = new QWidget(stack);
        auto* p2Lay = new QVBoxLayout(page2);
        p2Lay->setContentsMargins(0, 0, 0, 0);
        p2Lay->setSpacing(6);
        auto* sec2 = new MechMainWindow::FoldSection(QStringLiteral("步骤2 视口选孔面与平面快捷建副"), page2);

        auto* facePicker = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, sec2);
        facePicker->bindSceneSelection(m_host.selectionState);
        facePicker->setPromptText(QStringLiteral("点选 1~2 个圆柱孔面 / 球面 / 平面"));
        facePicker->setToolTip(QStringLiteral("点选圆柱孔面自动识别旋转轴线，点选球面识别球心，点选平面识别法向"));
        sec2->addRow(facePicker);

        auto* lblFaceDetect = new QLabel(QStringLiteral("未拾取特征面"), sec2);
        lblFaceDetect->setWordWrap(true);
        lblFaceDetect->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        sec2->addRow(lblFaceDetect);

        auto* cmbJointType = new QComboBox(sec2);
        cmbJointType->addItem(QStringLiteral("旋转副"), QStringLiteral("Revolute"));
        cmbJointType->addItem(QStringLiteral("移动副"), QStringLiteral("Translational"));
        cmbJointType->addItem(QStringLiteral("圆柱副"), QStringLiteral("Cylindrical"));
        cmbJointType->addItem(QStringLiteral("球面副"), QStringLiteral("Spherical"));
        cmbJointType->addItem(QStringLiteral("平面副"), QStringLiteral("Planar"));
        cmbJointType->addItem(QStringLiteral("固定副"), QStringLiteral("Fixed"));
        sec2->addRow(new PanelLabel(QStringLiteral("副类型:")), cmbJointType);

        auto* cmbJointActBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"), -1, false, sec2);
        auto* cmbJointBasBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"), -1, false, sec2);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbJointActBody, cmbJointBasBody);
        sec2->addRow(new PanelLabel(QStringLiteral("动作体:")), cmbJointActBody);
        sec2->addRow(new PanelLabel(QStringLiteral("基本体:")), cmbJointBasBody);

        auto* btnFeatureJoint = new QPushButton(QStringLiteral("按识别特征生成运动副"), sec2);
        btnFeatureJoint->setToolTip(QStringLiteral("依据当前拾取的圆柱孔、球面或平面几何特征直接创建对应运动副"));
        MxMotionExt::styleMotionPrimaryButton(btnFeatureJoint);
        sec2->addRow(btnFeatureJoint);

        auto* btnAutoJoints = new QPushButton(QStringLiteral("智能同轴批量建副"), sec2);
        btnAutoJoints->setObjectName(QStringLiteral("mxWizardStep2AutoJointsBtn"));
        btnAutoJoints->setToolTip(QStringLiteral("扫描全装配同轴圆柱配合面并批量生成旋转副"));
        MxMotionExt::styleMotionSecondaryButton(btnAutoJoints);
        sec2->addRow(btnAutoJoints);

        auto* btnFullJointPanel = new QPushButton(QStringLiteral("打开完整运动副面板…"), sec2);
        btnFullJointPanel->setToolTip(QStringLiteral("打开完整运动副参数面板配置全部约束类型"));
        MxMotionExt::styleMotionSecondaryButton(btnFullJointPanel);
        sec2->addRow(btnFullJointPanel);

        p2Lay->addWidget(sec2);
        p2Lay->addStretch();
        stack->addWidget(page2);

        // ==================== 步骤 ③：近邻接触对搜索、勾选与材料预设 ====================
        struct ContactCandidateEntry
        {
            int actionBodyId = -1;
            int baseBodyId = -1;
            double gapMm = 0.0;
            bool checked = true;
            bool alreadyExists = false;
            QVector3D ptA{0, 0, 0};
            QVector3D ptB{0, 0, 0};
        };
        auto contactCandidates = std::make_shared<std::vector<ContactCandidateEntry>>();

        auto* page3 = new QWidget(stack);
        auto* p3Lay = new QVBoxLayout(page3);
        p3Lay->setContentsMargins(0, 0, 0, 0);
        p3Lay->setSpacing(6);

        auto* sec3Search = new MechMainWindow::FoldSection(QStringLiteral("步骤3 近邻接触对搜索"), page3);
        auto* leContactGap = makeCalcEdit(5.0, QStringLiteral("mm"), true, sec3Search);
        auto* chkSkipJointed = new QCheckBox(QStringLiteral("跳过已直接建副连接体对"), sec3Search);
        chkSkipJointed->setChecked(true);
        auto* btnSearchContacts = new QPushButton(QStringLiteral("搜索候选接触对"), sec3Search);
        btnSearchContacts->setToolTip(QStringLiteral("按间隙阈值检索近邻构件候选接触对"));
        MxMotionExt::styleMotionPrimaryButton(btnSearchContacts);
        sec3Search->addRow(new PanelLabel(QStringLiteral("间隙阈值:")), leContactGap);
        sec3Search->addRow(chkSkipJointed);
        sec3Search->addRow(btnSearchContacts);
        p3Lay->addWidget(sec3Search);

        auto* sec3List = new MechMainWindow::FoldSection(QStringLiteral("候选接触对勾选"), page3);
        auto* lblContactStatus = new QLabel(QStringLiteral("尚未检索候选接触对"), sec3List);
        lblContactStatus->setWordWrap(true);
        lblContactStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        sec3List->addRow(lblContactStatus);

        auto* tblCandidates = new QTableWidget(0, 3, sec3List);
        tblCandidates->setHorizontalHeaderLabels({
            QStringLiteral("勾选/动作体"), QStringLiteral("基本体"), QStringLiteral("间隙 / mm")
        });
        tblCandidates->verticalHeader()->setVisible(false);
        tblCandidates->verticalHeader()->setDefaultSectionSize(23);
        tblCandidates->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblCandidates->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblCandidates->setSelectionMode(QAbstractItemView::SingleSelection);
        tblCandidates->setMinimumHeight(112);
        tblCandidates->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tblCandidates->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        tblCandidates->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        sec3List->addRow(tblCandidates);

        auto* selBtnRow = new QWidget(sec3List);
        auto* selBtnLay = new QHBoxLayout(selBtnRow);
        selBtnLay->setContentsMargins(0, 0, 0, 0);
        selBtnLay->setSpacing(4);
        auto* btnCntAll   = new QPushButton(QStringLiteral("全选"),   selBtnRow);
        auto* btnCntInv   = new QPushButton(QStringLiteral("反选"),   selBtnRow);
        auto* btnCntClear = new QPushButton(QStringLiteral("全不选"), selBtnRow);
        btnCntAll->setToolTip(QStringLiteral("勾选全部候选接触对"));
        btnCntInv->setToolTip(QStringLiteral("反转候选接触对勾选状态"));
        btnCntClear->setToolTip(QStringLiteral("清空全部候选接触对勾选状态"));
        for (QPushButton* b : {btnCntAll, btnCntInv, btnCntClear})
        {
            MxMotionExt::styleMotionSecondaryButton(b);
            b->setMinimumWidth(38);
            selBtnLay->addWidget(b, 1);
        }
        sec3List->addRow(selBtnRow);
        p3Lay->addWidget(sec3List);

        auto* sec3Create = new MechMainWindow::FoldSection(QStringLiteral("材料配对与创建接触"), page3);
        auto* cmbCntPreset = new QComboBox(sec3Create);
        cmbCntPreset->addItem(QStringLiteral("钢-钢干摩擦"), 0);
        cmbCntPreset->addItem(QStringLiteral("钢-钢润滑"),   1);
        cmbCntPreset->addItem(QStringLiteral("铝合金"),      2);
        cmbCntPreset->addItem(QStringLiteral("橡胶缓冲"),    3);
        sec3Create->addRow(new PanelLabel(QStringLiteral("材料配对:")), cmbCntPreset);

        auto* btnCreateCheckedCnt = new QPushButton(QStringLiteral("创建已勾选接触对"), sec3Create);
        btnCreateCheckedCnt->setToolTip(QStringLiteral("为所有已勾选的候选构件对批量生成三维接触力"));
        MxMotionExt::styleMotionPrimaryButton(btnCreateCheckedCnt);
        sec3Create->addRow(btnCreateCheckedCnt);

        auto* btnOpenBatchContact = new QPushButton(QStringLiteral("打开高级接触参数面板…"), sec3Create);
        btnOpenBatchContact->setToolTip(QStringLiteral("打开高级批量接触面板细致配置刚度、阻尼与摩擦系数"));
        MxMotionExt::styleMotionSecondaryButton(btnOpenBatchContact);
        sec3Create->addRow(btnOpenBatchContact);
        p3Lay->addWidget(sec3Create);
        p3Lay->addStretch();
        stack->addWidget(page3);

        // ==================== 步骤 ④：一键求解与各体运动响应读取 ====================
        auto* page4 = new QWidget(stack);
        auto* p4Lay = new QVBoxLayout(page4);
        p4Lay->setContentsMargins(0, 0, 0, 0);
        p4Lay->setSpacing(6);
        auto* sec4 = new MechMainWindow::FoldSection(QStringLiteral("步骤4 一键求解与各体运动响应读取"), page4);

        double initEndT = 0.5, initStepT = 0.005;
        int initGravChoice = 0;
        if (!m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
        {
            const QJsonObject sc0 = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject();
            initEndT  = sc0.value(QStringLiteral("endTime")).toDouble(0.5);
            initStepT = sc0.value(QStringLiteral("stepSize")).toDouble(0.005);
            const QVector3D gv = readVec3Json(sc0.value(QStringLiteral("gravity")), QVector3D(0, 0, -9806.65f));
            if (gv.length() < 1.0e-3f) initGravChoice = 2;
            else if (std::abs(gv.y()) > std::abs(gv.z())) initGravChoice = 1;
        }

        auto* leWizEnd  = makeCalcEdit(initEndT,  QStringLiteral("s"), true, sec4);
        auto* leWizStep = makeCalcEdit(initStepT, QStringLiteral("s"), true, sec4);
        auto* cmbWizGrav = new QComboBox(sec4);
        cmbWizGrav->addItem(QStringLiteral("-Z 标准重力"), 0);
        cmbWizGrav->addItem(QStringLiteral("-Y 竖直重力"), 1);
        cmbWizGrav->addItem(QStringLiteral("无重力"),      2);
        cmbWizGrav->setCurrentIndex(initGravChoice);

        auto* btnWizSolve = new QPushButton(QStringLiteral("一键求解并读取各体响应"), sec4);
        btnWizSolve->setObjectName(QStringLiteral("mxWizardStep4SolveBtn"));
        btnWizSolve->setToolTip(QStringLiteral("立即运行多体仿真求解并提取各运动体位移、速度与加速度响应摘要"));
        MxMotionExt::styleMotionPrimaryButton(btnWizSolve);

        auto* cmbReadoutMode = new QComboBox(sec4);
        cmbReadoutMode->addItem(QStringLiteral("全时程峰值幅值"), 0);
        cmbReadoutMode->addItem(QStringLiteral("末帧终止时刻值"), 1);

        auto* kinReadoutTbl = new QTableWidget(0, 4, sec4);
        kinReadoutTbl->setObjectName(QStringLiteral("mxWizardKinematicReadoutTable"));
        kinReadoutTbl->setHorizontalHeaderLabels({
            QStringLiteral("体"), QStringLiteral("位移 / mm"),
            QStringLiteral("速度 / mm/s"), QStringLiteral("加速度 / mm/s²")
        });
        kinReadoutTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 4; ++c)
            kinReadoutTbl->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
        kinReadoutTbl->verticalHeader()->setVisible(false);
        kinReadoutTbl->verticalHeader()->setDefaultSectionSize(23);
        kinReadoutTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        kinReadoutTbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        kinReadoutTbl->setMinimumHeight(148);

        auto* postBtnWrap = new QWidget(sec4);
        auto* postBtnLay  = new QHBoxLayout(postBtnWrap);
        postBtnLay->setContentsMargins(0, 0, 0, 0);
        postBtnLay->setSpacing(6);
        auto* btnGoAnim  = new QPushButton(QStringLiteral("三维动画"), postBtnWrap);
        auto* btnGoCurve = new QPushButton(QStringLiteral("时程曲线"), postBtnWrap);
        btnGoAnim->setToolTip(QStringLiteral("跳转至三维动画与云图回放面板"));
        btnGoCurve->setToolTip(QStringLiteral("打开结果时间历程曲线面板与科学绘图停靠窗"));
        MxMotionExt::styleMotionSecondaryButton(btnGoAnim);
        MxMotionExt::styleMotionSecondaryButton(btnGoCurve);
        postBtnLay->addWidget(btnGoAnim, 1);
        postBtnLay->addWidget(btnGoCurve, 1);

        sec4->addRow(new PanelLabel(QStringLiteral("仿真时长:")), leWizEnd);
        sec4->addRow(new PanelLabel(QStringLiteral("输出步长:")), leWizStep);
        sec4->addRow(new PanelLabel(QStringLiteral("重力设置:")), cmbWizGrav);
        sec4->addRow(btnWizSolve);
        sec4->addRow(new PanelLabel(QStringLiteral("读取口径:")), cmbReadoutMode);
        sec4->addRow(kinReadoutTbl);
        sec4->addRow(postBtnWrap);
        p4Lay->addWidget(sec4);
        p4Lay->addStretch();
        stack->addWidget(page4);

        insertBeforeStretch(stack, 1);

        // 底部导航栏：[上一步] [下一步] [完成]
        auto* stepBtnRow = new QWidget(panel->bodyWidget());
        auto* stepBtnLay = new QHBoxLayout(stepBtnRow);
        stepBtnLay->setContentsMargins(0, 4, 0, 0);
        stepBtnLay->setSpacing(4);
        auto* btnPrevStep = new QPushButton(QStringLiteral("上一步"), stepBtnRow);
        auto* btnNextStep = new QPushButton(QStringLiteral("下一步"), stepBtnRow);
        auto* btnFinish   = new QPushButton(QStringLiteral("完成"),   stepBtnRow);
        btnPrevStep->setToolTip(QStringLiteral("返回快速建模向导上一步"));
        btnNextStep->setToolTip(QStringLiteral("进入快速建模向导下一步"));
        btnFinish->setToolTip(QStringLiteral("完成并关闭快速建模向导面板"));
        btnPrevStep->setObjectName(QStringLiteral("mxWizardPrevStepBtn"));
        btnNextStep->setObjectName(QStringLiteral("mxWizardNextStepBtn"));
        MxMotionExt::styleMotionSecondaryButton(btnPrevStep);
        MxMotionExt::styleMotionPrimaryButton(btnNextStep);
        MxMotionExt::styleMotionSecondaryButton(btnFinish);
        stepBtnLay->addWidget(btnPrevStep, 1);
        stepBtnLay->addWidget(btnNextStep, 1);
        stepBtnLay->addWidget(btnFinish,   1);
        insertBeforeStretch(stepBtnRow);

        auto recognizedSeed = std::make_shared<MxMotionCore::MxNextMotionBridge::SmartJointPickSeed>();
        auto updatingBodyTbl = std::make_shared<bool>(false);

        auto populateKinematicReadout = [=] {
            kinReadoutTbl->setRowCount(0);
            if (!m_hasSolvedResult || m_lastResult.frames.empty())
                return;

            const bool useEndFrame = (cmbReadoutMode->currentIndex() == 1);
            const std::size_t nF = m_lastResult.frames.size();

            struct BodySeries
            {
                std::vector<double> t;
                std::vector<QVector3D> p;
                std::vector<QVector3D> v;
            };
            std::map<int, BodySeries> seriesByBody;
            for (const auto& fr : m_lastResult.frames)
            {
                for (const auto& bs : fr.bodies)
                {
                    auto& s = seriesByBody[bs.bodyId];
                    s.t.push_back(fr.seconds);
                    s.p.emplace_back(float(bs.positionMm[0]), float(bs.positionMm[1]), float(bs.positionMm[2]));
                    s.v.emplace_back(float(bs.velocityMmS[0]), float(bs.velocityMmS[1]), float(bs.velocityMmS[2]));
                }
            }

            // 柔性体节点质心补充
            for (const auto& fb : m_lastResult.flexBodies)
            {
                if (seriesByBody.count(fb.bodyId) > 0 || fb.nodePositions.empty() || fb.referenceNodes.size() < 3)
                    continue;
                auto& s = seriesByBody[fb.bodyId];
                const std::size_t nNodes = fb.referenceNodes.size() / 3;
                const std::size_t nFramesFlex = std::min(nF, fb.nodePositions.size());
                for (std::size_t fi = 0; fi < nFramesFlex; ++fi)
                {
                    const auto& np = fb.nodePositions[fi];
                    if (np.size() < 3) continue;
                    double cx = 0.0, cy = 0.0, cz = 0.0;
                    const std::size_t cnt = std::min(nNodes, np.size() / 3);
                    for (std::size_t k = 0; k < cnt; ++k)
                    {
                        cx += np[3 * k];
                        cy += np[3 * k + 1];
                        cz += np[3 * k + 2];
                    }
                    if (cnt > 0)
                    {
                        s.t.push_back(m_lastResult.frames[fi].seconds);
                        s.p.emplace_back(float(cx / cnt), float(cy / cnt), float(cz / cnt));
                    }
                }
                s.v.resize(s.p.size(), QVector3D(0, 0, 0));
                for (std::size_t fi = 0; fi < s.p.size(); ++fi)
                {
                    const std::size_t i0 = (fi > 0) ? (fi - 1) : 0;
                    const std::size_t i1 = std::min(s.p.size() - 1, fi + 1);
                    const double dt = s.t[i1] - s.t[i0];
                    if (dt > 1.0e-12)
                        s.v[fi] = (s.p[i1] - s.p[i0]) / float(dt);
                }
            }

            for (const auto& bv : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bo = bv.toObject();
                const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                const auto it = seriesByBody.find(bid);
                if (it == seriesByBody.end() || it->second.p.empty())
                    continue;

                const auto& s = it->second;
                const std::size_t m = s.p.size();
                double peakDisp = 0.0, peakVel = 0.0, peakAcc = 0.0;
                double endDisp = 0.0,  endVel = 0.0,  endAcc = 0.0;
                for (std::size_t i = 0; i < m; ++i)
                {
                    const double dMag = (s.p[i] - s.p.front()).length();
                    const double vMag = s.v[i].length();
                    double aMag = 0.0;
                    if (m >= 2)
                    {
                        const std::size_t i0 = (i > 0) ? (i - 1) : 0;
                        const std::size_t i1 = std::min(m - 1, i + 1);
                        const double dt = s.t[i1] - s.t[i0];
                        if (dt > 1.0e-12)
                            aMag = ((s.v[i1] - s.v[i0]) / float(dt)).length();
                    }
                    peakDisp = std::max(peakDisp, dMag);
                    peakVel  = std::max(peakVel,  vMag);
                    peakAcc  = std::max(peakAcc,  aMag);
                    if (i + 1 == m)
                    {
                        endDisp = dMag;
                        endVel  = vMag;
                        endAcc  = aMag;
                    }
                }

                const double showDisp = useEndFrame ? endDisp : peakDisp;
                const double showVel  = useEndFrame ? endVel  : peakVel;
                const double showAcc  = useEndFrame ? endAcc  : peakAcc;

                const int r = kinReadoutTbl->rowCount();
                kinReadoutTbl->insertRow(r);
                kinReadoutTbl->setItem(r, 0, new QTableWidgetItem(bo.value(QStringLiteral("name")).toString()));
                kinReadoutTbl->setItem(r, 1, new QTableWidgetItem(QString::number(showDisp, 'f', 2)));
                kinReadoutTbl->setItem(r, 2, new QTableWidgetItem(QString::number(showVel,  'f', 2)));
                kinReadoutTbl->setItem(r, 3, new QTableWidgetItem(QString::number(showAcc,  'f', 2)));
            }
        };

        auto refreshWizardUi = [=] {
            const int stepIdx = std::clamp(stack->currentIndex(), 0, 3);
            for (int i = 0; i < 4; ++i)
            {
                if (i == stepIdx)
                    MxMotionExt::styleMotionPrimaryButton(stepBtns[static_cast<std::size_t>(i)]);
                else
                    MxMotionExt::styleMotionSecondaryButton(stepBtns[static_cast<std::size_t>(i)]);
            }

            const auto bodiesArr   = m_motionDoc.collection(QStringLiteral("bodies"));
            const auto jointsArr   = m_motionDoc.collection(QStringLiteral("joints"));
            const auto contactsArr = m_motionDoc.collection(QStringLiteral("contacts"));
            lblSummary->setText(QStringLiteral("刚体 %1 | 运动副 %2 | 接触 %3")
                .arg(bodiesArr.size()).arg(jointsArr.size()).arg(contactsArr.size()));

            btnPrevStep->setEnabled(stepIdx > 0);
            btnNextStep->setEnabled(stepIdx < 3);

            // 同步步骤 ① 刚体勾选表
            *updatingBodyTbl = true;
            tblBodies->setRowCount(bodiesArr.size());
            for (int i = 0; i < bodiesArr.size(); ++i)
            {
                const QJsonObject bo = bodiesArr[i].toObject();
                const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                auto* itName = new QTableWidgetItem(bo.value(QStringLiteral("name")).toString());
                itName->setData(Qt::UserRole, bid);
                itName->setFlags(itName->flags() | Qt::ItemIsUserCheckable);
                itName->setCheckState(bo.value(QStringLiteral("isFixed")).toBool(false) ? Qt::Checked : Qt::Unchecked);
                tblBodies->setItem(i, 0, itName);
                tblBodies->setItem(i, 1, new QTableWidgetItem(QString::number(bo.value(QStringLiteral("mass")).toDouble(1.0), 'g', 4)));
                const int nParts = m_motionDoc.bodyPartBindings.value(bid).size();
                const QString matTxt = bo.value(QStringLiteral("materialName")).toString(
                    nParts > 0 ? QStringLiteral("结构钢 · %1件").arg(nParts) : QStringLiteral("结构钢"));
                tblBodies->setItem(i, 2, new QTableWidgetItem(matTxt));
            }
            *updatingBodyTbl = false;

            // 同步步骤 ② 动作体 / 基本体拾取器候选列表
            cmbJointActBody->refreshCandidates();
            cmbJointBasBody->refreshCandidates();

            if (stepIdx == 1)
                facePicker->activatePick();
            else
                facePicker->deactivatePick();

            populateKinematicReadout();
        };

        auto setWizardStep = [=](int targetStep) {
            const int clamped = std::clamp(targetStep, 0, 3);
            stack->setCurrentIndex(clamped);
            clearPanelTransientHighlights();
            refreshWizardUi();
        };

        for (int i = 0; i < 4; ++i)
        {
            connect(stepBtns[static_cast<std::size_t>(i)], &QPushButton::clicked, panel, [=] {
                setWizardStep(i);
            });
        }
        connect(btnPrevStep, &QPushButton::clicked, panel, [=] {
            setWizardStep(stack->currentIndex() - 1);
        });
        connect(btnNextStep, &QPushButton::clicked, panel, [=] {
            setWizardStep(stack->currentIndex() + 1);
        });
        connect(btnFinish, &QPushButton::clicked, panel, [=] {
            clearPanelTransientHighlights();
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        // --- 步骤 ① 事件绑定 ---
        connect(btnImpJson, &QPushButton::clicked, panel, [=] {
            const QString path = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("导入多体运动模型或算例包"), QString(),
                QStringLiteral("多体运动工程与算例包 (*.motion.json *.mxmotion *.zip *.json)"));
            if (!path.isEmpty())
            {
                QString err;
                if (!importMotionModelFile(path, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导入失败"), err);
                refreshWizardUi();
            }
        });
        connect(btnJsonTpl, &QPushButton::clicked, panel, [this] {
            MxMotionExt::exportMotionJsonTemplatesInteractive(m_host.mainWindow);
        });
        connect(btnOpenBatch, &QPushButton::clicked, panel, [this] {
            openBodyBatchPanel();
        });
        connect(btnBuildBodies, &QPushButton::clicked, panel, [=] {
            const int created = createBodiesOneKey(cmbGroup->currentIndex() == 1);
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            bool mutated = false;
            const double overrideRho = (!chkInheritMat->isChecked() && leFallbackRho->value() > 0.0)
                ? leFallbackRho->value() : 0.0;
            for (const auto& bv : next.collection(QStringLiteral("bodies")))
            {
                QJsonObject bo = bv.toObject();
                const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                if (!chkAutoFixBase->isChecked() && bo.value(QStringLiteral("isFixed")).toBool(false))
                {
                    bo[QStringLiteral("isFixed")] = false;
                    mutated = true;
                }
                if (overrideRho > 0.0)
                {
                    std::vector<uint32_t> nids;
                    for (int pid : next.bodyPartBindings.value(bid))
                        if (pid > 0) nids.push_back(static_cast<uint32_t>(pid));
                    double massKg = 0.0;
                    QVector3D comMm;
                    std::array<double, 6> inertia{};
                    if (!nids.empty() && computeAssignedPartsMassProps(nids, massKg, comMm, inertia, overrideRho))
                    {
                        bo[QStringLiteral("mass")] = massKg;
                        bo[QStringLiteral("centerOfMass")] = makeVec3Json(comMm);
                        mutated = true;
                    }
                }
                if (mutated)
                    MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("bodies"), bo);
            }
            if (mutated)
                commitMotionDocument(std::move(next), QStringLiteral("向导更新刚体继承属性"));
            refreshWizardUi();
            if (created > 0)
                setWizardStep(1);
        });
        connect(tblBodies, &QTableWidget::itemChanged, panel, [=](QTableWidgetItem* it) {
            if (*updatingBodyTbl || !it || it->column() != 0)
                return;
            const int bid = it->data(Qt::UserRole).isValid() ? it->data(Qt::UserRole).toInt() : -1;
            QJsonObject bo = m_motionDoc.entity(QStringLiteral("bodies"), bid);
            if (!bo.isEmpty())
            {
                bo[QStringLiteral("isFixed")] = (it->checkState() == Qt::Checked);
                upsertMotionEntityLive(QStringLiteral("bodies"), bo, QStringLiteral("切换运动体固定状态"));
            }
        });
        connect(tblBodies, &QTableWidget::currentCellChanged, panel, [=](int curRow, int, int, int) {
            if (curRow >= 0 && tblBodies->item(curRow, 0))
                highlightDualBodiesInViewport(tblBodies->item(curRow, 0)->data(Qt::UserRole).isValid() ? tblBodies->item(curRow, 0)->data(Qt::UserRole).toInt() : -1, -1);
        });

        // --- 步骤 ② 事件绑定 ---
        connect(facePicker, &MxUi::MxTopoPickRowWidget::hitsChanged, panel, [=] {
            *recognizedSeed = {};
            const auto& hits = facePicker->hits();
            if (hits.empty() || !m_host.assemblyDoc)
            {
                lblFaceDetect->setText(QStringLiteral("未拾取特征面"));
                clearPanelTransientHighlights();
                return;
            }
            const auto seed0 = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                *m_host.assemblyDoc, m_motionDoc, hits.front());
            if (!seed0.valid)
            {
                lblFaceDetect->setText(QStringLiteral("未能解析所选几何面特征，请重新拾取圆柱面、球面或平面"));
                return;
            }
            *recognizedSeed = seed0;
            if (seed0.bodyId >= 0)
            {
                if (const int aIdx = cmbJointActBody->findData(seed0.bodyId); aIdx >= 0)
                    cmbJointActBody->setCurrentIndex(aIdx);
            }
            int basBid = comboInt(cmbJointBasBody, -1);
            if (hits.size() >= 2)
            {
                const auto seed1 = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                    *m_host.assemblyDoc, m_motionDoc, hits[1]);
                if (seed1.valid && seed1.bodyId >= 0 && seed1.bodyId != seed0.bodyId)
                {
                    basBid = seed1.bodyId;
                    if (const int bIdx = cmbJointBasBody->findData(basBid); bIdx >= 0)
                        cmbJointBasBody->setCurrentIndex(bIdx);
                }
            }
            lblFaceDetect->setText(seed0.summary.isEmpty()
                ? QStringLiteral("已识别特征：原点 %1, %2, %3 mm | 轴向 %4, %5, %6")
                      .arg(seed0.originMm.x(), 0, 'f', 2).arg(seed0.originMm.y(), 0, 'f', 2).arg(seed0.originMm.z(), 0, 'f', 2)
                      .arg(seed0.axisDir.x(), 0, 'f', 2).arg(seed0.axisDir.y(), 0, 'f', 2).arg(seed0.axisDir.z(), 0, 'f', 2)
                : seed0.summary);
            highlightDualBodiesInViewport(comboInt(cmbJointActBody, -1), basBid);
            setPanelTransientMarkers(
                {{seed0.originMm, QColor(255, 128, 0), 4.6f}},
                {{seed0.originMm, seed0.originMm + seed0.axisDir.normalized() * 32.0f, QColor(0, 128, 0), true}});
        });
        connect(btnFeatureJoint, &QPushButton::clicked, panel, [=] {
            const int actId = comboInt(cmbJointActBody, -1);
            const int basId = comboInt(cmbJointBasBody, -1);
            if (actId < 0 || actId == basId)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("快捷建副校验"),
                    QStringLiteral("请选择有效的动作体，且动作体与基本体不能相同。"));
                return;
            }
            const QString jt = cmbJointType->currentData().toString();
            const int jid = createDefaultEntity(QStringLiteral("joints"), jt, false);
            if (jid >= 0)
            {
                QJsonObject jRow = m_motionDoc.entity(QStringLiteral("joints"), jid);
                jRow[QStringLiteral("actionBodyId")] = actId;
                jRow[QStringLiteral("baseBodyId")]   = basId;
                if (recognizedSeed->valid)
                {
                    jRow[QStringLiteral("origin")] = makeVec3Json(recognizedSeed->originMm);
                    jRow[QStringLiteral("axis")]   = makeVec3Json(recognizedSeed->axisDir);
                }
                upsertMotionEntityLive(QStringLiteral("joints"), jRow, QStringLiteral("向导按识别特征创建运动副"));
                facePicker->clearHits(false);
                refreshWizardUi();
            }
        });
        connect(btnAutoJoints, &QPushButton::clicked, panel, [=] {
            createCoaxialJointsOneKey(cmbJointType->currentData().toString());
            refreshWizardUi();
        });
        connect(btnFullJointPanel, &QPushButton::clicked, panel, [=] {
            createDefaultEntity(QStringLiteral("joints"), cmbJointType->currentData().toString(), true);
        });

        // --- 步骤 ③ 近邻接触对搜索与批量创建 ---
        auto updatingCandTbl = std::make_shared<bool>(false);
        auto refreshCandidateSummary = [=] {
            int checkedCnt = 0;
            for (const auto& c : *contactCandidates)
                if (c.checked && !c.alreadyExists) ++checkedCnt;
            lblContactStatus->setText(QStringLiteral("共检出 %1 对候选，当前已勾选 %2 对待新建接触")
                .arg(contactCandidates->size()).arg(checkedCnt));
            btnCreateCheckedCnt->setEnabled(checkedCnt > 0);
        };

        connect(btnSearchContacts, &QPushButton::clicked, panel, [=] {
            contactCandidates->clear();
            tblCandidates->setRowCount(0);
            const double gapLimit = std::max(0.0, leContactGap->value());

            std::set<std::pair<int, int>> jointedPairs;
            if (chkSkipJointed->isChecked())
            {
                for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
                {
                    const QJsonObject jo = jv.toObject();
                    const int a = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    const int b = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                    if (a >= 0 && b >= 0 && a != b)
                        jointedPairs.insert(std::minmax(a, b));
                }
            }
            std::set<std::pair<int, int>> existingContacts;
            for (const auto& cv : m_motionDoc.collection(QStringLiteral("contacts")))
            {
                const QJsonObject co = cv.toObject();
                const int a = co.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int b = co.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (a >= 0 && b >= 0 && a != b)
                    existingContacts.insert(std::minmax(a, b));
            }

            struct BodySampleBox
            {
                int id = -1;
                QString name;
                bool fixed = false;
                MxGeo::BBox3D box;
                std::vector<QVector3D> pts;
            };
            std::vector<BodySampleBox> bodyInfos;
            for (const auto& bv : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bo = bv.toObject();
                BodySampleBox bi;
                bi.id    = bo.value(QStringLiteral("id")).toInt(-1);
                bi.name  = bo.value(QStringLiteral("name")).toString();
                bi.fixed = bo.value(QStringLiteral("isFixed")).toBool(false);
                if (m_host.assemblyDoc)
                {
                    for (int pid : m_motionDoc.bodyPartBindings.value(bi.id))
                    {
                        if (pid <= 0) continue;
                        const uint32_t nid = static_cast<uint32_t>(pid);
                        const auto* nd = m_host.assemblyDoc->node(nid);
                        const auto* proto = nd ? m_host.assemblyDoc->prototype(nd->protoId) : nullptr;
                        if (!nd || nd->isSubAssembly || !proto) continue;
                        const QMatrix4x4 wm = m_host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f);
                        if (proto->localBounds.isValid())
                            bi.box.expandBox(proto->localBounds, wm);
                        if (!proto->triVertices.empty())
                        {
                            const std::size_t step = std::max<std::size_t>(1, proto->triVertices.size() / 90);
                            for (std::size_t k = 0; k < proto->triVertices.size(); k += step)
                            {
                                const auto& v = proto->triVertices[k];
                                bi.pts.push_back(wm.map(QVector3D(v.px, v.py, v.pz)));
                            }
                        }
                    }
                }
                if (bi.pts.empty())
                {
                    const QVector3D c = readVec3Json(bo.value(QStringLiteral("centerOfMass")));
                    bi.pts.push_back(c);
                    bi.box.expand(c);
                }
                bodyInfos.push_back(std::move(bi));
            }

            for (std::size_t i = 0; i < bodyInfos.size(); ++i)
            {
                for (std::size_t j = i + 1; j < bodyInfos.size(); ++j)
                {
                    const auto& A = bodyInfos[i];
                    const auto& B = bodyInfos[j];
                    if (A.fixed && B.fixed)
                        continue;
                    if (jointedPairs.count(std::minmax(A.id, B.id)) > 0)
                        continue;

                    double minGap = std::numeric_limits<double>::infinity();
                    QVector3D bestA = A.pts.front(), bestB = B.pts.front();
                    if (A.box.isValid() && B.box.isValid())
                    {
                        const float dx = std::max({0.0f, A.box.minPt.x() - B.box.maxPt.x(), B.box.minPt.x() - A.box.maxPt.x()});
                        const float dy = std::max({0.0f, A.box.minPt.y() - B.box.maxPt.y(), B.box.minPt.y() - A.box.maxPt.y()});
                        const float dz = std::max({0.0f, A.box.minPt.z() - B.box.maxPt.z(), B.box.minPt.z() - A.box.maxPt.z()});
                        if (std::sqrt(double(dx)*dx + double(dy)*dy + double(dz)*dz) > gapLimit + 2.0)
                            continue;
                    }
                    for (const QVector3D& pa : A.pts)
                    {
                        for (const QVector3D& pb : B.pts)
                        {
                            const double d = (pa - pb).length();
                            if (d < minGap)
                            {
                                minGap = d;
                                bestA = pa;
                                bestB = pb;
                            }
                        }
                    }
                    if (minGap <= gapLimit)
                    {
                        const int actId = A.fixed ? B.id : A.id;
                        const int basId = A.fixed ? A.id : B.id;
                        const bool exists = existingContacts.count(std::minmax(actId, basId)) > 0;
                        contactCandidates->push_back({actId, basId, minGap, !exists, exists,
                                                      A.fixed ? bestB : bestA, A.fixed ? bestA : bestB});
                    }
                }
            }

            *updatingCandTbl = true;
            tblCandidates->setRowCount(static_cast<int>(contactCandidates->size()));
            for (int r = 0; r < static_cast<int>(contactCandidates->size()); ++r)
            {
                const auto& c = (*contactCandidates)[static_cast<std::size_t>(r)];
                const QString actName = m_motionDoc.entity(QStringLiteral("bodies"), c.actionBodyId).value(QStringLiteral("name")).toString();
                const QString basName = m_motionDoc.entity(QStringLiteral("bodies"), c.baseBodyId).value(QStringLiteral("name")).toString();
                auto* itAct = new QTableWidgetItem(c.alreadyExists ? (actName + QStringLiteral(" [已建]")) : actName);
                itAct->setFlags(itAct->flags() | Qt::ItemIsUserCheckable);
                itAct->setCheckState(c.checked ? Qt::Checked : Qt::Unchecked);
                tblCandidates->setItem(r, 0, itAct);
                tblCandidates->setItem(r, 1, new QTableWidgetItem(basName));
                tblCandidates->setItem(r, 2, new QTableWidgetItem(QString::number(c.gapMm, 'f', 2)));
            }
            *updatingCandTbl = false;
            refreshCandidateSummary();
        });

        connect(tblCandidates, &QTableWidget::itemChanged, panel, [=](QTableWidgetItem* it) {
            if (*updatingCandTbl || !it || it->column() != 0)
                return;
            const int r = it->row();
            if (r >= 0 && static_cast<std::size_t>(r) < contactCandidates->size())
            {
                auto& c = (*contactCandidates)[static_cast<std::size_t>(r)];
                if (c.alreadyExists)
                {
                    QSignalBlocker b(tblCandidates);
                    it->setCheckState(Qt::Unchecked);
                    c.checked = false;
                }
                else
                {
                    c.checked = (it->checkState() == Qt::Checked);
                }
                refreshCandidateSummary();
            }
        });
        connect(tblCandidates, &QTableWidget::currentCellChanged, panel, [=](int curRow, int, int, int) {
            if (curRow >= 0 && static_cast<std::size_t>(curRow) < contactCandidates->size())
            {
                const auto& c = (*contactCandidates)[static_cast<std::size_t>(curRow)];
                highlightDualBodiesInViewport(c.actionBodyId, c.baseBodyId);
                setPanelTransientMarkers({{c.ptA, QColor(255, 128, 0), 4.6f},
                                          {c.ptB, QColor(255, 0, 255), 4.6f}});
            }
        });
        connect(btnCntAll, &QPushButton::clicked, panel, [=] {
            *updatingCandTbl = true;
            for (std::size_t i = 0; i < contactCandidates->size(); ++i)
            {
                if ((*contactCandidates)[i].alreadyExists) continue;
                (*contactCandidates)[i].checked = true;
                if (auto* it = tblCandidates->item(static_cast<int>(i), 0)) it->setCheckState(Qt::Checked);
            }
            *updatingCandTbl = false;
            refreshCandidateSummary();
        });
        connect(btnCntInv, &QPushButton::clicked, panel, [=] {
            *updatingCandTbl = true;
            for (std::size_t i = 0; i < contactCandidates->size(); ++i)
            {
                if ((*contactCandidates)[i].alreadyExists) continue;
                (*contactCandidates)[i].checked = !(*contactCandidates)[i].checked;
                if (auto* it = tblCandidates->item(static_cast<int>(i), 0))
                    it->setCheckState((*contactCandidates)[i].checked ? Qt::Checked : Qt::Unchecked);
            }
            *updatingCandTbl = false;
            refreshCandidateSummary();
        });
        connect(btnCntClear, &QPushButton::clicked, panel, [=] {
            *updatingCandTbl = true;
            for (std::size_t i = 0; i < contactCandidates->size(); ++i)
            {
                (*contactCandidates)[i].checked = false;
                if (auto* it = tblCandidates->item(static_cast<int>(i), 0)) it->setCheckState(Qt::Unchecked);
            }
            *updatingCandTbl = false;
            refreshCandidateSummary();
        });
        connect(btnCreateCheckedCnt, &QPushButton::clicked, panel, [=] {
            struct MatPreset { double k, c, muS, muD; };
            static const MatPreset kPresets[4] = {
                {100000.0, 50.0, 0.20, 0.15}, // 钢-钢干摩擦
                {100000.0, 80.0, 0.08, 0.05}, // 钢-钢润滑
                {50000.0,  40.0, 0.25, 0.18}, // 铝合金
                {800.0,    15.0, 0.65, 0.50}  // 橡胶缓冲
            };
            const MatPreset& mp = kPresets[std::clamp(cmbCntPreset->currentIndex(), 0, 3)];
            int created = 0;
            for (auto& cand : *contactCandidates)
            {
                if (!cand.checked || cand.alreadyExists)
                    continue;
                const int cid = createDefaultEntity(QStringLiteral("contacts"), QString(), false);
                if (cid >= 0)
                {
                    QJsonObject cRow = m_motionDoc.entity(QStringLiteral("contacts"), cid);
                    cRow[QStringLiteral("actionBodyId")]    = cand.actionBodyId;
                    cRow[QStringLiteral("baseBodyId")]      = cand.baseBodyId;
                    cRow[QStringLiteral("stiffness")]       = mp.k;
                    cRow[QStringLiteral("materialDamping")] = mp.c;
                    cRow[QStringLiteral("staticFriction")]  = mp.muS;
                    cRow[QStringLiteral("dynamicFriction")] = mp.muD;
                    upsertMotionEntityLive(QStringLiteral("contacts"), cRow, QStringLiteral("向导批量创建接触对"));
                    cand.alreadyExists = true;
                    cand.checked = false;
                    ++created;
                }
            }
            lblContactStatus->setText(QStringLiteral("已按所选材料配对创建 %1 对三维接触").arg(created));
            refreshWizardUi();
        });
        connect(btnOpenBatchContact, &QPushButton::clicked, panel, [this] { openContactBatchPanel(); });

        // --- 步骤 ④ 求解与响应表事件绑定 ---
        connect(cmbReadoutMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            populateKinematicReadout();
        });
        connect(btnWizSolve, &QPushButton::clicked, panel, [=] {
            if (!m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
            {
                QJsonObject sRow = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject();
                sRow[QStringLiteral("endTime")]  = std::max(0.01, leWizEnd->value());
                sRow[QStringLiteral("stepSize")] = std::max(1.0e-4, leWizStep->value());
                const int gChoice = cmbWizGrav->currentData().toInt();
                if (gChoice == 1)      sRow[QStringLiteral("gravity")] = makeVec3Json(0.0, -9806.65, 0.0);
                else if (gChoice == 2) sRow[QStringLiteral("gravity")] = makeVec3Json(0.0, 0.0, 0.0);
                else                   sRow[QStringLiteral("gravity")] = makeVec3Json(0.0, 0.0, -9806.65);
                upsertMotionEntityLive(QStringLiteral("scenarios"), sRow);
            }
            QString err;
            if (!runSolveScenario(-1, &err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("求解提示"), err);
            refreshWizardUi();
        });
        connect(btnGoAnim,  &QPushButton::clicked, panel, [this] { openAnimationAndContourPanel(false); });
        connect(btnGoCurve, &QPushButton::clicked, panel, [this] { showCurvePlotDock(false); });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
        });

        refreshWizardUi();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 真实表面三角网格对最小距离与穿透干涉深度扫描 + 三维最近点向量叠加
    // =========================================================================
    void MxMotionWorkbench::setClearanceClosestSegmentOverlay(bool visible,
                                                              const QVector3D& ptA,
                                                              const QVector3D& ptB,
                                                              double signedDistMm)
    {
        m_clearanceOverlayVisible = visible;
        m_clearancePtA = ptA;
        m_clearancePtB = ptB;
        m_clearanceSignedDistMm = signedDistMm;
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::applyClearanceLayeredOpacity(bool enabled, int bodyAId, int bodyBId)
    {
        if (!m_host.postRenderState)
            return;
        auto& overrides = m_host.postRenderState->postNodeOpacityOverrides;
        overrides.clear();
        if (!enabled || !m_host.assemblyDoc)
        {
            MxRender::MxBgfxContext::instance().requestFrame();
            return;
        }

        std::unordered_set<uint32_t> nodesA;
        std::unordered_set<uint32_t> nodesB;
        if (bodyAId >= 0)
        {
            for (int pid : m_motionDoc.bodyPartBindings.value(bodyAId))
                if (pid > 0) nodesA.insert(static_cast<uint32_t>(pid));
        }
        if (bodyBId >= 0)
        {
            for (int pid : m_motionDoc.bodyPartBindings.value(bodyBId))
                if (pid > 0) nodesB.insert(static_cast<uint32_t>(pid));
        }

        // 无损分层透视：冲突双方保留 45%~48% 实体半透明与 CAD 棱线，外围非冲突遮挡件虚化至 16%
        for (const auto& n : m_host.assemblyDoc->nodes())
        {
            if (n.isSubAssembly || n.protoId == 0 || !m_host.assemblyDoc->isNodeEffectivelyVisible(n.nodeId))
                continue;
            if (nodesA.count(n.nodeId) > 0)
                overrides[n.nodeId] = 0.45f;
            else if (nodesB.count(n.nodeId) > 0)
                overrides[n.nodeId] = 0.48f;
            else
                overrides[n.nodeId] = 0.16f;
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::setClearanceVisualOverlay(const MxRender::ClearanceVisualOverlay& overlay)
    {
        if (!m_host.postRenderState)
            return;
        m_host.postRenderState->clearanceOverlay = overlay;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::clearClearanceVisualOverlays()
    {
        if (m_host.primaryViewport)
            m_host.primaryViewport->cancelCameraAnimation();
        if (m_host.postRenderState)
        {
            m_host.postRenderState->postNodeOpacityOverrides.clear();
            m_host.postRenderState->clearanceOverlay.clear();
        }
        m_clearanceOverlayVisible = false;
        syncViewportSymbolsAndPostFrame();
    }

    namespace
    {
        struct BodySurfaceSampleCloud
        {
            int bodyId = -1;
            QVector3D initCom{0, 0, 0};
            std::vector<QVector3D> ptsWorld0;
            std::vector<QVector3D> nrmsWorld0;
            float boundRadius = 0.0f;
        };

        QVector3D closestPointOnTriangle3D(const QVector3D& p,
                                           const QVector3D& a,
                                           const QVector3D& b,
                                           const QVector3D& c)
        {
            const QVector3D ab = b - a;
            const QVector3D ac = c - a;
            const QVector3D ap = p - a;
            const float d1 = QVector3D::dotProduct(ab, ap);
            const float d2 = QVector3D::dotProduct(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f) return a;

            const QVector3D bp = p - b;
            const float d3 = QVector3D::dotProduct(ab, bp);
            const float d4 = QVector3D::dotProduct(ac, bp);
            if (d3 >= 0.0f && d4 <= d3) return b;

            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
                return a + (d1 / (d1 - d3)) * ab;

            const QVector3D cp = p - c;
            const float d5 = QVector3D::dotProduct(ab, cp);
            const float d6 = QVector3D::dotProduct(ac, cp);
            if (d6 >= 0.0f && d5 <= d6) return c;

            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
                return a + (d2 / (d2 - d6)) * ac;

            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
                return b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b);

            const float denom = 1.0f / std::max(1.0e-12f, va + vb + vc);
            const float v = vb * denom;
            const float w = vc * denom;
            return a + ab * v + ac * w;
        }
        struct ClearanceFrameSampleDetail
        {
            int frameIdx = 0;
            double timeSec = 0.0;
            double signedDistMm = 0.0;
            double penetrationMm = 0.0;
            double proxyVolumeMm3 = 0.0;
            int bodyAId = -1;
            int bodyBId = -1;
            QVector3D worldPtA{0.0f, 0.0f, 0.0f};
            QVector3D worldPtB{0.0f, 0.0f, 0.0f};
        };

        SurfaceClearanceSummary evaluateClearanceSeriesDetailed(
            const MotionOcc::RigidResult& solvedResult,
            const MotionOcc::NativeMotionDocument& motionDoc,
            const HostWorkspaceBindings& host,
            const std::vector<int>& groupABodyIds,
            const std::vector<int>& groupBBodyIds,
            int frameStride,
            bool exactSurfaceProximity,
            std::vector<ClearanceFrameSampleDetail>* outFrameSamples,
            const std::function<void(int)>& onProgress = {},
            const std::atomic<bool>* cancelFlag = nullptr)
        {
            if (outFrameSamples)
                outFrameSamples->clear();

            SurfaceClearanceSummary sum;
            if (solvedResult.frames.empty() || groupABodyIds.empty() || groupBBodyIds.empty())
                return sum;

            const int stride = std::max(1, frameStride);
            std::map<int, QVector3D> initPosMap;
            std::map<int, QQuaternion> initRotMap;
            for (const auto& bs : solvedResult.frames.front().bodies)
            {
                initPosMap[bs.bodyId] = QVector3D(float(bs.positionMm[0]), float(bs.positionMm[1]), float(bs.positionMm[2]));
                QQuaternion q0(float(bs.rotation[0]), float(bs.rotation[1]), float(bs.rotation[2]), float(bs.rotation[3]));
                if (q0.lengthSquared() < 1.0e-6f) q0 = QQuaternion();
                q0.normalize();
                initRotMap[bs.bodyId] = q0;
            }

            static constexpr int kGridDim = 12;
            struct TriWorld0 { QVector3D a, b, c, normal; };
            struct BodyMeshCache
            {
                int bodyId = -1;
                QVector3D pos0{0, 0, 0};
                QQuaternion rot0;
                QVector3D bmin0{ 1.0e9f,  1.0e9f,  1.0e9f};
                QVector3D bmax0{-1.0e9f, -1.0e9f, -1.0e9f};
                QVector3D invCell{1.0f, 1.0f, 1.0f};
                bool hasValidBounds = false;
                std::vector<QVector3D> samplePts;
                std::vector<QVector3D> sampleNrms;
                std::vector<TriWorld0> sampleTris;
                std::vector<TriWorld0> fullTris;
                std::vector<std::vector<uint32_t>> gridCells;
                std::vector<std::vector<uint32_t>> yzRayCols;
            };

            auto expandBounds = [](BodyMeshCache& bc, const QVector3D& p) {
                bc.bmin0.setX(std::min(bc.bmin0.x(), p.x()));
                bc.bmin0.setY(std::min(bc.bmin0.y(), p.y()));
                bc.bmin0.setZ(std::min(bc.bmin0.z(), p.z()));
                bc.bmax0.setX(std::max(bc.bmax0.x(), p.x()));
                bc.bmax0.setY(std::max(bc.bmax0.y(), p.y()));
                bc.bmax0.setZ(std::max(bc.bmax0.z(), p.z()));
                bc.hasValidBounds = true;
            };

            auto buildBodyCache = [&](int bid) -> BodyMeshCache {
                BodyMeshCache bc;
                bc.bodyId = bid;
                const QJsonObject bo = motionDoc.entity(QStringLiteral("bodies"), bid);
                bc.pos0 = initPosMap.count(bid) ? initPosMap[bid] : readVec3Json(bo.value(QStringLiteral("centerOfMass")));
                bc.rot0 = initRotMap.count(bid) ? initRotMap[bid] : QQuaternion();

                if (host.assemblyDoc)
                {
                    std::vector<TriWorld0> allTris;
                    for (int pid : motionDoc.bodyPartBindings.value(bid))
                    {
                        if (pid <= 0) continue;
                        const auto* nd = host.assemblyDoc->node(static_cast<uint32_t>(pid));
                        if (!nd || nd->isSubAssembly) continue;
                        const QMatrix4x4 wm = host.assemblyDoc->effectiveWorldMatrix(nd->nodeId, 0.0f);
                        const auto* pmPtr = host.resolveNodeMesh(nd->nodeId, nd->protoId);
                        if (pmPtr && !pmPtr->tris.empty())
                        {
                            const auto& pm = *pmPtr;
                            for (const auto& t : pm.tris)
                            {
                                const auto* n0 = pm.nodeById(t.nodes[0]);
                                const auto* n1 = pm.nodeById(t.nodes[1]);
                                const auto* n2 = pm.nodeById(t.nodes[2]);
                                if (!n0 || !n1 || !n2) continue;
                                const QVector3D a = wm.map(n0->pos);
                                const QVector3D b = wm.map(n1->pos);
                                const QVector3D c = wm.map(n2->pos);
                                QVector3D fn = QVector3D::crossProduct(b - a, c - a);
                                if (fn.lengthSquared() < 1.0e-10f) continue;
                                fn.normalize();
                                allTris.push_back({a, b, c, fn});
                            }
                        }
                        else if (const auto* proto = host.assemblyDoc->prototype(nd->protoId))
                        {
                            if (proto->triIndices.size() >= 3 && !proto->triVertices.empty())
                            {
                                for (std::size_t k = 0; k + 2 < proto->triIndices.size(); k += 3)
                                {
                                    const uint32_t i0 = proto->triIndices[k];
                                    const uint32_t i1 = proto->triIndices[k + 1];
                                    const uint32_t i2 = proto->triIndices[k + 2];
                                    if (i0 >= proto->triVertices.size() || i1 >= proto->triVertices.size() || i2 >= proto->triVertices.size())
                                        continue;
                                    const auto& v0 = proto->triVertices[i0];
                                    const auto& v1 = proto->triVertices[i1];
                                    const auto& v2 = proto->triVertices[i2];
                                    const QVector3D a = wm.map(QVector3D(v0.px, v0.py, v0.pz));
                                    const QVector3D b = wm.map(QVector3D(v1.px, v1.py, v1.pz));
                                    const QVector3D c = wm.map(QVector3D(v2.px, v2.py, v2.pz));
                                    QVector3D fn = QVector3D::crossProduct(b - a, c - a);
                                    if (fn.lengthSquared() < 1.0e-10f) continue;
                                    fn.normalize();
                                    allTris.push_back({a, b, c, fn});
                                }
                            }
                            else if (proto->localBounds.isValid())
                            {
                                const QVector3D bmin = wm.map(proto->localBounds.minPt);
                                const QVector3D bmax = wm.map(proto->localBounds.maxPt);
                                const QVector3D ctr = 0.5f * (bmin + bmax);
                                const QVector3D half = 0.5f * (bmax - bmin);
                                for (int sx : {-1, 1})
                                    for (int sy : {-1, 1})
                                        for (int sz : {-1, 1})
                                        {
                                            const QVector3D corner(ctr.x() + sx * half.x(), ctr.y() + sy * half.y(), ctr.z() + sz * half.z());
                                            bc.samplePts.push_back(corner);
                                            bc.sampleNrms.push_back((corner - ctr).normalized());
                                        }
                            }
                        }
                    }
                    if (!allTris.empty())
                    {
                        for (const auto& tr : allTris)
                        {
                            expandBounds(bc, tr.a);
                            expandBounds(bc, tr.b);
                            expandBounds(bc, tr.c);
                        }
                        if (exactSurfaceProximity)
                        {
                            bc.fullTris = allTris;
                            const float sx = std::max(1.0e-3f, bc.bmax0.x() - bc.bmin0.x());
                            const float sy = std::max(1.0e-3f, bc.bmax0.y() - bc.bmin0.y());
                            const float sz = std::max(1.0e-3f, bc.bmax0.z() - bc.bmin0.z());
                            bc.invCell = QVector3D(float(kGridDim) / sx, float(kGridDim) / sy, float(kGridDim) / sz);
                            bc.gridCells.assign(kGridDim * kGridDim * kGridDim, {});
                            bc.yzRayCols.assign(kGridDim * kGridDim, {});
                            auto clampCell = [](float v) -> int {
                                return std::clamp(static_cast<int>(v), 0, kGridDim - 1);
                            };
                            for (uint32_t ti = 0; ti < static_cast<uint32_t>(bc.fullTris.size()); ++ti)
                            {
                                const auto& tr = bc.fullTris[ti];
                                const float minX = std::min({tr.a.x(), tr.b.x(), tr.c.x()});
                                const float maxX = std::max({tr.a.x(), tr.b.x(), tr.c.x()});
                                const float minY = std::min({tr.a.y(), tr.b.y(), tr.c.y()});
                                const float maxY = std::max({tr.a.y(), tr.b.y(), tr.c.y()});
                                const float minZ = std::min({tr.a.z(), tr.b.z(), tr.c.z()});
                                const float maxZ = std::max({tr.a.z(), tr.b.z(), tr.c.z()});
                                const int ix0 = clampCell((minX - bc.bmin0.x()) * bc.invCell.x());
                                const int ix1 = clampCell((maxX - bc.bmin0.x()) * bc.invCell.x());
                                const int iy0 = clampCell((minY - bc.bmin0.y()) * bc.invCell.y());
                                const int iy1 = clampCell((maxY - bc.bmin0.y()) * bc.invCell.y());
                                const int iz0 = clampCell((minZ - bc.bmin0.z()) * bc.invCell.z());
                                const int iz1 = clampCell((maxZ - bc.bmin0.z()) * bc.invCell.z());
                                for (int iz = iz0; iz <= iz1; ++iz)
                                {
                                    for (int iy = iy0; iy <= iy1; ++iy)
                                    {
                                        bc.yzRayCols[iz * kGridDim + iy].push_back(ti);
                                        for (int ix = ix0; ix <= ix1; ++ix)
                                            bc.gridCells[(iz * kGridDim + iy) * kGridDim + ix].push_back(ti);
                                    }
                                }
                            }
                        }

                        const std::size_t samplePtCap = exactSurfaceProximity ? 480 : 96;
                        const std::size_t triStep = std::max<std::size_t>(1, allTris.size() / samplePtCap);
                        for (std::size_t ti = 0; ti < allTris.size(); ti += triStep)
                        {
                            const auto& tr = allTris[ti];
                            bc.sampleTris.push_back(tr);
                            bc.samplePts.push_back((tr.a + tr.b + tr.c) / 3.0f);
                            bc.sampleNrms.push_back(tr.normal);
                            bc.samplePts.push_back(tr.a);
                            bc.sampleNrms.push_back(tr.normal);
                        }
                    }
                }
                if (bc.samplePts.empty())
                {
                    bc.samplePts.push_back(bc.pos0);
                    bc.sampleNrms.push_back(QVector3D(1, 0, 0));
                }
                return bc;
            };

            std::vector<BodyMeshCache> cachesA, cachesB;
            for (int idA : groupABodyIds) cachesA.push_back(buildBodyCache(idA));
            for (int idB : groupBBodyIds)
            {
                if (std::find(groupABodyIds.begin(), groupABodyIds.end(), idB) == groupABodyIds.end() ||
                    groupABodyIds.size() > 1 || groupBBodyIds.size() > 1)
                    cachesB.push_back(buildBodyCache(idB));
            }
            if (cachesA.empty() || cachesB.empty())
                return sum;

            // 构建采样帧索引序列：按步长采样并始终保证包含末帧
            std::vector<std::size_t> frameIndices;
            const std::size_t totalF = solvedResult.frames.size();
            for (std::size_t fi = 0; fi < totalF; fi += static_cast<std::size_t>(stride))
                frameIndices.push_back(fi);
            if (!frameIndices.empty() && frameIndices.back() + 1 < totalF)
                frameIndices.push_back(totalF - 1);

            double globalWorstSigned = std::numeric_limits<double>::infinity();
            for (std::size_t sampleOrdinal = 0; sampleOrdinal < frameIndices.size(); ++sampleOrdinal)
            {
                if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                    break;
                if (onProgress)
                {
                    onProgress(static_cast<int>(std::lround(
                        (static_cast<double>(sampleOrdinal + 1) / static_cast<double>(std::max<std::size_t>(1, frameIndices.size()))) * 100.0)));
                }
                const std::size_t fi = frameIndices[sampleOrdinal];
                const auto& fr = solvedResult.frames[fi];
                std::map<int, const MotionOcc::BodyState*> stateById;
                for (const auto& bs : fr.bodies)
                    stateById[bs.bodyId] = &bs;

                auto mapPt = [&](const BodyMeshCache& bc, const QVector3D& p0) -> QVector3D {
                    auto it = stateById.find(bc.bodyId);
                    if (it == stateById.end()) return p0;
                    const auto* bs = it->second;
                    QQuaternion q(float(bs->rotation[0]), float(bs->rotation[1]), float(bs->rotation[2]), float(bs->rotation[3]));
                    if (q.lengthSquared() < 1.0e-6f) q = QQuaternion();
                    q.normalize();
                    const QQuaternion dq = q * bc.rot0.conjugated();
                    const QVector3D curPos(float(bs->positionMm[0]), float(bs->positionMm[1]), float(bs->positionMm[2]));
                    return curPos + dq.rotatedVector(p0 - bc.pos0);
                };
                auto mapDir = [&](const BodyMeshCache& bc, const QVector3D& n0) -> QVector3D {
                    auto it = stateById.find(bc.bodyId);
                    if (it == stateById.end()) return n0;
                    const auto* bs = it->second;
                    QQuaternion q(float(bs->rotation[0]), float(bs->rotation[1]), float(bs->rotation[2]), float(bs->rotation[3]));
                    if (q.lengthSquared() < 1.0e-6f) q = QQuaternion();
                    q.normalize();
                    return (q * bc.rot0.conjugated()).rotatedVector(n0);
                };

                double frameBestSigned = std::numeric_limits<double>::infinity();
                double frameProxyVol = 0.0;
                QVector3D framePtA(0, 0, 0), framePtB(0, 0, 0);
                int frameBodyA = cachesA.front().bodyId;
                int frameBodyB = cachesB.front().bodyId;

                auto aabbOutsideDist = [](const QVector3D& p, const QVector3D& bmin, const QVector3D& bmax) -> double {
                    const double dx = (p.x() < bmin.x()) ? (bmin.x() - p.x()) : ((p.x() > bmax.x()) ? (p.x() - bmax.x()) : 0.0);
                    const double dy = (p.y() < bmin.y()) ? (bmin.y() - p.y()) : ((p.y() > bmax.y()) ? (p.y() - bmax.y()) : 0.0);
                    const double dz = (p.z() < bmin.z()) ? (bmin.z() - p.z()) : ((p.z() > bmax.z()) ? (p.z() - bmax.z()) : 0.0);
                    return std::sqrt(dx * dx + dy * dy + dz * dz);
                };

                // 闭合三角网格内点 +X 射线奇偶性判定（利用 YZ 空间分桶仅扫描单列三角面，微扰坐标规避边/顶点退化）
                auto isPointInsideClosedMesh0 = [](const QVector3D& p0, const BodyMeshCache& dstBody) -> bool {
                    if (dstBody.fullTris.empty() || dstBody.yzRayCols.empty())
                        return false;
                    const float px = p0.x();
                    const float py = p0.y() + 1.371e-4f;
                    const float pz = p0.z() + 2.713e-4f;
                    const int iy = std::clamp(static_cast<int>((py - dstBody.bmin0.y()) * dstBody.invCell.y()), 0, kGridDim - 1);
                    const int iz = std::clamp(static_cast<int>((pz - dstBody.bmin0.z()) * dstBody.invCell.z()), 0, kGridDim - 1);
                    const auto& col = dstBody.yzRayCols[iz * kGridDim + iy];
                    int hits = 0;
                    for (uint32_t ti : col)
                    {
                        const auto& tr = dstBody.fullTris[ti];
                        if (std::max({tr.a.x(), tr.b.x(), tr.c.x()}) <= px)
                            continue;
                        const float e1y = tr.b.y() - tr.a.y();
                        const float e1z = tr.b.z() - tr.a.z();
                        const float e2y = tr.c.y() - tr.a.y();
                        const float e2z = tr.c.z() - tr.a.z();
                        const float det = e1y * e2z - e1z * e2y;
                        if (std::abs(det) < 1.0e-9f)
                            continue;
                        const float invDet = 1.0f / det;
                        const float sy = py - tr.a.y();
                        const float sz = pz - tr.a.z();
                        const float u = (sy * e2z - sz * e2y) * invDet;
                        if (u < 0.0f || u > 1.0f)
                            continue;
                        const float v = (e1y * sz - e1z * sy) * invDet;
                        if (v < 0.0f || u + v > 1.0f)
                            continue;
                        const float hitX = tr.a.x() + u * (tr.b.x() - tr.a.x()) + v * (tr.c.x() - tr.a.x());
                        if (hitX - px > 1.0e-4f)
                            ++hits;
                    }
                    return (hits & 1) != 0;
                };

                auto mapWorldToRef0 = [&](const BodyMeshCache& bc, const QVector3D& pw) -> QVector3D {
                    auto it = stateById.find(bc.bodyId);
                    if (it == stateById.end()) return pw;
                    const auto* bs = it->second;
                    QQuaternion q(float(bs->rotation[0]), float(bs->rotation[1]), float(bs->rotation[2]), float(bs->rotation[3]));
                    if (q.lengthSquared() < 1.0e-6f) q = QQuaternion();
                    q.normalize();
                    const QQuaternion dqInv = (q * bc.rot0.conjugated()).conjugated();
                    const QVector3D curPos(float(bs->positionMm[0]), float(bs->positionMm[1]), float(bs->positionMm[2]));
                    return bc.pos0 + dqInv.rotatedVector(pw - curPos);
                };

                std::vector<uint32_t> triSeenStamp;
                uint32_t stampGen = 1;

                auto testPointsAgainstBody = [&](const BodyMeshCache& srcBody,
                                                 const BodyMeshCache& dstBody,
                                                 bool swapOrderInReport) {
                    const auto& dstTris = !dstBody.fullTris.empty() ? dstBody.fullTris : dstBody.sampleTris;
                    if (exactSurfaceProximity && !dstTris.empty())
                    {
                        if (triSeenStamp.size() < dstBody.fullTris.size())
                            triSeenStamp.assign(dstBody.fullTris.size(), 0);

                        for (const QVector3D& pSrc0 : srcBody.samplePts)
                        {
                            const QVector3D pw = mapPt(srcBody, pSrc0);
                            const QVector3D pInDst0 = mapWorldToRef0(dstBody, pw);
                            double boxOutDist = 0.0;
                            if (dstBody.hasValidBounds)
                            {
                                boxOutDist = aabbOutsideDist(pInDst0, dstBody.bmin0, dstBody.bmax0);
                                if (boxOutDist > 0.0 && boxOutDist >= frameBestSigned)
                                    continue;
                            }

                            double bestUnsigned = std::numeric_limits<double>::infinity();
                            QVector3D bestCp0(0, 0, 0);
                            for (const auto& tb : dstBody.sampleTris)
                            {
                                const QVector3D cp = closestPointOnTriangle3D(pInDst0, tb.a, tb.b, tb.c);
                                const double dist = (pInDst0 - cp).length();
                                if (dist < bestUnsigned)
                                {
                                    bestUnsigned = dist;
                                    bestCp0 = cp;
                                }
                            }

                            if (boxOutDist < 15.0 && bestUnsigned < 18.0 && !dstBody.gridCells.empty())
                            {
                                ++stampGen;
                                if (stampGen == 0)
                                {
                                    std::fill(triSeenStamp.begin(), triSeenStamp.end(), 0);
                                    stampGen = 1;
                                }
                                const float r = static_cast<float>(bestUnsigned) + 1.0e-3f;
                                const int ix0 = std::clamp(static_cast<int>((pInDst0.x() - r - dstBody.bmin0.x()) * dstBody.invCell.x()), 0, kGridDim - 1);
                                const int ix1 = std::clamp(static_cast<int>((pInDst0.x() + r - dstBody.bmin0.x()) * dstBody.invCell.x()), 0, kGridDim - 1);
                                const int iy0 = std::clamp(static_cast<int>((pInDst0.y() - r - dstBody.bmin0.y()) * dstBody.invCell.y()), 0, kGridDim - 1);
                                const int iy1 = std::clamp(static_cast<int>((pInDst0.y() + r - dstBody.bmin0.y()) * dstBody.invCell.y()), 0, kGridDim - 1);
                                const int iz0 = std::clamp(static_cast<int>((pInDst0.z() - r - dstBody.bmin0.z()) * dstBody.invCell.z()), 0, kGridDim - 1);
                                const int iz1 = std::clamp(static_cast<int>((pInDst0.z() + r - dstBody.bmin0.z()) * dstBody.invCell.z()), 0, kGridDim - 1);
                                for (int iz = iz0; iz <= iz1; ++iz)
                                {
                                    for (int iy = iy0; iy <= iy1; ++iy)
                                    {
                                        for (int ix = ix0; ix <= ix1; ++ix)
                                        {
                                            for (uint32_t ti : dstBody.gridCells[(iz * kGridDim + iy) * kGridDim + ix])
                                            {
                                                if (triSeenStamp[ti] == stampGen)
                                                    continue;
                                                triSeenStamp[ti] = stampGen;
                                                const auto& tb = dstBody.fullTris[ti];
                                                const QVector3D cp = closestPointOnTriangle3D(pInDst0, tb.a, tb.b, tb.c);
                                                const double dist = (pInDst0 - cp).length();
                                                if (dist < bestUnsigned)
                                                {
                                                    bestUnsigned = dist;
                                                    bestCp0 = cp;
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            if (!std::isfinite(bestUnsigned))
                                continue;

                            bool isInside = false;
                            if (boxOutDist == 0.0 && bestUnsigned > 1.0e-4 && !dstBody.fullTris.empty())
                                isInside = isPointInsideClosedMesh0(pInDst0, dstBody);

                            const double signedD = isInside ? -bestUnsigned : bestUnsigned;
                            if (signedD < 0.0)
                            {
                                const double pen = -signedD;
                                frameProxyVol += pen * pen * pen;
                            }
                            if (signedD < frameBestSigned)
                            {
                                const QVector3D cpWorld = mapPt(dstBody, bestCp0);
                                frameBestSigned = signedD;
                                framePtA = swapOrderInReport ? cpWorld : pw;
                                framePtB = swapOrderInReport ? pw : cpWorld;
                                frameBodyA = swapOrderInReport ? dstBody.bodyId : srcBody.bodyId;
                                frameBodyB = swapOrderInReport ? srcBody.bodyId : dstBody.bodyId;
                            }
                        }
                    }
                    else if (!swapOrderInReport)
                    {
                        for (const QVector3D& pSrc0 : srcBody.samplePts)
                        {
                            const QVector3D pa = mapPt(srcBody, pSrc0);
                            for (const QVector3D& pb0 : dstBody.samplePts)
                            {
                                const QVector3D pb = mapPt(dstBody, pb0);
                                const double d = (pa - pb).length();
                                if (d < frameBestSigned)
                                {
                                    frameBestSigned = d;
                                    framePtA = pa;
                                    framePtB = pb;
                                    frameBodyA = srcBody.bodyId;
                                    frameBodyB = dstBody.bodyId;
                                }
                            }
                        }
                    }
                };

                for (const auto& ca : cachesA)
                {
                    for (const auto& cb : cachesB)
                    {
                        if (ca.bodyId == cb.bodyId)
                            continue;
                        testPointsAgainstBody(ca, cb, false);
                        if (exactSurfaceProximity)
                            testPointsAgainstBody(cb, ca, true);
                    }
                }

                if (!std::isfinite(frameBestSigned))
                    continue;

                const double penMm = (frameBestSigned < 0.0) ? -frameBestSigned : 0.0;
                if (penMm > 0.0 && frameProxyVol <= 0.0)
                    frameProxyVol = penMm * penMm * penMm;

                sum.valid = true;
                sum.timesSec.push_back(fr.seconds);
                sum.signedDistancesMm.push_back(frameBestSigned);
                if (outFrameSamples)
                {
                    ClearanceFrameSampleDetail detail;
                    detail.frameIdx = static_cast<int>(fi);
                    detail.timeSec = fr.seconds;
                    detail.signedDistMm = frameBestSigned;
                    detail.penetrationMm = penMm;
                    detail.proxyVolumeMm3 = frameProxyVol;
                    detail.bodyAId = frameBodyA;
                    detail.bodyBId = frameBodyB;
                    detail.worldPtA = framePtA;
                    detail.worldPtB = framePtB;
                    outFrameSamples->push_back(detail);
                }
                if (frameBestSigned < globalWorstSigned)
                {
                    globalWorstSigned = frameBestSigned;
                    sum.worstFrame = static_cast<int>(fi);
                    sum.worstTimeSec = fr.seconds;
                    sum.minDistanceMm = frameBestSigned;
                    sum.maxPenetrationMm = penMm;
                    sum.bodyAId = frameBodyA;
                    sum.bodyBId = frameBodyB;
                    sum.worldPtA = framePtA;
                    sum.worldPtB = framePtB;
                }
            }
            return sum;
        }
    } // namespace

    SurfaceClearanceSummary MxMotionWorkbench::computeSurfaceMeshClearanceSeries(
        const std::vector<int>& groupABodyIds,
        const std::vector<int>& groupBBodyIds,
        int frameStride) const
    {
        if (!m_hasSolvedResult)
            return {};
        return evaluateClearanceSeriesDetailed(
            m_lastResult, m_motionDoc, m_host, groupABodyIds, groupBBodyIds, frameStride, true, nullptr);
    }

    void MxMotionWorkbench::openClearanceAnalysisPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("动态间隙与干涉分析"), false);
        panel->setObjectName(QStringLiteral("mMotionClearancePanel"));
        panel->setCommitBarVisible(false);

        auto styleCompactBtn = [](QPushButton* btn, int minW = 40) {
            MxMotionExt::styleMotionSecondaryButton(btn, false);
            btn->setMinimumWidth(minW);
        };

        // ==================== 1. 检查配置 ====================
        auto* foldConfig = new MechMainWindow::FoldSection(QStringLiteral("检查配置"), panel->bodyWidget());

        auto* cmbScenario = new QComboBox(foldConfig);
        cmbScenario->setObjectName(QStringLiteral("mxClearanceScenarioCombo"));
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("scenarios")))
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            QString sName = so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1));
            const bool solved = hasScenarioSolvedResult(sid) || (m_hasSolvedResult && sid == m_activeScenarioId);
            if (solved)
                sName += QStringLiteral(" [已求解]");
            cmbScenario->addItem(sName, sid);
        }
        if (cmbScenario->count() == 0)
            cmbScenario->addItem(QStringLiteral("默认求解方案"), m_activeScenarioId);
        {
            const int activeIdx = cmbScenario->findData(m_activeScenarioId);
            if (activeIdx >= 0)
                cmbScenario->setCurrentIndex(activeIdx);
        }

        auto* spThreshold = new QDoubleSpinBox(foldConfig);
        spThreshold->setObjectName(QStringLiteral("mxClearanceThresholdSpin"));
        spThreshold->setRange(0.0, 100000.0);
        spThreshold->setDecimals(2);
        spThreshold->setValue(15.0);
        spThreshold->setSuffix(QStringLiteral(" mm"));
        spThreshold->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spThreshold->setToolTip(QStringLiteral("低于该安全间隙阈值的帧将被标记为预警帧；负间隙代表发生实体干涉穿透"));

        auto* spStride = new QSpinBox(foldConfig);
        spStride->setObjectName(QStringLiteral("mxClearanceStrideSpin"));
        spStride->setRange(1, 500);
        spStride->setValue(1);
        spStride->setSuffix(QStringLiteral(" 帧"));
        spStride->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spStride->setToolTip(QStringLiteral("每隔指定帧数采样校核全行程姿态，首尾帧始终包含"));

        auto* chkExact = new QCheckBox(QStringLiteral("精确曲面邻近度校核"), foldConfig);
        chkExact->setObjectName(QStringLiteral("mxClearanceExactCheck"));
        chkExact->setChecked(true);
        chkExact->setToolTip(QStringLiteral("对候选近距帧与干涉帧启用精确曲面三角投影、点到实体距离与内外法向分类校核"));

        auto* btnRun = new QPushButton(QStringLiteral("开始检查"), foldConfig);
        btnRun->setObjectName(QStringLiteral("mxClearanceRunScanBtn"));
        btnRun->setToolTip(QStringLiteral("沿已求解全行程逐帧计算组 A 与组 B 构件间的精确最小间隙与干涉体积"));
        MxMotionExt::styleMotionPrimaryButton(btnRun, false);

        foldConfig->addRow(QStringLiteral("求解方案:"), cmbScenario);
        foldConfig->addRow(QStringLiteral("安全阈值:"), spThreshold);
        foldConfig->addRow(QStringLiteral("帧步长:"),   spStride);
        foldConfig->addRow(chkExact);
        foldConfig->addRow(btnRun);
        panel->addSection(foldConfig);

        // ==================== 2. 构件组选择 ====================
        auto* foldGroups = new MechMainWindow::FoldSection(QStringLiteral("构件组选择"), panel->bodyWidget());

        auto* edtFilter = new QLineEdit(foldGroups);
        edtFilter->setPlaceholderText(QStringLiteral("筛选运动体..."));
        edtFilter->setClearButtonEnabled(true);
        foldGroups->addRow(edtFilter);

        auto makeGroupHeaderRow = [&](QLabel*& outLbl, const QString& prefix, QPushButton*& outBtnAll, QPushButton*& outBtnClear) -> QWidget* {
            auto* rowW = new QWidget(foldGroups);
            auto* lay = new QHBoxLayout(rowW);
            lay->setContentsMargins(0, 0, 0, 0);
            lay->setSpacing(4);
            outLbl = new QLabel(prefix + QStringLiteral(" · 0"), rowW);
            outBtnAll = new QPushButton(QStringLiteral("全选"), rowW);
            outBtnClear = new QPushButton(QStringLiteral("清空"), rowW);
            outBtnAll->setToolTip(QStringLiteral("勾选%1全部候选运动体").arg(prefix));
            outBtnClear->setToolTip(QStringLiteral("取消勾选%1全部运动体").arg(prefix));
            styleCompactBtn(outBtnAll, 38);
            styleCompactBtn(outBtnClear, 38);
            lay->addWidget(outLbl, 1);
            lay->addWidget(outBtnAll);
            lay->addWidget(outBtnClear);
            return rowW;
        };

        QLabel* lblGroupACount = nullptr;
        QLabel* lblGroupBCount = nullptr;
        QPushButton* btnAllA = nullptr;
        QPushButton* btnClearA = nullptr;
        QPushButton* btnAllB = nullptr;
        QPushButton* btnClearB = nullptr;

        auto* headerA = makeGroupHeaderRow(lblGroupACount, QStringLiteral("组 A"), btnAllA, btnClearA);
        auto* listGroupA = new QListWidget(foldGroups);
        listGroupA->setObjectName(QStringLiteral("mxClearanceGroupAList"));
        listGroupA->setFixedHeight(84);
        listGroupA->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        if (auto* hlA = qobject_cast<QHBoxLayout*>(headerA->layout()))
        {
            auto* btnPickGrpA = MxMotionBodyPickerWidget::attachChecklistViewportPicker(
                this, listGroupA, BodyPickerRole::ActionPrimary, headerA);
            hlA->insertWidget(1, btnPickGrpA);
        }

        auto* headerB = makeGroupHeaderRow(lblGroupBCount, QStringLiteral("组 B"), btnAllB, btnClearB);
        auto* listGroupB = new QListWidget(foldGroups);
        listGroupB->setObjectName(QStringLiteral("mxClearanceGroupBList"));
        listGroupB->setFixedHeight(84);
        listGroupB->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        if (auto* hlB = qobject_cast<QHBoxLayout*>(headerB->layout()))
        {
            auto* btnPickGrpB = MxMotionBodyPickerWidget::attachChecklistViewportPicker(
                this, listGroupB, BodyPickerRole::BaseSecondary, headerB);
            hlB->insertWidget(1, btnPickGrpB);
        }

        const auto bodies = m_motionDoc.collection(QStringLiteral("bodies"));
        for (int i = 0; i < bodies.size(); ++i)
        {
            const QJsonObject bo = bodies[i].toObject();
            const int bid = bo.value(QStringLiteral("id")).toInt(-1);
            const bool isFixed = bo.value(QStringLiteral("isFixed")).toBool(false);
            QString bName = bo.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid + 1));
            if (isFixed)
                bName += QStringLiteral(" [固定]");

            for (QListWidget* lw : {listGroupA, listGroupB})
            {
                auto* it = new QListWidgetItem(bName, lw);
                it->setData(Qt::UserRole, bid);
                it->setData(Qt::UserRole + 1, isFixed);
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                it->setCheckState(Qt::Unchecked);
            }
        }

        auto* presetRow = new QWidget(foldGroups);
        auto* presetLay = new QHBoxLayout(presetRow);
        presetLay->setContentsMargins(0, 0, 0, 0);
        presetLay->setSpacing(4);
        auto* btnAutoGroup = new QPushButton(QStringLiteral("智能分组"), presetRow);
        auto* btnSwapAB    = new QPushButton(QStringLiteral("互换A/B"), presetRow);
        styleCompactBtn(btnAutoGroup, 52);
        styleCompactBtn(btnSwapAB, 52);
        btnAutoGroup->setToolTip(QStringLiteral("自动将主要运动构件归入组 A、固定框梁/基座构件归入组 B"));
        btnSwapAB->setToolTip(QStringLiteral("互换组 A 与组 B 的已勾选构件"));
        presetLay->addWidget(btnAutoGroup, 1);
        presetLay->addWidget(btnSwapAB, 1);

        foldGroups->addRow(headerA);
        foldGroups->addRow(listGroupA);
        foldGroups->addRow(headerB);
        foldGroups->addRow(listGroupB);
        foldGroups->addRow(presetRow);
        panel->addSection(foldGroups);

        // ==================== 3. 间隙与干涉曲线 ====================
        auto* foldPlot = new MechMainWindow::FoldSection(QStringLiteral("间隙与干涉曲线"), panel->bodyWidget());
        auto* clrCanvas = new MxScientificPlotCanvas(foldPlot);
        clrCanvas->setObjectName(QStringLiteral("mxClearanceChartWidget"));
        clrCanvas->setMinimumHeight(148);

        auto* lblSum = new QLabel(QStringLiteral("全局最小间隙: -- mm | 最大干涉深度: -- mm"), foldPlot);
        lblSum->setObjectName(QStringLiteral("mxClearanceSummaryLbl"));
        lblSum->setWordWrap(true);

        auto* chartBtnRow = new QWidget(foldPlot);
        auto* chartBtnLay = new QHBoxLayout(chartBtnRow);
        chartBtnLay->setContentsMargins(0, 0, 0, 0);
        chartBtnLay->setSpacing(4);
        auto* btnJumpWorst = new QPushButton(QStringLiteral("最危险帧"), chartBtnRow);
        auto* btnExportImg = new QPushButton(QStringLiteral("导出图片"), chartBtnRow);
        auto* btnExportCsv = new QPushButton(QStringLiteral("导出CSV"), chartBtnRow);
        btnJumpWorst->setObjectName(QStringLiteral("mxClearanceJumpWorstBtn"));
        btnJumpWorst->setToolTip(QStringLiteral("将三维视口跳转至全程最小间隙或最大干涉穿透发生时刻并标示最近点标尺"));
        btnExportImg->setToolTip(QStringLiteral("将全行程最小间隙与干涉体积曲线导出为 PNG / SVG 矢量 / PDF 图表"));
        btnExportCsv->setToolTip(QStringLiteral("将逐帧最小间隙、干涉体积与最近点坐标历程导出为 CSV 表格"));
        styleCompactBtn(btnJumpWorst, 42);
        styleCompactBtn(btnExportImg, 42);
        styleCompactBtn(btnExportCsv, 42);
        chartBtnLay->addWidget(btnJumpWorst, 1);
        chartBtnLay->addWidget(btnExportImg, 1);
        chartBtnLay->addWidget(btnExportCsv, 1);

        foldPlot->addRow(clrCanvas);
        foldPlot->addRow(lblSum);
        foldPlot->addRow(chartBtnRow);
        panel->addSection(foldPlot);

        // ==================== 4. 预警与干涉帧 ====================
        auto* foldTable = new MechMainWindow::FoldSection(QStringLiteral("预警与干涉帧"), panel->bodyWidget());
        auto* chkOnlyWarn = new QCheckBox(QStringLiteral("仅显示预警与干涉帧"), foldTable);
        chkOnlyWarn->setChecked(false);

        // 工程习惯约束：分层透视与自动推镜默认全部关闭，不擅自改变用户的视角与零件显示状态
        auto* chkTranslucent = new QCheckBox(QStringLiteral("干涉分层透视"), foldTable);
        chkTranslucent->setObjectName(QStringLiteral("mxClearanceLayeredTranslucencyCheck"));
        chkTranslucent->setChecked(false);
        chkTranslucent->setToolTip(QStringLiteral("默认关闭；勾选后，在预警或干涉帧无损虚化外围遮挡件（16%不透明），冲突体对设为45%半透明透视并叠加防遮挡标注"));

        auto* chkAutoFocus = new QCheckBox(QStringLiteral("自动聚焦干涉视角"), foldTable);
        chkAutoFocus->setObjectName(QStringLiteral("mxClearanceAutoFocusCheck"));
        chkAutoFocus->setChecked(false);
        chkAutoFocus->setToolTip(QStringLiteral("默认关闭；勾选后，切换至预警或干涉帧时平滑推镜聚焦局部干涉区；任意鼠标操作将立即中止推镜"));

        auto* viewCtrlRow = new QWidget(foldTable);
        auto* viewCtrlLay = new QHBoxLayout(viewCtrlRow);
        viewCtrlLay->setContentsMargins(0, 0, 0, 0);
        viewCtrlLay->setSpacing(4);
        auto* btnFocusLocal  = new QPushButton(QStringLiteral("聚焦局部"), viewCtrlRow);
        auto* btnRestoreView = new QPushButton(QStringLiteral("恢复视角"), viewCtrlRow);
        btnFocusLocal->setObjectName(QStringLiteral("mxClearanceFocusLocalBtn"));
        btnRestoreView->setObjectName(QStringLiteral("mxClearanceRestoreViewBtn"));
        btnFocusLocal->setToolTip(QStringLiteral("单次平滑推镜聚焦至当前帧的最近间隙或穿透干涉局部区域"));
        btnRestoreView->setToolTip(QStringLiteral("平滑恢复至进入局部聚焦前的原始观察视角"));
        styleCompactBtn(btnFocusLocal, 48);
        styleCompactBtn(btnRestoreView, 48);
        viewCtrlLay->addWidget(btnFocusLocal, 1);
        viewCtrlLay->addWidget(btnRestoreView, 1);

        auto* table = new QTableWidget(0, 4, foldTable);
        table->setObjectName(QStringLiteral("mxClearanceWarningTable"));
        table->setHorizontalHeaderLabels({
            QStringLiteral("帧"), QStringLiteral("时间 / s"),
            QStringLiteral("间隙 / mm"), QStringLiteral("状态")
        });
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        table->setMinimumHeight(158);

        foldTable->addRow(chkOnlyWarn);
        foldTable->addRow(chkTranslucent);
        foldTable->addRow(chkAutoFocus);
        foldTable->addRow(viewCtrlRow);
        foldTable->addRow(table);
        panel->addSection(foldTable);

        struct ClearancePanelState
        {
            SurfaceClearanceSummary summary;
            std::vector<ClearanceFrameSampleDetail> samples;
            int activeSampleIdx = -1;
            bool updatingChecks = false;
            MxRender::MxBgfxViewport::CameraPoseSnapshot savedCameraPose;
            MxGeo::BBox3D lastFocusBounds;
        };
        auto st = std::make_shared<ClearancePanelState>();

        auto updateGroupCounters = [=] {
            int cntA = 0, cntB = 0;
            for (int i = 0; i < listGroupA->count(); ++i)
                if (listGroupA->item(i)->checkState() == Qt::Checked) ++cntA;
            for (int i = 0; i < listGroupB->count(); ++i)
                if (listGroupB->item(i)->checkState() == Qt::Checked) ++cntB;
            lblGroupACount->setText(QStringLiteral("组 A · %1").arg(cntA));
            lblGroupBCount->setText(QStringLiteral("组 B · %1").arg(cntB));
        };

        auto applySmartGrouping = [=] {
            st->updatingChecks = true;
            int countA = 0, countB = 0;
            for (int i = 0; i < listGroupA->count(); ++i)
            {
                const bool isFixed = listGroupA->item(i)->data(Qt::UserRole + 1).toBool();
                listGroupA->item(i)->setCheckState(!isFixed ? Qt::Checked : Qt::Unchecked);
                listGroupB->item(i)->setCheckState(isFixed ? Qt::Checked : Qt::Unchecked);
                if (!isFixed) ++countA;
                else ++countB;
            }
            // 若模型无固定体或全为固定体，按首构件 vs 其余构件自动二分，保证默认直接点击开始检查即可扫描
            if ((countA == 0 || countB == 0) && listGroupA->count() > 0)
            {
                for (int i = 0; i < listGroupA->count(); ++i)
                {
                    const bool inA = (i == 0);
                    const bool inB = (listGroupB->count() == 1) ? true : (i > 0);
                    listGroupA->item(i)->setCheckState(inA ? Qt::Checked : Qt::Unchecked);
                    listGroupB->item(i)->setCheckState(inB ? Qt::Checked : Qt::Unchecked);
                }
            }
            st->updatingChecks = false;
            updateGroupCounters();
        };
        applySmartGrouping();

        auto applyTableWarnFilter = [=] {
            const bool onlyWarn = chkOnlyWarn->isChecked();
            const double warnTh = spThreshold->value();
            for (int r = 0; r < table->rowCount() && r < static_cast<int>(st->samples.size()); ++r)
            {
                const double d = st->samples[static_cast<std::size_t>(r)].signedDistMm;
                table->setRowHidden(r, onlyWarn && !(d < warnTh));
            }
        };

        auto buildSampleOverlay = [=](const ClearanceFrameSampleDetail& sp, bool showCallout) -> MxRender::ClearanceVisualOverlay {
            MxRender::ClearanceVisualOverlay ov;
            const double warnTh = spThreshold->value();
            ov.active         = true;
            ov.isInterference = (sp.signedDistMm < 0.0);
            ov.isWarning      = (!ov.isInterference && sp.signedDistMm < warnTh);
            ov.showCalloutHud = showCallout;
            ov.signedDistMm   = sp.signedDistMm;
            ov.proxyVolumeMm3 = sp.proxyVolumeMm3;

            const QVector3D midPt = 0.5f * (sp.worldPtA + sp.worldPtB);
            ov.anchorWorld = midPt;
            ov.focusBounds.expand(sp.worldPtA);
            ov.focusBounds.expand(sp.worldPtB);

            const QString nameA = m_motionDoc.entity(QStringLiteral("bodies"), sp.bodyAId)
                .value(QStringLiteral("name")).toString(QStringLiteral("体_%1").arg(sp.bodyAId));
            const QString nameB = m_motionDoc.entity(QStringLiteral("bodies"), sp.bodyBId)
                .value(QStringLiteral("name")).toString(QStringLiteral("体_%1").arg(sp.bodyBId));
            if (ov.isInterference)
                ov.titleText = QStringLiteral("穿透干涉 %1 mm").arg(sp.signedDistMm, 0, 'f', 2);
            else if (ov.isWarning)
                ov.titleText = QStringLiteral("间隙预警 %1 mm").arg(sp.signedDistMm, 0, 'f', 2);
            else
                ov.titleText = QStringLiteral("安全间隙 %1 mm").arg(sp.signedDistMm, 0, 'f', 2);
            ov.subtitleText = QStringLiteral("%1与%2").arg(nameA, nameB);

            // 干涉帧提取真实重叠局部三角面片，在半透明 WBOIT 壳体内部直接高亮发光深红穿透区
            if (ov.isInterference && m_host.assemblyDoc && m_host.postRenderState && sp.bodyAId >= 0 && sp.bodyBId >= 0)
            {
                struct LocalTri { QVector3D a, b, c, n, ctr; };
                const float searchRad = std::clamp(static_cast<float>(std::max(sp.penetrationMm * 16.0, 48.0)), 48.0f, 260.0f);
                const float searchRad2 = searchRad * searchRad;
                const float hitTol = std::clamp(static_cast<float>(std::max(sp.penetrationMm * 1.6, 4.5)), 4.5f, 24.0f);

                auto collectLocalTris = [&](int bodyId) -> std::vector<LocalTri> {
                    std::vector<LocalTri> out;
                    for (int pid : m_motionDoc.bodyPartBindings.value(bodyId))
                    {
                        if (pid <= 0) continue;
                        const uint32_t nid = static_cast<uint32_t>(pid);
                        const auto* nd = m_host.assemblyDoc->node(nid);
                        if (!nd || nd->isSubAssembly) continue;
                        QMatrix4x4 wm = m_host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f);
                        auto itM = m_host.postRenderState->postNodeWorldMatrices.find(nid);
                        if (itM != m_host.postRenderState->postNodeWorldMatrices.end())
                            wm = itM->second;

                        if (const auto* proto = m_host.assemblyDoc->prototype(nd->protoId))
                        {
                            if (proto->triIndices.size() >= 3 && !proto->triVertices.empty())
                            {
                                const std::size_t nTri = proto->triIndices.size() / 3;
                                const std::size_t step = std::max<std::size_t>(1, nTri / 6000);
                                for (std::size_t t = 0; t < nTri; t += step)
                                {
                                    const uint32_t i0 = proto->triIndices[t * 3];
                                    const uint32_t i1 = proto->triIndices[t * 3 + 1];
                                    const uint32_t i2 = proto->triIndices[t * 3 + 2];
                                    if (i0 >= proto->triVertices.size() || i1 >= proto->triVertices.size() || i2 >= proto->triVertices.size())
                                        continue;
                                    const auto& v0 = proto->triVertices[i0];
                                    const auto& v1 = proto->triVertices[i1];
                                    const auto& v2 = proto->triVertices[i2];
                                    const QVector3D a = wm.map(QVector3D(v0.px, v0.py, v0.pz));
                                    const QVector3D b = wm.map(QVector3D(v1.px, v1.py, v1.pz));
                                    const QVector3D c = wm.map(QVector3D(v2.px, v2.py, v2.pz));
                                    const QVector3D ctr = (a + b + c) / 3.0f;
                                    if ((ctr - midPt).lengthSquared() > searchRad2)
                                        continue;
                                    QVector3D n = QVector3D::crossProduct(b - a, c - a);
                                    if (n.lengthSquared() < 1.0e-10f) continue;
                                    n.normalize();
                                    out.push_back({a, b, c, n, ctr});
                                    if (out.size() >= 480) break;
                                }
                            }
                        }
                    }
                    return out;
                };

                const auto trisA = collectLocalTris(sp.bodyAId);
                const auto trisB = collectLocalTris(sp.bodyBId);
                if (!trisA.empty() && !trisB.empty())
                {
                    const uint32_t redAbgr = (232u << 24) | (38u << 16) | (24u << 8) | 236u;
                    auto appendHitTris = [&](const std::vector<LocalTri>& src, const std::vector<LocalTri>& ref) {
                        for (const auto& stTri : src)
                        {
                            float bestD = std::numeric_limits<float>::infinity();
                            for (const auto& rt : ref)
                            {
                                const QVector3D cp = closestPointOnTriangle3D(stTri.ctr, rt.a, rt.b, rt.c);
                                const float d = (stTri.ctr - cp).length();
                                if (d < bestD)
                                {
                                    bestD = d;
                                    if (bestD <= hitTol) break;
                                }
                            }
                            if (bestD <= hitTol)
                            {
                                MxGeo::RenderSolidVertex va{}, vb{}, vc{};
                                va.px = stTri.a.x(); va.py = stTri.a.y(); va.pz = stTri.a.z();
                                va.nx = stTri.n.x(); va.ny = stTri.n.y(); va.nz = stTri.n.z(); va.abgr = redAbgr;
                                vb.px = stTri.b.x(); vb.py = stTri.b.y(); vb.pz = stTri.b.z();
                                vb.nx = stTri.n.x(); vb.ny = stTri.n.y(); vb.nz = stTri.n.z(); vb.abgr = redAbgr;
                                vc.px = stTri.c.x(); vc.py = stTri.c.y(); vc.pz = stTri.c.z();
                                vc.nx = stTri.n.x(); vc.ny = stTri.n.y(); vc.nz = stTri.n.z(); vc.abgr = redAbgr;
                                ov.overlapSolidTris.push_back(va);
                                ov.overlapSolidTris.push_back(vb);
                                ov.overlapSolidTris.push_back(vc);
                                ov.focusBounds.expand(stTri.a);
                                ov.focusBounds.expand(stTri.b);
                                ov.focusBounds.expand(stTri.c);
                            }
                        }
                    };
                    appendHitTris(trisA, trisB);
                    appendHitTris(trisB, trisA);
                    if (!ov.overlapSolidTris.empty() && ov.focusBounds.isValid())
                        ov.anchorWorld = ov.focusBounds.center();
                }
            }
            return ov;
        };

        auto flyCameraToActiveSample = [=](const ClearanceFrameSampleDetail& sp) {
            if (!m_host.primaryViewport)
                return;
            if (!st->savedCameraPose.valid)
                st->savedCameraPose = m_host.primaryViewport->captureCameraPose();

            MxGeo::BBox3D focusBox = st->lastFocusBounds;
            if (!focusBox.isValid())
            {
                focusBox.expand(sp.worldPtA);
                focusBox.expand(sp.worldPtB);
            }
            const float minPad = std::max(static_cast<float>(std::abs(sp.signedDistMm)) * 2.5f, 18.0f);
            if (focusBox.diagonal() < minPad * 2.0f)
            {
                const QVector3D c = focusBox.center();
                focusBox.expand(c - QVector3D(minPad, minPad, minPad));
                focusBox.expand(c + QVector3D(minPad, minPad, minPad));
            }

            // 自动优选由装配外侧略带斜俯角望向干涉口袋的视角，尽量避开内侧遮挡壁面
            QVector3D viewDir = -m_host.primaryViewport->camera().forwardDir();
            if (m_host.assemblyDoc)
            {
                const MxGeo::BBox3D sceneBox = m_host.assemblyDoc->computeSceneWorldBounds(0.0f);
                if (sceneBox.isValid())
                {
                    QVector3D outward = focusBox.center() - sceneBox.center();
                    outward.setZ(0.0f);
                    if (outward.lengthSquared() > 1.0e-3f)
                    {
                        outward.normalize();
                        viewDir = (outward + QVector3D(0.0f, 0.0f, 0.56f)).normalized();
                    }
                }
            }
            m_host.primaryViewport->animateCameraToFocusBox(focusBox, viewDir, 1.85f, 420);
        };

        auto focusSampleIndex = [=](int sampleIdx, bool allowAutoFly) {
            if (sampleIdx < 0 || sampleIdx >= static_cast<int>(st->samples.size()))
                return;
            st->activeSampleIdx = sampleIdx;
            const auto& sp = st->samples[static_cast<std::size_t>(sampleIdx)];
            seekAnimationFrame(sp.frameIdx);
            clrCanvas->setTimeCursor(sp.timeSec, true);
            highlightDualBodiesInViewport(sp.bodyAId, sp.bodyBId);
            setClearanceClosestSegmentOverlay(true, sp.worldPtA, sp.worldPtB, sp.signedDistMm);

            const bool isWarnOrInterf = (sp.signedDistMm < spThreshold->value());
            const bool wantTranslucent = chkTranslucent->isChecked() && isWarnOrInterf;
            applyClearanceLayeredOpacity(wantTranslucent, sp.bodyAId, sp.bodyBId);

            const MxRender::ClearanceVisualOverlay ov = buildSampleOverlay(sp, wantTranslucent);
            st->lastFocusBounds = ov.focusBounds;
            setClearanceVisualOverlay(ov);

            if (allowAutoFly && chkAutoFocus->isChecked() && isWarnOrInterf)
                flyCameraToActiveSample(sp);
        };

        connect(cmbScenario, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const int sid = comboInt(cmbScenario, m_activeScenarioId);
            if (sid >= 0 && hasScenarioSolvedResult(sid))
                activateScenarioResult(sid);
        });

        connect(edtFilter, &QLineEdit::textChanged, panel, [=](const QString& kw) {
            const QString trimmed = kw.trimmed();
            for (QListWidget* lw : {listGroupA, listGroupB})
            {
                for (int i = 0; i < lw->count(); ++i)
                {
                    auto* it = lw->item(i);
                    const bool match = trimmed.isEmpty() || it->text().contains(trimmed, Qt::CaseInsensitive);
                    it->setHidden(!match);
                }
            }
        });

        auto bindGroupCheckBtns = [=](QListWidget* lw, QPushButton* bAll, QPushButton* bClr) {
            connect(bAll, &QPushButton::clicked, panel, [=] {
                st->updatingChecks = true;
                for (int i = 0; i < lw->count(); ++i)
                    if (!lw->item(i)->isHidden()) lw->item(i)->setCheckState(Qt::Checked);
                st->updatingChecks = false;
                updateGroupCounters();
            });
            connect(bClr, &QPushButton::clicked, panel, [=] {
                st->updatingChecks = true;
                for (int i = 0; i < lw->count(); ++i)
                    if (!lw->item(i)->isHidden()) lw->item(i)->setCheckState(Qt::Unchecked);
                st->updatingChecks = false;
                updateGroupCounters();
            });
            connect(lw, &QListWidget::itemChanged, panel, [=](QListWidgetItem*) {
                if (!st->updatingChecks)
                    updateGroupCounters();
            });
        };
        bindGroupCheckBtns(listGroupA, btnAllA, btnClearA);
        bindGroupCheckBtns(listGroupB, btnAllB, btnClearB);

        connect(btnAutoGroup, &QPushButton::clicked, panel, applySmartGrouping);
        connect(btnSwapAB, &QPushButton::clicked, panel, [=] {
            st->updatingChecks = true;
            const int n = std::min(listGroupA->count(), listGroupB->count());
            for (int i = 0; i < n; ++i)
            {
                const Qt::CheckState ca = listGroupA->item(i)->checkState();
                listGroupA->item(i)->setCheckState(listGroupB->item(i)->checkState());
                listGroupB->item(i)->setCheckState(ca);
            }
            st->updatingChecks = false;
            updateGroupCounters();
        });

        connect(btnRun, &QPushButton::clicked, panel, [=] {
            const int sid = comboInt(cmbScenario, m_activeScenarioId);
            if (sid >= 0 && sid != m_activeScenarioId && hasScenarioSolvedResult(sid))
                activateScenarioResult(sid);

            table->setRowCount(0);
            st->samples.clear();
            st->activeSampleIdx = -1;

            std::vector<int> idsA, idsB;
            for (int i = 0; i < listGroupA->count(); ++i)
                if (listGroupA->item(i)->checkState() == Qt::Checked)
                    idsA.push_back(listGroupA->item(i)->data(Qt::UserRole).toInt());
            for (int i = 0; i < listGroupB->count(); ++i)
                if (listGroupB->item(i)->checkState() == Qt::Checked)
                    idsB.push_back(listGroupB->item(i)->data(Qt::UserRole).toInt());

            SurfaceClearanceSummary res;
            std::vector<ClearanceFrameSampleDetail> scannedSamples;
            bool wasCancelled = false;

            if (m_hasSolvedResult && !idsA.empty() && !idsB.empty() && m_host.assemblyDoc &&
                (m_host.prototypeMeshes || m_host.instanceMeshes))
            {
                const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
                auto instMeshesSnap = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
                auto meshesSnap     = m_host.prototypeMeshes ? *m_host.prototypeMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
                auto exclSnap       = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
                const MotionOcc::RigidResult solvedSnap = m_lastResult;
                const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;
                const int strideVal = spStride->value();
                const bool exactVal = chkExact->isChecked();

                HostWorkspaceBindings snapHost = m_host;
                snapHost.assemblyDoc            = const_cast<MxGeo::MxAssemblyDocument*>(&docSnap);
                snapHost.instanceMeshes         = &instMeshesSnap;
                snapHost.prototypeMeshes        = &meshesSnap;
                snapHost.protoMeshExcludedNodes = &exclSnap;

                MxUi::AsyncTaskOptions clrOpts;
                clrOpts.title = QStringLiteral("三维表面网格动态间隙与干涉扫描");
                clrOpts.initialStage = QStringLiteral("正在后台逐帧计算组 A · %1 与组 B · %2 之间的表面最小间隙...")
                    .arg(idsA.size()).arg(idsB.size());
                clrOpts.cancellable = true;
                clrOpts.indeterminate = false;
                clrOpts.parent = m_host.mainWindow;

                MxUi::runAsyncWithProgress(clrOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                    res = evaluateClearanceSeriesDetailed(
                        solvedSnap, motionDocSnap, snapHost, idsA, idsB, strideVal, exactVal, &scannedSamples,
                        [&ctx](int pct) { ctx.setProgress(pct); },
                        ctx.cancelFlag);
                    return !ctx.isCancelRequested();
                }, &wasCancelled);
            }

            st->samples = std::move(scannedSamples);
            st->summary = res;
            if (wasCancelled)
            {
                lblSum->setText(QStringLiteral("动态间隙扫描已由用户中止 · 已完成 %1 个采样帧").arg(st->samples.size()));
                if (!res.valid || st->samples.empty())
                    return;
            }
            if (!res.valid || st->samples.empty())
            {
                lblSum->setText(QStringLiteral("全局最小间隙: -- mm | 未能完成扫描，请先求解方案并勾选两个不同的构件组"));
                return;
            }

            const double warnTh = spThreshold->value();
            lblSum->setText(QStringLiteral("全局最小间隙: %1 mm | 最大干涉深度: %2 mm · 第 %3 帧 · %4 s")
                .arg(res.minDistanceMm, 0, 'f', 3)
                .arg(res.maxPenetrationMm, 0, 'f', 3)
                .arg(res.worstFrame + 1)
                .arg(res.worstTimeSec, 0, 'f', 3));

            PlotSeriesData sDist;
            sDist.title = QStringLiteral("最小间隙 / mm");
            sDist.unit  = QStringLiteral("mm");
            sDist.color = (res.minDistanceMm < 0.0) ? QColor(220, 56, 56) : QColor(24, 132, 242);
            sDist.showPeakPin = true;
            sDist.x = res.timesSec;
            sDist.y = res.signedDistancesMm;

            PlotSeriesData sWarn;
            sWarn.title = QStringLiteral("安全阈值 · %1 mm").arg(warnTh, 0, 'f', 2);
            sWarn.unit  = QStringLiteral("mm");
            sWarn.color = QColor(235, 152, 34);
            sWarn.dashed = true;
            sWarn.x = {res.timesSec.front(), res.timesSec.back()};
            sWarn.y = {warnTh, warnTh};

            PlotSeriesData sPen;
            sPen.title = QStringLiteral("干涉深度与代理量 / mm");
            sPen.unit  = QStringLiteral("mm");
            sPen.color = QColor(214, 48, 72);
            sPen.x = res.timesSec;
            sPen.y.reserve(static_cast<int>(st->samples.size()));
            for (const auto& sp : st->samples)
                sPen.y.push_back(sp.penetrationMm);

            clrCanvas->setSeries({sDist, sWarn, sPen}, QStringLiteral("时间 / s"), QStringLiteral("间隙 / 干涉 · mm"));

            int worstSampleRow = 0;
            for (int i = 0; i < static_cast<int>(st->samples.size()); ++i)
            {
                const auto& sp = st->samples[static_cast<std::size_t>(i)];
                if (sp.frameIdx == res.worstFrame)
                    worstSampleRow = i;
                const int r = table->rowCount();
                table->insertRow(r);
                auto* itF = new QTableWidgetItem(QString::number(sp.frameIdx + 1));
                itF->setData(Qt::UserRole, i);
                table->setItem(r, 0, itF);
                table->setItem(r, 1, new QTableWidgetItem(QString::number(sp.timeSec, 'f', 3)));
                table->setItem(r, 2, new QTableWidgetItem(QString::number(sp.signedDistMm, 'f', 3)));
                auto* itSt = new QTableWidgetItem(sp.signedDistMm < 0.0
                    ? QStringLiteral("干涉")
                    : (sp.signedDistMm < warnTh ? QStringLiteral("预警") : QStringLiteral("安全")));
                if (sp.signedDistMm < 0.0)
                    itSt->setForeground(QColor(220, 52, 52));
                else if (sp.signedDistMm < warnTh)
                    itSt->setForeground(QColor(224, 138, 24));
                table->setItem(r, 3, itSt);
            }
            applyTableWarnFilter();
            {
                QSignalBlocker bt(table);
                table->selectRow(worstSampleRow);
            }
            focusSampleIndex(worstSampleRow, true);
        });

        connect(chkOnlyWarn, &QCheckBox::toggled, panel, [=](bool) { applyTableWarnFilter(); });
        connect(spThreshold, qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { applyTableWarnFilter(); });
        connect(chkTranslucent, &QCheckBox::toggled, panel, [=](bool on) {
            if (!on)
            {
                applyClearanceLayeredOpacity(false, -1, -1);
                if (st->activeSampleIdx >= 0 && st->activeSampleIdx < static_cast<int>(st->samples.size()))
                {
                    const auto& sp = st->samples[static_cast<std::size_t>(st->activeSampleIdx)];
                    setClearanceVisualOverlay(buildSampleOverlay(sp, false));
                }
            }
            else if (st->activeSampleIdx >= 0)
            {
                focusSampleIndex(st->activeSampleIdx, false);
            }
        });
        connect(chkAutoFocus, &QCheckBox::toggled, panel, [=](bool on) {
            if (!on)
            {
                if (m_host.primaryViewport)
                    m_host.primaryViewport->cancelCameraAnimation();
            }
            else if (st->activeSampleIdx >= 0 && st->activeSampleIdx < static_cast<int>(st->samples.size()))
            {
                const auto& sp = st->samples[static_cast<std::size_t>(st->activeSampleIdx)];
                if (sp.signedDistMm < spThreshold->value())
                    flyCameraToActiveSample(sp);
            }
        });
        connect(btnFocusLocal, &QPushButton::clicked, panel, [=] {
            if (st->activeSampleIdx >= 0 && st->activeSampleIdx < static_cast<int>(st->samples.size()))
                flyCameraToActiveSample(st->samples[static_cast<std::size_t>(st->activeSampleIdx)]);
        });
        connect(btnRestoreView, &QPushButton::clicked, panel, [=] {
            if (!m_host.primaryViewport)
                return;
            if (st->savedCameraPose.valid)
                m_host.primaryViewport->animateCameraToPose(st->savedCameraPose, 380);
            else
                m_host.primaryViewport->fitAll();
        });

        connect(btnJumpWorst, &QPushButton::clicked, panel, [=] {
            if (!st->summary.valid || st->samples.empty())
                return;
            int worstIdx = 0;
            for (int i = 0; i < static_cast<int>(st->samples.size()); ++i)
            {
                if (st->samples[static_cast<std::size_t>(i)].frameIdx == st->summary.worstFrame)
                {
                    worstIdx = i;
                    break;
                }
            }
            QSignalBlocker bt(table);
            table->selectRow(worstIdx);
            focusSampleIndex(worstIdx, true);
        });

        connect(btnExportImg, &QPushButton::clicked, panel, [=] {
            MxMotionExt::MotionMediaExporter::exportWidgetChartInteractive(
                m_host.mainWindow ? static_cast<QWidget*>(m_host.mainWindow) : static_cast<QWidget*>(panel),
                clrCanvas,
                QStringLiteral("motion_clearance_curve"),
                lblSum->text());
        });

        connect(btnExportCsv, &QPushButton::clicked, panel, [=] {
            if (st->samples.empty())
                return;
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow,
                QStringLiteral("导出间隙与干涉时程数据"),
                QStringLiteral("motion_clearance_report.csv"),
                QStringLiteral("CSV 表格 (*.csv)"));
            if (outPath.isEmpty())
                return;
            QFile f(outPath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_host.mainWindow, QStringLiteral("导出失败"), QStringLiteral("无法写入目标 CSV 文件：%1").arg(outPath));
                return;
            }
            f.write("\xEF\xBB\xBF");
            QTextStream ts(&f);
            ts.setCodec("UTF-8");
            const double warnTh = spThreshold->value();
            ts << QStringLiteral("帧,时间/s,最小间隙/mm,干涉深度/mm,代理干涉体积/mm^3,构件A,构件B,状态\n");
            for (const auto& sp : st->samples)
            {
                const QString nameA = m_motionDoc.entity(QStringLiteral("bodies"), sp.bodyAId)
                    .value(QStringLiteral("name")).toString(QStringLiteral("体_%1").arg(sp.bodyAId));
                const QString nameB = m_motionDoc.entity(QStringLiteral("bodies"), sp.bodyBId)
                    .value(QStringLiteral("name")).toString(QStringLiteral("体_%1").arg(sp.bodyBId));
                const QString stateStr = sp.signedDistMm < 0.0
                    ? QStringLiteral("干涉")
                    : (sp.signedDistMm < warnTh ? QStringLiteral("预警") : QStringLiteral("安全"));
                ts << (sp.frameIdx + 1) << ','
                   << QString::number(sp.timeSec, 'f', 6) << ','
                   << QString::number(sp.signedDistMm, 'f', 4) << ','
                   << QString::number(sp.penetrationMm, 'f', 4) << ','
                   << QString::number(sp.proxyVolumeMm3, 'f', 4) << ','
                   << '"' << nameA << '"' << ','
                   << '"' << nameB << '"' << ','
                   << stateStr << '\n';
            }
            logMessage(QStringLiteral("[间隙分析] 已导出 CSV：%1").arg(outPath));
        });

        connect(clrCanvas, &MxScientificPlotCanvas::cursorScrubRequested, panel, [=](double scrubT) {
            if (st->samples.empty())
                return;
            int bestIdx = 0;
            double bestDt = std::numeric_limits<double>::infinity();
            for (int i = 0; i < static_cast<int>(st->samples.size()); ++i)
            {
                const double dt = std::abs(st->samples[static_cast<std::size_t>(i)].timeSec - scrubT);
                if (dt < bestDt)
                {
                    bestDt = dt;
                    bestIdx = i;
                }
            }
            QSignalBlocker bt(table);
            table->selectRow(bestIdx);
            focusSampleIndex(bestIdx, false);
        });

        connect(table, &QTableWidget::currentCellChanged, panel, [=](int curRow, int, int, int) {
            if (curRow < 0)
                return;
            if (auto* it = table->item(curRow, 0))
                focusSampleIndex(it->data(Qt::UserRole).toInt(), true);
        });
        connect(table, &QTableWidget::cellClicked, panel, [=](int rowIdx, int) {
            if (auto* it = table->item(rowIdx, 0))
                focusSampleIndex(it->data(Qt::UserRole).toInt(), true);
        });

        panel->setTeardownCallback([this] {
            restoreTemporaryFlexFocusGhosting();
            clearPanelTransientHighlights();
            clearClearanceVisualOverlays();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openReportBuilderDialog()
    {
        MxMotionExt::AnalysisReportPayload payload;
        payload.modelName = QStringLiteral("MxSim 多体动力学与多物理场仿真工程");
        payload.scenarioName = m_hasSolvedResult ? m_lastPreparedInput.scenario.name : QStringLiteral("默认求解方案");
        payload.analysisTypeLabel = (m_hasSolvedResult && !m_lastResult.flexBodies.empty())
            ? QStringLiteral("刚柔耦合多体动力学分析")
            : QStringLiteral("多体系统动力学与控制耦合分析");
        if (m_hasSolvedResult && !m_lastResult.frames.empty())
        {
            payload.frameCount = static_cast<int>(m_lastResult.frames.size());
            payload.totalTimeSec = m_lastResult.frames.back().seconds;
            // 动作事件可能附加非等距帧，报告中的求解步长来自运行快照。
            payload.stepSizeSec=m_lastPreparedInput.document.entity(QStringLiteral("scenarios"),m_lastResult.scenarioId)
                                    .value(QStringLiteral("stepSize")).toDouble();
        }
        const auto diag = runFullDiagnostics(m_activeScenarioId);
        payload.topologySummary.push_back({QStringLiteral("运动体数量"), QStringLiteral("%1 · 活动 %2 / 固定 %3").arg(diag.totalBodies).arg(diag.movingBodies).arg(diag.fixedBodies)});
        payload.topologySummary.push_back({QStringLiteral("柔性体数量"), QString::number(diag.flexBodies)});
        payload.topologySummary.push_back({QStringLiteral("运动副与耦合副"), QString::number(diag.activeJoints + m_motionDoc.collection(QStringLiteral("couplings")).size())});
        payload.topologySummary.push_back({QStringLiteral("驱动与载荷力元"), QString::number(diag.activeDrives + diag.activeForces)});
        payload.topologySummary.push_back({QStringLiteral("传感器与闭环控制"), QString::number(m_motionDoc.collection(QStringLiteral("sensors")).size() + m_motionDoc.collection(QStringLiteral("controllers")).size())});
        payload.topologySummary.push_back({QStringLiteral("有效系统自由度"), QString::number(diag.effectiveDofs)});
        payload.solverDiagnostics = QStringLiteral("雅可比秩: %1 / 约束方程: %2 / 冗余约束: %3 / 初始最大违约: %4 / 告警: %5 / 错误: %6")
            .arg(diag.jacobianRank).arg(diag.constraintEquations).arg(diag.redundantEquations)
            .arg(diag.maxInitialViolation, 0, 'e', 2).arg(diag.warningCount).arg(diag.errorCount);

        if (m_latestHotspotReport.valid)
        {
            payload.flexHotspotSummary = QStringLiteral("全时程峰值: %1 %2 @ t = %3 s · 有限元节点 %4")
                .arg(m_latestHotspotReport.peakAbsSignedValue, 0, 'g', 5)
                .arg(m_latestHotspotReport.unit)
                .arg(m_latestHotspotReport.peakTimeSec, 0, 'f', 4)
                .arg(m_latestHotspotReport.resolvedNodeIndex + 1);
        }
        if (m_host.primaryViewport)
            payload.viewportSnapshot = m_host.primaryViewport->grabFramebufferImage();
        if (m_plotWidget)
        {
            payload.curveChartImage = m_plotWidget->captureChartImage();
            payload.curveStats      = m_plotWidget->allVisibleCurveStats();
            payload.fftResult       = m_plotWidget->currentFftResult();
            payload.testComparison  = m_plotWidget->currentTestComparison();
        }

        MxMotionExt::MotionReportBuilderDialog dlg(payload, m_host.mainWindow);
        dlg.exec();
    }

    // =========================================================================
    // 6. 1:1 还原原版 mMotionAnimationPanel 动画播放与 20 物理量柔性云图面板 & 模态检查器面板
    // =========================================================================
    void MxMotionWorkbench::openAnimationAndContourPanel(bool defaultToVonMisesStress, bool inspectCables, bool dynamics)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        m_modalPreviewActive = false;
        if (inspectCables) {
            m_contourFlexScope=-4;
            m_showFlexEnvelope=false;
        }
        const bool hasRealFlex = (m_hasSolvedResult && !m_lastResult.flexBodies.empty());
        if (m_hasSolvedResult)
            m_postPlaybackViewActive = true;
        if (m_host.postRenderState)
            m_host.postRenderState->showMultibodySymbols = m_animShowSymbols;
        if (dynamics && hasRealFlex) {
            const auto q=FlexReview::Q::CableBendUse;
            m_contourQuantity=FlexReview::Envelope::available(m_lastResult,m_flexEvaluators,m_contourFlexScope,q)?
                q:FlexReview::Envelope::preferred(m_lastResult,m_flexEvaluators,m_contourFlexScope,FlexReview::Q::CableCurvature);
            setAnimationPlaying(false);
        } else if (defaultToVonMisesStress && hasRealFlex)
        {
            m_contourQuantity=FlexReview::Envelope::preferred(m_lastResult,m_flexEvaluators,m_contourFlexScope,
                                                             FlexReview::Q::VonMisesStress);
            jumpToPeakFlexHotspotFrame();
        }
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("动画播放"), false);
        panel->setObjectName(QStringLiteral("mMotionAnimationPanel"));
        panel->setCommitBarVisible(false);

        const int totalFrames = m_hasSolvedResult ? static_cast<int>(m_lastResult.frames.size()) : 0;

        auto formatPlaySpeedLabel = [](double spd) -> QString {
            return QStringLiteral("%1x").arg(QString::number(spd, 'g', 4));
        };

        // ==================== 1. 播放控制（1:1 原版单行三枚纯文本主次按钮，无粗糙 ASCII 步进条） ====================
        auto* foldPlayCtrl = new MechMainWindow::FoldSection(QStringLiteral("播放控制"), panel->bodyWidget());
        auto* playBtnRow = new QWidget(foldPlayCtrl);
        playBtnRow->setMinimumWidth(0);
        playBtnRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* playBtnLay = new QHBoxLayout(playBtnRow);
        playBtnLay->setContentsMargins(0, 0, 0, 0);
        playBtnLay->setSpacing(4);

        auto* btnPlay  = new QPushButton(QStringLiteral("播放"), playBtnRow);
        auto* btnPause = new QPushButton(QStringLiteral("暂停"), playBtnRow);
        auto* btnStop  = new QPushButton(QStringLiteral("停止"), playBtnRow);
        btnPlay->setObjectName(QStringLiteral("mxAnimPlayBtn"));
        btnPause->setObjectName(QStringLiteral("mxAnimPauseBtn"));
        btnStop->setObjectName(QStringLiteral("mxAnimStopBtn"));
        btnPlay->setToolTip(QStringLiteral("按设定播放倍速启动三维运动与动态云图回放"));
        btnPause->setToolTip(QStringLiteral("暂停在当前仿真时刻帧"));
        btnStop->setToolTip(QStringLiteral("停止回放并将时间轴复位至初始帧"));
        MxMotionExt::styleMotionPrimaryButton(btnPlay);
        MxMotionExt::styleMotionSecondaryButton(btnPause);
        MxMotionExt::styleMotionSecondaryButton(btnStop);
        for (QPushButton* b : {btnPlay, btnPause, btnStop})
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            playBtnLay->addWidget(b, 1);
        }
        btnPlay->setEnabled(totalFrames >= 2 && !isAnimationPlaying());
        btnPause->setEnabled(totalFrames >= 2 && isAnimationPlaying());
        btnStop->setEnabled(totalFrames >= 1);

        foldPlayCtrl->addRow(playBtnRow);
        panel->addSection(foldPlayCtrl);

        // ==================== 2. 时间轴 ====================
        auto* foldTimeline = new MechMainWindow::FoldSection(QStringLiteral("时间轴"), panel->bodyWidget());
        auto* frameSlider = new QSlider(Qt::Horizontal, foldTimeline);
        frameSlider->setObjectName(QStringLiteral("mxAnimFrameSlider"));
        frameSlider->setRange(0, std::max(0, totalFrames - 1));
        frameSlider->setValue(currentAnimationFrameIndex());
        frameSlider->setEnabled(totalFrames >= 2);
        frameSlider->setToolTip(QStringLiteral("拖动滑块实时定位至任意仿真时刻帧"));
        foldTimeline->addRow(frameSlider);
        using Locator=MxMotionUiCommon::FrameLocator;
        auto* locator=new Locator(foldTimeline,[this]()->Locator::Range{
            if(!m_hasSolvedResult || m_lastResult.frames.empty())return {};
            const auto& frames=m_lastResult.frames;
            return {int(frames.size()),frames.front().seconds,frames.back().seconds};
        },[this](double seconds,int frame){
            if(!m_hasSolvedResult || m_lastResult.frames.empty())return;
            setAnimationPlaying(false);
            if(frame<0)seekAnimationTime(seconds);
            else if(frame<int(m_lastResult.frames.size()))seekAnimationFrame(frame);
        });
        panel->addSection(foldTimeline);
        auto* cableStudy=new MechMainWindow::FoldSection("线缆检查",panel->bodyWidget(),QColor(),inspectCables);
        panel->addSection(cableStudy);

        // ==================== 3. 播放设置（1:1 扁平行结构，严禁嵌套 QFormLayout，保护 <=250px 窄停靠面板） ====================
        auto* foldSettings = new MechMainWindow::FoldSection(QStringLiteral("播放设置"), panel->bodyWidget());
        auto formatTimeText = [this](int fIdx) -> QString {
            if (!m_hasSolvedResult || m_lastResult.frames.empty())
                return QStringLiteral("时间: 0.000 s / 0.000 s");
            const auto& frames=m_lastResult.frames;
            // 精度跟随相邻输出时刻。0.1 ms 等细步长必须能区分相邻帧。
            int digits=3;
            const int i=std::clamp(fIdx,0,static_cast<int>(frames.size())-1);
            if(frames.size()>1) {
                const auto end=std::max(i,1);
                double dt=frames[end].seconds-frames[end-1].seconds;
                if(i>0 && i+1<static_cast<int>(frames.size()))
                    dt=std::min(dt,frames[i+1].seconds-frames[i].seconds);
                if(dt>0. && std::isfinite(dt)) {
                    double units=dt*1000.;
                    while(digits<8 && (units<1.-1.e-7 ||
                          (units<100. && std::abs(units-std::round(units))>1.e-7))) {
                        ++digits;
                        units*=10.;
                    }
                }
            }
            return QStringLiteral("时间: %1 s / %2 s")
                .arg(m_currentAnimTimeSec, 0, 'f', digits)
                .arg(frames.back().seconds, 0, 'f', digits);
        };
        auto* timeLbl = new QLabel(formatTimeText(currentAnimationFrameIndex()), foldSettings);
        timeLbl->setObjectName(QStringLiteral("mxAnimTimeReadout"));
        foldTimeline->addRow(timeLbl);

        auto* speedCombo = new QComboBox(foldSettings);
        speedCombo->setObjectName(QStringLiteral("motionPlaySpeedCombo"));
        speedCombo->setMinimumWidth(48);
        speedCombo->setEditable(true);
        speedCombo->setInsertPolicy(QComboBox::NoInsert);
        speedCombo->setCompleter(nullptr);
        struct SpeedPreset { const char* label; double val; };
        constexpr SpeedPreset kPresets[] = {
            {"0.05x", 0.05}, {"0.1x", 0.1}, {"0.25x", 0.25}, {"0.5x", 0.5},
            {"1.0x", 1.0},   {"2.0x", 2.0}, {"5.0x", 5.0},   {"10.0x", 10.0}, {"50.0x", 50.0}
        };
        int initSpdIdx = -1;
        for (int i = 0; i < static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0])); ++i)
        {
            speedCombo->addItem(QLatin1String(kPresets[i].label), kPresets[i].val);
            if (std::abs(m_playSpeed - kPresets[i].val) <= 1.0e-6)
                initSpdIdx = i;
        }
        if (initSpdIdx >= 0)
            speedCombo->setCurrentIndex(initSpdIdx);
        else
            speedCombo->setEditText(formatPlaySpeedLabel(m_playSpeed));
        if (auto* le = speedCombo->lineEdit())
            le->setPlaceholderText(QStringLiteral("如 0.1x / 1/20 / 3.5"));
        speedCombo->setToolTip(QStringLiteral(
            "选择常用倍速或直接输入 0.001x ~ 1000x 范围内的正数倍率，例如 0.02、0.15x、1/20、3.5，回车或失焦立即生效"));
        foldSettings->addRow(new PanelLabel(QStringLiteral("播放速度:")), speedCombo);

        auto* chkLoop = new QCheckBox(QStringLiteral("循环播放"), foldSettings);
        chkLoop->setObjectName(QStringLiteral("mxAnimLoopChk"));
        chkLoop->setChecked(m_animLoop);
        chkLoop->setToolTip(QStringLiteral("到达仿真末帧后自动从初始帧连续循环回放"));
        foldSettings->addRow(chkLoop);

        // 动画面板默认隐藏多体约束与载荷符号以保持回放画面清爽，可一键勾选实时开启显示；退出动画面板自动恢复前处理符号
        auto* chkShowSymbols = new QCheckBox(QStringLiteral("显示多体符号"), foldSettings);
        chkShowSymbols->setObjectName(QStringLiteral("mxAnimShowSymbolsChk"));
        chkShowSymbols->setChecked(m_animShowSymbols);
        chkShowSymbols->setToolTip(QStringLiteral("在动画回放期间显示或隐藏运动副、驱动、弹簧与载荷三维符号"));
        foldSettings->addRow(chkShowSymbols);

        // 刚柔耦合云图扁平行（仅当求解结果含真实柔性体时展开显示，1:1 对齐原版单行无挤压下拉框）
        auto* chkAdaptiveScale = new QCheckBox(QStringLiteral("云图色标逐帧自适应"), foldSettings);
        chkAdaptiveScale->setObjectName(QStringLiteral("originalMotionFlexAdaptiveScale"));
        chkAdaptiveScale->setChecked(m_contourAdaptiveScale);
        chkAdaptiveScale->setToolTip(QStringLiteral(
            "默认勾选：色标范围取每帧实际最小至最大物理量，任意帧均有满色阶分布；\n"
            "取消勾选：固定使用全程真实有符号极值量程，颜色深浅跨帧直观可比。"));

        auto* qtyCombo = new QComboBox(foldSettings);
        qtyCombo->setObjectName(QStringLiteral("originalMotionFlexContour"));
        MxMotionExt::makeComboCompactShrinkable(qtyCombo, 4);
        qtyCombo->setMinimumWidth(48);
        auto* qtyGroup=new QComboBox(foldSettings);
        qtyGroup->setObjectName("motionFlexContourGroup");
        MxMotionExt::makeComboCompactShrinkable(qtyGroup,4);
        qtyGroup->setToolTip("选择位移、应力、应力分量或应变。");
        auto* scopeCombo = new QComboBox(foldSettings);
        scopeCombo->setObjectName(QStringLiteral("originalMotionFlexScope"));
        MxMotionExt::makeComboCompactShrinkable(scopeCombo, 4);
        scopeCombo->setMinimumWidth(48);
        scopeCombo->addItem("全部构件（统一色标）",-1);
        const bool hasStructure=std::any_of(m_lastResult.flexBodies.begin(),m_lastResult.flexBodies.end(),
                                             [](const auto& b){return b.bodyId>-10000;});
        const bool hasCables=std::any_of(m_lastResult.flexBodies.begin(),m_lastResult.flexBodies.end(),
                                         [](const auto& b){return b.bodyId<=-10000;});
        if (m_lastResult.flexBodies.size()>1) scopeCombo->addItem("全部构件（独立色标）",-2);
        if (hasStructure) scopeCombo->addItem("结构柔性体",-3);
        if (hasCables) scopeCombo->addItem("线缆与拉索",-4);
        for (std::size_t fi=0;fi<m_lastResult.flexBodies.size();++fi) {
            const int body=m_lastResult.flexBodies[fi].bodyId;
            const QString label=FlexReview::name(m_lastPreparedInput.document,body);
            scopeCombo->addItem(label,int(fi));
            scopeCombo->setItemData(scopeCombo->count()-1,label,Qt::ToolTipRole);
        }
        if (const int scIdx = scopeCombo->findData(m_contourFlexScope); scIdx >= 0)
            scopeCombo->setCurrentIndex(scIdx);
        scopeCombo->setToolTip("统一色标可直接比较数值。独立色标将各构件按各自的范围着色。");
        const auto showScale=[=]() {
            return hasStructure && m_contourFlexScope!=-4 &&
                (m_contourFlexScope<0 || (m_contourFlexScope<int(m_lastResult.flexBodies.size()) &&
                m_lastResult.flexBodies[m_contourFlexScope].bodyId>-10000));
        };
        auto* scaleSpin = new QDoubleSpinBox(foldSettings);
        scaleSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        scaleSpin->setRange(1.0, 500.0);
        scaleSpin->setDecimals(1);
        scaleSpin->setSuffix(QStringLiteral(" ×"));
        scaleSpin->setValue(m_deformScale);
        scaleSpin->setToolTip("放大结构柔性体的弹性变形。线缆始终按实际位置显示。");

        auto* cmapCombo = new QComboBox(foldSettings);
        MxMotionExt::makeComboCompactShrinkable(cmapCombo, 4);
        cmapCombo->addItem(QStringLiteral("工程彩虹"), static_cast<int>(MxRender::ContourColormapKind::CaeRainbow));
        cmapCombo->addItem(QStringLiteral("高对比光谱"), static_cast<int>(MxRender::ContourColormapKind::Turbo));
        cmapCombo->addItem(QStringLiteral("科研均匀"), static_cast<int>(MxRender::ContourColormapKind::Viridis));
        cmapCombo->addItem(QStringLiteral("正负对称"), static_cast<int>(MxRender::ContourColormapKind::CoolWarm));
        cmapCombo->setCurrentIndex(static_cast<int>(m_colormapKind));

        auto formatHotspotCard = [this,scopeCombo]() -> QString {
            const auto& g=m_latestHotspotReport;
            if (!g.valid) return QStringLiteral("所选构件没有可恢复的结果，请检查网格和时程。");
            const auto text=scopeCombo->itemText(scopeCombo->findData(g.flexIndex));
            const auto unit=g.unit==QLatin1String("-")?QString():g.unit;
            return QString("峰值 %1 %2 · %3\n节点 %4 · 第 %5 帧 · %6 s\n%7/%8 个构件%9")
                .arg(g.peakAbsSignedValue,0,'g',6).arg(unit,text)
                .arg(g.nodeNumber).arg(g.peakFrameIndex+1).arg(g.peakTimeSec,0,'g',8)
                .arg(g.includedBodies).arg(g.selectedBodies)
                .arg(g.incompleteCoverage?" · 数据不全，仅统计有效帧":" · 全部记录帧");
        };
        auto* hotspotLbl = new QLabel(formatHotspotCard(), foldSettings);
        hotspotLbl->setObjectName(QStringLiteral("motionFlexPeakSummary"));
        hotspotLbl->setWordWrap(true);
        hotspotLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        hotspotLbl->setTextFormat(Qt::PlainText);
        hotspotLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);

        auto* btnPeak = new QPushButton(QStringLiteral("定位极值帧"), foldSettings);
        btnPeak->setObjectName(QStringLiteral("motionJumpFlexPeakBtn"));
        MxMotionExt::styleMotionSecondaryButton(btnPeak);
        btnPeak->setToolTip(QStringLiteral("一键跳转时间轴与三维云图至当前物理量的全程峰值时刻"));

        foldSettings->addRow(chkAdaptiveScale);
        foldSettings->addRow(new PanelLabel(QStringLiteral("显示范围:")),scopeCombo);
        foldSettings->addRow(new PanelLabel(QStringLiteral("类别:")),qtyGroup);
        foldSettings->addRow(new PanelLabel(QStringLiteral("物理量:")),qtyCombo);
        foldSettings->addRow(new PanelLabel(QStringLiteral("变形放大:")), scaleSpin);
        foldSettings->addRow(new PanelLabel(QStringLiteral("色标方案:")), cmapCombo);
        foldSettings->addRow(hotspotLbl);
        foldSettings->addRow(btnPeak);
        auto* envelopeRow=new QWidget(foldSettings);
        auto* envelopeLayout=new QHBoxLayout(envelopeRow);
        envelopeLayout->setContentsMargins(0,0,0,0);
        envelopeLayout->setSpacing(6);
        auto* envelopeButton=new QPushButton("峰值包络",envelopeRow);
        auto* exportEnvelope=new QPushButton("导出包络",envelopeRow);
        envelopeButton->setCheckable(true);
        envelopeButton->setObjectName("mxMotionFlexEnvelope");
        exportEnvelope->setObjectName("mxMotionFlexEnvelopeCsv");
        envelopeButton->setToolTip("在参考网格上显示各节点跨全部记录帧的绝对峰值，保留正负号。再次点击、跳帧或播放可返回瞬时云图。");
        exportEnvelope->setToolTip("导出当前物理量的节点包络、对应时刻、帧号和数据覆盖情况。");
        for (auto* button : {envelopeButton,exportEnvelope}) {
            MxMotionExt::styleMotionSecondaryButton(button);
            envelopeLayout->addWidget(button,1);
        }
        foldSettings->addRow(envelopeRow);
        auto* cableBends = new MxMotionExt::CableBendPanel(foldSettings,
            [this](const MotionOcc::BendSample& target,const MotionOcc::RigidResult* source,const QString& run) {
                const auto* result=lastSolvedResult();
                if (!result || source!=result || run!=result->runId || target.frame<0 ||
                    size_t(target.frame)>=result->frames.size() || target.time!=result->frames[target.frame].seconds) return;
                setAnimationPlaying(false);
                seekAnimationFrame(target.frame);
            });
        using CableStudy=MxMotionExt::MotionCableStudyPanel;
        auto* gapLimit=makeCalcEdit(0.,"mm",true,cableStudy);
        cableBends->bindStudy(new CableStudy(cableStudy,gapLimit,
            [this]() -> CableStudy::View {
                const auto geometry=m_lastPreparedInput.geometry;
                return {lastSolvedResult(),&m_lastPreparedInput.document,geometry?geometry->cableParts:nullptr,
                        isHistoricalResult()?nullptr:&m_lastPreparedInput};
            },[this](double t) {
                setAnimationPlaying(false);
                seekAnimationTime(t);
            },[this,openedByCable=false](const MxMotionExt::CableHistory* lines) mutable {
                if (!lines) {
                    const bool restored=!m_plotWidget || m_plotWidget->displayCableHistory(nullptr);
                    if (openedByCable && m_plotDock) m_plotDock->toggleView(false);
                    openedByCable=false;
                    return restored;
                }
                const bool wasClosed=!m_plotDock || m_plotDock->isClosed();
                ensurePlotDockCreated();
                if (!m_plotDock || !m_plotWidget || !m_plotWidget->displayCableHistory(lines)) return false;
                openedByCable=openedByCable || wasClosed;
                m_plotDock->toggleView(true);
                if (auto* area=m_plotDock->dockAreaWidget()) area->setCurrentDockWidget(m_plotDock);
                m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
                return true;
            }));

        for (QWidget* fw : std::initializer_list<QWidget*>{
                 chkAdaptiveScale, qtyCombo, scopeCombo, scaleSpin, cmapCombo, hotspotLbl, btnPeak, envelopeRow})
        {
            foldSettings->setRowVisible(fw, hasRealFlex);
        }
        const auto refreshQuantities=[=](int group=-1) {
            FlexReview::populate(qtyGroup,qtyCombo,m_lastResult,m_flexEvaluators,m_contourFlexScope,m_contourQuantity,group);
            if (qtyCombo->currentIndex()>=0) m_contourQuantity=static_cast<FlexReview::Q>(qtyCombo->currentData().toInt());
            chkAdaptiveScale->setEnabled(m_contourQuantity!=FlexReview::Q::CableBendUse);
            foldSettings->setRowVisible(qtyGroup,hasRealFlex && qtyGroup->count()>1);
            foldSettings->setRowVisible(scopeCombo,hasRealFlex && m_lastResult.flexBodies.size()>1);
            foldSettings->setRowVisible(scaleSpin,hasRealFlex && showScale());
            foldSettings->refreshLayout();
        };
        refreshQuantities();
        panel->addSection(foldSettings);

        // ==================== 4. 图像与动画输出（1:1 原版单行双按钮） ====================
        auto* foldMedia = new MechMainWindow::FoldSection(QStringLiteral("图像与动画输出"), panel->bodyWidget());
        auto* mediaRow = new QWidget(foldMedia);
        mediaRow->setMinimumWidth(0);
        mediaRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* mediaLay = new QHBoxLayout(mediaRow);
        mediaLay->setContentsMargins(0, 0, 0, 0);
        mediaLay->setSpacing(4);
        auto* btnExportImage = new QPushButton(QStringLiteral("导出图片"), mediaRow);
        btnExportImage->setObjectName(QStringLiteral("motionExportViewportImageBtn"));
        auto* btnExportVideo = new QPushButton(QStringLiteral("导出动画"), mediaRow);
        btnExportVideo->setObjectName(QStringLiteral("motionExportAnimationVideoBtn"));
        MxMotionExt::styleMotionSecondaryButton(btnExportImage);
        MxMotionExt::styleMotionPrimaryButton(btnExportVideo);
        for (QPushButton* b : {btnExportImage, btnExportVideo})
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(46);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            mediaLay->addWidget(b, 1);
        }
        btnExportImage->setToolTip(QStringLiteral("将当前三维视口及变形动应力云图色标图例导出为高清 PNG、JPG、BMP 或 PDF 图片"));
        btnExportVideo->setToolTip(QStringLiteral("将运动回放与动态应力云图编码输出为高性能 MP4、GIF 动图、无损 AVI 或 PNG 序列帧"));
        btnExportVideo->setEnabled(totalFrames >= 2);
        foldMedia->addRow(mediaRow);
        panel->addSection(foldMedia);

        // ==================== 5. 曲线联动（1:1 原版纯粹两枚复选框） ====================
        auto* foldCurveLink = new MechMainWindow::FoldSection(QStringLiteral("曲线联动"), panel->bodyWidget());
        auto* chkFollowCurveMark = new QCheckBox(QStringLiteral("曲线上跟随动画帧标记"), foldCurveLink);
        chkFollowCurveMark->setChecked(true);
        chkFollowCurveMark->setToolTip(QStringLiteral("回放或拖动时间轴时在结果曲线窗口同步移动当前时刻游标"));
        auto* chkClickCurveJump  = new QCheckBox(QStringLiteral("点击曲线跳转动画帧"), foldCurveLink);
        chkClickCurveJump->setChecked(true);
        chkClickCurveJump->setToolTip(QStringLiteral("在结果曲线窗口点击任意时刻自动同步定位三维动画帧"));
        foldCurveLink->addRow(chkFollowCurveMark);
        foldCurveLink->addRow(chkClickCurveJump);
        panel->addSection(foldCurveLink);

        // ==================== 6. 标记点追踪（1:1 原版标记点列表 + 清除追踪） ====================
        auto* foldMarkerTrace = new MechMainWindow::FoldSection(QStringLiteral("标记点追踪"), panel->bodyWidget());
        QSet<int> initTrackedMarkers;
        if (m_activeScenarioId >= 0)
        {
            const QJsonObject sc = m_motionDoc.entity(QStringLiteral("scenarios"), m_activeScenarioId);
            for (const auto& mv : sc.value(QStringLiteral("trackedMarkerIds")).toArray())
                initTrackedMarkers.insert(mv.toInt(-1));
        }
        auto trackedMarkersPtr = std::make_shared<QSet<int>>(initTrackedMarkers);
        auto markerChksPtr = std::make_shared<std::vector<QCheckBox*>>();

        for (const auto& mv : m_motionDoc.collection(QStringLiteral("markers")))
        {
            const QJsonObject mo = mv.toObject();
            const int mid = mo.value(QStringLiteral("id")).toInt(-1);
            const QString mName = mo.value(QStringLiteral("name")).toString(QStringLiteral("标记点_%1").arg(mid + 1));
            auto* mChk = new QCheckBox(mName, foldMarkerTrace);
            mChk->setProperty("mxMarkerId", mid);
            mChk->setToolTip(mName);
            mChk->setChecked(trackedMarkersPtr->contains(mid));
            foldMarkerTrace->addRow(mChk);
            markerChksPtr->push_back(mChk);
        }

        auto tracePalette=std::make_shared<QMap<int,QColor>>(MotionTraceLegend::colors(*trackedMarkersPtr));
        MotionTraceLegend::update(*markerChksPtr,*tracePalette);
        auto* btnClearTraces = new QPushButton(QStringLiteral("清除追踪"), foldMarkerTrace);
        btnClearTraces->setToolTip(QStringLiteral("清除三维视口中全部已绘制的标记点运动轨迹线"));
        MxMotionExt::styleMotionSecondaryButton(btnClearTraces);
        foldMarkerTrace->addRow(btnClearTraces);
        auto* geometry=new QPushButton("测点轨迹…",foldMarkerTrace);
        geometry->setToolTip("选择测点、参考系和时间区间，创建并导出轨迹。");
        MxMotionExt::styleMotionSecondaryButton(geometry);
        foldMarkerTrace->addRow(geometry);
        connect(geometry,&QPushButton::clicked,panel,[this]{openMotionGeometryPanel();});
        panel->addSection(foldMarkerTrace);

        // ==================== 7. 视图与显示辅助（默认收起，收纳扩展视角跟随与符号/轨迹/色带开关） ====================
        auto* foldViewAux = new MechMainWindow::FoldSection(
            QStringLiteral("视图与显示辅助"), panel->bodyWidget(), QColor(), false);
        auto* cmbFollowBody = new QComboBox(foldViewAux);
        cmbFollowBody->setObjectName(QStringLiteral("mxAnimFollowBodyCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbFollowBody, 4);
        cmbFollowBody->addItem(QStringLiteral("不跟随 · 保持视角"), -1);
        for (const auto& bv : m_motionDoc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject bo = bv.toObject();
            if (bo.value(QStringLiteral("isFixed")).toBool(false))
                continue;
            cmbFollowBody->addItem(bo.value(QStringLiteral("name")).toString(),
                                   bo.value(QStringLiteral("id")).toInt(-1));
        }
        if (const int fbIdx = cmbFollowBody->findData(m_followBodyId); fbIdx >= 0)
            cmbFollowBody->setCurrentIndex(fbIdx);
        cmbFollowBody->setToolTip(QStringLiteral("在回放过程中保持相机视角锁定跟随指定运动构件质心"));

        auto* trailChk = new QCheckBox(QStringLiteral("显示运动体质心空间轨迹"), foldViewAux);
        trailChk->setObjectName(QStringLiteral("mxAnimShowCoMTrailChk"));
        trailChk->setChecked(m_showTrajectories);
        trailChk->setToolTip(QStringLiteral("在三维视口叠加全部活动构件的质心空间运动轨迹曲线"));
        auto* isoBandChk = new QCheckBox(QStringLiteral("12 级离散等值色带"), foldViewAux);
        isoBandChk->setChecked(m_discreteIsoBands);
        isoBandChk->setToolTip(QStringLiteral("在分级离散等值色带与连续平滑渐变云图之间切换"));
        auto* wireChk = new QCheckBox(QStringLiteral("叠加变形单元网格线"), foldViewAux);
        wireChk->setChecked(m_host.postRenderState ? m_host.postRenderState->showDeformedWireframe : true);
        wireChk->setToolTip(QStringLiteral("在柔性体动态变形云图表面叠加显示有限元网格边线"));

        foldViewAux->addRow(new PanelLabel(QStringLiteral("视角跟随:")), cmbFollowBody);
        foldViewAux->addRow(trailChk);
        foldViewAux->addRow(isoBandChk);
        foldViewAux->addRow(wireChk);
        foldViewAux->setRowVisible(isoBandChk, hasRealFlex);
        foldViewAux->setRowVisible(wireChk, hasRealFlex);
        panel->addSection(foldViewAux);

        // 根据勾选的标记点叠加三维空间运动轨迹
        auto refreshViewportPostOverlays = [=] {
            syncViewportSymbolsAndPostFrame();
            if (!m_host.postRenderState)
                return;

            if (m_hasSolvedResult && !m_lastResult.frames.empty() && !trackedMarkersPtr->isEmpty())
            {
                std::map<int, QVector3D> initPosMap;
                std::map<int, QQuaternion> initRotMap;
                for (const auto& bs : m_lastResult.frames.front().bodies)
                {
                    initPosMap[bs.bodyId] = QVector3D(float(bs.positionMm[0]), float(bs.positionMm[1]), float(bs.positionMm[2]));
                    QQuaternion q0(float(bs.rotation[0]), float(bs.rotation[1]), float(bs.rotation[2]), float(bs.rotation[3]));
                    if (q0.lengthSquared() < 1.0e-6f) q0 = QQuaternion();
                    q0.normalize();
                    initRotMap[bs.bodyId] = q0;
                }

                const int curF = currentAnimationFrameIndex();
                for (const auto& mv : m_motionDoc.collection(QStringLiteral("markers")))
                {
                    const QJsonObject mo = mv.toObject();
                    const int mid = mo.value(QStringLiteral("id")).toInt(-1);
                    if (!trackedMarkersPtr->contains(mid))
                        continue;
                    const int bid = mo.value(QStringLiteral("bodyId")).toInt(mo.value(QStringLiteral("targetBodyId")).toInt(-1));
                    const QJsonValue posVal = mo.contains(QStringLiteral("localPosition"))
                        ? mo.value(QStringLiteral("localPosition"))
                        : (mo.contains(QStringLiteral("origin")) ? mo.value(QStringLiteral("origin")) : mo.value(QStringLiteral("position")));
                    const QVector3D localOrigin = readVec3Json(posVal);
                    const QVector3D world0 = localOrigin;
                    const QVector3D bodyPos0 = initPosMap.count(bid)
                        ? initPosMap[bid]
                        : readVec3Json(m_motionDoc.entity(QStringLiteral("bodies"), bid).value(QStringLiteral("centerOfMass")));
                    const QQuaternion bodyRot0 = initRotMap.count(bid) ? initRotMap[bid] : QQuaternion();

                    MxRender::TrajectoryTrail3D trail;
                    trail.color = tracePalette->value(mid);
                    const MotionOcc::ResultChannel* positions=nullptr;
                    for(const auto& ch:m_lastResult.channels)
                        if(ch.sourceType=="markers" && ch.sourceId==mid && ch.variable=="Position" &&
                           ch.components==3 && ch.values.size()==3*m_lastResult.frames.size()) {positions=&ch;break;}
                    trail.points.reserve(m_lastResult.frames.size());
                    for (const auto& fr : m_lastResult.frames)
                    {
                        QVector3D ptW = world0;
                        if(positions) {
                            const auto* v=&positions->values[3*trail.points.size()];
                            ptW=QVector3D(float(v[0]),float(v[1]),float(v[2]));
                        } else if (bid >= 0)
                        {
                            for (const auto& bs : fr.bodies)
                            {
                                if (bs.bodyId == bid)
                                {
                                    QQuaternion q(float(bs.rotation[0]), float(bs.rotation[1]), float(bs.rotation[2]), float(bs.rotation[3]));
                                    if (q.lengthSquared() < 1.0e-6f) q = QQuaternion();
                                    q.normalize();
                                    const QVector3D curPos(float(bs.positionMm[0]), float(bs.positionMm[1]), float(bs.positionMm[2]));
                                    ptW = curPos + (q * bodyRot0.conjugated()).rotatedVector(world0 - bodyPos0);
                                    break;
                                }
                            }
                        }
                        trail.points.push_back(ptW);
                    }
                    trail.activePointIndex = curF;
                    m_host.postRenderState->trajectories.push_back(std::move(trail));
                }
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        };

        auto persistTrackedMarkers = [=] {
            *tracePalette=MotionTraceLegend::colors(*trackedMarkersPtr);
            MotionTraceLegend::update(*markerChksPtr,*tracePalette);
            if (m_activeScenarioId < 0)
                return;
            QJsonObject sc = m_motionDoc.entity(QStringLiteral("scenarios"), m_activeScenarioId);
            if (sc.isEmpty())
                return;
            QJsonArray arr;
            for (int mid : *trackedMarkersPtr)
                if (mid >= 0) arr.append(mid);
            sc[QStringLiteral("trackedMarkerIds")] = arr;
            MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("scenarios"), sc);
        };

        auto refreshHotspotSummary = [=] {
            if (!hasRealFlex || m_flexEvaluators.empty())
                return;
            updateFlexPeak();
            hotspotLbl->setText(formatHotspotCard());
            btnPeak->setEnabled(m_latestHotspotReport.valid);
            envelopeRow->setEnabled(m_latestHotspotReport.valid);
            envelopeButton->setChecked(m_showFlexEnvelope);
        };
        refreshHotspotSummary();

        auto syncSliderReadout = [=] {
            const int fIdx = currentAnimationFrameIndex();
            // 弯曲和夹点位置对应实际保存帧，无时刻含义的包络帧不叠加标记。
            QSet<int> cableIds;
            const auto* result=lastSolvedResult();
            if (result && !m_showFlexEnvelope) {
                for (size_t i=0;i<result->flexBodies.size();++i) {
                    const int body=result->flexBodies[i].bodyId;
                    if (body<=-10000 && body>-20000 &&
                        MxMotionCore::FlexFieldEnvelope::includes(m_contourFlexScope,int(i),body))
                        cableIds.insert(-10000-body);
                }
            }
            const auto marks=cableBends->displayBends(m_lastPreparedInput.document,result,m_contourFlexScope,
                                                       cableIds,fIdx,m_currentAnimTimeSec);
            std::vector<MxRender::TransientPointMarker3D> points;
            const bool inspectSegment=MotionOcc::CableField::Contour::field(int(m_contourQuantity));
            for (const auto& p:marks.violations) points.push_back({p,QColor(219,51,38),inspectSegment?4.5f:11.f});
            for (const auto& p:marks.selected) points.push_back({p,QColor(250,175,31),inspectSegment?5.f:12.f});
            setPanelTransientMarkers(points);
            envelopeButton->setChecked(m_showFlexEnvelope);
            envelopeButton->setText(m_showFlexEnvelope?"返回单帧":"峰值包络");
            scaleSpin->setEnabled(!m_showFlexEnvelope);
            const bool playing = isAnimationPlaying();
            QSignalBlocker b(frameSlider);
            const int count=m_hasSolvedResult?static_cast<int>(m_lastResult.frames.size()):0;
            if(frameSlider->maximum()!=std::max(0,count-1) || locator->isEnabled()!=(count>0))locator->refresh();
            frameSlider->setRange(0,std::max(0,count-1));
            frameSlider->setEnabled(count>=2);
            frameSlider->setValue(fIdx);
            timeLbl->setText(m_showFlexEnvelope?QString("节点峰值包络"):formatTimeText(fIdx));
            timeLbl->setToolTip(m_showFlexEnvelope || !count ? QString() :
                QString("第 %1 帧，共 %2 帧，时刻 %3 s").arg(fIdx+1).arg(count).arg(m_currentAnimTimeSec,0,'g',12));
            btnPlay->setEnabled(count >= 2 && !playing);
            btnPause->setEnabled(count >= 2 && playing);
            btnStop->setEnabled(count>0);
            btnExportVideo->setEnabled(count>=2);
            if (m_plotWidget)
            {
                if (chkFollowCurveMark->isChecked())
                    m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
                else
                    m_plotWidget->clearPlaybackCursor();
            }
            if (!trackedMarkersPtr->isEmpty())
                refreshViewportPostOverlays();
        };
        cableBends->onDeselect(syncSliderReadout);

        if (m_plotWidget)
        {
            if (m_hasSolvedResult && chkFollowCurveMark->isChecked())
                m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
            connect(m_plotWidget, &MxMotionPlotDockWidget::timeScrubRequested, panel, [=](double tSec) {
                if (!chkClickCurveJump->isChecked() || !m_hasSolvedResult)
                    return;
                setAnimationPlaying(false);
                seekAnimationTime(tSec);
            }, Qt::UniqueConnection);
        }

        connect(&m_animTimer, &QTimer::timeout, panel, syncSliderReadout);
        connect(this, &MxMotionWorkbench::playbackPositionChanged, panel, syncSliderReadout);

        connect(btnPlay, &QPushButton::clicked, panel, [=] {
            if (!m_hasSolvedResult || m_lastResult.frames.size()<2) return;
            if (!m_animLoop && currentAnimationFrameIndex() >= static_cast<int>(m_lastResult.frames.size()) - 1)
                seekAnimationFrame(0);
            setAnimationPlaying(true);
            syncSliderReadout();
        });
        connect(btnPause, &QPushButton::clicked, panel, [=] {
            setAnimationPlaying(false);
            syncSliderReadout();
        });
        connect(btnStop, &QPushButton::clicked, panel, [=] {
            setAnimationPlaying(false);
            seekAnimationFrame(0);
            syncSliderReadout();
        });
        connect(envelopeButton,&QPushButton::clicked,panel,[=](bool enabled) {
            setFlexEnvelopeVisible(enabled);
            syncSliderReadout();
        });
        connect(exportEnvelope,&QPushButton::clicked,panel,[=] {
            const auto path=QFileDialog::getSaveFileName(m_host.mainWindow,"导出节点包络","节点峰值包络.csv","CSV 文件 (*.csv)");
            if (path.isEmpty()) return;
            QString error;
            if (!exportFlexEnvelope(path,error))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"导出节点包络",error);
        });
        connect(btnPeak, &QPushButton::clicked, panel, [=] {
            setAnimationPlaying(false);
            jumpToPeakFlexHotspotFrame();
        });
        connect(frameSlider, &QSlider::valueChanged, panel, [this](int fIdx) {
            seekAnimationFrame(fIdx);
        });

        auto applySpeedText = [=](const QString& rawText) {
            QString s = rawText.trimmed();
            while (!s.isEmpty())
            {
                const QChar tail = s.at(s.size() - 1);
                if (tail == QLatin1Char('x') || tail == QLatin1Char('X') ||
                    tail == QChar(0x00D7) || tail == QChar(0x500D) || tail.isSpace())
                    s.chop(1);
                else
                    break;
            }
            const int spPos = s.indexOf(QLatin1Char(' '));
            if (spPos > 0) s = s.left(spPos);
            bool ok = false;
            double val = 0.0;
            const int slashPos = s.indexOf(QLatin1Char('/'));
            if (slashPos > 0 && slashPos + 1 < s.size())
            {
                bool okN = false, okD = false;
                const double num = s.left(slashPos).trimmed().toDouble(&okN);
                const double den = s.mid(slashPos + 1).trimmed().toDouble(&okD);
                if (okN && okD && den > 0.0) { val = num / den; ok = true; }
            }
            else
            {
                val = s.toDouble(&ok);
            }
            if (ok && std::isfinite(val) && val > 0.0)
            {
                setAnimationPlaySpeed(val);
            }
            QSignalBlocker sb(speedCombo);
            int matchedIdx = -1;
            for (int i = 0; i < speedCombo->count(); ++i)
            {
                if (std::abs(speedCombo->itemData(i).toDouble() - m_playSpeed) <= 1.0e-6 * std::max(1.0, m_playSpeed))
                {
                    matchedIdx = i;
                    break;
                }
            }
            if (matchedIdx >= 0)
                speedCombo->setCurrentIndex(matchedIdx);
            speedCombo->setEditText(formatPlaySpeedLabel(m_playSpeed));
        };
        connect(speedCombo, qOverload<int>(&QComboBox::activated), panel, [=](int idx) {
            if (idx >= 0 && idx < speedCombo->count() && speedCombo->itemData(idx).isValid())
            {
                setAnimationPlaySpeed(speedCombo->itemData(idx).toDouble());
                QSignalBlocker sb(speedCombo);
                speedCombo->setEditText(formatPlaySpeedLabel(m_playSpeed));
            }
            else
            {
                applySpeedText(speedCombo->currentText());
            }
        });
        if (auto* spdEdit = speedCombo->lineEdit())
        {
            connect(spdEdit, &QLineEdit::editingFinished, panel, [=] {
                applySpeedText(speedCombo->currentText());
            });
            connect(spdEdit, &QLineEdit::returnPressed, panel, [=] {
                applySpeedText(speedCombo->currentText());
                if (auto* ed = speedCombo->lineEdit())
                    ed->selectAll();
            });
        }
        connect(chkLoop, &QCheckBox::toggled, panel, [this](bool on) { setAnimationLoopEnabled(on); });
        connect(cmbFollowBody, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            m_followHasAnchor = false;
            setAnimationFollowBodyId(comboInt(cmbFollowBody, -1));
        });

        connect(chkAdaptiveScale, &QCheckBox::toggled, panel, [=](bool on) {
            m_contourAdaptiveScale = on;
            refreshViewportPostOverlays();
        });
        connect(qtyGroup,qOverload<int>(&QComboBox::currentIndexChanged),panel,[=] {
            refreshQuantities(qtyGroup->currentData().toInt());
            setContourQuantity(m_contourQuantity);
            refreshHotspotSummary();
            syncSliderReadout();
            refreshViewportPostOverlays();
        });
        connect(qtyCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            setContourQuantity(static_cast<MxMotionCore::FlexDynamicQuantity>(qtyCombo->currentData().toInt()));
            chkAdaptiveScale->setEnabled(m_contourQuantity!=FlexReview::Q::CableBendUse);
            refreshHotspotSummary();
            syncSliderReadout();
            refreshViewportPostOverlays();
        });
        connect(scopeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const int scopeVal = comboInt(scopeCombo, -1);
            m_showFlexEnvelope=false;
            m_contourFlexScope = scopeVal;
            refreshQuantities();
            if (scopeVal >= 0 && static_cast<std::size_t>(scopeVal) < m_lastResult.flexBodies.size())
                applyTemporaryFlexFocusGhosting(m_lastResult.flexBodies[static_cast<std::size_t>(scopeVal)].bodyId);
            else
                restoreTemporaryFlexFocusGhosting();
            refreshHotspotSummary();
            syncSliderReadout();
            refreshViewportPostOverlays();
        });
        connect(cmapCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            setContourColormap(static_cast<MxRender::ContourColormapKind>(cmapCombo->currentData().toInt()),
                               isoBandChk->isChecked());
            refreshViewportPostOverlays();
        });
        connect(isoBandChk, &QCheckBox::toggled, panel, [=](bool on) {
            setContourColormap(m_colormapKind, on);
            refreshViewportPostOverlays();
        });
        connect(wireChk, &QCheckBox::toggled, panel, [=](bool on) {
            if (m_host.postRenderState) m_host.postRenderState->showDeformedWireframe = on;
            refreshViewportPostOverlays();
        });
        connect(scaleSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double val) {
            setDeformationScale(val);
            refreshViewportPostOverlays();
        });

        connect(btnExportImage, &QPushButton::clicked, panel, [=] {
            MxMotionExt::MotionMediaExporter::exportViewportImageInteractive(
                m_host.mainWindow ? static_cast<QWidget*>(m_host.mainWindow) : static_cast<QWidget*>(panel),
                QStringLiteral("motion_viewport"),
                timeLbl->text());
        });
        connect(btnExportVideo, &QPushButton::clicked, panel, [this] { openVideoExportDialog(); });

        connect(chkFollowCurveMark, &QCheckBox::toggled, panel, [=](bool on) {
            if (!m_plotWidget)
                return;
            if (on)
                m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
            else
                m_plotWidget->clearPlaybackCursor();
        });

        connect(chkShowSymbols, &QCheckBox::toggled, panel, [=](bool on) {
            m_animShowSymbols = on;
            if (m_host.postRenderState)
                m_host.postRenderState->showMultibodySymbols = on;
            refreshViewportPostOverlays();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(trailChk, &QCheckBox::toggled, panel, [=](bool on) {
            m_showTrajectories = on;
            refreshViewportPostOverlays();
        });
        for (QCheckBox* mChk : *markerChksPtr)
        {
            connect(mChk, &QCheckBox::toggled, panel, [=](bool on) {
                const int mid = mChk->property("mxMarkerId").isValid() ? mChk->property("mxMarkerId").toInt() : -1;
                if (on) trackedMarkersPtr->insert(mid);
                else trackedMarkersPtr->remove(mid);
                persistTrackedMarkers();
                refreshViewportPostOverlays();
            });
        }
        connect(btnClearTraces, &QPushButton::clicked, panel, [=] {
            trackedMarkersPtr->clear();
            for (QCheckBox* mChk : *markerChksPtr)
            {
                QSignalBlocker bm(mChk);
                mChk->setChecked(false);
            }
            if (m_showTrajectories)
            {
                m_showTrajectories = false;
                QSignalBlocker bt(trailChk);
                trailChk->setChecked(false);
            }
            persistTrackedMarkers();
            refreshViewportPostOverlays();
        });

        // 1:1 对齐原版 uneditAnimationPanel：退出面板时停止定时器、恢复构件初始装配位姿、恢复前处理三维多体符号显示、收起云图图例并移除曲线跟随游标
        panel->setTeardownCallback([this,cableBends] {
            setAnimationPlaying(false);
            cableBends->clear();
            setPanelTransientMarkers({});
            m_postPlaybackViewActive = false;
            if (m_host.postRenderState)
                m_host.postRenderState->showMultibodySymbols = true;
            m_currentAnimTimeSec = (m_hasSolvedResult && !m_lastResult.frames.empty())
                ? m_lastResult.frames.front().seconds
                : 0.0;
            restoreTemporaryFlexFocusGhosting();
            if (m_plotWidget)
                m_plotWidget->clearPlaybackCursor();
            syncViewportSymbolsAndPostFrame();
        });

        refreshViewportPostOverlays();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
        cableBends->bindOptimization(makeCalcEdit(10.,"mm",true,cableStudy),
            [this](const QJsonObject& before,const QJsonObject& after) {
                if (isHistoricalResult() || !lastSolvedResult()) return false;
                auto next=m_motionDoc;
                if (!MotionOcc::CableArchStudy::replace(next,before,after)) return false;
                setAnimationPlaying(false);
                commitMotionDocument(std::move(next),QStringLiteral("优化线缆余量"));
                return true;
            },[this]{return m_plotWidget && m_plotWidget->isVisible();});
        cableBends->bindContour(qtyCombo,qtyGroup,[this](int id) {
            auto* vp=m_host.primaryViewport;
            const auto* result=lastSolvedResult();
            if (!vp || !result) return;
            if (id==-1) {CableView::scene(vp);return;}
                CableView::Extent projected(vp->camera());
            MxGeo::BBox3D box;
            bool any=false;
            for (const auto& body:result->flexBodies) if (body.bodyId<=-10000 && body.bodyId>-20000 && (id==-2 || -10000-body.bodyId==id))
                for (const auto& frame:body.nodePositions)
                    for (size_t k=0;k+2<frame.size();k+=3) {
                        const auto p=QVector3D(float(frame[k]),float(frame[k+1]),float(frame[k+2]));
                        if (!qIsFinite(p.lengthSquared())) continue;
                        projected.add(p);
                        if (!any) {box.minPt=box.maxPt=p;any=true;}
                        for (int j=0;j<3;++j) {
                            box.minPt[j]=std::min(box.minPt[j],p[j]);
                            box.maxPt[j]=std::max(box.maxPt[j],p[j]);
                        }
                    }
            if (!any) return;
            const float margin=.045f*(box.maxPt-box.minPt).length();
            box.minPt-=QVector3D(margin,margin,margin);
            box.maxPt+=QVector3D(margin,margin,margin);
            vp->camera().fitBounds(box);
                projected.apply(vp,1.24f);
            vp->update();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        syncSliderReadout();
        if (dynamics) {
            if (auto* mode=cableStudy->findChild<QComboBox*>("mxCableStudyMode")) mode->setCurrentIndex(4);
        }
    }

    namespace
    {
        QColor modalJetColor(double t)
        {
            t = std::clamp(t, 0.0, 1.0);
            const double r = std::clamp(1.5 - std::abs(4.0 * t - 3.0), 0.0, 1.0);
            const double g = std::clamp(1.5 - std::abs(4.0 * t - 2.0), 0.0, 1.0);
            const double b = std::clamp(1.5 - std::abs(4.0 * t - 1.0), 0.0, 1.0);
            return QColor::fromRgbF(r, g, b);
        }

        QString modalBasisKindLabel(const QString& kind)
        {
            if (kind == QLatin1String("FixedInterface+ResidualVector") || kind == QLatin1String("MNF+ResidualVector"))
                return QStringLiteral("固定接口与残余矢量增广模态基 · Craig-Bampton + Residual Vector");
            if (kind == QLatin1String("FixedInterface"))
                return QStringLiteral("固定接口模态基 · Craig-Bampton 附着区夹持");
            if (kind == QLatin1String("FreeBody"))
                return QStringLiteral("自由体模态基");
            if (kind == QLatin1String("MNF"))
                return QStringLiteral("外部 MNF 模态中性文件基");
            return kind.isEmpty() ? QStringLiteral("柔性体固有模态基") : kind;
        }

        // 独立双栏 1080x720 检视窗专用：轻量三维正交轨迹球振型云图画布（支持旋转、平移、滚轮缩放与附着接口节点标记）
        class ModalMeshPreviewCanvas final : public QWidget
        {
        public:
            struct MarkerGlyph
            {
                std::array<double, 3> pos{};
                QColor color;
            };

            explicit ModalMeshPreviewCanvas(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(420, 320);
                setMouseTracking(true);
            }

            void setMesh(std::vector<double> positions,
                         std::vector<int> surfaceTris,
                         std::vector<double> scalars,
                         std::vector<MarkerGlyph> markers = {})
            {
                m_positions = std::move(positions);
                m_tris = std::move(surfaceTris);
                m_scalars = std::move(scalars);
                m_markers = std::move(markers);
                if (!m_fitted && !m_positions.empty())
                    fitView();
                update();
            }

            void fitView()
            {
                if (m_positions.size() < 3)
                    return;
                std::array<double, 3> lo{m_positions[0], m_positions[1], m_positions[2]};
                std::array<double, 3> hi = lo;
                for (std::size_t i = 0; i + 2 < m_positions.size(); i += 3)
                {
                    for (int d = 0; d < 3; ++d)
                    {
                        lo[d] = std::min(lo[d], m_positions[i + d]);
                        hi[d] = std::max(hi[d], m_positions[i + d]);
                    }
                }
                for (const auto& mk : m_markers)
                {
                    for (int d = 0; d < 3; ++d)
                    {
                        lo[d] = std::min(lo[d], mk.pos[d]);
                        hi[d] = std::max(hi[d], mk.pos[d]);
                    }
                }
                m_center = QVector3D(float(0.5 * (lo[0] + hi[0])),
                                     float(0.5 * (lo[1] + hi[1])),
                                     float(0.5 * (lo[2] + hi[2])));
                const double span = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1.0});
                m_span = span * 1.35;
                m_pan = QPointF(0.0, 0.0);
                m_fitted = true;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.fillRect(rect(), MxFunctions::UiPalette::panel());

                if (m_positions.size() < 3)
                {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(rect(), Qt::AlignCenter, QStringLiteral("暂无可显示的模态网格"));
                    return;
                }

                QMatrix4x4 rot;
                rot.rotate(m_pitch, 1.0f, 0.0f, 0.0f);
                rot.rotate(m_yaw, 0.0f, 0.0f, 1.0f);

                const double scale = std::min(width(), height()) / std::max(m_span, 1.0e-6);
                const QPointF screenCenter(width() * 0.5 + m_pan.x(), height() * 0.5 + m_pan.y());

                const std::size_t nNodes = m_positions.size() / 3;
                std::vector<QVector3D> eyePts(nNodes);
                std::vector<QPointF> scrPts(nNodes);
                for (std::size_t i = 0; i < nNodes; ++i)
                {
                    const QVector3D w{static_cast<float>(m_positions[3 * i]),
                                      static_cast<float>(m_positions[3 * i + 1]),
                                      static_cast<float>(m_positions[3 * i + 2])};
                    const QVector3D e = rot.map(w - m_center);
                    eyePts[i] = e;
                    scrPts[i] = QPointF(screenCenter.x() + e.x() * scale,
                                        screenCenter.y() - e.y() * scale);
                }

                double maxS = 1.0e-12;
                for (double s : m_scalars)
                    maxS = std::max(maxS, s);

                if (!m_tris.empty())
                {
                    struct TriDraw { float depth; int a, b, c; QColor fill; };
                    std::vector<TriDraw> drawList;
                    drawList.reserve(m_tris.size() / 3);
                    const QVector3D lightDir = QVector3D(0.35f, 0.45f, 0.82f).normalized();
                    for (std::size_t t = 0; t + 2 < m_tris.size(); t += 3)
                    {
                        const int ia = m_tris[t], ib = m_tris[t + 1], ic = m_tris[t + 2];
                        if (ia < 0 || ib < 0 || ic < 0 ||
                            std::size_t(ia) >= nNodes || std::size_t(ib) >= nNodes || std::size_t(ic) >= nNodes)
                            continue;
                        const QVector3D& ea = eyePts[static_cast<std::size_t>(ia)];
                        const QVector3D& eb = eyePts[static_cast<std::size_t>(ib)];
                        const QVector3D& ec = eyePts[static_cast<std::size_t>(ic)];
                        const QVector3D n = QVector3D::normal(eb - ea, ec - ea);
                        const double shade = 0.42 + 0.58 * std::abs(double(QVector3D::dotProduct(n, lightDir)));
                        double sVal = 0.0;
                        if (m_scalars.size() == nNodes)
                            sVal = (m_scalars[static_cast<std::size_t>(ia)] +
                                    m_scalars[static_cast<std::size_t>(ib)] +
                                    m_scalars[static_cast<std::size_t>(ic)]) / (3.0 * maxS);
                        const QColor base = m_scalars.empty() ? QColor(150, 180, 215) : modalJetColor(sVal);
                        const QColor shaded(int(std::clamp(base.red() * shade, 0.0, 255.0)),
                                            int(std::clamp(base.green() * shade, 0.0, 255.0)),
                                            int(std::clamp(base.blue() * shade, 0.0, 255.0)));
                        drawList.push_back({(ea.z() + eb.z() + ec.z()) / 3.0f, ia, ib, ic, shaded});
                    }
                    std::sort(drawList.begin(), drawList.end(),
                              [](const TriDraw& l, const TriDraw& r) { return l.depth < r.depth; });
                    p.setPen(QPen(QColor(40, 50, 65, 45), 0.6));
                    for (const auto& td : drawList)
                    {
                        const QPointF poly[3] = {
                            scrPts[static_cast<std::size_t>(td.a)],
                            scrPts[static_cast<std::size_t>(td.b)],
                            scrPts[static_cast<std::size_t>(td.c)]
                        };
                        p.setBrush(td.fill);
                        p.drawPolygon(poly, 3);
                    }
                }
                else
                {
                    for (std::size_t i = 0; i < nNodes; ++i)
                    {
                        const double sVal = (i < m_scalars.size()) ? (m_scalars[i] / maxS) : 0.0;
                        p.setPen(Qt::NoPen);
                        p.setBrush(m_scalars.empty() ? QColor(70, 130, 190) : modalJetColor(sVal));
                        p.drawEllipse(scrPts[i], 2.5, 2.5);
                    }
                }

                for (const auto& mk : m_markers)
                {
                    const QVector3D w(float(mk.pos[0]), float(mk.pos[1]), float(mk.pos[2]));
                    const QVector3D e = rot.map(w - m_center);
                    const QPointF sp(screenCenter.x() + e.x() * scale, screenCenter.y() - e.y() * scale);
                    p.setPen(QPen(Qt::white, 1.5));
                    p.setBrush(mk.color);
                    p.drawEllipse(sp, 5.0, 5.0);
                }

                if (!m_scalars.empty())
                {
                    const QRect bar(width() - 28, 24, 14, std::max(80, height() - 64));
                    for (int y = 0; y < bar.height(); ++y)
                    {
                        const double ratio = 1.0 - double(y) / std::max(1, bar.height() - 1);
                        p.setPen(modalJetColor(ratio));
                        p.drawLine(bar.left(), bar.top() + y, bar.right(), bar.top() + y);
                    }
                    p.setPen(QColor(90, 100, 110));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(bar);
                    p.drawText(bar.left() - 34, bar.top() + 10, QStringLiteral("1.0"));
                    p.drawText(bar.left() - 34, bar.bottom(), QStringLiteral("0.0"));
                }
            }

            void mousePressEvent(QMouseEvent* e) override
            {
                m_lastPos = e->pos();
            }

            void mouseMoveEvent(QMouseEvent* e) override
            {
                const QPoint delta = e->pos() - m_lastPos;
                m_lastPos = e->pos();
                if (e->buttons() & Qt::LeftButton)
                {
                    m_yaw += delta.x() * 0.6f;
                    m_pitch = std::clamp(m_pitch + delta.y() * 0.6f, -175.0f, 5.0f);
                    update();
                }
                else if (e->buttons() & (Qt::RightButton | Qt::MiddleButton))
                {
                    m_pan += QPointF(delta.x(), delta.y());
                    update();
                }
            }

            void wheelEvent(QWheelEvent* e) override
            {
                const double factor = (e->angleDelta().y() > 0) ? 1.14 : 0.88;
                m_span = std::clamp(m_span * factor, 1.0e-3, 1.0e9);
                update();
            }

        private:
            std::vector<double> m_positions;
            std::vector<int> m_tris;
            std::vector<double> m_scalars;
            std::vector<MarkerGlyph> m_markers;
            QVector3D m_center{0.0f, 0.0f, 0.0f};
            double m_span = 100.0;
            float m_yaw = -38.0f;
            float m_pitch = -62.0f;
            QPointF m_pan{0.0, 0.0};
            QPoint m_lastPos;
            bool m_fitted = false;
        };
    } // namespace

    void MxMotionWorkbench::openModalInspectorPanel(int autoFlexId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        if (autoFlexId != -999)
        {
            QString err;
            MotionOcc::RigidFlexResult modalRes;
            if (!inspectAutoFlexModes(autoFlexId, modalRes, &err))
            {
                if(err.isEmpty())err=QStringLiteral("请先定义柔性体并检查体网格与接口节点。");
                logMessage(QStringLiteral("[模态检查器] ") + err);
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,QStringLiteral("模态检查器"),err);
                return;
            }
            m_modalPreviewData = std::move(modalRes);
        }

        m_modalPreviewModeIdx = 0;
        m_modalPreviewPhase = 0.0;
        const int previewBodyId = m_modalPreviewData.bodyId;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("柔性体固有模态振型检查器"), false);
        panel->setObjectName(QStringLiteral("mMotionModalInspectorPanel"));
        panel->setCommitBarVisible(false);

        const auto& basis = m_modalPreviewData.modalBasis;
        const int totalM = static_cast<int>(basis.frequenciesHz.size());
        const int resM = std::clamp(basis.residualModeCount, 0, totalM);
        const int normalM = totalM - resM;

        auto* modalSec = new MechMainWindow::FoldSection(QStringLiteral("固有频率、周期与模态阶次"), panel->bodyWidget());
        auto* lblBasisDesc = new QLabel(
            resM > 0
                ? QStringLiteral("%1 · 节点 %2 个 · 共 %3 阶 · 主模态 %4 + 残余矢量 %5")
                      .arg(modalBasisKindLabel(basis.kind))
                      .arg(m_modalPreviewData.referenceNodes.size() / 3)
                      .arg(totalM).arg(normalM).arg(resM)
                : QStringLiteral("%1 · 节点 %2 个 · 共 %3 阶模态")
                      .arg(modalBasisKindLabel(basis.kind))
                      .arg(m_modalPreviewData.referenceNodes.size() / 3)
                      .arg(totalM),
            modalSec);
        lblBasisDesc->setWordWrap(true);

        auto* table = new QTableWidget(totalM, 4, modalSec);
        table->setObjectName(QStringLiteral("mxModalFrequenciesTable"));
        table->setHorizontalHeaderLabels({
            QStringLiteral("阶次"), QStringLiteral("频率 / Hz"),
            QStringLiteral("周期 / ms"), QStringLiteral("模态类型")
        });
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->setVisible(false);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setMinimumHeight(186);

        for (int m = 0; m < totalM; ++m)
        {
            const bool isRes = (resM > 0 && m >= normalM);
            const double fHz = basis.frequenciesHz[static_cast<std::size_t>(m)];
            const double periodMs = (fHz > 1.0e-6) ? (1000.0 / fHz) : 0.0;
            const int dispId = (std::size_t(m) < basis.sourceModeIds.size())
                ? basis.sourceModeIds[static_cast<std::size_t>(m)]
                : (m + 1);
            table->setItem(m, 0, new QTableWidgetItem(QStringLiteral("第 %1 阶").arg(dispId)));
            table->setItem(m, 1, new QTableWidgetItem(QString::number(fHz, 'f', 2)));
            table->setItem(m, 2, new QTableWidgetItem(periodMs > 0.0 ? QString::number(periodMs, 'f', 3) : QStringLiteral("-")));
            table->setItem(m, 3, new QTableWidgetItem(isRes ? QStringLiteral("静力残余模态") : QStringLiteral("固定界面主模态")));
        }
        if (totalM > 0)
            table->selectRow(0);

        auto* ampSpin = new QDoubleSpinBox(modalSec);
        ampSpin->setRange(1.0, 200.0);
        ampSpin->setSuffix(QStringLiteral(" ×"));
        ampSpin->setValue(m_deformScale);

        auto* speedEdit = makeCalcEdit(0.6, QStringLiteral("Hz"), true, modalSec);
        speedEdit->setToolTip(QStringLiteral("简谐振型动画演示振荡频率，默认 0.6 Hz"));

        auto* phaseSlider = new QSlider(Qt::Horizontal, modalSec);
        phaseSlider->setObjectName(QStringLiteral("mxModalPhaseSlider"));
        phaseSlider->setRange(-180, 180);
        phaseSlider->setValue(90);
        auto* lblPhase = new QLabel(QStringLiteral("90° · 幅值系数 +1.00"), modalSec);

        auto* btnAnimMode = new QPushButton(QStringLiteral("动态振型简谐演示"), modalSec);
        btnAnimMode->setCheckable(true);
        btnAnimMode->setToolTip(QStringLiteral("开启或暂停当前所选模态阶次的三维简谐振型动画"));
        MxMotionExt::styleMotionSecondaryButton(btnAnimMode, false);

        modalSec->addRow(lblBasisDesc);
        modalSec->addRow(table);
        modalSec->addRow(QStringLiteral("振型放大:"), ampSpin);
        modalSec->addRow(QStringLiteral("动画频率:"), speedEdit);
        modalSec->addRow(QStringLiteral("振型相位:"), phaseSlider);
        modalSec->addRow(QStringLiteral("当前相位:"), lblPhase);
        modalSec->addRow(btnAnimMode);
        panel->addSection(modalSec);

        // 附着接口节点表与 1080x720 独立双栏检视窗入口
        auto* attachSec = new MechMainWindow::FoldSection(QStringLiteral("附着接口节点与双栏检视"), panel->bodyWidget());
        auto* chkShowAttach = new QCheckBox(QStringLiteral("显示附着接口节点"), attachSec);
        chkShowAttach->setChecked(true);

        auto populateAttachmentTable = [this](QTableWidget* patchTbl) {
            const auto& groups = m_modalPreviewData.modalBasis.attachmentGroups;
            patchTbl->setRowCount(static_cast<int>(groups.size()));
            for (int g = 0; g < static_cast<int>(groups.size()); ++g)
            {
                QStringList ids;
                for (int n : groups[static_cast<std::size_t>(g)])
                {
                    const int dispNode = (n >= 0 && std::size_t(n) < m_modalPreviewData.sourceNodeIds.size())
                        ? m_modalPreviewData.sourceNodeIds[static_cast<std::size_t>(n)]
                        : (n + 1);
                    ids.append(QString::number(dispNode));
                }
                patchTbl->setItem(g, 0, new QTableWidgetItem(QString::number(g + 1)));
                patchTbl->setItem(g, 1, new QTableWidgetItem(QString::number(ids.size())));
                patchTbl->setItem(g, 2, new QTableWidgetItem(ids.join(QStringLiteral(", "))));
            }
        };

        auto* patchTable = new QTableWidget(0, 3, attachSec);
        patchTable->setObjectName(QStringLiteral("mxModalAttachmentPatchTable"));
        patchTable->setHorizontalHeaderLabels({
            QStringLiteral("接口组"), QStringLiteral("节点数"), QStringLiteral("节点列表")
        });
        patchTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        patchTable->verticalHeader()->setVisible(false);
        patchTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        patchTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        patchTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        patchTable->setMaximumHeight(124);
        populateAttachmentTable(patchTable);

        auto* btnOpenDualDlg = new QPushButton(QStringLiteral("独立双栏振型检视窗..."), attachSec);
        btnOpenDualDlg->setObjectName(QStringLiteral("mxModalOpenDualWindowBtn"));
        btnOpenDualDlg->setToolTip(QStringLiteral("打开 1080×720 独立双栏窗口同时检视模态频率表与三维动态振型"));
        MxMotionExt::styleMotionPrimaryButton(btnOpenDualDlg, false);

        auto* btnExportCsv = new QPushButton(QStringLiteral("导出频率与节点振型 CSV…"), attachSec);
        btnExportCsv->setObjectName(QStringLiteral("mxModalExportCsvBtn"));
        btnExportCsv->setToolTip(QStringLiteral("导出各阶频率、参考节点坐标、原始振型和归一化振型分量"));
        MxMotionExt::styleMotionSecondaryButton(btnExportCsv, false);

        auto* btnExitMode = new QPushButton(QStringLiteral("退出模态预览"), attachSec);
        btnExitMode->setToolTip(QStringLiteral("停止模态振型叠加显示并恢复构件原始几何构型"));
        MxMotionExt::styleMotionSecondaryButton(btnExitMode, false);

        attachSec->addRow(chkShowAttach);
        attachSec->addRow(patchTable);
        attachSec->addRow(btnOpenDualDlg);
        attachSec->addRow(btnExportCsv);
        attachSec->addRow(btnExitMode);
        panel->addSection(attachSec);

        auto refreshViewportAttachmentMarkers = [=] {
            if (!chkShowAttach->isChecked())
            {
                setPanelTransientMarkers({});
                return;
            }
            std::vector<MxRender::TransientPointMarker3D> markers;
            const auto& groups = m_modalPreviewData.modalBasis.attachmentGroups;
            const auto& refNodes = m_modalPreviewData.referenceNodes;
            for (std::size_t g = 0; g < groups.size(); ++g)
            {
                const QColor col = QColor::fromHsv(static_cast<int>(g * 77) % 360, 225, 235);
                for (int idx : groups[g])
                {
                    if (idx >= 0 && std::size_t(3 * idx + 2) < refNodes.size())
                    {
                        const QVector3D pt(static_cast<float>(refNodes[static_cast<std::size_t>(3 * idx)]),
                                           static_cast<float>(refNodes[static_cast<std::size_t>(3 * idx + 1)]),
                                           static_cast<float>(refNodes[static_cast<std::size_t>(3 * idx + 2)]));
                        markers.push_back({pt, col, 4.4f});
                    }
                }
            }
            setPanelTransientMarkers(markers);
        };

        auto applyAnimFreqHz = [=] {
            const double freqHz = std::clamp(speedEdit->value(), 0.05, 10.0);
            // m_modalPreviewPhase 每增加 2.0 对应 cos(phase * pi) 一个完整周期，底层步进 1.8 * m_playSpeed / s => 0.9 * m_playSpeed Hz
            setAnimationPlaySpeed(freqHz / 0.9);
        };

        connect(table, &QTableWidget::currentCellChanged, panel, [=](int curRow, int, int, int) {
            if (curRow >= 0)
            {
                m_modalPreviewModeIdx = curRow;
                m_modalPreviewPhase = (90.0 - phaseSlider->value()) / 180.0;
                syncViewportSymbolsAndPostFrame();
            }
        });
        connect(ampSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [this](double val) {
            setDeformationScale(val);
        });
        connect(speedEdit, &QLineEdit::editingFinished, panel, applyAnimFreqHz);
        connect(phaseSlider, &QSlider::valueChanged, panel, [=](int deg) {
            m_modalPreviewPhase = (90.0 - deg) / 180.0;
            const double ph = std::cos(m_modalPreviewPhase * 3.14159265358979323846);
            lblPhase->setText(QStringLiteral("%1° · 幅值系数 %2").arg(deg).arg(ph, 0, 'f', 2));
            syncViewportSymbolsAndPostFrame();
        });
        connect(chkShowAttach, &QCheckBox::toggled, panel, [=](bool) {
            refreshViewportAttachmentMarkers();
        });
        connect(btnAnimMode, &QPushButton::toggled, panel, [=](bool on) {
            if (on)
                applyAnimFreqHz();
            setAnimationPlaying(on);
        });

        connect(btnOpenDualDlg, &QPushButton::clicked, panel, [=] {
            auto* dialog = new MechMainWindow::mFramelessDialog(MxMotionExt::motionDialogParent(m_host.mainWindow));
            dialog->setObjectName(QStringLiteral("mxStandaloneModalInspectorDialog"));
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setWindowTitle(QStringLiteral("柔性体真实模态与振型检查器"));
            dialog->resize(1080, 720);

            struct DualInspectorState
            {
                MotionOcc::RigidFlexResult data;
                QTableWidget* freqTbl = nullptr;
                QTableWidget* patchTbl = nullptr;
                MxFunctions::mCalcLineEdit* ampEd = nullptr;
                MxFunctions::mCalcLineEdit* spdEd = nullptr;
                QSlider* phSlider = nullptr;
                QCheckBox* attachChk = nullptr;
                QPushButton* playBtn = nullptr;
                QLabel* statusLbl = nullptr;
                ModalMeshPreviewCanvas* canvas = nullptr;
                QTimer* timer = nullptr;
                QElapsedTimer clock;
            };
            auto st = std::make_shared<DualInspectorState>();
            st->data = m_modalPreviewData;

            auto* rootLayout = new QVBoxLayout();
            auto* splitter = new QSplitter(dialog);
            rootLayout->addWidget(splitter, 1);

            auto* leftPane = new QWidget(splitter);
            auto* leftLayout = new QVBoxLayout(leftPane);

            auto* descLbl = new QLabel(lblBasisDesc->text(), leftPane);
            descLbl->setWordWrap(true);
            leftLayout->addWidget(descLbl);

            st->freqTbl = new QTableWidget(totalM, 3, leftPane);
            st->freqTbl->setHorizontalHeaderLabels({
                QStringLiteral("阶次"), QStringLiteral("固有频率 / Hz"), QStringLiteral("周期 / s")
            });
            st->freqTbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            st->freqTbl->setSelectionMode(QAbstractItemView::SingleSelection);
            st->freqTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
            st->freqTbl->verticalHeader()->hide();
            st->freqTbl->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            for (int m = 0; m < totalM; ++m)
            {
                const double f = st->data.modalBasis.frequenciesHz[static_cast<std::size_t>(m)];
                const int modeId = (std::size_t(m) < st->data.modalBasis.sourceModeIds.size())
                    ? st->data.modalBasis.sourceModeIds[static_cast<std::size_t>(m)]
                    : (m + 1);
                const bool isRes = (resM > 0 && m >= normalM);
                const QString mTxt = (resM > 0)
                    ? QStringLiteral("%1 [%2]").arg(modeId).arg(isRes ? QStringLiteral("残余矢量") : QStringLiteral("主模态"))
                    : QString::number(modeId);
                st->freqTbl->setItem(m, 0, new QTableWidgetItem(mTxt));
                st->freqTbl->setItem(m, 1, new QTableWidgetItem(QString::number(f, 'g', 8)));
                st->freqTbl->setItem(m, 2, new QTableWidgetItem(f > 1.0e-12 ? QString::number(1.0 / f, 'g', 6) : QStringLiteral("—")));
            }
            if (totalM > 0)
                st->freqTbl->selectRow(std::clamp(m_modalPreviewModeIdx, 0, totalM - 1));
            leftLayout->addWidget(st->freqTbl, 2);

            double initSpan = 10.0;
            if (st->data.referenceNodes.size() >= 3)
            {
                for (int d = 0; d < 3; ++d)
                {
                    double lo = st->data.referenceNodes[static_cast<std::size_t>(d)], hi = lo;
                    for (std::size_t n = 0; n < st->data.referenceNodes.size() / 3; ++n)
                    {
                        lo = std::min(lo, st->data.referenceNodes[3 * n + static_cast<std::size_t>(d)]);
                        hi = std::max(hi, st->data.referenceNodes[3 * n + static_cast<std::size_t>(d)]);
                    }
                    initSpan = std::max(initSpan, hi - lo);
                }
            }

            auto* form = new QFormLayout();
            st->ampEd = makeCalcEdit(std::max(1.0e-3, initSpan * 0.06), QStringLiteral("mm"), true, leftPane);
            st->spdEd = makeCalcEdit(std::clamp(speedEdit->value(), 0.05, 10.0), QStringLiteral("Hz"), true, leftPane);
            st->phSlider = new QSlider(Qt::Horizontal, leftPane);
            st->phSlider->setRange(-1000, 1000);
            st->phSlider->setValue(1000);
            form->addRow(QStringLiteral("峰值幅值:"), st->ampEd);
            form->addRow(QStringLiteral("动画频率:"), st->spdEd);
            form->addRow(QStringLiteral("振型相位:"), st->phSlider);
            leftLayout->addLayout(form);

            st->playBtn = new QPushButton(QStringLiteral("播放振型动画"), leftPane);
            st->playBtn->setToolTip(QStringLiteral("播放或暂停独立检视窗内的模态简谐振型动画"));
            MxMotionExt::styleMotionSecondaryButton(st->playBtn, false);
            leftLayout->addWidget(st->playBtn);

            st->attachChk = new QCheckBox(QStringLiteral("显示附着接口节点"), leftPane);
            st->attachChk->setChecked(chkShowAttach->isChecked());
            leftLayout->addWidget(st->attachChk);

            st->patchTbl = new QTableWidget(0, 3, leftPane);
            st->patchTbl->setHorizontalHeaderLabels({
                QStringLiteral("接口组"), QStringLiteral("节点数"), QStringLiteral("节点列表")
            });
            st->patchTbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
            st->patchTbl->verticalHeader()->hide();
            st->patchTbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
            st->patchTbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            st->patchTbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
            populateAttachmentTable(st->patchTbl);
            leftLayout->addWidget(st->patchTbl, 1);

            st->canvas = new ModalMeshPreviewCanvas(splitter);
            splitter->addWidget(leftPane);
            splitter->addWidget(st->canvas);
            splitter->setStretchFactor(1, 2);
            splitter->setSizes({390, 670});

            st->statusLbl = new QLabel(dialog);
            st->statusLbl->setWordWrap(true);
            rootLayout->addWidget(st->statusLbl);

            auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
            MxMotionExt::localizeDialogButtonBox(btnBox);
            if (auto* closeB = btnBox->button(QDialogButtonBox::Close))
                closeB->setToolTip(QStringLiteral("关闭独立模态振型检视窗口"));
            auto* dlgExportBtn = btnBox->addButton(QStringLiteral("导出频率与振型 CSV…"), QDialogButtonBox::ActionRole);
            auto* dlgFitBtn    = btnBox->addButton(QStringLiteral("适屏显示"), QDialogButtonBox::ActionRole);
            dlgExportBtn->setToolTip(QStringLiteral("导出各阶频率、参考节点坐标、原始振型和归一化振型分量"));
            dlgFitBtn->setToolTip(QStringLiteral("缩放独立检视视口使柔性体网格适屏居中显示"));
            MxMotionExt::styleMotionSecondaryButton(dlgExportBtn, true);
            MxMotionExt::styleMotionSecondaryButton(dlgFitBtn, true);
            rootLayout->addWidget(btnBox);
            dialog->setExternalLayout(rootLayout, true);

            st->timer = new QTimer(dialog);
            st->timer->setInterval(30);

            auto redrawCanvas = [st] {
                QString err;
                if (!MotionOcc::validateFlexModes(st->data, err))
                {
                    st->statusLbl->setText(err);
                    return;
                }
                const int modeRow = std::max(0, st->freqTbl->currentRow());
                const double ampMm = std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(st->ampEd, 1.0));
                MotionOcc::FlexModeSample sample;
                if (!MotionOcc::sampleFlexMode(st->data, modeRow, ampMm, st->phSlider->value() / 1000.0, sample, err))
                {
                    st->statusLbl->setText(err);
                    return;
                }
                std::vector<ModalMeshPreviewCanvas::MarkerGlyph> markers;
                if (st->attachChk->isChecked())
                {
                    const auto& groups = st->data.modalBasis.attachmentGroups;
                    for (std::size_t g = 0; g < groups.size(); ++g)
                    {
                        const QColor col = QColor::fromHsv(static_cast<int>(g * 77) % 360, 220, 200);
                        for (int idx : groups[g])
                        {
                            if (idx >= 0 && std::size_t(3 * idx + 2) < sample.positions.size())
                            {
                                markers.push_back({{sample.positions[static_cast<std::size_t>(3 * idx)],
                                                    sample.positions[static_cast<std::size_t>(3 * idx + 1)],
                                                    sample.positions[static_cast<std::size_t>(3 * idx + 2)]}, col});
                            }
                        }
                    }
                }
                st->canvas->setMesh(sample.positions, st->data.surfaceTriangles, sample.magnitudes, std::move(markers));
                const auto& srcIds = st->data.modalBasis.sourceModeIds;
                const int dispMode = (modeRow >= 0 && std::size_t(modeRow) < srcIds.size())
                    ? srcIds[static_cast<std::size_t>(modeRow)]
                    : (modeRow + 1);
                st->statusLbl->setText(QStringLiteral("第 %1 阶 · 固有频率 %2 Hz · 显示峰值 %3 mm")
                    .arg(dispMode).arg(sample.frequencyHz, 0, 'g', 8).arg(ampMm, 0, 'g', 5));
            };

            connect(st->freqTbl, &QTableWidget::currentCellChanged, dialog, [redrawCanvas](int, int, int, int) { redrawCanvas(); });
            connect(st->ampEd, &QLineEdit::editingFinished, dialog, redrawCanvas);
            connect(st->phSlider, &QSlider::valueChanged, dialog, [redrawCanvas](int) { redrawCanvas(); });
            connect(st->attachChk, &QCheckBox::toggled, dialog, [redrawCanvas](bool) { redrawCanvas(); });
            connect(dlgFitBtn, &QPushButton::clicked, dialog, [st] { st->canvas->fitView(); });
            connect(st->playBtn, &QPushButton::clicked, dialog, [st] {
                if (st->timer->isActive())
                {
                    st->timer->stop();
                    st->playBtn->setText(QStringLiteral("播放振型动画"));
                }
                else
                {
                    st->clock.restart();
                    st->timer->start();
                    st->playBtn->setText(QStringLiteral("暂停振型动画"));
                }
            });
            connect(st->timer, &QTimer::timeout, dialog, [st] {
                constexpr double kPi = 3.14159265358979323846;
                const double spd = std::clamp(MxMotionExt::evalMotionCalcOrDefault(st->spdEd, 0.6), 0.05, 10.0);
                st->phSlider->setValue(static_cast<int>(1000.0 * std::cos(2.0 * kPi * spd * st->clock.elapsed() / 1000.0)));
            });
            connect(dlgExportBtn, &QPushButton::clicked, dialog, [st, dialog] {
                const QString path = QFileDialog::getSaveFileName(
                    dialog, QStringLiteral("导出频率与节点振型 CSV"), QStringLiteral("flex_modes.csv"), QStringLiteral("CSV (*.csv)"));
                if (path.isEmpty()) return;
                QString err;
                if (MotionOcc::exportFlexModesCsv(path, st->data, err))
                    st->statusLbl->setText(QStringLiteral("已导出：%1").arg(path));
                else
                    st->statusLbl->setText(err);
            });
            connect(btnBox, &QDialogButtonBox::rejected, dialog, &QDialog::close);

            redrawCanvas();
            st->canvas->fitView();
            dialog->show();
        });

        connect(btnExportCsv, &QPushButton::clicked, panel, [this] {
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出柔性体频率与节点振型"),
                QStringLiteral("频率与节点振型.csv"),
                QStringLiteral("CSV 表格 (*.csv)"));
            if (outPath.isEmpty()) return;
            QString err;
            if (!MotionOcc::exportFlexModesCsv(outPath, m_modalPreviewData, err))
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            else
                logMessage(QStringLiteral("[模态检查器] 已导出频率与节点振型 CSV：%1").arg(outPath));
        });
        connect(btnExitMode, &QPushButton::clicked, panel, [this] {
            setAnimationPlaying(false);
            m_modalPreviewActive = false;
            clearPanelTransientHighlights();
            restoreTemporaryFlexFocusGhosting();
            syncViewportSymbolsAndPostFrame();
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        panel->setTeardownCallback([this] {
            setAnimationPlaying(false);
            m_modalPreviewActive = false;
            clearPanelTransientHighlights();
            restoreTemporaryFlexFocusGhosting();
            syncViewportSymbolsAndPostFrame();
        });

        panelHost->setMainWidget(panel);
        m_modalPreviewActive = true;
        refreshViewportAttachmentMarkers();
        syncViewportSymbolsAndPostFrame();
        if (previewBodyId >= 0)
            applyTemporaryFlexFocusGhosting(previewBodyId);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
