#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

#include <QMap>
#include <QString>
#include <QStringList>
#include <QJsonObject>

namespace StrengthReport
{
	//绑定键人话字典（T1/T2 共用，00-绑定键整体方案 §4）：三族规范键（model_stats./
	//case./manual_fields.）→界面说明（措辞=UI-05 B 类模板原词）。未知键/族外前缀
	//返回空串——调用方显示键名原文，不静默失实
	MPOSTWINDOW_EXPORT QString bindingKeyDescription(const QString& bindKey);

	//字典全部键清单（与 bindingKeyDescription 同一数据源；步③建议键名格下拉候选）
	MPOSTWINDOW_EXPORT QStringList bindingKeyKeys();

	/*
	* 项目级配置持久化（FR-45/D-12/B10/H-15，03 §4.5）：
	* 落盘 appDir/Report/strength-report/<项目标识>/project_config.json（QJsonDocument），
	* 配置按项目/模型标识隔离存储与回显，切换项目互不污染（D-12）；独立于既有面板配置（E10）。
	* appDir/Report/ 既有习惯区，规避发布形态根目录无写权限（B10）。
	* load/save 均 ok/err 返回语义（A-08，勿复制恒 return true 形态）；
	* 配置损坏（JSON 解析失败）→回退空配置+err 告警，不阻断对话框打开（H-15）。
	*/
	class MPOSTWINDOW_EXPORT mStrengthReportProjectConfig
	{
	public:
		//项目标识净化唯一实现（CB-13：Config 配置目录与 Collector 截图目录必须共用同一规则，
		//否则模型名含非法字符/点号时两处目录名对不上）：Windows 文件名非法字符替换 '_'、
		//结尾点剥离（Windows 目录名不得以点结尾）；段内点保留（v1.2 与截图目录既有口径一致）
		static QString sanitizeProjectId(const QString& raw);

		//切换项目标识后需重新 load（各项目配置互不共享——D-12）
		void setProjectId(const QString& id) { _projectId = id; }
		QString projectId() const { return _projectId; }

		//配置文件绝对路径（项目标识做文件名净化：Windows 非法字符替换 '_'）
		QString configFilePath() const;

		bool load(QString& err);   //文件不存在=首次使用场景，按空配置成功返回
		bool save(QString& err);

		//上次规则模板包路径与输出路径记忆（02 §3.3：打开对话框即已加载、已回显）
		QString containerPath;
		QString outputPath;
		//页签①人工补录（FR-45；element_type=U-06 补录；project_subject="XXX"对象名 D-24②；
		//software_name 首期单键单值、页签①可录入覆盖 D-24①）
		QString softwareName;
		//【改版模板适配批 2026-11-19】新键契约（manual_fields.prepost/solver_
		//software_name）：prepost 未填=Collector 兜底发射内置默认常量 "MxSim"
		//（placeholder/灰字=自动默认，可改，改后为用户值）；solver 未填=keep_blank
		//导出留空（锚点替换空串、不写"-"不打警告；placeholder="客户自行输入"）
		QString prepostSoftwareName;
		QString solverSoftwareName;
		QString constraintDesc;
		QString loadCaseDesc;
		QString loadType;
		QString calcMethod;
		QString elementType;
		QString projectSubject;
		QString missingPolicy;                  //缺项策略（页签④三选一，默认留"-"并告警；
		                                        //二期 FR-211：值随数据集 missing_policy_override 发射）
		QMap<QString, QString> imagePaths;      //截图槽键[|case|<工况名>]→图片路径（页签③抓取/
		                                        //导入产物回显；工况感知键扩维形态：无"|case|"
		                                        //段=通配"全部自动工况"（存量键原语义宣告，O6），
		                                        //含=具体工况记录（覆盖通配））
		QMap<QString, QString> imageCaptions;   //截图槽键→题注文本（A-10 题注录入持久化）

		//【前处理视口截图支持 2026-11-19】槽键→视口来源（"post"=后处理视口[缺省]/
		//"pre"=前处理视口——载荷图/边界条件图等前处理画面）。运行时项目配置维度，
		//规则模板不感知；键缺失=post（旧配置零迁移零漂移）。前处理槽不参与工况/帧
		//对齐（映射四格置灰、批量链跳过回放直接抓前处理视口）
		QMap<QString, QString> imageViewportSource;

		//二期批次 B（FR-241 录入版，09 §4.3）：页签②两组录入面持久化（D-12 按项目隔离）。
		//值对象键=数据集契约键（QJsonDocument 序列化原样落盘）；null=未录。
		//当前模型不存在的历史条目保留在配置但不发射（08 §2.3），页签②黄字提示
		QMap<QString, QJsonObject> caseResults;     //工况名→results 四键（stress_peak/
		                                            //displacement_max/buckling_mode/reserve_factor）
		QMap<QString, QJsonObject> materialValues;  //材料名→{max_stress, reserve_factor}

		//——二期批次 C（FR-231/232 去水印 + FR-221 半自动试点，09 §4.3）——
		bool watermarkOff = false;                  //页签④截图水印全局开关：false=带水印（默认，
		                                            //一期行为不变）；true=新抓取截图在抓取瞬间隐藏
		                                            //logo 水印（08 §2.4 Q2-4=A，开关即时生效）
		bool semiAutoGrab = false;                  //兼容镜像成员：权威开关=autoCapture（D-06
		                                            //默认开）；load 期旧键显式 true/false 皆迁移
		                                            //（R1-F8），save 双写仅防旧版 GUI 回读
		                                            //（B-15 登记：待版本共存策略确认后停写退役）
		QMap<QString, int> slotFrameMap;            //槽键→目标帧标识（D3-3：首版仅帧标识，默认空；
		                                            //变量对齐=用户主窗口手动切换）；帧号≥1
		QMap<QString, bool> imageWatermarks;        //逐槽追溯：截图落槽时的水印档（true=无水印档/
		                                            //false=带水印档；Q2-4 开关即时生效的逐槽追溯）

		//——三期批次 B（13 §4.2 配置扩容：批次 B 先落配置面，批次 C 消费）——
		//槽键→四元组映射（FR-332：{"case":..,"frame":int,"var":..,"compo":..}）。
		//PA-12 口径订正：旧 slotFrameMap int 形态→四元组的 load 迁移不在批次 B 实现
		//(slotFrameMap/slotMappings 当前各自独立装载、互不迁移），随批次 C 消费面
		//接线时一并定义迁移语义（var="SolidColor" 帧维语义=网格图槽帧维应用，O3-2/R3-9）；
			//autoCapture=false 时批次 C 链不消费（默认开，D-06；无持久化键时才落默认）
		QMap<QString, QJsonObject> slotMappings;    //槽键[|case|<工况名>]→四元组映射（键扩维形态
		                                            //同 imagePaths：无"|case|"段=通配全部自动
		                                            //工况=存量键原语义，O6 零改写迁移）
		bool autoCapture = true;                    //自动截图总开关（D-06 默认开：仅"配置文件
		                                            //无 autoCapture 键"时生效——load 类型门
		                                            //见键存在即覆盖；与 semiAutoGrab 合一：load
		                                            //见旧键显式 true/false 且无 autoCapture 键时
		                                            //迁移该值（R1-F8：false 不再静默变开），O3-2）

		//E2.2：load 时清洗的非法历史录入值条目数（黄字提示用；不持久化，仅 load 期填充）
		int lastSanitizedCount = 0;

		//LG-07：load 时丢弃的非法 slotMappings 条目数（帧号非法且非 SolidColor 无帧
		//合法形态——黄字提示用；不持久化，仅 load 期填充，E2.2 同精神消静默丢弃）
		int lastMappingDroppedCount = 0;

		//——工况感知专项（tdr-case-aware-edit，03 §3.1-1/§4.1；NFR1 全兼容：
		//新键装载缺失=空默认，旧配置零丢失）——
		QStringList manual_cases;                   //手动工况有序表（导出章序=自动段+手动段，FR-01）
		//——docx-report-5fixes（FR-A1~A4/FR-E4；NFR1 全兼容：装载缺失=空默认，
		//旧配置零丢失）——
		QStringList manual_materials;               //手动材料有序表（导出 materials[]=自动段+本表
		                                            //尾随，重名跳过；写入点=材料 CRUD slot 直写，
		                                            //collectUiToConfig 零触碰——红线①登记自证）
		QStringList derived_excluded;               //"不导出"派生工况名表（FR-E4 清单级勾选）：
		                                            //只影响导出章生成（合并清单时剔除），不影响
		                                            //该工况清单/三下拉可见性、文本表格录入、
		                                            //已抓截图存储；工况本体删除后按名失配=孤儿键
		                                            //保留、同名重建重新命中（写入点=清单勾选 slot）
		QMap<QString, QString> caseTexts;           //"工况名|槽bind键"→录入文本（空值不发；
		                                            //Tab1 工况文本区，FR-02/05）
		QMap<QString, QString> caseTables;          //"工况名|表格槽键"→QJsonDocument(compact)
		                                            //  {"rows":[[c0,c1..],..],"kinds":["template"|"added",..]}
		                                            //  序列化串（QString 承载：值对象键=契约键既有口径的
		                                            //  字符串化变体；矩阵列=物理格序，O3 映射规则）
		int lastMappingMigratedCount = 0;           //load 期通配迁移提示计数（黄字，不持久化；
		                                            //O6 零改写迁移——旧键即通配键，仅语义宣告）

		//【补丁 2026-11-19：工况改名状态迁移统一（用户实测：抓图→手动工况改名→
		//图 8"已截 0 张"）】按工况名键控的全部状态 旧名→新名 单点迁移（改名流程
		//唯一入口 mStrengthReportDlg::slot_renameManualCase 调用）。后续新增
		//"按工况名索引"的状态必须登记到本函数（登记锚防再漏——R1-F7 曾因只迁
		//caseResults 漏子图/文本/表格家族）。登记清单：
		//①caseTexts（"<旧>|<bind>"→"<新>|<bind>"，工况文本录入）
		//②caseTables（"<旧>|<槽键>"→"<新>|<槽键>"，工况表格矩阵 QJsonDocument 串）
		//③caseResults（精确键=工况名，页签②历史录入；R1-F7 原迁移面）
		//④imagePaths（键尾"|case|<旧>"→"|case|<新>"——含基键与动态子图键
		//  "<槽>#<序>|case|<旧>"两形态；通配键（无|case|段）不迁）
		//⑤slotMappings（同④键形态；归属下拉仅自动工况，手动改名常态无此键，迁移容错）
		//⑥slotFrameMap（legacy int 形态键同④，容错覆盖）
		//⑦manual_cases 原位替换（导出章序不变，R1-F7 口径"非删旧建新"）
		//⑧imageCaptions【图片槽工况化 2026-11-20】：子图题注键与路径键同形镜像
		//（"<槽>#<序>|case|<工况>"尾段）随改名迁移；无尾段 legacy 键不命中零触碰
		//不涉工况名键控、勿登记：基键题注（键=槽键，槽级）、imageWatermarks/
		//imageViewportSource（键=槽键，槽级）；_pendingConfirmKeys（Dlg 内存基槽键）；
		//截图落盘=strength-report-images/<项目标识>/<槽键>/ 目录+文件名含工况名
		//（图N_工况.png），不按工况建目录、路径随④迁移即指向原文件，无需搬盘。
		void renameCase(const QString& oldName, const QString& newName);

		//【docx-report-5fixes FR-A2】材料改名状态迁移单点（renameCase 同精神、独立于
		//工况七键族——材料无工况维键；唯一入口=Dlg 材料表列 0 手动行编辑改名链）。
		//登记清单（新增"按材料名键控"状态必须登记到本函数）：
		//①manual_materials 原位替换（行序不变）
		//②materialValues 键整体迁移（QMap 键旧名→新名，值对象原样搬）
		//不涉材料名键控、勿登记：imageWatermarks/imageViewportSource（槽级）；
		//collectUiToConfig 不处置任何按名列表键（F 系教训红线①核实结论见 03 §1.3）
		void renameMaterial(const QString& oldName, const QString& newName);

	private:
		QString _projectId;
	};
}
