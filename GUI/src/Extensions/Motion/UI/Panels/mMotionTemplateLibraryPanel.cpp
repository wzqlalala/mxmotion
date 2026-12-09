#pragma execution_character_set("utf-8")

#include "mMotionTemplateLibraryPanel.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionDocument.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        ModelData::mModelData* activeTemplateModel()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            return vm ? vm->getModelData() : nullptr;
        }

        QJsonObject vec3Obj(double x, double y, double z)
        {
            return QJsonObject{
                {QStringLiteral("x"), x},
                {QStringLiteral("y"), y},
                {QStringLiteral("z"), z}
            };
        }

        QJsonObject makeRigidBodyJson(
            int id,
            const QString& name,
            bool isFixed,
            double massKg,
            const std::array<double, 3>& comMm,
            const std::array<double, 6>& inertiaKgMm2)
        {
            return QJsonObject{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), name},
                {QStringLiteral("isFixed"), isFixed},
                {QStringLiteral("isCustomMassProps"), true},
                {QStringLiteral("mass"), massKg},
                {QStringLiteral("centerOfMass"), vec3Obj(comMm[0], comMm[1], comMm[2])},
                {QStringLiteral("inertia"), QJsonArray{
                    inertiaKgMm2[0], inertiaKgMm2[1], inertiaKgMm2[2],
                    inertiaKgMm2[3], inertiaKgMm2[4], inertiaKgMm2[5]}},
                {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")},
                {QStringLiteral("initialVelocity"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("initialAngularVelocity"), vec3Obj(0.0, 0.0, 0.0)}
            };
        }

        QJsonObject makeScenarioJson(
            int id,
            const QString& name,
            const QString& analysisType,
            double endTime,
            double stepSize,
            const QJsonArray& curveRequests)
        {
            return QJsonObject{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), name},
                {QStringLiteral("analysisType"), analysisType},
                {QStringLiteral("endTime"), endTime},
                {QStringLiteral("stepSize"), stepSize},
                {QStringLiteral("gravity"), vec3Obj(0.0, -9810.0, 0.0)},
                {QStringLiteral("curveRequests"), curveRequests}
            };
        }
    } // namespace

    mMotionTemplateLibraryPanel::mMotionTemplateLibraryPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setupUI();
        refreshParameterFieldsForKind(BuiltinTemplateKind::PlanarFourBar);
        refreshLibraryList();
    }

    mMotionTemplateLibraryPanel::~mMotionTemplateLibraryPanel() = default;

    void mMotionTemplateLibraryPanel::setupUI()
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        auto wrapNarrowRow = [this](QHBoxLayout* rowLayout) -> QWidget* {
            auto* host = new QWidget(this);
            host->setMinimumWidth(0);
            host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            host->setLayout(rowLayout);
            return host;
        };

        auto styleCompactBtn = [](QPushButton* btn, bool primary) {
            if (primary)
                MxMotionExt::styleMotionPrimaryButton(btn);
            else
                MxMotionExt::styleMotionSecondaryButton(btn);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            btn->setStyleSheet(btn->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            btn->setMinimumWidth(44);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        };

        // --- 1. 参数化标准机构与精密传动模板向导 ---
        auto* foldTpl = new FoldSection(QStringLiteral("参数化机构与精密传动模板"), this);

        m_comboTemplateKind = new QComboBox(this);
        m_comboTemplateKind->setObjectName(QStringLiteral("motionTemplateKindCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboTemplateKind, 4);
        m_comboTemplateKind->addItem(QStringLiteral("平面四连杆机构"), static_cast<int>(BuiltinTemplateKind::PlanarFourBar));
        m_comboTemplateKind->addItem(QStringLiteral("曲柄滑块机构"), static_cast<int>(BuiltinTemplateKind::SliderCrank));
        m_comboTemplateKind->addItem(QStringLiteral("微特电机两级齿轮齿条传动"), static_cast<int>(BuiltinTemplateKind::PrecisionGearRackDrive));
        m_comboTemplateKind->addItem(QStringLiteral("精密行星齿轮减速器"), static_cast<int>(BuiltinTemplateKind::PlanetaryGearReducer));
        foldTpl->addRow(new PanelLabel(QStringLiteral("模板类型:")), m_comboTemplateKind);

        for (int i = 0; i < 5; ++i)
        {
            m_paramLabels[static_cast<std::size_t>(i)] = new PanelLabel(QStringLiteral("参数 %1:").arg(i + 1));
            auto* edt = new mCalcLineEdit(mCalcLineEdit::CalcMode::Standard, this);
            edt->setMinimumWidth(48);
            edt->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            m_paramEdits[static_cast<std::size_t>(i)] = edt;
            foldTpl->addRow(m_paramLabels[static_cast<std::size_t>(i)], edt);
        }

        m_btnInstantiate = new QPushButton(QStringLiteral("一键生成参数化模型"), this);
        m_btnInstantiate->setObjectName(QStringLiteral("motionInstantiateTemplateBtn"));
        styleCompactBtn(m_btnInstantiate, true);
        foldTpl->addRow(m_btnInstantiate);

        m_lblTemplateHint = new QLabel(this);
        m_lblTemplateHint->setWordWrap(true);
        m_lblTemplateHint->setMinimumWidth(0);
        m_lblTemplateHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblTemplateHint->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 11px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(UiPalette::textHex(), UiPalette::panelHex(), UiPalette::borderHex()));
        foldTpl->addRow(m_lblTemplateHint);

        m_mainLayout->addWidget(foldTpl);

        // --- 2. 工程模型库保存与检索复用 ---
        auto* foldLib = new FoldSection(QStringLiteral("多体模型库保存与复用"), this);

        m_editLibrarySaveName = new QLineEdit(this);
        m_editLibrarySaveName->setObjectName(QStringLiteral("motionLibrarySaveNameEdit"));
        m_editLibrarySaveName->setPlaceholderText(QStringLiteral("输入入库模型名称"));
        m_editLibrarySaveName->setMinimumWidth(48);
        m_editLibrarySaveName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldLib->addRow(new PanelLabel(QStringLiteral("入库名称:")), m_editLibrarySaveName);

        m_btnSaveToLibrary = new QPushButton(QStringLiteral("存入模型库"), this);
        m_btnSaveToLibrary->setObjectName(QStringLiteral("motionSaveToLibraryBtn"));
        m_btnRefreshLibrary = new QPushButton(QStringLiteral("刷新库"), this);
        m_btnRefreshLibrary->setObjectName(QStringLiteral("motionRefreshLibraryBtn"));
        styleCompactBtn(m_btnSaveToLibrary, true);
        styleCompactBtn(m_btnRefreshLibrary, false);

        auto* saveRow = new QHBoxLayout();
        saveRow->setContentsMargins(0, 0, 0, 0);
        saveRow->setSpacing(4);
        saveRow->addWidget(m_btnSaveToLibrary, 2);
        saveRow->addWidget(m_btnRefreshLibrary, 1);
        foldLib->addRow(wrapNarrowRow(saveRow));

        m_listLibraryEntries = new QListWidget(this);
        m_listLibraryEntries->setObjectName(QStringLiteral("motionLibraryListWidget"));
        m_listLibraryEntries->setProperty("mxSurface", true);
        m_listLibraryEntries->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listLibraryEntries->setMinimumWidth(64);
        m_listLibraryEntries->setMinimumHeight(96);
        m_listLibraryEntries->setMaximumHeight(160);
        m_listLibraryEntries->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldLib->addRow(m_listLibraryEntries);

        m_btnLoadSelectedEntry = new QPushButton(QStringLiteral("加载选中模型"), this);
        m_btnLoadSelectedEntry->setObjectName(QStringLiteral("motionLoadLibraryEntryBtn"));
        m_btnImportExternalEntry = new QPushButton(QStringLiteral("浏览文件…"), this);
        m_btnImportExternalEntry->setObjectName(QStringLiteral("motionBrowseLibraryFileBtn"));
        styleCompactBtn(m_btnLoadSelectedEntry, true);
        styleCompactBtn(m_btnImportExternalEntry, false);

        auto* loadRow = new QHBoxLayout();
        loadRow->setContentsMargins(0, 0, 0, 0);
        loadRow->setSpacing(4);
        loadRow->addWidget(m_btnLoadSelectedEntry, 2);
        loadRow->addWidget(m_btnImportExternalEntry, 1);
        foldLib->addRow(wrapNarrowRow(loadRow));

        m_mainLayout->addWidget(foldLib);
        m_mainLayout->addStretch(1);

        connect(m_comboTemplateKind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const auto kind = static_cast<BuiltinTemplateKind>(m_comboTemplateKind->currentData().toInt());
            refreshParameterFieldsForKind(kind);
        });

        connect(m_btnInstantiate, &QPushButton::clicked, this, [this]() {
            const auto kind = static_cast<BuiltinTemplateKind>(m_comboTemplateKind->currentData().toInt());
            QString err;
            if (!instantiateBuiltinTemplate(kind, {}, true, &err))
            {
                mFramelessMessageBox::warning(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("参数化建模校验提示"),
                    err);
                return;
            }
            if (m_lblTemplateHint)
                m_lblTemplateHint->setText(QStringLiteral("参数化模型已生成并载入模型树，可直接开展运动学或动力学求解。"));
        });

        connect(m_btnSaveToLibrary, &QPushButton::clicked, this, [this]() {
            QString savedPath;
            QString err;
            const QString name = m_editLibrarySaveName->text().trimmed().isEmpty()
                ? m_comboTemplateKind->currentText()
                : m_editLibrarySaveName->text().trimmed();
            if (!saveCurrentModelToLibrary(name, &savedPath, &err))
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("保存至模型库失败"), err);
                return;
            }
            mFramelessMessageBox::information(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("已存入模型库"),
                QStringLiteral("当前多体模型已归档至模型库：\n%1").arg(QDir::toNativeSeparators(savedPath)));
        });

        connect(m_btnRefreshLibrary, &QPushButton::clicked, this, &mMotionTemplateLibraryPanel::refreshLibraryList);

        connect(m_btnLoadSelectedEntry, &QPushButton::clicked, this, [this]() {
            auto* cur = m_listLibraryEntries->currentItem();
            if (!cur)
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("模型库复用"), QStringLiteral("请先在模型库列表中选择一项模型。"));
                return;
            }
            QString err;
            const QString path = cur->data(Qt::UserRole).toString();
            if (!loadModelFromLibraryFile(path, &err))
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("加载模型库条目失败"), err);
        });

        connect(m_btnImportExternalEntry, &QPushButton::clicked, this, [this]() {
            const QString path = QFileDialog::getOpenFileName(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("从外部文件加载复用模型"),
                defaultModelLibraryDirectory(),
                QStringLiteral("多体模型文件 (*.motion.json *.mxmotion *.json)"));
            if (path.isEmpty())
                return;
            QString err;
            if (!loadModelFromLibraryFile(path, &err))
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("加载模型失败"), err);
        });
    }

    void mMotionTemplateLibraryPanel::openTemplatePanel(int preferredTemplateIndex)
    {
        setEditing(true);
        if (m_comboTemplateKind && preferredTemplateIndex >= 0 && preferredTemplateIndex < m_comboTemplateKind->count())
            m_comboTemplateKind->setCurrentIndex(preferredTemplateIndex);
        refreshLibraryList();
    }

    void mMotionTemplateLibraryPanel::uneditTemplatePanel()
    {
        setEditing(false);
    }

    void mMotionTemplateLibraryPanel::refreshParameterFieldsForKind(BuiltinTemplateKind kind)
    {
        struct FieldSpec
        {
            QString label;
            QString defVal;
            QString unit;
        };
        std::array<FieldSpec, 5> specs;
        QString hint;

        switch (kind)
        {
        case BuiltinTemplateKind::PlanarFourBar:
            specs = {{
                {QStringLiteral("曲柄长 L1:"), QStringLiteral("80"), QStringLiteral("mm")},
                {QStringLiteral("连杆长 L2:"), QStringLiteral("220"), QStringLiteral("mm")},
                {QStringLiteral("摇杆长 L3:"), QStringLiteral("150"), QStringLiteral("mm")},
                {QStringLiteral("机架距 L0:"), QStringLiteral("240"), QStringLiteral("mm")},
                {QStringLiteral("驱动角速:"), QStringLiteral("360"), QStringLiteral("deg/s")}
            }};
            hint = QStringLiteral("自动构建无冗余约束三维四连杆（曲柄+连杆+摇杆+机架），同时预置动力学与纯运动学两套分析方案。");
            break;
        case BuiltinTemplateKind::SliderCrank:
            specs = {{
                {QStringLiteral("曲柄半径 R:"), QStringLiteral("60"), QStringLiteral("mm")},
                {QStringLiteral("连杆长度 L:"), QStringLiteral("180"), QStringLiteral("mm")},
                {QStringLiteral("滑块质量 m:"), QStringLiteral("1.2"), QStringLiteral("kg")},
                {QStringLiteral("驱动转速 n:"), QStringLiteral("300"), QStringLiteral("rpm")},
                {QStringLiteral("轴向负载力:"), QStringLiteral("-80"), QStringLiteral("N")}
            }};
            hint = QStringLiteral("自动构建精密曲柄滑块机构（旋转副+万向节+球副+滑轨移动副，精确 1 自由度），含滑块负载与反力输出。");
            break;
        case BuiltinTemplateKind::PrecisionGearRackDrive:
            specs = {{
                {QStringLiteral("电机转速:"), QStringLiteral("1200"), QStringLiteral("rpm")},
                {QStringLiteral("一级减速比:"), QStringLiteral("3.5"), QString()},
                {QStringLiteral("二级节圆半径:"), QStringLiteral("18"), QStringLiteral("mm")},
                {QStringLiteral("齿条负载力:"), QStringLiteral("-120"), QStringLiteral("N")},
                {QStringLiteral("轴扭转刚度:"), QStringLiteral("8500"), QStringLiteral("N·mm/deg")}
            }};
            hint = QStringLiteral("面向微特电机与精密齿轮箱传动：包含一级齿轮副、弹性传动轴扭簧阻尼、二级齿轮齿条副及行程/啮合力监测。");
            break;
        case BuiltinTemplateKind::PlanetaryGearReducer:
            specs = {{
                {QStringLiteral("太阳轮齿数:"), QStringLiteral("18"), QString()},
                {QStringLiteral("行星轮齿数:"), QStringLiteral("27"), QString()},
                {QStringLiteral("法向模数 m:"), QStringLiteral("2.0"), QStringLiteral("mm")},
                {QStringLiteral("输入转速:"), QStringLiteral("600"), QStringLiteral("rpm")},
                {QStringLiteral("输出负载矩:"), QStringLiteral("-5000"), QStringLiteral("N·mm")}
            }};
            hint = QStringLiteral("自动计算内齿圈齿数 Zr=Zs+2Zp 与减速比 i=1+Zr/Zs，构建太阳轮、行星轮、行星架及输出负载扭矩模型。");
            break;
        }

        for (std::size_t i = 0; i < 5; ++i)
        {
            m_paramLabels[i]->setText(specs[i].label);
            m_paramEdits[i]->setText(specs[i].defVal);
            m_paramEdits[i]->setUnit(specs[i].unit);
        }
        if (m_lblTemplateHint)
            m_lblTemplateHint->setText(hint);
    }

    std::array<double, 5> mMotionTemplateLibraryPanel::currentUiParams() const
    {
        std::array<double, 5> vals{{0.0, 0.0, 0.0, 0.0, 0.0}};
        for (std::size_t i = 0; i < 5; ++i)
            vals[i] = MxMotionExt::evalMotionCalcOrDefault(m_paramEdits[i], 0.0);
        return vals;
    }

    QJsonObject mMotionTemplateLibraryPanel::buildParametricTemplateJson(
        BuiltinTemplateKind kind,
        const std::array<double, 5>& params,
        QString* outSummary,
        QString* outError)
    {
        QJsonArray bodies;
        QJsonArray joints;
        QJsonArray couplings;
        QJsonArray drives;
        QJsonArray springs;
        QJsonArray vectorForces;
        QJsonArray scenarios;

        if (kind == BuiltinTemplateKind::PlanarFourBar)
        {
            const double L1 = params[0];
            const double L2 = params[1];
            const double L3 = params[2];
            const double L0 = params[3];
            const double omegaDegS = params[4];

            if (L1 <= 1.0 || L2 <= 1.0 || L3 <= 1.0 || L0 <= 1.0)
            {
                if (outError)
                    *outError = QStringLiteral("四连杆杆长 L1, L2, L3, L0 均须大于 1 mm。");
                return {};
            }
            const double d = std::abs(L0 - L1);
            if (d <= 1e-6 || L2 + L3 <= d + 1e-3 || std::abs(L2 - L3) >= d - 1e-3)
            {
                if (outError)
                    *outError = QStringLiteral("当前杆长在初始曲柄角 0° 处无法装配闭合（需满足 |L2-L3| < |L0-L1| < L2+L3）。");
                return {};
            }

            const double signDir = (L0 >= L1) ? 1.0 : -1.0;
            const double aDist = (d * d + L2 * L2 - L3 * L3) / (2.0 * d);
            const double hDist = std::sqrt(std::max(0.0, L2 * L2 - aDist * aDist));
            const double xA = L1;
            const double xB = L1 + signDir * aDist;
            const double yB = hDist;

            bodies.append(makeRigidBodyJson(1, QStringLiteral("四连杆机架"), true, 5.0, {0.5 * L0, 0.0, 0.0}, {5000.0, 5000.0, 5000.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(2, QStringLiteral("输入曲柄"), false, 0.45, {0.5 * xA, 0.0, 0.0}, {120.0, 240.0, 240.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(3, QStringLiteral("中间连杆"), false, 0.85, {0.5 * (xA + xB), 0.5 * yB, 0.0}, {600.0, 1800.0, 1800.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(4, QStringLiteral("输出摇杆"), false, 0.65, {0.5 * (L0 + xB), 0.5 * yB, 0.0}, {400.0, 1200.0, 1200.0, 0.0, 0.0, 0.0}));

            // O2 (Revolute: 5) + A (Cylindrical: 4) + B (Spherical: 3) + O4 (Revolute: 5) = 17 约束 -> 精确 1 自由度无过约束且支持 360° 连续回转
            joints.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("曲柄机架旋转副_O2")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 2}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("曲柄连杆圆柱铰_A")},
                {QStringLiteral("jointType"), QStringLiteral("Cylindrical")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 2},
                {QStringLiteral("origin"), vec3Obj(xA, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 3}, {QStringLiteral("name"), QStringLiteral("连杆摇杆球铰_B")},
                {QStringLiteral("jointType"), QStringLiteral("Spherical")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 4},
                {QStringLiteral("origin"), vec3Obj(xB, yB, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 4}, {QStringLiteral("name"), QStringLiteral("摇杆机架旋转副_O4")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 4}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(L0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });

            drives.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("曲柄恒速旋转驱动")},
                {QStringLiteral("driveType"), QStringLiteral("JointDrive")},
                {QStringLiteral("targetType"), QStringLiteral("Joint")},
                {QStringLiteral("targetJointId"), 1},
                {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                {QStringLiteral("expression"), QString::number(omegaDegS, 'g', 10)}
            });

            QJsonArray curves{
                QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("输出摇杆角速度Z")},
                    {QStringLiteral("sourceType"), QStringLiteral("bodies")},
                    {QStringLiteral("sourceId"), 4},
                    {QStringLiteral("variable"), QStringLiteral("AngularVelocity")},
                    {QStringLiteral("component"), 2},
                    {QStringLiteral("color"), QStringLiteral("#1F77B4")},
                    {QStringLiteral("visible"), true}
                },
                QJsonObject{
                    {QStringLiteral("id"), 2},
                    {QStringLiteral("name"), QStringLiteral("曲柄驱动力矩")},
                    {QStringLiteral("sourceType"), QStringLiteral("drives")},
                    {QStringLiteral("sourceId"), 1},
                    {QStringLiteral("variable"), QStringLiteral("ActuationTorque")},
                    {QStringLiteral("component"), 2},
                    {QStringLiteral("color"), QStringLiteral("#D62728")},
                    {QStringLiteral("visible"), true}
                }
            };
            scenarios.append(makeScenarioJson(1, QStringLiteral("四连杆瞬态动力学方案"), QStringLiteral("Dynamic"), 0.5, 0.002, curves));
            scenarios.append(makeScenarioJson(2, QStringLiteral("四连杆纯运动学方案"), QStringLiteral("Kinematic"), 0.5, 0.002, curves));

            if (outSummary)
                *outSummary = QStringLiteral("平面四连杆 (L1=%1, L2=%2, L3=%3, L0=%4 mm)").arg(L1).arg(L2).arg(L3).arg(L0);
        }
        else if (kind == BuiltinTemplateKind::SliderCrank)
        {
            const double R = params[0];
            const double L = params[1];
            const double sliderMass = std::max(0.05, params[2]);
            const double rpm = params[3];
            const double loadN = params[4];

            if (R <= 1.0 || L <= R + 2.0)
            {
                if (outError)
                    *outError = QStringLiteral("曲柄滑块机构要求曲柄半径 R > 1 mm 且连杆长 L > R + 2 mm。");
                return {};
            }

            const double omegaDegS = rpm * 6.0;
            bodies.append(makeRigidBodyJson(1, QStringLiteral("滑轨底座"), true, 8.0, {0.5 * (R + L), 0.0, 0.0}, {8000.0, 8000.0, 8000.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(2, QStringLiteral("驱动曲柄"), false, 0.4, {0.5 * R, 0.0, 0.0}, {90.0, 180.0, 180.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(3, QStringLiteral("传力连杆"), false, 0.7, {R + 0.5 * L, 0.0, 0.0}, {120.0, 1400.0, 1400.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(4, QStringLiteral("活塞滑块"), false, sliderMass, {R + L, 0.0, 0.0}, {350.0, 350.0, 350.0, 0.0, 0.0, 0.0}));

            // O (Revolute: 5) + A (Cylindrical: 4) + B (Spherical: 3) + Guide (Translational: 5) = 17 约束 -> 精确 1 自由度无过约束
            joints.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("主轴旋转副_O")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 2}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("曲柄销圆柱铰_A")},
                {QStringLiteral("jointType"), QStringLiteral("Cylindrical")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 2},
                {QStringLiteral("origin"), vec3Obj(R, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 3}, {QStringLiteral("name"), QStringLiteral("活塞销球铰_B")},
                {QStringLiteral("jointType"), QStringLiteral("Spherical")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 4},
                {QStringLiteral("origin"), vec3Obj(R + L, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 4}, {QStringLiteral("name"), QStringLiteral("滑块直线导轨副")},
                {QStringLiteral("jointType"), QStringLiteral("Translational")},
                {QStringLiteral("actionBodyId"), 4}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(R + L, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(1.0, 0.0, 0.0)}
            });

            drives.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("曲柄转速驱动")},
                {QStringLiteral("driveType"), QStringLiteral("JointDrive")},
                {QStringLiteral("targetType"), QStringLiteral("Joint")},
                {QStringLiteral("targetJointId"), 1},
                {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                {QStringLiteral("expression"), QString::number(omegaDegS, 'g', 10)}
            });

            vectorForces.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("滑块工作负载力")},
                {QStringLiteral("loadType"), QStringLiteral("Force")},
                {QStringLiteral("bodyId"), 4},
                {QStringLiteral("actionPoint"), vec3Obj(R + L, 0.0, 0.0)},
                {QStringLiteral("direction"), vec3Obj(1.0, 0.0, 0.0)},
                {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")},
                {QStringLiteral("magnitude"), loadN}
            });

            QJsonArray curves{
                QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("滑块位移X")},
                    {QStringLiteral("sourceType"), QStringLiteral("bodies")},
                    {QStringLiteral("sourceId"), 4},
                    {QStringLiteral("variable"), QStringLiteral("Position")},
                    {QStringLiteral("component"), 0},
                    {QStringLiteral("color"), QStringLiteral("#1F77B4")},
                    {QStringLiteral("visible"), true}
                },
                QJsonObject{
                    {QStringLiteral("id"), 2},
                    {QStringLiteral("name"), QStringLiteral("滑块加速度X")},
                    {QStringLiteral("sourceType"), QStringLiteral("bodies")},
                    {QStringLiteral("sourceId"), 4},
                    {QStringLiteral("variable"), QStringLiteral("Acceleration")},
                    {QStringLiteral("component"), 0},
                    {QStringLiteral("color"), QStringLiteral("#D62728")},
                    {QStringLiteral("visible"), true}
                }
            };
            scenarios.append(makeScenarioJson(1, QStringLiteral("曲柄滑块动力学方案"), QStringLiteral("Dynamic"), 0.4, 0.001, curves));
            scenarios.append(makeScenarioJson(2, QStringLiteral("曲柄滑块运动学方案"), QStringLiteral("Kinematic"), 0.4, 0.001, curves));

            if (outSummary)
                *outSummary = QStringLiteral("曲柄滑块机构 (R=%1 mm, L=%2 mm, n=%3 rpm)").arg(R).arg(L).arg(rpm);
        }
        else if (kind == BuiltinTemplateKind::PrecisionGearRackDrive)
        {
            const double motorRpm = params[0];
            const double ratio1 = std::max(0.2, params[1]);
            const double r2Mm = std::max(2.0, params[2]);
            const double rackLoadN = params[3];
            const double shaftKt = std::max(10.0, params[4]);

            const double omegaDegS = motorRpm * 6.0;
            const double r1Pinion = 12.0;
            const double r1Wheel = r1Pinion * ratio1;
            const double centerDist1 = r1Pinion + r1Wheel;

            bodies.append(makeRigidBodyJson(1, QStringLiteral("精密齿轮箱壳体"), true, 4.0, {0.5 * centerDist1, 0.0, 0.0}, {4000.0, 4000.0, 4000.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(2, QStringLiteral("微特电机与一级小齿轮"), false, 0.18, {0.0, 0.0, 0.0}, {25.0, 25.0, 18.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(3, QStringLiteral("一级从动大齿轮"), false, 0.52, {centerDist1, 0.0, 0.0}, {160.0, 160.0, 260.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(4, QStringLiteral("二级输出小齿轮轴"), false, 0.24, {centerDist1, 0.0, 20.0}, {45.0, 45.0, 48.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(5, QStringLiteral("精密输出齿条滑台"), false, 0.95, {centerDist1, -r2Mm, 20.0}, {420.0, 420.0, 420.0, 0.0, 0.0, 0.0}));

            // 4 个无冗余运动副 + 一级平行轴外啮合齿轮耦合 + 中间轴扭转刚度弹簧 + 二级齿轮齿条耦合
            joints.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("电机输入轴承副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 2}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("一级大齿轮轴承副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(centerDist1, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 3}, {QStringLiteral("name"), QStringLiteral("中间轴扭转同轴副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 4}, {QStringLiteral("baseBodyId"), 3},
                {QStringLiteral("origin"), vec3Obj(centerDist1, 0.0, 20.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 4}, {QStringLiteral("name"), QStringLiteral("精密齿条直线导轨副")},
                {QStringLiteral("jointType"), QStringLiteral("Translational")},
                {QStringLiteral("actionBodyId"), 5}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(centerDist1, -r2Mm, 20.0)},
                {QStringLiteral("axis"), vec3Obj(1.0, 0.0, 0.0)}
            });

            couplings.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("一级精密外啮合齿轮副")},
                {QStringLiteral("couplingType"), QStringLiteral("Gear")},
                {QStringLiteral("firstJointId"), 1}, {QStringLiteral("secondJointId"), 2},
                {QStringLiteral("gearRatio"), 1.0 / ratio1},
                {QStringLiteral("pitchRadius1"), r1Pinion},
                {QStringLiteral("pitchRadius2"), r1Wheel},
                {QStringLiteral("pressureAngleDeg"), 20.0}
            });
            couplings.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("二级齿轮齿条啮合副")},
                {QStringLiteral("couplingType"), QStringLiteral("GearRack")},
                {QStringLiteral("firstJointId"), 3}, {QStringLiteral("secondJointId"), 4},
                {QStringLiteral("radius"), r2Mm},
                {QStringLiteral("pressureAngleDeg"), 20.0}
            });

            springs.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("中间轴动态扭转刚度弹簧")},
                {QStringLiteral("springType"), QStringLiteral("Torsional")},
                {QStringLiteral("jointId"), 3},
                {QStringLiteral("stiffness"), shaftKt},
                {QStringLiteral("dampingEnabled"), true},
                {QStringLiteral("damping"), 12.0},
                {QStringLiteral("freeValue"), 0.0},
                {QStringLiteral("preload"), 0.0}
            });

            drives.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("微特电机恒速旋转驱动")},
                {QStringLiteral("driveType"), QStringLiteral("JointDrive")},
                {QStringLiteral("targetType"), QStringLiteral("Joint")},
                {QStringLiteral("targetJointId"), 1},
                {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                {QStringLiteral("expression"), QString::number(omegaDegS, 'g', 10)}
            });

            vectorForces.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("齿条轴向推力负载")},
                {QStringLiteral("loadType"), QStringLiteral("Force")},
                {QStringLiteral("bodyId"), 5},
                {QStringLiteral("actionPoint"), vec3Obj(centerDist1, -r2Mm, 20.0)},
                {QStringLiteral("direction"), vec3Obj(1.0, 0.0, 0.0)},
                {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")},
                {QStringLiteral("magnitude"), rackLoadN}
            });

            QJsonArray curves{
                QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("齿条滑台线速度X")},
                    {QStringLiteral("sourceType"), QStringLiteral("bodies")},
                    {QStringLiteral("sourceId"), 5},
                    {QStringLiteral("variable"), QStringLiteral("Velocity")},
                    {QStringLiteral("component"), 0},
                    {QStringLiteral("color"), QStringLiteral("#1F77B4")},
                    {QStringLiteral("visible"), true}
                },
                QJsonObject{
                    {QStringLiteral("id"), 2},
                    {QStringLiteral("name"), QStringLiteral("中间轴弹性扭矩")},
                    {QStringLiteral("sourceType"), QStringLiteral("springs")},
                    {QStringLiteral("sourceId"), 1},
                    {QStringLiteral("variable"), QStringLiteral("SignedForce")},
                    {QStringLiteral("component"), 0},
                    {QStringLiteral("color"), QStringLiteral("#D62728")},
                    {QStringLiteral("visible"), true}
                }
            };
            scenarios.append(makeScenarioJson(1, QStringLiteral("两级精密齿轮齿条动态刚度方案"), QStringLiteral("Dynamic"), 0.25, 0.001, curves));

            if (outSummary)
                *outSummary = QStringLiteral("两级精密齿轮齿条传动 (i1=%1, r2=%2 mm, n=%3 rpm)").arg(ratio1).arg(r2Mm).arg(motorRpm);
        }
        else // PlanetaryGearReducer
        {
            const int zSun = std::max(8, static_cast<int>(std::lround(params[0])));
            const int zPlanet = std::max(8, static_cast<int>(std::lround(params[1])));
            const double modMm = std::max(0.3, params[2]);
            const double inRpm = params[3];
            const double loadTorqueNmm = params[4];

            const int zRing = zSun + 2 * zPlanet;
            const double centerDist = 0.5 * modMm * static_cast<double>(zSun + zPlanet);
            const double totalRatio = 1.0 + static_cast<double>(zRing) / static_cast<double>(zSun);
            const double sunPlanetTau = static_cast<double>(zSun) / static_cast<double>(zPlanet);
            const double ringPlanetTau = -static_cast<double>(zRing) / static_cast<double>(zPlanet);
            const double omegaDegS = inRpm * 6.0;

            bodies.append(makeRigidBodyJson(1, QStringLiteral("减速器基座壳体"), true, 6.0, {0.0, 0.0, 0.0}, {6000.0, 6000.0, 6000.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(2, QStringLiteral("太阳轮输入轴"), false, 0.32, {0.0, 0.0, 0.0}, {80.0, 80.0, 95.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(3, QStringLiteral("行星架输出轴"), false, 1.15, {0.0, 0.0, 12.0}, {620.0, 620.0, 980.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(4, QStringLiteral("精密行星齿轮"), false, 0.28, {centerDist, 0.0, 0.0}, {65.0, 65.0, 85.0, 0.0, 0.0, 0.0}));
            bodies.append(makeRigidBodyJson(5, QStringLiteral("固定内齿圈"), false, 1.80, {0.0, 0.0, 0.0}, {950.0, 950.0, 1600.0, 0.0, 0.0, 0.0}));

            // 太阳轮-行星轮外啮合 + 锁固内齿圈-行星轮内啮合 (中心距均为 centerDist > 0，精确满足三维节圆纯滚动关系)
            joints.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("太阳轮主轴承副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 2}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("行星架输出轴承副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 12.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 3}, {QStringLiteral("name"), QStringLiteral("行星轮销轴旋转副")},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 4}, {QStringLiteral("baseBodyId"), 3},
                {QStringLiteral("origin"), vec3Obj(centerDist, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });
            joints.append(QJsonObject{
                {QStringLiteral("id"), 4}, {QStringLiteral("name"), QStringLiteral("内齿圈壳体锁固副")},
                {QStringLiteral("jointType"), QStringLiteral("Fixed")},
                {QStringLiteral("actionBodyId"), 5}, {QStringLiteral("baseBodyId"), 1},
                {QStringLiteral("origin"), vec3Obj(0.0, 0.0, 0.0)},
                {QStringLiteral("axis"), vec3Obj(0.0, 0.0, 1.0)}
            });

            couplings.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("太阳轮行星轮外啮合副")},
                {QStringLiteral("couplingType"), QStringLiteral("Gear")},
                {QStringLiteral("firstJointId"), 1}, {QStringLiteral("secondJointId"), 3},
                {QStringLiteral("gearRatio"), sunPlanetTau},
                {QStringLiteral("toothCount1"), zSun},
                {QStringLiteral("toothCount2"), zPlanet},
                {QStringLiteral("pitchRadius1"), 0.5 * modMm * zSun},
                {QStringLiteral("pitchRadius2"), 0.5 * modMm * zPlanet},
                {QStringLiteral("pressureAngleDeg"), 20.0}
            });
            couplings.append(QJsonObject{
                {QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("内齿圈行星轮周转内啮合副")},
                {QStringLiteral("couplingType"), QStringLiteral("Gear")},
                {QStringLiteral("firstJointId"), 4}, {QStringLiteral("secondJointId"), 3},
                {QStringLiteral("gearRatio"), ringPlanetTau},
                {QStringLiteral("toothCount1"), zRing},
                {QStringLiteral("toothCount2"), zPlanet},
                {QStringLiteral("pitchRadius1"), 0.5 * modMm * zRing},
                {QStringLiteral("pitchRadius2"), 0.5 * modMm * zPlanet},
                {QStringLiteral("pressureAngleDeg"), 20.0}
            });

            drives.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("太阳轮输入转速驱动")},
                {QStringLiteral("driveType"), QStringLiteral("JointDrive")},
                {QStringLiteral("targetType"), QStringLiteral("Joint")},
                {QStringLiteral("targetJointId"), 1},
                {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                {QStringLiteral("expression"), QString::number(omegaDegS, 'g', 10)}
            });

            vectorForces.append(QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("行星架输出负载扭矩")},
                {QStringLiteral("loadType"), QStringLiteral("Torque")},
                {QStringLiteral("bodyId"), 3},
                {QStringLiteral("actionPoint"), vec3Obj(0.0, 0.0, 12.0)},
                {QStringLiteral("direction"), vec3Obj(0.0, 0.0, 1.0)},
                {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")},
                {QStringLiteral("magnitude"), loadTorqueNmm}
            });

            QJsonArray curves{
                QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("行星架输出角速度Z")},
                    {QStringLiteral("sourceType"), QStringLiteral("bodies")},
                    {QStringLiteral("sourceId"), 3},
                    {QStringLiteral("variable"), QStringLiteral("AngularVelocity")},
                    {QStringLiteral("component"), 2},
                    {QStringLiteral("color"), QStringLiteral("#1F77B4")},
                    {QStringLiteral("visible"), true}
                },
                QJsonObject{
                    {QStringLiteral("id"), 2},
                    {QStringLiteral("name"), QStringLiteral("太阳轮输入驱动力矩")},
                    {QStringLiteral("sourceType"), QStringLiteral("drives")},
                    {QStringLiteral("sourceId"), 1},
                    {QStringLiteral("variable"), QStringLiteral("ActuationTorque")},
                    {QStringLiteral("component"), 2},
                    {QStringLiteral("color"), QStringLiteral("#D62728")},
                    {QStringLiteral("visible"), true}
                }
            };
            scenarios.append(makeScenarioJson(1, QStringLiteral("行星减速器动力学方案"), QStringLiteral("Dynamic"), 0.25, 0.001, curves));
            scenarios.append(makeScenarioJson(2, QStringLiteral("行星减速器运动学方案"), QStringLiteral("Kinematic"), 0.25, 0.001, curves));

            if (outSummary)
                *outSummary = QStringLiteral("行星齿轮减速器 (Zs=%1, Zp=%2, Zr=%3, 减速比=%4)")
                                  .arg(zSun).arg(zPlanet).arg(zRing).arg(totalRatio, 0, 'f', 2);
        }

        QJsonObject motionData{
            {QStringLiteral("bodies"), bodies},
            {QStringLiteral("joints"), joints},
            {QStringLiteral("couplings"), couplings},
            {QStringLiteral("drives"), drives},
            {QStringLiteral("springs"), springs},
            {QStringLiteral("vectorForces"), vectorForces},
            {QStringLiteral("scenarios"), scenarios}
        };
        return QJsonObject{
            {QStringLiteral("formatVersion"), 1},
            {QStringLiteral("motionData"), motionData}
        };
    }

    bool mMotionTemplateLibraryPanel::instantiateBuiltinTemplate(
        BuiltinTemplateKind kind,
        const std::array<double, 5>& overrideParams,
        bool useUiParams,
        QString* outError)
    {
        ModelData::mModelData* md = activeTemplateModel();
        if (!md)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动模型视口，请先新建或打开一个工作视口。");
            return false;
        }

        const auto params = useUiParams ? currentUiParams() : overrideParams;
        QString summary;
        QString buildErr;
        const QJsonObject rootObj = buildParametricTemplateJson(kind, params, &summary, &buildErr);
        if (rootObj.isEmpty())
        {
            if (outError)
                *outError = buildErr;
            return false;
        }

        MotionOcc::NativeMotionDocument parsedDoc;
        QString parseErr;
        if (!MotionOcc::parseNativeMotionDocument(QJsonDocument(rootObj).toJson(QJsonDocument::Compact), parsedDoc, parseErr))
        {
            if (outError)
                *outError = QStringLiteral("参数化模板文档校验未通过：%1").arg(parseErr);
            return false;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        QString warn;
        if (!MxMotionExt::loadDocumentIntoRecord(parsedDoc, md, rec, &warn))
        {
            if (outError)
                *outError = QStringLiteral("加载参数化模板失败：%1").arg(warn);
            return false;
        }

        emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
        emit mGlobalSignals::getInstance()->updateModelTree();
        if (m_editLibrarySaveName)
            m_editLibrarySaveName->setText(summary.section(QLatin1Char(' '), 0, 0));
        return true;
    }

    QString mMotionTemplateLibraryPanel::defaultModelLibraryDirectory()
    {
        const QString workingDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/ModelLibrary")).absolutePath();
        QDir().mkpath(workingDir);
        return workingDir;
    }

    bool mMotionTemplateLibraryPanel::saveCurrentModelToLibrary(
        const QString& entryName,
        QString* outSavedFilePath,
        QString* outError)
    {
        ModelData::mModelData* md = activeTemplateModel();
        if (!md)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动的多体模型。");
            return false;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);
        if (rec.extDoc.collection(QStringLiteral("bodies")).isEmpty())
        {
            if (outError)
                *outError = QStringLiteral("当前模型中尚无运动体定义，无法归档到模型库。");
            return false;
        }

        QString safeName = entryName.trimmed();
        if (safeName.isEmpty())
            safeName = QStringLiteral("多体机构模型");
        safeName.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));

        const QString dirPath = defaultModelLibraryDirectory();
        const QString filePath = QDir(dirPath).filePath(safeName + QStringLiteral(".motion.json"));

        QString writeErr;
        if (!MotionOcc::writeNativeMotionDocument(filePath, rec.extDoc, writeErr, false))
        {
            if (outError)
                *outError = writeErr;
            return false;
        }

        if (outSavedFilePath)
            *outSavedFilePath = filePath;
        refreshLibraryList();
        return true;
    }

    bool mMotionTemplateLibraryPanel::loadModelFromLibraryFile(
        const QString& jsonFilePath,
        QString* outError)
    {
        ModelData::mModelData* md = activeTemplateModel();
        if (!md)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动视口模型。");
            return false;
        }

        MotionOcc::NativeMotionDocument doc;
        QString readErr;
        if (!MotionOcc::readNativeMotionDocument(jsonFilePath, doc, readErr))
        {
            if (outError)
                *outError = readErr;
            return false;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        QString warn;
        if (!MxMotionExt::loadDocumentIntoRecord(doc, md, rec, &warn))
        {
            if (outError)
                *outError = warn;
            return false;
        }

        emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
        emit mGlobalSignals::getInstance()->updateModelTree();
        return true;
    }

    void mMotionTemplateLibraryPanel::refreshLibraryList()
    {
        if (!m_listLibraryEntries)
            return;
        m_listLibraryEntries->clear();

        QStringList searchDirs{
            defaultModelLibraryDirectory(),
            QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../docs/examples")).absolutePath()
        };
        QSet<QString> seenCanonical;
        for (const QString& d : searchDirs)
        {
            QDir dir(d);
            if (!dir.exists())
                continue;
            const QFileInfoList files = dir.entryInfoList(
                {QStringLiteral("*.motion.json"), QStringLiteral("*.mxmotion")},
                QDir::Files | QDir::Readable,
                QDir::Time);
            for (const QFileInfo& fi : files)
            {
                const QString canon = fi.canonicalFilePath();
                if (canon.isEmpty() || seenCanonical.contains(canon))
                    continue;
                seenCanonical.insert(canon);

                QString displayName = fi.fileName();
                if (displayName.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                    displayName.chop(12);
                else if (displayName.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
                    displayName.chop(9);

                auto* item = new QListWidgetItem(displayName, m_listLibraryEntries);
                item->setData(Qt::UserRole, fi.absoluteFilePath());
                item->setToolTip(QDir::toNativeSeparators(fi.absoluteFilePath()));
            }
        }
    }
} // namespace MechMainWindow
