#pragma execution_character_set("utf-8")

#include "mMotionAnimationPanel.h"
#include "../MotionCableScene.h"
#ifndef MX_MOTION_OCC_COMPAT
#include "../MotionCableReviewPanel.h"
#include "NativeCableDynamics.h"
#include "../MotionMeasurementPanels.h"
#endif
#include <QToolTip>
#include "../MotionPickRay.h"
#include "../MotionFrameLocator.h"
#include "../MotionTraceLegend.h"
#include "TrialVehicleView.h"
#include "../../MotionExtentFit.h"
#include "../../MotionTrial.h"
#include "MotionJsonBridge.h"
#include "../../Advanced/TrialAdvanced.h"
#include "MotionMediaExporter.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionRefMap.h"
#include "mMotionResultQueryService.h"
#ifndef MX_MOTION_OCC_COMPAT
#include "MotionSolverController.h"
#endif
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"

//Render
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"
#include "PickCommonFunction.h"

//BasicData
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionResultData.h"
#ifndef MX_MOTION_OCC_COMPAT
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/mFlexBodyRender.h"
#include "mxr/view/ZsEngine_NephogramWindow.h"
#endif
#include <QVector4D>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QProgressDialog>
#include <QSpinBox>
#include <algorithm>
#include <cmath>
#include <fstream>
#include "mMotionJointBase.h"
#include "mMotionJointBasic.h"
#include "mMotionJointManager.h"
#include "mMotionDriveManager.h"
#include "mMotionDriveBase.h"
#include "mMotionJointDrive.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mMotionMarker.h"
#include "mMotionResultData.h"
#include "mModelData.h"
#include "mMeshData.h"
#include "mMotionSpringBase.h"
#include "mMotionBodyPointSpring.h"
#include "mMotionSpringManager.h"
#ifndef MX_MOTION_OCC_COMPAT
#include "mInfoWindow.h"
#endif
#include "mMotionSpringPanel.h"
#include "mMotionCurvePanel.h"
#include "mCurveWindow.h"
#include "mDockLayoutManager.h"
#include "DockWidget.h"
#include "mPlotView.h"

//Geo
#ifndef MX_MOTION_OCC_COMPAT
// retired header removed
#endif

//Qt
#include <QComboBox>
#include <QLineEdit>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QTextCodec>
#include <QMessageBox>
#include <QLabel>
#include <QCheckBox>
#include <QSignalBlocker>
#include <limits>
#include <QProgressDialog>
#include <QDateTime>
#include <QQuaternion>
#include <QPointer>
#include <QStringList>
#include <QVector3D>
#include <Eigen/Geometry>

//STL
#include <vector>
#include <map>
using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace
{
#ifndef MX_MOTION_OCC_COMPAT
    // 留出左下角坐标系和顶部量名。仅调整色带数量，色阶、色表和图元每次一并刷新。
    int flexLegendBands(const QWidget* view)
    {
        const int h=view?view->height():0;
        if (h<=0 || h>=362) return 8;
        return std::clamp((h-134)/28,3,8);
    }

    // 曲线停靠、窗口缩放均会改变视口高度。暂停帧也要同步刷新一次。
    class LegendFit final : public QObject {
        QTimer timer;
        QPointer<QWidget> view;
        int count=-1;
    public:
        explicit LegendFit(QObject* owner):QObject(owner) {
            setObjectName("mxMotionLegendFit");
            timer.setSingleShot(true);
        }
        void watch(QWidget* target,const std::function<void()>& redraw) {
            if (view) view->removeEventFilter(this);
            timer.stop();
            timer.disconnect();
            view=target;
            if (!target) return;
            count=flexLegendBands(view)+(view->height()<260?10:0);
            target->installEventFilter(this);
            connect(&timer,&QTimer::timeout,this,[this,redraw] {
                if (!view || !view->isVisible()) return;
                const int next=flexLegendBands(view)+(view->height()<260?10:0);
                if (count!=next) {count=next;redraw();}
            });
        }
        bool eventFilter(QObject* obj,QEvent* ev) override {
            if (obj==view && (ev->type()==QEvent::Resize || ev->type()==QEvent::Show)) timer.start(50);
            return false;
        }
    };
    // 读取色标可能触发其待处理的刷新。先取阶数，随后复制颜色；一次渲染内共用同一份数据。
    std::vector<unsigned char> legendPalette(mxr::ZsEngine_NephogramWindow* table)
    {
        if (!table) return {};
        const int n=table->GetColorCount();
        if (n<2) return {};
        const auto* data=table->GetColorData();
        if (!data) return {};
        return {data,data+3*std::size_t(n)};
    }

    void endCablePlayback(MechPreData::mViewportModel* vm)
    {
        if (vm) MxMotionExt::CableScene::endPlayback(vm->getPreRenderWidget());
    }
#else
    inline void endCablePlayback(void*) {}
#endif

    bool inContourScope(int scope,int body)
    {
        if (scope==-1 || scope==-2) return true;
        if (scope==-3) return body>=0;
        if (scope==-4) return body<=-10000;
        return body==scope;
    }

    bool cableHasStress(const MechMotionData::mMotionFlexBodyData& fb)
    {
        // 线缆帧仅有一个标量场。不能将应力当作应变、张量分量或刚体参考系下的变形。
        const int n=fb.m_nodeX0.size()/3;
        return fb.m_bodyId<=-10000 && n>0 && !fb.m_frames.isEmpty() &&
            fb.m_frames.first().m_modalQ.size()==n && fb.m_frames.last().m_modalQ.size()==n;
    }

    // 动画当前时间在曲线上的标记线名
    const char* kCurveMarkerName = "动画当前帧";

    constexpr double kMinPlaySpeed = 0.001;
    constexpr double kMaxPlaySpeed = 1000.0;

    struct PlaySpeedPreset {
        const char* label;
        double value;
    };

    constexpr PlaySpeedPreset kPlaySpeedPresets[] = {
        { "0.05x",  0.05 },
        { "0.1x",   0.1  },
        { "0.25x",  0.25 },
        { "0.5x",   0.5  },
        { "1.0x",   1.0  },
        { "2.0x",   2.0  },
        { "5.0x",   5.0  },
        { "10.0x",  10.0 },
        { "50.0x",  50.0 },
    };

    QString formatPlaySpeedText(double speed)
    {
        const double clamped = qBound(kMinPlaySpeed, speed, kMaxPlaySpeed);
        for (const auto& preset : kPlaySpeedPresets) {
            if (std::abs(clamped - preset.value) <= 1e-9 * std::max(1.0, preset.value))
                return QString::fromLatin1(preset.label);
        }
        int decimals = 2;
        if (clamped < 0.01) decimals = 4;
        else if (clamped < 0.1) decimals = 3;
        else if (clamped >= 100.0) decimals = 1;
        QString num = QString::number(clamped, 'f', decimals);
        while (num.contains(QLatin1Char('.')) && num.endsWith(QLatin1Char('0')))
            num.chop(1);
        if (num.endsWith(QLatin1Char('.')))
            num.chop(1);
        return num + QLatin1Char('x');
    }

    bool parsePlaySpeedText(const QString& rawText, double& outSpeed)
    {
        QString s = rawText.trimmed();
        if (s.isEmpty())
            return false;
        // 去除常见倍速后缀（如 x / X / × / 倍）
        while (!s.isEmpty()) {
            const QChar tail = s.at(s.size() - 1);
            if (tail == QLatin1Char('x') || tail == QLatin1Char('X')
                || tail == QChar(0x00D7) || tail == QChar(0x500D) || tail.isSpace()) {
                s.chop(1);
            } else {
                break;
            }
        }
        if (s.isEmpty())
            return false;

        double parsed = 0.0;
        bool ok = false;
        const int slashPos = s.indexOf(QLatin1Char('/'));
        if (slashPos > 0 && slashPos + 1 < s.size() && s.indexOf(QLatin1Char('/'), slashPos + 1) < 0) {
            bool okNum = false, okDen = false;
            const double num = s.left(slashPos).trimmed().toDouble(&okNum);
            const double den = s.mid(slashPos + 1).trimmed().toDouble(&okDen);
            if (okNum && okDen && std::isfinite(num) && std::isfinite(den) && den > 0.0) {
                parsed = num / den;
                ok = true;
            }
        } else {
            parsed = s.toDouble(&ok);
        }

        if (!ok || !std::isfinite(parsed) || parsed <= 0.0)
            return false;
        outSpeed = qBound(kMinPlaySpeed, parsed, kMaxPlaySpeed);
        return true;
    }

    // 毫秒以下的采样也要能与峰值定位和数值表逐帧核对，整毫秒保持三位小数。
    QString animationSeconds(double seconds)
    {
        if (seconds != 0.0 && std::abs(seconds) < 1.e-9)
            return QString::number(seconds, 'g', 9);
        auto text = QString::number(seconds, 'f', 9);
        while (text.endsWith('0') && text.size() - text.indexOf('.') > 4)
            text.chop(1);
        return text;
    }

    bool canPlayResult(const MechMotionData::mMotionResultData* result)
    {
        if (!result || result->getFrameCount() < 2)
            return false;
        const double first = result->m_frames.front().m_time;
        const double last = result->m_frames.back().m_time;
        return std::isfinite(first) && std::isfinite(last) && last > first;
    }
}

namespace MechMainWindow
{

    mMotionAnimationPanel::mMotionAnimationPanel(QWidget* parent) : mPanelBase(parent)
    {
        // 创建驱动动画的定时器
        m_playTimer = new QTimer(this);

        m_motionResultData = nullptr;

        //获取当前视口的数据
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        // 1. 播放控制
        FoldSection* foldControl = new FoldSection("播放控制", this);
        auto* ctrlRow = new QWidget(foldControl);
        ctrlRow->setMinimumWidth(0);
        ctrlRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* ctrlLay = new QHBoxLayout(ctrlRow);
        ctrlLay->setContentsMargins(0, 0, 0, 0);
        ctrlLay->setSpacing(4);
        m_btnPlay = new QPushButton("播放", ctrlRow);
        m_btnPause = new QPushButton("暂停", ctrlRow);
        m_btnStop = new QPushButton("停止", ctrlRow);
        MxMotionExt::styleMotionPrimaryButton(m_btnPlay);
        MxMotionExt::styleMotionSecondaryButton(m_btnPause);
        MxMotionExt::styleMotionSecondaryButton(m_btnStop);
        for (QPushButton* b : { m_btnPlay, m_btnPause, m_btnStop })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            ctrlLay->addWidget(b, 1);
        }
        m_btnPlay->setEnabled(false); // 没有时间历程时不能启动播放
        m_btnPause->setEnabled(false); // 初始状态不能暂停
        foldControl->addRow(ctrlRow);
        auto* fitMotion=new QPushButton("适应全程运动范围",foldControl);
        fitMotion->setObjectName("mxFitMotion");
        fitMotion->setToolTip("保持当前视向，按所有有效帧的刚体运动范围调整取景。");
        foldControl->addRow(fitMotion);
        connect(fitMotion,&QPushButton::clicked,this,[this]{
            MxMotionExt::fitMotionRange(m_id);
        });
        m_mainLayout->addWidget(foldControl);

        // 2. 时间轴
        FoldSection* foldTimeline = new FoldSection("时间轴", this);
        m_sliderTimeline = new QSlider(Qt::Horizontal);
        m_sliderTimeline->setObjectName("mxAnimationTimeline");
        m_sliderTimeline->setMinimum(0);
        m_sliderTimeline->setValue(0);
        m_sliderTimeline->setEnabled(false); // 没数据时置灰
        foldTimeline->addRow(m_sliderTimeline);
        using Locator=MxMotionUiCommon::FrameLocator;
        m_frameLocator=new Locator(foldTimeline,[this]()->Locator::Range{
            if(!m_motionResultData || m_motionResultData->m_frames.empty())return {};
            const auto& frames=m_motionResultData->m_frames;
            return {int(frames.size()),frames.front().m_time,frames.back().m_time};
        },[this](double seconds,int frame){
            refreshLiveResultPointer();
            if(!m_motionResultData || m_motionResultData->m_frames.empty())return;
            onPauseClicked();
            if(frame>=m_motionResultData->getFrameCount())return;
            setCurrentTime(frame<0?seconds:m_motionResultData->m_frames[frame].m_time);
        });
        m_mainLayout->addWidget(foldTimeline);

        // 3. 播放设置
        FoldSection* foldSettings = new FoldSection("播放设置", this);
        m_playSettings = foldSettings;
        m_lblTimeInfo = new QLabel("时间: 0.000 s / 0.000 s");
        m_lblTimeInfo->setObjectName("mxAnimationTime");
        foldTimeline->addRow(m_lblTimeInfo);

        m_cmbPlaySpeed = new QComboBox();
        m_cmbPlaySpeed->setObjectName(QStringLiteral("motionPlaySpeedCombo"));
        m_cmbPlaySpeed->setMinimumWidth(48);
        m_cmbPlaySpeed->setEditable(true);
        m_cmbPlaySpeed->setInsertPolicy(QComboBox::NoInsert);
        m_cmbPlaySpeed->setCompleter(nullptr);
        int defaultSpeedIdx = 0;
        for (const auto& preset : kPlaySpeedPresets) {
            const int idx = m_cmbPlaySpeed->count();
            m_cmbPlaySpeed->addItem(QString::fromLatin1(preset.label), preset.value);
            if (std::abs(preset.value - 1.0) <= 1e-9)
                defaultSpeedIdx = idx;
        }
        m_playSpeedMultiplier = 1.0;
        m_cmbPlaySpeed->setCurrentIndex(defaultSpeedIdx);
        if (QLineEdit* speedEdit = m_cmbPlaySpeed->lineEdit()) {
            speedEdit->setPlaceholderText(QStringLiteral("倍速"));
        }
        m_cmbPlaySpeed->setToolTip(QString::fromUtf8(
            "选择常用倍速或直接输入自定义正数倍率（范围 0.001x ~ 1000x，支持 0.02、0.1x、0.15x、1/20、3.5），回车或失焦立即生效"));
        foldSettings->addRow(new PanelLabel("播放速度:"), m_cmbPlaySpeed);

        m_chkLoop = new QCheckBox("循环播放");
        m_chkLoop->setChecked(false);
        foldSettings->addRow(m_chkLoop);

        //【刚柔耦合】变形云图色标口径：默认勾选“云图色标逐帧自适应”（每帧按实际 min~max 映射满色阶，
        // 微小变形帧也清晰呈彩）；取消勾选则为全程最大变形定标（颜色深浅跨帧可比）
        m_chkFlexAdaptiveScale = new QCheckBox(QString::fromUtf8("云图色标逐帧自适应"));
        m_chkFlexAdaptiveScale->setObjectName(QStringLiteral("originalMotionFlexAdaptiveScale"));
        m_chkFlexAdaptiveScale->setChecked(true);
#ifdef MX_MOTION_OCC_COMPAT
        m_chkFlexAdaptiveScale->setToolTip(tr(
            "勾选（默认）：按当前帧节点的最小值和最大值着色，数值见右侧色标。\n"
            "如果只有单阶模态幅值变化，颜色分布仍可能相近。取消勾选可用同一色标比较各帧。"));
#else
        m_chkFlexAdaptiveScale->setToolTip(QString::fromUtf8(
            "勾选（默认）：色标范围=每帧实际最小~最大变形，任意帧都有满色阶彩虹分布\n"
            "不勾：色标上限=全程最大弹性变形，颜色深浅随变形幅值演化，跨帧直观可比"));
#endif
        foldSettings->addRow(m_chkFlexAdaptiveScale);
        // 切换口径时强制立刻重刷当前帧图例与云图（范围从全程 max 切到当前帧 min~max 或反之）
        connect(m_chkFlexAdaptiveScale, &QCheckBox::toggled, this, [this]() {
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            renderCurrentFrame();
        });

        m_cmbFlexContourRef = new QComboBox();
        m_cmbFlexContourRef->setObjectName(QStringLiteral("originalMotionFlexContour"));
        m_cmbFlexContourRef->setMinimumWidth(48);
        populateFlexContourCombo(false, static_cast<int>(MxMotionExt::FlexDynamicQuantity::DisplacementElastic));
        foldSettings->addRow(m_cmbFlexContourRef);
        // 切换显示物理量：重新统计全程极值并即时刷新当前帧云图与图例标题
        connect(m_cmbFlexContourRef, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            m_flexStatsContourRef = -999;
            renderCurrentFrame();
        });

        m_cmbFlexScope = new QComboBox();
        m_cmbFlexScope->setObjectName(QStringLiteral("originalMotionFlexScope"));
        m_cmbFlexScope->setMinimumWidth(48);
        m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: 全部柔体统一量程"), -1);
        m_cmbFlexScope->setCurrentIndex(0);
        m_cmbFlexScope->setEnabled(false);
        m_cmbFlexScope->setToolTip(QString::fromUtf8(
            "全部柔体统一量程：所有柔性体与线缆共用同一物理色标。\n"
            "各柔体独立归一化：各柔性体按自身范围独立映射 0~100% 满色阶。\n"
            "仅结构柔性体量程 / 仅线缆与拉索量程：分别屏蔽另一类构件以突出组内梯度。\n"
            "指定单个构件：色标按所选柔性体或线缆的真实物理量程定标，其余以中性灰显示。"));
        foldSettings->addRow(m_cmbFlexScope);
        connect(m_cmbFlexScope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            m_flexBuiltForResult = nullptr;
            m_flexStatsContourRef = -999;
            populateFlexContourCombo(m_cmbFlexContourRef->property("mxLocalAvailable").toBool(),flexContourQuantity());
            renderCurrentFrame();
        });

        m_lblFlexPeakInfo = new QLabel();
        m_lblFlexPeakInfo->setObjectName(QStringLiteral("motionFlexPeakSummary"));
        m_lblFlexPeakInfo->setWordWrap(false);
        m_lblFlexPeakInfo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblFlexPeakInfo->setStyleSheet(QStringLiteral(
            "QLabel { color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex()));
        m_lblFlexPeakInfo->hide();
        foldSettings->addRow(m_lblFlexPeakInfo);

        m_btnJumpFlexPeak = new QPushButton(QStringLiteral("定位极值帧"));
        m_btnJumpFlexPeak->setObjectName(QStringLiteral("motionJumpFlexPeakBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnJumpFlexPeak);
        m_btnJumpFlexPeak->setToolTip(QStringLiteral("将时间轴和云图定位到当前物理量的极值帧。"));
        m_btnJumpFlexPeak->hide();
        foldSettings->addRow(m_btnJumpFlexPeak);
        connect(m_btnJumpFlexPeak, &QPushButton::clicked, this, &mMotionAnimationPanel::jumpToPeakFlexFrame);
#ifndef MX_MOTION_OCC_COMPAT
        m_cableReview=new MxMotionExt::CableReviewPanel(foldSettings,[this](double t,const MotionOcc::RigidResult* expected) {
            refreshLiveResultPointer();
            if (!m_motionResultData || m_motionResultData->m_frames.empty() || !getCVM || !getCVM->getModelData()) return;
            const auto* rec=MxMotionExt::MotionModelStore::instance().findRecord(getCVM->getModelData()->getModelDataID());
            if (!rec || !rec->solvedResults.count(m_id) || rec->solvedResults.at(m_id).get()!=expected) return;
            onPauseClicked();
            setCurrentTime(t);
        });
        using CableStudy=MxMotionExt::MotionCableStudyPanel;
        auto* cableStudy=new FoldSection("线缆检查",this,QColor(),false);
        m_mainLayout->addWidget(cableStudy);
        using Edit=MxFunctions::mCalcLineEdit;
        auto* gapLimit=new Edit("0",Edit::CalcMode::Standard,cableStudy);
        MxMotionExt::setMotionQuantityUnit(gapLimit,"mm");
        m_cableReview->bindStudy(new CableStudy(cableStudy,gapLimit,
            [this]() -> CableStudy::View {
                if (!getCVM || !getCVM->getModelData()) return {};
                const auto* record=MxMotionExt::MotionModelStore::instance().findRecord(getCVM->getModelData()->getModelDataID());
                if (!record || !record->solvedResults.count(m_id)) return {};
                const auto input=record->solvedInputs.find(m_id);
                const auto* prepared=input==record->solvedInputs.end()?nullptr:input->second.get();
                return {record->solvedResults.at(m_id).get(),prepared?&prepared->document:&record->extDoc,
                        prepared && prepared->geometry?prepared->geometry->cableParts:nullptr,prepared};
            },[this](double t) {onPauseClicked();setCurrentTime(t);},
            [this,openedByCable=false](const MxMotionExt::CableHistory* lines) mutable {
                auto* dock=MechMainWindow::mDockLayoutManager::getInstance()->GetDock("Curve");
                if (!lines) {
                    if (m_id<0 || !mMotionCurvePanel::displayScenarioCurves(m_id))
                        mCurveWindow::getInstance()->clearAllPlot();
                    else updateCurveMarker(m_currentAnimTime);
                    // 仅收起本次查看临时打开的曲线窗，保留用户原有的布局。
                    if (openedByCable && dock) dock->toggleView(false);
                    openedByCable=false;
                    return true;
                }
                const bool wasClosed=!dock || dock->isClosed();
                if (!mMotionCurvePanel::displayCableHistory(*lines)) return false;
                openedByCable=openedByCable || wasClosed;
                connectCurvePlotSignal();
                updateCurveMarker(m_currentAnimTime);
                return true;
            }));
        auto* extraLength=new Edit("10",Edit::CalcMode::Standard,cableStudy);
        MxMotionExt::setMotionQuantityUnit(extraLength,"mm");
        m_cableReview->bindOptimization(extraLength,[this](const QJsonObject& before,const QJsonObject& after){
            auto* model=getCVM?getCVM->getModelData():nullptr;
            if (!model) return false;
            auto& record=MxMotionExt::MotionModelStore::instance().ensure(model->getModelDataID());
            const auto entry=record.solvedInputs.find(m_id);
            if (entry==record.solvedInputs.end() || !entry->second) return false;
            MxMotionExt::syncRecordToDocument(model,record);
            auto next=record.extDoc;
            if (MxMotionExt::trialSourceKey(entry->second->document,m_id)!=MxMotionExt::trialSourceKey(next,m_id) ||
                !MotionOcc::CableArchStudy::replace(next,before,after)) return false;
            onPauseClicked();
            MxMotionExt::commitTrialEdit(model,next,"优化线缆余量");
            return true;
        },[]{
            const auto* plot=mCurveWindow::getInstance()->getPlotView();
            return plot && plot->isVisible();
        });
        m_cableReview->bindContour(m_cmbFlexContourRef,nullptr,[this](int id){MxMotionExt::fitMotionRange(m_id,id);});
        m_cableReview->onDeselect([this]{setCurrentTime(m_currentAnimTime);});
#endif

        m_mainLayout->addWidget(foldSettings);

        // 3.2 图像与动画输出（支持高清 PNG/JPG/PDF 截图与无外部依赖 MP4/GIF/AVI/序列帧动画视频输出）
        FoldSection* foldExportMedia = new FoldSection("图像与动画输出", this);
        auto* mediaRow = new QWidget(foldExportMedia);
        mediaRow->setMinimumWidth(0);
        mediaRow->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* mediaLay = new QHBoxLayout(mediaRow);
        mediaLay->setContentsMargins(0, 0, 0, 0);
        mediaLay->setSpacing(4);
        m_btnExportImage = new QPushButton(QStringLiteral("导出图片"), mediaRow);
        m_btnExportImage->setObjectName(QStringLiteral("motionExportViewportImageBtn"));
        m_btnExportAnim = new QPushButton(QStringLiteral("导出动画"), mediaRow);
        m_btnExportAnim->setObjectName(QStringLiteral("motionExportAnimationVideoBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnExportImage);
        MxMotionExt::styleMotionPrimaryButton(m_btnExportAnim);
        for (QPushButton* b : { m_btnExportImage, m_btnExportAnim })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(46);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            mediaLay->addWidget(b, 1);
        }
        m_btnExportImage->setToolTip(QStringLiteral("将当前三维视口（含变形/动应力云图及色标图例）导出为高清 PNG、JPG、BMP 或 PDF 图片"));
        m_btnExportAnim->setToolTip(QStringLiteral("将运动回放与动态应力云图编码输出为高性能 MP4 (H.264)、GIF 动图、无损 AVI 或 PNG 序列帧"));
        m_btnExportAnim->setEnabled(false);
        foldExportMedia->addRow(mediaRow);
        m_mainLayout->addWidget(foldExportMedia);

        connect(m_btnExportImage, &QPushButton::clicked, this, &mMotionAnimationPanel::onExportImageClicked);
        connect(m_btnExportAnim, &QPushButton::clicked, this, &mMotionAnimationPanel::onExportAnimationClicked);

        // 3.5 曲线联动（曲线面板负责配置画哪些曲线，这里负责动画与曲线的联动）
        FoldSection* foldCurveLink = new FoldSection("曲线联动", this);

        m_chkFollowCurveMark = new QCheckBox("曲线上跟随动画帧标记");
        m_chkFollowCurveMark->setChecked(true);
        foldCurveLink->addRow(m_chkFollowCurveMark);

        m_chkClickJump = new QCheckBox("点击曲线跳转动画帧");
        m_chkClickJump->setChecked(true);
        foldCurveLink->addRow(m_chkClickJump);

        m_mainLayout->addWidget(foldCurveLink);

        connect(m_chkFollowCurveMark, &QCheckBox::toggled, this, [this](bool on) {
            if (!on)
                removeCurveMarker();
        });

        // 4. 标记点轨迹追踪
        m_foldMarkerTrace = new FoldSection("标记点追踪", this);
        m_btnClearMarkerTraces = new QPushButton("清除追踪");
        MxMotionExt::styleMotionSecondaryButton(m_btnClearMarkerTraces);
        m_foldMarkerTrace->addRow(m_btnClearMarkerTraces);
        auto* geometry = new QPushButton(QStringLiteral("测点轨迹…"), m_foldMarkerTrace);
        MxMotionExt::styleMotionSecondaryButton(geometry);
        geometry->setToolTip(QStringLiteral("选择测点、参考系和时间区间，创建并导出轨迹。"));
        m_foldMarkerTrace->addRow(geometry);
        connect(geometry, &QPushButton::clicked, this, [this] {
            MxMotionExt::openAdvanced("geometry",window());
        });
        m_mainLayout->addWidget(m_foldMarkerTrace);

        connect(m_btnClearMarkerTraces, &QPushButton::clicked, this, [this]() {
            if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
                return;

            auto scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario).getData(m_id);
            if (!scenario)
                return;

            scenario->clearTrackedMarkers();
            refreshMarkerTraceList();
            rebuildMarkerTraces();
        });

        m_mainLayout->addStretch();

        connect(m_btnPlay, &QPushButton::clicked, this, &mMotionAnimationPanel::onPlayClicked);
        connect(m_btnPause, &QPushButton::clicked, this, &mMotionAnimationPanel::onPauseClicked);
        connect(m_btnStop, &QPushButton::clicked, this, &mMotionAnimationPanel::onStopClicked);

        connect(m_sliderTimeline, &QSlider::sliderPressed, this, &mMotionAnimationPanel::onPauseClicked);
        connect(m_sliderTimeline, &QSlider::valueChanged, this, &mMotionAnimationPanel::onSliderMoved);

        connect(m_playTimer, &QTimer::timeout, this, &mMotionAnimationPanel::onTimerTick);

        // 速度切换：下拉预设选择与自定义倍率输入均实时生效（播放中平滑切速不重置进度）
        connect(m_cmbPlaySpeed, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
            if (!m_cmbPlaySpeed || index < 0 || index >= m_cmbPlaySpeed->count())
                return;
            const QVariant v = m_cmbPlaySpeed->itemData(index);
            if (v.isValid())
                setPlaySpeedMultiplier(v.toDouble());
            else
                applyPlaySpeedText(m_cmbPlaySpeed->itemText(index));
        });
        if (QLineEdit* speedEdit = m_cmbPlaySpeed->lineEdit()) {
            connect(speedEdit, &QLineEdit::editingFinished, this, [this]() {
                if (m_cmbPlaySpeed)
                    applyPlaySpeedText(m_cmbPlaySpeed->currentText());
            });
            connect(speedEdit, &QLineEdit::returnPressed, this, [this]() {
                if (m_cmbPlaySpeed) {
                    applyPlaySpeedText(m_cmbPlaySpeed->currentText());
                    if (QLineEdit* ed = m_cmbPlaySpeed->lineEdit())
                        ed->selectAll();
                }
            });
        }

        // 动画面板处于打开状态时若用户触发重求解（attachResult 会 delete 旧 mMotionResultData），
        // 必须在信号返回第一时间刷新结果指针与时间轴，彻底杜绝后续定时器/滑块/完成弹窗期间悬垂指针闪退。
        connect(MxMotionExt::MotionWorkbenchSignals::instance(),
            &MxMotionExt::MotionWorkbenchSignals::solveFinishedSig,
            this,
            [this](int scenId, bool ok) {
                if (!isEditing() || scenId != m_id)
                    return;
                onPauseClicked();
                if (ok) {
                    m_preserveQuantityOnReload = true;
                    editAnimationPanel(m_id);
                    m_preserveQuantityOnReload = false;
                } else {
                    refreshLiveResultPointer();
                }
            });
    }

    mMotionAnimationPanel::~mMotionAnimationPanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }

    }

    void mMotionAnimationPanel::populateFlexContourCombo(bool allowLocal, int preferredQuantityCode)
    {
        if (!m_cmbFlexContourRef)
            return;
        const QSignalBlocker block(m_cmbFlexContourRef);
        m_cmbFlexContourRef->setProperty("mxLocalAvailable",allowLocal);
        using Qty=MxMotionExt::FlexDynamicQuantity;
        const int scope=(m_cmbFlexScope && m_cmbFlexScope->currentData().isValid())
            ?m_cmbFlexScope->currentData().toInt():-1;
        bool hasStructure=false,hasCable=false,hasStress=false,onlyRopes=true;
        if (m_motionResultData) {
            for (const auto& fb:m_motionResultData->m_flexBodies) {
                if (!inContourScope(scope,fb.m_bodyId)) continue;
                if (fb.m_bodyId>-10000) {
                    hasStructure=true;
                } else {
                    hasCable=true;
                    if (cableHasStress(fb)) {
                        hasStress=true;
                        onlyRopes=onlyRopes && fb.m_bodyId<=-20000;
                    }
                }
            }
        }
        const bool cablesOnly=hasCable && !hasStructure;
        m_cmbFlexContourRef->setProperty("mxNominalOnly",cablesOnly && onlyRopes && hasStress);
        m_cmbFlexContourRef->clear();
        const auto add=[&](Qty qty) {
            const int idx=m_cmbFlexContourRef->count();
            const QString label=qty==Qty::VonMisesStress && cablesOnly && onlyRopes?
                QStringLiteral("名义拉应力 (MPa)"):MxMotionExt::flexQuantityComboLabel(qty);
            m_cmbFlexContourRef->addItem(label,static_cast<int>(qty));
            m_cmbFlexContourRef->setItemData(idx,label,Qt::ToolTipRole);
        };
        add(Qty::DisplacementTotal);
        if (hasCable) {
            for (const auto field:{Qty::CableBendUse,Qty::CableCurvature,Qty::CableBending,Qty::CableTorsion,
                                       Qty::CableNormalStrain,Qty::CableNormalStress}) {
                if (std::any_of(m_cableFields.begin(),m_cableFields.end(),[&](const auto& item) {
                    return inContourScope(scope,item.first) && item.second.supports(int(field));
                })) add(field);
            }
        }
        if (cablesOnly) {
            if (hasStress) add(Qty::VonMisesStress);
        } else {
            add(Qty::DisplacementElastic);
            if (allowLocal) add(Qty::DisplacementLocal);
            for (const auto qty:MxMotionExt::allStressAndStrainQuantities()) add(qty);
        }
        const int idx=m_cmbFlexContourRef->findData(preferredQuantityCode);
        m_cmbFlexContourRef->setCurrentIndex(idx>=0?idx:(hasCable?0:1));
        m_cmbFlexContourRef->setToolTip(hasCable?
            QStringLiteral("弯曲利用率为曲率乘半径下限，100% 以上按色标上限显示。相邻单元共用截面取较大值。灰色部件不参与统计。"):
            QStringLiteral("选择位移、应力或应变分量。仅显示可以计算的物理量。"));
    }

    MxMotionExt::FlexDynamicQuantity mMotionAnimationPanel::selectedFlexQuantity() const
    {
        if (!m_cmbFlexContourRef || !m_cmbFlexContourRef->currentData().isValid())
            return MxMotionExt::FlexDynamicQuantity::DisplacementElastic;
        return static_cast<MxMotionExt::FlexDynamicQuantity>(m_cmbFlexContourRef->currentData().toInt());
    }

    void mMotionAnimationPanel::setFlexContourQuantity(int quantityCode)
    {
        if (!m_cmbFlexContourRef)
            return;
        const int idx = m_cmbFlexContourRef->findData(quantityCode);
        if (idx >= 0 && idx != m_cmbFlexContourRef->currentIndex())
        {
            m_cmbFlexContourRef->setCurrentIndex(idx);
        }
        else if (idx >= 0)
        {
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            m_flexStatsContourRef = -999;
            renderCurrentFrame();
        }
    }

    int mMotionAnimationPanel::flexContourQuantity() const
    {
        return static_cast<int>(selectedFlexQuantity());
    }

    void mMotionAnimationPanel::jumpToPeakFlexFrame()
    {
        refreshLiveResultPointer();
        if (!m_motionResultData || m_motionResultData->m_frames.empty() || m_flexGlobalPeakFrame<0)
            return;
        onPauseClicked();
        setCurrentTime(m_flexGlobalPeakTime);
    }

    void mMotionAnimationPanel::editStressContourPanel(int id)
    {
        editAnimationPanel(id);
        const int stress=static_cast<int>(MxMotionExt::FlexDynamicQuantity::VonMisesStress);
        if (m_cmbFlexContourRef && m_cmbFlexContourRef->findData(stress)<0) {
            QToolTip::showText(m_cmbFlexContourRef->mapToGlobal(m_cmbFlexContourRef->rect().bottomLeft()),
                QStringLiteral("该范围没有截面应力。拉索请填写承载面积后重算。"),m_cmbFlexContourRef);
            return;
        }
        setFlexContourQuantity(stress);
        if (m_motionResultData && !m_motionResultData->m_frames.empty() && m_flexGlobalPeakFrame > 0)
        {
            const double t0 = m_motionResultData->m_frames.front().m_time;
            if (std::abs(m_currentAnimTime - t0) <= 1e-9)
                setCurrentTime(m_flexGlobalPeakTime);
        }
    }

    void mMotionAnimationPanel::updateFlexPeakSummaryLabel()
    {
        if (!m_lblFlexPeakInfo || !m_btnJumpFlexPeak)
            return;
        const bool hasFlex = (m_motionResultData && !m_motionResultData->m_flexBodies.isEmpty());
        if (m_playSettings && m_flexRowsVisible != int(hasFlex)) {
            m_flexRowsVisible = int(hasFlex);
            for (auto* row : QList<QWidget*>{m_chkFlexAdaptiveScale, m_cmbFlexContourRef,
                                              m_cmbFlexScope, m_lblFlexPeakInfo, m_btnJumpFlexPeak})
                m_playSettings->setRowVisible(row,hasFlex && (row!=m_cmbFlexScope || m_motionResultData->m_flexBodies.size()>1));
            m_playSettings->refreshLayout();
        }
        m_lblFlexPeakInfo->setVisible(hasFlex);
        m_btnJumpFlexPeak->setVisible(hasFlex);
        m_btnJumpFlexPeak->setEnabled(hasFlex && m_motionResultData->getFrameCount() > 0);
        if (!hasFlex)
            return;

        if (m_flexGlobalPeakFrame<0) {
            m_lblFlexPeakInfo->setText(QStringLiteral("所选范围无此结果"));
            m_lblFlexPeakInfo->setToolTip(QStringLiteral("请切换物理量或色标范围。未计算的结果不参与极值统计。"));
            m_btnJumpFlexPeak->setEnabled(false);
            return;
        }
        const auto qty = selectedFlexQuantity();
        if (m_chkFlexAdaptiveScale)
            m_chkFlexAdaptiveScale->setEnabled(qty!=MxMotionExt::FlexDynamicQuantity::CableBendUse);
        const QString unit = MxMotionExt::flexQuantityUnit(qty);
        const QString unitText = (unit == QLatin1String("-")) ? QString() : (QStringLiteral(" ") + unit);
        const QString valStr = QString::number(m_flexGlobalPeakValue, 'g', 7);

        QString text = QStringLiteral("极值: %1%2 @ %3 s")
            .arg(valStr, unitText)
            .arg(animationSeconds(m_flexGlobalPeakTime));
        if (MxMotionExt::isStressOrStrainQuantity(qty) && m_flexGlobalHotspotNode > 0)
        {
            text += QStringLiteral("\n热点节点 %1").arg(m_flexGlobalHotspotNode);
            if (m_flexDominantModeNum > 0)
            {
                text += QStringLiteral(" · 第 %1 阶 (%2%)")
                    .arg(m_flexDominantModeNum)
                    .arg(m_flexDominantModePct, 0, 'f', 1);
            }
        }
        m_lblFlexPeakInfo->setText(text);
        m_lblFlexPeakInfo->setToolTip(text);
    }

    void mMotionAnimationPanel::editAnimationPanel(int id)
    {
        if (m_activeAnimViewport && m_activeAnimViewport != getCVM) {
            onPauseClicked();
            resetBodyTransformsToIdentity();
#ifndef MX_MOTION_OCC_COMPAT
            if (m_activeAnimViewport->getPreRenderWidget()) {
                endCablePlayback(m_activeAnimViewport.data());
                if (auto* flexRend = m_activeAnimViewport->getPreRenderWidget()->getPreRender()->getFlexBodyRender())
                    flexRend->clear();
                restoreFlexReplacedParts();
                hideFlexDeformLegend();
                m_flexBuiltForResult = nullptr;
                m_flexStatsResult = nullptr;
                m_flexStatsFrameCount = -1;
                m_flexStatsTotalTime = -1.0;
                m_flexStatsContourRef = -1;
                m_flexMinElastic.clear();
                m_flexMaxElastic.clear();
                m_flexStressBases.clear();
                m_flexFreeModes.clear();
                m_flexNodeWeights.clear();
                m_flexLegendShownMin = 0.0;
                m_flexLegendShownMax = -1.0;
                m_activeAnimViewport->getPreRenderWidget()->updatePaint();
            }
#endif
        }
        m_activeAnimViewport = getCVM;
        setEditing(true);
        m_id = id;
        m_flexRowsVisible=-1;
#ifndef MX_MOTION_OCC_COMPAT
        auto* previous=findChild<QObject*>("mxMotionLegendFit",Qt::FindDirectChildrenOnly);
        auto* fit=previous?static_cast<LegendFit*>(previous):new LegendFit(this);
        fit->watch(getCVM?getCVM->getPreRenderWidget():nullptr,[this] {
            if (isEditing() && m_flexBuiltForResult && m_activeAnimViewport && m_activeAnimViewport==getCVM)
                renderCurrentFrame();
        });
        if (m_cableReview) m_cableReview->clear();
#endif
        // 1. 从管理器中获取该方案的 Result 数据
        refreshLiveResultPointer();

#ifndef MX_MOTION_OCC_COMPAT
        // 只有所有柔体帧都保存了 MNF 浮动参考系和节点坐标时，才可比较同一口径的局部场（采样首尾帧即可 O(1) 判定，免 5600 帧遍历）。
        const auto validPose = [](const QVector<double>& p) {
            if (p.size() < 7 || !std::all_of(p.cbegin(), p.cbegin() + 7, [](double x) { return std::isfinite(x); }))
                return false;
            return Eigen::Quaterniond(p[3], p[4], p[5], p[6]).squaredNorm() > 1e-24;
        };
        const bool allowLocal = m_motionResultData && !m_motionResultData->m_flexBodies.isEmpty() &&
            std::all_of(m_motionResultData->m_flexBodies.cbegin(), m_motionResultData->m_flexBodies.cend(),
                [&](const auto& b) {
                    return b.m_nInterfaces == 0 && !b.m_nodeX0.isEmpty() && b.m_nodeX0.size() % 3 == 0 &&
                        validPose(b.m_interfacePose0) && !b.m_frames.isEmpty() &&
                        validPose(b.m_frames.front().m_interfacePose) &&
                        b.m_frames.front().m_nodePositions.size() == b.m_nodeX0.size() &&
                        validPose(b.m_frames.back().m_interfacePose) &&
                        b.m_frames.back().m_nodePositions.size() == b.m_nodeX0.size();
                });
        const int preferredQty = m_preserveQuantityOnReload
            ? flexContourQuantity()
            : static_cast<int>(MxMotionExt::FlexDynamicQuantity::DisplacementElastic);
        if (m_cmbFlexScope) {
            const int prevScope = m_cmbFlexScope->currentData().isValid() ? m_cmbFlexScope->currentData().toInt() : -1;
            QSignalBlocker blockScope(m_cmbFlexScope);
            m_cmbFlexScope->clear();
            m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: 全部柔体统一量程"), -1);
            const bool hasMultiFlex = (m_motionResultData && m_motionResultData->m_flexBodies.size() > 1);
            if (hasMultiFlex) {
                m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: 各柔体独立归一化"), -2);
                bool hasStructFlex = false;
                bool hasCableFlex = false;
                for (const auto& fb : m_motionResultData->m_flexBodies) {
                    if (fb.m_bodyId <= -10000)
                        hasCableFlex = true;
                    else
                        hasStructFlex = true;
                }
                if (hasStructFlex && hasCableFlex) {
                    m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: 仅结构柔性体量程"), -3);
                    m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: 仅线缆与拉索量程"), -4);
                }
                MechMotionData::mMotionBodyManager* bodyMgrPtr = nullptr;
                if (getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData())) {
                    bodyMgrPtr = &MxMotionExt::mxMotionModel(getCVM->getModelData())
                        ->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
                }
                for (const auto& fb : m_motionResultData->m_flexBodies) {
                    QString label = fb.m_name.trimmed();
                    if (label.isEmpty() && bodyMgrPtr) {
                        if (auto* b = bodyMgrPtr->getData(fb.m_bodyId))
                            label = b->getName().trimmed();
                    }
                    if (label.isEmpty())
                        label = QString::fromUtf8("运动体 %1").arg(fb.m_bodyId);
                    const int itemIdx = m_cmbFlexScope->count();
                    m_cmbFlexScope->addItem(QString::fromUtf8("色标范围: %1").arg(label), fb.m_bodyId);
                    m_cmbFlexScope->setItemData(itemIdx, label, Qt::ToolTipRole);
                }
            }
            const int restoreIdx = m_cmbFlexScope->findData(prevScope);
            m_cmbFlexScope->setCurrentIndex(restoreIdx >= 0 ? restoreIdx : 0);
            m_cmbFlexScope->setEnabled(hasMultiFlex);
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
        }
        m_cableFields.clear();
        if (m_motionResultData && getCVM && getCVM->getModelData()) {
            const int model=getCVM->getModelData()->getModelDataID();
            const auto* record=MxMotionExt::MotionModelStore::instance().findRecord(model);
            const auto* run=record && record->solvedResults.count(m_id)?record->solvedResults.at(m_id).get():nullptr;
            if (run) for (const auto& fb:m_motionResultData->m_flexBodies) {
                if (fb.m_bodyId>-10000 || fb.m_bodyId<=-20000) continue;
                auto c=MotionOcc::CableField::buildContour(*run,fb.m_bodyId,fb.m_nodeX0.size()/3,fb.m_frames.size());
                if (c.elements) m_cableFields.emplace(fb.m_bodyId,std::move(c));
            }
        }
        const bool anyCable=m_motionResultData && std::any_of(m_motionResultData->m_flexBodies.cbegin(),
            m_motionResultData->m_flexBodies.cend(),[](const auto& fb){return fb.m_bodyId<=-10000;});
        populateFlexContourCombo(allowLocal,anyCable && !m_preserveQuantityOnReload?
            static_cast<int>(MxMotionExt::FlexDynamicQuantity::DisplacementTotal):preferredQty);
        updateFlexPeakSummaryLabel();
#endif
        // 重置播放状态相关字段，确保下次进入从第 0 帧暂停态开始
        m_currentFrameIndex = 0;
        m_currentAnimTime = 0.0;
        m_isPlaying = false;
        const bool playable = canPlayResult(m_motionResultData);
        m_btnPlay->setEnabled(playable);
        if(auto* fitMotion=findChild<QPushButton*>("mxFitMotion"))fitMotion->setEnabled(playable);
        m_btnPause->setEnabled(false);
        m_cmbPlaySpeed->setEnabled(playable);
        m_chkLoop->setEnabled(playable);
        if (m_btnExportAnim)
            m_btnExportAnim->setEnabled(playable);
        if (m_playTimer && m_playTimer->isActive()) {
            m_playTimer->stop();
        }
        if(m_frameLocator)m_frameLocator->refresh();
        m_lblTimeInfo->setText("时间: 0.000 s / 0.000 s");

        // 【模拟数据加载成功】
        if (m_motionResultData && m_motionResultData->getFrameCount() > 0) {
            // 与拖动进度条到索引 0、点击停止保持一致：使用第一帧的实际时间
            m_currentAnimTime = m_motionResultData->m_frames.front().m_time;
            m_sliderTimeline->setEnabled(playable);
            m_sliderTimeline->setMaximum(m_motionResultData->getFrameCount() - 1);
            m_sliderTimeline->setValue(0);

            refreshMarkerTraceList();
            rebuildMarkerTraces();
            renderCurrentFrame(); // 先把第0帧的画面刷出来静止显示

            // 打开动画即按方案曲线配置刷新曲线窗显示，并接管曲线联动
            mMotionCurvePanel::displayScenarioCurves(m_id);
            connectCurvePlotSignal();
            updateCurveMarker(m_currentAnimTime);
        }
        else {
            m_sliderTimeline->setEnabled(false);
            m_sliderTimeline->setValue(0);
            m_sliderTimeline->setMaximum(0);
            refreshMarkerTraceList();
            clearMarkerTraces();

            disconnectCurvePlotSignal();
            removeCurveMarker();
        }
    }

    MechMotionData::mMotionResultData* mMotionAnimationPanel::refreshLiveResultPointer()
    {
        MechMotionData::mMotionResultData* liveResult = nullptr;
        if (m_id >= 0 && getCVM && getCVM->getModelData())
        {
            auto* scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())
                ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
                .getData(m_id);
            if (scenario && scenario->hasResult())
                liveResult = scenario->getResult();
        }
        if (m_motionResultData != liveResult)
        {
            m_motionResultData = liveResult;
            if (m_flexBuiltForResult && m_flexBuiltForResult != liveResult)
                m_flexBuiltForResult = nullptr;
            if (m_flexStatsResult && m_flexStatsResult != liveResult)
            {
                m_flexStatsResult = nullptr;
                m_flexStatsFrameCount = -1;
                m_flexStatsTotalTime = -1.0;
                m_flexStatsContourRef = -1;
                m_flexMinElastic.clear();
                m_flexMaxElastic.clear();
                m_flexStressBases.clear();
                m_flexFreeModes.clear();
                m_flexNodeWeights.clear();
            }
        }
        return m_motionResultData;
    }

    //方案（及其结果对象）即将被删除：置空结果指针防悬垂（方案删除连带 delete 结果）
    void mMotionAnimationPanel::onScenarioDataAboutToBeDestroyed(int id)
    {
        Q_UNUSED(id);  //编辑会话与方案一一对应，方案删除即整体失效
        m_isPlaying = false;
        if (m_playTimer)
            m_playTimer->stop();
        m_motionResultData = nullptr;
        m_flexBuiltForResult = nullptr;
        m_flexStatsResult = nullptr;
        m_flexStatsFrameCount = -1;
        m_flexStatsTotalTime = -1.0;
        m_flexStatsContourRef = -1;
        m_flexMinElastic.clear();
        m_flexMaxElastic.clear();
        m_flexStressBases.clear();
        m_flexFreeModes.clear();
        m_flexNodeWeights.clear();
    }

    void mMotionAnimationPanel::uneditAnimationPanel()
    {
        if (!isEditing())
            return;
#ifndef MX_MOTION_OCC_COMPAT
        if (auto* fit=findChild<QObject*>("mxMotionLegendFit",Qt::FindDirectChildrenOnly))
            static_cast<LegendFit*>(fit)->watch(nullptr,{});
        if (m_cableReview) m_cableReview->clear();
#endif
        setEditing(false);
        // 停止定时器并复位滑块状态（切出面板时不再空跑一帧 renderCurrentFrame，避免重刷 200+ 体与柔体云图后又立刻清空）
        onPauseClicked();
        m_currentFrameIndex = 0;
        m_currentAnimTime = 0.0;
        {
            const QSignalBlocker blocker(m_sliderTimeline);
            m_sliderTimeline->setValue(0);
        }

        // 退出面板时必须把所有运动体渲染矩阵重置为单位矩阵，恢复模型初始位姿
        resetBodyTransformsToIdentity();
#ifndef MX_MOTION_OCC_COMPAT
        //【刚柔耦合】恢复被柔体替换部件的显隐原状，收掉变形云图图例与柔体网格；保留 m_flexMaxElastic/m_flexNodeWeights 缓存供再次切回复用
        MechPreData::mViewportModel* targetVm = m_activeAnimViewport ? m_activeAnimViewport.data() : getCVM;
        if (targetVm && targetVm->getPreRenderWidget()) {
            endCablePlayback(targetVm);
            if (auto* flexRend = targetVm->getPreRenderWidget()->getPreRender()->getFlexBodyRender())
                flexRend->clear();
            restoreFlexReplacedParts();
            hideFlexDeformLegend();
            m_flexBuiltForResult = nullptr;
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            targetVm->getPreRenderWidget()->updatePaint();
        }
#endif
        clearMarkerTraces();
        m_activeAnimViewport = nullptr;

        m_id = -1;
        m_motionResultData = nullptr;
        m_sliderTimeline->setEnabled(false);

        // 退出动画即解除曲线联动
        disconnectCurvePlotSignal();
        removeCurveMarker();
    }

    void mMotionAnimationPanel::connectSig()
    {
        disconnectSig();
        if (!getCVM || !getCVM->getPreRenderWidget())
        {
            return;
        }

        conn_geo = connect(getCVM->getPreRenderWidget()->getSelectionContainer(), &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionAnimationPanel::slot_finishedPick);
    }

    void mMotionAnimationPanel::disconnectSig()
    {
        if (conn_geo)
            disconnect(conn_geo);
    }

    void mMotionAnimationPanel::slot_finishedPick()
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

    void mMotionAnimationPanel::slot_subWindowActivated(QMdiSubWindow* subWindow)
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

    // ==================== 播放控制逻辑 ====================

    bool mMotionAnimationPanel::setPlaySpeedMultiplier(double speed)
    {
        if (!std::isfinite(speed) || speed <= 0.0)
            return false;
        m_playSpeedMultiplier = qBound(kMinPlaySpeed, speed, kMaxPlaySpeed);
        if (m_cmbPlaySpeed) {
            const QSignalBlocker block(m_cmbPlaySpeed);
            int matchedIdx = -1;
            for (int i = 0; i < m_cmbPlaySpeed->count(); ++i) {
                const QVariant v = m_cmbPlaySpeed->itemData(i);
                if (v.isValid() && std::abs(v.toDouble() - m_playSpeedMultiplier) <= 1e-9 * std::max(1.0, m_playSpeedMultiplier)) {
                    matchedIdx = i;
                    break;
                }
            }
            if (matchedIdx >= 0) {
                m_cmbPlaySpeed->setCurrentIndex(matchedIdx);
            }
            m_cmbPlaySpeed->setEditText(formatPlaySpeedText(m_playSpeedMultiplier));
        }
        if (m_isPlaying) {
            m_lastUpdateTime = QDateTime::currentMSecsSinceEpoch();
        }
        return true;
    }

    bool mMotionAnimationPanel::applyPlaySpeedText(const QString& rawText)
    {
        double parsed = m_playSpeedMultiplier;
        if (parsePlaySpeedText(rawText, parsed)) {
            return setPlaySpeedMultiplier(parsed);
        }
        // 非法输入自动回退为当前有效倍速显示，避免影响回放
        if (m_cmbPlaySpeed) {
            const QSignalBlocker block(m_cmbPlaySpeed);
            m_cmbPlaySpeed->setEditText(formatPlaySpeedText(m_playSpeedMultiplier));
        }
        return false;
    }

    void mMotionAnimationPanel::onPlayClicked()
    {
        refreshLiveResultPointer();
        if (!canPlayResult(m_motionResultData)) return;
        if (m_cmbPlaySpeed) {
            applyPlaySpeedText(m_cmbPlaySpeed->currentText());
        }

        double totalTime = m_motionResultData->getTotalTime();
        if (m_currentAnimTime >= totalTime) {
            // 与停止/进入面板保持一致：从第一帧实际时间开始
            m_currentAnimTime = m_motionResultData->m_frames.front().m_time;
        }

        m_isPlaying = true;
        m_btnPlay->setEnabled(false);
        m_btnPause->setEnabled(true);

        // 固定约60fps刷新，实际推进量在onTimerTick中用dt*speedMult计算
        m_lastUpdateTime = QDateTime::currentMSecsSinceEpoch();
        m_playTimer->start(16);
    }

    void mMotionAnimationPanel::onPauseClicked()
    {
        refreshLiveResultPointer();
        m_isPlaying = false;
        m_playTimer->stop();
        m_btnPlay->setEnabled(canPlayResult(m_motionResultData));
        m_btnPause->setEnabled(false);
    }


    void mMotionAnimationPanel::onStopClicked()
    {
        onPauseClicked();

        // 点击停止按钮回到第一帧（与拖动进度条到索引 0 保持一致：使用第一帧实际时间）
        m_currentFrameIndex = 0;
        if (m_motionResultData && !m_motionResultData->m_frames.empty()) {
            m_currentAnimTime = m_motionResultData->m_frames.front().m_time;
        }
        else {
            m_currentAnimTime = 0.0;
        }
        const QSignalBlocker blocker(m_sliderTimeline);
        m_sliderTimeline->setValue(0);
        renderCurrentFrame();
        // 停止后标记线与时间轴一起回到第一帧
        updateCurveMarker(m_currentAnimTime);
    }

    void mMotionAnimationPanel::onTimerTick()
    {
        refreshLiveResultPointer();
        if (!canPlayResult(m_motionResultData)) {
            onPauseClicked();
            return;
        }

        // 获取当前生效的速度倍率（支持预设及自定义正数倍率）
        const double speedMult = qBound(kMinPlaySpeed, m_playSpeedMultiplier, kMaxPlaySpeed);

        // 计算真实世界流逝时间
        qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
        double dt = (currentTime - m_lastUpdateTime) / 1000.0;
        m_lastUpdateTime = currentTime;

        // 推进动画时间
        m_currentAnimTime += dt * speedMult;

        double totalTime = m_motionResultData->getTotalTime();
        if (m_currentAnimTime >= totalTime) {
            if (m_chkLoop && m_chkLoop->isChecked()) {
                // 循环播放：回到第一帧实际时间，继续播放
                m_currentAnimTime = m_motionResultData->m_frames.front().m_time;
                m_currentFrameIndex = 0;
                m_lastUpdateTime = QDateTime::currentMSecsSinceEpoch();
                const QSignalBlocker blocker(m_sliderTimeline);
                m_sliderTimeline->setValue(0);
                updateCurveMarker(m_currentAnimTime);
                renderCurrentFrame();
                return;
            }
            else {
                // 自然播放结束保留末帧，便于核对终态。只有手动停止才回到首帧。
                onPauseClicked();
                setCurrentTime(totalTime);
                return;
            }
        }

        // 根据当前动画时间反推帧索引，用于更新滑块
        const auto& frames = m_motionResultData->m_frames;
        auto it = std::lower_bound(frames.begin(), frames.end(), m_currentAnimTime,
            [](const MechMotionData::mMotionFrame& f, double val) {
                return f.m_time < val;
            });
        // 数值面板与滑块取最近的输出帧，等距时取后一帧。视口仍按请求时刻插值。
        if(it!=frames.begin() && it!=frames.end() && m_currentAnimTime<.5*((it-1)->m_time+it->m_time))--it;
        m_currentFrameIndex = static_cast<int>(std::distance(frames.begin(), it));
        if (m_currentFrameIndex >= static_cast<int>(frames.size())) {
            m_currentFrameIndex = static_cast<int>(frames.size()) - 1;
        }

        // 阻塞进度条自身信号，防止触发 onSliderMoved
        const QSignalBlocker blocker(m_sliderTimeline);
        m_sliderTimeline->setValue(m_currentFrameIndex);
        updateCurveMarker(m_currentAnimTime);

        // 渲染当前时间点（含插值）
        renderCurrentFrame();
    }

    void mMotionAnimationPanel::onSliderMoved(int frameIndex)
    {
        refreshLiveResultPointer();
        if (!m_motionResultData || frameIndex < 0 || frameIndex >= m_motionResultData->getFrameCount()) return;

        // 将动画时间同步为该索引对应的物理帧时间
        m_currentAnimTime = m_motionResultData->m_frames[frameIndex].m_time;
        m_currentFrameIndex = frameIndex;
        updateCurveMarker(m_currentAnimTime);

        renderCurrentFrame();
    }

    int mMotionAnimationPanel::displayedFrameFor(int scenarioId) const
    {
        if (!m_activeAnimViewport || m_activeAnimViewport != getCVM || !m_motionResultData ||
            m_id != scenarioId || !m_activeAnimViewport->getModelData()) return -1;
        auto model = MxMotionExt::mxMotionModel(m_activeAnimViewport->getModelData());
        if (!model) return -1;
        auto* scenario = model->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
            .getData(scenarioId);
        if (!scenario || !scenario->hasResult() || scenario->getResult() != m_motionResultData)
            return -1;
        return m_currentFrameIndex >= 0 && m_currentFrameIndex < m_motionResultData->getFrameCount()
            ? m_currentFrameIndex : -1;
    }

    void mMotionAnimationPanel::setCurrentTime(double time)
    {
        refreshLiveResultPointer();
        if (!m_motionResultData || m_motionResultData->m_frames.empty()) return;

        m_currentAnimTime = qBound(m_motionResultData->m_frames.front().m_time, time,
            m_motionResultData->getTotalTime());

        // 与 onTimerTick 相同：按时间反推帧索引并同步滑块
        const auto& frames = m_motionResultData->m_frames;
        auto it = std::lower_bound(frames.begin(), frames.end(), m_currentAnimTime,
            [](const MechMotionData::mMotionFrame& f, double val) {
                return f.m_time < val;
            });
        // 数值面板与滑块取最近的输出帧，等距时取后一帧。视口仍按请求时刻插值。
        if(it!=frames.begin() && it!=frames.end() && m_currentAnimTime<.5*((it-1)->m_time+it->m_time))--it;
        m_currentFrameIndex = static_cast<int>(std::distance(frames.begin(), it));
        if (m_currentFrameIndex >= static_cast<int>(frames.size())) {
            m_currentFrameIndex = static_cast<int>(frames.size()) - 1;
        }

        const QSignalBlocker blocker(m_sliderTimeline);
        m_sliderTimeline->setValue(m_currentFrameIndex);

        renderCurrentFrame();
        updateCurveMarker(m_currentAnimTime);
    }

    void mMotionAnimationPanel::updateCurveMarker(double time)
    {
        if (!m_motionResultData || !m_chkFollowCurveMark || !m_chkFollowCurveMark->isChecked())
            return;

        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (!plotView) return;

        auto* line = plotView->getMarkerLine(kCurveMarkerName);
        if (!line) {
            plotView->addMarkerLine(kCurveMarkerName, PlotView::mPlotMarkerLine::Vertical, time);
        }
        else {
            line->setValue(time);
        }
    }

    void mMotionAnimationPanel::removeCurveMarker()
    {
        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (plotView && plotView->getMarkerLine(kCurveMarkerName)) {
            plotView->removeMarkerLine(kCurveMarkerName);
        }
    }

    void mMotionAnimationPanel::connectCurvePlotSignal()
    {
        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (!plotView) return;

        disconnectCurvePlotSignal();
        connect(plotView, &PlotView::mPlotView::signalTimeClicked, this, [this](double time) {
            if (m_chkClickJump && m_chkClickJump->isChecked() && m_motionResultData)
                setCurrentTime(time);
        });
    }

    void mMotionAnimationPanel::disconnectCurvePlotSignal()
    {
        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (!plotView) return;
        disconnect(plotView, &PlotView::mPlotView::signalTimeClicked, this, nullptr);
    }

    void mMotionAnimationPanel::resetBodyTransformsToIdentity()
    {
#ifdef MX_MOTION_OCC_COMPAT
        if (getCVM && getCVM->resetMotionDisplay)
            getCVM->resetMotionDisplay();
#else
        MechPreData::mViewportModel* targetVm = m_activeAnimViewport ? m_activeAnimViewport.data() : getCVM;
        if (!targetVm || !MxMotionExt::mxMotionModel(targetVm->getModelData()) || !targetVm->getPreRenderWidget())
            return;

        auto preRender = targetVm->getPreRenderWidget()->getPreRender();
        if (!preRender)
            return;

        if(auto* frame=MxMotionExt::MotionDisplayedPose::find(targetVm->getPreRenderWidget()))frame->matrices.clear();
        MxMotionExt::Trial::syncWheelLocations(targetVm->getPreRenderWidget());
        auto* symbolController = targetVm->getPreRenderWidget()->GetSymbolController();
        auto targetProxy = MxMotionExt::mxMotionModel(targetVm->getModelData());

        auto& bodyManager = targetProxy->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
        for (int bodyId : bodyManager.getAllIDs())
        {
            auto* body = bodyManager.getData(bodyId);
            if (!body)
                continue;

            for (int partId : targetProxy->getMapRelationManager().getMapRelation<std::set<int>>({ Physical_MotionBody, bodyId }, Physical_Part, MxFunctions::MapRelation_None))
            {
                preRender->setModelMat(partId, glm::mat4(1.0f));
            }
        }

        // 将动画过程中更新的弹簧符号也恢复为初始位姿下的显示
        if (symbolController)
        {
            auto& springManager = targetProxy->getManager<MechMotionData::mMotionSpringManager>(Physical_MotionSpring);
            for (int springId : springManager.getAllIDs())
            {
                MechMotionData::mMotionSpringBase* spring = springManager.getData(springId);
                if (!spring)
                    continue;

                SpringType springType = spring->getType();
                if (springType == SpringType::BodyPoint)
                {
                    auto* bpSpring = dynamic_cast<MechMotionData::mMotionBodyPointSpring*>(spring);
                    if (!bpSpring)
                        continue;

                    mMotionSpringPanel::createOrUpdateSpringSymbolByBodyTransforms(
                        symbolController,
                        bpSpring->getId(),
                        springType,
                        bpSpring->isDampingEnabled(),
                        bpSpring->getName(),
                        QMatrix4x4(),
                        QMatrix4x4(),
                        bpSpring->getLocalI(),
                        bpSpring->getLocalJ());
                    continue;
                }

                int jointId = targetProxy->getMapRelationManager().getMapRelation<int>({ Physical_MotionSpring, spring->getId() }, Physical_MotionJoint, MxFunctions::MapRelation_None);
                if (jointId < 0)
                    continue;

                auto joint = dynamic_cast<MechMotionData::mMotionJointBasic*>(
                    targetProxy->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint).getData(jointId));
                if (!joint)
                    continue;

                mMotionSpringPanel::createOrUpdateSpringSymbol(
                    symbolController,
                    spring->getId(),
                    springType,
                    spring->isDampingEnabled(),
                    spring->getName(),
                    joint->getOrigin(),
                    joint->getAxis());
            }
        }

        preRender->updateModelMatrix();
        targetVm->getPreRenderWidget()->updatePaint();
#endif
    }

    // ==================== 核心：将数据喂给 OpenGL 渲染引擎 ====================
    void mMotionAnimationPanel::renderCurrentFrame()
    {
        refreshLiveResultPointer();
        if (!m_motionResultData || m_motionResultData->getFrameCount() == 0) return;

        double totalTime = m_motionResultData->getTotalTime();
        if (m_currentAnimTime < m_motionResultData->m_frames.front().m_time)
            m_currentAnimTime = m_motionResultData->m_frames.front().m_time;
        if (m_currentAnimTime > totalTime) m_currentAnimTime = totalTime;

        // 更新 UI 时间文字
        m_lblTimeInfo->setText(QString("时间: %1 s / %2 s")
            .arg(animationSeconds(m_currentAnimTime), animationSeconds(totalTime)));

#ifdef MX_MOTION_OCC_COMPAT
        if (!getCVM || !getCVM->displayMotionTime)
            return;
        getCVM->displayMotionTime(m_id, m_currentAnimTime,
            m_cmbFlexContourRef->currentIndex(), m_chkFlexAdaptiveScale->isChecked());
        updateMarkerTraceCurrentPoints();
        if (getCVM->getPreRenderWidget())
            getCVM->getPreRenderWidget()->updatePaint();
#else
        if (!getCVM || !getCVM->getModelData() || !getCVM->getPreRenderWidget() || !getCVM->getPreRenderWidget()->getPreRender())
            return;

        // ==========================================
        // 1. 二分查找：当前时间卡在哪两个物理帧之间？
        // ==========================================
        const auto frameSpan = mMotionResultQueryService::locateTime(
            m_motionResultData, m_currentAnimTime);
        if (!frameSpan.isValid())
            return;

        const int frame1_idx = frameSpan.firstIndex;
        const int frame2_idx = frameSpan.secondIndex;
        const double fraction = frameSpan.ratio;
        const auto& frames = m_motionResultData->m_frames;

        // ==========================================
        // 2. 提取矩阵并进行平滑插值渲染
        // ==========================================
        auto& bodyManager = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
        // 缓存每个运动体在当前动画时刻的世界矩阵，供后续弹簧符号计算使用
        auto& bodyWorldMatrices=MxMotionExt::MotionDisplayedPose::beginFrame(getCVM->getPreRenderWidget());

        for (int bodyId : bodyManager.getAllIDs())
        {
            auto* body = bodyManager.getData(bodyId);
            if (!body) continue;

            //【刚柔耦合】被柔性体替换的刚体：接口体已入模态装配体，系统顶层无此体 →
            // 无每帧 body 矩阵。必须在矩阵查询 continue 之前处理，否则 part 永远
            // 停在单位矩阵（原始几何原地不动）。几何通道收缩到质心微点隐藏，
            // 网格通道由数据 mask 隐藏（见 renderFlexBodies/hideFlexReplacedParts）。
            bool replacedByFlex = false;
            if (m_motionResultData) {
                for (const auto& fb : m_motionResultData->m_flexBodies)
                    if (fb.m_bodyId == bodyId) { replacedByFlex = true; break; }
            }
            if (replacedByFlex) {
                const QVector3D com = body->getCenterOfMass();
                glm::mat4 shrink(1e-6f);   // 均匀缩到微点（不能全零——顶点坍到世界原点拉黑带）
                shrink[3] = glm::vec4(com.x(), com.y(), com.z(), 1.0f);
                for (int part_id : mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part))
                    getCVM->getPreRenderWidget()->getPreRender()->setModelMat(part_id, shrink);
                continue;
            }

            QMatrix4x4 finalMat;
            if (!mMotionResultQueryService::getBodyMatrix(
                m_motionResultData, bodyId, body->getCenterOfMass(), m_currentAnimTime, finalMat))
                continue;

            bodyWorldMatrices[bodyId] = finalMat;

            // 显式元素拷贝：QMatrix4x4 → glm::mat4
            // 项目中其他代码（如 mPickToolClass::qMat4ToOsgMat4）使用转置映射：
            //   rel[col][row] = mat(row, col)
            // 因此此处也需转置以保持与渲染层一致
            glm::mat4 glmMat(1.0f);
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 4; ++col)
                    glmMat[col][row] = finalMat(row, col);

            for (int part_id : mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part))
                getCVM->getPreRenderWidget()->getPreRender()->setModelMat(part_id, glmMat);
        }

        // ==========================================
        // 3. 更新弹簧符号：根据关节两 marker 的世界位姿
        // ==========================================
        if (getCVM && getCVM->getPreRenderWidget())
        {
            auto symbolController = getCVM->getPreRenderWidget()->GetSymbolController();
            if (symbolController)
            {
                auto& springManager = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionSpringManager>(Physical_MotionSpring);

                const auto& jointFrames1 = frames[frame1_idx].m_jointFrames;
                const auto& jointFrames2 = frames[frame2_idx].m_jointFrames;

                std::vector<int> springIds = springManager.getAllIDs();
                for (int springId : springIds)
                {
                    MechMotionData::mMotionSpringBase* spring = springManager.getData(springId);
                    if (!spring) continue;

                    SpringType springType = spring->getType();

                    // 体-点弹簧不依赖运动副，直接从 body 世界矩阵计算两端点
                    if (springType == SpringType::BodyPoint)
                    {
                        MechMotionData::mMotionBodyPointSpring* bpSpring = dynamic_cast<MechMotionData::mMotionBodyPointSpring*>(spring);
                        if (!bpSpring) continue;

                        auto itMatI = bodyWorldMatrices.find(mMotionRefMap::get(Physical_MotionSpring, bpSpring->getId(), Physical_MotionBody, MapRelation_MotionBodyI));
                        auto itMatJ = bodyWorldMatrices.find(mMotionRefMap::get(Physical_MotionSpring, bpSpring->getId(), Physical_MotionBody, MapRelation_MotionBodyJ));
                        if (itMatI == bodyWorldMatrices.end() || itMatJ == bodyWorldMatrices.end())
                            continue;

                        mMotionSpringPanel::createOrUpdateSpringSymbolByBodyTransforms(
                            symbolController,
                            bpSpring->getId(),
                            springType,
                            bpSpring->isDampingEnabled(),
                            bpSpring->getName(),
                            itMatI->second,
                            itMatJ->second,
                            bpSpring->getLocalI(),
                            bpSpring->getLocalJ());
                        continue;
                    }

                    int jointId = mMotionRefMap::get(Physical_MotionSpring, spring->getId(), Physical_MotionJoint);
                    if (jointId < 0) continue;

                    auto itJF1 = jointFrames1.find(jointId);
                    auto itJF2 = jointFrames2.find(jointId);
                    if (itJF1 == jointFrames1.end() || itJF2 == jointFrames2.end())
                        continue;

                    const auto& jf1 = itJF1->second;
                    const auto& jf2 = itJF2->second;

                    QVector3D posI, posJ;
                    QQuaternion rotI, rotJ;

                    if (frame1_idx == frame2_idx || fraction <= 0.001) {
                        posI = jf1.m_nodeI.m_worldPosition;
                        posJ = jf1.m_nodeJ.m_worldPosition;
                        rotI = jf1.m_nodeI.m_worldRotation;
                        rotJ = jf1.m_nodeJ.m_worldRotation;
                    }
                    else if (fraction >= 0.999) {
                        posI = jf2.m_nodeI.m_worldPosition;
                        posJ = jf2.m_nodeJ.m_worldPosition;
                        rotI = jf2.m_nodeI.m_worldRotation;
                        rotJ = jf2.m_nodeJ.m_worldRotation;
                    }
                    else {
                        posI = jf1.m_nodeI.m_worldPosition +
                            (jf2.m_nodeI.m_worldPosition - jf1.m_nodeI.m_worldPosition) * static_cast<float>(fraction);
                        posJ = jf1.m_nodeJ.m_worldPosition +
                            (jf2.m_nodeJ.m_worldPosition - jf1.m_nodeJ.m_worldPosition) * static_cast<float>(fraction);
                        rotI = QQuaternion::slerp(jf1.m_nodeI.m_worldRotation, jf2.m_nodeI.m_worldRotation, static_cast<float>(fraction));
                        rotJ = QQuaternion::slerp(jf1.m_nodeJ.m_worldRotation, jf2.m_nodeJ.m_worldRotation, static_cast<float>(fraction));
                    }

                    mMotionSpringPanel::createOrUpdateSpringSymbolByMarkers(
                        symbolController,
                        spring->getId(),
                        springType,
                        spring->isDampingEnabled(),
                        spring->getName(),
                        posI,
                        posJ,
                        rotI,
                        rotJ);
                }
            }
        }

        renderFlexBodies(frame1_idx, frame2_idx, fraction);

        getCVM->getPreRenderWidget()->getPreRender()->updateModelMatrix();
        MxMotionExt::Trial::syncWheelLocations(getCVM->getPreRenderWidget());
        updateMarkerTraceCurrentPoints();
        emit MxMotionExt::MotionWorkbenchSignals::instance()->animationFrameChangedSig(
            m_id, m_currentFrameIndex, m_currentAnimTime);
        getCVM->getPreRenderWidget()->updatePaint();
#endif
    }

#ifndef MX_MOTION_OCC_COMPAT
    // 四元数 [x,y,z,w] → 旋转向量（axis*angle），用于接口体 6 维增量中的转动部分
    static void quatToRotationVector(double qx, double qy, double qz, double qw, double& wx, double& wy, double& wz)
    {
        const double n = std::sqrt(qx * qx + qy * qy + qz * qz);
        const double angle = 2.0 * std::atan2(n, qw);
        if (n < 1e-12) { wx = wy = wz = 0.0; return; }
        wx = qx / n * angle;
        wy = qy / n * angle;
        wz = qz / n * angle;
    }

    //【刚柔耦合】动画期间隐藏被柔体替换的部件：几何通道走 GPU 部件矩阵缩至微点隐藏（免全场景 200+ 部件 VBO 重打包），
    // 网格通道仅当部件实际存在有限元体网格单元时才切换 MeshPartMask。
    void mMotionAnimationPanel::hideFlexReplacedParts(const MechMotionData::mMotionResultData* result)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;
        auto meshData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getMeshData();
        if (!meshData || !result)
            return;

        auto preRender = getCVM->getPreRenderWidget() ? getCVM->getPreRenderWidget()->getPreRender() : nullptr;
        auto& bodyMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);

        bool matDirty = false;
        bool meshMaskChanged = false;
        m_activeAnimViewport = getCVM;

        for (const auto& fb : result->m_flexBodies) {
            if (fb.m_surfaceTris.isEmpty() || fb.m_bodyId <= -10000)
                continue;
            QVector3D anchor(0.0f, 0.0f, 0.0f);
            if (auto* body = bodyMgr.getData(fb.m_bodyId))
                anchor = body->getCenterOfMass();
            else if (fb.m_nodeX0.size() >= 3)
                anchor = QVector3D(static_cast<float>(fb.m_nodeX0[0]), static_cast<float>(fb.m_nodeX0[1]), static_cast<float>(fb.m_nodeX0[2]));

            glm::mat4 shrink(1e-7f);
            shrink[3] = glm::vec4(anchor.x(), anchor.y(), anchor.z(), 1.0f);

            for (int partId : mMotionRefMap::getSet(Physical_MotionBody, fb.m_bodyId, Physical_Part)) {
                if (preRender && !meshData->getGeoPartMask(partId)) {
                    m_flexHiddenGeoParts.insert(partId);
                    preRender->setModelMat(partId, shrink);
                    matDirty = true;
                }
                mPartData* pd = meshData->getPartData(static_cast<uint64_t>(partId));
                if (pd && pd->_parteledata.currentelenum > 0) {
                    if (m_flexSavedPartMasks.find(partId) == m_flexSavedPartMasks.end())
                        m_flexSavedPartMasks[partId] = { meshData->getGeoPartMask(partId), meshData->getMeshPartMask(partId) };
                    if (!meshData->getMeshPartMask(partId)) {
                        meshData->setMeshPartMask(partId, true);
                        meshMaskChanged = true;
                    }
                }
            }
        }
        if (matDirty && preRender)
            preRender->updateModelMatrix();
        if (meshMaskChanged)
            getCVM->updateAllMeshModelOperate(mxr::HideOnePart);
    }

    //【刚柔耦合】退出动画/结果切换时恢复部件显隐原状（用户自己隐藏的部件保持隐藏）
    void mMotionAnimationPanel::restoreFlexReplacedParts()
    {
        if (m_flexHiddenGeoParts.empty() && m_flexSavedPartMasks.empty())
            return;
        MechPreData::mViewportModel* targetVm = m_activeAnimViewport ? m_activeAnimViewport.data() : getCVM;
        if (targetVm) {
            if (!m_flexHiddenGeoParts.empty() && targetVm->getPreRenderWidget() && targetVm->getPreRenderWidget()->getPreRender()) {
                auto preRender = targetVm->getPreRenderWidget()->getPreRender();
                for (int partId : m_flexHiddenGeoParts)
                    preRender->setModelMat(partId, glm::mat4(1.0f));
                preRender->updateModelMatrix();
            }
            if (!m_flexSavedPartMasks.empty() && MxMotionExt::mxMotionModel(targetVm->getModelData()) && MxMotionExt::mxMotionModel(targetVm->getModelData())->getMeshData()) {
                auto meshData = MxMotionExt::mxMotionModel(targetVm->getModelData())->getMeshData();
                bool meshMaskChanged = false;
                for (const auto& kv : m_flexSavedPartMasks) {
                    if (meshData->getMeshPartMask(kv.first) != kv.second.second) {
                        meshData->setMeshPartMask(kv.first, kv.second.second);
                        meshMaskChanged = true;
                    }
                }
                if (meshMaskChanged)
                    targetVm->updateAllMeshModelOperate(mxr::ShowOnePart);
            }
        }
        m_flexHiddenGeoParts.clear();
        m_flexSavedPartMasks.clear();
    }

    static QVector<double> mnfLocalDisplacement(const mMotionFlexBodyData& body, const mMotionFlexFrame& first,
                                                const mMotionFlexFrame* second = nullptr, double alpha = 0.0)
    {
        const int nNodes = body.m_nodeX0.size() / 3;
        const int nModes = body.m_nModes;
        if (nNodes > 0 && nModes > 0
            && body.m_psi.size() == static_cast<qint64>(3) * nNodes * nModes
            && first.m_modalQ.size() == nModes
            && (!second || second->m_modalQ.size() == nModes))
        {
            QVector<double> qInterp(nModes, 0.0);
            for (int m = 0; m < nModes; ++m) {
                qInterp[m] = second
                    ? ((1.0 - alpha) * first.m_modalQ[m] + alpha * second->m_modalQ[m])
                    : first.m_modalQ[m];
            }
            const double* psi = body.m_psi.constData();
            QVector<double> values(nNodes, 0.0);
            for (int r = 0; r < nNodes; ++r) {
                const double* rowX = psi + static_cast<std::size_t>(3 * r) * nModes;
                const double* rowY = rowX + nModes;
                const double* rowZ = rowY + nModes;
                double ux = 0.0, uy = 0.0, uz = 0.0;
                for (int m = 0; m < nModes; ++m) {
                    const double qm = qInterp[m];
                    ux += rowX[m] * qm;
                    uy += rowY[m] * qm;
                    uz += rowZ[m] * qm;
                }
                values[r] = std::hypot(ux, uy, uz);
            }
            return values;
        }

        // 回退路径：分别将初始和当前节点变换到各自的浮动坐标系，再在相同材料坐标轴下插值位移矢量。
        auto rotationToLocal = [](const QVector<double>& p) -> Eigen::Matrix3d {
            return Eigen::Quaterniond(p[3], p[4], p[5], p[6]).normalized().conjugate().toRotationMatrix();
        };
        auto point = [](const QVector<double>& xyz, int index) {
            return Eigen::Map<const Eigen::Vector3d>(xyz.constData() + 3 * index);
        };
        const auto r0 = rotationToLocal(body.m_interfacePose0);
        const auto r1 = rotationToLocal(first.m_interfacePose);
        const auto r2 = second ? rotationToLocal(second->m_interfacePose) : r1;
        const Eigen::Vector3d p0 = point(body.m_interfacePose0, 0), p1 = point(first.m_interfacePose, 0);
        const Eigen::Vector3d p2 = second ? Eigen::Vector3d(point(second->m_interfacePose, 0)) : p1;
        QVector<double> values(body.m_nodeX0.size() / 3);
        double scale = 0.0;
        for (int i = 0; i < values.size(); ++i) {
            const auto x0 = point(body.m_nodeX0, i);
            const auto x1 = point(first.m_nodePositions, i);
            const Eigen::Vector3d rest = r0 * (x0 - p0);
            Eigen::Vector3d displacement = r1 * (x1 - p1) - rest;
            scale = std::max({scale, x0.cwiseAbs().maxCoeff(), x1.cwiseAbs().maxCoeff()});
            if (second) {
                const auto x2 = point(second->m_nodePositions, i);
                displacement = (1 - alpha) * displacement + alpha * (r2 * (x2 - p2) - rest);
                scale = std::max(scale, x2.cwiseAbs().maxCoeff());
            }
            values[i] = displacement.norm();
        }
        if (*std::max_element(values.cbegin(), values.cend()) <= 64 * std::numeric_limits<double>::epsilon() * scale)
            values.fill(0.0);
        return values;
    }

    struct ImportedMnfPinMeta
    {
        int nNodes = 0;
        int nModes = 0;
        const double* nodeX0Ptr = nullptr;
        const double* psiPtr = nullptr;
        int pose0Size = 0;

        int boundCount = 0;
        std::vector<int> pinIdx;
        bool pinsFixedInBasis = false;
        Eigen::Vector3d anchorX0 = Eigen::Vector3d::Zero();
        int bestA = 0;
        int bestB = 0;
        double bestChord2 = -1.0;
        double chordLen = 0.0;
        Eigen::Vector3d c0 = Eigen::Vector3d::Zero();
    };

    static const ImportedMnfPinMeta& getImportedMnfPinMeta(const mMotionFlexBodyData& fb)
    {
        static std::map<int, ImportedMnfPinMeta> s_pinMetaCache;
        const int N = fb.m_nodeX0.size() / 3;
        const int m = fb.m_nModes;
        auto& cached = s_pinMetaCache[fb.m_bodyId];
        if (cached.nNodes == N && cached.nModes == m
            && cached.nodeX0Ptr == fb.m_nodeX0.constData()
            && cached.psiPtr == fb.m_psi.constData()
            && cached.pose0Size == fb.m_interfacePose0.size())
        {
            return cached;
        }

        ImportedMnfPinMeta meta;
        meta.nNodes = N;
        meta.nModes = m;
        meta.nodeX0Ptr = fb.m_nodeX0.constData();
        meta.psiPtr = fb.m_psi.constData();
        meta.pose0Size = fb.m_interfacePose0.size();

        const auto& pose0 = fb.m_interfacePose0;
        meta.boundCount = (pose0.size() >= 14) ? ((pose0.size() / 7) - 1) : 0;
        if (N <= 0 || m <= 0 || meta.boundCount <= 0 || fb.m_psi.size() != static_cast<qint64>(3) * N * m) {
            cached = std::move(meta);
            return cached;
        }

        auto x0At = [&](int idx) {
            return Eigen::Vector3d(fb.m_nodeX0[3 * idx], fb.m_nodeX0[3 * idx + 1], fb.m_nodeX0[3 * idx + 2]);
        };

        meta.pinIdx.reserve(static_cast<std::size_t>(meta.boundCount));
        for (int k = 1; k <= meta.boundCount; ++k) {
            const Eigen::Vector3d target(pose0[7 * k], pose0[7 * k + 1], pose0[7 * k + 2]);
            int bestR = 0;
            double bestD2 = std::numeric_limits<double>::infinity();
            for (int r = 0; r < N; ++r) {
                const double d2 = (x0At(r) - target).squaredNorm();
                if (d2 < bestD2) {
                    bestD2 = d2;
                    bestR = r;
                }
            }
            meta.pinIdx.push_back(bestR);
        }

        const double* psi = fb.m_psi.constData();
        double globalPsiMax = 0.0;
        for (double v : fb.m_psi)
            globalPsiMax = std::max(globalPsiMax, std::abs(v));
        double minPinPsiMax = std::numeric_limits<double>::infinity();
        for (int idx : meta.pinIdx) {
            double pMax = 0.0;
            const double* base = psi + static_cast<std::size_t>(3 * idx) * m;
            for (int c = 0; c < 3 * m; ++c)
                pMax = std::max(pMax, std::abs(base[c]));
            minPinPsiMax = std::min(minPinPsiMax, pMax);
        }
        meta.pinsFixedInBasis = (globalPsiMax <= 0.0 || minPinPsiMax <= 1e-10 * globalPsiMax);

        if (meta.boundCount == 1) {
            meta.anchorX0 = x0At(meta.pinIdx[0]);
        } else if (meta.boundCount >= 2) {
            Eigen::Vector3d sumX0 = Eigen::Vector3d::Zero();
            for (int idx : meta.pinIdx)
                sumX0 += x0At(idx);
            meta.anchorX0 = sumX0 / static_cast<double>(meta.boundCount);

            meta.bestA = meta.pinIdx[0];
            meta.bestB = meta.pinIdx[1];
            meta.bestChord2 = -1.0;
            for (std::size_t a = 0; a < meta.pinIdx.size(); ++a) {
                const Eigen::Vector3d pa = x0At(meta.pinIdx[a]);
                for (std::size_t b = a + 1; b < meta.pinIdx.size(); ++b) {
                    const double d2 = (x0At(meta.pinIdx[b]) - pa).squaredNorm();
                    if (d2 > meta.bestChord2) {
                        meta.bestChord2 = d2;
                        meta.bestA = meta.pinIdx[a];
                        meta.bestB = meta.pinIdx[b];
                    }
                }
            }
            if (meta.bestChord2 > 1e-12) {
                meta.chordLen = std::sqrt(meta.bestChord2);
                meta.c0 = (x0At(meta.bestB) - x0At(meta.bestA)) / meta.chordLen;
            }
        }

        cached = std::move(meta);
        return cached;
    }

    static inline Eigen::Vector3d evalMnfNodeModalDisp(const double* psi, int m, int r, const double* q)
    {
        const double* rowX = psi + static_cast<std::size_t>(3 * r) * m;
        const double* rowY = rowX + m;
        const double* rowZ = rowY + m;
        double ux = 0.0, uy = 0.0, uz = 0.0;
        for (int c = 0; c < m; ++c) {
            const double qc = q[c];
            ux += rowX[c] * qc;
            uy += rowY[c] * qc;
            uz += rowZ[c] * qc;
        }
        return Eigen::Vector3d(ux, uy, uz);
    }

    // 直接在模态位移空间 u = Psi * q 上剥离自由漂浮刚体分量，彻底消除大全局坐标（如飞机机身站位 X≈45855 mm）
    // 先加再减导致的 1 ULP（~7.3e-12 mm）双精度尾数阶梯量化伪影。
    static QVector<double> computeImportedMnfModalElasticValues(const mMotionFlexBodyData& fb,
                                                                const QVector<double>& modalQ,
                                                                const QVector<double>& poseT)
    {
        const int N = fb.m_nodeX0.size() / 3;
        const int m = fb.m_nModes;
        QVector<double> vals(N, 0.0);
        if (N <= 0 || m <= 0 || fb.m_psi.size() != static_cast<qint64>(3) * N * m || modalQ.size() < m)
            return vals;

        const ImportedMnfPinMeta& meta = getImportedMnfPinMeta(fb);
        const double* psi = fb.m_psi.constData();
        const double* qPtr = modalQ.constData();
        const double* x0Ptr = fb.m_nodeX0.constData();

        if (meta.boundCount <= 0 || meta.pinsFixedInBasis) {
            for (int r = 0; r < N; ++r)
                vals[r] = evalMnfNodeModalDisp(psi, m, r, qPtr).norm();
            return vals;
        }

        const auto& pose0 = fb.m_interfacePose0;
        if (meta.boundCount == 1) {
            const Eigen::Vector3d uAnchor = evalMnfNodeModalDisp(psi, m, meta.pinIdx[0], qPtr);
            Eigen::Vector3d qVec = Eigen::Vector3d::Zero();
            double qW = 1.0;
            if (pose0.size() >= 14 && poseT.size() >= 14) {
                Eigen::Quaterniond ffr0(pose0[3], pose0[4], pose0[5], pose0[6]);
                Eigen::Quaterniond ffrT(poseT[3], poseT[4], poseT[5], poseT[6]);
                Eigen::Quaterniond n0(pose0[10], pose0[11], pose0[12], pose0[13]);
                Eigen::Quaterniond nT(poseT[10], poseT[11], poseT[12], poseT[13]);
                if (ffr0.squaredNorm() > 1e-24 && ffrT.squaredNorm() > 1e-24
                    && n0.squaredNorm() > 1e-24 && nT.squaredNorm() > 1e-24)
                {
                    const Eigen::Quaterniond ffrDq = (ffrT.normalized() * ffr0.normalized().conjugate()).normalized();
                    const Eigen::Quaterniond nodeDq = (nT.normalized() * n0.normalized().conjugate()).normalized();
                    Eigen::Quaterniond qRel = (ffrDq.conjugate() * nodeDq).normalized();
                    if (qRel.w() < 0.0)
                        qRel.coeffs() = -qRel.coeffs();
                    if (qRel.vec().norm() > 32.0 * std::numeric_limits<double>::epsilon()) {
                        qVec = qRel.vec();
                        qW = qRel.w();
                    }
                }
            }
            for (int r = 0; r < N; ++r) {
                const Eigen::Vector3d relX(x0Ptr[3 * r] - meta.anchorX0.x(),
                                           x0Ptr[3 * r + 1] - meta.anchorX0.y(),
                                           x0Ptr[3 * r + 2] - meta.anchorX0.z());
                const Eigen::Vector3d rotTerm = 2.0 * qW * qVec.cross(relX) + 2.0 * qVec.cross(qVec.cross(relX));
                vals[r] = ((evalMnfNodeModalDisp(psi, m, r, qPtr) - uAnchor) - rotTerm).norm();
            }
            return vals;
        }

        // boundCount >= 2：无大坐标抵消的双销孔/多接口弦线支撑参考系
        Eigen::Vector3d uAnchor = Eigen::Vector3d::Zero();
        for (int idx : meta.pinIdx)
            uAnchor += evalMnfNodeModalDisp(psi, m, idx, qPtr);
        uAnchor /= static_cast<double>(meta.boundCount);

        Eigen::Vector3d s = Eigen::Vector3d::Zero();
        double cosTheta = 1.0;
        if (meta.bestChord2 > 1e-12) {
            const Eigen::Vector3d uA = evalMnfNodeModalDisp(psi, m, meta.bestA, qPtr);
            const Eigen::Vector3d uB = evalMnfNodeModalDisp(psi, m, meta.bestB, qPtr);
            const Eigen::Vector3d delta = (uB - uA) / meta.chordLen;
            const Eigen::Vector3d cUnnorm = meta.c0 + delta;
            const double cNorm = cUnnorm.norm();
            if (cNorm > 1e-12) {
                s = meta.c0.cross(delta) / cNorm;
                cosTheta = meta.c0.dot(cUnnorm) / cNorm;
            }
        }

        for (int r = 0; r < N; ++r) {
            const Eigen::Vector3d relX(x0Ptr[3 * r] - meta.anchorX0.x(),
                                       x0Ptr[3 * r + 1] - meta.anchorX0.y(),
                                       x0Ptr[3 * r + 2] - meta.anchorX0.z());
            const Eigen::Vector3d sCrossR = s.cross(relX);
            Eigen::Vector3d rotTerm = Eigen::Vector3d::Zero();
            if (cosTheta > -0.999999)
                rotTerm = sCrossR + s.cross(sCrossR) / (1.0 + cosTheta);
            vals[r] = ((evalMnfNodeModalDisp(psi, m, r, qPtr) - uAnchor) - rotTerm).norm();
        }
        return vals;
    }

    static QVector<double> computeImportedMnfElasticValues(const QVector<double>& nodeX0,
                                                           const QVector<double>& pose0,
                                                           const QVector<double>& poseT,
                                                           const QVector<double>& nodePosT)
    {
        const int N = nodePosT.size() / 3;
        QVector<double> vals(N, 0.0);
        if (N <= 0 || nodeX0.size() != 3 * N || nodePosT.size() != 3 * N || pose0.size() < 7 || poseT.size() < 7)
            return vals;

        const Eigen::Vector3d ffrPos0(pose0[0], pose0[1], pose0[2]);
        Eigen::Quaterniond ffrQuat0(pose0[3], pose0[4], pose0[5], pose0[6]);
        if (ffrQuat0.squaredNorm() > 1e-24)
            ffrQuat0.normalize();
        else
            ffrQuat0 = Eigen::Quaterniond::Identity();

        const Eigen::Vector3d ffrPosT(poseT[0], poseT[1], poseT[2]);
        Eigen::Quaterniond ffrQuatT(poseT[3], poseT[4], poseT[5], poseT[6]);
        if (ffrQuatT.squaredNorm() > 1e-24)
            ffrQuatT.normalize();
        else
            ffrQuatT = Eigen::Quaterniond::Identity();

        const Eigen::Quaterniond ffrDq = (ffrQuatT * ffrQuat0.conjugate()).normalized();

        const int boundCount = (std::min(pose0.size(), poseT.size()) / 7) - 1;
        Eigen::Vector3d anchorPos0 = ffrPos0;
        Eigen::Vector3d anchorPosT = ffrPosT;
        Eigen::Quaterniond dq = ffrDq;

        if (boundCount == 1) {
            // 单接口（如悬臂固定/铰接根部）：以绑定接口节点的双精度真实位姿与弹性转角作为刚体参考系，
            // 使约束端变形严格为 0（深蓝）、自由端呈现真实最大挠度（红）
            anchorPos0 = Eigen::Vector3d(pose0[7], pose0[8], pose0[9]);
            anchorPosT = Eigen::Vector3d(poseT[7], poseT[8], poseT[9]);
            Eigen::Quaterniond q0(pose0[10], pose0[11], pose0[12], pose0[13]);
            Eigen::Quaterniond qT(poseT[10], poseT[11], poseT[12], poseT[13]);
            if (q0.squaredNorm() > 1e-24 && qT.squaredNorm() > 1e-24)
                dq = (qT.normalized() * q0.normalized().conjugate()).normalized();
        } else if (boundCount >= 2) {
            // 双接口或多接口（如四连杆双销孔连杆、发动机主连杆）：以全部接口铰点双精度构建弦线支撑参考系，
            // 消除自由漂浮质心系 (Buckens) 将两端铰点显示为峰值、把 1/4 跨度显示为 0 的视觉反常，同时杜绝 float 舍入误差
            Eigen::Vector3d sum0 = Eigen::Vector3d::Zero();
            Eigen::Vector3d sumT = Eigen::Vector3d::Zero();
            for (int k = 1; k <= boundCount; ++k) {
                const int base = 7 * k;
                sum0 += Eigen::Vector3d(pose0[base], pose0[base + 1], pose0[base + 2]);
                sumT += Eigen::Vector3d(poseT[base], poseT[base + 1], poseT[base + 2]);
            }
            anchorPos0 = sum0 / static_cast<double>(boundCount);
            anchorPosT = sumT / static_cast<double>(boundCount);

            int bestA = 1, bestB = 2;
            double bestChord2 = -1.0;
            for (int a = 1; a <= boundCount; ++a) {
                const Eigen::Vector3d pa0(pose0[7 * a], pose0[7 * a + 1], pose0[7 * a + 2]);
                for (int b = a + 1; b <= boundCount; ++b) {
                    const Eigen::Vector3d pb0(pose0[7 * b], pose0[7 * b + 1], pose0[7 * b + 2]);
                    const double d2 = (pb0 - pa0).squaredNorm();
                    if (d2 > bestChord2) {
                        bestChord2 = d2;
                        bestA = a;
                        bestB = b;
                    }
                }
            }
            if (bestChord2 > 1e-12) {
                const Eigen::Vector3d c0 = (Eigen::Vector3d(pose0[7 * bestB], pose0[7 * bestB + 1], pose0[7 * bestB + 2])
                                            - Eigen::Vector3d(pose0[7 * bestA], pose0[7 * bestA + 1], pose0[7 * bestA + 2])).normalized();
                const Eigen::Vector3d cTVec = Eigen::Vector3d(poseT[7 * bestB], poseT[7 * bestB + 1], poseT[7 * bestB + 2])
                                              - Eigen::Vector3d(poseT[7 * bestA], poseT[7 * bestA + 1], poseT[7 * bestA + 2]);
                if (cTVec.squaredNorm() > 1e-12) {
                    const Eigen::Vector3d cT = cTVec.normalized();
                    const Eigen::Vector3d rotatedChord = ffrDq * c0;
                    const Eigen::Quaterniond swing = Eigen::Quaterniond::FromTwoVectors(rotatedChord, cT);
                    dq = (swing * ffrDq).normalized();
                }
            }
        }

        const Eigen::Matrix3d rot = dq.toRotationMatrix();
        double coordScale = 0.0;
        for (int r = 0; r < N; ++r) {
            const Eigen::Vector3d x0(nodeX0[3 * r], nodeX0[3 * r + 1], nodeX0[3 * r + 2]);
            const Eigen::Vector3d xt(nodePosT[3 * r], nodePosT[3 * r + 1], nodePosT[3 * r + 2]);
            coordScale = std::max({coordScale, x0.cwiseAbs().maxCoeff(), xt.cwiseAbs().maxCoeff()});
            const Eigen::Vector3d rigid = rot * (x0 - anchorPos0) + anchorPosT;
            vals[r] = (xt - rigid).norm();
        }
        if (*std::max_element(vals.cbegin(), vals.cend()) <= 64.0 * std::numeric_limits<double>::epsilon() * coordScale)
            vals.fill(0.0);
        return vals;
    }

    static QVector<bool> buildSurfaceVertexMask(int nNodes, const QVector<int>& surfaceTris)
    {
        if (nNodes <= 0 || surfaceTris.isEmpty())
            return {};
        QVector<bool> mask(nNodes, false);
        bool anyValid = false;
        for (int v : surfaceTris) {
            if (v >= 0 && v < nNodes) {
                mask[v] = true;
                anyValid = true;
            }
        }
        return anyValid ? mask : QVector<bool>{};
    }

    //【刚柔耦合】全程最大变形量（按整体位移/弹性变形口径统计，供统一色标上限使用）
    double mMotionAnimationPanel::computeMaxElastic(const MechMotionData::mMotionFlexBodyData& fb,
                                                    int contourRef,
                                                    const QVector<double>& weights, int* peakAt)
    {
        if (peakAt) *peakAt=0;
        const auto record=[&](double& peak,double value,const auto& frame) {
            if (value>peak) {
                peak=value;
                if (peakAt) *peakAt=int(&frame-fb.m_frames.constData());
            }
        };
        const bool totalDispMode = contourRef == 0;
        const int N = fb.m_nodeX0.size() / 3;
        const int m = fb.m_nModes;
        const int K = fb.m_nInterfaces;
        const int cols = 6 * K + m;
        if (N <= 0)
            return 0.0;
        const QVector<bool> surfMask = buildSurfaceVertexMask(N, fb.m_surfaceTris);
        std::vector<int> surfVerts;
        surfVerts.reserve(static_cast<std::size_t>(N));
        if (!surfMask.isEmpty()) {
            for (int r = 0; r < N; ++r)
                if (surfMask[r])
                    surfVerts.push_back(r);
        } else {
            for (int r = 0; r < N; ++r)
                surfVerts.push_back(r);
        }
        if (surfVerts.empty())
            return 0.0;

        if (K > 0 && m > 0 && fb.m_psi.size() == (qint64)3 * N * cols && fb.m_interfacePose0.size() >= 7 * K) {
            const double* psi = fb.m_psi.constData();
            const int modStart = 6 * K;
            const double* p0 = fb.m_interfacePose0.constData();
            const QVector3D bodyPos0(p0[0], p0[1], p0[2]);
            const QQuaternion bodyQuat0(p0[3], p0[4], p0[5], p0[6]);
            double maxE = 0.0;

            if (!totalDispMode) {
                double maxPsiFrob = 0.0;
                for (int r : surfVerts) {
                    const double* rowX = psi + (size_t)(3 * r) * cols + modStart;
                    const double* rowY = rowX + cols;
                    const double* rowZ = rowY + cols;
                    double n2 = 0.0;
                    for (int c = 0; c < m; ++c)
                        n2 += rowX[c] * rowX[c] + rowY[c] * rowY[c] + rowZ[c] * rowZ[c];
                    maxPsiFrob = std::max(maxPsiFrob, std::sqrt(n2));
                }
                std::vector<std::pair<double, int>> frameOrder;
                frameOrder.reserve(static_cast<std::size_t>(fb.m_frames.size()));
                for (int fi = 0; fi < fb.m_frames.size(); ++fi) {
                    const auto& frame = fb.m_frames[fi];
                    if (frame.m_modalQ.size() < m)
                        continue;
                    double q2 = 0.0;
                    for (int c = 0; c < m; ++c)
                        q2 += frame.m_modalQ[c] * frame.m_modalQ[c];
                    frameOrder.emplace_back(1.0001 * maxPsiFrob * std::sqrt(q2), fi);
                }
                std::sort(frameOrder.begin(), frameOrder.end(),
                          [](const auto& a, const auto& b) { return a.first > b.first; });
                for (const auto& cand : frameOrder) {
                    if (cand.first <= maxE)
                        break;
                    const auto& frame = fb.m_frames[cand.second];
                    const double* qPtr = frame.m_modalQ.constData();
                    for (int r : surfVerts) {
                        const double* rowX = psi + (size_t)(3 * r) * cols + modStart;
                        const double* rowY = rowX + cols;
                        const double* rowZ = rowY + cols;
                        double ex = 0, ey = 0, ez = 0;
                        for (int c = 0; c < m; ++c) {
                            ex += rowX[c] * qPtr[c];
                            ey += rowY[c] * qPtr[c];
                            ez += rowZ[c] * qPtr[c];
                        }
                        record(maxE, std::sqrt(ex * ex + ey * ey + ez * ez), frame);
                    }
                }
                return maxE;
            }

            for (const auto& frame : fb.m_frames) {
                if (frame.m_modalQ.size() < m)
                    continue;
                QVector3D bodyPosT = bodyPos0;
                QQuaternion dq;
                if (frame.m_interfacePose.size() >= 7) {
                    const double* pT = frame.m_interfacePose.constData();
                    bodyPosT = QVector3D(pT[0], pT[1], pT[2]);
                    const QQuaternion bodyQuatT(pT[3], pT[4], pT[5], pT[6]);
                    dq = bodyQuatT * bodyQuat0.conjugated();
                }
                const double* qPtr = frame.m_modalQ.constData();
                for (int r : surfVerts) {
                    const double* rowX = psi + (size_t)(3 * r) * cols + modStart;
                    const double* rowY = rowX + cols;
                    const double* rowZ = rowY + cols;
                    double ex = 0, ey = 0, ez = 0;
                    for (int c = 0; c < m; ++c) {
                        ex += rowX[c] * qPtr[c];
                        ey += rowY[c] * qPtr[c];
                        ez += rowZ[c] * qPtr[c];
                    }
                    const QVector3D x0(fb.m_nodeX0[3 * r], fb.m_nodeX0[3 * r + 1], fb.m_nodeX0[3 * r + 2]);
                    const QVector3D xt = dq.rotatedVector(x0 - bodyPos0 + QVector3D(ex, ey, ez)) + bodyPosT;
                    record(maxE, static_cast<double>((xt - x0).length()), frame);
                }
            }
            return maxE;
        }

        // 外部 MNF 模态快速精确上界剪枝路径（5600+ 帧下仅对候选峰值帧展开表面顶点，保证 100% 精确峰值且 < 3 ms 完成）
        const bool isImportedMnf = (K == 0 && fb.m_interfacePose0.size() >= 7);
        if (!totalDispMode && isImportedMnf && m > 0 && fb.m_psi.size() == static_cast<qint64>(3) * N * m
            && !fb.m_frames.isEmpty() && fb.m_frames.front().m_modalQ.size() == m)
        {
            const ImportedMnfPinMeta& meta = getImportedMnfPinMeta(fb);
            const double* psi = fb.m_psi.constData();
            const double* x0Ptr = fb.m_nodeX0.constData();
            double maxPsiFrob = 0.0;
            double maxRelX = 0.0;
            for (int r : surfVerts) {
                const double* rowX = psi + static_cast<std::size_t>(3 * r) * m;
                const double* rowY = rowX + m;
                const double* rowZ = rowY + m;
                double n2 = 0.0;
                for (int c = 0; c < m; ++c)
                    n2 += rowX[c] * rowX[c] + rowY[c] * rowY[c] + rowZ[c] * rowZ[c];
                maxPsiFrob = std::max(maxPsiFrob, std::sqrt(n2));
                if (contourRef != 2 && meta.boundCount >= 1 && !meta.pinsFixedInBasis) {
                    const Eigen::Vector3d relX(x0Ptr[3 * r] - meta.anchorX0.x(),
                                               x0Ptr[3 * r + 1] - meta.anchorX0.y(),
                                               x0Ptr[3 * r + 2] - meta.anchorX0.z());
                    maxRelX = std::max(maxRelX, relX.norm());
                }
            }

            std::vector<std::pair<double, int>> frameOrder;
            frameOrder.reserve(static_cast<std::size_t>(fb.m_frames.size()));
            const auto& pose0 = fb.m_interfacePose0;
            for (int fi = 0; fi < fb.m_frames.size(); ++fi) {
                const auto& frame = fb.m_frames[fi];
                if (frame.m_modalQ.size() != m || frame.m_interfacePose.size() < 7)
                    continue;
                const double* qPtr = frame.m_modalQ.constData();
                double q2 = 0.0;
                for (int c = 0; c < m; ++c)
                    q2 += qPtr[c] * qPtr[c];
                double ub = maxPsiFrob * std::sqrt(q2);
                if (contourRef != 2 && meta.boundCount == 1 && !meta.pinsFixedInBasis) {
                    const Eigen::Vector3d uAnchor = evalMnfNodeModalDisp(psi, m, meta.pinIdx[0], qPtr);
                    double rotBound = 0.0;
                    if (pose0.size() >= 14 && frame.m_interfacePose.size() >= 14) {
                        Eigen::Quaterniond ffr0(pose0[3], pose0[4], pose0[5], pose0[6]);
                        Eigen::Quaterniond ffrT(frame.m_interfacePose[3], frame.m_interfacePose[4], frame.m_interfacePose[5], frame.m_interfacePose[6]);
                        Eigen::Quaterniond n0(pose0[10], pose0[11], pose0[12], pose0[13]);
                        Eigen::Quaterniond nT(frame.m_interfacePose[10], frame.m_interfacePose[11], frame.m_interfacePose[12], frame.m_interfacePose[13]);
                        if (ffr0.squaredNorm() > 1e-24 && ffrT.squaredNorm() > 1e-24
                            && n0.squaredNorm() > 1e-24 && nT.squaredNorm() > 1e-24)
                        {
                            const Eigen::Quaterniond ffrDq = (ffrT.normalized() * ffr0.normalized().conjugate()).normalized();
                            const Eigen::Quaterniond nodeDq = (nT.normalized() * n0.normalized().conjugate()).normalized();
                            Eigen::Quaterniond qRel = (ffrDq.conjugate() * nodeDq).normalized();
                            if (qRel.w() < 0.0)
                                qRel.coeffs() = -qRel.coeffs();
                            const double vNorm = qRel.vec().norm();
                            if (vNorm > 32.0 * std::numeric_limits<double>::epsilon())
                                rotBound = 2.0 * (std::abs(qRel.w()) * vNorm + vNorm * vNorm) * maxRelX;
                        }
                    }
                    ub += uAnchor.norm() + rotBound;
                } else if (contourRef != 2 && meta.boundCount >= 2 && !meta.pinsFixedInBasis) {
                    Eigen::Vector3d uAnchor = Eigen::Vector3d::Zero();
                    for (int idx : meta.pinIdx)
                        uAnchor += evalMnfNodeModalDisp(psi, m, idx, qPtr);
                    uAnchor /= static_cast<double>(meta.boundCount);
                    double rotBound = 0.0;
                    if (meta.bestChord2 > 1e-12) {
                        const Eigen::Vector3d uA = evalMnfNodeModalDisp(psi, m, meta.bestA, qPtr);
                        const Eigen::Vector3d uB = evalMnfNodeModalDisp(psi, m, meta.bestB, qPtr);
                        const Eigen::Vector3d delta = (uB - uA) / meta.chordLen;
                        const Eigen::Vector3d cUnnorm = meta.c0 + delta;
                        const double cNorm = cUnnorm.norm();
                        if (cNorm > 1e-12) {
                            const Eigen::Vector3d s = meta.c0.cross(delta) / cNorm;
                            const double cosTheta = meta.c0.dot(cUnnorm) / cNorm;
                            if (cosTheta > -0.999999) {
                                const double sNorm = s.norm();
                                rotBound = maxRelX * (sNorm + (sNorm * sNorm) / (1.0 + cosTheta));
                            }
                        }
                    }
                    ub += uAnchor.norm() + rotBound;
                }
                frameOrder.emplace_back(1.0001 * ub, fi);
            }
            std::sort(frameOrder.begin(), frameOrder.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });

            double maxE = 0.0;
            for (const auto& cand : frameOrder) {
                if (cand.first <= maxE)
                    break;
                const auto& frame = fb.m_frames[cand.second];
                const double* qPtr = frame.m_modalQ.constData();
                if (contourRef == 2 || meta.boundCount <= 0 || meta.pinsFixedInBasis) {
                    for (int r : surfVerts)
                        record(maxE, evalMnfNodeModalDisp(psi, m, r, qPtr).norm(), frame);
                } else if (meta.boundCount == 1) {
                    const Eigen::Vector3d uAnchor = evalMnfNodeModalDisp(psi, m, meta.pinIdx[0], qPtr);
                    Eigen::Vector3d qVec = Eigen::Vector3d::Zero();
                    double qW = 1.0;
                    if (pose0.size() >= 14 && frame.m_interfacePose.size() >= 14) {
                        Eigen::Quaterniond ffr0(pose0[3], pose0[4], pose0[5], pose0[6]);
                        Eigen::Quaterniond ffrT(frame.m_interfacePose[3], frame.m_interfacePose[4], frame.m_interfacePose[5], frame.m_interfacePose[6]);
                        Eigen::Quaterniond n0(pose0[10], pose0[11], pose0[12], pose0[13]);
                        Eigen::Quaterniond nT(frame.m_interfacePose[10], frame.m_interfacePose[11], frame.m_interfacePose[12], frame.m_interfacePose[13]);
                        if (ffr0.squaredNorm() > 1e-24 && ffrT.squaredNorm() > 1e-24
                            && n0.squaredNorm() > 1e-24 && nT.squaredNorm() > 1e-24)
                        {
                            const Eigen::Quaterniond ffrDq = (ffrT.normalized() * ffr0.normalized().conjugate()).normalized();
                            const Eigen::Quaterniond nodeDq = (nT.normalized() * n0.normalized().conjugate()).normalized();
                            Eigen::Quaterniond qRel = (ffrDq.conjugate() * nodeDq).normalized();
                            if (qRel.w() < 0.0)
                                qRel.coeffs() = -qRel.coeffs();
                            if (qRel.vec().norm() > 32.0 * std::numeric_limits<double>::epsilon()) {
                                qVec = qRel.vec();
                                qW = qRel.w();
                            }
                        }
                    }
                    for (int r : surfVerts) {
                        const Eigen::Vector3d relX(x0Ptr[3 * r] - meta.anchorX0.x(),
                                                   x0Ptr[3 * r + 1] - meta.anchorX0.y(),
                                                   x0Ptr[3 * r + 2] - meta.anchorX0.z());
                        const Eigen::Vector3d rotTerm = 2.0 * qW * qVec.cross(relX) + 2.0 * qVec.cross(qVec.cross(relX));
                        record(maxE, ((evalMnfNodeModalDisp(psi, m, r, qPtr) - uAnchor) - rotTerm).norm(), frame);
                    }
                } else {
                    Eigen::Vector3d uAnchor = Eigen::Vector3d::Zero();
                    for (int idx : meta.pinIdx)
                        uAnchor += evalMnfNodeModalDisp(psi, m, idx, qPtr);
                    uAnchor /= static_cast<double>(meta.boundCount);
                    Eigen::Vector3d s = Eigen::Vector3d::Zero();
                    double cosTheta = 1.0;
                    if (meta.bestChord2 > 1e-12) {
                        const Eigen::Vector3d uA = evalMnfNodeModalDisp(psi, m, meta.bestA, qPtr);
                        const Eigen::Vector3d uB = evalMnfNodeModalDisp(psi, m, meta.bestB, qPtr);
                        const Eigen::Vector3d delta = (uB - uA) / meta.chordLen;
                        const Eigen::Vector3d cUnnorm = meta.c0 + delta;
                        const double cNorm = cUnnorm.norm();
                        if (cNorm > 1e-12) {
                            s = meta.c0.cross(delta) / cNorm;
                            cosTheta = meta.c0.dot(cUnnorm) / cNorm;
                        }
                    }
                    for (int r : surfVerts) {
                        const Eigen::Vector3d relX(x0Ptr[3 * r] - meta.anchorX0.x(),
                                                   x0Ptr[3 * r + 1] - meta.anchorX0.y(),
                                                   x0Ptr[3 * r + 2] - meta.anchorX0.z());
                        const Eigen::Vector3d sCrossR = s.cross(relX);
                        Eigen::Vector3d rotTerm = Eigen::Vector3d::Zero();
                        if (cosTheta > -0.999999)
                            rotTerm = sCrossR + s.cross(sCrossR) / (1.0 + cosTheta);
                        record(maxE, ((evalMnfNodeModalDisp(psi, m, r, qPtr) - uAnchor) - rotTerm).norm(), frame);
                    }
                }
            }
            return maxE;
        }

        // 全有限元共回转（Independent 接口）或外部 MNF 直接变形节点坐标路径
        double maxE = 0.0;
        for (const auto& frame : fb.m_frames) {
            if (frame.m_nodePositions.size() != 3 * N)
                continue;
            if (totalDispMode) {
                for (int r : surfVerts) {
                    const Eigen::Map<const Eigen::Vector3d> x0(fb.m_nodeX0.constData() + 3 * r);
                    const Eigen::Map<const Eigen::Vector3d> xt(frame.m_nodePositions.constData() + 3 * r);
                    record(maxE, (xt - x0).norm(), frame);
                }
            } else if (isImportedMnf && frame.m_interfacePose.size() >= 7) {
                const bool hasModal = (m > 0 && fb.m_psi.size() == static_cast<qint64>(3) * N * m && frame.m_modalQ.size() == m);
                const QVector<double> dev = (contourRef == 2)
                    ? mnfLocalDisplacement(fb, frame)
                    : (hasModal
                        ? computeImportedMnfModalElasticValues(fb, frame.m_modalQ, frame.m_interfacePose)
                        : computeImportedMnfElasticValues(fb.m_nodeX0, fb.m_interfacePose0, frame.m_interfacePose, frame.m_nodePositions));
                for (int r : surfVerts)
                    record(maxE, dev[r], frame);
            } else {
                const QVector<double> dev = mMotionFlexBridge::nxContourValues(fb.m_nodeX0, frame.m_nodePositions, weights, nullptr);
                for (int r : surfVerts) {
                    if (r < dev.size())
                        record(maxE, dev[r], frame);
                }
            }
        }
        return maxE;
    }

    //【刚柔耦合】变形云图图例：复用前处理视口色带窗口，采用 SetValuesNoCheck 精确写入线性等差刻度，
    // 彻底规避极小微米级变形（<1e-6 mm）在 setValueCountAndMinMax 单调容差下被截成一串 0.000E+00 的问题。
    void mMotionAnimationPanel::showFlexDeformLegend(double maxElastic)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* colorTable = getCVM->getPreRenderWidget()->getColorTableRender();
        if (!colorTable)
            return;
        const int fid = colorTable->GetFrameID();
        const int bands=flexLegendBands(getCVM->getPreRenderWidget());
        colorTable->setValueCountAndMinMax(fid, bands, 0.0f, 1.0f, true)->setFontColor({ 0, 0, 0 });
        const auto& initVals = colorTable->GetValue();
        m_flexLegendDescending = (initVals.size() < 2 || initVals.front() >= initVals.back());
        colorTable->showOrHidleHeaderLabel(true);
        colorTable->setVisiable(true);
        updateFlexLegendValues(0.0, maxElastic);
    }

    void mMotionAnimationPanel::updateFlexLegendValues(double minVal, double maxVal)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* colorTable = getCVM->getPreRenderWidget()->getColorTableRender();
        if (!colorTable)
            return;
        const auto qty = selectedFlexQuantity();
        const int scopeMode = (m_cmbFlexScope && m_cmbFlexScope->currentData().isValid())
            ? m_cmbFlexScope->currentData().toInt() : -1;
        const bool normalizedPct = (scopeMode == -2);
        const bool signedQty = !normalizedPct && MxMotionExt::isSignedFlexQuantity(qty);
        const double safeMin = signedQty ? minVal : std::max(0.0, minVal);
        const double safeMax = std::max(maxVal, safeMin);
        const double span = safeMax - safeMin;
        if (normalizedPct || qty==MxMotionExt::FlexDynamicQuantity::CableBendUse) {
            colorTable->SetValueStyle(0, 1);
        } else {
            const double mag = std::max(std::abs(safeMin), std::abs(safeMax));
            const bool useSci = (mag > 0.0 && (mag < 0.01 || mag >= 1.0e6 || (span > 0.0 && span < 0.004)));
            colorTable->SetValueStyle(useSci ? 1 : 0, useSci ? 3 : 4);
        }
        const bool nominal=m_cmbFlexContourRef && m_cmbFlexContourRef->property("mxNominalOnly").toBool()
            && qty==MxMotionExt::FlexDynamicQuantity::VonMisesStress;
        const QString title=nominal ? (normalizedPct ? QStringLiteral("名义拉应力 (%)"):QStringLiteral("名义拉应力 (MPa)"))
            : MxMotionExt::flexQuantityLegendHeader(qty, normalizedPct);
        colorTable->setHeaderTexts({title.toStdString()});

        const int fid = colorTable->GetFrameID();
        const int bands=flexLegendBands(getCVM->getPreRenderWidget());
        if (int(colorTable->GetValue().size())!=bands+1)
            colorTable->setValueCountAndMinMax(fid,bands,0.f,1.f,true);
        const int nTicks = bands+1;
        std::vector<float> ticks(nTicks, 0.0f);
        for (int i = 0; i < nTicks; ++i) {
            const double ratio = (nTicks > 1)
                ? (m_flexLegendDescending
                    ? static_cast<double>(nTicks - 1 - i) / static_cast<double>(nTicks - 1)
                    : static_cast<double>(i) / static_cast<double>(nTicks - 1))
                : 1.0;
            ticks[i] = static_cast<float>(safeMin + span * ratio);
        }
        colorTable->SetValuesNoCheck(fid, ticks);
        colorTable->update();
    }

    void mMotionAnimationPanel::hideFlexDeformLegend()
    {
        MechPreData::mViewportModel* targetVm = m_activeAnimViewport ? m_activeAnimViewport.data() : getCVM;
        if (!targetVm || !targetVm->getPreRenderWidget())
            return;
        auto* surface=targetVm->getPreRenderWidget();
        if (auto* colorTable=surface->getColorTableRender()) colorTable->setVisiable(false);
        if (surface->property("mxCompactMotionAxis").toBool()) {
            if (auto axis=surface->GetAxisWindow()) axis->SetViewportActive(targetVm==getCVM);
            surface->setProperty("mxCompactMotionAxis",false);
        }
    }

    //【刚柔耦合】柔体变形网格回放：一次性建网格（结果集切换时），每帧插值展开变形节点与物理变形标量，
    // 并将标量线性映射到 [0, 100] 送入 GPU 值通道，彻底避免微变形（<1e-6 mm）被渲染器阈值吞没。
    void mMotionAnimationPanel::renderFlexBodies(int frame1Idx, int frame2Idx, double fraction)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        mxr::mFlexBodyRender* flexRend = getCVM->getPreRenderWidget()->getPreRender()->getFlexBodyRender();
        if (!flexRend)
            return;

        const MechMotionData::mMotionResultData* result = m_motionResultData;
        if (!result || result->m_flexBodies.isEmpty()) {
#ifndef MX_MOTION_OCC_COMPAT
            if (m_cableReview) m_cableReview->clear();
#endif
            endCablePlayback(getCVM);
            if (m_flexBuiltForResult != nullptr || m_flexRowsVisible==1) {
                flexRend->clear();
                m_flexBuiltForResult = nullptr;
                restoreFlexReplacedParts();
                hideFlexDeformLegend();
                m_flexMinElastic.clear();
                m_flexMaxElastic.clear();
                m_flexStressBases.clear();
                m_flexNodeWeights.clear();
                m_flexFreeModes.clear();
                m_flexLegendShownMin = 0.0;
                m_flexLegendShownMax = -1.0;
                updateFlexPeakSummaryLabel();
                getCVM->getPreRenderWidget()->updatePaint();
            }
            return;
        }

        const int scopeMode = (m_cmbFlexScope && m_cmbFlexScope->currentData().isValid())
            ? m_cmbFlexScope->currentData().toInt() : -1;
        const auto inFlexScope = [scopeMode](int id) {return inContourScope(scopeMode,id);};
        const auto qty = selectedFlexQuantity();
        const int qtyCode = static_cast<int>(qty);
        const bool cableQuantity=MotionOcc::CableField::Contour::field(qtyCode);
        const bool isStressStrain = cableQuantity || MxMotionExt::isStressOrStrainQuantity(qty);
        const bool signedQty = MxMotionExt::isSignedFlexQuantity(qty);
        const int contourRef = (qty == MxMotionExt::FlexDynamicQuantity::DisplacementTotal) ? 0
            : (qty == MxMotionExt::FlexDynamicQuantity::DisplacementLocal ? 2 : 1);
        const bool totalDispMode = (contourRef == 0 && !isStressStrain);

        const bool sameResult = (m_flexStatsResult == result
                                 && m_flexStatsFrameCount == result->getFrameCount()
                                 && std::abs(m_flexStatsTotalTime - result->getTotalTime()) <= 1e-12);

        // 结果集切换或面板重新进入 → 重建柔体 GPU 网格；若结果对象与口径未变则直接复用已缓存的体积权与全程极值（0 ms）
        if (m_flexBuiltForResult != result) {
            flexRend->clear();
            flexRend->deleteFlexBody(QStringLiteral("__flex_preview__"));
            restoreFlexReplacedParts();

            if (!sameResult) {
                m_flexMinElastic.clear();
                m_flexMaxElastic.clear();
                m_flexStressBases.clear();
                m_flexNodeWeights.clear();
                m_flexFreeModes.clear();

                for (const auto& fb : result->m_flexBodies) {
                    if (fb.m_surfaceTris.isEmpty())
                        continue;
                    const int nNodes = fb.m_nodeX0.size() / 3;
                    if (!fb.m_tetIds.isEmpty() && nNodes > 0) {
                        QVector<double> w(nNodes, 0.0);
                        const int nT = fb.m_tetIds.size() / 4;
                        for (int t = 0; t < nT; ++t) {
                            const int ia = fb.m_tetIds[4 * t], ib = fb.m_tetIds[4 * t + 1];
                            const int ic = fb.m_tetIds[4 * t + 2], id = fb.m_tetIds[4 * t + 3];
                            if (ia < 0 || ia >= nNodes || ib < 0 || ib >= nNodes ||
                                ic < 0 || ic >= nNodes || id < 0 || id >= nNodes)
                                continue;
                            const auto node = [&](int i) { return Eigen::Map<const Eigen::Vector3d>(fb.m_nodeX0.constData() + 3 * i); };
                            const Eigen::Vector3d a = node(ia);
                            const double vol = std::abs((node(ib) - a).dot((node(ic) - a).cross(node(id) - a))) / 6.0;
                            w[ia] += vol / 4.0; w[ib] += vol / 4.0; w[ic] += vol / 4.0; w[id] += vol / 4.0;
                        }
                        double wSum = 0.0;
                        for (double v : w) wSum += v;
                        if (wSum > 0.0) {
                            for (double& v : w) v /= (wSum / nNodes);
                            m_flexNodeWeights[fb.m_bodyId] = w;
                        }
                    }
                }
            }

            hideFlexReplacedParts(result);
            if (auto* mdCur = getCVM->getModelData()) {
                if (auto* meshCur = mdCur->getMeshData()) {
                    std::vector<int> semiTransPids;
                    for (int pid : meshCur->getAllPartIds()) {
                        if (meshCur->getGeoPartMask(pid))
                            continue;
                        if (mPartData* part = meshCur->getPartData(pid)) {
                            if (part->getPartAlpha() < 255)
                                semiTransPids.push_back(pid);
                        }
                    }
                    if (!semiTransPids.empty()) {
                        getCVM->getPreRenderWidget()->getPreRender()->setTransparent(true, 1.0f);
                        getCVM->updatePartShowColor(getCVM->getPartType(), semiTransPids);
                        m_autoEnabledPartTransparency = true;
                    } else if (m_autoEnabledPartTransparency) {
                        getCVM->getPreRenderWidget()->getPreRender()->setTransparent(false, 1.0f);
                        getCVM->updatePartShowColor(getCVM->getPartType(), meshCur->getAllPartIds());
                        m_autoEnabledPartTransparency = false;
                    }
                }
            }
            showFlexDeformLegend(1.0);
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;

            auto* colorTable = getCVM->getPreRenderWidget()->getColorTableRender();
            const auto palette=legendPalette(colorTable);
            const auto* legendRGB=palette.data();
            const int legendCount=int(palette.size()/3);
            const int grayCount = std::max(2, legendCount);
            std::vector<unsigned char> unfocusedGrayRgb(static_cast<std::size_t>(grayCount) * 3u);
            for (int ci = 0; ci < grayCount; ++ci) {
                unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 0u] = 196;
                unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 1u] = 203;
                unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 2u] = 212;
            }
            for (const auto& fb : result->m_flexBodies) {
                if (fb.m_surfaceTris.isEmpty())
                    continue;
                const int nNodes = fb.m_nodeX0.size() / 3;
                QVector<QVector3D> nodes;
                nodes.reserve(nNodes);
                for (int i = 0; i < nNodes; ++i)
                    nodes.push_back(QVector3D(fb.m_nodeX0[3 * i], fb.m_nodeX0[3 * i + 1], fb.m_nodeX0[3 * i + 2]));
                QVector<uint32_t> tris;
                tris.reserve(fb.m_surfaceTris.size());
                for (int t : fb.m_surfaceTris)
                    tris.push_back(static_cast<uint32_t>(t));
                const QString key = QString::number(fb.m_bodyId);
                if (fb.m_bodyId <= -10000) {
                    continue;
                } else if (!inFlexScope(fb.m_bodyId)) {
                    flexRend->appendFlexBodyValue(key, nodes, tris, unfocusedGrayRgb.data(), grayCount);
                    flexRend->setFlexValueRange(key, 0.0, 100.0);
                } else if (legendRGB && legendCount >= 2) {
                    flexRend->appendFlexBodyValue(key, nodes, tris, legendRGB, legendCount);
                    flexRend->setFlexValueRange(key, 0.0, 100.0);
                } else {
                    static const unsigned char kFallbackBlueRgb[6] = { 89, 166, 242, 89, 166, 242 };
                    flexRend->appendFlexBodyValue(key, nodes, tris, kFallbackBlueRgb, 2);
                    flexRend->setFlexValueRange(key, 0.0, 100.0);
                }
            }
            m_flexBuiltForResult = result;
        }

        // 当结果集切换或显示物理量切换时，按需预计算模态应力/应变基并统计全程极值与峰值时刻
        if (!sameResult || m_flexStatsContourRef != qtyCode || m_flexMaxElastic.empty()) {
            m_flexMinElastic.clear();
            m_flexMaxElastic.clear();
            m_flexGlobalPeakFrame = -1;
            m_flexGlobalPeakTime = result->m_frames.empty() ? 0.0 : result->m_frames.front().m_time;
            m_flexGlobalPeakValue = 0.0;
            m_flexGlobalHotspotNode = -1;
            m_flexDominantModeNum = 0;
            m_flexDominantModePct = 0.0;
            double bestGlobalAbs = -1.0;

            for (const auto& fb : result->m_flexBodies) {
                const bool isCableMesh = (fb.m_bodyId <= -10000);
                if (!inFlexScope(fb.m_bodyId)) continue;
                if (isCableMesh) {
                    const auto set=m_cableFields.find(fb.m_bodyId);
                    if (cableQuantity && (set==m_cableFields.end() || !set->second.supports(qtyCode))) continue;
                    if (!cableQuantity && !totalDispMode && (qty!=MxMotionExt::FlexDynamicQuantity::VonMisesStress || !cableHasStress(fb)))
                        continue;
                    const int nNodes = fb.m_nodeX0.size() / 3;
                    double bMin = isStressStrain ? 1e300 : 0.0;
                    double bMax = isStressStrain ? -1e300 : 0.0;
                    int bPeakFrame = 0, bHotNode = 0;
                    for (int fi = 0; fi < fb.m_frames.size(); ++fi) {
                        const auto& fr = fb.m_frames[fi];
                        if (cableQuantity) {
                            const auto& field=set->second;
                            for (int e=0;e<field.elements;++e) {
                                const double val=field.get(qtyCode,fi,e);
                                bMin=std::min(bMin,val);
                                if (val>bMax) {bMax=val;bPeakFrame=fi;}
                            }
                        } else if (isStressStrain) {
                            for (int r = 0; r < fr.m_modalQ.size(); ++r) {
                                const double sv = fr.m_modalQ[r];
                                bMin = std::min(bMin, sv);
                                if (sv > bMax) { bMax = sv; bPeakFrame = fi; bHotNode = r; }
                            }
                        } else if (fr.m_nodePositions.size() == 3 * nNodes) {
                            for (int r = 0; r < nNodes; ++r) {
                                const double dx = fr.m_nodePositions[3 * r + 0] - fb.m_nodeX0[3 * r + 0];
                                const double dy = fr.m_nodePositions[3 * r + 1] - fb.m_nodeX0[3 * r + 1];
                                const double dz = fr.m_nodePositions[3 * r + 2] - fb.m_nodeX0[3 * r + 2];
                                const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
                                if (d > bMax) { bMax = d; bPeakFrame = fi; bHotNode = r; }
                            }
                        }
                    }
                    if (isStressStrain && bMin > bMax) { bMin = 0.0; bMax = 0.0; }
                    m_flexMinElastic[fb.m_bodyId] = bMin;
                    m_flexMaxElastic[fb.m_bodyId] = bMax;
                    const double candVal = (std::abs(bMax) >= std::abs(bMin)) ? bMax : bMin;
                    if (std::abs(candVal) > bestGlobalAbs) {
                        bestGlobalAbs = std::abs(candVal);
                        m_flexGlobalPeakValue = candVal;
                        m_flexGlobalPeakFrame = bPeakFrame;
                        if (bPeakFrame >= 0 && bPeakFrame < fb.m_frames.size())
                            m_flexGlobalPeakTime = fb.m_frames[bPeakFrame].m_time;
                        m_flexGlobalHotspotNode = -1;
                        m_flexDominantModeNum = 0;
                    }
                    continue;
                }
                if (cableQuantity) continue;
                if (isStressStrain) {
                    auto& basis = m_flexStressBases[fb.m_bodyId];
                    if (!basis) {
                        basis = MxMotionExt::getOrBuildModalStressBasis(
                            result, fb, getCVM->getModelData(), m_id);
                    }
                    double bMin = 0.0, bMax = 0.0;
                    int bPeakFrame = 0, bHotNode = 0;
                    if (basis && basis->isReady()) {
                        basis->computeTrajectoryExtremes(fb, qty, bMin, bMax, &bPeakFrame, &bHotNode);
                        const double candVal = (std::abs(bMax) >= std::abs(bMin)) ? bMax : bMin;
                        if (std::abs(candVal) > bestGlobalAbs) {
                            bestGlobalAbs = std::abs(candVal);
                            m_flexGlobalPeakValue = candVal;
                            m_flexGlobalPeakFrame = bPeakFrame;
                            if (bPeakFrame >= 0 && bPeakFrame < fb.m_frames.size())
                                m_flexGlobalPeakTime = fb.m_frames[bPeakFrame].m_time;
                            m_flexGlobalHotspotNode = basis->externalNodeIdFor(bHotNode);
                            const auto part = basis->computeModalParticipation(fb);
                            m_flexDominantModeNum = part.dominantModeNumber;
                            m_flexDominantModePct = part.dominantStressPct;
                        }
                    } else continue;
                    m_flexMinElastic[fb.m_bodyId] = bMin;
                    m_flexMaxElastic[fb.m_bodyId] = bMax;
                } else {
                    const auto wIt = m_flexNodeWeights.find(fb.m_bodyId);
                    const QVector<double> w = (wIt != m_flexNodeWeights.end()) ? wIt->second : QVector<double>();
                    int bestFi=0;
                    const double bMax = computeMaxElastic(fb, contourRef, w, &bestFi);
                    m_flexMinElastic[fb.m_bodyId] = 0.0;
                    m_flexMaxElastic[fb.m_bodyId] = bMax;
                    if (bMax > bestGlobalAbs) {
                        bestGlobalAbs = bMax;
                        m_flexGlobalPeakValue = bMax;
                        m_flexGlobalPeakFrame = bestFi;
                        if (bestFi >= 0 && bestFi < fb.m_frames.size())
                            m_flexGlobalPeakTime = fb.m_frames[bestFi].m_time;
                    }
                }
            }
            m_flexStatsResult = result;
            m_flexStatsFrameCount = result->getFrameCount();
            m_flexStatsTotalTime = result->getTotalTime();
            m_flexStatsContourRef = qtyCode;
            m_flexLegendShownMin = 0.0;
            m_flexLegendShownMax = -1.0;
            updateFlexPeakSummaryLabel();
        }

        struct PendingFlexDraw {
            int bodyId = -1;
            QString key;
            QVector<QVector3D> nodes;
            const QVector<int>* tris = nullptr;
            QVector<double> values;
            double bodyFrameMin = 0.0;
            double bodyFrameMax = 0.0;
            double bodyFullMin = 0.0;
            double bodyFullMax = 0.0;
            double mappedMin = 0.0;
            double mappedMax = 0.0;
        };
        std::vector<PendingFlexDraw> pendingDraws;
        pendingDraws.reserve(result->m_flexBodies.size());

        double frameMinE = 1e300;
        double frameMaxE = -1e300;
        bool hasAnyValues = false;

        for (const auto& fb : result->m_flexBodies) {
            if (fb.m_frames.isEmpty() || fb.m_surfaceTris.isEmpty())
                continue;

            int f1 = 0, f2 = 0;
            double alpha = 0.0;
            if (fb.m_frames.size() == result->m_frames.size()
                && frame1Idx >= 0 && frame1Idx < fb.m_frames.size()
                && frame2Idx >= 0 && frame2Idx < fb.m_frames.size()) {
                f1 = frame1Idx;
                f2 = frame2Idx;
                alpha = std::clamp(fraction, 0.0, 1.0);
            } else {
                auto it = std::lower_bound(
                    fb.m_frames.begin(), fb.m_frames.end(), m_currentAnimTime,
                    [](const auto& lhs, double t) { return lhs.m_time < t; });
                if (it == fb.m_frames.begin()) {
                    f1 = f2 = 0;
                    alpha = 0.0;
                } else if (it == fb.m_frames.end()) {
                    f1 = f2 = fb.m_frames.size() - 1;
                    alpha = 0.0;
                } else {
                    f2 = static_cast<int>(std::distance(fb.m_frames.begin(), it));
                    f1 = f2 - 1;
                    const double dt = fb.m_frames[f2].m_time - fb.m_frames[f1].m_time;
                    alpha = (dt > 1e-12) ? std::clamp((m_currentAnimTime - fb.m_frames[f1].m_time) / dt, 0.0, 1.0) : 0.0;
                }
            }

            const auto& frame1 = fb.m_frames[f1];
            const auto& frame2 = fb.m_frames[f2];
            const bool blend = (f1 != f2 && alpha > 1e-4 && alpha < 0.9999);
            const auto& singleFrame = (alpha >= 0.9999) ? frame2 : frame1;

            const int N = fb.m_nodeX0.size() / 3;
            const int K = fb.m_nInterfaces;
            const int m = fb.m_nModes;
            const int cols = 6 * K + m;
            const bool hasModalPsi = (K > 0 && m > 0 && fb.m_psi.size() == (qint64)3 * N * cols
                                      && frame1.m_interfacePose.size() >= 7 * K
                                      && frame2.m_interfacePose.size() >= 7 * K
                                      && fb.m_interfacePose0.size() >= 7 * K);
            const bool hasDirectNodes = (frame1.m_nodePositions.size() == 3 * N
                                         && frame2.m_nodePositions.size() == 3 * N);
            if (!hasModalPsi && !hasDirectNodes)
                continue;

            QVector<QVector3D> nodes(N);
            QVector<double> contourValues(N, 0.0);

            if (hasModalPsi) {
                QVector<double> qInterp(m, 0.0);
                for (int i = 0; i < m; ++i) {
                    const double q1 = (i < frame1.m_modalQ.size()) ? frame1.m_modalQ[i] : 0.0;
                    const double q2 = (i < frame2.m_modalQ.size()) ? frame2.m_modalQ[i] : q1;
                    qInterp[i] = blend ? ((1.0 - alpha) * q1 + alpha * q2) : ((alpha >= 0.9999) ? q2 : q1);
                }

                const double* p0 = fb.m_interfacePose0.constData();
                const double* p1 = frame1.m_interfacePose.constData();
                const double* p2 = frame2.m_interfacePose.constData();
                const QVector3D bodyPos0(p0[0], p0[1], p0[2]);
                const QQuaternion bodyQuat0(p0[3], p0[4], p0[5], p0[6]);
                const QVector3D pos1(p1[0], p1[1], p1[2]);
                const QVector3D pos2(p2[0], p2[1], p2[2]);
                const QQuaternion quat1(p1[3], p1[4], p1[5], p1[6]);
                const QQuaternion quat2(p2[3], p2[4], p2[5], p2[6]);
                const QVector3D bodyPosT = blend
                    ? (pos1 * static_cast<float>(1.0 - alpha) + pos2 * static_cast<float>(alpha))
                    : ((alpha >= 0.9999) ? pos2 : pos1);
                const QQuaternion bodyQuatT = blend
                    ? QQuaternion::slerp(quat1, quat2, static_cast<float>(alpha))
                    : ((alpha >= 0.9999) ? quat2 : quat1);
                const QQuaternion dq = bodyQuatT * bodyQuat0.conjugated();

                const double* psi = fb.m_psi.constData();
                const int modStart = 6 * K;
                for (int r = 0; r < N; ++r) {
                    const QVector3D x0(fb.m_nodeX0[3 * r], fb.m_nodeX0[3 * r + 1], fb.m_nodeX0[3 * r + 2]);
                    const QVector3D rigid = dq.rotatedVector(x0 - bodyPos0) + bodyPosT;
                    double ex = 0, ey = 0, ez = 0;
                    const double* rowX = psi + (size_t)(3 * r) * cols + modStart;
                    const double* rowY = rowX + cols;
                    const double* rowZ = rowY + cols;
                    for (int c = 0; c < m; ++c) {
                        ex += rowX[c] * qInterp[c];
                        ey += rowY[c] * qInterp[c];
                        ez += rowZ[c] * qInterp[c];
                    }
                    nodes[r] = rigid + dq.rotatedVector(QVector3D(ex, ey, ez));
                    contourValues[r] = totalDispMode
                        ? static_cast<double>((nodes[r] - x0).length())
                        : std::sqrt(ex * ex + ey * ey + ez * ez);
                }
            } else {
                QVector<QVector3D> xt1(N), xt2;
                for (int r = 0; r < N; ++r) {
                    const auto& src = blend ? frame1 : singleFrame;
                    xt1[r] = QVector3D(src.m_nodePositions[3 * r], src.m_nodePositions[3 * r + 1], src.m_nodePositions[3 * r + 2]);
                }
                if (blend) {
                    xt2.resize(N);
                    for (int r = 0; r < N; ++r) {
                        xt2[r] = QVector3D(frame2.m_nodePositions[3 * r], frame2.m_nodePositions[3 * r + 1], frame2.m_nodePositions[3 * r + 2]);
                        nodes[r] = xt1[r] * static_cast<float>(1.0 - alpha) + xt2[r] * static_cast<float>(alpha);
                    }
                } else {
                    nodes = xt1;
                }

                const bool isCableMesh = (fb.m_bodyId <= -10000);
                const bool isImportedMnf = (!isCableMesh && K == 0 && fb.m_interfacePose0.size() >= 7);
                if (isStressStrain) {
                    // 动态应力/应变场统一在后方由预计算模态应力/应变基（或线缆逐顶点应力）恢复
                } else if (totalDispMode || isCableMesh) {
                    for (int r = 0; r < N; ++r) {
                        const Eigen::Map<const Eigen::Vector3d> x0(fb.m_nodeX0.constData() + 3 * r);
                        const Eigen::Map<const Eigen::Vector3d> first(singleFrame.m_nodePositions.constData() + 3 * r);
                        Eigen::Vector3d displacement = first - x0;
                        if (blend) {
                            const Eigen::Map<const Eigen::Vector3d> last(frame2.m_nodePositions.constData() + 3 * r);
                            displacement += alpha * (last - first);
                        }
                        contourValues[r] = displacement.norm();
                    }
                } else if (contourRef == 2) {
                    contourValues = mnfLocalDisplacement(fb, singleFrame, blend ? &frame2 : nullptr, alpha);
                } else if (isImportedMnf && singleFrame.m_interfacePose.size() >= 7) {
                    const bool hasModal1 = (m > 0 && fb.m_psi.size() == static_cast<qint64>(3) * N * m && singleFrame.m_modalQ.size() == m);
                    const bool hasModal2 = (m > 0 && fb.m_psi.size() == static_cast<qint64>(3) * N * m
                                            && frame1.m_modalQ.size() == m && frame2.m_modalQ.size() == m);
                    if (blend && frame2.m_interfacePose.size() >= 7) {
                        const QVector<double> c1 = hasModal2
                            ? computeImportedMnfModalElasticValues(fb, frame1.m_modalQ, frame1.m_interfacePose)
                            : computeImportedMnfElasticValues(fb.m_nodeX0, fb.m_interfacePose0, frame1.m_interfacePose, frame1.m_nodePositions);
                        const QVector<double> c2 = hasModal2
                            ? computeImportedMnfModalElasticValues(fb, frame2.m_modalQ, frame2.m_interfacePose)
                            : computeImportedMnfElasticValues(fb.m_nodeX0, fb.m_interfacePose0, frame2.m_interfacePose, frame2.m_nodePositions);
                        for (int r = 0; r < N; ++r)
                            contourValues[r] = (1.0 - alpha) * c1[r] + alpha * c2[r];
                    } else {
                        contourValues = hasModal1
                            ? computeImportedMnfModalElasticValues(fb, singleFrame.m_modalQ, singleFrame.m_interfacePose)
                            : computeImportedMnfElasticValues(fb.m_nodeX0, fb.m_interfacePose0, singleFrame.m_interfacePose, singleFrame.m_nodePositions);
                    }
                } else {
                    // 独立多接口全有限元（AutoFlex Independent）：采用质量加权 Umeyama 刚体运动剥离，
                    // 先在各采样帧剥离刚体转动平移后再做时间插值，避免大转动引入弦向伪应变与单端悬臂假象
                    const auto wIt = m_flexNodeWeights.find(fb.m_bodyId);
                    const QVector<double> w = (wIt != m_flexNodeWeights.end()) ? wIt->second : QVector<double>();
                    const QVector<double> c1 = mMotionFlexBridge::nxContourValues(fb.m_nodeX0, singleFrame.m_nodePositions, w, nullptr);
                    if (blend) {
                        const QVector<double> c2 = mMotionFlexBridge::nxContourValues(fb.m_nodeX0, frame2.m_nodePositions, w, nullptr);
                        for (int r = 0; r < N; ++r)
                            contourValues[r] = (1.0 - alpha) * c1[r] + alpha * c2[r];
                    } else {
                        contourValues = c1;
                    }
                }
            }

            if (cableQuantity) {
                contourValues.resize(N);
                const auto set=m_cableFields.find(fb.m_bodyId);
                const double fractionShown=blend?alpha:(alpha>=.9999?1.:0.);
                if (set==m_cableFields.end() || !set->second.project(qtyCode,f1,f2,fractionShown,contourValues))
                    contourValues.clear();
            } else if (isStressStrain) {
                contourValues.fill(0.0, N);
                if (fb.m_bodyId <= -10000) {
                    const int s1 = frame1.m_modalQ.size();
                    const int s2 = frame2.m_modalQ.size();
                    for (int r = 0; r < N; ++r) {
                        const double v1 = (r < s1) ? frame1.m_modalQ[r] : 0.0;
                        const double v2 = (r < s2) ? frame2.m_modalQ[r] : v1;
                        contourValues[r] = blend ? ((1.0 - alpha) * v1 + alpha * v2) : ((alpha >= 0.9999) ? v2 : v1);
                    }
                } else {
                    auto bIt = m_flexStressBases.find(fb.m_bodyId);
                    if (bIt == m_flexStressBases.end() || !bIt->second) {
                        m_flexStressBases[fb.m_bodyId] = MxMotionExt::getOrBuildModalStressBasis(
                            result, fb, getCVM->getModelData(), m_id);
                        bIt = m_flexStressBases.find(fb.m_bodyId);
                    }
                    if (bIt != m_flexStressBases.end() && bIt->second && bIt->second->isReady() && m > 0) {
                        Eigen::VectorXd qVec = Eigen::VectorXd::Zero(m);
                        for (int c = 0; c < m; ++c) {
                            const double q1 = (c < frame1.m_modalQ.size()) ? frame1.m_modalQ[c] : 0.0;
                            const double q2 = (c < frame2.m_modalQ.size()) ? frame2.m_modalQ[c] : q1;
                            qVec(c) = blend ? ((1.0 - alpha) * q1 + alpha * q2) : ((alpha >= 0.9999) ? q2 : q1);
                        }
                        bIt->second->evaluateField(qVec, qty, contourValues);
                    }
                }
            }

            const bool valid=m_flexMinElastic.find(fb.m_bodyId)!=m_flexMinElastic.end();
            if (fb.m_bodyId<=-10000 && (!valid ||
                (isStressStrain && !cableQuantity && (frame1.m_modalQ.size()!=N || frame2.m_modalQ.size()!=N))))
                contourValues.clear();
            double bMin = 1e300;
            double bMax = -1e300;
            bool bHasVal = false;
            const QVector<bool> surfMask = buildSurfaceVertexMask(N, fb.m_surfaceTris);
            for (int r = 0; valid && r < contourValues.size(); ++r) {
                if (!surfMask.isEmpty() && r < surfMask.size() && !surfMask[r])
                    continue;
                const double v = contourValues[r];
                bMin = std::min(bMin, v);
                bMax = std::max(bMax, v);
                bHasVal = true;
            }
            if (!bHasVal) {
                bMin = 0.0;
                bMax = 0.0;
            } else {
                if (!signedQty)
                    bMax = std::max(0.0, bMax);
                frameMinE = std::min(frameMinE, bMin);
                frameMaxE = std::max(frameMaxE, bMax);
                hasAnyValues = true;
            }
            const auto minIt = m_flexMinElastic.find(fb.m_bodyId);
            const auto maxIt = m_flexMaxElastic.find(fb.m_bodyId);
            const double bFullMin = (minIt != m_flexMinElastic.end()) ? minIt->second : bMin;
            const double bFullMax = (maxIt != m_flexMaxElastic.end()) ? maxIt->second : bMax;
            pendingDraws.push_back({ fb.m_bodyId, QString::number(fb.m_bodyId), std::move(nodes), &fb.m_surfaceTris, std::move(contourValues), bMin, bMax, bFullMin, bFullMax, 0.0, 0.0 });
        }

        if (!hasAnyValues) {
            frameMinE = 0.0;
            frameMaxE = 0.0;
        }

        double fullMinE = signedQty ? 1e300 : 0.0;
        double fullMaxE = signedQty ? -1e300 : 0.0;
        for (const auto& kv : m_flexMinElastic)
            fullMinE = std::min(fullMinE, kv.second);
        for (const auto& kv : m_flexMaxElastic)
            fullMaxE = std::max(fullMaxE, kv.second);
        if (fullMinE > fullMaxE) {
            fullMinE = 0.0;
            fullMaxE = 0.0;
        }

        const bool adaptive = m_chkFlexAdaptiveScale && m_chkFlexAdaptiveScale->isChecked();
        // 物理零场与浮点残差死区保护：避免静止帧把机器精度残差放大渲染为红蓝花斑
        const double absNoiseFloor = MxMotionExt::isStrainQuantity(qty) ? 1e-13
            : (MxMotionExt::isStressQuantity(qty) ? 1e-8 : 1e-10);

        const auto resolveRange = [&](double fMin, double fMax, double totalMin, double totalMax, double& outMin, double& outMax) {
            if (qty==MxMotionExt::FlexDynamicQuantity::CableBendUse) {
                outMin=0.;outMax=100.;return;
            }
            if (signedQty) {
                const double totalAbs = std::max(std::abs(totalMin), std::abs(totalMax));
                const double quietFloor = std::max(absNoiseFloor, totalAbs * 1e-3);
                if (totalAbs <= absNoiseFloor) {
                    outMin = 0.0;
                    outMax = 0.0;
                } else if (adaptive) {
                    const double fAbs = std::max(std::abs(fMin), std::abs(fMax));
                    if (fAbs <= quietFloor) {
                        outMin = totalMin;
                        outMax = totalMax;
                    } else if (fMax > fMin + absNoiseFloor) {
                        outMin = fMin;
                        outMax = fMax;
                    } else {
                        outMin = std::min(0.0, fMin);
                        outMax = std::max(0.0, fMax);
                    }
                } else {
                    outMin = totalMin;
                    outMax = totalMax;
                }
            } else {
                const double quietFloor = std::max(absNoiseFloor, totalMax * 1e-3);
                if (totalMax <= absNoiseFloor) {
                    outMin = 0.0;
                    outMax = 0.0;
                } else if (adaptive) {
                    if (fMax <= quietFloor) {
                        outMin = 0.0;
                        outMax = totalMax;
                    } else {
                        outMin = (fMax > fMin + absNoiseFloor) ? fMin : 0.0;
                        outMax = fMax;
                    }
                } else {
                    outMin = 0.0;
                    outMax = totalMax;
                }
            }
        };

        double dispMin = 0.0;
        double dispMax = 0.0;
        if (scopeMode == -2) {
            // 各柔体独立归一化：每个柔体按自身物理量程映射到 [0, 100]，色标显示 0% ~ 100%
            dispMin = 0.0;
            dispMax = 100.0;
            for (auto& draw : pendingDraws) {
                double bDispMin = 0.0;
                double bDispMax = 0.0;
                resolveRange(draw.bodyFrameMin, draw.bodyFrameMax, draw.bodyFullMin, draw.bodyFullMax, bDispMin, bDispMax);
                draw.mappedMin = bDispMin;
                draw.mappedMax = bDispMax;
                if (draw.bodyId <= -10000)
                    continue;
                const double bSpan = bDispMax - bDispMin;
                QVector<double> gpuValues(draw.values.size(), 0.0);
                if (bSpan > absNoiseFloor) {
                    const double invSpan = 100.0 / bSpan;
                    for (int i = 0; i < draw.values.size(); ++i)
                        gpuValues[i] = std::clamp((draw.values[i] - bDispMin) * invSpan, 0.0, 100.0);
                }
                flexRend->updateFlexValues(draw.key, draw.nodes, gpuValues);
                flexRend->setFlexValueRange(draw.key, 0.0, 100.0);
            }
        } else {
            double scopeFrameMin = frameMinE;
            double scopeFrameMax = frameMaxE;
            double scopeFullMin = fullMinE;
            double scopeFullMax = fullMaxE;
            if (scopeMode != -1) {
                bool foundScope = false;
                scopeFrameMin = 1e300;
                scopeFrameMax = -1e300;
                scopeFullMin = signedQty ? 1e300 : 0.0;
                scopeFullMax = signedQty ? -1e300 : 0.0;
                for (const auto& draw : pendingDraws) {
                    if (!inFlexScope(draw.bodyId) || draw.values.isEmpty() || !m_flexMaxElastic.count(draw.bodyId))
                        continue;
                    foundScope = true;
                    scopeFrameMin = std::min(scopeFrameMin, draw.bodyFrameMin);
                    scopeFrameMax = std::max(scopeFrameMax, draw.bodyFrameMax);
                    scopeFullMin = std::min(scopeFullMin, draw.bodyFullMin);
                    scopeFullMax = std::max(scopeFullMax, draw.bodyFullMax);
                }
                if (!foundScope) {
                    scopeFrameMin = 0.0;
                    scopeFrameMax = 0.0;
                    scopeFullMin = 0.0;
                    scopeFullMax = 0.0;
                }
            }
            resolveRange(scopeFrameMin, scopeFrameMax, scopeFullMin, scopeFullMax, dispMin, dispMax);
            const double span = dispMax - dispMin;
            // 将标量线性归一化至 [0, 100] 送入 GPU，规避底层着色器/接口对极小原始值的截断下限
            for (auto& draw : pendingDraws) {
                draw.mappedMin = dispMin;
                draw.mappedMax = dispMax;
                if (draw.bodyId <= -10000)
                    continue;
                QVector<double> gpuValues(draw.values.size(), 0.0);
                if (inFlexScope(draw.bodyId) && span > absNoiseFloor) {
                    const double invSpan = 100.0 / span;
                    for (int i = 0; i < draw.values.size(); ++i)
                        gpuValues[i] = std::clamp((draw.values[i] - dispMin) * invSpan, 0.0, 100.0);
                }
                flexRend->updateFlexValues(draw.key, draw.nodes, gpuValues);
                flexRend->setFlexValueRange(draw.key, 0.0, 100.0);
            }
        }

        auto* colorTable = getCVM->getPreRenderWidget()->getColorTableRender();
        std::vector<unsigned char> framePalette;
        if (colorTable) {
            colorTable->setVisiable(hasAnyValues);
            const double maxRef = std::max({std::abs(dispMin), std::abs(dispMax), std::abs(m_flexLegendShownMin), std::abs(m_flexLegendShownMax)});
            const double eps = std::max(1e-18, maxRef * 1e-6);
            // 低视口沿可见三轴的包围框贴左下，避让色标。轴向、球和鼠标拾取保持原样。
            auto* surface=getCVM->getPreRenderWidget();
            const bool tight=hasAnyValues && surface->height()<260;
            if (tight!=surface->property("mxCompactMotionAxis").toBool()) {
                if (auto axis=surface->GetAxisWindow()) axis->SetViewportActive(!tight);
                surface->setProperty("mxCompactMotionAxis",tight);
            }
            if (m_flexLegendShownMax < m_flexLegendShownMin
                || int(colorTable->GetValue().size())!=flexLegendBands(getCVM->getPreRenderWidget())+1
                || std::abs(dispMax - m_flexLegendShownMax) > eps
                || std::abs(dispMin - m_flexLegendShownMin) > eps) {
                m_flexLegendShownMin = dispMin;
                m_flexLegendShownMax = dispMax;
                updateFlexLegendValues(dispMin, dispMax);
            }
            framePalette=legendPalette(colorTable);
            const auto* legendRGB=framePalette.data();
            const int legendCount=int(framePalette.size()/3);
            if (legendRGB && legendCount >= 2) {
                std::vector<unsigned char> unfocusedGrayRgb(static_cast<std::size_t>(legendCount) * 3u);
                for (int ci = 0; ci < legendCount; ++ci) {
                    unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 0u] = 196;
                    unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 1u] = 203;
                    unfocusedGrayRgb[static_cast<std::size_t>(ci) * 3u + 2u] = 212;
                }
                for (const auto& draw : pendingDraws) {
                    if (draw.bodyId <= -10000)
                        continue;
                    if (!inFlexScope(draw.bodyId) || !m_flexMaxElastic.count(draw.bodyId))
                        flexRend->updateFlexColorTable(draw.key, unfocusedGrayRgb.data(), legendCount);
                    else
                        flexRend->updateFlexColorTable(draw.key, legendRGB, legendCount);
                }
            }
        }

        // 回放直接使用求解导出的三角形，保留扁平截面、扭转和圆弧切点。
        static const unsigned char kDefaultJetRgb[15] = {
            0, 0, 255,   0, 255, 255,   0, 255, 0,   255, 255, 0,   255, 0, 0
        };
        const auto* cableLut=framePalette.empty()?kDefaultJetRgb:framePalette.data();
        const int cableLutCount=framePalette.empty()?5:int(framePalette.size()/3);
        QVector<MxMotionExt::CableScene::FrameSurface> frame;
        for (const auto& draw:pendingDraws) {
            if (draw.bodyId>-10000 || !draw.tris) continue;
            const bool active=inFlexScope(draw.bodyId) && !draw.values.isEmpty();
            frame.append(MxMotionExt::CableScene::FrameSurface{draw.bodyId,&draw.nodes,draw.tris,
                active?&draw.values:nullptr,draw.mappedMin,draw.mappedMax});
        }
        MxMotionExt::CableScene::FrameMarks marks;
        if (m_cableReview && getCVM->getModelData() && !result->m_frames.empty()) {
            const int index=fraction<.5?frame1Idx:frame2Idx;
            QSet<int> selected;
            for (const auto& f:frame)
                if (f.body<=-10000 && f.body>-20000 && inFlexScope(f.body))
                    selected.insert(-10000-f.body);
            const int model=getCVM->getModelData()->getModelDataID();
            const auto* rec=MxMotionExt::MotionModelStore::instance().findRecord(model);
            marks=m_cableReview->display(rec,m_id,scopeMode,selected,index,result->m_frames.size(),
                                           result->m_frames.at(index).m_time,m_currentAnimTime);
        }
        MxMotionExt::CableScene::paintFrame(getCVM->getPreRenderWidget(),frame,cableLut,cableLutCount,marks);
    }

#endif

    void mMotionAnimationPanel::refreshMarkerTraceList()
    {
        if (!m_foldMarkerTrace)
            return;

        qDeleteAll(m_markerTraceCheckBoxes);
        m_markerTraceCheckBoxes.clear();

        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData())) {
            m_foldMarkerTrace->refreshLayout();
            return;
        }

        auto scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario).getData(m_id);
        if (!scenario) {
            m_foldMarkerTrace->refreshLayout();
            return;
        }

        int row = 0;
        auto& markerManager = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionMarkerManager>(Physical_MotionMarker);
        for (int markerId : markerManager.getAllIDs()) {
            auto* marker = markerManager.getData(markerId);
            if (!marker)
                continue;

            QCheckBox* checkBox = new QCheckBox(marker->getName(), m_foldMarkerTrace);
            checkBox->setProperty("mxMarkerId",markerId);
            checkBox->setToolTip(marker->getName());
            checkBox->setChecked(scenario->isTrackingMarker(markerId));
            m_foldMarkerTrace->insertRow(row, checkBox);
            m_markerTraceCheckBoxes.push_back(checkBox);

            connect(checkBox, &QCheckBox::toggled, this, [this, markerId](bool checked) {
                if (!getCVM || !getCVM->getModelData())
                    return;
                auto* liveScenario = MxMotionExt::mxMotionModel(getCVM->getModelData())
                    ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
                    .getData(m_id);
                if (!liveScenario)
                    return;
                if (checked)
                    liveScenario->addTrackedMarkerId(markerId);
                else
                    liveScenario->removeTrackedMarkerId(markerId);

                rebuildMarkerTraces();
                });
            ++row;
        }

        MotionTraceLegend::update(m_markerTraceCheckBoxes, MotionTraceLegend::colors(scenario->getTrackedMarkerIds()));
        // 测点列表排在两个操作按钮之前。
        m_foldMarkerTrace->refreshLayout();
    }

    void mMotionAnimationPanel::rebuildMarkerTraces()
    {
        clearMarkerTraces();
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !getCVM->getPreRenderWidget() ||
            !m_motionResultData || m_motionResultData->m_frames.empty())
            return;

        auto scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario).getData(m_id);
        if (!scenario)
            return;

        auto commonShapeRender = getCVM->getPreRenderWidget()->getCommonShapeRender();
        if (!commonShapeRender)
            return;
        m_renderedTraceMarkerIds.clear();
        const auto palette = MotionTraceLegend::colors(scenario->getTrackedMarkerIds());
        MotionTraceLegend::update(m_markerTraceCheckBoxes, palette);
        for (int markerId : scenario->getTrackedMarkerIds()) {
            QVector<QVector3D> points;
            if (mMotionResultQueryService::getMarkerPositions(
                m_motionResultData, markerId, points)) {
                commonShapeRender->appendPoint(
                    QString("markerTrace_%1").arg(markerId),
                    points,
                    MotionTraceLegend::rgb(palette.value(markerId)),
                    3.0f);
                m_renderedTraceMarkerIds.insert(markerId);
            }
        }

        updateMarkerTraceCurrentPoints();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionAnimationPanel::updateMarkerTraceCurrentPoints()
    {
        auto commonShapeRender = getCVM && getCVM->getPreRenderWidget()
            ? getCVM->getPreRenderWidget()->getCommonShapeRender()
            : nullptr;
        if (!commonShapeRender || !m_motionResultData || m_motionResultData->m_frames.empty())
            return;

        std::set<int> currentIds = m_renderedCurrentMarkerIds;
        m_renderedCurrentMarkerIds.clear();
        for (int markerId : currentIds) {
            commonShapeRender->deletePoint(QString("markerTraceCurrent_%1").arg(markerId));
        }

        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        auto scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario).getData(m_id);
        if (!scenario)
            return;

        const auto palette = MotionTraceLegend::colors(scenario->getTrackedMarkerIds());
        for (int markerId : scenario->getTrackedMarkerIds()) {
            mMotionResultQueryService::MarkerPosition currentPosition;
            if (!mMotionResultQueryService::getMarkerPosition(
                m_motionResultData, markerId, m_currentAnimTime, currentPosition))
                continue;

            const QVector3D position = currentPosition.position;
            commonShapeRender->appendPoint(
                QString("markerTraceCurrent_%1").arg(markerId),
                { position },
                MotionTraceLegend::rgb(palette.value(markerId).darker(128)),
                8.0f);
            m_renderedCurrentMarkerIds.insert(markerId);
        }
    }

    void mMotionAnimationPanel::clearMarkerTraces()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !getCVM->getPreRenderWidget() ||
            !getCVM->getPreRenderWidget()->getCommonShapeRender())
            return;

        auto commonShapeRender = getCVM->getPreRenderWidget()->getCommonShapeRender();
        auto& markerManager = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionMarkerManager>(Physical_MotionMarker);
        std::set<int> traceIds = m_renderedTraceMarkerIds;
        m_renderedTraceMarkerIds.clear();
        for (int markerId : markerManager.getAllIDs()) {
            traceIds.insert(markerId);
        }

        auto scenario = MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario).getData(m_id);
        if (scenario) {
            for (int markerId : scenario->getTrackedMarkerIds()) {
                traceIds.insert(markerId);
            }
        }

        for (int markerId : traceIds) {
            commonShapeRender->deletePoint(QString("markerTrace_%1").arg(markerId));
            commonShapeRender->deletePoint(QString("markerTraceCurrent_%1").arg(markerId));
        }

        getCVM->getPreRenderWidget()->updatePaint();
    }

    bool mMotionAnimationPanel::exportCurrentFrameImage(
        const QString& filePath,
        double scaleFactor,
        bool overlayTimeStamp,
        QString* outError)
    {
        renderCurrentFrame();
        QString stamp;
        if (overlayTimeStamp)
        {
            QString scenName;
            if (m_id >= 0 && getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData()))
            {
                if (auto* sc = MxMotionExt::mxMotionModel(getCVM->getModelData())
                                   ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
                                   .getData(m_id))
                {
                    scenName = sc->getName().trimmed();
                }
            }
            const bool hasFlex = m_motionResultData && !m_motionResultData->m_flexBodies.isEmpty();
            const QString qtyText = (hasFlex && m_cmbFlexContourRef) ? m_cmbFlexContourRef->currentText().trimmed() : QString();
            QStringList parts;
            if (!scenName.isEmpty()) parts << scenName;
            if (!qtyText.isEmpty()) parts << qtyText;
            parts << QStringLiteral("t = %1 s").arg(animationSeconds(m_currentAnimTime));
            stamp = parts.join(QStringLiteral("  |  "));
        }
        return MxMotionExt::MotionMediaExporter::exportViewportImageToFile(
            filePath, scaleFactor, stamp, outError);
    }

    bool mMotionAnimationPanel::exportAnimationToFile(
        const QString& filePath,
        int fps,
        int maxOutputFrames,
        double scaleFactor,
        bool overlayTimeStamp,
        QString* outError)
    {
        auto* liveRes = refreshLiveResultPointer();
        if (!canPlayResult(liveRes))
        {
            if (outError)
                *outError = QStringLiteral("当前求解方案尚无有效的多帧运动结果，请先完成动力学或运动学求解。");
            return false;
        }

        const bool wasPlaying = m_isPlaying;
        onPauseClicked();
        const double savedAnimTime = m_currentAnimTime;

        QString prefix;
        if (m_id >= 0 && getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData()))
        {
            if (auto* sc = MxMotionExt::mxMotionModel(getCVM->getModelData())
                               ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
                               .getData(m_id))
            {
                prefix = sc->getName().trimmed();
            }
        }
        if (!liveRes->m_flexBodies.isEmpty() && m_cmbFlexContourRef)
        {
            const QString qty = m_cmbFlexContourRef->currentText().trimmed();
            if (!qty.isEmpty())
                prefix = prefix.isEmpty() ? qty : (prefix + QStringLiteral(" | ") + qty);
        }

        MxMotionExt::AnimationExportOptions opts;
        opts.filePath = filePath;
        opts.fps = std::clamp(fps, 1, 60);
        opts.totalOutputFrames = std::clamp(maxOutputFrames, 2, std::max(2, liveRes->getFrameCount()));
        opts.scaleFactor = std::clamp(scaleFactor, 0.5, 4.0);
        opts.startTimeSec = liveRes->m_frames.front().m_time;
        opts.endTimeSec = liveRes->m_frames.back().m_time;
        opts.overlayTimeStamp = overlayTimeStamp;
        opts.overlayPrefix = prefix;

        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        std::unique_ptr<QProgressDialog> prog;
        if (!silentUi)
        {
            prog = std::make_unique<QProgressDialog>(
                QStringLiteral("正在逐帧渲染三维运动与云图并编码动画..."),
                QStringLiteral("取消"),
                0,
                opts.totalOutputFrames,
                MxMotionExt::motionDialogParent(this));
            prog->setWindowTitle(QStringLiteral("导出高性能动画"));
            prog->setWindowModality(Qt::WindowModal);
            prog->setMinimumDuration(0);
        }

        const bool ok = MxMotionExt::MotionMediaExporter::exportAnimationSequence(
            opts,
            [this, &opts](double simT, int, int) -> QImage {
                setCurrentTime(simT);
                return MxMotionExt::MotionMediaExporter::captureActiveViewportImage(
                    opts.scaleFactor, opts.targetWidth, opts.targetHeight, QString());
            },
            outError,
            [&prog](int done, int total) -> bool {
                if (!prog)
                    return true;
                prog->setMaximum(total);
                prog->setValue(done);
                QCoreApplication::processEvents();
                return !prog->wasCanceled();
            });

        setCurrentTime(savedAnimTime);
        if (wasPlaying)
            onPlayClicked();
        return ok;
    }

    void mMotionAnimationPanel::onExportImageClicked()
    {
        onPauseClicked();
        QString scenName;
        if (m_id >= 0 && getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData()))
        {
            if (auto* sc = MxMotionExt::mxMotionModel(getCVM->getModelData())
                               ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario)
                               .getData(m_id))
            {
                scenName = sc->getName().trimmed();
            }
        }
        const bool hasFlex = m_motionResultData && !m_motionResultData->m_flexBodies.isEmpty();
        const QString qtyText = (hasFlex && m_cmbFlexContourRef) ? m_cmbFlexContourRef->currentText().trimmed() : QString();
        QStringList parts;
        if (!scenName.isEmpty()) parts << scenName;
        if (!qtyText.isEmpty()) parts << qtyText;
        if (m_motionResultData && m_motionResultData->getFrameCount() > 0)
            parts << QStringLiteral("t = %1 s").arg(animationSeconds(m_currentAnimTime));

        MxMotionExt::MotionMediaExporter::exportViewportImageInteractive(
            this,
            scenName.isEmpty() ? QStringLiteral("motion_viewport") : scenName,
            parts.join(QStringLiteral("  |  ")));
    }

    void mMotionAnimationPanel::onExportAnimationClicked()
    {
        auto* liveRes = refreshLiveResultPointer();
        QWidget* hostParent = MxMotionExt::motionDialogParent(this);
        if (!canPlayResult(liveRes))
        {
            MechMainWindow::mFramelessMessageBox::information(
                hostParent,
                QStringLiteral("导出动画"),
                QStringLiteral("当前求解方案尚无多帧运动结果，请先完成求解后再导出动画。"));
            return;
        }

        onPauseClicked();

        QDialog dlg(hostParent);
        dlg.setWindowTitle(QStringLiteral("导出高性能运动与云图动画"));
        dlg.setModal(true);
        dlg.setMinimumWidth(430);

        auto* rootLay = new QVBoxLayout(&dlg);
        rootLay->setContentsMargins(14, 12, 14, 12);
        rootLay->setSpacing(10);

        auto* form = new QFormLayout();
        form->setSpacing(8);

        auto* cmbFmt = new QComboBox(&dlg);
        cmbFmt->addItem(QStringLiteral("MP4 高清视频 — H.264 编码 (*.mp4)"), QStringLiteral("mp4"));
        cmbFmt->addItem(QStringLiteral("GIF 动态演示图 — 汇报/文档内嵌 (*.gif)"), QStringLiteral("gif"));
        cmbFmt->addItem(QStringLiteral("AVI 无损未压缩视频 (*.avi)"), QStringLiteral("avi"));
        cmbFmt->addItem(QStringLiteral("PNG 无损逐帧图集 (*.png)"), QStringLiteral("png"));
        form->addRow(QStringLiteral("输出格式:"), cmbFmt);

        auto* cmbFps = new QComboBox(&dlg);
        for (int f : {15, 24, 25, 30, 60})
            cmbFps->addItem(QStringLiteral("%1 fps").arg(f), f);
        cmbFps->setCurrentIndex(2); // 25 fps
        form->addRow(QStringLiteral("视频帧率:"), cmbFps);

        const int totalSimFrames = liveRes->getFrameCount();
        auto* spbFrames = new QSpinBox(&dlg);
        spbFrames->setRange(2, std::min(1800, std::max(2, totalSimFrames)));
        spbFrames->setValue(std::clamp(totalSimFrames, 2, 120));
        spbFrames->setSuffix(QStringLiteral(" 帧（共 %1 求解帧）").arg(totalSimFrames));
        form->addRow(QStringLiteral("导出采样帧数:"), spbFrames);

        auto* cmbScale = new QComboBox(&dlg);
        cmbScale->addItem(QStringLiteral("1.0× 当前视口原生分辨率"), 1.0);
        cmbScale->addItem(QStringLiteral("1.5× 高清增强采样"), 1.5);
        cmbScale->addItem(QStringLiteral("2.0× 双倍超清采样"), 2.0);
        form->addRow(QStringLiteral("画面清晰度:"), cmbScale);

        auto* chkStamp = new QCheckBox(QStringLiteral("叠加物理时间、工况名称与云图物理量水印"), &dlg);
        chkStamp->setChecked(true);
        form->addRow(chkStamp);

        auto* lblEst = new QLabel(&dlg);
        auto updateEst = [lblEst, cmbFps, spbFrames]() {
            const int fps = std::max(1, cmbFps->currentData().toInt());
            const double sec = static_cast<double>(spbFrames->value()) / static_cast<double>(fps);
            lblEst->setText(QStringLiteral("预计输出视频时长：约 %1 秒").arg(sec, 0, 'f', 1));
        };
        QObject::connect(cmbFps, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, updateEst);
        QObject::connect(spbFrames, qOverload<int>(&QSpinBox::valueChanged), &dlg, updateEst);
        updateEst();
        form->addRow(QString(), lblEst);

        rootLay->addLayout(form);

        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch();
        auto* btnOk = new QPushButton(QStringLiteral("选择路径并导出…"), &dlg);
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), &dlg);
        MxMotionExt::styleMotionPrimaryButton(btnOk, true);
        MxMotionExt::styleMotionSecondaryButton(btnCancel, true);
        btnRow->addWidget(btnOk);
        btnRow->addWidget(btnCancel);
        rootLay->addLayout(btnRow);

        QObject::connect(btnOk, &QPushButton::clicked, &dlg, &QDialog::accept);
        QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

        if (dlg.exec() != QDialog::Accepted)
            return;

        const QString ext = cmbFmt->currentData().toString();
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        const QString suggested = QStringLiteral("motion_animation_%1.%2").arg(stamp, ext);
        const QString filter = QStringLiteral(
            "MP4 高清视频 (*.mp4);;GIF 动态图像 (*.gif);;AVI 无损视频 (*.avi);;PNG 序列帧首文件 (*.png)");
        QString selectedFilter;
        if (ext == QLatin1String("gif")) selectedFilter = QStringLiteral("GIF 动态图像 (*.gif)");
        else if (ext == QLatin1String("avi")) selectedFilter = QStringLiteral("AVI 无损视频 (*.avi)");
        else if (ext == QLatin1String("png")) selectedFilter = QStringLiteral("PNG 序列帧首文件 (*.png)");
        else selectedFilter = QStringLiteral("MP4 高清视频 (*.mp4)");

        const QString savePath = QFileDialog::getSaveFileName(
            hostParent, QStringLiteral("保存运动与云图动画文件"), suggested, filter, &selectedFilter);
        if (savePath.isEmpty())
            return;

        QString err;
        if (!exportAnimationToFile(savePath,
                                   cmbFps->currentData().toInt(),
                                   spbFrames->value(),
                                   cmbScale->currentData().toDouble(),
                                   chkStamp->isChecked(),
                                   &err))
        {
            if (!err.contains(QStringLiteral("已取消")))
                MechMainWindow::mFramelessMessageBox::warning(hostParent, QStringLiteral("导出动画失败"), err);
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, err, true);
            return;
        }

        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
            0,
            QStringLiteral("已导出运动动画：%1（%2 帧 @ %3 fps）")
                .arg(savePath)
                .arg(spbFrames->value())
                .arg(cmbFps->currentData().toInt()),
            false);
    }
}
