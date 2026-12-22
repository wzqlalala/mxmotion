#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include "mxr/data/SelectDataStruct.h"
#include "mBasicEnum.h"
#include "mPhysicalFieldEnum.h"

#include <memory>
#include <set>
#include <map>

//QT
#include <QWidget>
#include <QListWidgetItem>
#include <QMouseEvent>
#include <QHash>
#include <QGridLayout>
#include <QLabel>
#include <QToolButton>
#include <QMdiSubWindow>
#include <QComboBox>
#include <QStackedWidget>
#include <QList>
#include <QPointer>

#include "mPanelBase.h"
#include "mMotionFlexBridge.h"
#include "FlexStressRecovery.h"
#include "CableContour.h"

namespace MechPreData
{
	class mViewportModel;
}
namespace MechMotionData
{
    class mMotionResultData;
    class mMotionScenario;
    class mMotionFlexBodyData;
}
namespace MxMotionExt { class CableReviewPanel; }
namespace MxMotionUiCommon { class FrameLocator; }
namespace MechMainWindow
{

	//方案面板
	class MX_EXT_MOTION_EXPORT mMotionAnimationPanel : public mPanelBase
	{
		Q_OBJECT

	public:
		/*
		* 默认构造函数
		*/
        mMotionAnimationPanel(QWidget* parent = Q_NULLPTR);

		/*
		* 析构函数
		*/
		~mMotionAnimationPanel();

		/*
		* 编辑方案(从树上点击过来的)
		*/
		void editAnimationPanel(int id = 0);

		/*
		* 应力云图快捷入口（运动结果 -> 应力云图：直接切换至 Von Mises 动态应力云图并定位峰值帧）
		*/
		void editStressContourPanel(int id = 0);

		/*
		* 切换或读取当前柔性体动态云图物理量（编码对应 MxMotionExt::FlexDynamicQuantity）
		*/
		void setFlexContourQuantity(int quantityCode);
		int flexContourQuantity() const;
		void jumpToPeakFlexFrame();
		double currentLegendMinValue() const { return m_flexLegendShownMin; }
		double currentLegendMaxValue() const { return m_flexLegendShownMax; }

		/*
		* 读取或设置动画播放速度倍率（支持 0.001x ~ 1000x 任意自定义正数倍率）
		*/
		double playSpeedMultiplier() const { return m_playSpeedMultiplier; }
		bool setPlaySpeedMultiplier(double speed);

		/*
		* 导出当前帧高清三维视图图片 (.png / .jpg / .bmp / .pdf) 与全行程高性能动画视频 (.mp4 / .gif / .avi / 序列帧)
		*/
		bool exportCurrentFrameImage(
			const QString& filePath,
			double scaleFactor = 1.0,
			bool overlayTimeStamp = true,
			QString* outError = nullptr);
		bool exportAnimationToFile(
			const QString& filePath,
			int fps = 25,
			int maxOutputFrames = 90,
			double scaleFactor = 1.0,
			bool overlayTimeStamp = true,
			QString* outError = nullptr);
		void onExportImageClicked();
		void onExportAnimationClicked();

		/*
		* 取消编辑方案
		*/
		void uneditAnimationPanel();
        void setCurrentTime(double time);
        // 仅当当前视口显示的仍为该方案的同一份结果时，返回零基输出帧。
        int displayedFrameFor(int scenarioId) const;

        /*
        * 方案（及其结果对象）即将被删除：置空结果指针防悬垂；
        * 本面板对空结果有完整守卫（渲染/播放各分支判空）
        */
        void onScenarioDataAboutToBeDestroyed(int id = -1);

	private:
		/*
		* 连接信号
		*/
		void connectSig();

		/*
		* 断开连接信号
		*/
		void disconnectSig();

        MechMotionData::mMotionResultData* refreshLiveResultPointer();

        // --- 核心动画渲染逻辑 ---
        void renderCurrentFrame();
        void renderFlexBodies(int frame1Idx, int frame2Idx, double fraction);  //【刚柔耦合】柔体变形网格每帧驱动

        // --- 曲线联动（曲线窗显示与标记） ---
        void updateCurveMarker(double time);
        void removeCurveMarker();
        void connectCurvePlotSignal();
        void disconnectCurvePlotSignal();

        void refreshMarkerTraceList();
        void rebuildMarkerTraces();
        void updateMarkerTraceCurrentPoints();
        void clearMarkerTraces();

        /**
         * @brief 将所有运动体的渲染矩阵重置为单位矩阵（恢复初始位姿），
         *        并把弹簧符号也恢复到初始位姿显示。
         */
        void resetBodyTransformsToIdentity();

        //【刚柔耦合】动画期间隐藏被柔体替换的部件（几何+网格数据 mask，同树节点隐藏机制），
        // 记录原 mask 供退出动画时恢复；mask 极性：true=隐藏
        void hideFlexReplacedParts(const MechMotionData::mMotionResultData* result);
        void restoreFlexReplacedParts();
        //【刚柔耦合】变形云图图例（复用前处理视口色带窗口：蓝(min)→红(max)，与顶点着色同渐变；
        // 色标逐帧自适应：每帧按当前帧实际最大弹性变形刷新）
        void showFlexDeformLegend(double maxElastic);
        void updateFlexLegendValues(double minVal, double maxVal);
        void hideFlexDeformLegend();
        void populateFlexContourCombo(bool allowLocal, int preferredQuantityCode = -1);
        MxMotionExt::FlexDynamicQuantity selectedFlexQuantity() const;
        void updateFlexPeakSummaryLabel();
        //【刚柔耦合】计算柔体全程最大变形（随整体位移/弹性变形口径计算，供统一色标上限与数值格式选择）
        static double computeMaxElastic(const MechMotionData::mMotionFlexBodyData& fb,
                                        int contourRef = 1,
                                        const QVector<double>& weights = QVector<double>(), int* peakAt = nullptr);

	private slots:
		//切换视口	
		void slot_subWindowActivated(QMdiSubWindow* subWindow);

		//拾取信号
		void slot_finishedPick();

        void onPlayClicked();
        void onPauseClicked();
        void onStopClicked();
        void onTimerTick();
        void onSliderMoved(int frameIndex);
        bool applyPlaySpeedText(const QString& rawText);
	protected:

        int m_id = -1;

		//真正的结果数据
        MechMotionData::mMotionResultData* m_motionResultData;

		//总布局
		QVBoxLayout* m_mainLayout;

        // ==================== 播放器控件 ====================
        QPushButton* m_btnPlay;
        QPushButton* m_btnPause;
        QPushButton* m_btnStop;

        MxMotionUiCommon::FrameLocator* m_frameLocator=nullptr;
        QSlider* m_sliderTimeline;    ///< 时间轴进度条
        QLabel* m_lblTimeInfo;       ///< 显示 "当前时间 / 总时间"
        QComboBox* m_cmbPlaySpeed;    ///< 播放速度（支持常用预设及自定义倍率输入）
        double m_playSpeedMultiplier = 1.0; ///< 当前生效的播放速度倍率（0.001x ~ 1000x）
        QCheckBox* m_chkLoop;         ///< 循环播放复选框
        QCheckBox* m_chkFlexAdaptiveScale = nullptr; ///<【刚柔耦合】云图色标逐帧自适应（默认全程定标）
        QComboBox* m_cmbFlexContourRef = nullptr;    ///< 柔性体云图显示量
        QComboBox* m_cmbFlexScope = nullptr;         ///< 多柔体云图色标量程范围
        QLabel* m_lblFlexPeakInfo = nullptr;         ///< 全程极值与主导模态参与度摘要
        QPushButton* m_btnJumpFlexPeak = nullptr;    ///< 一键跳转至全程极值帧按钮
        QPushButton* m_btnExportImage = nullptr;     ///< 导出当前帧高清视图图片按钮
        QPushButton* m_btnExportAnim = nullptr;      ///< 导出运动与云图动画视频按钮

        // ==================== Marker 追踪 ====================
        FoldSection* m_foldMarkerTrace;
        FoldSection* m_playSettings = nullptr;
        MxMotionExt::CableReviewPanel* m_cableReview = nullptr;
        std::map<int,MotionOcc::CableField::Contour> m_cableFields;
        int m_flexRowsVisible = -1;
        QPushButton* m_btnClearMarkerTraces;
        QList<QCheckBox*> m_markerTraceCheckBoxes;
        std::set<int> m_renderedTraceMarkerIds;
        std::set<int> m_renderedCurrentMarkerIds;

        // ==================== 播放器状态 ====================
        QTimer* m_playTimer;          ///< 驱动动画的"引擎"
        int m_currentFrameIndex = 0;      ///< 当前播放到了哪一帧
        bool m_isPlaying;             ///< 播放状态标记
        double m_currentAnimTime = 0.0; // 当前播放的真实物理时间 (秒)
        const void* m_flexBuiltForResult = nullptr;  //【刚柔耦合】柔体网格是否已为当前结果集建立
        QPointer<MechPreData::mViewportModel> m_activeAnimViewport; //【多模型隔离】当前动画会话绑定的视口模型
        bool m_autoEnabledPartTransparency = false;  //【刚柔耦合】是否由动画面板自动激活了部件半透明渲染模式
        std::set<int> m_flexHiddenGeoParts;          //【刚柔耦合】通过 GPU 矩阵缩放隐藏的刚体几何部件（免全量 VBO 重打包）
        std::map<int, std::pair<bool, bool>> m_flexSavedPartMasks; //【刚柔耦合】partId→(几何mask,网格mask) 动画前原值
        const void* m_flexStatsResult = nullptr;     //【刚柔耦合】已缓存全程弹性变形峰值与体积权的结果集指针
        int m_flexStatsFrameCount = -1;              //【刚柔耦合】已缓存结果帧数指纹
        double m_flexStatsTotalTime = -1.0;          //【刚柔耦合】已缓存结果总时长指纹
        int m_flexStatsContourRef = -1;              //【刚柔耦合】已缓存全程峰值的物理量编码
        std::map<int, double> m_flexMinElastic;      //【刚柔耦合】bodyId→全程最小标量值（有符号应力/应变分量）
        std::map<int, double> m_flexMaxElastic;      //【刚柔耦合】bodyId→全程最大标量值（图例初值/数字格式选择用）
        std::map<int, std::shared_ptr<const MxMotionExt::ModalStressBasis>> m_flexStressBases; // bodyId→预计算模态应力/应变基
        int m_flexGlobalPeakFrame = 0;               // 全程极值所在帧索引
        double m_flexGlobalPeakTime = 0.0;           // 全程极值所在物理时刻 (s)
        double m_flexGlobalPeakValue = 0.0;          // 全程绝对极值（保留符号）
        int m_flexGlobalHotspotNode = -1;            // 全程极值外部节点编号
        int m_flexDominantModeNum = 0;               // 主导模态阶次
        double m_flexDominantModePct = 0.0;          // 主导模态动应力参与度 (%)
        bool m_preserveQuantityOnReload = false;     // 重求解刷新时保留当前应力/应变物理量选择
        std::map<int, QVector<double>> m_flexNodeWeights; //【刚柔耦合】bodyId→节点集总体积权（NX 口径加权拟合用）
        std::map<int, mMotionFlexBridge::FreeModeData> m_flexFreeModes; //【UG 口径】bodyId→自由基模态数据
        double m_flexLegendShownMin = -1.0;          //【刚柔耦合】图例当前显示的本帧色标下限
        double m_flexLegendShownMax = -1.0;          //【刚柔耦合】图例当前显示的本帧色标上限（同帧不重刷）
        bool m_flexLegendDescending = true;          //【刚柔耦合】色标刻度数组是否自上而下递减排列
        qint64 m_lastUpdateTime = 0; // 上一次渲染的时间戳 (毫秒)

        // ==================== 曲线联动 ====================
        QCheckBox* m_chkFollowCurveMark = nullptr;   ///< 曲线上跟随动画帧标记
        QCheckBox* m_chkClickJump = nullptr;         ///< 点击曲线跳转动画帧

		//拾取高亮数据改变的连接
		QMetaObject::Connection conn_geo;
	};
}
