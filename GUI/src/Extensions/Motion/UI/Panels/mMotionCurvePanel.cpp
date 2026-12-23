#pragma execution_character_set("utf-8")

#include "mMotionCurvePanel.h"
#include "../MotionCableHistory.h"
#include "MotionCurveSelector.h"
#include "MotionMediaExporter.h"
#include "MotionReportBuilderDialog.h"
#include "MotionModelStore.h"
#include "MotionResultIdentity.h"
#include "MotionCurveTicks.h"
#include "MotionSeriesSpectrum.h"
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <qwt_scale_draw.h>
#include <qwt_plot_curve.h>
#include "MotionJsonBridge.h"
#include "MotionPanelHub.h"
#include "MotionTrial.h"
#include "NativePhysicalInput.h"
#include <QApplication>
#include <QClipboard>
#include <QShortcut>
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionAnimationPanel.h"
#include "mMotionPickerActivate.h"
#include "mMotionResultQueryService.h"
#include "mPanelHostProvider.h"
#include "PickCommonFunction.h"
#include "mGetSetTypeTemplate.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"

#include "mViewportModelManager.h"

#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QTextStream>
#include <QColorDialog>
#include <QMessageBox>
#include <QPointer>
#include <QSplitter>
#include <QTimer>
#include <qwt_plot.h>
#include <qwt_scale_widget.h>
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mMotionMarkerManager.h"
#include "mMotionBodyManager.h"
#include "mMotionJointManager.h"
#include "mMotionCouplingManager.h"
#include "mMotionCouplingBase.h"
#include "mMotionDriveManager.h"
#include "mMotionMarker.h"
#include "mMotionBody.h"
#include "mMotionJointBase.h"
#include "mMotionDriveBase.h"
#include "mMotionSensorBase.h"
#include "mMotionDriveSensor.h"
#include "mMotionSensorManager.h"
#include "mMotionControllerManager.h"
#include "mMotionControllerBase.h"
#include "mMotionContactManager.h"
#include "mMotionContact.h"

#include "mCurveWindow.h"
#include "mPlotView.h"
#include "mPlotLegendItem.h"
#include "mPlotBasic.h"
#include "mPlotViewStyleWidget.h"
#include "mDockLayoutManager.h"
#include "DockWidget.h"
#include "UiMetrics.h"
#include <QDockWidget>

#include "MxMotionResultLabels.h"
#include <QHeaderView>
#include <QToolButton>
#include <QPainter>
#include <QCoreApplication>
#include <QScopedValueRollback>
#include <QSet>

#include <algorithm>
#include <limits>
#include <tuple>

using namespace MechMotionData;

namespace
{
    constexpr int unavailableObjectRole = Qt::UserRole + 1;
    constexpr int objectSourceTypeRole = Qt::UserRole + 2;
    constexpr int objectRawNameRole = Qt::UserRole + 3;
    constexpr int kCustomChannelGroupCode = -200;

    QString friendlyNativeVariableLabel(const QString& source,const QString& variable)
    {
        if (source=="drives" || source=="contacts") {
            const auto title=MxMotionUi::resultVariableLabel(source,variable);
            if (title!=variable) return title;
        }
        const auto cable = MxMotionUi::cableResultLabel(source, variable);
        if (!cable.isEmpty()) return cable;
        const auto title=MxMotionUi::kinematicLabel(source,variable);
        if(!title.isEmpty())return title;
        static const QHash<QString, QString> kLabels = {
            {QStringLiteral("ActionState"), QStringLiteral("动作状态")},
            // 接触
            {QStringLiteral("NormalForce"), QStringLiteral("法向接触力")},
            {QStringLiteral("FrictionForce"), QStringLiteral("切向摩擦力")},
            {QStringLiteral("ContactForce"), QStringLiteral("接触合力")},
            {QStringLiteral("Penetration"), QStringLiteral("最大穿透深度")},
            {QStringLiteral("Velocity"), QStringLiteral("速度")},
            {QStringLiteral("RulerPointA"), QStringLiteral("标尺 A 端坐标")},
            {QStringLiteral("RulerPointB"), QStringLiteral("标尺 B 端坐标")},
            // 约束与驱动
            {QStringLiteral("ReactionForce"), QStringLiteral("全局系基本体反力")},
            {QStringLiteral("ReactionTorque"), QStringLiteral("全局系基本体反力矩")},
            {QStringLiteral("JointReactionForce"), QStringLiteral("副参考系动作体反力")},
            {QStringLiteral("JointReactionTorque"), QStringLiteral("副参考系动作体反力矩")},
            {QStringLiteral("ActuationForce"), QStringLiteral("驱动力")},
            {QStringLiteral("ActuationTorque"), QStringLiteral("驱动力矩")},
            {QStringLiteral("ImposedValue"), QStringLiteral("驱动位移")},
            {QStringLiteral("ImposedSpeed"), QStringLiteral("驱动速度")},
            {QStringLiteral("ImposedAcc"), QStringLiteral("驱动加速度")},
            {QStringLiteral("Coordinate"), QStringLiteral("相对坐标")},
            {QStringLiteral("Rate"), QStringLiteral("相对速率")},
            {QStringLiteral("CoordinateAcceleration"), QStringLiteral("相对加速度")},
            {QStringLiteral("EffortCommand"), QStringLiteral("驱动指令")},
            {QStringLiteral("EffortApplied"), QStringLiteral("实际出力")},
            {QStringLiteral("EffortLimited"), QStringLiteral("限幅状态")},
            // 力元与弹簧
            {QStringLiteral("Magnitude"), QStringLiteral("力/力矩幅值")},
            {QStringLiteral("SignedForce"), QStringLiteral("轴向力/力矩")},
            {QStringLiteral("Deformation"), QStringLiteral("变形量")},
            {QStringLiteral("Speed"), QStringLiteral("速度")},
            {QStringLiteral("Engaged"), QStringLiteral("激活状态")},
            {QStringLiteral("Power"), QStringLiteral("机械功率")},
            {QStringLiteral("MechanicalPower"), QStringLiteral("机械功率")},
            {QStringLiteral("FluidPower"), QStringLiteral("流体功率")},
            {QStringLiteral("ElectricalPower"), QStringLiteral("电功率")},
            {QStringLiteral("LossPower"), QStringLiteral("损耗功率")},
            {QStringLiteral("CopperLoss"), QStringLiteral("铜损")},
            {QStringLiteral("ElasticEnergy"), QStringLiteral("弹性势能")},
            {QStringLiteral("StoredEnergy"), QStringLiteral("储能")},
            {QStringLiteral("PointI"), QStringLiteral("节点I 位置")},
            {QStringLiteral("PointJ"), QStringLiteral("节点J 位置")},
            {QStringLiteral("ForceI"), QStringLiteral("节点I 作用力")},
            {QStringLiteral("ForceJ"), QStringLiteral("节点J 作用力")},
            {QStringLiteral("TorqueI"), QStringLiteral("节点I 作用力矩")},
            {QStringLiteral("TorqueJ"), QStringLiteral("节点J 作用力矩")},
            // 柔性体
            {QStringLiteral("ModalCoordinates"), QStringLiteral("模态坐标")},
            // 机电液
            {QStringLiteral("Pressure"), QStringLiteral("压力")},
            {QStringLiteral("PressureA"), QStringLiteral("A腔压力")},
            {QStringLiteral("PressureB"), QStringLiteral("B腔压力")},
            {QStringLiteral("DeltaPressure"), QStringLiteral("压差")},
            {QStringLiteral("GasPressure"), QStringLiteral("气室压力")},
            {QStringLiteral("Flow"), QStringLiteral("流量")},
            {QStringLiteral("FlowA"), QStringLiteral("A腔流量")},
            {QStringLiteral("FlowB"), QStringLiteral("B腔流量")},
            {QStringLiteral("NetFlow"), QStringLiteral("净流量")},
            {QStringLiteral("Stroke"), QStringLiteral("行程")},
            {QStringLiteral("Force"), QStringLiteral("输出力")},
            {QStringLiteral("Torque"), QStringLiteral("输出力矩")},
            {QStringLiteral("Angle"), QStringLiteral("转角")},
            {QStringLiteral("ControlSignal"), QStringLiteral("控制信号")},
            {QStringLiteral("SpoolPosition"), QStringLiteral("阀芯位移")},
            {QStringLiteral("GasVolume"), QStringLiteral("气腔容积")},
            {QStringLiteral("OilVolume"), QStringLiteral("油腔容积")},
            {QStringLiteral("Current"), QStringLiteral("电流")},
            {QStringLiteral("Voltage"), QStringLiteral("电压")},
            {QStringLiteral("BackEmf"), QStringLiteral("反电动势")},
            {QStringLiteral("BusVoltage"), QStringLiteral("母线电压")},
            {QStringLiteral("OutputVoltage"), QStringLiteral("输出电压")},
            {QStringLiteral("PhaseCurrent"), QStringLiteral("相电流")},
            {QStringLiteral("DcCurrent"), QStringLiteral("直流电流")},
            {QStringLiteral("SourceCurrent"), QStringLiteral("电源电流")},
            {QStringLiteral("LoadCurrent"), QStringLiteral("负载电流")},
            {QStringLiteral("ChopperCurrent"), QStringLiteral("卸荷电流")},
            {QStringLiteral("ModulationIndex"), QStringLiteral("调制比")},
            {QStringLiteral("PumpSpeed"), QStringLiteral("泵转速")},
            {QStringLiteral("MotorSpeed"), QStringLiteral("电机转速")},
        };
        const auto it = kLabels.find(variable);
        if (it != kLabels.end()) return it.value();
        return variable;
    }

    QString sourceGroupLabel(MechMainWindow::mMotionCurvePanel::CurveSourceGroup group)
    {
        using G = MechMainWindow::mMotionCurvePanel::CurveSourceGroup;
        switch (group) {
        case G::Body:          return QStringLiteral("运动体");
        case G::Marker:        return QStringLiteral("标记点");
        case G::FlexBody:      return QStringLiteral("柔性体");
        case G::Joint:         return QStringLiteral("运动副与约束");
        case G::Drive:         return QStringLiteral("驱动");
        case G::Force:         return QStringLiteral("力元");
        case G::Contact:       return QStringLiteral("接触");
        case G::SensorControl: return QStringLiteral("传感与控制");
        case G::Mechatronics:  return QStringLiteral("机电液系统");
        }
        return QStringLiteral("运动体");
    }

    QString subTypeTagForCode(int sourceTypeCode)
    {
        if (sourceTypeCode == MechMainWindow::mMotionCurvePanel::kVirtualGaugeSourceUiCode)
            return QStringLiteral("动应力/应变测点");
        switch (static_cast<MechMotionData::CurveSourceType>(sourceTypeCode)) {
        case CurveSourceType::Joint:              return QStringLiteral("运动副");
        case CurveSourceType::Coupling:           return QStringLiteral("耦合副");
        case CurveSourceType::Drive:              return QStringLiteral("关节驱动");
        case CurveSourceType::BodyDrive:          return QStringLiteral("运动体驱动");
        case CurveSourceType::Spring:             return QStringLiteral("弹簧");
        case CurveSourceType::SoftStop:           return QStringLiteral("止挡");
        case CurveSourceType::TensionCable:       return QStringLiteral("只拉绳索");
        case CurveSourceType::FlexibleCable:      return QStringLiteral("柔性线缆");
        case CurveSourceType::PulleyCable:        return QStringLiteral("滑轮拉索");
        case CurveSourceType::AircraftStrut:       return QStringLiteral("油气支柱");
        case CurveSourceType::VectorForce:        return QStringLiteral("矢量载荷");
        case CurveSourceType::ScalarForce:        return QStringLiteral("标量力");
        case CurveSourceType::ScalarTorque:       return QStringLiteral("标量力矩");
        case CurveSourceType::ThreePointForce:    return QStringLiteral("三点力");
        case CurveSourceType::ThreePointTorque:   return QStringLiteral("三点力矩");
        case CurveSourceType::Contact:            return QStringLiteral("接触");
        case CurveSourceType::Sensor:             return QStringLiteral("传感器");
        case CurveSourceType::Controller:         return QStringLiteral("控制器");
        case CurveSourceType::AutoFlexBody:       return QStringLiteral("柔性模态");
        case CurveSourceType::ImportedMnfBody:    return QStringLiteral("MNF模态");
        case CurveSourceType::HydraulicCylinder:  return QStringLiteral("液压缸");
        case CurveSourceType::HydraulicMotor:     return QStringLiteral("液压马达");
        case CurveSourceType::HydraulicNode:      return QStringLiteral("液压节点");
        case CurveSourceType::HydraulicComponent: return QStringLiteral("液压元件");
        case CurveSourceType::PowerSupply:        return QStringLiteral("直流电源");
        case CurveSourceType::Inverter:           return QStringLiteral("伺服逆变器");
        case CurveSourceType::ElectricMotor:      return QStringLiteral("伺服电机");
        case CurveSourceType::EhaActuator:        return QStringLiteral("EHA作动器");
        case CurveSourceType::EmaActuator:        return QStringLiteral("EMA作动器");
        default:                                  return {};
        }
    }

    int groupCodeForSourceType(int sourceTypeCode)
    {
        using G = MechMainWindow::mMotionCurvePanel::CurveSourceGroup;
        if (sourceTypeCode == MechMainWindow::mMotionCurvePanel::kVirtualGaugeSourceUiCode)
            return static_cast<int>(G::FlexBody);
        switch (static_cast<MechMotionData::CurveSourceType>(sourceTypeCode)) {
        case CurveSourceType::Body:               return static_cast<int>(G::Body);
        case CurveSourceType::Marker:             return static_cast<int>(G::Marker);
        case CurveSourceType::AutoFlexBody:
        case CurveSourceType::ImportedMnfBody:    return static_cast<int>(G::FlexBody);
        case CurveSourceType::Joint:
        case CurveSourceType::Coupling:           return static_cast<int>(G::Joint);
        case CurveSourceType::Drive:
        case CurveSourceType::BodyDrive:          return static_cast<int>(G::Drive);
        case CurveSourceType::Spring:
        case CurveSourceType::SoftStop:
        case CurveSourceType::TensionCable:
        case CurveSourceType::FlexibleCable:
        case CurveSourceType::PulleyCable:
        case CurveSourceType::AircraftStrut:
        case CurveSourceType::VectorForce:
        case CurveSourceType::ScalarForce:
        case CurveSourceType::ScalarTorque:
        case CurveSourceType::ThreePointForce:
        case CurveSourceType::ThreePointTorque:   return static_cast<int>(G::Force);
        case CurveSourceType::Contact:            return static_cast<int>(G::Contact);
        case CurveSourceType::Sensor:
        case CurveSourceType::Controller:         return static_cast<int>(G::SensorControl);
        case CurveSourceType::HydraulicCylinder:
        case CurveSourceType::HydraulicMotor:
        case CurveSourceType::HydraulicNode:
        case CurveSourceType::HydraulicComponent:
        case CurveSourceType::PowerSupply:
        case CurveSourceType::Inverter:
        case CurveSourceType::ElectricMotor:
        case CurveSourceType::EhaActuator:
        case CurveSourceType::EmaActuator:        return static_cast<int>(G::Mechatronics);
        case CurveSourceType::NativeChannel:
        default:                                  return kCustomChannelGroupCode;
        }
    }

    QJsonArray nativeChannels(int scenarioId)
    {
        QJsonArray out;
        if (!getCVM || !getCVM->getModelData() || scenarioId < 0)
            return out;
        const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
        const auto it = rec.solvedResults.find(scenarioId);
        if (it == rec.solvedResults.end() || !it->second)
            return out;
        auto motionModel = MxMotionExt::mxMotionModel(getCVM->getModelData());
        const auto prepared = rec.solvedInputs.find(scenarioId);
        const auto& names = prepared != rec.solvedInputs.end() && prepared->second && !prepared->second->document.root.isEmpty()
            ? prepared->second->document : rec.extDoc;
        for (const auto& ch : it->second->channels) {
            QString srcName = MotionOcc::resultEntity(names,scenarioId,ch.sourceType,ch.sourceId).value("name").toString().trimmed();
            if (ch.sourceType=="actions" && srcName.isEmpty())
                srcName=QStringLiteral("时序动作 #%1").arg(ch.sourceId);
            if (srcName.isEmpty() && motionModel && ch.sourceType == QLatin1String("contacts")) {
                auto& mgr = motionModel->getManager<MechMotionData::mMotionContactManager>(Physical_MotionContact);
                if (auto* c = mgr.getData(ch.sourceId))
                    srcName = c->getName();
            }
            if (srcName.isEmpty())
                srcName = QStringLiteral("%1#%2").arg(ch.sourceType).arg(ch.sourceId);
            out.append(QJsonObject{
                {"sourceType", ch.sourceType},
                {"sourceId", ch.sourceId},
                {"sourceName", srcName},
                {"variable", ch.variable},
                {"label", friendlyNativeVariableLabel(ch.sourceType,ch.variable)},
                {"unit", ch.unit},
                {"components", ch.components}
            });
        }
        return out;
    }

    auto curveIdentity(const MechMotionData::mMotionCurveRequest& request, int scenarioId)
    {
        using namespace MechMotionData;
        const auto source=request.isNativeChannel()?request.m_nativeSource:mMotionCurveRequest::collectionForSource(request.m_sourceType);
        const auto variable=request.isNativeChannel()?request.m_nativeVariable:mMotionCurveRequest::nameForVariable(request.m_variable);
        int component=request.isNativeChannel()?request.m_nativeComponent:int(request.m_component);
        if((request.isNativeChannel() && component==-1) || (!request.isNativeChannel() && request.m_component==CurveComponent::Magnitude)) {
            component=-1;
            for(const auto& value:nativeChannels(scenarioId)) {
                const auto channel=value.toObject();
                if(channel.value("sourceType").toString()==source && channel.value("sourceId").toInt(-1)==request.m_sourceId
                    && channel.value("variable").toString()==variable && channel.value("components").toInt()==1) { component=0;break; }
            }
        }
        return std::make_tuple(source,request.m_sourceId,variable,component);
    }
    const MechMotionData::mMotionCurveRequest* findRequest(
        const MechMotionData::mMotionScenario* scenario, int requestId)
    {
        if (!scenario) return nullptr;
        for (const auto& item : scenario->getCurveRequests()) {
            if (item.m_requestId == requestId)
                return &item;
        }
        return nullptr;
    }

    // 请求名随工程和 CSV 保存。界面独立使用实算通道的单位，不从对象名推断量纲。
    struct CurveCaption {
        QString legend, compact, quantity, unit, tip;
    };

    CurveCaption curveCaption(const mMotionCurveRequest& req, int scenarioId)
    {
        const bool native = req.isNativeChannel();
        const auto source = native ? req.m_nativeSource : mMotionCurveRequest::collectionForSource(req.m_sourceType);
        const auto key = native ? req.m_nativeVariable : mMotionCurveRequest::nameForVariable(req.m_variable);
        QString unit;
        int components = 0;
        if (getCVM && getCVM->getModelData()) {
            const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
            const auto it = rec.solvedResults.find(scenarioId);
            if (it != rec.solvedResults.end() && it->second) {
                for (const auto& ch : it->second->channels) {
                    if (ch.sourceType != source || ch.sourceId != req.m_sourceId || ch.variable != key) continue;
                    unit = ch.unit;
                    components = ch.components;
                    break;
                }
            }
        }
        const auto object = req.m_sourceName.isEmpty() ? QString("#%1").arg(req.m_sourceId) : req.m_sourceName;
        QString quantity = req.getVariableLabel();
        if (!native && source=="drives" && components>0) {
            const auto label=MxMotionUi::resultVariableLabel(source,key);
            if (label!=key) quantity=label;
        }
        if (native && components > 0) {
            quantity = friendlyNativeVariableLabel(source, key);
            if (quantity == key) quantity = MxMotionUi::resultVariableLabel(source, key);
            if (quantity == key && !req.m_nativeVariableLabel.isEmpty()) {
                quantity = req.m_nativeVariableLabel;
                const auto suffix = QString(" (%1)").arg(unit);
                if (quantity.endsWith(suffix)) quantity.chop(suffix.size());
            } else if (components > 1) {
                const int c = req.m_nativeComponent;
                quantity += c < 0 ? QStringLiteral(" 模值") : components == 3
                    ? QString(" %1").arg(QStringLiteral("XYZ").mid(c, 1)) : QString(" 分量 %1").arg(c + 1);
            }
        } else if (!native && (components > 1 || (components == 0 &&
                   req.m_component != CurveComponent::Magnitude && req.m_sourceType != CurveSourceType::Controller))) {
            quantity += " " + req.getComponentLabel();
        }
        if (!unit.isEmpty()) quantity += QString(" (%1)").arg(unit);
        QString detail = quantity;
        if (!native && (source == "joints" || source == "couplings") &&
            (key == "ReactionForce" || key == "ReactionTorque"))
            detail.prepend("全局系基本体");
        const QString tip = object + " · " + detail;
        if (!req.m_requestName.isEmpty() && req.m_requestName != req.getDefaultName()) {
            auto name = req.m_requestName;
            if (!unit.isEmpty() && !name.contains(QString("(%1)").arg(unit))) name += QString(" (%1)").arg(unit);
            return {name, name, quantity, unit, name + "\n" + tip};
        }
        const QString legend = object + " · " + quantity;
        const QString code = object.section(' ', 0, 0);
        const bool numbered = !code.isEmpty() && code.back().isDigit() && code.size() < object.size();
        const auto compact = (numbered ? code : object) + " · " + quantity;
        return {legend, compact, quantity, unit, tip};
    }

    // ADS 展开后再读取实际分隔条。每个停靠窗只处理首次显示，用户后续拖动不受重绘干扰。
    void sizeMotionPlotOnce(MechMainWindow::mCurveWindow* curve)
    {
        auto* dock = MechMainWindow::mDockLayoutManager::getInstance()->GetDock("Curve");
        if (!dock || dock->property("mxMotionPlotSized").toBool()) return;
        dock->setProperty("mxMotionPlotSized", true);
        // 展开标签时 ADS 先恢复上次分隔比例，再由布局事件更新内部曲线窗高度。
        // 等几何稳定后按分隔区的实际尺寸计算，避免把旧内容高度与新分隔尺寸相减。
        auto* layoutReady = new QTimer(dock);
        layoutReady->setSingleShot(true);
        for (auto* p = dock->parentWidget(); p; p = p->parentWidget()) {
            if (auto* s = qobject_cast<QSplitter*>(p)) {
                QObject::connect(s, &QSplitter::splitterMoved, layoutReady, [layoutReady] {
                    layoutReady->stop();
                    layoutReady->deleteLater();
                });
            }
        }
        QObject::connect(layoutReady, &QTimer::timeout, dock, [layoutReady, dock, plot = QPointer<MechMainWindow::mCurveWindow>(curve)] {
            layoutReady->deleteLater();
            if (!plot || !plot->isVisible() || dock->isFloating()) {
                dock->setProperty("mxMotionPlotSized", false);
                return;
            }
            for (auto* pane = static_cast<QWidget*>(dock); pane; pane = pane->parentWidget()) {
                auto* split = qobject_cast<QSplitter*>(pane->parentWidget());
                if (!split || split->orientation() != Qt::Vertical) continue;
                const int index = split->indexOf(pane);
                if (index < 1) continue;
                // 尺寸来自当前竖向分隔区，保留一半以上空间给三维区，其他停靠组维持原高。
                const int tabs = qMax(0, pane->height() - plot->height());
                for (int attempt = 0; attempt < 3; ++attempt) {
                    auto sizes = split->sizes();
                    int above = index - 1;
                    while (above >= 0 && sizes[above] == 0) --above;
                    if (above < 0) break;
                    const int total = sizes[index] + sizes[above];
                    const int target = qMin(qMin(520 + tabs, qRound(total * .43)), total - split->widget(above)->minimumHeight());
                    const int delta = target - sizes[index];
                    if (delta <= 1) break;
                    const int oldSize = sizes[index];
                    sizes[index] += delta;
                    sizes[above] -= delta;
                    split->setSizes(sizes);
                    if (split->sizes()[index] <= oldSize) break;
                }
                if (auto* view = plot->getPlotView()) {
                    if (auto* qwt = view->getQwtPlot()) {
                        const int major = std::clamp(view->height() / 38, 3, 8);
                        qwt->setAxisMaxMajor(QwtPlot::yLeft, major);
                        qwt->setAxisMaxMinor(QwtPlot::yLeft, major <= 4 ? 2 : 4);
                        view->rescaleAxes();
                    }
                }
                break;
            }
        });
        layoutReady->start(65);
    }

    const MechMotionData::mMotionSensorBase* findSensor(int sensorId)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || sensorId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionSensorManager>(
            Physical_MotionSensor).getData(sensorId);
    }

    const MechMotionData::mMotionControllerBase* findController(int controllerId)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || controllerId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionControllerManager>(
            Physical_MotionController).getData(controllerId);
    }

    MechMainWindow::mMotionResultQueryService::ResultSeries queryRequest(
        const MechMotionData::mMotionScenario* scenario, const MechMotionData::mMotionCurveRequest& request)
    {
        using MechMainWindow::mMotionResultQueryService;
        if (!scenario || !scenario->hasResult())return {};
        if (mMotionResultQueryService::isVirtualStrainGaugeRequest(request)) {
            return mMotionResultQueryService::getFlexStrainGaugeSeries(
                scenario->getResult(),
                request,
                nullptr,
                getCVM ? getCVM->getModelData() : nullptr,
                scenario->getId());
        }
        bool matchedColumn=false;
        const auto recorded = [&](const QString& source, const QString& variable, int component)
            -> mMotionResultQueryService::ResultSeries {
            if (!getCVM || !getCVM->getModelData())
                return {};
            const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
            const auto found = rec.solvedResults.find(scenario->getId());
            if (found == rec.solvedResults.end() || !found->second)
                return {};
            const auto& res = *found->second;
            for (const auto& ch : res.channels) {
                if (ch.sourceType != source || ch.sourceId != request.m_sourceId ||
                    ch.variable != variable)
                    continue;
                matchedColumn=true;
                const int comps = ch.components;
                const std::size_t nFrames = res.frames.size();
                if (comps < 1 || nFrames == 0 || ch.values.size() != nFrames * std::size_t(comps)
                    || nFrames != std::size_t(scenario->getResult()->getFrameCount()))
                    return {};
                mMotionResultQueryService::ResultSeries series;
                series.times.reserve(static_cast<int>(nFrames));
                series.values.reserve(static_cast<int>(nFrames));
                for (std::size_t f = 0; f < nFrames; ++f) {
                    series.times.push_back(res.frames[f].seconds);
                    // 老工程的单值通道也可能使用“模值”占位，功率、速度等标量必须保留符号。
                    if (component==-1 && comps==1) {
                        series.values.push_back(ch.values[f]);
                    } else if (component == -1) {
                        double sq = 0.0;
                        for (int c = 0; c < comps; ++c) {
                            const double v = ch.values[f * std::size_t(comps) + std::size_t(c)];
                            sq += v * v;
                        }
                        series.values.push_back(std::sqrt(sq));
                    } else if (component >= 0 && component < comps) {
                        series.values.push_back(ch.values[f * std::size_t(comps) + std::size_t(component)]);
                    } else {
                        return {};
                    }
                }
                return series;
            }
            return {};
        };
        if (request.isNativeChannel())
            return recorded(request.m_nativeSource, request.m_nativeVariable, request.m_nativeComponent);

        // 位置、线速度与线加速度同名同义，优先使用双精度通道，避免读回显示帧的浮点误差。
        // 角度转换和参考位置相关的量仍沿用各自的定义，缺少通道的旧结果也沿用帧查询。
        using MechMotionData::CurveSourceType;
        using MechMotionData::CurveVariable;
        using MechMotionData::mMotionCurveRequest;
        if ((request.m_sourceType == CurveSourceType::Body || request.m_sourceType == CurveSourceType::Marker)
            && (request.m_variable == CurveVariable::Position || request.m_variable == CurveVariable::Velocity
                || request.m_variable == CurveVariable::Acceleration)) {
            const int component = request.m_component == MechMotionData::CurveComponent::Magnitude
                ? -1 : static_cast<int>(request.m_component);
            auto series = recorded(mMotionCurveRequest::collectionForSource(request.m_sourceType),
                                   mMotionCurveRequest::nameForVariable(request.m_variable), component);
            if (series.isValid()) return series;
        }
        if (request.m_sourceType == CurveSourceType::Sensor) {
            const auto* sensor=findSensor(request.m_sourceId);
            // 已保存的测量按当次定义读取。旧式连续转角仍需由查询服务解绕。
            if (!sensor || sensor->getType()!=MechMotionData::SensorType::Angle) {
                const int component=request.m_component==MechMotionData::CurveComponent::Magnitude
                    ? -1 : static_cast<int>(request.m_component);
                const auto series=recorded("sensors","SensorValue",component);
                if (matchedColumn) return series;
            }
            if (!sensor || !sensor->isEnabled()) return {};
            if (sensor->getType()==MechMotionData::SensorType::JointReaction && getCVM && getCVM->getModelData()) {
                const auto& rec=MxMotionExt::mxMotionRecord(getCVM->getModelData());
                const auto def=rec.extDoc.entity("sensors",request.m_sourceId);
                if (def.value("useMomentPoint").toBool() ||
                    def.value("variable").toString().startsWith("JointReaction")) return {};
            }
            return mMotionResultQueryService::getSensorSeries(scenario->getResult(),sensor,request.m_component);
        }
        if (request.m_sourceType==CurveSourceType::Drive) {
            const auto key=mMotionCurveRequest::nameForVariable(request.m_variable);
            const int component=request.m_component==MechMotionData::CurveComponent::Magnitude
                ? -1 : static_cast<int>(request.m_component);
            if (key.startsWith("Imposed") || key.startsWith("Actuation") || key.startsWith("Reaction")) {
                const auto series=recorded("drives",key,component);
                if (matchedColumn) return series;
                // 力控没有给定行程。不要将兼容显示帧中的实际行程当作指令。
                if (key.startsWith("Imposed")) {
                    recorded("drives","EffortApplied",0);
                    if (matchedColumn) return {};
                }
            }
        }
        if (request.m_sourceType == MechMotionData::CurveSourceType::Controller) {
            const auto* controller = findController(request.m_sourceId);
            if (!controller || !controller->isEnabled())return {};
            return mMotionResultQueryService::getControllerSeries(scenario->getResult(), request.m_sourceId, request.m_variable);
        }
        return mMotionResultQueryService::getResultSeries(scenario->getResult(), request);
    }

    void notifyCurveRequestChanged(int scenarioId)
    {
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenarioId);
    }

    // 标量型传感器：曲线端只有一个"传感器值"，分量选择无意义
    bool sensorIsScalar(const MechMotionData::mMotionSensorBase* sensor)
    {
        if (!sensor)
            return true;
        switch (sensor->getType()) {
        case MechMotionData::SensorType::Distance:
        case MechMotionData::SensorType::Angle:
            return true;
        case MechMotionData::SensorType::DriveActuation: {
            const auto var = static_cast<const MechMotionData::mMotionDriveSensor*>(sensor)->getVariable();
            return var == MechMotionData::DriveSensorVariable::ImposedValue
                || var == MechMotionData::DriveSensorVariable::ImposedSpeed
                || var == MechMotionData::DriveSensorVariable::ImposedAcc;
        }
        default:
            return false;
        }
    }

    // 在序列中取最接近 t 的采样值（各曲线同源于求解帧，最近采样即精确匹配）
    double valueAtTime(const QVector<double>& times, const QVector<double>& values, double t)
    {
        const int count = qMin(times.size(), values.size());
        if (count == 0) return 0.0;
        const auto it = std::lower_bound(times.begin(), times.end(), t);
        if (it == times.begin()) return values[0];
        if (it == times.end()) return values[count - 1];
        const int hi = static_cast<int>(it - times.begin());
        const int lo = hi - 1;
        return (t - times[lo] <= times[hi] - t) ? values[lo] : values[hi];
    }

    // 起止时间允许留空。保留原文，由同一个区间解析函数校验并控制分析、导出和提示。
    class CurveTimeInput final : public MxFunctions::mCalcLineEdit {
    public:
        CurveTimeInput() : mCalcLineEdit(CalcMode::Standard) { setValidator(nullptr); }
    protected:
        void focusInEvent(QFocusEvent* e) override { QLineEdit::focusInEvent(e); }
        void focusOutEvent(QFocusEvent* e) override { QLineEdit::focusOutEvent(e); }
        void keyPressEvent(QKeyEvent* e) override { QLineEdit::keyPressEvent(e); }
    };
}

namespace MechMainWindow
{
    mMotionCurvePanel::mMotionCurvePanel(QWidget* parent)
        : mPanelBase(parent), m_scenarioId(-1)
    {
        setupUI();
        populateSourceTypeCombo();
        onSourceTypeChanged(m_comboSourceType->currentIndex());
    }

    mMotionCurvePanel::~mMotionCurvePanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }
    }

    void mMotionCurvePanel::setupUI()
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        auto wrapNarrowRow = [this](QHBoxLayout* rowLayout) -> QWidget* {
            QWidget* host = new QWidget(this);
            for (int i = 0; i < rowLayout->count(); ++i)
                if (auto* child = rowLayout->itemAt(i)->widget())
                    child->setAttribute(Qt::WA_LayoutUsesWidgetRect);
            host->setMinimumWidth(0);
            host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            host->setLayout(rowLayout);
            return host;
        };

        // --- 1. 曲线配置 ---
        FoldSection* foldConfig = new FoldSection("曲线配置", this);

        m_comboSourceType = MxMotionUi::addCurveCombo(foldConfig, tr("源类型"), QStringLiteral("motionCurveSourceCombo"));
        m_comboObject = MxMotionUi::addCurveCombo(foldConfig, tr("对象"), QStringLiteral("motionCurveObjectCombo"));
        m_selector = new MxMotionUi::MotionCurveSelector(foldConfig);

        m_btnAddCurve = new QPushButton("添加曲线");
        m_btnAddCurve->setObjectName(QStringLiteral("motionCurveAddButton"));
        MxMotionExt::styleMotionPrimaryButton(m_btnAddCurve);
        m_btnClearCurves = new QPushButton("清空");
        MxMotionExt::styleMotionSecondaryButton(m_btnClearCurves);
        for (QPushButton* b : { m_btnClearCurves, m_btnAddCurve })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        QHBoxLayout* addRow = new QHBoxLayout();
        addRow->setContentsMargins(0, 0, 0, 0);
        addRow->setSpacing(MxFunctions::UiMetrics::rowGap());
        addRow->addWidget(m_btnClearCurves, 1);
        addRow->addWidget(m_btnAddCurve, 2);
        foldConfig->addRow(wrapNarrowRow(addRow));

        m_mainLayout->addWidget(foldConfig);

        // --- 1.5 虚拟应变片（柔性体动应力/动应变测点） ---
        m_foldVirtualGauge = new FoldSection("虚拟应变片测点", this);
        m_foldVirtualGauge->setObjectName(QStringLiteral("motionVirtualStrainGaugeSection"));

        m_comboGaugeBody = new QComboBox();
        m_comboGaugeBody->setObjectName(QStringLiteral("motionGaugeBodyCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeBody, 4);
        m_foldVirtualGauge->addRow(new PanelLabel("柔性体:"), m_comboGaugeBody);

        m_comboGaugeQty = new QComboBox();
        m_comboGaugeQty->setObjectName(QStringLiteral("motionGaugeQtyCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeQty, 4);
        for (MxMotionExt::FlexDynamicQuantity qty : MxMotionExt::allStressAndStrainQuantities())
        {
            const QString lbl = MxMotionExt::flexQuantityComboLabel(qty);
            const int idx = m_comboGaugeQty->count();
            m_comboGaugeQty->addItem(lbl, static_cast<int>(qty));
            m_comboGaugeQty->setItemData(idx, lbl, Qt::ToolTipRole);
        }
        m_foldVirtualGauge->addRow(new PanelLabel("物理分量:"), m_comboGaugeQty);

        m_comboGaugeMode = new QComboBox();
        m_comboGaugeMode->setObjectName(QStringLiteral("motionGaugeModeCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeMode, 4);
        m_comboGaugeMode->addItem(QStringLiteral("自动热点"), mMotionResultQueryService::kAutoPeakHotspotNode);
        m_comboGaugeMode->addItem(QStringLiteral("指定网格节点"), 0);
        m_foldVirtualGauge->addRow(new PanelLabel("测点模式:"), m_comboGaugeMode);

        m_spinGaugeNode = new QSpinBox();
        m_spinGaugeNode->setObjectName(QStringLiteral("motionGaugeNodeSpin"));
        m_spinGaugeNode->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spinGaugeNode->setRange(0, 999999);
        m_spinGaugeNode->setEnabled(false);
        m_spinGaugeNode->setToolTip(QStringLiteral("柔性体网格 0 基节点索引（自动热点模式下自动定位全场峰值危险节点）"));
        m_foldVirtualGauge->addRow(new PanelLabel("节点索引:"), m_spinGaugeNode);

        m_gaugePicker = new mPointPickerWidget(QStringLiteral("测点拾取"), QStringLiteral("拾取"), this);
        installSafePointPickerCalculator(m_gaugePicker);
        if (m_gaugePicker->pickController())
            m_gaugePicker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        for (auto* le : m_gaugePicker->findChildren<QLineEdit*>())
            le->setMinimumWidth(40);
        m_foldVirtualGauge->addRow(m_gaugePicker);

        m_lblGaugeSummary = new QLabel();
        m_lblGaugeSummary->setObjectName(QStringLiteral("motionGaugeSummaryLabel"));
        m_lblGaugeSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblGaugeSummary->setWordWrap(true);
        m_lblGaugeSummary->setStyleSheet(QStringLiteral(
            "QLabel { color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex()));
        m_lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
        m_foldVirtualGauge->addRow(m_lblGaugeSummary);

        m_btnJumpGaugePeak = new QPushButton(QStringLiteral("跳至峰值帧"));
        m_btnJumpGaugePeak->setObjectName(QStringLiteral("motionGaugeJumpPeakBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnJumpGaugePeak);
        m_btnAddGaugeCurve = new QPushButton(QStringLiteral("添加测点"));
        m_btnAddGaugeCurve->setObjectName(QStringLiteral("motionGaugeAddCurveBtn"));
        MxMotionExt::styleMotionPrimaryButton(m_btnAddGaugeCurve);
        for (QPushButton* b : { m_btnJumpGaugePeak, m_btnAddGaugeCurve })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            b->setMinimumWidth(44);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        QHBoxLayout* gaugeBtnRow = new QHBoxLayout();
        gaugeBtnRow->setContentsMargins(0, 0, 0, 0);
        gaugeBtnRow->setSpacing(MxFunctions::UiMetrics::rowGap());
        gaugeBtnRow->addWidget(m_btnJumpGaugePeak, 1);
        gaugeBtnRow->addWidget(m_btnAddGaugeCurve, 1);
        m_foldVirtualGauge->addRow(wrapNarrowRow(gaugeBtnRow));

        m_foldVirtualGauge->hide();
        m_mainLayout->addWidget(m_foldVirtualGauge);

        // --- 2. 曲线列表 ---
        FoldSection* foldList = new FoldSection("曲线列表", this);
        m_listCurves = new QListWidget();
        m_listCurves->setObjectName(QStringLiteral("motionCurveList"));
        m_listCurves->setItemDelegate(new MxMotionUi::CurveListDelegate(m_listCurves));
        m_listCurves->setProperty("mxSurface", true);
        m_listCurves->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listCurves->setResizeMode(QListView::Adjust);
        m_listCurves->setSelectionMode(QAbstractItemView::NoSelection);
        m_listCurves->setMinimumWidth(80);
        m_listCurves->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldList->addRow(m_listCurves);
        m_mainLayout->addWidget(foldList);

        // --- 3. 显示设置 ---
        FoldSection* foldDisplay = new FoldSection("显示设置", this);

        m_comboXAxis = MxMotionUi::addCurveCombo(foldDisplay, tr("横轴变量"), QStringLiteral("motionCurveXAxisCombo"));
        m_comboXAxis->addItem(QStringLiteral("时间 (s)"), -1);

        m_editTimeStart = new CurveTimeInput;
        m_editTimeStart->setObjectName(QStringLiteral("motionCurveTimeStart"));
        m_editTimeStart->setPlaceholderText("0");
        m_editTimeStart->setUnit(QStringLiteral("s"));
        foldDisplay->addRow(new PanelLabel("起始时间:"), m_editTimeStart);

        m_editTimeEnd = new CurveTimeInput;
        m_editTimeEnd->setObjectName(QStringLiteral("motionCurveTimeEnd"));
        m_editTimeEnd->setPlaceholderText("总时长");
        m_editTimeEnd->setUnit(QStringLiteral("s"));
        foldDisplay->addRow(new PanelLabel("结束时间:"), m_editTimeEnd);
        for (auto* edit : {m_editTimeStart, m_editTimeEnd})
            edit->setToolTip(tr("按求解时间筛选曲线、统计和导出数据。可输入秒数或带单位的时间，如 50 ms。留空使用该端的完整范围。"));
        m_timeRangeIssue = new QLabel(this);
        m_timeRangeIssue->setObjectName("motionCurveRangeIssue");
        m_timeRangeIssue->setWordWrap(true);
        m_timeRangeIssue->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_timeRangeIssue->hide();
        foldDisplay->addRow(m_timeRangeIssue);

        m_mainLayout->addWidget(foldDisplay);

        // --- 3.5 统计结果、频谱与试验对比 ---
        m_foldSignalAnalysis = new FoldSection("统计、频谱与试验对比", this);
        m_foldSignalAnalysis->setObjectName(QStringLiteral("motionSignalAnalysisSection"));

        m_comboSignalTarget = MxMotionUi::addCurveCombo(m_foldSignalAnalysis, tr("目标曲线"), QStringLiteral("motionSignalTargetCombo"));
        m_tableCurveStats = new QTableWidget(0, 3, this);
        m_tableCurveStats->setObjectName(QStringLiteral("motionCurveStatsTable"));
        m_tableCurveStats->setHorizontalHeaderLabels({tr("统计量"), tr("数值"), tr("时刻 / s")});
        m_tableCurveStats->verticalHeader()->hide();
        m_tableCurveStats->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tableCurveStats->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tableCurveStats->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tableCurveStats->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tableCurveStats->horizontalHeader()->setMinimumSectionSize(20);
        m_tableCurveStats->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_tableCurveStats->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_tableCurveStats->setMinimumWidth(0);
        const int rowHeight = MxFunctions::UiMetrics::controlHeight();
        m_tableCurveStats->verticalHeader()->setDefaultSectionSize(rowHeight);
        m_tableCurveStats->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_tableCurveStats->setAccessibleName(tr("目标曲线的时域统计"));
        m_tableCurveStats->hide();
        m_foldSignalAnalysis->addRow(m_tableCurveStats);
        connect(m_tableCurveStats, &QTableWidget::cellActivated, this, [this](int row, int) {
            locateStatistic(row);
        });
        auto* copy = new QShortcut(QKeySequence::Copy, m_tableCurveStats);
        copy->setContext(Qt::WidgetWithChildrenShortcut);
        connect(copy, &QShortcut::activated, this, [this] {
            const int row = m_tableCurveStats->currentRow();
            if (row < 0 || row >= m_tableCurveStats->rowCount()) return;
            QStringList cells{m_comboSignalTarget->currentText()};
            for (int c = 0; c < 3; ++c)
                cells << m_tableCurveStats->item(row, c)->data(Qt::UserRole).toString();
            QApplication::clipboard()->setText(cells.join('\t'));
        });

        m_fftWindow=MxMotionUi::addCurveCombo(m_foldSignalAnalysis,tr("频谱窗"),"motionFftWindow");
        m_fftWindow->addItems({"Hann","Hamming","Blackman","矩形"});
        m_fftWindow->setToolTip(tr("前三种使用周期窗，矩形窗适合包含完整周期的信号。频谱和分析报告采用同一窗口。"));
        auto* choices=new QHBoxLayout;
        m_regularOnly=new QCheckBox(tr("仅常规帧"));
        m_regularOnly->setObjectName("motionRegularGridOnly");
        m_regularOnly->setToolTip(tr("只选求解时按固定间隔输出的帧。补采点和非整步的末帧仍保留在时程内。短事件和高频成分可能遗漏或混叠。"));
        choices->addWidget(m_regularOnly);
        m_estimateSound=new QCheckBox(tr("估算声压"));
        m_estimateSound->setObjectName("motionSoundEstimate");
        m_estimateSound->setToolTip(tr("仅当所选线速度或线加速度代表表面均匀法向振动时启用。按 1 m 半球自由场估算，取 5 Hz 至 20 kHz 的有效频格。主峰在带外时不估算。"));
        choices->addWidget(m_estimateSound);
        choices->addStretch();
        m_foldSignalAnalysis->addRow(wrapNarrowRow(choices));
        m_soundFields=new QWidget;
        auto* radiation=new QFormLayout(m_soundFields);
        radiation->setContentsMargins(0,0,0,0);
        auto acousticValue=[&](const QString& name,double value,double maximum,QString unit) {
            auto* field=new QDoubleSpinBox;
            field->setButtonSymbols(QAbstractSpinBox::NoButtons);
            field->setDecimals(6);field->setRange(.000001,maximum);field->setValue(value);
            field->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            field->setKeyboardTracking(false);
            field->setSuffix(unit);
            radiation->addRow(new PanelLabel(name),field);
            return field;
        };
        m_radiatingArea=acousticValue(tr("辐射面积"),.04,1.e6," m²");
        m_radiatingArea->setObjectName("motionRadiatingArea");
        m_radiationEfficiency=acousticValue(tr("辐射效率"),.65,1.e3,{});
        m_radiationEfficiency->setObjectName("motionRadiationEfficiency");
        m_radiationEfficiency->setToolTip(tr("请使用试验或声学计算确定的正数，两个预填值仅供试算。"));
        m_soundFields->hide();
        m_foldSignalAnalysis->addRow(m_soundFields);
        auto updateSpectrum=[this] {
            if(!m_analysisPlot.isValid() || !m_analysisPlot.isXYMode)return;
            QString error;
            if(plotActiveCurveFftSpectrum(-1,nullptr,&error))return;
            restoreCurvePlot();
            m_lblSignalDiagnostics->setText(error);
            m_lblSignalDiagnostics->setToolTip(error);
            m_lblSignalDiagnostics->show();
        };
        connect(m_fftWindow,QOverload<int>::of(&QComboBox::currentIndexChanged),this,updateSpectrum);
        connect(m_regularOnly,&QCheckBox::toggled,this,updateSpectrum);
        connect(m_estimateSound,&QCheckBox::toggled,this,[this,updateSpectrum](bool active) {
            m_soundFields->setVisible(active);
            updateSpectrum();
        });
        for(auto* edit:{m_radiatingArea,m_radiationEfficiency})
            connect(edit,QOverload<double>::of(&QDoubleSpinBox::valueChanged),this,updateSpectrum);

        m_btnFftSpectrum = new QPushButton(QStringLiteral("FFT频谱"), this);
        m_btnFftSpectrum->setObjectName(QStringLiteral("motionCurveFftBtn"));
        m_btnRestoreTimePlot = new QPushButton(QStringLiteral("返回时域"), this);
        m_btnRestoreTimePlot->setObjectName(QStringLiteral("motionCurveRestoreTimeBtn"));
        m_btnImportTestCsv = new QPushButton(QStringLiteral("试验对比"), this);
        m_btnImportTestCsv->setObjectName(QStringLiteral("motionCurveTestCsvBtn"));
        m_btnAnalysisReport = new QPushButton(QStringLiteral("分析报告"), this);
        m_btnAnalysisReport->setObjectName(QStringLiteral("motionCurveReportBtn"));

        MxMotionExt::styleMotionPrimaryButton(m_btnFftSpectrum);
        MxMotionExt::styleMotionSecondaryButton(m_btnRestoreTimePlot);
        MxMotionExt::styleMotionSecondaryButton(m_btnImportTestCsv);
        MxMotionExt::styleMotionPrimaryButton(m_btnAnalysisReport);
        for (QPushButton* b : { m_btnFftSpectrum, m_btnRestoreTimePlot, m_btnImportTestCsv, m_btnAnalysisReport })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        m_btnFftSpectrum->setToolTip(QStringLiteral("按原始采样时间计算幅值谱。仅对线速度或线加速度提供均匀法向振动假设下的声压估算。"));
        m_btnRestoreTimePlot->setToolTip(tr("退出频谱或试验对比，恢复时间曲线"));
        m_btnImportTestCsv->setToolTip(QStringLiteral("导入外部试验 CSV/TXT 数据同屏叠绘，并计算 RMSE、峰值偏差与相关系数 R"));
        m_btnAnalysisReport->setToolTip(QStringLiteral("导出模型概况、可见曲线统计、目标曲线频谱以及有效的试验对比结果（HTML 或 PDF）。"));

        QHBoxLayout* sigRow1 = new QHBoxLayout();
        sigRow1->setContentsMargins(0, 0, 0, 0);
        sigRow1->setSpacing(4);
        sigRow1->addWidget(m_btnFftSpectrum, 1);
        sigRow1->addWidget(m_btnRestoreTimePlot, 1);
        m_foldSignalAnalysis->addRow(wrapNarrowRow(sigRow1));

        QHBoxLayout* sigRow2 = new QHBoxLayout();
        sigRow2->setContentsMargins(0, 0, 0, 0);
        sigRow2->setSpacing(4);
        sigRow2->addWidget(m_btnImportTestCsv, 1);
        sigRow2->addWidget(m_btnAnalysisReport, 1);
        m_foldSignalAnalysis->addRow(wrapNarrowRow(sigRow2));

        m_lblSignalDiagnostics = new QLabel(this);
        m_lblSignalDiagnostics->hide();
        m_lblSignalDiagnostics->setObjectName(QStringLiteral("motionSignalDiagnosticsLabel"));
        m_lblSignalDiagnostics->setMinimumWidth(0);
        m_lblSignalDiagnostics->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblSignalDiagnostics->setWordWrap(true);
        m_lblSignalDiagnostics->setTextFormat(Qt::PlainText);
        m_lblSignalDiagnostics->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        m_lblSignalDiagnostics->setStyleSheet(QStringLiteral(
            "QLabel { color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex()));
        m_foldSignalAnalysis->addRow(m_lblSignalDiagnostics);
        m_mainLayout->addWidget(m_foldSignalAnalysis);

        // --- 4. 导出设置 ---
        FoldSection* foldExport = new FoldSection("导出", this);
        m_spinExportInterval = new QSpinBox();
        m_spinExportInterval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spinExportInterval->setRange(0, 999999);
        m_spinExportInterval->setToolTip("0 表示全部导出；N 表示每隔 N 个点取一个");
        foldExport->addRow(new PanelLabel("抽样间隔:"), m_spinExportInterval);

        m_btnExportImage = new QPushButton(QStringLiteral("导出图片"));
        m_btnExportImage->setObjectName(QStringLiteral("motionExportCurveImageBtn"));
        m_btnExport = new QPushButton(QStringLiteral("导出数据"));
        m_btnExport->setObjectName(QStringLiteral("motionExportCurveCsvBtn"));
        MxMotionExt::styleMotionPrimaryButton(m_btnExportImage);
        MxMotionExt::styleMotionSecondaryButton(m_btnExport);
        for (QPushButton* b : { m_btnExportImage, m_btnExport })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(46);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        m_btnExportImage->setToolTip(QStringLiteral("将当前可见曲线导出为高清白底 PNG、无损矢量 SVG 或 PDF 报告插图"));
        m_btnExport->setToolTip(QStringLiteral("将当前可见曲线导出为 CSV 或 TXT 数据表"));
        QHBoxLayout* exportRow = new QHBoxLayout();
        exportRow->setContentsMargins(0, 0, 0, 0);
        exportRow->setSpacing(4);
        exportRow->addWidget(m_btnExportImage, 1);
        exportRow->addWidget(m_btnExport, 1);
        foldExport->addRow(wrapNarrowRow(exportRow));
        m_mainLayout->addWidget(foldExport);

        m_mainLayout->addStretch();
        MxMotionUi::configureCurveLayout(m_mainLayout);

        // 信号只连接一次，保持始终连接
        connect(m_comboSourceType, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionCurvePanel::onSourceTypeChanged);
        // 对象改变时先完成联动，再写回一次，避免用旧对象的分量生成请求。
        connect(m_comboObject, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
            populateVarCompCombo(getSelectedSourceTypeCode());
            if (!m_restoringRequest) m_restoredCurveTitle.clear();
            refreshVirtualGaugeSection();
            onUIChanged();
        });
        m_selector->onChanged = [this] {
            refreshCurveSelection();
            if (!m_restoringRequest) m_restoredCurveTitle.clear();
            if (isVirtualGaugeUiSelected())
                refreshVirtualGaugeSection();
            onUIChanged();
        };
        connect(m_btnAddCurve, &QPushButton::clicked, this, &mMotionCurvePanel::onAddCurve);
        connect(m_btnClearCurves, &QPushButton::clicked, this, &mMotionCurvePanel::onClearCurves);
        connect(m_btnExport, &QPushButton::clicked, this, &mMotionCurvePanel::onExportCurve);
        connect(m_btnExportImage, &QPushButton::clicked, this, &mMotionCurvePanel::onExportCurveImage);
        connect(m_btnFftSpectrum, &QPushButton::clicked, this, &mMotionCurvePanel::onPlotFftSpectrum);
        connect(m_comboSignalTarget, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
            m_comboSignalTarget->setToolTip(m_comboSignalTarget->currentData(Qt::ToolTipRole).toString());
            m_lastTestCompare = {};
            refreshTargetStatistics();
            if (!m_lblSignalDiagnostics->isHidden())
                restoreCurvePlot();
        });
        connect(m_btnRestoreTimePlot, &QPushButton::clicked, this, [this]() {
            refreshPlotCurves();
        });
        connect(m_btnImportTestCsv, &QPushButton::clicked, this, &mMotionCurvePanel::onImportTestCsvInteractive);
        connect(m_btnAnalysisReport, &QPushButton::clicked, this, &mMotionCurvePanel::onExportAnalysisReportInteractive);
        connect(m_comboXAxis, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            m_comboXAxis->setToolTip(m_comboXAxis->currentData(Qt::ToolTipRole).toString() + tr("\n选择结果通道可绘制 X-Y 关系曲线"));
            if (m_scenarioId < 0 || m_restoringRequest)
                return;
            if (getCVM && getCVM->getModelData()) {
                auto* md = getCVM->getModelData();
                auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
                MxMotionExt::setRecordExtensionFields(md, rec, QStringLiteral("scenarios"), m_scenarioId,
                                                      QJsonObject{{QStringLiteral("xAxisCurveRequestId"), xAxisCurveRequestId()}});
            }
            refreshPlotCurves();
        });
        connect(m_editTimeStart, &QLineEdit::editingFinished, this, &mMotionCurvePanel::onTimeRangeChanged);
        connect(m_editTimeEnd, &QLineEdit::editingFinished, this, &mMotionCurvePanel::onTimeRangeChanged);

        // 虚拟应变片交互连接
        connect(m_comboGaugeBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (isVirtualGaugeUiSelected() && m_comboGaugeBody->currentData().isValid()) {
                const int idx = findObjectIndex(kVirtualGaugeSourceUiCode, m_comboGaugeBody->currentData().toInt());
                if (idx >= 0 && idx != m_comboObject->currentIndex()) {
                    m_comboObject->setCurrentIndex(idx);
                    return;
                }
            }
            refreshVirtualGaugeSection();
        });
        connect(m_comboGaugeQty, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (isVirtualGaugeUiSelected() && m_comboGaugeQty->currentIndex() >= 0
                && m_comboGaugeQty->currentIndex() < m_varCompItems.size()) {
                m_selector->selectChannel(m_comboGaugeQty->currentIndex());
                if (!m_restoringRequest) m_restoredCurveTitle.clear();
                onUIChanged();
            }
            refreshVirtualGaugeSection();
        });
        connect(m_comboGaugeMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const bool manualNode = (m_comboGaugeMode->currentData().toInt() >= 0);
            m_spinGaugeNode->setEnabled(manualNode);
            refreshVirtualGaugeSection();
            if (isVirtualGaugeUiSelected())
                onUIChanged();
        });
        connect(m_spinGaugeNode, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
            if (m_comboGaugeMode->currentData().toInt() >= 0) {
                refreshVirtualGaugeSection();
                if (isVirtualGaugeUiSelected())
                    onUIChanged();
            }
        });
        connect(m_gaugePicker, &mPointPickerWidget::coordinateChanged, this, [this]() {
            auto* scenario = getScenario();
            if (!scenario || !scenario->hasResult())
                return;
            const int bodyId = m_comboGaugeBody->currentData().isValid()
                ? m_comboGaugeBody->currentData().toInt()
                : getSelectedObjectId();
            const QVector3D picked = m_gaugePicker->coordinate();
            const int nearestNode = mMotionResultQueryService::findNearestFlexNode(
                scenario->getResult(), bodyId, picked, getCVM ? getCVM->getModelData() : nullptr, m_scenarioId);
            if (nearestNode >= 0) {
                {
                    const QSignalBlocker blkMode(m_comboGaugeMode);
                    const QSignalBlocker blkSpin(m_spinGaugeNode);
                    m_comboGaugeMode->setCurrentIndex(1); // 指定网格节点
                    m_spinGaugeNode->setEnabled(true);
                    m_spinGaugeNode->setValue(nearestNode);
                }
                refreshVirtualGaugeSection();
                if (isVirtualGaugeUiSelected())
                    onUIChanged();
            }
        });
        connect(m_btnAddGaugeCurve, &QPushButton::clicked, this, [this]() {
            if (m_comboGaugeBody->count() == 0)
                return;
            const int bodyId = m_comboGaugeBody->currentData().toInt();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            const auto qty = selectedVirtualGaugeQuantity();
            addVirtualStrainGaugeCurve(bodyId, nodeParam, qty);
        });
        connect(m_btnJumpGaugePeak, &QPushButton::clicked, this, [this]() {
            jumpToVirtualGaugePeakFrame();
        });
    }

    MechMotionData::mMotionScenario* mMotionCurvePanel::getScenario() const
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || m_scenarioId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(m_scenarioId);
    }

    void mMotionCurvePanel::newMotionCurvePanel()
    {
        setEditing(true);
        m_scenarioId = -1;
        m_lastTestCompare = {};
        clearSignalDiagnostics();

        const QSignalBlocker blockerSrc(m_comboSourceType);
        const QSignalBlocker blockerObj(m_comboObject);

        populateSourceTypeCombo();
        if (m_comboSourceType->count() > 0) {
            m_comboSourceType->setCurrentIndex(0);
            populateObjectCombo(static_cast<CurveSourceGroup>(m_comboSourceType->currentData().toInt()));
            populateVarCompCombo(getSelectedSourceTypeCode());
        } else {
            m_comboObject->clear();
            populateVarCompCombo(getSelectedSourceTypeCode());
        }
        m_restoredCurveTitle.clear();

        m_listCurves->clear();
        m_editTimeStart->clear();
        m_editTimeEnd->clear();
    }

    void mMotionCurvePanel::editMotionCurvePanel(int scenarioId)
    {
        setEditing(true);
        m_scenarioId = scenarioId;
        clearSignalDiagnostics();
        if (m_lastTestCompare.scenarioId != scenarioId)
            m_lastTestCompare = {};

        auto* scenario = getScenario();
        if (!scenario) {
            m_lastTestCompare = {};
            return;
        }

        // 默认时间范围为结果全程
        if (scenario->hasResult() && scenario->getResult()->getFrameCount() > 0) {
            const QSignalBlocker blockerStart(m_editTimeStart);
            const QSignalBlocker blockerEnd(m_editTimeEnd);
            m_editTimeStart->setText(QString::number(scenario->getResult()->m_frames.front().m_time, 'g', 12));
            m_editTimeEnd->setText(QString::number(scenario->getResult()->getTotalTime(), 'g', 12));
        }

        // 动态刷新当前模型/结果中存在的源大类（隐藏空大类，对齐商软体验）
        {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            populateSourceTypeCombo();
        }

        if (scenario->hasCurrentCurveRequest()) {
            applyRequestToUI(scenario->getCurrentCurveRequest());
        } else {
            const QSignalBlocker blockerObj(m_comboObject);
            onSourceTypeChanged(m_comboSourceType->currentIndex());
        }

        rebuildCurveList();
        if (m_comboXAxis && getCVM && getCVM->getModelData()) {
            auto* md = getCVM->getModelData();
            const auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
            const int savedXId = rec.extDoc.entity(QStringLiteral("scenarios"), m_scenarioId)
                                     .value(QStringLiteral("xAxisCurveRequestId")).toInt(-1);
            const int idx = m_comboXAxis->findData(savedXId);
            const QSignalBlocker blkX(m_comboXAxis);
            m_comboXAxis->setCurrentIndex(idx >= 0 ? idx : 0);
            m_comboXAxis->setToolTip(m_comboXAxis->currentData(Qt::ToolTipRole).toString() + tr("\n选择结果通道可绘制 X-Y 关系曲线"));
        }
        refreshVirtualGaugeSection();
        // 切换后自动显示该方案的曲线列表
        refreshPlotCurves();
    }

    void mMotionCurvePanel::uneditMotionCurvePanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_scenarioId = -1;
        m_listCurves->clear();
        clearVirtualGauge3dProbe();

        // 清空轴标题（曲线窗内容保留，动画面板打开时会按方案重新显示）
        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (plotView) {
            PlotView::AxisSettings xAxis = plotView->getAxisSettings(PlotView::X_Bottom);
            xAxis.title = QStringLiteral("");
            plotView->setAxisSettings(PlotView::X_Bottom, xAxis);

            PlotView::AxisSettings yAxis = plotView->getAxisSettings(PlotView::Y_Left);
            yAxis.title = QStringLiteral("");
            plotView->setAxisSettings(PlotView::Y_Left, yAxis);
        }
    }

    void mMotionCurvePanel::updateUIFromData()
    {
        auto* scenario = getScenario();
        if (!scenario) return;

        {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            populateSourceTypeCombo();
        }

        if (scenario->hasCurrentCurveRequest()) {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            const QSignalBlocker blockerObj(m_comboObject);
            applyRequestToUI(scenario->getCurrentCurveRequest());
        }
    }

    QVector<mMotionCurvePanel::SourceObjectEntry> mMotionCurvePanel::collectGroupEntries(CurveSourceGroup group) const
    {
        QVector<SourceObjectEntry> out;
        if (!getCVM || !getCVM->getModelData())
            return out;

        auto* rawModelData = getCVM->getModelData();
        auto modelData = MxMotionExt::mxMotionModel(rawModelData);
        const auto channels = nativeChannels(m_scenarioId);
        const auto& rec = MxMotionExt::mxMotionRecord(rawModelData);

        auto appendNativeType = [&](CurveSourceType type) {
            const QString collection = mMotionCurveRequest::collectionForSource(type);
            if (collection.isEmpty())
                return;
            const int code = static_cast<int>(type);
            const QString tag = subTypeTagForCode(code);
            QSet<int> added;
            for (const auto& value : channels) {
                const auto row = value.toObject();
                const int id = row.value("sourceId").toInt(-1);
                if (row.value("sourceType").toString() != collection || id < 0 || added.contains(id))
                    continue;
                QString name = row.value("sourceName").toString();
                if (name.isEmpty())
                    name = QString::number(id);
                out.push_back({code, id, name, tag});
                added.insert(id);
            }
            // 对于接触/力元等对象，若尚未求解或当前方案无通道但模型已启用定义，也允许提前浏览选择
            if (type == CurveSourceType::Contact) {
                if (modelData) {
                    auto& mgr = modelData->getManager<MechMotionData::mMotionContactManager>(Physical_MotionContact);
                    for (int id : mgr.getAllIDs()) {
                        if (added.contains(id))
                            continue;
                        if (auto* data = mgr.getData(id)) {
                            out.push_back({code, id, data->getName(), tag});
                            added.insert(id);
                        }
                    }
                }
                for (const auto& val : rec.extDoc.collection(QStringLiteral("contacts"))) {
                    const auto obj = val.toObject();
                    const int id = obj.value("id").toInt(-1);
                    if (id < 0 || added.contains(id) || !obj.value("enabled").toBool(true))
                        continue;
                    QString name = obj.value("name").toString().trimmed();
                    if (name.isEmpty())
                        name = QStringLiteral("接触_%1").arg(id);
                    out.push_back({code, id, name, tag});
                    added.insert(id);
                }
            }
        };

        switch (group) {
        case CurveSourceGroup::Body: {
            if (modelData) {
                auto& mgr = modelData->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
                for (int id : mgr.getAllIDs()) {
                    if (auto* data = mgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Body), id, data->getName(), {}});
                }
            }
            break;
        }
        case CurveSourceGroup::Marker: {
            if (modelData) {
                auto& mgr = modelData->getManager<MechMotionData::mMotionMarkerManager>(Physical_MotionMarker);
                for (int id : mgr.getAllIDs()) {
                    if (auto* data = mgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Marker), id, data->getName(), {}});
                }
            }
            break;
        }
        case CurveSourceGroup::FlexBody: {
            appendNativeType(CurveSourceType::AutoFlexBody);
            appendNativeType(CurveSourceType::ImportedMnfBody);
            // 虚拟应变片（动应力/动应变测点）归并到柔性体大类下
            const auto* scenario = getScenario();
            QSet<int> addedGaugeBodies;
            const QString gaugeTag = subTypeTagForCode(kVirtualGaugeSourceUiCode);
            if (scenario && scenario->hasResult()) {
                for (const auto& fb : scenario->getResult()->m_flexBodies) {
                    if (addedGaugeBodies.contains(fb.m_bodyId))
                        continue;
                    QString label = fb.m_name.trimmed();
                    if (label.isEmpty())
                        label = QStringLiteral("柔性体_%1").arg(fb.m_bodyId);
                    out.push_back({kVirtualGaugeSourceUiCode, fb.m_bodyId, label, gaugeTag});
                    addedGaugeBodies.insert(fb.m_bodyId);
                }
            }
            if (addedGaugeBodies.isEmpty()) {
                for (const char* col : {"autoFlexBodies", "importedMnfBodies"}) {
                    for (const auto& val : rec.extDoc.collection(QLatin1String(col))) {
                        const auto obj = val.toObject();
                        const int bid = obj.value("targetBodyId").toInt(-1);
                        if (!obj.value("enabled").toBool(true) || bid < 0 || addedGaugeBodies.contains(bid))
                            continue;
                        QString label = obj.value("name").toString().trimmed();
                        if (label.isEmpty())
                            label = QStringLiteral("柔性体_%1").arg(bid);
                        out.push_back({kVirtualGaugeSourceUiCode, bid, label, gaugeTag});
                        addedGaugeBodies.insert(bid);
                    }
                }
            }
            break;
        }
        case CurveSourceGroup::Joint: {
            if (modelData) {
                auto& jointMgr = modelData->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
                const QString jTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Joint));
                for (int id : jointMgr.getAllIDs()) {
                    if (auto* data = jointMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Joint), id, data->getName(), jTag});
                }
                auto& coupMgr = modelData->getManager<MechMotionData::mMotionCouplingManager>(Physical_MotionCoupling);
                const QString cTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Coupling));
                for (int id : coupMgr.getAllIDs()) {
                    if (auto* data = coupMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Coupling), id, data->getName(), cTag});
                }
            }
            break;
        }
        case CurveSourceGroup::Drive: {
            if (modelData) {
                auto& driveMgr = modelData->getManager<MechMotionData::mMotionDriveManager>(Physical_MotionDrive);
                const QString dTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Drive));
                for (int id : driveMgr.getAllIDs()) {
                    if (auto* data = driveMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Drive), id, data->getName(), dTag});
                }
            }
            appendNativeType(CurveSourceType::BodyDrive);
            break;
        }
        case CurveSourceGroup::Force: {
            for (CurveSourceType ft : {
                     CurveSourceType::Spring,
                     CurveSourceType::SoftStop,
                     CurveSourceType::TensionCable,
                     CurveSourceType::FlexibleCable,
                     CurveSourceType::PulleyCable,
                     CurveSourceType::AircraftStrut,
                     CurveSourceType::VectorForce,
                     CurveSourceType::ScalarForce,
                     CurveSourceType::ScalarTorque,
                     CurveSourceType::ThreePointForce,
                     CurveSourceType::ThreePointTorque}) {
                appendNativeType(ft);
            }
            break;
        }
        case CurveSourceGroup::Contact: {
            appendNativeType(CurveSourceType::Contact);
            break;
        }
        case CurveSourceGroup::SensorControl: {
            // 已求解的元件输出和表达式测量不一定在旧式管理器中。
            appendNativeType(CurveSourceType::Sensor);
            QSet<int> resultSensors;
            for (const auto& value:channels) {
                const auto ch=value.toObject();
                if (ch.value("sourceType")=="sensors") resultSensors.insert(ch.value("sourceId").toInt(-1));
            }
            if (modelData) {
                auto& sMgr = modelData->getManager<MechMotionData::mMotionSensorManager>(Physical_MotionSensor);
                const QString sTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Sensor));
                for (int id : sMgr.getAllIDs()) {
                    if (resultSensors.contains(id)) continue;
                    auto* data = sMgr.getData(id);
                    if (data && data->isEnabled())
                        out.push_back({static_cast<int>(CurveSourceType::Sensor), id, data->getName(), sTag});
                }
                auto& cMgr = modelData->getManager<MechMotionData::mMotionControllerManager>(Physical_MotionController);
                const QString cTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Controller));
                for (int id : cMgr.getAllIDs()) {
                    auto* data = cMgr.getData(id);
                    if (data && data->isEnabled())
                        out.push_back({static_cast<int>(CurveSourceType::Controller), id, data->getName(), cTag});
                }
            }
            break;
        }
        case CurveSourceGroup::Mechatronics: {
            for (CurveSourceType mt : {
                     CurveSourceType::HydraulicCylinder,
                     CurveSourceType::HydraulicMotor,
                     CurveSourceType::HydraulicNode,
                     CurveSourceType::HydraulicComponent,
                     CurveSourceType::PowerSupply,
                     CurveSourceType::Inverter,
                     CurveSourceType::ElectricMotor,
                     CurveSourceType::EhaActuator,
                     CurveSourceType::EmaActuator}) {
                appendNativeType(mt);
            }
            break;
        }
        }
        return out;
    }

    void mMotionCurvePanel::populateSourceTypeCombo()
    {
        const int prevGroup = m_comboSourceType->currentData().isValid()
            ? m_comboSourceType->currentData().toInt()
            : -1;
        m_comboSourceType->clear();

        static const CurveSourceGroup kAllGroups[] = {
            CurveSourceGroup::Body,
            CurveSourceGroup::Marker,
            CurveSourceGroup::FlexBody,
            CurveSourceGroup::Joint,
            CurveSourceGroup::Drive,
            CurveSourceGroup::Force,
            CurveSourceGroup::Contact,
            CurveSourceGroup::SensorControl,
            CurveSourceGroup::Mechatronics
        };

        // 对标主流商软（ADAMS / RecurDyn / Ansys Motion）：仅展示当前模型或结果中实际存在对象的物理大类
        for (CurveSourceGroup group : kAllGroups) {
            if (!collectGroupEntries(group).isEmpty())
                m_comboSourceType->addItem(sourceGroupLabel(group), static_cast<int>(group));
        }

        // 空模型兜底，保留常用基础分类避免下拉框空白
        if (m_comboSourceType->count() == 0) {
            for (CurveSourceGroup fallback : {
                     CurveSourceGroup::Body,
                     CurveSourceGroup::Marker,
                     CurveSourceGroup::Joint,
                     CurveSourceGroup::Drive,
                     CurveSourceGroup::Contact,
                     CurveSourceGroup::SensorControl}) {
                m_comboSourceType->addItem(sourceGroupLabel(fallback), static_cast<int>(fallback));
            }
        }

        const int restoreIdx = m_comboSourceType->findData(prevGroup);
        if (restoreIdx >= 0)
            m_comboSourceType->setCurrentIndex(restoreIdx);
        else if (m_comboSourceType->count() > 0)
            m_comboSourceType->setCurrentIndex(0);
    }

    void mMotionCurvePanel::populateObjectCombo(CurveSourceGroup group)
    {
        m_comboObject->clear();
        const auto entries = collectGroupEntries(group);
        if (entries.isEmpty())
            return;

        QSet<int> distinctSubTypes;
        for (const auto& entry : entries)
            distinctSubTypes.insert(entry.sourceTypeCode);
        const bool showSubTypePrefix = (distinctSubTypes.size() > 1);

        for (const auto& entry : entries) {
            const QString display = (showSubTypePrefix && !entry.subTypeTag.isEmpty())
                ? QStringLiteral("[%1] %2").arg(entry.subTypeTag, entry.rawName)
                : entry.rawName;
            m_comboObject->addItem(display, entry.objectId);
            const int idx = m_comboObject->count() - 1;
            m_comboObject->setItemData(idx, entry.sourceTypeCode, objectSourceTypeRole);
            m_comboObject->setItemData(idx, entry.rawName, objectRawNameRole);
            m_comboObject->setItemData(idx, display, Qt::ToolTipRole);
        }
    }

    void mMotionCurvePanel::populateVarCompCombo(int sourceTypeCode, const mMotionCurveRequest* request)
    {
        m_varCompItems.clear();
        if (getSelectedObjectId() >= 0 && !m_comboObject->currentData(unavailableObjectRole).toBool())
            buildVarCompItems(sourceTypeCode);

        QVector<MxMotionUi::CurveChoice> choices;
        int preferred = -1;
        for (int i = 0; i < m_varCompItems.size(); ++i) {
            const auto& vc = m_varCompItems[i];
            const auto& native = vc.nativeChannel;
            const QString variable = native.value("variable").toString(mMotionCurveRequest::nameForVariable(vc.variable));
            choices.append({variable, vc.label, vc.axis, vc.unit, i});
            if (!request)
                continue;
            const bool match = request->isNativeChannel()
                ? native.value("sourceType").toString() == request->m_nativeSource
                    && variable == request->m_nativeVariable
                    && (sourceTypeCode == kVirtualGaugeSourceUiCode
                        || native.value("component").toInt(-2) == request->m_nativeComponent
                        || (request->m_nativeComponent==-1 && native.value("components").toInt()==1))
                : vc.variable == request->m_variable && vc.component == request->m_component;
            if (match)
                preferred = i;
        }
        // 旧请求的对象或分量暂不可用时，只回显原选择，不替换为另一条曲线。
        if (request && preferred < 0) {
            preferred = m_varCompItems.size();
            const QString label = request->getVariableLabel() + tr("（结果不可用）");
            m_varCompItems.append({request->m_variable, request->m_component, label, {}, {}, {}, false});
            choices.append({QStringLiteral("__missing__"), label, {}, {}, preferred});
        }
        m_selector->setChoices(std::move(choices), preferred);
        refreshCurveSelection();
    }

    void mMotionCurvePanel::refreshCurveSelection()
    {
        m_comboSourceType->setToolTip(m_comboSourceType->currentText());
        m_comboSourceType->setEnabled(m_comboSourceType->count() > 1);
        m_comboObject->setToolTip(m_comboObject->currentText());
        m_comboObject->setEnabled(m_comboObject->count() > 1);
        const int i = m_selector->channel();
        const bool valid = i >= 0 && i < m_varCompItems.size() && m_varCompItems[i].available;
        m_btnAddCurve->setEnabled(valid);
        m_btnAddCurve->setToolTip(valid ? tr("将所选结果叠加到绘图窗") : tr("请选择有结果的对象和物理量"));
    }

    void mMotionCurvePanel::buildVarCompItems(int sourceTypeCode)
    {

        if (sourceTypeCode == kVirtualGaugeSourceUiCode) {
            const int bodyId = getSelectedObjectId();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            for (MxMotionExt::FlexDynamicQuantity qty : MxMotionExt::allStressAndStrainQuantities()) {
                const QString label = MxMotionExt::flexQuantityComboLabel(qty);
                QJsonObject meta{
                    {"sourceType", QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource)},
                    {"sourceId", bodyId},
                    {"variable", MxMotionExt::flexQuantityKey(qty)},
                    {"component", nodeParam},
                    {"displayLabel", label},
                    {"unit", MxMotionExt::flexQuantityUnit(qty)},
                    {"legacyItem", false}
                };
                m_varCompItems.append({CurveVariable::NativeChannel, CurveComponent::Magnitude, label, meta});
            }
            return;
        }

        const auto type = static_cast<MechMotionData::CurveSourceType>(sourceTypeCode);

        auto addVC = [this](CurveVariable var, CurveComponent comp, const QString& label) {
            m_varCompItems.append({var, comp, label, {}});
        };

        const auto collection = mMotionCurveRequest::collectionForSource(type);
        auto addVecVars = [this](const QString& base, CurveVariable var) {
            m_varCompItems.append({var, CurveComponent::X, base, {}, "X"});
            m_varCompItems.append({var, CurveComponent::Y, base, {}, "Y"});
            m_varCompItems.append({var, CurveComponent::Z, base, {}, "Z"});
            m_varCompItems.append({var, CurveComponent::Magnitude, base, {}, tr("幅值")});
        };

        auto addMotion = [&](CurveVariable variable) {
            const auto key=mMotionCurveRequest::nameForVariable(variable);
            addVecVars(collection=="drives"?MxMotionUi::resultVariableLabel(collection,key)
                                            :MxMotionUi::kinematicLabel(collection,key),variable);
        };

        switch (type) {
        case MechMotionData::CurveSourceType::Marker:
            addMotion(CurveVariable::Position);
            addMotion(CurveVariable::Velocity);
            addMotion(CurveVariable::Acceleration);
            addMotion(CurveVariable::Rotation);
            addMotion(CurveVariable::AngularVelocity);
            addMotion(CurveVariable::AngularAcceleration);
            break;

        case MechMotionData::CurveSourceType::Body:
            addMotion(CurveVariable::Position);
            addMotion(CurveVariable::Velocity);
            addMotion(CurveVariable::Acceleration);
            addMotion(CurveVariable::Rotation);
            addMotion(CurveVariable::AngularVelocity);
            addMotion(CurveVariable::AngularAcceleration);
            addMotion(CurveVariable::Displacement);
            addVC(MechMotionData::CurveVariable::PotentialEnergy, MechMotionData::CurveComponent::Magnitude, "势能");
            addVC(MechMotionData::CurveVariable::KineticEnergy, MechMotionData::CurveComponent::Magnitude, "动能");
            break;

        case MechMotionData::CurveSourceType::Joint:
            addMotion(CurveVariable::Position);
            addMotion(CurveVariable::Velocity);
            addMotion(CurveVariable::Acceleration);
            addMotion(CurveVariable::Rotation);
            addMotion(CurveVariable::AngularVelocity);
            addMotion(CurveVariable::AngularAcceleration);
            addVecVars("全局系基本体反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("全局系基本体反力矩", MechMotionData::CurveVariable::ReactionTorque);
            break;

        case MechMotionData::CurveSourceType::Coupling:
            addMotion(CurveVariable::Position);
            addMotion(CurveVariable::Velocity);
            addMotion(CurveVariable::Acceleration);
            addMotion(CurveVariable::Rotation);
            addMotion(CurveVariable::AngularVelocity);
            addMotion(CurveVariable::AngularAcceleration);
            addVecVars("全局系基本体反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("全局系基本体反力矩", MechMotionData::CurveVariable::ReactionTorque);
            break;

        case MechMotionData::CurveSourceType::Drive:
            addMotion(CurveVariable::Position);
            addMotion(CurveVariable::Velocity);
            addMotion(CurveVariable::Acceleration);
            addMotion(CurveVariable::Rotation);
            addVC(MechMotionData::CurveVariable::ImposedValue, MechMotionData::CurveComponent::Magnitude, "驱动位移");
            addVC(MechMotionData::CurveVariable::ImposedSpeed, MechMotionData::CurveComponent::Magnitude, "驱动速度");
            addVC(MechMotionData::CurveVariable::ImposedAcc, MechMotionData::CurveComponent::Magnitude, "驱动加速度");
            addVecVars("基本端驱动力", MechMotionData::CurveVariable::ActuationForce);
            addVecVars("基本端驱动力矩", MechMotionData::CurveVariable::ActuationTorque);
            addVecVars("基本端约束反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("基本端约束反力矩", MechMotionData::CurveVariable::ReactionTorque);
            break;

        case MechMotionData::CurveSourceType::Sensor: {
            // 按当前所选传感器实例区分输出形态：标量型仅"传感器值"，矢量型提供分量
            if (sensorIsScalar(findSensor(m_comboObject->currentData().toInt()))) {
                addVC(MechMotionData::CurveVariable::SensorValue,
                    MechMotionData::CurveComponent::Magnitude, "传感器值");
            }
            else {
                addVecVars(tr("传感器值"), CurveVariable::SensorValue);
            }
            break;
        }
        case MechMotionData::CurveSourceType::Controller: {
            // PID 历史为标量序列：目标值/反馈值/误差/输出
            addVC(MechMotionData::CurveVariable::PidTarget,   MechMotionData::CurveComponent::Magnitude, "目标值");
            addVC(MechMotionData::CurveVariable::PidFeedback, MechMotionData::CurveComponent::Magnitude, "反馈值");
            addVC(MechMotionData::CurveVariable::PidError,    MechMotionData::CurveComponent::Magnitude, "误差");
            addVC(MechMotionData::CurveVariable::PidOutput,   MechMotionData::CurveComponent::Magnitude, "输出");
            break;
        }
        default: break;
        }
        // 同名枚举和原生通道合成一个选项，旧的传感器连续转角等查询仍走原路径。
        QSet<QString> added;
        for (const auto& value : nativeChannels(m_scenarioId)) {
            const auto channel = value.toObject();
            if (channel.value("sourceType").toString() != collection || channel.value("sourceId").toInt(-1) != getSelectedObjectId())
                continue;
            const QString variable = channel.value("variable").toString();
            const int count = channel.value("components").toInt();
            if (variable.isEmpty() || count < 1 || count > 1024 || added.contains(variable))
                continue;
            added.insert(variable);
            const QString label = channel.value("label").toString(variable);
            const QString unit = channel.value("unit").toString();
            const auto var = mMotionCurveRequest::variableFromName(variable);
            // 部分关节传感器的输出随测量定义变化，以已记录的标量维数为准。
            if (count == 1 && var != CurveVariable::NativeChannel) {
                m_varCompItems.erase(std::remove_if(m_varCompItems.begin(), m_varCompItems.end(), [var](const VarCompItem& vc) {
                    return vc.variable == var && vc.component != CurveComponent::Magnitude;
                }), m_varCompItems.end());
            }
            const bool magnitude = count == 3 && variable != "Rotation" && variable != "RotationJ";
            for (int c = 0; c < count + int(magnitude); ++c) {
                const int nativeComponent = c == count ? -1 : c;
                const auto comp = count == 1 || nativeComponent < 0
                    ? CurveComponent::Magnitude : static_cast<CurveComponent>(c);
                QString axis;
                if (nativeComponent < 0) axis = tr("幅值");
                else if (count == 3) axis = QChar('X' + c);
                else if (count > 1) axis = tr("分量 %1").arg(c + 1);

                auto metadata = channel;
                metadata["component"] = nativeComponent;
                QString fullLabel = axis.isEmpty() ? label : label + QLatin1Char(' ') + axis;
                if (!unit.isEmpty()) fullLabel += QStringLiteral(" (%1)").arg(unit);
                metadata["displayLabel"] = fullLabel;
                VarCompItem* existing = nullptr;
                if (var != CurveVariable::NativeChannel) {
                    for (auto& item : m_varCompItems) {
                        if (item.variable != var) continue;
                        item.unit = unit;
                        if (item.component == comp && item.nativeChannel.isEmpty())
                            existing = &item;
                    }
                }
                metadata["legacyItem"] = existing != nullptr;
                if (existing) {
                    existing->nativeChannel = metadata;
                    existing->axis = axis;
                } else {
                    m_varCompItems.append({var, comp, label, metadata, axis, unit});
                }
            }
        }
        if (type==CurveSourceType::Drive && added.contains("EffortApplied")) {
            m_varCompItems.erase(std::remove_if(m_varCompItems.begin(),m_varCompItems.end(),[](const VarCompItem& item) {
                return item.variable==CurveVariable::ImposedValue || item.variable==CurveVariable::ImposedSpeed ||
                       item.variable==CurveVariable::ImposedAcc;
            }),m_varCompItems.end());
        }
    }

    void mMotionCurvePanel::onSourceTypeChanged(int index)
    {
        if (index < 0) return;
        const int groupCode = m_comboSourceType->currentData().toInt();
        {
            const QSignalBlocker blockerObj(m_comboObject);
            if (groupCode == kCustomChannelGroupCode)
                m_comboObject->clear();
            else
                populateObjectCombo(static_cast<CurveSourceGroup>(groupCode));
            populateVarCompCombo(getSelectedSourceTypeCode());
        }
        if (!m_restoringRequest) m_restoredCurveTitle.clear();
        refreshVirtualGaugeSection();
        onUIChanged();
    }

    int mMotionCurvePanel::getSelectedSourceTypeCode() const
    {
        if (m_comboObject && m_comboObject->currentIndex() >= 0) {
            const QVariant v = m_comboObject->currentData(objectSourceTypeRole);
            if (v.isValid())
                return v.toInt();
        }
        const int groupCode = m_comboSourceType ? m_comboSourceType->currentData().toInt() : 0;
        switch (static_cast<CurveSourceGroup>(groupCode)) {
        case CurveSourceGroup::Body:          return static_cast<int>(CurveSourceType::Body);
        case CurveSourceGroup::Marker:        return static_cast<int>(CurveSourceType::Marker);
        case CurveSourceGroup::FlexBody:      return static_cast<int>(CurveSourceType::AutoFlexBody);
        case CurveSourceGroup::Joint:         return static_cast<int>(CurveSourceType::Joint);
        case CurveSourceGroup::Drive:         return static_cast<int>(CurveSourceType::Drive);
        case CurveSourceGroup::Force:         return static_cast<int>(CurveSourceType::Spring);
        case CurveSourceGroup::Contact:       return static_cast<int>(CurveSourceType::Contact);
        case CurveSourceGroup::SensorControl: return static_cast<int>(CurveSourceType::Sensor);
        case CurveSourceGroup::Mechatronics:  return static_cast<int>(CurveSourceType::HydraulicCylinder);
        }
        return static_cast<int>(CurveSourceType::NativeChannel);
    }

    int mMotionCurvePanel::getSelectedObjectId() const
    {
        return m_comboObject && m_comboObject->currentData().isValid()
            ? m_comboObject->currentData().toInt()
            : -1;
    }

    QString mMotionCurvePanel::getSelectedObjectName() const
    {
        if (!m_comboObject || m_comboObject->currentIndex() < 0)
            return {};
        const QString raw = m_comboObject->currentData(objectRawNameRole).toString();
        return raw.isEmpty() ? m_comboObject->currentText() : raw;
    }

    int mMotionCurvePanel::findObjectIndex(int sourceTypeCode, int objectId) const
    {
        if (!m_comboObject)
            return -1;
        for (int i = 0; i < m_comboObject->count(); ++i) {
            if (m_comboObject->itemData(i, objectSourceTypeRole).toInt() == sourceTypeCode
                && m_comboObject->itemData(i).toInt() == objectId) {
                return i;
            }
        }
        return -1;
    }

    mMotionCurvePanel::VarCompItem mMotionCurvePanel::getSelectedVarComp() const
    {
        return m_varCompItems.value(m_selector->channel());
    }

    QString mMotionCurvePanel::requestTitle(const MechMotionData::mMotionCurveRequest& req)
    {
        return req.m_requestName.isEmpty() ? req.getFullLabel() : req.m_requestName;
    }

    QString mMotionCurvePanel::uniqueCurveTitle(const QString& base) const
    {
        auto* scenario = getScenario();
        if (!scenario) return base;

        auto titleUsed = [scenario](const QString& title) {
            for (const auto& item : scenario->getCurveRequests()) {
                if (requestTitle(item) == title)
                    return true;
            }
            return false;
        };

        QString title = base;
        int suffix = 2;
        while (titleUsed(title)) {
            title = QString("%1 (%2)").arg(base).arg(suffix);
            ++suffix;
        }
        return title;
    }

    QColor mMotionCurvePanel::autoColorFor(int index)
    {
        const auto& palette = PlotView::PlotColor;
        if (palette.isEmpty())
            return QColor(Qt::red);
        return palette.value(index % palette.size());
    }

    void mMotionCurvePanel::rebuildCurveList()
    {
        m_listCurves->clear();

        auto* scenario = getScenario();
        if (!scenario) {
            MxMotionUi::resizeCurveList(m_listCurves);
            refreshXAxisCombo();
            return;
        }

        const auto& requests = scenario->getCurveRequests();
        for (int i = 0; i < static_cast<int>(requests.size()); ++i) {
            auto* item = new QListWidgetItem(m_listCurves);
            item->setData(Qt::UserRole, requests[i].m_requestId);
            QWidget* row = createCurveRowWidget(requests[i], i);
            item->setSizeHint(QSize(0, row->sizeHint().height()));
            m_listCurves->setItemWidget(item, row);
        }
        MxMotionUi::resizeCurveList(m_listCurves);
        refreshXAxisCombo();
    }

    void mMotionCurvePanel::refreshXAxisCombo()
    {
        if (!m_comboXAxis)
            return;
        const int prevReqId = m_comboXAxis->currentData().isValid() ? m_comboXAxis->currentData().toInt() : -1;
        const QSignalBlocker blk(m_comboXAxis);
        m_comboXAxis->clear();
        m_comboXAxis->addItem(QStringLiteral("时间 (s)"), -1);
        m_comboXAxis->setItemData(0, tr("时间 (s)"), Qt::ToolTipRole);

        if (auto* scenario = getScenario()) {
            for (const auto& req : scenario->getCurveRequests()) {
                const auto caption = curveCaption(req, m_scenarioId);
                m_comboXAxis->addItem(caption.compact, req.m_requestId);
                m_comboXAxis->setItemData(m_comboXAxis->count() - 1, caption.tip, Qt::ToolTipRole);
            }
        }
        const int idx = m_comboXAxis->findData(prevReqId);
        m_comboXAxis->setCurrentIndex(idx >= 0 ? idx : 0);
        m_comboXAxis->setToolTip(m_comboXAxis->currentData(Qt::ToolTipRole).toString() + tr("\n选择结果通道可绘制 X-Y 关系曲线"));
    }

    int mMotionCurvePanel::xAxisCurveRequestId() const
    {
        if (!m_comboXAxis || !m_comboXAxis->currentData().isValid())
            return -1;
        return m_comboXAxis->currentData().toInt();
    }

    bool mMotionCurvePanel::setXAxisCurveRequestId(int requestId)
    {
        if (!m_comboXAxis)
            return false;
        refreshXAxisCombo();
        const int idx = m_comboXAxis->findData(requestId);
        if (idx < 0)
            return false;
        m_comboXAxis->setCurrentIndex(idx);
        refreshPlotCurves();
        return true;
    }

    QWidget* mMotionCurvePanel::createCurveRowWidget(const MechMotionData::mMotionCurveRequest& req, int rowIndex)
    {
        QWidget* row = new QWidget(m_listCurves);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(4, 2, 4, 2);
        layout->setSpacing(6);

        const int requestId = req.m_requestId;
        const QColor initColor = req.m_color.isValid() ? req.m_color : autoColorFor(rowIndex);

        // 色块按钮：打开取色对话框
        auto* colorBtn = new QToolButton(row);
        const int swatch = MxFunctions::UiMetrics::choiceSize();
        colorBtn->setFixedSize(swatch, swatch);
        colorBtn->setToolTip(tr("修改曲线颜色"));
        auto styleColorBtn = [colorBtn](const QColor& c) {
            colorBtn->setProperty("mxBtnNoTheme", true);
            colorBtn->setStyleSheet(QStringLiteral("QToolButton { background-color: %1; border: 1px solid %2; border-radius: 2px; padding: 0px; }")
                .arg(c.name(), MxFunctions::UiPalette::borderHex()));
        };
        styleColorBtn(initColor);
        connect(colorBtn, &QToolButton::clicked, this, [this, requestId, styleColorBtn]() {
            auto* scenario = getScenario();
            const MechMotionData::mMotionCurveRequest* cur = findRequest(scenario, requestId);
            if (!scenario || !cur) return;

            const QColor picked = QColorDialog::getColor(
                cur->m_color.isValid() ? cur->m_color : QColor(Qt::white), this, tr("选择曲线颜色"));
            if (!picked.isValid()) return;

            MechMotionData::mMotionCurveRequest updated = *cur;
            updated.m_color = picked;
            scenario->updateCurveRequest(updated);
            styleColorBtn(picked);
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        const auto caption = curveCaption(req, m_scenarioId);
        auto* nameLabel = new MxMotionUi::CurveRowLabel(caption.compact, row);
        nameLabel->setToolTip(caption.tip);
        const auto* scenario = getScenario();
        if (scenario && scenario->hasResult() && !queryRequest(scenario, req).isValid()) {
            nameLabel->setText(caption.compact + tr("（结果不可用）"));
            nameLabel->setToolTip(caption.tip + tr("\n结果不可用：目标未参与本次求解，或所需通道缺失、采样/单位不匹配。不会以零值代替。"));
            row->setProperty("mxResultAvailable", false);
        } else {
            row->setProperty("mxResultAvailable", true);
        }

        // 可见性
        QCheckBox* visibleChk = new QCheckBox("显示", row);
        visibleChk->setChecked(req.m_visible);
        connect(visibleChk, &QCheckBox::toggled, this, [this, requestId](bool visible) {
            auto* scenario = getScenario();
            const MechMotionData::mMotionCurveRequest* cur = findRequest(scenario, requestId);
            if (!scenario || !cur) return;

            MechMotionData::mMotionCurveRequest updated = *cur;
            updated.m_visible = visible;
            scenario->updateCurveRequest(updated);
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        // 删除
        QPushButton* removeBtn = new QPushButton("删除", row);
        MxMotionExt::styleMotionSecondaryButton(removeBtn);
        removeBtn->setProperty("mxBtnNoTheme", true);
        removeBtn->setStyleSheet(removeBtn->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
        removeBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        removeBtn->setAttribute(Qt::WA_LayoutUsesWidgetRect);
        connect(removeBtn, &QPushButton::clicked, this, [this, requestId]() {
            auto* scenario = getScenario();
            if (!scenario) return;
            scenario->removeCurveRequest(requestId);
            rebuildCurveList();
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        layout->addWidget(colorBtn);
        layout->addWidget(nameLabel, 1);
        layout->addWidget(visibleChk);
        layout->addWidget(removeBtn);
        return row;
    }

    bool mMotionCurvePanel::timeWindow(double& start, double& end, QString* error) const
    {
        if (error) error->clear();
        const auto low = m_editTimeStart->text().trimmed();
        const auto high = m_editTimeEnd->text().trimmed();
        if (low.isEmpty() && high.isEmpty()) return false;
        auto parse = [](const QString& text, double& value) {
            QString why;
            return MotionOcc::parsePhysicalValue(text, "s", value, why) && std::isfinite(value);
        };
        start = -std::numeric_limits<double>::infinity();
        end = std::numeric_limits<double>::infinity();
        if (!low.isEmpty() && !parse(low, start)) {
            if (error) *error = tr("请填写有效的起始时间，如 50 ms。");
            return false;
        }
        if (!high.isEmpty() && !parse(high, end)) {
            if (error) *error = tr("请填写有效的结束时间，如 1.5 s。");
            return false;
        }
        if (start > end) {
            if (error) *error = tr("起始时间不能晚于结束时间。");
            return false;
        }
        // 输入框按有效数字显示。包含舍入到边界上的首末帧，不补点。
        const auto tol = [](double v) { return std::isfinite(v) ? 5.e-12 * std::abs(v) : 0.; };
        start -= tol(start);
        end += tol(end);
        const auto* scenario = getScenario();
        if (scenario && scenario->hasResult()) {
            const auto& frames = scenario->getResult()->m_frames;
            const auto it = std::lower_bound(frames.cbegin(), frames.cend(), start,
                [](const auto& frame, double t) { return frame.m_time < t; });
            if (it == frames.cend() || it->m_time > end) {
                if (error) *error = tr("区间内没有输出帧，请调整起止时间。");
                return false;
            }
        }
        return true;
    }

    mMotionCurvePanel::VisibleSeries mMotionCurvePanel::collectSeries(
        const MechMotionData::mMotionScenario* scenario)
    {
        VisibleSeries out;
        if (!scenario || !scenario->hasResult())
            return out;

        int colorIndex = 0;
        for (const auto& req : scenario->getCurveRequests()) {
            if (!req.m_visible)
                continue;

            const auto series = queryRequest(scenario, req);
            if (!series.isValid())
                continue;

            QVector<double> times, values;
            times.reserve(series.times.size());
            values.reserve(series.values.size());
            for (int i = 0; i < qMin(series.times.size(), series.values.size()); ++i) {
                times.push_back(series.times[i]);
                values.push_back(series.values[i]);
            }
            if (times.isEmpty())
                continue;

            out.xs.push_back(times);
            out.ys.push_back(values);
            out.requestIds.push_back(req.m_requestId);
            out.titles.push_back(requestTitle(req));
            out.colors.push_back(req.m_color.isValid() ? req.m_color : autoColorFor(colorIndex));
            ++colorIndex;
        }
        return out;
    }

    mMotionCurvePanel::VisibleSeries mMotionCurvePanel::collectVisibleSeries(bool useSampleTimes) const
    {
        const auto* scenario = getScenario();
        const int xReqId = xAxisCurveRequestId();
        double start = 0.0, end = 0.0;
        QString rangeIssue;
        const bool hasWin = timeWindow(start, end, &rangeIssue);
        if (!rangeIssue.isEmpty()) return {};
        if (scenario && scenario->hasResult() && xReqId >= 0) {
            if (const auto* xReq = findRequest(scenario, xReqId)) {
                const auto xRaw = queryRequest(scenario, *xReq);
                if (xRaw.isValid()) {
                    QVector<double> xTimes, xValues;
                    const int nX = qMin(xRaw.times.size(), xRaw.values.size());
                    xTimes.reserve(nX);
                    xValues.reserve(nX);
                    for (int i = 0; i < nX; ++i) {
                        xTimes.push_back(xRaw.times[i]);
                        xValues.push_back(xRaw.values[i]);
                    }

                    int otherVisibleCount = 0;
                    for (const auto& req : scenario->getCurveRequests()) {
                        if (req.m_visible && req.m_requestId != xReqId && queryRequest(scenario, req).isValid())
                            ++otherVisibleCount;
                    }

                    VisibleSeries xyOut;
                    if (!useSampleTimes) {
                        xyOut.xAxisTitle = requestTitle(*xReq);
                        xyOut.isXYMode = true;
                    }

                    int colorIndex = 0;
                    for (const auto& req : scenario->getCurveRequests()) {
                        if (!req.m_visible) {
                            continue;
                        }
                        const QColor col = req.m_color.isValid() ? req.m_color : autoColorFor(colorIndex);
                        ++colorIndex;
                        if (otherVisibleCount > 0 && req.m_requestId == xReqId)
                            continue;

                        const auto yRaw = queryRequest(scenario, req);
                        if (!yRaw.isValid())
                            continue;

                        const int nY = qMin(yRaw.times.size(), yRaw.values.size());
                        QVector<double> xs, ys;
                        xs.reserve(nY);
                        ys.reserve(nY);
                        for (int i = 0; i < nY; ++i) {
                            const double t = yRaw.times[i];
                            if (hasWin && (t < start || t > end))
                                continue;
                            // X-Y 图可以非单调，统计、频谱和试验对比仍按原采样时间计算。
                            xs.push_back(useSampleTimes ? t : valueAtTime(xTimes, xValues, t));
                            ys.push_back(yRaw.values[i]);
                        }
                        if (xs.isEmpty())
                            continue;

                        xyOut.xs.push_back(xs);
                        xyOut.ys.push_back(ys);
                        xyOut.requestIds.push_back(req.m_requestId);
                        xyOut.titles.push_back(requestTitle(req));
                        xyOut.colors.push_back(col);
                    }
                    return xyOut;
                }
            }
        }

        VisibleSeries out = collectSeries(scenario);
        if (!out.isValid())
            return out;

        if (!hasWin)
            return out;

        // 时间范围过滤
        VisibleSeries filtered;
        filtered.xAxisTitle = out.xAxisTitle;
        filtered.isXYMode = false;
        for (int c = 0; c < out.xs.size(); ++c) {
            QVector<double> times, values;
            for (int i = 0; i < out.xs[c].size(); ++i) {
                if (out.xs[c][i] < start || out.xs[c][i] > end)
                    continue;
                times.push_back(out.xs[c][i]);
                values.push_back(out.ys[c][i]);
            }
            if (times.isEmpty())
                continue;

            filtered.xs.push_back(times);
            filtered.ys.push_back(values);
            filtered.requestIds.push_back(out.requestIds[c]);
            filtered.titles.push_back(out.titles[c]);
            filtered.colors.push_back(out.colors[c]);
        }
        return filtered;
    }

    // 轴标题的可用长度由图框高度决定。监测表、曲线和三维视口同屏时，
    // 优先保留单位，完整物理量仍可从图例和轴标题提示读取。
    class CurveAxisCaption final : public QObject
    {
    public:
        explicit CurveAxisCaption(QwtScaleWidget* widget) : QObject(widget), m_axis(widget)
        {
            setObjectName("mxMotionOrdinate");
            m_axis->installEventFilter(this);
        }
        void releaseHistory() {
            if (!m_inspection || !m_view) return;
            m_inspection=false;
            if (auto* legend=m_view->getPlotLegendItem()) {
                if (m_hidden) {legend->setVisible(true);m_hidden=false;}
                if (legend->position()==m_autoPosition && m_autoPosition!=PlotView::LegendPosition::TopRight)
                    legend->setPosition(PlotView::LegendPosition::TopRight);
            }
            m_autoPosition=PlotView::LegendPosition::TopRight;
            if (auto* plot=m_view->getQwtPlot()) {
                if (auto* axis=plot->axisWidget(QwtPlot::xBottom)) {
                    auto title=axis->title();
                    if (!m_linkTitle.isEmpty() && title.text()==m_linkTitle) {
                        title.setText(m_timeTitle);axis->setTitle(title);
                    }
                    if (!m_linkTitle.isEmpty()) axis->setToolTip({});
                }
            }
            m_linkTitle.clear();
        }

        void reset(PlotView::mPlotView* view, const QString& title, const QString& unit,bool inspection)
        {
            m_view = view;
            if (m_inspection && !inspection) releaseHistory();
            m_inspection=inspection;
            if (m_inspection && view->getQwtPlot()) {
                auto* bottom=view->getQwtPlot()->axisWidget(QwtPlot::xBottom);
                if (bottom && bottom->title().text()!=m_linkTitle) m_timeTitle=bottom->title().text();
            }
            m_full = title;
            m_short = unit.isEmpty() ? QStringLiteral("数值") : unit;
            m_axis->setToolTip(title);
            fit();
            QTimer::singleShot(0, this, [this] { fit(); });
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
                event->type() == QEvent::FontChange)
                QTimer::singleShot(0, this, [this] { fit(); });
            return QObject::eventFilter(watched, event);
        }

    private:
        void fit()
        {
            auto title = m_axis->title();
            // 窗口可切换到其他图，保留用户在轴属性中另外指定的文字。
            if (m_full.isEmpty() || (title.text() != m_full && title.text() != m_short)) return;
            const QFontMetrics fm(title.font());
            const int available = qMax(0, m_axis->height() - 12);
            const auto text = fm.horizontalAdvance(m_full) > available ? m_short : m_full;
            if (text != title.text()) {
                title.setText(text);
                m_axis->setTitle(title);
                m_axis->update();
            }

            // 高度不足时只移动默认的右上角图例，保留用户指定的其他位置。
            if (!m_view || !m_view->getQwtPlot()) return;
            auto* legend = m_view->getPlotLegendItem();
            const auto* chart = m_view->getQwtPlot()->canvas();
            if (!legend || !chart || !legend->hasLegendContent()) return;
            using Position = PlotView::LegendPosition;
            if (legend->position()!=m_autoPosition) m_autoPosition=Position::TopRight;
            if (legend->position()!=Position::TopRight && legend->position()!=m_autoPosition) return;
            const auto needed=legend->externalSizeHint();
            auto to=Position::TopRight;
            if (m_inspection) {
                const auto labels=m_view->getCurveNames();
                const bool shortRow=labels.size()==1 && m_view->width()<=650;
                if (auto* axis=m_view->getQwtPlot()->axisWidget(QwtPlot::xBottom)) {
                    auto title=axis->title();
                    if (shortRow) {
                        const auto hint=m_timeTitle+"    "+labels.front();
                        const QFontMetrics font(title.font());
                        m_linkTitle=font.elidedText(hint,Qt::ElideMiddle,std::max(96,m_view->width()-105));
                        if (title.text()!=m_linkTitle) {title.setText(m_linkTitle);axis->setTitle(title);}
                        axis->setToolTip(hint);
                    } else if (!m_linkTitle.isEmpty() && title.text()==m_linkTitle) {
                        title.setText(m_timeTitle);axis->setTitle(title);
                        m_linkTitle.clear();axis->setToolTip({});
                    }
                }
                to=shortRow?Position::TopRight:Position::OutsideRight;
                if (shortRow && legend->isVisible()) {m_hidden=true;legend->setVisible(false);}
                if (!shortRow && m_hidden) {m_hidden=false;legend->setVisible(true);}
            } else if (chart->height()<needed.height()+fm.height()+10 && m_view->width()>needed.width()+280)
                to=Position::OutsideRight;
            if (to!=legend->position()) {
                m_autoPosition=to;
                legend->setPosition(to);
            }
            if (auto* plot=m_view->getQwtPlot()) {
                const int width=std::max(1,chart->width());
                const int label=std::max(44,fm.horizontalAdvance("0.00000")+8);
                const int count=std::clamp(width/label,3,8);
                if (plot->axisMaxMajor(QwtPlot::xBottom)!=count) {
                    plot->setAxisMaxMajor(QwtPlot::xBottom,count);
                    plot->replot();
                }
            }
        }

        QPointer<PlotView::mPlotView> m_view;
        PlotView::LegendPosition m_autoPosition=PlotView::LegendPosition::TopRight;
        bool m_inspection=false,m_hidden=false;
        QString m_linkTitle,m_timeTitle;
        QwtScaleWidget* m_axis;
        QString m_full, m_short;
    };

    static bool isActionState(const mMotionCurveRequest* req)
    {
        return req && req->m_nativeSource == "actions" && req->m_nativeVariable == "ActionState";
    }

    class ActionStateScale final : public QwtScaleDraw
    {
    public:
        QwtText label(double value) const override
        {
            if(value < 0. || value > 4. || std::abs(value-std::round(value))>1.e-8) return QwtText();
            return QwtText(MotionCurveTicks::stateLabel(std::round(value)));
        }
    };

    template<class Series>
    static void applyActionStyle(QwtPlot* plot, const Series& series, const mMotionScenario* scenario,
                                 const QStringList& legends)
    {
        if (!plot) return;
        const auto lines=plot->itemList(QwtPlotItem::Rtti_PlotCurve);
        bool onlyActions=!legends.isEmpty() && !series.isXYMode;
        double lo=4.,hi=0.;
        for(int i=0;i<legends.size();++i) {
            const auto* req=findRequest(scenario,series.requestIds.value(i,-1));
            const bool discrete=!series.isXYMode && isActionState(req);
            onlyActions=onlyActions && discrete;
            if(!discrete)continue;
            for(double y : series.ys.at(i)) if(std::isfinite(y)) {
                lo=std::min(lo,y);hi=std::max(hi,y);
            }
            for(auto* item:lines) {
                if (item->title().text()!=legends.at(i))continue;
                auto* curve=static_cast<QwtPlotCurve*>(item);
                curve->setStyle(QwtPlotCurve::Steps);
                // 沿用前一帧至本次事件的实际时刻，纵向曲线须反转默认阶梯方向。
                curve->setCurveAttribute(QwtPlotCurve::Inverted,curve->orientation()==Qt::Vertical);
            }
        }
        const int axis=QwtPlot::yLeft;
        const bool stateAxis=onlyActions && lo<=hi;
        if (stateAxis) {
            if (!plot->property("mxActionOrdinate").toBool()) {
                plot->setAxisScaleDraw(axis,new ActionStateScale);
                plot->setProperty("mxActionOrdinate",true);
            }
            MotionCurveTicks::stateBounds(lo,hi);
            plot->setAxisMaxMinor(axis,0);
            plot->setAxisScale(axis,lo,hi,1.);
        } else if (plot->property("mxActionOrdinate").toBool()) {
            plot->setProperty("mxActionOrdinate",false);
            plot->setAxisScaleDraw(axis,new QwtScaleDraw);
            plot->setAxisAutoScale(axis,true);
        } else if (lo>hi) return;
        plot->replot();
    }

    template<class Series>
    static bool drawMotionSeries(const Series& series, const mMotionScenario* scenario, int xRequestId = -1,
                                 const QString& spectrumUnit = {}, bool testSamplesOnly = false,
                                 const QString& historyUnit = {}, bool showDock = true)
    {
        if (!series.isValid())
            return false;

        QStringList legends;
        QSet<QString> units, quantities;
        QString xTitle = series.xAxisTitle;
        if (const auto* x = findRequest(scenario, xRequestId))
            xTitle = curveCaption(*x, scenario->getId()).legend;
        for (int i = 0; i < series.titles.size(); ++i) {
            const auto* req = findRequest(scenario, series.requestIds.value(i, -1));
            QString title = series.titles[i];
            if (req) {
                const auto caption = curveCaption(*req, scenario->getId());
                title = caption.legend;
                units.insert(caption.unit);
                quantities.insert(caption.quantity);
            }
            // 绘图控件按图例恢复样式。用不同名称，避免缺测点样式沿用到下次完整试验。
            if (testSamplesOnly && i == series.titles.size()-1)
                title += QStringLiteral("（缺测，仅显示实测点）");
            // 绘图控件用图例文字索引样式。同名对象也必须各自保留颜色和曲线。
            const auto base = title;
            for (int n = 2; legends.contains(title); ++n) title = QString("%1 (%2)").arg(base).arg(n);
            legends << title;
        }
        QString yTitle = QStringLiteral("数值");
        if (quantities.size() == 1) yTitle = *quantities.cbegin();
        else if (units.size() > 1) yTitle = QStringLiteral("数值（单位见图例）");
        else if (units.size() == 1 && !units.contains(QString())) yTitle += " (" + *units.cbegin() + ")";
        else if (legends.size() == 1) yTitle = legends.first();
        if (series.requestIds.isEmpty() && series.isXYMode) {
            yTitle = spectrumUnit.isEmpty() ? QStringLiteral("幅值") : QStringLiteral("幅值 (%1)").arg(spectrumUnit);
            units.insert(spectrumUnit);
        }

        if (!historyUnit.isEmpty()) {
            yTitle=historyUnit;
            units.insert(historyUnit);
        }
        auto* curveWin = mCurveWindow::getInstance();
        curveWin->updateMultiCurves(series.xs, series.ys, PlotView::LineChart, legends, true, true);

        auto* plotView = curveWin->getPlotView();
        if (plotView) {
            // 应用每条曲线的存储颜色
            for (int i = 0; i < legends.size(); ++i) {
                PlotView::CurveSettings settings = plotView->getCurveSettings(legends[i]);
                settings.lineColor = series.colors[i];
                settings.symbolColor = series.colors[i];
                if (testSamplesOnly && i == legends.size()-1) {
                    // 主图只接受有限坐标。保留单条可拾取的试验序列，不跨越缺口连线。
                    settings.showLine = settings.showFill = settings.showBars = false;
                    settings.showSymbol = true;
                    settings.symbolStyle = QwtSymbol::Ellipse;
                    settings.symbolSkip = 0;
                }
                plotView->setCurveStyle(legends[i], settings);
            }

            PlotView::AxisSettings xAxis = plotView->getAxisSettings(PlotView::X_Bottom);
            xAxis.title = xTitle.isEmpty() || xTitle == "时间(s)" ? QStringLiteral("时间 (s)") : xTitle;
            plotView->setAxisSettings(PlotView::X_Bottom, xAxis);

            PlotView::AxisSettings yAxis = plotView->getAxisSettings(PlotView::Y_Left);
            yAxis.title = yTitle;
            plotView->setAxisSettings(PlotView::Y_Left, yAxis);

            if (QwtPlot* qwt = plotView->getQwtPlot()) {
                if (auto* axis = qwt->axisWidget(QwtPlot::yLeft)) {
                    auto* old = axis->findChild<QObject*>("mxMotionOrdinate", Qt::FindDirectChildrenOnly);
                    auto* caption = old ? static_cast<CurveAxisCaption*>(old) : new CurveAxisCaption(axis);
                    caption->reset(plotView, yTitle, units.size() == 1 ? *units.cbegin() : QString(),!historyUnit.isEmpty());
                }
                const int plotH = std::max(80, plotView->height());
                const int maxMajorY = std::clamp(plotH / 38, 3, 8);
                qwt->setAxisMaxMajor(QwtPlot::yLeft, maxMajorY);
                qwt->setAxisMaxMinor(QwtPlot::yLeft, maxMajorY <= 4 ? 2 : 4);
            }

            plotView->rescaleAxes();
            applyActionStyle(plotView->getQwtPlot(),series,scenario,legends);
        }

        if (showDock) {
            mDockLayoutManager::getInstance()->activateDock("Curve");
            sizeMotionPlotOnce(curveWin);
        }
        return true;
    }

    void mMotionCurvePanel::refreshPlotCurves()
    {
        refreshSignalAnalysisTable();
        restoreCurvePlot();
    }

    // 切换目标时只恢复图形，避免在下拉框的变更回调内重建下拉框。
    void mMotionCurvePanel::restoreCurvePlot()
    {
        auto* scenario = getScenario();
        const auto visible = collectVisibleSeries();
        clearSignalDiagnostics();
        m_btnRestoreTimePlot->setText(visible.isXYMode ? tr("返回原图") : tr("返回时域"));
        m_btnRestoreTimePlot->setToolTip(visible.isXYMode
            ? tr("退出频谱或试验对比，恢复 X-Y 曲线")
            : tr("退出频谱或试验对比，恢复时间曲线"));
        if (!scenario || !scenario->hasResult() || !visible.isValid()) {
            mCurveWindow::getInstance()->clearAllPlot();
            return;
        }

        drawMotionSeries(visible, scenario, visible.isXYMode ? xAxisCurveRequestId() : -1);
    }

    bool mMotionCurvePanel::displayCableHistory(const MxMotionExt::CableHistory& lines)
    {
        if (!lines.valid()) return false;
        VisibleSeries series;
        series.xs=lines.times;series.ys=lines.values;
        series.titles=lines.titles;series.colors=lines.colors;
        return drawMotionSeries(series,nullptr,-1,{},false,lines.unit);
    }

    bool mMotionCurvePanel::displayScenarioCurves(int scenarioId)
    {
        if (auto* view=mCurveWindow::getInstance()->getPlotView()) {
            if (auto* qwt=view->getQwtPlot()) if (auto* axis=qwt->axisWidget(QwtPlot::yLeft))
                if (auto* label=axis->findChild<QObject*>("mxMotionOrdinate",Qt::FindDirectChildrenOnly))
                    static_cast<CurveAxisCaption*>(label)->releaseHistory();
        }
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return false;

        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(scenarioId);

        const auto series = collectSeries(scenario);
        if (!scenario || !scenario->hasResult() || !series.isValid()) {
            // 该方案没有可显示的曲线配置，清掉曲线窗避免残留其他方案的数据
            mCurveWindow::getInstance()->clearAllPlot();
            return false;
        }

        // 定位回放帧会自动加载方案曲线。小窗口已开数值监测时只更新曲线内容，
        // 不再展开第二组停靠窗。手动打开曲线和已有的浮动窗不受影响。
        bool showDock = true;
        if (auto* view = getCVM->getPreRenderWidget()) {
            auto* monitor = view->window()->findChild<QDockWidget*>("mxMeasurementDock");
            if (monitor && monitor->isVisible() && !monitor->isFloating() &&
                view->height() < 13 * MxFunctions::UiMetrics::controlHeight()) {
                auto* plot = mDockLayoutManager::getInstance()->GetDock("Curve");
                showDock = !plot || !plot->isClosed() || plot->isFloating();
            }
        }
        return drawMotionSeries(series, scenario, -1, {}, false, {}, showDock);
    }

    void mMotionCurvePanel::onAddCurve()
    {
        if (!m_btnAddCurve->isEnabled() || m_selector->channel() < 0) return;

        auto* scenario = getScenario();
        if (!scenario) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("未找到当前求解方案，无法添加曲线。"));
            return;
        }

        if (!scenario->hasResult()) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("当前方案没有求解结果，无法添加曲线。"));
            return;
        }

        MechMotionData::mMotionCurveRequest req = collectRequestFromUI();
        if (req.m_sourceId < 0) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的曲线来源对象。"));
            return;
        }

        // 表达式、元件输出等测量由求解结果提供，旧模型还可使用已启用的定义。
        if (req.m_sourceType == MechMotionData::CurveSourceType::Sensor) {
            const MechMotionData::mMotionSensorBase* sensor = findSensor(req.m_sourceId);
            bool hasRecord=false;
            for (const auto& row:nativeChannels(m_scenarioId)) {
                const auto ch=row.toObject();
                if (ch["sourceType"]=="sensors" && ch["sourceId"].toInt(-1)==req.m_sourceId &&
                    ch["variable"]=="SensorValue") {hasRecord=true;break;}
            }
            if (!hasRecord && (!sensor || !sensor->isEnabled())) {
                MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的传感器。"));
                return;
            }
        }

        if (req.m_sourceType == MechMotionData::CurveSourceType::Controller) {
            const MechMotionData::mMotionControllerBase* controller = findController(req.m_sourceId);
            if (!controller || !controller->isEnabled()) {
                MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的控制器。"));
                return;
            }
        }

        // 同源同变量同分量去重
        for (const auto& item : scenario->getCurveRequests()) {
            if (curveIdentity(item,m_scenarioId) == curveIdentity(req,m_scenarioId)) {
                MechMainWindow::mFramelessMessageBox::information(MxMotionExt::motionDialogParent(this), tr("提示"), tr("该曲线已在列表中。"));
                return;
            }
        }

        const QString base = req.m_requestName.isEmpty() ? req.getFullLabel() : req.m_requestName;
        req.m_requestName = uniqueCurveTitle(base);
        req.m_visible = true;
        req.m_color = autoColorFor(static_cast<int>(scenario->getCurveRequests().size()));

        scenario->addCurveRequest(req);
        m_restoredCurveTitle.clear();
        rebuildCurveList();
        refreshPlotCurves();
        notifyCurveRequestChanged(m_scenarioId);
    }

    void mMotionCurvePanel::onClearCurves()
    {
        auto* scenario = getScenario();
        if (!scenario) return;

        scenario->clearCurveRequests();
        rebuildCurveList();
        refreshPlotCurves();
        notifyCurveRequestChanged(m_scenarioId);
    }

    mMotionCurvePanel::VisibleSeries mMotionCurvePanel::seriesForExport() const
    {
        auto visible = collectVisibleSeries(m_analysisPlot.isValid());
        if (m_analysisPlot.isValid()) {
            // 频谱和试验叠图以时程为输入。结果替换后禁止沿用旧图的数据。
            if (visible.requestIds != m_analysisSource.requestIds || visible.titles != m_analysisSource.titles
                || visible.xs != m_analysisSource.xs || visible.ys != m_analysisSource.ys)
                return {};
            visible = m_analysisPlot;
            // 数据表、出版图与报告沿用试验原始行。图像按非有限值断段，CSV 单独写空格位。
            const auto& cmp = m_lastTestCompare.result;
            if (!visible.isXYMode && cmp.valid && !cmp.rawT.isEmpty() && cmp.rawT.size() == cmp.rawY.size()) {
                visible.xs.last() = cmp.rawT;
                visible.ys.last() = cmp.rawY;
            }
        }
        labelSeries(visible);
        return visible;
    }

    void mMotionCurvePanel::labelSeries(VisibleSeries& visible) const
    {
        // 导出时使用和图例相同的对象、分量和单位，试验列与频谱列保留各自标题。
        if (const auto* scenario = getScenario()) {
            if (visible.isXYMode && !visible.requestIds.isEmpty()) {
                if (const auto* x = findRequest(scenario, xAxisCurveRequestId()))
                    visible.xAxisTitle = curveCaption(*x, scenario->getId()).legend;
            }
            for (int i = 0; i < visible.requestIds.size() && i < visible.titles.size(); ++i) {
                if (const auto* req = findRequest(scenario, visible.requestIds[i]))
                    visible.titles[i] = curveCaption(*req, scenario->getId()).legend;
            }
        }
    }

    bool mMotionCurvePanel::exportVisibleSeriesToCsv(const QString& fileName) const
    {
        if (fileName.isEmpty())
            return false;
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult())
            return false;

        const auto visible = seriesForExport();
        if (!visible.isValid())
            return false;

        QSaveFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return false;

        QTextStream out(&file);
        out.setCodec("UTF-8");

        // 表头：当前横轴变量（时间或选定结果通道）+ 每条可见曲线一列
        const QString xHeader = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间(s)") : visible.xAxisTitle;
        const QChar sep = fileName.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive) ? QLatin1Char('\t') : QLatin1Char(',');
        auto quoted = [sep](QString text) {
            if (!text.contains(sep) && !text.contains('"') && !text.contains('\n') && !text.contains('\r'))
                return text;
            text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QLatin1Char('"') + text + QLatin1Char('"');
        };
        const bool overlay = m_analysisPlot.isValid() && !visible.isXYMode;
        out << quoted(xHeader);
        for (int c = 0; c < visible.titles.size(); ++c) {
            if (overlay && c == visible.titles.size() - 1)
                out << sep << QStringLiteral("试验时间(s)");
            const auto& name = overlay && c == visible.titles.size() - 1 && !m_lastTestCompare.result.exportName.isEmpty()
                ? m_lastTestCompare.result.exportName : visible.titles[c];
            out << sep << quoted(name);
        }
        out << "\n";

        const QVector<double>& master = visible.xs.first();
        const int curveCount = visible.xs.size();
        const int count = master.size();
        if (overlay) {
            // 试验和仿真各用自己的时间列，保留原始采样点及各自末点，不外推或补零。
            const int step = 1 + (m_spinExportInterval ? m_spinExportInterval->value() : 0);
            const auto sampleIndex = [step](int n, int row) {
                const qint64 i = qint64(row) * step;
                if (i < n) return int(i);
                return i - step < n - 1 ? n - 1 : -1;
            };
            const auto& trialTime = visible.xs.last();
            const auto& trialValue = visible.ys.last();
            if (trialTime.size() != trialValue.size()) return false;
            QVector<int> sampledRows;
            if (step > 1) {
                const auto missing = [&](int k) {
                    return !std::isfinite(trialTime[k]) || !std::isfinite(trialValue[k]);
                };
                // 除常规抽样和末点外，保留缺测记录和各段边界，防止回读时误连。
                for (int k=0; k<trialTime.size(); ++k)
                    if (k%step == 0 || k == trialTime.size()-1 || missing(k) || missing(k-1) || missing(k+1))
                        sampledRows.append(k);
            }
            for (int row = 0; ; ++row) {
                const int i = sampleIndex(count, row);
                const int j = step > 1 ? sampledRows.value(row,-1) : sampleIndex(trialTime.size(),row);
                if (i < 0 && j < 0) break;
                if (i >= 0) out << QString::number(master[i], 'g', 17);
                for (int c = 0; c < curveCount - 1; ++c) {
                    out << sep;
                    if (i >= 0 && i < visible.ys[c].size())
                        out << QString::number(visible.ys[c][i], 'g', 17);
                }
                out << sep;
                if (j >= 0 && std::isfinite(trialTime[j])) out << QString::number(trialTime[j], 'g', 17);
                out << sep;
                if (j >= 0) {
                    // 时间也缺失时用显式 NaN 区分断点与两列均空的补齐行。
                    if (!std::isfinite(trialTime[j])) out << QStringLiteral("NaN");
                    else if (std::isfinite(trialValue[j])) out << QString::number(trialValue[j], 'g', 17);
                }
                out << "\n";
            }
        } else if (count > 0) {
            const int interval = m_spinExportInterval ? m_spinExportInterval->value() : 0;
            auto writeRow = [&](int i) {
                out << QString::number(master[i], 'g', 17);
                for (int c = 0; c < curveCount; ++c) {
                    double value = 0.0;
                    if (visible.isXYMode || (visible.xs[c].size() == count && i < visible.ys[c].size()
                        && std::abs(visible.xs[c][i] - master[i]) <= 1e-12)) {
                        value = (i < visible.ys[c].size()) ? visible.ys[c][i] : 0.0;
                    } else {
                        value = valueAtTime(visible.xs[c], visible.ys[c], master[i]);
                    }
                    out << sep << QString::number(value, 'g', 17);
                }
                out << "\n";
            };

            if (interval <= 0) {
                for (int i = 0; i < count; ++i)
                    writeRow(i);
            }
            else {
                for (int i = 0; i < count; i += (interval + 1))
                    writeRow(i);
                const int lastIdx = count - 1;
                if ((lastIdx % (interval + 1)) != 0)
                    writeRow(lastIdx);
            }
        }

        out.flush();
        return out.status() == QTextStream::Ok && file.commit();
    }

    void mMotionCurvePanel::onExportCurve()
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult()) {
            return;
        }

        const auto visible = seriesForExport();
        if (!visible.isValid()) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("曲线列表为空或没有可见曲线，无法导出。"));
            return;
        }

        // 默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString filesuffix = tr("CSV(*.csv);;TXT(*.txt)");
        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出曲线数据"),
            defaultDir,
            filesuffix
        );

        if (fileName.isEmpty()) return;
        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
        if (!exportVisibleSeriesToCsv(fileName))
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this), tr("曲线导出失败"), tr("无法写入文件 %1").arg(fileName));
    }

    bool mMotionCurvePanel::exportVisibleSeriesToImage(
        const QString& fileName,
        QSize pixelSize,
        QString* outError) const
    {
        const auto visible = seriesForExport();
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("曲线列表为空或没有可见曲线，无法导出曲线图片。");
            return false;
        }

        MxMotionExt::PublicationCurveSeries pub;
        if (auto* sc = getScenario())
            pub.chartTitle = sc->getName().trimmed();
        pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
        pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
        pub.xs = visible.xs;
        pub.ys = visible.ys;
        pub.titles = visible.titles;
        pub.colors = visible.colors;
        pub.showPeakAnnotations = !visible.isXYMode;
        for (int i=0;i<visible.ys.size();++i)
            pub.actionStates.push_back(!visible.isXYMode && isActionState(findRequest(getScenario(),visible.requestIds.value(i,-1))));
        return MxMotionExt::MotionMediaExporter::exportPublicationSeriesToFile(fileName, pub, pixelSize, outError);
    }

    void mMotionCurvePanel::onExportCurveImage()
    {
        const auto visible = seriesForExport();
        if (!visible.isValid()) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                tr("提示"), tr("当前图形没有有效数据，请刷新曲线后再导出。"));
            return;
        }
        MxMotionExt::PublicationCurveSeries pub;
        QString baseName = QStringLiteral("motion_curve");
        if (auto* sc = getScenario())
        {
            pub.chartTitle = sc->getName().trimmed();
            if (!pub.chartTitle.isEmpty())
                baseName = pub.chartTitle;
        }
        pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
        pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
        pub.xs = visible.xs;
        pub.ys = visible.ys;
        pub.titles = visible.titles;
        pub.colors = visible.colors;
        pub.showPeakAnnotations = !visible.isXYMode;
        for (int i=0;i<visible.ys.size();++i)
            pub.actionStates.push_back(!visible.isXYMode && isActionState(findRequest(getScenario(),visible.requestIds.value(i,-1))));
        MxMotionExt::MotionMediaExporter::exportPublicationSeriesInteractive(this, pub, baseName);
    }

    void mMotionCurvePanel::onTimeRangeChanged()
    {
        if (m_scenarioId < 0) return;
        refreshPlotCurves();
    }

    void mMotionCurvePanel::onUIChanged()
    {
        if (m_restoringRequest || !m_btnAddCurve->isEnabled() || m_selector->channel() < 0) return;
        auto* scenario = getScenario();
        if (!scenario) return;

        scenario->setCurrentCurveRequest(collectRequestFromUI());
        notifyCurveRequestChanged(m_scenarioId);
    }

    void mMotionCurvePanel::applyRequestToUI(const MechMotionData::mMotionCurveRequest& req)
    {
        const QScopedValueRollback<bool> restoring(m_restoringRequest,true);
        const QSignalBlocker blockerSrc(m_comboSourceType);
        const QSignalBlocker blockerObj(m_comboObject);

        // 恢复源类型（将底层 CurveSourceType 映射回对应的商软大类）
        const bool isGaugeReq = mMotionResultQueryService::isVirtualStrainGaugeRequest(req);
        CurveSourceType resolvedType = req.m_sourceType;
        if (!isGaugeReq && resolvedType == CurveSourceType::NativeChannel && !req.m_nativeSource.isEmpty()) {
            const CurveSourceType inferred = mMotionCurveRequest::sourceTypeFromName(req.m_nativeSource);
            if (inferred != CurveSourceType::NativeChannel)
                resolvedType = inferred;
        }
        const int targetSourceCode = isGaugeReq ? kVirtualGaugeSourceUiCode : static_cast<int>(resolvedType);
        const int targetGroupCode = groupCodeForSourceType(targetSourceCode);

        int typeIdx = m_comboSourceType->findData(targetGroupCode);
        if (typeIdx < 0) {
            const QString groupText = (targetGroupCode == kCustomChannelGroupCode)
                ? tr("其他结果通道")
                : sourceGroupLabel(static_cast<CurveSourceGroup>(targetGroupCode));
            m_comboSourceType->addItem(groupText, targetGroupCode);
            typeIdx = m_comboSourceType->count() - 1;
        }
        if (typeIdx >= 0) {
            m_comboSourceType->setCurrentIndex(typeIdx);
            if (targetGroupCode != kCustomChannelGroupCode)
                populateObjectCombo(static_cast<CurveSourceGroup>(targetGroupCode));
            else
                m_comboObject->clear();
        }

        if (isGaugeReq && m_comboGaugeMode && m_spinGaugeNode) {
            const QSignalBlocker blkMode(m_comboGaugeMode);
            const QSignalBlocker blkSpin(m_spinGaugeNode);
            if (req.m_nativeComponent < 0) {
                m_comboGaugeMode->setCurrentIndex(0);
                m_spinGaugeNode->setEnabled(false);
            } else {
                m_comboGaugeMode->setCurrentIndex(1);
                m_spinGaugeNode->setEnabled(true);
                m_spinGaugeNode->setValue(req.m_nativeComponent);
            }
        }

        // 恢复对象（同时按精确子类型 + ID 匹配，防止聚合大类下不同子类型 ID 冲突）
        if (req.m_sourceId >= 0) {
            int objIdx = findObjectIndex(targetSourceCode, req.m_sourceId);
            if (objIdx < 0) {
                const QString rawName = req.m_sourceName.isEmpty() ? QString::number(req.m_sourceId) : req.m_sourceName;
                m_comboObject->addItem(rawName + tr("（结果不可用）"), req.m_sourceId);
                objIdx = m_comboObject->count() - 1;
                m_comboObject->setItemData(objIdx, targetSourceCode, objectSourceTypeRole);
                m_comboObject->setItemData(objIdx, rawName, objectRawNameRole);
                m_comboObject->setItemData(objIdx, true, unavailableObjectRole);
            }
            if (objIdx >= 0)
                m_comboObject->setCurrentIndex(objIdx);
        }

        populateVarCompCombo(targetSourceCode, &req);

        // 恢复曲线名称
        m_restoredCurveTitle = req.m_requestName;
        refreshVirtualGaugeSection();
    }

    MechMotionData::mMotionCurveRequest mMotionCurvePanel::collectRequestFromUI() const
    {
        MechMotionData::mMotionCurveRequest req;
        if (isVirtualGaugeUiSelected()) {
            req.m_sourceType = MechMotionData::CurveSourceType::NativeChannel;
            req.m_sourceId = getSelectedObjectId();
            req.m_sourceName = getSelectedObjectName();
            req.m_variable = MechMotionData::CurveVariable::NativeChannel;
            req.m_component = MechMotionData::CurveComponent::Magnitude;
            const auto vc = getSelectedVarComp();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            req.m_nativeSource = QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource);
            req.m_nativeVariable = vc.nativeChannel.value("variable").toString(QStringLiteral("VonMisesStress"));
            req.m_nativeComponent = nodeParam;
            const QString nodeTag = (nodeParam < 0)
                ? QStringLiteral("热点")
                : QStringLiteral("节点#%1").arg(nodeParam + 1);
            req.m_nativeVariableLabel = QStringLiteral("%1 · %2").arg(nodeTag, vc.label);
            req.m_requestName = m_restoredCurveTitle;
            return req;
        }
        req.m_sourceType = static_cast<MechMotionData::CurveSourceType>(getSelectedSourceTypeCode());
        req.m_sourceId = getSelectedObjectId();
        req.m_sourceName = getSelectedObjectName();
        auto vc = getSelectedVarComp();
        req.m_variable = vc.variable;
        req.m_component = vc.component;
        req.m_requestName = m_restoredCurveTitle;
        const auto* scenario=getScenario();
        bool restoreNativeRequest=false;
        if(scenario && scenario->hasCurrentCurveRequest()) {
            const auto& current=scenario->getCurrentCurveRequest();
            restoreNativeRequest=current.isNativeChannel() && current.m_sourceType==req.m_sourceType
                && current.m_sourceId==req.m_sourceId
                && current.m_nativeSource==vc.nativeChannel.value("sourceType").toString()
                && current.m_nativeVariable==vc.nativeChannel.value("variable").toString()
                && current.m_nativeComponent==vc.nativeChannel.value("component").toInt(-2);
        }
        // Existing items keep the original typed queries (including continuous sensor
        // angles). Metadata also restores imported native requests without adding a
        // second, visually identical choice to the original variable combo.
        if(!vc.nativeChannel.isEmpty()
            && (!vc.nativeChannel.value("legacyItem").toBool() || restoreNativeRequest)) {
            req.m_nativeSource=vc.nativeChannel.value("sourceType").toString();
            req.m_nativeVariable=vc.nativeChannel.value("variable").toString();
            req.m_nativeComponent=vc.nativeChannel.value("component").toInt();
            req.m_nativeVariableLabel=vc.nativeChannel.value("displayLabel").toString(vc.label);
        }
        if(scenario && scenario->hasCurrentCurveRequest()
            && curveIdentity(scenario->getCurrentCurveRequest(),m_scenarioId)==curveIdentity(req,m_scenarioId))
            req.m_originalJson=scenario->getCurrentCurveRequest().m_originalJson;
        return req;
    }

    bool mMotionCurvePanel::isVirtualGaugeUiSelected() const
    {
        return m_comboObject && m_comboObject->currentIndex() >= 0
            && m_comboObject->currentData(objectSourceTypeRole).toInt() == kVirtualGaugeSourceUiCode;
    }

    int mMotionCurvePanel::selectedVirtualGaugeNodeParam() const
    {
        if (!m_comboGaugeMode || m_comboGaugeMode->currentData().toInt() < 0)
            return mMotionResultQueryService::kAutoPeakHotspotNode;
        return m_spinGaugeNode ? m_spinGaugeNode->value() : 0;
    }

    MxMotionExt::FlexDynamicQuantity mMotionCurvePanel::selectedVirtualGaugeQuantity() const
    {
        if (m_comboGaugeQty && m_comboGaugeQty->currentData().isValid())
            return static_cast<MxMotionExt::FlexDynamicQuantity>(m_comboGaugeQty->currentData().toInt());
        return MxMotionExt::FlexDynamicQuantity::VonMisesStress;
    }

    void mMotionCurvePanel::refreshVirtualGaugeSection()
    {
        if (!m_foldVirtualGauge)
            return;

        auto* scenario = getScenario();
        const auto* result = (scenario && scenario->hasResult()) ? scenario->getResult() : nullptr;
        const bool hasSolvedFlex = (result && !result->m_flexBodies.isEmpty());
        const bool showSection = hasSolvedFlex || isVirtualGaugeUiSelected();
        m_foldVirtualGauge->setVisible(showSection);
        if (!showSection)
        {
            clearVirtualGauge3dProbe();
            return;
        }

        // 同步虚拟应变片柔性体下拉列表
        const int prevBody = m_comboGaugeBody->currentData().isValid() ? m_comboGaugeBody->currentData().toInt() : -1;
        {
            const QSignalBlocker blk(m_comboGaugeBody);
            m_comboGaugeBody->clear();
            if (result)
            {
                for (const auto& fb : result->m_flexBodies)
                {
                    QString label = fb.m_name.trimmed();
                    if (label.isEmpty())
                        label = QStringLiteral("柔性体_%1").arg(fb.m_bodyId);
                    m_comboGaugeBody->addItem(label, fb.m_bodyId);
                }
            }
            const int targetBody = isVirtualGaugeUiSelected() ? getSelectedObjectId() : prevBody;
            const int foundIdx = m_comboGaugeBody->findData(targetBody);
            if (foundIdx >= 0)
                m_comboGaugeBody->setCurrentIndex(foundIdx);
        }

        if (isVirtualGaugeUiSelected() && m_selector->channel() >= 0
            && m_selector->channel() < m_comboGaugeQty->count())
        {
            const QSignalBlocker blk(m_comboGaugeQty);
            m_comboGaugeQty->setCurrentIndex(m_selector->channel());
        }

        const int bodyId = m_comboGaugeBody->currentData().isValid() ? m_comboGaugeBody->currentData().toInt() : -1;
        if (result && bodyId >= 0)
        {
            for (const auto& fb : result->m_flexBodies)
            {
                if (fb.m_bodyId == bodyId)
                {
                    const int nNodes = std::max(1, static_cast<int>(fb.m_nodeX0.size() / 3));
                    const QSignalBlocker blkSpin(m_spinGaugeNode);
                    m_spinGaugeNode->setRange(0, nNodes - 1);
                    break;
                }
            }
        }

        const bool canEval = (hasSolvedFlex && bodyId >= 0);
        m_btnAddGaugeCurve->setEnabled(canEval);
        m_btnJumpGaugePeak->setEnabled(false);

        if (!canEval)
        {
            m_lastGaugeSummary = MxMotionExt::FlexVirtualGaugeSummary{};
            m_lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
            m_lblGaugeSummary->setToolTip(QString());
            clearVirtualGauge3dProbe();
            return;
        }

        const int nodeParam = selectedVirtualGaugeNodeParam();
        const auto qty = selectedVirtualGaugeQuantity();
        MxMotionExt::FlexVirtualGaugeSummary summary;
        const auto series = mMotionResultQueryService::getFlexStrainGaugeSeries(
            result, bodyId, nodeParam, qty, &summary, getCVM ? getCVM->getModelData() : nullptr, m_scenarioId);
        m_lastGaugeSummary = summary;

        if (!series.isValid() || !summary.valid)
        {
            m_lblGaugeSummary->setText(QStringLiteral("当前测点无有效应力数据"));
            m_lblGaugeSummary->setToolTip(QString());
            clearVirtualGauge3dProbe();
            return;
        }

        if (nodeParam < 0)
        {
            const QSignalBlocker blkSpin(m_spinGaugeNode);
            m_spinGaugeNode->setValue(summary.resolvedNodeIndex);
        }
        m_spinGaugeNode->setToolTip(QStringLiteral("0基索引: %1 | 外部节点号: #%2 | 初始坐标: (%3, %4, %5) mm")
            .arg(summary.resolvedNodeIndex)
            .arg(summary.externalNodeId)
            .arg(summary.restPositionMm.x(), 0, 'f', 2)
            .arg(summary.restPositionMm.y(), 0, 'f', 2)
            .arg(summary.restPositionMm.z(), 0, 'f', 2));

        const QString u = (summary.unit == QLatin1String("-")) ? QString() : (QStringLiteral(" ") + summary.unit);
        const bool useSci = (std::abs(summary.peakValue) > 0.0 && std::abs(summary.peakValue) < 1e-2);
        const QString peakStr = QString::number(summary.peakValue, useSci ? 'e' : 'f', useSci ? 3 : 2);
        const QString ampStr = QString::number(summary.alternatingAmplitude, useSci ? 'e' : 'f', useSci ? 3 : 2);

        QString text = QStringLiteral("测点: #%1%2\n峰值: %3%4 @ %5 s\n动幅: ±%6%4")
            .arg(summary.externalNodeId)
            .arg(nodeParam < 0 ? QStringLiteral(" (热点)") : QString())
            .arg(peakStr, u)
            .arg(summary.peakTime, 0, 'f', 3)
            .arg(ampStr);
        if (summary.dominantModeNumber > 0)
        {
            text += QStringLiteral(" · 模态 #%1 (%2%)")
                .arg(summary.dominantModeNumber)
                .arg(summary.dominantModePct, 0, 'f', 1);
        }
        m_lblGaugeSummary->setText(text);
        m_lblGaugeSummary->setToolTip(text);
        m_btnJumpGaugePeak->setEnabled(true);
        updateVirtualGauge3dProbe(bodyId, summary.resolvedNodeIndex, summary.peakTime);
    }

    bool mMotionCurvePanel::addVirtualStrainGaugeCurve(
        int bodyId,
        int nodeIdxOrAutoPeak,
        MxMotionExt::FlexDynamicQuantity quantity,
        const QString& customTitle)
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult() || !MxMotionExt::isStressOrStrainQuantity(quantity))
            return false;

        QString bodyName;
        for (const auto& fb : scenario->getResult()->m_flexBodies)
        {
            if (fb.m_bodyId == bodyId)
            {
                bodyName = fb.m_name.trimmed();
                break;
            }
        }
        if (bodyName.isEmpty())
            bodyName = QStringLiteral("柔性体_%1").arg(bodyId);

        MxMotionExt::FlexVirtualGaugeSummary summary;
        const auto series = mMotionResultQueryService::getFlexStrainGaugeSeries(
            scenario->getResult(),
            bodyId,
            nodeIdxOrAutoPeak,
            quantity,
            &summary,
            getCVM ? getCVM->getModelData() : nullptr,
            m_scenarioId);
        if (!series.isValid() || !summary.valid)
            return false;
        m_lastGaugeSummary = summary;

        MechMotionData::mMotionCurveRequest req;
        req.m_sourceType = MechMotionData::CurveSourceType::NativeChannel;
        req.m_sourceId = bodyId;
        req.m_sourceName = bodyName;
        req.m_variable = MechMotionData::CurveVariable::NativeChannel;
        req.m_component = MechMotionData::CurveComponent::Magnitude;
        req.m_nativeSource = QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource);
        req.m_nativeVariable = MxMotionExt::flexQuantityKey(quantity);
        req.m_nativeComponent = nodeIdxOrAutoPeak;
        const QString nodeLabel = (nodeIdxOrAutoPeak < 0)
            ? QStringLiteral("热点#%1").arg(summary.externalNodeId)
            : QStringLiteral("节点#%1").arg(summary.externalNodeId);
        const QString qtyLabel = MxMotionExt::flexQuantityComboLabel(quantity);
        req.m_nativeVariableLabel = QStringLiteral("%1 · %2").arg(nodeLabel, qtyLabel);
        const QString baseTitle = customTitle.trimmed().isEmpty()
            ? QStringLiteral("%1 · %2").arg(bodyName, req.m_nativeVariableLabel)
            : customTitle.trimmed();

        for (const auto& item : scenario->getCurveRequests())
        {
            if (curveIdentity(item, m_scenarioId) == curveIdentity(req, m_scenarioId))
            {
                refreshPlotCurves();
                return true;
            }
        }

        req.m_requestName = uniqueCurveTitle(baseTitle);
        req.m_visible = true;
        req.m_color = autoColorFor(static_cast<int>(scenario->getCurveRequests().size()));
        scenario->addCurveRequest(req);
        m_restoredCurveTitle.clear();
        rebuildCurveList();
        refreshPlotCurves();
        refreshVirtualGaugeSection();
        notifyCurveRequestChanged(m_scenarioId);
        return true;
    }

    bool mMotionCurvePanel::jumpToVirtualGaugePeakFrame()
    {
        const int scId = m_scenarioId;
        if (scId < 0 || !m_lastGaugeSummary.valid)
            return false;
        const double peakTime = m_lastGaugeSummary.peakTime;
        const int qtyCode = static_cast<int>(m_lastGaugeSummary.quantity);

        MxMotionExt::MotionPanelHub::instance()->openAnimation(scId);
        if (auto* host = MechCommon::panelHostRef())
        {
            if (auto* animPanel = qobject_cast<mMotionAnimationPanel*>(host->mainWidget()))
            {
                animPanel->setFlexContourQuantity(qtyCode);
                animPanel->setCurrentTime(peakTime);
                return true;
            }
        }
        return false;
    }

    void mMotionCurvePanel::updateVirtualGauge3dProbe(int bodyId, int nodeIdx, double /*time*/)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto commonShape = getCVM->getPreRenderWidget()->getCommonShapeRender();
        auto* scenario = getScenario();
        if (!commonShape || !scenario || !scenario->hasResult())
            return;

        const double t0 = scenario->getResult()->m_frames.empty()
            ? 0.0
            : scenario->getResult()->m_frames.front().m_time;
        QVector3D pos;
        if (!mMotionResultQueryService::getFlexNodeWorldPosition(scenario->getResult(), bodyId, nodeIdx, t0, pos))
            return;

        commonShape->deletePoint(QStringLiteral("virtualStrainGauge_probe"));
        commonShape->appendPoint(
            QStringLiteral("virtualStrainGauge_probe"),
            { pos },
            QVector3D(230.0f, 36.0f, 92.0f) / 255.0f,
            9.0f);
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionCurvePanel::clearVirtualGauge3dProbe()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        if (auto commonShape = getCVM->getPreRenderWidget()->getCommonShapeRender())
        {
            commonShape->deletePoint(QStringLiteral("virtualStrainGauge_probe"));
            getCVM->getPreRenderWidget()->updatePaint();
        }
    }

    QVector<MxMotionExt::CurveStatisticalSummary> mMotionCurvePanel::currentVisibleStatistics() const
    {
        return statisticsFor(collectVisibleSeries(true));
    }

    QVector<MxMotionExt::CurveStatisticalSummary> mMotionCurvePanel::statisticsFor(const VisibleSeries& visible)
    {
        QVector<MxMotionExt::CurveStatisticalSummary> list;
        if (!visible.isValid())
            return list;
        list.reserve(visible.titles.size());
        for (int i = 0; i < visible.titles.size(); ++i)
        {
            list.push_back(MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(
                visible.xs[i], visible.ys[i], visible.titles[i]));
        }
        return list;
    }

    void mMotionCurvePanel::clearSignalDiagnostics()
    {
        m_analysisSource = {};
        m_analysisPlot = {};
        m_btnRestoreTimePlot->setEnabled(false);
        m_lblSignalDiagnostics->hide();
        m_lblSignalDiagnostics->clear();
        m_lblSignalDiagnostics->setToolTip(QString());
    }

    void mMotionCurvePanel::validateTestComparison(const VisibleSeries& history)
    {
        const auto& saved = m_lastTestCompare;
        if (!saved.result.valid)
            return;
        const int id = saved.request.m_requestId;
        const auto* req = findRequest(getScenario(), id);
        const int index = history.requestIds.indexOf(id);
        double start = 0, end = 0;
        const bool hasWindow = timeWindow(start, end);
        if (!req || index < 0 || !getCVM || !getCVM->getModelData()
            || saved.modelId != getCVM->getModelData()->getModelDataID()
            || saved.scenarioId != m_scenarioId || m_comboSignalTarget->currentData() != QVariant(id)
            || saved.hasWindow != hasWindow || saved.start != start || saved.end != end
            || curveIdentity(saved.request, m_scenarioId) != curveIdentity(*req, m_scenarioId)
            || saved.times != history.xs[index] || saved.values != history.ys[index]) {
            m_lastTestCompare = {};
            clearSignalDiagnostics();
        }
    }

    void mMotionCurvePanel::refreshSignalAnalysisTable()
    {
        if (!m_tableCurveStats || !m_comboSignalTarget)
            return;

        const auto visible = collectVisibleSeries(true);
        const auto stats = statisticsFor(visible);
        const auto prevTarget = m_comboSignalTarget->currentData();
        {
            const QSignalBlocker blk(m_comboSignalTarget);
            m_comboSignalTarget->clear();
            for (int i = 0; i < stats.size(); ++i) {
                const auto* request = findRequest(getScenario(), visible.requestIds[i]);
                const auto caption = request ? curveCaption(*request, m_scenarioId) : CurveCaption{};
                m_comboSignalTarget->addItem(request ? caption.compact : stats[i].seriesTitle, visible.requestIds[i]);
                m_comboSignalTarget->setItemData(i, request ? caption.tip : stats[i].seriesTitle, Qt::ToolTipRole);
            }
            const int prevIdx = m_comboSignalTarget->findData(prevTarget);
            if (prevIdx >= 0)
                m_comboSignalTarget->setCurrentIndex(prevIdx);
            validateTestComparison(visible);
            m_comboSignalTarget->setToolTip(m_comboSignalTarget->currentData(Qt::ToolTipRole).toString());
            m_comboSignalTarget->setEnabled(!stats.isEmpty());
        }

        m_curveStatistics = stats;
        double t0 = 0., t1 = 0.;
        QString issue;
        timeWindow(t0, t1, &issue);
        m_timeRangeIssue->setText(issue);
        m_timeRangeIssue->setVisible(!issue.isEmpty());
        m_btnExport->setEnabled(visible.isValid());
        m_btnExportImage->setEnabled(visible.isValid());
        m_btnAnalysisReport->setEnabled(issue.isEmpty() && getScenario() && getScenario()->hasResult());
        refreshTargetStatistics();
    }

    void mMotionCurvePanel::refreshTargetStatistics()
    {
        const int index = m_comboSignalTarget->currentIndex();
        const bool valid = index >= 0 && index < m_curveStatistics.size() && m_curveStatistics[index].sampleCount > 0;
        const auto* req = findRequest(getScenario(), m_comboSignalTarget->currentData().toInt());
        const bool state = isActionState(req);
        const auto measure=valid && req ? curveCaption(*req,m_scenarioId).unit : QString();
        const bool canEstimate=valid && !state && MxMotionExt::MotionSpectrum::reference(measure).toSI>0.;
        m_fftWindow->setEnabled(valid && !state);
        m_regularOnly->setEnabled(valid && !state && recordedStep()>0.);
        if (!m_regularOnly->isEnabled()) {
            QSignalBlocker block(m_regularOnly);
            m_regularOnly->setChecked(false);
        }
        if (!canEstimate || m_estimateSound->property("requestId")!=m_comboSignalTarget->currentData()) {
            QSignalBlocker block(m_estimateSound);
            m_estimateSound->setChecked(false);
        }
        m_estimateSound->setProperty("requestId",m_comboSignalTarget->currentData());
        m_estimateSound->setVisible(canEstimate);
        m_soundFields->setVisible(canEstimate && m_estimateSound->isChecked());
        m_tableCurveStats->setVisible(valid);
        m_btnFftSpectrum->setEnabled(valid && !state && m_curveStatistics[index].sampleCount >= 8);
        m_btnImportTestCsv->setEnabled(valid && m_curveStatistics[index].sampleCount >= 2);
        m_btnFftSpectrum->setToolTip(state ? tr("动作状态是离散编号，请选择连续的物理量。")
            : valid && m_curveStatistics[index].sampleCount < 8
            ? tr("区间内至少需要 8 个采样点，请扩大时间范围。")
            : tr("按目标曲线的原始时刻计算幅值谱。线速度和线加速度可按均匀法向振动假设估算声压。"));
        m_btnImportTestCsv->setToolTip(valid && m_curveStatistics[index].sampleCount < 2
            ? tr("对比至少需要 2 个采样点，请扩大时间范围。")
            : tr("导入试验数据，与目标曲线同图对比。按两条曲线在重叠区内的采样时刻计算误差。"));
        m_tableCurveStats->clearSelection();
        m_tableCurveStats->setRowCount(valid ? 6 : 0);
        if (!valid) return;
        const auto& st = m_curveStatistics[index];
        const auto unit = req ? curveCaption(*req, m_scenarioId).unit : QString();
        auto* valueHeader = m_tableCurveStats->horizontalHeaderItem(1);
        valueHeader->setText(unit.isEmpty() ? tr("数值") : tr("数值 (%1)").arg(unit));
        valueHeader->setToolTip(tr("目标曲线时域统计，共 %1 个有效采样点。").arg(st.sampleCount));
        const auto tip = m_comboSignalTarget->currentData(Qt::ToolTipRole).toString();
        const QStringList labels = state ? QStringList{tr("起始状态"),tr("结束状态")} :
            QStringList{tr("最小值"),tr("最大值"),tr("均值"),tr("均方根"),tr("峰峰值"),tr("标准差")};
        m_tableCurveStats->setRowCount(labels.size());
        if (state) {
            valueHeader->setText(tr("状态"));
            valueHeader->setToolTip(tr("0 等待，1 执行，2 完成，3 超时，4 受阻。双击可定位到对应帧。"));
        }
        double values[] = {st.minVal, st.maxVal, st.meanVal, st.rmsVal, st.peakToPeak, st.stdDev};
        double at[]={st.minTime,st.maxTime};
        if(state) {
            const auto visible=collectVisibleSeries(true);
            const int line=visible.requestIds.indexOf(req->m_requestId);
            if(line<0 || visible.xs[line].isEmpty() || visible.ys[line].isEmpty()) {
                m_tableCurveStats->setRowCount(0);
                return;
            }
            values[0]=visible.ys[line].first();values[1]=visible.ys[line].last();
            at[0]=visible.xs[line].first();at[1]=visible.xs[line].last();
        }
        for (int r = 0; r < labels.size(); ++r) {
            const double time = at[r==0?0:1];
            const auto timeText = r < 2 ? QString::number(time, 'g', 12) : QString();
            QString detail = tr("%1\n%2  %3 %4\n有效采样点  %5")
                .arg(tip, labels[r], QString::number(values[r], 'g', 12), unit).arg(st.sampleCount);
            if (state) detail=tip+"\n"+MotionCurveTicks::stateLabel(values[r])+"   "+timeText+" s\n双击或按回车定位到该帧。";
            else if (r < 2) detail += tr("\n首次出现  %1 s\n双击或按回车定位到该帧。").arg(timeText);
            detail += tr("\nCtrl+C 复制本行。");
            for (int c = 0; c < 3; ++c) {
                QString text = c == 0 ? labels[r] : (c == 1 ? QString::number(values[r], 'g', 7)
                                                              : r < 2 ? QString::number(time, 'g', 7) : QString());
                if (state && c==1) text=MotionCurveTicks::stateLabel(values[r]);
                auto* item = new QTableWidgetItem(text);
                item->setToolTip(detail);
                item->setData(Qt::UserRole, c == 0 ? labels[r] : (c == 1 ? QString::number(values[r], 'g', 17)
                    : r < 2 ? QString::number(time, 'g', 17) : QString()));
                if (c > 0) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                if (c == 2 && r < 2) item->setForeground(m_tableCurveStats->palette().color(QPalette::Link));
                m_tableCurveStats->setItem(r, c, item);
            }
        }
        m_tableCurveStats->setFixedHeight(m_tableCurveStats->horizontalHeader()->sizeHint().height()
            + 2 * m_tableCurveStats->frameWidth() + labels.size() * m_tableCurveStats->verticalHeader()->defaultSectionSize());
    }

    void mMotionCurvePanel::locateStatistic(int row)
    {
        const int index = m_comboSignalTarget->currentIndex();
        const auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult() || index < 0 || index >= m_curveStatistics.size()
            || row < 0 || row > 1 || !m_curveStatistics[index].sampleCount) return;
        const auto* cell=m_tableCurveStats->item(row,2);
        if(!cell)return;
        bool valid=false;
        const double time=cell->data(Qt::UserRole).toString().toDouble(&valid);
        if(!valid)return;
        const auto& frames = scenario->getResult()->m_frames;
        auto it = std::lower_bound(frames.cbegin(), frames.cend(), time,
            [](const auto& frame, double t) { return frame.m_time < t; });
        if (it != frames.cend() && it->m_time == time)
            MxMotionExt::seekTrialFrame(m_scenarioId, static_cast<int>(it - frames.cbegin()));
    }

    void mMotionCurvePanel::updateTarget(int requestId)
    {
        const int index = m_comboSignalTarget->findData(requestId);
        if (index < 0 || index == m_comboSignalTarget->currentIndex()) return;
        const QSignalBlocker targetBlock(m_comboSignalTarget);
        m_comboSignalTarget->setCurrentIndex(index);
        m_comboSignalTarget->setToolTip(m_comboSignalTarget->currentData(Qt::ToolTipRole).toString());
        m_lastTestCompare = {};
        refreshTargetStatistics();
    }

    double mMotionCurvePanel::recordedStep() const
    {
        if (!getCVM || !getCVM->getModelData()) return 0.;
        const auto& rec=MxMotionExt::mxMotionRecord(getCVM->getModelData());
        const auto it=rec.solvedInputs.find(m_scenarioId);
        if(it==rec.solvedInputs.end() || !it->second || it->second->scenario.id!=m_scenarioId)return 0.;
        return it->second->document.entity("scenarios",m_scenarioId).value("stepSize").toDouble();
    }

    MxMotionExt::FftVibroAcousticResult mMotionCurvePanel::spectrumFor(
        const VisibleSeries& series,int index,const QString& unit,QString* error) const
    {
        MxMotionExt::MotionSpectrum::Options settings;
        settings.window=m_fftWindow->currentIndex();
        settings.regularOnly=m_regularOnly->isChecked();
        settings.step=recordedStep();
        if (m_estimateSound->isChecked() && m_comboSignalTarget->currentData()==series.requestIds[index]) {
            settings.area=m_radiatingArea->value();
            settings.efficiency=m_radiationEfficiency->value();
        }
        return MxMotionExt::MotionSpectrum::evaluate(series.xs[index],series.ys[index],
            series.titles[index],unit,settings,error);
    }

    bool mMotionCurvePanel::plotActiveCurveFftSpectrum(
        int visibleCurveIndex,
        MxMotionExt::FftVibroAcousticResult* outResult,
        QString* outError)
    {
        if (outError) outError->clear();
        if (outResult) *outResult = {};
        const auto visible = collectVisibleSeries(true);
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("当前没有可见的结果曲线，请先添加至少一条时程曲线。");
            return false;
        }

        const int idx = visibleCurveIndex == -1 && m_comboSignalTarget->currentData().isValid()
            ? visible.requestIds.indexOf(m_comboSignalTarget->currentData().toInt()) : visibleCurveIndex;
        if (idx < 0 || idx >= visible.requestIds.size() || m_comboSignalTarget->findData(visible.requestIds[idx]) < 0) {
            if (outError) *outError = tr("目标曲线已失效，请重新选择。");
            return false;
        }

        QString err;
        const auto* request = findRequest(getScenario(), visible.requestIds[idx]);
        const auto caption = request ? curveCaption(*request, m_scenarioId) : CurveCaption{};
        if (isActionState(request)) {
            if(outError)*outError=tr("动作状态是离散编号，请选择连续的物理量。");
            return false;
        }
        const auto fft=spectrumFor(visible,idx,caption.unit,&err);
        if (!fft.valid)
        {
            if (outError)
                *outError = err;
            return false;
        }

        if (outResult)
            *outResult = fft;

        updateTarget(visible.requestIds[idx]);
        VisibleSeries specSeries;
        specSeries.xs.push_back(fft.freqHz);
        specSeries.ys.push_back(fft.amplitude);
        const auto source = request ? caption.legend : visible.titles[idx];
        specSeries.titles.push_back(QStringLiteral("[FFT幅值谱 · %1] %2").arg(fft.windowName,source));
        specSeries.colors.push_back(QColor(220, 38, 38));
        specSeries.xAxisTitle = QStringLiteral("频率 (Hz)");
        specSeries.isXYMode = true;
        drawMotionSeries(specSeries, nullptr, -1, fft.sourceUnit);
        m_analysisSource = visible;
        m_analysisPlot = specSeries;

        if (m_lblSignalDiagnostics)
        {
            const QString diag = fft.summaryLine();
            m_lblSignalDiagnostics->setText(MxMotionExt::MotionSpectrum::concise(fft,m_estimateSound->isChecked()));
            m_lblSignalDiagnostics->setToolTip(diag);
            m_btnRestoreTimePlot->setEnabled(true);
            m_lblSignalDiagnostics->show();
        }
        return true;
    }

    bool mMotionCurvePanel::importTestCsvAndOverlay(
        const QString& csvFilePath,
        int visibleCurveIndex,
        int valueColumnIndex,
        MxMotionExt::TestDataComparisonResult* outResult,
        QString* outError)
    {
        if (outError) outError->clear();
        if (outResult) *outResult = {};
        const auto visible = collectVisibleSeries(true);
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("当前没有可见的仿真曲线，请先添加目标仿真通道后再导入试验数据对比。");
            return false;
        }

        const int idx = visibleCurveIndex == -1 && m_comboSignalTarget->currentData().isValid()
            ? visible.requestIds.indexOf(m_comboSignalTarget->currentData().toInt()) : visibleCurveIndex;
        if (idx < 0 || idx >= visible.requestIds.size() || m_comboSignalTarget->findData(visible.requestIds[idx]) < 0) {
            if (outError) *outError = tr("目标曲线已失效，请重新选择。");
            return false;
        }

        QString err;
        const auto* target = findRequest(getScenario(), visible.requestIds[idx]);
        const auto targetUnit = target ? curveCaption(*target, m_scenarioId).unit : QString();
        const auto cmp = MxMotionExt::MotionPostSignalAnalyzer::compareWithExternalCsv(
            visible.xs[idx], visible.ys[idx], csvFilePath, valueColumnIndex, &err, targetUnit);
        if (!cmp.valid)
        {
            if (outError)
                *outError = err;
            return false;
        }

        const int id = visible.requestIds[idx];
        const auto* req = findRequest(getScenario(), id);
        const int targetIndex = m_comboSignalTarget->findData(id);
        if (!req || targetIndex < 0 || !getCVM || !getCVM->getModelData()) {
            if (outError) *outError = tr("目标曲线已失效，请重新选择。");
            return false;
        }
        updateTarget(id);
        m_lastTestCompare = {};
        m_lastTestCompare.result = cmp;
        m_lastTestCompare.modelId = getCVM->getModelData()->getModelDataID();
        m_lastTestCompare.scenarioId = m_scenarioId;
        m_lastTestCompare.request = *req;
        m_lastTestCompare.hasWindow = timeWindow(m_lastTestCompare.start, m_lastTestCompare.end);
        m_lastTestCompare.times = visible.xs[idx];
        m_lastTestCompare.values = visible.ys[idx];
        if (outResult)
            *outResult = cmp;

        // 对比只显示所选仿真通道和对应试验，避免不相关的量纲压缩坐标范围。
        VisibleSeries overlay;
        overlay.requestIds.push_back(id);
        overlay.xs = {visible.xs[idx], cmp.expT};
        overlay.ys = {visible.ys[idx], cmp.expY};
        overlay.titles << visible.titles[idx] << cmp.seriesName;
        const auto curveColor = visible.colors[idx];
        const auto testColor = (curveColor.green() > curveColor.red() + 30 && curveColor.green() > curveColor.blue())
            ? QColor(189, 81, 22) : QColor(0, 137, 107);
        overlay.colors = {curveColor, testColor};
        const bool hasGap = cmp.gapBefore.size() > 1 &&
            std::any_of(cmp.gapBefore.cbegin()+1,cmp.gapBefore.cend(),[](bool gap){return gap;});
        drawMotionSeries(overlay, getScenario(), -1, {}, hasGap);
        m_analysisSource = visible;
        m_analysisPlot = overlay;

        if (m_lblSignalDiagnostics)
        {
            const auto unit = cmp.valueUnit.isEmpty() ? QString() : " " + cmp.valueUnit;
            const auto r = std::isfinite(cmp.correlationR) ? QString::number(cmp.correlationR, 'f', 4) : tr("未定义");
            const auto diag = tr("RMSE  %1\nMAE  %2\n最大偏差  %3（%4 s）\n峰值偏差  %5%    R  %6")
                .arg(QString::number(cmp.rmse, 'g', 4) + unit, QString::number(cmp.mae, 'g', 4) + unit,
                     QString::number(cmp.maxAbsError, 'g', 5) + unit, QString::number(cmp.maxAbsErrorTime, 'g', 6),
                     QString::number(cmp.peakRelErrorPct, 'f', 2), r);
            m_lblSignalDiagnostics->setText(diag);
            m_lblSignalDiagnostics->setToolTip(cmp.summaryLine());
            m_btnRestoreTimePlot->setEnabled(true);
            m_lblSignalDiagnostics->show();
        }
        return true;
    }

    bool mMotionCurvePanel::buildAnalysisReportPayload(
        MxMotionExt::AnalysisReportPayload& payload,
        QString* outError)
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult())
        {
            if (outError)
                *outError = QStringLiteral("当前方案尚未求解，无法生成仿真分析报告。");
            return false;
        }

        if (outError) outError->clear();
        double start = 0., end = 0.;
        QString issue;
        timeWindow(start, end, &issue);
        if (!issue.isEmpty()) {
            if (outError) *outError = issue;
            return false;
        }
        payload = MxMotionExt::AnalysisReportPayload{};
        payload.scenarioName = scenario->getName().trimmed();
        payload.totalTimeSec = scenario->getResult()->getTotalTime();
        payload.frameCount = static_cast<int>(scenario->getResult()->getFrameCount());
        payload.stepSizeSec=recordedStep();

        if (getCVM && getCVM->getModelData())
        {
            auto* md = getCVM->getModelData();
            payload.modelName = md->getModelDataName().trimmed();
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
            const QJsonObject scExt = rec.extDoc.entity(QStringLiteral("scenarios"), m_scenarioId);
            const QString aType = scExt.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
            if (aType == QLatin1String("Kinematic"))
                payload.analysisTypeLabel = QStringLiteral("运动学与逆动力学分析");
            else if (aType == QLatin1String("Static"))
                payload.analysisTypeLabel = QStringLiteral("静平衡分析");
            else if (aType == QLatin1String("QuasiStatic"))
                payload.analysisTypeLabel = QStringLiteral("准静态分析");
            else if (aType == QLatin1String("LinearEigen"))
                payload.analysisTypeLabel = QStringLiteral("线性化特征值分析");
            else
                payload.analysisTypeLabel = QStringLiteral("瞬态动力学分析");

            const auto itRes = rec.solvedResults.find(m_scenarioId);
            if (itRes != rec.solvedResults.end() && itRes->second)
                payload.solverDiagnostics = itRes->second->diagnostics.join(QStringLiteral("\n"));

            const auto& edoc = rec.extDoc;
            payload.topologySummary = {
                {QStringLiteral("刚体与地面构件"), QString::number(edoc.collection(QStringLiteral("bodies")).size())},
                {QStringLiteral("模态与有限元柔体"), QString::number(
                    edoc.collection(QStringLiteral("autoFlexBodies")).size() +
                    edoc.collection(QStringLiteral("importedMnfBodies")).size())},
                {QStringLiteral("运动副与耦合副"), QString::number(
                    edoc.collection(QStringLiteral("joints")).size() +
                    edoc.collection(QStringLiteral("couplings")).size())},
                {QStringLiteral("驱动与轨迹约束"), QString::number(
                    edoc.collection(QStringLiteral("drives")).size() +
                    edoc.collection(QStringLiteral("bodyDrives")).size())},
                {QStringLiteral("弹簧/止挡/载荷力元"), QString::number(
                    edoc.collection(QStringLiteral("springs")).size() +
                    edoc.collection(QStringLiteral("softStops")).size() +
                    edoc.collection(QStringLiteral("vectorForces")).size() +
                    edoc.collection(QStringLiteral("scalarForces")).size() +
                    edoc.collection(QStringLiteral("scalarTorques")).size())},
                {QStringLiteral("接触与机电液元件"), QString::number(
                    edoc.collection(QStringLiteral("contacts")).size() +
                    edoc.collection(QStringLiteral("electricMotors")).size() +
                    edoc.collection(QStringLiteral("hydraulicCylinders")).size() +
                    edoc.collection(QStringLiteral("ehaActuators")).size() +
                    edoc.collection(QStringLiteral("emaActuators")).size())}
            };
        }

        auto history = collectVisibleSeries(true);
        validateTestComparison(history);
        labelSeries(history);
        payload.curveStats = statisticsFor(history);
        for(int i=payload.curveStats.size()-1;i>=0;--i)
            if(isActionState(findRequest(getScenario(),history.requestIds.value(i,-1))))
                payload.curveStats.removeAt(i);
        // 报告保留视口的原始宽高比，避免窄视口产生大面积补边。
        payload.viewportSnapshot = MxMotionExt::MotionMediaExporter::captureActiveViewportImage();
        if (payload.viewportSnapshot.width() > 1600)
            payload.viewportSnapshot = payload.viewportSnapshot.scaledToWidth(1600, Qt::SmoothTransformation);

        const bool comparing = m_analysisPlot.isValid() && !m_analysisPlot.isXYMode;
        auto visible = comparing ? seriesForExport() : collectVisibleSeries();
        if (!comparing) labelSeries(visible);
        if (visible.isValid())
        {
            MxMotionExt::PublicationCurveSeries pub;
            pub.chartTitle = payload.scenarioName;
            pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
            pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
            pub.xs = visible.xs;
            pub.ys = visible.ys;
            pub.titles = visible.titles;
            pub.colors = visible.colors;
            pub.showPeakAnnotations = !visible.isXYMode;
            for (int i=0;i<visible.ys.size();++i)
                pub.actionStates.push_back(!visible.isXYMode && isActionState(findRequest(getScenario(),visible.requestIds.value(i,-1))));

            QImage chartImg(1200, 680, QImage::Format_ARGB32_Premultiplied);
            chartImg.fill(Qt::white);
            {
                QPainter p(&chartImg);
                MxMotionExt::MotionMediaExporter::renderPublicationSeriesChart(p, QRectF(0, 0, 1200, 680), pub);
            }
            payload.curveChartImage = chartImg;

            const int target = m_comboSignalTarget->currentData().isValid()
                ? history.requestIds.indexOf(m_comboSignalTarget->currentData().toInt()) : -1;
            if (history.isValid() && target >= 0) {
                const auto* request = findRequest(getScenario(), history.requestIds[target]);
                const auto unit = request ? curveCaption(*request, m_scenarioId).unit : QString();
                if(!isActionState(request)) payload.fftResult=spectrumFor(history,target,unit,nullptr);
            }

            if (payload.fftResult.valid && !payload.fftResult.freqHz.isEmpty())
            {
                MxMotionExt::PublicationCurveSeries fftPub;
                fftPub.chartTitle = QStringLiteral("%1 - 单边幅值频谱").arg(payload.fftResult.sourceSeriesTitle);
                fftPub.subtitle = payload.fftResult.summaryLine();
                fftPub.xAxisTitle = QStringLiteral("频率 (Hz)");
                const auto unit = payload.fftResult.sourceUnit;
                fftPub.yAxisTitle = unit.isEmpty() ? tr("单边幅值") : tr("单边幅值 (%1)").arg(unit);
                fftPub.xs.push_back(payload.fftResult.freqHz);
                fftPub.ys.push_back(payload.fftResult.amplitude);
                fftPub.titles.push_back(QStringLiteral("FFT 幅值谱"));
                fftPub.colors.push_back(QColor(220, 38, 38));
                fftPub.showPeakAnnotations = true;

                QImage fftImg(1200, 620, QImage::Format_ARGB32_Premultiplied);
                fftImg.fill(Qt::white);
                {
                    QPainter p(&fftImg);
                    MxMotionExt::MotionMediaExporter::renderPublicationSeriesChart(p, QRectF(0, 0, 1200, 620), fftPub);
                }
                payload.spectrumChartImage = fftImg;
            }
        }

        if (m_lastTestCompare.result.valid)
            payload.testComparison = m_lastTestCompare.result;
        if (m_lastGaugeSummary.valid && m_lblGaugeSummary)
            payload.flexHotspotSummary = m_lblGaugeSummary->text();

        return true;
    }

    bool mMotionCurvePanel::exportScenarioAnalysisReport(
        const QString& reportFilePath,
        QString* outError)
    {
        MxMotionExt::AnalysisReportPayload payload;
        if (!buildAnalysisReportPayload(payload, outError))
            return false;
        return MxMotionExt::MotionPostSignalAnalyzer::exportAnalysisReport(reportFilePath, payload, outError);
    }

    void mMotionCurvePanel::onPlotFftSpectrum()
    {
        QString err;
        if (!plotActiveCurveFftSpectrum(-1, nullptr, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("频谱分析"),
                err.isEmpty() ? tr("无法生成 FFT 频谱，请先添加并显示至少一条时程曲线。") : err);
        }
    }

    void mMotionCurvePanel::onImportTestCsvInteractive()
    {
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("导入试验数据对比"),
                tr("请先在曲线列表中添加至少一条仿真结果曲线，再导入外部试验 CSV/TXT 数据做同图对比。"));
            return;
        }

        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();

        const QString csvPath = QFileDialog::getOpenFileName(
            MxMotionExt::motionDialogParent(this),
            tr("选择外部试验实测数据文件 (时间, 响应列)"),
            defaultDir,
            tr("试验数据文件 (*.csv *.txt *.dat);;所有文件 (*.*)"));
        if (csvPath.isEmpty())
            return;

        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(csvPath).absolutePath();
        QString err;
        MxMotionExt::TestDataComparisonResult cmp;
        if (!importTestCsvAndOverlay(csvPath, -1, 1, &cmp, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("试验数据对比失败"),
                err);
            return;
        }
        // 对比结果已在本面板中展示，可直接核对曲线或复制指标。
    }

    void mMotionCurvePanel::onExportAnalysisReportInteractive()
    {
        MxMotionExt::AnalysisReportPayload payload;
        QString err;
        if (!buildAnalysisReportPayload(payload, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("生成分析报告"),
                err.isEmpty() ? tr("当前方案尚未求解，请先完成求解后再导出后处理分析报告。") : err);
            return;
        }

        MxMotionExt::MotionReportBuilderDialog dlg(payload, MxMotionExt::motionDialogParent(this));
        dlg.exec();
    }

}
