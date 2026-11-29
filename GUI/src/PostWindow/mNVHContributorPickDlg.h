#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH 工具集 - 选择贡献项对话框（结果研究·部分和，openspec §7.2/design D8）
//
// 部分和"显示"流程先弹本框确认排除集合（design D8：先弹贡献项对话框（确认
// 排除集合）→ 按 D2 数据函数合成 → 产出）。
//
// 表格两列（原型 2026-11-11 实测：整窗 480×468、行号竖头灰带宽 41、行节距 26、
// 表头带 28、%列宽 200）：Contributor（"Mode N : <频率> Hz"，EIGEN MODES 模态
// 频率表）+ % To Exclude（可编辑列默认取页内"去除比例(%)"值——页面语义：选中
// 模态按该比例缩放后剔除/保留，design D2 partialSumSeries 口径）。选择语义=
// 行选中（ExtendedSelection，spec「选中 Mode N」；无勾选框列——原型即无）。
// % 列纯文本观感（1 位小数右对齐，原型 100.0），双击/编辑键经 delegate 现出
// QDoubleSpinBox 编辑器（ThemeManager 有 QDoubleSpinBox 整树重发分支，控件级
// QSS 文本化三件套会被抹——ui-spec §2/§3，故按需创建编辑器而非常驻控件）；
// 模态号存 Contributor 单元格 Qt::UserRole、% 值存单元格文本（ui-spec §4：
// 存档落 item、控件只做呈现与交互）。
//
// 2026-11-17 第六批 D1 裁定：表=调用方传入子集（页内模态列表多选集过滤后的
// pickedMap，调用侧空选警退），preselectedModes=传入子集全部键（整表预选）——
// 对话框机制零改动，仅内容口径换源；preselectedModes 语义即"表内要预选的键"
// （旧注释"页内模态列表选中集"作废——选中过滤已上移调用侧）。
//
// D7 字符串键双轨（openspec add-panel-contribution-analysis design D7，2026-11-20）：
// 新增 QString 键 ctor + QString 版选中带出，面板贡献量分析研究页部分和链消费
// （键=面板名，显示名=面板名原样——面板无 EIGEN 模态频率表、无频率后缀段；
// map 的 double 与 int 版 modeFreqs 签名同构，面板口径仅占位不消费）。
// 内部实现统一 QString 档案键+显示名表（design D7：表格机制 % To Exclude
// 编辑器/预选/ExtendedSelection 两版共用 buildContributorTable 单源；int 键版
// 行序仍按调用侧 map<int,double> 迭代序=模态号升序，selectedRatios 经
// QVariant 十进制串回转 int——档案值与行序与预选语义逐字节不变）。
//
// 形态：MechMainWindow::mFramelessDialog 白卡家族（标题栏常数与主钮接线照
// mNVHDisplayOptionsDlg 同款），模态 exec，取消不改、确定经 selectedRatios
// 带出选中模态→% 映射；preselectedModes=页内模态列表选中集（回显预选——
// spec 场景「选中 Mode N → 显示 → 对话框确定」，行选中下不预选则空确定）。
// =============================================================================

#include "mFramelessDialog.h"

#include "mpostwindow_global.h"   //MPOSTWINDOW_EXPORT（D7 单测消费：tests 链接
                                  // PostWindowd.lib 需对话框符号在导出面）

#include <QSet>
#include <QStringList>
#include <map>
#include <vector>

class QPushButton;
class QTableWidget;

//单测友元前置（tests/PostWindow/tst_PostPanelContributionPanel.cpp ⑩D7 双轨
//用例读私有 _table——对话框无既有测试先例，本批随双轨落码补无头构造回归，
//不为此扩公开 API）
class TestPostPanelContributionPanel;

namespace PostWindow {

//DLL 导出（tasks §5.3 单测消费：D7 双轨无头构造回归经 tests 链接消费；模态侧
//同族件 mPostNVHContributionPanel/PanelContributionModel 同模式——面板 UI 内部
//消费与导出面无冲突，存量调用零变化）
class MPOSTWINDOW_EXPORT mNVHContributorPickDlg : public MechMainWindow::mFramelessDialog
{
	Q_OBJECT
public:
	//modeFreqs=传入子集模态号→频率（Hz，D1 裁定=页内多选集过滤后的 pickedMap）；
	//defaultPct=% To Exclude 列默认值（页内"去除比例(%)"带入）；
	//preselectedModes=表内要预选的键（D1 裁定=传入子集全部键，整表预选）
	mNVHContributorPickDlg(const std::map<int, double>& modeFreqs,
		double defaultPct,
		const std::vector<int>& preselectedModes = std::vector<int>(),
		QWidget* parent = nullptr);

	//QString 键重载（design D7 面板轨）：contributorNames=面板名→占位值
	//（0.0，面板口径不消费该值——保持与 int 版构造签名同构）；defaultPct=
	//% To Exclude 列默认值（页内"去除比例(%)"带入）；preselected=表内要预选的
	//键（调用侧=面板列表选中集全键，模态 D1 裁定同构）
	mNVHContributorPickDlg(const std::map<QString, double>& contributorNames,
		double defaultPct,
		const QStringList& preselected = QStringList(),
		QWidget* parent = nullptr);

	//确定时的选中模态→%To Exclude（0~100）映射（取消路径不取）
	std::map<int, double> selectedRatios() const;

	//QString 版确定带出：面板名→%To Exclude（0~100；取消路径不取；% 解析
	//失败回默认/显式 0 合法——int 版同口径）
	std::map<QString, double> selectedPanelRatios() const;

private slots:
	void onAccept();

private:
	friend class ::TestPostPanelContributionPanel;

	//行描述（内部统一 QString 档案键，design D7）：key=档案键（UserRole 单源）、
	//displayText=Contributor 列呈现文本（模态="Mode %1 : <频率> Hz" 原命名路径、
	//面板=面板名原样）
	struct ContributorRow
	{
		QString key;
		QString displayText;
	};

	//白卡弹窗家族壳（窗口标题/标题栏常数/默认尺寸/DlgGeom 几何记忆——两版
	//ctor 共用零差异段，常数照 mNVHDisplayOptionsDlg 同款）
	void initDialogShell();

	//表格机制单源（design D7 两版共用）：行结构布局+表格（行号竖头+Contributor
	//+% To Exclude 可编辑列+ExtendedSelection+预选）+底钮行接线；rows 依调用侧
	//迭代序填充（int 版=模态号升序、QString 版=map 键升序）
	void buildContributorTable(const std::vector<ContributorRow>& rows,
		const QSet<QString>& preselectedKeys);

	double _defaultPct = 100.0;   //% 列默认值（页内去除比例，编辑器与解析兜底）
	QTableWidget* _table = nullptr;
	QPushButton* _okBtn = nullptr;
	QPushButton* _cancelBtn = nullptr;
};

} // namespace PostWindow
