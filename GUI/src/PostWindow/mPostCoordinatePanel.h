#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include <QVector3D>
#include <QMap>
#include <QList>
#include <QString>
#include <QPair>
#include <QPointer>
#include <functional>

#include "mpostwindow_global.h"
#include "mPanelBase.h"

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）
namespace MechMainWindow { }
using namespace MechMainWindow;

class QLineEdit;
class QLabel;
class QCheckBox;
class QPushButton;
class QVBoxLayout;
class QGridLayout;

namespace mxr
{
    class REBUILD_PostRend;
    struct FinishPickInfo;
}

namespace MxFunctions
{
    class mCheckComboBox;
    class mChoiceGroup;
    class mGroupBox;
    class mGeneralPickButton;
    class mAxisCoordRow;
}

namespace PostWindow
{
    /*
    * 后处理坐标系参数面板（界面操作期）：
    * 对照前处理 mCoordinatePanel 的"基本信息/位置与方向"两折叠框结构，
    * 直角/柱/球三类型经"类型"下拉切换（Ribbon 三入口按类型预设）。
    *
    * 组合控件（前处理拾取件在 MainWindow 模块下、PostWindow 隔离禁令不可复用，
    * 改由 MxFunctions 公共控件组合）：
    * - 点行 = mGroupBox(标题联动) + mGeneralPickButton(拾取钮) + mAxisCoordRow(X/Y/Z三格) + 应用钮；
    * - 方向行 = mGroupBox(标题联动) + mCheckComboBox(全局X/Y/Z轴/自定义矢量) + mAxisCoordRow(自定义矢量) + 反向。
    *
    * 数据口径（用户裁定 2026-11-18）：后处理与前处理完全分离，禁止复用前处理
    * CoordinateData 数据格式（显式/隐式两态，隐式会破坏显示编译）——本期树联动/
    * 编辑交互跑在面板内会话级记录上（界面操作载体），真实后处理数据格式与
    * 落库/渲染/拾取功能后续立项替换。
    * P1 数据层（接入计划首期）：记录升级为含真实几何——界面输入原样保存 +
    * computeAxes 归一化正交右手轴系；字段与值层 MxPostStruct::
    * CoordinateSystemDefinition 一一对应（typeIdx↔parameterization、
    * origin↔origin、axisX/Y/Z↔axes 三列），P3 消费端按此映射构造求值引用。
    * P2 视口接入：拾取钮落视口（PickMeshNode+FinishPick，节点参考坐标回填，
    * 快速创建按 原点→轴点→平面点 接力）；轴系变化实时刷新视口三轴符号
    * （Arrow_Font_Axis_Implicit，柱 R/T/Z、球 R/T/P，key=coordinate_<id>）。
    * 定义点标记（mCommonShapeRender 圆点，规则见 mPostCoordinatePoints.h）只属于当前
    * 选中的坐标系：拾到点即上屏，不随拾取高亮消失；新建/选中别的坐标系、面板切走时撤，
    * 重新选中回画（同屏只亮一个坐标系的点），随记录删除/清空撤除、随树勾选显隐；
    * 拾取高亮只在拾取会话期内累加保留（接力不清），会话结束即撤。
    * 显隐态驱动（2026-11-26，参考部件显隐）：三类坐标系统一显隐——三轴符号随显隐态
    * 常显/常隐（入口=树勾选框+右键菜单，hub setCoordinateVisible 单路由；状态权威：
    * 用户系=本面板记录 rec.visible，全局/文件系=hub 覆盖仓），选中节点不再自动显隐
    * 符号；定义点标记仍选中驱动（同屏只亮选中系的点）；视口切换经
    * applyAllVisibilityToViewport 按态回放（补齐"切回视口只回放正编辑坐标系"缺口）。
    * 仍遗留：持久化（P4）、云图等消费联动（P3）。
    */
    class MPOSTWINDOW_EXPORT mPostCoordinatePanel : public mPanelBase
    {
        Q_OBJECT

    public:
        explicit mPostCoordinatePanel(QWidget* parent = nullptr);

        /*
        * 新建坐标系（coordType 0直角/1柱/2球）：会话记录登记+按类型预设面板，
        * 发 createUpdateCoordinateSig(true,id) 驱动树"坐标系"分支重建
        */
        void newCoordinatePanel(int coordType);

        /*
        * 编辑坐标系（树"坐标系"子节点单击/右键"编辑"入口）：按会话记录回填；
        * 全局坐标系(id=-1)只读（基本信息禁用、位置与方向隐藏）
        */
        void editCoordinatePanel(int coordinateId);

        //退出编辑态（会话记录保留，面板编辑对象置空）
        void uneditCoordinatePanel();

        //树侧内联重命名同步：面板正编辑该坐标系时名称行跟随（避免下次提交回写旧名）
        void onCoordinateRenamedExternally(int coordinateId, const QString& newName);

        /*
        * 树"坐标系"分支联动出口（标签面板 tagTreeRecords 同款模式，树不直接改数据）：
        * coordinateTreeRecords=记录快照（分支重建源；面板未创建返回空）；
        * coordinateRecordType=按 id 查类型（树侧 直角/柱/球 三图分图）；
        * delete/copy/clear/rename=右键菜单与内联重命名的记录操作（树侧菜单经 hub 路由，
        * 单一数据源在面板；记录变更由面板发 createUpdateCoordinateSig 驱动分支重建）
        */
        QVector<QPair<int, QString>> coordinateTreeRecords() const;
        int coordinateRecordType(int id) const;
        /*
        * 按名取归一化坐标系定义（P3 消费端登记链用）：axes 行主序、列=局部轴
        * 全局分量（值层 CoordinateSystemDefinition::axes 布局）；typeIdx 0直角/
        * 1柱/2球。名称不存在或轴系无效（输入不完整/共线）返回 false。
        */
        bool coordinateDefinitionByName(const QString& name, double origin[3],
            double axes[9], int& typeIdx) const;
        //A2：树勾选路由（记录 visible + 轴符号 setSymbolShowState）
        void setCoordinateVisible(int id, bool visible);
        bool coordinateVisible(int id) const;
        /*
        * 视口符号回放（2026-11-26 显隐态驱动，hub 视口切换包络调用）：遍历全部会话
        * 记录按 rec.visible upsert/隐藏轴符号（updateCoordinateSymbol 单口）；
        * 定义点标记清空（回放期无选中——标记是选中反馈，重新选中时回画）
        */
        void applyAllVisibilityToViewport();
        bool deleteCoordinateRecords(const QList<int>& ids);
        int copyCoordinateRecord(int id);                          // 返回新记录 id（<0=源不存在）
        void clearCoordinateRecords();
        void renameCoordinateRecord(int coordinateId, const QString& newName);   // 查重后的最终写入

        /*
        * 当前编辑记录 id（视口上下文恢复 D8 取值接口）：面板正编辑的用户坐标系 id；
        * -1=编辑全局坐标系（只读展示）或未进入编辑——恢复链按原值 editCoordinate 回放
        */
        int currentCoordinateId() const { return _curCoordId; }

        //外部名字查重钩子（2026-11-24）：结果文件带来的求解器坐标系不在本面板的会话
        //记录里，新建/改名用户系时要一并查重，避免下拉里同名两项取到不同的系。
        //由 mPostInfoHub 在面板创建后注入；空=不查（无头测试/无文件坐标系时）
        std::function<bool(const QString&)> externalNameExists;

        //ui-shot 状态驱动（测量面板 slot_debugInjectDistanceRecord 先例）：
        //类型循环切换 直角→柱→球→直角，供三类型界面截图走查
        Q_INVOKABLE void slot_debugNextType();
        //定义方式切换 三点↔基准轴（走真实切换链，供方向行布局截图走查）
        Q_INVOKABLE void slot_debugToggleDefine();
        //注入三个有效点（直角 pt1=X向/平面点=Y向；柱/球 pt1=Z向/参考点=X向）：
        //驱动 computeAxes→轴符号上屏链，供无头截图验证三轴符号渲染
        Q_INVOKABLE void slot_debugInjectPoints();
        //注入绕 Z 90° 旋转系三点（X正向点=全局Y (0,100,0)、平面点=全局X (100,0,0)
        //——局部X轴=全局Y）：供变形面板坐标系接入走查验证直角折叠矩阵的旋转
        //语义（identity 轴系与全局系逐位等价，视觉不可分辨，旋转系可分辨）
        Q_INVOKABLE void slot_debugInjectRotatedPoints();

    private:
        void setupUI();
        void connectUI();

        /*
        * 会话级坐标系记录（P1 起含真实几何）：界面输入原样保存（编辑回填源）+
        * computeAxes 归一化轴系；字段对齐值层 MxPostStruct::
        * CoordinateSystemDefinition（typeIdx↔parameterization、origin、三轴↔axes 列）
        */
        struct CoordRecord
        {
            int id = -1;
            QString name;
            int typeIdx = 0;        // 0直角/1柱/2球

            /* ===== 界面输入（编辑回填源） ===== */
            int method = 0;                     // 定义方式 0三点/1基准轴
            QVector3D origin;                   // 原点（两种方式共用）
            QVector3D pt1;                      // 三点方式主轴点（直角=主轴正向点/柱=Z轴正向点/球=极轴正向点）
            QVector3D pt2;                      // 三点方式平面参考点（直角=平面点/柱=零角径向/球=零经度参考点）
            /*
            * 定义点置位（bit0/1/2=原点/轴正向点/平面点，口径见 mPostCoordinatePoints.h）：
            * 拾取到点或手输确认过才置位，标记按位上屏。新建/复位的三点全零是默认值，
            * 不置位——原点真实落在 (0,0,0) 时只能靠置位与默认态区分
            */
            quint8 pointSet = 0;
            int dirMode1 = 0, dirMode2 = 0;     // 基准轴方式方向档 0全局X/1全局Y/2全局Z/3自定义矢量
            QVector3D customVec1{ 1, 0, 0 };    // dir1 自定义矢量（档位非自定义时保留待切档）
            QVector3D customVec2{ 0, 1, 0 };    // dir2 自定义矢量
            bool rev1 = false, rev2 = false;    // 方向行反向
            int mainIndex = 0;                  // 坐标系主轴 0X/1Y/2Z（仅直角；柱/球固定 Z）
            int dirIndex = 0;                   // 参考平面/第二轴档位（三点=平面/基准轴=第二轴共用）

            /* ===== 归一化轴系（computeAxes 产物；局部三轴在全局系下的单位分量） ===== */
            bool axesValid = false;             // 输入不完整/共线时为 false（axesError 载原因）
            bool visible = true;                  // 轴符号显隐（树勾选；A2）
            QString axesError;
            QVector3D axisX{ 1, 0, 0 }, axisY{ 0, 1, 0 }, axisZ{ 0, 0, 1 };
        };
        CoordRecord* recordById(int id);
        const CoordRecord* recordById(int id) const;
        bool coordinateNameExists(const QString& name, int excludeId) const;

        //当前面板输入写入编辑中记录（含 computeAxes 归一化；用户输入信号链统一收口，
        //程序化回填期由 _restoringInputs 守卫跳过）
        void syncRecordFromUI();
        //记录回填面板输入（编辑进入；与 syncRecordFromUI 对逆，回填期守卫防写回）
        void fillInputsFromRecord(const CoordRecord& rec);
        //三点/基准轴输入 → 正交右手轴系：主轴归一化 + 第二方向去共线分量 + 叉积补第三轴
        //（槽位随 类型×主轴档：直角按 mainIndex/dirIndex，柱/球固定 主轴=Z、第二轴=X）；
        //零矢量/共线置 axesValid=false 并记录 axesError
        void computeAxes(CoordRecord& rec) const;

        //名称+类型回填（编辑进入/复用重置共用；屏蔽信号防连锁）
        void fillNameAndType(const QString& name, int typeIdx);
        //输入复位（定义方式/主轴/点位/方向回默认，新建与编辑进入共用）
        void resetInputDefaults();
        //用户输入痕迹标记（新建草稿复用判定依据：未编辑草稿重复点创建入口复用）
        //+ 当前输入写入记录（P1 数据链）；程序化回填期（_restoringInputs）两者皆跳过
        void markDraftTouched()
        {
            if (_restoringInputs)
                return;
            _draftTouched = true;
            syncRecordFromUI();
        }

        //点拾取组合行（标题随类型/主轴联动）
        struct PointRow
        {
            MxFunctions::mGroupBox* group = nullptr;
            MxFunctions::mGeneralPickButton* pickBtn = nullptr;
            MxFunctions::mAxisCoordRow* coord = nullptr;
            QPushButton* applyBtn = nullptr;

            void setCoord(const QVector3D& v);
            QVector3D coordValue() const;
        };

        //方向组合行（基准轴方式；标题随类型/主轴联动）
        struct DirRow
        {
            MxFunctions::mGroupBox* group = nullptr;
            MxFunctions::mCheckComboBox* combo = nullptr;     // 全局X/Y/Z轴/自定义矢量
            MxFunctions::mAxisCoordRow* coord = nullptr;      // 自定义矢量（仅"自定义矢量"档显示）
            QCheckBox* reverse = nullptr;

            QVector3D vectorValue() const;                    // 按下拉档位取矢量（全局轴取单位矢量）
        };

        //类型独立草稿（原型 per-type draft：三类型各自保存/恢复面板输入）
        struct TypeDraft
        {
            bool valid = false;
            QString method;                                   // 三点/基准轴
            QVector3D origin, xPoint, xyPoint;
            QVector3D xLine, yLine;
            QVector3D customVec1{ 1, 0, 0 }, customVec2{ 0, 1, 0 };   // 方向行自定义矢量（P1：随草稿保存/恢复）
            quint8 pointSet = 0;               // 定义点置位（CoordRecord::pointSet 同口径）
            int dirMode1 = 0, dirMode2 = 0;
            bool rev1 = false, rev2 = false;
            int mainIndex = 0, dirIndex = 0;
        };

        void saveTypeDraft(int typeIdx);
        void restoreTypeDraft(int typeIdx);

        //行显隐编排（主轴/第二轴/参考平面/点行/方向行/球面说明/快速创建行）
        void updatePosFoldLayout();
        //拾取组/方向组标题联动（随 类型×定义方式×主轴）
        void updatePointGroupTitles();
        //参考平面/第二轴选项随主轴联动（选项=包含主轴的两平面，第二轴由平面推导）
        void applyAxisReferences();
        //快速创建行仅"三点"方式显示；随勾选态切应用钮显隐
        void updateQuickRowVisibility();

        //拾取钮互斥点亮（UI 武装态）+ 落视口拾取过滤器（P2：PickMeshNode/PickNothing）
        void activateFirstVisiblePickButton();
        void resetPickArmedState(bool keepFirstVisible = false);

        /*
        * ===== P2 视口拾取与轴符号渲染 =====
        */
        //解析当前后处理视口与渲染器（坐标系为后处理专属：前处理/曲线视口=无效）
        void refreshContext();
        //按当前 UI 武装态统一落视口：连接 FinishPick/设 PickMeshNode/武装广播；无武装置 PickNothing。
        //共享选中容器（拾取高亮的载体）只在拾取会话起点清、会话结束撤：会话期内
        //快速创建接力/手动换行再拾都不清，已拾点的高亮才留得住
        void applyPickFilterState();
        PointRow* armedPointRow();
        //武装行之后下一个可拾取行（原点→轴正向点→平面点；行可见且启用才算）
        PointRow* nextPickRow(PointRow* after);
        //本次拾取命中节点的坐标：取拾取计算器的最新命中集（深度最浅节点）→参考构形
        //位置（与云图拾取渲染同源）；计算器无命中时回落共享选中容器末项
        bool pickedNodeCoordinate(QVector3D& out);
        //轴符号 upsert（key=coordinate_<id>）：axesValid=false 删符号；成功按类型/原点/轴系上屏
        void updateCoordinateSymbol(const CoordRecord& rec);
        //定义点标记 upsert（key=coordinate_<id>_p<槽位>）：按记录的置位与定义方式决定
        //显示哪些点，轴系是否有效都画；未置位的槽位撤标记，显隐随记录 visible。
        //只给当前编辑的记录画——标记是"选中反馈"，同屏只亮一个坐标系的点
        void updatePointMarkers(const CoordRecord& rec);
        //撤去当前编辑坐标系的定义点标记（换编辑对象/退出编辑/面板隐藏时调）
        void releasePointMarkers();
        void removeCoordinateSymbol(int id);     // 轴符号+定义点标记一并撤除
        void removePointMarkers(int id);
        static QString symbolKeyOf(int id);
        //点行 → 定义点槽位（0 原点/1 轴正向点/2 平面点）
        int pointSlotOf(const PointRow* row) const;

        //语言内文案（中/英）取值辅助
        static QString axLetter(int axisIdx);
        QString pickButtonLabel(bool armed) const;

    private slots:
        void slot_onTypeChanged(int index);
        void slot_onDefineChanged(const QString& text);
        void slot_onMainAxisChanged(const QString& text);
        void slot_onPlaneChoiceChanged(const QString& text);
        void slot_onSecondAxisChanged(const QString& text);
        void slot_onNameTextChanged(const QString& text);
        //名称提交（回车）：查重后会话记录改名并广播树重建
        void slot_commitName();
        void slot_changeLanguage(int language);
        //视口拾取落点（PostSelectionCalculator::signals_FinishPick；预览态不消费）
        void slot_finishPick(mxr::FinishPickInfo info);

    protected:
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;

    private:
        QVBoxLayout* _mainLayout = nullptr;

        /* ===== 会话级记录（界面操作数据载体，真实数据格式后续立项） ===== */
        QList<CoordRecord> _records;                        // 用户坐标系记录（id 升序）
        int _nextCoordId = 1;                               // 记录 id 发号器
        int _curCoordId = -1;                               // 当前编辑记录 id（编辑全局时为 -1，未编辑也是 -1，以 isEditing 区分）

        //新建草稿标记（复用守卫用）：_isNewDraft=当前对象由 newCoordinatePanel 新建；
        //_draftTouched=创建归一化之后用户改过输入。未编辑草稿重复点击创建入口时
        //复用同一记录，不再连建多个"坐标系N"
        bool _isNewDraft = false;
        bool _draftTouched = false;

        /* ===== 基本信息 ===== */
        FoldSection* _foldBasic = nullptr;
        PanelLabel* _nameLabel = nullptr;
        QLineEdit* _nameEdit = nullptr;
        QLabel* _nameErrorLabel = nullptr;                     // 名称校验错误行（空名红框，按需插拔）
        PanelLabel* _typeLabel = nullptr;
        MxFunctions::mCheckComboBox* _comboType = nullptr;     // 类型(直角/柱/球)
        PanelLabel* _defineLabel = nullptr;
        MxFunctions::mChoiceGroup* _defineChoice = nullptr;    // 定义方式(三点/基准轴)
        QCheckBox* _quickCreate = nullptr;                     // 快速创建(勾选:拾取即应用)
        QWidget* _quickRow = nullptr;                          // 快速创建跨列行(缩进与定义方式对齐)

        /* ===== 位置与方向 ===== */
        FoldSection* _foldPos = nullptr;
        PanelLabel* _mainAxisLabel = nullptr;
        MxFunctions::mChoiceGroup* _mainAxisChoice = nullptr;  // 坐标系主轴(X轴/Y轴/Z轴，仅直角显示)
        PanelLabel* _secondAxisLabel = nullptr;
        MxFunctions::mChoiceGroup* _secondAxisChoice = nullptr;// 第二个轴(选项随主轴联动，直角+基准轴显示)
        PanelLabel* _planeLabel = nullptr;
        MxFunctions::mChoiceGroup* _planeChoice = nullptr;     // 参考平面(XOY/XOZ，直角+三点显示)
        PointRow _originRow;                                   // 原点
        PointRow _pt1Row;                                      // 轴正向点(标题随类型联动)
        PointRow _pt2Row;                                      // 平面点(标题随类型联动)
        DirRow _dir1Row;                                       // 主轴方向(标题随类型联动)
        DirRow _dir2Row;                                       // 第二轴方向(标题随类型联动)
        QLabel* _sphereNoteLabel = nullptr;                    // 球坐标 θ/φ 说明行(仅球显示)

        /* ===== 面板内 UI 状态 ===== */
        int _curTypeIdx = 0;                                   // 当前类型 0直角/1柱/2球
        int _mainIndex = 0;                                    // 主轴索引
        int _dirIndex = 0;                                     // 参考平面/第二轴共用方向索引
        quint8 _pointSet = 0;                                  // 定义点置位（CoordRecord::pointSet 同口径）
        bool _restoringInputs = false;                         // 程序化回填守卫（restoreTypeDraft/fillInputsFromRecord 期阻断 markDraftTouched 写记录）
        QMap<int, TypeDraft> _typeDrafts;                      // per-type 草稿
        QVector<QVector3D> _methodThreePoints;                 // 三点方式缓存(定义方式切换用)
        quint8 _methodThreePointsSet = 0;                      // 三点方式缓存的定义点置位
        QVector3D _methodBasisXLine, _methodBasisYLine;        // 基准轴方式缓存
        int _methodBasisDir1 = 0, _methodBasisDir2 = 0;
        bool _methodBasisRev1 = false, _methodBasisRev2 = false;
        bool _methodBasisValid = false;

        /* ===== P2 视口上下文（拾取/轴符号渲染） ===== */
        QPointer<mxr::REBUILD_PostRend> _postRend;             // 当前后处理渲染器（视口切换自动置空）
        bool _isCurrStateValid = false;                        // 当前后处理视口上下文有效
        QMetaObject::Connection _pickConn;                     // FinishPick 连接（hideEvent 断开）
        bool _pickActiveBroadcast = false;                     // 武装广播上升沿标记（防重复 activePickSig）
        QPointer<mxr::REBUILD_PostRend> _pickSessionRend;      // 拾取会话所在的渲染器（换渲染器=换视口，会话作废）
        bool _pickSessionOwnsContainer = false;                // 拾取会话期内共享选中容器归本面板（不清）；会话结束撤高亮并复位
    };
}
