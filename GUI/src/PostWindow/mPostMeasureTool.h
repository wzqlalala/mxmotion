#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include <QLineEdit>
#include <QVector>
#include <QVector3D>
#include <QMouseEvent>
#include <QPointer>
#include <QColor>
#include <QList>
#include <QHash>
#include "mxr/basic/PublicStruct.h"
#include "mPostMeasureData.h"

#include "mpostwindow_global.h"
#include "mPanelBase.h"

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MxFunctions { class mColorButton; }
namespace PostData { struct mMeasureLabelSettings; struct mMeasureTypeParams; struct mMeasureRecord; class mPostDataManager; class mPostModelData; }
using namespace MechMainWindow;


namespace mxr
{
	class REBUILD_PostRend;
    enum class SelectionInfoType : uint8_t;
    enum class PickFilter : uint64_t;
    class CCSMRendWidget;
}

namespace PostData
{
}

namespace PlotView
{
	class mPlotView;
}

class QComboBox;
class QPushButton;
class QVBoxLayout;
class QTableWidget;
class QLabel;
class QCheckBox;
class QRadioButton;
class QSpinBox;
class QTableWidgetItem;
class QHideEvent;
class QShowEvent;
class QDialog;

namespace MxFunctions
{
	class mPanelTable;
	class mGroupBox;
}

namespace PostWindow
{
	class mPostPickWidgetController;

    /*
    * 测量工具面板（V1.3 原型改造 FR-01~16 + 2026-11-12 V2 原型同步 D1-D12，
    * 统一编辑会话框架 CAEPostObjectEditors 测量接入口径）：
    * - 顶部全宽主操作按钮「测量数据管理及曲线生成」打开复核弹窗（回归保护对象）；
    * - 测量数据列表（管理折叠组）：类型筛选 + 名称搜索、复选/名称/类型/显隐(眼睛)/颜色
    *   列表（名称/类型表头三态排序、已选 N 项（筛选外 M）计数、全选/取消文案切换、
    *   行点击=选中记录进入编辑 D9）、新建按钮（D1，列表操作行+详情弹窗 controls）、
    *   显示/隐藏/删除、表尾下方通用行为三复选（自动隐藏/前缀/底色，全局即时生效——
    *   V2 裁定①维持）；
    * - 测量工具（工具折叠组，单一字段网格）：数据名称（必填+标签颜色色块）→
    *   测量类型（14 项，FR-33 增单元云图）→ 拾取对象（全宽拾取按钮）→ 坐标系（Q5 占位单选）→
    *   按类型显隐的测量参数行（FR-04~07 矩阵，快照随记录保存回填 FR-09）→
    *   编辑 footer（FR-34 V1.4：即时保存复选居左 + 取消编辑/保存修改双按钮占余宽
    *   同一行三元素，V1.4 移除的行为复选行不再保留；勾即时保存隐藏双按钮、复选恒显
    *   + 保存状态行）→ 「显示样式」可折叠细线框（按记录生效，无全局即时
    *   通道——D8）→ 状态行；
    * - 统一编辑会话（D2/D4/D5/D7，V2 推翻 Q3=A）：无创建态——面板常处编辑态，
    *   编辑对象=当前记录（初始选中首个记录，删空回退首个/空态）；「新建」立即登记
    *   唯一 id + 默认名"测量_N"（重名追加 _2/_3）入表标"待定义"并进入编辑；
    *   dirty 基线快照=已保存记录值，无修改时 保存修改/取消编辑 真实置灰，改回原值
    *   重新置灰；未保存时切行/新建/树入口经三选一确认弹窗（继续编辑/放弃并切换/
    *   保存并切换）；拾取不足可保存基本参数（记录保持"待定义"、不可见），补齐
    *   引用后保存完成同一条记录；即时保存复选（默认关、按模型会话内存保留）勾选
    *   隐藏按钮行、有效修改实时写回当前记录保留焦点光标、无效值留编辑区提示。
    */
	class MPOSTWINDOW_EXPORT mPostMeasureTool : public mPanelBase
	{
		Q_OBJECT

	public:
		/** 构造函数 */
		mPostMeasureTool(QWidget *parent = Q_NULLPTR);

		/** 析构函数 */
		~mPostMeasureTool();

		/** 根据当前面板是否显示设置拾取开关及信号连接 */
		void setPanelPickAndSignal(bool isshow);

        /** 初始化界面 */
        void newMeasureToolPanel(int caseId);

        /** 树联动：定位到指定记录进编辑（清搜索/类型筛选保证目标行可见；镜像缺失时
		 *  从全局管理器兜底重载；V2：dirty 时经三选一确认弹窗 allowSwitch 拦截）。
		 *  返回 false=记录不存在或被确认弹窗拦截 */
        bool editMeasureRecord(int id);

        /** 当前编辑记录 id（-1 无编辑对象；树"测量"分支高亮跟随用） */
        int currentEditingMeasureId() const;

        /** 会话记录条数（只读；视口上下文恢复 E2E 的 C4"对象条数不变"检查用） */
        int sessionRecordCount() const { return (int)_records.size(); }

        /** 树联动：设置记录显隐（面板眼睛列同款链路：镜像写回+行渲染+3D 标注同步） */
        void setMeasureRecordVisible(int id, bool visible);

        /** 树联动：删除单条记录（被删记录是编辑对象时按 D2 decorate 回退：
		 *  激活首个记录，表空则进空态禁用编辑区）。
		 *  返回 false=记录不存在 */
        bool deleteMeasureRecord(int id);

	private:

		//标签/记录结构定义已移至 PostData 层（PostData::mMeasureLabelSettings /
		//PostData::mMeasureRecord，随结果数据库缓存；面板持有镜像）
		using LabelSettings = PostData::mMeasureLabelSettings;
		using MeasureRecord = PostData::mMeasureRecord;
		using TypeParams = PostData::mMeasureTypeParams;

		/** 构建面板控件（语言文本由 slot_changeLanguage 设置） */
		void setupUI();

		/** 构建"测量数据管理及曲线生成"弹窗（Qt::Popup，懒创建） */
		void ensureReviewPopup();

		/** 弹窗在屏幕居中显示 */
		void popupCenter(QWidget* popup);

		/** 解析节点id的坐标（后处理按当前帧位移后位置，前处理按几何顶点） */
		bool nodeCoordinate(int nodeId, QVector3D& out);

		/** 获取拾取结果中的单个节点ID */
		int getPickResultID(mxr::SelectionInfoType selType);

        // 获取拾取结果的所有ID
        bool getPickResultIDs(mxr::SelectionInfoType selType, std::vector<int>& outAllIds);

		/** 当前测量数据类型的计算分支（0两点距离/1增量距离/2位置/…/11体积/12面积/13单元云图） */
		int currentCalcKind() const;

		/** 当前计算分支所需节点数（待接入类型按 1 个计） */
		int requiredNodeCount() const;

		/** 测量数据显示文本（按语言，设计 11 项+体积/面积） */
		QString typeName(int typeIndex, int lang) const;

		/** 按当前输入创建测量记录：计算结果并生成记录数据（失败弹提示，返回false表示未创建）。
		 *  v13：末尾按评审 C-2 合成快照写入 rec.params/rec.labels（创建/保存单一写点） */
		bool buildRecordFromInput(MeasureRecord& rec);

		/** 记录对象摘要文本（节点/单元/部件/面编号，按语言） */
		QString recordObjectText(const MeasureRecord& rec, int lang) const;

		/** 记录标签内容摘要文本（复核弹窗 tooltip 用，按语言） */
		QString recordLabelSummary(const MeasureRecord& rec, int lang) const;

		/** 记录主值（向量类按 params.showMagnitude/magnitudeType 分量组合取值，标量类取
		 *  原始值；幅值关返 0）——评审 C-1 幅值改道新快照 */
		double measurePrimaryValue(const MeasureRecord& rec) const;

		/** 记录主值文本（角度按设置换算弧度并带单位；向量类幅值关返回空） */
		QString measurePrimaryText(const MeasureRecord& rec, int lang) const;

		/** 记录结果全文（按记录标签设置现场格式化——距离/位置分量行受 params.displayX/Y/Z
		 *  门控，评审 C-1） */
		QString formatMeasureText(const MeasureRecord& rec, int lang) const;

		/** 3D 标签文本（0.40 语义+v13 改道）：单节点测量（位置/节点云图）首行=拾取节点号
		 *  （恒显）可并名称（显示名称），位置其后按 params.displayX/Y/Z 逐行取值（显示前缀
		 *  开关决定带不带 "X = " 标注）；多节点测量标题（无编号默认，Q7）+测量项命名
		 *  （显示名称）+主值（幅值按 params 快照，前缀开关决定带不带 "Mag = " 标注） */
		QString formatMeasureLabelLines(const MeasureRecord& rec, int lang) const;

		/** 展开/收起复核列表中某记录的详情行（对齐原型 ▶ 展开详情） */
		void toggleReviewDetail(int recordId);

		/** 在复核列表 row 处插入记录的详情行（19 项标签字段；"幅值"映射新快照） */
		void insertReviewDetailRow(int row, const MeasureRecord& rec);

		/** 收起/展开绘图区（对齐原型 measurementPlotCollapse） */
		void slot_plotCollapseClicked();

		/** 面板隐藏（切到其他面板/折叠收起宿主）时退出拾取模式 */
		void hideEvent(QHideEvent* event) override;

		/** 面板重显（切回面板）时恢复拾取条可见（云图/向量图 showEvent 对称恢复同款：
		 *  隐藏期 setPickWidgetVisible(false) 的显隐标志复位，已拾取数据原样保留） */
		void showEvent(QShowEvent* event) override;

		/** 列表 tooltip 拉模式 + 行键盘守卫（评审 C-4：Enter/Space 仅 col1/2 进编辑，
		 *  不破坏 col0 原生空格勾选） */
		bool eventFilter(QObject* watched, QEvent* event) override;

		/** 退出拾取模式：取消全部拾取按钮并恢复 PickNothing */
		void exitPickMode();

		/** FR-32 构建后处理通用拾取条控制器（mPostGeneralPickUp 工厂，云图面板同款
		 *  配置：无集合钮/解除拾取清高亮/白名单按当前类型动态返回）；拾取域接线
		 *  （pickActiveChanged→视口过滤器）与收割（dataChanged→草稿同步）在本函数
		 *  一次接好。仅后处理视口路径；前处理视口沿用旧拾取按钮 */
		void buildPickController();

		/** FR-32 通用拾取条收割回调：控制器 dataChanged → getAllData() 草稿同步。
		 *  节点域=按拾取序去重入 _pickedIds（定数类型超出 need 截断，容器累积无法
		 *  拒收）；面积域（calc12）=ElementFace 结果 (part_id, result_id2=渲染面 ID)
		 *  经 getCellFaceBySurfaceId 直译 (属主单元, 局部面号)+getNodeIdsBySurfaceId
		 *  面汤入四张平行草稿表（FR-31 拾取侧落地，13-技术方案改动点 #4 的控制器
		 *  链实现）；直译空手（旧数据代理）=状态行 fail-soft 提示。随后
		 *  onDraftChanged/updatePickStatus 与旧 slot_finishPick 尾链同口径 */
		void syncPicksFromController();

		/** FR-36 多节点路径（2026-11-25）：节点路径草稿增量求解缓存维护。锚点序
		 *  （拾取序）为已解锚点序的前缀延长且缓存有效 → 只解新增尾段并追加（共享
		 *  端点去重）；否则全量重建（单锚点=第 1 点仅记锚不求解）。段不连通=锚点
		 *  保留、解清空（回退保存链全解语义）+状态行点名节点对。消费点唯一=
		 *  buildRecordFromInput case 9（锚点序全等才复用）；失效点=activateRecord
		 *  （按记录重同步）/slot_dataTypeChanged（随拾取清空） */
		void updateDraftNodePathCache(const QList<int>& anchors);

		/** FR-32 拾取条空态默认文案（按当前类型拾取域；语言切换/类型切换重设） */
		QString pickControllerTip(int lang) const;

		/** 状态行刷新拾取进度（已选节点清单 + 还需数量/待接入提示） */
		void updatePickStatus();

		/** 状态行写入（空文案整行收起，对齐原型空态不留白） */
		void setStatusLabel(const QString& text);

		/** 记录 id 对应的列表数据下标（不存在返回 -1） */
		int dataIndexById(int id) const;

		/** 记录 id 不在面板镜像时从全局管理器兜底重载（树侧入口面板可能未打开过；
		 *  返回重载后记录是否可达） */
		bool ensureRecordLoaded(int id);

		/******** 类型参数矩阵与快照（02 §3.3 矩阵 / 03 §4.3-4.4 接口） ********/

		/** UI → 类型参数快照（读取当前勾选态；矩阵外组返回默认值） */
		TypeParams gatherTypeParamsFromUi() const;

		/** 类型参数快照 → UI（矩阵感知：只写该类型适用的组，不触碰其它组） */
		void applyTypeParamsToUi(const TypeParams& p, int calcKind);

		/** 显示的参数组复位默认全勾/X+Y+Z（评审建议 07：类型切换即复位，创建/编辑态一致） */
		void resetTypeParamsToDefaults();

		/** 旧 labels.magnitude 归一化（03 §4.3）：0无→(false,*)；1→(true,0)；
		 *  2/3/4→(true,1/2/3)；5/6/7 单分量无新承载→(true,0) 兜底（注释记录） */
		static void normalizeLegacyMagnitude(int legacyMagnitude,
			bool& showMagnitude, int& magnitudeType);

		/** UI → 显示样式快照（评审 C-2 合成口径：以 _labelSettings（三复选/颜色底座）
		 *  为底，显示样式框字段覆盖） */
		LabelSettings gatherStyleFromUi() const;

		/** 显示样式快照 → UI（样式框四组+名称行色块草稿） */
		void applyStyleToUi(const LabelSettings& lb);

		/** 类型参数行矩阵（02 §3.3）：按 calc 分支行级摘/插，行显隐统一 setRowVisible */
		void applyTypeParamRows(int calcKind);

		/** 三态主复选同步（组内全勾→勾/全不勾→空/部分→半选；组内成员变化即时刷新） */
		void syncMasterCheck(QCheckBox* master, const QList<QCheckBox*>& members) const;

		/******** 统一编辑会话（V2 D1-D7：无创建态；原型 CAEPostObjectEditors 测量接口） ********/

		/** D2/D9 行点击/键盘/树入口统一选中入口：dirty 时先过三选一确认（allow），
		 *  通过后激活目标记录（回填+基线重置）；返回 false=被确认弹窗拦截或记录不存在 */
		bool selectRecord(int recordId);

		/** D2 激活编辑对象（-1=空态）：回填记录快照进编辑区、重置 dirty 基线、
		 *  空态禁用编辑区（emptyFields）；不做 dirty 确认（调用方先过 allowSwitch） */
		void activateRecord(int recordId);

		/** D1/D2 新建：allow 拦截 → 关详情弹窗/退拾取/清拾取（FR-35 项④：面板草稿+
		 *  FR-32 通用拾取条模型，防旧引用残留展示/收割串入新记录）→ 登记唯一 id+
		 *  默认名"测量_N"（重名追加 _2/_3）入表标"待定义"→ 激活该记录 →
		 *  状态行待定义提示 → 焦点名称 */
		void beginCreateRecord();

		/** D3 取消编辑：恢复当前记录已保存值（回填+基线重置），保持编辑态 */
		void cancelEditRecord();

		/** D3/D6/D7 提交：名称必填+重名校验（失败红边/焦点/状态行，保持输入）→
		 *  引用齐备走 buildRecordFromInput 完成记录（计算+可见）；不足则按待定义
		 *  只保存基本参数（不可见、不算注）；immediate=true 为即时保存分支
		 *  （不退拾取/不回填→焦点光标保留）。返回 false=未写回 */
		bool commitEdit(bool immediate);

		/** X1（第2轮R1'）FR-23 路径延迟求解回调体（commitEdit pathSolve 分支的
		 *  singleShot 展开）：三选一弹窗在开时 singleShot 重排队延迟重试（Y1③
		 *  禁裸 return）；求解成功落盘（基线重捕）后执行受理的最新切换意图
		 *  （Y1②先复检源/目标记录仍存在，selectRecord 语义） */
		void finishPathSolve(int solveRecId, int solveTypeIdx, bool immediate);

		/** D5 allow 拦截：目标=当前编辑对象或无修改时放行；否则弹三选一确认
		 *  （继续编辑=返回 false；放弃并切换=先恢复已保存值；保存并切换=提交成功
		 *  才放行，失败留在原对象并模态提示原因——FR-35 症状B）。返回 true=已放行 */
		bool allowSwitch(int targetId);

		/** D5 三选一确认弹窗（懒创建，objectName=postObjectDirtyDialog；Esc=继续编辑） */
		void ensureDirtyDialog();

		/** D4 dirty 基线快照：对当前编辑区草稿（名称/类型/类型参数/显示样式）
		 *  做规范化序列化（与记录同口径） */
		QString captureDraftSnapshot() const;

		//R3-4（批2）：recordSnapshot(rec) 死代码已删除——基线实际走 captureDraftSnapshot
		//（activateRecord/commitEdit 重捕），本函数零调用

		/** D4 重算 _dirty=有编辑对象 && 当前草稿快照≠基线，并刷新按钮置灰/保存状态行 */
		void refreshDirty();

		/** D4/D6 changed() 汇总入口：编辑区任一草稿控件变化 → 重算 dirty + 即时保存调度 */
		void onDraftChanged();

		/** D6 即时保存写回调度（去抖单发；queueMicrotask 对应 QTimer::singleShot(0)） */
		void scheduleImmediateSave();

		/** D7 记录引用完整性：ids 数 ≥ 该类型所需引用数（counts 表=nodesForCalc；
		 *  旧记录天然满足=legacy 分支） */
		bool recordComplete(const MeasureRecord& rec) const;

		/** D2 唯一默认名：uniqueName("测量_N", 现有名集合)——重名追加 _2/_3（原型口径） */
		QString uniqueDefaultName(int seq) const;

		/** D2 空态禁用编辑区（emptyFields）：编辑区全部 input/select/button 置 disabled
		 *  （含显示样式框），再次激活时按清单恢复 */
		void setEditAreaEnabled(bool on);

		/** D3/D6 编辑区状态刷新（mode()+refresh）：按钮文案恒 保存修改/取消编辑、
		 *  启停=dirty、按钮行随即时保存隐藏、保存状态行文案 */
		void refreshEditState();

		/** [调试] ui-shot 新建驱动（V2 新状态 14_pending_new） */
		Q_INVOKABLE void slot_debugClickNew();

		/** [调试] ui-shot dirty 态驱动：对当前编辑区制造一处修改（名称尾追加"x"） */
		Q_INVOKABLE void slot_debugMakeDirty();

		/** [调试] ui-shot 名称校验态驱动：清空名称文本（红边校验入口） */
		Q_INVOKABLE void slot_debugClearName();

		/** [调试] ui-shot 即时保存态驱动：勾选/取消即时保存复选 */
		Q_INVOKABLE void slot_debugSetImmediateSave(bool on);

		/** 编辑行高亮（col1/col2 selected 底+名称格前景，跳过颜色格色源；切换必清旧行） */
		void applyEditHighlight();

		/** [调试] ui-shot 三选一弹窗态驱动：制造 dirty 后按行切换（弹窗停留） */
		Q_INVOKABLE void slot_debugShowDirtyDialog();

		/** [调试] ui-shot 编辑态驱动：按记录下标直接激活（绕过 dirty 确认，测试专用） */
		Q_INVOKABLE void slot_debugEnterEditMode(int index);

		/******** 列表排序（评审 C-3：sortingEnabled 恒关+手动三态） ********/

		/** 按 _sortColumn/_sortOrder 手动排序（仅界面行序，不动 _records 存储序；
		 *  UserRole id/checkState 随 item 迁移，已选与编辑高亮按 id 重刷） */
		void applySort();

		/** 名称/类型表头三态箭头刷新（未激活↕/升↑/降↓；其余列无箭头） */
		void refreshSortHeaders();

		/** 插入一条记录行（行卫式+比较子类 item+渲染；返回名称单元格） */
		QTableWidgetItem* createTableRow(const MeasureRecord& rec);

		/** 当前编辑记录的可视行号（无返回 -1） */
		int editingRowIndex() const;

		/** 按行数据渲染管理列表各单元格 */
		void renderRow(int row);

		/** 管理列表空表提示与显隐同步 */
		void refreshEmptyState();

		/** 管理列表联动：过滤显行、已选计数与按钮启停、状态行文案、已选 N 项 */
		void syncManagerState();

		/** 管理列表按当前筛选条件显隐行 */
		void applyManagerFilter();

		/** 勾选行整行高亮（对齐原型 tr:has(input:checked) 选中底色） */
		void applyCheckedRowBackground(int row);

		/** 勾选记录批量显隐（显示/隐藏按钮） */
		void setCheckedRecordsVisible(bool visible);

		/** 拾取按钮文案随当前类型拾取域联动（节点/单元/几何体/几何面；armed=进行中文案） */
		QString pickButtonLabel(bool armed, int lang) const;

		/** 测量记录按帧计算并绘制到详情弹窗右侧 PlotView（单条：仅选中记录；多条：全部显示记录） */
		void plotRecords(const QList<int>& recordIds);

		/** 当前绘制目标记录集合（单条曲线=选中行；多条=全部显示记录） */
		QList<int> currentPlotRecordIds() const;

		/** 3D 测量标注全量重建（可见记录的两点连线+结果文字；显隐/颜色/创建/删除/换帧后调用；仅后处理视口） */
		void updateMeasureAnnotations();

		/** 记录按指定帧重算原始结果（FR-04 随帧重算；rawValues 同款契约：向量类
		 *  {X,Y,Z}/标量类{值}/角度类{度}，plotRecords 同口径原语——真实位移，不含
		 *  变形系数/爆炸偏移）。帧表/位置/位移经 q 门面按节点轻量直读（S6 第4轮
		 *  重接：2 参签名，无旧链整帧哈希拷贝）；相对位移/相对角度 3/4 的首帧基准
		 *  与增量距离/增量角度 1/6 的逐时间步上一步基准均内部自取。返回空向量=
		 *  当前帧取值失败，调用方回退创建帧快照（tooltip/详情行单条拉模式路径） */
		QVector<double> computeRawValuesForFrame(const MeasureRecord& rec, int frameId) const;

		/** 复核弹窗已展开详情行随帧重算刷新（FR-04：弹窗可见时随重建同步重算
		 *  "测量结果"字段；不可见时不刷，下次打开 renderReviewTable 现场格式化） */
		void refreshExpandedReviewDetails();

		/** 清空 3D 测量标注（记录清空后调用） */
		void clearMeasureAnnotations();

		/** 曲线弹窗空表提示与绘制按钮启停同步 */
		void syncReviewState();

		/** 曲线 Y 轴选项按绘制目标记录适用性重建：全为向量类分支给 X/Y/Z/合量，
		 *  含标量类型仅"结果"——不把标量结果当作分量（需求 V1.1 §5） */
		void refreshYAxisOptions();

		/** 重建曲线弹窗记录列表（按弹窗内筛选条件） */
		void renderReviewTable();

		/** 测量记录缓存写回（面板镜像 → 结果数据库） */
		void syncMeasureCache();

		/** 从结果数据库加载测量记录缓存并重建列表行 */
		void loadMeasureCache();

		/** 测量历史管理器（全局会话级；面板/视口未就绪时返回空） */
		PostData::mPostDataManager* measureManager() const;

		/** 当前语料会话键（H2）：桥会话登记裸指针身份（findPostBridgeSession 空名
		 *  直查；重导入/换结果=覆盖释放旧会话→指针换代）。无登记=nullptr（守卫
		 *  不启用）。仅作身份比较，不解引用不持强引用 */
		void* corpusSessionKey() const;

		/** [调试] ui-shot 数据态注入：取当前结果前两个节点伪造两点距离记录并勾选，
		 *  供 3D 标注/详情弹窗数据态的自动化验证（免拾取交互）。
		 *  经 mUiShotController invokeMethod 按名调用，必须 Q_INVOKABLE */
		Q_INVOKABLE void slot_debugInjectDistanceRecord();

		/** [调试] ui-shot 取证驱动（距离分量可见效果修复 2026-11-25）：两点距离
		 *  记录 3D 标签四态——0=全勾(X/Y/Z+幅值) 1=仅X 2=仅幅值(分量全关)
		 *  3=全关(分量+幅值全关，仅标题)。改写全部 page0 记录 params+同步草稿
		 *  复选+重建标注。invoke 驱动参数解析仅支持 bool/int 同型 ≤2 参（坑 70
		 *  族），四态以 int 状态码表达；仅调试取证链消费，生产路径零调用。
		 *  经 mUiShotController invokeMethod 按名调用，必须 Q_INVOKABLE */
		Q_INVOKABLE void slot_debugDistanceCompState(int state);

		/** [调试] ui-shot 面积数据态注入（FR-31 坑 40 整窗验证）：免拾取交互经
		 *  V2 渲染代理取首个边界面片（getAll3DElements→getMeshSurfaceByElementId
		 *  →getCellFaceBySurfaceId→getNodeIdsBySurfaceId 面三角汤），沿真实创建
		 *  链同源构件按当前帧组装面积记录并激活进编辑态、面片台账入运行态表——
		 *  供"面轮廓线框+形心面积标注"整窗截图验收与换帧跟随取证 */
		Q_INVOKABLE void slot_debugInjectAreaRecord();

		/** [调试] ui-shot 单元云图数据态注入（FR-33 坑 40 整窗验证）：免拾取交互
		 *  两段式——①驱动云图面板 comboVariable 逐索引应用渲染探测首个单元型值面
		 *  （varType==1，命中后拾取单元=值最大单元）；②沿创建链同源组装 calc 13
		 *  记录（ids[0]=单元真实号）激活进编辑态。全部变量非单元域→保留当前活跃
		 *  值面注入 NaN 占位记录（变量类型守卫取证路径：值行省行+一次性提示）。
		 *  经 mUiShotController invokeMethod 按名调用，必须 Q_INVOKABLE */
		Q_INVOKABLE void slot_debugInjectElementContourRecord();

		/** [调试] ui-shot N 节点路径数据态注入（FR-36 坑 40 整窗验证）：免拾取交互
		 *  贪心最远点链取 N 个锚点（默认 4，2~16 夹取；2 节点=旧口径回归取证同
		 *  入口），逐段沿真实创建链同源构件 solveMeasureNodePath 求解拼接 pathIds
		 *  组装 calc 9 记录并激活进编辑态（草稿缓存同步=后续保存链 pathPreserve）。
		 *  追加语义：编辑态 calc 9 且当前拾取序=锚链前缀时退化为"续拾"——只追加
		 *  剩余锚点走真实拾取下游链（updateDraftNodePathCache 增量+onDraftChanged
		 *  即时保存调度+updatePickStatus），需求③边拾取边显示两帧对比驱动入口。
		 *  经 mUiShotController invokeMethod 按名调用，必须 Q_INVOKABLE */
		Q_INVOKABLE void slot_debugInjectPathRecord(int nodes = 4);

		/** [调试] ui-shot 类型参数矩阵驱动：按类型下标切换测量类型（verify_panel 4~8 态） */
		Q_INVOKABLE void slot_debugSelectType(int index);

		/** [调试] ui-shot 排序态驱动：col=1名称/2类型，order=1升/2降（verify_panel 12 态） */
		Q_INVOKABLE void slot_debugToggleSort(int col, int order);

		/** 弹窗文本中英文切换（弹窗懒创建，未创建时跳过） */
		void applyPopupsLanguage(int lang);

	private slots:

		/** 切换中英文 */
		void slot_changeLanguage(int language);

		/** 详情弹窗 X/Y 轴下拉切换：已绘制过则按新轴变量立即重绘（原型 D9） */
		void slot_reviewAxisChanged(int index);

		/** 选择「测量类型」下拉（切换即取消拾取并复位+类型参数行矩阵重排） */
		void slot_dataTypeChanged(int index);

		/** 「拾取对象」拾取按钮：点击进入/退出拾取 */
		void slot_pickNodeClicked(bool checked = false);

		/** 接收拾取信号 */
		void slot_finishPick(mxr::FinishPickInfo info);

		/** 保存修改按钮（V2：恒编辑态提交当前记录 commitEdit(false)；dirty 置灰时禁用） */
		void slot_createButton();

		/** 搜索框过滤测量记录 */
		void slot_searchChanged(const QString& text);

		/** 类型筛选切换测量记录 */
		void slot_typeFilterChanged(int index);

		/** 全选按钮：全勾/全不勾可见记录（文案随全勾态切换） */
		void slot_selectAllClicked();

		/** 显示/隐藏按钮：勾选记录批量显隐 */
		void slot_showSelectedClicked();
		void slot_hideSelectedClicked();

		/** 删除按钮：移除勾选记录（编辑记录被删自动退出编辑态） */
		void slot_deleteButton();

		/** 列表复选变化：同步已选计数/勾选底色/编辑高亮重刷（评审建议 05） */
		void slot_itemChanged(QTableWidgetItem* item);

		/** 颜色单元格点击：弹出取色弹窗 */
		void slot_showColorPopup(int row);

		/** 数据名称行标签色块：弹出取色弹窗（草稿写 _labelSettings.color） */
		void slot_labelColorPick();

		/** 表头排序点击（仅名称/类型列；评审 C-3 封锁其余列） */
		void slot_headerSectionClicked(int logicalIndex);

		/** 通用行为三复选（自动隐藏/前缀/底色）：全局语义即时生效（S3 已裁口径） */
		void slot_listFlagChanged();

		/** 测量数据管理及曲线生成按钮：弹出曲线弹窗（打开时重建列表） */
		void slot_showReviewPopup();

		/** 曲线弹窗：搜索/类型筛选刷新列表 */
		void slot_reviewSearchChanged(const QString& text);
		void slot_reviewTypeChanged(int index);

		/** 曲线弹窗：绘制按钮（单条曲线=仅所选记录，否则全部显示记录） */
		void slot_plotClicked();

		/** 云图/动画换帧全局通知（postCloudFrameChanged，GUI 全局单例信号、不带
		 *  视口名）：守卫 → 播放态门控（Q3 落帧口径：播放中不刷，停止/暂停/拖帧
		 *  落定即刷）→ 本视口帧号去重（同帧重应用/他视口换帧不重建）→
		 *  updateMeasureAnnotations 批量重建 */
		void slot_onCloudFrameChanged();

    private:

		QVBoxLayout*					_mainLayout{};		//主布局

		//--------- 测量数据列表 ---------
		FoldSection*					_manageFold{};		//管理折叠组
		QComboBox*						_typeFilterCombo{};	//类型筛选
		QLineEdit*						_searchEdit{};		//搜索名称
		MxFunctions::mPanelTable*		_table{};			//记录列表（复选/名称/类型/显隐/颜色；共享管理表格件，空态覆盖层内置）
		QPushButton*					_btnSelectAll{};	//全选（文案随可见全勾态 全选/取消）
		QLabel*							_lblSelectedCount{};	//已选 N 项（helper 11px，全选旁实时计数 FR-11）
		QPushButton*					_btnShow{};			//显示
		QPushButton*					_btnHide{};			//隐藏
		QPushButton*					_btnDelete{};		//删除
		QCheckBox*						_chkAutoHideList{};	//通用行为三复选：自动隐藏（FR-12，表尾下方 3 等分）
		QCheckBox*						_chkPrefixList{};	//通用行为三复选：前缀
		QCheckBox*						_chkFillList{};		//通用行为三复选：底色（原"填充"改名）
		QLabel*							_managerStatusLabel{};	//管理状态行（共N条/已选M条）

		//--------- 测量工具 ---------
		FoldSection*					_toolFold{};		//工具折叠组
		PanelLabel*						_nameLabel{};		//数据名称标签（M-M5 词面统一；20261120 词面对齐原型）
		QLineEdit*						_edtName{};			//数据名称（必填，占位"请输入数据名称"；FR-03）
		mColorButton*					_btnLabelColor{};	//标签颜色色块（名称行右端；FR-02①）
		PanelLabel*						_typeLabel{};		//测量类型标签
		QComboBox*						_comboBox{};		//测量类型（原型 11 项+体积/面积+单元云图 FR-33）
		PanelLabel*						_pickLabel{};		//拾取对象标签
		QPushButton*					_btnPickNode{};		//拾取对象（全宽拾取按钮，拾取中"正在拾取…"；FR-32 起仅前处理视口路径显示，后处理视口由 _pickController 通用拾取条接管）
		mPostPickWidgetController*		_pickController{};	//FR-32 后处理通用拾取条控制器（mPostGeneralPickUp 工厂，云图面板同款；仅后处理视口拾取走此链——武装/Esc/hideEvent 清理经 setPickActive/setPickWidgetVisible 收口）
		QWidget*						_pickIconView{};	//按钮右端"›查看"禁用占位图标（B-4：功能不接，仅界面占位；S6-R4 实体=匿名命名空间 PickIconHost 自绘件，QLabel QSS 路径裁剪 DPR 位图）
		QWidget*						_pickIconClear{};	//按钮右端"清除"禁用占位图标（同上）
		PanelLabel*						_coordLabel{};		//坐标系标签
		QComboBox*						_cmbResolvedIn{};	//坐标系（Q5 占位：仅"全局坐标系"）
		//显示样式框四分区标签（R3-L1：原匿名局部 QLabel 恒中文——存成员指针
		//供 slot_changeLanguage 切语言重设文案）
		PanelLabel*						_styleLblFont{};	//字号字体
		PanelLabel*						_styleLblPrecision{};	//数值精度
		PanelLabel*						_styleLblAngleUnit{};	//角度单位
		PanelLabel*						_styleLblShowInfo{};	//显示信息

		//类型参数行（FR-04~07 矩阵；行显隐统一走 _toolFold->setRowVisible，坑 27）
		QCheckBox*						_cmpAll{};			//距离分量/坐标分量 主复选（tristate，标题文案随类型切换）
		QCheckBox*						_chkDispX{};		//分量 X
		QCheckBox*						_chkDispY{};		//分量 Y
		QCheckBox*						_chkDispZ{};		//分量 Z
		QWidget*						_cmpRow{};			//分量行容器（X/Y/Z 三分拼接共框，B-2）
		QCheckBox*						_chkShowMag{};		//□显示幅值（距离类；复选+文字居标签列 84px，B-3）
		QComboBox*						_cmbMagType{};		//幅值类型（X+Y+Z/X+Y/X+Z/Y+Z；未勾显示幅值时禁用保留值）
		QWidget*						_magRow{};			//幅值行容器（幅值类型下拉）
		QCheckBox*						_angAll{};			//投影角度 主复选（tristate）
		QCheckBox*						_chkProjX{};		//投影 X（悬停：投影到YZ平面）
		QCheckBox*						_chkProjY{};		//投影 Y（悬停：投影到XZ平面）
		QCheckBox*						_chkProjZ{};		//投影 Z（悬停：投影到XY平面）
		QWidget*						_angRow{};			//投影角度行容器（X/Y/Z 三分拼接共框，B-2）
		QCheckBox*						_chkTrueAngle{};	//□真实角度（Q2 占位仅存参数）
		QWidget*						_trueAngleRow{};	//真实角度行容器
		QCheckBox*						_cenAll{};			//圆心坐标 主复选（tristate）
		QCheckBox*						_chkCenX{};			//圆心 X
		QCheckBox*						_chkCenY{};			//圆心 Y
		QCheckBox*						_chkCenZ{};			//圆心 Z
		QWidget*						_cenRow{};			//圆心坐标行容器（X/Y/Z 三分拼接共框，B-2）
		QCheckBox*						_chkRadius{};		//□半径（Q2 占位仅存参数）
		QWidget*						_radiusRow{};		//半径行容器
		QLabel*							_dataCaption{};		//显示数据 行标题
		QCheckBox*						_chkContourVal{};	//□结果值（云图族 calc 8/13 显示；路径走 _chkPathVal，BUG-04）
		QCheckBox*						_chkPathVal{};		//□结果值（路径）
		QCheckBox*						_chkPathDist{};		//□路径距离（Q2 占位仅存参数）
		QWidget*						_dataRow{};			//显示数据行容器

		QPushButton*					_btnNew{};			//新建（D1：列表操作行尾部+详情弹窗 controls 双挂点，随弹窗显隐搬迁）
		QPushButton*					_btnNewInPopup{};	//D10 详情弹窗内新建（弹窗 controls 行；点击关弹窗+beginCreate）
		QWidget*						_editFooter{};		//FR-34 V1.4 footer 行（单行 HBox 三元素：即时保存复选居左+取消编辑/保存修改双按钮占余宽；V1.4 移除的行为复选行不再保留）
		QCheckBox*						_chkImmediate{};	//D6 即时保存复选（默认关；勾选隐藏双按钮、自身恒显）
		QPushButton*					_btnCancelEdit{};	//取消编辑（语义=恢复当前记录已保存值，D3）
		QPushButton*					_btnCreate{};		//保存修改（提交当前记录；dirty 置灰）
		QLabel*							_saveStateLabel{};	//D6 保存状态行（即时保存+dirty 未写回提示，role=status；FR-34 独立折叠行，显隐走 setRowVisible 坑 27）

		//「显示样式」可折叠细线框（W1 标题折叠变体，原标签内容弹窗外移 FR-02；照搬标签面板 _styleBox 模式）
		MxFunctions::mGroupBox*			_styleBox{};		//显示样式框
		QComboBox*						_cmbFontSize{};		//字号（8~72 15 档，默认 32）
		QComboBox*						_cmbFontFamily{};	//字体（微软雅黑/宋体/Arial/Noto Sans；Q8 仅存参数）
		QSpinBox*						_spnPrecision{};	//数值精度（0-15，默认 3）
		QComboBox*						_cmbFormat{};		//数值格式（科学计数/小数表示，B-1；默认小数表示）
		QRadioButton*					_radDegree{};		//角度单位-度数（默认）
		QRadioButton*					_radRadian{};		//角度单位-弧度
		QCheckBox*						_chkShowName{};		//显示信息-数据名称（默认开）
		QCheckBox*						_chkShowSystem{};	//显示信息-坐标系（默认开；Q7 仅存参数暂不渲染）

		QLabel*							_statusLabel{};		//测量状态行（拾取中/最新结果/编辑：<名称>）

		QPushButton*					_btnManager{};		//测量数据管理及曲线生成

		//--------- 测量记录 ---------
		QList<MeasureRecord>			_records;			//记录数据（行 UserRole 存 id 关联）
		int								_nextId{ 1 };		//记录 id 计数
		QHash<int, int>					_typeCounters;		//各类型已创建计数（名称 两点距离_N）
		LabelSettings					_labelSettings;		//新建默认底座（三复选/颜色等全局语义字段，S3 已裁口径）
		LabelSettings					_defaultLabels;		//P18：新建 defaults 快照（面板初始化捕捉的默认标签设置；
															//beginCreateRecord 重置口径；语言切换随 P14 链重捕捉）
		QColor							_labelColorDraft{ 0xFF, 0xFF, 0xFF };	//标签色草稿（名称行色块；同步 _labelSettings.color）
		QList<int>						_pickedIds;			//当前拾取收集的节点id（按拾取序）
		QList<int>						_draftPathAnchors;	//FR-36 路径草稿缓存：已解拾取锚点序（与 _draftPathIds 对应；拾取期增量求解状态）
		QList<int>						_draftPathIds;		//FR-36 路径草稿缓存：已解路径节点序（段=相邻锚点对各自最短路径拼接，共享端点去重；空=缓存无效）
		double							_draftPathLength{ 0.0 };	//FR-36 路径草稿缓存：已解段参考总长和（创建帧初始坐标口径，与 solveMeasureNodePath 同源）

		/******** 统一编辑会话（V2 D1-D7；无创建态草稿） ---------（编译修复 2026-11-19：本行横幅注释原缺行内闭合符，致下方成员声明整块被吞）********/
		int								_editingId{ -1 };	//当前编辑记录 id（-1=空态，编辑区禁用）
		QString							_editBaseline;		//D4 dirty 基线：当前编辑记录的已保存值快照
		bool							_dirty{ false };	//D4 当前草稿≠基线（按钮置灰/即时保存调度依据）
		bool							_immediateSave{ false };	//D6 即时保存（按模型会话内存保留）
		int								_sessionCaseId{ -1 };	//D6 会话隔离：caseId 变化即重置即时保存
		bool							_filling{ false };	//回填编辑区进行中（抑制 changed 递归）
		bool							_immediateQueued{ false };	//D6 去抖单发守卫
		bool							_pathSolvePending{ false };	//FR-23 裁定③：节点路径延后求解在途守卫（保存双击/连击防重复入队）
		bool							_pendingSwitch{ false };	//X1（第2轮R1'）回调完成切换·意图仲裁单槽：路径延迟求解在途期间
																	//受理的最新"保存并切换"意图（Y1：单槽+最新意图优先——在途
																	//期间任何 allowSwitch 决议覆盖/清除；"继续编辑"决议必须清除，
																	//防闭包完成后幽灵切换到旧目标；hideEvent 不取消=与异步保存
																	//完成语义一致）
		int								_pendingSwitchTarget{ -1 };	//受理的切换目标：>=0=目标记录 id（selectRecord 语义）；-1=新建
																	//（beginCreateRecord 语义）
		QList<QWidget*>					_editWidgets;		//D2 空态禁用清单（编辑区全部草稿控件）

		//--------- 列表排序（S-D 三态：单列激活、升↔降循环、无第三击回"无"） ---------
		int								_sortColumn{ -1 };	//排序激活列（1名称/2类型；-1 未激活）
		int								_sortOrder{ 0 };	//0未激活 1升 2降

		QMetaObject::Connection			_pickConn{};		//拾取信号连接（唯一随面板显隐断开的钩：隐藏=退出拾取态）
		QMetaObject::Connection			_frameConn{};		//帧变化 → 3D 测量标注跟随当前帧位置（H1 常驻：面板隐藏不断开，标注层持续可见须跟随）
		QMetaObject::Connection			_cameraConn{};		//相机变化 → 自动隐藏标签重评估（H1 常驻：面板隐藏不断开）
		QMetaObject::Connection			_deformConn{};		//变形系数变化 → 标注位置随渲染变形重算（H1 常驻：面板隐藏不断开）
		QMetaObject::Connection			_interpConn{};		//【审计 C-01】参数化插值档推进 → 标注随插值变形逐 tick 重算（unify-anim-playback：Parametric playTick 不发行域事件，frame/deform 两钩子均不可达；H1 常驻：面板隐藏不断开）
		QMetaObject::Connection			_cloudFrameConn{};	//postCloudFrameChanged → 换帧标注跟随（GUI 全局单例信号；不随面板显隐断开——隐藏期间换帧标注仍跟随）
		int								_annotatedFrame{ -1 };	//上次重建时本视口 _cloudFrame（换帧去重缓存）
		void*							_recordsCorpusKey{ nullptr };	//H2（审计 M-G2）：镜像记录所属语料会话键（findPostBridgeSession 裸指针身份；loadMeasureCache/syncMeasureCache 时点绑定）——隐藏期换模型/重导入后指针换代，常驻换帧链据此判 stale：旧模型记录不得在新语料号域错位重估（updateMeasureAnnotations 内 stale 门全隐藏，null=无桥会话不启用守卫）
		QSet<QString>					_measureFontKeys{};	//已提交 3D 标注文字的记录 key（mMeasure_<id>）
		QHash<int, int>					_recordObjectIds;	//recordId→场景标注对象 id 平行表：每条测量记录对应一个 MeasureAnnotation 场景对象（首建 addObject 接 id，此后 updateObject 改参）；MeasureRecord 为 PostData 数据层结构，不动
		QHash<int, QVector<int>>		_pathElemCache;		//FR-30 运行态缓存：记录 id→节点路径段属主真实单元号表（段 i=pathIds[i]→pathIds[i+1]，-1 查无属主）。标注时惰性解析（q 拓扑图平行边表，多属主取首见），语料换代整表清空；运行态不随记录持久（重解链 remove 失效）
		void*							_pathElemCorpusKey{ nullptr };	//FR-30 段属主缓存语料代次键（H2 同款：键换代即整表清空，防跨语料号域错值）
		QVector<int>					_pickedFaceLocals;	//FR-31 面拾取草稿：局部面号（与 _pickedIds 平行；仅后处理面积拾取填充）
		QVector<int>					_pickedFaceParts;	//FR-31 面拾取草稿：部件号（平行）
		QList<QList<int>>				_pickedFaceNodes;	//FR-31 面拾取草稿：面三角汤真实节点号（平行；帧无关直存直用）
		QHash<int, QVector<int>>		_areaFaceLocals;	//FR-31 运行态台账：记录 id→各拾取面片局部面号（与 rec.ids 平行）。BasicData 序列化冻结（本期零改动）→运行态不持久：重开后台账缺失按退化口径（数值冻结创建帧快照、无线框，known-diff 登记）
		QHash<int, QVector<int>>		_areaFaceParts;		//FR-31 运行态台账：记录 id→各拾取面片部件号（平行；线框 getHighLightVertexByCellFace 入参）
		QHash<int, QList<QList<int>>>	_areaFaceNodes;		//FR-31 运行态台账：记录 id→各拾取面片三角化真实节点号表（帧无关，面积引擎随帧消费）
		bool							_reviewPlotted{};	//详情弹窗已出过曲线（轴切换重绘的门控）

        QHash<QPushButton*, mxr::PickFilter>      _buttonPickFilters;             // 按钮对应的拾取类型


        bool                            _isCurrPostViewport;                        // 当前是不是后处理窗口
        bool                            _isCurrStateValid;                          // 当前是不是处于可用状态
        // 前处理时
        QPointer<mxr::CCSMRendWidget>   _preRend;           // 前处理视口(视口删除时随QObject析构自动置空)


        // 后处理时
        QPointer<mxr::REBUILD_PostRend> _postRend;		//暂存视口(同上)

		//--------- 测量数据管理及曲线生成弹窗 ---------
		QWidget*						_reviewPopup{};		//弹窗（Qt::Popup，点击外部自动关闭）
		QComboBox*						_rvTypeCombo{};		//类型筛选
		QLineEdit*						_rvSearchEdit{};	//搜索名称
		MxFunctions::mPanelTable*		_rvTable{};			//记录列表（实体▶可展开/编号/颜色/类型/坐标系；共享管理表格件）
		QCheckBox*						_rvLiveLink{};		//实时关联（原型置灰，待接入）
		QCheckBox*						_rvSingleCurve{};	//单条曲线（仅绘制所选记录）
		QComboBox*						_rvTargetCombo{};	//绘制位置（预览图/曲线窗口）
		QComboBox*						_rvXCombo{};		//X轴（时间/帧号）
		QComboBox*						_rvYCombo{};		//Y轴（X/Y/Z/合量）
		QPushButton*					_rvPlotBtn{};		//绘制
		QPushButton*					_btnCollapsePlot{};	//收起绘图/展开绘图
		QWidget*						_plotSection{};		//绘图区（右栏，可收起）
		QWidget*						_plotPlaceholder{};	//绘图空态占位（暂无测量结果）
		PlotView::mPlotView*			_rvPlotView{};		//详情弹窗右侧绘图（PlotView，绘制位置=预览图）
		QSet<int>						_expandedReviewIds;	//复核列表已展开详情的记录 id

		//--------- D5 未保存切换三选一确认弹窗（postObjectDirtyDialog） ---------
		QDialog*						_dirtyDialog{};		//懒创建模态弹窗（Esc=继续编辑）
		QLabel*							_dirtyMessage{};	//提示文案（"'名'有未保存的修改。是否保存后切换？"）
		QPushButton*					_dirtyStayBtn{};	//继续编辑
		QPushButton*					_dirtyDiscardBtn{};	//放弃并切换
		QPushButton*					_dirtySaveBtn{};	//保存并切换（主键）
	};
}
