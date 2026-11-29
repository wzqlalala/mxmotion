#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维图工具页：瀑布图（R37 建，R54/T54-2 从 XY 曲线 FFT 建瀑布翻活）
//
// Ribbon"3D曲线"页"瀑布图"按钮挂载的参数栏工具页（非节点绑定页：不继承
// mCurvePropPageBase、无 setNodeId/commit 语义、不进注册表；宿主挂载链零
// 改动——页面自身经工厂 currentChartId 在构造/showEvent 刷新 +
// sig_currentChartChanged 跟随，mDatum3DPage/mSectionQuery3DPage 工具页同款）。
// 行集对齐设计稿 design/3d-curve/ref-3dcurve-waterfall-page.png 三组+底部按钮，
// 功能对齐 HyperGraph 2024 Waterfall 面板翻活（需求
// 20261118-R54-三维瀑布图工具页从XY曲线FFT建瀑布.md；20261118 四项拍板：
// 教程三场景/数据查询两项/单图布局/Apply 有则更新无则新建）：
//   ▾绘图类型：绘图类型 combo[频率(Frequency)默认/阶次(缩放)/阶次(重采样
//     响应)置灰占位/阶次(变步长 DFT)置灰占位] + 切片坐标 combo[时间默认/
//     输入幅值] + 响应曲线/输入曲线下拉[枚举文档全部 2D XY 曲线（非三维图
//     下的 Curve 节点，定义曲线向量引用 forEachCurveRef 同源遍历口径；显示
//     曲线名、内部存节点 id；输入曲线首项「无」] + ☐输入矢量为每分钟转数。
//     绘图类型=频率且切片坐标=时间 → 输入曲线+RPM 勾选置灰；阶次(缩放)或
//     切片坐标=输入幅值 → 输入曲线必选（Apply 校验）。
//   ▾瀑布图切片：☑切片数量[12]/☐切片步长[0.01] 互斥单选（勾选侧值件可用、
//     另侧值件置灰；设计稿值）+☐等值着色（置灰占位，Plot3D 引擎能力需求
//     范围外）。
//   ▾参数：采样长度 combo 可编辑[64/128/256/512/1024/2048/4096 默认 64]/
//     窗函数[无(矩形)/汉窗(Hanning)默认/汉明(Hamming)/韦尔奇(Welch)/布莱克
//     曼(Blackman)]/幅值类型[幅值谱默认/功率谱密度/自谱]/频率计权[无(None)
//     默认/A 计权(DBA)/C 计权(DBC)/dB(DB)/DB4 置灰占位（HG 资料未说明）]/
//     ☐展示全部功能 → 展开高级区（折叠态隐藏）：Summary 只读五行（频率分辨
//     率 Δf/Nyquist 频率/最大阶次/响应点数/时间增量 Δt，Apply 成功后回填）+
//     From/To 两组编辑（切片坐标侧=限制切片采样窗/谱轴侧=裁剪输出列；0/0
//     或 From≥To = 全范围，mWaterfallCore 口径）。
//   底部 [应用][撤销] 两钮（设计稿应用=主蓝钮）。
//
// Apply 语义（20261118 拍板"有则更新无则新建"，对齐 HG creates or modifies）：
//   目标=当前激活三维图（工厂 currentChartId/sig_currentChartChanged）。该图
//   无本页跟踪瀑布曲线（工厂 waterfallCurve 分桶，视图态）→ beginMacro 宏内
//   add3DCurve（节点名「瀑布 N」图内顺延，R23 同名允许兜底）+两侧轴标题
//   kAxis3DLabel，一次 Ctrl+Z 整体撤销（数据 set3DSeriesData 直写随节点存亡，
//   mSectionQuery3DPage 切片曲线同口径）；已有 → set3DSeriesData 数据直写+
//   页面操作组快照栈原位更新（mEditCurveDlg::takeSnapshot 先例——数据直写
//   不进命令栈，撤回经快照栈还原数据与网格形状；红线口径）。撤销钮两级：
//   快照栈非空先逐级回退直写更新；栈空回退控制器文档级撤销一步（与 Ctrl+Z
//   同源，作用于最近一次宏）。跟踪曲线/图表被删 → 工厂清桶自动回落新建；
//   会话恢复桶清空 → 新建路径（不冲突）。
// 校验：激活图非三维图/无 2D 曲线 → 应用置灰；无响应曲线/所选曲线已删/
//   输入曲线必选未选/计算失败（样本不足等）→ 警告框零副作用不落盘。
// 算法单一实现 CurveCore/mWaterfallCore（离屏套件 tools/waterfalltest）。
// 窄宽自适配（B01/B02 红线）：行钮/值钮显式 setMinimumWidth(1)（覆盖全局
// QSS width:80px 度量），窄 dock（~316px）无横向裁切。
// 页面由 mPostMenuContributor 懒创建缓存复用（QPointer 保活）。
// =============================================================================

#include "../PostCurveGlobal.h"
#include "../CurveCore/mWaterfallCore.h"   //mWaterfallInput/mWaterfallResult（数据面）
#include "../CurveWidgets/mCurveFoldSection.h"   //折叠分组（CommonWidgets FoldSection 共享实现的模块别名，不可前向声明）

//QT
#include <QWidget>
#include <QVector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace PostCurve
{
	class POSTCURVE_EXPORT mWaterfall3DPage : public QWidget
	{
		Q_OBJECT
	public:
		explicit mWaterfall3DPage(QWidget* parent = nullptr);

	private:
		void buildUi();
		//绑定当前激活三维图（构造/showEvent 以工厂 currentChartId() 自调；
		//sig_currentChartChanged 跟随为主路径）：同值守卫去重+整体刷新
		void setChart(int chartId);
		void showEvent(QShowEvent* event) override;
		//响应/输入曲线下拉重建（文档全部 2D XY 曲线：非三维图 chartType!=5 下
		//的 Curve 子节点，树序；显示曲线名、itemData=节点 id；回填全程阻塞
		//信号，保持当前选中 id 钳位恢复；幂等可重入）
		void refreshCurveCombos();
		//按 _chartId 现状整体刷新（下拉重建/应用撤销钮启停；幂等可重入）
		void refreshAll();
		//应用钮启停单一判据：激活图存在且为三维图 且 响应曲线已选
		void refreshEnablement();
		//输入侧启停（绘图类型=频率且切片坐标=时间 → 输入曲线+RPM 勾选置灰；
		//阶次(缩放)或输入幅值坐标 → 可用且必选）
		void refreshInputEnablement();
		//切片数量/步长互斥单选联动（勾选侧值件可用、另侧值件置灰）
		void refreshSliceEnablement();
		//收集面板参数 → mWaterfallInput（下拉 id 反查曲线数据；非法组合
		//返回 false 且 *errMsg 带中文原因）
		bool collectInput(mWaterfallInput* input, QString* errMsg) const;
		//应用主钮：校验→mWaterfallCore::computeWaterfall→落盘（有则直写快照
		//更新/无则命令栈宏新建）→轴标题→Summary 回填；失败警告框零副作用
		void applyWaterfall();
		//撤销钮两级回退：快照栈非空=逐级回退直写更新（数据+网格形状还原）；
		//栈空=控制器文档级撤销一步（与 Ctrl+Z 同源）
		void undoLast();
		//目标曲线直写前压操作组快照（数据+plot3dType/rows/cols；深度上限防
		//内存失控，mEditCurveDlg::takeSnapshot 同款）
		void takeSnapshot(int curveId);
		//快照栈顶回退（set3DSeriesData 原值直写；空栈零副作用）
		void popSnapshot();
		//Apply 成功后 Summary 只读行回填（'g',6 格式）与撤销钮启停刷新
		void fillSummary(const mWaterfallResult& result);
		//文档信号 → 本页刷新判定（下拉曲线集/跟踪失效/启停；删除通知节点已
		//不可查按潜在本图事件接受——refreshAll 幂等）
		void onDocNodeChanged(int nodeId);

		//直写更新快照（数据直写不进命令栈，撤回还原数据+网格形状；mEditCurveDlg
		//UndoGroup 页面级操作组快照栈同款口径）
		struct WaterfallSnapshot
		{
			int curveId = -1;
			QVector<double> xData;
			QVector<double> yData;
			QVector<double> zData;
			int plot3dType = 0;
			int plot3dRows = 0;
			int plot3dCols = 0;
		};

		int _chartId = -1;                              //绑定的三维图节点 id（-1=无激活三维图/已删）
		bool _syncing = false;                          //回填标志：下拉重建期间屏蔽提交（防回环）
		QList<int> _xyCurveIds;                         //文档 2D XY 曲线 id（树序，refreshCurveCombos 刷新）
		QVector<WaterfallSnapshot> _snapshots;          //直写更新操作组快照栈（页内 LIFO，深度上限见 takeSnapshot）

		mCurveFoldSection* _plotFold = nullptr;         //▾绘图类型
		QComboBox* _plotTypeCombo = nullptr;            //绘图类型（0 频率/1 阶次(缩放)/2/3 置灰占位）
		QComboBox* _sliceAxisCombo = nullptr;           //切片坐标（0 时间/1 输入幅值）
		QComboBox* _respCombo = nullptr;                //响应曲线下拉（itemData=节点 id）
		QComboBox* _inputCombo = nullptr;               //输入曲线下拉（首项「无」+2D 曲线）
		QCheckBox* _rpmCheck = nullptr;                 //☐输入矢量为每分钟转数
		mCurveFoldSection* _sliceFold = nullptr;        //▾瀑布图切片
		QCheckBox* _countCheck = nullptr;               //☑切片数量（与步长互斥单选）
		QSpinBox* _countSpin = nullptr;                 //切片数量值（默认 12）
		QCheckBox* _stepCheck = nullptr;                //☐切片步长（与数量互斥单选）
		QDoubleSpinBox* _stepSpin = nullptr;            //切片步长值（默认 0.01，4 位小数）
		QCheckBox* _contourCheck = nullptr;             //☐等值着色（置灰占位）
		mCurveFoldSection* _paramFold = nullptr;        //▾参数
		QComboBox* _sampleLenCombo = nullptr;           //采样长度（可编辑，2 的幂档位）
		QComboBox* _windowCombo = nullptr;              //窗函数（下标=mWaterfallInput.windowType）
		QComboBox* _ampTypeCombo = nullptr;             //幅值类型（下标=ampType）
		QComboBox* _weightCombo = nullptr;              //频率计权（下标=ampScale，DB4 置灰占位）
		QCheckBox* _advancedCheck = nullptr;            //☐展示全部功能（展开/折叠高级区）
		QVector<QWidget*> _advancedRows;                //高级区行控件（折叠态隐藏）
		QLineEdit* _dfEdit = nullptr;                   //Summary 只读：频率分辨率 Δf
		QLineEdit* _fNyqEdit = nullptr;                 //Summary 只读：Nyquist 频率
		QLineEdit* _maxOrderEdit = nullptr;             //Summary 只读：最大阶次
		QLineEdit* _nPointsEdit = nullptr;              //Summary 只读：响应点数
		QLineEdit* _dtEdit = nullptr;                   //Summary 只读：时间增量 Δt
		QDoubleSpinBox* _fromYSpin = nullptr;           //切片窗下限（0/0=全范围）
		QDoubleSpinBox* _toYSpin = nullptr;             //切片窗上限
		QDoubleSpinBox* _fromXSpin = nullptr;           //谱轴下限（0/0=全范围）
		QDoubleSpinBox* _toXSpin = nullptr;             //谱轴上限
		QPushButton* _applyBtn = nullptr;               //应用（主蓝钮）
		QPushButton* _undoBtn = nullptr;                //撤销（快照栈优先/文档级兜底）
	};
}
