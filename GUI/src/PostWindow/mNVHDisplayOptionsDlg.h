#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH 工具集 - 显示选项对话框（模态贡献量分析，openspec §6.1/design D6）
//
// 入口：三页签"显示选项"钮共用（mPostNVHContributionPanel::onDisplayOptions
// 按调用钮路由五语境，openspec context-display-options-state：加载=NVHCtx_Load、
// 研究=NVHCtx_Research、结果显示页按当前图表类型三档）；模态 exec，确定经
// ctxScaleResult()/commonResult() 双结果取出（应用到后续生成），取消不改。
//
// 行结构（spec 显示选项要求）：
//   - 显示：不显示相位/显示相位两态（控制响应曲线单/双形态）；语境=
//     NVHCtx_ShowPolar 时联动为 非首尾相接/首尾相接（读值同为公共
//     displayPhase）；语境=NVHCtx_ShowBar 时置灰留空（2026-11-20 用户
//     裁定，语境原型 04"显示"行实态：相位两态对柱状产出无消费语义，
//     公共 displayPhase 不随本语境确定改写）；
//   - 缩放：Linear/Logarithmic/% Plot/dB10/dB20 五单选，dB10/dB20 各内联
//     参考值科学计数框（家族件 PostCurve::mCurveSciDoubleSpin，曲线属性页
//     dB 参考值同件同口径 1e-12~1e9；初值随语境回显值原样带入——不硬编码
//     1.0，可用性随所在行单选钮——不随选中态切换）；
//     语境预选档/置灰集按 D2 规格表（Load=Log 全可选、ShowBar 档集随复数
//     分量两态：投影 {Linear,%Plot}/幅值 {Linear,Log,dB10,dB20}，design D4/D5、
//     ShowPolar 档集随首尾相接两态（design D4/D12：模态=静态仅 Linear、
//     面板非首尾相接扩 {Linear,Log,dB10,dB20} %Plot 置灰）、
//     Show2D=Log 全可选、
//     Research=%Plot 全可选）；缩放状态按语境独立存取，回显原样无折算；
//   - 加权：默认勾选 + A/B/C/U 下拉 + 设为全局；ShowBar 仅投影态勾选框与
//     计权下拉置灰（幅值态使能——2026-11-23 用户排查勘误：原型 D30② 系
//     投影态实拍，灰显只读、存储计权值仍生效）；
//     面板语境接入 NVHContextWeighting 通道（design D12 裁定①，2026-11-20
//     用户裁定）：加权态按语境独立存取——Load/Show2D/Research 可用回显当
//     语境值、ShowBar 投影态置灰存储值仍生效（幅值态可用）、ShowPolar 首尾
//     相接档置灰/非首尾相接档可用；模态（入参 nullptr）走公共行路径字节不变；
//   - 单位：勾选启用 + 时间/长度/力三下拉（一期仅存档，换算语义随真机复核）；
//   - 绘图布局：在当前视图页上打开新窗口（默认）/在当前激活的窗口打开/在
//     新视图页上打开新窗口 + 设为全局。
// "设为全局"标记记录在公共行 struct（weightingGlobal/layoutGlobal），三页签
// 同读一份状态（§6.3 项级同步）。
//
// 形态：MechMainWindow::mFramelessDialog 家族基类（自绘标题栏/白卡/主题代数
// 标记路径内建，内容区走 applyDialogTheme 上色），DlgGeom::bind 记忆本次
// 运行内几何；控件不逐个 setStyleSheet（样式随主题/父级继承，ui-spec §2）。
// =============================================================================

#include "mPostNVHDisplayOptions.h"

#include "mFramelessDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QPushButton;
class QRadioButton;

namespace PostCurve { class mCurveSciDoubleSpin; }

namespace PostWindow {

class mNVHDisplayOptionsDlg : public MechMainWindow::mFramelessDialog
{
	Q_OBJECT
public:
	//ctx=语境（NVHDisplayCtx 五档，驱动显示行文案与缩放档/加权行置灰）；
	//ctxScale=该语境缩放三元组（回显底稿，原样无折算）；common=公共行
	//(显示/加权/单位/绘图布局/设为全局，回显底稿)；
	//barComplexProjected=NVHCtx_ShowBar 复数分量态（design D4 参数化：true
	//投影族档集 {Linear,%Plot}、false 幅值族 {Linear,Log,dB10,dB20}——%Plot
	//幅值态置灰；非柱状语境忽略此参）；
	//polarChainLinked=NVHCtx_ShowPolar 特征归属（design D4：false 模态=静态
	//仅 Linear 现状不变；true 面板版随显示下拉运行时联动，档集按
	//polarScaleAllowed）；
	//ctxWeighting=语境计权通道（design D12 裁定①，2026-11-20 用户裁定）：
	//面板外壳传当语境 NVHContextWeighting 引用——加权行回显/回写走该语境
	//副本（Load/Show2D/Research 可用回显当语境值、ShowBar 投影态置灰存储值
	//仍生效/幅值态可用、ShowPolar 非首尾相接档可用）；nullptr=模态走原公共
	//行路径字节不变。
	//新参挂 parent 之后第 7 位（模态外壳 6 位置参调用不可破坏）
	mNVHDisplayOptionsDlg(NVHDisplayCtx ctx, const NVHContextScale& ctxScale,
		const NVHDisplayOptions& common, bool barComplexProjected = true,
		bool polarChainLinked = false, QWidget* parent = nullptr,
		const NVHContextWeighting* ctxWeighting = nullptr);

	//确定时的语境缩放（取消路径不取——构造入参拷贝，未 onAccept 不变）
	const NVHContextScale& ctxScaleResult() const { return _ctxScale; }
	//确定时的公共行（同上）
	const NVHDisplayOptions& commonResult() const { return _common; }
	//确定时的语境计权（design D12 裁定①通道；仅当构造传入 ctxWeighting
	//非空时 onAccept 才写入本副本——模态路径恒缺省值不被消费）
	const NVHContextWeighting& ctxWeightingResult() const
	{
		return _ctxWeightingResult;
	}

private slots:
	void onAccept();   //控件态回写两副本后 accept

private:
	void buildUi();

	//面板版极坐标运行时置灰重算（design D4/D12：polarScaleAllowed 五档使能
	//+失能回落+加权行可用性；触发=构造末尾初算+_dispCombo 切档；模态路径
	//不建此联动）
	void updatePolarGating();

	NVHContextScale _ctxScale;     //语境缩放工作副本（构造拷贝入参，确定时回写）
	NVHDisplayOptions _common;     //公共行工作副本（同上）
	//语境计权通道（design D12 裁定①）：构造入参指针（nullptr=模态公共行
	//路径），_ctxWeightingResult 供 ctxWeightingResult() 取出
	const NVHContextWeighting* _ctxWeighting = nullptr;
	NVHContextWeighting _ctxWeightingResult;
	NVHDisplayCtx _ctx = NVHCtx_Load;
	bool _barProjected = true;         //柱状语境复数分量态（design D4；非柱状语境忽略）
	bool _polarLinked = false;         //极坐标语境特征归属（design D4：模态 false 静态、面板 true 运行时联动）

	QComboBox* _dispCombo = nullptr;   //不显示相位/显示相位（极坐标联动改文案；柱状语境置灰留空不回写）

	QButtonGroup* _scaleGroup = nullptr;
	QRadioButton* _scaleLinearRadio = nullptr;
	QRadioButton* _scaleLogRadio = nullptr;
	QRadioButton* _scalePercentRadio = nullptr;
	QRadioButton* _scaleDb10Radio = nullptr;
	QRadioButton* _scaleDb20Radio = nullptr;
	PostCurve::mCurveSciDoubleSpin* _db10RefSpin = nullptr;   //dB10 参考值（家族件科学计数框，默认 1.0，随档启用）
	PostCurve::mCurveSciDoubleSpin* _db20RefSpin = nullptr;   //dB20 参考值（同上）

	QCheckBox* _weightCheck = nullptr;       //加权启用（默认勾选）
	QComboBox* _weightCombo = nullptr;       //A/B/C/U（index+1=weightMode）
	QCheckBox* _weightGlobalCheck = nullptr; //设为全局

	QCheckBox* _unitsCheck = nullptr;        //单位启用
	QComboBox* _timeCombo = nullptr;         //时间(s)
	QComboBox* _lengthCombo = nullptr;       //长度(mm)
	QComboBox* _forceCombo = nullptr;        //力(N)

	QComboBox* _layoutCombo = nullptr;   //0 当前视图页新窗口/1 当前激活窗口/2 新视图页
	QCheckBox* _layoutGlobalCheck = nullptr;     //设为全局

	QPushButton* _okBtn = nullptr;
	QPushButton* _cancelBtn = nullptr;
};

} // namespace PostWindow
