#include "MotionWorkbench/MxMotionWorkbench.h"

#include "NativeMotionTypedPanels.h"
#include "UiPalette.h"
#include "mFoldSection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace MxMotionUi
{
    namespace
    {
        QString collectionDisplayTitle(const QString& col)
        {
            static const QMap<QString, QString> kTitles{
                {QStringLiteral("bodies"),              QStringLiteral("运动体参数")},
                {QStringLiteral("markers"),             QStringLiteral("参考标记点")},
                {QStringLiteral("autoFlexBodies"),      QStringLiteral("自动柔性体")},
                {QStringLiteral("importedMnfBodies"),   QStringLiteral("模态中性文件柔性体")},
                {QStringLiteral("joints"),              QStringLiteral("运动副与几何约束")},
                {QStringLiteral("couplings"),           QStringLiteral("齿轮/线缆耦合副")},
                {QStringLiteral("drives"),              QStringLiteral("运动副驱动")},
                {QStringLiteral("bodyDrives"),          QStringLiteral("运动体六自由度驱动")},
                {QStringLiteral("springs"),             QStringLiteral("弹簧阻尼器")},
                {QStringLiteral("softStops"),           QStringLiteral("单向/双向止挡")},
                {QStringLiteral("tensionCables"),       QStringLiteral("只拉柔性绳索")},
                {QStringLiteral("vectorForces"),        QStringLiteral("载荷力元与衬套")},
                {QStringLiteral("contacts"),            QStringLiteral("三维实体接触力")},
                {QStringLiteral("sensors"),             QStringLiteral("运动传感器")},
                {QStringLiteral("controllers"),         QStringLiteral("PID 闭环控制器")},
                {QStringLiteral("controlInputs"),       QStringLiteral("外部控制输入")},
                {QStringLiteral("hydraulicCylinders"),  QStringLiteral("双作用液压缸")},
                {QStringLiteral("hydraulicMotors"),     QStringLiteral("液压马达")},
                {QStringLiteral("hydraulicNodes"),      QStringLiteral("液压容腔与油源节点")},
                {QStringLiteral("hydraulicComponents"), QStringLiteral("液压泵/阀/附件")},
                {QStringLiteral("electricMotors"),      QStringLiteral("永磁同步伺服电机")},
                {QStringLiteral("powerSupplies"),       QStringLiteral("直流母线电源")},
                {QStringLiteral("inverters"),           QStringLiteral("三相伺服逆变器")},
                {QStringLiteral("ehaActuators"),        QStringLiteral("电液集成作动器 (EHA)")},
                {QStringLiteral("emaActuators"),        QStringLiteral("机电集成作动器 (EMA)")},
                {QStringLiteral("scenarios"),           QStringLiteral("多体求解方案设置")}
            };
            return kTitles.value(col, QStringLiteral("参数设置"));
        }

        QString localizeFieldKey(const QString& key)
        {
            static const QMap<QString, QString> kLabels{
                {QStringLiteral("name"),               QStringLiteral("名称:")},
                {QStringLiteral("enabled"),            QStringLiteral("启用状态:")},
                {QStringLiteral("isFixed"),            QStringLiteral("固定为机架:")},
                {QStringLiteral("useCustomMass"),      QStringLiteral("自定义质量属性:")},
                {QStringLiteral("mass"),               QStringLiteral("质量 (kg):")},
                {QStringLiteral("centerOfMass"),       QStringLiteral("质心坐标 (mm):")},
                {QStringLiteral("jointType"),          QStringLiteral("运动副类型:")},
                {QStringLiteral("actionBodyId"),       QStringLiteral("活动运动体:")},
                {QStringLiteral("baseBodyId"),         QStringLiteral("基准运动体:")},
                {QStringLiteral("targetBodyId"),       QStringLiteral("目标运动体:")},
                {QStringLiteral("referenceBodyId"),    QStringLiteral("参考运动体:")},
                {QStringLiteral("bodyId"),             QStringLiteral("所属运动体:")},
                {QStringLiteral("bodyIId"),            QStringLiteral("连接体 I:")},
                {QStringLiteral("bodyJId"),            QStringLiteral("连接体 J:")},
                {QStringLiteral("targetJointId"),      QStringLiteral("关联运动副:")},
                {QStringLiteral("jointId"),            QStringLiteral("关联运动副:")},
                {QStringLiteral("firstJointId"),       QStringLiteral("主动运动副:")},
                {QStringLiteral("secondJointId"),      QStringLiteral("从动运动副:")},
                {QStringLiteral("targetDriveId"),      QStringLiteral("受控驱动:")},
                {QStringLiteral("feedbackSensorId"),   QStringLiteral("反馈传感器:")},
                {QStringLiteral("origin"),             QStringLiteral("作用点坐标 (mm):")},
                {QStringLiteral("actionPoint"),        QStringLiteral("作用点坐标 (mm):")},
                {QStringLiteral("localPosition"),      QStringLiteral("空间位置 (mm):")},
                {QStringLiteral("position"),           QStringLiteral("空间位置 (mm):")},
                {QStringLiteral("localI"),             QStringLiteral("连接点 I (mm):")},
                {QStringLiteral("localJ"),             QStringLiteral("连接点 J (mm):")},
                {QStringLiteral("axis"),               QStringLiteral("主轴向向量:")},
                {QStringLiteral("direction"),          QStringLiteral("方向向量:")},
                {QStringLiteral("secondAxis"),         QStringLiteral("副轴向向量:")},
                {QStringLiteral("vector"),             QStringLiteral("力/力矩矢量:")},
                {QStringLiteral("magnitude"),          QStringLiteral("载荷幅值:")},
                {QStringLiteral("magnitudeMode"),      QStringLiteral("幅值模式:")},
                {QStringLiteral("directionMode"),      QStringLiteral("方向参考系:")},
                {QStringLiteral("gravity"),            QStringLiteral("重力加速度 (mm/s²):")},
                {QStringLiteral("stiffness"),          QStringLiteral("刚度系数 (N/mm):")},
                {QStringLiteral("damping"),            QStringLiteral("阻尼系数 (N·s/mm):")},
                {QStringLiteral("materialDamping"),    QStringLiteral("材料阻尼系数:")},
                {QStringLiteral("freeValue"),          QStringLiteral("自由长度/角度:")},
                {QStringLiteral("installValue"),       QStringLiteral("安装长度/角度:")},
                {QStringLiteral("freeLength"),         QStringLiteral("自由长度 (mm):")},
                {QStringLiteral("preload"),            QStringLiteral("预紧力 (N):")},
                {QStringLiteral("pitch"),              QStringLiteral("螺距 (mm/rev):")},
                {QStringLiteral("gearRatio"),          QStringLiteral("齿轮传动比:")},
                {QStringLiteral("ratio"),              QStringLiteral("传动比:")},
                {QStringLiteral("controlMode"),        QStringLiteral("控制方式:")},
                {QStringLiteral("motionType"),         QStringLiteral("驱动自由度:")},
                {QStringLiteral("functionType"),       QStringLiteral("驱动函数:")},
                {QStringLiteral("constantValue"),      QStringLiteral("给定幅值:")},
                {QStringLiteral("expression"),         QStringLiteral("给定值/函数表达式:")},
                {QStringLiteral("modeCount"),          QStringLiteral("保留主模态阶数:")},
                {QStringLiteral("connectionRadius"),   QStringLiteral("孔口耦合半径 (mm):")},
                {QStringLiteral("modalDampingRatio"),  QStringLiteral("模态阻尼比:")},
                {QStringLiteral("staticFriction"),     QStringLiteral("静摩擦系数:")},
                {QStringLiteral("dynamicFriction"),    QStringLiteral("动摩擦系数:")},
                {QStringLiteral("sensorType"),         QStringLiteral("传感物理量:")},
                {QStringLiteral("variable"),           QStringLiteral("测量分量:")},
                {QStringLiteral("kp"),                 QStringLiteral("比例增益 Kp:")},
                {QStringLiteral("ki"),                 QStringLiteral("积分增益 Ki:")},
                {QStringLiteral("kd"),                 QStringLiteral("微分增益 Kd:")},
                {QStringLiteral("targetValue"),        QStringLiteral("目标设定值:")},
                {QStringLiteral("setpoint"),           QStringLiteral("目标设定值:")},
                {QStringLiteral("analysisType"),       QStringLiteral("分析模式:")},
                {QStringLiteral("endTime"),            QStringLiteral("仿真终止时间 (s):")},
                {QStringLiteral("stepSize"),           QStringLiteral("输出时间步长 (s):")},
                {QStringLiteral("integratorType"),     QStringLiteral("时间积分器:")},
                {QStringLiteral("integratorAlpha"),    QStringLiteral("HHT 数值阻尼 α:")},
                {QStringLiteral("integratorTol"),      QStringLiteral("收敛容差:")},
                {QStringLiteral("integratorMaxIters"), QStringLiteral("单步最大迭代:")},
                {QStringLiteral("integrator"),         QStringLiteral("时间积分器:")},
                {QStringLiteral("tolerance"),          QStringLiteral("收敛容差:")},
                {QStringLiteral("maxIterations"),      QStringLiteral("单步最大迭代:")}
            };
            return kLabels.value(key, key + QStringLiteral(":"));
        }

        QString referenceCollectionForKey(const QString& key, bool& outAllowGround)
        {
            outAllowGround = false;
            if (key == QLatin1String("baseBodyId") || key == QLatin1String("referenceBodyId") ||
                key == QLatin1String("bodyIId")    || key == QLatin1String("bodyJId"))
            {
                outAllowGround = true;
                return QStringLiteral("bodies");
            }
            if (key == QLatin1String("actionBodyId") || key == QLatin1String("targetBodyId") ||
                key == QLatin1String("bodyId"))
            {
                return QStringLiteral("bodies");
            }
            if (key == QLatin1String("targetJointId") || key == QLatin1String("jointId") ||
                key == QLatin1String("firstJointId")  || key == QLatin1String("secondJointId"))
            {
                return QStringLiteral("joints");
            }
            if (key == QLatin1String("targetDriveId"))
                return QStringLiteral("drives");
            if (key == QLatin1String("feedbackSensorId"))
                return QStringLiteral("sensors");
            if (key.endsWith(QStringLiteral("NodeId")))
                return QStringLiteral("hydraulicNodes");
            return QString();
        }
    }

    void MxMotionWorkbench::openEntityEditorPanel(const QString& collection, int id)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(collection, id);
        if (row.isEmpty())
            return;

        m_activeEditCollection = collection;
        m_activeEditEntityId = id;
        MotionOcc::completeNativeTypedRecord(row, collection, m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setProperty("mxSurface", true);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        auto* rootLay = new QVBoxLayout(content);
        rootLay->setContentsMargins(6, 6, 6, 8);
        rootLay->setSpacing(6);

        // 顶部折叠区：智能视口捕捉与实体基本参数
        auto* mainSec = new MechMainWindow::FoldSection(
            collectionDisplayTitle(collection), content, QColor(), true);
        auto* formHost = new QWidget(mainSec);
        auto* form = new QFormLayout(formHost);
        form->setContentsMargins(2, 4, 2, 4);
        form->setSpacing(5);

        // 用于三维视口点击圆孔/顶点自动回填的控件引用
        QComboBox* pickTargetBodyCombo = nullptr;
        QDoubleSpinBox* pickOriginSpins[3] = {nullptr, nullptr, nullptr};
        QDoubleSpinBox* pickAxisSpins[3]   = {nullptr, nullptr, nullptr};

        QMap<QString, MotionOcc::NativeFieldReader> readers;

        auto createCommercialField = [&](QFormLayout* targetForm,
                                         const QString& key,
                                         const QJsonValue& val) -> MotionOcc::NativeFieldReader {
            // 隐藏底层内部数组或已由关联属性自动管理的冗余键
            const QString labelText = localizeFieldKey(key);

            bool allowGround = false;
            const QString refCol = referenceCollectionForKey(key, allowGround);
            if (!refCol.isEmpty())
            {
                auto* cmb = new QComboBox(targetForm->parentWidget());
                if (allowGround)
                    cmb->addItem(QStringLiteral("大地机架 (Ground)"), -1);
                for (const auto& ev : m_motionDoc.collection(refCol))
                {
                    const auto eo = ev.toObject();
                    const int eid = eo.value(QStringLiteral("id")).toInt(-1);
                    const QString ename = eo.value(QStringLiteral("name")).toString(QStringLiteral("#%1").arg(eid + 1));
                    cmb->addItem(ename, eid);
                }
                const int curRef = val.toInt(allowGround ? -1 : 0);
                const int idx = cmb->findData(curRef);
                if (idx >= 0)
                    cmb->setCurrentIndex(idx);

                if ((key == QLatin1String("actionBodyId") || key == QLatin1String("targetBodyId") ||
                     key == QLatin1String("bodyId") || key == QLatin1String("bodyIId")) && !pickTargetBodyCombo)
                {
                    pickTargetBodyCombo = cmb;
                }

                targetForm->addRow(labelText, cmb);
                return [cmb]() -> QJsonValue {
                    return cmb->currentData().isValid() ? cmb->currentData().toInt() : -1;
                };
            }

            if (key == QLatin1String("analysisType"))
            {
                auto* cmb = new QComboBox(targetForm->parentWidget());
                cmb->addItem(QStringLiteral("瞬态动力学分析"), QStringLiteral("Dynamic"));
                cmb->addItem(QStringLiteral("纯运动学分析"),   QStringLiteral("Kinematic"));
                cmb->addItem(QStringLiteral("准静态平衡分析"), QStringLiteral("QuasiStatic"));
                const int idx = cmb->findData(val.toString(QStringLiteral("Dynamic")));
                if (idx >= 0) cmb->setCurrentIndex(idx);
                targetForm->addRow(labelText, cmb);
                return [cmb]() -> QJsonValue { return cmb->currentData().toString(); };
            }

            if (key == QLatin1String("jointType"))
            {
                auto* cmb = new QComboBox(targetForm->parentWidget());
                static const std::pair<const char*, const char*> kJointTypes[] = {
                    {"Revolute", "旋转副"}, {"Translational", "移动副"}, {"Cylindrical", "柱面副"},
                    {"Spherical", "球面副"}, {"Fixed", "固定副"}, {"Universal", "万向节"},
                    {"ConstantVelocity", "恒速副"}, {"Screw", "螺纹副"}, {"Planar", "平面副"},
                    {"PointLine", "点线副"}, {"PointPlane", "点面副"}, {"PointOnSurface", "点在面上副"},
                    {"PointOnCurve", "点在线上副"}, {"CurveOnCurve", "线在线上副"},
                    {"Parallel", "平行约束"}, {"Perpendicular", "垂直约束"}, {"Direction", "方向约束"}
                };
                for (const auto& pr : kJointTypes)
                    cmb->addItem(QString::fromUtf8(pr.second), QString::fromLatin1(pr.first));
                const int idx = cmb->findData(val.toString(QStringLiteral("Revolute")));
                if (idx >= 0) cmb->setCurrentIndex(idx);
                targetForm->addRow(labelText, cmb);
                return [cmb]() -> QJsonValue { return cmb->currentData().toString(); };
            }

            if (key == QLatin1String("controlMode"))
            {
                auto* cmb = new QComboBox(targetForm->parentWidget());
                cmb->addItem(QStringLiteral("速度控制"), QStringLiteral("Velocity"));
                cmb->addItem(QStringLiteral("位置控制"), QStringLiteral("Position"));
                cmb->addItem(QStringLiteral("力/力矩控制"), QStringLiteral("Torque"));
                const int idx = cmb->findData(val.toString(QStringLiteral("Velocity")));
                if (idx >= 0) cmb->setCurrentIndex(idx);
                targetForm->addRow(labelText, cmb);
                return [cmb]() -> QJsonValue { return cmb->currentData().toString(); };
            }

            if (val.isBool())
            {
                auto* chk = new QCheckBox(QStringLiteral("启用"), targetForm->parentWidget());
                chk->setChecked(val.toBool());
                targetForm->addRow(labelText, chk);
                return [chk]() -> QJsonValue { return chk->isChecked(); };
            }

            if (val.isObject() && val.toObject().contains(QStringLiteral("x")) &&
                val.toObject().contains(QStringLiteral("y")) && val.toObject().contains(QStringLiteral("z")))
            {
                const QJsonObject vo = val.toObject();
                auto* vecRow = new QWidget(targetForm->parentWidget());
                auto* hl = new QHBoxLayout(vecRow);
                hl->setContentsMargins(0, 0, 0, 0);
                hl->setSpacing(3);
                QDoubleSpinBox* sp[3] = {nullptr, nullptr, nullptr};
                const char* keys[3] = {"x", "y", "z"};
                for (int d = 0; d < 3; ++d)
                {
                    sp[d] = new QDoubleSpinBox(vecRow);
                    sp[d]->setRange(-1.0e7, 1.0e7);
                    sp[d]->setDecimals(key.contains(QStringLiteral("axis"), Qt::CaseInsensitive) ? 3 : 2);
                    sp[d]->setValue(vo.value(QLatin1String(keys[d])).toDouble(0.0));
                    hl->addWidget(sp[d], 1);
                }

                if ((key == QLatin1String("origin") || key == QLatin1String("actionPoint") ||
                     key == QLatin1String("localPosition") || key == QLatin1String("position") ||
                     key == QLatin1String("localI")) &&
                    !pickOriginSpins[0])
                {
                    for (int d = 0; d < 3; ++d) pickOriginSpins[d] = sp[d];
                }
                else if (key == QLatin1String("axis") && !pickAxisSpins[0])
                {
                    for (int d = 0; d < 3; ++d) pickAxisSpins[d] = sp[d];
                }

                targetForm->addRow(labelText, vecRow);
                return [s0 = sp[0], s1 = sp[1], s2 = sp[2]]() -> QJsonValue {
                    return QJsonObject{
                        {QStringLiteral("x"), s0->value()},
                        {QStringLiteral("y"), s1->value()},
                        {QStringLiteral("z"), s2->value()}
                    };
                };
            }

            if (val.isDouble())
            {
                const double dv = val.toDouble();
                if (key.endsWith(QStringLiteral("Count")) || key == QLatin1String("maxIterations"))
                {
                    auto* sp = new QSpinBox(targetForm->parentWidget());
                    sp->setRange(0, 100000);
                    sp->setValue(static_cast<int>(std::lround(dv)));
                    targetForm->addRow(labelText, sp);
                    return [sp]() -> QJsonValue { return sp->value(); };
                }
                auto* dsp = new QDoubleSpinBox(targetForm->parentWidget());
                dsp->setRange(-1.0e9, 1.0e9);
                dsp->setDecimals((std::abs(dv) > 0.0 && std::abs(dv) < 0.01) ? 6 : 3);
                dsp->setValue(dv);
                targetForm->addRow(labelText, dsp);
                return [dsp]() -> QJsonValue { return dsp->value(); };
            }

            auto* edt = new QLineEdit(val.toString(), targetForm->parentWidget());
            targetForm->addRow(labelText, edt);
            return [edt]() -> QJsonValue { return edt->text().trimmed(); };
        };

        // 名称行始终置顶
        readers.insert(QStringLiteral("name"),
                       createCommercialField(form, QStringLiteral("name"), row.value(QStringLiteral("name"))));

        const QSet<QString> handled = MotionOcc::addNativeTypedFields(
            formHost, form, row, collection, m_motionDoc, createCommercialField, readers);

        // 补充尚未被通用构建器覆盖的标量/向量业务字段（跳过底层网格大数组）
        static const QSet<QString> kSkipInternalKeys{
            QStringLiteral("id"), QStringLiteral("name"), QStringLiteral("mesh"),
            QStringLiteral("inertia"), QStringLiteral("inertiaConvention"),
            QStringLiteral("curveEdgeIds"), QStringLiteral("curveIEdgeIds"),
            QStringLiteral("curveJEdgeIds"), QStringLiteral("surfaceFaceIds")
        };
        for (auto it = row.constBegin(); it != row.constEnd(); ++it)
        {
            if (handled.contains(it.key()) || kSkipInternalKeys.contains(it.key()) || readers.contains(it.key()))
                continue;
            if (it.value().isArray())
                continue;
            readers.insert(it.key(), createCommercialField(form, it.key(), it.value()));
        }

        mainSec->addRow(formHost, static_cast<QWidget*>(nullptr));
        rootLay->addWidget(mainSec);

        // 若该面板含空间位置或轴向字段，启用三维视口一键圆孔/参考点智能拾取联动！
        if (pickOriginSpins[0] || pickAxisSpins[0] || pickTargetBodyCombo)
        {
            auto* pickHintLbl = new QLabel(
                QStringLiteral("提示：直接点击三维视口中的圆孔、轴颈或顶点，可自动填入轴心位置与方向向量。"), content);
            pickHintLbl->setWordWrap(true);
            rootLay->addWidget(pickHintLbl);

            m_activePanelPickReceiver = [=](const MxMotionCore::MxNextMotionBridge::SmartJointPickSeed& seed) -> bool {
                if (pickOriginSpins[0])
                {
                    pickOriginSpins[0]->setValue(seed.originMm.x());
                    pickOriginSpins[1]->setValue(seed.originMm.y());
                    pickOriginSpins[2]->setValue(seed.originMm.z());
                }
                if (pickAxisSpins[0])
                {
                    pickAxisSpins[0]->setValue(seed.axisDir.x());
                    pickAxisSpins[1]->setValue(seed.axisDir.y());
                    pickAxisSpins[2]->setValue(seed.axisDir.z());
                }
                if (pickTargetBodyCombo && seed.bodyId >= 0)
                {
                    const int bIdx = pickTargetBodyCombo->findData(seed.bodyId);
                    if (bIdx >= 0)
                        pickTargetBodyCombo->setCurrentIndex(bIdx);
                }
                return true;
            };
        }
        else
        {
            m_activePanelPickReceiver = nullptr;
        }

        // 底部操作按钮排：[确定保存]  [立即求解(仅方案面板)]  [返回]
        auto* btnBar = new QWidget(content);
        auto* btnLay = new QHBoxLayout(btnBar);
        btnLay->setContentsMargins(2, 4, 2, 2);
        btnLay->setSpacing(6);

        auto* btnApply = new QPushButton(QStringLiteral("应用保存"), btnBar);
        auto* btnClose = new QPushButton(QStringLiteral("返回"), btnBar);
        btnApply->setFixedHeight(26);
        btnClose->setFixedHeight(26);
        btnLay->addWidget(btnApply, 1);

        if (collection == QLatin1String("scenarios"))
        {
            auto* btnSolveNow = new QPushButton(QStringLiteral("保存并求解"), btnBar);
            btnSolveNow->setFixedHeight(26);
            btnLay->addWidget(btnSolveNow, 1);
            connect(btnSolveNow, &QPushButton::clicked, this, [=] {
                QJsonObject updated = row;
                for (auto it = readers.cbegin(); it != readers.cend(); ++it)
                    updated[it.key()] = it.value()();
                MotionOcc::NativeMotionDocument next = m_motionDoc;
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, updated);
                commitMotionDocument(std::move(next), QStringLiteral("更新求解方案"));
                QString err;
                if (runSolveScenario(id, &err))
                    openAnimationAndContourPanel(false);
            });
        }
        btnLay->addWidget(btnClose);
        rootLay->addWidget(btnBar);
        rootLay->addStretch(1);

        connect(btnApply, &QPushButton::clicked, this, [=] {
            QJsonObject updated = row;
            for (auto it = readers.cbegin(); it != readers.cend(); ++it)
                updated[it.key()] = it.value()();
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, updated);
            commitMotionDocument(std::move(next),
                QStringLiteral("编辑 %1").arg(updated.value(QStringLiteral("name")).toString()));
        });
        connect(btnClose, &QPushButton::clicked, this, [=] {
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        scroll->setWidget(content);
        panelHost->setMainWidget(scroll);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openAnimationAndContourPanel(bool defaultToVonMisesStress)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        if (defaultToVonMisesStress)
        {
            m_contourQuantity = MxMotionCore::FlexDynamicQuantity::VonMisesStress;
            jumpToPeakFlexHotspotFrame();
        }
        syncViewportSymbolsAndPostFrame();

        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setProperty("mxSurface", true);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        auto* rootLay = new QVBoxLayout(content);
        rootLay->setContentsMargins(6, 6, 6, 8);
        rootLay->setSpacing(6);

        const int totalFrames = m_hasSolvedResult ? static_cast<int>(m_lastResult.frames.size()) : 0;

        // 分组 1：动画回放控制
        auto* playSec = new MechMainWindow::FoldSection(QStringLiteral("运动动画回放"), content, QColor(), true);
        auto* transportRow = new QWidget(playSec);
        auto* trLay = new QHBoxLayout(transportRow);
        trLay->setContentsMargins(0, 0, 0, 0);
        trLay->setSpacing(4);

        auto* btnFirst = new QPushButton(QStringLiteral("首帧"), transportRow);
        auto* btnPlay  = new QPushButton(isAnimationPlaying() ? QStringLiteral("暂停") : QStringLiteral("播放"), transportRow);
        auto* btnLast  = new QPushButton(QStringLiteral("末帧"), transportRow);
        auto* btnPeak  = new QPushButton(QStringLiteral("峰值"), transportRow);
        for (auto* b : {btnFirst, btnPlay, btnLast, btnPeak})
        {
            b->setFixedHeight(24);
            b->setMinimumWidth(36);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setStyleSheet(QStringLiteral("padding: 1px 4px; min-width: 32px;"));
        }
        trLay->addWidget(btnFirst, 1);
        trLay->addWidget(btnPlay, 1);
        trLay->addWidget(btnLast, 1);
        trLay->addWidget(btnPeak, 1);

        auto* frameSlider = new QSlider(Qt::Horizontal, playSec);
        frameSlider->setRange(0, std::max(0, totalFrames - 1));
        auto* timeLbl = new QLabel(
            m_hasSolvedResult
                ? QStringLiteral("%1 s  (共 %2 帧)").arg(m_currentAnimTimeSec, 0, 'f', 3).arg(totalFrames)
                : QStringLiteral("尚未生成求解结果"),
            playSec);

        auto* speedCombo = new QComboBox(playSec);
        speedCombo->addItem(QStringLiteral("0.25× 慢放"), 0.25);
        speedCombo->addItem(QStringLiteral("0.5× 慢放"),  0.50);
        speedCombo->addItem(QStringLiteral("1.0× 常速"),  1.00);
        speedCombo->addItem(QStringLiteral("2.0× 倍速"),  2.00);
        speedCombo->addItem(QStringLiteral("4.0× 快放"),  4.00);
        speedCombo->setCurrentIndex(2);

        playSec->addRow(QStringLiteral("播放控制:"), transportRow);
        playSec->addRow(QStringLiteral("时间进度:"), frameSlider);
        playSec->addRow(QStringLiteral("当前时刻:"), timeLbl);
        playSec->addRow(QStringLiteral("回放倍速:"), speedCombo);
        rootLay->addWidget(playSec);

        // 分组 2：柔性体云图与变形放大（20 种物理量）
        auto* contourSec = new MechMainWindow::FoldSection(QStringLiteral("云图与弹性变形显示"), content, QColor(), true);
        auto* qtyCombo = new QComboBox(contourSec);
        int initQtyIdx = 0;
        const auto& allQ = MxMotionCore::allFlexQuantities();
        for (std::size_t i = 0; i < allQ.size(); ++i)
        {
            const QString uStr = (allQ[i].unit == QLatin1String("-"))
                ? allQ[i].displayName
                : QStringLiteral("%1 (%2)").arg(allQ[i].displayName, allQ[i].unit);
            qtyCombo->addItem(uStr, static_cast<int>(allQ[i].quantity));
            if (allQ[i].quantity == m_contourQuantity)
                initQtyIdx = static_cast<int>(i);
        }
        qtyCombo->setCurrentIndex(initQtyIdx);

        auto* cmapCombo = new QComboBox(contourSec);
        cmapCombo->addItem(QStringLiteral("工程彩虹色标 (Rainbow)"), static_cast<int>(MxRender::ContourColormapKind::CaeRainbow));
        cmapCombo->addItem(QStringLiteral("高对比光谱 (Turbo)"),     static_cast<int>(MxRender::ContourColormapKind::Turbo));
        cmapCombo->addItem(QStringLiteral("科研均匀色标 (Viridis)"), static_cast<int>(MxRender::ContourColormapKind::Viridis));
        cmapCombo->addItem(QStringLiteral("正负对称色标 (CoolWarm)"),static_cast<int>(MxRender::ContourColormapKind::CoolWarm));
        cmapCombo->setCurrentIndex(static_cast<int>(m_colormapKind));
        for (auto* cb : {speedCombo, qtyCombo, cmapCombo})
        {
            cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            cb->setMinimumContentsLength(8);
        }

        auto* isoBandChk = new QCheckBox(QStringLiteral("12 级离散等值色带"), contourSec);
        isoBandChk->setChecked(m_discreteIsoBands);

        auto* wireChk = new QCheckBox(QStringLiteral("叠加变形单元网格线"), contourSec);
        wireChk->setChecked(m_host.postRenderState ? m_host.postRenderState->showDeformedWireframe : true);

        auto* scaleSpin = new QDoubleSpinBox(contourSec);
        scaleSpin->setRange(1.0, 500.0);
        scaleSpin->setDecimals(1);
        scaleSpin->setSuffix(QStringLiteral(" ×"));
        scaleSpin->setValue(m_deformScale);

        auto* hotspotLbl = new QLabel(
            m_latestHotspotReport.valid
                ? QStringLiteral("%1 %2 @ %3 s (节点 #%4)")
                      .arg(m_latestHotspotReport.peakAbsSignedValue, 0, 'g', 4)
                      .arg(m_latestHotspotReport.unit)
                      .arg(m_latestHotspotReport.peakTimeSec, 0, 'f', 3)
                      .arg(m_latestHotspotReport.resolvedNodeIndex + 1)
                : QStringLiteral("-"),
            contourSec);
        hotspotLbl->setWordWrap(true);

        contourSec->addRow(QStringLiteral("云图物理量:"), qtyCombo);
        contourSec->addRow(QStringLiteral("色标方案:"),   cmapCombo);
        contourSec->addRow(QStringLiteral("色带样式:"),   isoBandChk);
        contourSec->addRow(QStringLiteral("网格叠加:"),   wireChk);
        contourSec->addRow(QStringLiteral("变形倍率:"),   scaleSpin);
        contourSec->addRow(QStringLiteral("全时程峰值:"), hotspotLbl);
        rootLay->addWidget(contourSec);

        // 分组 3：三维符号与同步曲线窗
        auto* symSec = new MechMainWindow::FoldSection(QStringLiteral("三维符号与响应曲线"), content, QColor(), true);
        auto* symChk = new QCheckBox(QStringLiteral("显示运动副、弹簧与载荷符号"), symSec);
        symChk->setChecked(m_host.postRenderState ? m_host.postRenderState->showMultibodySymbols : true);
        auto* trailChk = new QCheckBox(QStringLiteral("显示运动体质心空间轨迹"), symSec);
        trailChk->setChecked(m_showTrajectories);

        auto* curveBtnRow = new QWidget(symSec);
        auto* cbLay = new QHBoxLayout(curveBtnRow);
        cbLay->setContentsMargins(0, 0, 0, 0);
        cbLay->setSpacing(6);
        auto* btnOpenTimeCurve = new QPushButton(QStringLiteral("时程响应曲线"), curveBtnRow);
        auto* btnOpenFftCurve  = new QPushButton(QStringLiteral("FFT 频谱分析"), curveBtnRow);
        for (auto* b : {btnOpenTimeCurve, btnOpenFftCurve})
        {
            b->setFixedHeight(25);
            b->setMinimumWidth(80);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setStyleSheet(QStringLiteral("padding: 1px 6px; min-width: 72px;"));
        }
        cbLay->addWidget(btnOpenTimeCurve, 1);
        cbLay->addWidget(btnOpenFftCurve, 1);

        symSec->addRow(QStringLiteral("多体符号:"), symChk);
        symSec->addRow(QStringLiteral("运动轨迹:"), trailChk);
        symSec->addRow(curveBtnRow, static_cast<QWidget*>(nullptr));
        for (auto* sec : {playSec, contourSec, symSec})
            sec->layout()->setSizeConstraint(QLayout::SetDefaultConstraint);
        rootLay->addWidget(symSec);
        rootLay->addStretch(1);

        connect(btnFirst, &QPushButton::clicked, this, [=] {
            setAnimationPlaying(false);
            btnPlay->setText(QStringLiteral("播放"));
            seekAnimationFrame(0);
            frameSlider->setValue(0);
            timeLbl->setText(QStringLiteral("%1 s  (共 %2 帧)").arg(m_currentAnimTimeSec, 0, 'f', 3).arg(totalFrames));
        });
        connect(btnLast, &QPushButton::clicked, this, [=] {
            setAnimationPlaying(false);
            btnPlay->setText(QStringLiteral("播放"));
            const int last = std::max(0, totalFrames - 1);
            seekAnimationFrame(last);
            frameSlider->setValue(last);
            timeLbl->setText(QStringLiteral("%1 s  (共 %2 帧)").arg(m_currentAnimTimeSec, 0, 'f', 3).arg(totalFrames));
        });
        connect(btnPlay, &QPushButton::clicked, this, [=] {
            const bool nextPlay = !isAnimationPlaying();
            setAnimationPlaying(nextPlay);
            btnPlay->setText(nextPlay ? QStringLiteral("暂停") : QStringLiteral("播放"));
        });
        connect(btnPeak, &QPushButton::clicked, this, [=] {
            setAnimationPlaying(false);
            btnPlay->setText(QStringLiteral("播放"));
            if (jumpToPeakFlexHotspotFrame())
            {
                frameSlider->setValue(m_latestHotspotReport.peakFrameIndex);
                timeLbl->setText(QStringLiteral("%1 s  [峰值帧 #%2]")
                    .arg(m_currentAnimTimeSec, 0, 'f', 3)
                    .arg(m_latestHotspotReport.peakFrameIndex + 1));
            }
        });
        connect(frameSlider, &QSlider::valueChanged, this, [=](int fIdx) {
            seekAnimationFrame(fIdx);
            timeLbl->setText(QStringLiteral("%1 s  (帧 %2/%3)")
                .arg(m_currentAnimTimeSec, 0, 'f', 3).arg(fIdx + 1).arg(totalFrames));
        });
        connect(speedCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [=] {
            m_playSpeed = speedCombo->currentData().isValid() ? speedCombo->currentData().toDouble() : 1.0;
        });
        connect(qtyCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [=] {
            setContourQuantity(static_cast<MxMotionCore::FlexDynamicQuantity>(qtyCombo->currentData().toInt()));
            if (m_hasSolvedResult && !m_lastResult.flexBodies.empty() && !m_flexEvaluators.empty())
            {
                const auto g = m_flexEvaluators.front().evaluateVirtualGauge(
                    m_lastResult.flexBodies.front(), m_lastResult.frames, m_contourQuantity, -1);
                if (g.valid)
                {
                    m_latestHotspotReport = g;
                    hotspotLbl->setText(QStringLiteral("%1 %2 @ %3 s (节点 #%4)")
                        .arg(g.peakAbsSignedValue, 0, 'g', 4).arg(g.unit)
                        .arg(g.peakTimeSec, 0, 'f', 3).arg(g.resolvedNodeIndex + 1));
                }
            }
        });
        connect(cmapCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [=] {
            setContourColormap(static_cast<MxRender::ContourColormapKind>(cmapCombo->currentData().toInt()),
                               isoBandChk->isChecked());
        });
        connect(isoBandChk, &QCheckBox::toggled, this, [=](bool on) {
            setContourColormap(m_colormapKind, on);
        });
        connect(wireChk, &QCheckBox::toggled, this, [=](bool on) {
            if (m_host.postRenderState)
                m_host.postRenderState->showDeformedWireframe = on;
            syncViewportSymbolsAndPostFrame();
        });
        connect(scaleSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [=](double val) {
            setDeformationScale(val);
        });
        connect(symChk, &QCheckBox::toggled, this, [=](bool on) {
            if (m_host.postRenderState)
                m_host.postRenderState->showMultibodySymbols = on;
            syncViewportSymbolsAndPostFrame();
        });
        connect(trailChk, &QCheckBox::toggled, this, [=](bool on) {
            m_showTrajectories = on;
            syncViewportSymbolsAndPostFrame();
        });
        connect(btnOpenTimeCurve, &QPushButton::clicked, this, [this] { showCurvePlotDock(false); });
        connect(btnOpenFftCurve,  &QPushButton::clicked, this, [this] { showCurvePlotDock(true); });

        scroll->setWidget(content);
        panelHost->setMainWidget(scroll);
        panelHost->activatePanelDock();
    }

    void MxMotionWorkbench::openModalInspectorPanel(int autoFlexId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QString err;
        MotionOcc::RigidFlexResult modalRes;
        if (!inspectAutoFlexModes(autoFlexId, modalRes, &err))
        {
            logMessage(QStringLiteral("[模态检查器] ") + err);
            return;
        }

        m_modalPreviewData = std::move(modalRes);
        m_modalPreviewModeIdx = 0;
        m_modalPreviewPhase = 0.0;
        m_modalPreviewActive = true;
        syncViewportSymbolsAndPostFrame();

        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setProperty("mxSurface", true);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        auto* rootLay = new QVBoxLayout(content);
        rootLay->setContentsMargins(6, 6, 6, 8);
        rootLay->setSpacing(6);

        auto* modalSec = new MechMainWindow::FoldSection(QStringLiteral("柔性体固有模态振型"), content, QColor(), true);
        auto* table = new QTableWidget(static_cast<int>(m_modalPreviewData.modalBasis.frequenciesHz.size()), 3, modalSec);
        table->setHorizontalHeaderLabels({QStringLiteral("阶次"), QStringLiteral("固有频率 (Hz)"), QStringLiteral("模态类型")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->setVisible(false);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setMinimumHeight(210);

        const int totalM = static_cast<int>(m_modalPreviewData.modalBasis.frequenciesHz.size());
        const int resM = m_modalPreviewData.modalBasis.residualModeCount;
        for (int m = 0; m < totalM; ++m)
        {
            const bool isRes = (m >= totalM - resM);
            table->setItem(m, 0, new QTableWidgetItem(QStringLiteral("第 %1 阶").arg(m + 1)));
            table->setItem(m, 1, new QTableWidgetItem(QString::number(m_modalPreviewData.modalBasis.frequenciesHz[static_cast<std::size_t>(m)], 'f', 2)));
            table->setItem(m, 2, new QTableWidgetItem(isRes ? QStringLiteral("静力残余模态") : QStringLiteral("固定界面主模态")));
        }
        if (totalM > 0)
            table->selectRow(0);

        auto* ampSpin = new QDoubleSpinBox(modalSec);
        ampSpin->setRange(1.0, 200.0);
        ampSpin->setSuffix(QStringLiteral(" ×"));
        ampSpin->setValue(m_deformScale);

        auto* btnAnimMode = new QPushButton(QStringLiteral("动态振型演示"), modalSec);
        btnAnimMode->setCheckable(true);
        btnAnimMode->setFixedHeight(25);

        auto* btnExitMode = new QPushButton(QStringLiteral("退出振型预览"), modalSec);
        btnExitMode->setFixedHeight(25);

        modalSec->addRow(table, static_cast<QWidget*>(nullptr));
        modalSec->addRow(QStringLiteral("振型幅值:"), ampSpin);
        modalSec->addRow(btnAnimMode, static_cast<QWidget*>(nullptr));
        modalSec->addRow(btnExitMode, static_cast<QWidget*>(nullptr));
        rootLay->addWidget(modalSec);
        rootLay->addStretch(1);

        connect(table, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
            if (row >= 0)
            {
                m_modalPreviewModeIdx = row;
                m_modalPreviewPhase = 0.0;
                syncViewportSymbolsAndPostFrame();
            }
        });
        connect(ampSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
            setDeformationScale(v);
        });
        connect(btnAnimMode, &QPushButton::toggled, this, [this](bool on) {
            setAnimationPlaying(on);
        });
        connect(btnExitMode, &QPushButton::clicked, this, [this] {
            setAnimationPlaying(false);
            m_modalPreviewActive = false;
            syncViewportSymbolsAndPostFrame();
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        });

        scroll->setWidget(content);
        panelHost->setMainWidget(scroll);
        panelHost->activatePanelDock();
    }
}
