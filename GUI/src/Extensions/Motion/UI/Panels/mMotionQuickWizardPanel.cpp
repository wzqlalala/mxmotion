#pragma execution_character_set("utf-8")

#include "mMotionQuickWizardPanel.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionSolver.h"
#include "mFramelessMessageBox.h"
#include "mGeneralPickUp.h"
#include "mGlobalSignals.h"
#include "mMotionBodyBatchPanel.h"
#include "mMotionContact.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionPanelColors.h"
#include "mMotionRefMap.h"
#include "mPanelHostProvider.h"

#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEvaluationTypes.h"
#include "mGeoNPDPart.h"
#include "mGeoPartManager.h"
#include "mModelData.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionContactManager.h"
#include "mMotionJointBasic.h"
#include "mMotionJointManager.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mUnitSystemManager.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/HighlightController.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        struct RecognizedFaceFeature
        {
            bool valid = false;
            int faceId = -1;
            int partId = -1;
            int bodyId = -1;
            EventDispatcher::mGeoSurfaceType surfType = EventDispatcher::mGeoSurfaceType::Other;
            QVector3D origin{0.0f, 0.0f, 0.0f};
            QVector3D axis{0.0f, 0.0f, 1.0f};
            QString desc;
        };

        int findMotionBodyForPart(ModelData::mModelData* model, int partId)
        {
            if (!model || partId <= 0)
                return -1;
            auto& bodyMgr = MxMotionExt::mxMotionModel(model)->getManager<mMotionBodyManager>(Physical_MotionBody);
            for (int bid : bodyMgr.getAllIDs())
            {
                const std::set<int> pids = mMotionRefMap::getSet(Physical_MotionBody, bid, Physical_Part);
                if (pids.count(partId) > 0)
                    return bid;
            }
            return -1;
        }

        std::set<std::pair<int, int>> collectExistingContactBodyPairs(ModelData::mModelData* model)
        {
            std::set<std::pair<int, int>> existingContacts;
            if (!model)
                return existingContacts;
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
            MxMotionExt::syncRecordToDocument(model, rec);
            auto& contactMgr = MxMotionExt::mxMotionModel(model)->getManager<mMotionContactManager>(Physical_MotionContact);
            for (int cid : contactMgr.getAllIDs())
            {
                const int a = mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionActionBody);
                const int b = mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionBaseBody);
                if (a >= 0 && b >= 0 && a != b)
                    existingContacts.insert(std::minmax(a, b));
            }
            for (const auto& cv : rec.extDoc.collection(QStringLiteral("contacts")))
            {
                const QJsonObject co = cv.toObject();
                const int a = co.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int b = co.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (a >= 0 && b >= 0 && a != b)
                    existingContacts.insert(std::minmax(a, b));
            }
            return existingContacts;
        }

        RecognizedFaceFeature recognizeCadFaceFeature(ModelData::mModelData* model, int faceId)
        {
            RecognizedFaceFeature feat;
            feat.faceId = faceId;
            if (!model || !model->getGeoEngineDataMgr() || faceId <= 0)
                return feat;

            auto& geo = model->getGeoEngineDataMgr()->engine();
            try
            {
                auto gnPart = geo.context().PartManager().getPartByGeoFaceID(faceId);
                feat.partId = gnPart.metadata().getID();
                feat.bodyId = findMotionBodyForPart(model, feat.partId);
            }
            catch (...)
            {
            }

            const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, faceId);
            QVector3D faceCentroid(0.0f, 0.0f, 0.0f);
            bool hasCentroid = false;
            try
            {
                const auto ft = geo.faceTessellation(faceRef, 0.15);
                if (ft.ok && !ft.points.empty())
                {
                    double sx = 0.0, sy = 0.0, sz = 0.0;
                    for (const auto& p : ft.points)
                    {
                        sx += p.x();
                        sy += p.y();
                        sz += p.z();
                    }
                    const double invN = 1.0 / static_cast<double>(ft.points.size());
                    faceCentroid = QVector3D(static_cast<float>(sx * invN),
                                            static_cast<float>(sy * invN),
                                            static_cast<float>(sz * invN));
                    hasCentroid = true;
                }
            }
            catch (...)
            {
            }

            try
            {
                feat.surfType = geo.surfaceType(faceRef);
                if (feat.surfType == EventDispatcher::mGeoSurfaceType::Cylinder)
                {
                    const auto cyl = geo.cylinderParams(faceRef);
                    if (cyl.ok)
                    {
                        QVector3D ax(static_cast<float>(cyl.axisDirection.dx()),
                                     static_cast<float>(cyl.axisDirection.dy()),
                                     static_cast<float>(cyl.axisDirection.dz()));
                        if (ax.lengthSquared() > 1e-12f)
                            ax.normalize();
                        else
                            ax = QVector3D(0.0f, 0.0f, 1.0f);

                        QVector3D axisLoc(static_cast<float>(cyl.axisLocation.x()),
                                          static_cast<float>(cyl.axisLocation.y()),
                                          static_cast<float>(cyl.axisLocation.z()));
                        if (hasCentroid)
                        {
                            const float proj = QVector3D::dotProduct(faceCentroid - axisLoc, ax);
                            axisLoc = axisLoc + ax * proj;
                        }
                        feat.origin = axisLoc;
                        feat.axis = ax;
                        feat.valid = true;
                        feat.desc = QStringLiteral("圆柱孔/销轴面 (R=%1 mm)").arg(cyl.radius, 0, 'f', 2);
                        return feat;
                    }
                }
                else if (feat.surfType == EventDispatcher::mGeoSurfaceType::Cone)
                {
                    const auto cone = geo.coneParams(faceRef);
                    if (cone.ok)
                    {
                        QVector3D ax(static_cast<float>(cone.axisDirection.dx()),
                                     static_cast<float>(cone.axisDirection.dy()),
                                     static_cast<float>(cone.axisDirection.dz()));
                        if (ax.lengthSquared() > 1e-12f)
                            ax.normalize();
                        else
                            ax = QVector3D(0.0f, 0.0f, 1.0f);
                        QVector3D axisLoc(static_cast<float>(cone.axisLocation.x()),
                                          static_cast<float>(cone.axisLocation.y()),
                                          static_cast<float>(cone.axisLocation.z()));
                        if (hasCentroid)
                            axisLoc = axisLoc + ax * QVector3D::dotProduct(faceCentroid - axisLoc, ax);
                        feat.origin = axisLoc;
                        feat.axis = ax;
                        feat.valid = true;
                        feat.desc = QStringLiteral("圆锥同轴面");
                        return feat;
                    }
                }
                else if (feat.surfType == EventDispatcher::mGeoSurfaceType::Sphere)
                {
                    const auto sph = geo.sphereParams(faceRef);
                    if (sph.ok)
                    {
                        feat.origin = QVector3D(static_cast<float>(sph.center.x()),
                                                static_cast<float>(sph.center.y()),
                                                static_cast<float>(sph.center.z()));
                        feat.axis = QVector3D(0.0f, 0.0f, 1.0f);
                        feat.valid = true;
                        feat.desc = QStringLiteral("球头/球窝面 (R=%1 mm)").arg(sph.radius, 0, 'f', 2);
                        return feat;
                    }
                }
                else if (feat.surfType == EventDispatcher::mGeoSurfaceType::Plane)
                {
                    const auto pln = geo.planeParams(faceRef);
                    if (pln.ok)
                    {
                        QVector3D nrm(static_cast<float>(pln.normal.dx()),
                                      static_cast<float>(pln.normal.dy()),
                                      static_cast<float>(pln.normal.dz()));
                        if (nrm.lengthSquared() > 1e-12f)
                            nrm.normalize();
                        else
                            nrm = QVector3D(0.0f, 0.0f, 1.0f);
                        feat.origin = hasCentroid
                                          ? faceCentroid
                                          : QVector3D(static_cast<float>(pln.location.x()),
                                                      static_cast<float>(pln.location.y()),
                                                      static_cast<float>(pln.location.z()));
                        feat.axis = nrm;
                        feat.valid = true;
                        feat.desc = QStringLiteral("导向/贴合平面");
                        return feat;
                    }
                }
            }
            catch (...)
            {
            }

            if (hasCentroid)
            {
                feat.origin = faceCentroid;
                feat.axis = QVector3D(0.0f, 0.0f, 1.0f);
                feat.valid = true;
                feat.desc = QStringLiteral("自由曲面特征");
            }
            return feat;
        }
    } // namespace

    mMotionQuickWizardPanel::mMotionQuickWizardPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(4, 4, 4, 4);
        m_mainLayout->setSpacing(6);

        // 顶部四步极简导航条（适配 <= 250 px 窄栏）
        auto* stepBar = new QWidget(this);
        auto* stepLay = new QHBoxLayout(stepBar);
        stepLay->setContentsMargins(0, 0, 0, 0);
        stepLay->setSpacing(3);
        const QStringList stepTitles = {
            QStringLiteral("①建体"),
            QStringLiteral("②建副"),
            QStringLiteral("③接触"),
            QStringLiteral("④求解")
        };
        const QStringList stepTips = {
            QStringLiteral("步骤①：导入 CAD 并继承零件名、装配层级与材料密度一键建刚体"),
            QStringLiteral("步骤②：视口点选孔面/轴面/平面自动识别轴线与球心快捷建副"),
            QStringLiteral("步骤③：先按间隙搜索候选接触体对（支持手动补对），勾选确认后再批量创建接触对"),
            QStringLiteral("步骤④：一键动力学求解并直接读取各运动体位移、速度与加速度")
        };
        for (int i = 0; i < 4; ++i)
        {
            auto* btn = new QPushButton(stepTitles[i], stepBar);
            btn->setToolTip(stepTips[i]);
            btn->setMinimumWidth(40);
            btn->setMinimumHeight(UiMetrics::controlHeight());
            m_stepBtns[static_cast<std::size_t>(i)] = btn;
            stepLay->addWidget(btn, 1);
            connect(btn, &QPushButton::clicked, this, [this, i]() {
                setCurrentStep(i);
            });
        }
        m_mainLayout->addWidget(stepBar);

        m_lblModelStats = new QLabel(QStringLiteral("刚体 0 | 运动副 0 | 接触 0"), this);
        m_lblModelStats->setWordWrap(false);
        m_lblModelStats->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblModelStats->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        m_mainLayout->addWidget(m_lblModelStats);

        m_stack = new QStackedWidget(this);
        for (int i = 0; i < 4; ++i)
        {
            auto* pg = new QWidget(m_stack);
            if (i == 0) buildStep1CadBodies(pg);
            else if (i == 1) buildStep2QuickJoints(pg);
            else if (i == 2) buildStep3BatchContacts(pg);
            else buildStep4SolveAndReadout(pg);
            m_stack->addWidget(pg);
        }
        m_mainLayout->addWidget(m_stack, 1);

        // 底部上一步 / 下一步导航
        auto* navRow = new QWidget(this);
        auto* navLay = new QHBoxLayout(navRow);
        navLay->setContentsMargins(0, 2, 0, 0);
        navLay->setSpacing(4);
        m_btnPrev = new QPushButton(QStringLiteral("上一步"), navRow);
        m_btnNext = new QPushButton(QStringLiteral("下一步"), navRow);
        auto* btnExit = new QPushButton(QStringLiteral("完成"), navRow);
        MxMotionExt::styleMotionSecondaryButton(m_btnPrev);
        MxMotionExt::styleMotionPrimaryButton(m_btnNext);
        MxMotionExt::styleMotionSecondaryButton(btnExit);
        for (auto* b : {m_btnPrev, m_btnNext, btnExit})
            b->setMinimumWidth(46);
        navLay->addWidget(m_btnPrev, 1);
        navLay->addWidget(m_btnNext, 1);
        navLay->addWidget(btnExit, 1);
        m_mainLayout->addWidget(navRow);

        connect(m_btnPrev, &QPushButton::clicked, this, [this]() {
            if (m_currentStep > 0)
                setCurrentStep(m_currentStep - 1);
        });
        connect(m_btnNext, &QPushButton::clicked, this, [this]() {
            if (m_currentStep < 3)
                setCurrentStep(m_currentStep + 1);
        });
        connect(btnExit, &QPushButton::clicked, this, [this]() {
            closeWizardPanel();
            if (auto* host = MechCommon::panelHostRef())
                host->unEditInfoWindow();
        });

        refreshStepButtonsStyle();
    }

    mMotionQuickWizardPanel::~mMotionQuickWizardPanel()
    {
        closeWizardPanel();
    }

    void mMotionQuickWizardPanel::buildStep1CadBodies(QWidget* page)
    {
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(6);

        auto* foldImport = new FoldSection(QStringLiteral("① 导入与属性继承一键建体"), page);

        auto* impRow = new QWidget(foldImport);
        auto* impLay = new QHBoxLayout(impRow);
        impLay->setContentsMargins(0, 0, 0, 0);
        impLay->setSpacing(4);
        auto* btnImpJson = new QPushButton(QStringLiteral("导入算例…"), impRow);
        auto* btnOpenBatch = new QPushButton(QStringLiteral("选件详设…"), impRow);
        MxMotionExt::styleMotionSecondaryButton(btnImpJson);
        MxMotionExt::styleMotionSecondaryButton(btnOpenBatch);
        btnImpJson->setMinimumWidth(52);
        btnOpenBatch->setMinimumWidth(52);
        impLay->addWidget(btnImpJson, 1);
        impLay->addWidget(btnOpenBatch, 1);
        foldImport->addRow(impRow);

        m_cmbBodyGroupMode = new QComboBox(foldImport);
        m_cmbBodyGroupMode->addItem(QStringLiteral("按零件独立建刚体"), static_cast<int>(BodyBatchInheritOptions::GroupMode::PerPart));
        m_cmbBodyGroupMode->addItem(QStringLiteral("按子装配体合并建刚体"), static_cast<int>(BodyBatchInheritOptions::GroupMode::PerSubAssembly));
        MxMotionExt::makeComboCompactShrinkable(m_cmbBodyGroupMode, 4);
        foldImport->addRow(new PanelLabel(QStringLiteral("建体粒度:")), m_cmbBodyGroupMode);

        m_chkInheritMat = new QCheckBox(QStringLiteral("继承 CAD 材料与装配层级"), foldImport);
        m_chkInheritMat->setChecked(true);
        foldImport->addRow(m_chkInheritMat);

        m_chkAutoFixBase = new QCheckBox(QStringLiteral("自动固定底座/机架/跑道"), foldImport);
        m_chkAutoFixBase->setChecked(true);
        foldImport->addRow(m_chkAutoFixBase);

        m_spbFallbackRho = new MxFunctions::mCalcLineEdit(
            QStringLiteral("7.85e-6"), MxFunctions::mCalcLineEdit::CalcMode::Positive, foldImport);
        m_spbFallbackRho->setMinimumWidth(52);
        m_spbFallbackRho->setUnit(QStringLiteral("kg/mm³"));
        foldImport->addRow(new PanelLabel(QStringLiteral("缺省密度:")), m_spbFallbackRho);

        m_btnOneKeyBodies = new QPushButton(QStringLiteral("一键继承生成全部刚体"), foldImport);
        MxMotionExt::styleMotionPrimaryButton(m_btnOneKeyBodies);
        m_btnOneKeyBodies->setMinimumWidth(72);
        foldImport->addRow(m_btnOneKeyBodies);

        m_tblBodies = new QTableWidget(0, 3, foldImport);
        m_tblBodies->setHorizontalHeaderLabels({
            QStringLiteral("固定/体"),
            QStringLiteral("质量(kg)"),
            QStringLiteral("分组/材质")
        });
        m_tblBodies->setStyleSheet(QStringLiteral(
            "QTableWidget { font-size: 11px; }"
            "QTableWidget::item { padding: 0px 3px; }"
            "QHeaderView::section { font-size: 11px; padding: 2px 3px; }"));
        m_tblBodies->verticalHeader()->setVisible(false);
        m_tblBodies->verticalHeader()->setDefaultSectionSize(23);
        m_tblBodies->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblBodies->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tblBodies->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tblBodies->setMinimumWidth(80);
        m_tblBodies->setMinimumHeight(110);
        m_tblBodies->setMaximumHeight(165);
        if (auto* hh = m_tblBodies->horizontalHeader())
        {
            hh->setSectionResizeMode(0, QHeaderView::Stretch);
            hh->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            hh->setSectionResizeMode(2, QHeaderView::Stretch);
        }
        foldImport->addRow(m_tblBodies);

        lay->addWidget(foldImport);
        lay->addStretch();

        connect(btnImpJson, &QPushButton::clicked, this, [this]() {
            MxMotionExt::MotionPanelHub::instance()->importMotionJsonInteractive();
            refreshWizardState();
        });
        connect(btnOpenBatch, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openBodyBatch();
        });
        connect(m_btnOneKeyBodies, &QPushButton::clicked, this, [this]() {
            const int n = executeOneKeyCadBodies();
            refreshWizardState();
            if (n > 0)
                setCurrentStep(1);
        });
        connect(m_tblBodies, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
            if (m_updatingUi || !it || it->column() != 0 || !getCVM || !getCVM->getModelData())
                return;
            const int bid = it->data(Qt::UserRole).toInt();
            auto& mgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
            if (auto* b = mgr.getData(bid))
            {
                b->setIsFixed(it->checkState() == Qt::Checked);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, bid);
            }
        });
    }

    void mMotionQuickWizardPanel::buildStep2QuickJoints(QWidget* page)
    {
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(6);

        auto* foldJoint = new FoldSection(QStringLiteral("② 视口选孔面/平面快捷建副"), page);

        m_facePickCtrl = mGeneralPickUp::createDirectionPickWidgetPickMore(CBNone, foldJoint);
        m_facePickCtrl->setDefultTip(QStringLiteral("点选 1~2 个孔/轴/平面"), QStringLiteral("拾取几何特征面"));
        m_facePickCtrl->setAllowedTypes([]() -> QSet<MxFunctions::PickDataType> {
            return {MxFunctions::PickDataType::GeoFace};
        });
        m_facePickCtrl->widget()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_facePickCtrl->widget()->setFixedHeight(30);
        m_facePickCtrl->widget()->setMinimumWidth(80);
        foldJoint->addRow(m_facePickCtrl->widget());

        m_lblFaceDetect = new QLabel(QStringLiteral("点选圆柱孔面自动定旋转轴，点选平面自动定滑移向"), foldJoint);
        m_lblFaceDetect->setWordWrap(false);
        m_lblFaceDetect->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblFaceDetect->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldJoint->addRow(m_lblFaceDetect);

        m_cmbJointType = new QComboBox(foldJoint);
        m_cmbJointType->addItem(QStringLiteral("旋转副"), static_cast<int>(JointType::Revolute));
        m_cmbJointType->addItem(QStringLiteral("移动副"), static_cast<int>(JointType::Translational));
        m_cmbJointType->addItem(QStringLiteral("圆柱副"), static_cast<int>(JointType::Cylindrical));
        m_cmbJointType->addItem(QStringLiteral("球面副"), static_cast<int>(JointType::Spherical));
        m_cmbJointType->addItem(QStringLiteral("平面副"), static_cast<int>(JointType::Planar));
        m_cmbJointType->addItem(QStringLiteral("固定副"), static_cast<int>(JointType::Fixed));
        m_cmbJointType->setMinimumWidth(48);
        foldJoint->addRow(new PanelLabel(QStringLiteral("运动副类型:")), m_cmbJointType);

        m_cmbJointActionBody = new QComboBox(foldJoint);
        m_cmbJointActionBody->setMinimumWidth(48);
        foldJoint->addRow(new PanelLabel(QStringLiteral("动作体:")), m_cmbJointActionBody);

        m_cmbJointBaseBody = new QComboBox(foldJoint);
        m_cmbJointBaseBody->setMinimumWidth(48);
        foldJoint->addRow(new PanelLabel(QStringLiteral("基本体:")), m_cmbJointBaseBody);

        m_btnQuickCreateJoint = new QPushButton(QStringLiteral("按识别特征一键生成运动副"), foldJoint);
        MxMotionExt::styleMotionPrimaryButton(m_btnQuickCreateJoint);
        m_btnQuickCreateJoint->setMinimumWidth(72);
        foldJoint->addRow(m_btnQuickCreateJoint);

        auto* btnFullJoint = new QPushButton(QStringLiteral("打开完整运动副面板…"), foldJoint);
        MxMotionExt::styleMotionSecondaryButton(btnFullJoint);
        btnFullJoint->setMinimumWidth(72);
        foldJoint->addRow(btnFullJoint);

        lay->addWidget(foldJoint);
        lay->addStretch();

        connect(m_facePickCtrl, &mPickWidgetController::dataChanged, this, [this]() {
            inspectPickedFacesForJoint();
        });
        connect(m_btnQuickCreateJoint, &QPushButton::clicked, this, [this]() {
            std::vector<int> fids;
            if (m_facePickCtrl)
            {
                const auto& picked = m_facePickCtrl->getAllData().pickedData;
                const auto it = picked.find(MxFunctions::PickDataType::GeoFace);
                if (it != picked.end())
                {
                    for (const auto& d : it->second)
                        fids.push_back(d.result_id);
                }
            }
            const int jid = createQuickJointFromFaces(fids, m_cmbJointType ? m_cmbJointType->currentData().toInt() : -1);
            if (jid >= 0)
            {
                if (m_facePickCtrl)
                {
                    m_facePickCtrl->clearAllHighlight();
                    m_facePickCtrl->displayData(PickWidgetData());
                }
                refreshWizardState();
            }
        });
        connect(btnFullJoint, &QPushButton::clicked, this, [this]() {
            const auto jt = m_cmbJointType ? static_cast<JointType>(m_cmbJointType->currentData().toInt()) : JointType::Revolute;
            MxMotionExt::MotionPanelHub::instance()->openNewJoint(jt);
        });
    }

    void mMotionQuickWizardPanel::buildStep3BatchContacts(QWidget* page)
    {
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(6);

        // 1. 搜索条件与执行搜索
        auto* foldSearch = new FoldSection(QStringLiteral("③ 近邻接触对搜索"), page);

        m_cmbContactScope = new QComboBox(foldSearch);
        m_cmbContactScope->addItem(QStringLiteral("全部运动体"), 0);
        m_cmbContactScope->addItem(QStringLiteral("指定体与其余体"), 2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbContactScope, 4);
        m_cmbContactScope->setMinimumWidth(48);
        foldSearch->addRow(new PanelLabel(QStringLiteral("搜索范围:")), m_cmbContactScope);

        m_rowContactScopeBody = new QWidget(foldSearch);
        auto* scopeBodyLay = new QHBoxLayout(m_rowContactScopeBody);
        scopeBodyLay->setContentsMargins(0, 0, 0, 0);
        scopeBodyLay->setSpacing(4);
        auto* lblScopeBody = new PanelLabel(QStringLiteral("目标体:"));
        m_cmbContactScopeBody = new QComboBox(m_rowContactScopeBody);
        MxMotionExt::makeComboCompactShrinkable(m_cmbContactScopeBody, 4);
        m_cmbContactScopeBody->setMinimumWidth(48);
        scopeBodyLay->addWidget(lblScopeBody);
        scopeBodyLay->addWidget(m_cmbContactScopeBody, 1);
        m_rowContactScopeBody->setVisible(false);
        foldSearch->addRow(m_rowContactScopeBody);

        m_spbContactGap = new MxFunctions::mCalcLineEdit(
            QStringLiteral("5"), MxFunctions::mCalcLineEdit::CalcMode::NonNegative, foldSearch);
        m_spbContactGap->setMinimumWidth(52);
        m_spbContactGap->setUnit(QStringLiteral("mm"));
        m_spbContactGap->setToolTip(QStringLiteral("搜索表面最小间隙不超过该阈值的运动体对（0 表示仅搜寻初始贴合或干涉体对）"));
        foldSearch->addRow(new PanelLabel(QStringLiteral("间隙阈值:")), m_spbContactGap);

        m_chkContactSkipJointed = new QCheckBox(QStringLiteral("跳过已直接建副连接体对"), foldSearch);
        m_chkContactSkipJointed->setChecked(true);
        foldSearch->addRow(m_chkContactSkipJointed);

        m_btnSearchContacts = new QPushButton(QStringLiteral("搜索候选接触对"), foldSearch);
        MxMotionExt::styleMotionPrimaryButton(m_btnSearchContacts);
        m_btnSearchContacts->setMinimumWidth(72);
        m_btnSearchContacts->setToolTip(QStringLiteral("按上方间隙阈值搜索候选接触体对并列入下方表格，供人工核对与勾选后再建接触对"));
        foldSearch->addRow(m_btnSearchContacts);

        // 2. 候选接触对勾选列表 + 手动补对
        auto* foldCandidates = new FoldSection(QStringLiteral("候选接触对勾选"), page);

        m_lblContactStatus = new QLabel(QStringLiteral("点击“搜索候选接触对”检索并勾选要建的接触对"), foldCandidates);
        m_lblContactStatus->setWordWrap(false);
        m_lblContactStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblContactStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldCandidates->addRow(m_lblContactStatus);

        m_tblContactCandidates = new QTableWidget(0, 3, foldCandidates);
        m_tblContactCandidates->setHorizontalHeaderLabels({
            QStringLiteral("勾选/动作体"),
            QStringLiteral("基本体"),
            QStringLiteral("间隙(mm)")
        });
        m_tblContactCandidates->setStyleSheet(QStringLiteral(
            "QTableWidget { font-size: 11px; }"
            "QTableWidget::item { padding: 0px 3px; }"
            "QHeaderView::section { font-size: 11px; padding: 2px 3px; }"));
        m_tblContactCandidates->verticalHeader()->setVisible(false);
        m_tblContactCandidates->verticalHeader()->setDefaultSectionSize(23);
        m_tblContactCandidates->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tblContactCandidates->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tblContactCandidates->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblContactCandidates->setAlternatingRowColors(true);
        m_tblContactCandidates->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tblContactCandidates->setMinimumWidth(80);
        m_tblContactCandidates->setMinimumHeight(112);
        m_tblContactCandidates->setMaximumHeight(168);
        if (auto* hh = m_tblContactCandidates->horizontalHeader())
        {
            hh->setMinimumSectionSize(32);
            hh->setSectionResizeMode(0, QHeaderView::Stretch);
            hh->setSectionResizeMode(1, QHeaderView::Stretch);
            hh->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        }
        foldCandidates->addRow(m_tblContactCandidates);

        auto* selRow = new QWidget(foldCandidates);
        auto* selLay = new QHBoxLayout(selRow);
        selLay->setContentsMargins(0, 0, 0, 0);
        selLay->setSpacing(4);
        m_btnContactSelectAll = new QPushButton(QStringLiteral("全选"), selRow);
        m_btnContactInvertSelect = new QPushButton(QStringLiteral("反选"), selRow);
        m_btnContactClearSelect = new QPushButton(QStringLiteral("全不选"), selRow);
        for (QPushButton* b : {m_btnContactSelectAll, m_btnContactInvertSelect, m_btnContactClearSelect})
        {
            MxMotionExt::styleMotionSecondaryButton(b);
            b->setMinimumWidth(38);
            selLay->addWidget(b, 1);
        }
        foldCandidates->addRow(selRow);

        auto* manualRow = new QWidget(foldCandidates);
        auto* manualLay = new QHBoxLayout(manualRow);
        manualLay->setContentsMargins(0, 0, 0, 0);
        manualLay->setSpacing(3);
        m_cmbManualActionBody = new QComboBox(manualRow);
        m_cmbManualBaseBody = new QComboBox(manualRow);
        MxMotionExt::makeComboCompactShrinkable(m_cmbManualActionBody, 3);
        MxMotionExt::makeComboCompactShrinkable(m_cmbManualBaseBody, 3);
        m_cmbManualActionBody->setMinimumWidth(40);
        m_cmbManualBaseBody->setMinimumWidth(40);
        m_cmbManualActionBody->setToolTip(QStringLiteral("手动指定候选接触动作体（适合初始距离较远的落体/碰撞件）"));
        m_cmbManualBaseBody->setToolTip(QStringLiteral("手动指定候选接触基本体"));
        m_btnAddManualPair = new QPushButton(QStringLiteral("补对"), manualRow);
        MxMotionExt::styleMotionSecondaryButton(m_btnAddManualPair);
        m_btnAddManualPair->setMinimumWidth(38);
        m_btnAddManualPair->setToolTip(QStringLiteral("将所选两体人工加入候选接触对列表并默认勾选"));
        manualLay->addWidget(m_cmbManualActionBody, 1);
        manualLay->addWidget(m_cmbManualBaseBody, 1);
        manualLay->addWidget(m_btnAddManualPair);
        foldCandidates->addRow(manualRow);

        // 3. 接触材料配对与创建勾选项
        auto* foldCreate = new FoldSection(QStringLiteral("材料配对与创建接触"), page);

        m_cmbContactPreset = new QComboBox(foldCreate);
        m_cmbContactPreset->addItem(QStringLiteral("钢-钢干摩擦"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::SteelDry));
        m_cmbContactPreset->addItem(QStringLiteral("钢-钢润滑"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::SteelLubricated));
        m_cmbContactPreset->addItem(QStringLiteral("铝合金"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::AluminumAlloy));
        m_cmbContactPreset->addItem(QStringLiteral("橡胶缓冲"), static_cast<int>(MxMotionExt::ContactMaterialPresetId::RubberBuffer));
        MxMotionExt::makeComboCompactShrinkable(m_cmbContactPreset, 4);
        m_cmbContactPreset->setMinimumWidth(48);
        foldCreate->addRow(new PanelLabel(QStringLiteral("材料配对:")), m_cmbContactPreset);

        m_btnOneKeyContacts = new QPushButton(QStringLiteral("创建已勾选接触对"), foldCreate);
        MxMotionExt::styleMotionPrimaryButton(m_btnOneKeyContacts);
        m_btnOneKeyContacts->setMinimumWidth(72);
        m_btnOneKeyContacts->setEnabled(false);
        foldCreate->addRow(m_btnOneKeyContacts);

        auto* btnAdvBatchCnt = new QPushButton(QStringLiteral("打开高级接触参数面板…"), foldCreate);
        MxMotionExt::styleMotionSecondaryButton(btnAdvBatchCnt);
        btnAdvBatchCnt->setMinimumWidth(72);
        foldCreate->addRow(btnAdvBatchCnt);

        // 4. 前处理冲击速度曲线力元快捷入口
        auto* foldVel = new FoldSection(QStringLiteral("前处理冲击速度曲线力元快捷入口"), page);
        auto* btnVelSpring = new QPushButton(QStringLiteral("新建速度刚度/阻尼缓冲弹簧…"), foldVel);
        auto* btnVelForce = new QPushButton(QStringLiteral("新建两体载荷—相对速度标量力…"), foldVel);
        MxMotionExt::styleMotionSecondaryButton(btnVelSpring);
        MxMotionExt::styleMotionSecondaryButton(btnVelForce);
        btnVelSpring->setMinimumWidth(72);
        btnVelForce->setMinimumWidth(72);
        foldVel->addRow(btnVelSpring);
        foldVel->addRow(btnVelForce);

        lay->addWidget(foldSearch);
        lay->addWidget(foldCandidates);
        lay->addWidget(foldCreate);
        lay->addWidget(foldVel);
        lay->addStretch();

        auto updatePresetTooltip = [this]() {
            if (!m_cmbContactPreset)
                return;
            const auto pid = static_cast<MxMotionExt::ContactMaterialPresetId>(m_cmbContactPreset->currentData().toInt());
            const auto p = MxMotionExt::MotionContactBatchBuilder::presetParameters(pid);
            m_cmbContactPreset->setToolTip(
                QStringLiteral("刚度 K=%1 N/mm | 阻尼 C=%2 N·s/mm | 恢复系数 e=%3 | 摩擦 μs=%4 / μd=%5")
                    .arg(p.stiffness, 0, 'g', 6)
                    .arg(p.materialDamping, 0, 'g', 4)
                    .arg(p.restitution, 0, 'f', 2)
                    .arg(p.staticFriction, 0, 'f', 2)
                    .arg(p.dynamicFriction, 0, 'f', 2));
        };
        updatePresetTooltip();

        connect(m_cmbContactScope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, foldSearch](int) {
            const bool singleTarget = (m_cmbContactScope && m_cmbContactScope->currentData().toInt() != 0);
            if (m_rowContactScopeBody)
                m_rowContactScopeBody->setVisible(singleTarget);
            if (singleTarget)
                refreshStep3BodyCombos();
            QTimer::singleShot(0, foldSearch, [foldSearch]() { foldSearch->refreshLayout(); });
        });
        connect(m_cmbContactPreset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [updatePresetTooltip](int) {
            updatePresetTooltip();
        });
        connect(m_btnSearchContacts, &QPushButton::clicked, this, [this]() {
            searchContactCandidates(-1.0);
        });
        connect(m_tblContactCandidates, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (m_updatingUi || !item || item->column() != 0)
                return;
            const int row = item->row();
            if (row >= 0 && static_cast<std::size_t>(row) < m_contactCandidates.size())
            {
                if (m_contactCandidates[static_cast<std::size_t>(row)].alreadyExists)
                {
                    const QSignalBlocker b(m_tblContactCandidates);
                    item->setCheckState(Qt::Unchecked);
                    m_contactCandidates[static_cast<std::size_t>(row)].checked = false;
                }
                else
                {
                    m_contactCandidates[static_cast<std::size_t>(row)].checked = (item->checkState() == Qt::Checked);
                }
                updateStep3ContactSummary();
            }
        });
        connect(m_tblContactCandidates, &QTableWidget::currentCellChanged, this, [this](int curRow, int, int, int) {
            highlightStep3CandidatePair(curRow);
        });
        connect(m_btnContactSelectAll, &QPushButton::clicked, this, [this]() {
            setAllCandidatesChecked(true);
        });
        connect(m_btnContactInvertSelect, &QPushButton::clicked, this, [this]() {
            m_updatingUi = true;
            for (std::size_t i = 0; i < m_contactCandidates.size(); ++i)
            {
                if (m_contactCandidates[i].alreadyExists)
                    continue;
                m_contactCandidates[i].checked = !m_contactCandidates[i].checked;
                if (m_tblContactCandidates)
                {
                    if (auto* it = m_tblContactCandidates->item(static_cast<int>(i), 0))
                        it->setCheckState(m_contactCandidates[i].checked ? Qt::Checked : Qt::Unchecked);
                }
            }
            m_updatingUi = false;
            updateStep3ContactSummary();
        });
        connect(m_btnContactClearSelect, &QPushButton::clicked, this, [this]() {
            setAllCandidatesChecked(false);
        });
        connect(m_btnAddManualPair, &QPushButton::clicked, this, [this]() {
            const int actId = m_cmbManualActionBody ? m_cmbManualActionBody->currentData().toInt() : -1;
            const int basId = m_cmbManualBaseBody ? m_cmbManualBaseBody->currentData().toInt() : -1;
            if (!addManualContactCandidate(actId, basId))
            {
                mFramelessMessageBox::information(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("手动添加候选接触对"),
                    QStringLiteral("请选择两个不同的运动体（且至少包含一个非固定运动体）。"));
            }
        });
        connect(m_btnOneKeyContacts, &QPushButton::clicked, this, [this]() {
            std::vector<int> createdIds;
            const int n = createCheckedContactPairs(&createdIds);
            if (m_lblContactStatus)
            {
                const QString txt = (n > 0)
                                        ? QStringLiteral("本次已按勾选创建 %1 对三维多体接触").arg(n)
                                        : QStringLiteral("当前没有待新建的勾选接触对（请先搜索或勾选候选行）");
                m_lblContactStatus->setText(txt);
                m_lblContactStatus->setToolTip(txt);
            }
            refreshWizardState();
        });
        connect(btnAdvBatchCnt, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openBatchContactPanel();
        });
        connect(btnVelSpring, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openNewSpring(SpringType::BodyPoint);
        });
        connect(btnVelForce, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openNewVectorForce(VectorLoadType::ScalarForce);
        });
    }

    void mMotionQuickWizardPanel::buildStep4SolveAndReadout(QWidget* page)
    {
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(6);

        auto* foldSolve = new FoldSection(QStringLiteral("④ 一键求解与各体运动响应读取"), page);

        m_spbEndTime = new MxFunctions::mCalcLineEdit(
            QStringLiteral("0.5"), MxFunctions::mCalcLineEdit::CalcMode::Positive, foldSolve);
        m_spbEndTime->setMinimumWidth(52);
        m_spbEndTime->setUnit(QStringLiteral("s"));
        foldSolve->addRow(new PanelLabel(QStringLiteral("仿真时长:")), m_spbEndTime);

        m_spbStepSize = new MxFunctions::mCalcLineEdit(
            QStringLiteral("0.002"), MxFunctions::mCalcLineEdit::CalcMode::Positive, foldSolve);
        m_spbStepSize->setMinimumWidth(52);
        m_spbStepSize->setUnit(QStringLiteral("s"));
        foldSolve->addRow(new PanelLabel(QStringLiteral("输出步长:")), m_spbStepSize);

        m_cmbGravity = new QComboBox(foldSolve);
        m_cmbGravity->addItem(QStringLiteral("-Z 方向 (9.80665 m/s²)"), 0);
        m_cmbGravity->addItem(QStringLiteral("-Y 方向 (9.80665 m/s²)"), 1);
        m_cmbGravity->addItem(QStringLiteral("无重力"), 2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbGravity, 4);
        foldSolve->addRow(new PanelLabel(QStringLiteral("重力设置:")), m_cmbGravity);

        m_btnOneKeySolve = new QPushButton(QStringLiteral("一键求解并读取各体响应"), foldSolve);
        MxMotionExt::styleMotionPrimaryButton(m_btnOneKeySolve);
        m_btnOneKeySolve->setMinimumWidth(72);
        foldSolve->addRow(m_btnOneKeySolve);

        m_lblSolveStatus = new QLabel(QStringLiteral("尚未执行求解（已有结果时自动读取）"), foldSolve);
        m_lblSolveStatus->setWordWrap(false);
        m_lblSolveStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblSolveStatus->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldSolve->addRow(m_lblSolveStatus);

        m_cmbReadoutMode = new QComboBox(foldSolve);
        m_cmbReadoutMode->addItem(QStringLiteral("全时程峰值幅值"), 0);
        m_cmbReadoutMode->addItem(QStringLiteral("末帧终止时刻值"), 1);
        MxMotionExt::makeComboCompactShrinkable(m_cmbReadoutMode, 4);
        foldSolve->addRow(new PanelLabel(QStringLiteral("读取口径:")), m_cmbReadoutMode);

        auto* lblReadoutUnits = new QLabel(QStringLiteral("单位: 位移 mm | 速度 mm/s | 加速度 mm/s²"), foldSolve);
        lblReadoutUnits->setWordWrap(false);
        lblReadoutUnits->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lblReadoutUnits->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldSolve->addRow(lblReadoutUnits);

        m_tblReadout = new QTableWidget(0, 4, foldSolve);
        m_tblReadout->setHorizontalHeaderLabels({
            QStringLiteral("体"),
            QStringLiteral("位移"),
            QStringLiteral("速度"),
            QStringLiteral("加速度")
        });
        const QStringList hdrTips = {
            QStringLiteral("运动体名称"),
            QStringLiteral("位移幅值 (mm)"),
            QStringLiteral("速度幅值 (mm/s)"),
            QStringLiteral("加速度幅值 (mm/s²)")
        };
        for (int c = 0; c < 4; ++c)
        {
            if (auto* hi = m_tblReadout->horizontalHeaderItem(c))
                hi->setToolTip(hdrTips[c]);
        }
        m_tblReadout->setStyleSheet(QStringLiteral(
            "QTableWidget { font-size: 11px; }"
            "QTableWidget::item { padding: 0px 3px; }"
            "QHeaderView::section { font-size: 11px; padding: 2px 3px; }"));
        m_tblReadout->verticalHeader()->setVisible(false);
        m_tblReadout->verticalHeader()->setDefaultSectionSize(23);
        m_tblReadout->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tblReadout->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tblReadout->setAlternatingRowColors(true);
        m_tblReadout->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tblReadout->setMinimumWidth(80);
        m_tblReadout->setMinimumHeight(118);
        m_tblReadout->setMaximumHeight(175);
        if (auto* hh = m_tblReadout->horizontalHeader())
        {
            hh->setMinimumSectionSize(32);
            hh->setSectionResizeMode(0, QHeaderView::Stretch);
            hh->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            hh->setSectionResizeMode(2, QHeaderView::ResizeToContents);
            hh->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        }
        foldSolve->addRow(m_tblReadout);

        auto* postRow = new QWidget(foldSolve);
        auto* postLay = new QHBoxLayout(postRow);
        postLay->setContentsMargins(0, 0, 0, 0);
        postLay->setSpacing(4);
        auto* btnAnim = new QPushButton(QStringLiteral("三维动画"), postRow);
        auto* btnCurve = new QPushButton(QStringLiteral("时程曲线"), postRow);
        MxMotionExt::styleMotionSecondaryButton(btnAnim);
        MxMotionExt::styleMotionSecondaryButton(btnCurve);
        btnAnim->setMinimumWidth(52);
        btnCurve->setMinimumWidth(52);
        postLay->addWidget(btnAnim, 1);
        postLay->addWidget(btnCurve, 1);
        foldSolve->addRow(postRow);

        lay->addWidget(foldSolve);
        lay->addStretch();

        connect(m_btnOneKeySolve, &QPushButton::clicked, this, [this]() {
            QString err;
            if (!executeOneKeySolveAndRead(&err))
            {
                mFramelessMessageBox::warning(
                    MxMotionExt::motionDialogParent(this),
                    QStringLiteral("快速向导求解"),
                    err.isEmpty() ? QStringLiteral("求解未成功，请检查机构约束或载荷参数。") : err);
            }
        });
        connect(m_cmbReadoutMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            refreshStep4ReadoutTable();
        });
        connect(btnAnim, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openAnimation();
        });
        connect(btnCurve, &QPushButton::clicked, this, []() {
            MxMotionExt::MotionPanelHub::instance()->openCurvePanel();
        });
    }

    void mMotionQuickWizardPanel::openWizardPanel(int stepIndex)
    {
        setEditing(true);
        refreshWizardState();
        setCurrentStep(stepIndex);
    }

    void mMotionQuickWizardPanel::closeWizardPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        clearStep3PairHighlights();
        if (m_facePickCtrl)
        {
            m_facePickCtrl->setPickActive(false);
            m_facePickCtrl->clearAllHighlight();
            m_facePickCtrl->displayData(PickWidgetData());
        }
    }

    void mMotionQuickWizardPanel::setCurrentStep(int stepIndex)
    {
        m_currentStep = std::max(0, std::min(3, stepIndex));
        if (m_stack)
            m_stack->setCurrentIndex(m_currentStep);
        refreshStepButtonsStyle();
        refreshWizardState();

        if (m_facePickCtrl)
        {
            const bool onJointStep = (m_currentStep == 1) && isEditing();
            m_facePickCtrl->setPickActive(onJointStep);
            if (!onJointStep)
                m_facePickCtrl->clearAllHighlight();
        }

        if (m_currentStep != 2)
        {
            clearStep3PairHighlights();
        }
        else if (isEditing() && getCVM && getCVM->getModelData())
        {
            const int curModelId = getCVM->getModelData()->getModelDataID();
            if (m_lastContactSearchModelId != curModelId || m_contactCandidates.empty())
            {
                // 进入第③步仅自动执行一次候选接触搜索（不直接创建），方便用户直接勾选确认
                searchContactCandidates(-1.0);
            }
            else
            {
                rebuildStep3CandidateTable();
            }
        }
    }

    void mMotionQuickWizardPanel::refreshStepButtonsStyle()
    {
        for (int i = 0; i < 4; ++i)
        {
            QPushButton* b = m_stepBtns[static_cast<std::size_t>(i)];
            if (!b)
                continue;
            if (i == m_currentStep)
                MxMotionExt::styleMotionPrimaryButton(b);
            else
                MxMotionExt::styleMotionSecondaryButton(b);
            b->setMinimumWidth(40);
        }
        if (m_btnPrev)
            m_btnPrev->setEnabled(m_currentStep > 0);
        if (m_btnNext)
            m_btnNext->setEnabled(m_currentStep < 3);
    }

    void mMotionQuickWizardPanel::refreshWizardState()
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        auto* model = getCVM->getModelData();
        auto proxy = MxMotionExt::mxMotionModel(model);
        const int nBodies = static_cast<int>(proxy->getManager<mMotionBodyManager>(Physical_MotionBody).getAllIDs().size());
        const int nJoints = static_cast<int>(proxy->getManager<mMotionJointManager>(Physical_MotionJoint).getAllIDs().size());
        const int nContacts = static_cast<int>(proxy->getManager<mMotionContactManager>(Physical_MotionContact).getAllIDs().size());

        if (m_lblModelStats)
        {
            const QString txt = QStringLiteral("当前模型：刚体 %1 | 运动副 %2 | 接触 %3")
                                    .arg(nBodies).arg(nJoints).arg(nContacts);
            m_lblModelStats->setText(txt);
            m_lblModelStats->setToolTip(txt);
        }

        // 若模型中已有求解方案，自动反显时长与步长
        auto& scenMgr = proxy->getManager<mMotionScenarioManager>(Physical_MotionScenario);
        const auto scenIds = scenMgr.getAllIDs();
        if (!scenIds.empty())
        {
            if (auto* sc = scenMgr.getData(scenIds.front()))
            {
                if (m_spbEndTime)
                {
                    const QSignalBlocker b(m_spbEndTime);
                    m_spbEndTime->setExpression(QString::number(sc->getEndTime(), 'g', 8));
                }
                if (m_spbStepSize)
                {
                    const QSignalBlocker b(m_spbStepSize);
                    m_spbStepSize->setExpression(QString::number(sc->getStepSize(), 'g', 8));
                }
            }
        }

        refreshStep1BodyTable();
        refreshStep2BodyCombos();
        refreshStep3BodyCombos();
        refreshStep4ReadoutTable();
    }

    void mMotionQuickWizardPanel::refreshStep1BodyTable()
    {
        if (!m_tblBodies || !getCVM || !getCVM->getModelData())
            return;
        auto* model = getCVM->getModelData();
        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::syncRecordToDocument(model, rec);
        auto& bodyMgr = MxMotionExt::mxMotionModel(model)->getManager<mMotionBodyManager>(Physical_MotionBody);
        const auto ids = bodyMgr.getAllIDs();

        m_updatingUi = true;
        m_tblBodies->setRowCount(static_cast<int>(ids.size()));
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            const int bid = ids[i];
            auto* b = bodyMgr.getData(bid);
            if (!b)
                continue;
            const QJsonObject bJson = rec.extDoc.entity(QStringLiteral("bodies"), bid);
            const QString grp = bJson.value(QStringLiteral("assemblyGroup")).toString();
            const QString mat = bJson.value(QStringLiteral("inheritedMaterial")).toString();
            QString tag = grp;
            if (!mat.isEmpty())
                tag = tag.isEmpty() ? mat : (tag + QStringLiteral("·") + mat);
            if (tag.isEmpty())
                tag = QStringLiteral("默认");

            auto* itName = new QTableWidgetItem(b->getName());
            itName->setData(Qt::UserRole, bid);
            itName->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            itName->setCheckState(b->getIsFixed() ? Qt::Checked : Qt::Unchecked);
            itName->setToolTip(QStringLiteral("勾选表示设为固定机架体\n刚体: %1\n质心: (%2, %3, %4) mm")
                                   .arg(b->getName())
                                   .arg(b->getCenterOfMass().x(), 0, 'f', 2)
                                   .arg(b->getCenterOfMass().y(), 0, 'f', 2)
                                   .arg(b->getCenterOfMass().z(), 0, 'f', 2));

            auto* itMass = new QTableWidgetItem(QString::number(b->getMass(), 'g', 4));
            itMass->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            auto* itTag = new QTableWidgetItem(tag);
            itTag->setToolTip(tag);

            const int r = static_cast<int>(i);
            m_tblBodies->setItem(r, 0, itName);
            m_tblBodies->setItem(r, 1, itMass);
            m_tblBodies->setItem(r, 2, itTag);
        }
        m_updatingUi = false;
    }

    void mMotionQuickWizardPanel::refreshStep2BodyCombos()
    {
        if (!m_cmbJointActionBody || !m_cmbJointBaseBody || !getCVM || !getCVM->getModelData())
            return;
        const int prevAct = m_cmbJointActionBody->currentData().toInt();
        const int prevBas = m_cmbJointBaseBody->currentData().toInt();

        const QSignalBlocker b1(m_cmbJointActionBody);
        const QSignalBlocker b2(m_cmbJointBaseBody);
        m_cmbJointActionBody->clear();
        m_cmbJointBaseBody->clear();
        m_cmbJointBaseBody->addItem(QStringLiteral("大地"), -1);

        auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
        for (int bid : bodyMgr.getAllIDs())
        {
            if (auto* b = bodyMgr.getData(bid))
            {
                m_cmbJointActionBody->addItem(b->getName(), bid);
                m_cmbJointBaseBody->addItem(b->getName(), bid);
            }
        }
        const int ia = m_cmbJointActionBody->findData(prevAct);
        if (ia >= 0)
            m_cmbJointActionBody->setCurrentIndex(ia);
        const int ib = m_cmbJointBaseBody->findData(prevBas);
        if (ib >= 0)
            m_cmbJointBaseBody->setCurrentIndex(ib);
    }

    int mMotionQuickWizardPanel::executeOneKeyCadBodies()
    {
        if (!getCVM || !getCVM->getModelData())
            return 0;
        auto* model = getCVM->getModelData();
        const std::vector<int> allParts = mMotionBodyBatchPanel::collectAllValidCadPartIds(model);
        if (allParts.empty())
            return 0;

        BodyBatchInheritOptions opts;
        if (m_cmbBodyGroupMode)
            opts.groupMode = static_cast<BodyBatchInheritOptions::GroupMode>(m_cmbBodyGroupMode->currentData().toInt());
        opts.inheritCadMaterial = !m_chkInheritMat || m_chkInheritMat->isChecked();
        opts.inheritAssemblyTag = true;
        opts.skipEmptyAssemblyShell = true;
        opts.autoFixBaseFrame = m_chkAutoFixBase && m_chkAutoFixBase->isChecked();
        opts.fallbackDensityKgMm3 = MxMotionExt::evalMotionCalcOrDefault(m_spbFallbackRho, 7.85e-6);

        return mMotionBodyBatchPanel::batchCreateMotionBodiesEx(model, allParts, opts, nullptr, nullptr);
    }

    void mMotionQuickWizardPanel::inspectPickedFacesForJoint()
    {
        if (!m_facePickCtrl || !getCVM || !getCVM->getModelData())
            return;
        auto* model = getCVM->getModelData();

        std::vector<int> fids;
        const auto& picked = m_facePickCtrl->getAllData().pickedData;
        const auto it = picked.find(MxFunctions::PickDataType::GeoFace);
        if (it != picked.end())
        {
            for (const auto& d : it->second)
                fids.push_back(d.result_id);
        }

        if (fids.empty())
        {
            m_hasDetectedJointPose = false;
            if (m_lblFaceDetect)
                m_lblFaceDetect->setText(QStringLiteral("点选圆柱孔面自动定旋转轴，点选平面自动定滑移向"));
            return;
        }

        const RecognizedFaceFeature f1 = recognizeCadFaceFeature(model, fids.front());
        if (!f1.valid)
            return;

        m_detectedJointOrigin = f1.origin;
        m_detectedJointAxis = f1.axis;
        m_hasDetectedJointPose = true;

        JointType suggested = JointType::Revolute;
        if (f1.surfType == EventDispatcher::mGeoSurfaceType::Sphere)
            suggested = JointType::Spherical;
        else if (f1.surfType == EventDispatcher::mGeoSurfaceType::Plane)
            suggested = JointType::Translational;
        else
            suggested = JointType::Revolute;

        if (fids.size() >= 2)
        {
            const RecognizedFaceFeature f2 = recognizeCadFaceFeature(model, fids[1]);
            if (f2.valid)
            {
                if (f1.surfType == EventDispatcher::mGeoSurfaceType::Cylinder
                    && f2.surfType == EventDispatcher::mGeoSurfaceType::Plane)
                {
                    // 孔轴面 + 端面组合：原点取孔轴线与端面的交点投影
                    const float denom = QVector3D::dotProduct(f1.axis, f2.axis);
                    if (std::abs(denom) > 0.1f)
                    {
                        const float t = QVector3D::dotProduct(f2.origin - f1.origin, f2.axis) / denom;
                        m_detectedJointOrigin = f1.origin + f1.axis * t;
                    }
                    suggested = JointType::Revolute;
                }
                else
                {
                    m_detectedJointOrigin = 0.5f * (f1.origin + f2.origin);
                }
                if (f2.bodyId >= 0 && f2.bodyId != f1.bodyId && m_cmbJointBaseBody)
                {
                    const int ib = m_cmbJointBaseBody->findData(f2.bodyId);
                    if (ib >= 0)
                        m_cmbJointBaseBody->setCurrentIndex(ib);
                }
            }
        }

        if (f1.bodyId >= 0 && m_cmbJointActionBody)
        {
            const int ia = m_cmbJointActionBody->findData(f1.bodyId);
            if (ia >= 0)
                m_cmbJointActionBody->setCurrentIndex(ia);
        }
        if (m_cmbJointType)
        {
            const int ij = m_cmbJointType->findData(static_cast<int>(suggested));
            if (ij >= 0)
                m_cmbJointType->setCurrentIndex(ij);
        }
        if (m_lblFaceDetect)
        {
            const QString info = QStringLiteral("已识别 %1 | 原点(%2,%3,%4)")
                                     .arg(f1.desc)
                                     .arg(m_detectedJointOrigin.x(), 0, 'f', 1)
                                     .arg(m_detectedJointOrigin.y(), 0, 'f', 1)
                                     .arg(m_detectedJointOrigin.z(), 0, 'f', 1);
            m_lblFaceDetect->setText(info);
            m_lblFaceDetect->setToolTip(info);
        }
    }

    int mMotionQuickWizardPanel::createQuickJointFromFaces(const std::vector<int>& geoFaceIds, int overrideJointType)
    {
        if (!getCVM || !getCVM->getModelData())
            return -1;
        auto* model = getCVM->getModelData();
        auto proxy = MxMotionExt::mxMotionModel(model);
        auto& jointMgr = proxy->getManager<mMotionJointManager>(Physical_MotionJoint);

        QVector3D origin = m_detectedJointOrigin;
        QVector3D axis = m_detectedJointAxis;
        int actionBodyId = m_cmbJointActionBody ? m_cmbJointActionBody->currentData().toInt() : -1;
        int baseBodyId = m_cmbJointBaseBody ? m_cmbJointBaseBody->currentData().toInt() : -1;
        JointType jType = (overrideJointType >= 0)
                              ? static_cast<JointType>(overrideJointType)
                              : (m_cmbJointType ? static_cast<JointType>(m_cmbJointType->currentData().toInt()) : JointType::Revolute);

        if (!geoFaceIds.empty())
        {
            const RecognizedFaceFeature f1 = recognizeCadFaceFeature(model, geoFaceIds[0]);
            if (f1.valid)
            {
                origin = f1.origin;
                axis = f1.axis;
                if (f1.bodyId >= 0)
                    actionBodyId = f1.bodyId;
                if (overrideJointType < 0)
                {
                    if (f1.surfType == EventDispatcher::mGeoSurfaceType::Sphere)
                        jType = JointType::Spherical;
                    else if (f1.surfType == EventDispatcher::mGeoSurfaceType::Plane)
                        jType = JointType::Translational;
                    else
                        jType = JointType::Revolute;
                }
            }
            if (geoFaceIds.size() >= 2)
            {
                const RecognizedFaceFeature f2 = recognizeCadFaceFeature(model, geoFaceIds[1]);
                if (f2.valid)
                {
                    origin = 0.5f * (origin + f2.origin);
                    if (f2.bodyId >= 0 && f2.bodyId != actionBodyId)
                        baseBodyId = f2.bodyId;
                }
            }
        }

        if (actionBodyId < 0 || actionBodyId == baseBodyId)
            return -1;
        if (axis.lengthSquared() < 1e-12f)
            axis = QVector3D(0.0f, 0.0f, 1.0f);
        else
            axis.normalize();

        const int jid = jointMgr.createID();
        auto* joint = new mMotionJointBasic(jid, jType);
        joint->setName(proxy->createNameByType(Physical_MotionJoint, joint->getTypeName()), false);
        joint->setOrigin(origin);
        joint->setAxis(axis);
        proxy->addPhysicalField<mMotionJointBase>(joint);

        mMotionRefMap::set(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody, actionBodyId);
        mMotionRefMap::set(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody, baseBodyId);

        if (getCVM->getPreRenderWidget() && getCVM->getPreRenderWidget()->GetSymbolController())
        {
            mMotionJointSymbolHelper::ensureJointSymbolByData(
                getCVM->getPreRenderWidget()->GetSymbolController(), joint);
            getCVM->getPreRenderWidget()->updatePaint();
        }
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionJointSig(true, jid);
        return jid;
    }

    void mMotionQuickWizardPanel::refreshStep3BodyCombos()
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionBodyManager>(Physical_MotionBody);
        const auto allIds = bodyMgr.getAllIDs();

        auto repopulate = [&](QComboBox* cmb, int fallbackIdx) {
            if (!cmb)
                return;
            const int prevId = cmb->currentData().toInt();
            const QSignalBlocker b(cmb);
            cmb->clear();
            for (int bid : allIds)
            {
                if (auto* body = bodyMgr.getData(bid))
                    cmb->addItem(body->getName(), bid);
            }
            const int idx = cmb->findData(prevId);
            if (idx >= 0)
                cmb->setCurrentIndex(idx);
            else if (fallbackIdx >= 0 && fallbackIdx < cmb->count())
                cmb->setCurrentIndex(fallbackIdx);
        };

        repopulate(m_cmbContactScopeBody, 0);
        repopulate(m_cmbManualActionBody, 0);
        repopulate(m_cmbManualBaseBody, allIds.size() >= 2 ? 1 : 0);
    }

    int mMotionQuickWizardPanel::checkedContactCount() const
    {
        int cnt = 0;
        for (const auto& c : m_contactCandidates)
        {
            if (c.checked && !c.alreadyExists)
                ++cnt;
        }
        return cnt;
    }

    void mMotionQuickWizardPanel::setCandidatePairChecked(int row, bool checked)
    {
        if (row < 0 || static_cast<std::size_t>(row) >= m_contactCandidates.size())
            return;
        auto& c = m_contactCandidates[static_cast<std::size_t>(row)];
        if (c.alreadyExists)
            checked = false;
        c.checked = checked;
        if (m_tblContactCandidates)
        {
            m_updatingUi = true;
            if (auto* it = m_tblContactCandidates->item(row, 0))
                it->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
            m_updatingUi = false;
        }
        updateStep3ContactSummary();
    }

    void mMotionQuickWizardPanel::setAllCandidatesChecked(bool checked)
    {
        m_updatingUi = true;
        for (std::size_t i = 0; i < m_contactCandidates.size(); ++i)
        {
            const bool target = checked && !m_contactCandidates[i].alreadyExists;
            m_contactCandidates[i].checked = target;
            if (m_tblContactCandidates)
            {
                if (auto* it = m_tblContactCandidates->item(static_cast<int>(i), 0))
                    it->setCheckState(target ? Qt::Checked : Qt::Unchecked);
            }
        }
        m_updatingUi = false;
        updateStep3ContactSummary();
    }

    int mMotionQuickWizardPanel::searchContactCandidates(double overrideGapMm)
    {
        clearStep3PairHighlights();
        m_contactCandidates.clear();
        if (!getCVM || !getCVM->getModelData())
        {
            rebuildStep3CandidateTable();
            return 0;
        }
        auto* model = getCVM->getModelData();
        m_lastContactSearchModelId = model->getModelDataID();

        if (overrideGapMm >= 0.0 && m_spbContactGap)
        {
            const QSignalBlocker b(m_spbContactGap);
            m_spbContactGap->setExpression(QString::number(overrideGapMm, 'g', 8));
        }

        MxMotionExt::ContactBatchSearchOptions sOpts;
        sOpts.gapThresholdMm = (overrideGapMm >= 0.0)
                                   ? overrideGapMm
                                   : std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbContactGap, 5.0));
        sOpts.skipFixedFixedPairs = true;
        sOpts.skipJointConnectedPairs = m_chkContactSkipJointed && m_chkContactSkipJointed->isChecked();
        sOpts.excludeExistingPairs = false;

        if (m_cmbContactScope && m_cmbContactScope->currentData().toInt() != 0 && m_cmbContactScopeBody)
        {
            const int targetBodyId = m_cmbContactScopeBody->currentData().toInt();
            if (targetBodyId >= 0)
            {
                sOpts.selectedBodyIds = {targetBodyId};
                sOpts.selectedAgainstAll = true;
            }
        }

        QString err;
        MxMotionExt::MotionContactBatchBuilder::discoverCandidatePairs(model, sOpts, m_contactCandidates, &err);
        for (auto& p : m_contactCandidates)
            p.checked = !p.alreadyExists;

        rebuildStep3CandidateTable();
        if (!m_contactCandidates.empty() && m_currentStep == 2 && isEditing() && m_tblContactCandidates)
        {
            m_tblContactCandidates->selectRow(0);
            highlightStep3CandidatePair(0);
        }
        if (!err.isEmpty() && m_contactCandidates.empty() && m_lblContactStatus)
        {
            m_lblContactStatus->setText(err);
            m_lblContactStatus->setToolTip(err);
        }
        return static_cast<int>(m_contactCandidates.size());
    }

    bool mMotionQuickWizardPanel::addManualContactCandidate(int actionBodyId, int baseBodyId)
    {
        if (!getCVM || !getCVM->getModelData() || actionBodyId < 0 || baseBodyId < 0 || actionBodyId == baseBodyId)
            return false;

        auto* model = getCVM->getModelData();
        auto& bodyMgr = MxMotionExt::mxMotionModel(model)->getManager<mMotionBodyManager>(Physical_MotionBody);
        auto* bAct = bodyMgr.getData(actionBodyId);
        auto* bBas = bodyMgr.getData(baseBodyId);
        if (!bAct || !bBas || (bAct->getIsFixed() && bBas->getIsFixed()))
            return false;

        const auto key = std::minmax(actionBodyId, baseBodyId);
        for (std::size_t i = 0; i < m_contactCandidates.size(); ++i)
        {
            auto& ex = m_contactCandidates[i];
            if (std::minmax(ex.actionBodyId, ex.baseBodyId) == key)
            {
                if (!ex.alreadyExists)
                    ex.checked = true;
                rebuildStep3CandidateTable();
                if (m_tblContactCandidates)
                    m_tblContactCandidates->selectRow(static_cast<int>(i));
                highlightStep3CandidatePair(static_cast<int>(i));
                return true;
            }
        }

        const auto existingContacts = collectExistingContactBodyPairs(model);
        const bool existsInModel = (existingContacts.count(key) > 0);

        MxMotionExt::ContactBatchCandidatePair manualPair;
        manualPair.actionBodyId = actionBodyId;
        manualPair.baseBodyId = baseBodyId;
        manualPair.actionBodyName = bAct->getName();
        manualPair.baseBodyName = bBas->getName();
        manualPair.minGapMm = -1.0; // -1 标记为手动补对
        manualPair.witnessActionWorld = bAct->getCenterOfMass();
        manualPair.witnessBaseWorld = bBas->getCenterOfMass();
        manualPair.actionIsFixed = bAct->getIsFixed();
        manualPair.baseIsFixed = bBas->getIsFixed();
        manualPair.alreadyExists = existsInModel;
        manualPair.checked = !existsInModel;

        m_contactCandidates.push_back(std::move(manualPair));
        m_lastContactSearchModelId = model->getModelDataID();
        rebuildStep3CandidateTable();
        const int newRow = static_cast<int>(m_contactCandidates.size()) - 1;
        if (m_tblContactCandidates && newRow >= 0)
            m_tblContactCandidates->selectRow(newRow);
        highlightStep3CandidatePair(newRow);
        return true;
    }

    int mMotionQuickWizardPanel::createCheckedContactPairs(std::vector<int>* outCreatedIds)
    {
        if (!getCVM || !getCVM->getModelData() || m_contactCandidates.empty())
            return 0;
        auto* model = getCVM->getModelData();

        const auto presetId = m_cmbContactPreset
                                  ? static_cast<MxMotionExt::ContactMaterialPresetId>(m_cmbContactPreset->currentData().toInt())
                                  : MxMotionExt::ContactMaterialPresetId::SteelDry;
        const MxMotionExt::ContactBatchParams params = MxMotionExt::MotionContactBatchBuilder::presetParameters(presetId);
        const int created = MxMotionExt::MotionContactBatchBuilder::createBatchContacts(
            model, m_contactCandidates, params, outCreatedIds, nullptr);

        if (created > 0)
        {
            const auto existingContacts = collectExistingContactBodyPairs(model);
            for (auto& c : m_contactCandidates)
            {
                if (existingContacts.count(std::minmax(c.actionBodyId, c.baseBodyId)) > 0)
                {
                    c.alreadyExists = true;
                    c.checked = false;
                }
            }
            rebuildStep3CandidateTable();
        }
        return created;
    }

    void mMotionQuickWizardPanel::rebuildStep3CandidateTable()
    {
        if (!m_tblContactCandidates)
            return;

        // 同步模型最新接触存在状态（例如用户在模型树删除了某条接触）
        if (getCVM && getCVM->getModelData())
        {
            const auto existingContacts = collectExistingContactBodyPairs(getCVM->getModelData());
            for (auto& c : m_contactCandidates)
            {
                const bool nowExists = existingContacts.count(std::minmax(c.actionBodyId, c.baseBodyId)) > 0;
                if (nowExists && !c.alreadyExists)
                {
                    c.alreadyExists = true;
                    c.checked = false;
                }
                else if (!nowExists && c.alreadyExists)
                {
                    c.alreadyExists = false;
                }
            }
        }

        m_updatingUi = true;
        m_tblContactCandidates->setRowCount(static_cast<int>(m_contactCandidates.size()));

        for (std::size_t i = 0; i < m_contactCandidates.size(); ++i)
        {
            const auto& c = m_contactCandidates[i];
            const int r = static_cast<int>(i);

            auto* itAct = new QTableWidgetItem(c.actionBodyName);
            itAct->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            itAct->setCheckState((c.checked && !c.alreadyExists) ? Qt::Checked : Qt::Unchecked);

            QString baseText = c.baseBodyName;
            if (c.alreadyExists)
                baseText += QStringLiteral(" (已建)");
            auto* itBas = new QTableWidgetItem(baseText);
            itBas->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

            const QString gapText = (c.minGapMm < 0.0)
                                        ? QStringLiteral("手动")
                                        : QString::number(c.minGapMm, 'f', 2);
            auto* itGap = new QTableWidgetItem(gapText);
            itGap->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            itGap->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

            const QString tip = QStringLiteral("动作体(红框): %1\n基本体(蓝框): %2\n最小间隙: %3%4")
                                    .arg(c.actionBodyName,
                                         c.baseBodyName,
                                         c.minGapMm < 0.0 ? QStringLiteral("人工添加") : QStringLiteral("%1 mm").arg(c.minGapMm, 0, 'f', 3),
                                         c.alreadyExists ? QStringLiteral("\n状态: 模型中已存在该接触对") : QStringLiteral("\n提示: 点击该行可在三维视口高亮对应两体"));
            itAct->setToolTip(tip);
            itBas->setToolTip(tip);
            itGap->setToolTip(tip);

            if (c.alreadyExists)
            {
                const QColor subCol(UiPalette::mutedHex());
                itAct->setForeground(subCol);
                itBas->setForeground(subCol);
                itGap->setForeground(subCol);
            }

            m_tblContactCandidates->setItem(r, 0, itAct);
            m_tblContactCandidates->setItem(r, 1, itBas);
            m_tblContactCandidates->setItem(r, 2, itGap);
        }

        m_updatingUi = false;
        updateStep3ContactSummary();
    }

    void mMotionQuickWizardPanel::updateStep3ContactSummary()
    {
        const int total = static_cast<int>(m_contactCandidates.size());
        const int checked = checkedContactCount();
        int existingCnt = 0;
        for (const auto& c : m_contactCandidates)
        {
            if (c.alreadyExists)
                ++existingCnt;
        }

        if (m_lblContactStatus)
        {
            QString msg;
            if (total == 0)
            {
                msg = QStringLiteral("当前阈值未检出候选对（可调大间隙再搜索，或下方手动补对）");
            }
            else if (existingCnt > 0)
            {
                msg = QStringLiteral("检出 %1 对 | 已勾选 %2 对待建 (已建 %3 对)")
                          .arg(total).arg(checked).arg(existingCnt);
            }
            else
            {
                msg = QStringLiteral("检出 %1 对候选 | 已勾选 %2 对待建")
                          .arg(total).arg(checked);
            }
            m_lblContactStatus->setText(msg);
            m_lblContactStatus->setToolTip(msg);
        }

        if (m_btnOneKeyContacts)
        {
            m_btnOneKeyContacts->setEnabled(checked > 0);
            m_btnOneKeyContacts->setText(checked > 0
                                             ? QStringLiteral("创建已勾选接触对 (%1)").arg(checked)
                                             : QStringLiteral("创建已勾选接触对"));
        }
    }

    void mMotionQuickWizardPanel::highlightStep3CandidatePair(int row)
    {
        clearStep3PairHighlights();
        if (m_currentStep != 2 || !isEditing())
            return;
        if (row < 0 || static_cast<std::size_t>(row) >= m_contactCandidates.size())
            return;
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;

        const auto& c = m_contactCandidates[static_cast<std::size_t>(row)];
        auto* rw = getCVM->getPreRenderWidget();
        if (auto* hc = rw->getHighlightController())
        {
            auto highlightOne = [&](int bodyId, const std::string& key, const QColor& col) {
                auto* render = hc->getExtraPreGeoHighLightRender(key);
                if (!render)
                    return;
                render->setHighLightColor(col.red(), col.green(), col.blue());
                mxr::mGeoSelectData geoData;
                const std::set<int> pids = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
                geoData.UpdatePickData(mxr::SelectionOperate::ADD, mxr::SelectionInfoType::GeoPart,
                                       std::vector<int>(pids.begin(), pids.end()));
                render->updateHighLightRender(&geoData, mxr::HighStyle::PartAABB);
            };
            highlightOne(c.actionBodyId, "wizardContactAction", mMotionPanelColors::bodyA());
            highlightOne(c.baseBodyId, "wizardContactBase", mMotionPanelColors::bodyB());
        }
        if (auto csr = rw->getCommonShapeRender())
        {
            csr->appendPoint("wizardContactWitnessA", {c.witnessActionWorld}, mMotionPanelColors::vec(mMotionPanelColors::pointA()));
            csr->appendPoint("wizardContactWitnessB", {c.witnessBaseWorld}, mMotionPanelColors::vec(mMotionPanelColors::pointB()));
        }
        rw->updatePaint();
    }

    void mMotionQuickWizardPanel::clearStep3PairHighlights()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* rw = getCVM->getPreRenderWidget();
        if (auto* hc = rw->getHighlightController())
        {
            hc->deleteExtraPreGeoHighLightRender({"wizardContactAction", "wizardContactBase"});
        }
        if (auto csr = rw->getCommonShapeRender())
        {
            csr->deletePoint("wizardContactWitnessA");
            csr->deletePoint("wizardContactWitnessB");
        }
        rw->updatePaint();
    }

    int mMotionQuickWizardPanel::executeOneKeyBatchContacts(double overrideGapMm)
    {
        searchContactCandidates(overrideGapMm);
        return createCheckedContactPairs(nullptr);
    }

    bool mMotionQuickWizardPanel::executeOneKeySolveAndRead(QString* outError)
    {
        if (!getCVM || !getCVM->getModelData())
        {
            if (outError) *outError = QStringLiteral("当前未打开有效模型。");
            return false;
        }
        auto* model = getCVM->getModelData();
        auto proxy = MxMotionExt::mxMotionModel(model);
        auto& scenMgr = proxy->getManager<mMotionScenarioManager>(Physical_MotionScenario);

        int scenarioId = -1;
        mMotionScenario* scenario = nullptr;
        const auto existingIds = scenMgr.getAllIDs();
        if (!existingIds.empty())
        {
            scenarioId = existingIds.front();
            scenario = scenMgr.getData(scenarioId);
        }
        else
        {
            scenarioId = scenMgr.createID();
            scenario = new mMotionScenario(scenarioId);
            scenario->setName(proxy->createNameByType(Physical_MotionScenario, QStringLiteral("动力学方案")));
            proxy->addPhysicalField<mMotionScenario>(scenario);
        }

        const double endT = std::max(1e-4, MxMotionExt::evalMotionCalcOrDefault(m_spbEndTime, scenario->getEndTime() > 0 ? scenario->getEndTime() : 0.5));
        const double stepH = std::max(1e-5, MxMotionExt::evalMotionCalcOrDefault(m_spbStepSize, scenario->getStepSize() > 0 ? scenario->getStepSize() : 0.002));
        scenario->setEndTime(endT);
        scenario->setStepSize(stepH);

        if (m_cmbGravity)
        {
            static const double kGravTable[] = {9.80665, 980.665, 9806.65, 9806.65, 9806.65, 9.80665e6, 32.174, 386.09};
            int uIdx = 2; // 默认 mm-kg-s
            if (auto* unitMgr = model->getUnitSystemManager())
                uIdx = unitMgr->getCurUnitsIndex()[0];
            const float gMag = static_cast<float>((uIdx >= 0 && uIdx <= 7) ? kGravTable[uIdx] : 9806.65);

            const int gMode = m_cmbGravity->currentData().toInt();
            if (gMode == 0)
                scenario->setGravity(QVector3D(0.0f, 0.0f, -gMag));
            else if (gMode == 1)
                scenario->setGravity(QVector3D(0.0f, -gMag, 0.0f));
            else if (gMode == 2)
                scenario->setGravity(QVector3D(0.0f, 0.0f, 0.0f));
        }
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(existingIds.empty(), scenarioId);

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::syncRecordToDocument(model, rec);

        MotionOcc::NativeMotionInput input;
        QString err;
        if (!MxMotionExt::prepareBaseNativeMotion(model, rec, scenarioId, input, err))
        {
            if (m_lblSolveStatus) m_lblSolveStatus->setText(err);
            if (outError) *outError = err;
            return false;
        }

        MotionOcc::RigidResult result;
        const MotionOcc::SolveStatus status = MotionOcc::solveNativeMotion(input, result, err);
        if (status != MotionOcc::SolveStatus::Completed)
        {
            if (m_lblSolveStatus) m_lblSolveStatus->setText(err);
            if (outError) *outError = err;
            return false;
        }

        MxMotionExt::syncSolvedResultToScenario(model, rec, scenarioId, input, result);
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenarioId);

        if (m_lblSolveStatus)
        {
            const QString doneTxt = QStringLiteral("求解完成：%1 帧 (终时刻 %2 s)")
                                        .arg(result.frames.size())
                                        .arg(result.frames.empty() ? 0.0 : result.frames.back().seconds, 0, 'f', 3);
            m_lblSolveStatus->setText(doneTxt);
            m_lblSolveStatus->setToolTip(doneTxt);
        }

        refreshStep4ReadoutTable();
        return true;
    }

    void mMotionQuickWizardPanel::refreshStep4ReadoutTable()
    {
        m_readouts.clear();
        if (!m_tblReadout)
            return;
        m_tblReadout->setRowCount(0);
        if (!getCVM || !getCVM->getModelData())
            return;

        auto* model = getCVM->getModelData();
        auto proxy = MxMotionExt::mxMotionModel(model);
        auto& bodyMgr = proxy->getManager<mMotionBodyManager>(Physical_MotionBody);
        auto& scenMgr = proxy->getManager<mMotionScenarioManager>(Physical_MotionScenario);
        const auto scenIds = scenMgr.getAllIDs();
        if (scenIds.empty())
            return;

        mMotionScenario* activeScen = nullptr;
        for (int sid : scenIds)
        {
            auto* sc = scenMgr.getData(sid);
            if (sc && sc->getResult() && sc->getResult()->getFrameCount() > 0)
            {
                activeScen = sc;
                break;
            }
        }
        if (!activeScen || !activeScen->getResult())
            return;

        const mMotionResultData* resData = activeScen->getResult();
        if (resData->m_frames.empty())
            return;

        for (int bid : bodyMgr.getAllIDs())
        {
            auto* body = bodyMgr.getData(bid);
            if (!body)
                continue;

            BodyKinematicReadout ro;
            ro.bodyId = bid;
            ro.bodyName = body->getName();

            bool foundRigidFrames = false;
            for (std::size_t fi = 0; fi < resData->m_frames.size(); ++fi)
            {
                const auto& fr = resData->m_frames[fi];
                const auto bfIt = fr.m_bodyFrames.find(bid);
                if (bfIt == fr.m_bodyFrames.end())
                    continue;
                foundRigidFrames = true;
                const auto& bf = bfIt->second;
                const double dMag = static_cast<double>(bf.m_displacement.length());
                const double vMag = static_cast<double>(bf.m_velocity.length());
                const double aMag = static_cast<double>(bf.m_acceleration.length());

                ro.maxDispMm = std::max(ro.maxDispMm, dMag);
                ro.maxSpeedMmS = std::max(ro.maxSpeedMmS, vMag);
                ro.maxAccMmS2 = std::max(ro.maxAccMmS2, aMag);
                if (fi + 1 == resData->m_frames.size())
                {
                    ro.endDispMm = dMag;
                    ro.endSpeedMmS = vMag;
                    ro.endAccMmS2 = aMag;
                }
            }

            // 若该运动体已转为柔性体（AutoFlex / MNF），从柔体节点或浮动参考系时程补齐运动与弹性总响应读数
            if (!foundRigidFrames)
            {
                for (const auto& fb : resData->m_flexBodies)
                {
                    if (fb.m_bodyId != bid || fb.m_frames.size() < 2 || fb.m_nodeX0.size() < 3)
                        continue;
                    const int nFlexFrames = fb.m_frames.size();
                    const int nNodes = fb.m_nodeX0.size() / 3;
                    auto centroidAt = [&](int fIdx) -> Eigen::Vector3d {
                        const auto& ff = fb.m_frames[fIdx];
                        if (ff.m_nodePositions.size() == nNodes * 3 && nNodes > 0)
                        {
                            Eigen::Vector3d sum = Eigen::Vector3d::Zero();
                            for (int k = 0; k < nNodes; ++k)
                                sum += Eigen::Vector3d(ff.m_nodePositions[3 * k], ff.m_nodePositions[3 * k + 1], ff.m_nodePositions[3 * k + 2]);
                            return sum / static_cast<double>(nNodes);
                        }
                        if (ff.m_interfacePose.size() >= 3)
                            return Eigen::Vector3d(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                        return Eigen::Vector3d::Zero();
                    };

                    std::vector<Eigen::Vector3d> cPos(static_cast<std::size_t>(nFlexFrames));
                    std::vector<Eigen::Vector3d> cVel(static_cast<std::size_t>(nFlexFrames), Eigen::Vector3d::Zero());
                    for (int fi = 0; fi < nFlexFrames; ++fi)
                    {
                        cPos[static_cast<std::size_t>(fi)] = centroidAt(fi);
                        double maxNodeDisp = (cPos[static_cast<std::size_t>(fi)] - cPos[0]).norm();
                        const auto& ff = fb.m_frames[fi];
                        if (ff.m_nodePositions.size() == nNodes * 3)
                        {
                            for (int k = 0; k < nNodes; ++k)
                            {
                                const Eigen::Vector3d du(
                                    ff.m_nodePositions[3 * k] - fb.m_nodeX0[3 * k],
                                    ff.m_nodePositions[3 * k + 1] - fb.m_nodeX0[3 * k + 1],
                                    ff.m_nodePositions[3 * k + 2] - fb.m_nodeX0[3 * k + 2]);
                                maxNodeDisp = std::max(maxNodeDisp, du.norm());
                            }
                        }
                        ro.maxDispMm = std::max(ro.maxDispMm, maxNodeDisp);
                        if (fi + 1 == nFlexFrames)
                            ro.endDispMm = maxNodeDisp;
                    }
                    for (int fi = 0; fi < nFlexFrames; ++fi)
                    {
                        const int i0 = std::max(0, fi - 1);
                        const int i1 = std::min(nFlexFrames - 1, fi + 1);
                        const double dt = fb.m_frames[i1].m_time - fb.m_frames[i0].m_time;
                        if (dt > 1e-12)
                            cVel[static_cast<std::size_t>(fi)] = (cPos[static_cast<std::size_t>(i1)] - cPos[static_cast<std::size_t>(i0)]) / dt;
                        const double vMag = cVel[static_cast<std::size_t>(fi)].norm();
                        ro.maxSpeedMmS = std::max(ro.maxSpeedMmS, vMag);
                        if (fi + 1 == nFlexFrames)
                            ro.endSpeedMmS = vMag;
                    }
                    for (int fi = 0; fi < nFlexFrames; ++fi)
                    {
                        const int i0 = std::max(0, fi - 1);
                        const int i1 = std::min(nFlexFrames - 1, fi + 1);
                        const double dt = fb.m_frames[i1].m_time - fb.m_frames[i0].m_time;
                        const double aMag = (dt > 1e-12) ? ((cVel[static_cast<std::size_t>(i1)] - cVel[static_cast<std::size_t>(i0)]) / dt).norm() : 0.0;
                        ro.maxAccMmS2 = std::max(ro.maxAccMmS2, aMag);
                        if (fi + 1 == nFlexFrames)
                            ro.endAccMmS2 = aMag;
                    }
                    break;
                }
            }
            ro.maxOverloadG = ro.maxAccMmS2 / 9806.65;
            m_readouts.push_back(std::move(ro));
        }

        const bool showEnd = (m_cmbReadoutMode && m_cmbReadoutMode->currentData().toInt() == 1);
        m_tblReadout->setRowCount(static_cast<int>(m_readouts.size()));
        for (std::size_t i = 0; i < m_readouts.size(); ++i)
        {
            const auto& ro = m_readouts[i];
            const double dispVal = showEnd ? ro.endDispMm : ro.maxDispMm;
            const double velVal = showEnd ? ro.endSpeedMmS : ro.maxSpeedMmS;
            const double accVal = showEnd ? ro.endAccMmS2 : ro.maxAccMmS2;

            auto fmtDisp = [](double v) {
                return QString::number(v, 'f', std::abs(v) >= 10.0 ? 1 : 2);
            };
            auto fmtVel = [](double v) {
                return QString::number(v, 'f', std::abs(v) >= 10.0 ? 0 : 1);
            };
            auto fmtAcc = [](double v) {
                return std::abs(v) >= 100000.0 ? QString::number(v, 'g', 3) : QString::number(v, 'f', 0);
            };

            auto* itName = new QTableWidgetItem(ro.bodyName);
            auto* itDisp = new QTableWidgetItem(fmtDisp(dispVal));
            auto* itVel = new QTableWidgetItem(fmtVel(velVal));
            auto* itAcc = new QTableWidgetItem(fmtAcc(accVal));
            itDisp->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            itVel->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            itAcc->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

            const QString tip = QStringLiteral(
                "运动体: %1\n"
                "最大位移: %2 mm (末帧 %3 mm)\n"
                "最大速度: %4 mm/s (末帧 %5 mm/s)\n"
                "最大加速度: %6 mm/s² (峰值过载 %7 g)")
                .arg(ro.bodyName)
                .arg(ro.maxDispMm, 0, 'f', 3)
                .arg(ro.endDispMm, 0, 'f', 3)
                .arg(ro.maxSpeedMmS, 0, 'f', 2)
                .arg(ro.endSpeedMmS, 0, 'f', 2)
                .arg(ro.maxAccMmS2, 0, 'f', 1)
                .arg(ro.maxOverloadG, 0, 'f', 2);
            for (auto* cell : {itName, itDisp, itVel, itAcc})
                cell->setToolTip(tip);

            const int r = static_cast<int>(i);
            m_tblReadout->setItem(r, 0, itName);
            m_tblReadout->setItem(r, 1, itDisp);
            m_tblReadout->setItem(r, 2, itVel);
            m_tblReadout->setItem(r, 3, itAcc);
        }
    }
} // namespace MechMainWindow
