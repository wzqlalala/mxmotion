#include <mGeoManager.h>
#include "mPostMeasureTool.h"
#include "mColorButton.h"
#include "mPanelTable.h"
#include "mGroupBox.h"
#include "mCommonFunctions.h"
#include "mPostDataManager.h"
#include "mPostGUIData.h"
#include "mPost3DResult.h"      //P2-2 审计修复：云图面板实时播放态查询（isRealtimeAnimPlaying）
#include "mPostInfoHub.h"                //P2-2 审计修复：录制簿记聚合（isRecordingActive）/云图面板入口
#include "mViewportModelManager.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
// S5 门面直接替换：会话头已删除（REBUILD_PostRenderSession 转私有宿主）——
// 值类型经 mxr/view/REBUILD_PostRender.h（内含 REBUILD_PostRenderTypes.h）带入
#include "mxr/view/CCSMRendWidget.h"
#include "mViewportModel.h"
#include "mAppConfiguration.h"
#include "mPlotView.h"
#include "mxr/basic/Camera.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mMechGlobalSignals.h"
#include "mGlobalSignals.h"
// P4-b 稳定组 T2（2026-11-14）：测量工具的 27 个后处理数据读点从旧数据结构
//（mPostDataBase 直访）换源到查询接口 q（postbridge::PostCorpusQuery）。
// q 按面板持有的 db 句柄经 findPostCorpusQuery 领取，全程只读；每处换源点旁
// 挂一行影子探针 PANEL_PROBE 比对新旧值（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "mPostCorpusUiHelpers.h"    // qRegisteredResultVarName（G1 登记态读侧）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（值/节点/部件/帧四族）
#include "mPostPathSolver.h"             // FR-23 节点路径：topo 最短路径求解器（原样复用）
#include "mPostGeneralPickUp.h"          // FR-32 拾取区：后处理通用拾取条工厂（云图面板同款）
#include <optional>                      // FR-23：ValueView 非默认构造，optional 承载

#include "mFramelessMessageBox.h"
#include <QMessageBox>
#include <QDebug>
#include <QTimer>
#include <QComboBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QCheckBox>
#include <QRadioButton>
#include <QButtonGroup>	//FR-35：角度单位 radio 对互斥（mkSegGroup 分段后异父）
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionHeader>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QShortcut>
#include <QToolTip>
#include <QDialog>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QCollator>
#include <QScreen>
#include <QGuiApplication>
#include <QtMath>

#include <cmath>
#include <limits>
#include <algorithm>
#include <functional>

#ifdef _WIN32
//V2 D5 弹窗 DWM 直角（坑 30）用 kernel32/dwmapi 最小面：免 windows.h 全量包含
//（本 TU 头链含 using namespace std 头，rpcndr.h 的 ::byte 与 C++17 std::byte
//二义连锁污染后文解析——gui_check 实证）。extern "C" 须全局作用域（C2598）
struct MxHwndTag { int unused; };
struct MxHModTag { int unused; };
extern "C" __declspec(dllimport) MxHModTag* __stdcall GetModuleHandleW(const wchar_t* lpModuleName);
extern "C" __declspec(dllimport) void* __stdcall GetProcAddress(MxHModTag* hModule, const char* lpProcName);
#endif

using namespace MechPreData;
using namespace PostData;
using namespace PostCommon;
namespace PostWindow
{
    namespace
    {
        //“通用结构软件界面UI设计规则”标准档令牌（--std-*，与截面力面板同源）
        const char* kText       = "#424B57";	//正文 --std-text
        const char* kMuted      = "#788391";	//辅助文字 --std-muted
        const char* kLabel      = "#5C6674";	//表头/字段标签 --std-label
        const char* kDisabled   = "#A6AFBB";	//禁用文字 --std-disabled
        const char* kCtrlBorder = "#DCE2E9";	//控件描边 --std-border
        const char* kHeadBg     = "#F5F7FA";	//分区标题底色 --std-panel-color
        const char* kPrimary    = "#1890FF";	//主蓝（选中/焦点/显隐指示） --std-primary
        const char* kSelBg      = "#E8F3FF";	//选中底色 --std-selected
        const char* kSelText    = "#1385F6";	//选中文字（P20 批3：改 V1.3 selectedText
                                                //值，替换旧 #176BA6——编辑行名称格前景同源）
        const char* kHoverBg    = "#F0F7FF";	//悬停底色 --std-hover
        const char* kDanger     = "#BF3434";	//删除红 --std-error

        // ===== P4-b T2 换源辅助（生产路径用） =====
        // q 的位移是 double 三元组（MxPostStruct::Vec3），测量面板内部一律
        // QVector3D（float 分量）。旧链 db 的位移哈希本来就是 QVector3D 存储
        //（桥投影写入 db 时已折过一次 float），这里按同口径折 float，两边数值
        // 同源、同精度，不引入新的舍入差。
        QVector3D toQVector3D(const MxPostStruct::Vec3& v)
        {
            return QVector3D(static_cast<float>(v.x), static_cast<float>(v.y),
                             static_cast<float>(v.z));
        }


        //标准档尺寸令牌：控件 26 / 表头 26 / 管理表格行 26 / 筛选 88 / 标签列 84 /
        //行距 6 / 列距 8 / 圆角 2 / 勾选 13 / 箭头槽 12
        const int kControl = 26;			//--std-control
        //管理表格行外高=control 26（规则文档 2.2.5 M2：表头与数据行外高为 control 含边框；
        //“可编辑数据行=control+4=30”适用于可编辑数据表，管理/列表表格不适用）
        const int kFilterW = 88;			//管理筛选宽 --std-manager-filter-width
        const int kLabelW = 84;				//弹窗标签列宽 --std-label-width
        const int kPopupHeadH = 28;			//弹窗标题栏高（原型标题条实测 28：×钮 y3 h24）

        //幅值文案（标签详情摘要用）
        const char* kMagnitudeCn[] = { "无", "X+Y+Z", "X+Y", "X+Z", "Y+Z", "X", "Y", "Z" };
        const char* kMagnitudeEn[] = { "None", "X+Y+Z", "X+Y", "X+Z", "Y+Z", "X", "Y", "Z" };

        //N1+R3-6（批2）辅助：resolvedIn 语言无关化（Q5 占位单选：仅"全局坐标系/
        //Global Coord Sys"一项）——快照按索引键存、渲染按当前语言出，跨语言
        //比较/回填不再依赖具体语种文本
        QString resolvedInSnapshotKey(const QString& resolvedIn)
        {
            if (resolvedIn.isEmpty())
                return QLatin1String("-1");	//未指定
            if (resolvedIn == QString::fromUtf8("全局坐标系")
                || resolvedIn == QLatin1String("Global Coord Sys"))
                return QLatin1String("0");	//唯一占位选项（索引键）
            return resolvedIn;	//历史未知文本原样兜底（不丢信息）
        }

        QString resolvedInDisplay(const QString& stored, int lang)
        {
            if (stored == QString::fromUtf8("全局坐标系")
                || stored == QLatin1String("Global Coord Sys"))
                return lang == 0 ? QString::fromUtf8("全局坐标系")
                    : QString("Global Coord Sys");
            return stored;	//空串/未知文本原样（空串由调用方出"未指定"）
        }

        //主操作蓝按钮（创建/绘制）：蓝底白字，悬停深蓝，禁用灰（--std-action/-hover）
        //P19（批3）：圆角随 V1.3 固定 4px（原 2px）
        const char* kPrimaryBtnQss =
            "QPushButton{background:#1677C8;border:1px solid #1677C8;color:#FFFFFF;border-radius:4px;}"
            "QPushButton:hover{background:#1267B0;border:1px solid #1267B0;}"
            "QPushButton:disabled{background:#F5F7FA;border:1px solid #DCE2E9;color:#A6AFBB;}";

        //分段选择格（V1.3 渲染真值 2026-11-19 live proto --eval 实测 .measurement-pair/
        //.mirror-planes：两/三等分段 repeat(n,1fr)（291/3 段各 145.5），每段自带
        //1px #DCE2E9 边框、末段 border-left:0 共缝、外露端 4px 圆角（--std-radius），
        //选中段整段 #E8F3FF 底（radio 段字色 #1890FF、checkbox 段字色 #1385F6——
        //.cae-ui .mirror-plane:has(:checked)→primary 与 ui-standard-post checkbox
        //→selectedText 两条规则的级联结果），内容（勾选框 13 + gap 4 + 文字）在段内
        //水平居中（justify-content:center），悬停段 #F0F7FF 底（.mirror-plane:hover）。
        //S6 第 4 轮重构（用户走查"外框四角断开"）：旧实现按段拆成多个 QWidget 各画
        //各的边框+共缝，Qt 下独立控件接缝/四角像素级对不齐 → 外框断开。现改单容器
        //SegFrame 自画整框（连续圆角外框+段间 1px 分隔线与原型共缝渲染逐像素同构、
        //四角数学必然连接），段 QWidget 退为透明悬停探测件，勾选控件居中放置于段内
        //（Qt 原生按钮内容恒左置、QSS 无 content 居中属性——坑 58 治本）；等分由段
        //容器水平 Ignored 尺寸策略+等 stretch 保证（sizeHint 驱动会随文字长短偏分）。
        //注意坑 57：以下 QSS 一律不声明 font-family，勾选控件字号保持 setFont 继承 12px
        const char* kSegRadioQss =
            "QRadioButton{border:0;background:transparent;color:#303313;}"
            "QRadioButton:checked{color:#1890FF;}"
            "QRadioButton:disabled{color:#A6AFBB;}";
        const char* kSegCheckQss =
            "QCheckBox{border:0;background:transparent;color:#303313;}"
            "QCheckBox:checked{color:#1385F6;}"
            "QCheckBox:disabled{color:#A6AFBB;}";

        //「测量数据」下拉定义（前 11 项对齐原型 measurementData 选项序；随后 2 项为
        //引擎既有能力的实现增补（体积/面积），末 1 项单元云图为 FR-33 实现增补——
        //下拉**末尾追加**，不插中部：states.json 调试配方 slot_debugSelectType 按下标
        //选型，末尾追加保既有类型下标全不变。calc 计算分支：0两点距离/1增量距离/
        //2位置/3相对位移/4相对角度/5夹角/6增量角度/7圆半径/8节点云图/9节点路径/
        //10最小距离 = 节点位置原语求值；11体积/12面积 = 引擎按拾取对象（网格单元/
        //几何体、面）计算；13单元云图 = FR-33 单元型结果跟踪（calc 码与 typeIndex 解耦））
        struct MeasureDataDef
        {
            const char* cn;
            const char* en;
            int calc;	//计算分支（见 nodesForCalc）
            int nodes;	//所需最少节点数
        };
        const MeasureDataDef kMeasureDataDefs[] =
        {
            { "两点距离",	"Distance",				 0, 2 },
            { "增量距离",	"Delta Distance",		 1, 2 },
            { "位置",		"Position",				 2, 1 },
            { "相对位移",	"Rel. Displacement",	 3, 2 },
            { "相对角度",	"Rel. Angle",			 4, 2 },
            { "夹角",		"Angle",				 5, 3 },
            { "增量角度",	"Delta Angle",			 6, 3 },
            { "圆半径",		"Circle Radius",		 7, 3 },
            { "节点云图",	"Nodal Contour",		 8, 1 },
            { "节点路径",	"Node Path",			 9, 2 },
            { "最小距离",	"Minimum Distance",		10, 2 },
            { "体积",		"Volume",				11, 1 },
            { "面积",		"Area",					12, 1 },
            { "单元云图",	"Element Contour",		13, 1 },	//FR-33：单元型结果（varType==1）测量跟踪，节点云图对偶；ids[0] 语义=单元真实号；位置调整（20261120）：由节点云图后下标 9 移至末尾追加，calc 13 不变，既有类型下标恢复原型序
        };
        const int kMeasureDataCount = sizeof(kMeasureDataDefs) / sizeof(kMeasureDataDefs[0]);
        const int kDefaultMeasureData = 0;	//设计默认"两点距离"（原型 measurementData 首选项）

        //三点外接圆半径（圆半径测量：三点确定外接圆，海伦公式面积 + a*b*c/4Δ）
        double circumRadius3D(const QVector3D& a, const QVector3D& b, const QVector3D& c)
        {
            const double la = (b - c).length();
            const double lb = (a - c).length();
            const double lc = (a - b).length();
            const double s = (la + lb + lc) / 2.0;
            const double area2 = s * (s - la) * (s - lb) * (s - lc);
            if (area2 <= 0.0)
                return 0.0;
            return la * lb * lc / (4.0 * std::sqrt(area2));
        }

        //FR-25 圆弧折线段数（三点定面参数化闭合圆弧；7.5°/段，36~72 可调区间取中）
        constexpr int kCircleArcSegments = 48;

        //FR-27 E2 夹角/增量角度顶点弧线段数（叉积定面参数化弧；≥36 段裁定口径，
        //满 180° 弧 5°/段）
        constexpr int kAngleArcSegments = 36;

        //FR-25 三点外接圆圆心（3D 解析解，11-圆半径测量-技术方案 §3.1）：
        //e1=b−a、e2=c−a、n=e1×e2，O = a + ((|e1|²e2 − |e2|²e1) × n) / (2|n|²)。
        //返回 false=三点共线/重合（sin²夹角≤1e-12 相对判据，防除零且量纲无关）
        bool circumCenter3D(const QVector3D& a, const QVector3D& b, const QVector3D& c,
            QVector3D& out)
        {
            const QVector3D e1 = b - a;
            const QVector3D e2 = c - a;
            const QVector3D n = QVector3D::crossProduct(e1, e2);
            const double e1s = double(e1.x()) * e1.x() + double(e1.y()) * e1.y()
                + double(e1.z()) * e1.z();
            const double e2s = double(e2.x()) * e2.x() + double(e2.y()) * e2.y()
                + double(e2.z()) * e2.z();
            const double ns = double(n.x()) * n.x() + double(n.y()) * n.y()
                + double(n.z()) * n.z();
            if (e1s <= 0.0 || e2s <= 0.0 || ns <= 1e-12 * e1s * e2s)
                return false;
            const QVector3D off = QVector3D::crossProduct(
                e2 * float(e1s) - e1 * float(e2s), n);
            out = a + off * float(1.0 / (2.0 * ns));
            return true;
        }

        //FR-25 圆半径四元组 {半径, 圆心X, 圆心Y, 圆心Z}（真实位移空间）：
        //半径=circumRadius3D（退化 0 口径不动，主值/曲线/详情零回归）；圆心三项
        //退化（三点共线/重合）=NaN，只进标注新消费行（行省略，B-5）。
        //创建帧（buildRecordFromInput case 7）与随帧（computeRawValuesForFrame
        //case 7）两处改调本构件——创建/随帧严格同源（FR-04）
        QVector<double> circleCircumRaw(const QVector<QVector3D>& c)
        {
            const double r = circumRadius3D(c[0], c[1], c[2]);
            QVector3D o;
            if (circumCenter3D(c[0], c[1], c[2], o))
                return { r, double(o.x()), double(o.y()), double(o.z()) };
            const double nan = std::numeric_limits<double>::quiet_NaN();
            return { r, nan, nan, nan };
        }

        //向量分量取值（yIdx：0X/1Y/2Z/3合量=模）
        double compValue(const QVector3D& v, int yIdx)
        {
            switch (yIdx)
            {
            case 0: return v.x();
            case 1: return v.y();
            case 2: return v.z();
            }
            return v.length();
        }

        double angleBetweenVectors(const QVector3D& a, const QVector3D& b)
        {
            const double la = a.length(), lb = b.length();
            if (la <= 0.0 || lb <= 0.0)
                return 0.0;
            double c = QVector3D::dotProduct(a, b) / (la * lb);
            c = qBound(-1.0, c, 1.0);
            return qRadiansToDegrees(std::acos(c));
        }

        //FR-24 相对角度（calc 4）四元组 {真实角, 投影角X, 投影角Y, 投影角Z}（度；
        //10-相对角度测量-技术方案 §3.1 单一同源构件，创建帧/随帧两处改调此构件
        //保 FR-04"创建/随帧严格同源"）：a/b=两节点相对首帧的位移增量向量
        //（c0u 退化契约与 calcValue 逐字一致）。真实角=现状引擎主值口径
        //（angleBetweenVectors，零向量退化给 0——主值/tooltip/详情/曲线零回归）；
        //投影角=同一对向量向 e∈{X,Y,Z} 为法向的坐标面（YZ/XZ/XY）投影后的夹角
        //（与原型复选悬停"投影到XX平面"逐字对应），位移增量零向量或投影模长
        //≤1e-12（增量平行法向轴）时无定义，以 NaN 占位——消费侧行省略（B-5），
        //NaN 只进标注新消费行，既有 rawValues.value(0..2) 读者向后安全
        QVector<double> relativeAngleRaw(const QVector<QVector3D>& c, const QVector<QVector3D>& c0)
        {
            const QVector<QVector3D>& c0u = c0.size() >= c.size() ? c0 : c;
            const QVector3D a = c[0] - c0u[0];
            const QVector3D b = c[1] - c0u[1];
            auto projAngle = [&a, &b](const QVector3D& e) {
                const QVector3D ap = a - QVector3D::dotProduct(a, e) * e;
                const QVector3D bp = b - QVector3D::dotProduct(b, e) * e;
                if (a.length() <= 1e-12 || b.length() <= 1e-12
                    || ap.length() <= 1e-12 || bp.length() <= 1e-12)
                    return std::numeric_limits<double>::quiet_NaN();
                return angleBetweenVectors(ap, bp);
            };
            const QVector3D axes[3] = { QVector3D(1.0f, 0.0f, 0.0f),
                                        QVector3D(0.0f, 1.0f, 0.0f),
                                        QVector3D(0.0f, 0.0f, 1.0f) };
            return { angleBetweenVectors(a, b),
                     projAngle(axes[0]), projAngle(axes[1]), projAngle(axes[2]) };
        }

        double polyLineLength(const QVector<QVector3D>& c)
        {
            double len = 0.0;
            for (int i = 1; i < c.size(); ++i)
                len += (c[i] - c[i - 1]).length();
            return len;
        }

        //各计算分支取值：c=当前帧位置（拾取序） c0=首帧位置（相对位移/相对角度
        //基准，缺失时退化为当前值） yIdx：0X/1Y/2Z/3合量（仅两点距离/位置/相对
        //位移向量类分支生效，标量类忽略） cPrev=上一时间步位置（FR-27 D1-1/③：
        //增量距离/增量角度逐时间步增量基准——帧序相邻；缺失（首帧/帧不在活跃
        //帧表）时退化为当前值=增量 0）。三通道（创建/随帧/曲线）严格同源（FR-04）
        double calcValue(int calc, const QVector<QVector3D>& c, const QVector<QVector3D>& c0,
            int yIdx, const QVector<QVector3D>& cPrev = QVector<QVector3D>())
        {
            const QVector<QVector3D>& c0u = c0.size() >= c.size() ? c0 : c;
            const QVector<QVector3D>& cPu = cPrev.size() >= c.size() ? cPrev : c;
            switch (calc)
            {
            case 0: { QVector3D v = c[1] - c[0]; return compValue(v, yIdx); }                   // 两点距离
            case 1: return (c[1] - c[0]).length() - (cPu[1] - cPu[0]).length();                 // 增量距离（FR-27 D1-1：逐时间步增量 d(t)−d(t−Δt)（HyperView incremental 语义，帧序相邻）；无上一步退化 0）
            case 2: return compValue(c[0], yIdx);                                               // 位置
            case 3: { QVector3D d = (c[0] - c0u[0]) - (c[1] - c0u[1]); return compValue(d, yIdx); } // 相对位移
            case 4: { QVector3D a = c[0] - c0u[0], b = c[1] - c0u[1];                           // 相对角度
                      return angleBetweenVectors(a, b); }
            case 5: return angleBetweenVectors(c[0] - c[1], c[2] - c[1]);                       // 夹角（第2拾取为角点）
            case 6: return angleBetweenVectors(c[0] - c[1], c[2] - c[1])                        // 增量角度（FR-27③：逐时间步增量=当前角−上一步角；无上一步退化 0）
                    - angleBetweenVectors(cPu[0] - cPu[1], cPu[2] - cPu[1]);
            case 7: return circumRadius3D(c[0], c[1], c[2]);                                    // 圆半径
            case 8: return 0.0;   // 节点云图：由 plotRecords 按激活云图变量逐帧取值（P0），不走位置原语
            case 13: return 0.0;  // 单元云图（FR-33）：同上对偶——由 plotRecords 按激活云图变量逐帧取单元值，不走位置原语
            case 9: return polyLineLength(c);                                                   // 节点路径（折线总长）
            case 10:                                                                            // 最小距离（FR-27 D1-2：两两最近点对——i<j 全对欧氏距离取最小；2 节点时与旧"基准→各对比点"值逐位一致零回归）
            {
                double best = -1.0;
                for (int i = 0; i < static_cast<int>(c.size()); ++i)
                {
                    for (int j = i + 1; j < static_cast<int>(c.size()); ++j)
                    {
                        const double d = (c[j] - c[i]).length();
                        if (best < 0.0 || d < best)
                            best = d;
                    }
                }
                return best < 0.0 ? 0.0 : best;
            }
            }
            return 0.0;
        }

	//计算分支所需最少节点数
	int nodesForCalc(int calc)
	{
		switch (calc)
		{
		case 2: case 8: case 13: return 1;	//13 单元云图（FR-33）：单单元拾取（PickMeshElement 域）
		case 5: case 6: case 7: return 3;
		case 11: case 12: return 1;		//体积/面积：1 个拾取对象（单元/几何体/面）
		}
		return 2;
	}

	//向量类计算分支：纵轴分量 X/Y/Z 对其有意义（其余标量类纵轴仅"结果"，
	//需求 V1.1 §5：不把标量结果强行当作 X、Y、Z 分量）
	bool calcHasComponents(int calc)
	{
		//X3（第2轮R1'）：1 增量距离移出——标量口径（间距差 d(t)−d(t0)），求值
		//case1 本就忽略 yIdx，纵轴分量对其无意义（曲线纵轴对其只给"结果"）
		return calc == 0 || calc == 2 || calc == 3;
	}

	// ===== FR-23 节点路径测量（09-技术方案 §1.2/G1）：q 门面拓扑建图薄壳 =====

	//大路径逐节点标注降级阈值（09 §3.3）：N>500 时首/中/末 3 节点保留完整标注
	//（ID+距离+值三行），其余节点仅裸 ID——防文本墙。评审可调。
	const int kPathLabelNodeLimit = 500;

	//FR-30 平行边表打包键（与 PathSolver::addEdge 同款 (min,max) 规范化 int64：
	//键域=连续节点号，与入图/求解域对齐）
	qint64 packMeasureEdgeKey(int cidA, int cidB)
	{
		int lo = cidA;
		int hi = cidB;
		if (lo > hi)
			std::swap(lo, hi);
		return (static_cast<qint64>(lo) << 32) | static_cast<quint32>(hi);
	}

	//单元棱边模板入图（连续号域，与 PathSolver 域对齐）：按 V2CellType 套棱边对。
	//面型按环序；体型按"底/顶环+竖棱"序；二次型中点边按标准编号拆段
	//（段(a,b)中点 mid → a→mid→b 两段）。行节点数不足模板宽度（退化短行）或
	//未知/无档案类型（Invalid/Vertex/网格不可达的二次金字塔/楔）→ 回退单元内
	//全点两两连边：过连接仅使路径可能穿单元对角面，仍守"网格相邻"语义，长度
	//略偏短——known-diff 登记（09 §1.2-2）。
	//FR-30：edgeOwners 非空时同步记"边→属主单元"平行边表（键=packMeasureEdgeKey，
	//值=属主单元真实号；同棱多属主按建图序首个 insert 生效=首见属主——部件序×
	//单元行序确定性，内部共享棱段值取首见属主为 known-diff 登记口径）。PathSolver
	//零改动（09 §1.1 裁定：接口破坏面大，属主经平行表旁路携带）
	void addElementEdges(postbridge::V2CellType type, const std::vector<int>& nodes,
		PathSolver& solver, QHash<qint64, int>* edgeOwners = nullptr, int ownerRid = -1)
	{
		const int n = static_cast<int>(nodes.size());
		auto edge = [&nodes, &solver, edgeOwners, ownerRid](int a, int b) {
			solver.addEdge(nodes[a], nodes[b]);
			if (edgeOwners && a >= 0 && b >= 0 && a != b)
			{
				const qint64 key = packMeasureEdgeKey(nodes[a], nodes[b]);
				if (!edgeOwners->contains(key))	//首见属主：已登记的棱不覆盖
					edgeOwners->insert(key, ownerRid);
			}
		};
		//环序棱边：n_i→n_{i+1} 首尾相接（多边形 3/4 边、体单元底/顶环）
		auto ringEdges = [&edge](int count) {
			for (int i = 0; i < count; ++i)
				edge(i, (i + 1) % count);
		};
		//中点边：段 (a,b) 的中点索引 mid，拆 a→mid→b 两段
		auto midEdges = [&edge](int a, int b, int mid) {
			edge(a, mid);
			edge(mid, b);
		};
		switch (type)
		{
		case postbridge::V2CellType::Line:					//Line2/3 截 2：单边
			if (n >= 2) { edge(0, 1); return; }
			break;
		case postbridge::V2CellType::Triangle:				//Tri3：环 3 边
			if (n >= 3) { ringEdges(3); return; }
			break;
		case postbridge::V2CellType::Quad:					//Quad4：环 4 边
			if (n >= 4) { ringEdges(4); return; }
			break;
		case postbridge::V2CellType::QuadraticTriangle:		//Tri6：角点 0-2 环+中点 3=01/4=12/5=20
			if (n >= 6)
			{
				ringEdges(3);
				midEdges(0, 1, 3); midEdges(1, 2, 4); midEdges(2, 0, 5);
				return;
			}
			break;
		case postbridge::V2CellType::QuadraticQuad:			//Quad8：角点 0-3 环+中点 4=01/5=12/6=23/7=30
			if (n >= 8)
			{
				ringEdges(4);
				midEdges(0, 1, 4); midEdges(1, 2, 5); midEdges(2, 3, 6); midEdges(3, 0, 7);
				return;
			}
			break;
		case postbridge::V2CellType::Tetra:					//四面体 4 点全 6 对
			if (n >= 4)
			{
				static const int kTetraPairs[6][2] = { {0,1},{1,2},{2,0},{0,3},{1,3},{2,3} };
				for (int i = 0; i < 6; ++i)
					edge(kTetraPairs[i][0], kTetraPairs[i][1]);
				return;
			}
			break;
		case postbridge::V2CellType::QuadraticTetra:		//Tetra10：角点 6 对+6 中点边
			//（中点 4=01/5=12/6=20/7=03/8=13/9=23）
			if (n >= 10)
			{
				static const int kTetraPairs[6][2] = { {0,1},{1,2},{2,0},{0,3},{1,3},{2,3} };
				for (int i = 0; i < 6; ++i)
					edge(kTetraPairs[i][0], kTetraPairs[i][1]);
				midEdges(0, 1, 4); midEdges(1, 2, 5); midEdges(2, 0, 6);
				midEdges(0, 3, 7); midEdges(1, 3, 8); midEdges(2, 3, 9);
				return;
			}
			break;
		case postbridge::V2CellType::Pyramid:				//金字塔 5 点 8 棱：底环 0-3+顶点 4 四辐条
			if (n >= 5)
			{
				ringEdges(4);
				for (int i = 0; i < 4; ++i)
					edge(i, 4);
				return;
			}
			break;
		case postbridge::V2CellType::Wedge:					//楔形 6 点 9 棱：下三角环+上三角环+三竖棱
			if (n >= 6)
			{
				ringEdges(3);
				for (int i = 0; i < 3; ++i)
				{
					edge(3 + i, 3 + (i + 1) % 3);
					edge(i, 3 + i);
				}
				return;
			}
			break;
		case postbridge::V2CellType::Hexahedron:			//六面体 8 点 12 棱：下环+上环+四竖棱
			if (n >= 8)
			{
				ringEdges(4);
				for (int i = 0; i < 4; ++i)
				{
					edge(4 + i, 4 + (i + 1) % 4);
					edge(i, 4 + i);
				}
				return;
			}
			break;
		case postbridge::V2CellType::QuadraticHexahedron:	//Hexa20：12 角棱+12 中点边
			//（中点 8=01/9=12/10=23/11=30/12=45/13=56/14=67/15=74/
			//  16=04/17=15/18=26/19=37）
			if (n >= 20)
			{
				ringEdges(4);
				for (int i = 0; i < 4; ++i)
				{
					edge(4 + i, 4 + (i + 1) % 4);
					edge(i, 4 + i);
				}
				midEdges(0, 1, 8); midEdges(1, 2, 9); midEdges(2, 3, 10); midEdges(3, 0, 11);
				midEdges(4, 5, 12); midEdges(5, 6, 13); midEdges(6, 7, 14); midEdges(7, 4, 15);
				midEdges(0, 4, 16); midEdges(1, 5, 17); midEdges(2, 6, 18); midEdges(3, 7, 19);
				return;
			}
			break;
		default:											//Invalid/Vertex/QuadraticPyramid/
			break;											//QuadraticWedge：末尾全点回退
		}
		//回退：单元内全点两两连边（known-diff，见函数头注）
		for (int i = 0; i < n; ++i)
			for (int j = i + 1; j < n; ++j)
				edge(i, j);
	}

	//拓扑建图薄壳（09 §1.2）：q 门面 parts(frame)×part(frame,pid).elements() 逐单元
	//提取棱边入图（nodes 本身=连续号，零折号成本）。帧号仅作 parts/elements 入参
	//（拓扑帧无关，取当前帧即可）；不做显隐过滤——测量=记录型语义，路径创建后
	//固定，不随部件显隐重解（09 §6-Q3）。函数局部 solver"点击时建图、用后即释"。
	//FR-30：edgeOwners 非空时同步收集"棱→首见属主单元真实号"平行边表
	void buildMeasureTopoGraph(const std::shared_ptr<postbridge::PostCorpusQuery>& q,
		int frame, PathSolver& solver,
		QHash<qint64, int>* edgeOwners = nullptr)
	{
		if (!q || !q->valid())
			return;
		//reserve 防扩容拷贝（裁定③）：边数按节点数估上界（典型网格 E≈3V..7V，
		//二次中点边至多翻倍——取 8V 宽松提示，仅容量预定不追求精确）
		const int nodeTotal = q->nodeCount();
		if (nodeTotal > 0)
			solver.reserve(static_cast<std::size_t>(nodeTotal) * 8);
		for (int partId : q->parts(frame))
		{
			for (const auto& row : q->part(frame, partId).elements())
				addElementEdges(row.type, row.nodes, solver, edgeOwners, row.rid);
		}
	}

	//FR-30 段→属主单元解析：已解路径 pathRealIds 相邻对折连续号查平行边表，
	//段数=pathRealIds.size()-1，查无属主（回退全对连边"边"非真实棱的极端形态/
	//号域错位）=-1。多属主=首见（建图序，确定性；边界棱唯一属主无歧义）——
	//known-diff 登记"内部共享棱的段值=首见属主，非平均值"
	QVector<int> resolvePathSegmentOwners(const QHash<qint64, int>& edgeOwners,
		const std::shared_ptr<postbridge::PostCorpusQuery>& q,
		const QList<int>& pathRealIds)
	{
		QVector<int> out;
		if (!q || !q->valid() || pathRealIds.size() < 2)
			return out;
		out.resize(pathRealIds.size() - 1);
		out.fill(-1);
		for (int i = 1; i < pathRealIds.size(); ++i)
		{
			const int ca = q->node(pathRealIds.at(i - 1)).continuousId();
			const int cb = q->node(pathRealIds.at(i)).continuousId();
			if (ca < 0 || cb < 0)
				continue;
			const auto it = edgeOwners.constFind(packMeasureEdgeKey(ca, cb));
			if (it != edgeOwners.constEnd())
				out[i - 1] = it.value();
		}
		return out;
	}

	//FR-31 面积引擎原语：一面三角汤（真实节点号，3 个一组=面图元三角形）按
	//frameId 坐标（基准+真实位移，与路径长度/云图值同口径——0.49 双口径的数值侧）
	//逐三角形求向积和。任一节点读失败/汤非 3 倍数长=false（整面按无效跳过，调用
	//方计有效面数；⑥退化口径）。double 累积（float 叉积对小面积欠精度）
	bool faceSoupAreaAtFrame(const std::shared_ptr<postbridge::PostCorpusQuery>& q,
		int frameId, const QList<int>& soup, double& areaOut)
	{
		areaOut = 0.0;
		if (!q || !q->valid() || frameId < 0 || soup.size() < 3 || soup.size() % 3 != 0)
			return false;
		QVector<QVector3D> pts;
		pts.reserve(soup.size());
		for (int rid : soup)
		{
			MxPostStruct::Vec3 pv;
			if (!q->node(rid).position(frameId, pv))
				return false;
			pts.append(QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
				static_cast<float>(pv.z))
				+ toQVector3D(q->node(rid).displacement(frameId)));
		}
		for (int t = 0; t + 2 < pts.size(); t += 3)
		{
			const double e1x = double(pts[t + 1].x()) - pts[t].x();
			const double e1y = double(pts[t + 1].y()) - pts[t].y();
			const double e1z = double(pts[t + 1].z()) - pts[t].z();
			const double e2x = double(pts[t + 2].x()) - pts[t].x();
			const double e2y = double(pts[t + 2].y()) - pts[t].y();
			const double e2z = double(pts[t + 2].z()) - pts[t].z();
			const double cx = e1y * e2z - e1z * e2y;
			const double cy = e1z * e2x - e1x * e2z;
			const double cz = e1x * e2y - e1y * e2x;
			areaOut += 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
		}
		return areaOut > 0.0;
	}

	//FR-31/32 面拾取直译代理：当前帧模型数据子代理（getCellFaceBySurfaceId/
	//getNodeIdsBySurfaceId/getMeshSurfaceByElementId 宿主）。V2 链才有实装，
	//旧数据代理对这些口恒 false（fail-soft，mPostSetPanel 同名助手同款口径）
	mxr::IPostModelRenderDataProxy* currentModelProxy(mxr::REBUILD_PostRend* rend)
	{
		if (rend == nullptr)
			return nullptr;
		auto postRender = rend->getPostRender();
		if (postRender == nullptr)
			return nullptr;
		auto frameProxy = postRender->frameProxy(postRender->currentFrame());
		return frameProxy ? frameProxy->getModelRenderDataProxy() : nullptr;
	}

	//求解两节点 topo 最短路径（FR-23，09 §2.1）：边权坐标访问器=当前帧初始坐标
	//（位置帧无关），maxPaths=maxCount=1（节点路径只需一条最短路径，09 §1.1——
	//maxCount=1 使 DFS 找到第 2 条即剪断，代价≈一次 Dijkstra 对+单路径回溯）。
	//成功：outPathRealIds=解出序列折真实号（路径序含首末）、outLength=参考总长；
	//失败（q 无效/起终点无效/不连通）：false，输出清空。
	bool solveMeasureNodePath(const std::shared_ptr<postbridge::PostCorpusQuery>& q,
		int frame, int startRealId, int endRealId,
		QList<int>& outPathRealIds, double& outLength)
	{
		outPathRealIds.clear();
		outLength = 0.0;
		if (!q || !q->valid() || frame < 0)
			return false;
		const int sCId = q->node(startRealId).continuousId();
		const int tCId = q->node(endRealId).continuousId();
		const int nodeTotal = q->nodeCount();
		if (sCId < 0 || tCId < 0 || nodeTotal <= 0)
			return false;
		auto coordOf = [&q, frame](int cId, double& x, double& y, double& z) {
			const int rid = q->realIdOf(cId);
			MxPostStruct::Vec3 pv;
			if (rid >= 0 && q->node(rid).position(frame, pv))
			{
				x = pv.x;
				y = pv.y;
				z = pv.z;
			}
		};
		PathSolver solver;	//函数局部对象：点击时建图、用后即释（不持模型数据指针）
		buildMeasureTopoGraph(q, frame, solver);
		const auto result = solver.solve(nodeTotal, sCId, tCId, coordOf,
			0.0, /*maxPaths*/1, /*maxCount*/1);
		if (result.status != PathSolveResult::Status::Ok || result.paths.empty())
			return false;
		for (int cId : result.paths.front().nodeCIds)
		{
			const int rid = q->realIdOf(cId);
			if (rid < 0)
				return false;
			outPathRealIds.append(rid);
		}
		outLength = result.shortestLength;
		return outPathRealIds.size() >= 2;
	}

	//幅值分量组合（幅值下拉序：0无/1X+Y+Z/2X+Y/3X+Z/4Y+Z/5X/6Y/7Z）：
	//向量类记录按所选分量组合取幅值
	double magnitudeOverComponents(const QVector3D& v, int mag)
	{
		switch (mag)
		{
		case 1: return v.length();
		case 2: return std::sqrt(v.x() * v.x() + v.y() * v.y());
		case 3: return std::sqrt(v.x() * v.x() + v.z() * v.z());
		case 4: return std::sqrt(v.y() * v.y() + v.z() * v.z());
		case 5: return v.x();
		case 6: return v.y();
		case 7: return v.z();
		}
		return 0.0;
	}

	//幅值组合的标签标注（HyperView 测量标签口径：合量=Mag，分量组合=分量名）
	const char* magnitudeTag(int mag)
	{
		switch (mag)
		{
		case 1: return "Mag";
		case 2: return "XY";
		case 3: return "XZ";
		case 4: return "YZ";
		case 5: return "X";
		case 6: return "Y";
		case 7: return "Z";
		}
		return "";
	}

        //绘图区轴角图标（对齐原型 plot-axis-control 的 16 视Box SVG：X 轴箭头朝右、Y 轴箭头朝上）
        QPixmap axisCornerIcon(bool yAxis, const QColor& color)
        {
            QPixmap pm(32, 32);
            pm.setDevicePixelRatio(2.0);	//16 逻辑像素
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(color, 1.2);
            pen.setCapStyle(Qt::FlatCap);
            pen.setJoinStyle(Qt::MiterJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(2, 2);
            path.lineTo(2, 14);
            path.lineTo(14, 14);
            if (!yAxis)
            {
                //X：M2 2v12h12 m-3-3 3 3-3 2
                path.moveTo(11, 11);
                path.lineTo(14, 14);
                path.lineTo(11, 16);
            }
            else
            {
                //Y：M2 2v12h12 M0 5l2-3 3 3
                path.moveTo(0, 5);
                path.lineTo(2, 2);
                path.lineTo(5, 5);
            }
            p.drawPath(path);
            return pm;
        }

        //排序指示图标（V1.3 原型 JS 实测：viewBox 0 0 12 12 双峰折线 sort-up
        //"M3 4.5 6 1.5 9 4.5" + sort-down "m3 7.5 3 3 3-3"，fill:none、stroke 1.5、
        //round、常态 muted #788391，激活列对应峰 primary #1890FF——原型旧实现画
        //带竖干的箭头（↑↓↕）系误读，S6-R4 按原型同形重绘；坑 59 同形渲染口径。
        //12px 逻辑位图 @2x（表头绘制路径 DPR 感知，S5 实证该路径 @2x 正常）
        QPixmap sortChevronPixmap(int state)	//0未激活 1升 2降
        {
            QPixmap pm(24, 24);
            pm.setDevicePixelRatio(2.0);	//12 逻辑像素
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(QColor(kMuted), 1.5);
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            //峰折线（12px 格内：3..9 水平、峰点 x=6）
            const auto chevron = [&p](double yPeak, bool up) {
                const double yL = up ? yPeak + 3.0 : yPeak - 3.0;
                p.drawPolyline(QPolygonF() << QPointF(3, yL) << QPointF(6, yPeak) << QPointF(9, yL));
            };
            if (state == 1)	//升序：上峰 primary，下峰 muted
            {
                pen.setColor(QColor(kPrimary));
                p.setPen(pen);
                chevron(1.5, true);
                pen.setColor(QColor(kMuted));
                p.setPen(pen);
                chevron(10.5, false);
            }
            else if (state == 2)	//降序：上峰 muted，下峰 primary
            {
                chevron(1.5, true);
                pen.setColor(QColor(kPrimary));
                p.setPen(pen);
                chevron(10.5, false);
            }
            else
            {
                chevron(1.5, true);
                chevron(10.5, false);
            }
            return pm;
        }

        //拾取按钮禁用占位小图标（B-4，S6-R4 按原型口径重制）：SVG 取自原型通用
        //拾取外壳 CAEPostGeneralPick 的 inspectIcon/clearIcon（viewBox 0 0 16 16、
        //fill:none、stroke:currentColor 1.5、round，坑 59 同形渲染）：view=true=
        //›查看（circle cx8 cy8 r6 + chevron m6.5 5 3 3-3 3）、view=false=清除
        //（垃圾桶 M3 4.5h10 / M6 4V2.5h4V4 / M4 5l.5 8h7l.5-8 / 竖肋两根）。
        //尺寸=原型槽位实查（ui-standard-post #parameterPanel .r-pick-*-entry：
        //宽 26=--std-control、高 24=control-2、svg 20×20=--std-icon 居中、
        //stroke 渲染 1.5×20/16=1.875px；S6-R4 由 14px 改 20px 并修 QLabel
        //DPR 裁剪——见 PickIconHost）
        QPixmap pickPlaceholderPixmap(bool view, const QColor& color)	//20 逻辑像素（位图 DPR=1，物理=逻辑）
        {
            //位图不做 @2x 超采样（区别于表头图标）：本组图标的渲染宿主路径
            //（QWidget+QSS 环境）实测 pixmap DPR 缩放不可靠（@2x 位图被 1:1 画入
            //槽位、右下半被裁——用户走查缺陷签名，QPoint/QRectF 两种 drawPixmap
            //重载同现）；DPR=1 物理即逻辑，任何绘制路径几何恒等，1x 档像素精确
            QPixmap pm(20, 20);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            const double k = 20 / 16.0;	//原型 viewBox 16 → 20 像素
            QPen pen(color, 1.5 * k);	//1.875px = 1.5×20/16（原型 svg 渲染线宽）
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            if (view)
            {
                p.drawEllipse(QPointF(8 * k, 8 * k), 6 * k, 6 * k);
                p.drawPolyline(QPolygonF() << QPointF(6.5 * k, 5 * k)
                    << QPointF(9.5 * k, 8 * k) << QPointF(6.5 * k, 11 * k));
            }
            else
            {
                p.drawLine(QLineF(3 * k, 4.5 * k, 13 * k, 4.5 * k));
                p.drawPolyline(QPolygonF() << QPointF(6 * k, 4 * k) << QPointF(6 * k, 2.5 * k)
                    << QPointF(10 * k, 2.5 * k) << QPointF(10 * k, 4 * k));
                p.drawPolyline(QPolygonF() << QPointF(4 * k, 5 * k) << QPointF(4.5 * k, 13 * k)
                    << QPointF(11.5 * k, 13 * k) << QPointF(12 * k, 5 * k));
                p.drawLine(QLineF(6.5 * k, 6.5 * k, 6.5 * k, 11 * k));
                p.drawLine(QLineF(9.5 * k, 6.5 * k, 9.5 * k, 11 * k));
            }
            return pm;
        }

        //排序键 item（评审 C-3）：名称/类型列统一用本子类，operator< 走
        //QCollator(zh-CN)+numericMode（= 原型 localeCompare(zh-CN,{numeric:true})：
        //中文数字自然序，两点距离_2 < 两点距离_10）。mPanelTable 共享件零改动
        //（02 风险 5：标签/爆炸/截面力面板不波及）；sortingEnabled 恒关，仅表头
        //sectionClicked 手动 sortItems 触发
        //拾取按钮禁用占位图标宿主（S6-R4）：QLabel+控件级 QSS 走 QStyleSheetStyle
        //内容绘制，实测忽略 pixmap DPR——@2x 位图被 1:1 画进小标签框右下半被裁
        //（用户走查"图标显示不全"实锤，白色衬底亦来源于此）。改用普通 QWidget
        //自绘：QPainter::drawPixmap 为 DPR 感知路径且无 QSS 干扰；对象名/
        //事件过滤/tooltip/accessibleName 契约与原 QLabel 版本一致
        class PickIconHost : public QWidget
        {
        public:
            PickIconHost(QWidget* parent) : QWidget(parent)
            {
                //父按钮带 QSS 且应用级存在 QWidget 通配背景规则时，QSS polish 会给
                //本件打 WA_StyledBackground 并按 palette 铺白底——显式钉透明底，
                //槽位内仅自绘图标（白色衬底是用户走查"显示不全"观感的组成部分）
                setStyleSheet("QWidget{background:transparent;border:0;}");
                setAutoFillBackground(false);
            }
            void setIcon(const QPixmap& pm) { _pm = pm; update(); }
        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                const qreal dpr = _pm.devicePixelRatio() > 0 ? _pm.devicePixelRatio() : 1.0;
                const QSize s = QSize(int(_pm.width() / dpr), int(_pm.height() / dpr));
                //显式目标矩形重载（target 逻辑尺寸/source 设备像素）：Qt5.13 实测
                //QPoint 重载对本路径不施 pixmap DPR 缩放（@2x 位图 1:1 画入 26×24
                //槽位右下半被裁——用户走查缺陷签名），三参重载强制按逻辑 20×20 绘制
                p.drawPixmap(QRect(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s),
                    _pm, QRectF(0, 0, _pm.width(), _pm.height()));
            }
        private:
            QPixmap _pm;
        };

        //测量列表表头（S6-R4：名称/类型列自绘）。原型（JS .ui-manager-sort +
        //渲染实测）=「文字 + 双峰排序图标」作为整体在列头左对齐、图标紧随文字
        //右侧 4px（--std-choice-gap）、图标 12px（--std-entry-arrow）、文字正文
        //12px 左对齐（表头 padding-inline 4）；实现此前为图标漂在段左缘+文字
        //居中（QHeaderView 把图标画在文字前、文字另按居中对齐绘制——两者分离，
        //用户走查偏差点）。其余列（复选/显隐/颜色）维持基类绘制不变。
        //坑 51：QHeaderView::sectionRect 为 protected，节矩形直接用 paintSection
        //入参；QSS 只参与 CE_HeaderSection 背景/边线绘制，文字图标自绘
        //分段格居中器：Qt 布局对 QSS 边框/尺寸提示的基线分配在两段 hint 不等时
        //无法保证按钮在等分格内精确居中（实测第二段偏左 ~5px），改用确定性
        //定位——段容器不挂布局，段/按钮 Resize 时把按钮按 sizeHint 居中放置。
        //事件过滤对象无需 Q_OBJECT（仅虚函数覆写，不做 qobject_cast 下溯）
        class SegmentCenterer : public QObject
        {
        public:
            SegmentCenterer(QObject* parent) : QObject(parent) {}
            static void centerChild(QWidget* seg)
            {
                if (!seg)
                    return;
                if (auto* btn = seg->findChild<QAbstractButton*>())
                {
                    const QSize h = btn->sizeHint();
                    btn->setGeometry(QRect(QPoint((seg->width() - h.width()) / 2,
                        (seg->height() - h.height()) / 2), h));
                }
            }
        protected:
            bool eventFilter(QObject* watched, QEvent* e) override
            {
                if (e->type() == QEvent::Resize)
                {
                    if (auto* w = qobject_cast<QWidget*>(watched))
                    {
                        QWidget* seg = w->objectName().startsWith(QLatin1String("segOf:"))
                            ? w : w->parentWidget();
                        if (seg && seg->objectName().startsWith(QLatin1String("segOf:")))
                            centerChild(seg);
                    }
                }
                return QObject::eventFilter(watched, e);
            }
        };

        //分段共框容器（S6 第 4 轮 B 类重构）：单控件 paintEvent 一次画完
        //连续 1px 圆角外框（r=4 kCtrlBorder）+ 段间 1px 分隔线 + 选中段整段
        //kSelBg 底 + 悬停段 kHoverBg 底。替代旧"每段各画 1px 边框+border-left:0
        //共缝+外露端圆角"拼接——独立控件各自画弧/直边，接缝与四角像素级对不齐，
        //用户走查"外框四角断开"根因；单控件画整框则四角数学必然连接。原型形态
        //佐证（V1.3 harness live 实测 2026-11-19）：原型段各自 1px 边框+外露端
        //4px 圆角+共缝，浏览器渲染合成视觉=连续圆角外框+段间 1px 分隔线，本绘制
        //与其逐像素同构。段子件与按钮全部透明零绘制（坑 16：不透明子件沿小边距
        //起铺必盖断四角弧线——本结构弧线只由本类画，结构性豁免坑 16）。
        class SegFrame : public QWidget
        {
        public:
            //hoverAware=false：不装悬停探测/不画悬停段底（A 类连体对用——原型
            //select/number 输入静止态无悬停段底，与按钮分段格不同；选中段底只
            //由按钮勾选驱动，连体对无按钮自然不触发，无需另设开关）
            SegFrame(QWidget* parent, bool hoverAware = true)
                : QWidget(parent), _hover(-1), _hoverAware(hoverAware) {}
            //注册段容器（透明子件，其 geometry 即段矩形；事件过滤器顺带转悬停态）
            void addSeg(QWidget* seg)
            {
                _segs.append(seg);
                if (_hoverAware)
                    seg->installEventFilter(this);
            }
            //按钮勾选态变化后重浇（旧 segChecked 属性+unpolish/polish 路径废止）
            void refresh() { update(); }
        protected:
            bool eventFilter(QObject* watched, QEvent* e) override
            {
                if (e->type() == QEvent::Enter || e->type() == QEvent::Leave)
                {
                    auto* w = qobject_cast<QWidget*>(watched);
                    //段本身或段内按钮进入/离开：悬停段=按钮所属段（按钮是段子件，
                    //移入按钮不会触发段 Leave，悬停态无缝衔接）
                    QWidget* seg = (w && _segs.contains(w)) ? w : (w ? w->parentWidget() : nullptr);
                    _hover = (e->type() == QEvent::Enter) ? _segs.indexOf(seg) : -1;
                    update();
                }
                return QWidget::eventFilter(watched, e);
            }
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                //色值纪律：一律走 (r,g,b) 或字符串构造——QColor(0xRRGGBB) 整型字面量
                //命中的是 QColor(QRgb)（0xAARRGGBB），首字节 0x00=alpha 全透明，
                //绘制全部"隐形"（S6 第 4 轮实测：整框/段底/分隔线画了但一个像素都
                //不落——QRgb 顶层 alpha 字节被吃掉，不报错纯静默）
                //1) 整体白底（先于裁剪整铺，防圆角外角露底）
                p.fillRect(rect(), QColor(255, 255, 255));
                //2) 段底/分隔线裁剪进圆角内路径（外框内缩 1px，背景不越弧线）
                QPainterPath clip;
                clip.addRoundedRect(QRectF(1, 1, width() - 2.0, height() - 2.0), 3.0, 3.0);
                p.save();
                p.setClipPath(clip);
                for (int i = 0; i < _segs.size(); ++i)
                {
                    QWidget* seg = _segs.at(i);
                    QAbstractButton* btn = seg->findChild<QAbstractButton*>();
                    if (btn && btn->isChecked())
                        p.fillRect(seg->geometry(), QColor(QString::fromLatin1(kSelBg)));
                    else if (i == _hover)
                        p.fillRect(seg->geometry(), QColor(QString::fromLatin1(kHoverBg)));
                    if (i > 0)	//段间分隔线：上下顶满内框（原型=相邻段自身边框合缝）
                    {
                        const QRect g = seg->geometry();
                        p.fillRect(g.left(), 1, 1, height() - 2,
                            QColor(QString::fromLatin1(kCtrlBorder)));
                    }
                }
                p.restore();
                //3) 连续圆角外框（一笔画完，四角必然连接；0.5 内缩=描边整落在件内）
                QPainterPath frame;
                frame.addRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 3.5, 3.5);
                p.setPen(QPen(QColor(QString::fromLatin1(kCtrlBorder)), 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawPath(frame);
            }
        private:
            QList<QWidget*> _segs;
            int _hover;
            bool _hoverAware;
        };

        class MeasureHeaderView : public QHeaderView
        {
        public:
            MeasureHeaderView(Qt::Orientation o, QWidget* parent) : QHeaderView(o, parent) {}
            int sortColumn = -1;	//激活排序列（-1 无）
            int sortOrder = 0;		//0 未激活 1 升 2 降
        protected:
            void paintSection(QPainter* painter, const QRect& rect, int logicalIndex) const override
            {
                if (logicalIndex != 1 && logicalIndex != 2)
                {
                    QHeaderView::paintSection(painter, rect, logicalIndex);
                    return;
                }
                QStyleOptionHeader opt;
                initStyleOption(&opt);
                opt.rect = rect;
                opt.section = logicalIndex;
                opt.textAlignment = Qt::AlignLeft | Qt::AlignVCenter;
                style()->drawControl(QStyle::CE_HeaderSection, &opt, painter, this);
                const QString label = model()->headerData(
                    logicalIndex, orientation(), Qt::DisplayRole).toString();
                if (label.isEmpty())
                    return;
                painter->save();
                //原型表头字号=正文 12px（ui-standard-post overlay font-size std-body
                //!important）；显隐/颜色 28px 窄列维持共享件 11px 基类口径（坑 36）。
                //QStyleOptionHeader 无 font 成员（Qt5.13），控件字号取 this->font()
                QFont f = this->font();
                f.setPixelSize(12);
                painter->setFont(f);
                painter->setPen(QColor(kText));
                const int textX = rect.x() + 4;	//原型 th padding-inline 4
                const int textY = rect.y();
                const int textH = rect.height();
                painter->drawText(QRect(textX, textY, rect.width() - 4, textH),
                    Qt::AlignLeft | Qt::AlignVCenter, label);
                const int textW = QFontMetrics(f).horizontalAdvance(label);
                const bool active = (logicalIndex == sortColumn && sortOrder > 0);
                const QPixmap icon = sortChevronPixmap(active ? sortOrder : 0);
                const int iconY = rect.y() + (rect.height() - 12) / 2;
                painter->drawPixmap(QPoint(textX + textW + 4, iconY), icon);
                painter->restore();
            }
        };

        class MeasureSortItem : public QTableWidgetItem
        {
        public:
            MeasureSortItem() = default;
            bool operator<(const QTableWidgetItem& other) const override
            {
                static const QCollator collator = [] {
                    QCollator c(QLocale(QLocale::Chinese, QLocale::China));
                    c.setNumericMode(true);
                    c.setCaseSensitivity(Qt::CaseInsensitive);
                    return c;
                }();
                return collator.compare(text(), other.text()) < 0;
            }
        };

        //P11（批3，坑 30 补充）：三选一确认弹窗壳（Frameless+WA_TranslucentBackground）。
        //DWM 不圆角/无边框（坑 30 主体）已在 ensureDirtyDialog 处理；elevation.1 轻
        //投影按"自绘渐隐环带"最小实现：paintEvent 先画 6 圈 alpha 递减圆角描边
        //（内圈最实、外圈渐隐，模拟原型 box-shadow 扩散），再画内容面板（白底+
        //1px 描边+4px 圆角，原 QDialog 白底样式迁移至此）；子控件布局须避开
        //10px 环带外距（ensureDirtyDialog 边距 16/14→26/24）
        class RingShadowDialog : public QDialog
        {
        public:
            explicit RingShadowDialog(QWidget* parent)
                : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
            {
                setAttribute(Qt::WA_TranslucentBackground, true);
            }
        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                const QRectF panel(10.5, 10.5, width() - 21.0, height() - 21.0);
                p.setBrush(Qt::NoBrush);
                for (int i = 1; i <= 6; ++i)	//i=1 贴面板最实 → i=6 外圈渐隐
                {
                    p.setPen(QPen(QColor(0, 0, 0, 37 - i * 5), 1.0));
                    p.drawRoundedRect(panel.adjusted(-(i - 0.5), -(i - 0.5), i - 0.5, i - 0.5),
                        4.0 + i, 4.0 + i);
                }
                p.setPen(QPen(QColor(QString::fromLatin1(kCtrlBorder)), 1.0));
                p.setBrush(QColor(255, 255, 255));
                p.drawRoundedRect(panel, 4.0, 4.0);
            }
        };

    }

    mPostMeasureTool::mPostMeasureTool(QWidget *parent)
        : mPanelBase(parent)
        
        , _preRend (nullptr)
        , _postRend (nullptr)
        , _isCurrPostViewport(true)
        , _isCurrStateValid(false)
    {
        setupUI();

        // 与云图面板统一：折叠区注册到基类统一管理
        m_foldWidgets.append(_manageFold);
        m_foldWidgets.append(_toolFold);

        // 测量数据下拉 / 选择节点拾取按钮
        connect(_comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &mPostMeasureTool::slot_dataTypeChanged);
        connect(_btnPickNode, &QPushButton::clicked, this, &mPostMeasureTool::slot_pickNodeClicked);

        // 创建按钮（替代原"测量"按钮：结果写入测量数据列表）
        connect(_btnCreate, &QPushButton::clicked, this, &mPostMeasureTool::slot_createButton);

        // 管理列表：复选联动/显隐切换/颜色取色
        connect(_table, &QTableWidget::itemChanged, this, &mPostMeasureTool::slot_itemChanged);
        connect(_table, &QTableWidget::cellClicked, this, [this](int row, int col) {
            //列路由收敛命中区：名称/类型空白格=行选中契约（V2 D9：行点击=select，
            //dirty 经三选一确认拦截）；col0 复选/col3 眼睛保持原行为；col4 颜色格=
            //记录色即时生效（rebase 口径，不触发 dirty——D9）
            if (col == 1 || col == 2)
            {
                QTableWidgetItem* nameIt = _table->item(row, 1);
                if (nameIt)
                    selectRecord(nameIt->data(Qt::UserRole).toInt());
            }
            else if (col == 3)
            {
                //显隐格点击：切换记录显隐（排序恒关，直接改渲染）
                QTableWidgetItem* nameIt = _table->item(row, 1);
                const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
                if (di < 0) return;
                _records[di].visible = !_records[di].visible;
                syncMeasureCache();
                renderRow(row);
                updateMeasureAnnotations();	//显隐列 → 3D 测量标注同步
            }
            else if (col == 4)
            {
                slot_showColorPopup(row);
            }
            });
        connect(_btnSelectAll, &QPushButton::clicked, this, &mPostMeasureTool::slot_selectAllClicked);
        connect(_btnShow, &QPushButton::clicked, this, &mPostMeasureTool::slot_showSelectedClicked);
        connect(_btnHide, &QPushButton::clicked, this, &mPostMeasureTool::slot_hideSelectedClicked);
        connect(_btnDelete, &QPushButton::clicked, this, &mPostMeasureTool::slot_deleteButton);
        connect(_searchEdit, &QLineEdit::textChanged, this, &mPostMeasureTool::slot_searchChanged);
        connect(_typeFilterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &mPostMeasureTool::slot_typeFilterChanged);

        //表头排序（评审 C-3）：sortingEnabled 恒关，仅名称/类型列经 sectionClicked
        //手动三态排序；复选/显隐/颜色列表头点击忽略（封锁内建排序路径）
        connect(_table->horizontalHeader(), &QHeaderView::sectionClicked,
            this, &mPostMeasureTool::slot_headerSectionClicked);
        //viewport 事件过滤：tooltip 拉模式 + 行键盘守卫（评审 C-4）
        _table->viewport()->installEventFilter(this);

        // 名称色块取色 / 测量数据管理及曲线生成弹窗
        connect(_btnLabelColor, &QToolButton::clicked, this, &mPostMeasureTool::slot_labelColorPick);
        connect(_btnManager, &QPushButton::clicked, this, &mPostMeasureTool::slot_showReviewPopup);

        //Esc 取消拾取（对齐原型：keydown Escape → setMeasurementPicking(false)；
        //面板隐藏时快捷键自动失效，不干扰其他页面）
        QShortcut* escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escShortcut->setContext(Qt::WindowShortcut);
        connect(escShortcut, &QShortcut::activated, this, &mPostMeasureTool::exitPickMode);

        //对齐原型：measurementSection toggle 收起即 setMeasurementPicking(false)
        connect(_toolFold, &FoldSection::foldExpandChanged, this, [this](bool expand) {
            if (!expand) exitPickMode();
            });

        //V2 D4/D6：编辑区草稿控件变化统一走 onDraftChanged（changed(kind)→refresh+
        //即时保存调度）；类型下拉另有 slot_dataTypeChanged（矩阵重排）双连接
        connect(_comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { onDraftChanged(); });
        connect(_edtName, &QLineEdit::textChanged, this, [this](const QString&) { onDraftChanged(); });
        QList<QAbstractButton*> draftChecks = {
            _chkDispX, _chkDispY, _chkDispZ, _chkShowMag,
            _chkProjX, _chkProjY, _chkProjZ, _chkTrueAngle,
            _chkCenX, _chkCenY, _chkCenZ, _chkRadius,
            _chkContourVal, _chkPathVal, _chkPathDist,
            _chkShowName, _chkShowSystem,
            _radDegree, _radRadian };	//radio 同属 QAbstractButton（QCheckBox 兄弟类）
        for (QAbstractButton* chk : draftChecks)
            connect(chk, &QCheckBox::toggled, this, [this](bool) { onDraftChanged(); });
        const QList<QComboBox*> draftCombos = { _cmbMagType, _cmbFontSize, _cmbFontFamily, _cmbFormat, _cmbResolvedIn };
        for (QComboBox* cmb : draftCombos)
            connect(cmb, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) { onDraftChanged(); });
        connect(_spnPrecision, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { onDraftChanged(); });

        // 切换界面语言（与截面力面板一致：随全局语言信号刷新）
        connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)), this, SLOT(slot_changeLanguage(int)));
        slot_changeLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);

        refreshEmptyState();
        syncManagerState();

        //（原 setMinimumWidth(319) 已删，2026-11-27 窄栏裁切排查：与"Info dock 最小宽 280"矛盾——下限高于 dock 宽时整幅右缘被裁，下限回归内容最小宽）
    }

    mPostMeasureTool::~mPostMeasureTool()
    {
        if (_pickConn)
        {
            disconnect(_pickConn);
        }
    }

    void mPostMeasureTool::setupUI()
    {
        _mainLayout = new QVBoxLayout(this);
        //原型 parameter-panel：内容左右 4、顶部 6（蓝钮 x4/y6 实测）
        _mainLayout->setContentsMargins(4, 6, 4, 0);

        /********************测量数据管理及曲线生成入口********************/
        //设计截图：全宽主操作蓝钮（同"创建"钮样式，白字居中，无 › 箭头）
        _btnManager = new QPushButton(this);
        _btnManager->setObjectName("mManagerEntryBtn");
        _btnManager->setStyleSheet(kPrimaryBtnQss);
        _btnManager->setFixedHeight(kControl);
        _btnManager->setCursor(Qt::PointingHandCursor);
        _mainLayout->addWidget(_btnManager);

        /********************测量数据列表********************/
        _manageFold = new FoldSection(QString::fromUtf8("测量数据列表"), this);
        //本区全部为跨列行（筛选/表格/表尾）：QFormLayout 跨列行几何=表单边距，
        //原型实测筛选行 x6/表尾 x6（面板边距 4 + 行自身 2 内缩，Qt 取整贴边差 ≤3 容忍）；
        //负边距会被 QLayout 判无效回退样式默认 9（踩坑），故边距必须保持 0。
        //底边距 4：管理状态行改行级摘除后失去隐藏行 6px 残留，此处补 4px 使
        //工具区首行对齐原型 y366（0.20 轮逐控件实测）
        if (auto* form = _manageFold->layout())
        {
            form->setContentsMargins(0, 10, 0, 4);
        }

        //筛选行：类型筛选 88（--std-manager-filter-width；原型渲染 88×26 + 搜索占满 213，
        //设计截图像素实测 86/211 一致——交接文档"等分"系误读，已回退）+ 名称搜索
        QWidget* filterRow = new QWidget(this);
        QHBoxLayout* filterLayout = new QHBoxLayout(filterRow);
        filterLayout->setContentsMargins(0, 0, 0, 0);
        filterLayout->setSpacing(10);	//原型 88+10+213=311 实测
        _typeFilterCombo = new QComboBox(filterRow);
        _typeFilterCombo->setObjectName("mMeasureTypeFilter");
        _typeFilterCombo->setFixedHeight(kControl);
        _typeFilterCombo->setFixedWidth(kFilterW);
        filterLayout->addWidget(_typeFilterCombo);
        _searchEdit = new QLineEdit(filterRow);
        _searchEdit->setObjectName("mMeasureSearchEdit");
        _searchEdit->setClearButtonEnabled(true);
        _searchEdit->setFixedHeight(kControl);
        filterLayout->addWidget(_searchEdit, 1);
        _manageFold->addRow(filterRow);

        //记录列表（复选/名称/类型/显隐/颜色；共享管理表格件 mPanelTable：样式/行高/表头/
        //行线与眼睛、颜色格委托统一（UiPalette/UiMetrics 令牌），空态覆盖层内置；
        //2026-11-16 收编说明：原 #F5F7FA 表头底/#E4E8EE 行线随之归一到共享口径，
        //差异见 doc/管理表格共享控件替换差异表-20261116.md）
        _table = new MxFunctions::mPanelTable(0, 5, this);
        _table->setObjectName("mMeasureTable");
        _table->setEyeColumn(3);
        _table->setColorColumn(4);
        //S6-R4：名称/类型表头换装自绘头（文字+双峰排序图标整体左对齐、图标紧随
        //文字右侧）——共享件基类表头把图标画在段左缘、文字按居中绘制（两者分离，
        //用户走查偏差点）；其余列走基类绘制，共享件 mPanelTable 零改动
        _table->setHorizontalHeader(new MeasureHeaderView(Qt::Horizontal, _table));
        _table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        _table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
        //列宽：复选 26(--std-manager-row)/类型 60/显隐 28/颜色 28（--std-manager-edit-column，
        //M2：行内控件 24 左右各留 2px）
        _table->setColumnWidth(0, 26);
        _table->setColumnWidth(2, 60);
        _table->setColumnWidth(3, 28);
        _table->setColumnWidth(4, 28);
        _table->setSelectionBehavior(QAbstractItemView::SelectRows);
        _table->setSelectionMode(QAbstractItemView::SingleSelection);
        //排序（评审 C-3）：内建表头排序恒关（指示器恒隐）——现状 sortingEnabled(true)
        //恒开会导致复选/显隐/颜色列表头也可按 DisplayRole 重排，与 V1.3 M2"仅名称/类型
        //可排序"冲突；v13 走 sectionClicked 手动三态排序
        _table->setSortingEnabled(false);
        _table->horizontalHeader()->setSortIndicatorShown(false);
        _table->setFixedHeight(184);	//M2：表头 26 + 最小六行 26×6 + 边框 2
        _manageFold->addRow(_table);

        //表尾：全选+已选计数 靠左，显示/隐藏/删除成组靠右（V1.3 M4：表尾左=全选+已选数量、
        //右=批量动作；按钮高 26 两字宽 40）
        QWidget* footerRow = new QWidget(this);
        QHBoxLayout* footerLayout = new QHBoxLayout(footerRow);
        footerLayout->setContentsMargins(0, 0, 0, 0);
        footerLayout->setSpacing(6);
        _btnSelectAll = new QPushButton(footerRow);
        _btnSelectAll->setStyleSheet(
            "QPushButton{border:0;background:transparent;color:#424B57;border-radius:2px;padding:0 6px;}"
            "QPushButton:hover{background:#F0F7FF;}"
            "QPushButton:disabled{color:#A6AFBB;background:transparent;}");
        _btnSelectAll->setFixedSize(40, 26);	//全局 QSS width:80 会撑宽，钉死 40（设计稿实测）
        _btnSelectAll->setEnabled(false);
        footerLayout->addWidget(_btnSelectAll);
        //已选 N 项（FR-11：全选旁实时计数，helper 11px 辅助色，flex 占中缝）
        _lblSelectedCount = new QLabel(footerRow);
        _lblSelectedCount->setObjectName("mMeasureSelectedCount");
        _lblSelectedCount->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        footerLayout->addWidget(_lblSelectedCount);
        //显示/隐藏/删除成组靠右
        footerLayout->addStretch();
        _btnShow = new QPushButton(footerRow);
        _btnShow->setStyleSheet("QPushButton{padding:0 6px;}");
        _btnShow->setFixedSize(40, 26);
        _btnShow->setEnabled(false);
        footerLayout->addWidget(_btnShow);
        _btnHide = new QPushButton(footerRow);
        _btnHide->setStyleSheet("QPushButton{padding:0 6px;}");
        _btnHide->setFixedSize(40, 26);
        _btnHide->setEnabled(false);
        footerLayout->addWidget(_btnHide);
        _btnDelete = new QPushButton(footerRow);
        _btnDelete->setStyleSheet(QString("QPushButton{padding:0 6px;}QPushButton:enabled{color:%1;}").arg(kDanger));
        _btnDelete->setFixedSize(40, 26);
        _btnDelete->setEnabled(false);
        footerLayout->addWidget(_btnDelete);
        //D1 新建按钮（原型 #measurementNew：append 到 .measurement-manager-actions
        //操作行尾部=删除按钮之后；symmetry-execute 主按钮样式 44×26）
        _btnNew = new QPushButton(footerRow);
        _btnNew->setObjectName("mMeasureNewBtn");
        _btnNew->setStyleSheet(kPrimaryBtnQss);
        _btnNew->setFixedSize(44, kControl);
        _btnNew->setCursor(Qt::PointingHandCursor);
        footerLayout->addWidget(_btnNew);
        _manageFold->addRow(footerRow);
        connect(_btnNew, &QPushButton::clicked, this, [this]() { beginCreateRecord(); });

        //通用行为三复选行（FR-12：表尾行下方 3 等分网格；自动隐藏=深度遮挡判定、
        //前缀=标签类型字头、底色=标签底色开关——现行语义不变，全局即时生效；
        //"填充"改名"底色"，色值编辑入口从界面移除，fillColor 字段兼容保留）
        QWidget* flagsRow = new QWidget(this);
        QGridLayout* flagsLayout = new QGridLayout(flagsRow);
        flagsLayout->setContentsMargins(0, 0, 0, 0);
        flagsLayout->setHorizontalSpacing(6);
        _chkAutoHideList = new QCheckBox(flagsRow);
        _chkAutoHideList->setObjectName("mMeasureListAutoHide");
        _chkPrefixList = new QCheckBox(flagsRow);
        _chkPrefixList->setObjectName("mMeasureListPrefix");
        _chkPrefixList->setChecked(true);	//现行前缀默认开
        _chkFillList = new QCheckBox(flagsRow);
        _chkFillList->setObjectName("mMeasureListFill");
        _chkFillList->setChecked(true);	//现行填充（底色）默认开
        flagsLayout->addWidget(_chkAutoHideList, 0, 0);
        flagsLayout->addWidget(_chkPrefixList, 0, 1);
        flagsLayout->addWidget(_chkFillList, 0, 2);
        flagsLayout->setColumnStretch(0, 1);
        flagsLayout->setColumnStretch(1, 1);
        flagsLayout->setColumnStretch(2, 1);
        _manageFold->addRow(flagsRow);
        connect(_chkAutoHideList, &QCheckBox::toggled, this, &mPostMeasureTool::slot_listFlagChanged);
        connect(_chkPrefixList, &QCheckBox::toggled, this, &mPostMeasureTool::slot_listFlagChanged);
        connect(_chkFillList, &QCheckBox::toggled, this, &mPostMeasureTool::slot_listFlagChanged);

        //管理状态行（共N条/已选M条）
        _managerStatusLabel = new QLabel(this);
        _managerStatusLabel->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        _manageFold->addRow(_managerStatusLabel);

        _mainLayout->addWidget(_manageFold);

        /********************测量工具********************/
        _toolFold = new FoldSection(QString::fromUtf8("测量工具"), this);
        //标签列 x12（面板边距 4 + 表单边距 8，对齐原型实测）；顶边距 6 对齐原型
        //首行 y366（标题条下 6px，0.19 轮逐控件实测）；底边距 0（面板底部由
        //_mainLayout 收尾，原型 创建 行下沿距面板底 6）
        if (auto* form = _toolFold->layout())
        {
            form->setContentsMargins(8, 6, 8, 0);
        }

        //字段网格次序严格按 01 §1.3 补丁终态：名称→类型→拾取→坐标系→类型参数行组
        //→创建行→显示样式框→状态行（FR-01 单一字段网格、创建操作置底）
        //数据名称（必填）+ 标签颜色色块（FR-03：原弹窗色块迁移到名称行右端 26×26）
        _edtName = new QLineEdit(this);
        _edtName->setObjectName("mMeasureDataNameEdit");
        _edtName->setFixedHeight(kControl);
        _edtName->setPlaceholderText(QString::fromUtf8("请输入数据名称"));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _btnLabelColor = new mColorButton(_labelColorDraft, this);
        _btnLabelColor->setObjectName("mMeasureLabelColorSwatch");
        _btnLabelColor->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());	//P1 色板入口规格（随 UiMetrics 标准档）
        _btnLabelColor->setToolTip(QString::fromUtf8("标签颜色"));
        QWidget* nameRow = new QWidget(this);
        QHBoxLayout* nameLayout = new QHBoxLayout(nameRow);
        nameLayout->setContentsMargins(0, 0, 0, 0);
        nameLayout->setSpacing(6);
        nameLayout->addWidget(_edtName, 1);
        nameLayout->addWidget(_btnLabelColor);
        //名称输入即清红边（校验失败态由 commitEdit 置回）
        connect(_edtName, &QLineEdit::textChanged, this, [this]() {
            if (!_edtName->styleSheet().isEmpty())
                _edtName->setStyleSheet(QString());
            });
        //P22（批3）：名称框回车=dirty 时提交保存（commitEdit(false)，与"保存修改"
        //按钮同路；无修改时不动作）
        connect(_edtName, &QLineEdit::returnPressed, this, [this]() {
            if (_dirty)
                commitEdit(false);
            });
        _nameLabel = new PanelLabel(QString::fromUtf8("数据名称"), this);	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _nameLabel->setFixedWidth(kLabelW);
        _toolFold->addRow(_nameLabel, nameRow);

        //测量类型（原型 11 项 + 引擎既有体积/面积，Q1 保留追加在尾部）
        _comboBox = new QComboBox(this);
        _comboBox->setObjectName(QString::fromUtf8("mMeasureDataCombo"));
        _comboBox->setFixedHeight(kControl);
        for (int i = 0; i < kMeasureDataCount; ++i)
            _comboBox->addItem(typeName(i, 0));
        _comboBox->setCurrentIndex(kDefaultMeasureData);
        _typeLabel = new PanelLabel(QString::fromUtf8("测量类型"), this);
        _typeLabel->setFixedWidth(kLabelW);
        _toolFold->addRow(_typeLabel, _comboBox);

        //拾取对象（L10 全宽拾取按钮：点击武装拾取，文本随状态/拾取域切换；
        //01 澄清③：仅标签文案按原型改"拾取对象"，拾取域联动规则沿用现行）
        _btnPickNode = new QPushButton(this);
        _btnPickNode->setObjectName(QString::fromUtf8("mMeasurePickNode"));
        _btnPickNode->setCheckable(true);
        _btnPickNode->setFixedHeight(kControl);
        _btnPickNode->setCursor(Qt::PointingHandCursor);
        _btnPickNode->setStyleSheet(
            "QPushButton{background:#E8F3FF;border:1px solid #91CAFF;color:#176BA6;border-radius:2px;}"
            "QPushButton:hover{background:#D0E7FD;}"
            "QPushButton:checked{background:#D0E7FD;font-weight:600;}"
            "QPushButton:disabled{background:#F5F7FA;border-color:#DCE2E9;color:#A6AFBB;}");
        //B-4（S6 澄清修订）：按钮右端内嵌"›查看/清除"两枚禁用占位小图标（原型
        //通用拾取外壳 mount 终态：disabled + title/aria 沿原型文案，功能不接入）。
        //布局挂在按钮上随宽自适应（图标恒居右端）；事件过滤器消费鼠标按压
        //（禁用钮无动作，不透传触发拾取武装）
        PickIconHost* iconViewHost = new PickIconHost(_btnPickNode);
        iconViewHost->setObjectName("mMeasurePickIconView");
        iconViewHost->setIcon(pickPlaceholderPixmap(true, QColor(QString::fromLatin1(kDisabled))));
        PickIconHost* iconClearHost = new PickIconHost(_btnPickNode);
        iconClearHost->setObjectName("mMeasurePickIconClear");
        iconClearHost->setIcon(pickPlaceholderPixmap(false, QColor(QString::fromLatin1(kDisabled))));
        //槽位=原型实查（ui-standard-post #parameterPanel .r-pick-*-entry：宽 26、
        //高 24、svg 20 居中；clear 右缘距按钮右 1px、inspect 右缘距 27=26+1）
        iconViewHost->setFixedSize(26, 24);
        iconClearHost->setFixedSize(26, 24);
        _pickIconView = iconViewHost;
        _pickIconClear = iconClearHost;
        {
            QHBoxLayout* iconLay = new QHBoxLayout(_btnPickNode);
            iconLay->setContentsMargins(0, 0, 1, 0);
            iconLay->setSpacing(0);
            iconLay->addStretch();
            iconLay->addWidget(_pickIconView);
            iconLay->addWidget(_pickIconClear);
        }
        _pickIconView->setToolTip(QString::fromUtf8("尚未接入可查看的对象清单"));
        _pickIconView->setAccessibleName(QString::fromUtf8("查看已选对象"));
        _pickIconClear->setToolTip(QString::fromUtf8("测量节点拾取尚未接入，暂无可清空的节点清单"));
        _pickIconClear->setAccessibleName(QString::fromUtf8("清空已选对象"));
        _pickIconView->installEventFilter(this);
        _pickIconClear->installEventFilter(this);
        //FR-32：后处理通用拾取条（云图面板同款 mPostGeneralPickUp）与旧拾取按钮
        //同居一行、按视口上下文二选一显形——后处理视口=通用拾取条（armed 进出口/
        //收割/highlight 服务全走控制器标准链路），前处理视口=旧按钮（_preRend
        //几何拾取链不变）。切换点在 newMeasureToolPanel（按 _isCurrPostViewport）
        buildPickController();
        QWidget* pickHost = new QWidget(this);
        {
            QHBoxLayout* pickLay = new QHBoxLayout(pickHost);
            pickLay->setContentsMargins(0, 0, 0, 0);
            pickLay->setSpacing(0);
            pickLay->addWidget(_btnPickNode, 1);
            pickLay->addWidget(_pickController->widget(), 1);
            _btnPickNode->setVisible(false);	//构造期默认后处理形态（面板打开时按视口校正）
        }
        _pickLabel = new PanelLabel(QString::fromUtf8("拾取对象"), this);
        _pickLabel->setFixedWidth(kLabelW);
        _toolFold->addRow(_pickLabel, pickHost);

        //坐标系（Q5 占位：本期仅"全局坐标系"单选项，值仅存记录显示样式快照、
        //不参与计算；引擎接入另立任务）
        _cmbResolvedIn = new QComboBox(this);
        _cmbResolvedIn->setObjectName("mMeasureResolvedInCombo");
        _cmbResolvedIn->setFixedHeight(kControl);
        _cmbResolvedIn->addItem(QString::fromUtf8("全局坐标系"));
        _coordLabel = new PanelLabel(QString::fromUtf8("坐标系"), this);
        _coordLabel->setFixedWidth(kLabelW);
        _toolFold->addRow(_coordLabel, _cmbResolvedIn);


        //── 类型参数行组（FR-04~07 矩阵，02 §3.3）──
        //行显隐统一走 _toolFold->setRowVisible 行级摘/插（坑 27：裸 setVisible 不同步
        //FoldSection 高度帽）；"标题带一键全选"行主复选为三态，标题文字点击等同点
        //主复选（QCheckBox 原生行为，02 §3.2）；距离分量与坐标分量共用同一行容器，
        //标题文案随类型切换（FR-04 位置类型）
        //分段选择格工厂（S6 第 4 轮 B 类重构，坑 58 治本）：mkSegGroup(按钮序列)=
        //V1.3 .measurement-pair/.mirror-planes 两/三等分段共框——整框由单容器
        //SegFrame 自画（连续圆角外框+段间 1px 分隔线+选中段/悬停段整段底色，
        //四角必然连接；旧 segRole 共缝拼接废止——独立控件接缝像素级错位，见
        //SegFrame 类注）。段 QWidget=透明子件（水平 Ignored+等 stretch 严格等分、
        //高度钉死 26），按钮段内居中由 SegmentCenterer 承担，按钮 toggled→容器
        //update() 重浇选中段底色。按钮自带 kSegRadioQss/kSegCheckQss（未选中
        //文字正文色/选中蓝字），样式由调用侧设置
        auto mkSegGroup = [this](const QList<QAbstractButton*>& buttons) {
            SegFrame* group = new SegFrame(this);
            group->setFixedHeight(kControl);
            group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            QHBoxLayout* gl = new QHBoxLayout(group);
            gl->setContentsMargins(0, 0, 0, 0);
            gl->setSpacing(0);
            auto* centerer = new SegmentCenterer(group);
            const int n = buttons.size();
            for (int i = 0; i < n; ++i)
            {
                QAbstractButton* btn = buttons[i];
                QWidget* seg = new QWidget(group);	//透明段件：仅承载等分几何+悬停探测
                //应用级存在 QWidget 通配背景规则时，QSS polish 会给裸 QWidget 打
                //WA_StyledBackground 并按 palette 铺白底（PickIconHost 同款坑）——
                //段件零边距满铺整框会盖没 SegFrame 自画的外框/段底/分隔线，
                //显式钉透明底让容器绘制透出（S6 第 4 轮实测踩坑）
                seg->setStyleSheet("QWidget{background:transparent;}");
                seg->setAutoFillBackground(false);
                seg->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                //垂直高度钉死 26（裸 QWidget 垂直 hint=0，Fixed 策略会塌成 0 高——
                //段框整行不可见，S6-R4 实证）；水平 Ignored 交由等分格分配
                seg->setFixedHeight(kControl);
                seg->setObjectName(QString::fromLatin1("segOf:") + btn->objectName());
                //按钮不挂布局：由 SegmentCenterer 在段/按钮几何变化时按 sizeHint
                //居中放置（等分格内确定性居中，语言切换 setText 后 hint 变化经
                //按钮 Resize 事件重新定位）
                btn->setParent(seg);
                btn->installEventFilter(centerer);
                seg->installEventFilter(centerer);
                group->addSeg(seg);
                connect(btn, &QAbstractButton::toggled, group, [group](bool) { group->refresh(); });
                gl->addWidget(seg, 1);
            }
            return group;
        };
        //三分共框工厂（B-2，改走 mkSegGroup）：原型 .mirror-planes repeat(3,1fr)
        //等分+段内居中+选中段蓝底；整框/分隔线由 SegFrame 单容器承载，
        //原 cellRole/border-right 与 segRole 共缝机制均废止
        auto mkJoinedTriple = [this, &mkSegGroup](QCheckBox* a, QCheckBox* b, QCheckBox* c) {
            a->setStyleSheet(kSegCheckQss);
            b->setStyleSheet(kSegCheckQss);
            c->setStyleSheet(kSegCheckQss);
            return mkSegGroup({ a, b, c });
        };
        _cmpAll = new QCheckBox(QString::fromUtf8("距离分量"), this);
        _cmpAll->setObjectName("mMeasureCompAll");
        _cmpAll->setTristate(true);
        _cmpAll->setFixedWidth(kLabelW);
        _chkDispX = new QCheckBox(QLatin1String("X"), this);
        _chkDispX->setObjectName("mMeasureDisplayX");
        _chkDispX->setChecked(true);
        _chkDispY = new QCheckBox(QLatin1String("Y"), this);
        _chkDispY->setObjectName("mMeasureDisplayY");
        _chkDispY->setChecked(true);
        _chkDispZ = new QCheckBox(QLatin1String("Z"), this);
        _chkDispZ->setObjectName("mMeasureDisplayZ");
        _chkDispZ->setChecked(true);
        _cmpRow = mkJoinedTriple(_chkDispX, _chkDispY, _chkDispZ);
        _toolFold->addRow(_cmpAll, _cmpRow);

        //幅值行（B-3，S6 澄清修订：L6 带复选框形态——"显示幅值"复选框+文字整体
        //居标签列 84px，取代原空标签占位+控件列起始；仅距离类显示。取消勾选→
        //幅值类型下拉禁用保留值，FR-04）
        _chkShowMag = new QCheckBox(QString::fromUtf8("显示幅值"), this);
        _chkShowMag->setObjectName("mMeasureShowMagnitude");
        _chkShowMag->setChecked(true);
        _chkShowMag->setFixedWidth(kLabelW);
        _cmbMagType = new QComboBox(this);
        _cmbMagType->setObjectName("mMeasureMagnitudeType");
        _cmbMagType->setFixedHeight(kControl);
        _cmbMagType->addItem(QString::fromUtf8("X+Y+Z"));
        _cmbMagType->addItem(QString::fromUtf8("X+Y"));
        _cmbMagType->addItem(QString::fromUtf8("X+Z"));
        _cmbMagType->addItem(QString::fromUtf8("Y+Z"));
        _magRow = new QWidget(this);
        {
            QHBoxLayout* l = new QHBoxLayout(_magRow);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(6);
            l->addWidget(_cmbMagType, 1);
        }
        connect(_chkShowMag, &QCheckBox::toggled, _cmbMagType, &QComboBox::setEnabled);
        //跨列行补空标签占位（控件列对齐 02 §3.1 线框缩进；行 key=编辑器可被 setRowVisible）
        auto mkGapLabel = [this]() {
            PanelLabel* l = new PanelLabel(this);
            l->setFixedWidth(kLabelW);
            return l;
        };
        _toolFold->addRow(_chkShowMag, _magRow);

        //投影角度行（X/Y/Z 悬停提示=投影平面，FR-05；标题带一键全选）
        _angAll = new QCheckBox(QString::fromUtf8("投影角度"), this);
        _angAll->setObjectName("mMeasureAngleAll");
        _angAll->setTristate(true);
        _angAll->setFixedWidth(kLabelW);
        _chkProjX = new QCheckBox(QLatin1String("X"), this);
        _chkProjX->setObjectName("mMeasureAngleProjectionX");
        _chkProjX->setChecked(true);
        _chkProjX->setToolTip(QString::fromUtf8("投影到YZ平面（X轴为法向）"));
        _chkProjY = new QCheckBox(QLatin1String("Y"), this);
        _chkProjY->setObjectName("mMeasureAngleProjectionY");
        _chkProjY->setChecked(true);
        _chkProjY->setToolTip(QString::fromUtf8("投影到XZ平面（Y轴为法向）"));
        _chkProjZ = new QCheckBox(QLatin1String("Z"), this);
        _chkProjZ->setObjectName("mMeasureAngleProjectionZ");
        _chkProjZ->setChecked(true);
        _chkProjZ->setToolTip(QString::fromUtf8("投影到XY平面（Z轴为法向）"));
        _angRow = mkJoinedTriple(_chkProjX, _chkProjY, _chkProjZ);
        _toolFold->addRow(_angAll, _angRow);

        //真实角度行（Q2：数值未接入，界面占位仅存参数）
        _chkTrueAngle = new QCheckBox(QString::fromUtf8("真实角度"), this);
        _chkTrueAngle->setObjectName("mMeasureShowTrueAngle");
        _chkTrueAngle->setChecked(true);
        _trueAngleRow = new QWidget(this);
        {
            QHBoxLayout* l = new QHBoxLayout(_trueAngleRow);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(6);
            l->addWidget(_chkTrueAngle);
            l->addStretch();
        }
        _toolFold->addRow(mkGapLabel(), _trueAngleRow);

        //圆心坐标行 + 半径行（FR-06；Q2 占位同上）
        _cenAll = new QCheckBox(QString::fromUtf8("圆心坐标"), this);
        _cenAll->setObjectName("mMeasureCenterAll");
        _cenAll->setTristate(true);
        _cenAll->setFixedWidth(kLabelW);
        _chkCenX = new QCheckBox(QLatin1String("X"), this);
        _chkCenX->setObjectName("mMeasureCenterX");
        _chkCenX->setChecked(true);
        _chkCenY = new QCheckBox(QLatin1String("Y"), this);
        _chkCenY->setObjectName("mMeasureCenterY");
        _chkCenY->setChecked(true);
        _chkCenZ = new QCheckBox(QLatin1String("Z"), this);
        _chkCenZ->setObjectName("mMeasureCenterZ");
        _chkCenZ->setChecked(true);
        _cenRow = mkJoinedTriple(_chkCenX, _chkCenY, _chkCenZ);
        _toolFold->addRow(_cenAll, _cenRow);

        _chkRadius = new QCheckBox(QString::fromUtf8("半径"), this);
        _chkRadius->setObjectName("mMeasureShowRadius");
        _chkRadius->setChecked(true);
        _radiusRow = new QWidget(this);
        {
            QHBoxLayout* l = new QHBoxLayout(_radiusRow);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(6);
            l->addWidget(_chkRadius);
            l->addStretch();
        }
        _toolFold->addRow(mkGapLabel(), _radiusRow);

        //显示数据行（FR-07：云图=□结果值；路径=□结果值+□路径距离，共用一行容器、
        //成员级显隐）
        _dataCaption = new PanelLabel(QString::fromUtf8("显示数据"), this);
        _dataCaption->setFixedWidth(kLabelW);
        _chkContourVal = new QCheckBox(QString::fromUtf8("结果值"), this);
        _chkContourVal->setObjectName("mMeasureShowContourValue");
        _chkContourVal->setChecked(true);
        _chkPathVal = new QCheckBox(QString::fromUtf8("结果值"), this);
        _chkPathVal->setObjectName("mMeasureShowPathValue");
        _chkPathVal->setChecked(true);
        _chkPathDist = new QCheckBox(QString::fromUtf8("路径距离"), this);
        _chkPathDist->setObjectName("mMeasureShowPathDistance");
        _chkPathDist->setChecked(true);
        _dataRow = new QWidget(this);
        {
            QHBoxLayout* l = new QHBoxLayout(_dataRow);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(6);
            l->addWidget(_chkContourVal);
            l->addWidget(_chkPathVal);
            l->addWidget(_chkPathDist);
            l->addStretch();
        }
        _toolFold->addRow(_dataCaption, _dataRow);

        //组内成员变化 → 主复选三态即时刷新；点主复选=整组全选/全不选（tristate 点击
        //仅在 Checked↔Unchecked 间切换，PartiallyChecked 仅程序置位——原生行为即
        //原型"分量标题一键复选"补丁语义）
        auto hookGroup = [this](QCheckBox* master, std::initializer_list<QCheckBox*> members) {
            QList<QCheckBox*> list;
            for (QCheckBox* m : members)
                list.append(m);
            for (QCheckBox* m : list)
            {
                connect(m, &QCheckBox::toggled, this, [this, master, list]() {
                    syncMasterCheck(master, list);
                });
            }
            connect(master, &QCheckBox::clicked, this, [this, master, list]() {
                //点主复选=整组全选/全不选（原型"分量标题一键复选"）。按成员实际状态
                //幂等计算（不依赖 tristate 点击循环落点）：未全勾→全选、已全勾→全不选
                //（原型 master.checked 布尔口径：indeterminate 仅视觉，点击=取反 checked）
                bool allChecked = true;
                for (QCheckBox* m : list)
                {
                    if (!m->isChecked()) { allChecked = false; break; }
                }
                const bool on = !allChecked;
                for (QCheckBox* m : list)
                {
                    if (m->isChecked() != on)
                        m->setChecked(on);
                }
                syncMasterCheck(master, list);
            });
        };
        hookGroup(_cmpAll, { _chkDispX, _chkDispY, _chkDispZ });
        hookGroup(_angAll, { _chkProjX, _chkProjY, _chkProjZ });
        hookGroup(_cenAll, { _chkCenX, _chkCenY, _chkCenZ });

        //── 编辑 footer（FR-34 V1.4：即时保存复选与取消编辑/保存修改合并同一行）──
        //一行三元素：□即时保存 居左、双按钮占余宽等分（V1.4 原型截图口径；原
        //V2 行为复选（勾选即拾取齐备自动提交，FR-34 判定漏改残留）与独立即时保存
        //复选行均已移除）。按钮文案经 mode() 框架
        //接管恒为 保存修改/取消编辑（D12 词汇一字不差）；无编辑对象/无修改时双
        //按钮真实置灰（D4），勾选即时保存时隐藏双按钮、复选自身恒显（D6 语义不变）
        _editFooter = new QWidget(this);
        {
            QHBoxLayout* fl = new QHBoxLayout(_editFooter);
            fl->setContentsMargins(0, 0, 0, 0);
            fl->setSpacing(6);
            //①即时保存复选（居左；默认不勾，按模型会话内存保留）
            _chkImmediate = new QCheckBox(_editFooter);
            _chkImmediate->setObjectName("mMeasureImmediateSave");
            _chkImmediate->setChecked(false);
            _chkImmediate->setFixedHeight(kControl);	//与按钮同高：勾选隐双按钮后行高
            //恒定，HBox 原生回流、不触发 FoldSection 高度帽重算（坑 27）——来回
            //切换无旧帽挤压/位置残留（坑 34 同族），显隐统一由 refreshEditState 驱动
            fl->addWidget(_chkImmediate);
            //②取消编辑/保存修改（占余宽等分，grid repeat(2,1fr) 同构：两端与
            //参数字段对齐；勾选即时保存时双按钮隐藏、复选占整行）
            _btnCancelEdit = new QPushButton(_editFooter);
            _btnCancelEdit->setObjectName("mMeasureCancelEditBtn");
            //恢复默认按钮形态（label-defaults-button 对应的一般按钮态）：白底描边，悬停浅蓝
            //（P19 批3：圆角 4px）
            _btnCancelEdit->setStyleSheet(
                "QPushButton{background:#FFFFFF;border:1px solid #DCE2E9;border-radius:4px;color:#424B57;}"
                "QPushButton:hover{background:#F0F7FF;}"
                "QPushButton:disabled{color:#A6AFBB;background:#F5F7FA;border-color:#DCE2E9;}");
            _btnCancelEdit->setFixedHeight(kControl);
            fl->addWidget(_btnCancelEdit, 1);
            _btnCreate = new QPushButton(_editFooter);
            _btnCreate->setObjectName("mMeasureCreateBtn");
            _btnCreate->setStyleSheet(QString::fromLatin1(kPrimaryBtnQss));	//P25：重复 disabled 规则删除（kPrimaryBtnQss 自带同值）
            _btnCreate->setFixedHeight(kControl);
            fl->addWidget(_btnCreate, 1);
        }
        _toolFold->addRow(_editFooter);

        //③保存状态行（role=status；仅即时保存+dirty 未写回时出文案）独立成折叠
        //行：显隐走 setRowVisible 行级摘/插+高度帽同步（坑 27——setVisible 不同步
        //帽会把新行压进旧高度/留残距，0.20 轮实证）
        _saveStateLabel = new QLabel(this);
        _saveStateLabel->setObjectName("mMeasureSaveState");
        _saveStateLabel->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        _toolFold->addRow(_saveStateLabel);
        _toolFold->setRowVisible(_saveStateLabel, false);

        connect(_btnCancelEdit, &QPushButton::clicked, this, [this]() { cancelEditRecord(); });
        connect(_chkImmediate, &QCheckBox::toggled, this, [this](bool on) {
            //D6/FR-34：开关按模型会话内存保留；按钮显隐统一经 refreshEditState
            //单一事实源重排（本处理器不直接触碰任何控件可见性），勾选后调度一次写回
            _immediateSave = on;
            refreshEditState();
            if (on)
                scheduleImmediateSave();
            });

        //── 「显示样式」可折叠细线框（FR-02：原标签内容弹窗外移；W1 标题折叠变体——
        //legend 文字即按钮，点击收起/展开，收起仅收纳字段值不清空不禁用。照搬标签
        //面板 _styleBox 同 QSS 环境已真机验证实现，规避坑 57/58/16；Q8 字体仅存参数）──
        auto makeJoinedPair = [this](QWidget* first, QWidget* second) {
            //连体对（S6 第 4 轮 A 类方案甲落地，2026-11-19 编排者裁定）：单容器
            //连续框，与 B 类 mkSegGroup 同构（复用 SegFrame 自画连续 1px 圆角外框
            //+段间 1px 分隔线，一笔画完四角数学必然连接）——废止 r4 的"子控件各画
            //1px 边框+border-left:0 共缝+外露端圆角"拼接（独立控件接缝/四角像素级
            //对不齐，用户走查"外框四角断开"同族）。原型口径（live 实测 2026-11-19，
            //cmp/r5fix/proto_wire*.png）：注释侧 DisplayStyleWire（CSS ≈3648-3650）
            //=容器自带 border:1px #DCE2E9+radius:4px、子件无边框、末子件 border-left
            //:1px 分隔、子件高 24（容器 26 内缩 1px）；测量侧 .measurement-font-size
            //-pair/.measurement-number-pair 共缝渲染（子件相邻零间隙、等分 145.5/
            //145.5、外露端 radius 4px）与该单容器形态逐像素同构。子件无边框透明底
            //（应用级 QWidget 通配背景规则会给子件打 WA_StyledBackground 铺白底盖
            //断容器弧线——坑 16 同族，PickIconHost/mkSegGroup 段件同款先例；spinbox
            //内嵌 QLineEdit 同理钉透明防白底盖弧）；水平边距 2≥弧段内凹（坑 16，
            //r=4）、垂直内缩 1px 子件高 24（原 setFixedHeight(26) 在此覆盖）；下拉
            //popup=独立顶层窗口不受容器绘制/裁剪影响；无选中/悬停段底（原型 select/
            //number 静止态无段状态）→ SegFrame 关悬停探测；spinbox 隐藏 spinner
            //（原型 number 输入静止态无 spinner，键盘增减保留）；段间分隔线由
            //SegFrame 容器绘制（子件不画 border-left，避免 2px 双线）；坑 57：子件
            //QSS 一律不声明 font-family，字号保持 setFont 继承 12px
            SegFrame* pair = new SegFrame(this, false);
            pair->setFixedHeight(kControl);
            pair->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            const char* childQss =
                "QComboBox,QSpinBox{border:0;background:transparent;}"
                "QSpinBox QLineEdit{background:transparent;border:0;}"
                "QAbstractSpinBox::up-button,QAbstractSpinBox::down-button{width:0;height:0;border:0;}";
            first->setStyleSheet(QString::fromLatin1(childQss));
            second->setStyleSheet(QString::fromLatin1(childQss));
            first->setFixedHeight(24);	//容器 26 内缩 1px（原型注释侧 wire 口径）
            second->setFixedHeight(24);
            first->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            second->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            QHBoxLayout* lay = new QHBoxLayout(pair);
            lay->setContentsMargins(2, 1, 2, 1);
            lay->setSpacing(0);
            first->setParent(pair);
            second->setParent(pair);
            lay->addWidget(first, 1);
            lay->addWidget(second, 1);
            pair->addSeg(first);	//段矩形=子件 geometry（容器据此画段间分隔线）
            pair->addSeg(second);
            return pair;
        };
        auto styleLabel = [this](const QString& text) {
            PanelLabel* l = new PanelLabel(text, _styleBox->contentWidget());
            l->setFixedWidth(kLabelW);
            return l;
        };
        _styleBox = new MxFunctions::mGroupBox(QString::fromUtf8("显示样式"), QPixmap(), QPixmap(), this);
        _styleBox->setObjectName("mMeasureStyleBox");
        _styleBox->setTitleColor(QColor(kText));
        QGridLayout* styleGrid = _styleBox->grid();
        styleGrid->setHorizontalSpacing(6);
        styleGrid->setVerticalSpacing(6);
        //S6-R4：样式框控制列全部改为 Ignored 宽策略的分段格/双拼（等分驱动）后，
        //列 sizeHint 归零——控制列必须显式 stretch=1 承接剩余宽（标签列 84 定宽），
        //否则网格按零 hint 塌缩
        styleGrid->setColumnStretch(1, 1);
        //①字号字体（15 档 8~72，默认 32——2026-11-26 用户裁定，覆盖原型 01 FR-02 的 12 口径）
        _cmbFontSize = new QComboBox(_styleBox->contentWidget());
        _cmbFontSize->setObjectName("mMeasureFontSizeCombo");
        _cmbFontSize->setFixedHeight(kControl);
        for (int size : { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72 })
            _cmbFontSize->addItem(QString::number(size));
        _cmbFontSize->setCurrentText("32");
        //字体（微软雅黑/宋体/Arial/Noto Sans；Q8 仅存参数暂不消费）
        _cmbFontFamily = new QComboBox(_styleBox->contentWidget());
        _cmbFontFamily->setObjectName("mMeasureFontFamilyCombo");
        _cmbFontFamily->setFixedHeight(kControl);
        for (const char* f : { "微软雅黑", "宋体", "Arial", "Noto Sans" })
            _cmbFontFamily->addItem(QString::fromUtf8(f));
        styleGrid->addWidget(_styleLblFont = styleLabel(QString::fromUtf8("字号字体")), 0, 0);	//R3-L1：存成员供切语言重设
        styleGrid->addWidget(makeJoinedPair(_cmbFontSize, _cmbFontFamily), 0, 1);
        //②数值精度(0-15 默认 3)+数值格式(科学计数/小数表示 默认小数表示) 双拼
        //（B-1，S6 澄清修订：选项文本按原型补丁终态"科学计数/小数表示"）
        _spnPrecision = new QSpinBox(_styleBox->contentWidget());
        _spnPrecision->setObjectName("mMeasurePrecisionSpin");
        _spnPrecision->setRange(0, 15);
        _spnPrecision->setValue(3);
        _spnPrecision->setFixedHeight(kControl);
        _cmbFormat = new QComboBox(_styleBox->contentWidget());
        _cmbFormat->setObjectName("mMeasureFormatCombo");
        _cmbFormat->setFixedHeight(kControl);
        _cmbFormat->addItem(QString::fromUtf8("科学计数"));
        _cmbFormat->addItem(QString::fromUtf8("小数表示"));
        _cmbFormat->setCurrentIndex(1);
        styleGrid->addWidget(_styleLblPrecision = styleLabel(QString::fromUtf8("数值精度")), 1, 0);	//R3-L1
        styleGrid->addWidget(makeJoinedPair(_spnPrecision, _cmbFormat), 1, 1);
        //③角度单位（度数/弧度 radio 对，S6-R4 改走 mkSegGroup：两等分段+段内居中
        //+选中段整段蓝底字色 primary；默认度数）
        _radDegree = new QRadioButton(QString::fromUtf8("度数"), this);
        _radDegree->setObjectName("mMeasureDegreeRadio");
        _radDegree->setChecked(true);
        _radDegree->setStyleSheet(kSegRadioQss);
        _radRadian = new QRadioButton(QString::fromUtf8("弧度"), this);
        _radRadian->setObjectName("mMeasureRadianRadio");
        _radRadian->setStyleSheet(kSegRadioQss);
        //FR-35：QRadioButton 同父互斥（autoExclusive）只作用于同一 parentWidget 的
        //兄弟——mkSegGroup 把每钮 reparent 到各自段件（:setParent(seg)），两 radio
        //异父后互斥失效，度/弧可同时选中。QButtonGroup（默认 exclusive）显式纳管
        //恢复互斥，不依赖父级结构（分段工厂产物同坑 radio 对通用解法）
        QButtonGroup* unitGroup = new QButtonGroup(this);
        unitGroup->addButton(_radDegree);
        unitGroup->addButton(_radRadian);
        QWidget* unitPair = mkSegGroup({ _radDegree, _radRadian });
        styleGrid->addWidget(_styleLblAngleUnit = styleLabel(QString::fromUtf8("角度单位")), 2, 0);	//R3-L1
        styleGrid->addWidget(unitPair, 2, 1);
        //④显示信息（□数据名称 □坐标系 双复选分段格，双开默认；S6-R4 同款分段格，
        //选中段字色 selectedText #1385F6；Q7 showSystem 仅存参数暂不渲染）
        _chkShowName = new QCheckBox(QString::fromUtf8("数据名称"), this);	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _chkShowName->setObjectName("mMeasureShowNameCheck");
        _chkShowName->setChecked(true);
        _chkShowName->setStyleSheet(kSegCheckQss);
        _chkShowSystem = new QCheckBox(QString::fromUtf8("坐标系"), this);
        _chkShowSystem->setObjectName("mMeasureShowSystemCheck");
        _chkShowSystem->setChecked(true);
        _chkShowSystem->setStyleSheet(kSegCheckQss);
        QWidget* infoPair = mkSegGroup({ _chkShowName, _chkShowSystem });
        styleGrid->addWidget(_styleLblShowInfo = styleLabel(QString::fromUtf8("显示信息")), 3, 0);	//R3-L1
        styleGrid->addWidget(infoPair, 3, 1);
        _styleBox->grid()->setContentsMargins(0, 2, 2, 2);
        //样式框行必须走单控件 addRow(QWidget*)（:registerRow + 跨列全宽行）：
        //曾用 addRow(_styleBox, nullptr) 走 label-only 分支不入 m_rowOrder，后续
        //状态行（逻辑序在其后）setRowVisible 摘除再插回时重插位不计样式框，把
        //状态行插到样式框之前（BUG-08）；也不可用 addRow(nullptr, _styleBox)——
        //QFormLayout 对 null-label 行不跨列，样式框会缩进控件列（实测 x=104/宽291
        //vs 全宽 383）。单控件重载与状态行 :1101 同款，行结构零变化仅补登记
        _toolFold->addRow(_styleBox);
        //折叠收起/展开改变行自身高度 → 延迟一拍刷新折叠高度帽（坑 27/34 原理，
        //03 风险 1 对策：解除 maxHeight 钳制后按最新 sizeHint 重算）
        connect(_styleBox, &QGroupBox::toggled, this, [this](bool) {
            QTimer::singleShot(0, this, [this]() {
                if (_toolFold)
                    _toolFold->refreshLayout();
                });
            });

        //测量状态行（拾取中/最新结果/编辑：<名称>）；空文案整行收起（对齐原型空态不留白）。
        //显隐必须走 setRowVisible 行级摘/插：直接 setVisible 不会同步 FoldSection
        //内容高度帽（展开时定格），表单只能在旧高度内挤压上方行距（0.20 轮实证）
        _statusLabel = new QLabel(this);
        _statusLabel->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        _statusLabel->setVisible(false);
        _toolFold->addRow(_statusLabel);

        //V2 D2 空态禁用清单（emptyFields 口径：编辑区全部 input/select/button，
        //含显示样式框四组——无编辑对象时无任何改值通道，Q1 已由原型解答）。
        //按钮/即时保存复选的启停由 refreshEditState 按 dirty 二次覆写
        _editWidgets = {
            _edtName, _btnLabelColor, _comboBox, _btnPickNode, _cmbResolvedIn,
            _pickController->widget(),	//FR-32：通用拾取条随空态禁用（setPickActive 内 isEnabled 守卫配合）
            _cmpAll, _chkDispX, _chkDispY, _chkDispZ, _chkShowMag, _cmbMagType,
            _angAll, _chkProjX, _chkProjY, _chkProjZ, _chkTrueAngle,
            _cenAll, _chkCenX, _chkCenY, _chkCenZ, _chkRadius,
            _chkContourVal, _chkPathVal, _chkPathDist,
            _chkImmediate,
            _cmbFontSize, _cmbFontFamily, _spnPrecision, _cmbFormat,
            _radDegree, _radRadian, _chkShowName, _chkShowSystem
        };
        setEditAreaEnabled(false);	//初始无记录=空态（loadMeasureCache 后按表回填）
        refreshEditState();	//按钮文案恒 保存修改/取消编辑 + dirty 置灰初值

        //类型参数行按默认类型（两点距离）矩阵落位：addRow 全登记后，本调用把不适用
        //行整行摘除（初始=分量行+幅值行），并把显示的参数组复位为默认全勾/X+Y+Z
        applyTypeParamRows(currentCalcKind());
        resetTypeParamsToDefaults();
        _defaultLabels = gatherStyleFromUi();	//P18：新建 defaults 快照（初始化捕捉：
        //默认标签设置底座+样式框初值；beginCreateRecord 重置口径；X1：唯一捕捉点，
        //切语言不重捕捉，防 UI 回填编辑中记录样式污染 defaults）

        _mainLayout->addWidget(_toolFold);

        _mainLayout->addStretch();

        //原型测量区行距实测 32（控件 26 + 间距 6，逐控件对比实测）：实例级覆写
        //表单行距 10→6，不改共享 FoldSection 默认值（踩坑 10）；须在折叠组创建后执行
        for (FoldSection* fold : { _manageFold, _toolFold })
        {
            if (auto* form = fold->findChild<QFormLayout*>())
                form->setVerticalSpacing(6);
        }
    }

    void mPostMeasureTool::ensureReviewPopup()
    {
        if (_reviewPopup) return;

        _reviewPopup = new QWidget(this, Qt::Popup | Qt::FramelessWindowHint);
        _reviewPopup->setObjectName("mReviewPopup");
        _reviewPopup->setAttribute(Qt::WA_StyledBackground, true);
        //对齐原型 .measurement-details-popup：该弹窗把基类蓝描边覆盖为控制灰
        //描边蓝 1px #1890FF + 圆角 2px（用户原型截图实证为蓝描边，0.21 轮定案）
        _reviewPopup->setStyleSheet("#mReviewPopup{background:#FFFFFF;border:1px solid #1890FF;border-radius:2px;}");
        //对齐原型 .measurement-details-popup：宽 1000；高 = 标题栏 32 + 网格 446
        //+ 行距 32 + 内边距 20 + 防弧段边距 6 = 536（原型 532，差值为防弧段边距）
        _reviewPopup->setFixedSize(1000, 536);

        auto* popupLayout = new QVBoxLayout(_reviewPopup);
        //边距须大于圆角弧段内凹深度（r=2 时 ≈1.1px，取 3）：否则全宽子控件从 (1,1)
        //起盖住四角弧段，描边在拐角断线（原型为 HTML 自带裁剪，无此问题）
        popupLayout->setContentsMargins(3, 3, 3, 3);
        popupLayout->setSpacing(0);

        //标题栏（高 32，--std 规范）
        QWidget* head = new QWidget(_reviewPopup);
        head->setFixedHeight(kPopupHeadH);
        head->setStyleSheet("border-bottom:1px solid #E4E8EE;");
        QHBoxLayout* headLayout = new QHBoxLayout(head);
        headLayout->setContentsMargins(8, 0, 8, 0);
        headLayout->setSpacing(4);
        QLabel* title = new QLabel(QString::fromUtf8("测量数据详细信息"), head);
        title->setObjectName("mReviewTitle");
        title->setStyleSheet("QLabel{color:#424B57;font-size:12px;font-weight:600;border:0;background:transparent;}");
        headLayout->addWidget(title);
        headLayout->addStretch();
        QPushButton* closeBtn = new QPushButton(QString::fromUtf8("×"), head);
        closeBtn->setFixedSize(24, 24);
        closeBtn->setFlat(true);
        closeBtn->setStyleSheet("QPushButton{border:0;background:transparent;color:#788391;font-size:16px;}"
            "QPushButton:hover{background:#F0F7FF;color:#424B57;}");
        headLayout->addWidget(closeBtn);
        popupLayout->addWidget(head);
        connect(closeBtn, &QPushButton::clicked, _reviewPopup, &QWidget::close);

        //主体：左右两栏（对齐原型 measurement-review-layout：左列表 + 右绘图区）
        QWidget* body = new QWidget(_reviewPopup);
        QHBoxLayout* bodyLayout = new QHBoxLayout(body);
        bodyLayout->setContentsMargins(10, 10, 10, 10);
        bodyLayout->setSpacing(10);

        //──── 左栏：栏标题/筛选/表格/选项行/目标行 ────
        QWidget* leftCol = new QWidget(body);
        QVBoxLayout* leftLayout = new QVBoxLayout(leftCol);
        leftLayout->setContentsMargins(0, 0, 0, 0);
        leftLayout->setSpacing(5);	//原型实测：表格→目标行 5（452→457 逐控件对比）

        QLabel* leftTitle = new QLabel(QString::fromUtf8("测量数据"), leftCol);
        leftTitle->setObjectName("mReviewLeftTitle");
        leftTitle->setFixedHeight(28);
        leftTitle->setStyleSheet(
            QString("QLabel{background:%1;color:%2;font-size:12px;font-weight:600;border:0;padding-left:8px;}")
            .arg(kHeadBg, kText));
        leftLayout->addWidget(leftTitle);

        //筛选行：类型筛选(88) + 搜索
        QWidget* filterRow = new QWidget(leftCol);
        QHBoxLayout* filterLayout = new QHBoxLayout(filterRow);
        filterLayout->setContentsMargins(0, 0, 0, 0);
        filterLayout->setSpacing(6);
        _rvTypeCombo = new QComboBox(filterRow);
        _rvTypeCombo->setObjectName("mReviewTypeFilter");
        _rvTypeCombo->setFixedHeight(kControl);
        _rvTypeCombo->setFixedWidth(kFilterW);
        filterLayout->addWidget(_rvTypeCombo);
        _rvSearchEdit = new QLineEdit(filterRow);
        _rvSearchEdit->setObjectName("mReviewSearch");
        _rvSearchEdit->setClearButtonEnabled(true);
        _rvSearchEdit->setFixedHeight(kControl);
        filterLayout->addWidget(_rvSearchEdit, 1);
        leftLayout->addWidget(filterRow);

        //记录列表（实体▶/编号/颜色/类型/坐标系；列宽对齐原型 colgroup 40/38/90/84；
        //共享管理表格件：表头高 28/行高 34 为原型 .measurement-review-table 专值，
        //经 setHeaderHeight/setBodyRowHeight 覆写（区别于管理表 26/26 的 M2 口径））
        _rvTable = new MxFunctions::mPanelTable(0, 5, leftCol);
        _rvTable->setObjectName("mReviewTable");
        _rvTable->setHeaderHeight(28);
        _rvTable->setBodyRowHeight(34);
        _rvTable->setColorColumn(2);
        _rvTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        _rvTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
        _rvTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
        _rvTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
        _rvTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
        _rvTable->setColumnWidth(1, 40);
        _rvTable->setColumnWidth(2, 38);
        _rvTable->setColumnWidth(3, 90);
        _rvTable->setColumnWidth(4, 84);
        _rvTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        _rvTable->setSelectionMode(QAbstractItemView::SingleSelection);
        //空态不设占位文案：原型详情列表空态仅剩表头（tbody 清空，无"暂无测量数据"行，
        //0.19 轮逐控件对齐实测）——不调 setEmptyTexts 即不启用覆盖层
        _rvTable->setFixedHeight(340);
        leftLayout->addWidget(_rvTable);

        //目标行：绘制位置（预览图/曲线窗口）+ 绘制（设计截图：目标行在选项行上方）
        QWidget* targetRow = new QWidget(leftCol);
        QHBoxLayout* targetLayout = new QHBoxLayout(targetRow);
        targetLayout->setContentsMargins(0, 0, 0, 0);
        targetLayout->setSpacing(10);	//原型 预览图 x357 实测（右簇：标签…拉伸…下拉10绘制44）
        QLabel* targetLabel = new QLabel(QString::fromUtf8("绘制位置"), targetRow);
        targetLabel->setObjectName("mReviewTargetLabel");
        targetLabel->setStyleSheet("QLabel{color:#5C6674;font-size:12px;border:0;background:transparent;}");
        targetLayout->addStretch();	//原型：标签+下拉+绘制整体靠右成簇（标签 x265/下拉 x357/钮 x463 实测）
        targetLayout->addWidget(targetLabel);
        _rvTargetCombo = new QComboBox(targetRow);
        _rvTargetCombo->setObjectName("mReviewTargetCombo");
        _rvTargetCombo->setFixedHeight(26);
        _rvTargetCombo->setFixedWidth(98);	//原型实测 98
        targetLayout->addWidget(_rvTargetCombo);
        _rvPlotBtn = new QPushButton(targetRow);
        _rvPlotBtn->setObjectName("mReviewPlotBtn");
        _rvPlotBtn->setStyleSheet(kPrimaryBtnQss);
        _rvPlotBtn->setFixedSize(44, 26);	//原型实测 44（同面板创建钮规格）
        _rvPlotBtn->setEnabled(false);
        targetLayout->addWidget(_rvPlotBtn);
        leftLayout->addWidget(targetRow);

        //选项行：实时关联(置灰待接入)/单条曲线/收起绘图（对齐原型 measurement-review-options：
        //三个控件整体靠右成簇，原型 x 实测 251/341/445——stretch 前置实现右聚）
        QWidget* optRow = new QWidget(leftCol);
        QHBoxLayout* optLayout = new QHBoxLayout(optRow);
        optLayout->setContentsMargins(0, 0, 0, 0);
        optLayout->setSpacing(6);
        //V2 D10：详情弹窗 controls 行新建入口（原型 #measurementNew 弹窗态挂
        //.measurement-review-controls grid-area:1/1 justify-self:start；点击关弹窗+
        //beginCreateRecord——R3-2：关弹窗在 beginCreateRecord 入口先于 allow 拦截执行）
        _btnNewInPopup = new QPushButton(optRow);
        _btnNewInPopup->setObjectName("mMeasureNewInPopupBtn");
        _btnNewInPopup->setStyleSheet(kPrimaryBtnQss);
        _btnNewInPopup->setFixedSize(44, 26);
        _btnNewInPopup->setCursor(Qt::PointingHandCursor);
        optLayout->addWidget(_btnNewInPopup);	//行首（justify-self:start 同构）
        connect(_btnNewInPopup, &QPushButton::clicked, this, [this]() { beginCreateRecord(); });
        optLayout->addStretch();
        _rvLiveLink = new QCheckBox(optRow);
        _rvLiveLink->setObjectName("mReviewLiveLink");
        _rvLiveLink->setEnabled(false);
        optLayout->addWidget(_rvLiveLink);
        _rvSingleCurve = new QCheckBox(optRow);
        _rvSingleCurve->setObjectName("mReviewSingleCurve");
        _rvSingleCurve->setChecked(true);
        optLayout->addWidget(_rvSingleCurve);
        optLayout->addStretch();
        _btnCollapsePlot = new QPushButton(optRow);
        _btnCollapsePlot->setObjectName("mReviewCollapseBtn");
        _btnCollapsePlot->setText(QString::fromUtf8("收起绘图"));	//语言函数按折叠状态刷新
        //对齐原型 .label-defaults-button：白底描边钮（高 26），悬停浅蓝
        _btnCollapsePlot->setStyleSheet(
            "QPushButton{background:#FFFFFF;border:1px solid #DCE2E9;border-radius:2px;color:#424B57;}"
            "QPushButton:hover{background:#F0F7FF;}");
        _btnCollapsePlot->setFixedSize(62, 26);	//原型实测 62
        optLayout->addWidget(_btnCollapsePlot);
        leftLayout->addWidget(optRow);
        //左栏 496px 定宽（原型 --measurement-review-list-width），绘图区吃剩余宽度
        leftCol->setFixedWidth(496);
        bodyLayout->addWidget(leftCol);

        //──── 右栏：绘图区（占位；外部统一绘图组件后续接入） ────
        _plotSection = new QWidget(body);
        QVBoxLayout* plotLayout = new QVBoxLayout(_plotSection);
        plotLayout->setContentsMargins(0, 0, 0, 0);
        plotLayout->setSpacing(6);

        QLabel* plotTitle = new QLabel(QString::fromUtf8("绘图"), _plotSection);
        plotTitle->setObjectName("mReviewPlotTitle");
        plotTitle->setFixedHeight(28);
        plotTitle->setStyleSheet(
            QString("QLabel{background:%1;color:%2;font-size:12px;font-weight:600;border:0;padding-left:8px;}")
            .arg(kHeadBg, kText));
        plotLayout->addWidget(plotTitle);

        //轴工具条：X轴(时间/帧号) + Y轴(X/Y/Z/合量)（对齐原型 plot-axis-toolbar）
        QWidget* axisRow = new QWidget(_plotSection);
        QHBoxLayout* axisLayout = new QHBoxLayout(axisRow);
        axisLayout->setContentsMargins(0, 0, 0, 0);
        axisLayout->setSpacing(6);
        //轴角图标 + X轴（对齐原型 plot-axis-control 前置 SVG 图标）
        QLabel* xIcon = new QLabel(axisRow);
        xIcon->setPixmap(axisCornerIcon(false, QColor(kLabel)));
        xIcon->setFixedSize(14, 14);
        axisLayout->addWidget(xIcon);
        QLabel* xLabel = new QLabel(QString::fromUtf8("X轴"), axisRow);
        xLabel->setObjectName("mReviewXLabel");
        xLabel->setStyleSheet("QLabel{color:#5C6674;font-size:12px;border:0;background:transparent;}");
        axisLayout->addWidget(xLabel);
        _rvXCombo = new QComboBox(axisRow);
        _rvXCombo->setObjectName("mReviewXCombo");
        _rvXCombo->setFixedHeight(kControl);
        _rvXCombo->setFixedWidth(182);	//原型 select 宽 182
        axisLayout->addWidget(_rvXCombo);
        axisLayout->addStretch();
        QLabel* yIcon = new QLabel(axisRow);
        yIcon->setPixmap(axisCornerIcon(true, QColor(kLabel)));
        yIcon->setFixedSize(14, 14);
        axisLayout->addWidget(yIcon);
        QLabel* yLabel = new QLabel(QString::fromUtf8("Y轴"), axisRow);
        yLabel->setObjectName("mReviewYLabel");
        yLabel->setStyleSheet("QLabel{color:#5C6674;font-size:12px;border:0;background:transparent;}");
        axisLayout->addWidget(yLabel);
        _rvYCombo = new QComboBox(axisRow);
        _rvYCombo->setObjectName("mReviewYCombo");
        _rvYCombo->setFixedHeight(kControl);
        _rvYCombo->setFixedWidth(183);	//原型 select 宽 183
        axisLayout->addWidget(_rvYCombo);
        //轴变量切换即重绘（原型 D9"数据修改后刷新绘图"）；plotRecords 内部读取
        //两个下拉的当前值（X=帧号/时间，Y=分量）
        connect(_rvXCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostMeasureTool::slot_reviewAxisChanged);
        connect(_rvYCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostMeasureTool::slot_reviewAxisChanged);
        plotLayout->addWidget(axisRow);

        //绘图区：PlotView 曲线图（绘制位置=预览图的绘制目标，与曲线窗口同款绘图组件）
        //+ 空态占位（暂无测量结果）；绘制后显示曲线图、占位隐藏
        _rvPlotView = new PlotView::mPlotView(_plotSection);
        _rvPlotView->setObjectName("mReviewPlotView");
        plotLayout->addWidget(_rvPlotView, 1);
        _rvPlotView->hide();

        _plotPlaceholder = new QWidget(_plotSection);
        _plotPlaceholder->setObjectName("mReviewPlotPlaceholder");
        _plotPlaceholder->setStyleSheet("QWidget{background:#FFFFFF;border:1px solid #DCE2E9;}");
        QVBoxLayout* phLayout = new QVBoxLayout(_plotPlaceholder);
        phLayout->setContentsMargins(0, 0, 0, 0);
        QLabel* phHint = new QLabel(QString::fromUtf8("暂无测量结果"), _plotPlaceholder);
        phHint->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);	//原型空态文案贴绘图区底部
        phHint->setStyleSheet(QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;padding-bottom:6px;}").arg(kMuted));
        phLayout->addWidget(phHint);
        plotLayout->addWidget(_plotPlaceholder, 1);
        bodyLayout->addWidget(_plotSection, 1);

        popupLayout->addWidget(body);

        connect(_rvSearchEdit, &QLineEdit::textChanged, this, &mPostMeasureTool::slot_reviewSearchChanged);
        connect(_rvTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &mPostMeasureTool::slot_reviewTypeChanged);
        connect(_rvTable, &QTableWidget::itemSelectionChanged, this, [this]() { syncReviewState(); });
        connect(_rvSingleCurve, &QCheckBox::toggled, this, [this]() { syncReviewState(); });
        connect(_rvPlotBtn, &QPushButton::clicked, this, &mPostMeasureTool::slot_plotClicked);
        connect(_btnCollapsePlot, &QPushButton::clicked, this, &mPostMeasureTool::slot_plotCollapseClicked);

        applyPopupsLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);
    }

    void mPostMeasureTool::popupCenter(QWidget* popup)
    {
        if (!popup)
            return;
        popup->adjustSize();
        QScreen* scr = QGuiApplication::screenAt(mapToGlobal(rect().center()));
        if (!scr) scr = QGuiApplication::primaryScreen();
        QRect avail(0, 0, 1280, 800);
        if (scr)
            avail = scr->availableGeometry();
        QPoint pos((avail.width() - popup->width()) / 2 + avail.left(),
            (avail.height() - popup->height()) / 2 + avail.top());
        pos.setX(qMax(avail.left() + 8, pos.x()));
        pos.setY(qMax(avail.top() + 8, pos.y()));
        popup->move(pos);
        popup->show();
    }

    void mPostMeasureTool::setPanelPickAndSignal(bool isshow)
    {
        if (!_isCurrStateValid) return;

        if (_isCurrPostViewport) {
            // 后处理
            if (_postRend == nullptr) return;

            auto postRender = _postRend->getPostRender();
            if (!postRender || !postRender.get()) return;

            //FR-32：后处理拾取收割改走通用拾取条控制器（拾取计算器连接随控制器
            //激活链自管），本函数不再领取 SelectionCaculator

            if (isshow)
            {
                _buttonPickFilters[_btnPickNode] = mxr::PickFilter::PickMeshNode;

                if (_pickConn)
                    disconnect(_pickConn);

                //FR-32：后处理拾取收割改走通用拾取条控制器（ReadyToReadContainer
                //连接由控制器激活链自管，激活/失活随 setPickActive 进出）；本面板
                //不再直连 signals_FinishPick（slot_finishPick 保留为前处理视口专用）

                //帧变化 → 3D 测量标注跟随当前帧（节点位移后的坐标）；激活即按当前帧重建
                if (_frameConn)
                    disconnect(_frameConn);
                // S5 门面直接替换：标注重估 hook 单通道接门面 frameChanged(frameId, source)
                //（B1b(M10) 语义延续）；PlayAdvance（播放推进）才即时重估，手动切帧
                //（UserSeek）由 postCloudFrameChanged 常驻链承接重估。播放中新建放行：
                //订阅不再区分播放/非播放态。改动集中于此单一订阅段
                _frameConn = connect(_postRend->getPostRender().get(), &mxr::REBUILD_PostRender::frameChanged,
                    this, [this](int frameId, mxr::FrameChangeSource source)
                    {
                        Q_UNUSED(frameId);
                        if (source == mxr::FrameChangeSource::PlayAdvance)
                        {
                            //FR-36：播放换帧同手动换帧口径——路径草稿增量缓存失效
                            //（段长帧相关，缓存只与单帧一致，防续拾混帧参考总长）
                            _draftPathAnchors.clear();
                            _draftPathIds.clear();
                            _draftPathLength = 0.0;
                            updateMeasureAnnotations();
                        }
                    }, Qt::QueuedConnection);
                //相机变化 → 自动隐藏标签按视点重评估（updateMeasureAnnotations 内
                //仅存在开启自动隐藏的记录时才做遮挡判定，代价可控）。
                //QueuedConnection：重评估排队到事件循环执行，不在绘制过程内联
                //嵌套（渲染层已做状态变化去重，双保险防递归）
                if (_cameraConn)
                    disconnect(_cameraConn);
                _cameraConn = connect(postRender.get(), &mxr::REBUILD_PostRender::cameraChanged,
                    this, &mPostMeasureTool::updateMeasureAnnotations, Qt::QueuedConnection);
                //变形系数变化 → 标注位置随渲染变形重算（标注须与渲染模型同位）
                if (_deformConn)
                    disconnect(_deformConn);
                _deformConn = connect(postRender.get(), &mxr::REBUILD_PostRender::deformationChanged,
                    this, &mPostMeasureTool::updateMeasureAnnotations, Qt::QueuedConnection);
                //【审计 C-01】参数化插值档推进 → 标注随插值变形逐 tick 重算（unify-anim-
                //playback）：Parametric playTick 仅写插值不发行域事件——frame/deform 两钩子
                //均不可达，改前 GUI 直驱链同样无逐 tick 事件（标注播放期不跟随、停机点
                //补发又被帧号去重吞掉而错位不收敛）。事件仅在参数化引擎档播放期发射
                //（浮层/预生成同源），暂停/停止自然停发=标注冻结于所停档位（与冻结插值
                //画面一致，停机收敛达成）。QueuedConnection 同帧通道防绘制内联嵌套；
                //每 tick 重估与帧播放 frameChanged 钩子同代价级
                if (_interpConn)
                    disconnect(_interpConn);
                _interpConn = connect(postRender.get(), &mxr::REBUILD_PostRender::interpolationAdvanced,
                    this, [this](int, int) { updateMeasureAnnotations(); }, Qt::QueuedConnection);
                //云图/动画换帧全局通知 → 换帧标注跟随（postCloudFrameChanged 为 GUI 全局
                //单例信号：云图菜单/3D 结果页/动画面板入口在发；本缺陷修复点——既有
                //frameChanged 仅离线录制路径发射，手动换帧不可达）。QueuedConnection：
                //消费排队到事件循环执行，不在换帧入口/绘制栈内联嵌套（0.42 教训同款双保险；
                //槽内再做播放态门控 + 本视口帧号去重，吸收同帧重应用与跨视口换帧）。
                //本连接不随面板显隐断开（false 分支不断开）：隐藏期间换帧标注仍跟随；
                //此处 pre-disconnect 仅为激活路径幂等重连
                if (_cloudFrameConn)
                    disconnect(_cloudFrameConn);
                _cloudFrameConn = connect(MechCommon::mMechGlobalSignals::getInstance(),
                    &MechCommon::mMechGlobalSignals::postCloudFrameChanged,
                    this, &mPostMeasureTool::slot_onCloudFrameChanged, Qt::QueuedConnection);
                updateMeasureAnnotations();
            }
            else
            {
                //隐藏分支只断拾取钩（隐藏=退出拾取态，对齐原型）；重估四钩
                //（frame/camera/deform/interp）随 _cloudFrameConn 一并常驻——
                //H1（审计 M-G1）：标注画在视口标注层持续可见，面板隐藏期间调变形
                //系数/转视角/插值时标注也须跟随重估、自动隐藏须按新视点重评，旧实现
                //三钩随显隐断开=隐藏期标注钉死旧位置。隐藏态安全性：四钩消费体
                //updateMeasureAnnotations 仅写渲染层标注（fontRender/场景对象），
                //不触面板控件；复核弹窗展开行刷新经弹窗可见性门内部自跳过（hideEvent
                //已收起浮层）。true 分支 pre-disconnect+重连幂等，无双连接
                if (_pickConn)
                {
                    disconnect(_pickConn);
                    _pickConn = QMetaObject::Connection{};
                }
                //_cloudFrameConn 有意不断开（变更 2026-11-02，用户裁定）：面板隐藏≠测量
                //不存在，标注画在视口标注层持续可见，隐藏期间换帧标注也须跟随。隐藏态
                //安全性由 slot_onCloudFrameChanged 守卫链保证（状态有效性→播放门控→帧号
                //去重），updateMeasureAnnotations 仅写渲染层标注、不触面板控件；激活时
                //true 分支 pre-disconnect + 重连幂等，无双连接
                _postRend->setPickFilter(mxr::PickFilter::PickNothing);
            }
        }
        else {
            // 前处理
            if (_preRend == nullptr) return;	//QPointer：视口销毁后自动置空（ui-shot 空环境实测 AV）
            auto sc = _preRend->getSelectionCaculator();      //getSelectionContainer();//
            if (sc == nullptr) return;

            if (isshow)
            {
                _buttonPickFilters[_btnPickNode] = mxr::PickFilter::PickGeoPoint;

                if (_pickConn)
                    disconnect(_pickConn);

                {
                    _pickConn = connect(sc, &mxr::SelectionCaculator::signals_FinishPick,
                        this, &mPostMeasureTool::slot_finishPick);
                }
            }
            else
            {
                if (_pickConn)
                {
                    disconnect(_pickConn);
                    _pickConn = QMetaObject::Connection{};
                }
                _preRend->setPickFilter(mxr::PickFilter::PickNothing);
            }
        }
    }

    void mPostMeasureTool::newMeasureToolPanel(int caseId)
    {
        _isCurrStateValid = false;

        if (!_comboBox) return;

        //V2 D6 会话隔离：caseId 变化=切换模型会话，即时保存开关按会话内存保留口径
        //重置（同会话内面板重开保留）
        //P24（批2）：树入口 mPostInfoHub::editMeasure 恒传 caseId=-1（上下文不变的
        //重入），不得落入换工况重载分支（否则真实 caseId 会话先打开后，树单击被
        //P04 静默回空态）；caseId<=0 一律视为"上下文不变"，且不覆写已登记会话号
        bool caseSwitchReloaded = false;
        if (caseId > 0 && _sessionCaseId != -1 && _sessionCaseId != caseId)
        {
            //P04（多维审计 R1）：换工况无条件重载镜像并清编辑会话全套——旧实现仅在
            //_immediateSave 时重置开关，_editingId/_dirty/_editBaseline 残留会把旧工况
            //记录串入新工况；镜像空而有历史时也不重载。重载后强制回空态编辑
            //（activateRecord(-1)：_editingId=-1/_dirty=false/基线清空），旧草稿不跨会话
            _immediateSave = false;
            loadMeasureCache();
            activateRecord(-1);
            caseSwitchReloaded = true;
        }
        if (caseId > 0)
            _sessionCaseId = caseId;	//P24：占位 -1（树入口）不覆写真实会话号

        const bool wasPost = _isCurrPostViewport;

        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
        if (viewportPrivate == nullptr)
            return;

        //需判断前处理还是后处理
        _isCurrPostViewport = (viewportPrivate->getViewportType() == ViewportPost3D);       // Viewport3D

        //FR-32 拾取区显形随视口上下文二选一：后处理=通用拾取条（armed 进出口/
        //收割/highlight 全走控制器链），前处理=旧拾取按钮（_preRend 几何拾取链）。
        //前处理形态下拾取条置不可见（隐藏态拒绝激活，控制器 setPickWidgetVisible
        //内部语义），任何在途武装随显隐切换同步收口
        if (_btnPickNode)
            _btnPickNode->setVisible(!_isCurrPostViewport);
        if (_pickController)
            _pickController->setPickWidgetVisible(_isCurrPostViewport);

        if (_isCurrPostViewport) {
            // 后处理
            mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
            if (postRend == nullptr) return;

            auto postRender = postRend->getPostRender();
            if (!postRender) return;

            //M-M1（审计）：多视口换绑台账清理——_postRend 换绑到另一视口前，把
            //记录→场景对象平行台账与字体 key 台账在旧视口上清干净：旧实现直接
            //换绑，旧视口场景对象无人回收（孤儿化残留），切回旧视口后 stale id
            //updateObject 失败→addObject 重建出重复标注。清台账后新视口/切回均
            //按"首建"路径重建，_annotatedFrame 复位防帧号撞号吞首刷
            if (_postRend != nullptr && _postRend.data() != postRend)
            {
                if (auto oldRender = _postRend->getPostRender())
                {
                    for (auto it = _recordObjectIds.constBegin();
                        it != _recordObjectIds.constEnd(); ++it)
                    {
                        if (it.value() >= 0)
                            oldRender->removeObject(it.value());
                    }
                    if (auto oldFont = oldRender->getFontRender())
                    {
                        for (const QString& k : qAsConst(_measureFontKeys))
                            oldFont->clearCommonFont(k);
                    }
                }
                _recordObjectIds.clear();
                _measureFontKeys.clear();
                _annotatedFrame = -1;
            }

            _postRend = postRend;
        }
        else {
            // 前处理
            _preRend = getCVM->getPreRenderWidget();
            if (!_preRend) return;

        }

        //上下文切换后旧拾取节点同样失效，清空并退出拾取态。
        //P23（致命，用户真机复现）：清空必须限定真实上下文切换（与下方重载守卫同条件
        //wasPost != _isCurrPostViewport；caseId 换会话分支的 activateRecord(-1) 已同步
        //清拾取并重捕获基线）——树入口每次单击经 mPostInfoHub::editMeasure→
        //createMeasureTool→本函数(caseid=-1) 重入，同上下文无条件清空会把当前编辑
        //记录已保存的 ids 从草稿抹掉：保存成功时基线快照含 ids（commitEdit→
        //captureDraftSnapshot→snapshotJoin 写 ids），重入后再切其他记录
        //allowSwitch→refreshDirty 用空 ids 草稿对比基线恒不等 → 误报 dirty 弹
        //"修改尚未保存"三选一（预期保存后 dirty=false 不提示）。同上下文重入不清，
        //真 dirty（改了没保存）切树仍照常弹确认（V2 D5 契约不受影响）
        //P26（致命，用户真机 P26 同族深化：清点必须先于下方镜像重载执行）：修前清点
        //排在重载之后——真实前↔后切换时 loadMeasureCache→activateRecord(首条) 刚回填
        //_pickedIds=首条 ids 并按其捕获基线（activateRecord 尾 captureDraftSnapshot），
        //随后本清点把首条 ids 从草稿无同步抹掉：草稿空 ids≠含 ids 基线 → refreshDirty
        //误报 dirty，切行/切树误弹三选一；即时保存开启时任一草稿改动经
        //scheduleImmediateSave→commitEdit(true) 不完整分支 target.ids=空 → 完整首条
        //记录被降级待定义（P08 拦截仅覆盖非即时通道，数据破坏通道在最新代码上真实
        //开放）。重排后：重载路径 activateRecord 回填拾取序+重捕基线即"清旧拾取"的
        //正确同步语义（先清后回填，清点对重载路径等效 no-op）；镜像空/换会话路径
        //（无重载激活）行为与修前一致。清点与基线同步不变量：清拾取点要么不清，
        //要么清后重捕基线——本函数唯一清点现已满足
        if (wasPost != _isCurrPostViewport)
            _pickedIds.clear();

        //上下文切换（前/后处理切换或后处理数据库变化）后旧记录对象编号不再可靠，清空重建
        //（P04：caseId 变化已在会话分支重载过，此处不重复重载）
        if (!caseSwitchReloaded && !_records.isEmpty() && (wasPost != _isCurrPostViewport ))
            loadMeasureCache();

        _isCurrStateValid = true;

        exitPickMode();
    }

    bool mPostMeasureTool::nodeCoordinate(int nodeId, QVector3D& out)
    {
        out = QVector3D();
        if (!_isCurrStateValid || nodeId < 0)
            return false;

        if (_isCurrPostViewport) {
            if (_postRend == nullptr) return false;

            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(_postRend);
            // S6 第4轮重接（X1 件2 截断恢复）：旧链 db 模型表+位移表读（getModelData/
            // getDisplacementDataByFrameID+nodeidmap 折号）随 mPostDataBase 退役，改经
            // q 门面同语义直读（05-接口对照正表 §节点族：getVectorById→
            // q.node(真实号).position(f)、getDisplacementDataByFrameID→
            // q.node(真实号).displacement(f)——基准+位移=旧 nodeCoordinate 口径，
            // 真实位移不受显示变形系数影响；号域=真实号（拾取序域），q 内部折连续号）。
            // q 空=该 db 无桥会话（native/vtk 语料、201/202 旧格式单文件链）→ 取不到
            // 坐标按旧"modeldata==nullptr"失败路径同语义返回 false。
            const int frameId = (guidata != nullptr) ? guidata->_cloudFrame : -1;
            const auto q = MIOFile::findPostCorpusQuery(QString());
            if (frameId < 0 || !q || !q->valid())
                return false;
            MxPostStruct::Vec3 pv;
            if (!q->node(nodeId).position(frameId, pv))
                return false;
            out = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                            static_cast<float>(pv.z))
                + toQVector3D(q->node(nodeId).displacement(frameId));
            return true;
        }
        else {
            // 前处理
            ModelData::mModelData* modelData = getCVM->getModelData();
            if (!modelData || !modelData->getGeoManager()) return false;

            auto points = modelData->getGeoEngineDataMgr()->engine().geoCalculate().CalculateVertexAttr({ nodeId });
            if (points.size() > 0)
            {
                out = points[0].m_coor;
                return true;
            }
            return false;
        }
    }

    //mxr::SelectionInfoType::GeoPoint（前处理几何点；P25：后处理分支随 FR-32 化简删除，
    //唯一调用点 slot_finishPick 已在后处理早退之后）
    int mPostMeasureTool::getPickResultID(mxr::SelectionInfoType selType)
    {
        if (!_isCurrStateValid) return -1;

        if (_preRend == nullptr) return -1;
        auto sc = _preRend->getSelectionCaculator();
        if (sc == nullptr) return -1;

        const auto& nodes_itr = sc->getGeoSelectInfo();
        if (nodes_itr.empty()) return -1;

        auto it = nodes_itr.find(selType);
        if (it == nodes_itr.end() || it->second.empty()) return -1;

        return it->second[0].id;
    }

    bool mPostMeasureTool::getPickResultIDs(mxr::SelectionInfoType selType, std::vector<int>& outAllIds)
    {
        outAllIds.clear();

        if (!_isCurrStateValid) return false;

        //P25（FR-32 化简）：后处理收割改走控制器 syncPicksFromController，本函数唯一
        //调用点 slot_finishPick 在后处理早退之后=仅前处理可达，后处理分支删除
        if (_preRend == nullptr) return false;
        mxr::SelectionDataContainer* _selectionContainer = _preRend->getSelectionContainer();
        if (_selectionContainer) {
            mxr::mGeoSelectData* _meshSelData = _selectionContainer->getGeoSelectData();
            if (_meshSelData) {
                outAllIds = _meshSelData->getSelectDataByType(selType);
            }
        }

        return true;
    }

    int mPostMeasureTool::currentCalcKind() const
    {
        const int i = _comboBox ? _comboBox->currentIndex() : -1;
        if (i < 0 || i >= kMeasureDataCount)
            return -1;
        return kMeasureDataDefs[i].calc;
    }

    int mPostMeasureTool::requiredNodeCount() const
    {
        const int calc = currentCalcKind();
        return calc < 0 ? 1 : nodesForCalc(calc);
    }

    QString mPostMeasureTool::typeName(int typeIndex, int lang) const
    {
        if (typeIndex < 0 || typeIndex >= kMeasureDataCount)
            return QString();
        return lang == 0 ? QString::fromUtf8(kMeasureDataDefs[typeIndex].cn)
            : QString::fromLatin1(kMeasureDataDefs[typeIndex].en);
    }

    double mPostMeasureTool::measurePrimaryValue(const MeasureRecord& rec) const
    {
        //结构修：记录存创建帧原始结果——向量类分支（0两点距离/2位置/3相对位移）
        //raw={X,Y,Z}，按幅值分量组合取值；1增量距离已对齐 HyperView 标量口径
        //（间距差 d(t)−d(t0)，无幅值组合）；标量类 raw={值}。
        //幅值"关"返回 0（文本层据此省略数值）。
        //评审 C-1 ③：v13 幅值取数改道 rec.params（showMagnitude/magnitudeType），
        //magnitudeType 0-3 经 +1 映射旧组件枚举（1X+Y+Z/2XY/3XZ/4YZ）
        const bool vectorClass = (rec.page == 0 || rec.page == 2 || rec.page == 3);
        if (vectorClass)
        {
            const QVector3D v(float(rec.rawValues.value(0)), float(rec.rawValues.value(1)),
                float(rec.rawValues.value(2)));
            return magnitudeOverComponents(v,
                rec.params.showMagnitude ? rec.params.magnitudeType + 1 : 0);
        }
        return rec.rawValues.isEmpty() ? 0.0 : rec.rawValues.at(0);
    }

    QString mPostMeasureTool::measurePrimaryText(const MeasureRecord& rec, int lang) const
    {
        const LabelSettings& lb = rec.labels;
        auto fmt = [&lb](double v) {
            return lb.scientific ? QString::number(v, 'e', lb.precision)
                : QString::number(v, 'f', lb.precision);
        };
        //角度类：值存度，显示随角度单位设置换算并带单位（增量/相对角度同样生效）
        if (rec.page == 4 || rec.page == 5 || rec.page == 6)
        {
            const double a = lb.radians ? qDegreesToRadians(rec.rawValues.value(0))
                : rec.rawValues.value(0);
            return fmt(a) + (lb.radians
                ? (lang == 0 ? QString::fromUtf8(" 弧度") : QString(" rad"))
                : (lang == 0 ? QString::fromUtf8(" 度") : QString(" deg")));
        }
        //向量类（0/2/3）：幅值关不显示数值；显示前缀（0.40 裁定）=幅值标注
        //开关：开 → "Mag = v"，关 → 裸值。1增量距离为标量口径，无幅值组合。
        //评审 C-1 ③：幅值标注取 params.magnitudeType+1 映射（Mag/XY/XZ/YZ）
        if (rec.page == 0 || rec.page == 2 || rec.page == 3)
        {
            if (!rec.params.showMagnitude)
                return QString();
            const QString v = fmt(measurePrimaryValue(rec));
            if (!lb.prefix)
                return v;
            return QString("%1 = %2").arg(magnitudeTag(rec.params.magnitudeType + 1), v);
        }
        return fmt(measurePrimaryValue(rec));
    }

    QString mPostMeasureTool::formatMeasureText(const MeasureRecord& rec, int lang) const
    {
        //结果全文按记录标签设置现场格式化（列表 tooltip/详情/状态行同源）
        const LabelSettings& lb = rec.labels;
        auto fmt = [&lb](double v) {
            return lb.scientific ? QString::number(v, 'e', lb.precision)
                : QString::number(v, 'f', lb.precision);
        };
        const QString primary = measurePrimaryText(rec, lang);
        const QVector3D v(float(rec.rawValues.value(0)), float(rec.rawValues.value(1)),
            float(rec.rawValues.value(2)));
        switch (rec.page)
        {
        case 0:
        {
            //评审 C-1 ②：距离类 tooltip 三分量行按 params.displayX/Y/Z 门控显隐
            QStringList lines;
            lines << (lang == 0 ? QString::fromUtf8("距离:%1").arg(primary)
                : QString("Distance:%1").arg(primary));
            if (rec.params.displayX)
                lines << (lang == 0 ? QString::fromUtf8("X轴距离:%1").arg(fmt(std::fabs(v.x())))
                    : QString("DX:%1").arg(fmt(std::fabs(v.x()))));
            if (rec.params.displayY)
                lines << (lang == 0 ? QString::fromUtf8("Y轴距离:%1").arg(fmt(std::fabs(v.y())))
                    : QString("DY:%1").arg(fmt(std::fabs(v.y()))));
            if (rec.params.displayZ)
                lines << (lang == 0 ? QString::fromUtf8("Z轴距离:%1").arg(fmt(std::fabs(v.z())))
                    : QString("DZ:%1").arg(fmt(std::fabs(v.z()))));
            return lines.join('\n');
        }
        case 1:
            //FR-27 D1-1：语义改逐时间步增量（HyperView incremental），基准括注随
            //语义更正（"增量距离"类型文案不变，裁定口径）
            return lang == 0 ? QString::fromUtf8("增量距离:%1（相对上一步）").arg(primary)
                : QString("Delta Distance:%1 (vs previous step)").arg(primary);
        case 2:
        {
            //评审 C-1 ①：坐标分量勾选决定位置逐行 X/Y/Z 显隐（与 3D 标签同源）
            QStringList lines;
            lines << (lang == 0 ? QString::fromUtf8("位置:") : QString("Position:"));
            if (rec.params.displayX)
                lines << QString("X:%1").arg(fmt(v.x()));
            if (rec.params.displayY)
                lines << QString("Y:%1").arg(fmt(v.y()));
            if (rec.params.displayZ)
                lines << QString("Z:%1").arg(fmt(v.z()));
            return lines.join('\n');
        }
        case 3:
            return lang == 0 ? QString::fromUtf8("相对位移:%1").arg(primary)
                : QString("Rel. Displacement:%1").arg(primary);
        case 4:
            return lang == 0 ? QString::fromUtf8("相对角度:%1").arg(primary)
                : QString("Rel. Angle:%1").arg(primary);
        case 5:
            return lang == 0 ? QString::fromUtf8("角度:%1").arg(primary)
                : QString("Angle:%1").arg(primary);
        case 6:
            return lang == 0 ? QString::fromUtf8("增量角度:%1").arg(primary)
                : QString("Delta Angle:%1").arg(primary);
        case 7:
            return lang == 0 ? QString::fromUtf8("半径:%1").arg(primary)
                : QString("Radius:%1").arg(primary);
        case 8:
        {
            //P0 对齐 HyperView Contour measure：显示当前激活云图变量的节点值
            //（创建帧快照+变量名；变量名缺失时退化为纯值）
            if (rec.varName.isEmpty())
                return lang == 0 ? QString::fromUtf8("节点云图:%1").arg(primary)
                    : QString("Contour:%1").arg(primary);
            return lang == 0 ? QString::fromUtf8("节点云图:%1（%2）").arg(primary, rec.varName)
                : QString("Contour:%1 (%2)").arg(primary, rec.varName);
        }
        case 13:
        {
            //FR-33 单元云图：与 case 8 同构（主值+变量名快照）。值 NaN（激活变量
            //非单元域的创建快照/空 raw）→ 返回空串（无 tooltip/详情值，B-5 无占位
            //文案口径——不显示"nan"假值）
            if (rec.rawValues.isEmpty() || std::isnan(rec.rawValues.at(0)))
                return QString();
            if (rec.varName.isEmpty())
                return lang == 0 ? QString::fromUtf8("单元云图:%1").arg(primary)
                    : QString("Element Contour:%1").arg(primary);
            return lang == 0 ? QString::fromUtf8("单元云图:%1（%2）").arg(primary, rec.varName)
                : QString("Element Contour:%1 (%2)").arg(primary, rec.varName);
        }
        case 9:
            return lang == 0 ? QString::fromUtf8("路径长度:%1").arg(primary)
                : QString("Path Length:%1").arg(primary);
        case 10:
            return lang == 0 ? QString::fromUtf8("最小距离:%1").arg(primary)
                : QString("Minimum Distance:%1").arg(primary);
        case 11:
            return lang == 0 ? QString::fromUtf8("体积:%1").arg(primary)
                : QString("Volume:%1").arg(primary);
        case 12:
            return lang == 0 ? QString::fromUtf8("面积:%1").arg(primary)
                : QString("Area:%1").arg(primary);
        }
        return QString();
    }

    QString mPostMeasureTool::formatMeasureLabelLines(const MeasureRecord& rec, int lang) const
    {
        //3D 标签文本（0.40 语义 + Q7/S6 BUG-05 修订）：
        //  单节点测量（位置/节点云图）：首行=拾取节点号，受"显示编号"口径（showId）
        //  控制——Q7=A 默认不显示编号，旧"恒显，用户要求"口径随标签弹窗下线废止；
        //  可并名称（显示名称开关）；位置其后按幅值分量逐行取值（显示前缀开带
        //  "X = "标注，关为裸值），节点云图为值（FR-26：值行由□结果值
        //  params.showContourValue 门控——关=仅首行，开=首行+值）
        //  单单元测量（单元云图，FR-33）：首行同构=#id/名称/单元号，值行同由
        //  □结果值门控；值 NaN（激活变量非单元域）整行省略（B-5）
        //  多节点测量：标题=#记录序号（显示编号）+测量项命名（显示名称）+主值；
        //  各拾取节点旁的节点号小标签恒显（updateMeasureAnnotations 绘制）
        const LabelSettings& lb = rec.labels;
        auto fmt = [&lb](double v) {
            return lb.scientific ? QString::number(v, 'e', lb.precision)
                : QString::number(v, 'f', lb.precision);
        };
        //R3-L4（审计）：head/值分隔符随语言——英文态用半角": "（旧实现恒全角"："，
        //英文标签形如 "Angle：35.0 deg" 中西混排）
        const QString labelColon = (lang == 0) ? QString::fromUtf8("：") : QStringLiteral(": ");
        //FR-24：角度值文本（度→记录角度单位换算+单位后缀，与 measurePrimaryText
        //角度分支同口径），head 尾真实角度与投影行共用
        auto fmtAngle = [&lb, lang, &fmt](double deg) {
            const double a = lb.radians ? qDegreesToRadians(deg) : deg;
            return fmt(a) + (lb.radians
                ? (lang == 0 ? QString::fromUtf8(" 弧度") : QString(" rad"))
                : (lang == 0 ? QString::fromUtf8(" 度") : QString(" deg")));
        };

        if (rec.page == 2 || rec.page == 8 || rec.page == 13)
        {
            QStringList headParts;
            if (lb.showId)
                headParts << QString("#%1").arg(rec.id);	//显示编号：与多节点测量同口径
            if (lb.showName)
                headParts << rec.name;
            if (lb.showId && !rec.ids.isEmpty())
                headParts << QString::number(rec.ids.first());	//首行节点号/单元号（page13 单元真实号，FR-33；BUG-05：随显示编号口径，默认不显示）
            QString first = headParts.join(' ');
            QStringList lines;
            if (!first.isEmpty())
                lines << first;

            if (rec.page == 8 || rec.page == 13)
            {
                //FR-26（12-技术方案 §3.1）：值行由□结果值 params.showContourValue
                //真实消费门控——该复选是云图类型唯一显示数据复选（行显隐矩阵仅
                //云图类型显示），此前仅存快照/写回链零消费（对照 showTrueAngle/
                //centerX/showPathValue 均已消费）。关=仅首行（#id/名称/节点号按
                //labels 快照，head 兜底既有逻辑不动），开=首行+当前帧值。toggle
                //经既有 dirty→（即时保存）commitEdit 完整分支写回 params→
                //updateMeasureAnnotations 重建（calc 8 无求解成本，零新分支）；
                //节点标记/锚点/autoHide 属显示本体不随复选消失（复选族只门控
                //标注内容，FR-25 半径线口径同模式）。tooltip/详情（formatMeasure
                //Text case 8）为回归保护对象不随门控（Q6=B）
                //FR-33：单元云图（page 13）同构复用本门——值 NaN（激活变量非单元
                //域，创建快照占位）值行整行省略（B-5，无 nan 假值上屏）
                if (rec.params.showContourValue)
                {
                    //page 13 值 NaN（FR-33 变量类型守卫：激活变量非单元域的创建
                    //快照）整行省略（B-5，无 nan 假值上屏）；page 2/8 不经 NaN
                    //守卫（无 NaN 通道），行为逐位不变
                    const bool valUsable = (rec.page != 13)
                        || (!rec.rawValues.isEmpty()
                            && !std::isnan(rec.rawValues.at(0)));
                    if (valUsable)
                    {
                        const QString v = measurePrimaryText(rec, lang);
                        if (!v.isEmpty())
                            lines << v;
                    }
                }
            }
            else if (rec.page == 2)
            {
                //评审 C-1 ①：位置 3D 标签逐行 X/Y/Z 由 params.displayX/Y/Z 门控
                //（直接替换原 labels.magnitude 位掩码判断——新模型位置类型无幅值行）
                const QVector3D v(float(rec.rawValues.value(0)), float(rec.rawValues.value(1)),
                    float(rec.rawValues.value(2)));
                if (rec.params.displayX)
                    lines << (lb.prefix ? QString("X = %1").arg(fmt(v.x())) : fmt(v.x()));
                if (rec.params.displayY)
                    lines << (lb.prefix ? QString("Y = %1").arg(fmt(v.y())) : fmt(v.y()));
                if (rec.params.displayZ)
                    lines << (lb.prefix ? QString("Z = %1").arg(fmt(v.z())) : fmt(v.z()));
            }
            if (lines.isEmpty())
                lines << (lb.showId ? QString("#%1").arg(rec.id) : QString());
            return lines.join('\n');
        }

        //FR-36（2026-11-25）：节点路径通用主标签（测量名+总长 head 行）**暂时退场**
        //（用户指令②：暂时关闭通用 3D 测量名与总长显示），仅保留 _pn 逐节点
        //ID/d/v 标注（updateMeasureAnnotations pathNodeKey 链）。空文本=X12 口径
        //（不提交标签框、旧条目随尾部回收链清除）。登记"暂时关闭"口径：后续可能
        //恢复——恢复=删除本分支即可（head/主值构造在下方通用路径原样保留）。
        //tooltip/详情（formatMeasureText case 9）/曲线（plotRecords）不经此分支
        //零回归；pathPreserve/保存链零关联
        if (rec.page == 9)
            return QString();

        QString head;
        if (lb.showId)
            head += QString("#%1 ").arg(rec.id);
        if (lb.showName)
            head += rec.name;
        head = head.trimmed();
        //FR-27 D1-4 相对位移（calc 3）标注多行：head 行尾=幅值主值（□显示幅值
        //门控——本类型幅值行矩阵在显（距离类），消费按现状 measurePrimaryText
        //口径不动）；距离分量 X/Y/Z 独立行（□距离分量X/Y/Z 逐个门控，前缀开=
        //"X = 值"、关=裸值，同位置测量 lb.prefix 口径；带号分量=位移向量语义，
        //与 3D 标注位置行同源，区别于两点距离 tooltip 的 fabs 距离语义）。
        //raw 缺元素（旧 3 元素以下快照存量记录）对应行省略（B-5）。分量行是显示
        //门控非新字段（params.displayX/Y/Z 既有复选位+快照链闭合），toggle 经
        //commitEdit 既有链写回后重建标注；tooltip/详情（formatMeasureText case 3
        //单行）与曲线通道不经此分支零回归。增量距离/最小距离的分量/幅值复选
        //维持占位登记不加消费（标量类型无分量语义，01 §8 FR-27 裁定⑤）
        if (rec.page == 3)
        {
            QStringList lines;
            if (rec.params.showMagnitude)
            {
                const QString mv = measurePrimaryText(rec, lang);
                if (!mv.isEmpty())
                    lines << (head.isEmpty() ? mv : head + labelColon + mv);
            }
            else if (!head.isEmpty())
            {
                lines << head;
            }
            if (rec.rawValues.size() >= 3)
            {
                const bool compOn[3] = { rec.params.displayX, rec.params.displayY,
                                         rec.params.displayZ };
                for (int i = 0; i < 3; ++i)
                {
                    if (!compOn[i])
                        continue;	//未勾选：该行不出现（B-5 无占位文案）
                    lines << (lb.prefix
                        ? QString("%1 = %2").arg(QString(QChar('X' + i)),
                                                 fmt(rec.rawValues.at(i)))
                        : fmt(rec.rawValues.at(i)));
                }
            }
            if (lines.isEmpty())
                lines << (lb.showId ? QString("#%1").arg(rec.id) : QString());
            return lines.join('\n');
        }
        //距离分量可见效果修复①（2026-11-25，诊断结论①）：两点距离（calc 0）3D
        //主标签补 DX/DY/DZ 分量行——此前□距离分量X/Y/Z 唯一消费面=hover tooltip/
        //复核弹窗（formatMeasureText case 0），3D 主标签无分量行→勾选无可见效果。
        //head 行尾=幅值主值段（□显示幅值+幅值类型下拉门控，measurePrimaryText
        //既有口径不变）；分量行与 calc3 相对位移（FR-27 D1-4）同构：前缀开=
        //"X = 值"、关=裸值，带号（轴向差可负语义，区别于 tooltip 的 fabs 距离
        //语义，tooltip/详情既有门控不动）、无单位、精度/科学计数随 labels 快照、
        //B-5 缺元素省行。与 calc3 分量行的唯一差异=数值语义：raw={X,Y,Z} 即
        //(p₂+u₂)−(p₁+u₁) 轴向差（创建 buildRecordFromInput /换帧 recordForFrame
        //case 0 既有双写点，零新计算只补显示行）。原"向量类幅值关仅标题"早退
        //（评审 C-1 ③/X3 第2轮R1'：0/2/3）随 2/3 专属分支与本分支落位后无到达
        //面，撤除——幅值关=仅 head 段（或标题兜底），分量行独立于幅值门控
        //（calc3 同款）；1 增量距离仍按 FR-27 裁定⑤占位（标量无分量行，幅值关
        //落函数尾部主值行口径不变）
        if (rec.page == 0)
        {
            QStringList lines;
            if (rec.params.showMagnitude)
            {
                const QString mv = measurePrimaryText(rec, lang);
                if (!mv.isEmpty())
                    lines << (head.isEmpty() ? mv : head + labelColon + mv);
            }
            else if (!head.isEmpty())
            {
                lines << head;
            }
            if (rec.rawValues.size() >= 3)
            {
                const bool compOn[3] = { rec.params.displayX, rec.params.displayY,
                                         rec.params.displayZ };
                for (int i = 0; i < 3; ++i)
                {
                    if (!compOn[i])
                        continue;	//未勾选：该行不出现（B-5 无占位文案）
                    lines << (lb.prefix
                        ? QString("%1 = %2").arg(QString(QChar('X' + i)),
                                                 fmt(rec.rawValues.at(i)))
                        : fmt(rec.rawValues.at(i)));
                }
            }
            if (lines.isEmpty())
                lines << (lb.showId ? QString("#%1").arg(rec.id) : QString());
            return lines.join('\n');
        }
        //FR-24 相对角度（calc 4）标注多行（10-相对角度测量-技术方案 §3.2）：
        //head 行尾=真实角度主值（□真实角度门控，数值+单位随记录角度单位快照）；
        //投影角 X/Y/Z 各自独立行（□投影角度X/Y/Z 逐个门控，前缀开="X = 值"、
        //关=裸值，同位置测量 lb.prefix 口径）。raw 4 元素 {真实,投影X,投影Y,投影Z}：
        //投影行 NaN（位移增量零向量/平行法向轴等退化无定义）或缺元素（旧 1 元素
        //快照存量记录）整行省略（B-5）；head 行恒在，不出现空标签。四复选只门控
        //标注行显隐、计算全量恒做——toggle 经 commitEdit 既有链写回后重建标注，
        //主值/曲线通道（formatMeasureText case 4 单行/plotRecords）不经此分支零回归
        if (rec.page == 4)
        {
            QStringList lines;
            if (rec.params.showTrueAngle)
            {
                const QString tv = fmtAngle(rec.rawValues.value(0));
                lines << (head.isEmpty() ? tv : head + labelColon + tv);
            }
            else if (!head.isEmpty())
            {
                lines << head;
            }
            if (rec.rawValues.size() >= 4)
            {
                const double proj[3] = { rec.rawValues.at(1), rec.rawValues.at(2),
                                         rec.rawValues.at(3) };
                const bool projOn[3] = { rec.params.angleProjectionX,
                                         rec.params.angleProjectionY,
                                         rec.params.angleProjectionZ };
                for (int i = 0; i < 3; ++i)
                {
                    if (!projOn[i] || std::isnan(proj[i]))
                        continue;	//未勾选或退化无定义：该行不出现（B-5 无占位文案）
                    lines << (lb.prefix
                        ? QString("%1 = %2").arg(QString(QChar('X' + i)), fmtAngle(proj[i]))
                        : fmtAngle(proj[i]));
                }
            }
            if (lines.isEmpty())
                lines << (lb.showId ? QString("#%1").arg(rec.id) : QString());
            return lines.join('\n');
        }
        //FR-25 圆半径（calc 7）标注多行（11-圆半径测量-技术方案 §3.2）：
        //head 行尾=半径主值（□半径 params.showRadius 门控，fmt 同既有精度/科学
        //计数口径，长度量不带单位——同两点距离主值口径）；圆心坐标 X/Y/Z 独立行
        //（□圆心坐标X/Y/Z 逐个门控，前缀开="X = 值"、关=裸值，同位置测量口径，
        //坐标量不带单位）。raw 4 元素 {R,圆心X/Y/Z}：圆心行 NaN（三点共线/重合
        //退化）或缺元素（旧 1 元素快照存量记录）整行省略（B-5）；head 行恒在，
        //不出现空标签。主标签锚=圆心（圆心标记侧，HyperView 口径——见
        //updateMeasureAnnotations page7 分支），主值/曲线通道（formatMeasureText
        //case 7 单行/plotRecords）不经此分支零回归
        if (rec.page == 7)
        {
            QStringList lines;
            //head 与 head：半径值同行互斥（□半径门控值段；FR-24 head 行同款结构，
            //不产生"名称"与"名称：值"两行重复）
            if (rec.params.showRadius)
            {
                const QString rv = fmt(rec.rawValues.value(0));
                lines << (head.isEmpty() ? rv : head + labelColon + rv);
            }
            else if (!head.isEmpty())
            {
                lines << head;
            }
            if (rec.rawValues.size() >= 4)
            {
                const double cen[3] = { rec.rawValues.at(1), rec.rawValues.at(2),
                                        rec.rawValues.at(3) };
                const bool cenOn[3] = { rec.params.centerX, rec.params.centerY,
                                        rec.params.centerZ };
                for (int i = 0; i < 3; ++i)
                {
                    if (!cenOn[i] || std::isnan(cen[i]))
                        continue;	//未勾选或退化无定义：该行不出现（B-5 无占位文案）
                    lines << (lb.prefix
                        ? QString("%1 = %2").arg(QString(QChar('X' + i)), fmt(cen[i]))
                        : fmt(cen[i]));
                }
            }
            if (lines.isEmpty())
                lines << (lb.showId ? QString("#%1").arg(rec.id) : QString());
            return lines.join('\n');
        }
        return (head.isEmpty() ? QString() : head + labelColon)
            + measurePrimaryText(rec, lang);
    }

    bool mPostMeasureTool::buildRecordFromInput(MeasureRecord& rec)
    {
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int typeIdx = _comboBox ? _comboBox->currentIndex() : -1;
        if (typeIdx < 0 || typeIdx >= kMeasureDataCount)
            return false;
        const MeasureDataDef* def = &kMeasureDataDefs[typeIdx];
        const int calc = def->calc;
        const QString typeText = typeName(typeIdx, lang);

        // P4-b T2 换源：本函数的后处理数据读（节点坐标/首帧基准位移/云图值/号映射）
        // 改经 q，按面板持有的 db 领一次。S6 第4轮重接（X1 件2 截断恢复）起 q 空=
        // 该 db 无桥会话（native/vtk 语料、201/202 旧格式单文件链）时各读点走失败
        // 路径（nodeCoordinate false→警示、云图值取不到→状态行提示）——旧 db 兜底
        // 随 mPostDataBase 退役已无回落面；前处理分支不消费 q（几何引擎取坐标），
        // 不受影响。
        const auto q = MIOFile::findPostCorpusQuery(QString());
        const bool qOk = (q && q->valid());

        //delta/云图类需要结果帧数据（仅后处理；FR-33 单元云图同属云图族）
        const bool needResult = (calc == 1 || calc == 3 || calc == 4 || calc == 6 || calc == 8
            || calc == 13);
        if (needResult && !_isCurrPostViewport)
        {
            setStatusLabel(lang == 0 ? QString::fromUtf8("「%1」需结果数据，仅后处理可用。").arg(typeText)
                : QString("\"%1\" needs result data; post-processing only.").arg(typeText));
            return false;
        }

        if (_pickedIds.size() < def->nodes)
        {
            const bool elemDomain = (calc == 11 || calc == 12 || calc == 13);	//13 单元云图（FR-33）：单元拾取域措辞
            setStatusLabel(lang == 0
                ? (elemDomain ? QString::fromUtf8("请先选择单元。") : QString::fromUtf8("请先选择节点。"))
                : (elemDomain ? QString("Please pick elements first.") : QString("Please pick nodes first.")));
            return false;
        }

        //当前帧位置（FR-33：单元云图为单元引用域，不走节点位置读——ids[0]=单元真实
        //号与节点号域不同，按节点读会错位/误报不可用；其值链=单元域值面直读 case 13）
        QVector<QVector3D> c;
        if (calc != 13)
        for (int id : _pickedIds)
        {
            QVector3D p;
            if (!nodeCoordinate(id, p))
            {
                MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！节点坐标不可用。" : "Measurement failure! Node coordinate unavailable.");
                return false;
            }
            c.append(p);
        }

        //delta 类：首帧位置基准（后处理第一帧；取不到时 calcValue 内退化为当前值）
        //S6 第4轮重接：旧链 db 帧表+模型表读（getCaseFrameNamesAndIDs→首个非空帧
        //getModelData/getDisplacementDataByFrameID）改经 q——首帧号取
        //q.frames().ids() 首元素（活跃帧号表升序，墓碑帧不在=旧"非空帧"同语义），
        //位置/位移同 nodeCoordinate 口径（q.node(rid).position+displacement）。
        //FR-27 D1-1/③：增量类（1/6）不再消费首帧 c0，改下方 cPrev 上一步基准
        QVector<QVector3D> c0;
        if (needResult && qOk && calc != 1 && calc != 6 && calc != 13)	//13 单元云图不消费节点基准（FR-33）
        {
            const std::vector<int> frameIds = q->frames().ids();
            if (!frameIds.empty())
            {
                const int f0 = frameIds.front();
                for (int id : _pickedIds)
                {
                    MxPostStruct::Vec3 pv;
                    QVector3D p;
                    if (q->node(id).position(f0, pv))
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                    c0.append(p + toQVector3D(q->node(id).displacement(f0)));
                }
            }
        }

        //FR-27 D1-1/③：增量类（1/6）上一步基准位置——当前显示帧（nodeCoordinate
        //同款 _cloudFrame 口径）在活跃帧表中的前一个帧（帧序相邻）；当前帧为首帧
        //或不在活跃帧表（帧缺失）→ cPrev 空，calcValue 内退化为当前值=增量 0
        QVector<QVector3D> cPrev;
        if ((calc == 1 || calc == 6) && qOk)
        {
            mPostGUIData* gdInc = (_postRend != nullptr)
                ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            const int curFrame = gdInc ? gdInc->_cloudFrame : -1;
            const std::vector<int> frameIds = q->frames().ids();
            const auto it = std::find(frameIds.begin(), frameIds.end(), curFrame);
            if (curFrame >= 0 && it != frameIds.end() && it != frameIds.begin())
            {
                const int fp = *std::prev(it);
                for (int id : _pickedIds)
                {
                    MxPostStruct::Vec3 pv;
                    QVector3D p;
                    if (q->node(id).position(fp, pv))
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                    cPrev.append(p + toQVector3D(q->node(id).displacement(fp)));
                }
            }
        }

        rec.typeIndex = typeIdx;
        rec.page = calc;
        rec.ids = _pickedIds;
        //M-M2：创建域随视口入账（前处理创建的记录切后处理视口后引用域错配，
        //3D 标注守卫不画——updateMeasureAnnotations drawable 门消费）
        rec.createdInPost = _isCurrPostViewport;
        //rec.source：旧= _postDB->getName()（来源库名绘制过滤）；前轮口径——source
        //已随消费链退役（标注 drawable 不再按来源过滤），保持默认空串。

        //体积/面积：引擎按拾取对象（网格单元/几何体、面）计算，不走节点位置
        if (calc == 11 || calc == 12)
        {
            //v13 快照单一写点（评审建议 08/C-2）：创建/保存同路——类型参数 UI 勾选态
            //+ 显示样式合成快照（三复选底座+样式框覆盖+标签色草稿）随记录保存
            auto applySnapshot = [this, &rec]() {
                rec.params = gatherTypeParamsFromUi();
                rec.labels = gatherStyleFromUi();
            };
            double value = 0.0;
            std::vector<int> objIds(_pickedIds.cbegin(), _pickedIds.cend());
            if (_isCurrPostViewport && calc == 11)
            {
                //S6 第4轮重接：后处理体积累旧口 db CaluElementsVolumeByFrame 随
                //mPostDataBase 退役，q 门面无对等口（05 正表无此行、q v1.x 冻结面
                //无单元体积累）——按断供纪律显式失败（沿用旧 _postDB==nullptr 同款
                //警示文案，不静默、不崩），恢复点随 06-断供与恢复点.md 另批补口。
                //FR-31 后面积已改单元面口径在下方 calc 12 后处理分支放行，仅体积维持拦截
                MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！结果数据不可用。" : "Measurement failure! Result data unavailable.");
                return false;
            }
            else if (calc == 11)
            {
                ModelData::mModelData* modelData = getCVM->getModelData();
                if (modelData == nullptr || modelData->getGeoManager() == nullptr)
                {
                    MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！几何数据不可用。" : "Measurement failure! Geometry unavailable.");
                    return false;
                }
                {//【OCC摘除·集成】原 getGeoManager()->GetSolidVolume → 引擎 CalculateSolidAttr 求和
                value = 0.0;
                auto attrs = modelData->getGeoEngineDataMgr()->engine().geoCalculate().CalculateSolidAttr(objIds);
                for (const auto& attr : attrs)
                    if (attr.m_volume > 0) value += attr.m_volume;
            }
            }
            else if (_isCurrPostViewport)
            {
                //FR-31（13-技术方案 §2.2-D）：后处理面积=拾取面片三角汤按创建帧
                //坐标（基准+真实位移，与路径长度/云图值同口径）逐三角形求向积和。
                //面汤=拾取时经 getCellFaceBySurfaceId 直译+getNodeIdsBySurfaceId
                //收集（FR-32 控制器收割面分支 syncPicksFromController，帧无关真实号
                //直存草稿平行表）；台账
                //缺失（旧缓存重载记录重存/非 V2 代理拾取空手）=显式失败，不静默落
                //假值。部分面无效（节点读失败）跳过、全无效=失败（⑥退化口径）
                if (_pickedFaceNodes.isEmpty() || _pickedFaceNodes.size() != _pickedIds.size())
                {
                    MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！单元面数据不可用（请重新拾取单元面）。" : "Measurement failure! Cell-face data unavailable (re-pick cell faces).");
                    return false;
                }
                mPostGUIData* gdArea = (_postRend != nullptr)
                    ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
                const int areaFrame = (gdArea != nullptr) ? gdArea->_cloudFrame : -1;
                double sum = 0.0;
                int validFaces = 0;
                for (const QList<int>& soup : _pickedFaceNodes)
                {
                    double a = 0.0;
                    if (faceSoupAreaAtFrame(q, areaFrame, soup, a))
                    {
                        sum += a;
                        ++validFaces;
                    }
                }
                if (validFaces == 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！结果数据不可用。" : "Measurement failure! Result data unavailable.");
                    return false;
                }
                value = sum;
            }
            else
            {
                ModelData::mModelData* modelData = getCVM->getModelData();
                if (modelData == nullptr || modelData->getGeoManager() == nullptr)
                {
                    MechMainWindow::mFramelessMessageBox::warning(this, "Warning", lang == 0 ? "测量失败！几何数据不可用。" : "Measurement failure! Geometry unavailable.");
                    return false;
                }
                {//【OCC摘除·集成】原 getGeoManager()->GetFaceArea → 引擎 CalculateFaceAttr 求和
                value = 0.0;
                auto attrs = modelData->getGeoEngineDataMgr()->engine().geoCalculate().CalculateFaceAttr(objIds);
                for (const auto& attr : attrs)
                    if (attr.m_area > 0) value += attr.m_area;
            }
            }
            rec.rawValues = { double(value) };	//结构修：存原始值，显示时按标签设置格式化
            applySnapshot();	//体积/面积无专属参数行（Q1），通用显示样式快照生效
            return true;
        }

        //结构修：存创建帧原始结果（向量类={X,Y,Z}分量、标量类={值}、角度类存度），
        //显示文本由 formatMeasureText 按记录标签设置现场生成
        const QVector<QVector3D>& c0u = c0.size() >= c.size() ? c0 : c;
        QVector<double> raw;
        switch (calc)
        {
        case 0: { const QVector3D v = c[1] - c[0]; raw = { v.x(), v.y(), v.z() }; break; }
        case 1: raw = { calcValue(1, c, c0, 3, cPrev) }; break;	//FR-27 D1-1：逐时间步增量（与随帧/曲线严格同源——calcValue 单点）
        case 2: raw = { c[0].x(), c[0].y(), c[0].z() }; break;
        case 3: { const QVector3D v = (c[0] - c0u[0]) - (c[1] - c0u[1]); raw = { v.x(), v.y(), v.z() }; break; }
        case 4: raw = relativeAngleRaw(c, c0); break;	//度（FR-24 四元组：{真实角,投影X/Y,Z}，退化=NaN 省行）
        case 5: raw = { calcValue(5, c, c0, 3) }; break;	//度（FR-27 E1：创建帧改调 calcValue 同源构件——angleBetweenVectors 主值 0-180°，
                                                            //替换 getThreePointAngle 的 abs(dot) 补角口径（钝角报补角+换帧跳变，全工程唯一调用点随本批退役））
        case 6: raw = { calcValue(6, c, c0, 3, cPrev) }; break;	//度（FR-27③：逐时间步增量，与随帧/曲线严格同源）
        case 7: raw = circleCircumRaw(c); break;	//圆半径（FR-25 四元组 {R,圆心X/Y,Z}，退化圆心=NaN 省行）
        case 8:
        {
            //P0 对齐 HyperView Contour measure：当前激活云图变量在拾取节点处的值
            //（连续 ID 键查值，节点型结果才可用；变量名随记录快照，显示带出）
            //S6 第4轮重接：旧链 db 值表/变量名读（getResultDataByFrameID 的
            //flag≠0 节点域门+getResultVarNameByFrameID）改经 q 登记值面——
            //value(frame).varType()=旧 resultFlag（0 节点/1 单元同源，mPost3DResult
            //q3* 件同款先例）、at(连续号)=旧 frameVals.value(cId)、
            //valueSelectionFor(frame).variable=旧 _resultVarNames 读侧。
            mPostGUIData* gd = (_postRend != nullptr) ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            const int frameId = gd ? gd->_cloudFrame : 0;
            int resultFlag = -1;
            double cloudVal = 0.0;
            bool haveVal = false;
            if (qOk && frameId >= 0)
            {
                const auto view = q->value(frameId);
                resultFlag = view.varType();
                const int cId = q->node(_pickedIds.at(0)).continuousId();
                if (resultFlag == 0 && cId >= 0 && !view.empty())
                {
                    cloudVal = double(view.at(cId));
                    haveVal = true;
                }
            }
            if (resultFlag != 0 || !haveVal)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("当前云图为单元结果或无节点值，节点云图测量不可用。")
                    : QString("Nodal contour unavailable: current result is element data or has no nodal values."));
                return false;
            }
            postbridge::PostCorpusQuery::ValueSelectionEntry sel;
            if (qOk && q->valueSelectionFor(frameId, sel))
                rec.varName = QString::fromStdString(sel.variable);
            raw = { cloudVal };
            break;
        }
        case 13:
        {
            //FR-33 单元云图（节点云图 calc 8 对偶）：当前激活云图变量在拾取单元处的值
            //——单元域值面（varType==1）按真实单元号直读（FR-30 打通的读取口径；
            //ValueView::at 对缺值单元静默回 0，故经 rows 值表核对成员，无该单元=取值
            //失败）。ids[0] 语义=单元真实号（零新增字段，随注释声明）。变量类型守卫：
            //激活变量为节点型（varType!=1）时**不失败**——raw=NaN 占位（值行省行，
            //B-5 口径），记录仍落（ID 行/单元高亮/随帧跟踪有效；用户切活跃云图到单元
            //型变量后值行自愈跟随），创建时一次性状态行提示挂 commitEdit 保存文案处
            //（FR-25 退化提示同模式：buildRecordFromInput 内写提示会被保存文案覆盖）
            mPostGUIData* gdElem = (_postRend != nullptr) ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            const int frameIdEl = gdElem ? gdElem->_cloudFrame : 0;
            int elemVarType = -1;
            bool haveElemVal = false;
            double elemVal = 0.0;
            if (qOk && frameIdEl >= 0)
            {
                const auto view = q->value(frameIdEl);
                elemVarType = view.varType();
                const int rid = _pickedIds.at(0);
                if (elemVarType == 1 && !view.empty() && rid >= 0)
                {
                    for (const auto& kv : view.rows())
                    {
                        if (kv.first == rid)
                        {
                            elemVal = double(kv.second);
                            haveElemVal = true;
                            break;
                        }
                    }
                }
            }
            postbridge::PostCorpusQuery::ValueSelectionEntry selElem;
            if (qOk && q->valueSelectionFor(frameIdEl, selElem))
                rec.varName = QString::fromStdString(selElem.variable);
            raw = { haveElemVal ? elemVal
                                : std::numeric_limits<double>::quiet_NaN() };
            break;
        }
        case 9:
        {
            //FR-23（09 §2.1/G3）+FR-36 多节点升级（2026-11-25）：节点路径=相邻拾取
            //锚点依次 topo 最短路径求解拼接（N≥2；nodesForCalc(9)=2 语义=最少引用
            //数——P08 完整门 ≥2 不变）。锚点=拾取序全序列（rec.ids 不再归一两端；
            //旧两点记录 ids=[首,末] 是本口径 N=2 子集，语义逐位一致零回归）。
            //草稿缓存命中（拾取期增量求解 updateDraftNodePathCache，锚点序全等）
            //零重解直用——即时保存"边拾取边显示"每段只解一次；未命中（手动保存
            //补未解段/激活回填后改拾取）逐段求解拼接。失败分支（q 无效/任一段不
            //连通）：状态行写原因 + return false 不落记录——commitEdit 非即时阻断
            //保存、即时分支按 D7 落待定义（FR-23 裁定②延续）
            if (!qOk)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("节点路径求解不可用：结果数据不可用。")
                    : QString("Node path unavailable: result data is not accessible."));
                return false;
            }
            const QList<int> anchors = _pickedIds;
            mPostGUIData* gdPath = (_postRend != nullptr)
                ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            const int pathFrameId = gdPath ? gdPath->_cloudFrame : 0;
            QList<int> solvedPath;
            double pathLength = 0.0;
            const bool draftHit = (anchors.size() >= 2 && !_draftPathIds.isEmpty()
                && _draftPathAnchors == anchors);
            if (draftHit)
            {
                solvedPath = _draftPathIds;		//拾取期增量已解（FR-36）：零重解
                pathLength = _draftPathLength;
            }
            else
            {
                for (int k = 1; k < anchors.size(); ++k)
                {
                    QList<int> seg;
                    double segLen = 0.0;
                    if (!solveMeasureNodePath(q, pathFrameId, anchors.at(k - 1), anchors.at(k), seg, segLen))
                    {
                        //X10（第2轮R1'）段级化（FR-36）：点名不连通节点对，补下一步指引
                        setStatusLabel(lang == 0
                            ? QString::fromUtf8("节点 %1→%2 段在模型拓扑上不连通（孤岛/无效引用），请更换拾取后重新保存。")
                                .arg(anchors.at(k - 1)).arg(anchors.at(k))
                            : QString("Segment %1->%2 is not connected in the model topology (isolated/invalid). Pick different nodes and save again.")
                                .arg(anchors.at(k - 1)).arg(anchors.at(k)));
                        return false;
                    }
                    if (solvedPath.isEmpty())
                        solvedPath = seg;
                    else
                    {
                        solvedPath.reserve(solvedPath.size() + seg.size());
                        for (int i = 1; i < seg.size(); ++i)	//共享端点去重：段首=上一段尾
                            solvedPath.append(seg.at(i));
                    }
                    pathLength += segLen;
                }
            }
            rec.ids = anchors;				//拾取序全锚点（FR-36 多节点；两点=旧口径）
            rec.pathIds = solvedPath;		//路径序真实号（含首末），随记录持久（帧无关）
            raw = { pathLength };			//段长和（创建帧参考总长，主值口径不变=标量）
            break;
        }
        case 10:
        {
            //FR-27 D1-2：两两最近点对（i<j 全对欧氏距离取最小；2 节点与旧值逐位
            //一致零回归）——改调 calcValue 同源构件（与随帧/曲线严格同源，FR-04）
            raw = { calcValue(10, c, c0, 3) };
            break;
        }
        default:
            return false;
        }
        rec.rawValues = raw;
        //v13 快照单一写点（与体积/面积分支同口径）：params/labels 随记录保存（FR-09）
        rec.params = gatherTypeParamsFromUi();
        rec.labels = gatherStyleFromUi();
        return true;
    }

    QString mPostMeasureTool::recordObjectText(const MeasureRecord& rec, int lang) const
    {
        QStringList ids;
        for (int id : rec.ids)
            ids.append(QString::number(id));
        //按计算分支描述拾取对象（13 类型全为节点/单元拾取，无空分支）
        switch (rec.page)
        {
        case 5:	//夹角：拾取序为 点1/角点/点2
            return lang == 0 ? QString("节点 %1（角点%2）").arg(ids.join(",")).arg(ids.size() > 1 ? ids.at(1) : QString())
                : QString("Nodes %1 (corner %2)").arg(ids.join(",")).arg(ids.size() > 1 ? ids.at(1) : QString());
        case 10:	//最小距离（P2 点对集）：基准节点与对比集合分述
        {
            //C4715 收口（批3）：空 ids 路径补返回值（原 break 落到函数尾无返回）
            if (rec.ids.isEmpty())
                return lang == 0 ? QString("节点 %1").arg(ids.join(","))
                    : QString("Nodes %1").arg(ids.join(","));
            QStringList rest;
            for (int i = 1; i < rec.ids.size(); ++i)
                rest << QString::number(rec.ids.at(i));
            return lang == 0
                ? QString::fromUtf8("基准节点 %1；对比节点 %2").arg(QString::number(rec.ids.first()), rest.join(","))
                : QString("Base node %1; comparison nodes %2").arg(QString::number(rec.ids.first()), rest.join(","));
        }
        case 11:
            return lang == 0 ? QString("单元 %1").arg(ids.join(",")) : QString("Elements %1").arg(ids.join(","));
        case 12:
            //FR-31：拾取域改单元面/2D 单元（MeshFace），措辞随域对齐（13-技术方案
            //改动点 #9）；ids=属主单元真实号
            return lang == 0 ? QString("单元面 %1").arg(ids.join(",")) : QString("Cell Faces %1").arg(ids.join(","));
        default:
            return lang == 0 ? QString("节点 %1").arg(ids.join(",")) : QString("Nodes %1").arg(ids.join(","));
        }
    }

    QString mPostMeasureTool::recordLabelSummary(const MeasureRecord& rec, int lang) const
    {
        //对齐原型复核详情行（measurement-detail-values）的标签字段摘要
        const LabelSettings& lb = rec.labels;
        //P25：局部幅值表与文件级同名数组（cpp 匿名空间 kMagnitudeCn/kMagnitudeEn）逐字
        //重复，insertReviewDetailRow 已直用文件级版本——删局部 static，引用自然落文件级

        QStringList parts;
        parts << (lang == 0 ? QString("字号 %1").arg(lb.fontSize) : QString("Font %1").arg(lb.fontSize));
        //幅值映射新快照（评审 C-1 ③）：关→无；开→magnitudeType+1 序（X+Y+Z..Y+Z）
        const QString magText = rec.params.showMagnitude
            ? QString::fromUtf8(lang == 0
                ? kMagnitudeCn[qBound(0, rec.params.magnitudeType + 1, 7)]
                : kMagnitudeEn[qBound(0, rec.params.magnitudeType + 1, 7)])
            : QString::fromUtf8(lang == 0 ? kMagnitudeCn[0] : kMagnitudeEn[0]);
        parts << QString(lang == 0 ? "幅值 %1" : "Magnitude %1").arg(magText);
        parts << (lang == 0 ? QString(lb.scientific ? "科学 %1 位" : "小数 %1 位").arg(lb.precision)
            : QString("%1 %2 digits").arg(lb.scientific ? "Scientific" : "Decimal").arg(lb.precision));
        parts << (lang == 0 ? (lb.radians ? "弧度" : "度数") : (lb.radians ? "Radians" : "Degrees"));
        parts << (lang == 0 ? QString("标签颜色 %1").arg(lb.color.name()) : QString("Color %1").arg(lb.color.name()));
        if (lb.fill)
            parts << (lang == 0 ? QString("底色 %1").arg(lb.fillColor.name()) : QString("Fill %1").arg(lb.fillColor.name()));
        QStringList display;
        if (lb.showId) display << (lang == 0 ? "编号" : "ID");
        if (lb.showName) display << (lang == 0 ? "名称" : "Name");
        parts << (lang == 0 ? QString("显示 %1").arg(display.isEmpty() ? "无" : display.join("/"))
            : QString("Display %1").arg(display.isEmpty() ? "None" : display.join("/")));
        if (lb.autoHide)
            parts << (lang == 0 ? "自动隐藏" : "Auto Hide");
        if (lb.prefix)
            parts << (lang == 0 ? "显示前缀" : "Prefix");
        return parts.join("，");
    }

    void mPostMeasureTool::exitPickMode()
    {
        //必须在取消勾选前捕获拾取态：循环之后 isChecked 恒为 false，
        //下面的状态行清空判断会永远走不到（实测 bug）
        const bool wasPicking = (_btnPickNode && _btnPickNode->isChecked())
            || (_pickController && _pickController->isPickActive());	//FR-32：后处理拾取态在控制器上
        //FR-32：后处理通用拾取条先失活（内部链：commit→pickActiveChanged(false)
        //→视口过滤器 PickNothing+工具栏恢复+按 keepHighlightOnDeactivate=false 清高亮）
        if (_pickController && _pickController->isPickActive())
            _pickController->setPickActive(false);
        for (auto iter = _buttonPickFilters.cbegin(); iter != _buttonPickFilters.cend(); ++iter)
        {
            iter.key()->setChecked(false);
        }
        mxr::mBaseRend* _pickRend = nullptr;
        if (_isCurrPostViewport)
            _pickRend = _postRend;
        else
            _pickRend = _preRend;
        if (_pickRend)
            _pickRend->setPickFilter(mxr::PickFilter::PickNothing);
        if (_btnPickNode)
        {
            int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            _btnPickNode->setText(pickButtonLabel(false, lang));
        }
        //仅在按钮确实处于拾取态（被取消勾选）时清状态行：创建成功等路径先写结果
        //再调本函数，不能把刚写入的结果擦掉（对齐原型 setMeasurementPicking(false) 语义）
        if (wasPicking)
            setStatusLabel(QString());
        else if (_statusLabel)
            setStatusLabel(_statusLabel->text());
    }

    // ============ FR-32 后处理通用拾取条（云图面板同款，2026-11-20） ============
    //工厂族 createPickWidget→mPostPickWidgetController：armed 进出口（点击条体激活/
    //再点停止，开关语义）、收割（ReadyToReadContainer→captureViewportPickData→模型
    //→dataChanged）、highlight 服务（节点/单元面渲染原生高亮）与重入回显全由拾取栈
    //控制器自管——本面板只接两件事：①pickActiveChanged=视口拾取过滤器按当前类型
    //接线（节点域 PickMeshNode/面积域 PickMeshFace，FR-31；单元云图 PickMeshElement，
    //FR-33）；②dataChanged=草稿
    //同步（syncPicksFromController，FR-31 面分支经 V2 代理直译）。前处理视口不
    //走此链（控制器为后处理栈，激活被上下文守卫回退），沿用旧拾取按钮。

    QString mPostMeasureTool::pickControllerTip(int lang) const
    {
        //空态文案随当前类型拾取域（云图面板"对象选择"默认文案同位）；默认分支按用户
        //指令（M-M5 同族词面偏差）改通用词"选择对象"——通用拾取条支持节点/单元/单元面
        //多拾取域，单元/单元面分支保留域感知文案不变
        const int calc = currentCalcKind();
        if (calc == 12)
            return lang == 0 ? QString::fromUtf8("点击选择单元面") : QString("Click to pick cell faces");
        if (calc == 11 || calc == 13)	//13 单元云图（FR-33）：单元域
            return lang == 0 ? QString::fromUtf8("点击选择单元") : QString("Click to pick elements");
        return lang == 0 ? QString::fromUtf8("点击选择对象") : QString("Click to pick objects");
    }

    void mPostMeasureTool::buildPickController()
    {
        //云图/阵列面板 buildPickRow 同款三件套：CBBlue 色块、无集合钮（后处理无
        //集合语义）、解除拾取即清视口高亮
        _pickController = mPostGeneralPickUp::createPickWidget(CBBlue, this);
        _pickController->widget()->setObjectName(QString::fromUtf8("mMeasurePickBar"));
        _pickController->setSelectSetBtnVisible(false);
        _pickController->setKeepHighlightOnDeactivate(false);
        //白名单按当前类型动态返回（激活时 setPickType 拉取）：节点域=Node、
        //面积=ElementFace（FR-31 单元面/2D 单元口径）、单元云图=Element（FR-33
        //单元域，FR-31 审计确认既有枚举）；体积 calc 11 后处理仍断供
        //（H5 门在激活链内拦截回弹），白名单给 Node/ElementFace 均不生效
        _pickController->setAllowedTypes([this]() {
            QSet<MxFunctions::PickDataType> types;
            if (_isCurrPostViewport)
            {
                const int calc = currentCalcKind();
                types.insert(calc == 12
                    ? MxFunctions::PickDataType::ElementFace
                    : calc == 13
                        ? MxFunctions::PickDataType::Element
                        : MxFunctions::PickDataType::Node);
            }
            return types;
            });
        _pickController->setDefultTip(pickControllerTip(0));	//构造期默认中文，语言切换重设

        //armed 进出口收口（云图面板 slot_objectPickActiveChanged 同口径；勿用
        //activePickSig——该信号只同步前处理工具栏按钮组，对后处理视口不生效）：
        //激活=后处理上下文校验（无效回退）+H5 门（体积断供拦截）+视口过滤器接线
        //+清共享选中容器（多拾取累积语义，旧拾取不得串入本记录）；失活=清过滤器
        //+恢复工具栏全部拾取类型
        connect(_pickController, &mPostPickWidgetController::pickActiveChanged, this,
            [this](bool active) {
                mxr::REBUILD_PostRend* postRend = getCVM ? getCVM->getPostRenderWidget() : nullptr;
                if (active)
                {
                    if (!_isCurrPostViewport || postRend == nullptr
                        || postRend->getPostRender() == nullptr)
                    {
                        if (_pickController)
                            _pickController->setPickActive(false);
                        return;
                    }
                    const int calc = currentCalcKind();
                    if (calc == 11)
                    {
                        //H5（审计 M-G5）后处理体积入口拦截：断供未恢复，不进入拾取态
                        //（旧按钮链同文案；面积 calc 12 已随 FR-31 单元面域放行）
                        if (_pickController)
                            _pickController->setPickActive(false);
                        int langEntry = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                        setStatusLabel(langEntry == 0
                            ? QString::fromUtf8("「体积」暂不可用：后处理体积累接口断供未恢复，请在前处理视口测量几何体。")
                            : QString("Volume is unavailable in post-processing (result interface pending). Use the pre-processing viewport instead."));
                        return;
                    }
                    //FR-33：单元云图（calc 13）接线单元域 PickMeshElement（既有域
                    //枚举，FR-31 审计确认；白名单同步给 Element）
                    postRend->setPickFilter(calc == 12
                        ? mxr::PickFilter::PickMeshFace
                        : calc == 13
                            ? mxr::PickFilter::PickMeshElement
                            : mxr::PickFilter::PickMeshNode);
                    getCVM->clearPick();	//清共享选中容器与拾取高亮（旧拾取不串草稿；时序在控制器 connectViewportSignal 之前）
                    setStatusLabel(QString());	//armed 空拾取状态行为空（文案在拾取条上，原型口径）
                }
                else
                {
                    if (postRend != nullptr)
                        postRend->setPickFilter(mxr::PickFilter::PickNothing);
                    emit MxFunctions::mGlobalSignals::getInstance()->setPickTypesEnabledSig(QVector<bool>());
                }
            });
        //收割：控制器模型随视口拾取事件全量镜像（PickMore 累积+右键回退），
        //dataChanged → 草稿同步（节点域/面积域分派在 syncPicksFromController）
        connect(_pickController, &mPostPickWidgetController::dataChanged,
            this, &mPostMeasureTool::syncPicksFromController);
    }

    void mPostMeasureTool::syncPicksFromController()
    {
        //后处理通用拾取条收割（前处理视口控制器不激活、不收割——旧按钮链独占）
        if (!_isCurrStateValid || !_isCurrPostViewport || _pickController == nullptr)
            return;
        const int calc = currentCalcKind();
        const auto& picked = _pickController->getAllData().pickedData;

        if (calc == 12)
        {
            //FR-31 面分支（13-技术方案改动点 #4 的控制器链实现）：ElementFace
            //拾取结果 RenderPickResultData=(result_id2=渲染面 ID, part_id=部件号)
            //（SelectData2ResultData MeshFace 映射），经 getCellFaceBySurfaceId
            //直译 (属主单元真实号, 局部面号)+getNodeIdsBySurfaceId 面汤（帧无关
            //真实号直存草稿平行表）；去重=R3-N1 对象域同款（(part,cell,local) 键）。
            //直译空手（旧数据代理未实装）=R1 fail-soft 状态行提示，不静默落假值
            const auto itFace = picked.find(MxFunctions::PickDataType::ElementFace);
            QList<int> ids;
            QVector<int> locals;
            QVector<int> parts;
            QList<QList<int>> soups;
            int unresolved = 0;
            if (itFace != picked.end())
            {
                auto* proxy = currentModelProxy(_postRend);
                QSet<qint64> seen;
                for (const auto& d : itFace->second)
                {
                    int cellRid = -1, localFace = -1;
                    if (proxy == nullptr
                        || !proxy->getCellFaceBySurfaceId(d.part_id, d.result_id2, cellRid, localFace))
                    {
                        ++unresolved;
                        continue;
                    }
                    const qint64 key = (static_cast<qint64>(d.part_id) << 40)
                        ^ (static_cast<qint64>(cellRid) << 20) ^ static_cast<qint64>(localFace);
                    if (seen.contains(key))
                        continue;
                    seen.insert(key);
                    std::vector<int> soupVec;
                    if (!proxy->getNodeIdsBySurfaceId(d.part_id, d.result_id2, soupVec))
                    {
                        ++unresolved;
                        continue;
                    }
                    QList<int> soup;
                    soup.reserve(static_cast<int>(soupVec.size()));
                    for (int nid : soupVec)
                        soup.append(nid);
                    ids.append(cellRid);	//rec.ids 域=属主单元真实号（13-方案 C）
                    locals.append(localFace);
                    parts.append(d.part_id);
                    soups.append(soup);
                }
            }
            _pickedIds = ids;
            _pickedFaceLocals = locals;
            _pickedFaceParts = parts;
            _pickedFaceNodes = soups;
            int langDup = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            if (ids.isEmpty() && unresolved > 0)
            {
                setStatusLabel(langDup == 0
                    ? QString::fromUtf8("当前结果不支持单元面测量（数据代理未实装面直译）。")
                    : QString("Cell-face measurement is not supported by the current result (face resolve unavailable)."));
                return;	//直译空手：草稿已清空，不再走尾链（避免空数据触发保存链）
            }
        }
        else if (calc == 13)
        {
            //FR-33 单元域分支：Element 拾取结果 RenderPickResultData=(result_id=
            //单元真实号 element_id, part_id=部件号)（SelectData2ResultData Element
            //映射）——按拾取序 contains 去重入 _pickedIds（节点域同款；定数类型
            //超 need 截断）。部件号不存草稿（零新增字段）：标注线框部件号在形心
            //扫描时按 rid 首见属主捕获（updateMeasureAnnotations FR-33 注）
            const auto itElem = picked.find(MxFunctions::PickDataType::Element);
            QList<int> ids;
            if (itElem != picked.end())
            {
                for (const auto& d : itElem->second)
                {
                    if (d.result_id >= 0 && !ids.contains(d.result_id))
                        ids.append(d.result_id);
                }
            }
            const int need = nodesForCalc(calc);
            if (ids.size() > need)
                ids = ids.mid(0, need);
            _pickedIds = ids;
            _pickedFaceLocals.clear();
            _pickedFaceParts.clear();
            _pickedFaceNodes.clear();
        }
        else
        {
            //节点域：按拾取序去重入列（R3-N1 contains 去重同款）；定数类型超 need
            //截断（容器累积语义无法拒收溢出拾取，消费侧截断+状态行进度呈现——
            //与旧 slot_finishPick"选满即止"的交互差=溢出拾取留在条上不计草稿，
            //known-diff 登记）。面积/体积草稿平行表随域切换清空。
            //FR-36（2026-11-25）：节点路径（calc 9）改开放收集 N≥2——nodesForCalc(9)=2
            //语义降为"最少引用数"（P08 完整门 ≥2 不变），超出不再截断；最小距离
            //（点对集）既有开放口径不动
            _pickedFaceLocals.clear();
            _pickedFaceParts.clear();
            _pickedFaceNodes.clear();
            const auto itNode = picked.find(MxFunctions::PickDataType::Node);
            QList<int> ids;
            if (itNode != picked.end())
            {
                for (const auto& d : itNode->second)
                {
                    if (!ids.contains(d.result_id))
                        ids.append(d.result_id);
                }
            }
            const bool openEnded = (calc == 10 || calc == 9);
            const int need = nodesForCalc(calc);
            if (!openEnded && ids.size() > need)
                ids = ids.mid(0, need);
            _pickedIds = ids;
            if (calc == 9)
                updateDraftNodePathCache(_pickedIds);	//FR-36：拾取期增量求解/缓存维护（即时保存"边拾取边显示"供数件）
        }

        onDraftChanged();	//P01：拾取写入草稿后重算 dirty（按钮置灰/即时保存调度）
        updatePickStatus();
    }

    // ============ FR-36 多节点路径：草稿增量求解缓存（2026-11-25） ============
    void mPostMeasureTool::updateDraftNodePathCache(const QList<int>& anchors)
    {
        //节点路径拾取期增量求解（即时保存"边拾取边显示"的供数件，需求③）：
        //拾取第 1 点仅记锚（不求解——3D 侧由视口拾取高亮自显，无测量标注）；第
        //k 点（k≥2）增量解"上一锚点→新锚点"段追加缓存；锚点序非前缀延长（重拾/
        //激活回填后重拾）全量重建。缓存不变式：_draftPathIds 为空（无效）或与
        //_draftPathAnchors 一一对应（相邻锚点段=相邻 pathIds 节点段，共享端点
        //去重）。消费点唯一=buildRecordFromInput case 9（锚点序全等才复用，否则
        //保存链逐段全解兜底——即时保存关=手动保存时补解未解段的落点）。段不
        //连通=缓存置无效+状态行点名节点对（拾取期即时反馈；随后即时保存写回按
        //既有失败分支落待定义，非即时阻断保存）。q 无效静默置无效（保存链会点
        //名"求解不可用"，拾取期不重复刷屏）。同步求解（段级≈一次 Dijkstra 对，
        //与既有两点保存链同量级；大模型口径登记 05-实施记录 FR-36 节）
        if (anchors.isEmpty())
        {
            _draftPathAnchors.clear();
            _draftPathIds.clear();
            _draftPathLength = 0.0;
            return;
        }
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (!q || !q->valid())
        {
            _draftPathAnchors = anchors;
            _draftPathIds.clear();
            _draftPathLength = 0.0;
            return;
        }
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : 0;

        auto failSegment = [this, &anchors](int a, int b) {
            _draftPathAnchors = anchors;
            _draftPathIds.clear();
            _draftPathLength = 0.0;
            const int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            setStatusLabel(lang == 0
                ? QString::fromUtf8("节点 %1→%2 段在模型拓扑上不连通（孤岛/无效引用），请更换拾取。")
                    .arg(a).arg(b)
                : QString("Segment %1->%2 is not connected in the model topology (isolated/invalid). Pick different nodes.")
                    .arg(a).arg(b));
        };

        //增量判定：新锚点序是已解锚点序的**前缀延长**且缓存有效 → 只解新增尾段
        const bool extensible = !_draftPathIds.isEmpty()
            && anchors.size() > _draftPathAnchors.size()
            && std::equal(_draftPathAnchors.cbegin(), _draftPathAnchors.cend(), anchors.cbegin());
        if (extensible)
        {
            for (int k = _draftPathAnchors.size(); k < anchors.size(); ++k)
            {
                QList<int> seg;
                double segLen = 0.0;
                if (!solveMeasureNodePath(q, frameId, anchors.at(k - 1), anchors.at(k), seg, segLen))
                {
                    failSegment(anchors.at(k - 1), anchors.at(k));
                    return;
                }
                _draftPathIds.reserve(_draftPathIds.size() + seg.size());
                for (int i = 1; i < seg.size(); ++i)	//共享端点去重：段首=上一段尾
                    _draftPathIds.append(seg.at(i));
                _draftPathLength += segLen;
            }
            _draftPathAnchors = anchors;
            return;
        }
        //全量重建：缓存无效或锚点序变化。单锚点（第 1 点）仅记锚不求解
        if (anchors.size() < 2)
        {
            _draftPathAnchors = anchors;
            _draftPathIds.clear();
            _draftPathLength = 0.0;
            return;
        }
        QList<int> full;
        full.reserve(anchors.size() * 8);
        double total = 0.0;
        for (int k = 1; k < anchors.size(); ++k)
        {
            QList<int> seg;
            double segLen = 0.0;
            if (!solveMeasureNodePath(q, frameId, anchors.at(k - 1), anchors.at(k), seg, segLen))
            {
                failSegment(anchors.at(k - 1), anchors.at(k));
                return;
            }
            if (full.isEmpty())
                full = seg;
            else
            {
                full.reserve(full.size() + seg.size());
                for (int i = 1; i < seg.size(); ++i)	//共享端点去重
                    full.append(seg.at(i));
            }
            total += segLen;
        }
        _draftPathAnchors = anchors;
        _draftPathIds = full;
        _draftPathLength = total;
    }

    void mPostMeasureTool::hideEvent(QHideEvent* event)
    {
        //面板切走（共享 dock 切页/总复位）时退出拾取并断开拾取信号，避免隐藏期间
        //视口拾取仍回填本面板（对齐原型：面板切换即取消拾取）；V2 编辑态保留
        //（原型 visibilityObserver：面板隐藏时 pending 确认按 stay 收尾——弹窗在开
        //则关闭视同"继续编辑"，不丢弃修改）
        //FR-32：通用拾取条随宿主隐藏先收口（云图/向量图同款：setPickWidgetVisible(false)
        //内部=清高亮+激活态失活提交；showEvent 对称恢复显隐标志）
        if (_pickController)
            _pickController->setPickWidgetVisible(false);
        if (_isCurrStateValid)
        {
            if (_dirtyDialog && _dirtyDialog->isVisible())
                _dirtyDialog->close();	//reject=stay，dirty 基线不动
            exitPickMode();
            setPanelPickAndSignal(false);
        }
        //P15（批2→批3 清单）：面板隐藏时同步收起两个懒创建浮层——复核详情弹窗
        //（Qt::Popup）与取色弹窗不随宿主隐藏自动关闭，残留会悬浮在其他面板上方
        if (_reviewPopup && _reviewPopup->isVisible())
            _reviewPopup->close();
        mPanelBase::hideEvent(event);
    }

    void mPostMeasureTool::showEvent(QShowEvent* event)
    {
        mPanelBase::showEvent(event);
        //FR-32：隐藏期 setPickWidgetVisible(false) 的对称恢复（云图/向量图同款；
        //已拾取数据原样保留——隐藏收口只清高亮与激活态，不动模型）
        if (_pickController)
            _pickController->setPickWidgetVisible(true);
    }

    bool mPostMeasureTool::eventFilter(QObject* watched, QEvent* event)
    {
        //列表 tooltip 拉模式（02 FR-04 消费面矩阵）：名称列悬停时按当前帧现场格式化
        //（数值随帧），不随换帧推送、不全表刷新；其余列静态提示不涉数值照旧默认。
        //复核弹窗 tooltip/详情行同为拉模式：弹窗打开重建（renderReviewTable）与展开
        //（toggleReviewDetail）均现场取值，已展开行随帧走 refreshExpandedReviewDetails
        if (watched == _table->viewport() && event->type() == QEvent::ToolTip)
        {
            const auto* help = static_cast<QHelpEvent*>(event);
            QTableWidgetItem* it = _table->itemAt(help->pos());
            if (it != nullptr && it->column() == 1)
            {
                const int di = dataIndexById(it->data(Qt::UserRole).toInt());
                if (di >= 0)
                {
                    int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                    MeasureRecord cur = _records.at(di);
                    mPostGUIData* gd = (_postRend != nullptr)
                        ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
                    if (gd != nullptr)
                    {
                        const QVector<double> rv = computeRawValuesForFrame(cur,
                            gd->_cloudFrame);
                        if (!rv.isEmpty())
                            cur.rawValues = rv;	//取值失败回退创建帧快照
                    }
                    QToolTip::showText(help->globalPos(), formatMeasureText(cur, lang),
                        _table->viewport());
                    return true;
                }
            }
        }
        //行键盘守卫（评审 C-4）：Enter/Space 仅在名称/类型列（col1/2）触发行编辑并
        //消费事件——col0 复选是 item checkState（Qt 原生空格=切换勾选）、显隐/颜色列
        //是委托绘制（无单元格控件），其余列不消费、放行原生，不破坏既有键盘路径
        if (watched == _table->viewport() && event->type() == QEvent::KeyPress)
        {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space)
            {
                const int col = _table->currentColumn();
                if (col == 1 || col == 2)
                {
                    const int row = _table->currentRow();
                    QTableWidgetItem* nameIt = (row >= 0) ? _table->item(row, 1) : nullptr;
                    if (nameIt)
                    {
                        selectRecord(nameIt->data(Qt::UserRole).toInt());	//V2 D9 同一行选中契约
                        return true;
                    }
                }
            }
        }
        //B-4 占位图标：禁用钮无动作——消费鼠标按压/释放/双击（不透传到按钮触发
        //拾取武装）；ToolTip 放行使 title/aria 口径的悬停提示生效
        if (watched == _pickIconView || watched == _pickIconClear)
        {
            switch (event->type())
            {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick:
                return true;
            default:
                break;
            }
        }
        return mPanelBase::eventFilter(watched, event);
    }

    int mPostMeasureTool::dataIndexById(int id) const
    {
        for (int i = 0; i < _records.size(); ++i)
            if (_records.at(i).id == id) return i;
        return -1;
    }

    //测量历史管理器（全局会话级；面板/视口未就绪时返回空）
    PostData::mPostDataManager* mPostMeasureTool::measureManager() const
    {
        return (getCVM && getCVM->getModelData())
            ? &getCVM->getModelData()->getManager<PostData::mPostDataManager>(Physical_Post)
            : nullptr;
    }

    //当前语料会话键（H2，见 .h 注）：桥会话登记表按名直查裸指针身份——重导入/
    //换结果时 storePostBridgeSession 覆盖释放旧会话再登新会话，指针换代即"语料
    //已换代"。仅身份比较用（同地址复用的理论 ABA 风险登记：后果=守卫漏判一次，
    //退回修前行为，不放大）
    void* mPostMeasureTool::corpusSessionKey() const
    {
        return MIOFile::findPostBridgeSession(QString()).get();
    }

    //测量历史缓存写回（面板镜像 → 全局管理器）：所有记录变更后调用
    void mPostMeasureTool::syncMeasureCache()
    {
        if (auto* mgr = measureManager())
            mgr->setMeasureHistory(_records);
        //H2：镜像写回时点同步绑定语料键（新建/编辑记录都经此口）——记录归属
        //以最后一次镜像写回时的语料为准
        _recordsCorpusKey = corpusSessionKey();
        //广播记录变更：后处理树"测量"分支据此同步子节点（无后处理树/上下文失效时槽内自守卫）
        MechCommon::mMechGlobalSignals::getInstance()->postMeasureRecordsChangedSig();
    }

    //从全局管理器加载测量历史并重建列表行（面板重建/上下文切换时）
    void mPostMeasureTool::loadMeasureCache()
    {
        if (auto* mgr = measureManager())
        {
            _records = mgr->measureHistory();
            //P25：重载重建记录列表，面片运行态台账（不持久）随清——防 id 重用串档
            _areaFaceLocals.clear();
            _areaFaceParts.clear();
            _areaFaceNodes.clear();
            //H2：镜像装载时点绑定语料键（重载=镜像与新语料重新对齐）
            _recordsCorpusKey = corpusSessionKey();
            _nextId = 1;
            for (const auto& r : _records)
                _nextId = qMax(_nextId, r.id + 1);
        }
        //按历史记录重建各类型命名计数器（否则重载后新记录命名从 1 起，与历史重名）
        _typeCounters.clear();
        for (const auto& r : _records)
        {
            const int seq = r.name.section('_', -1).toInt();
            if (seq > 0)
                _typeCounters[r.typeIndex] = qMax(_typeCounters.value(r.typeIndex, 0), seq);
        }
        //旧幅值字段归一化（03 §4.3/§5.1，结构防御：升级前缓存的旧记录 labels.magnitude
        //→ params；labels.magnitude==1 为新路径默认值视为"未显式设置"不归一，避免把
        //已存 magnitudeType 覆回 X+Y+Z；重编译重启后旧缓存自然清空）
        for (auto& r : _records)
        {
            if (r.labels.magnitude != 1)
            {
                bool sm = true;
                int mt = 0;
                normalizeLegacyMagnitude(r.labels.magnitude, sm, mt);
                r.params.showMagnitude = sm;
                r.params.magnitudeType = mt;
            }
        }
        _table->setRowCount(0);
        for (int i = 0; i < _records.size(); ++i)
            createTableRow(_records.at(i));	//行卫式+比较子类 item（评审 C-3 全创建点收口）
        applyManagerFilter();
        if (_sortColumn >= 0)
            applySort();	//重绘保留当前排序（02 S-D）；未激活列按 _records 存储序
        refreshEmptyState();
        syncManagerState();
        applyEditHighlight();	//编辑高亮跟随 id（评审风险 4）
        //V2 D2 decorate：初始选中首个记录（表空=空态禁用编辑区）
        activateRecord(_records.isEmpty() ? -1 : _records.first().id);
        updateMeasureAnnotations();	//缓存重载 → 3D 标注重建
    }

    void mPostMeasureTool::renderRow(int row)
    {
        QTableWidgetItem* nameIt = _table->item(row, 1);
        if (!nameIt) return;
        int di = dataIndexById(nameIt->data(Qt::UserRole).toInt());
        if (di < 0) return;
        const MeasureRecord& rec = _records.at(di);

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        nameIt->setText(rec.name);
        nameIt->setToolTip(formatMeasureText(rec, lang));
        //V2 D7 待定义行：名称缀"（待定义）"+title 提示（原型 decorate 终态文案）
        //P10（批2）：名缀按语言输出（中"（待定义）"/英" (Pending)"）
        if (!recordComplete(rec))
        {
            nameIt->setText(rec.name + (lang == 0
                ? QString::fromUtf8("（待定义）")
                : QString(" (Pending)")));
            nameIt->setToolTip(lang == 0
                ? QString::fromUtf8("待定义：请补充有效测量对象后保存")
                : QString("Pending definition: pick valid measurement objects and save"));
        }
        //类型列辅助灰（对齐原型 td:nth-child(3) { color:var(--ui-muted) }）
        QTableWidgetItem* typeIt = _table->item(row, 2);
        typeIt->setText(typeName(rec.typeIndex, lang));
        typeIt->setForeground(QBrush(QColor(kMuted)));
        typeIt->setToolTip(typeName(rec.typeIndex, lang));

        QTableWidgetItem* visIt = _table->item(row, 3);
        //文本仅作排序键，显示由共享件 mPanelEyeDelegate 覆盖绘制（睁眼主蓝/斜杠眼灰）
        visIt->setText(lang == 0 ? (rec.visible ? QString::fromUtf8("显") : QString::fromUtf8("隐"))
            : (rec.visible ? QString("On") : QString("Off")));
        visIt->setData(Qt::UserRole + 1, rec.visible);
        visIt->setTextAlignment(Qt::AlignCenter);
        visIt->setToolTip(lang == 0 ? QString::fromUtf8("点击切换显隐") : QString("Click to toggle visibility"));

        //颜色格写入颜色值文本供表头排序（委托只画色块不画文本，对齐原型"颜色"列可排序）
        QTableWidgetItem* colorIt = _table->item(row, 4);
        colorIt->setText(rec.color.name());
        colorIt->setBackground(QBrush(rec.color));
        colorIt->setToolTip(lang == 0 ? QString::fromUtf8("设置颜色") : QString("Set color"));

        applyCheckedRowBackground(row);
        //编辑中勾选/取消勾选会经 slot_itemChanged 走到这里重刷勾选底色——其后按
        //editingId 重刷编辑高亮，避免被覆写/清除（评审建议 05）
        if (_editingId >= 0)
            applyEditHighlight();
    }

    void mPostMeasureTool::applyCheckedRowBackground(int row)
    {
        //对齐原型 .measurement-table tr:has(input:checked)：勾选行整行套选中底色
        //（共享件口径：selected/surface 随 UiPalette；颜色格 BackgroundRole 是色源数据，
        //排除不参与高亮）
        if (!_table->item(row, 0))
            return;
        const bool checked = _table->item(row, 0)->checkState() == Qt::Checked;
        _table->setRowChecked(row, checked, 4);
    }

    void mPostMeasureTool::refreshEmptyState()
    {
        //对齐原型 renderMeasurementList：按"可见记录数"判断空表（筛选全隐藏时也要出提示），
        //并区分"暂无测量数据"与"没有匹配的测量数据"——空态覆盖层由共享表格件内置
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _table->setEmptyTexts(lang == 0 ? QString::fromUtf8("暂无测量数据") : QString("No measurements"),
            lang == 0 ? QString::fromUtf8("没有匹配的测量数据") : QString("No matching measurements"));
    }

    void mPostMeasureTool::syncManagerState()
    {
        //状态行按可见行/勾选数刷新；显示/隐藏/删除随之启停。
        //勾选统计含被筛选隐藏的已选行（需求 V1.1 §2：筛选隐藏的已选记录保留选择，
        //批量操作作用于全部已选，另提示隐藏的选中数量）
        int checked = 0;
        int hiddenChecked = 0;
        int visibleCount = 0;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            const bool hidden = _table->isRowHidden(r);
            if (!hidden) ++visibleCount;
            if (_table->item(r, 0) && _table->item(r, 0)->checkState() == Qt::Checked)
            {
                if (hidden) ++hiddenChecked;
                else ++checked;
            }
        }
        const int checkedAll = checked + hiddenChecked;

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        //对齐原型/设计截图：空态不显示管理状态行（measurementManagerStatus 初始为空）
        QString mgrText;
        if (visibleCount > 0 || checkedAll > 0)
        {
            mgrText = lang == 0
                ? QString::fromUtf8("共 %1 条，已选 %2 条").arg(visibleCount).arg(checkedAll)
                : QString("%1 records, %2 selected").arg(visibleCount).arg(checkedAll);
            if (hiddenChecked > 0)
                mgrText += lang == 0
                    ? QString::fromUtf8("，另有 %1 条已选被隐藏").arg(hiddenChecked)
                    : QString(", %1 selected hidden").arg(hiddenChecked);
        }
        _managerStatusLabel->setText(mgrText);
        //同 _statusLabel：行级摘/插同步折叠高度帽，防 setVisible 压缩上方行距
        _manageFold->setRowVisible(_managerStatusLabel, !mgrText.isEmpty());
        _btnDelete->setEnabled(checkedAll > 0);
        _btnShow->setEnabled(checkedAll > 0);
        _btnHide->setEnabled(checkedAll > 0);
        _btnSelectAll->setEnabled(visibleCount > 0);
        //已选 N 项（FR-11 V2 D11：补"（筛选外 M）"文案——筛选外已选数>0 时追加，
        //原型 updateMeasurementSelection 终态口径）
        QString countText = lang == 0
            ? QString::fromUtf8("已选 %1 项").arg(checkedAll)
            : QString("%1 selected").arg(checkedAll);
        if (hiddenChecked > 0)
            countText += lang == 0
                ? QString::fromUtf8("（筛选外 %1）").arg(hiddenChecked)
                : QString(" (%1 filtered out)").arg(hiddenChecked);
        _lblSelectedCount->setText(countText);

        //对齐原型：可见行全部勾选时全选按钮切换为"取消"
        const bool allSelected = visibleCount > 0 && checked == visibleCount;
        _btnSelectAll->setText(lang == 0 ? (allSelected ? QString::fromUtf8("取消") : QString::fromUtf8("全选"))
            : (allSelected ? QString("None") : QString("All")));
    }

    void mPostMeasureTool::applyManagerFilter()
    {
        const QString key = _searchEdit->text().trimmed();
        const int typeFilter = _typeFilterCombo->currentData().toInt();

        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
            bool hit = di >= 0;
            if (hit && typeFilter >= 0 && _records.at(di).typeIndex != typeFilter)
                hit = false;
            if (hit && !key.isEmpty() && !_records.at(di).name.contains(key, Qt::CaseInsensitive))
                hit = false;
            _table->setRowHidden(r, !hit);
        }
    }

    void mPostMeasureTool::setCheckedRecordsVisible(bool visible)
    {
        bool changed = false;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (_table->item(r, 0)->checkState() != Qt::Checked) continue;
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
            if (di < 0) continue;
            _records[di].visible = visible;
            renderRow(r);
            changed = true;
        }
        if (changed)
        {
            syncMeasureCache();	//批量显隐 → 镜像/树同步（原漏写：manager 显隐位陈旧）
            syncManagerState();
            updateMeasureAnnotations();	//批量显隐 → 3D 标注同步
        }
    }

    void mPostMeasureTool::slot_debugInjectDistanceRecord()
    {
        //[调试] ui-shot 数据态注入：免拾取交互生成一条两点距离记录（取当前结果
        //X 方向最远两节点），行勾选置位以便显隐按钮联动。供自动化验证 3D 标注与
        //详情弹窗数据态（0.10 轮遗留升级路径落地）
        //X1 件2 重接（2026-11-19，11/12 态门禁恢复）：合并 7d19b57b4 把本槽换成
        //恒早退死体（旧体读 _postDB/_postRend 的 db 模型链，随 mPostDataBase 退役
        //坍缩），11_edit_state/12_sort_state 注入失败。现改沿现行 q 门面构造真实
        //两点距离记录——数据获取与真实创建链同源（05-接口对照正表 §节点族：
        //getVectorById→q.node(真实号).position(f)、getDisplacementDataByFrameID→
        //q.node(真实号).displacement(f)；基准+位移=旧 nodeCoordinate 口径，真实
        //位移不受显示变形系数影响），仅跳过拾取交互；rec.source 随来源库名消费链
        //退役保持默认空串（现行代码零读写）；节点遍历=nodeCount×realIdOf 逐点领
        //（q 无整表位置摊平口，调试注入按旧 nodeidmap 全量遍历同代价）
        if (!_isCurrStateValid || !_isCurrPostViewport)
            return;
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : -1;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (frameId < 0 || !q || !q->valid())
            return;

        //节点位置（连续号域遍历、真实号域存取）：q.node(rid).position=初始坐标
        //（帧无关单份）+q.node(rid).displacement(f)=原始位移（null=零向量，与旧
        //空哈希缺值同语义）
        auto nodePosAt = [&q, frameId](int rid) {
            MxPostStruct::Vec3 pv;
            QVector3D p;
            if (q->node(rid).position(frameId, pv))
                p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                              static_cast<float>(pv.z));
            return p + toQVector3D(q->node(rid).displacement(frameId));
        };

        QList<int> nodeIds;	//真实号（拾取序域，与 rec.ids 旧口径一致）
        {
            //取 X 方向最小/最大的两个节点：连线横贯模型，标注与显隐效果肉眼可辨
            //（取哈希序前两个会得到相邻节点，线段短到无法验证）
            int minXId = -1, maxXId = -1;
            float minX = 0.0f, maxX = 0.0f;
            bool first = true;
            const int nodeTotal = q->nodeCount();
            for (int cId = 0; cId < nodeTotal; ++cId)
            {
                const int rid = q->realIdOf(cId);
                if (rid < 0)
                    continue;
                MxPostStruct::Vec3 pv;
                if (!q->node(rid).position(frameId, pv))
                    continue;
                const float x = static_cast<float>(pv.x);
                if (first || x < minX) { minX = x; minXId = rid; }
                if (first || x > maxX) { maxX = x; maxXId = rid; }
                first = false;
            }
            if (minXId >= 0 && maxXId >= 0 && minXId != maxXId)
                nodeIds << minXId << maxXId;
        }
        if (nodeIds.size() < 2)
            return;

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        //注入一条两点距离记录（visible=显隐；ui-shot 树联动验证按 一显一隐 两次注入）
        auto injectRecord = [this, nodeIds, lang, nodePosAt](bool visible)
        {
            MeasureRecord rec;
            rec.typeIndex = 0;
            rec.page = 0;
            rec.ids = nodeIds;
            rec.color = _labelColorDraft;	//与新建口径一致：标签色草稿（评审 C-2）
            rec.visible = visible;
            rec.labels = gatherStyleFromUi();	//与新建口径一致：显示样式合成快照
            rec.params = PostData::mMeasureTypeParams{};	//显式默认构造（防默认值漂移，03 §3.3）
            rec.id = _nextId++;
            const int seq = _typeCounters.value(rec.typeIndex) + 1;
            _typeCounters[rec.typeIndex] = seq;
            rec.name = QString("%1_%2").arg(typeName(rec.typeIndex, lang)).arg(seq);
            //原始结果：两注入节点当前位置差（X 最远两点；向量类存分量，
            //显示文本按注入记录的标签设置现场格式化）
            const QVector3D p0 = nodePosAt(nodeIds.front());
            const QVector3D p1 = nodePosAt(nodeIds.back());
            rec.rawValues = { double(p1.x() - p0.x()), double(p1.y() - p0.y()), double(p1.z() - p0.z()) };
            _records.append(rec);
            syncMeasureCache();

            QTableWidgetItem* nameIt = createTableRow(rec);
            if (visible && nameIt)
            {
                const int vr = _table->row(nameIt);
                if (vr >= 0)
                    _table->selectRow(vr);	//选中注入行：单条曲线模式（默认勾选）绘制需要选中行
            }
        };
        injectRecord(true);
        injectRecord(false);	//隐藏条：验证树节点 Tree_Wrong 置灰徽标与面板眼睛列联动
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        //V2 D2 decorate：注入前若处空态（编辑区禁用），按首个记录激活恢复编辑区
        if (_editingId < 0 && !_records.isEmpty())
            activateRecord(_records.first().id);
        updateMeasureAnnotations();	//注入即出标注（X1 后标注重建链坍缩=空操作，调用位随重接批恢复）
    }

    void mPostMeasureTool::slot_debugDistanceCompState(int state)
    {
        //[调试] ui-shot 取证驱动（距离分量可见效果修复 2026-11-25）：把全部两点
        //距离记录（page 0）的 params.displayX/Y/Z+showMagnitude 改写为四态之一
        //并同步草稿复选（信号封锁——防 onDraftChanged→即时保存调度侧链）+重建
        //标注。0=全勾(X/Y/Z+幅值) 1=仅X 2=仅幅值(分量全关) 3=全关(分量+幅值
        //全关，仅标题兜底)。invoke 驱动参数解析仅支持 bool/int 同型 ≤2 参（坑 70
        //族），四态以 int 状态码表达；仅调试取证链消费，生产路径零调用。
        //取证脚本=Auto_Postpage\impl\fr37_shot.py（fr23 手法：注入+状态码）
        const bool dispX = (state == 0 || state == 1);
        const bool dispYZ = (state == 0);
        const bool showMag = (state != 3);
        for (MeasureRecord& rec : _records)
        {
            if (rec.page != 0)
                continue;	//只触两点距离记录（与 3D 标签 calc0 分支消费面一致）
            rec.params.displayX = dispX;
            rec.params.displayY = dispYZ;
            rec.params.displayZ = dispYZ;
            rec.params.showMagnitude = showMag;
        }
        {
            QSignalBlocker bx(_chkDispX), by(_chkDispY), bz(_chkDispZ),
                bm(_chkShowMag), ba(_cmpAll);
            _chkDispX->setChecked(dispX);
            _chkDispY->setChecked(dispYZ);
            _chkDispZ->setChecked(dispYZ);
            _chkShowMag->setChecked(showMag);
            syncMasterCheck(_cmpAll, { _chkDispX, _chkDispY, _chkDispZ });
        }
        syncMeasureCache();
        updateMeasureAnnotations();
    }

    void mPostMeasureTool::slot_debugInjectAreaRecord()
    {
        //[调试] ui-shot 面积数据态注入（FR-31，仿 slot_debugInjectContourRecord）：
        //免拾取交互经 V2 渲染代理取首个边界面片（getAll3DElements→
        //getMeshSurfaceByElementId→getCellFaceBySurfaceId→getNodeIdsBySurfaceId
        //面三角汤），沿真实创建链同源构件（faceSoupAreaAtFrame）按当前帧组装面积
        //记录并激活进编辑态；草稿四平行表+面片运行态台账双写（台账=3D 面轮廓线框
        //+面形心标注消费，草稿=后续保存链同源）——供坑 40 整窗截图验收（面轮廓线框
        //+形心面积标注）与换帧跟随取证。P25 后生产保存链（commitEdit 完整分支）
        //已补台账写入，本槽降级为纯取证脚手架（台账非唯一写入点）。代理空手
        //（旧数据代理/无 3D 单元）=状态行 fail-soft 说明放弃
        if (!_isCurrStateValid || !_isCurrPostViewport)
            return;
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : -1;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        auto* proxy = (_postRend != nullptr) ? currentModelProxy(_postRend) : nullptr;
        if (frameId < 0 || !q || !q->valid() || proxy == nullptr)
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //取首个可用边界面片：逐 3D 单元反查边界面表，首条通过
        //(getCellFaceBySurfaceId 直译+getNodeIdsBySurfaceId 面汤) 的即用
        std::vector<int> elemIds, elemParts;
        int partId = -1, cellRid = -1, localFace = -1;
        std::vector<int> soupVec;
        if (proxy->getAll3DElements(elemIds, elemParts))
        {
            for (size_t i = 0; i < elemIds.size() && soupVec.empty(); ++i)
            {
                std::vector<int> surfaces;
                if (!proxy->getMeshSurfaceByElementId(elemParts.at(i), elemIds.at(i), surfaces))
                    continue;
                for (int sid : surfaces)
                {
                    int crid = -1, lface = -1;
                    if (!proxy->getCellFaceBySurfaceId(elemParts.at(i), sid, crid, lface))
                        continue;
                    std::vector<int> sv;
                    if (!proxy->getNodeIdsBySurfaceId(elemParts.at(i), sid, sv) || sv.size() < 3)
                        continue;
                    partId = elemParts.at(i);
                    cellRid = crid;
                    localFace = lface;
                    soupVec = std::move(sv);
                    break;
                }
            }
        }
        if (soupVec.empty())
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("注入放弃：当前结果无可用边界面片（数据代理未实装面直译）。")
                : QString("Injection aborted: no resolvable boundary cell face in current result."));
            return;
        }
        QList<int> soup;
        soup.reserve(static_cast<int>(soupVec.size()));
        for (int nid : soupVec)
            soup.append(nid);

        //面积沿真实创建链同源构件按当前帧求和（与拾取创建逐字同口径）
        double area = 0.0;
        if (!faceSoupAreaAtFrame(q, frameId, soup, area))
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("注入放弃：面片节点坐标读失败，面积不可算。")
                : QString("Injection aborted: face node positions unavailable."));
            return;
        }

        MeasureRecord rec;
        rec.typeIndex = 12;	//kMeasureDataDefs"面积"下标（calc 12）
        rec.page = 12;
        rec.ids = { cellRid };	//ids 域=属主单元真实号（13-技术方案 C）
        rec.rawValues = { area };
        rec.color = _labelColorDraft;
        rec.visible = true;
        rec.labels = gatherStyleFromUi();
        rec.params = PostData::mMeasureTypeParams{};
        rec.id = _nextId++;
        const int seq = _typeCounters.value(rec.typeIndex) + 1;
        _typeCounters[rec.typeIndex] = seq;
        rec.name = QString("%1_%2").arg(typeName(rec.typeIndex, lang)).arg(seq);
        //面片运行态台账先入（激活链 setCurrentIndex 会清草稿表，台账不受影响；
        //3D 面轮廓线框+面形心标注消费台账）
        _areaFaceLocals[rec.id] = QVector<int>{ localFace };
        _areaFaceParts[rec.id] = QVector<int>{ partId };
        _areaFaceNodes[rec.id] = QList<QList<int>>{ soup };
        _records.append(rec);
        syncMeasureCache();

        QTableWidgetItem* nameIt = createTableRow(rec);
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        const int vr = nameIt ? _table->row(nameIt) : -1;
        if (vr >= 0)
            _table->selectRow(vr);
        activateRecord(rec.id);	//激活注入记录进编辑态（类型切信号清草稿表→下方补回）
        //草稿四平行表补回（activateRecord 回填 _pickedIds 后面表仍空——补齐后
        //后续保存链 buildRecordFromInput 面积分支与拾取创建同源）
        _pickedIds = { cellRid };
        _pickedFaceLocals = QVector<int>{ localFace };
        _pickedFaceParts = QVector<int>{ partId };
        _pickedFaceNodes = QList<QList<int>>{ soup };
        updateMeasureAnnotations();	//注入即出标注：面轮廓线框+形心面积标注（台账消费）
    }

    void mPostMeasureTool::slot_debugInjectPathRecord(int nodes)
    {
        //[调试] ui-shot N 节点路径数据态注入（FR-36，fr23/32 手法同源）：免拾取交互
        //贪心最远点锚链（X 最小节点起步，逐步取"距已选锚集最小距离"最大者——确定
        //性且前缀稳定，重复调用同参数链不漂移）取 N 个锚点（2~16 夹取；2=旧口径回
        //归同入口），逐段沿真实创建链同源构件 solveMeasureNodePath 求解拼接 pathIds
        //组装 calc 9 记录（typeIndex 9）并激活进编辑态、草稿缓存同步（=后续保存链
        //pathPreserve/draftHit 同源）。**追加语义**（FR-36 需求③取证驱动）：编辑态
        //已是 calc 9 且 _pickedIds 为贪心链前缀时，本调用退化为"续拾"——只把剩余
        //锚点写入 _pickedIds 并走真实拾取下游链（updateDraftNodePathCache 增量解新
        //段→onDraftChanged〔即时保存调度 commitEdit(true)→pathSolve→finishPathSolve
        //draftHit 零重解→updateMeasureAnnotations〕→updatePickStatus），边拾取边显示
        //两帧对比=同记录锚点增长。登记：入口绕过拾取条容器（控制器 pickedData 无
        //程序化写口），下游链与 syncPicksFromController 逐位同口径
        if (!_isCurrStateValid || !_isCurrPostViewport)
            return;
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : -1;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (frameId < 0 || !q || !q->valid())
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int want = qBound(2, nodes, 16);

        //节点型值面探测（fr33 手法对偶域）：注入会话无登记云图时 _pn 标注 v= 行
        //按 B-5 静默省行（FR-23 取证先例）——本驱动逐索引应用渲染探测首个节点型
        //值面（varType==0）激活，命中=v 行随帧可显示；全变量非节点域→保留当前
        //活跃值面（值行省行路径，登记）
        if (auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel())
        {
            if (auto* comboVar = cloudPanel->findChild<QComboBox*>(QString::fromUtf8("comboVariable")))
            {
                const int varCount = comboVar->count();
                for (int i = 0; i < varCount; ++i)
                {
                    comboVar->setCurrentIndex(i);
                    QMetaObject::invokeMethod(cloudPanel.get(), "slot_applyRendering");
                    const auto view = q->value(frameId);
                    if (!view.empty() && view.varType() == 0)
                        break;	//节点型值面已激活（渲染留在该变量上）
                }
            }
        }

        //节点位置（真实号域存取，基准+位移同 slot_debugInjectDistanceRecord 口径）
        auto nodePosAt = [&q, frameId](int rid) {
            MxPostStruct::Vec3 pv;
            QVector3D p;
            if (q->node(rid).position(frameId, pv))
                p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                              static_cast<float>(pv.z));
            return p + toQVector3D(q->node(rid).displacement(frameId));
        };
        QList<int> allNodes;	//有效真实号（连续号域遍历）
        {
            const int nodeTotal = q->nodeCount();
            allNodes.reserve(nodeTotal);
            for (int cId = 0; cId < nodeTotal; ++cId)
            {
                const int rid = q->realIdOf(cId);
                MxPostStruct::Vec3 pv;
                if (rid >= 0 && q->node(rid).position(frameId, pv))
                    allNodes.append(rid);
            }
        }
        if (allNodes.size() < 2)
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("注入放弃：当前结果可用节点不足 2 个。")
                : QString("Injection aborted: fewer than 2 usable nodes."));
            return;
        }

        //贪心最远点锚链（max-min 距离，确定性+前缀稳定）
        QList<int> chain;
        chain.reserve(want);
        {
            int startId = -1;
            float minX = 0.0f;
            bool first = true;
            for (int rid : allNodes)
            {
                const float x = nodePosAt(rid).x();
                if (first || x < minX) { minX = x; startId = rid; }
                first = false;
            }
            chain.append(startId);
            QVector<QVector3D> chainPos;
            chainPos.reserve(want);
            chainPos.append(nodePosAt(startId));
            while (chain.size() < want && chain.size() < allNodes.size())
            {
                int bestId = -1;
                float bestDist = -1.0f;
                for (int rid : allNodes)
                {
                    if (chain.contains(rid))
                        continue;
                    const QVector3D p = nodePosAt(rid);
                    float dMin = std::numeric_limits<float>::max();
                    for (const QVector3D& c : chainPos)
                        dMin = qMin(dMin, (p - c).lengthSquared());
                    if (dMin > bestDist) { bestDist = dMin; bestId = rid; }
                }
                if (bestId < 0 || bestDist <= 0.0f)
                    break;	//候选耗尽/全重合：锚链封顶
                chain.append(bestId);
                chainPos.append(nodePosAt(bestId));
            }
        }
        if (chain.size() < 2)
            return;

        //追加模式（FR-36 需求③取证）：编辑态 calc 9 且当前拾取序=锚链前缀——
        //只追加剩余锚点，走真实拾取下游链（即时保存开=增量求解+实时刷新在本调用
        //返回后经 scheduleImmediateSave 异步落地）
        const int ediApp = dataIndexById(_editingId);
        if (ediApp >= 0 && _records.at(ediApp).page == 9
            && _pickedIds.size() >= 2
            && chain.size() > _pickedIds.size()
            && std::equal(_pickedIds.cbegin(), _pickedIds.cend(), chain.cbegin()))
        {
            _pickedIds = chain.mid(0, want);
            updateDraftNodePathCache(_pickedIds);	//增量解新增尾段（前缀延长判定）
            onDraftChanged();						//dirty→（即时保存）异步保存+3D 刷新
            updatePickStatus();
            return;
        }

        //全量注入：逐段真实链求解拼接（与 buildRecordFromInput case 9 逐字同口径）
        QList<int> solvedPath;
        double pathLength = 0.0;
        for (int k = 1; k < chain.size(); ++k)
        {
            QList<int> seg;
            double segLen = 0.0;
            if (!solveMeasureNodePath(q, frameId, chain.at(k - 1), chain.at(k), seg, segLen))
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("注入放弃：节点 %1→%2 段在模型拓扑上不连通。")
                        .arg(chain.at(k - 1)).arg(chain.at(k))
                    : QString("Injection aborted: segment %1->%2 is not connected.")
                        .arg(chain.at(k - 1)).arg(chain.at(k)));
                return;
            }
            if (solvedPath.isEmpty())
                solvedPath = seg;
            else
            {
                solvedPath.reserve(solvedPath.size() + seg.size());
                for (int i = 1; i < seg.size(); ++i)	//共享端点去重
                    solvedPath.append(seg.at(i));
            }
            pathLength += segLen;
        }

        MeasureRecord rec;
        rec.typeIndex = 9;	//kMeasureDataDefs"节点路径"下标（calc 9）
        rec.page = 9;
        rec.ids = chain;				//拾取序全锚点（FR-36 多节点口径）
        rec.pathIds = solvedPath;		//路径序真实号（含首末）
        rec.rawValues = { pathLength };	//段长和（当前帧参考总长）
        rec.color = _labelColorDraft;
        rec.visible = true;
        rec.labels = gatherStyleFromUi();
        rec.params = PostData::mMeasureTypeParams{};
        rec.id = _nextId++;
        const int seq = _typeCounters.value(rec.typeIndex) + 1;
        _typeCounters[rec.typeIndex] = seq;
        rec.name = QString("%1_%2").arg(typeName(rec.typeIndex, lang)).arg(seq);
        _records.append(rec);
        syncMeasureCache();

        QTableWidgetItem* nameIt = createTableRow(rec);
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        const int vr = nameIt ? _table->row(nameIt) : -1;
        if (vr >= 0)
            _table->selectRow(vr);
        activateRecord(rec.id);	//激活进编辑态（setCurrentIndex 触发切类型清草稿→下方补回）
        //草稿缓存同步（.h 声明口径：=后续保存链 pathPreserve；追加取证经
        //updateDraftNodePathCache extensible 分支只解新增尾段）
        _pickedIds = chain;
        _draftPathAnchors = chain;
        _draftPathIds = solvedPath;
        _draftPathLength = pathLength;
        updateMeasureAnnotations();	//注入即出标注：路径折线+逐节点 _pn 标注
    }

    void mPostMeasureTool::slot_debugInjectElementContourRecord()
    {
        //[调试] ui-shot 单元云图数据态注入（FR-33，仿 FR-26 slot_debugInjectContourRecord
        //两段式——该槽随 P25 冗余清理退役，本体沿 12-技术方案 §3.3 文档口径重建）：
        //①驱动云图面板 comboVariable 逐索引应用渲染（slot_applyRendering 私有槽经
        //  元对象按名可达）探测首个单元型值面（q->value varType==1）——值选择登记为
        //  逐帧登记（换帧惰性装载自动可用），命中后云图渲染留在单元型变量上（图例
        //  可见，证据完整）；拾取单元=当前帧值面值最大的单元（标注值显著可读）。
        //②全部变量非单元域→不驱动变量（保留当前活跃值面），记录仍注入=变量类型
        //  守卫取证路径（raw=NaN 值行省行+保存文案一次性提示；拾取单元取首个 3D
        //  单元，代理口与面积注入同款）。免拾取交互，供坑 40 整窗截图取证与未来
        //  states 扩展
        if (!_isCurrStateValid || !_isCurrPostViewport)
            return;
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : -1;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (frameId < 0 || !q || !q->valid())
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //①云图面板驱动探测首个单元型值面 + 拾取单元=值最大单元
        bool elemVarOn = false;
        int bestRid = -1;
        double bestVal = 0.0;
        if (auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel())
        {
            if (auto* comboVar = cloudPanel->findChild<QComboBox*>(QString::fromUtf8("comboVariable")))
            {
                const int varCount = comboVar->count();
                for (int i = 0; i < varCount && !elemVarOn; ++i)
                {
                    comboVar->setCurrentIndex(i);
                    QMetaObject::invokeMethod(cloudPanel.get(), "slot_applyRendering");
                    const auto view = q->value(frameId);
                    if (view.empty() || view.varType() != 1)
                        continue;
                    elemVarOn = true;
                    for (const auto& kv : view.rows())
                    {
                        if (bestRid < 0 || kv.second > bestVal)
                        {
                            bestVal = double(kv.second);
                            bestRid = kv.first;
                        }
                    }
                }
            }
        }
        if (!elemVarOn)
        {
            //无单元型值面：拾取单元退首个 3D 单元（getAll3DElements，与面积注入
            //同款代理口）；值行 NaN 省行（守卫取证路径）
            auto* proxy = (_postRend != nullptr) ? currentModelProxy(_postRend) : nullptr;
            std::vector<int> elemIds, elemParts;
            if (proxy != nullptr
                && proxy->getAll3DElements(elemIds, elemParts) && !elemIds.empty())
                bestRid = elemIds.front();
            if (bestRid < 0)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("注入放弃：当前结果无可用单元（数据代理未实装）。")
                    : QString("Injection aborted: no resolvable element in current result."));
                return;
            }
        }

        //②沿创建链同源组装记录（raw=创建帧口径：单元域=活跃值面 at(真实单元号)，
        //非单元域=NaN 占位；varName=值选择快照）
        postbridge::PostCorpusQuery::ValueSelectionEntry sel;
        MeasureRecord rec;
        rec.typeIndex = -1;
        for (int i = 0; i < kMeasureDataCount; ++i)
        {
            if (kMeasureDataDefs[i].calc == 13)
            {
                rec.typeIndex = i;
                break;
            }
        }
        rec.page = 13;
        rec.ids = { bestRid };	//ids 语义=单元真实号（FR-33）
        rec.rawValues = { elemVarOn ? bestVal
                                    : std::numeric_limits<double>::quiet_NaN() };
        rec.color = _labelColorDraft;
        rec.visible = true;
        rec.labels = gatherStyleFromUi();
        rec.params = PostData::mMeasureTypeParams{};
        rec.id = _nextId++;
        const int seq = _typeCounters.value(rec.typeIndex) + 1;
        _typeCounters[rec.typeIndex] = seq;
        rec.name = QString("%1_%2").arg(typeName(rec.typeIndex, lang)).arg(seq);
        if (q->valueSelectionFor(frameId, sel))
            rec.varName = QString::fromStdString(sel.variable);
        _records.append(rec);
        syncMeasureCache();

        QTableWidgetItem* nameIt = createTableRow(rec);
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        const int vr = nameIt ? _table->row(nameIt) : -1;
        if (vr >= 0)
            _table->selectRow(vr);
        activateRecord(rec.id);	//激活注入记录进编辑态（类型切信号清草稿表→下方补回）
        _pickedIds = { bestRid };	//草稿补回（后续保存链 buildRecordFromInput case 13 与拾取创建同源）
        if (!elemVarOn)
        {
            //守卫取证路径：一次性状态行提示（与 commitEdit 保存文案同款双语）
            setStatusLabel(lang == 0
                ? QString::fromUtf8("当前云图为节点结果，单元云图测量值行不显示。")
                : QString("Current contour is nodal: element value line hidden."));
        }
        updateMeasureAnnotations();	//注入即出标注：单元线框高亮+形心标注
    }

    void mPostMeasureTool::updateMeasureAnnotations()
    {
        //仅后处理视口：标注连线挂在 REBUILD_PostRender 的标注层（前处理视口无此层）
        if (!_isCurrStateValid || !_isCurrPostViewport)
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        if (_postRend == nullptr)
            return;
        auto postRender = _postRend->getPostRender();
        auto* dimRender = postRender ? postRender->annotations() : nullptr;   // S5 门面直接替换：getDimRender→annotations()（G6，会话一份）
        auto fontRender = postRender ? postRender->getFontRender() : nullptr;
        if (dimRender == nullptr || fontRender == nullptr)
            return;

        // P4-b T2 换源：本函数的帧位移/号映射/单元行读取改经 q。C0 补兜底：
        // q 空=无桥会话（native/vtk、旧格式单文件链）时下方各读点回落旧链
        // db 直读（3DResult q3* 件同款口径），标注照常重建，不再 fail-soft
        // 返回。_postDB 本身为空时走下方旧有空表路径（全部记录不可绘制→
        // 隐藏），不在此拦截。
        const auto q = MIOFile::findPostCorpusQuery(QString());
        const bool qOk = (q && q->valid());

        //H2（审计 M-G2）语料代次校验：常驻链（换帧/相机/变形/插值钩）在面板隐藏
        //期间也消费本函数——隐藏期换模型/重导入结果后语料换代，旧模型镜像记录的
        //引用节点号在新语料号域全部错位，按旧记录重估=错值错位标注。stale 时本轮
        //全部记录按不可绘制走下方整组隐藏路径（标注退场，不画到错位坐标），并
        //解除帧号去重基准（重开后 loadMeasureCache 重绑键+重载镜像即恢复）。
        //键空（无桥会话语料）=守卫不启用，维持既有行为
        const bool corpusStale = (_recordsCorpusKey != nullptr
            && _recordsCorpusKey != corpusSessionKey());
        if (corpusStale)
            _annotatedFrame = -1;

        //当前显示帧的节点位置（与绘制同式：基准坐标+位移）
        mPostGUIData* guidata = (_postRend != nullptr) ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (guidata != nullptr) ? guidata->_cloudFrame : -1;
        // C0 兜底：q 空时整帧位移哈希一次预取（旧链原形态；键=连续号，
        // QHash 写时复制，取一次代价极低）

        //渲染同款位置参数（0.49）：标注绘制与遮挡判定必须与渲染模型同位——渲染
        //模型按"基准 + 位移×变形系数 + 部件爆炸偏移"显示，原实现用全额位移，
        //变形系数≠1 或开爆炸时标注点与渲染表面错开（斜视深度差达 15-25%，用户
        //实测 60° 误隐藏）。测量数值仍用真实位移（不受显示夸大影响），仅位置同步
        QVector3D deformScale(1.0f, 1.0f, 1.0f);
        QHash<int, QVector3D> explodeDis;
        if (postRender != nullptr)
        {
            if (auto* dataProxy = postRender->frameProxy(postRender->currentFrame()))   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
            {
                if (auto* queryProxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(
                        dataProxy->getRendQueryDataProxy()))
                {
                    deformScale = queryProxy->getDeformationScale();
                    explodeDis = queryProxy->getPartExplodeDis();
                }
            }
        }
        //H9（审计 R3-A1）爆炸偏移消费前置表：连续节点号→部件号（爆炸偏移按部件
        //键查表）。仅爆炸态（explodeDis 非空）构建，非爆炸态零开销；经 q 部件族
        //nodeIds（真实号）折连续号建表，一轮标注重估一次，不逐锚点重扫
        QHash<int, int> nodePartOf;
        if (!explodeDis.isEmpty() && qOk)
        {
            for (const int partId : q->parts(frameId))
            {
                for (const int rid : q->part(frameId, partId).nodeIds())
                {
                    const int cIdQ = q->node(rid).continuousId();
                    if (cIdQ >= 0)
                        nodePartOf.insert(cIdQ, partId);
                }
            }
        }
        //渲染空间节点位置（连续 id 口径）：基准 + 位移×变形系数 + 部件爆炸偏移
        // P4-b T2 换源：原整帧位移哈希（旧链一次取全表）改为按节点经 q 取——
        // 连续号先经 realIdOf 折真实号再取该帧位移
        //（q 的位移入参是真实号）。q 内部再折回连续号索引有一次往返，换取
        // renderPosCid 的连续号口径不动（下游轮廓/面节点序都是连续号）。
        // 装载失败/号未登记=零位移，与旧空哈希缺值同语义。
        auto dispAt = [&](int cId) {
            if (qOk)
            {
                const int realId = q->realIdOf(cId);
                const MxPostStruct::Vec3 d =
                    (realId < 0 || frameId < 0) ? MxPostStruct::Vec3{}
                                                : q->node(realId).displacement(frameId);
                return toQVector3D(d);
            }
            // X1 件2：db 兜底旧读随库族退役——q 空按零位移（旧空哈希缺值同语义）。
            return QVector3D();
        };
        auto renderPosCid = [&](int cId) {
            // X1 件2：渲染锚点源随 db 模型表退役——q 侧节点位置+位移（键域=连续号）。
            // H9（审计 R3-A1）：爆炸偏移已消费——explodeDis 按部件号键，经
            // nodePartOf（连续号→部件号前置表，仅爆炸态非空）取本节点所属部件的
            // 爆炸量加进锚点，与渲染模型"基准+位移×变形系数+部件爆炸偏移"同式
            //（known-diff 注销：旧实现 explode 取而零消费、锚点停留未爆炸位置，
            // X2 手测登记的差异随本批转正；查询代理恒零/空哈希（V2 爆炸链未实装）
            // 时行为与旧实现逐位一致）。
            const QVector3D d = dispAt(cId);
            const int realId = qOk ? q->realIdOf(cId) : -1;
            QVector3D base;
            if (realId >= 0)
            {
                MxPostStruct::Vec3 pv;
                if (q->node(realId).position(frameId, pv))
                    base = QVector3D(float(pv.x), float(pv.y), float(pv.z));
            }
            QVector3D pos = base
                + QVector3D(d.x() * deformScale.x(), d.y() * deformScale.y(),
                            d.z() * deformScale.z());
            if (!nodePartOf.isEmpty())
                pos += explodeDis.value(nodePartOf.value(cId, -1));
            return pos;
        };
        auto renderPosReal = [&](int realId) {
            // P4-b T2 换源：真实号→连续号经 q（旧 nodeidmap 折号的唯一在役路径）
            const int cIdQ = (qOk && realId >= 0) ? q->node(realId).continuousId() : -1;
            return renderPosCid(cIdQ);
        };

        //自动隐藏（0.41 裁定口径 + 0.43 深度图判定）：节点不可见 = 投影出视口
        //（直接判不可见）或该像素场景深度被挡（渲染层 isWorldPointVisible 单像
        //素深度回读，内部自带上下文切换）；多节点测量需全部节点均不可见才隐藏
        //标签（判据见节点分支循环）
        auto anchorOccluded = [&postRender](const QVector3D& p) {
            return postRender != nullptr && !postRender->isWorldPointVisible(p);
        };

        //FR-04 随帧重算（Q2=随帧，用户裁定）：标签数值按当前帧真实计算值现场格式化，
        //创建帧 rawValues 快照仅作取值失败回退。delta 类（1/3/4/6）首帧基准预取并入
        //computeRawValuesForFrame（S6 第4轮重接：2 参签名，帧表/位置/位移经 q 逐记录
        //领取——q 读为按节点轻量口，无旧链整帧大哈希拷贝问题）
        //标签文本消费"当前帧真实值"记录副本（0.49 口径：数值用真实位移，仅位置/
        //遮挡锚点用上方渲染同款公式；取值失败回退快照，不留空）
        auto recordForFrame = [&](const MeasureRecord& rec) {
            MeasureRecord cur = rec;
            if (frameId >= 0)
            {
                const QVector<double> rv = computeRawValuesForFrame(rec, frameId);
                if (!rv.isEmpty())
                    cur.rawValues = rv;
            }
            return cur;
        };

        std::vector<std::vector<glm::vec3>> polylines;
        std::vector<glm::vec4> colors;
        std::vector<glm::vec3> markerPoses;   //测量节点标记批量（HyperView 口径：拾取节点高亮）
        std::vector<glm::vec4> markerColors;
        QSet<QString> aliveKeys;
        // 测量标注写路径：旧批量直调渲染接口已退场，改为逐条提交场景标注对象；
        // 本批累积器只作单条几何切片的中间载体。recordId→对象 id 记在 _recordObjectIds
        // 平行表：首建 addObject 接 id、此后恒 updateObject 改参；updateObject 返 false
        // 表示对象 id 已失效（如 detachModel 换绑后）——自动 addObject 重建并回填新 id
        auto submitAnnotationObject = [this, &postRender](int recordId, const mxr::MeasureAnnotationParams& p)
        {
            if (postRender == nullptr) return;
            const int known = _recordObjectIds.value(recordId, -1);
            if (known >= 0 && postRender->updateObject(known, p))
                return;
            const int newId = postRender->addObject(p);
            if (newId >= 0)
                _recordObjectIds.insert(recordId, newId);
            else
                _recordObjectIds.remove(recordId);
        };
        // 隐藏条目：已有场景对象 id 才定向置 visible=false（只改可见位，几何快照保留在
        // 对象里）；无 id 的隐藏条目不建对象（画面本就无该条，避免场景对象无谓增长）
        auto hideAnnotationObject = [this, &postRender](int recordId)
        {
            if (postRender == nullptr) return;
            const int known = _recordObjectIds.value(recordId, -1);
            if (known < 0) return;
            mxr::MeasureAnnotationParams p;
            p.updateMask = mxr::MeasureAnnotationParams::Mask_Visible;
            p.visible = false;
            if (!postRender->updateObject(known, p))
                _recordObjectIds.remove(recordId);   // 台账已无此 id（换绑）：摘表，下轮可见时重建
        };
        //R2-N3（测量审计：标注刷新 O(N²) 治理）：逐条提交的批量闸——批量期间
        //会话侧不再"每分派一次整批重建"（addObject/updateObject/removeObject 各
        //触发 rebuildMeasureAnnotationsInternal），收口合并重建一次。N 条记录一轮
        //刷新从 N×O(N) 重建降为 ×1（50 条≈50 次整批重建+GPU 批量上传 → 1 次），
        //换帧/相机/变形每 tick 各一轮的放大面同步收敛；终态与逐次重建逐位一致
        postRender->beginMeasureBatchUpdate();
        for (const MeasureRecord& rec : _records)
        {
            const size_t plSlice = polylines.size();
            const size_t clSlice = colors.size();
            const size_t mkSlice = markerPoses.size();
            const size_t mcSlice = markerColors.size();
            // 本条切片→台账 params（计算留 GUI，逐条产出；visible 条目带几何）
            auto buildRecordParams = [&rec, &polylines, &colors, &markerPoses, &markerColors,
                                      plSlice, clSlice, mkSlice, mcSlice](bool visible)
            {
                mxr::MeasureAnnotationParams p;
                p.annotationType = rec.page;
                p.visible = visible;
                for (size_t i = plSlice; i < polylines.size(); ++i)
                {
                    QVector<QVector3D> pl;
                    for (const auto& pt : polylines[i])
                        pl.append(QVector3D(pt.x, pt.y, pt.z));
                    p.polylines.append(pl);
                }
                for (size_t i = clSlice; i < colors.size(); ++i)
                    p.colors.append(QVector4D(colors[i].x, colors[i].y, colors[i].z, colors[i].w));
                for (size_t i = mkSlice; i < markerPoses.size(); ++i)
                    p.markerPoses.append(QVector3D(markerPoses[i].x, markerPoses[i].y, markerPoses[i].z));
                for (size_t i = mcSlice; i < markerColors.size(); ++i)
                    p.markerColors.append(QVector4D(markerColors[i].x, markerColors[i].y, markerColors[i].z, markerColors[i].w));
                return p;
            };
            const QString fontKey = QString("mMeasure_%1").arg(rec.id);
            const QString nodeKey = fontKey + "_n";	//节点 ID 标签键（随主键族显隐/回收）
            //FR-23 逐节点标注键（仅 page9 消费）：ID 恒显+距离/值行，与主键族同显隐/回收路径
            const QString pathNodeKey = fontKey + "_pn";
            aliveKeys.insert(fontKey);
            //已解路径记录（page9 且 pathIds 非空）nodeKey 停用——_pn 键 ID 行已覆盖
            //其语义，避免双份节点号叠画（09 §3.2）；键不入 alive 集，旧条目随回收链清除
            if (!(rec.page == 9 && !rec.pathIds.isEmpty()))
                aliveKeys.insert(nodeKey);
            if (rec.page == 9)
                aliveKeys.insert(pathNodeKey);
            //与绘制同口径：仅当前结果来源的记录参与标注；显隐列直接控制 3D 显示。
            //单节点测量（位置/节点云图）同样参与——标记/节点号/值标签照画，
            //仅"连线"要求 ≥2 点（下方分支处理）
            //S6 第4轮重接：旧 drawable 的 _postDB!=nullptr+rec.source==库名+modeldata
            //三源门随库族退役——source 已退役恒空、模型表坍缩，改单源门 qOk（q 空=
            //无桥会话，全部记录按不可绘制走下方隐藏路径）。
            //FR-33：单元云图（page 13）并入单元域显示族——形心标注锚随族，引用域
            //守卫同族跳过（按部件族 rid 匹配自守卫）
            const bool elemDomain = (rec.page == 11 || rec.page == 12 || rec.page == 13);
            //M-M2（审计 D-M-1）引用域守卫（节点域）：①前处理创建的记录（几何点/
            //几何体/面引用域）不画后处理标注——旧实现引用号错配后 renderPos 折不
            //出真实号回退世界原点、数值冻结创建帧快照；②后处理记录引用号在当前
            //语料查无此节点（跨结果库错配）同样整组隐藏——不画到原点、不显示
            //冻结快照值假装正确（列表历史保留可查）。单元域（11/12）不走本判定
            //（按部件族 rid 匹配，centroidCount<=0 路径自守卫）
            //P0（16-根因报告）查表方向修正：rec.ids/rec.pathIds 是真实号（拾取链
            //getVisualNodeIDs 经 realToContinuous 过滤放行=真实号域），域判定必须
            //走"真实号→连续号"正查 q.node(id).continuousId()（realToContinuous
            //哈希，查无=-1）。旧实现误喂 realIdOf（语义=连续号→真实号，下标域
            //0..nodeCount-1）——大模型稀疏真实号（67M~81M≫175743）恒越界恒 -1，
            //守卫误杀整组标注；小模型密集小号落进下标区间侥幸放行（返回值只作
            //<0 判弃，侥幸通过不产生可见错误）。参照 mPostCoordinatePanel:1426
            //书面警示（拾取号已是真实号，不得再套 realIdOf）
            bool refsInDomain = rec.createdInPost;
            if (refsInDomain && !elemDomain)
            {
                for (int id : rec.ids)
                    if (q->node(id).continuousId() < 0) { refsInDomain = false; break; }
                if (refsInDomain && rec.page == 9)
                    for (int id : rec.pathIds)
                        if (q->node(id).continuousId() < 0) { refsInDomain = false; break; }
            }
            //H2：corpusStale/M-M2 引用域并入不可绘制门——语料换代/域外引用一律整组隐藏
            const bool drawable = rec.visible && qOk && !rec.ids.isEmpty()
                && !corpusStale && refsInDomain;
            if (!drawable)
            {
                //隐藏/不可绘制：文字走 setCommonFontIsShow 隐藏（活消费链 ScalarGraph
                //同款路径；clearCommonFont 仅用于记录删除后的条目回收）
                if (_measureFontKeys.contains(fontKey))
                    fontRender->setCommonFontIsShow(fontKey, false);
                if (_measureFontKeys.contains(nodeKey))
                    fontRender->setCommonFontIsShow(nodeKey, false);
                if (_measureFontKeys.contains(pathNodeKey))	//FR-23：整组隐藏含逐节点标注
                    fontRender->setCommonFontIsShow(pathNodeKey, false);
                hideAnnotationObject(rec.id);   // 已有场景对象 id 才定向 visible=false
                continue;
            }

            if (elemDomain)
            {
                //体积/面积（单元拾取）：结果文字置于全部拾取单元节点的均值点（形心）
                //——单元间连线无几何意义，不画节点连线。
                //S6 第4轮重接 known-diff：拾取单元轮廓线框（旧 getHighLightContPointIDs
                //ByElementID 轮廓连续ID两两成对/多边形族 getFaceIDsByElementID 逐边补齐，
                //源=db 模型表）随模型表退役且 q 冻结面无轮廓/面枚举口——线框省略
                //（hasEdge 恒 false），保留形心值文字；单元行经 q 部件族领
                //（part(frame,partId).elements()：rid 真实单元号+nodes 连续节点号，
                //05 正表 §单元信息表行）。
                //FR-31（13-技术方案 §2.2-E）：面积（calc 12）改单元面拾取——有面片
                //台账（运行态，拾取时收集）时形心=选中面片集节点均值（面而非属主整
                //单元），并恢复选中面片轮廓线框（getHighLightVertexByCellFace 面边
                //顶点对，渲染原生高亮同源显示空间——顺带落地 S6 登记的单元线框恢复
                //点；2 点段逐段入批先例同款，颜色=记录色）。台账缺失（旧缓存重载/
                //非 V2 代理）=退化口径：形心回退拾取单元节点均值、线框省略，
                //known-diff 登记。体积（calc 11）单元均值形心路径原样不动（回归
                //保护对象；体线框顺带与否=评审开放项，本期不做）
                QVector3D centroid;
                int centroidCount = 0;
                //FR-33：单元云图线框入参部件号（形心扫描首见属主部件捕获——单元
                //真实号语料内跨部件唯一，首见=唯一；查无（语料换代/引用失效）时
                //centroidCount<=0 早退隐藏，线框自然不画）
                int elemPartId = -1;
                const QList<QList<int>> faceSoups = (rec.page == 12 && rec.createdInPost)
                    ? _areaFaceNodes.value(rec.id) : QList<QList<int>>();
                const bool haveFaceData = (!faceSoups.isEmpty()
                    && faceSoups.size() == rec.ids.size());
                if (haveFaceData)
                {
                    QSet<int> faceNodeSet;
                    for (const QList<int>& soup : faceSoups)
                        for (int rid : soup)
                            faceNodeSet.insert(rid);
                    for (int rid : faceNodeSet)
                    {
                        centroid += renderPosReal(rid);
                        ++centroidCount;
                    }
                }
                else
                {
                    QSet<int> wanted;
                    for (int id : rec.ids)
                        wanted.insert(id);
                    for (int partId : q->parts(frameId))
                    {
                        for (const auto& row : q->part(frameId, partId).elements())
                        {
                            if (!wanted.contains(row.rid))
                                continue;
                            if (elemPartId < 0)
                                elemPartId = partId;	//FR-33 首见属主部件（线框入参）
                            for (int cId : row.nodes)
                            {
                                centroid += renderPosCid(cId);
                                ++centroidCount;
                            }
                        }
                    }
                }
                if (centroidCount <= 0)
                {
                    if (_measureFontKeys.contains(fontKey))
                        fontRender->setCommonFontIsShow(fontKey, false);
                    if (_measureFontKeys.contains(nodeKey))
                        fontRender->setCommonFontIsShow(nodeKey, false);
                    hideAnnotationObject(rec.id);   // 已有场景对象 id 才定向 visible=false
                    continue;
                }
                //自动隐藏（0.46）：形心被遮挡 → 线框与文字整组隐藏（线框批已省略，
                //仅文本隐藏路径生效）
                const bool annotationVisible = !rec.labels.autoHide
                    || !anchorOccluded(centroid / float(centroidCount));
                if (!annotationVisible)
                {
                    if (_measureFontKeys.contains(fontKey))
                        fontRender->setCommonFontIsShow(fontKey, false);
                    if (_measureFontKeys.contains(nodeKey))
                        fontRender->setCommonFontIsShow(nodeKey, false);
                    hideAnnotationObject(rec.id);   // 自动隐藏：场景对象置 visible=false（画面等价整组隐藏）
                    continue;
                }
                //FR-31 面片轮廓线框入批（可见路径才入——早退路径不添几何，防孤儿
                //切片混入后续记录批次）：逐选中面按 (部件号, 属主单元, 局部面号)
                //查面边顶点对（渲染原生高亮同源），每对一段 2 点 polyline 进批
                if (haveFaceData)
                {
                    const QVector<int> faceLocals = _areaFaceLocals.value(rec.id);
                    const QVector<int> faceParts = _areaFaceParts.value(rec.id);
                    mxr::IPostHighLightDataProxy* hlProxy = nullptr;
                    if (postRender != nullptr)
                    {
                        if (auto* fpHl = postRender->frameProxy(postRender->currentFrame()))
                            hlProxy = fpHl->getHighlightDataProxy();
                    }
                    if (hlProxy != nullptr)
                    {
                        const glm::vec4 wireColor(rec.color.redF(), rec.color.greenF(),
                                                  rec.color.blueF(), 1.0f);
                        for (int fi = 0; fi < faceSoups.size()
                                && fi < faceLocals.size() && fi < faceParts.size(); ++fi)
                        {
                            std::vector<glm::vec3> outline;
                            if (!hlProxy->getHighLightVertexByCellFace(faceParts.at(fi),
                                    rec.ids.at(fi), faceLocals.at(fi), outline))
                                continue;	//查无（面不在当前可见面表/非 V2）：该面跳过
                            for (size_t k = 0; k + 1 < outline.size(); k += 2)
                            {
                                std::vector<glm::vec3> seg;
                                seg.reserve(2);
                                seg.push_back(outline[k]);
                                seg.push_back(outline[k + 1]);
                                polylines.push_back(std::move(seg));
                                colors.push_back(wireColor);
                            }
                        }
                    }
                }
                //FR-33 单元云图单元轮廓线框入批（单元高亮口=getHighLightVertexBy
                //MeshID：V2 高亮代理按单元真实号出轮廓棱边对，渲染原生单元拾取高亮
                //同源；无独立"单元集高亮"口，本口即单元粒度等价件）。2D/3D 单元出
                //棱边点对逐对入批（记录色，与面积面线框同机制）；0D/1D 单元出散点
                //列（无棱边语义）线框省略，仅标注。查无（非 V2 代理/单元不在可见
                //面表族）该单元跳过=fail-soft
                if (rec.page == 13 && elemPartId >= 0)
                {
                    mxr::IPostHighLightDataProxy* hlElemProxy = nullptr;
                    if (postRender != nullptr)
                    {
                        if (auto* fpHlEl = postRender->frameProxy(postRender->currentFrame()))
                            hlElemProxy = fpHlEl->getHighlightDataProxy();
                    }
                    if (hlElemProxy != nullptr)
                    {
                        std::vector<glm::vec3> elemOutline;
                        int elemDim = -1;
                        if (hlElemProxy->getHighLightVertexByMeshID(elemPartId,
                                rec.ids.at(0), elemOutline, elemDim)
                            && elemDim >= 2)
                        {
                            const glm::vec4 elemWireColor(rec.color.redF(), rec.color.greenF(),
                                                          rec.color.blueF(), 1.0f);
                            for (size_t k = 0; k + 1 < elemOutline.size(); k += 2)
                            {
                                std::vector<glm::vec3> seg;
                                seg.reserve(2);
                                seg.push_back(elemOutline[k]);
                                seg.push_back(elemOutline[k + 1]);
                                polylines.push_back(std::move(seg));
                                colors.push_back(elemWireColor);
                            }
                        }
                    }
                }
                //结果文字：拾取单元节点均值点（形心）。文本/字号消费记录标签
                //设置；颜色=记录色（默认取标签文本色，列表调整后随调整色）；
                //背景框按标签设置的填充开关与填充颜色。走到此处必可见。
                //FR-33：page 13 标签含门控行（□结果值+labels head），全关时
                //formatMeasureLabelLines 兜底空串——沿用 X12 空文本不提交口径
                //（不产生空标签框；11/12 主值恒非空不受影响）
                const QVector3D centroidPt = centroid / float(centroidCount);
                const QString elemLabelText = formatMeasureLabelLines(recordForFrame(rec), lang);
                if (!elemLabelText.isEmpty())
                {
                    fontRender->appendCommonFont(fontKey,
                        QVector<QVector3D>{ centroidPt },
                        QVector<QString>{ elemLabelText },
                        QVector3D(rec.color.redF(), rec.color.greenF(), rec.color.blueF()),
                        float(rec.labels.fontSize),
                        rec.labels.fill,
                        QVector3D(rec.labels.fillColor.redF(), rec.labels.fillColor.greenF(),
                                  rec.labels.fillColor.blueF()));
                    fontRender->setCommonFontIsShow(fontKey, true);
                }
                else
                {
                    aliveKeys.remove(fontKey);	//空文本不入白名单：旧条目随尾部回收链清除（X12 同款）
                    if (_measureFontKeys.contains(fontKey))
                        fontRender->setCommonFontIsShow(fontKey, false);
                }
                submitAnnotationObject(rec.id, buildRecordParams(true));   // 单元条：FR-31 面积线框/FR-33 单元线框（如有）随几何切片入台账，体积纯文本
                continue;
            }

            QVector<QVector3D> pts;
            //FR-23（09 §3.1/G4）：已解路径记录折线顶点沿 pathIds（路径序含首末，
            //随路径线渲染空间跟随帧/变形/插值）；pathIds 空=旧记录保持沿 ids 拾取序
            const QList<int>& lineIds = (rec.page == 9 && !rec.pathIds.isEmpty())
                ? rec.pathIds : rec.ids;
            for (int id : lineIds)
                pts.append(renderPosReal(id));	//渲染空间位置（含变形系数/爆炸偏移）
            if (pts.isEmpty())
            {
                if (_measureFontKeys.contains(fontKey))
                    fontRender->setCommonFontIsShow(fontKey, false);
                if (_measureFontKeys.contains(nodeKey))
                    fontRender->setCommonFontIsShow(nodeKey, false);
                if (_measureFontKeys.contains(pathNodeKey))	//FR-23：整组隐藏含逐节点标注
                    fontRender->setCommonFontIsShow(pathNodeKey, false);
                hideAnnotationObject(rec.id);   // 已有场景对象 id 才定向 visible=false
                continue;
            }

            //自动隐藏（0.41/0.46 裁定）：标注点/线/节点号/文本作为**整体**随测量
            //对象可见性隐现（HyperView 口径：测量是单一显示实体）——多节点需全部
            //节点被遮挡才隐藏，任一节点可见即整组显示；单节点即该节点自身。
            //FR-23：已解路径记录整组判定采样首/中/末 3 点（任一可见=整组显示），
            //防 N 节点逐点 GL 深度回读风暴（09 §3.3）；其余类型全点判定不变
            bool annotationVisible = !rec.labels.autoHide;
            if (rec.labels.autoHide)
            {
                const bool pathSampling = (rec.page == 9 && !rec.pathIds.isEmpty() && pts.size() > 3);
                for (int i = 0; i < pts.size(); ++i)
                {
                    if (pathSampling && i != 0 && i != pts.size() / 2 && i != pts.size() - 1)
                        continue;
                    if (!anchorOccluded(pts.at(i)))
                    {
                        annotationVisible = true;
                        break;
                    }
                }
            }
            if (!annotationVisible)
            {
                //整组隐藏：文本与节点号标签隐藏，标记/线不入批（批次内无该记录）
                if (_measureFontKeys.contains(fontKey))
                    fontRender->setCommonFontIsShow(fontKey, false);
                if (_measureFontKeys.contains(nodeKey))
                    fontRender->setCommonFontIsShow(nodeKey, false);
                if (_measureFontKeys.contains(pathNodeKey))	//FR-23：整组隐藏含逐节点标注
                    fontRender->setCommonFontIsShow(pathNodeKey, false);
                hideAnnotationObject(rec.id);   // 自动隐藏：场景对象置 visible=false（画面等价整组隐藏）
                continue;
            }

            //节点标记（HyperView 口径：拾取节点高亮，记录色圆点恒可见，随换帧/
            //显隐/删除联动）。单节点测量（位置/节点云图）同样显示
            for (const QVector3D& p : pts)
                markerPoses.push_back({ p.x(), p.y(), p.z() });
            //FR-25 圆半径渲染几何（渲染空间：基准+位移×变形系数+爆炸偏移，随帧/
            //变形/插值既有重建链自动跟随；真实空间数值口径见 computeRawValues
            //ForFrame——0.49 双口径：数值=真实位移、几何=渲染空间，FR-23 同构）。
            //渲染空间退化（共线/重合）独立判定：回退既有三点折线+首末中点锚，
            //无圆心标记/半径线（与真实空间标注省行互不牵制，11-技术方案 §3.2）
            QVector3D circleCenterR;
            float circleRadiusR = 0.0f;
            bool circleValidR = false;
            if (rec.page == 7 && pts.size() >= 3)
            {
                circleValidR = circumCenter3D(pts.at(0), pts.at(1), pts.at(2), circleCenterR);
                if (circleValidR)
                    circleRadiusR = (pts.at(0) - circleCenterR).length();
            }
            {
                const glm::vec4 recColor(rec.color.redF(), rec.color.greenF(),
                                         rec.color.blueF(), 1.0f);
                for (int i = 0; i < pts.size(); ++i)
                    markerColors.push_back(recColor);
                //FR-25 圆心标记（HyperView Circle Radius 圆心点标记口径，记录色
                //同节点标记；渲染空间退化时不出现——回退三角形形态）
                if (rec.page == 7 && circleValidR)
                {
                    markerPoses.push_back({ circleCenterR.x(), circleCenterR.y(),
                                            circleCenterR.z() });
                    markerColors.push_back(recColor);
                }
            }

            //FR-27 D1-2/D1-3：最小距离渲染空间最近点对（i<j 全对欧氏距离取最小，
            //与数值通道"两两最近点对"同构——数值用真实位移、几何用渲染空间，
            //0.49 双口径 FR-25 同构）。连线两端与标注锚共用本对；2 节点时 (0,1)
            //与旧"基准→最近对比点"线/首末中点锚的差异见下方锚点分支登记
            int minDistA = 0;
            int minDistB = 1;
            if (rec.page == 10 && pts.size() >= 2)
            {
                float mdBest = (pts[1] - pts[0]).length();
                for (int i = 0; i < pts.size(); ++i)
                {
                    for (int j = i + 1; j < pts.size(); ++j)
                    {
                        const float md = (pts[j] - pts[i]).length();
                        if (md < mdBest)
                        {
                            mdBest = md;
                            minDistA = i;
                            minDistB = j;
                        }
                    }
                }
            }

            //结果文字锚点：角度类（夹角/增量角度，第2拾取为角点）置于角点附近——
            //沿角平分线向角内偏移短边长的 1/4（标注贴近夹角，且避开角点上的节点
            //号标签）；FR-25 圆半径锚=圆心（圆心标记侧，HyperView 口径——圆心坐
            //标行随主标签显示在圆心旁，不挂节点侧）；FR-27 D1-3 最小距离锚=最近
            //点对中点（与连线两端一致，替换旧首末中点锚）；单节点（位置/节点云图）
            //锚在节点处；其余多节点=首末点中点
            QVector3D labelAnchor;
            if ((rec.page == 5 || rec.page == 6) && pts.size() >= 3)
            {
                const QVector3D vtx = pts[1];
                const QVector3D d1 = pts[0] - vtx;
                const QVector3D d2 = pts[2] - vtx;
                const float l1 = d1.length();
                const float l2 = d2.length();
                if (l1 > 1e-6f && l2 > 1e-6f)
                {
                    const QVector3D bisector = (d1 / l1 + d2 / l2).normalized();
                    labelAnchor = vtx + bisector * (0.25f * qMin(l1, l2));
                }
                else
                    labelAnchor = vtx;	//退化（共点）：直接锚角点
            }
            else if (rec.page == 7 && circleValidR)
            {
                labelAnchor = circleCenterR;	//FR-25：圆心标记侧（渲染空间退化回退中点锚）
            }
            else if (rec.page == 10 && pts.size() >= 2)
            {
                labelAnchor = (pts[minDistA] + pts[minDistB]) / 2.0f;	//FR-27 D1-3：最近点对中点
            }
            else
            {
                labelAnchor = (pts.size() >= 2)
                    ? (pts.front() + pts.back()) / 2.0f : pts.front();
            }

            //单节点测量（位置/节点云图）：值标签挂到节点**右下方**（HyperView
            //口径）——沿相机右向偏 10px、向下偏"标签高度+6px"，节点圆点完全
            //露出，首行节点号悬在框顶清晰可读。标签高度按行数×行距×字号估算
            if (pts.size() == 1 && postRender != nullptr)
            {
                const mxr::CameraState& cam = postRender->getLastCameraState();
                const glm::dvec3 fwd(cam.eye_dir.x, cam.eye_dir.y, cam.eye_dir.z);
                const glm::dvec3 upv(cam.up.x, cam.up.y, cam.up.z);
                const glm::dvec3 rightv = glm::normalize(glm::cross(fwd, upv));
                const double wpp = cam.world_per_pixel;
                //锚点 = 首行基线：框顶在锚点上方 ≈0.425×字号（首行上伸部分），
                //后续行向下生长——下移量只需首行上伸+间隙，与行数无关
                const double offRight = wpp * 10.0;
                const double offDown = wpp * (0.425 * rec.labels.fontSize + 6.0);
                labelAnchor += QVector3D(
                    float((rightv.x * offRight) - (upv.x * offDown)),
                    float((rightv.y * offRight) - (upv.y * offDown)),
                    float((rightv.z * offRight) - (upv.z * offDown)));
            }

            //节点号小标签：多节点测量逐节点画（小字号随记录色，恒显——节点号
            //标注不挂在显示前缀上）；单节点测量的节点号在值标签首行（见
            //formatMeasureLabelLines，避免与值标签同锚重叠）。
            //FR-23：已解路径记录 nodeKey 停用（_pn 键 ID 行覆盖其语义，09 §3.2）
            if (rec.page == 9 && !rec.pathIds.isEmpty())
            {
                if (_measureFontKeys.contains(nodeKey))
                    fontRender->setCommonFontIsShow(nodeKey, false);
            }
            else if (pts.size() >= 2)
            {
                QVector<QVector3D> idPos;
                QVector<QString> idTxt;
                for (int i = 0; i < pts.size(); ++i)
                {
                    idPos.append(pts[i]);
                    idTxt.append(QString::number(rec.ids.at(i)));
                }
                fontRender->appendCommonFont(nodeKey, idPos, idTxt,
                    QVector3D(rec.color.redF(), rec.color.greenF(), rec.color.blueF()),
                    qMax(12.0f, float(rec.labels.fontSize) * 0.75f));
                fontRender->setCommonFontIsShow(nodeKey, true);
            }
            else if (_measureFontKeys.contains(nodeKey))
            {
                fontRender->setCommonFontIsShow(nodeKey, false);
            }

            //FR-23 逐节点标注（_pn 键，FontRender Common 通道，N 节点单键一次提交，
            //09 §3.2）：行序=①节点 ID（真实号，恒显）②到前一节点距离（params.
            //showPathDistance 且 i>0，当前帧真实位置欧氏差）③自身结果值（params.
            //showPathValue 门控——节点域 varType==0 沿节点值、单元域 varType==1
            //沿段属主单元值（FR-30，"d="行后加"v="行），无值域整行静默省略——
            //B-5 口径）。距离/数值用真实位移（不乘变形系数/爆炸偏移，0.49 裁定）；
            //锚点=渲染空间位置（随帧/变形/插值既有重建链自动跟随——显隐复选切换
            //只重建标注不重解，裁定②）。字号=节点号小标签同款 0.75×；颜色=记录色；
            //底框按 labels.fill。N>kPathLabelNodeLimit 降级：首/中/末 3 节点保留
            //三行完整标注，其余仅裸 ID
            if (rec.page == 9 && !rec.pathIds.isEmpty())
            {
                const LabelSettings& plb = rec.labels;
                auto pfmt = [&plb](double v) {
                    return plb.scientific ? QString::number(v, 'e', plb.precision)
                        : QString::number(v, 'f', plb.precision);
                };
                //距离数据源：路径节点当前帧真实位置（基准+位移）。
                //X7（第2轮R1'）：位置读失败节点逐点标记，d 行按端点失败省行——
                //不再按零位兜底算距离（与 computeRawValuesForFrame 失败回退口径一致）
                QVector<QVector3D> realPos;
                QVector<bool> realPosOk;
                const bool needDist = rec.params.showPathDistance;
                if (needDist)
                {
                    realPos.reserve(rec.pathIds.size());
                    realPosOk.reserve(rec.pathIds.size());
                    for (int rid : rec.pathIds)
                    {
                        QVector3D p;
                        bool ok = false;
                        if (qOk && frameId >= 0)
                        {
                            MxPostStruct::Vec3 pv;
                            if (q->node(rid).position(frameId, pv))
                            {
                                ok = true;
                                p = QVector3D(float(pv.x), float(pv.y), float(pv.z));
                            }
                            p += toQVector3D(q->node(rid).displacement(frameId));
                        }
                        realPos.append(p);
                        realPosOk.append(ok);
                    }
                }
                //结果值数据源：当前帧登记值面——节点域（varType==0）沿节点 v= 行
                //（既有）；单元域（varType==1）FR-30 沿段取属主单元值（"d="行后加
                //"v="行：节点 i 的值=段 i-1 属主单元的当前帧单元值，首节点取其后
                //第一条路径边——旧链 mPostResultPath 边-单元关联口径 cpp:655 同源）。
                //单元值可用性按 rows 值表核对（ValueView::at 对缺值单元静默回 0，
                //不可用即省行——"现状静默省行改有值显示"口径）；□结果值复选
                //（params.showPathValue）对两域值行同门控。empty()（未登记/未装载）
                //两域都不出值行
                std::optional<postbridge::PostCorpusQuery::ValueView> valView;
                bool nodalValReady = false;
                bool elemValReady = false;
                QHash<int, float> elemVals;	//单元域值表（键=真实单元号）
                if (qOk && frameId >= 0 && rec.params.showPathValue)
                {
                    valView = q->value(frameId);
                    nodalValReady = (!valView->empty() && valView->varType() == 0);
                    if (!valView->empty() && valView->varType() == 1)
                    {
                        for (const auto& kv : valView->rows())
                            elemVals.insert(kv.first, kv.second);
                        elemValReady = !elemVals.isEmpty();
                    }
                }
                //FR-30 段属主惰性解析（仅单元域值行消费）：recordId 缓存命中直用；
                //未命中经平行边表重建拓扑图解析一次入缓存（PathSolver 零改动，建图
                //侧平行边表旁路）。语料换代键守卫（H2 同款）整表清空；重解链
                //（finishPathSolve）remove 旧解防错配。缓存运行态不随记录持久——
                //重开后台账缺失按本链惰性重建（与 13-技术方案 R3 升级口径对齐）
                QVector<int> segOwners;
                if (elemValReady)
                {
                    void* elemCorpusKey = corpusSessionKey();
                    if (_pathElemCorpusKey != elemCorpusKey)
                    {
                        _pathElemCorpusKey = elemCorpusKey;
                        _pathElemCache.clear();
                    }
                    const auto cacheIt = _pathElemCache.constFind(rec.id);
                    if (cacheIt != _pathElemCache.constEnd())
                    {
                        segOwners = cacheIt.value();
                    }
                    else
                    {
                        QHash<qint64, int> edgeOwners;
                        PathSolver ownerSolver;
                        buildMeasureTopoGraph(q, frameId, ownerSolver, &edgeOwners);
                        segOwners = resolvePathSegmentOwners(edgeOwners, q, rec.pathIds);
                        _pathElemCache.insert(rec.id, segOwners);
                    }
                }
                const int pnCount = pts.size();
                const bool degraded = (pnCount > kPathLabelNodeLimit);
                QVector<QVector3D> pnPos;
                QVector<QString> pnTxt;
                pnPos.reserve(pnCount);
                pnTxt.reserve(pnCount);
                for (int i = 0; i < pnCount; ++i)
                {
                    const int rid = rec.pathIds.at(i);
                    const bool fullLabel = !degraded || i == 0 || i == pnCount / 2 || i == pnCount - 1;
                    if (!fullLabel)
                    {
                        pnPos.append(pts.at(i));
                        pnTxt.append(QString::number(rid));	//降级：其余节点仅裸 ID
                        continue;
                    }
                    QString txt = QString::number(rid);	//ID 行恒显
                    if (i > 0 && needDist && realPosOk.at(i) && realPosOk.at(i - 1))
                        txt += QString::fromUtf8("\nd = %1").arg(
                            pfmt(double((realPos.at(i) - realPos.at(i - 1)).length())));
                    if (nodalValReady)
                    {
                        const int pnCId = q->node(rid).continuousId();
                        if (pnCId >= 0)
                            txt += QString("\nv = %1").arg(pfmt(double(valView->at(pnCId))));
                    }
                    else if (elemValReady)
                    {
                        //FR-30 单元域值行：段 i-1 属主单元当前帧值（首节点取其后第一
                        //条路径边）；段查无属主（-1）或值表无该单元=整行省略（B-5）。
                        //known-diff：内部共享棱多属主=首见属主值，非平均值
                        const int segIdx = (i > 0) ? i - 1 : 0;
                        const int ownerRid = (segIdx < segOwners.size())
                            ? segOwners.at(segIdx) : -1;
                        if (ownerRid >= 0 && elemVals.contains(ownerRid))
                            txt += QString("\nv = %1").arg(pfmt(double(elemVals.value(ownerRid))));
                    }
                    pnPos.append(pts.at(i));
                    pnTxt.append(txt);
                }
                fontRender->appendCommonFont(pathNodeKey, pnPos, pnTxt,
                    QVector3D(rec.color.redF(), rec.color.greenF(), rec.color.blueF()),
                    qMax(12.0f, float(rec.labels.fontSize) * 0.75f),
                    rec.labels.fill,
                    QVector3D(rec.labels.fillColor.redF(), rec.labels.fillColor.greenF(),
                              rec.labels.fillColor.blueF()));
                fontRender->setCommonFontIsShow(pathNodeKey, true);
            }
            else if (_measureFontKeys.contains(pathNodeKey))
            {
                fontRender->setCommonFontIsShow(pathNodeKey, false);	//旧解失效（重存降级）残留隐藏
            }

            //连线仅多节点测量绘制（≥2）；最小距离（FR-27 D1-2）画最近点对两端
            //（上方 minDistA/minDistB，渲染空间与数值通道同构），其余按拾取序连线。
            //FR-25 圆半径（渲染空间圆有效）：画过三节点的圆弧折线（48 段闭合，
            //三点定面参数化，起始方位=第 1 拾取节点）+半径线（圆心→圆上参考点=
            //第 1 拾取节点）两条折线，各配记录色（colors 与 polylines 一一对应
            //既有机制）；渲染空间退化（共线/重合）回退下方既有拾取序三点折线
            if (rec.page == 7 && circleValidR && pts.size() >= 3)
            {
                const QVector3D arcN = QVector3D::crossProduct(pts[1] - pts[0], pts[2] - pts[0]);
                const QVector3D arcU = (pts[0] - circleCenterR).normalized();
                const QVector3D arcW = QVector3D::crossProduct(arcN, arcU).normalized();
                const double arcStep = 6.28318530717958647692 / double(kCircleArcSegments);
                std::vector<glm::vec3> arc;
                arc.reserve(size_t(kCircleArcSegments) + 1);
                for (int i = 0; i <= kCircleArcSegments; ++i)
                {
                    const QVector3D p = circleCenterR
                        + arcU * float(circleRadiusR * std::cos(i * arcStep))
                        + arcW * float(circleRadiusR * std::sin(i * arcStep));
                    arc.push_back({ p.x(), p.y(), p.z() });
                }
                polylines.push_back(std::move(arc));
                colors.push_back({ float(rec.color.redF()), float(rec.color.greenF()),
                                   float(rec.color.blueF()), 1.0f });
                std::vector<glm::vec3> rad;
                rad.reserve(2);
                rad.push_back({ circleCenterR.x(), circleCenterR.y(), circleCenterR.z() });
                rad.push_back({ pts[0].x(), pts[0].y(), pts[0].z() });
                polylines.push_back(std::move(rad));
                colors.push_back({ float(rec.color.redF()), float(rec.color.greenF()),
                                   float(rec.color.blueF()), 1.0f });
            }
            else if (pts.size() >= 2)
            {
                std::vector<glm::vec3> pl;
                if (rec.page == 10)
                {
                    //FR-27 D1-2：连线=最近点对两端（2 节点=(0,1) 与旧线逐位一致零回归）
                    pl.push_back({ pts[minDistA].x(), pts[minDistA].y(), pts[minDistA].z() });
                    pl.push_back({ pts[minDistB].x(), pts[minDistB].y(), pts[minDistB].z() });
                }
                else
                {
                    for (const QVector3D& p : pts)
                        pl.push_back({ p.x(), p.y(), p.z() });
                }
                polylines.push_back(std::move(pl));
                colors.push_back({ float(rec.color.redF()), float(rec.color.greenF()),
                                   float(rec.color.blueF()), 1.0f });
            }

            //FR-27 E2：夹角/增量角度顶点弧线（渲染空间）——两臂向量叉积定面、以
            //角点（第 2 拾取）为心参数化弧（kAngleArcSegments=36 段，弧跨角=两臂
            //当前主值 0-180°，随帧/变形/插值既有重建链自动跟随；FR-25 弧手法复用：
            //u=臂 1 单位向、w=臂 2 正交分量单位向，弧终点精确落在臂 2 上）。半径=
            //短臂长的 1/4（与角点标注锚偏移系数一致，锚点恰在弧中点平分线位）。
            //退化（零臂/共线叉积模≈0——含 0° 与 180° 共线两端）不画弧，两臂折线
            //保留（上方拾取序连线）
            if ((rec.page == 5 || rec.page == 6) && pts.size() >= 3)
            {
                const QVector3D arcVtx = pts[1];
                const QVector3D arcD1 = pts[0] - arcVtx;
                const QVector3D arcD2 = pts[2] - arcVtx;
                const float arcL1 = arcD1.length();
                const float arcL2 = arcD2.length();
                const QVector3D arcN = QVector3D::crossProduct(arcD1, arcD2);
                if (arcL1 > 1e-6f && arcL2 > 1e-6f
                    && arcN.length() > 1e-6f * arcL1 * arcL2)
                {
                    const QVector3D arcU = arcD1 / arcL1;
                    const QVector3D arcW = (arcD2
                        - QVector3D::dotProduct(arcD2, arcU) * arcU).normalized();
                    const double arcSpan = std::acos(qBound(-1.0,
                        double(QVector3D::dotProduct(arcU, arcD2 / arcL2)), 1.0));
                    const float arcR = 0.25f * qMin(arcL1, arcL2);
                    std::vector<glm::vec3> varc;
                    varc.reserve(size_t(kAngleArcSegments) + 1);
                    for (int i = 0; i <= kAngleArcSegments; ++i)
                    {
                        const double t = arcSpan * double(i) / double(kAngleArcSegments);
                        const QVector3D p = arcVtx
                            + arcU * float(arcR * std::cos(t))
                            + arcW * float(arcR * std::sin(t));
                        varc.push_back({ p.x(), p.y(), p.z() });
                    }
                    polylines.push_back(std::move(varc));
                    colors.push_back({ float(rec.color.redF()), float(rec.color.greenF()),
                                       float(rec.color.blueF()), 1.0f });
                }
            }

            //结果文字：文本/字号消费记录标签设置（位置测量多行 X/Y/Z 且首行节点
            //号，向量类主值按显示前缀开关带 Mag/X 标注）；颜色=记录色；背景框按
            //标签设置的填充开关与填充颜色。走到此处必可见（不可见已提前整组隐藏）。
            //X12（第2轮R1'）：显示编号/名称全关+内容行全关时 formatMeasureLabelLines
            //兜底空串——空文本不提交 appendCommonFont（不产生空标签框）；head 恒在
            //场景（任一 head 成分在）不受影响
            const QString labelText = formatMeasureLabelLines(recordForFrame(rec), lang);
            if (!labelText.isEmpty())
            {
                fontRender->appendCommonFont(fontKey,
                    QVector<QVector3D>{ labelAnchor },
                    QVector<QString>{ labelText },
                    QVector3D(rec.color.redF(), rec.color.greenF(), rec.color.blueF()),
                    float(rec.labels.fontSize),
                    rec.labels.fill,
                    QVector3D(rec.labels.fillColor.redF(), rec.labels.fillColor.greenF(),
                              rec.labels.fillColor.blueF()));
                fontRender->setCommonFontIsShow(fontKey, true);
            }
            else
            {
                aliveKeys.remove(fontKey);	//空文本不入白名单：旧条目随尾部回收链清除
                if (_measureFontKeys.contains(fontKey))
                    fontRender->setCommonFontIsShow(fontKey, false);
            }
            submitAnnotationObject(rec.id, buildRecordParams(true));   // 提交本条对象（标记+折线几何切片）
        }
        //R2-N3：批量闸收口——本轮全部提交合并为一次会话整批重建
        postRender->endMeasureBatchUpdate();
        //回收已删除记录的字体条目（删除后不在 _records，循环够不到）
        for (const QString& k : _measureFontKeys)
            if (!aliveKeys.contains(k))
                fontRender->clearCommonFont(k);
        _measureFontKeys = aliveKeys;
        // 测量标注：上述循环内已逐条提交场景标注对象（渲染端 rebuildMeasureAnnotationsInternal
        // 统一 clear+批量提交，净产物与原"整批提交"链逐像素等价）
        //FR-05：无论哪个入口触发重建，同步刷新换帧去重基准——任何入口触发后缓存
        //不陈旧，后续真实换帧不会被误跳过
        _annotatedFrame = (guidata != nullptr) ? guidata->_cloudFrame : -1;
        //Capability 层更新按需消费：不请求重绘时视口停留旧帧（断点暂停反而"生效"
        //即此因）——标注/文字变更后强制视口重绘（同标注面板 updatePaint 惯例）
        if (_postRend != nullptr)
            _postRend->updatePaint();
        //FR-04：复核弹窗已展开详情行可见时随本次重建同步重算刷新（不可见内部自跳过）
        refreshExpandedReviewDetails();
    }

    void mPostMeasureTool::clearMeasureAnnotations()
    {
        if (!_isCurrStateValid || !_isCurrPostViewport || _postRend == nullptr)
            return;
        auto postRender = _postRend->getPostRender();
        auto fontRender = postRender ? postRender->getFontRender() : nullptr;
        // 清空全部测量标注：删除场景中全部标注对象（removeAllSceneObjects 逐条
        // removeObject 触发重建收敛为空），并重置 recordId→对象 id 平行表；
        // 字体标签照旧直清。
        // R2-N3：逐条 removeObject 批内合并——批量闸内挂起整批重建，收口一次
        //（O(N) 次摘除 ×1 次重建）
        if (postRender != nullptr)
        {
            postRender->beginMeasureBatchUpdate();
            PostCommon::removeAllSceneObjects(postRender.get(), mxr::SceneObjectType::MeasureAnnotation);
            postRender->endMeasureBatchUpdate();
        }
        _recordObjectIds.clear();
        if (fontRender != nullptr)
            for (const QString& k : _measureFontKeys)
                fontRender->clearCommonFont(k);
        _measureFontKeys.clear();
        if (_postRend != nullptr)
            _postRend->updatePaint();
    }

    //FR-04 随帧重算原语（plotRecords 同口径，评审 B2 已核）：节点位置=基准坐标+全位移
    //（真实位移，不含变形系数/爆炸偏移——0.49 裁定）；calcValue 桶={1,4,5,6,7,9,10}、
    //c0 基准桶={1,3,4,6}（评审 S1 点名）、calc8 走激活云图变量逐帧查值、calc11/12 走引擎
    //逐帧。返回空向量=当前帧取值失败（激活结果非节点数据/缺值/空帧），调用方回退创建帧
    //快照，不留空、不崩溃
    QVector<double> mPostMeasureTool::computeRawValuesForFrame(const MeasureRecord& rec, int frameId) const
    {
        //S6 第4轮重接（X1 件2 截断恢复）：旧链 db 读（getModelData/getDisplacement
        //DataByFrameID/getResultDataByFrameID/CaluElements*ByFrame/getCaseFrameNames
        //AndIDs）随 mPostDataBase 退役，全量改经 q 门面同语义直读（与 buildRecord
        //FromInput/nodeCoordinate 同款映射口径）。q 空=无桥会话 → 返回空（调用方
        //回退创建帧快照，与旧 _postDB==nullptr 同语义）。
        //P02（多维审计 R1）：待定义记录（引用数不足）不逐帧重算——同 plotRecords
        //引用数守卫口径（cpp plotRecords 循环内同款判断），防两点距离等分支 c[1]
        //越界读（悬停 tooltip 即触达）
        if (frameId < 0 || rec.ids.size() < nodesForCalc(rec.page))
            return {};
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (!q || !q->valid())
            return {};

        //节点云图：按当前激活云图变量查该帧节点值（plotRecords calc8 同款，非节点
        //域/缺值失败）——value(frame).varType()=旧 resultFlag 域门、at(连续号)=旧
        //frameVals.value(cId)（mPost3DResult q3* 件同款先例）
        if (rec.page == 8)
        {
            const auto view = q->value(frameId);
            const int cId = q->node(rec.ids.at(0)).continuousId();
            if (view.empty() || view.varType() != 0 || cId < 0)
                return {};
            return { double(view.at(cId)) };
        }

        //FR-33 单元云图随帧：按当前激活云图变量查该帧单元值（page 8 对偶）——
        //单元域门（varType==1）+真实单元号直读（FR-30 口径；ValueView::at 对缺值
        //单元静默回 0，故经 rows 值表核对成员，查无该单元=取值失败）。失败返回空
        //→调用方回退创建帧快照（NaN 创建快照=值行省行，变量类型守卫 B-5 口径）
        if (rec.page == 13)
        {
            const auto view = q->value(frameId);
            if (view.empty() || view.varType() != 1)
                return {};
            const int rid = rec.ids.at(0);
            for (const auto& kv : view.rows())
            {
                if (kv.first == rid)
                    return { double(kv.second) };
            }
            return {};
        }

        //体积：旧口 db CaluElementsVolumeByFrame 随库族退役且 q 无对等口（见
        //buildRecordFromInput 同款登记）——返回空，调用方回退创建帧快照（记录本就
        //创建不出，防御分支）
        if (rec.page == 11)
            return {};

        //FR-31 面积逐帧跟随（裁定④=跟随真实位移，与路径长度口径一致）：面汤按
        //当前帧坐标（基准+真实位移）逐三角形求和——与创建帧引擎严格同源构件
        //faceSoupAreaAtFrame（FR-04 对拍口径）。台账缺失（旧缓存重载——运行态表
        //不持久，known-diff）/当前帧节点读失败=返回空，调用方回退创建帧快照
        //（现契约）；部分面无效跳过求和（与创建帧同判）
        if (rec.page == 12)
        {
            const QList<QList<int>> soups = _areaFaceNodes.value(rec.id);
            if (soups.isEmpty())
                return {};
            double total = 0.0;
            int validFaces = 0;
            for (const QList<int>& soup : soups)
            {
                double a = 0.0;
                if (faceSoupAreaAtFrame(q, frameId, soup, a))
                {
                    total += a;
                    ++validFaces;
                }
            }
            if (validFaces == 0)
                return {};
            return { total };
        }

        //FR-23（09 §2.4/G5）：节点路径已解记录（pathIds 非空）沿路径逐段累加当前帧
        //相邻节点真实距离（主值口径不变=标量总长；详情曲线/主标签/tooltip 全部自然
        //跟随帧）。pathIds 空（旧记录/开放拾取折线）→ 保持下方现行沿 ids 折线式
        if (rec.page == 9 && !rec.pathIds.isEmpty())
        {
            QVector<QVector3D> pp;
            pp.reserve(rec.pathIds.size());
            for (int rid : rec.pathIds)
            {
                MxPostStruct::Vec3 pv;
                if (!q->node(rid).position(frameId, pv))
                    return {};
                pp.append(QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                    static_cast<float>(pv.z))
                    + toQVector3D(q->node(rid).displacement(frameId)));
            }
            double total = 0.0;
            for (int i = 1; i < pp.size(); ++i)
                total += double((pp.at(i) - pp.at(i - 1)).length());
            return { total };
        }

        //其余：节点位置原语求值（plotRecords else 分支同款）——位置=基准坐标、
        //位移缺值=零向量（与旧空哈希缺值同语义）；位置读不到=取值失败
        QVector<QVector3D> c;
        c.reserve(rec.ids.size());
        for (int id : rec.ids)
        {
            MxPostStruct::Vec3 pv;
            if (!q->node(id).position(frameId, pv))
                return {};
            c.append(QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                               static_cast<float>(pv.z))
                + toQVector3D(q->node(id).displacement(frameId)));
        }

        //delta 类（3/4）：首帧基准位置（首个活跃帧；取不到时 calcValue 内退化
        //为当前值）——帧号取 frames().ids() 首元素（旧 getCaseFrameNamesAndIDs 首个
        //非空帧同语义）。FR-27 D1-1/③：增量类（1/6）基准改逐时间步（下方 cPrev），
        //不再消费首帧 c0
        QVector<QVector3D> c0;
        if (rec.page == 3 || rec.page == 4)
        {
            const std::vector<int> frameIds = q->frames().ids();
            if (!frameIds.empty())
            {
                const int f0 = frameIds.front();
                for (int id : rec.ids)
                {
                    MxPostStruct::Vec3 pv;
                    QVector3D p;
                    if (q->node(id).position(f0, pv))
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                    c0.append(p + toQVector3D(q->node(id).displacement(f0)));
                }
            }
        }

        //FR-27 D1-1/③：增量类（1/6）上一步基准位置——活跃帧表中 frameId 的前一个
        //帧（帧序相邻，HyperView incremental 逐时间步语义）；frameId 为首帧或不在
        //活跃帧表（帧缺失）→ cPrev 空，calcValue 内退化为当前值=增量 0
        QVector<QVector3D> cPrev;
        if (rec.page == 1 || rec.page == 6)
        {
            const std::vector<int> frameIds = q->frames().ids();
            const auto it = std::find(frameIds.begin(), frameIds.end(), frameId);
            if (it != frameIds.end() && it != frameIds.begin())
            {
                const int fp = *std::prev(it);
                for (int id : rec.ids)
                {
                    MxPostStruct::Vec3 pv;
                    QVector3D p;
                    if (q->node(id).position(fp, pv))
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                    cPrev.append(p + toQVector3D(q->node(id).displacement(fp)));
                }
            }
        }

        //raw 向量按 buildRecordFromInput 同款契约组装；标量/角度类取值走 calcValue
        //（与详情曲线 plotRecords 严格同源，FR-04 同源对拍验收口径）
        const QVector<QVector3D>& c0u = c0.size() >= c.size() ? c0 : c;
        switch (rec.page)
        {
        case 0: { const QVector3D v = c[1] - c[0]; return { v.x(), v.y(), v.z() }; }		//两点距离
        case 1: return { calcValue(1, c, c0, 3, cPrev) };									//增量距离（逐时间步增量，FR-27 D1-1）
        case 2: return { c[0].x(), c[0].y(), c[0].z() };									//位置
        case 3: { const QVector3D v = (c[0] - c0u[0]) - (c[1] - c0u[1]);				//相对位移
                  return { v.x(), v.y(), v.z() }; }
        case 4: return relativeAngleRaw(c, c0);										//相对角度（度；FR-24 四元组，与创建帧同源）
        case 5: return { calcValue(5, c, c0, 3) };										//夹角（度）
        case 6: return { calcValue(6, c, c0, 3, cPrev) };									//增量角度（逐时间步增量，FR-27③）
        case 7: return circleCircumRaw(c);											//圆半径（FR-25 四元组，随帧重算圆心/半径，与创建帧同源）
        case 9: return { calcValue(9, c, c0, 3) };										//节点路径（折线总长）
        case 10: return { calcValue(10, c, c0, 3) };									//最小距离
        }
        return {};
    }

    //云图/动画换帧全局通知（postCloudFrameChanged，全局单例信号、不带视口名）：
    //以"本视口帧号是否真实变化"为去重判据（02 §2 FR-01 视口隔离口径：他视口换帧
    //本视口帧号未变 → 去重跳过）；播放中按 Q3 落帧口径门控
    void mPostMeasureTool::slot_onCloudFrameChanged()
    {
        //守卫与 updateMeasureAnnotations 同款（评审 S4：_postRend 空判前置）——
        //S6 第4轮重接（X1 件2 截断恢复）：旧 _postDB==nullptr 守卫位随库族退役删
        //（换帧联动本身不读 db，标注重建链 updateMeasureAnnotations 内自守卫 q 态）
        if (!_isCurrStateValid || !_isCurrPostViewport || _postRend == nullptr)
            return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(_postRend);
        if (guidata == nullptr)
            return;
        //Q3-B 落帧口径（用户裁定）：播放/一键生成自动播放态不刷（含遮挡重评），
        //停止/暂停/拖帧等非播放态落定即刷——停止点补发通知在 _aniIsStart 置 false
        //后到达，此处门控放行。
        //门控用 _generateAnimate && _aniIsStart 两旗标（用户真机修正）：_aniIsStart
        //曾在非播放态残留 true（一键生成路径启动自动播放时置位），单旗标门控会误杀
        //全部手动换帧——症状为换帧后标注不跟随、回测量界面才重绘。
        //真播放态两旗标同真，落帧语义不变；idle/无动画场景 _generateAnimate=false 放行
        if (guidata->_generateAnimate && guidata->_aniIsStart)
            return;
        //P2-2 审计修复：实时动画播放态并入同门控——实时浮层逐帧 tick 每帧经
        //slot_showCloud 尾广播 postCloudFrameChanged，旧门控只认预生成动画面板两旗标，
        //实时播放中逐帧放行 updateMeasureAnnotations（含自动隐藏的 GL 深度读路径），
        //50fps 深度回读卡顿，且与预生成动画"播放中不刷、停止补刷"裁定口径分叉。
        //停止点补发通知（浮层停机补刷）到达时浮层已非播放态，此处门控放行补刷——
        //语义=Q3-B 口径的等价扩展（D15 登记：不引入新时序补丁）
        if (auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel())
        {
            if (cloudPanel->isRealtimeAnimPlaying())
                return;
        }
        //H2（审计 M-G2）：语料换代解除帧号去重——隐藏期换模型/重导入后旧帧号可能
        //与新语料帧号撞号（去重误吞重估），强制走一次重估；updateMeasureAnnotations
        //内 corpusStale 门把旧模型记录全部按不可绘制整组隐藏（不在新号域错位重建）
        if (_recordsCorpusKey != nullptr && _recordsCorpusKey != corpusSessionKey())
            _annotatedFrame = -1;
        //帧号去重：本视口帧号未真实变化（同帧重应用/他视口换帧）不重建、不发生 GL 深度读
        if (guidata->_cloudFrame == _annotatedFrame)
            return;
        //FR-36：换帧使路径草稿增量缓存失效——段长=帧相关坐标量，缓存只与单帧
        //一致；续拾经 updateDraftNodePathCache 全量重建新帧口径（draftHit 落库的
        //raw 参考总长不混帧）
        _draftPathAnchors.clear();
        _draftPathIds.clear();
        _draftPathLength = 0.0;
        updateMeasureAnnotations();
    }

    //FR-04：复核弹窗已展开详情行随帧重算刷新（02 §2 消费面矩阵"推"侧；单条记录
    //重算代价可忽略）。弹窗不可见/无展开行时不刷——下次打开弹窗 renderReviewTable
    //按当前帧现场格式化（"拉"口径自然刷新）
    void mPostMeasureTool::refreshExpandedReviewDetails()
    {
        if (_rvTable == nullptr || _reviewPopup == nullptr || !_reviewPopup->isVisible())
            return;
        if (_expandedReviewIds.isEmpty())
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        mPostGUIData* gd = (_postRend != nullptr)
            ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
        const int frameId = (gd != nullptr) ? gd->_cloudFrame : -1;
        for (int recordId : qAsConst(_expandedReviewIds))
        {
            const int di = dataIndexById(recordId);
            if (di < 0) continue;
            int row = -1;
            for (int r = 0; r < _rvTable->rowCount(); ++r)
            {
                if (QTableWidgetItem* it = _rvTable->item(r, 0);
                    it && it->data(Qt::UserRole).toInt() == recordId) { row = r; break; }
            }
            if (row < 0 || row + 1 >= _rvTable->rowCount()) continue;
            MeasureRecord cur = _records.at(di);
            if (frameId >= 0)
            {
                const QVector<double> rv = computeRawValuesForFrame(cur, frameId);
                if (!rv.isEmpty())
                    cur.rawValues = rv;
            }
            _rvTable->removeRow(row + 1);
            insertReviewDetailRow(row + 1, cur);
        }
    }

    void mPostMeasureTool::plotRecords(const QList<int>& recordIds)
    {
        //S6 第4轮重接（X1 件2 截断恢复）：旧链 db 读（getCaseFrameNamesAndIDs/
        //getModelData._frameInfo._frameTime/getDisplacementDataByFrameID/getResult
        //DataByFrameID/CaluElements*ByFrame）随 mPostDataBase 退役，全量改经 q 门面
        //同语义直读（与 buildRecordFromInput/computeRawValuesForFrame 同款映射口径）。
        //q 空=无桥会话（旧 _postDB==nullptr 同语义）→ 状态行提示，显式不静默。
        if (!_isCurrStateValid) return;
        if (!_isCurrPostViewport) return;
        if (_postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(_postRend);
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        if (guidata == nullptr || q == nullptr || !q->valid())
        {
            setStatusLabel(lang == 0 ? QString::fromUtf8("当前视口无结果数据，无法绘制曲线。")
                : QString("No result data in current viewport."));
            return;
        }
        //活跃帧号表（升序，墓碑帧不在=旧 getCaseFrameNamesAndIDs 空帧过滤同语义）
        const std::vector<int> allFrameIds = q->frames().ids();

        const bool byFrameNo = _rvXCombo && _rvXCombo->currentIndex() == 1;
        //纵轴 yIdx 由选项 userData 携带（0X/1Y/2Z/3合量；标量"结果"项同为 3）
        const int yIdx = (_rvYCombo && _rvYCombo->currentData().isValid())
            ? _rvYCombo->currentData().toInt() : 3;

        //X轴先按有效帧一次性生成（剔除元数据缺失帧），各记录结果与之严格对齐
        QVector<double> xs;
        std::vector<int> frameIds;
        int frameIndex = 0;
        for (int frameId : allFrameIds)
        {
            const auto meta = q->frames().metadata(frameId);	//FrameMetadata（postbridge 域）
            ++frameIndex;
            if (meta == nullptr) continue;	//旧 getModelData==nullptr（空帧）同语义
            xs.push_back(byFrameNo ? frameIndex : meta->timeOrFreqValue);	//timeOrFreqValue=旧 _frameTime
            frameIds.push_back(frameId);
        }

        QVector<QVector<double>> _ysList;                        // 每条记录一组结果
        QStringList             headers;
        QString                 lastTypeName;
        //P16（批3）：待定义（引用不足）被跳过的记录数——绘制过滤不再静默
        int skippedPending = 0;
        //P16：双通道提示（状态行会被详情弹窗遮挡；弹窗可见时同步在弹窗顶部出
        //tooltip 式提示，自动消隐不打断操作）
        auto showPlotHint = [this](const QString& msg) {
            setStatusLabel(msg);
            if (_reviewPopup && _reviewPopup->isVisible())
                QToolTip::showText(_reviewPopup->mapToGlobal(
                    QPoint(_reviewPopup->width() / 2, 36)), msg, _reviewPopup);
            };

        for (int recordId : recordIds)
        {
            const int di = dataIndexById(recordId);
            if (di < 0) continue;
            const MeasureRecord rec = _records.at(di);
            const int calc = rec.page;

            //仅绘制可读结果的记录（旧 rec.source==库名 绘制过滤随来源退役删；
            //单源门=qOk，已在函数头把守）
            if ((int)rec.ids.size() < nodesForCalc(calc))
            {
                ++skippedPending;	//P16：待定义记录跳过计数
                continue;
            }
            lastTypeName = typeName(rec.typeIndex, lang);

            //delta 类：首帧位置基准（首个活跃帧；位置=q.node(rid).position+displacement，
            //与 computeRawValuesForFrame c0 同款口径）。FR-27 D1-1/③：增量类（1/6）
            //不再消费首帧 c0，改下方逐帧滚动 cPrev（上一步基准）。
            //X6（第2轮R1'）：首帧基准改取全量活跃帧表 front（与创建/随帧通道同源，
            //不再用过滤后 frameIds——meta 缺失帧不参与基准帧选择）
            QVector<QVector3D> c0;
            if (!allFrameIds.empty() && (calc == 3 || calc == 4))	//P25：calc 8 走 q->value 查值不消费 c0，死预取删除
            {
                const int f0 = allFrameIds.front();
                for (int id : rec.ids)
                {
                    MxPostStruct::Vec3 pv;
                    QVector3D p;
                    if (q->node(id).position(f0, pv))
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                    c0.append(p + toQVector3D(q->node(id).displacement(f0)));
                }
            }

            //逐帧：当前记录各节点位置 → 统一求值；体积/面积按拾取对象走引擎逐帧
            //计算；节点/单元云图按当前激活云图变量逐帧查值（P0/FR-33 对偶同构）
            QVector<double> results;
            if (calc == 8 || calc == 13)
            {
                bool usable = true;
                std::vector<double> contourVals;
                for (int frameId : frameIds)
                {
                    const auto view = q->value(frameId);
                    if (calc == 8)
                    {
                        const int cId = q->node(rec.ids.at(0)).continuousId();
                        //激活结果非节点数据/该帧缺值：整条不参与绘制（不画 0）
                        if (view.empty() || view.varType() != 0 || cId < 0)
                        {
                            usable = false;
                            break;
                        }
                        contourVals.push_back(view.at(cId));
                    }
                    else
                    {
                        //FR-33 单元云图曲线通道：单元域门+rows 成员核对（at 对缺值
                        //静默回 0，与随帧通道同判）——逐帧 rows 扫描为既知代价
                        //（FR-30 标注链同款量级），整条 all-or-nothing 同口径
                        if (view.empty() || view.varType() != 1)
                        {
                            usable = false;
                            break;
                        }
                        const int rid = rec.ids.at(0);
                        bool found = false;
                        for (const auto& kv : view.rows())
                        {
                            if (kv.first == rid)
                            {
                                contourVals.push_back(kv.second);
                                found = true;
                                break;
                            }
                        }
                        if (!found)
                        {
                            usable = false;
                            break;
                        }
                    }
                }
                if (!usable)
                    continue;
                results.reserve(static_cast<int>(contourVals.size()));
                for (double v : contourVals)
                    results.append(v);
            }
            else if (calc == 11 || calc == 12)
            {
                //旧口 db CaluElementsVolumeByFrame/AreaByFrame 随库族退役且 q 无对等
                //口（buildRecordFromInput 同款登记）——该记录不参与绘制（记录本就
                //创建不出，防御分支），恢复点归 06-断供与恢复点.md
                continue;
            }
            else if (calc == 9 && !rec.pathIds.isEmpty())
            {
                //X2（第2轮R1'）：路径曲线通道与 3D/tooltip/详情同源——复用
                //computeRawValuesForFrame 沿 pathIds 逐帧取逐段真实总长（旧案走
                //rec.ids 端点直线距离，路径越弯偏差越大）。
                //Y2 约束：results 与 xs 严格 1:1——xs 为全部记录共享的 X 序列不可
                //剔帧，故单帧取值失败=整条 all-or-nothing 放弃（同上方 calc8 口径），
                //禁插 0 禁漏 append；pathIds 空（旧记录/开放拾取折线）保留下方旧
                //折线回退分支。已知代价登记（Y2）：500 节点×帧数逐帧逐节点
                //位置/位移读放大（R2' 裁定接受）
                bool usable = true;
                for (int frameId : frameIds)
                {
                    const QVector<double> rv = computeRawValuesForFrame(rec, frameId);
                    if (rv.isEmpty())
                    {
                        usable = false;
                        break;
                    }
                    results.append(rv.at(0));
                }
                if (!usable)
                    continue;	//整条放弃（不画半条、不插 0）
            }
            else
            {
                //FR-27 D1-1/③：cPrev=帧序相邻上一帧位置（逐帧滚动；首帧=空 →
                //增量距离/增量角度 calcValue 内退化增量 0，与随帧通道退化口径一致）。
                //X7（第2轮R1'）：位置读失败帧不插零点（与 computeRawValuesForFrame
                //"位置读不到=取值失败"同口径）——xs 为全部记录共享序列不可剔帧，
                //按 X2/Y2 同款 all-or-nothing 整条放弃；位移缺值=零向量口径不变
                QVector<QVector3D> cPrev;
                bool usable = true;
                for (int frameId : frameIds)
                {
                    QVector<QVector3D> ct;
                    for (int id : rec.ids)
                    {
                        MxPostStruct::Vec3 pv;
                        QVector3D p;
                        if (!q->node(id).position(frameId, pv))
                        {
                            usable = false;
                            break;
                        }
                        p = QVector3D(static_cast<float>(pv.x), static_cast<float>(pv.y),
                                      static_cast<float>(pv.z));
                        ct.append(p + toQVector3D(q->node(id).displacement(frameId)));
                    }
                    if (!usable)
                        break;
                    results.append(calcValue(calc, ct, c0, yIdx, cPrev));
                    cPrev = ct;
                }
                if (!usable)
                    continue;	//整条放弃（不画半条、不插 0）
            }
            if (!results.isEmpty())
            {
                _ysList.append(results);
                headers.append(rec.name);
            }
        }

        if (_ysList.isEmpty())
        {
            //P16（批3）：全跳过=双通道提示（含待定义计数口径）
            const QString msg = skippedPending > 0
                ? (lang == 0
                    ? QString::fromUtf8("已跳过 %1 条待定义记录（引用未补齐），暂无可绘制结果。").arg(skippedPending)
                    : QString("Skipped %1 pending record(s); nothing to plot.").arg(skippedPending))
                : (lang == 0 ? QString::fromUtf8("暂无可绘制的测量记录。")
                    : QString("No measurable records."));
            showPlotHint(msg);
            return;
        }

        //绘制到详情弹窗右侧的 PlotView（预览图；与曲线窗口同款绘图组件）
        if (_rvPlotView == nullptr)
            return;
        _rvPlotView->clearAll();
        for (int i = 0; i < _ysList.size(); ++i)
            _rvPlotView->updateData(headers.isEmpty() ? QString() : headers.at(i), xs, _ysList.at(i));
        _rvPlotView->rescaleAxes();
        //轴标题同曲线窗口口径（X=帧号/秒；Y=单条取类型名/多条取"测量值"）
        PlotView::AxisSettings xs_ = _rvPlotView->getAxisSettings(PlotView::X_Top);
        xs_.title = byFrameNo ? (lang == 0 ? QString::fromUtf8("帧号") : QString("Frame"))
            : (lang == 0 ? QString::fromUtf8("秒") : QString("s"));
        _rvPlotView->updateAxisScale(PlotView::X_Top, xs_);
        PlotView::AxisSettings ys_ = _rvPlotView->getAxisSettings(PlotView::Y_Right);
        ys_.title = _ysList.size() == 1 ? lastTypeName
            : (lang == 0 ? QString::fromUtf8("测量值") : QString("Measure"));
        _rvPlotView->updateAxisScale(PlotView::Y_Right, ys_);
        //创建时显式 hide() 过，布局不会自动唤起——不 show() 画了也看不见（0.25 轮实证）
        _rvPlotView->show();
        if (_plotPlaceholder)
            _plotPlaceholder->hide();
        _reviewPlotted = true;	//轴切换重绘的门控（slot_reviewAxisChanged）
        //P16（批3）：部分记录因待定义被跳过时同样双通道提示（不再静默）
        if (skippedPending > 0)
            showPlotHint(lang == 0
                ? QString::fromUtf8("已跳过 %1 条待定义记录（引用未补齐）。").arg(skippedPending)
                : QString("Skipped %1 pending record(s).").arg(skippedPending));
    }

    void mPostMeasureTool::slot_plotCollapseClicked()
    {
        if (!_plotSection) return;
        const bool show = !_plotSection->isVisible();
        _plotSection->setVisible(show);
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _btnCollapsePlot->setText(show ? (lang == 0 ? QString::fromUtf8("收起绘图") : QString("Collapse Plot"))
            : (lang == 0 ? QString::fromUtf8("展开绘图") : QString("Expand Plot")));
        //收起后收窄弹窗（单列 496 + 边距），展开恢复全宽；高度同 536 口径
        _reviewPopup->setFixedSize(show ? 1000 : 540, 536);
        _reviewPopup->adjustSize();
    }

    void mPostMeasureTool::syncReviewState()
    {
        if (!_rvTable) return;

        //纵轴选项随绘制目标记录的适用性重建（选中/单条曲线开关/列表内容变化均经过本函数）
        refreshYAxisOptions();

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        const auto rows = _rvTable->selectionModel() ? _rvTable->selectionModel()->selectedRows() : QModelIndexList{};
        const bool hasSel = rows.size() == 1;

        //单条曲线：绘制所选记录，需先选中；多曲线：绘制全部"显示"记录，无需选择但至少一条可见
        const bool single = _rvSingleCurve && _rvSingleCurve->isChecked();
        bool hasVisible = false;
        for (const MeasureRecord& rec : _records)
            if (rec.visible) { hasVisible = true; break; }
        const bool hasSource = single ? hasSel : hasVisible;

                const bool canPlot = hasSource && _isCurrPostViewport && _isCurrStateValid;   // X1 件2：db 在场判退役
        _rvPlotBtn->setEnabled(canPlot);
        QString tip;
        if (!_isCurrPostViewport)
            tip = lang == 0 ? QString::fromUtf8("仅后处理支持曲线生成") : QString("Curves are available in postprocessing only");
        else if (_records.isEmpty())
            tip = lang == 0 ? QString::fromUtf8("尚无测量结果，暂不可绘制曲线") : QString("No measurement results to plot yet");
        else if (!hasSource)
            tip = single ? (lang == 0 ? QString::fromUtf8("请选择测量记录") : QString("Select a record"))
                : (lang == 0 ? QString::fromUtf8("没有显示状态的测量记录") : QString("No visible records"));
        _rvPlotBtn->setToolTip(tip);
    }

    void mPostMeasureTool::refreshYAxisOptions()
    {
        if (!_rvYCombo)
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //绘制目标记录的适用纵轴（需求 V1.1 §5：只提供适用的纵轴内容，不把标量结果
        //当作 X、Y、Z 分量）：单条曲线=当前选中记录；多条=全部显示记录。
        //目标全为向量类分支（两点距离/位置/相对位移；X3：增量距离为标量口径移出）
        //时给 X/Y/Z/合量分量，含标量类型时仅"结果"——标量分支本就忽略分量取值。
        //无适用目标（空态/未选中）时维持原型默认全量四项（此时无可绘制记录，
        //且保持与原型空态逐控件一致）
        QSet<int> calcs;
        if (_rvSingleCurve && _rvSingleCurve->isChecked())
        {
            if (_rvTable && _rvTable->selectionModel())
            {
                const auto rows = _rvTable->selectionModel()->selectedRows();
                if (rows.size() == 1)
                {
                    if (QTableWidgetItem* it = _rvTable->item(rows.at(0).row(), 0))
                    {
                        const int di = dataIndexById(it->data(Qt::UserRole).toInt());
                        if (di >= 0)
                            calcs.insert(_records.at(di).page);
                    }
                }
            }
        }
        else
        {
            for (const MeasureRecord& rec : _records)
                if (rec.visible)
                    calcs.insert(rec.page);
        }

        bool vectorOnly = true;
        for (int calc : calcs)
        {
            if (!calcHasComponents(calc))
            {
                vectorOnly = false;
                break;
            }
        }

        //按 userData 恢复原选择（跨重建/语言切换保留已选轴设置）
        const int keepY = _rvYCombo->currentData().isValid() ? _rvYCombo->currentData().toInt() : 0;
        QSignalBlocker block(_rvYCombo);	//重建不触发轴切换重绘
        _rvYCombo->clear();
        if (vectorOnly)
        {
            _rvYCombo->addItem(QStringLiteral("X"), 0);
            _rvYCombo->addItem(QStringLiteral("Y"), 1);
            _rvYCombo->addItem(QStringLiteral("Z"), 2);
            _rvYCombo->addItem(lang == 0 ? QString::fromUtf8("幅值") : QString("Mag"), 3);	//M-M5：Y 轴词面统一"幅值"（旧"合量"；Mag=HyperView 标签符号口径）
        }
        else
        {
            _rvYCombo->addItem(lang == 0 ? QString::fromUtf8("结果") : QString("Result"), 3);
        }
        const int restore = _rvYCombo->findData(keepY);
        _rvYCombo->setCurrentIndex(restore >= 0 ? restore : 0);
    }

    void mPostMeasureTool::insertReviewDetailRow(int row, const MeasureRecord& rec)
    {
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const LabelSettings& lb = rec.labels;
        auto yn = [lang](bool v) { return v ? (lang == 0 ? QString::fromUtf8("是") : QString("Yes"))
            : (lang == 0 ? QString::fromUtf8("否") : QString("No")); };
        //幅值字段映射新快照（FR-14 唯一衔接点，02 §6.3：字段数量维持 19 项不变）
        QString mag;
        if (rec.params.showMagnitude)
            mag = QString::fromUtf8(lang == 0
                ? kMagnitudeCn[qBound(0, rec.params.magnitudeType + 1, 7)]
                : kMagnitudeEn[qBound(0, rec.params.magnitudeType + 1, 7)]);
        else
            mag = QString::fromUtf8(lang == 0 ? kMagnitudeCn[0] : kMagnitudeEn[0]);
        const QList<QPair<QString, QString>> fields =
        {
            { lang == 0 ? QString::fromUtf8("名称") : QString("Name"), rec.name.toHtmlEscaped() },
            { lang == 0 ? QString::fromUtf8("类型") : QString("Type"), typeName(rec.typeIndex, lang) },
            { lang == 0 ? QString::fromUtf8("颜色") : QString("Color"), rec.color.name().toHtmlEscaped() },
            { lang == 0 ? QString::fromUtf8("显示状态") : QString("Visible"),
                rec.visible ? (lang == 0 ? QString::fromUtf8("显示") : QString("On"))
                            : (lang == 0 ? QString::fromUtf8("隐藏") : QString("Off")) },
            { lang == 0 ? QString::fromUtf8("节点/对象") : QString("Objects"), recordObjectText(rec, lang).toHtmlEscaped() },
            { lang == 0 ? QString::fromUtf8("测量结果") : QString("Result"),
                //N2（批2）：待定义记录出"待定义"文案，不按 0 值渲染
                (recordComplete(rec)
                    ? formatMeasureText(rec, lang).replace("\n", "  ")
                    : (lang == 0 ? QString::fromUtf8("待定义：请补充有效测量对象后保存")
                        : QString("Pending definition: pick valid measurement objects and save"))
                ).toHtmlEscaped() },
            { lang == 0 ? QString::fromUtf8("坐标系") : QString("Coord Sys"),
                lb.resolvedIn.isEmpty()
                    ? (lang == 0 ? QString::fromUtf8("未指定") : QString("Unspecified"))
                    : resolvedInDisplay(lb.resolvedIn, lang).toHtmlEscaped() },	//N1+R3-6（批2）：渲染侧本地化（跨语言快照不回显旧语种文本）
            { lang == 0 ? QString::fromUtf8("自动分组") : QString("Auto Group"),
                lang == 0 ? QString::fromUtf8("否") : QString("No") },
            { lang == 0 ? QString::fromUtf8("字号") : QString("Font Size"), QString::number(lb.fontSize) },
            { lang == 0 ? QString::fromUtf8("显示编号") : QString("Show ID"), yn(lb.showId) },
            { lang == 0 ? QString::fromUtf8("显示名称") : QString("Show Name"), yn(lb.showName) },
            { lang == 0 ? QString::fromUtf8("幅值") : QString("Magnitude"), mag },
            { lang == 0 ? QString::fromUtf8("数值格式") : QString("Format"),
                lb.scientific ? (lang == 0 ? QString::fromUtf8("科学") : QString("Scientific"))
                              : (lang == 0 ? QString::fromUtf8("小数") : QString("Decimal")) },
            { lang == 0 ? QString::fromUtf8("数值精度") : QString("Precision"), QString::number(lb.precision) },
            { lang == 0 ? QString::fromUtf8("角度") : QString("Angle"),
                lb.radians ? (lang == 0 ? QString::fromUtf8("弧度") : QString("Radians"))
                           : (lang == 0 ? QString::fromUtf8("度数") : QString("Degrees")) },
            { lang == 0 ? QString::fromUtf8("底色") : QString("Fill"), yn(lb.fill) },
            { lang == 0 ? QString::fromUtf8("底色颜色") : QString("Fill Color"), lb.fillColor.name().toHtmlEscaped() },
            { lang == 0 ? QString::fromUtf8("自动隐藏") : QString("Auto Hide"), yn(lb.autoHide) },
            { lang == 0 ? QString::fromUtf8("显示前缀") : QString("Prefix"), yn(lb.prefix) }
        };

        QLabel* lbl = new QLabel;
        lbl->setTextFormat(Qt::RichText);
        lbl->setWordWrap(true);
        lbl->setStyleSheet("QLabel{color:#424B57;font-size:12px;border:0;background:#FFFFFF;padding:8px;}");
        //两列 dl 布局：原型 .measurement-detail-values 为 68px 术语列 + 值列网格
        //（gap 6/8、padding 8）——此前"术语：值"单列长条与原型不符
        QString rows;
        for (const auto& f : fields)
            rows += QString::fromUtf8(
                "<tr><td width=\"68\" style=\"padding:0 8px 6px 0;vertical-align:top;\">%1</td>"
                "<td style=\"padding:0 0 6px 0;vertical-align:top;\">%2</td></tr>").arg(f.first, f.second);
        lbl->setText(QString::fromUtf8("<html><body><table cellspacing=\"0\" cellpadding=\"0\">%1</table></body></html>").arg(rows));

        _rvTable->insertRow(row);
        _rvTable->setSpan(row, 0, 1, _rvTable->columnCount());
        _rvTable->setCellWidget(row, 0, lbl);
        _rvTable->setRowHeight(row, qMax(24, lbl->sizeHint().height()));
    }

    void mPostMeasureTool::toggleReviewDetail(int recordId)
    {
        const int di = dataIndexById(recordId);
        if (di < 0) return;
        int row = -1;
        for (int r = 0; r < _rvTable->rowCount(); ++r)
        {
            if (QTableWidgetItem* it = _rvTable->item(r, 0);
                it && it->data(Qt::UserRole).toInt() == recordId) { row = r; break; }
        }
        if (row < 0) return;

        if (_expandedReviewIds.contains(recordId))
        {
            _expandedReviewIds.remove(recordId);
            _rvTable->removeRow(row + 1);
        }
        else
        {
            _expandedReviewIds.insert(recordId);
            //X8（第2轮R1'）：首展开详情行现场取值（与 tooltip/3D 随帧口径一致；
            //取值失败回退创建帧快照，refreshExpandedReviewDetails 同款模式）
            MeasureRecord cur = _records.at(di);
            mPostGUIData* gdE = (_postRend != nullptr)
                ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            if (gdE != nullptr)
            {
                const QVector<double> rv = computeRawValuesForFrame(cur, gdE->_cloudFrame);
                if (!rv.isEmpty())
                    cur.rawValues = rv;
            }
            insertReviewDetailRow(row + 1, cur);
        }
        if (QWidget* w = _rvTable->cellWidget(row, 0))
            if (QToolButton* b = w->findChild<QToolButton*>())
                b->setText(_expandedReviewIds.contains(recordId)
                    ? QString::fromUtf8("▾") : QString::fromUtf8("▸"));
    }

    void mPostMeasureTool::renderReviewTable()
    {
        if (!_rvTable) return;

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const QString key = _rvSearchEdit ? _rvSearchEdit->text().trimmed() : QString();
        int typeFilter = -1;
        if (_rvTypeCombo && _rvTypeCombo->currentData().isValid())
            typeFilter = _rvTypeCombo->currentData().toInt();

        _expandedReviewIds.clear();
        _rvTable->setSortingEnabled(false);	//填充期间关排序
        _rvTable->setRowCount(0);
        int visibleCount = 0;
        for (const MeasureRecord& rec : _records)
        {
            if (typeFilter >= 0 && rec.typeIndex != typeFilter) continue;
            //对齐原型：搜索匹配 名称/编号/类型
            const QString typeText = typeName(rec.typeIndex, lang);
            if (!key.isEmpty()
                && !rec.name.contains(key, Qt::CaseInsensitive)
                && !QString::number(rec.id).contains(key)
                && !typeText.contains(key, Qt::CaseInsensitive))
                continue;
            ++visibleCount;

            const int r = _rvTable->rowCount();
            _rvTable->insertRow(r);

            //实体格：▶ 展开钮 + 名称（对齐原型 measurement-review-entity）。表格项只承载
            //UserRole 供详情定位，不设 DisplayRole 文本——项文本与透明控件内的
            //名称 QLabel 同格双层绘制会叠成乱码（0.24 轮用户报告"实体列文本重叠"根因）
            QTableWidgetItem* nameIt = new QTableWidgetItem();
            nameIt->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            nameIt->setData(Qt::UserRole, rec.id);
            _rvTable->setItem(r, 0, nameIt);
            QWidget* ent = new QWidget;
            ent->setStyleSheet("QWidget{background:transparent;}");
            QHBoxLayout* entLayout = new QHBoxLayout(ent);
            entLayout->setContentsMargins(2, 0, 2, 0);
            entLayout->setSpacing(4);
            QToolButton* ex = new QToolButton(ent);
            ex->setText(QString::fromUtf8("▸"));
            ex->setFixedSize(18, 26);	//原型 .measurement-review-expand 18×button-height(26)
            ex->setAutoRaise(true);
            ex->setStyleSheet(QString("QToolButton{border:0;background:transparent;color:%1;font-size:12px;}QToolButton:hover{background:#F0F7FF;}").arg(kMuted));
            entLayout->addWidget(ex);
            QLabel* nm = new QLabel(rec.name, ent);
            nm->setStyleSheet(QString("QLabel{color:%1;border:0;background:transparent;}").arg(kText));
            entLayout->addWidget(nm);
            entLayout->addStretch();
            _rvTable->setCellWidget(r, 0, ent);
            //X8（第2轮R1'）：弹窗首开行 tooltip/详情文本现场取值（与列表 tooltip/3D
            //随帧口径一致；取值失败回退创建帧快照，refreshExpandedReviewDetails 同款）
            MeasureRecord cur = rec;
            {
                mPostGUIData* gdO = (_postRend != nullptr)
                    ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
                if (gdO != nullptr)
                {
                    const QVector<double> rv = computeRawValuesForFrame(cur, gdO->_cloudFrame);
                    if (!rv.isEmpty())
                        cur.rawValues = rv;
                }
            }
            //N2（批2）：待定义记录按 recordComplete 出"待定义"文案（与列表 decorate
            //同口径），替代按 0 值渲染的结果文本
            const QString resultText = recordComplete(cur)
                ? formatMeasureText(cur, lang)
                : (lang == 0 ? QString::fromUtf8("待定义：请补充有效测量对象后保存")
                    : QString("Pending definition: pick valid measurement objects and save"));
            const QString detail = resultText + "\n" + recordLabelSummary(rec, lang);
            nm->setToolTip(resultText);
            connect(ex, &QToolButton::clicked, this, [this, rid = rec.id]() { toggleReviewDetail(rid); });

            QTableWidgetItem* idIt = new QTableWidgetItem();
            idIt->setData(Qt::DisplayRole, rec.id);	//int：数值排序
            idIt->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            idIt->setTextAlignment(Qt::AlignCenter);
            _rvTable->setItem(r, 1, idIt);

            QTableWidgetItem* colorIt = new QTableWidgetItem();
            colorIt->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            colorIt->setBackground(QBrush(rec.color));
            colorIt->setToolTip(rec.color.name().toUpper());	//对齐原型色值大写提示
            _rvTable->setItem(r, 2, colorIt);

            QTableWidgetItem* typeIt = new QTableWidgetItem(typeText);
            typeIt->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            typeIt->setToolTip(detail);
            _rvTable->setItem(r, 3, typeIt);

            //坐标系列：对齐原型渲染"未指定"（记录暂无坐标系概念），对象信息保留在 tooltip 与详情
            QTableWidgetItem* coordIt = new QTableWidgetItem(lang == 0 ? QString::fromUtf8("未指定") : QString("Unspecified"));
            coordIt->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            coordIt->setForeground(QBrush(QColor(kMuted)));
            coordIt->setToolTip(detail);
            _rvTable->setItem(r, 4, coordIt);
        }

        //空表不设占位文案：原型详情列表空态仅剩表头（tbody 清空，无"暂无测量数据"行，
        //0.19 轮逐控件对齐实测）
        _rvTable->setSortingEnabled(true);	//填充完成后允许表头点击排序
        syncReviewState();
    }

    void mPostMeasureTool::slot_changeLanguage(int language)
    {
        int lang = language;

        _manageFold->setTitle(lang == 0 ? QString::fromUtf8("测量数据列表") : QString("Measurement Data"));
        _searchEdit->setPlaceholderText(lang == 0 ? QString::fromUtf8("搜索测量名称") : QString("Search measurements"));	//20261125 词面分语境回改：原型列表搜索框占位=「搜索测量名称」（proto_v2_harness.html:4735 measurementSearch），"数据名称"仅用于字段标签/占位（script:3280）——上一批 M-M5 一刀切误改，回改

        //类型筛选（保持当前选择）
        int keepFilter = _typeFilterCombo->currentData().isValid() ? _typeFilterCombo->currentData().toInt() : -1;
        _typeFilterCombo->blockSignals(true);
        _typeFilterCombo->clear();
        _typeFilterCombo->addItem(lang == 0 ? QString::fromUtf8("全部类型") : QString("All Types"), -1);
        for (int i = 0; i < kMeasureDataCount; ++i)
            _typeFilterCombo->addItem(typeName(i, lang), i);
        int restoreFilter = _typeFilterCombo->findData(keepFilter);
        _typeFilterCombo->setCurrentIndex(restoreFilter >= 0 ? restoreFilter : 0);
        _typeFilterCombo->blockSignals(false);

        _table->setHorizontalHeaderItem(0, new QTableWidgetItem(QString()));
        _table->setHorizontalHeaderItem(1, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("名称") : QString("Name")));
        _table->setHorizontalHeaderItem(2, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("类型") : QString("Type")));
        _table->setHorizontalHeaderItem(3, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("显隐") : QString("Show")));
        _table->setHorizontalHeaderItem(4, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("颜色") : QString("Color")));
        _btnSelectAll->setText(lang == 0 ? QString::fromUtf8("全选") : QString("All"));
        _btnShow->setText(lang == 0 ? QString::fromUtf8("显示") : QString("Show"));
        _btnHide->setText(lang == 0 ? QString::fromUtf8("隐藏") : QString("Hide"));
        _btnDelete->setText(lang == 0 ? QString::fromUtf8("删除") : QString("Delete"));
        //通用行为三复选（FR-12；"填充"改名"底色"）
        _chkAutoHideList->setText(lang == 0 ? QString::fromUtf8("自动隐藏") : QString("Auto Hide"));
        _chkPrefixList->setText(lang == 0 ? QString::fromUtf8("前缀") : QString("Prefix"));
        _chkFillList->setText(lang == 0 ? QString::fromUtf8("底色") : QString("Fill"));

        _toolFold->setTitle(lang == 0 ? QString::fromUtf8("测量工具") : QString("Measure Tools"));

        //数据名称（附标签色块；FR-03）
        _nameLabel->setText(lang == 0 ? QString::fromUtf8("数据名称") : QString("Data Name"));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _edtName->setPlaceholderText(lang == 0 ? QString::fromUtf8("请输入数据名称") : QString("Enter data name"));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _btnLabelColor->setToolTip(lang == 0 ? QString::fromUtf8("标签颜色") : QString("Label color"));

        //测量类型下拉（保持当前选择）
        const int keepData = _comboBox->currentIndex();
        _comboBox->blockSignals(true);
        _comboBox->clear();
        for (int i = 0; i < kMeasureDataCount; ++i)
            _comboBox->addItem(typeName(i, lang));
        _comboBox->setCurrentIndex((keepData >= 0 && keepData < kMeasureDataCount) ? keepData : kDefaultMeasureData);
        _comboBox->blockSignals(false);
        _typeLabel->setText(lang == 0 ? QString::fromUtf8("测量类型") : QString("Type"));

        //拾取对象（标签文案按原型；按钮文案随拾取域/武装态联动）
        _pickLabel->setText(lang == 0 ? QString::fromUtf8("拾取对象") : QString("Pick Object"));
        _btnPickNode->setText(pickButtonLabel(_btnPickNode->isChecked(), lang));
        //FR-32：通用拾取条空态默认文案随语言重设（拾取域随当前类型）
        if (_pickController)
            _pickController->setDefultTip(pickControllerTip(lang));
        //B-4 占位图标 title/aria（沿原型文案；aria 经 accessibleName 表达）
        _pickIconView->setToolTip(lang == 0 ? QString::fromUtf8("尚未接入可查看的对象清单")
            : QString("No inspectable object list yet"));
        _pickIconClear->setToolTip(lang == 0
            ? QString::fromUtf8("测量节点拾取尚未接入，暂无可清空的节点清单")
            : QString("Node picking not connected; no clearable node list yet"));
        _pickIconView->setAccessibleName(lang == 0 ? QString::fromUtf8("查看已选对象")
            : QString("View selected objects"));
        _pickIconClear->setAccessibleName(lang == 0 ? QString::fromUtf8("清空已选对象")
            : QString("Clear selected objects"));

        //坐标系（Q5 占位单选项）
        _coordLabel->setText(lang == 0 ? QString::fromUtf8("坐标系") : QString("Coord Sys"));
        _cmbResolvedIn->blockSignals(true);
        const int keepResolved = _cmbResolvedIn->currentIndex();
        _cmbResolvedIn->clear();
        _cmbResolvedIn->addItem(lang == 0 ? QString::fromUtf8("全局坐标系") : QString("Global Coord Sys"));
        _cmbResolvedIn->setCurrentIndex(keepResolved >= 0 ? keepResolved : 0);
        _cmbResolvedIn->blockSignals(false);

        //类型参数行文案（距离分量/坐标分量标题随当前类型切换，FR-04）
        _cmpAll->setText(currentCalcKind() == 2
            ? (lang == 0 ? QString::fromUtf8("坐标分量") : QString("Components"))
            : (lang == 0 ? QString::fromUtf8("距离分量") : QString("Distance Components")));
        //距离分量可见效果修复②：标量类型（1 增量距离/10 最小距离）分量复选悬停
        //提示双语重设（与 applyTypeParamRows 同文案口径；有消费类型清提示）
        {
            const int calcNow = currentCalcKind();
            const QString compTip = (calcNow == 1 || calcNow == 10)
                ? (lang == 0 ? QString::fromUtf8("标量类型无分量显示")
                             : QString("Scalar type has no component display"))
                : QString();
            _cmpAll->setToolTip(compTip);
            _chkDispX->setToolTip(compTip);
            _chkDispY->setToolTip(compTip);
            _chkDispZ->setToolTip(compTip);
        }
        _chkShowMag->setText(lang == 0 ? QString::fromUtf8("显示幅值") : QString("Show Magnitude"));
        {
            QSignalBlocker mb(_cmbMagType);
            const int keepMag = _cmbMagType->currentIndex();
            _cmbMagType->clear();
            for (const char* t : { "X+Y+Z", "X+Y", "X+Z", "Y+Z" })
                _cmbMagType->addItem(QString::fromLatin1(t));
            _cmbMagType->setCurrentIndex(keepMag >= 0 ? keepMag : 0);
        }
        _angAll->setText(lang == 0 ? QString::fromUtf8("投影角度") : QString("Projection"));
        //投影平面悬停提示（FR-05 文案）
        _chkProjX->setToolTip(lang == 0 ? QString::fromUtf8("投影到YZ平面（X轴为法向）") : QString("Project onto YZ plane (X is normal)"));
        _chkProjY->setToolTip(lang == 0 ? QString::fromUtf8("投影到XZ平面（Y轴为法向）") : QString("Project onto XZ plane (Y is normal)"));
        _chkProjZ->setToolTip(lang == 0 ? QString::fromUtf8("投影到XY平面（Z轴为法向）") : QString("Project onto XY plane (Z is normal)"));
        _chkTrueAngle->setText(lang == 0 ? QString::fromUtf8("真实角度") : QString("True Angle"));
        _cenAll->setText(lang == 0 ? QString::fromUtf8("圆心坐标") : QString("Center"));
        _chkRadius->setText(lang == 0 ? QString::fromUtf8("半径") : QString("Radius"));
        _dataCaption->setText(lang == 0 ? QString::fromUtf8("显示数据") : QString("Show Data"));
        _chkContourVal->setText(lang == 0 ? QString::fromUtf8("结果值") : QString("Result"));
        _chkPathVal->setText(lang == 0 ? QString::fromUtf8("结果值") : QString("Result"));
        _chkPathDist->setText(lang == 0 ? QString::fromUtf8("路径距离") : QString("Path Distance"));

        //V2：保存修改/取消编辑 文案恒定（mode() 接管，启停由 refreshEditState 按
        //dirty 管理）；即时保存随 FR-34 V1.4 合并 footer 行
        _btnCreate->setText(lang == 0 ? QString::fromUtf8("保存修改") : QString("Save Changes"));
        _btnCancelEdit->setText(lang == 0 ? QString::fromUtf8("取消编辑") : QString("Cancel Edit"));
        _btnNew->setText(lang == 0 ? QString::fromUtf8("新建") : QString("New"));
        if (_btnNewInPopup)
            _btnNewInPopup->setText(lang == 0 ? QString::fromUtf8("新建") : QString("New"));
        _chkImmediate->setText(lang == 0 ? QString::fromUtf8("即时保存") : QString("Instant Save"));
        _chkImmediate->setAccessibleName(lang == 0
            ? QString::fromUtf8("测量工具即时保存") : QString("Measurement instant save"));
        _btnManager->setText(lang == 0 ? QString::fromUtf8("测量数据管理及曲线生成") : QString("Manager & Curves"));
        //D5 三选一确认弹窗文案（懒创建）
        if (_dirtyDialog)
        {
            if (auto* t = _dirtyDialog->findChild<QLabel*>("postObjectDirtyTitle"))
                t->setText(lang == 0 ? QString::fromUtf8("未保存的修改") : QString("Unsaved Changes"));
        }

        //「显示样式」框（FR-02 四组；Q8 字体仅存参数）
        _styleBox->setTitle(lang == 0 ? QString::fromUtf8("显示样式") : QString("Display Style"));
        _cmbFontFamily->blockSignals(true);
        {
            const int keepFont = _cmbFontFamily->currentIndex();
            _cmbFontFamily->clear();
            for (const char* f : { "微软雅黑", "宋体", "Arial", "Noto Sans" })
                _cmbFontFamily->addItem(QString::fromUtf8(f));
            _cmbFontFamily->setCurrentIndex(keepFont >= 0 ? keepFont : 0);
        }
        _cmbFontFamily->blockSignals(false);
        _spnPrecision->setToolTip(lang == 0 ? QString::fromUtf8("数值精度") : QString("Precision"));
        _cmbFormat->blockSignals(true);
        {
            const int keepFmt = _cmbFormat->currentIndex();
            _cmbFormat->clear();
            //B-1（S6 澄清修订）：中英对照同步"科学计数/小数表示"——英文按原型
            //format 语义 Scientific/Decimal；详情行"数值格式"值文案维持现行（Q6=B）
            _cmbFormat->addItem(lang == 0 ? QString::fromUtf8("科学计数") : QString("Scientific"));
            _cmbFormat->addItem(lang == 0 ? QString::fromUtf8("小数表示") : QString("Decimal"));
            _cmbFormat->setCurrentIndex(keepFmt >= 0 ? keepFmt : 1);
        }
        _cmbFormat->blockSignals(false);
        _radDegree->setText(lang == 0 ? QString::fromUtf8("度数") : QString("Deg"));
        _radRadian->setText(lang == 0 ? QString::fromUtf8("弧度") : QString("Rad"));
        _chkShowName->setText(lang == 0 ? QString::fromUtf8("数据名称") : QString("Data Name"));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
        _chkShowSystem->setText(lang == 0 ? QString::fromUtf8("坐标系") : QString("Coord Sys"));
        //分段格按钮 setText 后 sizeHint 变化且段容器无布局（S6-R4 手动居中口径），
        //显式重定位（等分格内居中保持）
        for (QWidget* seg : findChildren<QWidget*>())
        {
            if (seg->objectName().startsWith(QLatin1String("segOf:")))
                SegmentCenterer::centerChild(seg);
        }

        //列表整行按数据重渲染（类型/显隐列文本随语言变化；排序恒关）
        for (int r = 0; r < _table->rowCount(); ++r)
            renderRow(r);
        //表头项重建后三态箭头丢失，按当前排序态重刷（02 S-D）
        refreshSortHeaders();

        applyPopupsLanguage(lang);

        refreshEmptyState();
        syncManagerState();
        syncReviewState();

        //R3-L1（审计）：显示样式框四分区标签随语言重设（原匿名 QLabel 恒中文）
        _styleLblFont->setText(lang == 0 ? QString::fromUtf8("字号字体") : QString("Font"));
        _styleLblPrecision->setText(lang == 0 ? QString::fromUtf8("数值精度") : QString("Precision"));
        _styleLblAngleUnit->setText(lang == 0 ? QString::fromUtf8("角度单位") : QString("Angle Unit"));
        _styleLblShowInfo->setText(lang == 0 ? QString::fromUtf8("显示信息") : QString("Show Info"));

        //P14（批2）：动态状态文案随语言刷新——保存状态行（即时保存+dirty 提示）
        //经 refreshEditState 重出；主状态行按当前上下文重估（拾取中=拾取进度，
        //编辑待定义记录=待定义提示，其余清空），防残留上一语言的文案
        refreshEditState();
        //X1：不再于此重捕捉 _defaultLabels——此刻 UI 回填的是当前编辑记录样式，
        //重捕捉会污染 defaults（切语言后新建记录继承非默认样式）；快照仅 setupUI
        //初始化一次捕捉（resolvedIn 已按索引键，快照与语言无关）
        if ((_btnPickNode && _btnPickNode->isChecked())
            || (_pickController && _pickController->isPickActive()))	//FR-32：后处理武装态状态行同按拾取进度重估
            updatePickStatus();
        else
        {
            const int edi = dataIndexById(_editingId);
            setStatusLabel((edi >= 0 && !recordComplete(_records.at(edi)))
                ? (lang == 0 ? QString::fromUtf8("待定义：请补充拾取对象后保存。")
                    : QString("Pending definition: pick the required objects and save."))
                : QString());
        }
        //R3-L2①（审计）：3D 标注随语言重估——角度类标签单位后缀（"弧度/度" vs
        //"rad/deg"）与分隔符（R3-L4）烧在标注文本里，切语言后不重估会滞留旧语言
        //直至下次相机/换帧/保存事件；此处即时重建一次（仅写渲染层，与常驻钩子
        //同安全性）。曲线图面（轴题/图例）按"下次绘制刷新"登记不即时重绘
        updateMeasureAnnotations();
    }

    void mPostMeasureTool::applyPopupsLanguage(int lang)
    {
        //v13：标签内容弹窗已外移为面板"显示样式"框（文案随 slot_changeLanguage
        //面板段刷新），本函数仅覆盖详情弹窗（懒创建，未创建时跳过）
        if (_reviewPopup)
        {
            _reviewPopup->findChild<QLabel*>("mReviewTitle")->setText(lang == 0
                ? QString::fromUtf8("测量数据详细信息") : QString("Measurement Details"));
            _rvSearchEdit->setPlaceholderText(lang == 0 ? QString::fromUtf8("搜索测量名称、编号或类型") : QString("Search name, ID or type"));	//20261125 词面分语境回改：原型详情搜索框占位=「搜索测量名称、编号或类型」（proto_v2_measurementDetailsPopup.html:8 measurementReviewSearch）——M-M5 一刀切误改，回改

            _rvLiveLink->setText(lang == 0 ? QString::fromUtf8("实时关联") : QString("Live Link"));
            _rvLiveLink->setToolTip(lang == 0 ? QString::fromUtf8("待接入") : QString("Pending"));

            int keepFilter = _rvTypeCombo->currentData().isValid() ? _rvTypeCombo->currentData().toInt() : -1;
            _rvTypeCombo->blockSignals(true);
            _rvTypeCombo->clear();
            _rvTypeCombo->addItem(lang == 0 ? QString::fromUtf8("全部类型") : QString("All Types"), -1);
            for (int i = 0; i < kMeasureDataCount; ++i)
                _rvTypeCombo->addItem(typeName(i, lang), i);
            int restore = _rvTypeCombo->findData(keepFilter);
            _rvTypeCombo->setCurrentIndex(restore >= 0 ? restore : 0);
            _rvTypeCombo->blockSignals(false);

            _rvTable->setHorizontalHeaderItem(0, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("实体") : QString("Entities")));
            _rvTable->setHorizontalHeaderItem(1, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("编号") : QString("ID")));
            _rvTable->setHorizontalHeaderItem(2, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("颜色") : QString("Color")));
            _rvTable->setHorizontalHeaderItem(3, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("类型") : QString("Type")));
            _rvTable->setHorizontalHeaderItem(4, new QTableWidgetItem(lang == 0 ? QString::fromUtf8("坐标系") : QString("Coord Sys")));

            _rvSingleCurve->setText(lang == 0 ? QString::fromUtf8("单条曲线") : QString("Single Curve"));
            _reviewPopup->findChild<QLabel*>("mReviewXLabel")->setText(lang == 0 ? QString::fromUtf8("X轴") : QString("X Axis"));
            QSignalBlocker xb(_rvXCombo);
            const int keepX = _rvXCombo->currentIndex();
            _rvXCombo->clear();
            _rvXCombo->addItem(lang == 0 ? QString::fromUtf8("时间") : QString("Time"));
            _rvXCombo->addItem(lang == 0 ? QString::fromUtf8("帧号") : QString("Frame"));
            _rvXCombo->setCurrentIndex(keepX >= 0 ? keepX : 0);
            //Y轴选项由 refreshYAxisOptions 按绘制目标记录适用性重建（本函数尾部
            //renderReviewTable → syncReviewState 会触发，语言文案随重建生成）
            _reviewPopup->findChild<QLabel*>("mReviewTargetLabel")->setText(lang == 0 ? QString::fromUtf8("绘制位置") : QString("Plot At"));
            QSignalBlocker tb(_rvTargetCombo);
            const int keepTarget = _rvTargetCombo->currentIndex();
            _rvTargetCombo->clear();
            //原型 measurementPlotTarget 仅"预览图"一项（绘制统一到右侧 PlotView）
            _rvTargetCombo->addItem(lang == 0 ? QString::fromUtf8("预览图") : QString("Preview"));
            _rvTargetCombo->setCurrentIndex(keepTarget >= 0 ? keepTarget : 0);
            _rvPlotBtn->setText(lang == 0 ? QString::fromUtf8("绘制") : QString("Plot"));

            //收起/展开绘图按钮文本随折叠状态刷新（用 isHidden：弹窗未上屏时
            //isVisible 恒为 false，首开会误设为"展开绘图"）
            if (_btnCollapsePlot)
                _btnCollapsePlot->setText(_plotSection && !_plotSection->isHidden()
                    ? (lang == 0 ? QString::fromUtf8("收起绘图") : QString("Collapse Plot"))
                    : (lang == 0 ? QString::fromUtf8("展开绘图") : QString("Expand Plot")));

            //列表文本随语言刷新（空表文案在 renderReviewTable 内按语言生成）
            renderReviewTable();
        }
    }

    void mPostMeasureTool::slot_dataTypeChanged(int index)
    {
        //M-M3（审计）：即时保存×改类型降级守卫——编辑中完整记录且即时保存开启时，
        //类型切换清 _pickedIds → onDraftChanged→scheduleImmediateSave→commitEdit(true)
        //走待定义分支（ids/数值/变量名清空，不可逆降级）。有完整记录先弹确认；
        //取消则阻断信号回拨下拉（矩阵/复位仍按原类型未动，草稿零污染）。非即时
        //保存（降级只发生草稿层，可重拾/可取消）与回填路径（activateRecord 的
        //_filling 期 setCurrentIndex、ui-shot 程序化驱动）不拦
        if (_immediateSave && !_filling && _editingId >= 0)
        {
            const int edi = dataIndexById(_editingId);
            if (edi >= 0 && recordComplete(_records.at(edi))
                && _records.at(edi).typeIndex != index)
            {
                int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                const QMessageBox::StandardButton pick = MechMainWindow::mFramelessMessageBox::question(this,
                    lang == 0 ? QString::fromUtf8("切换测量类型") : QString("Switch Measure Type"),
                    lang == 0
                        ? QString::fromUtf8("即时保存开启：切换类型将清除已拾取对象，记录「%1」将降级为待定义，原引用与数值不可恢复。确认切换？").arg(_records.at(edi).name)
                        : QString("Instant save is on: switching type clears the picked objects. Record \"%1\" will degrade to pending definition and its references/values cannot be recovered. Continue?").arg(_records.at(edi).name),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (pick != QMessageBox::Yes)
                {
                    _comboBox->blockSignals(true);
                    _comboBox->setCurrentIndex(_records.at(edi).typeIndex);
                    _comboBox->blockSignals(false);
                    return;
                }
            }
        }
        Q_UNUSED(index);
        //对齐原型：切换测量类型即取消拾取（setMeasurementPicking(false)）并清空已选
        //（FR-08 沿用现行；编辑态同样只退拾取、不退编辑态——01 §6.3）
        _pickedIds.clear();
        _pickedFaceLocals.clear();	//FR-31：面拾取草稿平行表随拾取清空同步失效
        _pickedFaceParts.clear();
        _pickedFaceNodes.clear();
        //FR-36：路径草稿增量缓存随拾取清空一并失效——缓存只活在单次拾取会话内
        //（锚点序谓词随拾取域变迁失义），防切类型后陈旧缓存经 draftHit/extensible
        //误拼接（重拾由 updateDraftNodePathCache 按新会话全量重建）
        _draftPathAnchors.clear();
        _draftPathIds.clear();
        _draftPathLength = 0.0;
        exitPickMode();

        //待接入类型即时提示（创建时同样拦截）
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int calc = currentCalcKind();
        if (calc < 0)
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("「%1」待接入。").arg(_comboBox->currentText())
                : QString("\"%1\" pending integration.").arg(_comboBox->currentText()));
        }
        //类型参数行矩阵重排 + 显示的参数组复位默认（评审建议 07：与"取消拾取复位"
        //同口径，创建态/编辑态一致；类型切换不触碰显示样式框——FR-08）
        applyTypeParamRows(calc);
        resetTypeParamsToDefaults();
        //FR-32：通用拾取条空态默认文案随类型拾取域刷新（节点/单元面；语言无关键
        //按当前语言重设，与 slot_changeLanguage 同源构件）
        if (_pickController)
            _pickController->setDefultTip(pickControllerTip(
                MAppConfiguration::mAppConfiguration::getInstance()->_language));

        //FR-29 单拾取类型默认武装（FR-29 扩展裁定：自动武装 calc 集合从 {2 位置/
        //8 节点云图} 扩为全部单对象拾取类型=含 11 体积〔几何体单对象〕/12 面积
        //〔改造后单对象单元面域，13-技术方案〕）：创建流（编辑对象=拾取未齐备的
        //待定义记录——新建后/拾取未完成）切到单对象拾取类型（nodesForCalc=1）即
        //自动进入拾取武装态——等价替用户点一次拾取按钮：走 slot_pickNodeClicked
        //同链路（FR-32 后处理=程序化驱动通用拾取条控制器 setPickActive(true)，
        //拾取域/highlight 服务/armed 形态与云图面板点击条体逐位一致；前处理=旧
        //按钮链原样；槽内/激活链内自守卫 _isCurrStateValid/视口上下文/体积后处理
        //入口拦截〔11 后处理仍断供回弹，12 已随 FR-31 单元面域放行〕，不满足自动
        //回弹）。多拾取类型（2/3 点）维持手动；编辑态回填（activateRecord 的
        //_filling 期 setCurrentIndex）与已完整记录再编辑不触发（编辑已有记录不应
        //自动进入拾取）；待接入类型不触发（保留上方提示）。已武装态切类型：上方
        //exitPickMode 已按现行口径退旧武装（控制器失活链+旧按钮取消勾选），此处
        //按新类型重新决定是否武装；武装只进入拾取态（拾取齐备后经保存修改/即时
        //保存落盘）
        if (!_filling && _editingId >= 0
            && calc >= 0 && nodesForCalc(calc) == 1)
        {
            const int edi = dataIndexById(_editingId);
            if (edi >= 0 && !recordComplete(_records.at(edi)))
                slot_pickNodeClicked(true);
        }
    }

    void mPostMeasureTool::slot_pickNodeClicked(bool checked)
    {
        //FR-32：后处理视口=通用拾取条开关分派（程序化驱动入口 ui-shot --ui-shot-arm
        //经元对象按名调本槽、FR-29 自动武装同路——"替用户点了一次拾取按钮"的等价
        //驱动=控制器 setPickActive(checked)；上下文校验/H5 门/拾取域接线全在
        //pickActiveChanged 链内，armed 文案由拾取条自身承载）
        if (_isCurrPostViewport)
        {
            if (_pickController)
                _pickController->setPickActive(checked);
            return;
        }

        //以参数为准设置勾选态：真实点击由 clicked(bool) 传入 true/false，
        //程序化调用（ui-shot 等）可显式传 true 进入拾取态
        _btnPickNode->setChecked(checked);
        if (!_isCurrStateValid)
        {
            if (!checked) _btnPickNode->setChecked(false);
            return;
        }

        mxr::mBaseRend* _pickRend = _preRend;	//P25：后处理已上方早退走控制器，恒前处理渲染器

        if (!_pickRend)
        {
            //无可用渲染器（视口已关闭等）：回弹勾选，避免按钮卡在拾取态
            _btnPickNode->setChecked(false);
            return;
        }

        if (checked)
        {
            //拾取域随当前类型联动：体积/面积拾取几何体、面（前处理），
            //其余拾取前处理几何点。广播号对齐工具栏按钮组：
            //0智能/1几何点/2几何边/3几何面/4几何体/5网格点/6网格线/7网格面/8网格单元/9网格部件
            //（P25：后处理 H5 拦截/网格过滤器死分支随 FR-32 化简删除——后处理拦截
            //在控制器 pickActiveChanged H5 门，本槽后处理已早退）
            const int calc = currentCalcKind();
            mxr::PickFilter filter = mxr::PickFilter::PickNothing;
            int pickKind = 0;
            if (calc == 11)
            {
                filter = mxr::PickFilter::PickGeoSolid;
                pickKind = 4;
            }
            else if (calc == 12)
            {
                filter = mxr::PickFilter::PickGeoFace;
                pickKind = 3;
            }
            else
            {
                filter = mxr::PickFilter::PickGeoPoint;
                pickKind = 1;
            }
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(pickKind);
            _pickRend->setPickFilter(filter);

            //清空拾取高亮
            getCVM->clearPick();

            //对齐原型 setMeasurementPicking：armed 文案在按钮上，状态行清空
            int langArm = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            _btnPickNode->setText(pickButtonLabel(true, langArm));
            setStatusLabel(QString());
        }
        else
        {
            _pickRend->setPickFilter(mxr::PickFilter::PickNothing);
            int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            _btnPickNode->setText(pickButtonLabel(false, lang));
            setStatusLabel(QString());
        }
    }

    void mPostMeasureTool::setStatusLabel(const QString& text)
    {
        if (!_statusLabel)
            return;
        _statusLabel->setText(text);
        //过长省略时的完整提示（02 §3.4：状态行"编辑：<名称>"完整文案）
        _statusLabel->setToolTip(text);
        //行级摘/插并同步 FoldSection 高度帽：直接 setVisible 会留旧帽不更新，
        //表单在旧高度内挤压上方行距（0.20 轮"创建空态提示压缩行距"实证）
        _toolFold->setRowVisible(_statusLabel, !text.isEmpty());
    }

    void mPostMeasureTool::updatePickStatus()
    {
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        if (_pickedIds.isEmpty())
        {
            setStatusLabel(QString());	//对齐原型：armed 空拾取时状态行为空（文案在按钮上）
            return;
        }
        QStringList ids;
        for (int id : _pickedIds)
            ids.append(QString::number(id));
        const QString pickedList = ids.join(",");
        const int calc = currentCalcKind();
        if (calc < 0)
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("已选节点：%1（「%2」待接入）").arg(pickedList, _comboBox->currentText())
                : QString("Picked: %1 (\"%2\" pending)").arg(pickedList, _comboBox->currentText()));
            return;
        }
        const int more = requiredNodeCount() - _pickedIds.size();
        //最小距离（P2 点对集口径）：首拾取为基准节点，其后为对比集合
        if (calc == 10)
        {
            if (_pickedIds.size() <= 1)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("基准节点：%1（继续拾取对比节点）").arg(pickedList)
                    : QString("Base node: %1 (pick comparison nodes)").arg(pickedList));
            }
            else
            {
                QStringList setIds;
                for (int i = 1; i < _pickedIds.size(); ++i)
                    setIds << QString::number(_pickedIds.at(i));
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("基准：%1，对比：%2（可点击“保存修改”）")
                          .arg(_pickedIds.first()).arg(setIds.join(","))
                    : QString("Base: %1, comparison: %2 (ready to save)")
                          .arg(_pickedIds.first()).arg(setIds.join(",")));
            }
            return;
        }
        //体积/面积/单元云图（FR-33）拾取对象为单元，措辞按拾取域调整
        const QString objName = (currentCalcKind() == 11 || currentCalcKind() == 12
            || currentCalcKind() == 13)
            ? QString::fromUtf8("已选单元") : QString::fromUtf8("已选节点");
        if (more > 0)
            setStatusLabel(lang == 0
                ? QString::fromUtf8("%1：%2（还需 %3 个）").arg(objName).arg(pickedList).arg(more)
                : QString("%1: %2 (%3 more)").arg(objName).arg(pickedList).arg(more));
        else if (calc == 9)
            //FR-36 多节点路径：已达最少引用数（2）后仍可继续拾取追加节点——状态行
            //给"可保存+可续拾"双指引（溢出不再截断，节点域开放收集）
            setStatusLabel(lang == 0
                ? QString::fromUtf8("%1：%2（可保存；继续拾取将追加路径节点）").arg(objName).arg(pickedList)
                : QString("%1: %2 (ready to save; keep picking to extend the path)").arg(objName).arg(pickedList));
        else
            setStatusLabel(lang == 0
                ? QString::fromUtf8("%1：%2（可点击“保存修改”）").arg(objName).arg(pickedList)
                : QString("%1: %2 (ready to save)").arg(objName).arg(pickedList));
    }

    QString mPostMeasureTool::pickButtonLabel(bool armed, int lang) const
    {
        //拾取域随当前类型联动（体积/面积拾取单元/几何体/面，其余拾取节点）
        const int calc = currentCalcKind();
        const bool elemDomain = (calc == 11 || calc == 12);
        if (armed)
        {
            if (!elemDomain)
                return lang == 0 ? QString::fromUtf8("正在拾取节点…") : QString("Picking node...");
            if (_isCurrPostViewport)
                return lang == 0 ? QString::fromUtf8("正在拾取单元…") : QString("Picking elements...");
            return calc == 11
                ? (lang == 0 ? QString::fromUtf8("正在拾取几何体…") : QString("Picking solids..."))
                : (lang == 0 ? QString::fromUtf8("正在拾取几何面…") : QString("Picking faces..."));
        }
        if (!elemDomain)
            return lang == 0 ? QString::fromUtf8("选择节点") : QString("Pick Node");
        if (_isCurrPostViewport)
            return lang == 0 ? QString::fromUtf8("选择单元") : QString("Pick Element");
        return calc == 11
            ? (lang == 0 ? QString::fromUtf8("选择几何体") : QString("Pick Solid"))
            : (lang == 0 ? QString::fromUtf8("选择几何面") : QString("Pick Face"));
    }

    void mPostMeasureTool::slot_finishPick(mxr::FinishPickInfo info)
    {
        if (info.pick_operate == PickOperate::PreView)
            return;

        //FR-32：后处理拾取收割已改走通用拾取条控制器（dataChanged→syncPicksFromController
        //全量镜像口径），本槽保留为前处理视口专用；后处理在途信号防护性忽略
        //（防断开前最后一次拾取双写草稿——控制器与本槽不得同时消费）
        if (_isCurrPostViewport) return;

        if (!_isCurrStateValid) return;

        QTimer::singleShot(0, this, [=]() {
            //在途信号防护：singleShot 期间面板可能已被隐藏/切换上下文（hideEvent 已断信号，
            //但仍可能收到断开前最后一次拾取），复检有效性避免写入失效上下文
            if (!_isCurrStateValid) return;

            const int calc = currentCalcKind();
            if (calc == 11 || calc == 12)
            {
                //体积/面积：前处理拾取几何体/面，多选收集（全部用于计算）
                //（P25：selType 死初值与恒 false 域判随 FR-32 化简删除）
                const mxr::SelectionInfoType selType = (calc == 11) ? mxr::SelectionInfoType::GeoSolid : mxr::SelectionInfoType::GeoFace;
                std::vector<int> idList;
                if (!getPickResultIDs(selType, idList)) return;
                if (idList.empty()) return;
                _pickedIds.clear();
                //R3-N1（审计）：对象域同 id 过滤——重复对象不重复入列（退化组合
                //静默接受会产出"合法但无意义"的重复引用记录）
                QSet<int> uniqElems;
                for (int id : idList)
                    if (!uniqElems.contains(id))
                    {
                        uniqElems.insert(id);
                        _pickedIds.append(id);
                    }
                onDraftChanged();	//P01：拾取写入草稿后重算 dirty（否则保存/取消恒置灰、即时保存不调度）
                updatePickStatus();
                return;
            }

            //节点类：拾取节点按序入列（两点距离 2 个 / 夹角、增量角度 3 个 /
            //最小距离 ≥2 个）。定数类型选满即止（超出会让 rec.ids 混入多余节点：
            //计算虽只取前 N 个，3D 标注连线与详情对象列表都会被污染）。
            //FR-23（09 §2.2/G2）→FR-36（2026-11-25）修订：节点路径改开放收集 N≥2
            //（最少引用数=2 不变，P08 完整门同源；前处理视口同口径放宽——保存链
            //由 buildRecordFromInput case 9 统一段求解）；最小距离（点对集）保持
            //≥2 不限个数
            const int need = nodesForCalc(calc);
            const bool openEnded = (calc == 10 || calc == 9);
            if (!openEnded && _pickedIds.size() >= need)
            {
                int langCap = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                setStatusLabel(langCap == 0
                    ? QString::fromUtf8("「%1」最多选择 %2 个节点。").arg(_comboBox->currentText()).arg(need)
                    : QString("\"%1\" accepts up to %2 nodes.").arg(_comboBox->currentText()).arg(need));
                return;
            }

            int nodeID = getPickResultID(mxr::SelectionInfoType::GeoPoint);	//P25：前处理专用化后恒几何点
            if (nodeID < 0) return;

            //R3-N1（审计）：节点入列前 contains 去重——重复拾取同一节点静默入列会
            //产出"合法但无意义"的退化记录（两点距离=0、夹角零长臂、路径自环），
            //且两点标注连线退化为一点。重复拾取给状态行明确提示并丢弃
            if (_pickedIds.contains(nodeID))
            {
                int langDup = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                setStatusLabel(langDup == 0
                    ? QString::fromUtf8("节点 %1 已拾取，无需重复选择。").arg(nodeID)
                    : QString("Node %1 is already picked.").arg(nodeID));
                return;
            }

            _pickedIds.append(nodeID);
            onDraftChanged();	//P01：同上——拾取写入草稿后重算 dirty+刷新按钮/即时保存调度
            updatePickStatus();
            });
    }

    void mPostMeasureTool::slot_createButton()
    {
        if (!_isCurrStateValid) return;

        //V2：按钮恒"保存修改"（mode() 接管文案），点击=提交当前记录（dirty 置灰时
        //按钮禁用不可达）
        commitEdit(false);
    }

    // ============ 统一编辑会话（V2 D1-D7；原型 CAEPostObjectEditors 测量接口） ============
    //V2 推翻 Q3=A：无创建态——面板常处编辑态（编辑对象=当前记录，初始选中首个、
    //删空回退首个/空态）；创建一律经「新建」（立即登记唯一 id+默认名入表标"待定义"）。

    int mPostMeasureTool::editingRowIndex() const
    {
        if (_editingId < 0) return -1;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt && nameIt->data(Qt::UserRole).toInt() == _editingId)
                return r;
        }
        return -1;
    }

    bool mPostMeasureTool::recordComplete(const MeasureRecord& rec) const
    {
        //D7 引用完整性：ids 数 ≥ 该类型所需引用数（counts 表与引擎 nodesForCalc
        //同源：position/云图 1、距离/位移/路径 2、角度/圆半径 3、体积/面积 1）。
        //旧记录（完整创建）天然满足=原型 legacy 分支自动覆盖
        //P0 错传修复（坑 21 错传族）：nodesForCalc 形参=calc 计算分支码
        //（rec.page 存 kMeasureDataDefs[].calc，5474/5788 守卫同口径），原误传
        //rec.typeIndex 下标——单元云图 typeIndex 9 落 default=2（真实需 1）→
        //真实拾取 1 单元恒判"引用不足"，保存链断裂（FR-33）；体积 typeIndex 12
        //同错（需 1 判 2）；面积 typeIndex 13 侥幸命中 case 13 属巧合
        //（本段下标为 FR-33 位置调整前现场；调整后单元云图=末尾 13、体积 11、
        //面积 12——修复按 calc 口径，与下标无关）
        return rec.ids.size() >= nodesForCalc(rec.page);
    }

    QString mPostMeasureTool::uniqueDefaultName(int seq) const
    {
        //D2 默认名（原型 uniqueName 实测口径）：stem="测量_N"，重名追加 _2/_3。
        //取代旧"类型_N"命名（V2 变更控制裁定③：按原型实测口径）
        const QString stem = QString::fromUtf8("测量_") + QString::number(seq);
        QSet<QString> used;
        for (const auto& r : _records)
            used.insert(r.name);
        QString value = stem;
        for (int n = 2; used.contains(value); ++n)
            value = stem + QString::fromLatin1("_") + QString::number(n);
        return value;
    }

    namespace
    {
        //D4 快照序列化（draft 与记录同口径；键序固定=normalize 键排序同构）。
        //范围=名称/类型/引用序/类型参数 16 字段（R3-1 补 showMagnitude 位，序与
        //gatherTypeParamsFromUi 同源同序）/显示样式四组+坐标系+颜色。
        //三复选（autoHide/prefix/fill/fillColor）为全局语义（V2 裁定①），不入
        //快照——列表全局开关翻转不产生 dirty；即时保存同为行为开关不入记录，同弃
        QString snapshotJoin(int typeIndex, const QString& name, const QList<int>& ids,
            const PostData::mMeasureTypeParams& p, const PostData::mMeasureLabelSettings& lb)
        {
            QStringList f;
            f << QString::number(typeIndex) << name << QString::number(ids.size());
            for (int id : ids)
                f << QString::number(id);
            f << (p.displayX ? QLatin1String("1") : QLatin1String("0"))
                << (p.displayY ? QLatin1String("1") : QLatin1String("0"))
                << (p.displayZ ? QLatin1String("1") : QLatin1String("0"))
                << (p.showMagnitude ? QLatin1String("1") : QLatin1String("0"))	//R3-1：补位（原漏写仅 15 位——勾/取消"显示幅值"不产生 dirty，双按钮恒置灰、即时保存失明）
                << QString::number(p.magnitudeType)
                << (p.angleProjectionX ? QLatin1String("1") : QLatin1String("0"))
                << (p.angleProjectionY ? QLatin1String("1") : QLatin1String("0"))
                << (p.angleProjectionZ ? QLatin1String("1") : QLatin1String("0"))
                << (p.showTrueAngle ? QLatin1String("1") : QLatin1String("0"))
                << (p.centerX ? QLatin1String("1") : QLatin1String("0"))
                << (p.centerY ? QLatin1String("1") : QLatin1String("0"))
                << (p.centerZ ? QLatin1String("1") : QLatin1String("0"))
                << (p.showRadius ? QLatin1String("1") : QLatin1String("0"))
                << (p.showContourValue ? QLatin1String("1") : QLatin1String("0"))
                << (p.showPathValue ? QLatin1String("1") : QLatin1String("0"))
                << (p.showPathDistance ? QLatin1String("1") : QLatin1String("0"))
            << QString::number(lb.fontSize) << QString::number(lb.fontFamily)
            << (lb.scientific ? QLatin1String("1") : QLatin1String("0"))
            << QString::number(lb.precision)
            << (lb.radians ? QLatin1String("1") : QLatin1String("0"))
            << (lb.showName ? QLatin1String("1") : QLatin1String("0"))
            << (lb.showSystem ? QLatin1String("1") : QLatin1String("0"))
            //N1+R3-6（批2）：resolvedIn 语言无关化——按索引键参与快照（0=全局坐标系
            //单选项/1=…预留，-1=未指定；历史未知文本原样兜底），语言切换不再因
            //"全局坐标系"↔"Global Coord Sys" 文本差异误报 dirty；详情行渲染侧本地化
            << resolvedInSnapshotKey(lb.resolvedIn) << lb.color.name();
            return f.join(QLatin1Char('|'));
        }
    }

    QString mPostMeasureTool::captureDraftSnapshot() const
    {
        if (_editingId < 0)
            return QString();
        return snapshotJoin(qMax(0, _comboBox->currentIndex()), _edtName->text(),
            _pickedIds, gatherTypeParamsFromUi(), gatherStyleFromUi());
    }

    //R3-4（批2）：recordSnapshot(rec) 定义随声明一并删除（零调用死代码，
    //基线实际走 captureDraftSnapshot）

    void mPostMeasureTool::refreshDirty()
    {
        const bool has = _editingId >= 0 && dataIndexById(_editingId) >= 0;
        _dirty = has && captureDraftSnapshot() != _editBaseline;
    }

    void mPostMeasureTool::setEditAreaEnabled(bool on)
    {
        //D2 emptyFields：无编辑对象时编辑区全部 input/select/button 置 disabled
        //（含显示样式框四组——无编辑态无任何改值通道，Q1 原型解答口径）
        for (QWidget* w : _editWidgets)
        {
            if (w)
                w->setEnabled(on);
        }
    }

    void mPostMeasureTool::refreshEditState()
    {
        //V2 mode()+refresh + FR-34：按钮文案恒 保存修改/取消编辑（D12 词汇一字不差）、
        //启停=dirty（无修改真实置灰、改回原值重新置灰）、勾选即时保存隐藏双按钮
        //（复选恒显）。本函数=footer 显隐/启停的唯一写入点（单一事实源）：即时保存
        //toggle 处理器与各业务链只改状态量后调这里，来回切换终态由此唯一定义
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const bool has = _editingId >= 0;
        setEditAreaEnabled(has);
        if (has)
            _cmbMagType->setEnabled(_chkShowMag->isChecked());	//幅值级联恢复
        const bool btnOn = has && _dirty;
        _btnCreate->setEnabled(btnOn);
        _btnCancelEdit->setEnabled(btnOn);
        _chkImmediate->setChecked(_immediateSave);
        //FR-34：行内隐双按钮（复选与按钮同高 kControl，隐后行高不变=无 FoldSection
        //高度帽交互（坑 27）、无反复 show/hide 位置残留（坑 34 同族））
        const bool btnsShown = !_immediateSave;
        _btnCreate->setVisible(btnsShown);
        _btnCancelEdit->setVisible(btnsShown);
        //20261125 待定义闪现修复（真机 FR-36 场景：路径记录已选 1 节点+即时保存，
        //切角度单位）：原逻辑 dirty 瞬间本行闪「修改尚未保存，请完善有效参数。」，
        //一拍后 commitEdit(true) 待定义分支基线重捕 dirty=false，本函数再入即清行
        //——on→off 一事件轮闪现，且即时写回落待定义本就是"已保存的待定义态"，文案
        //读作"没存上"，与列表"（待定义）"名缀双重困惑。执行序取证：本场景
        //finishPathSolve 不可达（pathSolve 分支在 complete 门之后）、
        //updateMeasureAnnotations 仅写渲染层——唯一覆写点=本函数自身。修法（仅文案
        //与写点时序）：待定义+即时保存场景本行恒定显示最终态「已保存（待定义）：请
        //完善有效参数。」不随 dirty 翻转（校验失败原因由主状态行承载，本行不谎报）；
        //完整记录场景（dirty=真未保存）文案与时序维持原样
        const int diState = dataIndexById(_editingId);
        const bool pendingRec = diState >= 0 && !recordComplete(_records.at(diState));
        QString st;
        if (_immediateSave && pendingRec)
            st = lang == 0 ? QString::fromUtf8("已保存（待定义）：请完善有效参数。")
                : QString("Saved (pending definition): please complete valid parameters.");
        else if (_immediateSave && _dirty)
            st = lang == 0 ? QString::fromUtf8("修改尚未保存，请完善有效参数。")
                : QString("Changes not saved. Please complete valid parameters.");
        _saveStateLabel->setText(st);
        //独立折叠行：行级摘/插+高度帽同步（坑 27；setVisible 不同步帽会挤压上方行距）
        _toolFold->setRowVisible(_saveStateLabel, !st.isEmpty());
        applyEditHighlight();
    }

    void mPostMeasureTool::onDraftChanged()
    {
        //changed(kind) 汇总：重算 dirty → 按钮置灰/保存状态行刷新 → 即时保存调度
        if (_filling || _editingId < 0)
            return;
        refreshDirty();
        refreshEditState();
        if (_immediateSave && _dirty)
            scheduleImmediateSave();
    }

    void mPostMeasureTool::scheduleImmediateSave()
    {
        //D6 去抖（原型 queueMicrotask 同构）：单发守卫，落定后再校验 dirty 防抖动
        if (_immediateQueued)
            return;
        _immediateQueued = true;
        QTimer::singleShot(0, this, [this]() {
            _immediateQueued = false;
            //P07：在途回调复检面板有效性（坑 15）——切换/隐藏瞬间到达的调度不得写回
            //失效上下文（否则 commitEdit→buildRecordFromInput 弹"测量失败"模态框）
            if (!_isCurrStateValid)
                return;
            //N3：三选一确认弹窗停留期间不写回（原型 JS ||pending 短路）——弹窗期间的
            //草稿去留由三选一裁定，在途即时保存抢写会污染裁定结果
            if (_dirtyDialog && _dirtyDialog->isVisible())
                return;
            if (!_immediateSave || _editingId < 0)
                return;
            refreshDirty();
            if (_dirty)
                commitEdit(true);
            });
    }

    void mPostMeasureTool::activateRecord(int recordId)
    {
        //D2 激活编辑对象（-1=空态）：回填记录快照+基线重置；空态禁用编辑区。
        //调用方保证已过 allowSwitch（本函数不做 dirty 确认）
        _filling = true;
        //FR-36：路径草稿增量缓存随激活重置（回填/新建=新拾取会话语义；缓存只在
        //单次拾取会话内有效，防跨记录陈旧锚点序经 extensible 误拼接——重拾后由
        //updateDraftNodePathCache 全量重建）
        _draftPathAnchors.clear();
        _draftPathIds.clear();
        _draftPathLength = 0.0;
        _editingId = (recordId >= 0 && dataIndexById(recordId) >= 0) ? recordId : -1;
        if (_editingId >= 0)
        {
            const MeasureRecord rec = _records.at(dataIndexById(_editingId));
            if (_toolFold && !_toolFold->isExpanded())
                _toolFold->setExpanded(true);
            //先切类型（触发矩阵重排+清拾取+复位），再回填拾取序与参数/样式快照
            _comboBox->setCurrentIndex(rec.typeIndex);
            _pickedIds = rec.ids;
            applyTypeParamsToUi(rec.params, rec.page);
            applyStyleToUi(rec.labels);
            _edtName->setText(rec.name);
            _edtName->setStyleSheet(QString());	//清名称红边
        }
        else
        {
            _pickedIds.clear();
            exitPickMode();
        }
        _editBaseline = captureDraftSnapshot();
        _dirty = false;
        _filling = false;
        refreshEditState();
        //树高亮跟随：-1=无编辑对象
        MechCommon::mMechGlobalSignals::getInstance()->measureEditingChangedSig(_editingId);
    }

    bool mPostMeasureTool::selectRecord(int recordId)
    {
        //D9 行选中契约（行点击/键盘 Enter/Space/树入口统一）：dirty 先过三选一确认
        if (recordId < 0)
            return false;
        if (recordId == _editingId)
            return true;
        //R3-2（批2）：关复核弹窗前置于 allowSwitch 之前（原型 select 先关详情；
        //Popup 鼠标抓取吞三选一弹窗首击，键盘/树入口路径同治）
        if (_reviewPopup && _reviewPopup->isVisible())
            _reviewPopup->close();
        if (!allowSwitch(recordId))
            return false;
        if (dataIndexById(recordId) < 0)
            return false;
        activateRecord(recordId);
        setStatusLabel(QString());	//原型 select：切换后状态行清空
        return true;
    }

    void mPostMeasureTool::beginCreateRecord()
    {
        //D1/D2 新建（原型 beginCreate）：关详情弹窗 → allow 拦截 → 退拾取 → 登记
        //唯一 id+默认名入表（incomplete=待定义，visible=false）→ 激活该记录 →
        //状态行待定义提示 → 焦点定位名称
        //R3-2（批2）：关复核弹窗前置于 allowSwitch 之前（原型 fresh/select 均
        //先 closeMeasurementDetails 再 allow——Popup 鼠标抓取会吞三选一弹窗后
        //的首击，与 selectRecord 入口同改）
        if (_reviewPopup && _reviewPopup->isVisible())
            _reviewPopup->close();	//D10：详情弹窗打开时先关闭
        if (!allowSwitch(-1))
            return;
        exitPickMode();
        MeasureRecord rec;
        rec.id = _nextId++;
        rec.name = uniqueDefaultName(_nextId - 1);
        rec.typeIndex = kDefaultMeasureData;
        rec.page = kMeasureDataDefs[rec.typeIndex].calc;
        rec.color = _labelColorDraft;
        rec.visible = false;	//待定义不可见（D7：补齐引用保存后随完整转可见）
        //P18（批2，已裁定）：新建=defaults 快照重置（原型 JS 3429/3433-3437
        //fresh=defaults，非继承当前 UI 草稿）——类型参数全默认 + 初始化捕捉的
        //默认标签设置；UI 侧由 activateRecord 按记录回填自然落 defaults
        rec.params = TypeParams{};
        rec.labels = _defaultLabels;
        _records.append(rec);
        syncMeasureCache();
        //清筛选（原型：搜索/类型筛选复位）保证新行可见
        _searchEdit->clear();
        _typeFilterCombo->setCurrentIndex(0);
        QTableWidgetItem* nameIt = createTableRow(rec);
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        activateRecord(rec.id);
        //N6+R3-5（批2）：排序激活时新建行补 applySort 落入排序位——必须插在
        //reveal 定位之前（否则滚动定位用排序前行号）
        if (_sortColumn >= 0)
            applySort();
        const int vr = _table->row(nameIt);
        if (vr >= 0 && _table->item(vr, 1))
            _table->scrollToItem(_table->item(vr, 1));	//rules.reveal
        //FR-35 项④+症状A（2026-11-25）：新建清空当前拾取对象——含 FR-32 通用拾取条
        //模型。activateRecord 只回填面板草稿（_pickedIds=rec.ids 新记录=空），控制器
        //模型不动（exitPickMode 失活仅 commit+清高亮，"不动模型"），残留两害：
        //①拾取条仍显示上一记录已拾取对象=用户要手动多点一次清（项④原话）；
        //②用户再拾取任一新对象时 dataChanged→syncPicksFromController 按 getAllData()
        //全量镜像——旧对象+新对象合并入草稿（定数类型截断后旧对象占位），随后
        //allowSwitch"保存并切换"→commitEdit 把旧测量数据写进新记录（症状A 写入点）。
        //置于 activateRecord 之后：此刻编辑对象已是新记录、基线=空拾取快照，清空触发的
        //dataChanged→syncPicksFromController 同步镜像空拾取→refreshDirty 恒 false 无
        //瞬时误报（即时保存在途 singleShot 亦按 dirty=false 短路，N3/P07 守卫不变）。
        //交互核对：P23 守卫（同上下文重入不清面板草稿）不受影响——本清点在新记录
        //激活后、清的是控制器模型而非 _pickedIds；FR-29 自动武装不受影响——新建后切
        //单拾取类型仍经 slot_dataTypeChanged 尾链武装，武装链 pickActiveChanged(true)
        //照旧 getCVM->clearPick() 清共享选中容器，旧拾取不会经视口收割回流
        if (_pickController)
            _pickController->replacePickedDataAndClearSets({});
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        setStatusLabel(lang == 0 ? QString::fromUtf8("待定义：请补充拾取对象后保存。")
            : QString("Pending definition: pick the required objects and save."));
        _edtName->setFocus();
    }

    void mPostMeasureTool::cancelEditRecord()
    {
        //D3 取消=恢复当前记录已保存值（不再是退出编辑）；待定义记录状态行回提示
        const int di = dataIndexById(_editingId);
        if (di < 0)
            return;
        exitPickMode();
        const MeasureRecord rec = _records.at(di);
        const bool incomplete = !recordComplete(rec);
        activateRecord(_editingId);
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        setStatusLabel(incomplete
            ? (lang == 0 ? QString::fromUtf8("待定义：请补充拾取对象后保存。")
                : QString("Pending definition: pick the required objects and save."))
            : QString());
        //P22（批3）：取消编辑后焦点落"保存修改"按钮（仅按钮可见时——FR-34 即时
        //保存勾选下双按钮隐藏，不落焦点）
        if (!_immediateSave)
            _btnCreate->setFocus();
    }

    void mPostMeasureTool::ensureDirtyDialog()
    {
        //D5 三选一确认弹窗（原型 #postObjectDirtyDialog）：标题/提示/三等分按钮；
        //Esc/cancel=继续编辑（QDialog reject 即 stay）；DWM 直角（坑 30）
        if (_dirtyDialog)
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        //P11（批3）：换 RingShadowDialog 壳（自绘渐隐环带轻投影，见类注）；白底/
        //描边/圆角样式由壳 paintEvent 承载，原 QDialog 样式表废止
        _dirtyDialog = new RingShadowDialog(this);
        _dirtyDialog->setObjectName("postObjectDirtyDialog");
        _dirtyDialog->setModal(true);
        auto* lay = new QVBoxLayout(_dirtyDialog);
        //16/14 内容边距 + 10 环带外距（P11：子控件避开投影环带）
        lay->setContentsMargins(26, 24, 26, 24);
        lay->setSpacing(12);
        auto* title = new QLabel(
            lang == 0 ? QString::fromUtf8("未保存的修改") : QString("Unsaved Changes"), _dirtyDialog);
        title->setObjectName("postObjectDirtyTitle");
        //P12（批3）：弹窗头按规范——高 28 / 标题 12px / 400 / #303313
        //（原 13px/600/#424B57）
        title->setFixedHeight(28);
        title->setStyleSheet(
            "QLabel{font-size:12px;font-weight:400;color:#303313;border:0;background:transparent;}");
        lay->addWidget(title);
        _dirtyMessage = new QLabel(_dirtyDialog);
        _dirtyMessage->setObjectName("postObjectDirtyMessage");
        _dirtyMessage->setWordWrap(true);
        _dirtyMessage->setStyleSheet(
            QString("QLabel{font-size:12px;color:%1;border:0;background:transparent;}").arg(kMuted));
        lay->addWidget(_dirtyMessage);
        auto* btns = new QWidget(_dirtyDialog);
        auto* bl = new QGridLayout(btns);	//三等分（原型 post-object-dirty-actions grid）
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setHorizontalSpacing(6);
        auto mkBtn = [this, &btns](const char* obj, bool primary) {
            QPushButton* b = new QPushButton(btns);
            b->setObjectName(QLatin1String(obj));
            b->setFixedHeight(kControl);
            if (!primary)
                b->setStyleSheet(
                    "QPushButton{background:#FFFFFF;border:1px solid #DCE2E9;border-radius:4px;color:#424B57;}"
                    "QPushButton:hover{background:#F0F7FF;}");	//P19（批3）：圆角 4px
            else
                b->setStyleSheet(kPrimaryBtnQss);
            return b;
            };
        _dirtyStayBtn = mkBtn("postObjectDirtyStay", false);
        _dirtyDiscardBtn = mkBtn("postObjectDirtyDiscard", false);
        _dirtySaveBtn = mkBtn("postObjectDirtySave", true);
        bl->addWidget(_dirtyStayBtn, 0, 0);
        bl->addWidget(_dirtyDiscardBtn, 0, 1);
        bl->addWidget(_dirtySaveBtn, 0, 2);
        bl->setColumnStretch(0, 1);
        bl->setColumnStretch(1, 1);
        bl->setColumnStretch(2, 1);
        lay->addWidget(btns);
        //语义：继续编辑=reject(stay)；放弃并切换=done(1)；保存并切换=done(2)；
        //Esc/系统关闭=reject=stay（原型 cancel 事件一律按 stay）
        connect(_dirtyStayBtn, &QPushButton::clicked, _dirtyDialog, &QDialog::reject);
        connect(_dirtyDiscardBtn, &QPushButton::clicked, _dirtyDialog, [this]() { _dirtyDialog->done(1); });
        connect(_dirtySaveBtn, &QPushButton::clicked, _dirtyDialog, [this]() { _dirtyDialog->done(2); });
#ifdef _WIN32
        //坑 30：弹窗壳禁用 DWM 系统圆角（DWMWA_WINDOW_CORNER_PREFERENCE=33、
        //DONOTROUND=1），自绘 1px 直角边框不被系统圆角裁切；dwmapi 动态加载
        //（anim 弹窗 applyPopupDwmAttributes 同款取法，免链接依赖）
        {
            using Dword = unsigned long;
            using Hresult = long;
            using Hwnd = MxHwndTag*;
            using HMod = MxHModTag*;
            using DwmSetWindowAttributeFn = Hresult(__stdcall*)(Hwnd, Dword, const void*, Dword);
            HMod mod = GetModuleHandleW(L"dwmapi.dll");
            const auto fn = mod
                ? reinterpret_cast<DwmSetWindowAttributeFn>(GetProcAddress(mod, "DwmSetWindowAttribute"))
                : DwmSetWindowAttributeFn(nullptr);
            if (fn && _dirtyDialog)
            {
                if (Hwnd hwnd = reinterpret_cast<Hwnd>(_dirtyDialog->winId()))
                {
                    const Dword pref = 1;	//DWMWCP_DONOTROUND
                    fn(hwnd, 33, &pref, sizeof(pref));
                }
            }
        }
#endif
        //P11：外圈留 10px 环带外距 → 内容面板维持原 320×150
        _dirtyDialog->resize(340, 170);
    }

    bool mPostMeasureTool::allowSwitch(int targetId)
    {
        //D5 allow 拦截：目标=当前对象或无修改放行；否则三选一确认。
        //保存失败（校验不过）留在原对象并刷新状态（原型 finish('save') 失败分支）
        if (targetId == _editingId)
            return true;
        refreshDirty();
        if (!_dirty)
            return true;
        ensureDirtyDialog();
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int di = dataIndexById(_editingId);
        const QString nm = (di >= 0) ? _records.at(di).name : QString();
        _dirtyMessage->setText(lang == 0
            ? QString::fromUtf8("“%1”有未保存的修改。是否保存后切换？").arg(nm)
            : QString("\"%1\" has unsaved changes. Save before switching?").arg(nm));
        _dirtyStayBtn->setText(lang == 0 ? QString::fromUtf8("继续编辑") : QString("Keep Editing"));
        _dirtyDiscardBtn->setText(lang == 0 ? QString::fromUtf8("放弃并切换") : QString("Discard and Switch"));
        _dirtySaveBtn->setText(lang == 0 ? QString::fromUtf8("保存并切换") : QString("Save and Switch"));
        exitPickMode();	//原型 allow：closePick
        //N4（批2）：捕获弹窗打开时的编辑对象 id——exec 事件循环期间树入口
        //caseId 重载可能重入改写 _editingId（P04 链 activateRecord），"保存并
        //切换"必须以捕获 id 为落点；上下文已变则不写回（防旧草稿写错行）
        const int pendingEditId = _editingId;
        const int choice = _dirtyDialog->exec();	//Esc/reject=继续编辑
        if (choice == 1)
        {
            //放弃并切换：先恢复当前记录已保存值（丢弃修改）。
            //X1/Y1：最新决议——清除延迟受理中的切换意图（切换改由调用方同步执行，
            //在途求解随编辑对象变化按回调守卫自然放弃）
            _pendingSwitch = false;
            _pendingSwitchTarget = -1;
            if (_editingId >= 0)
                activateRecord(_editingId);
            return true;
        }
        if (choice == 2)
        {
            //FR-35 症状B（2026-11-25）：失败反馈基线——commitEdit 各失败路径都把
            //原因写入状态行，先捕获基线，失败分支据此区分"有原因"（状态行变化，
            //复述）与"无原因"（N4 上下文已变，不复述陈旧文案）
            const QString statusBefore = _statusLabel ? _statusLabel->text() : QString();
            const bool saved = (_editingId == pendingEditId && commitEdit(false));
            if (saved && _pathSolvePending)
            {
                //X1（第2轮R1'）：路径延迟求解在途=保存已受理但未落盘——不再放行
                //同步切换（旧案放行→activateRecord 改编辑对象→回调失配弃解=变相
                //放弃并切换）。登记最新切换意图（单槽覆盖=最新意图优先），求解成功
                //落盘后由回调 finishPathSolve 完成切换
                _pendingSwitch = true;
                _pendingSwitchTarget = targetId;
                return false;	//暂留原对象（含"新建"意图：回调成功后补建）
            }
            if (saved)
            {
                //同步保存已落盘：旧受理意图作废（已无在途求解可再执行它）
                _pendingSwitch = false;
                _pendingSwitchTarget = -1;
                return true;
            }
            //保存失败/上下文已变留在原对象（N4）：X1/Y1 同步清除受理意图
            _pendingSwitch = false;
            _pendingSwitchTarget = -1;
            refreshDirty();
            refreshEditState();
            //FR-35 症状B（2026-11-25）：弹窗内"保存并切换"失败必须给用户可见反馈——
            //此前失败仅状态行提示+焦点定位拾取钮，而后处理视口拾取钮已被通用拾取条
            //接管（_btnPickNode 隐藏，FR-32），焦点提示失效、状态行易被忽略，真机
            //表现为"点了没反应"。复现链：保存（干净）→改类型（slot_dataTypeChanged
            //清拾取草稿=dirty）→新建→三选一→保存并切换→commitEdit 非即时被 P08
            //引用不足拦下→留原对象静默返回。按 buildRecordFromInput 失败弹窗同通道
            //（mFramelessMessageBox::warning）补模态反馈；X1 交互已排除：受理意图仅在
            //路径求解在途时登记且该分支上方提前 return，不进本反馈
            {
                const QString statusNow = _statusLabel ? _statusLabel->text() : QString();
                QString msg = (lang == 0)
                    ? QString::fromUtf8("“%1”保存未完成，已留在原记录继续编辑。").arg(nm)
                    : QString("\"%1\" was not saved. Staying on the current record.").arg(nm);
                if (!statusNow.isEmpty() && statusNow != statusBefore)
                    msg += (lang == 0 ? QString::fromUtf8("\n原因：%1") : QString("\nReason: %1")).arg(statusNow);
                MechMainWindow::mFramelessMessageBox::warning(this,
                    lang == 0 ? QString::fromUtf8("保存并切换") : QString("Save and Switch"),
                    msg);
            }
            return false;
        }
        //继续编辑（原型 finish('stay')：焦点还原由 Qt 模态返回自然处理；Esc/系统
        //关闭=reject 亦走此路径）。X1/Y1：必须清除受理中的切换意图——防闭包完成后
        //幽灵切换到旧目标
        _pendingSwitch = false;
        _pendingSwitchTarget = -1;
        return false;
    }

    bool mPostMeasureTool::commitEdit(bool immediate)
    {
        //D3/D6/D7 提交（原型 commit）：校验（名称必填+重名）→ 引用齐备=完整保存
        //（buildRecordFromInput 计算+可见+标注）；不足=待定义只保存基本参数
        //（不可见、不算值）。immediate=即时保存分支：不退拾取/不回填→焦点光标保留，
        //校验失败输入保留在编辑区（quiet），状态提示走保存状态行
        if (_editingId < 0)
            return false;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int di = dataIndexById(_editingId);
        if (di < 0)
        {
            activateRecord(-1);
            return false;
        }
        //名称 trim 必填（失败红边+焦点+状态行，保持原对象和输入——D5/D7）
        const QString name = _edtName->text().trimmed();
        if (name.isEmpty())
        {
            _edtName->setStyleSheet(QString("QLineEdit{border:1px solid %1;}").arg(kDanger));
            if (!immediate)
                _edtName->setFocus();	//P06：即时保存 quiet 口径不抢焦点（输入光标留在编辑区，原型即时分支不聚焦）
            setStatusLabel(lang == 0 ? QString::fromUtf8("请输入数据名称。")
                : QString("Please enter a data name."));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型）
            return false;
        }
        //重名校验（FR-03 V2 修订：新增"重名"分支；排除当前记录）
        for (int i = 0; i < _records.size(); ++i)
        {
            if (i != di && _records.at(i).name == name)
            {
                _edtName->setStyleSheet(QString("QLineEdit{border:1px solid %1;}").arg(kDanger));
                if (!immediate)
                    _edtName->setFocus();	//P06：同上——即时保存失败不抢焦点（仅红边+状态行）
                setStatusLabel(lang == 0 ? QString::fromUtf8("数据名称已存在。")
                    : QString("Data name already exists."));	//M-M5：词面统一"数据名称"（20261120 词面对齐原型；原型此句原文"测量名称已存在。"，按编排者统一裁定改齐）
                return false;
            }
        }

        MeasureRecord& target = _records[di];
        const bool wasIncomplete = !recordComplete(target);
        const int typeIdx = qMax(0, _comboBox->currentIndex());
        //P0 错传修复（坑 21 错传族，与 recordComplete 同修）：nodesForCalc 形参
        //=calc 计算分支码（kMeasureDataDefs[].calc，switch case 空间），原误传
        //typeIdx 下标——单元云图 9→default 2（需 1）保存恒拦（FR-33）、体积 12
        //同错；面积 13 侥幸命中 case 13。界检查先行（calc 查表依赖界内）
        //（本段下标为 FR-33 位置调整前现场；调整后单元云图=末尾 13、体积 11、
        //面积 12——修复按 calc 口径，与下标无关）
        const int need = typeIdx < kMeasureDataCount
            ? nodesForCalc(kMeasureDataDefs[typeIdx].calc) : 1;
        const bool complete = _pickedIds.size() >= need;

        if (!complete)
        {
            //P08+N5（批2）：非即时保存引用不足=拦截不入表（状态行"请先拾取至少
            //N 个有效节点。"+焦点定位拾取钮；原型 JS 3446-3450 validate 口径）；
            //即时分支保持待定义写回（N5：D7 链不破坏），三选一"保存并切换"走
            //非即时被本拦截挡下留原对象（allowSwitch 失败分支）
            if (!immediate)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("请先拾取至少 %1 个有效节点。").arg(need)
                    : QString("Please pick at least %1 valid nodes.").arg(need));
                _btnPickNode->setFocus();
                return false;
            }
            //D7 待定义：保存有效基本参数（名称/类型/类型参数/显示样式/已拾取引用），
            //不计算、不可见（原型 incomplete 分支 visible:false）；同一记录补齐引用后
            //再保存即完成
            target.name = name;
            target.typeIndex = typeIdx;
            target.page = kMeasureDataDefs[typeIdx].calc;
            target.ids = _pickedIds;
            target.params = gatherTypeParamsFromUi();
            target.labels = gatherStyleFromUi();
            target.color = target.labels.color;	//标签色单一事实源（双存储脱钩）：名称行色块草稿新色双写消费源 rec.color，与完整分支同口径（防 3D/列表仍显旧色）
            target.rawValues.clear();
            target.varName.clear();
            target.pathIds.clear();	//FR-23：引用退化回待定义即失效旧解（重存完整时重解）
            target.visible = false;
            syncMeasureCache();
            const int row = editingRowIndex();
            if (row >= 0)
                renderRow(row);
            _editBaseline = captureDraftSnapshot();	//saved()：基线=当前草稿快照
            _dirty = false;
            _edtName->setStyleSheet(QString());	//P06：保存成功清名称红边
            if (!immediate)
                exitPickMode();	//closePick
            refreshEditState();
            setStatusLabel(lang == 0 ? QString::fromUtf8("待定义：请继续补充拾取对象。")
                : QString("Pending definition: continue picking the required objects."));
            updateMeasureAnnotations();	//P03：完整记录改回待定义（引用被清）后同步重建 3D 标注，防旧标注残留
            return true;
        }

        //FR-23 裁定②：节点路径已解记录（pathIds 非空）且类型/拾取序未变 → 保存只写
        //基本参数+快照并重建标注，不重解（"显示数据□结果值/□路径距离"复选切换只
        //重建标注；名称/样式等编辑同样零求解成本）。改节点重拾（_pickedIds 变）、
        //旧记录升级（pathIds 空）、待定义补齐仍走下方完整重解链
        const bool pathPreserve = (typeIdx < kMeasureDataCount
            && kMeasureDataDefs[typeIdx].calc == 9
            && target.page == 9
            && !target.pathIds.isEmpty()
            && target.ids == _pickedIds);
        if (pathPreserve)
        {
            MeasureRecord rec = target;
            rec.name = name;
            rec.params = gatherTypeParamsFromUi();
            rec.labels = gatherStyleFromUi();
            rec.color = rec.labels.color;	//标签色单一事实源（双存储脱钩）：路径保持分支同样双写，草稿新色落消费源 rec.color
            target = rec;
            syncMeasureCache();
            const int row = editingRowIndex();
            if (row >= 0)
                renderRow(row);
            _editBaseline = captureDraftSnapshot();	//saved()：基线=当前草稿快照
            _dirty = false;
            _edtName->setStyleSheet(QString());	//P06：保存成功清名称红边
            if (!immediate)
                exitPickMode();	//closePick
            refreshEditState();
            //H6（审计 M-G6）：完整保存成功即重建带数值的 3D 标注（下方
            //updateMeasureAnnotations），旧文案"结果待计算"与视图事实自相矛盾——
            //改为与 3D 显示一致的口径
            setStatusLabel(lang == 0 ? QString::fromUtf8("定义已保存，结果已在视图显示。")
                : QString("Definition saved. Result shown in view."));
            updateMeasureAnnotations();	//仅重建标注（params 门控消费），不重解
            return true;
        }

        //FR-23 裁定③：节点路径保存链防冻结——"计算中"状态行前置 + singleShot(0)
        //延后执行（让事件循环先完成一次重绘，大模型内联建图+求解不再无提示假死；
        //线程化登记后续不实施）。闭包体展开为 finishPathSolve（X1 第2轮R1'：回调
        //完成切换——受理的"保存并切换"意图不再同步放行，求解成功落盘后由回调执行）
        const bool pathSolve = (typeIdx < kMeasureDataCount
            && kMeasureDataDefs[typeIdx].calc == 9);
        if (pathSolve)
        {
            if (_pathSolvePending)
                return true;	//FR-23：延后求解在途（singleShot 未落），不重复入队
            _pathSolvePending = true;
            const int solveRecId = target.id;
            const int solveTypeIdx = typeIdx;
            setStatusLabel(lang == 0 ? QString::fromUtf8("节点路径计算中…")
                : QString("Computing node path..."));
            QTimer::singleShot(0, this, [this, solveRecId, solveTypeIdx, immediate]() {
                finishPathSolve(solveRecId, solveTypeIdx, immediate);
                });
            return true;
        }

        //完整保存：buildRecordFromInput 按当前输入重算（引用/数据校验失败时状态行
        //已由其写入，停留编辑态保持输入）
        MeasureRecord rec;
        if (!buildRecordFromInput(rec))
            return false;
        rec.id = target.id;
        rec.name = name;
        //标签色单一事实源（双存储脱钩，评审 C-2 双写）：原 rec.color=target.color 强制
        //保留旧记录色，名称行草稿新色从不落 rec.color（3D/列表消费端全读 rec.color，
        //故保存后不变色）——改取本次保存 labels.color（buildRecordFromInput 已按
        //gatherStyleFromUi 合成草稿色，与新建口径 rec.color 取草稿一致）
        rec.color = rec.labels.color;
        //完成转可见：待定义补齐后首次完整保存即转可见（原型 record.incomplete?true:visible）
        rec.visible = wasIncomplete ? true : target.visible;
        target = rec;
        //P25（FR-31 补链）：生产保存链落面片运行态台账——此前台账唯一写入点在
        //调试注入槽 slot_debugInjectAreaRecord，真实拾取→保存的面积记录台账恒
        //缺失（线框省略+形心退化+随帧面积回退创建帧快照，FR-31 对真实拾取不
        //生效）。到达此处必经 buildRecordFromInput 面积分支草稿齐备门
        //（_pickedFaceNodes.size()==_pickedIds.size()），草稿→台账直迁（与调试
        //槽写入同表同口径）；非面积记录清旧条目（类型改签防陈旧线框残留）
        if (rec.page == 12 && _isCurrPostViewport)
        {
            _areaFaceLocals[rec.id] = _pickedFaceLocals;
            _areaFaceParts[rec.id] = _pickedFaceParts;
            _areaFaceNodes[rec.id] = _pickedFaceNodes;
        }
        else
        {
            _areaFaceLocals.remove(rec.id);
            _areaFaceParts.remove(rec.id);
            _areaFaceNodes.remove(rec.id);
        }
        syncMeasureCache();
        const int row = editingRowIndex();
        if (row >= 0)
            renderRow(row);
        _editBaseline = captureDraftSnapshot();	//saved()：基线=当前草稿快照
        _dirty = false;
        _edtName->setStyleSheet(QString());	//P06：保存成功清名称红边
        if (!immediate)
            exitPickMode();	//closePick（immediate 分支不 closePick→焦点光标保留）
        refreshEditState();
        //D12 词汇：完整保存状态行=保存成功且 3D 视图即显当前帧结果（H6：旧
        //"结果待计算"系原型 resultStatus pending 文案照搬，与本处重建出的带数值
        //标注自相矛盾——改为与事实一致）
        //FR-25：圆半径退化（三点共线/重合，圆心=NaN）时保存文案追加退化说明——
        //buildRecordFromInput 内写提示会被本处保存文案覆盖，故提示挂本处；
        //换帧后退化仅标注省行不写状态行（帧间噪声，B-5 口径）
        if (rec.page == 7 && rec.rawValues.size() >= 4 && std::isnan(rec.rawValues.at(1)))
            setStatusLabel(lang == 0
                ? QString::fromUtf8("定义已保存，结果已在视图显示。（三点共线或重合，圆心坐标未定义）")
                : QString("Definition saved. Result shown in view. (Collinear/coincident picks: circle center undefined.)"));
        else if (rec.page == 13 && (rec.rawValues.isEmpty() || std::isnan(rec.rawValues.at(0))))
            //FR-33 变量类型守卫一次性提示（X11 模式双语；FR-25 退化提示同模式——
            //buildRecordFromInput 内写提示会被本处保存文案覆盖，故挂本处；用户切
            //活跃云图到单元型变量后值行自愈，换帧不刷提示=帧间噪声 B-5）
            setStatusLabel(lang == 0
                ? QString::fromUtf8("定义已保存。（当前云图为节点结果，单元值行不显示；切换到单元型云图变量后显示。）")
                : QString("Definition saved. (Current contour is nodal: element value line hidden; switch to an element-type contour variable to show it.)"));
        else
            setStatusLabel(lang == 0 ? QString::fromUtf8("定义已保存，结果已在视图显示。")
                : QString("Definition saved. Result shown in view."));
        updateMeasureAnnotations();	//保存 → 3D 标注重建（Q4 按记录生效）
        return true;
    }

    void mPostMeasureTool::finishPathSolve(int solveRecId, int solveTypeIdx, bool immediate)
    {
        //X1/Y1③（第2轮R1'）：三选一弹窗在开 → singleShot 重排队延迟重试，禁止裸
        //return（裸 return=重演静默丢弃）。在途守卫与受理的切换意图保持不动，
        //弹窗关闭后的决议重入本回调
        if (_dirtyDialog && _dirtyDialog->isVisible())
        {
            QTimer::singleShot(0, this, [this, solveRecId, solveTypeIdx, immediate]() {
                finishPathSolve(solveRecId, solveTypeIdx, immediate);
                });
            return;
        }
        _pathSolvePending = false;
        //X1：取走并清除受理中的切换意图（单槽消费；后续所有放弃路径随之自然
        //作废，成功路径按局部副本执行）
        const bool switchPending = _pendingSwitch;
        const int switchTarget = _pendingSwitchTarget;
        _pendingSwitch = false;
        _pendingSwitchTarget = -1;
        //坑 15/在途防护：面板隐藏/切换上下文或编辑对象/类型已变 → 放弃求解
        //（记录保持原状，基线未动=仍 dirty 可重试；受理意图已随上方取走作废）
        if (!_isCurrStateValid || _editingId != solveRecId)
            return;
        if (_comboBox == nullptr || _comboBox->currentIndex() != solveTypeIdx)
            return;
        const QString nameNow = _edtName->text().trimmed();
        if (nameNow.isEmpty())
            return;
        int langNow = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        MeasureRecord rec;
        if (!buildRecordFromInput(rec))
        {
            //裁定②失败分支：非即时=阻断保存（记录保持原状停留编辑态，dirty
            //不动可重试/取消，状态行已由失败分支写原因）；即时=按 D7 落待定义
            //（保存基本参数、引用保留、不可见、旧解失效）。
            //X1 裁定：求解失败留在原对象——受理的切换意图不执行（头部已取走作废）
            const int diFail = dataIndexById(solveRecId);
            if (diFail < 0)
                return;
            if (!immediate)
            {
                refreshEditState();
                return;
            }
            MeasureRecord& tgtFail = _records[diFail];
            tgtFail.name = nameNow;
            tgtFail.typeIndex = solveTypeIdx;
            tgtFail.page = kMeasureDataDefs[solveTypeIdx].calc;
            tgtFail.ids = _pickedIds;
            tgtFail.params = gatherTypeParamsFromUi();
            tgtFail.labels = gatherStyleFromUi();
            tgtFail.color = tgtFail.labels.color;	//标签色单一事实源：待定义回落同双写口径（与 commitEdit 待定义分支一致）
            tgtFail.rawValues.clear();
            tgtFail.varName.clear();
            tgtFail.pathIds.clear();
            tgtFail.visible = false;
            syncMeasureCache();
            const int rowFail = editingRowIndex();
            if (rowFail >= 0)
                renderRow(rowFail);
            _editBaseline = captureDraftSnapshot();
            _dirty = false;
            _edtName->setStyleSheet(QString());
            refreshEditState();
            setStatusLabel(langNow == 0
                ? QString::fromUtf8("待定义：两节点不连通或结果数据不可用，请补充有效端点。")
                : QString("Pending definition: nodes not connected or result data unavailable."));
            updateMeasureAnnotations();
            return;
        }
        const int diOk = dataIndexById(solveRecId);
        if (diOk < 0)
            return;
        MeasureRecord& tgt = _records[diOk];
        const bool wasIncompleteNow = !recordComplete(tgt);
        rec.id = tgt.id;
        rec.name = nameNow;
        rec.color = rec.labels.color;	//标签色单一事实源：延后求解=commitEdit 完整分支的同链完成路径，双写口径一致（原 rec.color=tgt.color 保留旧值缺陷同修）
        //完成转可见：待定义补齐后首次完整保存即转可见（原型口径，同同步分支）
        rec.visible = wasIncompleteNow ? true : tgt.visible;
        tgt = rec;
        syncMeasureCache();
        const int rowOk = editingRowIndex();
        if (rowOk >= 0)
            renderRow(rowOk);
        _editBaseline = captureDraftSnapshot();	//saved()：基线=当前草稿快照（X1：基线
        _dirty = false;							//同步先于回调切换——selectRecord 内 allowSwitch 恒放行无双弹窗）
        _edtName->setStyleSheet(QString());	//P06：保存成功清名称红边
        if (!immediate)
            exitPickMode();	//closePick（immediate 分支不 closePick→焦点光标保留）
        refreshEditState();
        //D12 词汇：完整保存状态行="定义已保存，结果待计算。"（原型 resultStatus pending 文案）
        setStatusLabel(langNow == 0 ? QString::fromUtf8("定义已保存，结果待计算。")
            : QString("Definition saved. Result pending calculation."));
        //X11（第2轮R1'）：勾选"结果值"且当前值域非节点型——逐节点 v 行将静默省略
        //（updateMeasureAnnotations B-5 口径），保存成功时一次性状态行点名（不在
        //逐帧重建链提示，帧间噪声不刷）
        if (rec.params.showPathValue)
        {
            const auto qHint = MIOFile::findPostCorpusQuery(QString());
            mPostGUIData* gdHint = (_postRend != nullptr)
                ? getCVM->getGUIDataByPostRender(_postRend) : nullptr;
            const int hintFrame = (gdHint != nullptr) ? gdHint->_cloudFrame : -1;
            bool nodalValReadyHint = false;
            if (qHint && qHint->valid() && hintFrame >= 0)
            {
                const auto hintView = qHint->value(hintFrame);
                nodalValReadyHint = (!hintView.empty() && hintView.varType() == 0);
            }
            if (!nodalValReadyHint)
                setStatusLabel(langNow == 0
                    ? QString::fromUtf8("定义已保存；“结果值”已勾选，但当前结果非节点数据，逐节点值行不显示。")
                    : QString("Definition saved; \"Result Value\" is checked but the current result is non-nodal: per-node value rows are hidden."));
        }
        updateMeasureAnnotations();	//保存 → 3D 标注重建（Q4 按记录生效）
        //X1/Y1②：回调完成切换——求解成功落盘后执行受理的最新切换意图（selectRecord
        //语义）。先复检目标记录仍存在（树入口含镜像缺失兜底重载；被删→取消切换留
        //原对象，不 activateRecord(-1) 误入空态）；目标=-1 为受理的"新建"意图
        //（beginCreateRecord 语义）
        if (switchPending)
        {
            if (switchTarget >= 0)
            {
                if (ensureRecordLoaded(switchTarget) && dataIndexById(switchTarget) >= 0)
                    selectRecord(switchTarget);
            }
            else
            {
                beginCreateRecord();
            }
        }
    }

    void mPostMeasureTool::applyEditHighlight()
    {
        //评审风险 3：编辑高亮=col1/col2 selected 底+名称格前景（与勾选底色同源不同写，
        //勾选底色=共享件 setRowChecked col0 驱动；颜色格 BackgroundRole 是色源数据不受影响）
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (!nameIt)
                continue;
            const bool active = (_editingId >= 0
                && nameIt->data(Qt::UserRole).toInt() == _editingId);
            QTableWidgetItem* typeIt = _table->item(r, 2);
            if (active)
            {
                const QBrush sel{ QColor(QString::fromLatin1(kSelBg)) };
                nameIt->setBackground(sel);
                if (typeIt)
                    typeIt->setBackground(sel);
                nameIt->setForeground(QBrush(QColor(kSelText)));
                //aria-selected 语义经名称格 tooltip 表达（评审风险 3）。
                //R3-3（批2）："编辑中"按语言输出；N7（批2）：待定义行保留待定义
                //提示（拼接，不覆写）
                int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
                const int di = dataIndexById(nameIt->data(Qt::UserRole).toInt());
                QString tip = (lang == 0 ? QString::fromUtf8("编辑中") : QString("Editing"));
                if (di >= 0 && !recordComplete(_records.at(di)))
                {
                    tip = (lang == 0
                            ? QString::fromUtf8("待定义：请补充有效测量对象后保存；编辑中")
                            : QString("Pending definition: pick valid measurement objects and save; editing"));
                }
                nameIt->setToolTip(tip);
            }
            else
            {
                nameIt->setBackground(QBrush());
                if (typeIt)
                    typeIt->setBackground(QBrush());
                nameIt->setForeground(QBrush());
            }
        }
    }

    // ============ 类型参数矩阵与快照（02 §3.3 矩阵 / 03 §4.3-4.4） ============

    PostData::mMeasureTypeParams mPostMeasureTool::gatherTypeParamsFromUi() const
    {
        //UI → 快照（N10 批2：矩阵感知——只读当前类型适用组的 UI 值，矩阵外组一律
        //落默认值 TypeParams{}。原实现读全部组勾选态，跨类型族切行保存时会把
        //上一记录残留在休眠控件里的值静默写入本记录（休眠字段漂移）；apply 链只
        //回填适用组，两侧同口径后休眠字段恒为默认，dirty 比较不受影响）
        TypeParams p;
        const int calc = currentCalcKind();
        const bool distance = (calc == 0 || calc == 1 || calc == 3 || calc == 10);
        const bool position = (calc == 2);
        const bool angle = (calc == 4 || calc == 5 || calc == 6);
        const bool radius = (calc == 7);
        if (distance || position)
        {
            p.displayX = _chkDispX->isChecked();
            p.displayY = _chkDispY->isChecked();
            p.displayZ = _chkDispZ->isChecked();
        }
        if (distance)
        {
            p.showMagnitude = _chkShowMag->isChecked();
            p.magnitudeType = qBound(0, _cmbMagType->currentIndex(), 3);
        }
        if (angle)
        {
            p.angleProjectionX = _chkProjX->isChecked();
            p.angleProjectionY = _chkProjY->isChecked();
            p.angleProjectionZ = _chkProjZ->isChecked();
            p.showTrueAngle = _chkTrueAngle->isChecked();
        }
        if (radius)
        {
            p.centerX = _chkCenX->isChecked();
            p.centerY = _chkCenY->isChecked();
            p.centerZ = _chkCenZ->isChecked();
            p.showRadius = _chkRadius->isChecked();
        }
        if (calc == 8 || calc == 13)	//13 单元云图（FR-33）：共用□结果值复选
            p.showContourValue = _chkContourVal->isChecked();
        if (calc == 9)
        {
            p.showPathValue = _chkPathVal->isChecked();
            p.showPathDistance = _chkPathDist->isChecked();
        }
        return p;
    }

    void mPostMeasureTool::applyTypeParamsToUi(const TypeParams& p, int calcKind)
    {
        //快照 → UI（矩阵感知，03 §4.3：只写该类型适用的组，不触碰其它组）
        const bool distance = (calcKind == 0 || calcKind == 1 || calcKind == 3 || calcKind == 10);
        const bool position = (calcKind == 2);
        if (distance || position)
        {
            _chkDispX->setChecked(p.displayX);
            _chkDispY->setChecked(p.displayY);
            _chkDispZ->setChecked(p.displayZ);
            if (distance)
            {
                _chkShowMag->setChecked(p.showMagnitude);
                _cmbMagType->setCurrentIndex(qBound(0, p.magnitudeType, 3));
                _cmbMagType->setEnabled(p.showMagnitude);	//FR-04：取消显示幅值→禁用保留值
            }
        }
        if (calcKind == 4 || calcKind == 5 || calcKind == 6)
        {
            _chkProjX->setChecked(p.angleProjectionX);
            _chkProjY->setChecked(p.angleProjectionY);
            _chkProjZ->setChecked(p.angleProjectionZ);
            _chkTrueAngle->setChecked(p.showTrueAngle);
        }
        if (calcKind == 7)
        {
            _chkCenX->setChecked(p.centerX);
            _chkCenY->setChecked(p.centerY);
            _chkCenZ->setChecked(p.centerZ);
            _chkRadius->setChecked(p.showRadius);
        }
        if (calcKind == 8 || calcKind == 13)	//13 单元云图（FR-33）：共用□结果值复选
            _chkContourVal->setChecked(p.showContourValue);
        if (calcKind == 9)
        {
            _chkPathVal->setChecked(p.showPathValue);
            _chkPathDist->setChecked(p.showPathDistance);
        }
        syncMasterCheck(_cmpAll, { _chkDispX, _chkDispY, _chkDispZ });
        syncMasterCheck(_angAll, { _chkProjX, _chkProjY, _chkProjZ });
        syncMasterCheck(_cenAll, { _chkCenX, _chkCenY, _chkCenZ });
    }

    void mPostMeasureTool::resetTypeParamsToDefaults()
    {
        //创建态草稿默认（评审建议 07：类型切换即把当次显示的参数组复位默认
        //全选/X+Y+Z，与"取消拾取复位"同口径；矩阵感知 apply 只复位显示的组）
        applyTypeParamsToUi(TypeParams{}, currentCalcKind());
    }

    void mPostMeasureTool::normalizeLegacyMagnitude(int legacyMagnitude,
        bool& showMagnitude, int& magnitudeType)
    {
        //03 §4.3：0无→(false,*)；1→(true,0)；2/3/4→(true,1/2/3)；
        //5/6/7 单分量无新承载→(true,0) 兜底（X/Y/Z 单分量选择无独立承载，注释记录）
        if (legacyMagnitude == 0)
        {
            showMagnitude = false;
            magnitudeType = 0;
            return;
        }
        showMagnitude = true;
        magnitudeType = (legacyMagnitude >= 1 && legacyMagnitude <= 4) ? legacyMagnitude - 1 : 0;
    }

    PostData::mMeasureLabelSettings mPostMeasureTool::gatherStyleFromUi() const
    {
        //评审 C-2 快照合成口径：以 _labelSettings（三复选 autoHide/prefix/fill +
        //fillColor 等全局语义字段）为底座，显示样式框四组字段覆盖；
        //颜色=标签色草稿（名称行色块，与 rec.color 同源）；showId 界面入口已移除，
        //字段保留默认 false（Q7）；magnitude 为废弃字段不再读取（消费全部改道 params）
        LabelSettings lb = _labelSettings;
        lb.fontSize = _cmbFontSize->currentText().toInt();
        lb.fontFamily = qBound(0, _cmbFontFamily->currentIndex(), 3);
        lb.scientific = (_cmbFormat->currentIndex() == 0);
        lb.precision = _spnPrecision->value();
        lb.radians = _radRadian->isChecked();
        lb.showName = _chkShowName->isChecked();
        lb.showSystem = _chkShowSystem->isChecked();
        lb.resolvedIn = _cmbResolvedIn ? _cmbResolvedIn->currentText() : QString();
        lb.color = _labelColorDraft;
        return lb;
    }

    void mPostMeasureTool::applyStyleToUi(const LabelSettings& lb)
    {
        //显示样式快照 → UI（样式框四组+名称行色块草稿；不触碰三复选全局语义字段）
        _cmbFontSize->setCurrentText(QString::number(lb.fontSize));
        if (_cmbFontFamily->count() > 0)
            _cmbFontFamily->setCurrentIndex(qBound(0, lb.fontFamily, _cmbFontFamily->count() - 1));
        _cmbFormat->setCurrentIndex(lb.scientific ? 0 : 1);
        _spnPrecision->setValue(qBound(0, lb.precision, 15));
        (lb.radians ? _radRadian : _radDegree)->setChecked(true);
        _chkShowName->setChecked(lb.showName);
        _chkShowSystem->setChecked(lb.showSystem);
        if (_cmbResolvedIn && !lb.resolvedIn.isEmpty())
            _cmbResolvedIn->setCurrentIndex(0);	//N1+R3-6（批2）：按索引回填（Q5 占位
                                                //单选恒 0；原 setCurrentText 文本匹配在
                                                //跨语言快照下会静默回落）
        _labelColorDraft = lb.color;
        _btnLabelColor->setColor(lb.color);
    }

    void mPostMeasureTool::applyTypeParamRows(int calcKind)
    {
        //02 §3.3 矩阵：行级摘/插（坑 27：统一 setRowVisible；行 key=编辑器容器）。
        //分支对照 kMeasureDataDefs：0/1/3/10 距离类、2 位置、4/5/6 角度类、7 圆半径、
        //8 节点云图、9 节点路径、11/12 体积/面积（Q1 无专属行）
        //R2-N2② 处置：displayX/Y/Z 消费面现状=0（tooltip）/2（tooltip+3D 逐行）/
        //3（3D 逐行，FR-27 D1-3 新增）——3 已是真实消费者；1/10 增量距离/最小距离
        //复选维持"占位登记不加消费"（标量类型无分量语义，01 §8 FR-27 裁定⑤有意
        //设计，与 B 线占位同类）——矩阵不动，登记不修
        const bool distance = (calcKind == 0 || calcKind == 1 || calcKind == 3 || calcKind == 10);
        const bool position = (calcKind == 2);
        const bool angle = (calcKind == 4 || calcKind == 5 || calcKind == 6);
        const bool radius = (calcKind == 7);
        const bool dataRow = (calcKind == 8 || calcKind == 9 || calcKind == 13);	//13 单元云图（FR-33）：显示数据行随族
        _toolFold->setRowVisible(_cmpRow, distance || position);
        _toolFold->setRowVisible(_magRow, distance);
        _toolFold->setRowVisible(_angRow, angle);
        _toolFold->setRowVisible(_trueAngleRow, angle);
        _toolFold->setRowVisible(_cenRow, radius);
        _toolFold->setRowVisible(_radiusRow, radius);
        _toolFold->setRowVisible(_dataRow, dataRow);
        //距离分量↔坐标分量共用同一行容器：标题文案切换（FR-04 位置类型）
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _cmpAll->setText(position
            ? (lang == 0 ? QString::fromUtf8("坐标分量") : QString("Components"))
            : (lang == 0 ? QString::fromUtf8("距离分量") : QString("Distance Components")));
        //距离分量可见效果修复②（2026-11-25，诊断结论②）：标量距离类型（1 增量
        //距离/10 最小距离）分量复选=占位零消费（FR-27 裁定⑤有意设计）——设悬停
        //提示「标量类型无分量显示」防"勾选无效果"误判；有消费类型（0 两点距离/
        //3 相对位移 3D 分量行、2 位置 3D 逐行）不设（清残留提示）。语言切换经
        //slot_changeLanguage 同文案重设（双语）
        const bool scalarNoComp = (calcKind == 1 || calcKind == 10);
        const QString compTip = scalarNoComp
            ? (lang == 0 ? QString::fromUtf8("标量类型无分量显示")
                         : QString("Scalar type has no component display"))
            : QString();
        _cmpAll->setToolTip(compTip);
        _chkDispX->setToolTip(compTip);
        _chkDispY->setToolTip(compTip);
        _chkDispZ->setToolTip(compTip);
        //显示数据行成员级显隐（BUG-04）：共用"结果值"复选 _chkContourVal 仅云图族
        //（calc 8 节点云图/13 单元云图 FR-33）显示；路径（calc 9）走自己的
        // _chkPathVal+_chkPathDist 两项
        //（FR-07/原型 8_type_path 基线）——原 setVisible(dataRow) 使路径行出现
        //两个"结果值"复选。行容器内成员 setVisible 后 refreshLayout 同步行高
        //（行整体显隐仍走 setRowVisible）
        const bool contour = (calcKind == 8 || calcKind == 13);
        const bool path = (calcKind == 9);
        _chkContourVal->setVisible(contour);
        _chkPathVal->setVisible(path);
        _chkPathDist->setVisible(path);
        _toolFold->refreshLayout();
    }

    void mPostMeasureTool::syncMasterCheck(QCheckBox* master, const QList<QCheckBox*>& members) const
    {
        //主复选三态（02 §3.2）：组内全勾→勾、全不勾→空、部分→半选（蓝底白短横）
        if (!master)
            return;
        int checked = 0;
        for (const QCheckBox* m : members)
        {
            if (m && m->isChecked())
                ++checked;
        }
        const int total = members.size();
        master->setCheckState(checked == total && total > 0 ? Qt::Checked
            : checked == 0 ? Qt::Unchecked : Qt::PartiallyChecked);
    }

    // ============ 列表排序（评审 C-3：sortingEnabled 恒关+手动三态，封锁其余列） ============

    void mPostMeasureTool::slot_headerSectionClicked(int logicalIndex)
    {
        //封锁机制：仅名称(1)/类型(2)列表头可排序；复选/显隐/颜色列点击忽略
        //（内建排序已恒关，此处为唯一排序入口——V1.3 M2 收窄口径）
        if (logicalIndex != 1 && logicalIndex != 2)
            return;
        if (_table->rowCount() <= 0)
            return;
        if (_sortColumn != logicalIndex)
        {
            _sortColumn = logicalIndex;
            _sortOrder = 1;	//首点升序
        }
        else
        {
            _sortOrder = (_sortOrder == 1) ? 2 : 1;	//升↔降循环；无第三击回"无"（02 S-D）
        }
        applySort();
    }

    void mPostMeasureTool::applySort()
    {
        //仅重排界面行、不动 _records 存储序（评审风险 4）：UserRole id/checkState
        //随 item 迁移天然保留；排序后高亮跟随 id 重刷
        if (_sortColumn < 0)
            return;
        const Qt::SortOrder order = (_sortOrder == 2) ? Qt::DescendingOrder : Qt::AscendingOrder;
        _table->sortItems(_sortColumn, order);
        refreshSortHeaders();
        applyEditHighlight();
    }

    void mPostMeasureTool::refreshSortHeaders()
    {
        //名称/类型表头三态图标（未激活双峰 muted/升序上峰 primary/降序下峰 primary；
        //单列激活）；S6-R4 图标改由 MeasureHeaderView::paintSection 自绘——表头
        //item 只承载文字与 aria-sort tooltip，不再 setIcon（原机制图标画在段左缘、
        //与居中文字分离，用户走查偏差点）
        if (auto* head = static_cast<MeasureHeaderView*>(_table->horizontalHeader()))
        {
            head->sortColumn = _sortColumn;
            head->sortOrder = _sortOrder;
            head->update();
        }
        for (int col = 1; col <= 2; ++col)
        {
            QTableWidgetItem* head = _table->horizontalHeaderItem(col);
            if (!head)
                continue;
            if (_sortColumn == col)
                head->setToolTip((_sortOrder == 1)
                    ? QString::fromUtf8("升序") : QString::fromUtf8("降序"));
            else
                head->setToolTip(QString::fromUtf8("点击排序"));
        }
    }

    // ============ 列表行工厂（评审 C-3：col1/col2 item 创建点统一收口） ============

    QTableWidgetItem* mPostMeasureTool::createTableRow(const MeasureRecord& rec)
    {
        QTableWidgetItem* nameIt = nullptr;
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            const int r = _table->rowCount();
            _table->insertRow(r);
            _table->setItem(r, 0, MxFunctions::mPanelTable::makeCheckItem());
            //col1/col2 统一比较子类（QCollator zh-CN numeric；共享件 mPanelTable 零改动）
            MeasureSortItem* nm = new MeasureSortItem();
            nm->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            nm->setData(Qt::UserRole, rec.id);
            _table->setItem(r, 1, nm);
            nameIt = nm;
            MeasureSortItem* tp = new MeasureSortItem();
            tp->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            _table->setItem(r, 2, tp);
            _table->setItem(r, 3, MxFunctions::mPanelTable::makeTextItem(QString()));
            _table->setItem(r, 4, MxFunctions::mPanelTable::makeTextItem(QString()));
            renderRow(r);
        }
        return nameIt;
    }

    //////////////////////////////////////////////////////////////////////////
    // 树联动公开接口（树"测量"分支子节点 ↔ 测量记录；V1.3 原型测量树入口）
    // 编辑对象变化经全局总线 measureEditingChangedSig 广播（postMeasureRecordsChangedSig
    // 同款通道），树侧高亮跟随——"延迟切换后高亮与编辑对象一致"
    //////////////////////////////////////////////////////////////////////////

    bool mPostMeasureTool::ensureRecordLoaded(int id)
    {
        if (dataIndexById(id) >= 0) return true;
        //树侧入口兜底：面板可能在无记录的上下文打开过（newMeasureToolPanel 的重载
        //守卫要求镜像非空，首库无记录时不会自动重载），目标记录在全局管理器而镜像缺它
        if (auto* mgr = measureManager())
        {
            for (const auto& r : mgr->measureHistory())
            {
                if (r.id == id)
                {
                    loadMeasureCache();
                    return dataIndexById(id) >= 0;
                }
            }
        }
        return false;
    }

    bool mPostMeasureTool::editMeasureRecord(int id)
    {
        //P05（多维审计 R1）：三选一确认前置于兜底重载——ensureRecordLoaded 的
        //loadMeasureCache 会激活首条并重置 dirty 基线（绕过确认静默丢草稿），拦截
        //必须发生在重载之前；"保存并切换"经 commitEdit→syncMeasureCache 先落全局
        //管理器，随后重载不丢
        if (!allowSwitch(id)) return false;
        if (!ensureRecordLoaded(id)) return false;
        if (dataIndexById(id) < 0) return false;
        //统一走 D9 激活（selectRecord 内 allowSwitch 此时恒放行：重载已重置基线）
        const bool ok = selectRecord(id) && _editingId == id;
        if (ok)
        {
            //N8（批2）：树入口清搜索/类型筛选移到激活成功后（原型：单击树节点重置
            //面板筛选）——"继续编辑"取消切换时面板筛选不再丢失
            _searchEdit->clear();
            _typeFilterCombo->setCurrentIndex(0);
            applyManagerFilter();
        }
        return ok;
    }

    int mPostMeasureTool::currentEditingMeasureId() const
    {
        return _editingId;
    }

    void mPostMeasureTool::setMeasureRecordVisible(int id, bool visible)
    {
        if (!ensureRecordLoaded(id)) return;
        const int di = dataIndexById(id);
        if (di < 0 || _records.at(di).visible == visible) return;
        _records[di].visible = visible;
        syncMeasureCache();

        //按 UserRole 定位行渲染（排序恒关，直接改渲染）
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt && nameIt->data(Qt::UserRole).toInt() == id)
            {
                renderRow(r);
                break;
            }
        }
        updateMeasureAnnotations();	//显隐 → 3D 测量标注同步
    }

    bool mPostMeasureTool::deleteMeasureRecord(int id)
    {
        if (!ensureRecordLoaded(id)) return false;
        const int di = dataIndexById(id);
        if (di < 0) return false;

        //H7（审计 M-G7）：删除不可恢复（无回收站/撤销通道），删前补确认——树入口
        //单删同口径；编辑中记录被删会静默回退首条，文案点名该行为
        {
            int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            const bool editingTarget = (id == _editingId);
            const QString text = lang == 0
                ? (editingTarget
                    ? QString::fromUtf8("将删除测量记录「%1」（当前编辑中，删除后编辑区回退）。删除后不可恢复，确认删除？").arg(_records.at(di).name)
                    : QString::fromUtf8("将删除测量记录「%1」。删除后不可恢复，确认删除？").arg(_records.at(di).name))
                : (editingTarget
                    ? QString("Delete measure record \"%1\" (currently being edited; the edit area will fall back). This cannot be undone. Delete?").arg(_records.at(di).name)
                    : QString("Delete measure record \"%1\"? This cannot be undone.").arg(_records.at(di).name));
            //FR-35：StandardButton 重载的按钮文字取 QDialogButtonBox 内建文案
            //（qtbase 译文未装即英文"弹窗按钮英文化"）。改字符串按钮重载接语言表：
            //是/否↔Yes/No；默认钮与 Esc/✕ 显式钉 1=否/No（安全项，沿旧
            //QMessageBox::No 默认口径——头文件纪律：escape 序号严禁传确认位）
            const int pick = MechMainWindow::mFramelessMessageBox::warning(this,
                lang == 0 ? QString::fromUtf8("删除测量") : QString("Delete Measure"),
                text,
                lang == 0 ? QString::fromUtf8("是") : QString("Yes"),
                lang == 0 ? QString::fromUtf8("否") : QString("No"),
                QString(), 1, 1);
            if (pick != 0)
                return false;
        }

        // 删除单条标注：removeObject 删除该记录的场景对象（其余不动），并从平行表摘除
        if (auto postRender = (_postRend != nullptr ? _postRend->getPostRender() : nullptr))
        {
            const int oid = _recordObjectIds.take(id);
            if (oid >= 0)
                postRender->removeObject(oid);
        }
        else
        {
            _recordObjectIds.remove(id);
        }
        _records.removeAt(di);
        _areaFaceLocals.remove(id);	//P25：面片台账随记录删除（运行态平行表，防键悬挂）
        _areaFaceParts.remove(id);
        _areaFaceNodes.remove(id);
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt && nameIt->data(Qt::UserRole).toInt() == id)
            {
                _table->removeRow(r);
                break;
            }
        }

        //V2 D2 decorate：编辑记录被删 → 回退激活首个记录（表空=空态禁用编辑区）；
        //旧"退出编辑态恢复创建态"语义随创建态一并废止
        if (id == _editingId)
            activateRecord(_records.isEmpty() ? -1 : _records.first().id);

        syncMeasureCache();
        refreshEmptyState();
        syncManagerState();
        updateMeasureAnnotations();	//删除 → 3D 标注同步
        return true;
    }

    void mPostMeasureTool::slot_searchChanged(const QString& text)
    {
        Q_UNUSED(text)
        //需求 V1.1 §2：筛选隐藏的已选记录保留选择（隐藏选中数在 syncManagerState 提示），
        //批量操作仍作用于全部已选行（含筛选隐藏行）
        applyManagerFilter();
        syncManagerState();
    }

    void mPostMeasureTool::slot_typeFilterChanged(int index)
    {
        Q_UNUSED(index)
        applyManagerFilter();
        syncManagerState();
    }

    void mPostMeasureTool::slot_selectAllClicked()
    {
        //存在未勾选则全勾，否则全不勾（仅可见行）
        bool allChecked = _table->rowCount() > 0;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (_table->isRowHidden(r)) continue;
            if (_table->item(r, 0)->checkState() != Qt::Checked) { allChecked = false; break; }
        }
        const Qt::CheckState next = allChecked ? Qt::Unchecked : Qt::Checked;

        _table->blockSignals(true);
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (_table->isRowHidden(r)) continue;
            _table->item(r, 0)->setCheckState(next);
            applyCheckedRowBackground(r);
        }
        _table->blockSignals(false);
        syncManagerState();
    }

    void mPostMeasureTool::slot_showSelectedClicked()
    {
        setCheckedRecordsVisible(true);
    }

    void mPostMeasureTool::slot_hideSelectedClicked()
    {
        setCheckedRecordsVisible(false);
    }

    void mPostMeasureTool::slot_deleteButton()
    {
        //移除勾选行
        QList<int> rows;
        for (int r = 0; r < _table->rowCount(); ++r)
            if (_table->item(r, 0)->checkState() == Qt::Checked)
                rows.append(r);

        if (rows.isEmpty()) return;

        //H7（审计 M-G7）：批量删/全删不可恢复且无撤销通道，删前补确认（含单条——
        //同路删除，口径一致；取消=保留勾选与记录原状）
        {
            int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
            const QString text = lang == 0
                ? QString::fromUtf8("将删除 %1 条测量记录（含全部勾选项）。删除后不可恢复，确认删除？").arg(rows.size())
                : QString("Delete %1 checked measure record(s)? This cannot be undone.").arg(rows.size());
            //FR-35：按钮文案接语言表（同 deleteMeasureRecord 处注：StandardButton
            //内建文案未走语言表；字符串按钮重载 是/否↔Yes/No，默认/Esc/✕=否 安全项）
            const int pick = MechMainWindow::mFramelessMessageBox::warning(this,
                lang == 0 ? QString::fromUtf8("删除测量") : QString("Delete Measure"),
                text,
                lang == 0 ? QString::fromUtf8("是") : QString("Yes"),
                lang == 0 ? QString::fromUtf8("否") : QString("No"),
                QString(), 1, 1);
            if (pick != 0)
                return;
        }

        std::sort(rows.begin(), rows.end(), std::greater<int>());
        bool editingRemoved = false;
        for (int r : rows)
        {
            const int id = _table->item(r, 1)->data(Qt::UserRole).toInt();
            if (id == _editingId)
                editingRemoved = true;
            int di = dataIndexById(id);
            if (di >= 0) _records.removeAt(di);
            // 删除单条标注：removeObject 删除该记录的场景对象，并从平行表摘除
            if (auto postRender = (_postRend != nullptr ? _postRend->getPostRender() : nullptr))
            {
                const int oid = _recordObjectIds.take(id);
                if (oid >= 0)
                    postRender->removeObject(oid);
            }
            else
            {
                _recordObjectIds.remove(id);
            }
            _table->removeRow(r);
        }

        //V2 D2 decorate：编辑记录被删 → 回退激活首个记录（表空=空态禁用编辑区）
        if (editingRemoved)
            activateRecord(_records.isEmpty() ? -1 : _records.first().id);

        syncMeasureCache();
        refreshEmptyState();
        syncManagerState();
        updateMeasureAnnotations();	//删除 → 3D 标注同步
    }

    void mPostMeasureTool::slot_itemChanged(QTableWidgetItem* item)
    {
        if (!item || item->column() != 0) return;
        applyCheckedRowBackground(item->row());
        //编辑中勾选/取消勾选：勾选底色重刷后编辑高亮重刷（评审建议 05）
        if (_editingId >= 0)
            applyEditHighlight();
        syncManagerState();
    }

    void mPostMeasureTool::slot_showColorPopup(int row)
    {
        QTableWidgetItem* nameIt = _table->item(row, 1);
        if (!nameIt)
            return;
        const int recordId = nameIt->data(Qt::UserRole).toInt();
        const int di = dataIndexById(recordId);
        if (di < 0)
            return;
        const QColor color = QColorDialog::getColor(_records.at(di).color, this, QString("选择颜色"));
        if (!color.isValid())
            return;
        _records[di].color = color;
        //反向双写（标签色单一事实源）：列表色块与名称行色块改同一语义（标签
        //文字色）——消费源 rec.color 即时生效，序列化契约 labels.color 同步
        _records[di].labels.color = color;
        if (_editingId == recordId)
        {
            _labelColorDraft = color;	//编辑态同步草稿，防下次保存用旧草稿色回冲
            _editBaseline = captureDraftSnapshot();	//直改已即时落盘，基线随改防假 dirty（行切换不弹"修改尚未保存"）
            _btnLabelColor->setColor(color);	//名称行色块同显新色（两入口同语义）
        }
        syncMeasureCache();
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* rowNameIt = _table->item(r, 1);
            if (rowNameIt && rowNameIt->data(Qt::UserRole).toInt() == recordId)
            {
                //排序恒关（评审 C-3），直接改渲染
                renderRow(r);
                updateMeasureAnnotations();	//颜色列 → 3D 标注线/文字颜色同步
                break;
            }
        }
    }

    void mPostMeasureTool::slot_labelColorPick()
    {
        //数据名称行标签色块取色（评审 C-2：草稿落 _labelColorDraft，随快照合成
        //写入新记录 rec.color/rec.labels.color；保存仅改被编辑记录——Q4）
        const QColor color = QColorDialog::getColor(_labelColorDraft, this, QString("选择颜色"));
        if (!color.isValid())
            return;
        _labelColorDraft = color;
        _btnLabelColor->setColor(color);
        onDraftChanged();	//V2：色草稿属 draft（labels.color）→ 参与 dirty/即时保存
    }

    void mPostMeasureTool::slot_listFlagChanged()
    {
        //FR-12/S3 已裁口径：三复选为全局语义——写 _labelSettings 底座并回刷全部
        //记录 labels 三字段 + 3D 标注重建（与"显示样式框四组按记录"Q4 分属两组，
        //互不干涉，03 §5.1）
        _labelSettings.autoHide = _chkAutoHideList->isChecked();
        _labelSettings.prefix = _chkPrefixList->isChecked();
        _labelSettings.fill = _chkFillList->isChecked();
        bool changed = false;
        for (MeasureRecord& rec : _records)
        {
            if (rec.labels.autoHide != _labelSettings.autoHide
                || rec.labels.prefix != _labelSettings.prefix
                || rec.labels.fill != _labelSettings.fill)
            {
                rec.labels.autoHide = _labelSettings.autoHide;
                rec.labels.prefix = _labelSettings.prefix;
                rec.labels.fill = _labelSettings.fill;
                changed = true;
            }
        }
        if (changed)
        {
            syncMeasureCache();
            updateMeasureAnnotations();
        }
    }

    void mPostMeasureTool::slot_debugEnterEditMode(int index)
    {
        //[调试] ui-shot 编辑态驱动：按记录下标直接激活（绕过 dirty 确认——测试
        //确定性入口；verify_panel 11_edit_state 及 V2 新状态）
        if (index < 0 || index >= _records.size())
            return;
        activateRecord(_records.at(index).id);
    }

    void mPostMeasureTool::slot_debugClickNew()
    {
        //[调试] ui-shot 新建驱动（V2 FR-17/D1：verify 14_pending_new 态）
        beginCreateRecord();
    }

    void mPostMeasureTool::slot_debugMakeDirty()
    {
        //[调试] ui-shot dirty 态驱动：对当前编辑区制造一处修改（名称尾追加"x"，
        //触发 onDraftChanged→置灰解除）
        if (_editingId < 0)
            return;
        _edtName->setText(_edtName->text() + QLatin1String("x"));
    }

    void mPostMeasureTool::slot_debugClearName()
    {
        //[调试] ui-shot 名称校验态驱动：清空名称（V2：新建默认名"测量_N"非空，
        //名称空校验经本入口驱动；提交即红边+"请输入数据名称。"）
        _edtName->clear();
    }

    void mPostMeasureTool::slot_debugSetImmediateSave(bool on)
    {
        //[调试] ui-shot 即时保存态驱动（V2 FR-20/D6）
        if (!_chkImmediate || _chkImmediate->isEnabled())
            _chkImmediate->setChecked(on);	//toggled→会话内存+refreshEditState+调度
        else
        {
            _immediateSave = on;	//空态复选被禁用时直接置内存（测试入口）
            refreshEditState();
        }
    }

    void mPostMeasureTool::slot_debugShowDirtyDialog()
    {
        //[调试] ui-shot 三选一弹窗态驱动（V2 FR-19/D5）：制造 dirty 后选中另一行，
        //弹窗停留截图（交互证据用；由 invoke 顺序组合）
        if (_records.size() < 2 || _editingId < 0)
            return;
        const int other = _records.at(_editingId == _records.first().id ? 1 : 0).id;
        selectRecord(other);	//dirty 时弹窗停留（返回 false）
    }

    void mPostMeasureTool::slot_debugSelectType(int index)
    {
        //[调试] ui-shot 类型参数矩阵驱动（verify_panel 4~8 态；坑 39/52：带参槽
        //显式传参、Q_INVOKABLE）
        if (index < 0 || index >= kMeasureDataCount || !_comboBox)
            return;
        _comboBox->setCurrentIndex(index);
    }

    void mPostMeasureTool::slot_debugToggleSort(int col, int order)
    {
        //[调试] ui-shot 排序态驱动（verify_panel 12 态）：col=1名称/2类型，order=1升/2降
        if (col != 1 && col != 2)
            return;
        _sortColumn = col;
        _sortOrder = qBound(1, order, 2);
        applySort();
    }


    void mPostMeasureTool::slot_showReviewPopup()
    {
        ensureReviewPopup();
        if (_reviewPopup->isVisible())
        {
            _reviewPopup->close();
            return;
        }

        //对齐原型弹窗互斥模式：打开详情弹窗即退出拾取态
        exitPickMode();

        if (_rvSearchEdit)
            _rvSearchEdit->clear();
        if (_rvTypeCombo)
            _rvTypeCombo->setCurrentIndex(0);
        renderReviewTable();
        popupCenter(_reviewPopup);
    }

    void mPostMeasureTool::slot_reviewSearchChanged(const QString& text)
    {
        Q_UNUSED(text)
            renderReviewTable();
    }

    void mPostMeasureTool::slot_reviewTypeChanged(int index)
    {
        Q_UNUSED(index)
            renderReviewTable();
    }

    QList<int> mPostMeasureTool::currentPlotRecordIds() const
    {
        //绘制目标记录集合：单条曲线=当前选中行；多条曲线=全部"显示"状态的记录
        QList<int> ids;
        if (_rvSingleCurve && _rvSingleCurve->isChecked())
        {
            const auto rows = _rvTable->selectionModel()->selectedRows();
            if (rows.size() == 1)
            {
                QTableWidgetItem* nameIt = _rvTable->item(rows.at(0).row(), 0);
                if (nameIt)
                    ids.append(nameIt->data(Qt::UserRole).toInt());
            }
        }
        else
        {
            for (const MeasureRecord& rec : _records)
                if (rec.visible)
                    ids.append(rec.id);
        }
        return ids;
    }

    void mPostMeasureTool::slot_reviewAxisChanged(int index)
    {
        Q_UNUSED(index);
        //原型 D9：切换 X/Y 变量即按源数据重绘；从未绘制过时不主动出图
        if (_reviewPlotted)
            plotRecords(currentPlotRecordIds());
    }

    void mPostMeasureTool::slot_plotClicked()
    {
        //绘制位置仅"预览图"（原型 measurementPlotTarget 单选项）：统一画到弹窗右侧 PlotView。
        //单条曲线：仅绘制所选记录，未选中行时明确提示（此前静默返回，用户点绘制无任何反应）
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        if (_rvSingleCurve && _rvSingleCurve->isChecked()
            && _rvTable->selectionModel()->selectedRows().size() != 1)
        {
            setStatusLabel(lang == 0 ? QString::fromUtf8("请先在列表中选择一条测量记录。")
                : QString("Select one record in the list first."));
            return;
        }
        plotRecords(currentPlotRecordIds());
    }

}
