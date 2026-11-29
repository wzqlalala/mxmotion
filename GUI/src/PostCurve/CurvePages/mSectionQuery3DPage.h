#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维图工具页：数据查询（截面查询，R37 建；R53/T53-1 功能接入；
// R55/T55-2 扩方程截取/点列表截取/单图布局）
//
// Ribbon"3D曲线"页"数据查询"按钮挂载的参数栏工具页（非节点绑定页，
// mPointSeek3DPage 同族：不继承 mCurvePropPageBase、不进注册表；宿主挂载链
// 零改动——页面自身经工厂 currentChartId 在构造/showEvent 刷新 +
// sig_currentChartChanged 跟随，mDatum3DPage 同款）。行集对齐设计稿
// design/3d-curve/ 数据查询页截图三组，参照 HyperGraph 2024 Data Query 面板
// （需求 20261118-R55-数据查询页方程截取与点列表截取及单图布局.md；
// R53 20261118 拍板仅阶次截取，R55 补齐两类截取与单图布局）：
//   ▾截面管理：☑显示截面（全局开关，默认勾选）+截面列表（项=截面 mSectionEntry
//     {类型,参数,勾选激活态}，文本按类型：阶次"X=<v> ±<tol>"/"方程: X=…,Y=…"
//     省略显示/"点列表(N 点)"）+按钮行 [新增][删除][全选 / 清空][反选]——
//     新增=按截取定义当前值逐可用网格曲线解析（mSectionQueryCore::
//     assembleEntrySlice 统一入口），任一解析成功即入列（全失败→警告框不入
//     列；方程非法表达式→求值校验警告不入列；点列表<2 点→警告不入列）；
//     删除=删选中项（多选）；"全选 / 清空"=按勾选态二值切换；反选=取反。
//   ▾截取定义：截取类型 combo 三选（阶次截取/方程截取/点列表截取）——类型是
//     **每截面项属性**：新增按当前类型入列；列表选中既有项回显其类型与参数
//     （ combo/阶次/容差/表达式/点表格全部回显），重编辑随动（阶次=即时回写；
//     方程=编辑完成求值校验通过后回写，非法警告并回退控件；点列表=表格编辑
//     与行管理即时回写）；切换类型=选中项就地换型（各类型字段集并存不丢已录
//     参数）。定义节随类型切换显隐：阶次[阶次+容差]/方程[X=、Y= 两表达式行]/
//     点列表[点表格三列 X/Y/Z 可编辑+画布拾取检出钮+加行/删选中行/清空/上移/
//     下移]。画布拾取（R55）：检出钮经工厂 setSectionPickMode 广播（与三维
//     注释模式互斥在工厂收口），模式内画布单击最近网格顶点经工厂中继
//     sig_sectionPointPicked 回填点表格（追加行）。精度口径（R55 返工）：拾取
//     回填与行管理等程序化路径直存精确 double 进条目（_draftPoints 精确镜像），
//     表格仅 'f',4 显示（对齐 R47 坐标表/R53 列表口径）——量化只作用于用户
//     手输格的解析。
//   ▾创建截面曲线：曲线横坐标/曲线纵坐标 combo 各三选 X/Y/Z（默认 Y/Z，对齐
//     HG 教程 Create curve Y vs Z；路径类切片三分量=（路径 px,路径 py,取样 Z））
//     +创建窗口 combo=[当前窗口|单图]（默认当前窗口，R53 行为不变）+主钮
//     [创建截面曲线]=对每条勾选且可解析截面收集全部可用网格曲线切片；
//     当前窗口=一截面一新开 2D 视口（视口名按类型：阶次"截面 X=<v>" 'f',4/
//     方程"方程截面"/点列表"点列表截面"，曲线名=源名）；单图=一次 addChart
//     「截面曲线」+全部勾选截面切片曲线逐条 addCurve 并入同一新视口；全部走
//     mCurveDocController 单一入口命令栈（beginMacro 包整批，一次 Ctrl+Z 整体
//     撤销；曲线名重名允许 R23 口径）；所选截面全不可解析→警告框零副作用。
//
// 作用域：当前激活三维图（工厂 currentChartId，随 sig_currentChartChanged
// 刷新）下全部可用网格类曲线子节点（plot3dType 0/2/3 且 rows*cols==点数；
// 曲线类型 1 与条带退化 rows=0 跳过——mSectionQueryCore::isUsableGrid 单一
// 判据）。图中无可用网格曲线时三节整体禁用（数值页未选中全禁用先例）。
//
// 截面状态：页面为状态唯一编辑者，列表镜像 _sections 与列表项一一对应，变更
// 统一经工厂 setSections(chartId, sections) 下发（广播+持久分桶， QMap 按
// chartId 分桶——激活图切换/换页回挂经工厂桶回放列表）。截面状态为**视图态**
// （不进命令栈、不写文档、不序列化；会话恢复后列表清空——R47 寻点标记同口径）。
// 数据联动：文档 sig_nodePropertyChanged("data")/节点增删信号→整体刷新启停
// （截面逐项重解析在画布逐帧/创建时现做——解析失败项画布不画、创建跳过，
// 项保留列表可再编辑）。
// 算法口径见 CurveCore/mSectionQueryCore（assembleEntrySlice 统一入口单一实现）；
// 画布切割折线/路径折线见 m3DChartView::setSections（SectionCutOverlay，视图态）；
// 画布拾取见 m3DChartView::setSectionPickMode + 工厂 sig_sectionPointPicked 中继。
// 页面由 mPostMenuContributor 懒创建缓存复用（QPointer 保活）。
// =============================================================================

#include "../PostCurveGlobal.h"
#include "../CurveCore/mSectionQueryCore.h"   //mSectionEntry（页面持有的截面状态镜像）
#include "../CurveWidgets/mCurveFoldSection.h"   //折叠分组（CommonWidgets FoldSection 共享实现的模块别名，不可前向声明）

//QT
#include <QWidget>
#include <QVector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;

namespace PostCurve
{
	class POSTCURVE_EXPORT mSectionQuery3DPage : public QWidget
	{
		Q_OBJECT
	public:
		explicit mSectionQuery3DPage(QWidget* parent = nullptr);

	private:
		void buildUi();
		//绑定当前激活三维图（构造/showEvent 以工厂 currentChartId() 自调，
		//mPointSeek3DPage 同款；sig_currentChartChanged 跟随为主路径）：换绑
		//即从工厂桶回放截面列表（分桶随 chartId 切换）+整体刷新
		void setChart(int chartId);
		void showEvent(QShowEvent* event) override;
		//按 _chartId 现状整体刷新（可用网格曲线收集/三节启停/显示截面开关回
		//显；幂等可重入；截面列表为页面自有视图态**不**随文档刷新重建——数据
		//改写解析失败项自然消线跳过，项保留列表可再编辑）
		void refreshAll();
		//当前图可用网格曲线收集（Curve 子节点×isUsableGrid 树序，id 表）+
		//三节整体启停（无可用网格曲线=整组禁用，构造期占位观感一致）
		void refreshEnablement();
		//列表项文本按条目类型生成（阶次=X=<v> ±<tol> 'f',4/方程=X=…,Y=… 每
		//表达式超 12 字符省略号截断/点列表=点列表(N 点)）
		QString entryText(const mSectionEntry& s) const;
		//截面列表按 _sections 重建（回填全程阻塞信号；保持当前选中行按行号
		//钳位恢复；条目文本按类型 entryText）
		void rebuildList();
		//列表现值收集→工厂 setSections 下发（页面为唯一编辑者的统一出口）
		void submitSections();
		//新增=按截取定义当前类型逐可用网格曲线解析（assembleEntrySlice 统一
		//入口），任一成功即入列；阶次全失败/方程求值失败或全不交叠/点列表<2
		//点或全不交叠→警告框不入列；入列项默认勾选激活并选中
		void addSection();
		//删除=删全部选中行（支持多选，降序摘除防行号漂移）
		void deleteSections();
		//"全选 / 清空"=按当前勾选态二值切换（全勾→全部取消，否则——含部分
		//选中——全部勾选）
		void toggleAllNone();
		//反选=勾选态逐项取反
		void invertSelection();
		//--- 截取定义节（R55 类型切换/回显/回写） ---
		//定义节行显隐按当前类型 combo 切换（阶次=阶次+容差行/方程=X=、Y= 行/
		//点列表=点表格+拾取钮+行管理钮行；setRowVisible 行级摘除插回）
		void refreshDefinitionRows();
		//类型 combo 变化：刷新行显隐；选中既有项=就地换型（字段集并存不丢
		//参数）→ 重建列表+下发
		void onTypeChanged(int index);
		//列表选中变化：选中既有项回显其类型与参数（combo/阶次/容差/表达式/
		//点表格全部回显，_syncing 防回环）；无选中=保持控件态（新增草稿）
		void onListSelectionChanged();
		//选中项参数回显到定义控件（全程阻塞信号，不改选中不提交）
		void loadDefinitionFromEntry(const mSectionEntry& s);
		//阶次/容差值变化回写选中项（草稿态=仅留在控件；选中项即时回写随动）
		void applyOrderToSelected();
		//表达式行编辑完成回写选中项（先求值校验 201 点取样，失败警告+控件
		//回退条目现值；成功回写随动；草稿态=仅留在控件）
		void applyEquationToSelected();
		//点表格用户手输格回写（cellChanged 单格口径）：仅手输变更格经文本解析
		//（量化只作用于手输值），未动格保持条目/_draftPoints 精确值不往返；
		//选中点列表项=直改条目对应分量并随动下发，草稿态=仅同步精确镜像
		void applyPointsToSelected(int changedRow, int changedCol);
		//点表格追一行显示（程序化路径专用：阻塞信号防 cellChanged 回环；显示
		//'f',4 对齐 R47 坐标表/R53 列表口径——量化仅作用于显示，容器存精确值）
		void appendPointTableRow(double px, double py, double pz);
		//点表格按点集重建（回填阻塞信号；行可编辑；显示 'f',4，同步精确镜像）
		void fillTableFromPoints(const QVector<mSectionEntry::PathPoint>& pts);
		//点表格行管理：加行（补零行）/删选中行（多选）/清空/上移/下移（全部
		//即时回写选中项）
		void tableAddRow();
		void tableDeleteRows();
		void tableClearRows();
		void tableMoveRow(int delta);
		//--- 画布拾取（R55） ---
		//拾取检出钮切换→工厂 setSectionPickMode 广播（互斥踢出由工厂收口）
		void onPickToggled(bool on);
		//工厂模式广播回显（互斥被注释模式踢出时检出钮自动回弹）
		void onPickModeChanged(bool on);
		//工厂拾取中继回填：按绑定图表过滤→点表格追加一行（选中项为点列表时
		//即时回写条目+下发；草稿态=仅入表格）
		void onSectionPointPicked(int chartId, double px, double py, double pz);
		//创建截面曲线主钮（详见类头注释；beginMacro/endMacro 包整批一次撤销；
		//创建窗口=当前窗口一截面一视口 R53 行为不变/单图=全部勾选截面并入同
		//一新开视口）
		void createCurves();
		//文档信号 → 本页刷新判定（本图表节点或其后代；删除通知节点已不可查
		//按潜在本图表事件接受——refreshAll 幂等；图表删除清空上下文整组禁用）
		void onDocNodeChanged(int nodeId);

		int _chartId = -1;                  //绑定的三维图节点 id（-1=无激活三维图/已删）
		bool _syncing = false;              //回填标志：rebuildList/refreshAll 期间屏蔽提交（防回环）
		QVector<mSectionEntry> _sections;   //当前图截面状态镜像（与列表项下标一一对应；唯一编辑者）
		QList<int> _gridCurveIds;           //当前图可用网格曲线 id（树序，refreshEnablement 刷新）
		//点表格内容精确镜像（R55 返工口径：拾取/行管理等程序化路径直存精确
		//double，不经"表格文本→toDouble"往返量化；表格仅作 'f',4 显示——量化
		//只作用于用户手输格的解析。选中点列表项时与条目 points 并行维护，草稿
		//态（无选中/非点列表项选中）为新增取用的唯一存储）
		QVector<mSectionEntry::PathPoint> _draftPoints;

		mCurveFoldSection* _sectionFold = nullptr;   //▾截面管理
		QCheckBox* _showCheck = nullptr;             //显示截面（全局开关，默认勾选→工厂广播）
		QListWidget* _sectionList = nullptr;         //截面列表（项勾选=激活态；多选删除）
		QPushButton* _addBtn = nullptr;              //新增（按截取定义当前类型解析入列）
		QPushButton* _delBtn = nullptr;              //删除（删选中项，多选）
		QPushButton* _allBtn = nullptr;              //全选 / 清空（按勾选态二值切换）
		QPushButton* _invertBtn = nullptr;           //反选
		mCurveFoldSection* _defFold = nullptr;       //▾截取定义
		QComboBox* _typeCombo = nullptr;             //截取类型（阶次/方程/点列表，每截面项属性）
		QDoubleSpinBox* _orderSpin = nullptr;        //阶次=截取值 v（默认 1.0，4 位小数；类型 0 显隐）
		QDoubleSpinBox* _tolSpin = nullptr;          //容差 tol（默认 0.15，4 位小数；类型 0 显隐）
		QLineEdit* _eqXEdit = nullptr;               //方程 X(t) 表达式（类型 1 显隐）
		QLineEdit* _eqYEdit = nullptr;               //方程 Y(t) 表达式（类型 1 显隐）
		QTableWidget* _pointTable = nullptr;         //点列表三列 X/Y/Z 可编辑（类型 2 显隐）
		QPushButton* _pickBtn = nullptr;             //画布拾取检出钮（类型 2 显隐；工厂全局模式）
		QPushButton* _rowAddBtn = nullptr;           //加行
		QPushButton* _rowDelBtn = nullptr;           //删选中行
		QPushButton* _rowClearBtn = nullptr;         //清空
		QPushButton* _rowUpBtn = nullptr;            //上移
		QPushButton* _rowDownBtn = nullptr;          //下移
		QWidget* _tableBtnRow = nullptr;             //点表格行管理钮行容器（类型 2 显隐）
		mCurveFoldSection* _createFold = nullptr;    //▾创建截面曲线
		QComboBox* _xAxisCombo = nullptr;            //曲线横坐标（X/Y/Z，默认 Y）
		QComboBox* _yAxisCombo = nullptr;            //曲线纵坐标（X/Y/Z，默认 Z）
		QComboBox* _windowCombo = nullptr;           //创建窗口（当前窗口/单图，默认当前窗口）
		QPushButton* _createBtn = nullptr;           //创建截面曲线主钮
	};
}
