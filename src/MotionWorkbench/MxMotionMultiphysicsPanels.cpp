#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "Engine/NativeCableDefaults.h"

#include "mFramelessDialog.h"
#include "MotionCore/Engine/NativePhysicalInput.h"
#include "MotionCore/Engine/NativeActuatorAxis.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMap>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        bool isMultiphysicsCircuitCollection(const QString& col)
        {
            return col == QLatin1String("hydraulicCylinders")
                || col == QLatin1String("hydraulicMotors")
                || col == QLatin1String("hydraulicNodes")
                || col == QLatin1String("hydraulicComponents")
                || col == QLatin1String("electricMotors")
                || col == QLatin1String("powerSupplies")
                || col == QLatin1String("inverters")
                || col == QLatin1String("ehaActuators")
                || col == QLatin1String("emaActuators");
        }

        QString mpCollectionLabel(const QString& col)
        {
            static const QMap<QString, QString> kLabels{
                {QStringLiteral("bodyDrives"),          QStringLiteral("运动体驱动")},
                {QStringLiteral("tensionCables"),       QStringLiteral("只拉绳索")},
                {QStringLiteral("flexibleCables"),      QStringLiteral("柔性线缆")},
                {QStringLiteral("pulleyCables"),        QStringLiteral("滑轮拉索")},
                {QStringLiteral("softStops"),           QStringLiteral("单边止挡")},
                {QStringLiteral("controlInputs"),       QStringLiteral("控制输入")},
                {QStringLiteral("hydraulicCylinders"),  QStringLiteral("液压缸")},
                {QStringLiteral("hydraulicMotors"),     QStringLiteral("液压马达")},
                {QStringLiteral("hydraulicNodes"),      QStringLiteral("液压节点")},
                {QStringLiteral("hydraulicComponents"), QStringLiteral("液压元件")},
                {QStringLiteral("electricMotors"),      QStringLiteral("伺服电机")},
                {QStringLiteral("powerSupplies"),       QStringLiteral("直流电源")},
                {QStringLiteral("inverters"),           QStringLiteral("伺服逆变器")},
                {QStringLiteral("ehaActuators"),        QStringLiteral("电液作动器EHA")},
                {QStringLiteral("emaActuators"),        QStringLiteral("机电作动器EMA")}
            };
            return kLabels.value(col, col);
        }

        QString mpEnumLabel(const QString& code)
        {
            static const QMap<QString, QString> kEnum{
                {QStringLiteral("Points"),                QStringLiteral("两点铰接安装")},
                {QStringLiteral("Joint"),                 QStringLiteral("绑定移动副")},
                {QStringLiteral("DirectionalValve"),      QStringLiteral("比例换向阀")},
                {QStringLiteral("FlowCommand"),           QStringLiteral("流量指令给定")},
                {QStringLiteral("ClosedPort"),            QStringLiteral("封闭油口保压")},
                {QStringLiteral("ExternalCircuit"),       QStringLiteral("外部液压回路节点")},
                {QStringLiteral("Tank"),                  QStringLiteral("油箱节点")},
                {QStringLiteral("PressureSource"),        QStringLiteral("压力源节点")},
                {QStringLiteral("Chamber"),               QStringLiteral("液压容腔节点")},
                {QStringLiteral("Pump"),                  QStringLiteral("定量/变量液压泵")},
                {QStringLiteral("FlowSource"),            QStringLiteral("理想流量源")},
                {QStringLiteral("ServoValve"),            QStringLiteral("高频电液伺服阀")},
                {QStringLiteral("ReliefValve"),           QStringLiteral("安全溢流阀")},
                {QStringLiteral("PressureReducingValve"), QStringLiteral("定值减压阀")},
                {QStringLiteral("SequenceValve"),         QStringLiteral("顺序阀")},
                {QStringLiteral("CheckValve"),            QStringLiteral("单向阀")},
                {QStringLiteral("ThrottleValve"),         QStringLiteral("节流阀")},
                {QStringLiteral("Pipe"),                  QStringLiteral("液压管路")},
                {QStringLiteral("Filter"),                QStringLiteral("回油/高压过滤器")},
                {QStringLiteral("Accumulator"),           QStringLiteral("皮囊式蓄能器")},
                {QStringLiteral("PortConnection"),        QStringLiteral("执行器油口连接")},
                {QStringLiteral("ClosedCenter"),          QStringLiteral("O 型封闭中位")},
                {QStringLiteral("TandemUnload"),          QStringLiteral("M 型泵卸荷中位")},
                {QStringLiteral("FloatAB"),               QStringLiteral("Y 型浮动中位")},
                {QStringLiteral("Cylinder"),              QStringLiteral("液压缸")},
                {QStringLiteral("Motor"),                 QStringLiteral("液压马达")},
                {QStringLiteral("A"),                     QStringLiteral("A 口 · 无杆腔与正转口")},
                {QStringLiteral("B"),                     QStringLiteral("B 口 · 有杆腔与反转口")},
                {QStringLiteral("SpeedClosedLoop"),       QStringLiteral("速度闭环")},
                {QStringLiteral("PositionClosedLoop"),    QStringLiteral("位置闭环")},
                {QStringLiteral("CurrentClosedLoop"),     QStringLiteral("电流闭环")},
                {QStringLiteral("VoltageCommand"),        QStringLiteral("端电压指令")},
                {QStringLiteral("DutyCommand"),           QStringLiteral("占空比调制")},
                {QStringLiteral("PositionServo"),         QStringLiteral("行程位置伺服")},
                {QStringLiteral("SpeedCommand"),          QStringLiteral("电液泵转速指令")},
                {QStringLiteral("VelocityServo"),         QStringLiteral("推杆速度伺服")},
                {QStringLiteral("ExternalInverter"),      QStringLiteral("外部伺服逆变器")}
            };
            return kEnum.value(code, code);
        }

        QVector<QPair<QString, QString>> enumChoicesForKey(const QString& collection, const QString& key)
        {
            if (key=="extensionDirection") return {{"沿副轴正向","AlongAxis"},{"沿副轴反向","AgainstAxis"}};
            if (key == QLatin1String("mountMode"))
            {
                return {
                    {QStringLiteral("两点铰接安装"), QStringLiteral("Points")},
                    {QStringLiteral("绑定移动副"),   QStringLiteral("Joint")}
                };
            }
            if (key == QLatin1String("supplyMode"))
            {
                return {
                    {QStringLiteral("内置比例换向阀控"), QStringLiteral("DirectionalValve")},
                    {QStringLiteral("直接流量指令给定"), QStringLiteral("FlowCommand")},
                    {QStringLiteral("油口封闭保压"),     QStringLiteral("ClosedPort")},
                    {QStringLiteral("外部液压回路节点"), QStringLiteral("ExternalCircuit")}
                };
            }
            if (key == QLatin1String("nodeType"))
            {
                return {
                    {QStringLiteral("液压容腔节点"), QStringLiteral("Chamber")},
                    {QStringLiteral("油箱回油节点"), QStringLiteral("Tank")},
                    {QStringLiteral("压力源节点"),   QStringLiteral("PressureSource")}
                };
            }
            if (key == QLatin1String("componentType"))
            {
                return {
                    {QStringLiteral("定量/变量液压泵"), QStringLiteral("Pump")},
                    {QStringLiteral("理想流量源"),       QStringLiteral("FlowSource")},
                    {QStringLiteral("比例换向阀"),       QStringLiteral("DirectionalValve")},
                    {QStringLiteral("高频电液伺服阀"),   QStringLiteral("ServoValve")},
                    {QStringLiteral("安全溢流阀"),       QStringLiteral("ReliefValve")},
                    {QStringLiteral("定值减压阀"),       QStringLiteral("PressureReducingValve")},
                    {QStringLiteral("顺序阀"),           QStringLiteral("SequenceValve")},
                    {QStringLiteral("单向阀"),           QStringLiteral("CheckValve")},
                    {QStringLiteral("节流阀"),           QStringLiteral("ThrottleValve")},
                    {QStringLiteral("液压管路"),         QStringLiteral("Pipe")},
                    {QStringLiteral("过滤器"),           QStringLiteral("Filter")},
                    {QStringLiteral("皮囊式蓄能器"),     QStringLiteral("Accumulator")},
                    {QStringLiteral("执行器油口连接"),   QStringLiteral("PortConnection")}
                };
            }
            if (key == QLatin1String("centerMode"))
            {
                return {
                    {QStringLiteral("O 型封闭中位"),   QStringLiteral("ClosedCenter")},
                    {QStringLiteral("M 型泵卸荷中位"), QStringLiteral("TandemUnload")},
                    {QStringLiteral("Y 型浮动中位"),   QStringLiteral("FloatAB")}
                };
            }
            if (key == QLatin1String("actuatorType"))
            {
                return {
                    {QStringLiteral("液压缸"),   QStringLiteral("Cylinder")},
                    {QStringLiteral("液压马达"), QStringLiteral("Motor")}
                };
            }
            if (key == QLatin1String("actuatorPort"))
            {
                return {
                    {QStringLiteral("A 口 · 无杆腔与正转口"), QStringLiteral("A")},
                    {QStringLiteral("B 口 · 有杆腔与反转口"), QStringLiteral("B")}
                };
            }
            (void)collection;
            return {};
        }

        int firstDocEntityId(const MotionOcc::NativeMotionDocument& doc,
                             const QString& col,
                             int fallback = -1,
                             bool preferMovableBody = false)
        {
            for (const auto& v : doc.collection(col))
            {
                const QJsonObject o = v.toObject();
                if (preferMovableBody && o.value(QStringLiteral("isFixed")).toBool(false))
                    continue;
                return o.value(QStringLiteral("id")).toInt(fallback);
            }
            const auto arr = doc.collection(col);
            return arr.isEmpty() ? fallback : arr.first().toObject().value(QStringLiteral("id")).toInt(fallback);
        }

        QString multiphysicsTopologySummary(const MotionOcc::NativeMotionDocument& doc,
                                            const QString& col,
                                            const QJsonObject& row)
        {
            auto entityName = [&](const QString& c, int eid, const QString& emptyText) -> QString {
                if (eid < 0)
                    return emptyText;
                const QJsonObject o = doc.entity(c, eid);
                return o.isEmpty() ? emptyText : o.value(QStringLiteral("name")).toString(emptyText);
            };
            auto nodeName = [&](int nid) {
                return entityName(QStringLiteral("hydraulicNodes"), nid, QStringLiteral("未连接"));
            };

            if (col == QLatin1String("hydraulicNodes"))
            {
                const int nid = row.value(QStringLiteral("id")).toInt(-1);
                const QString ntype = row.value(QStringLiteral("nodeType")).toString(QStringLiteral("Chamber"));
                QStringList peers;
                for (const auto& v : doc.collection(QStringLiteral("hydraulicComponents")))
                {
                    const auto o = v.toObject();
                    if (!o.value(QStringLiteral("enabled")).toBool(true))
                        continue;
                    for (const char* k : {"suctionNodeId", "deliveryNodeId", "portPNodeId", "portTNodeId",
                                          "portANodeId", "portBNodeId", "targetNodeId", "inletNodeId", "outletNodeId"})
                    {
                        if (o.contains(QLatin1String(k)) && o.value(QLatin1String(k)).toInt(-1) == nid)
                        {
                            peers.append(o.value(QStringLiteral("name")).toString());
                            break;
                        }
                    }
                }
                return peers.isEmpty()
                    ? QStringLiteral("二维回路：%1 · 尚未连接元件端口").arg(mpEnumLabel(ntype))
                    : QStringLiteral("二维回路：%1 · 已连接 %2").arg(mpEnumLabel(ntype), peers.join(QStringLiteral("、")));
            }
            if (col == QLatin1String("hydraulicComponents"))
            {
                const QString ctype = row.value(QStringLiteral("componentType")).toString(QStringLiteral("ReliefValve"));
                if (ctype == QLatin1String("PortConnection"))
                {
                    const QString atype = row.value(QStringLiteral("actuatorType")).toString(QStringLiteral("Cylinder"));
                    const QString acol = (atype == QLatin1String("Motor"))
                        ? QStringLiteral("hydraulicMotors")
                        : QStringLiteral("hydraulicCylinders");
                    return QStringLiteral("端口连接：%1 ⇄ %2 · %3口")
                        .arg(nodeName(row.value(QStringLiteral("targetNodeId")).toInt(-1)),
                             entityName(acol, row.value(QStringLiteral("actuatorId")).toInt(-1), QStringLiteral("未选执行器")),
                             row.value(QStringLiteral("actuatorPort")).toString(QStringLiteral("A")));
                }
                if (ctype == QLatin1String("Pump"))
                {
                    return QStringLiteral("二维回路：吸油口 → %1，压油口 → %2")
                        .arg(nodeName(row.value(QStringLiteral("suctionNodeId")).toInt(-1)),
                             nodeName(row.value(QStringLiteral("deliveryNodeId")).toInt(-1)));
                }
                if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
                {
                    return QStringLiteral("二维回路：P → %1，T → %2，A → %3，B → %4")
                        .arg(nodeName(row.value(QStringLiteral("portPNodeId")).toInt(-1)),
                             nodeName(row.value(QStringLiteral("portTNodeId")).toInt(-1)),
                             nodeName(row.value(QStringLiteral("portANodeId")).toInt(-1)),
                             nodeName(row.value(QStringLiteral("portBNodeId")).toInt(-1)));
                }
                if (ctype == QLatin1String("Accumulator"))
                {
                    return QStringLiteral("二维回路：挂载节点 → %1")
                        .arg(nodeName(row.value(QStringLiteral("targetNodeId")).toInt(-1)));
                }
                return QStringLiteral("二维回路：入口 → %1，出口 → %2")
                    .arg(nodeName(row.value(QStringLiteral("inletNodeId")).toInt(-1)),
                         nodeName(row.value(QStringLiteral("outletNodeId")).toInt(-1)));
            }
            if (col == QLatin1String("hydraulicCylinders") || col == QLatin1String("hydraulicMotors"))
            {
                const QString sm = row.value(QStringLiteral("supplyMode")).toString(QStringLiteral("DirectionalValve"));
                if (sm == QLatin1String("ExternalCircuit"))
                {
                    return QStringLiteral("外部回路油口：A口 → %1，B口 → %2")
                        .arg(nodeName(row.value(QStringLiteral("portANodeId")).toInt(-1)),
                             nodeName(row.value(QStringLiteral("portBNodeId")).toInt(-1)));
                }
                return QStringLiteral("当前供油：%1，切换为外部液压回路节点可接入二维液压管网").arg(mpEnumLabel(sm));
            }
            if (col == QLatin1String("powerSupplies"))
            {
                const int sid = row.value(QStringLiteral("id")).toInt(-1);
                QStringList invs;
                for (const auto& v : doc.collection(QStringLiteral("inverters")))
                {
                    const auto o = v.toObject();
                    if (o.value(QStringLiteral("enabled")).toBool(true) && o.value(QStringLiteral("supplyId")).toInt(-1) == sid)
                        invs.append(o.value(QStringLiteral("name")).toString());
                }
                return invs.isEmpty()
                    ? QStringLiteral("直流母线：%1 V · 尚未挂载伺服逆变器").arg(row.value(QStringLiteral("nominalVoltage")).toDouble(270.0), 0, 'g', 4)
                    : QStringLiteral("直流母线：%1 V · 挂载逆变器：%2").arg(row.value(QStringLiteral("nominalVoltage")).toDouble(270.0), 0, 'g', 4).arg(invs.join(QStringLiteral("、")));
            }
            if (col == QLatin1String("inverters"))
            {
                return QStringLiteral("供电电源：%1 · 控制模式：%2")
                    .arg(entityName(QStringLiteral("powerSupplies"), row.value(QStringLiteral("supplyId")).toInt(-1), QStringLiteral("独立母线")),
                         mpEnumLabel(row.value(QStringLiteral("controlMode")).toString(QStringLiteral("SpeedClosedLoop"))));
            }
            if (col == QLatin1String("electricMotors") || col == QLatin1String("ehaActuators") || col == QLatin1String("emaActuators"))
            {
                const QString cm = row.value(QStringLiteral("controlMode")).toString();
                const QString jStr = entityName(QStringLiteral("joints"), row.value(QStringLiteral("targetJointId")).toInt(-1), QStringLiteral("两点铰接安装"));
                if (cm == QLatin1String("ExternalInverter"))
                {
                    return QStringLiteral("电驱回路：逆变器 → %1 · 机械端 → %2")
                        .arg(entityName(QStringLiteral("inverters"), row.value(QStringLiteral("inverterId")).toInt(-1), QStringLiteral("未选逆变器")), jStr);
                }
                return QStringLiteral("机械端：%1 · 本地驱动：%2").arg(jStr, mpEnumLabel(cm));
            }
            return QStringLiteral("点击在二维机电液交互原理图中居中定位并编辑拓扑连线");
        }

        // 表格优先。输入公式时使用多体工作台的变量树、量纲校验和试算。
        bool openExpressionAndTableDialog(QWidget* parent,
                                          QString& inOutExpression,
                                          QJsonArray& inOutTableX,
                                          QJsonArray& inOutTableY,
                                          const QString& unitLabel,
                                          double durationSec,
                                          const std::function<void(MxUi::MxExprBuilderWidget*)>& attach)
        {
            MechMainWindow::mFramelessDialog dlg(MxMotionExt::motionDialogParent(parent));
            dlg.setWindowTitle(QStringLiteral("指令函数与时间采样表"));
            dlg.setObjectName("mxCommandFunctionDialog");
            dlg.resize(594, 506);
            auto* layout = new QVBoxLayout();
            layout->setSpacing(6);

            const QString funcTip = QStringLiteral(
                "当下方采样表至少 2 行且时间严格递增时优先按表插值；清空表格则使用表达式 f(t)，时间 t 单位 s，参考时长 %1 s。")
                .arg(durationSec, 0, 'g', 4);

            auto* exprBuilder = new MxUi::MxExprBuilderWidget(inOutExpression, &dlg, unitLabel.isEmpty()?"1":unitLabel, false);
            attach(exprBuilder);
            exprBuilder->setToolTip(funcTip);
            layout->addWidget(exprBuilder);

            auto* priority=new QLabel(&dlg);
            priority->setObjectName("mxCommandPriority");
            priority->setWordWrap(true);
            layout->addWidget(priority);
            const int nRows = std::max(inOutTableX.size(), inOutTableY.size());
            const QString col0Title = QStringLiteral("时间 t / s");
            const QString col1Title = unitLabel.isEmpty()
                ? QStringLiteral("幅值 / 1")
                : QStringLiteral("幅值 / %1").arg(unitLabel);
            auto* table = new QTableWidget(nRows, 2, &dlg);
            table->setToolTip(funcTip);
            const auto updatePriority=[table,priority] {
                const bool tabulated=table->rowCount()>0;
                priority->setText(tabulated?"输入来源  时间表":"输入来源  指令函数");
                priority->setToolTip(tabulated?"时间表优先。清空表格后，指令函数才会参与计算。":
                    "可引用测量和全局参数，反馈已求得的输出时请指定上一步初值。");
            };
            QObject::connect(table->model(),&QAbstractItemModel::rowsInserted,priority,updatePriority);
            QObject::connect(table->model(),&QAbstractItemModel::rowsRemoved,priority,updatePriority);
            updatePriority();
            table->setHorizontalHeaderLabels({col0Title, col1Title});
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            table->setSelectionBehavior(QAbstractItemView::SelectRows);
            for (int r = 0; r < nRows; ++r)
            {
                table->setItem(r, 0, new QTableWidgetItem(r < inOutTableX.size()
                    ? QString::number(inOutTableX[r].toDouble(), 'g', 14) : QStringLiteral("0")));
                table->setItem(r, 1, new QTableWidgetItem(r < inOutTableY.size()
                    ? QString::number(inOutTableY[r].toDouble(), 'g', 14) : QStringLiteral("0")));
            }
            layout->addWidget(table, 1);

            if (auto* btnRow = MxMotionExt::attachMotionTwoColumnTableTools(
                    table, &dlg, {}, col0Title, col1Title, true))
            {
                auto* btnClear = new QPushButton(QStringLiteral("清空表格"), &dlg);
                btnClear->setToolTip(QStringLiteral("清空采样表全部数据行，恢复使用上方表达式定义"));
                MxMotionExt::styleMotionSecondaryButton(btnClear);
                btnRow->insertWidget(std::max(0, btnRow->count() - 1), btnClear);
                QObject::connect(btnClear, &QPushButton::clicked, &dlg, [table] {
                    table->setRowCount(0);
                });
                layout->addLayout(btnRow);
            }

            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
            MxMotionExt::localizeDialogButtonBox(buttons);
            if (auto* okB = buttons->button(QDialogButtonBox::Ok))
                okB->setToolTip(QStringLiteral("保存时间函数或采样查表配置"));
            if (auto* canB = buttons->button(QDialogButtonBox::Cancel))
                canB->setToolTip(QStringLiteral("取消修改并关闭窗口"));
            layout->addWidget(buttons);
            dlg.setExternalLayout(layout, true);

            QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
                if (table->rowCount() == 1)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        &dlg, QStringLiteral("时间采样表"),
                        QStringLiteral("时间表至少需要 2 行采样点，或点击清空表格使用表达式。"));
                    return;
                }
                QJsonArray tx, ty;
                double lastT = -1.0e300;
                for (int r = 0; r < table->rowCount(); ++r)
                {
                    double vx = NAN, vy = NAN;
                    const auto readCell=[&](int col,const QString& unit,double& result) {
                        if(!table->item(r,col)) return false;
                        const auto text=table->item(r,col)->text();
                        QString why;
                        if(MotionOcc::usesPhysicalInput(text))
                            return MotionOcc::parsePhysicalValue(text,unit.isEmpty()?"1":unit,result,why);
                        return MxMotionExt::evalMotionCalcText(text,result);
                    };
                    const bool okX=readCell(0,"s",vx),okY=readCell(1,unitLabel,vy);
                    if (!okX || !okY || !std::isfinite(vx) || !std::isfinite(vy))
                    {
                        MechMainWindow::mFramelessMessageBox::warning(
                            &dlg, QStringLiteral("时间采样表"),
                            QStringLiteral("第 %1 行包含无效数值或表达式。").arg(r + 1));
                        return;
                    }
                    if (r > 0 && vx <= lastT)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(
                            &dlg, QStringLiteral("时间采样表"),
                            QStringLiteral("时间列必须严格递增 · 第 %1 行。").arg(r + 1));
                        return;
                    }
                    lastT = vx;
                    tx.append(vx);
                    ty.append(vy);
                }
                const QString exprTxt = exprBuilder->expression().trimmed();
                if(tx.isEmpty() && MotionOcc::usesPhysicalInput(exprTxt) && !exprBuilder->isValidSyntax()) {
                    MechMainWindow::mFramelessMessageBox::warning(&dlg,"指令函数","请修正函数中标出的变量、量纲或表达式错误。");
                    return;
                }
                inOutExpression = exprTxt.isEmpty() ? QStringLiteral("0") : exprTxt;
                inOutTableX = tx;
                inOutTableY = ty;
                dlg.accept();
            });
            return dlg.exec() == QDialog::Accepted;
        }
    } // namespace

    // =========================================================================
    // 1. 1:1 复刻原版 MotionExtendedPanels.cpp::createDefaultExtendedEntity 默认数据模型
    // =========================================================================
    QJsonObject MxMotionWorkbench::buildDefaultMultiphysicsOrExtendedEntity(const QString& collection,
                                                                            const QString& subType) const
    {
        const int key = MxMotionCore::MxNextMotionBridge::allocateEntityId(m_motionDoc, collection);
        const int body = firstDocEntityId(m_motionDoc, QStringLiteral("bodies"), -1, false);
        const int movable = firstDocEntityId(m_motionDoc, QStringLiteral("bodies"), body, true);
        const int joint = firstDocEntityId(m_motionDoc, QStringLiteral("joints"), -1, false);

        QJsonObject row{
            {QStringLiteral("id"), key},
            {QStringLiteral("name"), QStringLiteral("%1-%2").arg(mpCollectionLabel(collection)).arg(key + 1)},
            {QStringLiteral("enabled"), true}
        };
        auto merge = [&](const QJsonObject& values) {
            for (auto it = values.begin(); it != values.end(); ++it)
                row.insert(it.key(), it.value());
        };
        const QJsonObject pair{
            {QStringLiteral("bodyIId"), movable},
            {QStringLiteral("bodyJId"), -1},
            {QStringLiteral("localI"), makeVec3Json(0, 0, 0)},
            {QStringLiteral("localJ"), makeVec3Json(0, 0, -100)}
        };

        if (collection == QLatin1String("controlInputs"))
        {
            const QString inType = subType.isEmpty() ? QStringLiteral("Constant") : subType;
            row[QStringLiteral("name")] = QStringLiteral("控制输入_%1").arg(key + 1);
            merge({
                {QStringLiteral("inputType"), inType},
                {QStringLiteral("polyCoeffs"), QJsonArray{0.0}},
                {QStringLiteral("timeStart"), 0.0},
                {QStringLiteral("timeEnd"), 1.0}
            });
        }
        else if (collection == QLatin1String("bodyDrives"))
        {
            const QString mode = subType.isEmpty() ? QStringLiteral("LinearPosition") : subType;
            merge({
                {QStringLiteral("bodyDriveMode"), mode},
                {QStringLiteral("targetBodyId"), movable},
                {QStringLiteral("referenceBodyId"), -1},
                {QStringLiteral("origin"), makeVec3Json(0, 0, 0)}
            });
            const bool pose = (mode == QLatin1String("Pose"));
            if (pose)
                row.insert(QStringLiteral("frameAngles"), makeVec3Json(0, 0, 0));
            else
            {
                row.insert(QStringLiteral("guide"), true);
                row.insert(QStringLiteral("axis"), mode.startsWith(QLatin1String("Rotation"))
                    ? makeVec3Json(0, 0, 1) : makeVec3Json(1, 0, 0));
            }
            QJsonObject channels;
            const QString axes = pose ? QStringLiteral("XYZABC") : QStringLiteral("X");
            for (QChar c : axes)
                channels.insert(QString(c), QJsonObject{{QStringLiteral("expression"), QStringLiteral("0")},
                                                        {QStringLiteral("driveTableX"), QJsonArray{}},
                                                        {QStringLiteral("driveTableY"), QJsonArray{}}});
            row.insert(QStringLiteral("channels"), channels);
        }
        else if (collection == QLatin1String("tensionCables"))
        {
            merge(pair);
            merge({{QStringLiteral("preloadMode"), QStringLiteral("FreeLength")},
                   {QStringLiteral("freeLength"), 100.0},
                   {QStringLiteral("preloadForce"), 20.0},
                   {QStringLiteral("initialSlack"), 0.0},
                   {QStringLiteral("stiffness"), 10.0},
                   {QStringLiteral("damping"), 0.1},
                   {QStringLiteral("engagementWidth"), 0.1}});
        }
        else if (collection == QLatin1String("flexibleCables"))
        {
            // 两个视口后端共用安装方向、初始拱形、截面与夹持默认值。
            merge(MotionOcc::newCableGeometry(collection,movable));
        }
        else if (collection == QLatin1String("pulleyCables"))
        {
            merge(pair);
            merge({
                {QStringLiteral("tensionMode"), QStringLiteral("CapstanFriction")},
                {QStringLiteral("preloadMode"), QStringLiteral("PreloadForce")},
                {QStringLiteral("freeLength"), 120.0},
                {QStringLiteral("preloadForce"), 25.0},
                {QStringLiteral("initialSlack"), 0.0},
                {QStringLiteral("stiffness"), 500.0},
                {QStringLiteral("damping"), 1.0},
                {QStringLiteral("engagementWidth"), 0.1},
                {QStringLiteral("visualDiameter"), 4.0},
                {QStringLiteral("pulleys"), QJsonArray{
                    QJsonObject{
                        {QStringLiteral("bodyId"), -1},
                        {QStringLiteral("center"), makeVec3Json(50, 0, 40)},
                        {QStringLiteral("axis"), makeVec3Json(0, 1, 0)},
                        {QStringLiteral("radius"), 12.0},
                        {QStringLiteral("wrapSide"), 1},
                        {QStringLiteral("frictionCoeff"), 0.12}
                    }
                }}
            });
        }
        else if (collection == QLatin1String("softStops"))
        {
            merge(pair);
            merge({
                {QStringLiteral("direction"), makeVec3Json(0, 0, 1)},
                {QStringLiteral("directionMode"), 1},
                {QStringLiteral("side"), 1},
                {QStringLiteral("stopPosition"), 110.0},
                {QStringLiteral("stiffness"), 100.0},
                {QStringLiteral("exponent"), 1.0},
                {QStringLiteral("damping"), 1.0},
                {QStringLiteral("dampingDepth"), 0.1},
                {QStringLiteral("hasTable"), false},
                {QStringLiteral("tableX"), QJsonArray{}},
                {QStringLiteral("tableY"), QJsonArray{}}
            });
        }
        else if (collection == QLatin1String("hydraulicCylinders"))
        {
            int linearJoint = -1;
            for (const auto& item : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value(QStringLiteral("jointType")).toString();
                if (jt == QLatin1String("Translational") || jt == QLatin1String("Cylindrical"))
                {
                    linearJoint = cand.value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
            merge({
                {QStringLiteral("mountMode"), linearJoint >= 0 ? QStringLiteral("Joint") : QStringLiteral("Points")},
                {QStringLiteral("targetJointId"), linearJoint >= 0 ? linearJoint : joint},
                {QStringLiteral("bodyIId"), movable},
                {QStringLiteral("bodyJId"), -1},
                {QStringLiteral("localI"), makeVec3Json(0, 0, 200)},
                {QStringLiteral("localJ"), makeVec3Json(0, 0, 0)},
                {QStringLiteral("pistonDiameter"), 80.0},
                {QStringLiteral("rodDiameter"), 45.0},
                {QStringLiteral("stroke"), 400.0},
                {QStringLiteral("initialStroke"), 200.0},
                {QStringLiteral("deadVolumeA"), 50000.0},
                {QStringLiteral("deadVolumeB"), 50000.0},
                {QStringLiteral("viscousFriction"), 1.0},
                {QStringLiteral("internalLeakage"), 0.0},
                {QStringLiteral("supplyMode"), QStringLiteral("DirectionalValve")},
                {QStringLiteral("portANodeId"), -1},
                {QStringLiteral("portBNodeId"), -1},
                {QStringLiteral("ratedFlowLpm"), 40.0},
                {QStringLiteral("ratedPressureDrop"), 3.5},
                {QStringLiteral("commandExpression"), QStringLiteral("0")},
                {QStringLiteral("commandTableX"), QJsonArray{}},
                {QStringLiteral("commandTableY"), QJsonArray{}},
                {QStringLiteral("initialPressureA"), 1.0},
                {QStringLiteral("initialPressureB"), 1.0}
            });
        }
        else if (collection == QLatin1String("hydraulicMotors"))
        {
            int rotaryJoint = joint;
            for (const auto& item : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value(QStringLiteral("jointType")).toString();
                if (jt == QLatin1String("Revolute") || jt == QLatin1String("Cylindrical"))
                {
                    rotaryJoint = cand.value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
            merge({
                {QStringLiteral("targetJointId"), rotaryJoint},
                {QStringLiteral("displacementCcRev"), 50.0},
                {QStringLiteral("mechanicalEfficiency"), 0.95},
                {QStringLiteral("chamberVolumeA"), 50000.0},
                {QStringLiteral("chamberVolumeB"), 50000.0},
                {QStringLiteral("viscousDamping"), 100.0},
                {QStringLiteral("internalLeakage"), 0.0},
                {QStringLiteral("supplyMode"), QStringLiteral("DirectionalValve")},
                {QStringLiteral("portANodeId"), -1},
                {QStringLiteral("portBNodeId"), -1},
                {QStringLiteral("ratedFlowLpm"), 40.0},
                {QStringLiteral("ratedPressureDrop"), 3.5},
                {QStringLiteral("commandExpression"), QStringLiteral("0")},
                {QStringLiteral("commandTableX"), QJsonArray{}},
                {QStringLiteral("commandTableY"), QJsonArray{}},
                {QStringLiteral("initialPressureA"), 1.0},
                {QStringLiteral("initialPressureB"), 1.0}
            });
        }
        else if (collection == QLatin1String("hydraulicNodes"))
        {
            const QString ntype = subType.isEmpty() ? QStringLiteral("Chamber") : subType;
            const auto fluid = m_motionDoc.root.value(QStringLiteral("motionData")).toObject()
                                   .value(QStringLiteral("hydraulicFluid")).toObject();
            row.insert(QStringLiteral("name"), QStringLiteral("%1-%2").arg(mpEnumLabel(ntype)).arg(key + 1));
            row.insert(QStringLiteral("nodeType"), ntype);
            if (ntype == QLatin1String("Tank"))
                row.insert(QStringLiteral("pressureMPa"), fluid.value(QStringLiteral("tankPressure")).toDouble(0.1));
            else if (ntype == QLatin1String("PressureSource"))
            {
                const double ps = fluid.value(QStringLiteral("supplyPressure")).toDouble(21.0);
                merge({{QStringLiteral("pressureMPa"), ps},
                       {QStringLiteral("pressureExpression"), QString::number(ps, 'g', 12)},
                       {QStringLiteral("pressureTableX"), QJsonArray{}},
                       {QStringLiteral("pressureTableY"), QJsonArray{}}});
            }
            else
            {
                merge({{QStringLiteral("volumeMl"), 100.0}, {QStringLiteral("initialPressureMPa"), 1.0}});
            }
        }
        else if (collection == QLatin1String("hydraulicComponents"))
        {
            const QString ctype = subType.isEmpty() ? QStringLiteral("ReliefValve") : subType;
            row.insert(QStringLiteral("name"), QStringLiteral("%1-%2").arg(mpEnumLabel(ctype)).arg(key + 1));
            int tankNode = -1, supplyNode = -1;
            const int firstNode = firstDocEntityId(m_motionDoc, QStringLiteral("hydraulicNodes"), -1);
            for (const auto& item : m_motionDoc.collection(QStringLiteral("hydraulicNodes")))
            {
                const auto n = item.toObject();
                const QString nt = n.value(QStringLiteral("nodeType")).toString();
                if (nt == QLatin1String("Tank") && tankNode < 0)
                    tankNode = n.value(QStringLiteral("id")).toInt(-1);
                if ((nt == QLatin1String("PressureSource") || nt == QLatin1String("Chamber")) && supplyNode < 0)
                    supplyNode = n.value(QStringLiteral("id")).toInt(-1);
            }
            merge({{QStringLiteral("componentType"), ctype},
                   {QStringLiteral("commandTableX"), QJsonArray{}},
                   {QStringLiteral("commandTableY"), QJsonArray{}}});
            if (ctype == QLatin1String("Pump"))
                merge({{QStringLiteral("suctionNodeId"), tankNode >= 0 ? tankNode : firstNode},
                       {QStringLiteral("deliveryNodeId"), supplyNode >= 0 ? supplyNode : -1},
                       {QStringLiteral("displacementCcRev"), 25.0}, {QStringLiteral("speedExpression"), QStringLiteral("1500")},
                       {QStringLiteral("volumetricEfficiency"), 0.95}, {QStringLiteral("mechanicalEfficiency"), 0.90},
                       {QStringLiteral("ratedPressureMPa"), 21.0}});
            else if (ctype == QLatin1String("FlowSource"))
                merge({{QStringLiteral("inletNodeId"), tankNode >= 0 ? tankNode : firstNode},
                       {QStringLiteral("outletNodeId"), supplyNode >= 0 ? supplyNode : -1},
                       {QStringLiteral("flowExpression"), QStringLiteral("20")}});
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
                merge({{QStringLiteral("portPNodeId"), supplyNode >= 0 ? supplyNode : firstNode},
                       {QStringLiteral("portTNodeId"), tankNode >= 0 ? tankNode : -1},
                       {QStringLiteral("portANodeId"), -1}, {QStringLiteral("portBNodeId"), -1},
                       {QStringLiteral("ratedFlowLpm"), 40.0}, {QStringLiteral("ratedPressureDropMPa"), 3.5},
                       {QStringLiteral("centerMode"), QStringLiteral("ClosedCenter")},
                       {QStringLiteral("responseTimeMs"), ctype == QLatin1String("ServoValve") ? 15.0 : 0.0},
                       {QStringLiteral("underlap"), 0.0}, {QStringLiteral("commandExpression"), QStringLiteral("0")}});
            else if (ctype == QLatin1String("ReliefValve"))
                merge({{QStringLiteral("inletNodeId"), supplyNode >= 0 ? supplyNode : firstNode},
                       {QStringLiteral("outletNodeId"), tankNode >= 0 ? tankNode : -1},
                       {QStringLiteral("crackingPressureMPa"), 21.0}, {QStringLiteral("pressureOverrideMPa"), 1.0},
                       {QStringLiteral("ratedFlowLpm"), 60.0}});
            else if (ctype == QLatin1String("PressureReducingValve"))
                merge({{QStringLiteral("inletNodeId"), supplyNode >= 0 ? supplyNode : firstNode},
                       {QStringLiteral("outletNodeId"), -1}, {QStringLiteral("regulatedPressureMPa"), 10.0},
                       {QStringLiteral("pressureBandMPa"), 0.5}, {QStringLiteral("ratedFlowLpm"), 50.0},
                       {QStringLiteral("ratedPressureDropMPa"), 1.0}});
            else if (ctype == QLatin1String("SequenceValve"))
                merge({{QStringLiteral("inletNodeId"), supplyNode >= 0 ? supplyNode : firstNode},
                       {QStringLiteral("outletNodeId"), -1}, {QStringLiteral("sequencePressureMPa"), 15.0},
                       {QStringLiteral("pressureBandMPa"), 0.5}, {QStringLiteral("ratedFlowLpm"), 50.0},
                       {QStringLiteral("ratedPressureDropMPa"), 1.0}});
            else if (ctype == QLatin1String("CheckValve"))
                merge({{QStringLiteral("inletNodeId"), firstNode}, {QStringLiteral("outletNodeId"), -1},
                       {QStringLiteral("crackingPressureMPa"), 0.05}, {QStringLiteral("ratedFlowLpm"), 60.0},
                       {QStringLiteral("ratedPressureDropMPa"), 0.5}});
            else if (ctype == QLatin1String("ThrottleValve"))
                merge({{QStringLiteral("inletNodeId"), firstNode}, {QStringLiteral("outletNodeId"), -1},
                       {QStringLiteral("ratedFlowLpm"), 40.0}, {QStringLiteral("ratedPressureDropMPa"), 1.0},
                       {QStringLiteral("commandExpression"), QStringLiteral("1")}});
            else if (ctype == QLatin1String("Pipe"))
                merge({{QStringLiteral("inletNodeId"), firstNode}, {QStringLiteral("outletNodeId"), -1},
                       {QStringLiteral("lengthMm"), 1000.0}, {QStringLiteral("diameterMm"), 12.0},
                       {QStringLiteral("localLossCoeff"), 0.5}});
            else if (ctype == QLatin1String("Filter"))
                merge({{QStringLiteral("inletNodeId"), firstNode}, {QStringLiteral("outletNodeId"), -1},
                       {QStringLiteral("ratedFlowLpm"), 80.0}, {QStringLiteral("cleanPressureDropMPa"), 0.15},
                       {QStringLiteral("foulingFactor"), 1.0}});
            else if (ctype == QLatin1String("Accumulator"))
                merge({{QStringLiteral("targetNodeId"), supplyNode >= 0 ? supplyNode : firstNode},
                       {QStringLiteral("prechargePressureMPa"), 10.0}, {QStringLiteral("gasVolumeL"), 1.0},
                       {QStringLiteral("polytropicGamma"), 1.3}});
            else if (ctype == QLatin1String("PortConnection"))
            {
                const int firstCyl = firstDocEntityId(m_motionDoc, QStringLiteral("hydraulicCylinders"), -1);
                const int firstMot = firstDocEntityId(m_motionDoc, QStringLiteral("hydraulicMotors"), -1);
                const bool useMotor = (firstCyl < 0 && firstMot >= 0);
                merge({{QStringLiteral("targetNodeId"), firstNode},
                       {QStringLiteral("actuatorType"), useMotor ? QStringLiteral("Motor") : QStringLiteral("Cylinder")},
                       {QStringLiteral("actuatorId"), useMotor ? firstMot : firstCyl},
                       {QStringLiteral("actuatorPort"), QStringLiteral("A")},
                       {QStringLiteral("conductanceLpm"), 200.0}});
            }
        }
        else if (collection == QLatin1String("powerSupplies"))
        {
            merge({{QStringLiteral("nominalVoltage"), 270.0}, {QStringLiteral("voltageExpression"), QStringLiteral("270")},
                   {QStringLiteral("voltageTableX"), QJsonArray{}}, {QStringLiteral("voltageTableY"), QJsonArray{}},
                   {QStringLiteral("internalResistance"), 0.05}, {QStringLiteral("capacitanceMf"), 4.7},
                   {QStringLiteral("maxCurrent"), 120.0}, {QStringLiteral("chopperVoltage"), 310.0},
                   {QStringLiteral("chopperResistance"), 8.0}});
        }
        else if (collection == QLatin1String("inverters"))
        {
            merge({{QStringLiteral("supplyId"), firstDocEntityId(m_motionDoc, QStringLiteral("powerSupplies"), -1)},
                   {QStringLiteral("nominalBusVoltage"), 270.0}, {QStringLiteral("controlMode"), QStringLiteral("SpeedClosedLoop")},
                   {QStringLiteral("efficiency"), 0.96}, {QStringLiteral("maxCurrent"), 60.0},
                   {QStringLiteral("kpPosition"), 8.0}, {QStringLiteral("kpSpeed"), 0.30},
                   {QStringLiteral("kiSpeed"), 2.5}, {QStringLiteral("kpCurrent"), 5.0},
                   {QStringLiteral("commandExpression"), QStringLiteral("0")},
                   {QStringLiteral("commandTableX"), QJsonArray{}}, {QStringLiteral("commandTableY"), QJsonArray{}}});
        }
        else if (collection == QLatin1String("electricMotors"))
        {
            int rotaryJoint = joint;
            for (const auto& item : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value(QStringLiteral("jointType")).toString();
                if (jt == QLatin1String("Revolute") || jt == QLatin1String("Cylindrical"))
                {
                    rotaryJoint = cand.value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
            merge({{QStringLiteral("targetJointId"), rotaryJoint},
                   {QStringLiteral("resistance"), 0.45}, {QStringLiteral("inductanceMh"), 3.0},
                   {QStringLiteral("torqueConstant"), 0.85}, {QStringLiteral("backEmfConstant"), 0.85},
                   {QStringLiteral("gearRatio"), 1.0}, {QStringLiteral("gearEfficiency"), 0.96},
                   {QStringLiteral("viscousDamping"), 10.0}, {QStringLiteral("busVoltage"), 48.0},
                   {QStringLiteral("maxCurrent"), 60.0}, {QStringLiteral("controlMode"), QStringLiteral("SpeedClosedLoop")},
                   {QStringLiteral("inverterId"), -1}, {QStringLiteral("kpPosition"), 8.0},
                   {QStringLiteral("kpSpeed"), 0.25}, {QStringLiteral("kiSpeed"), 2.5},
                   {QStringLiteral("kpCurrent"), 6.0}, {QStringLiteral("commandExpression"), QStringLiteral("0")},
                   {QStringLiteral("commandTableX"), QJsonArray{}}, {QStringLiteral("commandTableY"), QJsonArray{}}});
        }
        else if (collection == QLatin1String("ehaActuators") || collection == QLatin1String("emaActuators"))
        {
            int transJoint = joint;
            for (const auto& item : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value(QStringLiteral("jointType")).toString();
                if (jt == QLatin1String("Translational") || jt == QLatin1String("Cylindrical"))
                {
                    transJoint = cand.value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
            merge(pair);
            row.insert(QStringLiteral("localJ"), makeVec3Json(0, 0, -200));
            merge({{QStringLiteral("mountMode"), QStringLiteral("Points")},
                   {QStringLiteral("targetJointId"), transJoint},
                   {QStringLiteral("stroke"), 300.0}, {QStringLiteral("initialStroke"), 150.0},
                   {QStringLiteral("busVoltage"), 270.0}, {QStringLiteral("viscousFriction"), 2.5},
                   {QStringLiteral("controlMode"), QStringLiteral("PositionServo")},
                   {QStringLiteral("inverterId"), -1},
                   {QStringLiteral("commandExpression"), QStringLiteral("150")},
                   {QStringLiteral("commandTableX"), QJsonArray{}}, {QStringLiteral("commandTableY"), QJsonArray{}}});
            if (collection == QLatin1String("ehaActuators"))
            {
                merge({{QStringLiteral("pistonDiameter"), 70.0}, {QStringLiteral("rodDiameter"), 40.0},
                       {QStringLiteral("deadVolume"), 50000.0}, {QStringLiteral("pumpDisplacementCcRev"), 4.5},
                       {QStringLiteral("boostPressureMPa"), 1.5}, {QStringLiteral("maxReliefPressureMPa"), 28.0},
                       {QStringLiteral("internalLeakage"), 0.02}, {QStringLiteral("pumpEfficiency"), 0.92},
                       {QStringLiteral("resistance"), 0.35}, {QStringLiteral("torqueConstant"), 0.55},
                       {QStringLiteral("backEmfConstant"), 0.55}, {QStringLiteral("rotorInertia"), 800.0},
                       {QStringLiteral("maxCurrent"), 55.0}, {QStringLiteral("kpPosition"), 60.0},
                       {QStringLiteral("kpSpeed"), 0.25}, {QStringLiteral("kiSpeed"), 3.0},
                       {QStringLiteral("kpCurrent"), 5.0}});
            }
            else
            {
                merge({{QStringLiteral("screwLead"), 10.0}, {QStringLiteral("gearRatio"), 2.0},
                       {QStringLiteral("mechanicalEfficiency"), 0.90}, {QStringLiteral("resistance"), 0.40},
                       {QStringLiteral("inductanceMh"), 2.5}, {QStringLiteral("torqueConstant"), 0.65},
                       {QStringLiteral("backEmfConstant"), 0.65}, {QStringLiteral("maxCurrent"), 45.0},
                       {QStringLiteral("kpPosition"), 12.0}, {QStringLiteral("kpSpeed"), 0.35},
                       {QStringLiteral("kiSpeed"), 2.0}, {QStringLiteral("kpCurrent"), 5.0}});
            }
        }
        return row;
    }

    // =========================================================================
    // 2. 1:1 复刻原版 MotionExtendedPanels.cpp 机电液元件即时生效参数面板
    //    （独立“回路联动”与“基本信息”折叠区、子类型无损合并、跨回路三维关联高亮）
    // =========================================================================
    void MxMotionWorkbench::openMultiphysicsEntityPanel(const QString& collection, int id)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(collection, id);
        if (row.isEmpty())
            return;

        // 补齐缺失字段，确保历史工程或新建对象具备完整参数默认值
        const QJsonObject defaults = buildDefaultMultiphysicsOrExtendedEntity(
            collection,
            collection == QLatin1String("hydraulicNodes") ? row.value(QStringLiteral("nodeType")).toString()
            : (collection == QLatin1String("hydraulicComponents") ? row.value(QStringLiteral("componentType")).toString() : QString()));
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
        {
            if (!row.contains(it.key()))
                row.insert(it.key(), it.value());
        }
        MotionOcc::completeNativeTypedRecord(row, collection, m_motionDoc);

        panelHost->unEditInfoWindow();
        m_activeEditCollection = collection;
        m_activeEditEntityId = id;
        enterPreProcessingViewportMode();

        static const QMap<QString, QString> kMpTitles{
            {QStringLiteral("hydraulicCylinders"),  QStringLiteral("液压缸参数设置")},
            {QStringLiteral("hydraulicMotors"),     QStringLiteral("液压马达参数设置")},
            {QStringLiteral("hydraulicNodes"),      QStringLiteral("液压油源与容腔节点")},
            {QStringLiteral("hydraulicComponents"), QStringLiteral("液压泵 / 阀 / 管路元件")},
            {QStringLiteral("electricMotors"),      QStringLiteral("永磁同步伺服电机")},
            {QStringLiteral("powerSupplies"),       QStringLiteral("直流母线电源")},
            {QStringLiteral("inverters"),           QStringLiteral("三相伺服逆变器")},
            {QStringLiteral("ehaActuators"),        QStringLiteral("电液集成作动器 EHA")},
            {QStringLiteral("emaActuators"),        QStringLiteral("机电集成作动器 EMA")}
        };

        auto* panel = new MxUi::MxActionPanelFrame(
            kMpTitles.value(collection, QStringLiteral("机电液元件参数")), false);
        panel->setObjectName(QStringLiteral("mMotionMultiphysicsPanel_") + collection);
        panel->setCommitBarVisible(false);

        using FieldReader = std::function<QJsonValue()>;
        auto readers    = std::make_shared<QMap<QString, FieldReader>>();
        auto savedRow   = std::make_shared<QJsonObject>(row);
        auto commitLive = std::make_shared<std::function<void()>>();

        auto addSec = [&](const QString& title) {
            auto* sec = new MechMainWindow::FoldSection(title, panel->bodyWidget());
            panel->addSection(sec);
            return sec;
        };

        // --- 分组 1：回路联动（仅机电液回路集合显示） ---
        QPushButton* btnLocateSchem = nullptr;
        if (isMultiphysicsCircuitCollection(collection))
        {
            auto* locSec = addSec(QStringLiteral("回路联动"));
            btnLocateSchem = new QPushButton(iconRes("Motion/mp_schematic.svg"),
                                             QStringLiteral("在回路原理图中定位"), locSec);
            btnLocateSchem->setObjectName(QStringLiteral("mxMpLocateInSchematicBtn"));
            MxMotionExt::styleMotionSecondaryButton(btnLocateSchem);
            locSec->addRow(btnLocateSchem);
            connect(btnLocateSchem, &QPushButton::clicked, panel, [this, collection, id] {
                locateInMultiphysicsSchematic(collection, id);
            });
        }

        // --- 分组 2：基本信息（名称统一在模型树中维护，JSON 原名保持不变） ---
        auto* basicSec = addSec(QStringLiteral("基本信息"));
        auto* chkEnabled = new QCheckBox(QStringLiteral("参与求解计算"), basicSec);
        chkEnabled->setChecked(row.value(QStringLiteral("enabled")).toBool(true));
        basicSec->addRow(chkEnabled);
        readers->insert(QStringLiteral("enabled"), [chkEnabled] { return chkEnabled->isChecked(); });
        connect(chkEnabled, &QCheckBox::toggled, panel, [commitLive](bool) {
            if (*commitLive) (*commitLive)();
        });

        // --- 通用字段构建辅助闭包（全部即时写回） ---
        auto addCalcField = [&](MechMainWindow::FoldSection* sec,
                                const QString& key,
                                const QString& labelText,
                                const QString& unitStr = QString(),
                                bool positive = false) -> MxFunctions::mCalcLineEdit* {
            const double initVal = row.value(key).toDouble(0.0);
            auto* edit = makeCalcEdit(initVal, unitStr, positive, sec);
            edit->setObjectName(QStringLiteral("mxMpField_") + key);
            sec->addRow(new PanelLabel(labelText), edit);
            readers->insert(key, [edit] { return edit->value(); });
            connect(edit, &QLineEdit::editingFinished, panel, [commitLive] {
                if (*commitLive) (*commitLive)();
            });
            return edit;
        };

        auto addEnumCombo = [&](MechMainWindow::FoldSection* sec,
                                const QString& key,
                                const QString& labelText) -> QComboBox* {
            auto* cmb = new QComboBox(sec);
            cmb->setObjectName(QStringLiteral("mxMpCombo_") + key);
            for (const auto& pr : enumChoicesForKey(collection, key))
                cmb->addItem(pr.first, pr.second);
            const QString curVal = row.value(key).toString();
            int idx = cmb->findData(curVal);
            if (idx < 0 && !curVal.isEmpty())
            {
                cmb->addItem(mpEnumLabel(curVal), curVal);
                idx = cmb->count() - 1;
            }
            if (idx >= 0) cmb->setCurrentIndex(idx);
            sec->addRow(new PanelLabel(labelText), cmb);
            readers->insert(key, [cmb] { return cmb->currentData().toString(); });
            connect(cmb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [commitLive](int) {
                if (*commitLive) (*commitLive)();
            });
            return cmb;
        };

        // 子类型下拉框：仅对缺失键补齐新子类型默认值，完整保留 id / name / enabled / schemX / schemY 与共享油口连接
        auto addSubTypeCombo = [&](MechMainWindow::FoldSection* sec,
                                   const QString& key,
                                   const QString& labelText) -> QComboBox* {
            auto* cmb = new QComboBox(sec);
            cmb->setObjectName(QStringLiteral("mxMpSubTypeCombo_") + key);
            for (const auto& pr : enumChoicesForKey(collection, key))
                cmb->addItem(pr.first, pr.second);
            const int idx = cmb->findData(row.value(key).toString());
            if (idx >= 0) cmb->setCurrentIndex(idx);
            sec->addRow(new PanelLabel(labelText), cmb);
            connect(cmb, qOverload<int>(&QComboBox::currentIndexChanged), panel,
                    [this, collection, id, key, cmb, savedRow, readers](int) {
                const QString nextSub = cmb->currentData().toString();
                if (nextSub.isEmpty() || nextSub == savedRow->value(key).toString())
                    return;

                QJsonObject merged = m_motionDoc.entity(collection, id);
                if (merged.isEmpty())
                    merged = *savedRow;
                for (auto rit = readers->begin(); rit != readers->end(); ++rit)
                {
                    if (rit.key() == key)
                        continue;
                    try { merged.insert(rit.key(), rit.value()()); }
                    catch (...) {}
                }

                const QJsonObject subDefaults = buildDefaultMultiphysicsOrExtendedEntity(collection, nextSub);
                for (auto dit = subDefaults.begin(); dit != subDefaults.end(); ++dit)
                {
                    if (dit.key() == QLatin1String("id") || dit.key() == QLatin1String("name") ||
                        dit.key() == QLatin1String("enabled") || dit.key() == key)
                        continue;
                    if (!merged.contains(dit.key()))
                        merged.insert(dit.key(), dit.value());
                }

                if (collection == QLatin1String("hydraulicComponents"))
                {
                    if (nextSub == QLatin1String("ServoValve") &&
                        merged.value(QStringLiteral("responseTimeMs")).toDouble(0.0) <= 0.0)
                    {
                        merged[QStringLiteral("responseTimeMs")] = 15.0;
                    }
                    if (nextSub == QLatin1String("CheckValve"))
                    {
                        const double crack = merged.value(QStringLiteral("crackingPressureMPa")).toDouble(0.05);
                        const double dp    = merged.value(QStringLiteral("ratedPressureDropMPa")).toDouble(0.5);
                        if (dp <= crack)
                        {
                            merged[QStringLiteral("crackingPressureMPa")]  = 0.05;
                            merged[QStringLiteral("ratedPressureDropMPa")] = std::max(0.5, dp);
                        }
                    }
                }

                merged[QStringLiteral("id")] = id;
                merged[key] = nextSub;
                *savedRow = merged;
                upsertMotionEntityLive(collection, merged, QStringLiteral("切换元件子类型"));
                QTimer::singleShot(0, this, [this, collection, id] {
                    openMultiphysicsEntityPanel(collection, id);
                });
            });
            return cmb;
        };

        auto addRefCombo = [&](MechMainWindow::FoldSection* sec,
                               const QString& key,
                               const QString& refCollection,
                               const QString& labelText,
                               const QString& noneLabel = QStringLiteral("大地")) -> QComboBox* {
            const int curId = row.value(key).toInt(-1);
            if (refCollection == QLatin1String("bodies"))
            {
                const bool allowGround = (key == QLatin1String("bodyJId") || key == QLatin1String("referenceBodyId"));
                const BodyPickerRole bRole = allowGround ? BodyPickerRole::BaseSecondary : BodyPickerRole::ActionPrimary;
                auto* bodyPicker = new MxMotionBodyPickerWidget(
                    this, bRole, allowGround ? noneLabel : QStringLiteral("未选择"), curId, false, sec);
                bodyPicker->setComboObjectName(QStringLiteral("mxMpRef_") + key);
                sec->addRow(new PanelLabel(labelText), bodyPicker);
                readers->insert(key, [bodyPicker] { return bodyPicker->bodyId(-1); });
                connect(bodyPicker, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [commitLive](int) {
                    if (*commitLive) (*commitLive)();
                });
                return bodyPicker->comboBox();
            }

            auto* cmb = new QComboBox(sec);
            cmb->setObjectName(QStringLiteral("mxMpRef_") + key);
            cmb->addItem(noneLabel, -1);
            for (const auto& v : m_motionDoc.collection(refCollection))
            {
                const auto o = v.toObject();
                cmb->addItem(o.value(QStringLiteral("name")).toString(), o.value(QStringLiteral("id")).toInt(-1));
            }
            int idx = cmb->findData(curId);
            if (idx < 0 && curId >= 0)
            {
                cmb->addItem(QStringLiteral("缺失引用"), curId);
                idx = cmb->count() - 1;
            }
            cmb->setCurrentIndex(idx >= 0 ? idx : 0);
            sec->addRow(new PanelLabel(labelText), cmb);
            readers->insert(key, [cmb] { return comboInt(cmb, -1); });
            connect(cmb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [commitLive](int) {
                if (*commitLive) (*commitLive)();
            });
            return cmb;
        };

        MxUi::MxPointPickerWidget* firstMpPointPicker = nullptr;
        auto addPointPicker = [&](MechMainWindow::FoldSection* sec,
                                  const QString& key,
                                  const QString& groupTitle,
                                  QComboBox* pairedBodyCombo = nullptr) -> MxUi::MxPointPickerWidget* {
            auto* picker = new MxUi::MxPointPickerWidget(groupTitle, QStringLiteral("模型拾取"), sec);
            picker->setCoordinate(readVec3Json(row.value(key)));
            sec->addRow(picker);
            readers->insert(key, [picker] { return makeVec3Json(picker->coordinate()); });
            connect(picker, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [commitLive](const QVector3D&) {
                if (*commitLive) (*commitLive)();
            });
            if (pairedBodyCombo)
            {
                connect(picker, &MxUi::MxPointPickerWidget::pointPicked, panel,
                        [this, picker, pairedBodyCombo, commitLive](const MxGeo::SmartPickHit& hit, const QVector3D& worldPt) {
                    int targetBid = comboInt(pairedBodyCombo, -1);
                    if (m_host.assemblyDoc)
                    {
                        const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                            *m_host.assemblyDoc, m_motionDoc, hit);
                        if (seed.valid && seed.bodyId >= 0)
                        {
                            targetBid = seed.bodyId;
                            const int idx = pairedBodyCombo->findData(targetBid);
                            if (idx >= 0) pairedBodyCombo->setCurrentIndex(idx);
                        }
                    }
                    // 作动器初始化使用装配坐标，不在拾取时扣除质心两次。
                    picker->setCoordinate(worldPt);
                    if (*commitLive) (*commitLive)();
                });
            }
            if (!firstMpPointPicker)
                firstMpPointPicker = picker;
            return picker;
        };

        const double durationSec = activeScenarioEndTimeSec(5.0);

        auto addExprTableRow = [&](MechMainWindow::FoldSection* target,
                                   const QString& exprKey,
                                   const QString& txKey,
                                   const QString& tyKey,
                                   const QString& labelText,
                                   const QString& unitStr,
                                   const QString& defExpr,
                                   PanelLabel** outLabel = nullptr) {
            auto txArr = std::make_shared<QJsonArray>(row.value(txKey).toArray());
            auto tyArr = std::make_shared<QJsonArray>(row.value(tyKey).toArray());
            auto unitHolder = std::make_shared<QString>(unitStr);

            auto* wrap = new QWidget(target);
            auto* h = new QHBoxLayout(wrap);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(MxFunctions::UiMetrics::choiceGap());
            // 指令是持久化的公式，不能由数值框在失焦时折算或截短。
            auto* edit=new QLineEdit(wrap);
            edit->setMaxLength(2*1024*1024);
            edit->setText(row.value(exprKey).toString(defExpr));
            edit->setCursorPosition(0);
            edit->setObjectName(QStringLiteral("mxMpExpr_") + exprKey);
            auto* unitLabel=new QLabel(unitStr,wrap);
            unitLabel->setObjectName("mxCommandUnit");
            auto* fnBtn = new QToolButton(wrap);
            fnBtn->setIcon(iconRes("homepage/hanshu3x.png"));
            fnBtn->setObjectName("mxMpFunction_"+exprKey);
            fnBtn->setToolTip("编辑指令函数、测量引用和时间采样表");
            const int hCtrl = MxFunctions::UiMetrics::controlHeight();
            fnBtn->setFixedSize(hCtrl, hCtrl);
            h->addWidget(edit, 1);
            h->addWidget(unitLabel);
            h->addWidget(fnBtn);

            auto* lbl = new PanelLabel(labelText);
            if (outLabel)
                *outLabel = lbl;
            target->addRow(lbl, wrap);

            auto syncState = [edit, txArr, unitHolder,unitLabel] {
                edit->setReadOnly(!txArr->isEmpty());
                unitLabel->setText(*unitHolder);
                edit->setToolTip(!txArr->isEmpty()
                    ? QStringLiteral("当前启用时间采样表 · 共 %1 点").arg(txArr->size())
                    : QStringLiteral("输入常量或函数。使用函数编辑器插入全局参数和测量。"));
            };
            syncState();

            connect(edit, &QLineEdit::editingFinished, panel, [commitLive] {
                if (*commitLive) (*commitLive)();
            });
            connect(fnBtn, &QToolButton::clicked, panel, [this, panel, edit, txArr, tyArr, unitHolder, durationSec, syncState, commitLive] {
                QString expr = edit->text();
                QJsonArray tx = *txArr, ty = *tyArr;
                if (!openExpressionAndTableDialog(panel, expr, tx, ty, *unitHolder, durationSec,
                        [this](MxUi::MxExprBuilderWidget* editor) {attachModelFunctionEditor(editor);}))
                    return;
                edit->setText(expr);
                edit->setCursorPosition(0);
                *txArr = tx;
                *tyArr = ty;
                syncState();
                if (*commitLive) (*commitLive)();
            });
            readers->insert(exprKey, [edit] { return edit->text(); });
            readers->insert(txKey, [txArr] { return *txArr; });
            readers->insert(tyKey, [tyArr] { return *tyArr; });
            return std::make_pair(wrap, unitHolder);
        };

        QLabel* extensionHint=nullptr;
        auto appendDirection=[&](MechMainWindow::FoldSection* sec) {
            auto* direction=addEnumCombo(sec,"extensionDirection","伸出方向");
            extensionHint=new QLabel(sec);
            extensionHint->setObjectName("mxActuatorOrientationText");
            extensionHint->setWordWrap(true);
            extensionHint->setMinimumHeight(extensionHint->fontMetrics().lineSpacing()+4);
            extensionHint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            sec->addRow(extensionHint);
            return direction;
        };
        auto refWidget=[](QComboBox* combo)->QWidget* {
            for(QWidget* w=combo->parentWidget();w;w=w->parentWidget())
                if(auto* picker=dynamic_cast<MxMotionBodyPickerWidget*>(w)) return picker;
            return combo;
        };
        // ==================== 按 9 大机电液集合构建完整专业参数组 ====================
        if (collection == QLatin1String("hydraulicCylinders"))
        {
            auto* mountSec = addSec(QStringLiteral("安装连接"));
            auto* mountCombo = addEnumCombo(mountSec, QStringLiteral("mountMode"), QStringLiteral("连接方式:"));
            auto* targetJointCombo = addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联移动副:"), QStringLiteral("未选择"));
            auto* bodyICombo = addRefCombo(mountSec, QStringLiteral("bodyIId"), QStringLiteral("bodies"), QStringLiteral("活塞杆体 1:"));
            auto* localIPicker = addPointPicker(mountSec, QStringLiteral("localI"), QStringLiteral("活塞杆端铰点 · mm"), bodyICombo);
            auto* bodyJCombo = addRefCombo(mountSec, QStringLiteral("bodyJId"), QStringLiteral("bodies"), QStringLiteral("缸筒体 2:"));
            auto* localJPicker = addPointPicker(mountSec, QStringLiteral("localJ"), QStringLiteral("缸筒基座铰点 · mm"), bodyJCombo);

            auto* direction=appendDirection(mountSec);
            auto syncMount = [=] {
                const bool byJoint = (mountCombo->currentData().toString() == QLatin1String("Joint"));
                mountSec->setRowVisible(targetJointCombo, byJoint);
                mountSec->setRowVisible(direction,byJoint);
                mountSec->setRowVisible(refWidget(bodyICombo), !byJoint);
                mountSec->setRowVisible(localIPicker, !byJoint);
                mountSec->setRowVisible(refWidget(bodyJCombo), !byJoint);
                mountSec->setRowVisible(localJPicker, !byJoint);
                mountSec->refreshLayout();
            };
            connect(mountCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, syncMount);
            syncMount();

            auto* geomSec = addSec(QStringLiteral("缸体几何与阻尼"));
            addCalcField(geomSec, QStringLiteral("pistonDiameter"),  QStringLiteral("缸径:"),       QStringLiteral("mm"), true);
            addCalcField(geomSec, QStringLiteral("rodDiameter"),     QStringLiteral("杆径:"),       QStringLiteral("mm"));
            addCalcField(geomSec, QStringLiteral("stroke"),          QStringLiteral("总行程:"),     QStringLiteral("mm"), true);
            addCalcField(geomSec, QStringLiteral("initialStroke"),   QStringLiteral("初始行程:"),   QStringLiteral("mm"));
            addCalcField(geomSec, QStringLiteral("deadVolumeA"),     QStringLiteral("A腔死容积:"),  QStringLiteral("mm³"), true);
            addCalcField(geomSec, QStringLiteral("deadVolumeB"),     QStringLiteral("B腔死容积:"),  QStringLiteral("mm³"), true);
            addCalcField(geomSec, QStringLiteral("viscousFriction"), QStringLiteral("黏性摩擦:"),   QStringLiteral("N·s/mm"));
            addCalcField(geomSec, QStringLiteral("internalLeakage"), QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));

            auto* ctrlSec = addSec(QStringLiteral("供油与回路控制"));
            auto* smCombo = addEnumCombo(ctrlSec, QStringLiteral("supplyMode"), QStringLiteral("供油模式:"));
            auto* portACombo = addRefCombo(ctrlSec, QStringLiteral("portANodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("A口节点:"), QStringLiteral("未连接"));
            auto* portBCombo = addRefCombo(ctrlSec, QStringLiteral("portBNodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("B口节点:"), QStringLiteral("未连接"));
            auto* qNomEdit  = addCalcField(ctrlSec, QStringLiteral("ratedFlowLpm"),      QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            auto* dpNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedPressureDrop"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            PanelLabel* cmdLbl = nullptr;
            auto cmdRow = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                          QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"), &cmdLbl);
            auto syncSupply = [=] {
                const QString m = smCombo->currentData().toString();
                const bool extCircuit = (m == QLatin1String("ExternalCircuit"));
                ctrlSec->setRowVisible(portACombo, extCircuit);
                ctrlSec->setRowVisible(portBCombo, extCircuit);
                ctrlSec->setRowEnabled(cmdRow.first, m != QLatin1String("ClosedPort") && !extCircuit);
                ctrlSec->setRowEnabled(qNomEdit,  m == QLatin1String("DirectionalValve"));
                ctrlSec->setRowEnabled(dpNomEdit, m == QLatin1String("DirectionalValve"));
                cmdLbl->setText(m == QLatin1String("FlowCommand") ? QStringLiteral("供油流量:") : QStringLiteral("阀芯指令:"));
                *cmdRow.second = (m == QLatin1String("FlowCommand")) ? QStringLiteral("L/min") : QString();
                if (auto* unit = cmdRow.first->findChild<QLabel*>("mxCommandUnit"))
                    unit->setText(*cmdRow.second);
                ctrlSec->refreshLayout();
            };
            connect(smCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, syncSupply);
            syncSupply();

            auto* initSec = addSec(QStringLiteral("初始腔压"));
            addCalcField(initSec, QStringLiteral("initialPressureA"), QStringLiteral("A腔初压:"), QStringLiteral("MPa"));
            addCalcField(initSec, QStringLiteral("initialPressureB"), QStringLiteral("B腔初压:"), QStringLiteral("MPa"));
        }
        else if (collection == QLatin1String("hydraulicMotors"))
        {
            auto* mountSec = addSec(QStringLiteral("安装与排量特性"));
            addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联旋转副:"), QStringLiteral("未选择"));
            addCalcField(mountSec, QStringLiteral("displacementCcRev"),    QStringLiteral("排量:"),       QStringLiteral("mL/r"), true);
            addCalcField(mountSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("机械效率:"),   QString(), true);
            addCalcField(mountSec, QStringLiteral("chamberVolumeA"),       QStringLiteral("A口容腔:"),    QStringLiteral("mm³"), true);
            addCalcField(mountSec, QStringLiteral("chamberVolumeB"),       QStringLiteral("B口容腔:"),    QStringLiteral("mm³"), true);
            addCalcField(mountSec, QStringLiteral("viscousDamping"),       QStringLiteral("黏性阻尼:"),   QStringLiteral("N·mm·s/rad"));
            addCalcField(mountSec, QStringLiteral("internalLeakage"),      QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));

            auto* ctrlSec = addSec(QStringLiteral("供油与控制"));
            auto* smCombo = addEnumCombo(ctrlSec, QStringLiteral("supplyMode"), QStringLiteral("供油模式:"));
            auto* portACombo = addRefCombo(ctrlSec, QStringLiteral("portANodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("A口节点:"), QStringLiteral("未连接"));
            auto* portBCombo = addRefCombo(ctrlSec, QStringLiteral("portBNodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("B口节点:"), QStringLiteral("未连接"));
            auto* qNomEdit  = addCalcField(ctrlSec, QStringLiteral("ratedFlowLpm"),      QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            auto* dpNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedPressureDrop"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            PanelLabel* cmdLbl = nullptr;
            auto cmdRow = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                          QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"), &cmdLbl);
            auto syncSupply = [=] {
                const QString m = smCombo->currentData().toString();
                const bool extCircuit = (m == QLatin1String("ExternalCircuit"));
                ctrlSec->setRowVisible(portACombo, extCircuit);
                ctrlSec->setRowVisible(portBCombo, extCircuit);
                ctrlSec->setRowEnabled(cmdRow.first, m != QLatin1String("ClosedPort") && !extCircuit);
                ctrlSec->setRowEnabled(qNomEdit,  m == QLatin1String("DirectionalValve"));
                ctrlSec->setRowEnabled(dpNomEdit, m == QLatin1String("DirectionalValve"));
                cmdLbl->setText(m == QLatin1String("FlowCommand") ? QStringLiteral("供油流量:") : QStringLiteral("阀芯指令:"));
                *cmdRow.second = (m == QLatin1String("FlowCommand")) ? QStringLiteral("L/min") : QString();
                if (auto* unit = cmdRow.first->findChild<QLabel*>("mxCommandUnit"))
                    unit->setText(*cmdRow.second);
                ctrlSec->refreshLayout();
            };
            connect(smCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, syncSupply);
            syncSupply();

            auto* initSec = addSec(QStringLiteral("初始腔压"));
            addCalcField(initSec, QStringLiteral("initialPressureA"), QStringLiteral("A口初压:"), QStringLiteral("MPa"));
            addCalcField(initSec, QStringLiteral("initialPressureB"), QStringLiteral("B口初压:"), QStringLiteral("MPa"));
        }
        else if (collection == QLatin1String("hydraulicNodes"))
        {
            const QString ntype = row.value(QStringLiteral("nodeType")).toString(QStringLiteral("Chamber"));
            auto* paramSec = addSec(QStringLiteral("液压节点参数"));
            addSubTypeCombo(paramSec, QStringLiteral("nodeType"), QStringLiteral("节点类型:"));
            if (ntype == QLatin1String("Tank"))
            {
                addCalcField(paramSec, QStringLiteral("pressureMPa"), QStringLiteral("回油压力:"), QStringLiteral("MPa"));
            }
            else if (ntype == QLatin1String("PressureSource"))
            {
                addCalcField(paramSec, QStringLiteral("pressureMPa"), QStringLiteral("基准压力:"), QStringLiteral("MPa"));
                addExprTableRow(paramSec, QStringLiteral("pressureExpression"), QStringLiteral("pressureTableX"), QStringLiteral("pressureTableY"),
                                QStringLiteral("压力函数:"), QStringLiteral("MPa"),
                                QString::number(row.value(QStringLiteral("pressureMPa")).toDouble(21.0), 'g', 12));
            }
            else
            {
                addCalcField(paramSec, QStringLiteral("volumeMl"),           QStringLiteral("控制容积:"), QStringLiteral("mL"), true);
                addCalcField(paramSec, QStringLiteral("initialPressureMPa"), QStringLiteral("初始压力:"), QStringLiteral("MPa"));
            }
        }
        else if (collection == QLatin1String("hydraulicComponents"))
        {
            const QString ctype = row.value(QStringLiteral("componentType")).toString(QStringLiteral("ReliefValve"));
            auto* portSec = addSec(QStringLiteral("端口拓扑连接"));
            addSubTypeCombo(portSec, QStringLiteral("componentType"), QStringLiteral("元件类型:"));

            auto bindHydNode = [&](const QString& key, const QString& title) {
                addRefCombo(portSec, key, QStringLiteral("hydraulicNodes"), title, QStringLiteral("未连接"));
            };
            if (ctype == QLatin1String("Pump"))
            {
                bindHydNode(QStringLiteral("suctionNodeId"),  QStringLiteral("吸油口节点:"));
                bindHydNode(QStringLiteral("deliveryNodeId"), QStringLiteral("压油口节点:"));
            }
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
            {
                bindHydNode(QStringLiteral("portPNodeId"), QStringLiteral("供油口 P:"));
                bindHydNode(QStringLiteral("portTNodeId"), QStringLiteral("回油口 T:"));
                bindHydNode(QStringLiteral("portANodeId"), QStringLiteral("工作口 A:"));
                bindHydNode(QStringLiteral("portBNodeId"), QStringLiteral("工作口 B:"));
            }
            else if (ctype == QLatin1String("Accumulator"))
            {
                bindHydNode(QStringLiteral("targetNodeId"), QStringLiteral("容腔节点:"));
            }
            else if (ctype == QLatin1String("PortConnection"))
            {
                bindHydNode(QStringLiteral("targetNodeId"), QStringLiteral("回路节点:"));
                auto* atCombo = addEnumCombo(portSec, QStringLiteral("actuatorType"), QStringLiteral("执行器类型:"));
                auto* actCombo = new QComboBox(portSec);
                auto rebuildActs = [this, actCombo](const QString& atype, int curActId) {
                    const QSignalBlocker b(actCombo);
                    actCombo->clear();
                    actCombo->addItem(QStringLiteral("未选择"), -1);
                    const QString tcol = (atype == QLatin1String("Motor"))
                        ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
                    for (const auto& v : m_motionDoc.collection(tcol))
                    {
                        const auto o = v.toObject();
                        actCombo->addItem(o.value(QStringLiteral("name")).toString(), o.value(QStringLiteral("id")).toInt(-1));
                    }
                    const int idx = actCombo->findData(curActId);
                    actCombo->setCurrentIndex(idx >= 0 ? idx : (actCombo->count() > 1 ? 1 : 0));
                };
                rebuildActs(row.value(QStringLiteral("actuatorType")).toString(QStringLiteral("Cylinder")),
                            row.value(QStringLiteral("actuatorId")).toInt(-1));
                portSec->addRow(new PanelLabel(QStringLiteral("目标执行器:")), actCombo);
                readers->insert(QStringLiteral("actuatorId"), [actCombo] { return comboInt(actCombo, -1); });
                connect(actCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [commitLive](int) {
                    if (*commitLive) (*commitLive)();
                });
                connect(atCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [atCombo, rebuildActs, commitLive](int) {
                    rebuildActs(atCombo->currentData().toString(), -1);
                    if (*commitLive) (*commitLive)();
                });
                addEnumCombo(portSec, QStringLiteral("actuatorPort"), QStringLiteral("连接油口:"));
            }
            else
            {
                bindHydNode(QStringLiteral("inletNodeId"),  QStringLiteral("入口节点:"));
                bindHydNode(QStringLiteral("outletNodeId"), QStringLiteral("出口节点:"));
            }

            auto* propSec = addSec(QStringLiteral("元件特性参数"));
            if (ctype == QLatin1String("Pump"))
            {
                addCalcField(propSec, QStringLiteral("displacementCcRev"),    QStringLiteral("排量:"),     QStringLiteral("mL/r"), true);
                addExprTableRow(propSec, QStringLiteral("speedExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("驱动转速:"), QStringLiteral("rpm"), QStringLiteral("1500"));
                addCalcField(propSec, QStringLiteral("volumetricEfficiency"), QStringLiteral("容积效率:"), QString(), true);
                addCalcField(propSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("机械效率:"), QString(), true);
                addCalcField(propSec, QStringLiteral("ratedPressureMPa"),     QStringLiteral("额定压力:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("FlowSource"))
            {
                addExprTableRow(propSec, QStringLiteral("flowExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("输出流量:"), QStringLiteral("L/min"), QStringLiteral("20"));
            }
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
                addEnumCombo(propSec, QStringLiteral("centerMode"),           QStringLiteral("中位机能:"));
                if (ctype == QLatin1String("ServoValve"))
                    addCalcField(propSec, QStringLiteral("responseTimeMs"),   QStringLiteral("时间常数:"), QStringLiteral("ms"), true);
                addCalcField(propSec, QStringLiteral("underlap"),             QStringLiteral("负遮盖比:"));
                addExprTableRow(propSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"));
            }
            else if (ctype == QLatin1String("ReliefValve"))
            {
                addCalcField(propSec, QStringLiteral("crackingPressureMPa"), QStringLiteral("开启压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureOverrideMPa"), QStringLiteral("超调压差:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),        QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            }
            else if (ctype == QLatin1String("PressureReducingValve"))
            {
                addCalcField(propSec, QStringLiteral("regulatedPressureMPa"), QStringLiteral("出口压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureBandMPa"),      QStringLiteral("调节带宽:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("SequenceValve"))
            {
                addCalcField(propSec, QStringLiteral("sequencePressureMPa"),  QStringLiteral("开启压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureBandMPa"),      QStringLiteral("过渡带宽:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("CheckValve"))
            {
                addCalcField(propSec, QStringLiteral("crackingPressureMPa"),  QStringLiteral("开启压差:"), QStringLiteral("MPa"));
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("ThrottleValve"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
                addExprTableRow(propSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("节流开度:"), QString(), QStringLiteral("1"));
            }
            else if (ctype == QLatin1String("Pipe"))
            {
                addCalcField(propSec, QStringLiteral("lengthMm"),       QStringLiteral("管路长度:"), QStringLiteral("mm"), true);
                addCalcField(propSec, QStringLiteral("diameterMm"),     QStringLiteral("管路内径:"), QStringLiteral("mm"), true);
                addCalcField(propSec, QStringLiteral("localLossCoeff"), QStringLiteral("局部阻力:"));
            }
            else if (ctype == QLatin1String("Filter"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"),         QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("cleanPressureDropMPa"), QStringLiteral("清洁压降:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("foulingFactor"),        QStringLiteral("污堵系数:"), QString(), true);
            }
            else if (ctype == QLatin1String("Accumulator"))
            {
                addCalcField(propSec, QStringLiteral("prechargePressureMPa"), QStringLiteral("预充压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("gasVolumeL"),           QStringLiteral("总气容积:"), QStringLiteral("L"), true);
                addCalcField(propSec, QStringLiteral("polytropicGamma"),      QStringLiteral("多变指数:"), QString(), true);
            }
            else if (ctype == QLatin1String("PortConnection"))
            {
                addCalcField(propSec, QStringLiteral("conductanceLpm"), QStringLiteral("流通能力:"), QStringLiteral("L/min"), true);
            }
        }
        else if (collection == QLatin1String("powerSupplies"))
        {
            auto* busSec = addSec(QStringLiteral("直流母线特性"));
            addCalcField(busSec, QStringLiteral("nominalVoltage"), QStringLiteral("额定电压:"), QStringLiteral("V"), true);
            addExprTableRow(busSec, QStringLiteral("voltageExpression"), QStringLiteral("voltageTableX"), QStringLiteral("voltageTableY"),
                            QStringLiteral("电压函数:"), QStringLiteral("V"), QStringLiteral("270"));
            addCalcField(busSec, QStringLiteral("internalResistance"), QStringLiteral("等效内阻:"), QStringLiteral("Ω"));
            addCalcField(busSec, QStringLiteral("capacitanceMf"),      QStringLiteral("滤波电容:"), QStringLiteral("mF"));
            addCalcField(busSec, QStringLiteral("maxCurrent"),         QStringLiteral("限流电流:"), QStringLiteral("A"), true);

            auto* chopSec = addSec(QStringLiteral("回馈制动斩波"));
            addCalcField(chopSec, QStringLiteral("chopperVoltage"),    QStringLiteral("斩波电压:"), QStringLiteral("V"), true);
            addCalcField(chopSec, QStringLiteral("chopperResistance"), QStringLiteral("泄放电阻:"), QStringLiteral("Ω"), true);
        }
        else if (collection == QLatin1String("inverters"))
        {
            auto* busSec = addSec(QStringLiteral("供电与功率级"));
            addRefCombo(busSec, QStringLiteral("supplyId"), QStringLiteral("powerSupplies"), QStringLiteral("直流电源:"), QStringLiteral("独立母线"));
            addCalcField(busSec, QStringLiteral("nominalBusVoltage"), QStringLiteral("母线电压:"), QStringLiteral("V"), true);
            addCalcField(busSec, QStringLiteral("efficiency"),        QStringLiteral("逆变效率:"), QString(), true);
            addCalcField(busSec, QStringLiteral("maxCurrent"),        QStringLiteral("峰值电流:"), QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服控制闭环"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->addItem(QStringLiteral("速度闭环"),   QStringLiteral("SpeedClosedLoop"));
            modeCombo->addItem(QStringLiteral("位置闭环"),   QStringLiteral("PositionClosedLoop"));
            modeCombo->addItem(QStringLiteral("电流闭环"),   QStringLiteral("CurrentClosedLoop"));
            modeCombo->addItem(QStringLiteral("占空比调制"), QStringLiteral("DutyCommand"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value(QStringLiteral("controlMode")).toString(QStringLiteral("SpeedClosedLoop")))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert(QStringLiteral("controlMode"), [modeCombo] { return modeCombo->currentData().toString(); });

            const auto servo=MotionOcc::nativeServoUnits(collection,row,m_motionDoc);
            PanelLabel* cmdLbl = nullptr;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标指令:"), servo.speed, QStringLiteral("0"), &cmdLbl);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), servo.kpPosition);
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), servo.kpSpeed);
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), servo.kiSpeed);
            if (!servo.kpCurrent.isEmpty())
                addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), servo.kpCurrent);

            const auto syncInv = [servo, modeCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second] {
                const QString m = modeCombo->currentData().toString();
                if (m == QLatin1String("DutyCommand")) { cmdLbl->setText(QStringLiteral("占空比指令:")); *unitPtr = QString(); }
                else if (m == QLatin1String("CurrentClosedLoop")) { cmdLbl->setText(QStringLiteral("目标相电流:")); *unitPtr = QStringLiteral("A"); }
                else if (m == QLatin1String("PositionClosedLoop")) {
                    cmdLbl->setText(servo.position=="mm" ? QStringLiteral("目标行程:") : QStringLiteral("目标位置:"));
                    *unitPtr = servo.position;
                } else {
                    cmdLbl->setText(servo.speed=="mm/s" ? QStringLiteral("推杆速度:") :
                                    servo.speed=="rpm" ? QStringLiteral("目标转速:") : QStringLiteral("目标速度:"));
                    *unitPtr = servo.speed;
                }
                if (auto* unit = cmdWrap->findChild<QLabel*>("mxCommandUnit"))
                    unit->setText(*unitPtr);
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [syncInv, commitLive](int) {
                syncInv();
                if (*commitLive) (*commitLive)();
            });
            syncInv();
        }
        else if (collection == QLatin1String("electricMotors"))
        {
            auto* mountSec = addSec(QStringLiteral("安装与传动"));
            addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联旋转副:"), QStringLiteral("未选择"));
            addCalcField(mountSec, QStringLiteral("gearRatio"),      QStringLiteral("减速比:"),   QString(), true);
            addCalcField(mountSec, QStringLiteral("gearEfficiency"), QStringLiteral("传动效率:"), QString(), true);
            addCalcField(mountSec, QStringLiteral("viscousDamping"), QStringLiteral("黏性阻尼:"), QStringLiteral("N·mm·s/rad"));

            auto* elecSec = addSec(QStringLiteral("电磁参数"));
            addCalcField(elecSec, QStringLiteral("resistance"),      QStringLiteral("电枢电阻 Ra:"), QStringLiteral("Ω"), true);
            addCalcField(elecSec, QStringLiteral("inductanceMh"),    QStringLiteral("电枢电感 La:"), QStringLiteral("mH"));
            addCalcField(elecSec, QStringLiteral("torqueConstant"),  QStringLiteral("转矩常数 Kt:"), QStringLiteral("N·m/A"), true);
            addCalcField(elecSec, QStringLiteral("backEmfConstant"), QStringLiteral("反电势 Ke:"),   QStringLiteral("V·s/rad"), true);
            addCalcField(elecSec, QStringLiteral("busVoltage"),      QStringLiteral("母线电压:"),    QStringLiteral("V"), true);
            addCalcField(elecSec, QStringLiteral("maxCurrent"),      QStringLiteral("最大相电流:"),  QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服驱动模式"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->addItem(QStringLiteral("速度闭环"),       QStringLiteral("SpeedClosedLoop"));
            modeCombo->addItem(QStringLiteral("位置闭环"),       QStringLiteral("PositionClosedLoop"));
            modeCombo->addItem(QStringLiteral("电流闭环"),       QStringLiteral("CurrentClosedLoop"));
            modeCombo->addItem(QStringLiteral("端电压指令"),     QStringLiteral("VoltageCommand"));
            modeCombo->addItem(QStringLiteral("外部伺服逆变器"), QStringLiteral("ExternalInverter"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value(QStringLiteral("controlMode")).toString(QStringLiteral("SpeedClosedLoop")))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert(QStringLiteral("controlMode"), [modeCombo] { return modeCombo->currentData().toString(); });

            auto* invCombo = addRefCombo(ctrlSec, QStringLiteral("inverterId"), QStringLiteral("inverters"), QStringLiteral("关联逆变器:"), QStringLiteral("未选择"));
            PanelLabel* cmdLbl = nullptr;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标转速:"), QStringLiteral("rpm"), QStringLiteral("0"), &cmdLbl);
            const auto servo=MotionOcc::nativeServoUnits(collection,row,m_motionDoc);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), servo.kpPosition);
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), servo.kpSpeed);
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), servo.kiSpeed);
            if (!servo.kpCurrent.isEmpty())
                addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), servo.kpCurrent);

            auto syncEm = [modeCombo, invCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second, ctrlSec] {
                const QString m = modeCombo->currentData().toString();
                const bool ext = (m == QLatin1String("ExternalInverter"));
                if (m == QLatin1String("VoltageCommand"))         { cmdLbl->setText(QStringLiteral("端电压指令:")); *unitPtr = QStringLiteral("V"); }
                else if (m == QLatin1String("CurrentClosedLoop")) { cmdLbl->setText(QStringLiteral("目标电流:"));   *unitPtr = QStringLiteral("A"); }
                else if (m == QLatin1String("PositionClosedLoop")){ cmdLbl->setText(QStringLiteral("目标转角:"));   *unitPtr = QStringLiteral("°"); }
                else                                              { cmdLbl->setText(QStringLiteral("目标转速:"));   *unitPtr = QStringLiteral("rpm"); }
                if (auto* unit = cmdWrap->findChild<QLabel*>("mxCommandUnit"))
                    unit->setText(*unitPtr);
                ctrlSec->setRowVisible(invCombo, ext);
                ctrlSec->setRowVisible(cmdWrap, !ext);
                ctrlSec->refreshLayout();
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [syncEm, commitLive](int) {
                syncEm();
                if (*commitLive) (*commitLive)();
            });
            syncEm();
        }
        else if (collection == QLatin1String("ehaActuators") || collection == QLatin1String("emaActuators"))
        {
            const bool isEha = (collection == QLatin1String("ehaActuators"));
            auto* mountSec = addSec(QStringLiteral("安装连接"));
            auto* mountCombo = addEnumCombo(mountSec, QStringLiteral("mountMode"), QStringLiteral("连接方式:"));
            auto* targetJointCombo = addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联移动副:"), QStringLiteral("未选择"));
            auto* bodyICombo = addRefCombo(mountSec, QStringLiteral("bodyIId"), QStringLiteral("bodies"), QStringLiteral("推杆体 1:"));
            auto* localIPicker = addPointPicker(mountSec, QStringLiteral("localI"), QStringLiteral("推杆端铰点 · mm"), bodyICombo);
            auto* bodyJCombo = addRefCombo(mountSec, QStringLiteral("bodyJId"), QStringLiteral("bodies"), QStringLiteral("基座体 2:"));
            auto* localJPicker = addPointPicker(mountSec, QStringLiteral("localJ"), QStringLiteral("壳体基座铰点 · mm"), bodyJCombo);

            auto* direction=appendDirection(mountSec);
            auto syncMount = [=] {
                const bool byJoint = (mountCombo->currentData().toString() == QLatin1String("Joint"));
                mountSec->setRowVisible(targetJointCombo, byJoint);
                mountSec->setRowVisible(direction,byJoint);
                mountSec->setRowVisible(refWidget(bodyICombo), !byJoint);
                mountSec->setRowVisible(localIPicker, !byJoint);
                mountSec->setRowVisible(refWidget(bodyJCombo), !byJoint);
                mountSec->setRowVisible(localJPicker, !byJoint);
                mountSec->refreshLayout();
            };
            connect(mountCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, syncMount);
            syncMount();

            auto* mechSec = addSec(isEha ? QStringLiteral("电液泵与缸体特性 · EHA") : QStringLiteral("丝杠与减速传动特性 · EMA"));
            addCalcField(mechSec, QStringLiteral("stroke"),        QStringLiteral("总行程:"),   QStringLiteral("mm"), true);
            addCalcField(mechSec, QStringLiteral("initialStroke"), QStringLiteral("初始行程:"), QStringLiteral("mm"));
            if (isEha)
            {
                addCalcField(mechSec, QStringLiteral("pistonDiameter"),        QStringLiteral("主缸径:"),     QStringLiteral("mm"), true);
                addCalcField(mechSec, QStringLiteral("rodDiameter"),           QStringLiteral("活塞杆径:"),   QStringLiteral("mm"));
                addCalcField(mechSec, QStringLiteral("deadVolume"),            QStringLiteral("单腔死容积:"), QStringLiteral("mm³"), true);
                addCalcField(mechSec, QStringLiteral("pumpDisplacementCcRev"), QStringLiteral("微泵排量:"),   QStringLiteral("mL/r"), true);
                addCalcField(mechSec, QStringLiteral("boostPressureMPa"),      QStringLiteral("补油压力:"),   QStringLiteral("MPa"), true);
                addCalcField(mechSec, QStringLiteral("maxReliefPressureMPa"),  QStringLiteral("安全溢流压:"), QStringLiteral("MPa"), true);
                addCalcField(mechSec, QStringLiteral("internalLeakage"),       QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));
                addCalcField(mechSec, QStringLiteral("pumpEfficiency"),        QStringLiteral("泵机械效率:"), QString(), true);
            }
            else
            {
                addCalcField(mechSec, QStringLiteral("screwLead"),            QStringLiteral("丝杠导程:"),   QStringLiteral("mm/r"), true);
                addCalcField(mechSec, QStringLiteral("gearRatio"),            QStringLiteral("减速比:"),     QString(), true);
                addCalcField(mechSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("总传动效率:"), QString(), true);
            }
            addCalcField(mechSec, QStringLiteral("viscousFriction"), QStringLiteral("轴向阻尼:"), QStringLiteral("N·s/mm"));

            auto* motSec = addSec(QStringLiteral("内置伺服电机参数"));
            addCalcField(motSec, QStringLiteral("resistance"), QStringLiteral("相电阻 Ra:"), QStringLiteral("Ω"), true);
            if (!isEha)
                addCalcField(motSec, QStringLiteral("inductanceMh"), QStringLiteral("相电感 La:"), QStringLiteral("mH"));
            addCalcField(motSec, QStringLiteral("torqueConstant"),  QStringLiteral("转矩常数 Kt:"), QStringLiteral("N·m/A"), true);
            addCalcField(motSec, QStringLiteral("backEmfConstant"), QStringLiteral("反电势 Ke:"),   QStringLiteral("V·s/rad"), true);
            if (isEha)
                addCalcField(motSec, QStringLiteral("rotorInertia"), QStringLiteral("转子惯量:"), QStringLiteral("kg·mm²"), true);
            addCalcField(motSec, QStringLiteral("busVoltage"), QStringLiteral("母线电压:"), QStringLiteral("V"), true);
            addCalcField(motSec, QStringLiteral("maxCurrent"), QStringLiteral("峰值限流:"), QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服控制与供电"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->addItem(QStringLiteral("行程位置伺服"), QStringLiteral("PositionServo"));
            if (isEha)
                modeCombo->addItem(QStringLiteral("电液泵转速指令"), QStringLiteral("SpeedCommand"));
            else
                modeCombo->addItem(QStringLiteral("推杆速度伺服"), QStringLiteral("VelocityServo"));
            modeCombo->addItem(QStringLiteral("电机端电压指令"), QStringLiteral("VoltageCommand"));
            modeCombo->addItem(QStringLiteral("外部伺服逆变器"), QStringLiteral("ExternalInverter"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value(QStringLiteral("controlMode")).toString(QStringLiteral("PositionServo")))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert(QStringLiteral("controlMode"), [modeCombo] { return modeCombo->currentData().toString(); });

            auto* invCombo = addRefCombo(ctrlSec, QStringLiteral("inverterId"), QStringLiteral("inverters"), QStringLiteral("关联逆变器:"), QStringLiteral("未选择"));
            PanelLabel* cmdLbl = nullptr;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标行程:"), QStringLiteral("mm"), QStringLiteral("150"), &cmdLbl);
            const auto servo=MotionOcc::nativeServoUnits(collection,row,m_motionDoc);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), servo.kpPosition);
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), servo.kpSpeed);
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), servo.kiSpeed);
            if (!servo.kpCurrent.isEmpty())
                addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), servo.kpCurrent);

            auto syncInt = [modeCombo, invCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second, ctrlSec] {
                const QString m = modeCombo->currentData().toString();
                const bool ext = (m == QLatin1String("ExternalInverter"));
                if (m == QLatin1String("VoltageCommand"))     { cmdLbl->setText(QStringLiteral("端电压指令:")); *unitPtr = QStringLiteral("V"); }
                else if (m == QLatin1String("SpeedCommand"))  { cmdLbl->setText(QStringLiteral("目标泵转速:")); *unitPtr = QStringLiteral("rpm"); }
                else if (m == QLatin1String("VelocityServo")) { cmdLbl->setText(QStringLiteral("推杆速度:"));   *unitPtr = QStringLiteral("mm/s"); }
                else                                          { cmdLbl->setText(QStringLiteral("目标行程:"));   *unitPtr = QStringLiteral("mm"); }
                if (auto* unit = cmdWrap->findChild<QLabel*>("mxCommandUnit"))
                    unit->setText(*unitPtr);
                ctrlSec->setRowVisible(invCombo, ext);
                ctrlSec->setRowVisible(cmdWrap, !ext);
                ctrlSec->refreshLayout();
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [syncInt, commitLive](int) {
                syncInt();
                if (*commitLive) (*commitLive)();
            });
            syncInt();
        }

        // --- 动态参数告警分组 ---
        auto updateAlarm = attachDynamicAlarmSection(panel);

        // --- 跨回路元件关联三维红/蓝包围盒与三维铰点标记联动高亮 ---
        auto updateViewportRefHighlight = [this, collection, id,extensionHint](const QJsonObject& curRow) {
            int bodyA = -1;
            int bodyB = -1;
            std::vector<MxRender::TransientPointMarker3D> ptMarkers;

            auto resolveJointTarget = [&](int jid) -> bool {
                if (jid < 0)
                    return false;
                const QJsonObject jo = m_motionDoc.entity(QStringLiteral("joints"), jid);
                if (jo.isEmpty())
                    return false;
                bodyA = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                bodyB = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                ptMarkers.push_back({readVec3Json(jo.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.6f});
                return true;
            };

            auto resolveActuatorRow = [&](const QString& actCol, const QJsonObject& actObj) -> bool {
                if (actObj.isEmpty())
                    return false;
                const bool useJoint = (actCol == QLatin1String("hydraulicMotors") ||
                                       actCol == QLatin1String("electricMotors")  ||
                                       actObj.value(QStringLiteral("mountMode")).toString() == QLatin1String("Joint"));
                if (useJoint)
                    return resolveJointTarget(actObj.value(QStringLiteral("targetJointId")).toInt(-1));

                if (actObj.contains(QStringLiteral("bodyIId")) || actObj.contains(QStringLiteral("bodyJId")))
                {
                    bodyA = actObj.value(QStringLiteral("bodyIId")).toInt(-1);
                    bodyB = actObj.value(QStringLiteral("bodyJId")).toInt(-1);
                    const QVector3D wI = readVec3Json(actObj.value(QStringLiteral("localI")));
                    const QVector3D wJ = readVec3Json(actObj.value(QStringLiteral("localJ")));
                    ptMarkers.push_back({wI, QColor(255, 128, 0), 4.6f});
                    ptMarkers.push_back({wJ, QColor(255, 0, 255), 4.6f});
                    return (bodyA >= 0 || bodyB >= 0);
                }
                if (actObj.contains(QStringLiteral("targetBodyId")))
                {
                    bodyA = actObj.value(QStringLiteral("targetBodyId")).toInt(-1);
                    bodyB = actObj.value(QStringLiteral("referenceBodyId")).toInt(-1);
                    return (bodyA >= 0 || bodyB >= 0);
                }
                return false;
            };

            auto traceHydraulicNodesToActuator = [&](const QSet<int>& nodeSet) -> bool {
                if (nodeSet.isEmpty())
                    return false;
                for (const char* ac : {"hydraulicCylinders", "hydraulicMotors"})
                {
                    const QString acol = QLatin1String(ac);
                    for (const auto& v : m_motionDoc.collection(acol))
                    {
                        const QJsonObject ao = v.toObject();
                        if (ao.value(QStringLiteral("supplyMode")).toString() != QLatin1String("ExternalCircuit"))
                            continue;
                        if (nodeSet.contains(ao.value(QStringLiteral("portANodeId")).toInt(-1)) ||
                            nodeSet.contains(ao.value(QStringLiteral("portBNodeId")).toInt(-1)))
                        {
                            if (resolveActuatorRow(acol, ao))
                                return true;
                        }
                    }
                }
                for (const auto& v : m_motionDoc.collection(QStringLiteral("hydraulicComponents")))
                {
                    const QJsonObject pc = v.toObject();
                    if (pc.value(QStringLiteral("componentType")).toString() != QLatin1String("PortConnection"))
                        continue;
                    if (!nodeSet.contains(pc.value(QStringLiteral("targetNodeId")).toInt(-1)))
                        continue;
                    const bool isMot = (pc.value(QStringLiteral("actuatorType")).toString() == QLatin1String("Motor"));
                    const QString acol = isMot ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
                    const QJsonObject ao = m_motionDoc.entity(acol, pc.value(QStringLiteral("actuatorId")).toInt(-1));
                    if (resolveActuatorRow(acol, ao))
                        return true;
                }
                return false;
            };

            if (collection == QLatin1String("hydraulicCylinders") ||
                collection == QLatin1String("hydraulicMotors")    ||
                collection == QLatin1String("electricMotors")     ||
                collection == QLatin1String("ehaActuators")       ||
                collection == QLatin1String("emaActuators")       ||
                collection == QLatin1String("tensionCables")      ||
                collection == QLatin1String("softStops")          ||
                collection == QLatin1String("bodyDrives"))
            {
                resolveActuatorRow(collection, curRow);
            }
            else if (collection == QLatin1String("hydraulicComponents"))
            {
                const QString ctype = curRow.value(QStringLiteral("componentType")).toString();
                if (ctype == QLatin1String("PortConnection"))
                {
                    const bool isMot = (curRow.value(QStringLiteral("actuatorType")).toString() == QLatin1String("Motor"));
                    const QString acol = isMot ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
                    const QJsonObject ao = m_motionDoc.entity(acol, curRow.value(QStringLiteral("actuatorId")).toInt(-1));
                    resolveActuatorRow(acol, ao);
                }
                else
                {
                    QSet<int> connectedNodes;
                    for (const char* nk : {"suctionNodeId", "deliveryNodeId", "portPNodeId", "portTNodeId",
                                           "portANodeId", "portBNodeId", "targetNodeId", "inletNodeId", "outletNodeId"})
                    {
                        const int nid = curRow.value(QLatin1String(nk)).toInt(-1);
                        if (nid >= 0) connectedNodes.insert(nid);
                    }
                    traceHydraulicNodesToActuator(connectedNodes);
                }
            }
            else if (collection == QLatin1String("hydraulicNodes"))
            {
                if (id >= 0)
                    traceHydraulicNodesToActuator({id});
            }
            else if (collection == QLatin1String("inverters"))
            {
                auto traceInverter = [&](bool requireExternalMode) -> bool {
                    for (const char* ac : {"electricMotors", "ehaActuators", "emaActuators"})
                    {
                        const QString acol = QLatin1String(ac);
                        for (const auto& v : m_motionDoc.collection(acol))
                        {
                            const QJsonObject ao = v.toObject();
                            if (ao.value(QStringLiteral("inverterId")).toInt(-1) != id)
                                continue;
                            if (requireExternalMode &&
                                ao.value(QStringLiteral("controlMode")).toString() != QLatin1String("ExternalInverter"))
                                continue;
                            if (resolveActuatorRow(acol, ao))
                                return true;
                        }
                    }
                    return false;
                };
                if (!traceInverter(true))
                    traceInverter(false);
            }
            else if (collection == QLatin1String("powerSupplies"))
            {
                QSet<int> invIds;
                for (const auto& v : m_motionDoc.collection(QStringLiteral("inverters")))
                {
                    const QJsonObject io = v.toObject();
                    if (io.value(QStringLiteral("supplyId")).toInt(-1) == id)
                        invIds.insert(io.value(QStringLiteral("id")).toInt(-1));
                }
                if (!invIds.isEmpty())
                {
                    for (const char* ac : {"electricMotors", "ehaActuators", "emaActuators"})
                    {
                        const QString acol = QLatin1String(ac);
                        bool matched = false;
                        for (const auto& v : m_motionDoc.collection(acol))
                        {
                            const QJsonObject ao = v.toObject();
                            if (invIds.contains(ao.value(QStringLiteral("inverterId")).toInt(-1)) &&
                                resolveActuatorRow(acol, ao))
                            {
                                matched = true;
                                break;
                            }
                        }
                        if (matched)
                            break;
                    }
                }
            }

            std::vector<MxRender::TransientDirectionMarker3D> arrows;
            if(extensionHint) {
                const bool joint=curRow["mountMode"]=="Joint";
                const double sign=MotionOcc::actuatorExtensionSign(curRow);
                const auto j=m_motionDoc.entity("joints",curRow["targetJointId"].toInt(-1));
                auto begin=readVec3Json(joint?j["origin"]:curRow["localJ"]);
                const QVector3D axis=joint?readVec3Json(j["axis"],QVector3D(0,0,1))*float(sign):
                                             readVec3Json(curRow["localI"])-begin;
                auto unit=axis.normalized();
                auto label=joint?QString("沿副轴 +1 mm 时，行程%1 1 mm。").arg(sign>0?"增加":"减少"):
                    QString("两点间距增加时伸出");
                if(unit.isNull() || (joint && (j.isEmpty() || (j["jointType"]!="Translational" && j["jointType"]!="Cylindrical"))))
                    label=joint?"请指定移动副或柱面副。":"请选两个不同的安装点。";
                else {
                    const auto len=joint?float(std::clamp(curRow["stroke"].toDouble()*.4,15.,120.)):axis.length();
                    arrows.push_back({begin,begin+unit*len,QColor(10,148,113),true});
                    label+=QString("\n伸出方向  (%1, %2, %3)").arg(unit.x(),0,'g',4).arg(unit.y(),0,'g',4).arg(unit.z(),0,'g',4);
                    if(collection=="hydraulicCylinders" || collection=="ehaActuators")
                        label+="\nA 腔伸出，B 腔回缩";
                }
                extensionHint->setText(label);
                extensionHint->setToolTip("正速度伸出，负速度回缩。行程从全缩位置起算，伸出量为当前行程减去初始行程。两点安装采用初始装配坐标。");
                extensionHint->setMinimumHeight(std::max(extensionHint->fontMetrics().lineSpacing()+4,
                    extensionHint->heightForWidth(std::max(165,extensionHint->width()))));
            }
            highlightDualBodiesInViewport(bodyA, bodyB);
            setPanelTransientMarkers(ptMarkers,arrows);
        };

        auto refreshCheckAndSummary = [this, btnLocateSchem, updateAlarm, savedRow, collection] {
            if (btnLocateSchem)
                btnLocateSchem->setToolTip(multiphysicsTopologySummary(m_motionDoc, collection, *savedRow));
            QString issue = MotionOcc::nativeTypedRecordIssue(*savedRow, collection, m_motionDoc);
            if(collection=="inverters" && savedRow->value("enabled").toBool(true) &&
               MotionOcc::nativeServoUnits(collection,*savedRow,m_motionDoc).position.isEmpty())
                issue=QStringLiteral("请在一个已启用的执行器中选用该逆变器，避免未关联或重复关联。");
            if(issue.isEmpty() && savedRow->value("enabled").toBool(true) && savedRow->value("controlMode")!="ExternalInverter" &&
               savedRow->value("supplyMode")!="ClosedPort" && savedRow->value("supplyMode")!="ExternalCircuit") {
                const auto unit=MotionOcc::nativeCommandUnit(collection,*savedRow,m_motionDoc);
                for(const QString& key:QStringList{"command","pressure","flow","speed","voltage"}) {
                    auto table=key=="pressure" || key=="voltage"?key:"command";
                    if(!savedRow->value(table+"TableX").toArray().isEmpty()) continue;
                    const auto expr=savedRow->value(key+"Expression").toString();
                    if(MotionOcc::usesPhysicalInput(expr) &&
                       !MotionOcc::checkPhysicalInput(expr,unit.isEmpty()?"1":unit,m_motionDoc,&issue)) break;
                }
            }
            if (issue.isEmpty())
                issue = computeEntityValidationIssue(collection, *savedRow);
            updateAlarm(issue);
        };

        *commitLive = [this, savedRow, readers, collection, id, refreshCheckAndSummary, updateViewportRefHighlight] {
            QJsonObject next = m_motionDoc.entity(collection, id);
            if (next.isEmpty())
                next = *savedRow;
            else
            {
                for (auto it = savedRow->begin(); it != savedRow->end(); ++it)
                {
                    if (!next.contains(it.key()))
                        next.insert(it.key(), it.value());
                }
            }
            next[QStringLiteral("id")] = id;
            for (auto it = readers->begin(); it != readers->end(); ++it)
            {
                try { next.insert(it.key(), it.value()()); }
                catch (...) {}
            }
            *savedRow = next;
            upsertMotionEntityLive(collection, next);
            refreshCheckAndSummary();
            updateViewportRefHighlight(next);
        };

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        refreshCheckAndSummary();
        updateViewportRefHighlight(*savedRow);
        if (firstMpPointPicker && !firstMpPointPicker->isHidden())
            firstMpPointPicker->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 3. 全局液压油液物性与边界压力设置面板（1:1 复刻 MotionHydraulicFluidPanel）
    // =========================================================================
    void MxMotionWorkbench::openHydraulicFluidPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        enterPreProcessingViewportMode();
        const QJsonObject fluid = m_motionDoc.root.value(QStringLiteral("motionData")).toObject()
                                      .value(QStringLiteral("hydraulicFluid")).toObject();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("液压油液物性与系统边界"), false);
        panel->setObjectName(QStringLiteral("mMotionHydraulicFluidPanel"));
        panel->setCommitBarVisible(false);

        auto* propSec = new MechMainWindow::FoldSection(QStringLiteral("油液物性参数"), panel->bodyWidget());
        auto* leBulk = makeCalcEdit(fluid.value(QStringLiteral("bulkModulus")).toDouble(1400.0),       QStringLiteral("MPa"), true, propSec);
        auto* leDens = makeCalcEdit(fluid.value(QStringLiteral("density")).toDouble(860.0),            QStringLiteral("kg/m³"), true, propSec);
        auto* leVisc = makeCalcEdit(fluid.value(QStringLiteral("kinematicViscosity")).toDouble(46.0),  QStringLiteral("mm²/s"), true, propSec);
        auto* leVap  = makeCalcEdit(fluid.value(QStringLiteral("vaporPressure")).toDouble(0.02),       QStringLiteral("MPa"), false, propSec);
        leBulk->setObjectName(QStringLiteral("mxMpField_bulkModulus"));
        leDens->setObjectName(QStringLiteral("mxMpField_density"));
        leVisc->setObjectName(QStringLiteral("mxMpField_kinematicViscosity"));
        leVap->setObjectName(QStringLiteral("mxMpField_vaporPressure"));
        propSec->addRow(new PanelLabel(QStringLiteral("体积模量:")),   leBulk);
        propSec->addRow(new PanelLabel(QStringLiteral("油液密度:")),   leDens);
        propSec->addRow(new PanelLabel(QStringLiteral("运动黏度:")),   leVisc);
        propSec->addRow(new PanelLabel(QStringLiteral("饱和蒸气压:")), leVap);
        panel->addSection(propSec);

        auto* srcSec = new MechMainWindow::FoldSection(QStringLiteral("系统油源与回油边界"), panel->bodyWidget());
        auto* lePs = makeCalcEdit(fluid.value(QStringLiteral("supplyPressure")).toDouble(21.0), QStringLiteral("MPa"), false, srcSec);
        auto* lePt = makeCalcEdit(fluid.value(QStringLiteral("tankPressure")).toDouble(0.1),    QStringLiteral("MPa"), false, srcSec);
        lePs->setObjectName(QStringLiteral("mxMpField_supplyPressure"));
        lePt->setObjectName(QStringLiteral("mxMpField_tankPressure"));
        srcSec->addRow(new PanelLabel(QStringLiteral("供油压力 Ps:")), lePs);
        srcSec->addRow(new PanelLabel(QStringLiteral("回油压力 Pt:")), lePt);
        panel->addSection(srcSec);

        auto commitFluidLive = [=] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            QJsonObject mdObj = next.root.value(QStringLiteral("motionData")).toObject();
            mdObj[QStringLiteral("hydraulicFluid")] = QJsonObject{
                {QStringLiteral("bulkModulus"),        leBulk->value()},
                {QStringLiteral("density"),            leDens->value()},
                {QStringLiteral("kinematicViscosity"), leVisc->value()},
                {QStringLiteral("vaporPressure"),      leVap->value()},
                {QStringLiteral("supplyPressure"),     lePs->value()},
                {QStringLiteral("tankPressure"),       lePt->value()}
            };
            next.root[QStringLiteral("motionData")] = mdObj;
            commitMotionDocument(std::move(next), QStringLiteral("更新液压油液物性参数"));
        };
        for (auto* ed : {leBulk, leDens, leVisc, leVap, lePs, lePt})
            connect(ed, &QLineEdit::editingFinished, panel, commitFluidLive);

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
