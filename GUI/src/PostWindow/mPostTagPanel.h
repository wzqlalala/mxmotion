#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"
#include "mPanelBase.h"
#include "mxr/basic/PublicStruct.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QMetaObject>
#include <memory>

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MxFunctions { class mColorButton; }
using namespace MechMainWindow;

namespace mxr
{
    class REBUILD_PostRend;
    enum class SelectionInfoType : uint8_t;
    class CCSMRendWidget;
    class InteractionAnnotationLabelTool;
    struct AnnotationLabelStyle;
}

namespace postbridge
{
    class PostCorpusQuery;  //q 查询门面（完整定义 PostBridge/PostCorpusQuery.h，仅 .cpp 使用）
}


class QComboBox;
class QPushButton;
class QVBoxLayout;
class QTableWidget;
class QLabel;
class QCheckBox;
class QLineEdit;
class QSpinBox;
class QDoubleSpinBox;
class QPlainTextEdit;
class QTableWidgetItem;
class QHideEvent;

namespace MxFunctions
{
    class mChoiceGroup;
    class mGroupBox;
    class mPanelTable;
}

namespace PostWindow
{
    class mPostPickWidgetController;

    /*
    * 结果标签面板（V1.3 原型 #annotationParameters，差异裁定与遗留事项见 PostWindow.md 2026-11-11 条目）：
    * - 标签数据列表（管理折叠组）：类型筛选 + 名称搜索、复选/名称/类型/显隐(眼睛)/颜色表格，
    *   全选/已选计数/显示/隐藏/删除/新建（标签_N 递增占位条目，"保存修改"创建转正），
    *   全部标签显示设置三项（自动隐藏/底色/显示名称）；
    * - 标签定义（工具折叠组）：标签名称+颜色、数据字段+插入、标签内容多行、
    *   附着方式/附着对象三选（MxFunctions::mChoiceGroup）、拾取对象整行入口
    *   （2026-11-25 换 mPostGeneralPickUp 通用拾取条，云图/向量图对象选择同款；
    *   窗口/坐标条件行、即时保存复选+取消编辑/保存修改操作行、显示样式细线框
    *   （MxFunctions::mGroupBox：字号字体/数值精度/文字对齐）；
    * - 高级设置（默认收起）：显示边框+边框样式、
    *   锚定到屏幕（默认不勾选；已接引擎屏幕锚定：勾选即时作用于选中标签，
    *   创建/保存修改随样式整包）、排列方式（待接入禁用）；
    * - 批量操作（2026-11-25 优化，勾选驱动目标）：恰勾 1 个=置为当前标签，
    *   标签定义/高级设置全部操作作用其上；多勾=颜色块/显示样式/高级设置
    *   批量作用全部勾选，标签内容亦批量（"保存修改"按钮批量作用到勾选标签
    *   并为拾取对象新建标签；即时保存勾选时内容编辑即时批量，2026-11-26）；
    *   未勾选=操作不对任何标签起作用；模型树"标签"子节点选中=清勾选单勾
    *   对应标签（同规则1）；行选中仅回填表单不再作为作用目标；
        * 记录按视口隔离（2026-11-26）：标签记录集以视口为键分存（_recordSets），
        * 换模型/换视图（currentViewportChanged）即切到新视图自己的记录集——新
        * 视图无标签为空态，切回原视图记录原样恢复，不再串用上一视图的标签数据；
        * 持久化（PostData 缓存，随工程存盘）仍为引擎侧遗留（交接文档 §4）；
        * 模型树"标签"子节点已联动（记录结构变化经 postTagRecordsChangedSig 重建
        * 分支，树子节点点击经 hub selectTagRecord 选中回填，2026-11-16 条目；
        * 视图切换后分支随当前视图记录重建，2026-11-26 条目）。
        */
    class MPOSTWINDOW_EXPORT mPostTagPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        explicit mPostTagPanel(QWidget* parent = Q_NULLPTR);
        ~mPostTagPanel() override;

        /** 根据当前面板是否显示设置拾取开关及信号连接 */
        void setPanelPickAndSignal(bool isshow);

        /** 初始化界面（挂载后由 mPostInfoHub::createTagPanel 调用）：先按当前视口
         *  同步标签记录集（同视口早退，重复进入不重置列表/表单），再绑定上下文 */
        void newTagPanel(int caseId);

        /** 树"标签"分支重建源：记录快照（id, 名称）按列表序返回（记录按视口隔离，
         *  返回当前视口的记录集；phyID=记录 id，树侧据此建/寻子节点） */
        QVector<QPair<int, QString>> tagTreeRecords() const;

        /** 树"标签"子节点点击路由（原型：树节点点击=管理表行点击）：清搜索/类型
        *  筛选→选中该记录行滚动可见→表单回填已存值（记录不存在安全返回） */
        void selectRecord(int recordId);

    private:
        /** 标签记录（面板内存态；引擎侧 PostData 缓存为后续轮次遗留） */
        struct TagRecord
        {
            int id = -1;
            QString name;
            int typeIndex = 0;      //0节点/1单元/2部件（附着对象）
            int anchorId = -1;      //数据锚对象 id（节点/单元/部件；纯窗口/坐标创建=-1）——
                                    //{{字段}}解析与换帧取值用；放置方式切换不清除（数据关联保持）
            int attachMethod = 0;   //放置方式（0实体/1窗口/2坐标）——换帧引线跟随仅实体
                                    //（窗口无引线/坐标锚为固定坐标）；与数据锚解耦
            QColor color{ 0, 0, 0 };
            bool visible = true;
            QString content;        //标签内容（含 {{字段}} 占位）
            bool pending = false;   //"新建"占位条目（尚未在视口创建，名称列带"（待定义）"后缀）
            //显示样式/高级设置按记录存储（2026-11-24 用户需求：选中哪个标签，
            //表单即回显该标签参数，切换不串参；默认=面板控件初值口径，落地/
            //应用时以控件现值覆盖）
            int fontSize = 20;          //字号
            int precision = 3;          //数值精度（{{结果数值}} 格式化）
            int formatIndex = 1;        //数值格式（0科学计数/1小数表示/2通用）
            int alignIndex = 0;         //文字对齐（0左/1中/2右）
            bool borderEnabled = true;  //显示边框
            int borderStyleIndex = 1;   //边框线形（0无/1实线/2虚线）
            bool screenAnchored = false;//锚定到屏幕
            //窗口/坐标条件行参数（附着方式=窗口/坐标时生效；默认=控件初值口径）
            int windowAnchorIndex = 0;  //窗口九宫格定位（0左上…8右下）
            int windowXPercent = 10;    //水平位置 %
            int windowYPercent = 10;    //垂直位置 %
            double coordX = 0.0;        //坐标锚 X
            double coordY = 0.0;        //坐标锚 Y
            double coordZ = 0.0;        //坐标锚 Z
        };

        /** 单视口标签记录集（标签按视口隔离：记录与该视口渲染层标签一一对应，
         *  切走回存/切回载入，各视图互不串用） */
        struct TagRecordSet
        {
            QList<TagRecord> records;
            int nextId = 1;                     //记录 id 计数
            int nextLabelNum = 1;               //"新建"条目编号计数（标签_N；只增不回收）
            QHash<int, bool> labelShownState;   //记录 id→渲染层已应用可见态
        };

        /** 当前视口全局 id（无当前视口返回 -1）：标签记录集的隔离键 */
        int currentViewportId() const;

        /** 标签记录集随视口切换：旧视口工作集（_records/计数/显隐去重态）回存
         *  _recordSets，载入新视口记录集（该视口尚无标签=空集）；同视口/无当前
         *  视口（-1，激活转移中间态）早退。随后管理列表按新记录集重建、筛选
         *  条件与标签定义表单复位——换模型/换视图不再残留上一视图的标签数据 */
        void switchRecordContext(int viewportId);

        /** 解析当前视口并绑定渲染上下文（视口类型/渲染器、清拾取与缓存）；
         *  返回上下文是否有效（无效时 _isCurrStateValid=false）。只绑定数据
         *  上下文——不激活注释工具、不武装拾取、不连接拾取信号，也不动记录集 */
        bool bindViewport(int caseId);

        /** bindViewport + 上下文有效时激活注释标签工具、按当前附着域武装拾取、
         *  连接拾取信号（上下文悬空时各槽的内部重取入口同走此链；不动记录集） */
        bool rebindContext(int caseId);

        /** 管理列表按 _records 整表重建（记录集切换用：行不勾选不选中） */
        void rebuildRecordTable();

        /** 标签定义/显示样式/高级设置表单复位到控件初值（含"即时保存"复选框；
         *  控件全部信号屏蔽，不触发即时链/样式直达/附着方式联动） */
        void resetForm();

        /** 构建面板控件（语言文本由 slot_changeLanguage 设置） */
        void setupUI();

        /** 连体对（字号字体/数值精度两行用）：容器描边、内部两控件零间距、格间竖线 */
        QWidget* makeJoinedPair(QWidget* first, QWidget* second);

        /** 按当前附着对象域收集拾取结果全部 id（后处理：网格点/网格单元/网格部件） */
        bool getPickResultIDs(mxr::SelectionInfoType selType, std::vector<int>& outAllIds);

        /** 当前视口的注释标签工具（前/后处理分支；无效上下文或未注册返回 nullptr） */
        mxr::InteractionAnnotationLabelTool* annotationLabelTool();

        /** 激活注释标签工具（进入面板时调用：一击放置/拖拽/双击编辑的事件路由依赖活动工具） */
        void activateAnnotationLabelTool();

        /** 节点 id -> 世界坐标（后处理=当前帧节点坐标+位移；前处理=几何引擎顶点属性，
        *  管线与量测工具 nodeCoordinate 一致——实体依附标签的锚点来源） */
        bool nodeWorldPos(int nodeId, QVector3D& out);

        /** 后处理 q 查询上下文（云图帧号 + q 门面句柄）：视口/GUI 数据/q 会话/
         *  帧号任一无效返回 false。q 按当前视口绑定的结果库名领取（postDataName），
         *  多模型会话下不串到别的模型的语料。q 为薄壳包装（findPostCorpusQuery
         *  每次调用新建对象包同一 corpus），勿以 q 指针作缓存身份键 */
        bool postQueryContext(std::shared_ptr<postbridge::PostCorpusQuery>& q, int& frameId) const;

        /** 当前视口绑定的结果库名——q/帧表登记键（云图面板 postRend->getPostDataName()
         *  同口径）。登记表空名=取首条：多模型会话下会领到别的导入模型的结果库
         *  （节点坐标按别的模型网格取值、{{字段}} 取到别的模型数据），故必须点名；
         *  视口无效返回空串（调用方先行判空，不以空名查表） */
        QString postDataName() const;

        /** 后处理单元 -> 节点真实号集：q 无单元直查口，部件表顺扫 rid 匹配
        *  （ElementRow.nodes 连续号折真实号）。拓扑帧无关，结果按指纹缓存
        *  （换帧跟随逐帧重取只首帧付一次全表扫）；指纹失配或上下文重绑
        *  （newTagPanel 清空）即失效 */
        bool postElementNodeIds(int elementId, QVector<int>& outRealIds);

        /** 拾取对象锚点 -> 世界点（0节点=nodeWorldPos；1单元=全节点均值形心；
        *  2部件=部件全部不重复节点均值（前处理=几何形心 getCentroid））——
        *  实体依附引线非文字端的落点；不可得返回 false */
        bool pickAnchorWorld(int domain, int id, QVector3D& out);

        /** 解析标签内容 {{字段}} 占位（2026-11-13 全字段）：全局字段（当前帧/
        *  仿真步/模型名称/工况名称，标注面板同源）任意附着方式可解析；对象
        *  字段（编号/名称/坐标）与结果数值需实体锚；取不到写 N/A */
        QString resolveFields(const QString& raw, int domain, int anchorId);

        /** 标签相对锚点的放置偏移（视口包围盒半径比例；取不到包围盒回退固定值） */
        QVector3D sceneLabelOffset() const;

        /** 窗口依附屏幕锚点 → 世界点（九宫格+水平/垂直%；旋转中心视深反投影，
        *  与引擎拾取空背景回退同语义；视口/相机不可用返回 false）。
        *  出屏钳制由创建流程用引擎精确包围盒（getAnnotationLabelScreenBox）执行 */
        bool windowAnchorWorld(QVector3D& out) const;

        /** 窗口标签出屏钳制（创建与"保存修改"重定位共用）：取引擎精确屏幕包围盒，
        *  越界即原视深平移回屏，任意水平/垂直百分比下文字+框+背景完整可见 */
        void clampWindowLabelIntoView(mxr::InteractionAnnotationLabelTool* tool, const QString& name);

        /** 拾取域随附着对象联动：PickFilter + 工具栏广播号（5网格点/8网格单元/9网格部件） */
        void currentPickDomain(mxr::PickFilter& filter, int& pickKind, mxr::SelectionInfoType& selType) const;

        /** 面板隐藏（切到其他面板）时退出拾取模式 */
        void hideEvent(QHideEvent* event) override;

        /** 面板显示（进入标签面板）时激活注释标签工具 */
        void showEvent(QShowEvent* event) override;

        /** 空态占位标签随表格 viewport 宽度 */
        bool eventFilter(QObject* watched, QEvent* event) override;

        /** 退出拾取模式：取消拾取入口勾选并恢复 PickNothing */
        void exitPickMode();

        /** 拾取集消费：仅清拾取集与视口高亮，拾取保持激活（常激活连续拾取） */
        void consumePicksAfterApply();

        /** 即时保存拾取即建签：选中占位条目=落地，否则按"新建"同规则自动命名建新签 */
        void createTagFromPick();

        /** 拾取武装同步：实体域=按当前域武装拾取（常激活，面板内部流程不打断）；窗口/坐标=退出拾取态 */
        void syncPickArming();

        /** 自动隐藏遮挡评估：勾选后实体锚标签被模型遮挡即隐藏、转回可见即恢复；未勾选按记录可见位恢复 */
        void updateAutoHideVisibility();

        /** 显示名称全局切换：勾选=全部标签文字首行拼各自标签名，取消=全部还原纯内容 */
        void slot_showNameToggled(bool checked);

        /** 显示样式/高级设置即时直达：文字+样式应用到勾选标签（2026-11-25
        *  勾选驱动目标：恰勾 1 个=该标签，多勾=全部勾选标签，未勾选不动作；
        *  行选中仅回填表单不再是作用目标；不经即时保存/改名/内容门） */
        void applyLiveStyleEdits();

        /** 列表勾选行对应的记录下标集（含筛选隐藏行，与显示/隐藏/删除批量同口径） */
        QVector<int> checkedRecordIndexes() const;

        /** 显示样式/高级设置批量应用（2026-11-25 用户需求）：勾选记录逐个
         *  文字重解析+样式整包+记录样式字段落地，占位条目跳过；有实际作用
         *  返回 true（驱动一次视口重绘） */
        bool applyStyleToCheckedRecords();

        /** 标签内容批量应用（2026-11-26 用户需求：批量生效范围加标签内容）：
         *  面板"标签内容"作用到列表勾选的全部记录——各记录按自身数据锚重解析
         *  {{字段}}（节点坐标/结果数值逐标签取自己的值；显示名称勾选时首行拼
         *  各自标签名）。内容为空不动作（防把勾选标签文字批量清掉）；占位条目
         *  渲染层尚无标签跳过。返回实际作用的记录数（>0 已重绘视口） */
        int applyContentToCheckedRecords();

        /** 标签名称是否已被已有标签占用：渲染层已有该名标签，或记录表有该名的
         *  已落地记录（占位条目不算——创建会把它转正）。多勾创建的命名判定用 */
        bool labelNameTaken(const QString& name);

        /** 拾取新建链（"保存修改"时已拾取对象）：为拾取对象创建新标签，保证必新建。
         *  命名：名称框的名字未被占用=以它为基名按创建分支出签（多对象
         *  name_2/name_3…递增）；已占用（名称框回显的多是已有标签的名字，创建
         *  分支遇同名走更新语义不新建）或为空=按"新建"同规则自动命名。拾取集由
         *  创建分支消费。返回视口实际新建的标签数（工具不可用返回 0） */
        int createLabelsFromPicks();

        /** 标签定义颜色块批量应用（2026-11-25 用户需求）：换色作用到列表勾选
        *  的全部记录——渲染层读改写仅换 textColor（与列表颜色格单改色同口径，
        *  不整包覆盖其余样式）；记录颜色与列表颜色格同步刷新 */
        void applyColorToCheckedRecords(const QColor& color);

        /** 勾选驱动当前编辑记录（2026-11-25 用户需求规则1）：恰勾 1 个=置为
        *  当前（选中其行→表单回填→树高亮，经既有行选中链）；0 个/多勾=无
        *  单一当前不动作（多勾为批量态） */
        void syncCheckedCurrent();

        /** 单勾指定记录（2026-11-25 用户需求规则3/新建链）：清其余勾选并仅勾
        *  目标行（信号批量屏蔽防逐行触发，随后手动同步行高亮/计数），使目标
        *  成为恰勾 1 个的当前编辑记录 */
        void soleCheckRecord(int recordId);

        /** 列表行选中=置为当前编辑记录：表单回填 + 广播 tagEditingChangedSig（树高亮跟随） */
        void slot_currentRecordChanged();

        /** 当前编辑记录广播（tagEditingChangedSig）：树重建丢选中后补发，保证高亮与面板当前记录一致 */
        void notifyEditingRecordChanged();

        /** 控件现值→记录样式字段落地（创建/应用/样式直达共用单源） */
        void storeStyleToRecord(TagRecord& rec);

        /** 附着方式条件行/对象行/拾取行显隐同步（回填与用户切换共用，不触发应用链） */
        void syncAttachRowsVisibility();

        /** 状态行写入（空文案整行收起，对齐原型空态不留白） */
        void setStatusLabel(const QString& text);

        /** 拾取入口文案随附着对象域联动（armed=进行中文案） */
        QString pickEntryLabel(bool armed, int lang) const;

        /** 列表当前选中行对应的记录下标（无选中返回 -1） */
        int selectedRecordIndex() const;

        /** 按面板当前输入组装引擎标签样式（创建与"保存修改"同口径） */
        mxr::AnnotationLabelStyle currentLabelStyle() const;

        /** 按记录已存值回填面板表单（"取消编辑"用） */
        void formFromRecord(const TagRecord& rec);

        /** 创建路径记录写入（upsert）：同名占位条目转正（更新附着/内容/颜色并清
        *  pending），无同名才新增列表行——与渲染层标签保持一一对应。content=创建
        *  链的出签内容（面板内容为空时=占位文字"标签内容"） */
        void upsertRecordRow(const QString& labelName, int anchorId, const QString& content);

        /** 按记录插入列表行并选中滚动可见（记录须已入 _records；upsert 新增分支
        *  与"新建"占位条目共用），返回可见行号 */
        int appendRecordRow(const TagRecord& rec);

        /** 拾取入口/清空按钮文案与可用性刷新 */
        void refreshPickEntryText();

        /** 记录 id 对应的列表数据下标（不存在返回 -1） */
        int dataIndexById(int id) const;

        /** 按行数据渲染管理列表各单元格 */
        void renderRow(int row);

        /** 管理列表空表提示与显隐同步 */
        void refreshEmptyState();

        /** 管理列表联动：过滤显行、已选计数与按钮启停 */
        void syncManagerState();

        /** 管理列表按当前筛选条件显隐行 */
        void applyManagerFilter();

        /** 勾选行整行高亮 */
        void applyCheckedRowBackground(int row);

        /** 勾选记录批量显隐（显示/隐藏按钮） */
        void setCheckedRecordsVisible(bool visible);

        /** 附着对象类型文案（0节点/1单元/2部件） */
        QString typeName(int typeIndex, int lang) const;

        /** 弹窗贴锚点控件下方显示（越界收回屏内） */
        void popupUnder(QWidget* popup, QWidget* anchor);

        /** 记录结构变化（新建/转正/删除）后通知后处理树重建"标签"分支子节点 */
        void notifyTreeRecordsChanged();

    private slots:
        /** 切换中英文 */
        void slot_changeLanguage(int language);

        /** 视图切换（VMManager currentViewportChanged，换模型/换视图均经此）：
         *  标签记录按视口隔离，面板随当前视图切换记录集与渲染上下文——面板仍
         *  挂载显示时等同重新进入（重绑新视口并重新武装拾取），未显示时只重绑
         *  数据上下文；模型树"标签"分支随后按新视图记录重建 */
        void slot_currentViewportChanged(int viewportID);

        /** 换帧跟随（postCloudFrameChanged，标注面板同款信号）：动画播放/云图切帧时
        *  实体+节点锚且含 {{字段}} 的标签重取当前帧值刷新文字（{{结果数值}} 跟随动画） */
        void slot_frameChanged(int frame);

        /** 拾取入口：进入/退出拾取（程序化调用可显式传 true 进入拾取态）——驱动
        *  通用拾取控制器（目标态与现态一致时本地执行收口，附着对象切换重武装
        *  依赖此点；setPickActive 同态不发信号） */
        void slot_pickEntryClicked(bool checked = false);

        /** 通用拾取条激活/失活收口（pickActiveChanged 与程序化武装共用单源，
        *  云图/向量图 slot_objectPickActiveChanged 同款）：激活=按当前附着对象设
        *  视口过滤器+工具栏广播号，失活=PickNothing+清视口高亮+清条体已拾数据；
        *  文案经空态提示随激活态/附着对象联动（"正在拾取节点…"/"请选择"） */
        void slot_objectPickActiveChanged(bool active);

        /** 接收拾取信号 */
        void slot_finishPick(mxr::FinishPickInfo info);

        /** 创建/同名更新标签（原"创建"语义；"保存修改"的创建分支）。标签内容为空
         *  不拦截新建：按占位文字"标签内容"出签并落为记录内容（2026-11-26 用户
         *  需求）；同名更新是改已有标签的文字，内容为空仍提示"请输入标签内容" */
        void slot_createButton();

        /** 取消编辑按钮：面板表单回退到列表选中标签的已存值 */
        void slot_cancelEditClicked();

        /** 保存修改按钮：把面板编辑应用到选中标签——文字+文字框+背景（样式整包），
         *  附着方式参数（窗口=标签重定位/坐标=仅改引线锚点），名称编辑=改名同步
         *  （记录/列表名称列/模型树，见 renameRecordTo）；无选中记录=创建新标签；
         *  已拾取对象（实体附着）时一律为拾取对象新建标签，与列表勾选与否无关
         *  （2026-11-26 用户需求：恰勾 1 个=先照常保存表单修改、不再把拾取对象
         *  改绑到该标签；多勾=标签内容批量作用到勾选标签） */
        void slot_applyEditClicked();

        /** 渲染层标签重命名：引擎无重命名口，读旧名全量属性（文字/位置/锚点
        *  引线/样式/屏幕锚定）建新删旧；旧名查无返回 false（不动渲染层） */
        bool renameRenderLabel(const QString& oldName, const QString& newName);

        /** 名称编辑同步改名（2026-11-21 用户需求）：冲突检查（记录表+渲染层
        *  既有名——按名寻址，重名合流）→渲染层重命名→记录名→列表行名称列
        *  →模型树分支重建；空名/同名=不动作 true，冲突或渲染层失败=状态行
        *  提示并 false（调用方中止应用） */
        bool renameRecordTo(int di, const QString& newName);

        /** 数据字段插入按钮：把 {{当前字段}} 插入标签内容光标处 */
        void slot_insertFieldClicked();

        /** 附着方式切换：窗口/坐标条件行显隐 + 退出拾取 */
        void slot_attachMethodChanged(int index);

        /** 附着对象切换：拾取域联动 + 清空已选 */
        void slot_attachObjectChanged(int index);

        /** 搜索框过滤标签记录 */
        void slot_searchChanged(const QString& text);

        /** 类型筛选切换标签记录 */
        void slot_typeFilterChanged(int index);

        /** 全选按钮：全勾/全不勾可见记录 */
        void slot_selectAllClicked();

        /** 显示/隐藏按钮：勾选记录批量显隐 */
        void slot_showSelectedClicked();
        void slot_hideSelectedClicked();

        /** 删除按钮：移除勾选记录 */
        void slot_deleteButton();

        /** 新建按钮：列表新增占位条目（标签_N 递增命名），名称回填标签定义区 */
        void slot_newButton();

        /** 列表复选变化：同步已选计数 */
        void slot_itemChanged(QTableWidgetItem* item);

        /** 颜色单元格点击：弹出取色弹窗 */
        void slot_showColorPopup(int row);

        /** 标签名称行色块取色 */
        void slot_nameColorClicked();

        /** 显示边框勾选联动边框样式下拉可用性 */
        void slot_borderEnabledChanged(int state);

        /** 即时保存调度入口（勾选态）：合并同一轮事件循环内的多次控件变更，
        *  转"保存修改"同效应用（slot_applyEditClicked）；无选中记录不动作
        *  （创建走"新建"占位条目后编辑转正，防半输入名称/内容逐键落成残签） */
        void slot_instantEditChanged();

    private:
        QVBoxLayout*               _mainLayout{};      //主布局

        //--------- 标签数据列表 ---------
        FoldSection*               _manageFold{};      //管理折叠组
        QComboBox*                 _typeFilterCombo{}; //类型筛选
        QLineEdit*                 _searchEdit{};      //搜索名称
        MxFunctions::mPanelTable*       _table{};           //记录列表（复选/名称/类型/显隐/颜色；共享管理表格件，空态覆盖层内置）
        QPushButton*               _btnSelectAll{};    //全选
        QPushButton*               _btnShow{};         //显示
        QPushButton*               _btnHide{};         //隐藏
        QPushButton*               _btnDelete{};       //删除
        QPushButton*               _btnNew{};          //新建（蓝实心；新增标签_N 占位条目）
        QLabel*                    _managerStatusLabel{};   //已选 N 项状态行
        QCheckBox*                 _checkAutoHide{};   //全局：自动隐藏
        QCheckBox*                 _checkFill{};       //全局：底色
        QCheckBox*                 _checkShowName{};   //全局：显示名称

        //--------- 标签定义 ---------
        FoldSection*               _toolFold{};        //定义折叠组
        PanelLabel*                _nameRowLabel{};    //标签名称行标签
        QLineEdit*                 _nameEdit{};        //标签名称
        mColorButton*              _nameColorSwatch{}; //标签文字颜色色块
        PanelLabel*                _fieldRowLabel{};   //数据字段行标签
        QComboBox*                 _fieldCombo{};      //数据字段
        QPushButton*               _btnInsertField{};  //插入数据字段（＋）
        PanelLabel*                _contentRowLabel{}; //标签内容行标签
        QPlainTextEdit*            _contentEdit{};     //标签内容（4 行）
        PanelLabel*                _methodRowLabel{};  //附着方式行标签
        MxFunctions::mChoiceGroup* _methodChoice{};    //附着方式（实体/窗口/坐标）
        PanelLabel*                _objectRowLabel{};  //附着对象行标签
        MxFunctions::mChoiceGroup* _objectChoice{};    //附着对象（节点/单元/部件）
        PanelLabel*                _pickRowLabel{};    //拾取对象行标签
        QWidget*                   _pickRowHost{};     //拾取行容器（PickEntryRow；setRowVisible 行定位用）
        mPostPickWidgetController* _pickController{};   //拾取对象通用拾取条（mPostGeneralPickUp，云图/向量图同款）
        PanelLabel*                _windowAnchorLabel{};   //窗口定位行标签（条件行）
        QComboBox*                 _windowAnchorCombo{};    //窗口定位（窗口附着条件行）
        PanelLabel*                _windowXLabel{};    //水平位置行标签
        QSpinBox*                  _windowXSpin{};     //水平位置（%）
        PanelLabel*                _windowYLabel{};    //垂直位置行标签
        QSpinBox*                  _windowYSpin{};     //垂直位置（%）
        PanelLabel*                _systemLabel{};     //坐标系行标签（条件行）
        QComboBox*                 _systemCombo{};     //坐标系（坐标附着条件行）
        PanelLabel*                _coordXLabel{};     //X 行标签
        QDoubleSpinBox*            _coordXSpin{};      //X
        PanelLabel*                _coordYLabel{};     //Y 行标签
        QDoubleSpinBox*            _coordYSpin{};      //Y
        PanelLabel*                _coordZLabel{};     //Z 行标签
        QDoubleSpinBox*            _coordZSpin{};      //Z
        QCheckBox*                 _checkInstantSave{};//即时保存（图2：复选框；勾选=面板编辑即时应用到选中标签）
        QPushButton*               _btnCancelEdit{};   //取消编辑（表单回退到选中标签已存值）
        QPushButton*               _btnApplyEdit{};    //保存修改（选中=应用文字+框+背景；无选中=创建新标签）
        QWidget*                   _actionRowHost{};   //操作行宿主（取消编辑+保存修改；即时保存勾选时整行摘除，截面目编辑控制器 _buttonRow->setVisible(!immediate) 同款）
        QLabel*                    _statusLabel{};     //状态行

        //--------- 显示样式（标签定义内细线框） ---------
        MxFunctions::mGroupBox*    _styleBox{};        //细线框（点击标题折叠）
        PanelLabel*                _fontStyleLabel{};  //字号字体行标签
        QComboBox*                 _fontSizeCombo{};   //字号
        QComboBox*                 _fontFamilyCombo{}; //字体
        PanelLabel*                _precisionStyleLabel{}; //数值精度行标签
        QSpinBox*                  _precisionSpin{};   //精确位数
        QComboBox*                 _formatCombo{};     //计数方式
        PanelLabel*                _alignStyleLabel{}; //文字对齐行标签
        MxFunctions::mChoiceGroup* _alignChoice{};     //文字对齐（左/中/右）

        //--------- 高级设置（默认收起） ---------
        FoldSection*               _advFold{};         //高级设置折叠组
        QCheckBox*                 _checkBorder{};     //显示边框
        QComboBox*                 _borderCombo{};     //边框样式（无/实线/虚线）
        QCheckBox*                 _checkAnchor{};     //锚定到屏幕
        PanelLabel*                _arrangeLabel{};    //排列方式行标签
        QComboBox*                 _arrangeCombo{};    //排列方式（待接入禁用）

        //--------- 标签记录（按视口隔离） ---------
        QList<TagRecord>           _records;           //当前视口的标签记录（工作集；行 UserRole 存 id 关联）
        int                        _recordsViewportId{ -1 };   //_records 所属视口 id（-1=未绑定视口）
        QHash<int, TagRecordSet>   _recordSets;        //各视口标签记录集（视口 id→记录集；切走回存/切回载入，当前视口的在 _records）
        int                        _nextId{ 1 };       //记录 id 计数（当前视口）
        int                        _nextLabelNum{ 1 }; //"新建"条目编号计数（标签_N；只增不回收；当前视口）
        QList<int>                 _pickedIds;         //当前拾取收集的对象 id（按拾取序）
        QHash<int, QVector<int>>   _eleNodesCache;     //后处理单元->节点真实号缓存（postElementNodeIds 指纹失效）
        qint64                     _eleNodesFingerprint{ -1 };   //缓存指纹（nodeCount/帧数/部件数拼装；-1=空）
        bool                       _instantApplyQueued{ false };  //即时应用待执行（一轮事件循环内合并多次变更）
        bool                       _instantApplying{ false };     //即时应用重入护栏（applyEdit 回写表单防自触发再调度）

        QMetaObject::Connection    _pickConn{};        //拾取信号连接
        QMetaObject::Connection    _autoHideCameraConn{};  //相机变化连接（自动隐藏按视点重评）
        QHash<int, bool>           _labelShownState;   //记录 id→渲染层已应用可见态（自动隐藏去重提交；随记录集按视口存取）

        bool                       _isCurrPostViewport{ true };    //当前是不是后处理窗口
        bool                       _isCurrStateValid{ false };     //当前是不是处于可用状态
        //前处理时
        QPointer<mxr::CCSMRendWidget> _preRend;         //前处理视口
        //后处理时
        QPointer<mxr::REBUILD_PostRend> _postRend;      //后处理视口

        //--------- 颜色拾取 ---------
        int                        _colorRecordId{ -1 };    //正在取色的记录id（-1=标签名称色块）

        int                        _caseId{ -1 };      //上下文工况 id（仅记录）
    };
}
