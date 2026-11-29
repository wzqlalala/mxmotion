#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// mPostNodeContributionPanel —— NVH工具集·节点贡献量分析外壳（堆常驻单例）
//
// 家族第三壳（openspec add-node-contribution-analysis design D1 / D4~D9）：结构
// 镜像模态 / 面板两壳（mPostNVHContributionPanel / mPostPanelContributionPanel，
// 本文件结构母本）三页签（加载结果 / 结果显示 / 结果研究），数据层换纯数据模型
// NodeContributionModel（读取入口占位，需求袋 Q20）。两壳与图表引擎零改动。
//
// 本期有效面 = 加载页（选文件 / 加载 / 四行结果选择 / 显示选项 / 应用）+ 应用链
// 响应曲线（幅值单线 / 相位复数两形态随显示相位）+ 结果显示页的峰值频率列表与
// 红线；结果显示页其余控件与整个结果研究页按原型置灰、不接信号（N10：云图与
// 研究页计算属下一期）。
//
// 语境置定（design D5）：全语境 dB 参考 20e-12、加载语境起步 dB20、加载语境计权
// 不勾（公共行 weightingOn=false），其余公共行维持缺省。节点独有字面（N9）：
// Y 轴标题后缀等号式 "(Scale=dB20 Ref=20e-12)"、表头四行（行 1 "<工况名> - Grid
// Participation"、行 2 "Response @ <令牌>"、行 3 "Node <令牌>, <方向>, <结果集>"、
// 行 4 文件路径）、列表项 "Frequency=4.800000E+01"。工程树图表节点名不另写
// （N15：用引擎缺省名 XY Plot）；图例白底实心（N15）。
//
// 红线（design D8）：列表多选，红线落点 = 最近鼠标点中且仍选中的行，否则最靠上
// 的选中行，否则无；联动集合 = 同一（工况序号 × 响应点 × 结果集）累计产出的
// 响应曲线，三元组一换（含重新加载）先摘旧线再清集合；单向（画布不回选）。
//
// 家族基座：继承 mPanelBase（参数栏控件态样式单一来源）；图标行 / 峰值列表 /
// 右轨三处 UiPalette 取色 QSS 经 refreshPaletteStyles 统一重发。
// =============================================================================

#include "mpostwindow_global.h"

#include "mPanelBase.h"                 //MechMainWindow::mPanelBase（参数面板家族基座）
#include "mPostNVHDisplayOptions.h"     //显示选项状态（语境缩放 / 公共行，值成员）

#include <QWidget>

#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

#include <complex>
#include <string>
#include <vector>

class QTabWidget;
class QLineEdit;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QToolButton;

//单测友元前置（tests/PostWindow/tst_PostNodeContributionPanel.cpp；缺省值 / 加载
//守卫 / 四行回填 / 字面断言读私有态——私有构造单例不为此扩公开 API）
class TestPostNodeContributionPanel;

namespace PostWindow
{
	class NodeContributionModel;
	class mPostPickWidgetController;

	class MPOSTWINDOW_EXPORT mPostNodeContributionPanel : public MechMainWindow::mPanelBase
	{
		Q_OBJECT

	public:
		//获取单例指针（首次调用时创建；容器形态与两壳同族：堆常驻，无父级）
		static mPostNodeContributionPanel* getInstance();

		//析构函数
		~mPostNodeContributionPanel() override;

	//主题 / 档位重发：基类 applyTheme 非 virtual，按家族元方法以同名 slot 遮蔽
	//（先调基类版本重发参数栏控件态样式，本面板三处 UiPalette 取色 QSS 随后重取色）
	public slots:
		void applyTheme();

	private:
		//默认构造函数（私有，单例）
		explicit mPostNodeContributionPanel(QWidget* parent = nullptr);

	protected:
		//面板隐藏=拾取条收口（失活 + 拒绝再激活；云图 / 爆炸 / 阵列同款）
		void hideEvent(QHideEvent* event) override;

		//面板重显=拾取条可见恢复（hideEvent 的对称收口）
		void showEvent(QShowEvent* event) override;

	private:
		//单例指针
		static mPostNodeContributionPanel* _instance;

		//单测接缝（本文件头注释）
		friend class ::TestPostNodeContributionPanel;

		//三处 UiPalette 取色 QSS 统一重发（图标行 / 峰值列表 / 右轨）
		void refreshPaletteStyles();

		//加载结果页（页签 0）：文件选择 / 结果选择（四行）两可折叠分组 + 显示选项 / 应用钮
		QWidget* createLoadPage();

		//结果显示页（页签 1）：云图图标行 + 高级选择（五行，本期置灰）+ 频率选择
		//（峰值列表多选 + 右轨全选 / 全不选 / 反选）+ 显示选项 / 显示钮（本期置灰）
		QWidget* createResultDisplayPage();

		//结果研究页（页签 2）：响应研究组 + 选择要去除的节点组 + 差值曲线行 +
		//显示选项 / 显示钮——整页置灰（N10）
		QWidget* createResearchPage();

		//加载态级联：结果选择四行与两钮随加载成功解禁（未加载置灰，design D4）
		void setLoadedUiEnabled(bool on);

		//加载钮：读取 → 模型接管 → fillAfterLoad（失败弹窗，界面不变）
		void slot_loadFile();

		//加载成功后的回填级联：四行回填（各选首项）→ 解禁 → 红线作用域重置 →
		//峰值列表清空 → 研究页范围回显（单测经 adopt 注入后直调，绕开读取入口）
		void fillAfterLoad();

		//应用钮（加载结果页）：产出响应曲线，产出成功才切「结果显示」页签
		void slot_apply();

		//当前三把键（下拉选区 → 模型键；未加载 / 空下拉为无效值）
		int currentSubcaseIndex() const;
		int currentPointId() const;
		std::string currentResultSetName() const;

		//响应点表头令牌：响应点名称框非空取名称（simplified 折叠空白），否则取 ID
		QString pointHeaderToken(int pointId) const;

		//产出链（design D6）：缺数据提示 → 覆盖确认 → 布局映射 → 宏命令内清空复用
		//窗口 + 产响应曲线 → 收尾呈现 + 激活 + 回抬本面板。返回本次产出 chartId
		//集合（取消 / 失败为空，slot_apply 空集不跳页）
		QList<int> produceCharts();

		//响应曲线 producer：幅值单线（不显示相位）或相位 + 幅值复数图；轴标题 /
		//刻度随加载语境档；图例白底实心；表头四行；不写节点名
		int produceResponseCurve(int pageId, int reuseChartId,
			const std::vector<double>& frequencies,
			const std::vector<std::complex<double>>& series);

		//—— 红线（design D8）——

		//摘旧线并清空联动集合（三元组一换 / 重新加载 / 窗口被复用重建时调用）
		void clearLinkageScope();

		//峰值列表按最近一次应用的三元组重建（升序、首项选中）；无峰值 = 空列表无线
		void refreshPeakList();

		//红线落点解析后下发联动集合全部视口（视图未物化空跳过；不进命令栈）
		void applyRedLine();

		//研究页频率范围回显（加载成功与切工况后随当前工况频率表刷新）
		void refreshResearchFreqRange();

		//显示选项对话框（加载语境；确定回写语境缩放 / 计权 / 公共行，「设为全局」
		//按面板壳 onDisplayOptions 同款同步；选项只作用于后续「应用」）
		void onDisplayOptions();

		//—— 产出链可测纯逻辑（单测经 friend 接缝直调）——

		//Y 轴标题缩放后缀（节点等号式，N9；不动两壳共享 axisScaleSuffix）：
		//Linear / % Plot "(Scale=Linear)"、Logarithmic "(Scale=Log)"、dB20
		//"(Scale=dB20 Ref=20e-12)"、计权 "(Scale=dB20(A) Ref=20e-12)"，dB10 同理
		static QString nodeAxisScaleSuffix(const NVHContextScale& scale,
			const NVHContextWeighting& weighting);

		//响应曲线 Y 轴标题："Acoustic Response " + 后缀
		static QString responseAxisTitle(const NVHContextScale& scale,
			const NVHContextWeighting& weighting);

		//表头四行（行 2 加粗由产出链下发）：行 1 "<工况名> - Grid Participation"、
		//行 2 "Response @ <令牌>"、行 3 "Node <令牌>, <方向>, <结果集>"（无方向字母
		//省略方向段）、行 4 文件路径
		static QStringList responseHeaderLines(const QString& subcaseName,
			const QString& pointToken, const QString& directionLetter,
			const QString& resultSetName, const QString& filePath);

		//峰值列表项文本："Frequency=" + 六位小数科学计数（Frequency=4.800000E+01）
		static QString peakItemText(double frequency);

		//相位角度归一到 (−180, 180]
		static double phaseDegrees(const std::complex<double>& value);

		//红线落点行：最近点中且仍选中 → 该行；否则最靠上的选中行；无选中 → -1
		static int redLineTargetRow(const QList<int>& selectedRows, int lastClickedRow);

		QTabWidget* _tabs = nullptr;

		//—— 加载结果页 ——
		QLineEdit* _filePathEdit = nullptr;       //h3d 路径回显（只读）
		QPushButton* _browseBtn = nullptr;        //浏览（图标钮 26×26）
		QPushButton* _loadBtn = nullptr;          //加载（路径非空才可用）
		MechMainWindow::FoldSection* _resultFold = nullptr;  //结果选择折叠框（四行）
		QComboBox* _subcaseCombo = nullptr;       //工况（项数据挂工况序号）
		QComboBox* _pointIdCombo = nullptr;       //响应点ID（升序）
		QLineEdit* _pointNameEdit = nullptr;      //响应点名称（可编辑，默认空，不回显）
		QComboBox* _resultSetsCombo = nullptr;    //结果集（Fluid 在前）
		QPushButton* _displayOptionsBtn = nullptr;
		QPushButton* _applyBtn = nullptr;

		//—— 结果显示页 ——
		QWidget* _iconRow = nullptr;              //云图图标行容器（UiPalette QSS 挂此层）
		QToolButton* _cloudBtn = nullptr;         //云图图标钮（24×24，本期置灰）
		QComboBox* _directionCombo = nullptr;     //方向分量 X/Y/Z（置灰）
		QComboBox* _complexCombo = nullptr;       //复数分量（置灰）
		QComboBox* _freqOptionCombo = nullptr;    //频率选项（置灰）
		QComboBox* _sumModeCombo = nullptr;       //求和方式（置灰）
		QComboBox* _weightingCombo = nullptr;     //频率计权（置灰）
		QListWidget* _peakList = nullptr;         //峰值频率列表（多选，高 198）
		QWidget* _listRail = nullptr;             //列表右轨容器（UiPalette QSS 挂此层）
		QToolButton* _selAllBtn = nullptr;        //全选
		QToolButton* _selNoneBtn = nullptr;       //全不选
		QToolButton* _selInvBtn = nullptr;        //反选
		QPushButton* _rdOptionsBtn = nullptr;     //显示选项（结果显示页，置灰）
		QPushButton* _rdShowBtn = nullptr;        //显示（置灰）

		//—— 结果研究页（整页置灰）——
		QLabel* _rFreqRangeHint = nullptr;        //"频率范围：a Hz ~ b Hz"
		QLineEdit* _rFreqStartEdit = nullptr;     //起始
		QLineEdit* _rFreqEndEdit = nullptr;       //终止
		QComboBox* _calcTypeCombo = nullptr;      //计算类型
		QSpinBox* _excludePctSpin = nullptr;      //去除比例 (%)
		QComboBox* _sumAlgoCombo = nullptr;       //求和算法
		//去除节点拾取条：mPost 通用拾取控件（mPostGeneralPickUp 工厂，仅节点），
		//点条体激活视口拾取 / 清空 / 详情由控件自管；随整页置灰（N10）
		mPostPickWidgetController* _excludedNodePick = nullptr;
		QToolButton* _pickBarBtn = nullptr;       //柱状图图标钮
		QCheckBox* _diffCheck = nullptr;          //显示差值曲线（默认勾选）
		QComboBox* _diffModeCombo = nullptr;      //差值模式下拉
		QPushButton* _rOptionsBtn = nullptr;      //显示选项（研究页）
		QPushButton* _rShowBtn = nullptr;         //显示（研究页）

		QList<int> _producedChartIds;             //本次产出 chartId 集合
		QList<int> _linkageChartIds;              //红线联动集合（同三元组累计产出的响应曲线）
		QVector<double> _appliedPeaks;            //最近一次应用三元组的峰值频率（=列表内容）
		int _appliedSubcase = -1;                 //最近一次应用的工况序号（-1 无）
		int _appliedPointId = -1;                 //最近一次应用的响应点 ID
		std::string _appliedResultSet;            //最近一次应用的结果集名
		int _lastClickedRow = -1;                 //峰值列表最近鼠标点中的行（红线落点判据）

		NodeContributionModel* _model = nullptr;
		//显示选项：公共行单份 + 缩放 / 计权按语境独立（两壳同款；节点置定见文件头）
		NVHDisplayOptions _commonOpts;
		NVHContextScale _ctxScale[NVHCtx_Count];
		NVHContextWeighting _ctxWeighting[NVHCtx_Count];
	};
} // namespace PostWindow
