

#include "mMotionBodyPanel.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionModeInspectorDialog.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionAutoFlex.h"
#include "mMotionRefMap.h"
#include "mMotionPickerActivate.h"
#include "mMotionPartSurfaceHighlight.h"
#include "mCalcLineEdit.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMotionPanelColors.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mGetSetTypeTemplate.h"

//Render
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"
#include "PickCommonFunction.h"

//BasicData
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mModelData.h"
#include "mMeshData.h"

//Geo
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"

//Qt
#include <QComboBox>
#include <QEvent>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QTextCodec>
#include <QMessageBox>
#include <QLabel>
#include <QCheckBox>
#include <QGridLayout>
#include <QCompleter>
#include <QStringListModel>
#include <QPointer>
#include <functional>
using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace MechMainWindow
{
    mMotionBodyPanel::mMotionBodyPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_motionBodyData = nullptr;

        //获取当前视口的数据
        m_mainLayout = new QVBoxLayout(this);

        // ==================== 1. 运动体对象：已分配部件列表（截面属性面板 mPropertyPanel 同款） ====================
        // 列表多选 + 右侧竖排 全部/增加/减少/清空；"增加"为行内编辑 + 名称自动补全选部件
        FoldSection* foldObject = new FoldSection("运动体对象", this);
        QGridLayout* assignLayout = new QGridLayout();
        m_listAssignPart = new QListWidget(this);
        m_listAssignPart->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_btnAllPart = new QToolButton();
        m_btnAllPart->setIcon(QIcon(":/mMainWidgets/Icon/xuanzequanbu.png"));
        m_btnAllPart->setToolTip("全部部件");
        m_btnAddPart = new QToolButton();
        m_btnAddPart->setIcon(QIcon(":/mMainWidgets/Icon/daoru3x.png"));
        m_btnAddPart->setToolTip("增加部件");
        m_btnReducePart = new QToolButton();
        m_btnReducePart->setIcon(QIcon(":/mMainWidgets/Icon/minimize3x.png"));
        m_btnReducePart->setToolTip("减少部件");
        m_btnClearPart = new QToolButton();
        m_btnClearPart->setIcon(QIcon(":/mMainWidgets/Icon/shanchu3x.png"));
        m_btnClearPart->setToolTip("清空部件");

        assignLayout->addWidget(m_listAssignPart, 0, 0, 8, 7);
        assignLayout->addWidget(m_btnAllPart, 0, 7);
        assignLayout->addWidget(m_btnAddPart, 1, 7);
        assignLayout->addWidget(m_btnReducePart, 2, 7);
        assignLayout->addWidget(m_btnClearPart, 3, 7);
        foldObject->addRow(assignLayout);
        m_mainLayout->addWidget(foldObject);

        connect(m_btnAllPart, &QToolButton::clicked, this, &mMotionBodyPanel::slot_allPartBtn);
        connect(m_btnAddPart, &QToolButton::clicked, this, &mMotionBodyPanel::slot_addPartBtn);
        connect(m_btnReducePart, &QToolButton::clicked, this, &mMotionBodyPanel::slot_reducePartBtn);
        connect(m_btnClearPart, &QToolButton::clicked, this, &mMotionBodyPanel::slot_clearPartBtn);

        // 列表的"激活"入口：点列表任意位置（含空白处，经 viewport 事件过滤）即接管拾取会话
        // （质心拾取让位），之后视口拾取/右键取消作用于部件；列表选中变化实时触发异色面高亮
        this->installEventFilter(this);
        m_listAssignPart->viewport()->installEventFilter(this);
        m_surfaceSyncTimer = new QTimer(this);
        m_surfaceSyncTimer->setSingleShot(true);
        m_surfaceSyncTimer->setInterval(0);
        connect(m_surfaceSyncTimer, &QTimer::timeout, this, [this]() {
            if (isEditing() && m_motionBodyData)
            {
                m_hasRenderedHighlight = false;
                if (getCVM && getCVM->getPreRenderWidget())
                    MxMotionExt::suppressDefaultPartBoxHighlight(getCVM->getPreRenderWidget());
                refreshBodySurfaceHighlight();
            }
            });
        connect(m_listAssignPart, &QListWidget::itemSelectionChanged, this, [this]() {
            if (isEditing())
                refreshBodySurfaceHighlight();
            });


        // ==================== 2. 质量属性选项与数值 ====================
        FoldSection* foldMass = new FoldSection("质量和惯性矩", this);

        // 下拉框：自动 / 自定义
        m_cmbMassOption = new QComboBox();
        m_cmbMassOption->addItem("由几何体自动计算");
        m_cmbMassOption->addItem("用户自定义");
        foldMass->addRow(new PanelLabel("属性选项:"), m_cmbMassOption);

        auto makeCalcLineEdit = [](bool nonNegative, const QString& unit = {}) {
            MxFunctions::mCalcLineEdit* le = new MxFunctions::mCalcLineEdit();
            le->setExpression("0");
            le->setEnabled(false); // 默认禁用，因为默认是"自动计算"
            le->setNonNegative(nonNegative);
            if (!unit.isEmpty())
                le->setUnit(unit);
            return le;
            };

        m_leMass = makeCalcLineEdit(true, QStringLiteral("kg")); // 质量非负
        m_leIxx = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));
        m_leIyy = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));
        m_leIzz = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));
        m_leIxy = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));
        m_leIxz = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));
        m_leIyz = makeCalcLineEdit(false, QStringLiteral("kg·mm²"));

        // 使用通用点坐标拾取控件作为“质心坐标”输入
        m_cmPicker = new mPointPickerWidget(QStringLiteral("质心坐标 (mm)"), QStringLiteral("模型拾取"), this);
        m_cmPicker->installEventFilter(this);
        installSafePointPickerCalculator(m_cmPicker);
        m_cmPicker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        m_cmPicker->setWidgetEnabled(false); // 默认禁用，因为默认是”自动计算”
        foldMass->addRow(m_cmPicker);

        // 质心控件一旦被激活（含用户点它的拾取按钮），部件列表让位：
        // 可视挂起 + 保留运动体面高亮与列表选中异色高亮（不占共享选中容器）
        connect(m_cmPicker, &mPointPickerWidget::pickControllerActivated, this, [this](mPickWidgetController*) {
            m_partPickActive = false;
            setPartPickActiveVisual(false);
            clearPartSelection();
            refreshBodySurfaceHighlight();
            });

        foldMass->addRow(new PanelLabel("质量:"), m_leMass);
        PanelLabel* inertiaTip = new PanelLabel("惯性矩 Ixx:");
        inertiaTip->setToolTip(QStringLiteral("关于质心的惯性张量分量，kg·mm²"));
        foldMass->addRow(inertiaTip, m_leIxx);
        foldMass->addRow(new PanelLabel("Iyy:"), m_leIyy);
        foldMass->addRow(new PanelLabel("Izz:"), m_leIzz);
        foldMass->addRow(new PanelLabel("Ixy:"), m_leIxy);
        foldMass->addRow(new PanelLabel("Ixz:"), m_leIxz);
        foldMass->addRow(new PanelLabel("Iyz:"), m_leIyz);

        m_mainLayout->addWidget(foldMass);


        // ==================== 3. 设置 ====================
        FoldSection* foldSettings = new FoldSection("设置", this);
        m_chkIsFixed = new QCheckBox("不使用运动副而固定运动体");
        foldSettings->addRow(m_chkIsFixed);

        // 初始线速度（全局坐标系），用于给运动体赋初速（如滑块滑动算例）
        auto makeVelEdit = [](const QString& unit) {
            auto* edit = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard);
            edit->setExpression("0");
            edit->setUnit(unit);
            return edit;
        };
        m_leInitVelX = makeVelEdit(QStringLiteral("mm/s"));
        m_leInitVelY = makeVelEdit(QStringLiteral("mm/s"));
        m_leInitVelZ = makeVelEdit(QStringLiteral("mm/s"));
        foldSettings->addRow(new PanelLabel("初速度 X:"), m_leInitVelX);
        foldSettings->addRow(new PanelLabel("初速度 Y:"), m_leInitVelY);
        foldSettings->addRow(new PanelLabel("初速度 Z:"), m_leInitVelZ);

        // 初始角速度（全局坐标系，°/s）
        m_leInitOmegaX = makeVelEdit(QStringLiteral("°/s"));
        m_leInitOmegaY = makeVelEdit(QStringLiteral("°/s"));
        m_leInitOmegaZ = makeVelEdit(QStringLiteral("°/s"));
        foldSettings->addRow(new PanelLabel("初角速度 X:"), m_leInitOmegaX);
        foldSettings->addRow(new PanelLabel("初角速度 Y:"), m_leInitOmegaY);
        foldSettings->addRow(new PanelLabel("初角速度 Z:"), m_leInitOmegaZ);
        m_mainLayout->addWidget(foldSettings);

        // ==================== 4. 刚柔耦合构件切换 ====================
        FoldSection* foldRigidFlex = new FoldSection("刚柔耦合切换", this);
        m_lblCouplingStatus = new QLabel(QStringLiteral("当前模式：刚体构件"), this);
        m_lblCouplingStatus->setWordWrap(true);
        foldRigidFlex->addRow(new PanelLabel("耦合模式:"), m_lblCouplingStatus);

        auto* rfBtnWrap = new QWidget(foldRigidFlex);
        auto* rfBtnLay = new QHBoxLayout(rfBtnWrap);
        rfBtnLay->setContentsMargins(0, 0, 0, 0);
        rfBtnLay->setSpacing(4);
        m_btnToggleRigidFlex = new QPushButton(QStringLiteral("切换为柔性体…"), rfBtnWrap);
        m_btnToggleRigidFlex->setObjectName(QStringLiteral("mxBodyToggleRigidFlexBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnToggleRigidFlex, false);
        m_btnEditBoundFlex = new QPushButton(QStringLiteral("柔性参数…"), rfBtnWrap);
        m_btnEditBoundFlex->setObjectName(QStringLiteral("mxBodyEditBoundFlexBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnEditBoundFlex, false);
        m_btnEditBoundFlex->setVisible(false);
        rfBtnLay->addWidget(m_btnToggleRigidFlex, 1);
        rfBtnLay->addWidget(m_btnEditBoundFlex, 1);
        foldRigidFlex->addRow(rfBtnWrap);
        m_mainLayout->addWidget(foldRigidFlex);

        connect(m_btnToggleRigidFlex, &QPushButton::clicked, this, [this]() {
            toggleBodyRigidFlexInteractive();
        });
        connect(m_btnEditBoundFlex, &QPushButton::clicked, this, [this]() {
            if (!m_motionBodyData || !getCVM || !getCVM->getModelData())
                return;
            ModelData::mModelData* md = getCVM->getModelData();
            auto& rec = MxMotionExt::mxMotionRecord(md);
            MxMotionExt::syncRecordToDocument(md, rec);
            const int bodyId = m_motionBodyData->getId();
            for (int fid : rec.autoFlexes.getAllIDs()) {
                if (mMotionRefMap::get(Physical_MotionAutoFlex, fid, Physical_MotionBody) == bodyId) {
                    MxMotionExt::MotionPanelHub::instance()->openEditAutoFlex(fid);
                    return;
                }
            }
            for (const auto& v : rec.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
                const auto row = v.toObject();
                if (row.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId) {
                    MxMotionExt::MotionPanelHub::instance()->openEditExtendedEntity(
                        QStringLiteral("importedMnfBodies"), row.value(QStringLiteral("id")).toInt(-1));
                    return;
                }
            }
        });

        m_mainLayout->addStretch();


        //连接信号
        // 2. 固定选项修改（若切换为固定体，自动停用挂载在该运动体上的柔性体以避免前处理校验冲突）
        connect(m_chkIsFixed, &QCheckBox::toggled, this, [this](bool checked) {
            if (!m_motionBodyData)
                return;
            m_motionBodyData->setIsFixed(checked);
            const int bodyId = m_motionBodyData->getId();

            if (checked && getCVM && getCVM->getModelData()) {
                ModelData::mModelData* md = getCVM->getModelData();
                auto& rec = MxMotionExt::mxMotionRecord(md);
                bool disabledAnyFlex = false;
                for (int fid : rec.autoFlexes.getAllIDs()) {
                    auto* af = rec.autoFlexes.getData(fid);
                    if (!af || !af->isEnabled())
                        continue;
                    if (mMotionRefMap::get(Physical_MotionAutoFlex, fid, Physical_MotionBody) == bodyId) {
                        af->setEnabled(false);
                        disabledAnyFlex = true;
                        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, fid);
                    }
                }
                MxMotionExt::syncRecordToDocument(md, rec);
                const auto mnfArr = rec.extDoc.collection(QStringLiteral("importedMnfBodies"));
                for (const auto& v : mnfArr) {
                    QJsonObject row = v.toObject();
                    if (row.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId
                        && row.value(QStringLiteral("enabled")).toBool(true)) {
                        const int mid = row.value(QStringLiteral("id")).toInt(-1);
                        row.insert(QStringLiteral("enabled"), false);
                        MxMotionExt::upsertExtendedEntity(md, rec, QStringLiteral("importedMnfBodies"), row);
                        disabledAnyFlex = true;
                        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                            QStringLiteral("importedMnfBodies"), mid, false);
                    }
                }
                if (disabledAnyFlex) {
                    mGlobalSignals::getInstance()->outputMessageSig(
                        QStringLiteral("运动体 %1 已设为固定体，关联的柔性体已自动停用。").arg(m_motionBodyData->getName()));
                }
            }

            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, bodyId);
            });

        // 2.5 初始线速度（editingFinished 写回）
        auto velChanged = [this](QLineEdit* edit, int axis) {
            if (!m_motionBodyData) return;
            QVector3D vel = m_motionBodyData->getInitialVelocity();
            const double fallback = (axis == 0) ? vel.x() : (axis == 1 ? vel.y() : vel.z());
            const double v = MxMotionExt::evalMotionCalcOrDefault(edit, fallback);
            if (axis == 0) vel.setX(v); else if (axis == 1) vel.setY(v); else vel.setZ(v);
            m_motionBodyData->setInitialVelocity(vel);
            };
        connect(m_leInitVelX, &QLineEdit::editingFinished, this, [this, velChanged]() { velChanged(m_leInitVelX, 0); });
        connect(m_leInitVelY, &QLineEdit::editingFinished, this, [this, velChanged]() { velChanged(m_leInitVelY, 1); });
        connect(m_leInitVelZ, &QLineEdit::editingFinished, this, [this, velChanged]() { velChanged(m_leInitVelZ, 2); });

        // 初始角速度（editingFinished 写回，°/s 全局系）
        auto omegaChanged = [this](QLineEdit* edit, int axis) {
            if (!m_motionBodyData) return;
            QVector3D omega = m_motionBodyData->getInitialAngularVelocity();
            const double fallback = (axis == 0) ? omega.x() : (axis == 1 ? omega.y() : omega.z());
            const double w = MxMotionExt::evalMotionCalcOrDefault(edit, fallback);
            if (axis == 0) omega.setX(w); else if (axis == 1) omega.setY(w); else omega.setZ(w);
            m_motionBodyData->setInitialAngularVelocity(omega);
            };
        connect(m_leInitOmegaX, &QLineEdit::editingFinished, this, [this, omegaChanged]() { omegaChanged(m_leInitOmegaX, 0); });
        connect(m_leInitOmegaY, &QLineEdit::editingFinished, this, [this, omegaChanged]() { omegaChanged(m_leInitOmegaY, 1); });
        connect(m_leInitOmegaZ, &QLineEdit::editingFinished, this, [this, omegaChanged]() { omegaChanged(m_leInitOmegaZ, 2); });

        // 3. 质量选项下拉框切换
        connect(m_cmbMassOption, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            bool isCustom = (index == 1);

            // --- 新增：将模式状态写入数据类 ---
            if (m_motionBodyData) {
                m_motionBodyData->setIsCustomMassProps(isCustom);
            }

            // 控制控件的亮/灰显
            m_leMass->setEnabled(isCustom);
            m_cmPicker->setWidgetEnabled(isCustom);
            m_leIxx->setEnabled(isCustom); m_leIyy->setEnabled(isCustom); m_leIzz->setEnabled(isCustom);
            m_leIxy->setEnabled(isCustom); m_leIxz->setEnabled(isCustom); m_leIyz->setEnabled(isCustom);

            // 如果切回了"自动计算"，且当前有选中的几何体，立刻触发计算并同步
            if (!isCustom && m_motionBodyData && !mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part).empty()) {
                performAutoCalculation();
            }

            // 3. 将数据反向刷新到界面上让用户看到
            updateUIFromData();

            // 仅切回"自动计算"时质心控件因禁用自动失活并交还部件列表；
            // 切到"用户自定义"时保留当前部件包围盒拾取，直至用户主动点击质心"模型拾取"按钮
            if (!isCustom)
            {
                if (m_cmPicker && m_cmPicker->pickController())
                    m_cmPicker->pickController()->setPickActive(false);
                activatePartPick();
            }
            });

        // 4. 质量数值实时同步
        connect(m_leMass, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionBodyData)
                m_motionBodyData->setMass(std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_leMass, m_motionBodyData->getMass())));
            });

        // 5. 质心坐标实时同步 (通用点坐标拾取控件)
        connect(m_cmPicker, &mPointPickerWidget::coordinateChanged, this, [this]() {
            if (m_motionBodyData) {
                const QVector3D pt = m_cmPicker->coordinate();
                m_motionBodyData->setCenterOfMass(pt);
                if (getCVM && getCVM->getPreRenderWidget())
                {
                    auto commonShapeRender = getCVM->getPreRenderWidget()->getCommonShapeRender();
                    if (commonShapeRender)
                    {
                        //注意：拾取信号链内严禁 ClearPreWidget*Pick/UpdatePreWidgetHighlight，
                        //否则激活中的拾取控件会被空捕获清掉刚拾取的数据与高亮
                        commonShapeRender->appendPoint("massPoint", { pt },
                            mMotionPanelColors::vec(mMotionPanelColors::pointA()));
                        getCVM->getPreRenderWidget()->updatePaint();
                    }
                }
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, m_motionBodyData->getId());
            }
            });

        // 6. 惯性矩实时同步
        auto updateInertiaLogic = [this]() {
            if (m_motionBodyData) {
                const QVector<double> prev = m_motionBodyData->getInertia();
                auto cur = [&](int idx) { return idx < prev.size() ? prev[idx] : 0.0; };
                m_motionBodyData->setInertia({
                    MxMotionExt::evalMotionCalcOrDefault(m_leIxx, cur(0)),
                    MxMotionExt::evalMotionCalcOrDefault(m_leIyy, cur(1)),
                    MxMotionExt::evalMotionCalcOrDefault(m_leIzz, cur(2)),
                    MxMotionExt::evalMotionCalcOrDefault(m_leIxy, cur(3)),
                    MxMotionExt::evalMotionCalcOrDefault(m_leIxz, cur(4)),
                    MxMotionExt::evalMotionCalcOrDefault(m_leIyz, cur(5))
                });
            }
            };

        connect(m_leIxx, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
        connect(m_leIyy, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
        connect(m_leIzz, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
        connect(m_leIxy, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
        connect(m_leIxz, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
        connect(m_leIyz, &QLineEdit::editingFinished, this, [updateInertiaLogic]() { updateInertiaLogic(); });
    }

    mMotionBodyPanel::~mMotionBodyPanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }

    }

    void mMotionBodyPanel::newMotionBodyPanel()
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        setEditing(true);
        connectSig();

        int motionBodyID = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody).createID();
        m_motionBodyData = new mMotionBody(motionBodyID);

        m_motionBodyData->setName(MxMotionExt::mxMotionModel(getCVM->getModelData())->createNameByType(Physical_MotionBody, "运动体"));
        MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalField<mMotionBody>(m_motionBodyData);

        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(true, m_motionBodyData->getId());
    }

    void mMotionBodyPanel::editMotionBodyPanel(int id)
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        setEditing(true);
        m_motionBodyData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody).getData(id);
        if (!m_motionBodyData)
            return;

        if (m_listAssignPart)
        {
            const QSignalBlocker blockerSel(m_listAssignPart);
            m_listAssignPart->clearSelection();
        }

        emit MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);

        connectSig();

        // 先将质心拾取器失活并仅清理其自身临时层（避免调用 clearAllHighlight 启动异步清空共享选择集定时器）
        if (m_cmPicker && m_cmPicker->pickController())
        {
            m_cmPicker->pickController()->setPickActive(false);
            m_cmPicker->pickController()->clearAllTempHighlight();
        }

        m_suppressHighlightDuringInit = true;
        updateUIFromData();

        // 树节点或外部打开运动体面板时，默认激活“运动体对象”部件列表会话并使用与正常拾取一致的面高亮；
        // 将首次三维面高亮合并至事件循环末尾的 m_surfaceSyncTimer（严格排在 mPickWidgetHighlightServiceBase 0ms 定时器之后），
        // 既彻底覆盖宿主延迟刷出的默认 PartAABB 包围盒线框，又避免大装配体连续两次重建面高亮。
        activatePartPick();
        m_suppressHighlightDuringInit = false;
        m_hasRenderedHighlight = false;
        scheduleSurfaceHighlightSync();
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionBodyPanel::onMotionBodyDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_motionBodyData == nullptr || id != m_motionBodyData->getId())
                return;
        }
        if (m_surfaceSyncTimer)
            m_surfaceSyncTimer->stop();
        m_partPickActive = false;
        clearBodySurfaceHighlight();
        m_motionBodyData = nullptr;
    }

    void mMotionBodyPanel::uneditMotionBodyPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        if (m_surfaceSyncTimer)
            m_surfaceSyncTimer->stop();
        m_partPickActive = false;
        m_motionBodyData = nullptr;
        if (m_listAssignPart)
        {
            const QSignalBlocker blockerSel(m_listAssignPart);
            m_listAssignPart->clearSelection();
        }
        //退出编辑时失活拾取控件并清理高亮
        if (m_cmPicker && m_cmPicker->pickController())
        {
            m_cmPicker->pickController()->setPickActive(false);
            m_cmPicker->clearAllHighlight();
            //拾取数据是临时的（确定值已入数据类），退出编辑清空防残留高亮
            m_cmPicker->pickController()->displayData(PickWidgetData());
        }
        disconnectSig();
        clearPartSelection();  // 退出编辑清空视口拾取选择集，防残留高亮串到下个面板
        clearBodySurfaceHighlight();
        clearPartTempHighlight();  // 挂起临时层同样清理（自定义质心模式下存在）
        setPartPickActiveVisual(false);
        if (getCVM && getCVM->getPreRenderWidget())
        {
            if (auto commonShape = getCVM->getPreRenderWidget()->getCommonShapeRender())
                commonShape->deletePoint("massPoint");
        }
    }

    void mMotionBodyPanel::performAutoCalculation() {
        if (!m_motionBodyData || !getCVM || !getCVM->getModelData())
            return;
        auto partSet = mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part);
        if (partSet.empty())
            return;
        auto* geoMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getGeoEngineDataMgr();
        if (!geoMgr)
            return;

        try {
            //【OCC摘除·引擎化】与求解线程同栈切几何引擎 calcCalculatePartMass，密度缺省沿用 7.85e-6 kg/mm³（钢）
            const GeoNeutralData::GeoSolidMass geoProps =
                geoMgr->engine().calcCalculatePartMass(std::vector<int>(partSet.begin(), partSet.end()), 7.85e-6);
            if (geoProps.mass <= 1e-12)
                return; // 无几何或计算失败（-1 哨兵）：保留现有值，不写入垃圾数据

            m_motionBodyData->setMass(geoProps.mass);
            m_motionBodyData->setCenterOfMass(geoProps.centroid);
            m_motionBodyData->setInertia({ geoProps.Ixx, geoProps.Iyy, geoProps.Izz,
                                           geoProps.Ixy, geoProps.Ixz, geoProps.Iyz });
        } catch (...) {}
    }

    // 部件变更后的统一收尾：自动模式重算质量属性 + 全量反显 + 通知树/视口刷新
    void mMotionBodyPanel::finishPartAssignmentChanged()
    {
        if (m_cmbMassOption->currentIndex() == 0) {
            performAutoCalculation();
        }

        updateUIFromData();

        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, m_motionBodyData->getId());
    }

    void mMotionBodyPanel::slot_allPartBtn()
    {
        if (!m_motionBodyData || !getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        auto meshData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getMeshData();
        const QStringList partList = meshData->getAllPartNames();

        // 列表整体替换为全部部件；映射关系同步重置（清掉已删部件的残留）
        m_listAssignPart->clear();
        m_listAssignPart->addItems(partList);

        auto& mapRelation = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMapRelationManager();
        mapRelation.clearMotionRole(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part, MapRelation_None);
        std::vector<int> allIds;
        for (const QString& name : partList) {
            const int partId = meshData->getPartIdByPartName(name);
            if (partId == -1)
                continue;
            allIds.push_back(partId);
            mapRelation.appendMapRelation(
                { Physical_MotionBody, m_motionBodyData->getId() }, { Physical_Part, partId });
        }

        highlightPart(allIds);  // 视口拾取选择集同步高亮（截面属性面板同款互通）
        finishPartAssignmentChanged();
    }

    void mMotionBodyPanel::slot_addPartBtn()
    {
        if (!m_motionBodyData || !getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        // 候选 = 当前模型全部部件名
        QStringListModel* tempModel = new QStringListModel(this);
        tempModel->setStringList(MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData()->getAllPartNames());

        QListWidgetItem* newItem = new QListWidgetItem();
        m_listAssignPart->insertItem(0, newItem);

        QLineEdit* editor = new QLineEdit(m_listAssignPart);
        m_listAssignPart->setItemWidget(newItem, editor);
        editor->setFocus();

        // 自动补全（大小写不敏感、包含匹配）
        QCompleter* completer = new QCompleter(tempModel, editor);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
        completer->setCompletionMode(QCompleter::PopupCompletion);
        editor->setCompleter(completer);
        completer->complete();

        QPointer<QLineEdit> editorGuard(editor);
        auto finishFlag = std::make_shared<bool>(false);

        std::function<void()> finishEditing = [=]() mutable {
            if (*finishFlag) return;
            *finishFlag = true;

            // 统一清理
            auto cleanUp = [&]() {
                editorGuard->deleteLater();
                tempModel->deleteLater();
                };

            // 编辑器已被删除：该行废弃
            if (!editorGuard) {
                int r = m_listAssignPart->row(newItem);
                if (r >= 0) delete m_listAssignPart->takeItem(r);
                return;
            }

            // 获取当前行号
            int row = m_listAssignPart->row(newItem);
            if (row < 0) {
                cleanUp();
                return;
            }

            m_listAssignPart->removeItemWidget(newItem);
            QString text = editorGuard->text().trimmed();

            // 空值 / 不在候选列表 / 与已选重复：该行废弃
            if (text.isEmpty() || !tempModel->stringList().contains(text)) {
                delete m_listAssignPart->takeItem(row);
                cleanUp();
                return;
            }
            for (int i = 0; i < m_listAssignPart->count(); ++i)
            {
                QListWidgetItem* it = m_listAssignPart->item(i);
                if (it == newItem) continue;
                if (it && it->text() == text) {
                    delete m_listAssignPart->takeItem(row);
                    cleanUp();
                    return;
                }
            }

            // 名称反查部件ID
            const int partId = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData()->getPartIdByPartName(text);
            if (partId == -1 || !m_motionBodyData) {
                delete m_listAssignPart->takeItem(row);
                cleanUp();
                return;
            }

            newItem->setText(text);
            MxMotionExt::mxMotionModel(getCVM->getModelData())->getMapRelationManager().appendMapRelation(
                { Physical_MotionBody, m_motionBodyData->getId() }, { Physical_Part, partId });

            cleanUp();
            highlightPart({ partId });  // 视口拾取选择集同步高亮
            finishPartAssignmentChanged();
            };

        connect(completer, QOverload<const QString&>::of(&QCompleter::activated),
            editor, [=](const QString& choice)
            {
                if (editorGuard)
                {
                    editorGuard->setText(choice);
                    finishEditing();
                }
            }, Qt::UniqueConnection);

        connect(editor, &QLineEdit::editingFinished, editor, finishEditing, Qt::UniqueConnection);
    }

    void mMotionBodyPanel::slot_reducePartBtn()
    {
        if (!m_motionBodyData || !getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        const auto selectedItems = m_listAssignPart->selectedItems();
        if (selectedItems.isEmpty()) return;

        auto& mapRelation = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMapRelationManager();
        auto meshData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getMeshData();
        std::vector<int> removedIds;

        // 遍历删除每一个选中行（按部件名反查ID删单条映射）
        for (QListWidgetItem* item : selectedItems)
        {
            if (!item) continue;

            const int row = m_listAssignPart->row(item);
            if (row < 0) continue;

            const int partId = meshData->getPartIdByPartName(item->text().trimmed());
            if (partId != -1) {
                removedIds.push_back(partId);
                mapRelation.deleteMapRelation(
                    { Physical_MotionBody, m_motionBodyData->getId() },
                    { Physical_Part, partId });
            }

            delete m_listAssignPart->takeItem(row);
        }

        unHighlightPart(removedIds);  // 视口拾取选择集同步去高亮
        finishPartAssignmentChanged();
    }

    void mMotionBodyPanel::slot_clearPartBtn()
    {
        if (!m_motionBodyData)
            return;
        MxMotionExt::mxMotionModel(getCVM->getModelData())->getMapRelationManager().clearMotionRole(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part, MapRelation_None);
        m_listAssignPart->clear();

        clearPartSelection();  // 视口拾取选择集同步清空
        finishPartAssignmentChanged();
    }

    void mMotionBodyPanel::updateUIFromData()
    {
        if (!getCVM)
        {
            return;
        }

        if (!m_motionBodyData)
            return;


        // 【极其关键】：使用 QSignalBlocker 阻塞信号！
        // 因为我们马上要用代码修改 SpinBox 和 LineEdit 的值，
        // 如果不阻塞，修改 UI 就会触发我们上面写的 Lambda 信号，导致死循环或者多余的数据覆盖。

        const QSignalBlocker blockerFixed(m_chkIsFixed);
        m_chkIsFixed->setChecked(m_motionBodyData->getIsFixed());

        const QVector3D initVel = m_motionBodyData->getInitialVelocity();
        const QSignalBlocker blockerVX(m_leInitVelX); m_leInitVelX->setExpression(QString::number(initVel.x()));
        const QSignalBlocker blockerVY(m_leInitVelY); m_leInitVelY->setExpression(QString::number(initVel.y()));
        const QSignalBlocker blockerVZ(m_leInitVelZ); m_leInitVelZ->setExpression(QString::number(initVel.z()));

        const QVector3D initOmega = m_motionBodyData->getInitialAngularVelocity();
        const QSignalBlocker blockerWX(m_leInitOmegaX); m_leInitOmegaX->setExpression(QString::number(initOmega.x()));
        const QSignalBlocker blockerWY(m_leInitOmegaY); m_leInitOmegaY->setExpression(QString::number(initOmega.y()));
        const QSignalBlocker blockerWZ(m_leInitOmegaZ); m_leInitOmegaZ->setExpression(QString::number(initOmega.z()));

        // 刷新已分配部件列表（保留用户先前在列表中的选中项，确保异色面高亮不丢失）
        QSet<QString> prevSelectedNames;
        for (QListWidgetItem* selIt : m_listAssignPart->selectedItems())
        {
            if (selIt)
                prevSelectedNames.insert(selIt->text().trimmed());
        }
        {
            const QSignalBlocker blockerList(m_listAssignPart);
            m_listAssignPart->clear();
            auto* meshData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData();
            for (int geoId : mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part))
            {
                const QString partName = meshData ? meshData->getPartNameByPartId(geoId) : QString();
                auto* item = new QListWidgetItem(partName, m_listAssignPart);
                if (!partName.isEmpty() && prevSelectedNames.contains(partName.trimmed()))
                    item->setSelected(true);
            }
        }

        // 拾取比对基准与面板数据对齐（面板内变更不通知拾取会话，此处保持一致）
        const auto assignedNow = mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part);
        m_lastPickPartData.assign(assignedNow.begin(), assignedNow.end());

        if (!m_suppressHighlightDuringInit)
            refreshBodySurfaceHighlight();

        // 部件高亮统一由拾取选择集负责（editMotionBodyPanel/highlightPart 一族），
        // 不直写共享 "red" 渲染——该渲染被接触面板/符号管理器共用，直写会互相覆盖产生残留

        //还原下拉框状态与控件亮显状态
        const QSignalBlocker blockerMassOpt(m_cmbMassOption);
        bool isCustom = m_motionBodyData->getIsCustomMassProps();
        m_cmbMassOption->setCurrentIndex(isCustom ? 1 : 0);

        m_leMass->setEnabled(isCustom);
        m_cmPicker->setWidgetEnabled(isCustom);
        m_leIxx->setEnabled(isCustom); m_leIyy->setEnabled(isCustom); m_leIzz->setEnabled(isCustom);
        m_leIxy->setEnabled(isCustom); m_leIxz->setEnabled(isCustom); m_leIyz->setEnabled(isCustom);

        // 刷新质量
        const QSignalBlocker blockerMass(m_leMass);
        m_leMass->setExpression(QString::number(m_motionBodyData->getMass(), 'g', 17));

        // 刷新质心：同步到通用点坐标拾取控件
        const QVector3D cmPos = m_motionBodyData->getCenterOfMass();
        m_cmPicker->setCoordinate(cmPos);
        if (getCVM && getCVM->getPreRenderWidget())
        {
            auto commonShapeRender = getCVM->getPreRenderWidget()->getCommonShapeRender();
            if (commonShapeRender)
            {
                //注意：本函数会被拾取信号链间接触发，清理拾取会误伤激活中的拾取会话
                commonShapeRender->appendPoint("massPoint", { cmPos },
                    mMotionPanelColors::vec(mMotionPanelColors::pointA()));
                if (!m_suppressHighlightDuringInit)
                    getCVM->getPreRenderWidget()->updatePaint();
            }
        }

        // 刷新惯性矩
        QVector<double> inertia = m_motionBodyData->getInertia();
        if (inertia.size() == 6) {
            const QSignalBlocker blockerIxx(m_leIxx); m_leIxx->setExpression(QString::number(inertia[0], 'g', 17));
            const QSignalBlocker blockerIyy(m_leIyy); m_leIyy->setExpression(QString::number(inertia[1], 'g', 17));
            const QSignalBlocker blockerIzz(m_leIzz); m_leIzz->setExpression(QString::number(inertia[2], 'g', 17));
            const QSignalBlocker blockerIxy(m_leIxy); m_leIxy->setExpression(QString::number(inertia[3], 'g', 17));
            const QSignalBlocker blockerIxz(m_leIxz); m_leIxz->setExpression(QString::number(inertia[4], 'g', 17));
            const QSignalBlocker blockerIyz(m_leIyz); m_leIyz->setExpression(QString::number(inertia[5], 'g', 17));
        }

        refreshRigidFlexCouplingSection();
    }

    void mMotionBodyPanel::refreshRigidFlexCouplingSection()
    {
        if (!m_lblCouplingStatus || !m_btnToggleRigidFlex || !m_btnEditBoundFlex)
            return;
        if (!m_motionBodyData || !getCVM || !getCVM->getModelData()) {
            m_lblCouplingStatus->setText(QStringLiteral("刚体构件"));
            m_btnToggleRigidFlex->setText(QStringLiteral("切换为柔性体…"));
            m_btnToggleRigidFlex->setEnabled(false);
            m_btnEditBoundFlex->setVisible(false);
            return;
        }
        ModelData::mModelData* md = getCVM->getModelData();
        auto& rec = MxMotionExt::mxMotionRecord(md);
        const int bodyId = m_motionBodyData->getId();
        const bool isFixed = m_motionBodyData->getIsFixed();

        int activeAutoFlexId = -1, anyAutoFlexId = -1;
        QString autoFlexName;
        for (int fid : rec.autoFlexes.getAllIDs()) {
            if (mMotionRefMap::get(Physical_MotionAutoFlex, fid, Physical_MotionBody) == bodyId) {
                if (auto* af = rec.autoFlexes.getData(fid)) {
                    anyAutoFlexId = fid;
                    autoFlexName = af->getName();
                    if (af->isEnabled())
                        activeAutoFlexId = fid;
                }
            }
        }
        int activeMnfId = -1, anyMnfId = -1;
        QString mnfName;
        for (const auto& v : rec.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
            const auto row = v.toObject();
            if (row.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId) {
                anyMnfId = row.value(QStringLiteral("id")).toInt(-1);
                mnfName = row.value(QStringLiteral("name")).toString(QStringLiteral("MNF柔性体"));
                if (row.value(QStringLiteral("enabled")).toBool(true))
                    activeMnfId = anyMnfId;
            }
        }

        m_btnToggleRigidFlex->setEnabled(!isFixed || activeAutoFlexId >= 0 || activeMnfId >= 0);
        if (activeAutoFlexId >= 0) {
            const QString anaMode = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), activeAutoFlexId)
                                        .value(QStringLiteral("modalAnalysisMode")).toString();
            const QString modeTag = (anaMode == QLatin1String("ResidualVector"))
                                        ? QStringLiteral("残余矢量模态")
                                        : QStringLiteral("常规模态");
            m_lblCouplingStatus->setText(QStringLiteral("柔性耦合中 (%1 · %2)").arg(autoFlexName, modeTag));
            m_btnToggleRigidFlex->setText(QStringLiteral("切换为刚体"));
            m_btnToggleRigidFlex->setToolTip(QStringLiteral("一键停用柔性耦合退回刚体计算（保留全部运动副、载荷及柔性体参数不丢失）"));
            m_btnEditBoundFlex->setVisible(true);
        } else if (activeMnfId >= 0) {
            m_lblCouplingStatus->setText(QStringLiteral("柔性耦合中 (%1 · 外部MNF)").arg(mnfName));
            m_btnToggleRigidFlex->setText(QStringLiteral("切换为刚体"));
            m_btnToggleRigidFlex->setToolTip(QStringLiteral("一键停用 MNF 柔性耦合退回刚体计算（保留全部运动副与载荷绑定）"));
            m_btnEditBoundFlex->setVisible(true);
        } else if (anyAutoFlexId >= 0 || anyMnfId >= 0) {
            const QString savedName = (anyAutoFlexId >= 0) ? autoFlexName : mnfName;
            m_lblCouplingStatus->setText(QStringLiteral("刚体构件（已挂起柔体：%1）").arg(savedName));
            m_btnToggleRigidFlex->setText(QStringLiteral("切换为柔性体"));
            m_btnToggleRigidFlex->setToolTip(QStringLiteral("一键恢复已有柔性体参与刚柔耦合计算（原运动副绑定自动复用）"));
            m_btnEditBoundFlex->setVisible(true);
        } else {
            m_lblCouplingStatus->setText(isFixed ? QStringLiteral("固定刚体构件") : QStringLiteral("刚体构件"));
            m_btnToggleRigidFlex->setText(QStringLiteral("切换为柔性体…"));
            m_btnToggleRigidFlex->setToolTip(QStringLiteral("为当前运动体配置自动柔性体（保留既有运动副、驱动和力元连接）"));
            m_btnEditBoundFlex->setVisible(false);
        }
    }

    void mMotionBodyPanel::toggleBodyRigidFlexInteractive()
    {
        if (!m_motionBodyData || !getCVM || !getCVM->getModelData())
            return;
        ModelData::mModelData* md = getCVM->getModelData();
        auto& rec = MxMotionExt::mxMotionRecord(md);
        const int bodyId = m_motionBodyData->getId();

        int activeAutoFlexId = -1, anyAutoFlexId = -1;
        for (int fid : rec.autoFlexes.getAllIDs()) {
            if (mMotionRefMap::get(Physical_MotionAutoFlex, fid, Physical_MotionBody) == bodyId) {
                anyAutoFlexId = fid;
                if (auto* af = rec.autoFlexes.getData(fid); af && af->isEnabled())
                    activeAutoFlexId = fid;
            }
        }
        int activeMnfId = -1, anyMnfId = -1;
        for (const auto& v : rec.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
            const auto row = v.toObject();
            if (row.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId) {
                anyMnfId = row.value(QStringLiteral("id")).toInt(-1);
                if (row.value(QStringLiteral("enabled")).toBool(true))
                    activeMnfId = anyMnfId;
            }
        }

        if (activeAutoFlexId >= 0) {
            if (auto* af = rec.autoFlexes.getData(activeAutoFlexId)) {
                af->setEnabled(false);
                MxMotionExt::syncRecordToDocument(md, rec);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, activeAutoFlexId);
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("构件 %1 已切换为刚体模式，原柔性体配置已保留。").arg(m_motionBodyData->getName()));
            }
            refreshRigidFlexCouplingSection();
            return;
        }
        if (activeMnfId >= 0) {
            QJsonObject row = rec.extDoc.entity(QStringLiteral("importedMnfBodies"), activeMnfId);
            if (!row.isEmpty()) {
                row.insert(QStringLiteral("enabled"), false);
                MxMotionExt::upsertExtendedEntity(md, rec, QStringLiteral("importedMnfBodies"), row);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                    QStringLiteral("importedMnfBodies"), activeMnfId, false);
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("构件 %1 已切换为刚体模式，原 MNF 柔性绑定已保留。").arg(m_motionBodyData->getName()));
            }
            refreshRigidFlexCouplingSection();
            return;
        }
        if (m_motionBodyData->getIsFixed())
            return;

        if (anyAutoFlexId >= 0) {
            if (auto* af = rec.autoFlexes.getData(anyAutoFlexId)) {
                af->setEnabled(true);
                MxMotionExt::enforceBodyFlexMutualExclusion(md, rec, bodyId, /*useImportedMnf=*/false, anyAutoFlexId);
                MxMotionExt::syncRecordToDocument(md, rec);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, anyAutoFlexId);
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("构件 %1 已切换为柔性耦合模式。").arg(m_motionBodyData->getName()));
            }
            refreshRigidFlexCouplingSection();
            return;
        }
        if (anyMnfId >= 0) {
            QJsonObject row = rec.extDoc.entity(QStringLiteral("importedMnfBodies"), anyMnfId);
            if (!row.isEmpty()) {
                row.insert(QStringLiteral("enabled"), true);
                MxMotionExt::upsertExtendedEntity(md, rec, QStringLiteral("importedMnfBodies"), row);
                MxMotionExt::enforceBodyFlexMutualExclusion(md, rec, bodyId, /*useImportedMnf=*/true, anyMnfId);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                    QStringLiteral("importedMnfBodies"), anyMnfId, false);
                mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("构件 %1 已切换为 MNF 柔性耦合模式。").arg(m_motionBodyData->getName()));
            }
            refreshRigidFlexCouplingSection();
            return;
        }

        // 尚无柔性体定义：直接跳转到自动柔性体面板并预选中当前运动体
        MxMotionExt::MotionPanelHub::instance()->openNewAutoFlex(bodyId);
    }

    void mMotionBodyPanel::connectSig()
    {
        disconnectSig();
        if (!getCVM || !getCVM->getPreRenderWidget())
        {
            return;
        }

        conn_geo = connect(getCVM->getPreRenderWidget()->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyPanel::slot_finishedPick);
    }

    void mMotionBodyPanel::disconnectSig()
    {
        if (conn_geo)
            disconnect(conn_geo);
    }

        void mMotionBodyPanel::slot_finishedPick()
        {
            if (!isEditing() || !getCVM || !getCVM->getPreRenderWidget() || !getCVM->getModelData() || !m_motionBodyData)
            {
                return;
            }
            //质心拾取会话激活期间让位：点拾取会整体替换共享选择容器（部件集被清空），
            //此时做部件同步等于拾取一个质心点就清空部件列表；列表会话经 activatePartPick() 接管
            if (m_cmPicker && m_cmPicker->pickController() && m_cmPicker->pickController()->isPickActive())
            {
                return;
            }
            if (m_inPickSync)
            {
                return;
            }
            m_inPickSync = true;

            //注意：
            // 1) 不能用 getCurrentPickDataType==None 做早退——右键取消清空最后一件后计数为 0 会判成 None；
            // 2) 严禁在此处调用 UpdatePreWidgetHighlight(w)——视口拾取管线已在发射 ReadyToReadContainer 前
            //    完成高亮刷新，而 UpdatePreWidgetHighlight 内部会再次 emit ReadyToReadContainer，
            //    导致 slot_finishedPick 无限递归栈溢出崩溃！
            auto& mapRelation = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMapRelationManager();
            const auto partIds = MechPreData::getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
            const int bodyId = m_motionBodyData->getId();

            QSet<int> prevSet;
            for (int id : m_lastPickPartData)
                prevSet.insert(id);
            QSet<int> curSet;
            for (int id : partIds)
                curSet.insert(id);

            bool changed = false;
            for (int id : m_lastPickPartData)
            {
                if (!curSet.contains(id))
                {
                    mapRelation.deleteMapRelation({ Physical_MotionBody, bodyId }, { Physical_Part, id });
                    changed = true;
                }
            }
            for (int id : partIds)
            {
                if (!prevSet.contains(id))
                {
                    mapRelation.appendMapRelation({ Physical_MotionBody, bodyId }, { Physical_Part, id });
                    changed = true;
                }
            }

            m_lastPickPartData = partIds;
            if (changed)
            {
                finishPartAssignmentChanged();
                m_lastPickPartData = partIds;
            }
            if (auto* w = getCVM->getPreRenderWidget())
            {
                m_hasRenderedHighlight = false;
                MxMotionExt::suppressDefaultPartBoxHighlight(w);
                refreshBodySurfaceHighlight();
                w->updatePaint();
            }
            m_inPickSync = false;
        }

        // 拾取会话选择集同步：先断开拾取信号防重入，操作选择集后抑制默认包围盒线框并切换为三维面高亮
        void mMotionBodyPanel::highlightPart(std::vector<int> ids)
        {
            if (!getCVM || !getCVM->getPreRenderWidget() || ids.empty())
                return;
            if (conn_geo)
                disconnect(conn_geo);
            auto* w = getCVM->getPreRenderWidget();
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            MechPreData::addPreWidgetSelectPartID(w, ids);
            m_hasRenderedHighlight = false;
            MxMotionExt::suppressDefaultPartBoxHighlight(w);
            refreshBodySurfaceHighlight();
            w->updatePaint();

            conn_geo = connect(w->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyPanel::slot_finishedPick);
            m_lastPickPartData = MechPreData::getPreWidgetSelectPartID(w);
        }

        void mMotionBodyPanel::unHighlightPart(std::vector<int> ids)
        {
            if (!getCVM || !getCVM->getPreRenderWidget() || ids.empty())
                return;
            if (conn_geo)
                disconnect(conn_geo);
            auto* w = getCVM->getPreRenderWidget();
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            MechPreData::reducePreWidgetSelectPartID(w, ids);
            m_hasRenderedHighlight = false;
            MxMotionExt::suppressDefaultPartBoxHighlight(w);
            refreshBodySurfaceHighlight();
            w->updatePaint();

            conn_geo = connect(w->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyPanel::slot_finishedPick);
            m_lastPickPartData = MechPreData::getPreWidgetSelectPartID(w);
        }

        void mMotionBodyPanel::clearPartSelection()
        {
            if (!getCVM || !getCVM->getPreRenderWidget())
                return;
            auto* w = getCVM->getPreRenderWidget();
            // 仅拾取选择集非空时才需要断开重连（清空会触发 ReadyToReadContainer 重入）
            const auto selIds = MechPreData::getPreWidgetSelectPartID(w);
            if (selIds.empty())
            {
                MxMotionExt::suppressDefaultPartBoxHighlight(w);
                m_lastPickPartData.clear();
                return;
            }
            if (conn_geo)
                disconnect(conn_geo);
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            MechPreData::reducePreWidgetSelectPartID(w, selIds);
            MechPreData::UpdatePreWidgetHighlight(w);
            MxMotionExt::suppressDefaultPartBoxHighlight(w);
            w->updatePaint();

            conn_geo = connect(w->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyPanel::slot_finishedPick);
            m_lastPickPartData.clear();
        }


        void mMotionBodyPanel::activatePartPick()
        {
            if (!getCVM || !getCVM->getPreRenderWidget() || !m_motionBodyData)
                return;
            auto* w = getCVM->getPreRenderWidget();

            // 质心拾取控件让位：失活但保留已拾取值与临时高亮（同全局互斥"被顶下"语义）
            if (m_cmPicker && m_cmPicker->pickController() && m_cmPicker->pickController()->isPickActive())
                m_cmPicker->pickController()->setPickActive(false);

            m_partPickActive = true;
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            clearPartTempHighlight();

            // 仅当视口共享选择集与当前运动体部件集不一致时重建选择集（避免列表内点击选行反复清空重绑）
            const auto assigned = mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part);
            const auto curSel = MechPreData::getPreWidgetSelectPartID(w);
            const std::set<int> curSelSet(curSel.begin(), curSel.end());
            if (curSelSet != assigned)
            {
                clearPartSelection();
                if (!assigned.empty())
                {
                    if (conn_geo)
                        disconnect(conn_geo);
                    MechPreData::addPreWidgetSelectPartID(w, std::vector<int>(assigned.begin(), assigned.end()));
                    m_hasRenderedHighlight = false;
                    MxMotionExt::suppressDefaultPartBoxHighlight(w);
                    conn_geo = connect(w->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyPanel::slot_finishedPick);
                    m_lastPickPartData = MechPreData::getPreWidgetSelectPartID(w);
                }
            }
            else
            {
                m_lastPickPartData.assign(assigned.begin(), assigned.end());
                m_hasRenderedHighlight = false;
                MxMotionExt::suppressDefaultPartBoxHighlight(w);
            }

            setPartPickActiveVisual(true);
            if (!m_suppressHighlightDuringInit)
            {
                refreshBodySurfaceHighlight();
                scheduleSurfaceHighlightSync();
            }
        }

        void mMotionBodyPanel::setPartPickActiveVisual(bool active)
        {
            if (!m_listAssignPart)
                return;
            if (active)
            {
                // 列表激活态外框对齐正常拾取高亮（暖橙色），列表内选中行呼应视口青蓝色异色面高亮
                m_listAssignPart->setStyleSheet(QStringLiteral(
                    "QListWidget { border: 1.5px solid rgba(255, 140, 0, 215);"
                    "background: rgba(255, 140, 0, 14); }"
                    "QListWidget::item:selected { background: rgba(0, 150, 255, 65); color: %1;"
                    "border-left: 3px solid rgb(0, 140, 235); }")
                    .arg(MxFunctions::UiPalette::selectedTextHex()));
                m_listAssignPart->setToolTip(QStringLiteral(
                    "部件拾取已激活：视口左键/框选加入部件，右键取消移除；点击列表行可在视口中以蓝色异色面高亮该部件"));
            }
            else
            {
                m_listAssignPart->setStyleSheet(QStringLiteral(
                    "QListWidget::item:selected { background: rgba(0, 150, 255, 52); color: %1;"
                    "border-left: 3px solid rgb(0, 140, 235); }")
                    .arg(MxFunctions::UiPalette::selectedTextHex()));
                m_listAssignPart->setToolTip(QStringLiteral("部件拾取挂起中：点击列表可接管（质心拾取激活期间让位）"));
            }
        }

        void mMotionBodyPanel::scheduleSurfaceHighlightSync()
        {
            if (!isEditing() || !m_motionBodyData)
                return;
            if (m_surfaceSyncTimer)
            {
                m_surfaceSyncTimer->stop();
                m_surfaceSyncTimer->start(0);
            }
        }

        void mMotionBodyPanel::refreshBodySurfaceHighlight()
        {
            if (!getCVM || !getCVM->getPreRenderWidget())
                return;
            auto* widget = getCVM->getPreRenderWidget();
            if (!isEditing() || !m_motionBodyData)
            {
                clearBodySurfaceHighlight();
                return;
            }

            const auto assignedSet = mMotionRefMap::getSet(Physical_MotionBody, m_motionBodyData->getId(), Physical_Part);
            std::set<int> listSelectedSet;
            if (m_listAssignPart && getCVM->getModelData())
            {
                if (auto* meshData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData())
                {
                    for (QListWidgetItem* item : m_listAssignPart->selectedItems())
                    {
                        if (!item || m_listAssignPart->itemWidget(item) != nullptr)
                            continue;
                        const int pid = meshData->getPartIdByPartName(item->text().trimmed());
                        if (pid != -1 && assignedSet.count(pid) > 0)
                            listSelectedSet.insert(pid);
                    }
                }
            }

            std::vector<int> bodyUnselectedIds;
            std::vector<int> listSelectedIds(listSelectedSet.begin(), listSelectedSet.end());
            bodyUnselectedIds.reserve(assignedSet.size());
            for (int pid : assignedSet)
            {
                if (listSelectedSet.count(pid) == 0)
                    bodyUnselectedIds.push_back(pid);
            }

            // 渲染态完全一致时直接复用现有高亮缓冲，避免 Show 事件与延迟定时器二次重建大装配体面高亮
            if (m_hasRenderedHighlight
                && m_lastHighlightWidget == static_cast<void*>(widget)
                && m_lastHighlightPickActive == m_partPickActive
                && m_lastHighlightUnselectedIds == bodyUnselectedIds
                && m_lastHighlightSelectedIds == listSelectedIds)
            {
                return;
            }

            const QColor selectedSurfaceColor(0, 150, 255);
            if (m_partPickActive)
            {
                // 正常部件拾取/编辑态：已选部件直接走原生 HighlightController 拾取面高亮（与正常的面/实体拾取完全一致，同时清除 PartAABB 线框）
                MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyAssignedSurface");
                MxMotionExt::renderNativePickedPartSurfaces(widget, bodyUnselectedIds);
                MxMotionExt::renderPartSurfaceHighlightLayer(
                    widget, "MotionBodyListSelectedSurface", listSelectedIds, selectedSurfaceColor, -2.0f);
            }
            else
            {
                // 质心坐标拾取器激活期间：不抢占主拾取缓冲（供质心点/面正常拾取高亮），已分配部件退居独立面高亮层
                MxMotionExt::renderPartSurfaceHighlightLayer(
                    widget, "MotionBodyAssignedSurface", bodyUnselectedIds, QColor(255, 145, 50), -1.5f);
                MxMotionExt::renderPartSurfaceHighlightLayer(
                    widget, "MotionBodyListSelectedSurface", listSelectedIds, selectedSurfaceColor, -2.5f);
            }
            m_hasRenderedHighlight = true;
            m_lastHighlightWidget = static_cast<void*>(widget);
            m_lastHighlightPickActive = m_partPickActive;
            m_lastHighlightUnselectedIds = bodyUnselectedIds;
            m_lastHighlightSelectedIds = listSelectedIds;
            widget->updatePaint();
        }

        void mMotionBodyPanel::clearBodySurfaceHighlight()
        {
            m_hasRenderedHighlight = false;
            m_lastHighlightWidget = nullptr;
            m_lastHighlightUnselectedIds.clear();
            m_lastHighlightSelectedIds.clear();
            if (!getCVM || !getCVM->getPreRenderWidget())
                return;
            auto* widget = getCVM->getPreRenderWidget();
            MxMotionExt::suppressDefaultPartBoxHighlight(widget);
            MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyAssignedSurface");
            MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyListSelectedSurface");
            widget->updatePaint();
        }

        void mMotionBodyPanel::renderPartTempHighlight()
        {
            refreshBodySurfaceHighlight();
        }

        void mMotionBodyPanel::clearPartTempHighlight()
        {
            if (!getCVM || !getCVM->getPreRenderWidget())
                return;
            MxMotionExt::clearPartSurfaceHighlightLayer(getCVM->getPreRenderWidget(), "MotionBodyPartTemp");
        }

        bool mMotionBodyPanel::eventFilter(QObject* obj, QEvent* ev)
        {
            // 列表 viewport 任意按下（含空白处，QListWidget::pressed 只在列表项上发射）即接管拾取会话
            if (obj == m_listAssignPart->viewport() && ev->type() == QEvent::MouseButtonPress && isEditing())
                activatePartPick();
            else if ((obj == this || obj == m_cmPicker) && ev->type() == QEvent::Show && isEditing() && m_motionBodyData)
                scheduleSurfaceHighlightSync();
            return mPanelBase::eventFilter(obj, ev);
        }

    void mMotionBodyPanel::slot_subWindowActivated(QMdiSubWindow* subWindow)
    {
        if (!getCVM)
        {
            return;
        }
        //if (getCVM == _currentViewportModel)
        //{
        //    return;
        //}

        ////获取当前视口的数据
        //_currentViewportModel = getCVM;
    }
}
