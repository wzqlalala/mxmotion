#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include "mStrengthReportConfig.h"
#include "mStrengthReportContainerProbe.h"
#include "mStrengthReportAutoPreview.h"   //三期批次 A：Tab0 主视图部件+装配结果类型
#include "mStrengthReportAutoCapture.h"   //三期批次 C：全自动批量截图链控制器+逐槽结果

class QCheckBox;
class QComboBox;
class QEventLoop;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;
class QTabWidget;
class QProgressBar;

namespace StrengthReport
{
	class mStrengthReportContainerProbe;
	class mStrengthReportEngineRunner;
	class mStrengthReportProjectConfig;
	class MergedHeaderView;   //【表头真合并渲染补丁 2026-11-19】工况表格区横向表头
	                          //子类（paintSection 按 col_span 整体绘制跨列区段，
	                          //定义在 mStrengthReportDlg.cpp）

	/*
	* "强度计算报告导出"主对话框（R10 独立对话框；02 §3.2~3.4；03 §4.5）：
	* 顶部规则模板加载态栏（浏览/重新校验/状态行五态）+ 四页签（①基础信息与文本槽
	* ②工况与表格 ③截图槽管理 ④导出）+ 底部进度/保存为项目配置/重新校验/一键导出。
	* 非模态打开（T-23/B15/U-01=A：页签③"切变量↔回抓取"交替流在应用级模态下不可达）；
	* 同输出路径并发面=引擎启动前占用探测一处闭合（C-10）。
	* 槽位清单由已加载容器 rules 声明驱动（T-08，UI 不写死槽数）。
	* 状态机（02 §3.4）：未加载/容器损坏/校验失败 N 条[查看全部]/版本不符/
	* 已加载·有缺项（黄字预警，不阻断）/导出中（仅[取消]可用）/成败回显。
	* 视口与项目状态（T-23/D-13）：sig_viewportRemoved/切换模型→[抓取当前视口]禁用、
	* 页签①自动采集区标"数据待刷新"、已抓截图保留（按 <项目标识>/<槽键> 目录组织——V-05）。
	*/
	class MPOSTWINDOW_EXPORT mStrengthReportDlg : public QDialog
	{
		Q_OBJECT
	public:
		//单例弹出（非模态：不设 WindowModality——既有 mExportReportDlg 应用级模态理由
		//=同步渲染独占，TDR 异步导出已消除；重复调用置前）
		static void showInstance(QWidget* parent = nullptr);

		//——自动化注入面（tdr-export-audit E 线 E2E 脚本化 2026-11-20）——
		//唯一消费者=mPostAutoTestAPIRegistrar（脚本模式注册）；全部复用既有真实链
		//（showInstance/slot_revalidate/slot_oneClickExport），纯入口不新增业务分支。
		//单例句柄（未创建=nullptr；showInstance 已建=返回现存实例）
		static mStrengthReportDlg* activeInstance();
		//注入项目级配置（JSON 键面见 cpp 实现：手动工况/工况文本/工况表格矩阵/
		//results 录入/图片路径/基础区补录/开关），随后 echoConfigToUi 回显。
		//会话态注入（不落 project_config.json，防污染用户项目配置）
		bool applyAutomationConfig(const QJsonObject& cfg, QString& err);
		//装载指定规则模板容器：加载栏置路径→slot_revalidate 既有真实链
		//（完成态经 automationLoadState/automationProbeRunning 轮询）
		void automationLoadContainer(const QString& containerPath);
		//一键导出（参数=输出 docx 路径）：输出框置路径→slot_oneClickExport 既有
		//全链（装配前置/批量截图/缺项预检/引擎子进程）；装配未就绪=登记装配后自动
		//续跑（automationExportSettled 收口查询）
		bool automationStartOneClickExport(const QString& outputPath, QString& err);
		//——完成态查询（脚本完成条件探针轮询用）——
		int automationLoadState() const;        //LoadState 数值（见 enum LoadState）
		bool automationProbeRunning() const;    //容器校验进行中
		QStringList automationValidationErrors() const;  //校验失败条目（失败上报用）
		bool automationExportSettled() const;   //最近一次一键导出已到终态（成败均算）
		bool automationExportOk() const;        //终态成败
		QString automationExportSummary() const; //终态汇总文案

	private:
		explicit mStrengthReportDlg(QWidget* parent = nullptr);

	public:
		//CB-03：Esc 走 QDialog::reject() 不经 closeEvent——导出中同样二次确认（02 §3.6）
		void reject() override;

	private:
		void buildUi();
		QWidget* buildTabOneClick();  //三期批次 A：Tab0 一键导出主视图（前插默认页，13 §3）
		QWidget* buildTabBasic();     //页签①基础信息与文本槽
		QWidget* buildTabCases();     //页签②工况与表格
		QWidget* buildTabImages();    //页签③截图槽管理
		QWidget* buildTabExport();    //页签④导出

		//——三期批次 A（FR-341/342/343 一键导出主视图+元信息全自动，13 §3 批次 A）——
		void startAutoAssembly();      //S1 装配触发（probe 完成 Loaded/视口变化；QTimer 单拍异步）
		void runAutoAssembly();        //S1 装配执行（AutoAssembler 只读通道）→S2 预览刷新
		void runAutoAssemblyStep();    //三期批次 B：分步装配步进（R3-5/O3-6——读文件通道
		                               //逐帧 IO，QTimer 逐帧推进防界面冻结；完成→S2 收口）
		void applyAutoPrefill();       //装配结果→页签①对象名预填（UI 内存态不落配置，E3-5 显示净化）
		void updateAutoPreviewUi();    //Tab0 主按钮使能（与 LoadState/probe/exporting 正交刷新）
		//三期批次 C（FR-331/332/333，13 §3 批次 C）：全自动批量截图段+Tab0 建议行刷新
	bool runAutoCaptureBatch();    //S3 截图段：开关关=完全不进入（D-06 已改默认开，键缺=
	                               //默认开）；开=AutoCapture 批量链（执行清单按（工况×槽）
	                               //展开）→成功槽入 imagePaths 工况维键。
                               //LG-02：批量段并入导出互斥态（setExporting(true)——页签/底部
                               //导出/行内抓取全部禁用）；返回 true=批量段已实际进入
		void refreshCaptureRows();     //Tab0 截图槽列表（映射四元组列+建议列）刷新
		int adoptAllCaptureSuggestions();   //D-07：逐槽采纳 Tab0 截图建议（与手动[采纳建议]
		                                    //逐行同语义，复用 slot_adoptCaptureSuggestion）；
		                                    //返回实际采纳条数（无建议槽跳过）

		//规则层槽位声明解析（probe 结果 rulesDocument → 页签①文本槽预览+页签③图片槽行）
		struct ImageSlot
		{
			QString key;          //槽键（bind=image.<key>.(path|caption) 剥中段；锚点形态展示用）
			QString anchorDesc;   //锚点形态描述（占位文本/空段坐标/表格坐标——02 §2.2 ④三形态）
			QString bind;         //原始绑定键（path 形态优先作主绑定展示）
			                      //【R1-F12/B-23】caption 死字段移除（CB-05 后题注录入面走
			                      //imageCaptions 配置，本快照字段零消费）
			bool captionBind = false;  //CB-05：该槽存在 image.<key>.caption 绑定（题注列可录入）
			QString figureNo;     //【工况感知/FR-11】rules 槽 figure_no（"图6"；空=旧容器降级现命名）
			QString subIndex;     //【工况感知/FR-12】子图序（"" | "a" | "b" …）
			bool dynamicSubs = false;   //【Q1 语义修订：动态子图 2026-11-19】rules 槽
			                            //subs="dynamic"（digest 合并单一图号槽）：子图
			                            //列表运行时动态生成（抓取/导入=追加下一 a/b/c
			                            //编号；删除单张按编号重排）。
			                            //【补丁 2026-11-19：动态语义统一】解析面保留，
			                            //行/通栏/预检/批量过滤不再按本标记分流——
			                            //figureNo 非空即动态语义（单锚点图号同权）
		};
		void parseRulesDocument(const QJsonDocument& doc);
		void refreshTextSlotPreview();
		QString textSlotCurrentValue(const QString& bind) const;   //T1：绑定键当前值（复用既有采集/装配取值链）
		void rebuildImageTable();              //页签③行重建（槽位清单=规则层图片槽声明驱动）
		//二期批次 B：页签②两组录入面行重建（行=采集自动+按名匹配回显配置；C-4 default 行
		//黄字标注；08 §2.3 失配条目黄字提示）
		struct MaterialRow
		{
			QString name;      //材料名（自动行=采集值只读；手动行=可改名——FR-A2）
			QString source;    //来源通道标注（"结果文件"/"模型数据"）
			bool isDefault = false;   //D3-1："default"占位名（C-4① 显著标注）
			bool isManual = false;    //【docx-report-5fixes FR-A1】手动添加行（名称可编辑/
			                          //可删除；浅蓝底+tooltip；删除后录入值暂存同名恢复）
		};
		void rebuildCaseEntryTables();
		                                       //【工况感知】onCaseResultItemChanged 移除（Tab2 工况
		                                       //结果表录入面迁 Tab1 工况文本区，03 §3.1-7/18；
		                                       //caseResults 数据零迁移零丢失，NFR1）
		void onMaterialValueItemChanged(QTableWidgetItem* item); //页签②材料表逐字段校验+落配置
		void updateVerdictLabel();             //verdict 推导行（材料级 min 三态实时刷新）
		void updateEntryMsgLabel();            //录入消息行（校验错误/历史失配/清洗计数三源）
		void setImageActionsEnabled(bool grabEnabled);  //无激活视口→抓取禁用、导入/清除可用
		//【前处理视口截图支持 2026-11-19】槽视口来源判定：配置键缺失="post"（缺省锚）
		bool slotIsPreSource(const QString& slotKey) const;
		void switchProjectConfigIfNeeded();    //CB-01：项目标识变化→存旧项目配置+载入新项目配置（D-12）
		void echoConfigToUi();                 //配置回显全部页签（构造与 CB-01 项目切换共用）

		//——二期批次 C（FR-231 去水印 + FR-221 半自动试点，09 §0.2/§0.3/§4.5）——
		//试点"对齐抓取"（08 §2.5 四步流程）：目标对齐（映射表仅帧标识 D3-3，空映射槽跳过）
		//→等就绪（C-1 双硬约束：frameId+UserSeek 过滤/connect 先于切换）→update+processEvents
		//→同步 grab() 上屏同步→200ms 防抖→复用抓取链（含水印开关）；超时 5s/中止→不抓取
		//回退手动（无假图）
		bool grabWithAlign(int row, bool watermarkOff, QString& outPath, QString& err,
			QString* warn);
		void abortAlignWait();                 //视口关闭/移除/对话框关闭→立即中止试点等待（B-6①）
		void updateGrabButtonsForPilot();      //试点开关→逐槽抓取钮文案（"抓取"/"对齐抓取"）

		//加载态栏状态机（02 §3.4 五态+缺项）：刷新状态行文案/颜色与[一键导出]可用性
		void applyLoadState(const QString& statusHtml);
		void refreshCollectedData();   //页签①自动采集+页签②工况列表（只读通道刷新）
		void refreshManualCandidates();   //人工补录区 6 下拉候选重填（通用词表+模型数据；保留当前录入值）
		int countMissingItems(QStringList* detail = nullptr) const; //缺项预检（E1 前置预警）：
			                            //单元类型/对象名/图片槽缺图。【G2 修复 2026-11-20】
			                            //单一来源函数——detail 非空=同步产出人话明细
			                            //（[缺项预检]面板消费）；图号槽=零子图才缺、
			                            //非图号槽=通配∪全部"|case|"工况键均无图才缺
		bool imageSlotHasAnyImage(const QString& slotKey) const; //【G2 修复】非图号槽
			                            //"有图"判定：通配基键或任一"|case|"工况键
			                            //存在非空且文件在位的路径=有图
		void refreshMissingStatusLine();   //【D-F6 修复】抓取/导入/清除成功后同步缺项
			                            //计数与状态行（Loaded 态按需重算）
		void setExporting(bool exporting);   //导出中：全页签与按钮禁用，仅[取消]（02 §3.4）
		void collectUiToConfig();      //页签①③录入值回写 config（保存/导出前调用）
		bool ensureOutputPath();       //输出路径空→弹保存对话框补齐+补 .docx 后缀（渲染器先例）

		QString datasetJsonPath() const;   //tempDir/mx_strength_report_tmp/report_dataset.json（E10）
		QString probeDatasetJsonPath() const;  //CB-04：校验专用数据集（与导出数据集分文件，防校验读/导出写竞写）

	private slots:
		void slot_browseContainer();
		void slot_openImportWizard();          //二期批次 D：模板导入向导（FR-251，08 §2.6）——
		                                       //定版成功回填加载栏+自动重校验
		void slot_revalidate();
		void slot_onProbeFinished(const StrengthReport::mStrengthReportContainerProbe::Result& result);
		void slot_viewportChanged();           //currentViewportChanged：采集刷新+抓取可用性
		void slot_viewportRemoved(int id);     //sig_viewportRemoved：抓取禁用+采集区待刷新标记
		void slot_grabImage(int row, int slotIdxExpect = -1, int subNoExpect = -99);
		                               //页签③逐槽抓取当前视口（T-21 时序）
		                               //【补丁 2026-11-19：点谁抓谁】路由身份=按钮构建期捕获的
		                               //（slotIdxExpect,subNoExpect），行参仅供按钮寻址/一致性校验；
		                               //-99=subNo 未指定哨兵（旧签名兼容）
		void slot_importImage(int row, int slotIdxExpect = -1, int subNoExpect = -99);
		                               //页签③从文件导入（U-04 外部图通道）
		void slot_clearImage(int row, int slotIdxExpect = -1, int subNoExpect = -99);
		                               //页签③清除槽图
		void slot_saveConfig();                //底部[保存为项目配置]（FR-45 回显）
		void slot_missingPrecheck();           //页签④缺项预检（黄字预警清单）
		void slot_export();                    //一键导出（02 §3.3 三步收敛）
		void slot_cancelExport();
		void slot_onStageProgress(const QString& stage, int pct, const QString& msg);
		void slot_onExportFinished(bool ok, const QString& summary);
		void slot_openErrorList();             //状态行"查看全部"链接→条目级错误列表弹窗
		void slot_semiAutoToggled(bool on);    //二期批次 C：页签③试点开关（一次性提示+按钮文案切换）
		void slot_editSlotFrameMap();          //页签③[对应设置…]：槽→归属工况/数据工况/帧/变量/分量
		                                       //四元组编辑（S10 级联下拉；R1-F2 归属切换重载行集）
		void slot_editDynSubs(int slotIdx);    //页签③[编辑子图…]/双击图号通栏行：子图管理对话框
		                                       //（缩略图/描述编辑/删除重排+抓取/导入追加——追加链
		                                       //复用 slot_grabImage/slot_importImage 既有单图追加语义）
		void slot_oneClickExport();            //三期批次 A：Tab0 主按钮=装配前置→既有 slot_export 全链
		void slot_jumpToControl(int role);     //三期批次 A：预览"可覆盖"跳转定位页签控件（消双真源）
		//三期批次 C（FR-333）：Tab0 截图槽行动作（采纳建议→写 slotMappings=采纳才落；
		//清除→回退手动；编辑→页签③映射设置）
		void slot_adoptCaptureSuggestion(const QString& slotKey);
		void slot_clearCaptureMapping(const QString& slotKey);
		//——工况感知专项（03 §3.1-8）：工况清单管理+工况作用域框架——
		void slot_addManualCase();             //页签②[＋添加工况]（FR-01：清单尾追加+默认编号可改名）
		void slot_renameManualCase(const QString& caseName = QString());  //页签②[改名]
		                                       //（仅手动工况；按行捕获名定位——R1-F7 误靶修正）
		void slot_deleteManualCase(const QString& caseName = QString());  //页签②[删除]
		                                       //（仅手动工况；数据键保留一个版本周期——R1-F7/02 §5 #3）
		void slot_caseComboActivated(const QString& text);   //三区当前工况下拉 activated→switchCurrentCase
		void slot_caseTableItemChanged(QTableWidgetItem* item);   //页签②工况表格区逐格写穿 caseTables
		void slot_caseTextItemChanged(QTableWidgetItem* item);    //页签①工况文本区逐格写穿 caseTexts
		void slot_addTableRow();               //页签②表尾添加行（kinds="added"续末行样式 Q4=A；
		                                       //表8 形槽=关键字角色列默认值/自动值灰字联动补丁 2026-11-19）
		void slot_delTableRow();               //页签②删除所选行（补丁 2026-11-19：模板行与自加行
		                                       //均可删——删行=界面真源，矩阵收缩写穿+导出随行）
		//——docx-report-5fixes（FR-A1~A4/E4）：材料表手动材料+清单"不导出"勾选——
		void slot_addMaterial();               //页签②[＋添加材料]（默认名"新材料"冲突递增+
		                                       //即入行内编辑态；上限 50=自动+手动合计）
		void slot_deleteMaterialRow();         //页签②[删除所选行]（仅手动行生效；自动行拦截；
		                                       //删除=manual_materials 摘除、materialValues 暂存）
		void slot_materialNameEdited(QTableWidgetItem* item);  //材料名列 0 手动行编辑落定=
		                                                       //改名链（重名/空名不落；
		                                                       //合法→Config::renameMaterial
		                                                       //迁移+重建，onMaterialValue
		                                                       //ItemChanged 路由至此）
		void slot_derivedExcludeToggled(const QString& caseName, bool checked);  //清单第 4 列
		                                                       //"不导出"勾选（仅派生行；
		                                                       //写 derived_excluded+save+
		                                                       //缺项计数刷新——FR-E4）

	protected:
		//导出中关闭→二次确认+cancel()（03 §4.5 closeEvent/T-15；Esc 同路径）
		void closeEvent(QCloseEvent* event) override;

	private:
		//顶部加载态栏
		QLineEdit* _containerPathEdit = nullptr;
		QPushButton* _browseContainerBtn = nullptr;
		QPushButton* _importTemplateBtn = nullptr;  //二期批次 D：向导入口（08 §2.6/§3.4，
		                                            //FR-251：任意加载态可用）
		QPushButton* _revalidateBtnTop = nullptr;
		QLabel* _statusLabel = nullptr;

		QTabWidget* _tabs = nullptr;
		//页签①
		QLineEdit* _softwareNameEdit = nullptr;
		QLineEdit* _nodeCountEdit = nullptr;
		QLineEdit* _elementCountEdit = nullptr;
		QLabel* _modelSwitchHint = nullptr;       //D-13：模型已切换提示
		QLineEdit* _constraintDescEdit = nullptr;
		QLineEdit* _loadCaseDescEdit = nullptr;
		QLineEdit* _loadTypeEdit = nullptr;
		QLineEdit* _calcMethodEdit = nullptr;
		QLineEdit* _elementTypeEdit = nullptr;    //U-06 单元类型补录（不得标缺）
		QLineEdit* _projectSubjectEdit = nullptr; //D-24② "XXX"对象名
		//【改版模板适配批 2026-11-19】新键契约两槽（人工补录区直排 QLineEdit，
		//非词表下拉）：prepost 未填=placeholder 灰字 MxSim（自动默认，可改），
		//Collector 兜底发射内置常量；solver 空+placeholder"客户自行输入"，
		//未填=keep_blank 导出留空
		QLineEdit* _prepostSoftwareEdit = nullptr;
		QLineEdit* _solverSoftwareEdit = nullptr;
		//【docx-report-5fixes FR-B2】双软件名置灰态行旁短标（灰字"（未生效）"，仅置灰态
		//显示——非空置灰行 placeholder 不可见时行内仍可辨原因；隐藏态不占布局宽）
		QLabel* _prepostGrayTag = nullptr;
		QLabel* _solverGrayTag = nullptr;
		//人工补录区改可编辑下拉框（本轮）：6 字段 QLineEdit→QComboBox(editable)，上方
		//*_Edit 成员=各下拉内嵌 lineEdit()——既有 setText/text()/textEdited 读写链与
		//"仅用户编辑触发"信号语义零改动；候选=内置通用词表+模型数据（refreshManualCandidates 重填）
		QList<QComboBox*> _manualCombos;          //顺序=约束形式/加载形式/载荷类型/计算方法/单元类型/对象名
		//【工况级 manual 槽补丁 2026-11-18】人工补录行隐藏面（与 _manualCombos 平行）：
		//行标签widget+行全局键——容器将同叶槽位标注 case_scope（消化期章节归属）时该行
		//为工况级，录入面移页签①工况文本区，全局行隐藏（updateManualEntryScopeUi）
		QList<QWidget*> _manualRowLabels;
		QStringList _manualRowBinds;
		QTableWidget* _textSlotPreview = nullptr;
		//页签②（二期批次 B，08 §3.1）：材料表录入面（工况结果表已移除——工况感知专项
		//03 §3.1-11：录入面迁 Tab1 工况文本区，caseResults 数据零迁移零丢失 NFR1）
		QTableWidget* _materialTable = nullptr;   //行=材料（只读；来源入 tooltip），列=最大应力/剩余系数（录入）——"来源"列已删（表8 编辑器列结构重建 2026-11-19）
		//【docx-report-5fixes FR-A1】材料表按钮行（"和其他表一样"=表 7/8 加删行同款交互）
		QPushButton* _addMaterialBtn = nullptr;   //[＋添加材料]（行上限 50=自动+手动合计）
		QPushButton* _delMaterialRowBtn = nullptr;//[删除所选行]（仅手动行生效，tooltip 写明对象防误触）
		QLabel* _entryNoticeLabel = nullptr;      //固定录入提示（核对数值与单位/空置按缺项策略）
		QLabel* _entryMsgLabel = nullptr;         //条件消息行（校验错误红字/历史失配黄字/E2.2 清洗提示）
		QLabel* _verdictLabel = nullptr;          //verdict 推导行（材料级 min≥1.0 三态）
		//页签③
		QTableWidget* _imageTable = nullptr;
		QLabel* _imageHint = nullptr;             //水印/缺项提示（U-02/U-04；批次 C 增试点/水印档提示）
		QLabel* _imageFigureHint = nullptr;       //【工况感知/FR-13③】无 figure_no 旧容器降级黄字提示
		//页签③（二期批次 C）：自动截图总开关+槽位对应入口（08 §3.2；D-06 默认开）
		QCheckBox* _semiAutoChk = nullptr;        //自动截图总开关（权威=config.autoCapture；
		                                          //关闭=页签③一期手动抓取交互）
		QPushButton* _mappingBtn = nullptr;       //[对应设置…]：槽→工况/帧/变量/分量四元组
		                                          //编辑（S10 级联下拉）
		//页签④（二期批次 C）：截图水印全局开关（FR-231/Q2-4=A；默认带水印=一期行为不变）
		QCheckBox* _watermarkOffChk = nullptr;
		//页签④
		QLineEdit* _outputPathEdit = nullptr;
		QPushButton* _browseOutputBtn = nullptr;
		QComboBox* _missingPolicyCombo = nullptr; //缺项策略三选一（E1：dash/keep/block）
	QPushButton* _precheckBtn = nullptr;
	QLabel* _precheckLabel = nullptr;
	QPlainTextEdit* _resultMessages = nullptr;
	QPushButton* _openOutputBtn = nullptr;    //【B-01 2026-11-20】导出完成后"打开输出文件"
	                                          //入口（文件缺失=打开所在目录兜底）
	QString _lastExportOutputPath;            //【B-01】最近一次导出发起的输出路径快照
	                                          //（runner->start 实参=汇总路径展示同源）
		//底部
		QProgressBar* _progressBar = nullptr;
		QLabel* _stageLabel = nullptr;
		QPushButton* _saveConfigBtn = nullptr;
		QPushButton* _revalidateBtnBottom = nullptr;
		QPushButton* _exportBtn = nullptr;
		QPushButton* _cancelExportBtn = nullptr;

		//加载态状态机（数值序与 mStrengthReportContainerProbe::Status 对齐，probe 结果可直接
		//static_cast 映射；02 §3.4 状态表）
		enum LoadState { NotLoaded, Loaded, IntegrityFailed, VersionMismatch, ValidationFailed };
		LoadState _loadState = NotLoaded;
		QString _templateName;
		QStringList _validationErrors;
		QJsonDocument _rulesDocument;
		//T1：文本槽预览行（锚点+绑定键；说明/当前值在 refreshTextSlotPreview 刷新时现算——
		//编辑区回显与 _autoAssembly 装配值随触点变化，不在解析期定格）
		struct TextSlotRow
		{
			QString anchor;   //锚点字面（anchor.match）
			QString bind;     //绑定键原文
			//【工况级 manual 槽补丁 2026-11-18】消化期 case_scope 标注直读（装载的
			//rules 槽声明）——true=工况级（Tab1 工况文本区+人工补录行隐藏判定）；
			//无标注旧容器=false（分区回退键族前缀判断，降级口径见 05-实施记录补丁节）
			bool caseScope = false;
			//【改版模板适配批 2026-11-19】槽级缺项策略直读（keep_blank=缺项显示
			//空而非"-"/⚠；其余值缺省空串=既有口径不变）
			QString missingPolicy;
		};
		QList<TextSlotRow> _textSlotRows;   //页签①文本槽预览行（基础区：非 case.* 绑定）
		QList<TextSlotRow> _caseTextSlotRows;   //【工况感知/FR-02】工况文本槽行（bind 以 case. 开头）
		QList<ImageSlot> _imageSlots;    //页签③槽位清单（规则层图片槽声明驱动）
		QList<int> _imageRowSlotIdx;     //【工况感知】页签③行→_imageSlots 下标映射（图号分组
		                                 //通栏行=-1；行操作/题注回写经此解析，免行号直索引漂移）
	QList<int> _imageRowSubNo;       //【Q1 动态子图】行→子图序并行映射（与 _imageRowSlotIdx
	                                 //同长）：>=0=子图行（a/b/c 序号）、-2=追加行、
	                                 //-1=基行/通栏行/旧式固定 sub_index 行
	QList<int> _imageRowBannerFirstSlot;   //【子图管理对话框 2026-11-19】行→图号分组通栏行
	                                       //组内首槽下标（通栏行>=0，其余行=-1；双击通栏行/
	                                       //[编辑子图…]按钮经此路由到 slot_editDynSubs）
		QList<MaterialRow> _materialRows; //页签②材料表行数据（行↔配置键映射+default 标注）

		//——工况感知专项（tdr-case-aware-edit，03 §3.1-6；单一状态源=02 §3.5 状态图）——
		//【docx-report-5fixes】来源三态化（02 §2.5：防第五种来源再扩）——替换原
		//bool manual（全员改引点：rebuildCaseList/slot_renameManualCase/
		//slot_deleteManualCase/autoCaseCandidatesDlg/slot_grabImage/子图管理对话框）
		enum class CaseSource { Auto, Derived, Manual };
		struct CaseEntry
		{
			QString name;   //工况名（自动段→派生段→手动段，三段合成序=导出章序 Q2=A）
			CaseSource source = CaseSource::Auto;   //Auto=结果文件（可进对齐链/批量链）；
			                                        //Derived=软件内派生（不可改名/删除，
			                                        //可"不导出"）；Manual=手动（可改名/删除）
		};
		QList<CaseEntry> _caseList;            //工况清单（自动段+派生段+手动段；refreshCollectedData 重建）
		QString _currentCase;                  //当前工况（三区下拉镜像同一状态）
		QComboBox* _caseComboText = nullptr;   //页签①工况文本区当前工况下拉
		QComboBox* _caseComboTable = nullptr;  //页签②工况表格区当前工况下拉
		QComboBox* _caseComboImage = nullptr;  //页签③当前工况下拉
		QTableWidget* _caseListTable = nullptr;    //页签②工况清单表（名称/来源/操作/不导出 4 列）
		QTableWidget* _caseTableView = nullptr;    //页签②工况表格区（模板同构单视图，按槽切换）
		MergedHeaderView* _caseTableHeaderView = nullptr;   //【表头真合并渲染补丁
		                                                    //2026-11-19·用户实测】上表横向表头
		                                                    //（col_span 跨列区段整体绘制；映射/底色
		                                                    //随（槽,模板）区重建刷新）
		QComboBox* _caseTableSlotCombo = nullptr;  //页签②表格槽选择（多 case_scope 槽时按槽切换）
		QTableWidget* _caseTextTable = nullptr;    //页签①工况文本区（两列可编辑，FR-02/05）
		QPushButton* _addTableRowBtn = nullptr;    //页签②表尾[＋添加行]（仅自加行可删，FR-09）
		QPushButton* _delTableRowBtn = nullptr;    //页签②[删除所选自加行]
		bool _caseTextGuard = false;           //工况文本区重建期间抑制 itemChanged 回写
		bool _caseTableGuard = false;          //工况表格区重建期间抑制 itemChanged 回写
		QString _caseTableSlotKey;             //工况表格区当前编辑的表格槽键（anchor.match）
		QStringList _caseTableSlotKeys;        //规则层 case_scope 表格槽键清单（digest 产出）
		QJsonArray _caseTableTplCells;         //【原样复刻补丁】模板数据行单元格原文（table_meta
		                                       //cell_texts[1..]；预填占位格写穿判据——占位态文本=模板原文
		                                       //时矩阵写空=导出自动取值，编辑后以编辑值为准）
		QList<int> _caseViewTplIdx;            //【两表加删行补丁 2026-11-19】视图可见行→模板数据行
		                                       //下标映射（-1=自加行）：删行持久化依据——被删模板行
		                                       //下标=模板全集−本清单可见项，随矩阵 "deleted_rows" 键
		                                       //落盘（引擎只读 rows 零消费=零影响）；行数上限 50 防误操作
		QString caseTableColRole(int col) const;       //表头关键字→列角色（""=普通格；与
		                                               //rebuildCaseTableArea 关键字映射同源）
		double caseTableMaterialLimit(const QString& matName) const;  //材料极限
		                                               //（规则层材料库→全局材料表 max_stress 兜底）

		void switchCurrentCase(const QString& name, bool force = false); //单一状态源入口（三下拉镜像同步）
		void rebuildCaseList();                //工况清单表+三下拉候选重建（清单变更触点；
		                                       //三段合成自动→派生→手动——与 Collector
		                                       //buildDataset mergedCaseNames 同构，改一处
		                                       //必改另一处【O-5】）
		//——docx-report-5fixes 三态查询单点（C1/C2 落实）——
		const CaseEntry* currentCaseEntry() const;   //当前工况→_caseList 条目（未命中清单/
		                                             //空清单=nullptr——含通配"全部自动工况"态）
		bool isManualOrDerivedCurrentCase() const;   //【04 评审 C2 采纳第二形态：排除语义】
		                                             //仅当前工况命中清单且来源为 Manual/
		                                             //Derived 时 true；_currentCase 空/通配/
		                                             //未命中清单（无结果文件纯手编态）恒
		                                             //false——与既有运行时闸"未命中=非手动"
		                                             //口径一致（试点链回归面零漂移）；
		                                             //slot_grabImage pilot 分流单点判据
		void rebuildCaseScopeUi();             //工况作用域框架刷新（清单+表格区+文本区按当前工况重载）
		void updateManualEntryScopeUi();       //【工况级 manual 槽补丁】人工补录行随容器
		                                       //case_scope 标注隐藏/回显（工况级字段录入面
		                                       //移页签①工况文本区；旧容器六行全显）
		void rebuildCaseTableArea();           //页签②工况表格区按（当前工况,槽）载入矩阵（FR-08/09）
		QString currentFigureFileName(const ImageSlot& slot) const;   //§2.5 图号命名规则+净化（FR-13）
		QString caseAutoValueText(const QString& caseName, const QString& bind) const;
		                                       //【R1-F8/FR-05】（工况,槽）自动装配值文本
		                                       //（_autoAssembly CaseScan 副产品；空=无自动值）——
		                                       //三态显示与缺项预检共用
		QString caseImageKey(const QString& slotKey) const;   //（当前工况,槽）→imagePaths 键（通配/具体）
		//【Q1 动态子图】子图键/序 helpers（一个图号一个槽，子图列表运行时动态）
		static QString dynSubLetter(int n);                   //0→a…25→z；≥26→s26…
		static int dynSubIndex(const QString& letter);        //字母→序号（非法=-1）
		QStringList dynSubLetters(const ImageSlot& slot) const;   //当前工况视图已截子图序清单
		                                                      //（按 imagePaths 键 "<key>#<序>"
		                                                      //扫描，序号升序）
		                                                      //【图片槽工况化 2026-11-20】
		                                                      //视图=当前工况独立集合：
		                                                      //仅扫当前工况尾段键
		                                                      //（"|case|<当前工况>"；无工况态=
		                                                      //无尾段通配键）【补丁 2026-11-20
		                                                      //隔离修复】pre 图号槽同按当前
		                                                      //工况集合（不再恒通配）
		QStringList dynSubLettersForCase(const ImageSlot& slot,
			const QString& caseName) const;                   //【图片槽工况化】指定工况
		                                                      //（空=通配/无工况维）的子图
		                                                      //序清单——缺项逐（槽×工况）
		                                                      //预检与逐工况扫描共用
		QStringList dynSubLettersUnion(const ImageSlot& slot) const;   //【图片槽工况化】
		                                                      //全部键变体并集（旧并集
		                                                      //语义保留面）——仅旧格式
		                                                      //迁移幂等锚使用
		QString imageSubScopeTail(const QString& slotKey) const;   //【图片槽工况化】当前
		                                                      //编辑工况→子图键尾段
		                                                      //（"|case|<工况>"；无工况态=空=
		                                                      //通配【补丁 2026-11-20 隔离修复】
		                                                      //pre 槽不再豁免）
		QString scopedSubKey(const QString& slotKey, const QString& subKey) const;   //【图片槽
		                                                      //工况化】子图键拼当前工况
		                                                      //尾段（写穿路径/题注键同形）
		QString subCaptionValue(const QString& slotKey,
			const QString& subKey) const;                     //【图片槽工况化】子图题注读：
		                                                      //工况尾段键优先，回退剥尾段
		                                                      //旧键（legacy 题注不丢）
		void deleteDynSubImage(int slotIdx, int subNo);       //删除单张子图并按编号重排
		                                                      //（【图片槽工况化】仅重排当前
		                                                      //工况集合，他工况零触碰）
		void migrateLegacyFigureImageKeys();                  //【补丁 2026-11-19：动态语义统一】
		                                                      //图号槽旧基键（"<key>"，无"#"）
		                                                      //存量截图一次性迁 "<key>#a"
		                                                      //（含 |case| 变体+题注键；
		                                                      //幂等：已有子图键=不迁）
		void migrateWildSubsToFirstCase();                    //【图片槽工况化 2026-11-20】
		                                                      //旧全局（通配无尾段）子图集合
		                                                      //一次性迁到第一个工况名下
		                                                      //（路径+题注键；目标序被占=顺延
		                                                      //下一空序【补丁 2026-11-20 隔离
		                                                      //修复】pre 图号槽同迁；幂等：
		                                                      //迁完无通配子图键）
		QStringList autoCaseCandidatesDlg(bool forExport) const;
		                                       //【R2-G3】自动工况候选单一来源函数（映射对话框
		                                       //候选/行校验接受集与导出执行展开集同一取数通道）：
		                                       //forExport=false=_caseList 非手动名 ∪ postDB 候选
		                                       //（postDB 不可达时装配清单仍可达——视口关闭态候选
		                                       //不再空）；true=导出执行集既有 fallback 语义原样
		                                       //（_caseList 非手动名优先、空则 postDB 兜底——union
		                                       //会扩通配展开面引入外部工况多余截图，执行面不放宽）
		ImageSlot* caseEntrySlotByKey(const QString& key);    //槽键→ImageSlot（防御查找；空=无）
		QString pendingTableEditPrompt() const;               //工况表格区未保存守卫提示（02 §3.5）
	int _missingCount = 0;
	QString _lastEntryError;         //页签②最近一次录入校验错误文案（修正后清空）
	QString _derivedManualDupPromptKey;   //【docx-report-5fixes T5】派生/手动重名一次性提示
	                                      //防抖键（重名集合 joined；同集合重入不重复弹）

		mStrengthReportProjectConfig _config;   //项目级配置（值成员：D-12 按项目隔离存取）
		mStrengthReportContainerProbe* _probe = nullptr;
		mStrengthReportEngineRunner* _runner = nullptr;
		bool _exporting = false;
		bool _viewportAvailable = false; //T-23/D-13：无激活视口→[抓取当前视口]禁用、[导入]可用
		bool _preViewportAvailable = false; //【前处理视口截图支持】存活前处理视口在位（前处理
		                                    //来源槽[抓取]可用性独立判据——与后处理视口无关）
		                                    //【前处理跨模型激活修复 2026-11-19】判据改跨模型
		                                    //hasPreViewportGlobal（原 getCVM 派生仅当前模型，
		                                    //后处理上下文中恒 false=实测[抓取]禁用/失败根因）
		                                 //（CB-02：构造/rebuildImageTable 时查询视口在位初始化，不依赖首信号）
		bool _revalidatePending = false; //CB-04：校验进行中收到重校验请求→完成后自动补跑
		QString _probeProjectId;         //CB-01：探测发起代币=发起时快照的项目标识（R2-04：切项目不覆写，
		                                 //供 slot_onProbeFinished 与当前项目比对丢弃陈旧结果）
		QString _probeContainerPath;     //L6-02：探测发起时快照的容器路径（待确认集会话指纹一半）
		QString _pendingConfirmSessionKey; //L6-02：待确认集容器会话指纹（容器路径+模板名）——
		                                 //仅指纹实际变更时才清零 _pendingConfirmKeys（同容器重校验不清）
	bool _buildingImageTable = false;//CB-05：页签③表重建期间抑制 itemChanged 回写
	bool _slotDriftNotified = false; //【补丁 2026-11-19：截图槽三缺陷③】漂移兜底提示防抖
	                                 //（同一重建周期连续触发只提示一次；rebuildImageTable
	                                 //收口复位——根因 insertRow 修复后漂移不再发生）
	int _grabSlotIdx = -1;           //【工况感知】抓取动作的 _imageSlots 下标（行→槽映射解析，
	                                 //grabWithAlign 经此取槽键；行参=表格行供按钮寻址）
	bool _buildingCaseTables = false;//二期批次 B：页签②两表重建期间抑制 itemChanged 回写
	//二期批次 C：试点"对齐抓取"等待态（互斥重入+视口/对话框关闭中止通道——B-6①）
	bool _alignBusy = false;         //对齐抓取进行中（含就绪等待循环期间）——拒绝并发重入
	bool _alignAborted = false;      //等待循环被视口/对话框关闭中止的旗标
	QPointer<QEventLoop> _alignLoop; //活跃等待循环（非空=等待中，abortAlignWait→quit）
	//B-204（C13 裁定④）：试点抓取且未经替换确认的槽键集——缩略图"待确认"标记的数据面
	//（试点抓取成功=加入；手动抓取/导入/清除=移除；重建表按此集回显标记；导出成功汇总
	//按此集∩声明槽计数提示"试点待确认槽 N 处"，N=0 不显示）
	QSet<QString> _pendingConfirmKeys;
	//三期批次 A：Tab0 装配会话（自动值不入项目配置——12 §2.4/FR-325，仅会话态）
	mStrengthReportAutoPreview* _autoPreview = nullptr; //Tab0 主视图部件（buildUi 创建）
	AssemblyResult _autoAssembly;      //最近一次装配结果（slot_export 元信息发射注入数据源）
	bool _assemblyReady = false;       //S2 就绪旗标（装配中/项目切换会话重置=false）
	QString _autoPrefillSubject;       //页签①对象名当前预填的自动显示值（空=无预填；
	                                   //collectUiToConfig 据此守卫"自动值不落配置"）
	//三期批次 B：分步装配会话（读文件通道逐帧 IO——R3-5/O3-6 QTimer 分步防界面冻结；
	//会话随项目切换/重装配失效销毁）+automation 节提取（D3-05 规则层承载）
	AutoAssemblySession* _assemblySession = nullptr;
	QJsonObject _automationNode;       //_rulesDocument.object()["automation"]（probe 完成后提取）
	QString _autoPrefillElementType;   //页签①单元类型预填标记（自动值不落配置守卫，同 subject）
	QString _autoPrefillConstraint;    //默认句预填标记×4（constraint/load_case/load_type/calc）
	QString _autoPrefillLoadCase;
	QString _autoPrefillLoadType;
	QString _autoPrefillCalcMethod;
	//三期批次 C：全自动批量截图（开关=页签③"自动截图" config.autoCapture，D-06 默认开；
	//批量链控制器+逐槽结果——导出汇总披露行（第三行拼接留位）数据面）
	mStrengthReportAutoCapture* _autoCapture = nullptr;
	QList<CaptureSlotResult> _lastCaptureResults;  //最近一次批量逐槽结果（E3-6 分类聚合）
	bool _captureBatchRan = false;                 //本次一键导出是否实际进入截图段（披露行门）
	//LG-02/LG-03（UB-01/UB-02）：S3 批量截图段并入导出互斥态后的整链取消通道——
	//用户在批量段点[取消]/关闭/Esc 二次确认→置取消旗标+abortBatch，批量收尾后一键
	//导出链跳过导出段（杜绝"对话框已关闭、引擎在隐藏态续跑产出 docx"）
	bool _oneClickCancelled = false;
	//R4X-03：批量段项目代币不一致丢弃（R3X-02）与用户取消旗标组合窗标记——取消终态
	//提示行据此让位主因（跨项目丢弃）措辞，防"成功 0 槽已留用"中止文案掩盖丢弃事实
	bool _captureBatchDiscarded = false;
	//——自动化注入面状态跟踪（tdr-export-audit E 线；仅 automation* 查询面消费）——
	bool _automationExportSettled = false;   //最近一次一键导出已到终态（slot_onExportFinished 置位）
	bool _automationExportOk = false;        //终态成败（同上收口）
	QString _automationExportSummary;        //终态汇总文案（同上收口）
	bool _automationExportAfterAssembly = false;  //装配未就绪发起导出=装配完成后自动续跑一键导出
	};
}
