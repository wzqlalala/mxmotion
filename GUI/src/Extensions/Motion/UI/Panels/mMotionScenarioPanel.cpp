#pragma execution_character_set("utf-8")

#include "mMotionScenarioPanel.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "MotionSolverController.h"
#include "mMotionPickerActivate.h"
#include "mMotionJointSymbolHelper.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMotionPanelColors.h"
#include "mxr/label/mSymbolController.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mUnitSystemManager.h"

#include <cmath>

//Render
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"
#include "PickCommonFunction.h"

//BasicData
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionJointBase.h"
#include "mMotionJointBasic.h"
#include "mMotionJointManager.h"
#include "mMotionDriveManager.h"
#include "mMotionDriveBase.h"
#include "mMotionJointDrive.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mIOFileManager.h"
#include "mModelData.h"

//Geo
// retired header removed

//Qt
#include <QComboBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QCoreApplication>

#include <QTextCodec>
#include <QMessageBox>
#include <QLabel>
#include <QCheckBox>
#include <QProgressDialog>
#include <QSpinBox>
using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace MechMainWindow
{

namespace {
    // 各单位制式下的标准重力加速度（对应 CommonData::UnitSystems 的 8 套制式）
    double standardGravityForSystem(int sysIndex)
    {
        static const double table[] = { 9.81, 981.0, 9810.0, 9810.0, 9810.0, 9.81e6, 32.174, 386.09 };
        if (sysIndex < 0 || sysIndex > 7) return 9.81;
        return table[sysIndex];
    }

    // 各单位制式的长度换算因子（与 BasicData 长度表一致，基准 vm=1；制式序 = m,cm,mm,mm,mm,vm,ft,in）
    double lengthFactorForSystem(int sysIndex)
    {
        static const double factors[] = { 1e6, 1e4, 1e3, 1e3, 1e3, 1.0, 304800.0, 25400.0 };
        if (sysIndex < 0 || sysIndex > 7) return 1e6;
        return factors[sysIndex];
    }

    QString gravityUnitString()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData())) return QStringLiteral("m/s²");
        const int idx = MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager()->getCurUnitsIndex()[0];
        if (idx < 0 || idx > 7) return QStringLiteral("m/s²");
        return CommonData::UnitSystems[idx][6];
    }
}


    mMotionScenarioPanel::mMotionScenarioPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_motionScenarioData = nullptr;

        //获取当前视口的数据
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::foldSideGap());

        // ==================== 1. 分析类型 ====================
        m_foldAnalysisType = new FoldSection("分析类型", this);
        m_cmbAnalysisType = new QComboBox(this);
        m_cmbAnalysisType->setObjectName(QStringLiteral("mxScenarioAnalysisTypeCmb"));
        m_cmbAnalysisType->setMinimumWidth(48);
        m_cmbAnalysisType->addItem(QStringLiteral("动力学"), QStringLiteral("Dynamic"));
        m_cmbAnalysisType->addItem(QStringLiteral("运动学分析"), QStringLiteral("Kinematic"));
        m_cmbAnalysisType->addItem(QStringLiteral("准静态分析"), QStringLiteral("QuasiStatic"));
        m_cmbAnalysisType->addItem(QStringLiteral("静力平衡"), QStringLiteral("Static"));
        m_cmbAnalysisType->addItem(QStringLiteral("预载后动力学"), QStringLiteral("PreloadedDynamics"));

        m_lblAnalysisHint = new QLabel(QStringLiteral("含惯性与阻尼瞬态时间积分"), this);
        m_lblAnalysisHint->setWordWrap(false);
        m_lblAnalysisHint->setMinimumWidth(40);
        m_lblAnalysisHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblAnalysisHint->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));

        m_foldAnalysisType->addRow(new PanelLabel("求解模式:"), m_cmbAnalysisType);
        m_foldAnalysisType->addRow(m_lblAnalysisHint);
        m_mainLayout->addWidget(m_foldAnalysisType);

        // ==================== 2. 时间控制 ====================
        FoldSection* foldTime = new FoldSection("时间控制", this);
        m_foldTime = foldTime;

        m_spbEndTime = new MxFunctions::mCalcLineEdit(
            "50", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
        m_spbEndTime->setUnit(QStringLiteral("s"));
        m_spbEndTime->setMinimumWidth(48);

        m_spbStepSize = new MxFunctions::mCalcLineEdit(
            "0.01", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
        m_spbStepSize->setUnit(QStringLiteral("s"));
        m_spbStepSize->setMinimumWidth(48);

        m_lblTotalSteps = new QLabel("预计输出帧数: 1000 帧");
        m_lblTotalSteps->setMinimumWidth(40);
        m_lblTotalSteps->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblTotalSteps->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::mutedHex()));

        foldTime->addRow(new PanelLabel("结束时间:"), m_spbEndTime);
        auto* lblStepSize = new PanelLabel("输出步长:");
        const QString stepTip = QStringLiteral("结果输出与曲线采样间隔（s）。求解引擎会根据机构转速与数值状态自动在内部加密子步并启用自愈保护。");
        lblStepSize->setToolTip(stepTip);
        m_spbStepSize->setToolTip(stepTip);
        foldTime->addRow(lblStepSize, m_spbStepSize);
        foldTime->addRow(m_lblTotalSteps); // 放在输入框下面
        m_mainLayout->addWidget(foldTime);

        // ==================== 3. 物理环境 (重力) ====================
        FoldSection* foldEnv = new FoldSection("物理环境", this);

        // 默认重力跟随全局单位制（mm 制给 9810，米制给 9.81）
        double g = 9.81;
        if (getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData())) {
            g = standardGravityForSystem(MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager()->getCurUnitsIndex()[0]);
        }
        m_gravityDirSelector = new mDirectionSelectorWidget(
            QStringLiteral("重力加速度"), true, QStringLiteral("重力大小"), false, QString(), false, this);
        m_gravityDirSelector->setMinimumWidth(64);
        m_gravityDirSelector->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        {
            const bool blocked = m_gravityDirSelector->blockSignals(true);
            m_gravityDirSelector->setDirectionMode(mDirectionSelectorWidget::DirectInput);
            m_gravityDirSelector->setDirection(QVector3D(0, 0, -1));
            m_gravityDirSelector->setMagnitudeValue(QString::number(g));
            m_gravityDirSelector->blockSignals(blocked);
        }
        foldEnv->addRow(m_gravityDirSelector);

        // 当前重力单位提示（随全局单位制切换刷新）
        m_lblGravityUnit = new QLabel(this);
        m_lblGravityUnit->setMinimumWidth(40);
        m_lblGravityUnit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldEnv->addRow(new PanelLabel(QStringLiteral("重力单位:")), m_lblGravityUnit);
        refreshGravityUnitLabel();
        m_mainLayout->addWidget(foldEnv);

        // ==================== 求解策略设置 ====================
        FoldSection* foldPreset = new FoldSection("求解策略", this);
        m_foldPreset = foldPreset;

        // 默认开启预设求解策略，高级算法区默认折叠隐藏
        m_chkUsePreset = new QCheckBox("使用预设策略");
        m_chkUsePreset->setChecked(true);
        m_chkUsePreset->setToolTip(QStringLiteral("按接触、柔性体、限位与机电液特征自动匹配算法；取消勾选可展开积分器与求解器参数。"));
        foldPreset->addRow(m_chkUsePreset);

        m_lblPresetMode = new PanelLabel("求解策略:");
        m_cmbPresetMode = new QComboBox();
        m_cmbPresetMode->setMinimumWidth(48);
        auto addPresetModeItem = [this](const QString& text, MechMotionData::PresetMode mode) {
            m_cmbPresetMode->addItem(text, static_cast<int>(mode));
            };
        addPresetModeItem("自动匹配", MechMotionData::PresetMode::AUTO);
        addPresetModeItem("快速预览", MechMotionData::PresetMode::FAST);
        addPresetModeItem("高精度求解", MechMotionData::PresetMode::HIGH_PRECISION);
        m_cmbPresetMode->setToolTip(QStringLiteral(
            "自动匹配：按模型特征自动选择求解算法与自适应子步；\n"
            "快速预览：放宽子步与迭代控制，适合初期方案验证；\n"
            "高精度求解：采用更细子步与转角步长控制。"));
        foldPreset->addRow(m_lblPresetMode, m_cmbPresetMode);

        m_mainLayout->addWidget(foldPreset);

        // ==================== 专家积分器设置 ====================
        auto foldIntegrator = new FoldSection("积分器设置", this); foldIntegrator->setParent(nullptr);
        m_foldIntegrator = foldIntegrator;

        m_cmbIntegratorAdv = new QComboBox();
        m_cmbIntegratorAdv->setMinimumWidth(48);
        auto addIntegratorItem = [this](const QString& text, MechMotionData::IntegratorType type) {
            m_cmbIntegratorAdv->addItem(text, static_cast<int>(type));
        };
        addIntegratorItem("隐式欧拉", MechMotionData::IntegratorType::EULER_IMPLICIT);
        addIntegratorItem("线性化隐式欧拉", MechMotionData::IntegratorType::EULER_IMPLICIT_LINEARIZED);
        addIntegratorItem("投影隐式欧拉", MechMotionData::IntegratorType::EULER_IMPLICIT_PROJECTED);
        addIntegratorItem("HHT 广义 α 法", MechMotionData::IntegratorType::HHT);
        addIntegratorItem("Newmark-β 法", MechMotionData::IntegratorType::NEWMARK);
        addIntegratorItem("隐式梯形法", MechMotionData::IntegratorType::TRAPEZOIDAL);
        addIntegratorItem("线性化梯形法", MechMotionData::IntegratorType::TRAPEZOIDAL_LINEARIZED);
        addIntegratorItem("显式 Heun 法", MechMotionData::IntegratorType::HEUN);
        addIntegratorItem("RK45 龙格-库塔法", MechMotionData::IntegratorType::RUNGEKUTTA45);
        addIntegratorItem("显式欧拉", MechMotionData::IntegratorType::EULER_EXPLICIT);
        addIntegratorItem("蛙跳法", MechMotionData::IntegratorType::LEAPFROG);
        foldIntegrator->addRow(new PanelLabel("积分方法:"), m_cmbIntegratorAdv);

        // HHT Alpha / Newmark Gamma & Beta 标签与控件（根据方法动态 addRow/remove）
        m_lblAlpha = new PanelLabel("Alpha:", this); m_lblAlpha->setParent(nullptr);
        m_spbAlpha = new MxFunctions::mCalcLineEdit(
            "-0.2", MxFunctions::mCalcLineEdit::CalcMode::Standard, this);
        m_spbAlpha->setParent(nullptr);

        m_lblGamma = new PanelLabel("Gamma:", this); m_lblGamma->setParent(nullptr);
        m_spbGamma = new MxFunctions::mCalcLineEdit(
            "0.5", MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
        m_spbGamma->setParent(nullptr);

        m_lblBeta = new PanelLabel("Beta:", this); m_lblBeta->setParent(nullptr);
        m_spbBeta = new MxFunctions::mCalcLineEdit(
            "0.25", MxFunctions::mCalcLineEdit::CalcMode::NonNegative, this);
        m_spbBeta->setParent(nullptr);

        // 最大迭代次数 & 收敛容差（所有积分方法共用）
        m_spbIntegMaxIters = new QSpinBox();
        m_spbIntegMaxIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbIntegMaxIters->setRange(1, 10000);
        m_spbIntegMaxIters->setValue(50);
        m_spbIntegTol = new MxFunctions::mCalcLineEdit(
            "1e-8", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
        foldIntegrator->addRow(new PanelLabel("最大迭代数:"), m_spbIntegMaxIters);
        foldIntegrator->addRow(new PanelLabel("收敛容差:"), m_spbIntegTol);

        // ==================== 专家求解器设置 ====================
        auto foldSolver = new FoldSection("求解器设置", this); foldSolver->setParent(nullptr);
        m_foldSolver = foldSolver;

        m_cmbSolverType = new QComboBox();
        m_cmbSolverType->setMinimumWidth(48);
        auto addSolverItem = [this](const QString& text, MechMotionData::SolverType type) {
            m_cmbSolverType->addItem(text, static_cast<int>(type));
        };
        addSolverItem("稀疏 QR 直接法", MechMotionData::SolverType::SPARSE_QR);
        addSolverItem("稀疏 LU 直接法", MechMotionData::SolverType::SPARSE_LU);
        addSolverItem("GMRES 广义极小残差法", MechMotionData::SolverType::GMRES);
        addSolverItem("MINRES 最小残差法", MechMotionData::SolverType::MINRES);
        addSolverItem("PSOR 投影超松弛迭代", MechMotionData::SolverType::PSOR);
        addSolverItem("APGD 加速投影梯度法", MechMotionData::SolverType::APGD);
        addSolverItem("PSSOR 对称超松弛迭代", MechMotionData::SolverType::PSSOR);
        addSolverItem("PJACOBI 投影雅可比迭代", MechMotionData::SolverType::PJACOBI);
        addSolverItem("PMINRES 投影最小残差法", MechMotionData::SolverType::PMINRES);
        addSolverItem("Barzilai-Borwein 梯度法", MechMotionData::SolverType::BARZILAIBORWEIN);
        foldSolver->addRow(new PanelLabel("求解器类型:"), m_cmbSolverType);

        m_spbSolverMaxIters = new QSpinBox();
        m_spbSolverMaxIters->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbSolverMaxIters->setRange(1, 10000);
        m_spbSolverMaxIters->setValue(100);
        foldSolver->addRow(new PanelLabel("最大迭代数:"), m_spbSolverMaxIters);

        m_spbSolverTol = new MxFunctions::mCalcLineEdit(
            "1e-10", MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, this);
        foldSolver->addRow(new PanelLabel("收敛容差:"), m_spbSolverTol);

        m_chkSolverVerbose = new QCheckBox("输出日志");
        foldSolver->addRow(m_chkSolverVerbose);

        // ==================== Lambda 信号绑定 ====================

        // --- 分析类型同步（动力学 / 准静态分析 / 静力平衡 / 预载后动力学） ---
        connect(m_cmbAnalysisType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (index < 0 || !m_cmbAnalysisType)
                return;
            const QString chosenType = m_cmbAnalysisType->itemData(index).toString();
            if (m_motionScenarioData && getCVM && getCVM->getModelData()) {
                ModelData::mModelData* md = getCVM->getModelData();
                auto& rec = MxMotionExt::mxMotionRecord(md);
                MxMotionExt::syncRecordToDocument(md, rec);
                MxMotionExt::setRecordExtensionFields(
                    md, rec, QStringLiteral("scenarios"), m_motionScenarioData->getId(),
                    QJsonObject{{QStringLiteral("analysisType"), chosenType}});
                emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            }
            applyAnalysisTypeUiState(chosenType);
        });

        // --- 时间控制同步 (带步数自动计算) ---
        auto updateTimeLogic = [this]() {
            const double prevEnd = m_motionScenarioData ? m_motionScenarioData->getEndTime() : 50.0;
            const double prevStep = m_motionScenarioData ? m_motionScenarioData->getStepSize() : 0.01;
            double endT = MxMotionExt::evalMotionCalcOrDefault(m_spbEndTime, prevEnd);
            double step = MxMotionExt::evalMotionCalcOrDefault(m_spbStepSize, prevStep);
            if (endT <= 0.0) endT = prevEnd;
            if (step <= 0.0) step = prevStep;

            // 更新底层数据
            if (m_motionScenarioData) {
                m_motionScenarioData->setEndTime(endT);
                m_motionScenarioData->setStepSize(step);
            }

            applyAnalysisTypeUiState(analysisType());
            };
        connect(m_spbEndTime, &QLineEdit::editingFinished, this, [updateTimeLogic]() { updateTimeLogic(); });
        connect(m_spbStepSize, &QLineEdit::editingFinished, this, [updateTimeLogic]() { updateTimeLogic(); });

        // --- 重力向量同步（方向控件：方向 × 大小 合成矢量） ---
        auto syncGravity = [this]() {
            if (!m_motionScenarioData || !m_gravityDirSelector)
                return;
            // 起点-终点页仍为出厂默认(起点0,0,0/终点1,0,0)时，切换模式的瞬间默认方向(+X)
            // 会经 directionChanged 顶掉当前重力——改用当前重力方向初始化终点，方向保持不变
            if (m_gravityDirSelector->directionMode() == mDirectionSelectorWidget::CustomCoordinate
                && m_gravityDirSelector->startPoint().isNull()
                && (m_gravityDirSelector->endPoint() - QVector3D(1.0f, 0.0f, 0.0f)).lengthSquared() < 1e-12f)
            {
                const QVector3D g = m_motionScenarioData->getGravity();
                const double glen = g.length();
                const QVector3D gdir = glen > 1e-12 ? g / static_cast<float>(glen) : QVector3D(0, 0, -1);
                m_gravityDirSelector->setCustomCoordinatePoints(QVector3D(0, 0, 0), gdir);
                saveDirPickState(m_gravityDirSelector, m_motionScenarioData->gravityPickState_);
                updateGravitySymbol();
                return;
            }
            QVariant dv = m_gravityDirSelector->getDirection();
            if (!dv.isValid() || dv.isNull())
                return;
            QVector3D dir = dv.value<QVector3D>();
            if (dir.isNull())
                return;
            bool ok = false;
            const double mag = m_gravityDirSelector->magnitudeValue().trimmed().toDouble(&ok);
            // 允许 0（失重工况）：只拦解析失败与负值；0 时方向无意义，直接存零向量
            if (!ok || mag < 0)
                return;
            m_motionScenarioData->setGravity(mag > 0 ? dir.normalized() * mag : QVector3D(0, 0, 0));
            saveDirPickState(m_gravityDirSelector, m_motionScenarioData->gravityPickState_);
            updateGravitySymbol();
            };
        connect(m_gravityDirSelector, &mDirectionSelectorWidget::directionChanged, this, syncGravity);
        connect(m_gravityDirSelector, &mDirectionSelectorWidget::magnitudeChanged, this, syncGravity);
        connect(m_gravityDirSelector, &mDirectionSelectorWidget::layoutRefreshRequested, this, [this, foldEnv]() {
            //模式切换导致内容页高度变化，须刷新折叠区表单布局避免挤压/留白
            foldEnv->refreshLayout();
            });

        // --- 求解模式：使用预设开关 ---
        auto updatePresetLogic = [this, foldPreset, foldIntegrator, foldSolver]() {
            bool usePreset = m_chkUsePreset->isChecked();
            if (m_motionScenarioData)
                m_motionScenarioData->setUsePreset(usePreset);

            if (usePreset) {
                // 预设开启：显示预设模式行，隐藏高级设置
                m_lblPresetMode->setVisible(true);
                m_cmbPresetMode->setVisible(true);

                // 从布局中移除高级积分器和求解器（不销毁）
                if (foldIntegrator->parentWidget() == this)
                    foldIntegrator->setParent(nullptr);
                if (foldSolver->parentWidget() == this)
                    foldSolver->setParent(nullptr);
            }
            else {
                // 预设关闭：隐藏预设模式行，显示高级设置
                m_lblPresetMode->setVisible(false);
                m_cmbPresetMode->setVisible(false);

                // 紧随求解策略折叠区下方就地展开积分器设置与求解器设置
                int insertIdx = m_mainLayout->indexOf(foldPreset);
                if (insertIdx >= 0) {
                    ++insertIdx;
                } else {
                    for (int i = 0; i < m_mainLayout->count(); ++i) {
                        if (m_mainLayout->itemAt(i)->spacerItem()) {
                            insertIdx = i;
                            break;
                        }
                    }
                }
                if (foldIntegrator->parentWidget() == nullptr) {
                    if (insertIdx >= 0) {
                        m_mainLayout->insertWidget(insertIdx, foldIntegrator);
                        ++insertIdx;
                    } else {
                        m_mainLayout->addWidget(foldIntegrator);
                    }
                } else if (m_mainLayout->indexOf(foldIntegrator) >= 0) {
                    insertIdx = m_mainLayout->indexOf(foldIntegrator) + 1;
                }
                if (foldSolver->parentWidget() == nullptr) {
                    if (insertIdx >= 0)
                        m_mainLayout->insertWidget(insertIdx, foldSolver);
                    else
                        m_mainLayout->addWidget(foldSolver);
                }
            }
            QTimer::singleShot(0, foldPreset, [=]() { foldPreset->refreshLayout(); });

            };

        connect(m_chkUsePreset, &QCheckBox::toggled, this, [updatePresetLogic]() { updatePresetLogic(); });

        // 预设模式下拉框同步：通过 itemData 取枚举值，与显示文本解耦
        connect(m_cmbPresetMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (m_motionScenarioData)
                m_motionScenarioData->setPresetMode(static_cast<MechMotionData::PresetMode>(m_cmbPresetMode->itemData(index).toInt()));
            });

        // --- 积分器高级设置同步（按 itemData 枚举值存取，避免受列表顺序影响） ---
        connect(m_cmbIntegratorAdv, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (index < 0 || !m_cmbIntegratorAdv) return;
            const int enumVal = m_cmbIntegratorAdv->itemData(index).toInt();
            if (m_motionScenarioData)
                m_motionScenarioData->setIntegratorType(static_cast<MechMotionData::IntegratorType>(enumVal));
            syncIntegratorParamRows(enumVal);
            });

        connect(m_spbAlpha, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionScenarioData)
                m_motionScenarioData->setIntegratorAlpha(MxMotionExt::evalMotionCalcOrDefault(m_spbAlpha, m_motionScenarioData->getIntegratorAlpha()));
            });

        connect(m_spbGamma, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionScenarioData) {
                const double g = std::clamp(MxMotionExt::evalMotionCalcOrDefault(m_spbGamma, m_motionScenarioData->getIntegratorGamma()), 0.5, 1.0);
                m_motionScenarioData->setIntegratorGamma(g);
                const QSignalBlocker b(m_spbGamma);
                m_spbGamma->setExpression(QString::number(g));
            }
            });

        connect(m_spbBeta, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionScenarioData)
                m_motionScenarioData->setIntegratorBeta(std::max(0.0, MxMotionExt::evalMotionCalcOrDefault(m_spbBeta, m_motionScenarioData->getIntegratorBeta())));
            });

        connect(m_spbIntegMaxIters, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
            if (m_motionScenarioData)
                m_motionScenarioData->setIntegratorMaxIters(val);
            });

        connect(m_spbIntegTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionScenarioData)
                m_motionScenarioData->setIntegratorTol(std::max(1e-16, MxMotionExt::evalMotionCalcOrDefault(m_spbIntegTol, m_motionScenarioData->getIntegratorTol())));
            });

        // --- 求解器高级设置同步（按 itemData 枚举值存取，兼容已移除的未实现项） ---
        connect(m_cmbSolverType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (index < 0 || !m_cmbSolverType) return;
            const int enumVal = m_cmbSolverType->itemData(index).toInt();
            if (m_motionScenarioData)
                m_motionScenarioData->setSolverType(static_cast<MechMotionData::SolverType>(enumVal));
            });

        connect(m_spbSolverMaxIters, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
            if (m_motionScenarioData)
                m_motionScenarioData->setSolverMaxIters(val);
            });

        connect(m_spbSolverTol, &QLineEdit::editingFinished, this, [this]() {
            if (m_motionScenarioData)
                m_motionScenarioData->setSolverTolerance(std::max(1e-16, MxMotionExt::evalMotionCalcOrDefault(m_spbSolverTol, m_motionScenarioData->getSolverTolerance())));
            });

        connect(m_chkSolverVerbose, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_motionScenarioData)
                m_motionScenarioData->setSolverVerbose(checked);
            });

        // ==================== 性能设置（规划预留配置，受规划显隐开关管控） ====================
        FoldSection* foldPerf = new FoldSection("性能设置", this);
        foldPerf->setObjectName(QStringLiteral("mxPlannedPerfSection"));

        auto makeSepLine = []() {
            QFrame* line = new QFrame();
            line->setFrameShape(QFrame::HLine);
            line->setFrameShadow(QFrame::Plain);
            line->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::borderHex()));
            return line;
        };

        QCheckBox* chkMultiThread = new QCheckBox("启用多线程并行计算");
        chkMultiThread->setChecked(true);
        chkMultiThread->setEnabled(false);
        chkMultiThread->setMinimumWidth(0);
        chkMultiThread->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldPerf->addRow(chkMultiThread);

        QSpinBox* spbThreadCount = new QSpinBox();
        spbThreadCount->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spbThreadCount->setRange(1, 128);
        spbThreadCount->setValue(8);
        spbThreadCount->setSuffix(" 线程");
        spbThreadCount->setEnabled(false);
        spbThreadCount->setMinimumWidth(48);
        spbThreadCount->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldPerf->addRow(new PanelLabel("并行线程数:"), spbThreadCount);
        foldPerf->addRow(makeSepLine());

        QCheckBox* chkCpuAccel = new QCheckBox("AVX2 指令加速");
        chkCpuAccel->setChecked(true);
        chkCpuAccel->setEnabled(false);
        chkCpuAccel->setMinimumWidth(0);
        chkCpuAccel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldPerf->addRow(chkCpuAccel);

        QCheckBox* chkGpuAccel = new QCheckBox("CUDA GPU 加速");
        chkGpuAccel->setChecked(false);
        chkGpuAccel->setEnabled(false);
        chkGpuAccel->setMinimumWidth(0);
        chkGpuAccel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldPerf->addRow(chkGpuAccel);

        QComboBox* cmbGpuDevice = new QComboBox();
        cmbGpuDevice->addItems({ "自动选择", "NVIDIA CUDA", "AMD ROCm", "Intel oneAPI" });
        cmbGpuDevice->setMinimumWidth(48);
        cmbGpuDevice->setEnabled(false);
        foldPerf->addRow(new PanelLabel("GPU 后端:"), cmbGpuDevice);
        foldPerf->addRow(makeSepLine());

        QComboBox* cmbMemMode = new QComboBox();
        cmbMemMode->addItems({ "标准模式", "大内存模式", "核外求解模式", "低内存模式" });
        cmbMemMode->setMinimumWidth(48);
        cmbMemMode->setEnabled(false);
        foldPerf->addRow(new PanelLabel("内存策略:"), cmbMemMode);

        QSpinBox* spbOocCache = new QSpinBox();
        spbOocCache->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spbOocCache->setRange(1, 64);
        spbOocCache->setValue(4);
        spbOocCache->setSuffix(" GB");
        spbOocCache->setEnabled(false);
        spbOocCache->setMinimumWidth(48);
        spbOocCache->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        foldPerf->addRow(new PanelLabel("核外缓存:"), spbOocCache);

        QComboBox* cmbMatrixFmt = new QComboBox();
        cmbMatrixFmt->addItems({ "压缩稀疏行 CSR", "压缩稀疏列 CSC", "坐标格式 COO", "稠密矩阵", "分块稀疏行 BCSR" });
        cmbMatrixFmt->setMinimumWidth(48);
        cmbMatrixFmt->setEnabled(false);
        foldPerf->addRow(new PanelLabel("稀疏格式:"), cmbMatrixFmt);
        foldPerf->addRow(makeSepLine());

        QComboBox* cmbLoadBalance = new QComboBox();
        cmbLoadBalance->addItems({ "静态分区", "动态负载均衡", "引导调度", "工作窃取" });
        cmbLoadBalance->setMinimumWidth(48);
        cmbLoadBalance->setEnabled(false);
        foldPerf->addRow(new PanelLabel("调度策略:"), cmbLoadBalance);

        QComboBox* cmbSimdWidth = new QComboBox();
        cmbSimdWidth->addItems({ "128 位 SSE", "256 位 AVX2", "512 位 AVX-512", "自动检测" });
        cmbSimdWidth->setCurrentIndex(3);
        cmbSimdWidth->setMinimumWidth(48);
        cmbSimdWidth->setEnabled(false);
        foldPerf->addRow(new PanelLabel("SIMD 宽度:"), cmbSimdWidth);

        foldPerf->setToolTip(QStringLiteral("规划预留功能（当前版本由多体求解引擎自动调度硬件线程）"));
        foldPerf->setVisible(!MxMotionExt::shouldHideDisabledPlannedFeatures());

        m_mainLayout->addWidget(foldPerf);
        m_mainLayout->addStretch();
    }

    void mMotionScenarioPanel::refreshGravityUnitLabel()
    {
        if (m_lblGravityUnit)
            m_lblGravityUnit->setText(gravityUnitString());
    }

    void mMotionScenarioPanel::syncIntegratorParamRows(int index)
    {
        if (!m_foldIntegrator)
            return;
        m_lblAlpha->setParent(nullptr);
        m_spbAlpha->setParent(nullptr);
        if (m_lblGamma) m_lblGamma->setParent(nullptr);
        if (m_spbGamma) m_spbGamma->setParent(nullptr);
        m_lblBeta->setParent(nullptr);
        m_spbBeta->setParent(nullptr);

        if (index == static_cast<int>(MechMotionData::IntegratorType::HHT)) { // HHT
            m_foldIntegrator->addRow(m_lblAlpha, m_spbAlpha);
        }
        else if (index == static_cast<int>(MechMotionData::IntegratorType::NEWMARK)) { // NEWMARK
            if (m_lblGamma && m_spbGamma)
                m_foldIntegrator->addRow(m_lblGamma, m_spbGamma);
            m_foldIntegrator->addRow(m_lblBeta, m_spbBeta);
        }
        FoldSection* fold = m_foldIntegrator;
        QTimer::singleShot(0, fold, [fold]() { fold->refreshLayout(); });
    }

    mMotionScenarioPanel::~mMotionScenarioPanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }

    }

    void mMotionScenarioPanel::newMotionScenarioPanel()
    {
        setEditing(true);
        connectSig();

        int motionScenarioID = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionScenarioManager>(Physical_MotionScenario).createID();
        m_motionScenarioData = new mMotionScenario(motionScenarioID);

        m_motionScenarioData->setName(MxMotionExt::mxMotionModel(getCVM->getModelData())->createNameByType(Physical_MotionScenario, "求解方案"));
        // 数据类默认重力是米制 9.81；按当前全局单位制覆盖（mm 制给 9810 等）
        {
            const double g = standardGravityForSystem(
                MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager()->getCurUnitsIndex()[0]);
            m_motionScenarioData->setGravity(QVector3D(0, 0, -g));
        }
        MxMotionExt::mxMotionModel(getCVM->getModelData())->addPhysicalField<mMotionScenario>(m_motionScenarioData);
        updateGravitySymbol();

        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, m_motionScenarioData->getId());
    }

    void mMotionScenarioPanel::editMotionScenarioPanel(int id)
    {
        setEditing(true);
        m_motionScenarioData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionScenarioManager>(Physical_MotionScenario).getData(id);
        if (!m_motionScenarioData)
            return;

        if (auto* perfSec = findChild<QWidget*>(QStringLiteral("mxPlannedPerfSection"), Qt::FindDirectChildrenOnly))
            perfSec->setVisible(!MxMotionExt::shouldHideDisabledPlannedFeatures());

        connectSig();

        updateUIFromData();

        //恢复重力方向控件的拾取会话：延迟到事件循环下一拍（避开树点击链路后续清理），
        //选择对象模式有拾取数据时重新激活（进面板即可继续拾取并显示高亮）；重力符号若已在
        //updateUIFromData 同步生成且仍在视口中，不再重复删除重建与触发二次重绘。
        QTimer::singleShot(0, this, [this]() {
            if (!isEditing() || !m_motionScenarioData)
                return;
            restorePickSessionsOnEntry(QList<mPointPickerWidget*>(), { m_gravityDirSelector });
            if (m_motionScenarioData->getGravity().lengthSquared() > 1e-12f)
            {
                auto* rw = (getCVM && getCVM->getPreRenderWidget()) ? getCVM->getPreRenderWidget() : nullptr;
                auto* sc = rw ? rw->GetSymbolController() : nullptr;
                const QString symName = QStringLiteral("motionGravity_%1").arg(m_motionScenarioData->getId());
                if (!sc || !sc->isExistSymbol(symName))
                    updateGravitySymbol();
            }
            });
    }

    //数据对象即将被删除（树删除前调用）：置空编辑指针防悬垂（周期边界同款约定）
    void mMotionScenarioPanel::onMotionScenarioDataAboutToBeDestroyed(int id)
    {
        if (id >= 0)
        {
            if (m_motionScenarioData == nullptr || id != m_motionScenarioData->getId())
                return;
        }
        clearGravitySymbol();
        m_motionScenarioData = nullptr;
    }

    void mMotionScenarioPanel::uneditMotionScenarioPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        clearGravitySymbol();
        m_motionScenarioData = nullptr;
        //退出编辑时失活方向控件内部拾取并清理高亮
        if (m_gravityDirSelector)
        {
            const QList<mPickWidgetController*> controllers = {
                m_gravityDirSelector->startPickController(),
                m_gravityDirSelector->endPickController(),
                m_gravityDirSelector->objectPickController() };
            for (auto* controller : controllers)
            {
                if (controller)
                {
                    controller->setPickActive(false);
                    controller->clearAllHighlight();
                }
            }
        }
        disconnectSig();
    }

    void mMotionScenarioPanel::onStartSolve(int scenarioId)
    {
        MxMotionExt::MotionSolverController::instance()->startSolve(scenarioId, this);
    }

    int mMotionScenarioPanel::currentScenarioId() const
    {
        return m_motionScenarioData ? m_motionScenarioData->getId() : -1;
    }

    QString mMotionScenarioPanel::analysisType() const
    {
        if (m_cmbAnalysisType && m_cmbAnalysisType->currentIndex() >= 0) {
            const QString t = m_cmbAnalysisType->currentData().toString();
            if (!t.isEmpty())
                return t;
        }
        return QStringLiteral("Dynamic");
    }

    void mMotionScenarioPanel::setAnalysisType(const QString& type)
    {
        if (!m_cmbAnalysisType)
            return;
        const int idx = m_cmbAnalysisType->findData(type);
        if (idx < 0)
            return;
        if (m_cmbAnalysisType->currentIndex() != idx) {
            m_cmbAnalysisType->setCurrentIndex(idx);
        } else {
            if (m_motionScenarioData && getCVM && getCVM->getModelData()) {
                ModelData::mModelData* md = getCVM->getModelData();
                auto& rec = MxMotionExt::mxMotionRecord(md);
                MxMotionExt::syncRecordToDocument(md, rec);
                MxMotionExt::setRecordExtensionFields(
                    md, rec, QStringLiteral("scenarios"), m_motionScenarioData->getId(),
                    QJsonObject{{QStringLiteral("analysisType"), type}});
                emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            }
            applyAnalysisTypeUiState(type);
        }
    }

    void mMotionScenarioPanel::applyAnalysisTypeUiState(const QString& type)
    {
        const bool isStaticOnly = (type == QLatin1String("Static"));
        const bool isQuasiStatic = (type == QLatin1String("QuasiStatic"));
        const bool isKinematic = (type == QLatin1String("Kinematic"));
        const bool isPreloaded = (type == QLatin1String("PreloadedDynamics"));
        const bool usesTimeIntegration = !isStaticOnly && !isQuasiStatic && !isKinematic;

        if (m_foldTime)
            m_foldTime->setEnabled(!isStaticOnly);
        if (m_foldPreset)
            m_foldPreset->setEnabled(usesTimeIntegration);
        if (m_foldIntegrator)
            m_foldIntegrator->setEnabled(usesTimeIntegration);
        if (m_foldSolver)
            m_foldSolver->setEnabled(usesTimeIntegration);

        if (m_lblAnalysisHint) {
            QString shortText;
            QString tipText;
            if (isKinematic) {
                shortText = QStringLiteral("纯几何约束步进与逆动力学反力求解");
                tipText = QStringLiteral("免时间积分器，在 [0, 结束时间] 内按步长逐帧精确求解几何位置、速度、加速度约束方程，并由逆动力学同步反求关节支反力与所需驱动力/力矩。");
            } else if (isQuasiStatic) {
                shortText = QStringLiteral("逐时刻求解静力与伺服稳态平衡");
                tipText = QStringLiteral("忽略惯性力与瞬态速度，在 [0, 结束时间] 内按步长逐帧求解外载、位置驱动与机电液执行器的静力平衡构型、支反力及平衡推力。");
            } else if (isStaticOnly) {
                shortText = QStringLiteral("固定 t=0 载荷求解单帧静平衡");
                tipText = QStringLiteral("在 t=0 零机械速度下求解重力、弹簧预载及外载平衡构型并输出单帧结果。");
            } else if (isPreloaded) {
                shortText = QStringLiteral("先求 t=0 静平衡再启动动力学");
                tipText = QStringLiteral("先在 t=0 建立含预应变的静力平衡构型，随后从该构型无缝启动瞬态时间积分。");
            } else {
                shortText = QStringLiteral("含惯性与阻尼瞬态时间积分");
                tipText = QStringLiteral("从初始装配构型开始执行完整多体-机电液耦合瞬态时间积分。");
            }
            m_lblAnalysisHint->setText(shortText);
            m_lblAnalysisHint->setToolTip(tipText);
            if (m_cmbAnalysisType)
                m_cmbAnalysisType->setToolTip(tipText);
        }

        if (m_lblTotalSteps) {
            const double endT = m_motionScenarioData ? m_motionScenarioData->getEndTime() : 1.0;
            const double step = m_motionScenarioData ? m_motionScenarioData->getStepSize() : 0.01;
            if (isStaticOnly) {
                m_lblTotalSteps->setText(QStringLiteral("预计输出帧数: 1 帧"));
            } else if (step > 0.0 && endT > 0.0 && std::isfinite(endT / step)) {
                const int frames = static_cast<int>(std::ceil(endT / step)) + 1;
                m_lblTotalSteps->setText(isQuasiStatic
                                             ? QStringLiteral("预计平衡步数: %1 帧").arg(frames)
                                             : (isKinematic
                                                    ? QStringLiteral("预计运动学帧数: %1 帧").arg(frames)
                                                    : QStringLiteral("预计输出帧数: %1 帧").arg(frames)));
            }
        }

        // Keep any extension-panel analysisType combo synchronized if present,
        // and clamp all attached child controls (with positive minimumWidth > 0 so Qt's
        // qSmartMinSize overrides minimumSizeHint) to fit cleanly in <= 250 px narrow docks.
        for (auto* cmb : findChildren<QComboBox*>()) {
            cmb->setMinimumWidth(48);
        }
        for (auto* chk : findChildren<QCheckBox*>()) {
            chk->setMinimumWidth(40);
            chk->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        }
        for (auto* edt : findChildren<QLineEdit*>()) {
            edt->setMinimumWidth(44);
        }
        for (auto* spb : findChildren<QAbstractSpinBox*>()) {
            spb->setMinimumWidth(44);
        }
        for (auto* btn : findChildren<QAbstractButton*>()) {
            if (!qobject_cast<QCheckBox*>(btn))
                btn->setMinimumWidth(std::min(btn->minimumWidth() > 0 ? btn->minimumWidth() : 32, 48));
        }
        if (m_gravityDirSelector) {
            m_gravityDirSelector->setMinimumWidth(64);
            for (auto* edt : m_gravityDirSelector->findChildren<QLineEdit*>())
                edt->setMinimumWidth(28);
            for (auto* lbl : m_gravityDirSelector->findChildren<QLabel*>())
                lbl->setMinimumWidth(12);
            for (auto* w : m_gravityDirSelector->findChildren<QWidget*>()) {
                if (w->minimumWidth() > 64)
                    w->setMinimumWidth(36);
            }
        }
        if (auto* extMode = findChild<QComboBox*>(QStringLiteral("engine_analysisType"))) {
            const int extIdx = extMode->findData(type);
            if (extIdx >= 0 && extMode->currentIndex() != extIdx) {
                const QSignalBlocker b(extMode);
                extMode->setCurrentIndex(extIdx);
                emit extMode->currentIndexChanged(extIdx);
            }
        }
    }

    QString mMotionScenarioPanel::exportMotionResultToFile(int scenarioId)
    {
        // 取求解方案与结果
        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))
            ->getManager<mMotionScenarioManager>(Physical_MotionScenario)
            .getData(scenarioId);
        if (!scenario || !scenario->hasResult()) {
            return QString();
        }

        MechMotionData::mMotionResultData* result = scenario->getResult();
        if (!result || result->m_frames.empty()) {
            return QString();
        }

        // 结果文件写到工作目录，文件名带方案 id 避免覆盖。
        QString dir = QCoreApplication::applicationDirPath() + "/../WorkingDir";
        QDir().mkpath(dir);
        const QString path = QString("%1/motion_result_scenario%2.csv")
            .arg(dir).arg(scenarioId);

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            return QString();
        }

        QTextStream out(&file);
        // 表头：时间 + 每体(位移x/y/z, 速度x/y/z)
        out << "# MxMotion result, scenario=" << scenarioId << "\n";
        out << "time,bodyId,posX,posY,posZ,velX,velY,velZ,dispX,dispY,dispZ\n";

        for (const auto& frame : result->m_frames) {
            for (const auto& kv : frame.m_bodyFrames) {
                const int bodyId = kv.first;
                const auto& bf = kv.second;
                out << frame.m_time << "," << bodyId << ","
                    << bf.m_position.x() << "," << bf.m_position.y() << ","
                    << bf.m_position.z() << ","
                    << bf.m_velocity.x() << "," << bf.m_velocity.y() << ","
                    << bf.m_velocity.z() << ","
                    << bf.m_displacement.x() << "," << bf.m_displacement.y() << ","
                    << bf.m_displacement.z() << "\n";
            }
        }

        file.close();
        return QFileInfo(path).absoluteFilePath();
    }

    void mMotionScenarioPanel::updateUIFromData()
    {
        if (!getCVM)
        {
            return;
        }

        if (!m_motionScenarioData)
            return;

        QString storedAnalysisType = QStringLiteral("Dynamic");
        if (getCVM->getModelData()) {
            ModelData::mModelData* md = getCVM->getModelData();
            auto& rec = MxMotionExt::mxMotionRecord(md);
            MxMotionExt::syncRecordToDocument(md, rec);
            storedAnalysisType = rec.extDoc.entity(QStringLiteral("scenarios"), m_motionScenarioData->getId())
                                     .value(QStringLiteral("analysisType"))
                                     .toString(QStringLiteral("Dynamic"));
        }
        if (m_cmbAnalysisType) {
            const QSignalBlocker bMode(m_cmbAnalysisType);
            const int modeIdx = m_cmbAnalysisType->findData(storedAnalysisType);
            m_cmbAnalysisType->setCurrentIndex(modeIdx >= 0 ? modeIdx : 0);
        }

        const QSignalBlocker bEnd(m_spbEndTime);
        m_spbEndTime->setExpression(QString::number(m_motionScenarioData->getEndTime()));

        const QSignalBlocker bStep(m_spbStepSize);
        m_spbStepSize->setExpression(QString::number(m_motionScenarioData->getStepSize()));

        // 还原预计帧数显示
        if (m_motionScenarioData->getStepSize() > 0) {
            int steps = static_cast<int>(std::ceil(m_motionScenarioData->getEndTime() / m_motionScenarioData->getStepSize()));
            m_lblTotalSteps->setText(QString("预计输出帧数: %1 帧").arg(steps));
        }

        // 还原重力（方向 + 大小拆分反显；方向控件拾取会话模式保留）并更新三维重力方向箭头
        refreshGravityUnitLabel();
        refreshGravityWidget();
        updateGravitySymbol();

        const QSignalBlocker bPresetMode(m_cmbPresetMode);
        // 按枚举值定位条目；旧工程若保存了 CONTACT/ROBUST 兼容策略则动态补显，避免打开即被改动
        const auto curPreset = m_motionScenarioData->getPresetMode();
        int presetIndex = m_cmbPresetMode->findData(static_cast<int>(curPreset));
        if (presetIndex < 0) {
            if (curPreset == MechMotionData::PresetMode::CONTACT)
                m_cmbPresetMode->addItem(QStringLiteral("接触优化"), static_cast<int>(curPreset));
            else if (curPreset == MechMotionData::PresetMode::ROBUST)
                m_cmbPresetMode->addItem(QStringLiteral("稳健求解"), static_cast<int>(curPreset));
            presetIndex = m_cmbPresetMode->findData(static_cast<int>(curPreset));
        }
        m_cmbPresetMode->setCurrentIndex(presetIndex >= 0 ? presetIndex : 0);

        const QSignalBlocker bIntegAdv(m_cmbIntegratorAdv);
        const int integEnumVal = static_cast<int>(m_motionScenarioData->getIntegratorType());
        int integComboIdx = m_cmbIntegratorAdv->findData(integEnumVal);
        if (integComboIdx < 0)
            integComboIdx = m_cmbIntegratorAdv->findData(static_cast<int>(MechMotionData::IntegratorType::EULER_IMPLICIT));
        m_cmbIntegratorAdv->setCurrentIndex(std::max(0, integComboIdx));

        const QSignalBlocker bAlpha(m_spbAlpha);
        m_spbAlpha->setExpression(QString::number(m_motionScenarioData->getIntegratorAlpha()));

        const QSignalBlocker bGamma(m_spbGamma);
        m_spbGamma->setExpression(QString::number(m_motionScenarioData->getIntegratorGamma()));

        const QSignalBlocker bBeta(m_spbBeta);
        m_spbBeta->setExpression(QString::number(m_motionScenarioData->getIntegratorBeta()));

        syncIntegratorParamRows(m_cmbIntegratorAdv->currentData().toInt());

        const QSignalBlocker bIntegIters(m_spbIntegMaxIters);
        m_spbIntegMaxIters->setValue(m_motionScenarioData->getIntegratorMaxIters());

        const QSignalBlocker bIntegTol(m_spbIntegTol);
        m_spbIntegTol->setExpression(QString::number(m_motionScenarioData->getIntegratorTol()));

        const QSignalBlocker bSolverType(m_cmbSolverType);
        const int solverEnumVal = static_cast<int>(m_motionScenarioData->getSolverType());
        int solverComboIdx = m_cmbSolverType->findData(solverEnumVal);
        if (solverComboIdx < 0)
            solverComboIdx = m_cmbSolverType->findData(static_cast<int>(MechMotionData::SolverType::SPARSE_QR));
        m_cmbSolverType->setCurrentIndex(std::max(0, solverComboIdx));

        const QSignalBlocker bSolverIters(m_spbSolverMaxIters);
        m_spbSolverMaxIters->setValue(m_motionScenarioData->getSolverMaxIters());

        const QSignalBlocker bSolverTol(m_spbSolverTol);
        m_spbSolverTol->setExpression(QString::number(m_motionScenarioData->getSolverTolerance()));

        const QSignalBlocker bSolverVerbose(m_chkSolverVerbose);
        m_chkSolverVerbose->setChecked(m_motionScenarioData->getSolverVerbose());

        m_chkUsePreset->setChecked(m_motionScenarioData->getUsePreset());

        // 触发一次预设逻辑，确保布局正确
        m_chkUsePreset->toggled(m_motionScenarioData->getUsePreset());
        applyAnalysisTypeUiState(storedAnalysisType);
    }

    void mMotionScenarioPanel::connectSig()
    {
        disconnectSig();
        if (!getCVM || !getCVM->getPreRenderWidget())
        {
            return;
        }

        conn_geo = connect(getCVM->getPreRenderWidget()->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionScenarioPanel::slot_finishedPick);

        // 全局单位制切换：所有方案的重力按长度单位比换算（加速度=长度/秒²，时间恒为秒）
        if (MxMotionExt::mxMotionModel(getCVM->getModelData())) {
            //connect(MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager(), &mUnitSystemManager::sg_unitSystemChanged,
            //    this, &mMotionScenarioPanel::slot_unitSystemResponse, Qt::UniqueConnection);
        }
    }

    void mMotionScenarioPanel::disconnectSig()
    {
        if (conn_geo)
            disconnect(conn_geo);
        if (getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData())) {
            //disconnect(MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager(), &mUnitSystemManager::sg_unitSystemChanged,
            //    this, &mMotionScenarioPanel::slot_unitSystemResponse);
        }
    }

    void mMotionScenarioPanel::slot_unitSystemResponse(int)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData())) return;

        // GUI 本地换算：加速度单位与长度单位同构，比值 = 旧制长度因子 / 新制长度因子
        const int fromIdx = MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager()->getHisUnitsIndex()[0];
        const int toIdx = MxMotionExt::mxMotionModel(getCVM->getModelData())->getUnitSystemManager()->getCurUnitsIndex()[0];
        const double ratio = lengthFactorForSystem(fromIdx) / lengthFactorForSystem(toIdx);
        if (std::abs(ratio - 1.0) < 1e-12) {
            refreshGravityUnitLabel();
            return;
        }

        auto& mgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<mMotionScenarioManager>(Physical_MotionScenario);
        for (int sid : mgr.getAllIDs()) {
            auto* sc = mgr.getData(sid);
            if (!sc) continue;
            const QVector3D g = sc->getGravity();
            sc->setGravity(g * ratio);
        }

        refreshGravityUnitLabel();
        if (m_motionScenarioData) {
            refreshGravityWidget();
            updateGravitySymbol();
        }
    }

    void mMotionScenarioPanel::updateGravitySymbol()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* symbolController = getCVM->getPreRenderWidget()->GetSymbolController();
        if (!symbolController)
            return;

        const int curId = m_motionScenarioData ? m_motionScenarioData->getId() : -1;
        if (m_lastGravitySymbolId >= 0 && m_lastGravitySymbolId != curId)
        {
            mMotionJointSymbolHelper::clearGravitySymbol(
                symbolController, m_lastGravitySymbolId, getCVM->getPreRenderWidget());
            m_lastGravitySymbolId = -1;
        }
        if (!m_motionScenarioData || curId < 0)
        {
            getCVM->getPreRenderWidget()->updatePaint();
            return;
        }

        mMotionJointSymbolHelper::createOrUpdateGravitySymbol(
            symbolController, curId, m_motionScenarioData->getGravity(), getCVM->getPreRenderWidget());
        m_lastGravitySymbolId = curId;
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionScenarioPanel::clearGravitySymbol()
    {
        const int symId = m_lastGravitySymbolId >= 0
            ? m_lastGravitySymbolId
            : (m_motionScenarioData ? m_motionScenarioData->getId() : -1);
        m_lastGravitySymbolId = -1;
        if (symId < 0 || !getCVM || !getCVM->getPreRenderWidget())
            return;
        if (auto* symbolController = getCVM->getPreRenderWidget()->GetSymbolController())
        {
            mMotionJointSymbolHelper::clearGravitySymbol(
                symbolController, symId, getCVM->getPreRenderWidget());
            getCVM->getPreRenderWidget()->updatePaint();
        }
    }

    void mMotionScenarioPanel::refreshGravityWidget()
    {
        if (!m_motionScenarioData || !m_gravityDirSelector)
            return;
        const QVector3D gravity = m_motionScenarioData->getGravity();
        const double mag = gravity.length();
        const QVector3D dir = mag > 1e-12 ? gravity / static_cast<float>(mag) : QVector3D(0, 0, -1);
        const bool blocked = m_gravityDirSelector->blockSignals(true);
        // 方向走数据类里的拾取会话状态（照集中力 dirPickState_ 模式），
        // 无记录（新建/历史数据）回"向量"并写入方向；大小行始终刷新
        restoreDirPickState(m_gravityDirSelector, m_motionScenarioData->gravityPickState_, dir);
        m_gravityDirSelector->setMagnitudeValue(QString::number(mag));
        m_gravityDirSelector->blockSignals(blocked);
    }

    void mMotionScenarioPanel::slot_finishedPick()
    {
        if (!getCVM)
        {
            return;
        }
        //重置面板，类型根据拾取模式来确定
        int pickNum = 0;
        auto pickFilter = getCVM->getCurrentPickDataType(pickNum);
        if (pickFilter == PickDataType::None)
        {
            return;
        }
    }

    void mMotionScenarioPanel::slot_subWindowActivated(QMdiSubWindow* subWindow)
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
