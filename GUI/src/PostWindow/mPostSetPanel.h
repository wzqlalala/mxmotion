#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")
#include "mpostwindow_global.h"
#include <QDialog>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QTableWidget>
#include <QPointer>

#include "mPanelBase.h"
#include "PickCommonFunction.h"

class QCheckBox;
class QHideEvent;

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MechMainWindow { }
using namespace MechMainWindow;

namespace PostWindow
{
    class mPostPickWidgetController;
}



namespace PostWindow
{
    /*
    * 后处理集合面板：界面/交互对齐前处理集合面板（Mech 版 mSetPanel）——
    * 集合定义（名称/集合类型只读/拾取对象）+ 集合数据（成员表格 序号/ID/面号|边编号
    * + 全选/已选计数/删除）+ 底部（清空/确定）。
    * 拾取对象行为云图同款 mPost 拾取条（mPostGeneralPickUp::createPickWidget，
    * 内建激活/停止、详情弹窗逐项删、清空钮）+ 保留"自动添加/添加"两步流程：
    * 拾取条数据=暂存缓冲，自动添加开=拾取即并入成员，关=点"添加"并入差集。
    * 数据走后处理链路：成员实时写入 mPostDataBase 集合哈希并刷新模型树（会话级，
    * 不写回 mxdb），树右键显隐沿用既有集合分类节点。
    * 类型（与模型页"集合"组按钮序一致）：0部件集/1节点集/2单元边集/3单元面集/4单元集
    */
    class MPOSTWINDOW_EXPORT mPostSetPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        /** 默认构造函数 */
        mPostSetPanel(QWidget* parent = Q_NULLPTR);

        /** 析构函数 */
        ~mPostSetPanel();

        /** 新建集合面板（setType 与模型页按钮序一致：0部件集/1节点集/2单元边集/3单元面集/4单元集；
            自动命名并立即在库内建集（空集）刷新模型树——对齐前处理"立即创建上树"语义） */
        void newSetPanel(int caseid, int setType = -1);

        //编辑已有集合（从树上集合子节点进入；typeName 为类型中文，name 为集合名）
        void editSet(const QString& name, const QString& typeName);

        //按名编辑：库内五张哈希自动判型（树单击集合子节点入口；未找到提示并保持面板现状）
        void editSetByName(const QString& name);

        //树重命名/删除集合→面板同步（hub 转发）：改名跟随新名；被删则同型重开新集
        void onSetRenamed(const QString& oldName, const QString& newName);
        void onSetsDeleted(const QStringList& names);

        //兼容旧挂载链（slot_updatePostSetTree→hub editSet(viewname)）：按视口重定位上下文
        void setCurViewName(const QString& viewName);

        //当前集合类型中文名（未开始编辑返回空）
        QString currentSetType() const { return _typeName; }

        /*
        * 当前集合名（视口上下文恢复 D8 取值接口）：面板正在编辑的集合名；
        * 空=未开始编辑——恢复链据此 editSetByName 回放，空则只挂载
        */
        QString currentSetName() const { return _setName; }

    protected:
        //面板退出（宿主 setMainWidget 隐藏旧面板）：解除拾取武装态
        void hideEvent(QHideEvent* event) override;

    private:
        //成员：主ID + 子号（单元表面集=0基局部面号、单元边集=0基局部边号，其余-1）
        struct MemberEntry { int id = 0; int sub = -1; };

        //——数据辅助——
        void updateContextByViewName(const QString& viewName);      // 根据 viewName 重新定位 _rWidget
        bool isNameTakenInDatabase(const QString& name, const QString& exceptName = QString()) const; // 库内重名检查（exceptName 排除自身）
        //当前成员写入库（name 集合，按类型选哈希）并触发模型树重建；返回是否写入
        bool persistMembersToDatabase(const QString& name, const QString& typeName);
        //拾取数据 → 成员（面集经渲染面ID换算局部面号、边集经节点对反查局部边号；失败计入 unresolved）
        std::vector<std::pair<int, int>> resolveFaceSetMembers(const std::vector<mxr::MeshSelectInfoData>& faceData);
        //面拾取直译的 db 面表回落路径（旧链原路径：V2 出口空手时保行为，探针旧值段）
        std::vector<std::pair<int, int>> resolveFaceSetMembersViaDb(const std::vector<mxr::MeshSelectInfoData>& faceData);
        std::vector<std::pair<int, int>> resolveEdgeSetMembers(const std::vector<mxr::MeshSelectInfoData>& lineData);
        //成员 → 拾取格式数据（高亮回放用：面集局部面号反查渲染面ID，边集局部边号展开节点对）
        std::vector<mxr::MeshSelectInfoData> membersToPickData() const;
        //成员表格/计数/按钮状态刷新；高亮回放（写容器+CLEAR/ADD，回放期间屏蔽容器信号）
        void refreshMemberTable();
        void replayHighlight();
        //拾取区复位（新建/编辑集合共用）：失活拾取条、清拾取缓冲、自动添加复位
        void resetPickArea();
        //拾取条（控制器）数据 -> 成员口径（面集经渲染代理直译；与并入逻辑同源）
        std::vector<MemberEntry> entriesFromControllerData();
        //手动模式"添加"钮状态：拾取缓冲对成员的差集非空才可用，提示"待添加 N 个"
        void refreshAddState();
        //拾取容器数据 -> 成员口径（面/边经换算；拾取条数据换算与此同源）
        std::vector<MemberEntry> resolvePickedEntries(const std::vector<mxr::MeshSelectInfoData>& picked);
        //并入成员（按 主ID+子号 去重）；返回是否发生变化
        bool mergePendingIntoMembers(const std::vector<MemberEntry>& entries);
        //集合名 -> 类型中文（在库内五张哈希中查找）
        QString setTypeNameInDatabase(const QString& name) const;

    private slots:
        //名称提交（重命名：库内 key 迁移 + 刷树，重名拒绝回退）
        void slot_commitName();
        //成员表格选择变化：已选/共 计数与全选/删除按钮状态
        void slot_memberSelectionChanged();
        void slot_selectAllMembers();
        //删除选中成员（仅移出集合）
        void slot_removeMembers();
        //拾取条激活/失活（云图同款收口）：激活=校验上下文+设拾取过滤器；失活=清过滤器+恢复工具栏
        void slot_pickActiveChanged(bool active);
        //拾取条数据变化（拾取/详情弹窗删除/清空都会触发）：自动添加开=并入成员；关=刷添加钮状态
        void slot_pickDataChanged();
        //自动添加切换：开启时把拾取条当前数据立即并入
        void slot_autoAddToggled(bool checked);
        //添加（手动模式）：把拾取条数据中尚未入表的对象并入成员
        void slot_addMembers();

    private:
        QPointer<mxr::REBUILD_PostRend> _rWidget = nullptr;         // 后处理渲染视口

        QString _typeName;                  // 当前集合类型中文（部件集/节点集/单元边集/单元面集/单元集）
        QString _setName;                   // 当前集合名（空=未开始编辑）
        bool _replaying = false;            // 高亮回放中（屏蔽容器信号，防自触发回环）
        bool _autoAdd = false;              // 自动添加（原型 collection-auto-add）：拾取即入表，否则暂存待添加
        bool _resettingPickArea = false;    // 拾取区复位中（屏蔽复位期 dataChanged 回写脏上下文）

        std::vector<MemberEntry> _members;

        //——界面——
        QVBoxLayout* _mainLayout;
        FoldSection* _defineFold = nullptr;     // 集合定义
        FoldSection* _dataFold = nullptr;       // 集合数据

        QLabel* _labelName = nullptr;
        QLineEdit* _lineEditName = nullptr;     // 名称（editingFinished 提交重命名）
        QLabel* _hintLabel = nullptr;
        QLineEdit* _labelType = nullptr;        // 集合类型（置灰只读，原型不可修改）
        QLabel* _labelPick = nullptr;

        //拾取对象=云图同款 mPost 拾取条（mPostGeneralPickUp::createPickWidget）：
        //点击条体激活/停止拾取、详情弹窗（分组+逐项删）、清空钮内建；激活时按当前
        //集合类型发工具栏白名单与视口过滤器；下方"自动添加"复选 + "添加"按钮行保留
        mPostPickWidgetController* _pickController = nullptr;   // 拾取条（parent=this）
        QCheckBox* _autoAddCheck = nullptr;     // 自动添加
        QPushButton* _addBtn = nullptr;         // 添加（把拾取缓冲差集并入成员）

        QTableWidget* _tableMembers = nullptr;  // 成员表格（序号/ID/面号|边编号；空态行提示随模式）
        QWidget* _widgetMemberFooter = nullptr;
        QPushButton* _btnSelectAllMembers = nullptr;  // 全选/取消
        QLabel* _labelMemberCount = nullptr;          // 已选 N / 共 M
        QPushButton* _btnRemoveMembers = nullptr;     // 删除
    };
}
